// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 SINTEF Digital

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 2 of the License, or
  (at your option) any later version.

  OPM is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.

  Consult the COPYING file in the top-level source directory of this
  module for the precise wording of the license and the list of
  copyright holders.
*/
/*!
 * \file
 * \copydoc Opm::SaturationPressureDetail::StationaryTrial
 */
#ifndef OPM_SATURATION_PRESSURE_STATIONARY_TRIAL_HPP
#define OPM_SATURATION_PRESSURE_STATIONARY_TRIAL_HPP

#include <opm/material/constraintsolvers/saturationpressure/Common.hpp>

#include <dune/common/fmatrix.hh>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Opm::SaturationPressureDetail {

/*!
 * \brief Tangent-plane stationary trials at fixed temperature and pressure.
 */
template <class Scalar, class FluidSystem>
class StationaryTrial : private Common<Scalar, FluidSystem>
{
    using Base = Common<Scalar, FluidSystem>;
    using typename Base::FluidState;
    using typename Base::ParameterCache;
    using typename Base::Vector;
    using typename Base::Matrix;
    using typename Base::CompVec;
    using typename Base::Stability;
    using Base::numComponents;
    using Base::nonlinearTolerance;
    using Base::stabilityTolerance;
    using Base::positiveFinite;
    using Base::limitLogStep;
    using Base::trialAmounts;

public:
    enum class Status { Converged, Unconverged, Failed };

    // A tangent-plane trial: its unnormalised amounts Y and their sum S_Y.
    struct Result
    {
        Status status;
        CompVec Y;
        Scalar sum;
    };

    // Substitution passes of an incipient-phase or stability trial before
    // Newton steps finish it.
    static constexpr int maxSubstitutions = 500;

    /*!
     * \brief Converge one tangent-plane stationary trial at fixed temperature
     *        and pressure.
     *
     * The unknowns are logarithmic trial amounts \f$u_i=\ln Y_i\f$, which keep
     * all present components positive. With \f$S_Y=\sum_j\exp(u_j)\f$ and
     * \f$w_i=\exp(u_i)/S_Y\f$, the nonlinear residual is
     * \f[
     *     R_i(u) = u_i + \ln\phi_i^{trial}(T,p,w)
     *              - \ln z_i - \ln\phi_i^{known}(T,p,z).
     * \f]
     * Thus \f$R_i=0\f$ is the stationary equation
     * \f$Y_i=z_i\phi_i^{known}(z)/\phi_i^{trial}(w)\f$. An incipient phase
     * takes the other EOS root than the known phase; a stability trial takes
     * the same one.
     *
     * Successive substitution \f$u\leftarrow u-R\f$ runs first and is
     * extrapolated every accelerationInterval_ passes. If it has not
     * converged after \p substitutions passes, damped Newton steps with a
     * finite-difference Jacobian in \f$u\f$ finish the trial. A Newton step
     * is accepted only when it reduces \f$\lVert R\rVert_\infty\f$; otherwise
     * a substitution step limited to \f$\ln 2\f$ per component is taken.
     *
     * \param[in] fs State at the trial temperature and pressure with the known
     *               phase at \p z.
     * \param[in] z Composition of the known phase.
     * \param[in] knownPhase EOS root used to evaluate \f$\phi_i(T,p,z)\f$.
     * \param[in] trialPhase EOS root used to evaluate \f$\phi_i(T,p,w)\f$.
     * \param[in] start Initial trial amounts, positive for every present
     *                  component.
     * \param[in] substitutions Substitution passes before Newton steps.
     * \return Failed for an unresolved EOS root or a non-finite substitution,
     *         otherwise the last iterate, Converged once
     *         \f$\lVert R\rVert_\infty<\f$ nonlinearTolerance. An unconverged
     *         trial returns where substitution stopped.
     */
    static Result solve(const FluidState& fs,
                        const CompVec& z,
                        const unsigned knownPhase,
                        const unsigned trialPhase,
                        const CompVec& start,
                        const int substitutions)
    {
        const Result failed{Status::Failed, start, Scalar{0}};
        Residual residual(fs, z, trialPhase);
        if (!residual.setKnownPhase(knownPhase)) {
            return failed;
        }
        Vector u(0.0);
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] > 0.0) {
                if (!positiveFinite(start[c])) {
                    return failed;
                }
                u[c] = std::log(start[c]);
            }
        }

        switch (substitute_(residual, u, substitutions)) {
        case Status::Failed:
            return failed;
        case Status::Converged:
            return trialAt_(Status::Converged, z, u);
        case Status::Unconverged:
            break;
        }
        const Vector substituted = u;
        return newton_(residual, u) ? trialAt_(Status::Converged, z, u)
                                    : trialAt_(Status::Unconverged, z, substituted);
    }

    /*!
     * \brief Test a candidate known phase in the omitted tangent-plane trial
     *        direction.
     *
     * A Wilson-initialised trial on the same EOS root as the known phase
     * covers the direction the saturation iteration leaves out: a liquid is
     * tested against a heavier liquid, a vapour against a lighter vapour. At
     * a stationary point with \f$w_i=Y_i/\sum_jY_j\f$, the tangent-plane
     * distance is
     * \f[
     *     \operatorname{TPD}(w)
     *       = \sum_iw_i\ln\!\frac{w_i\phi_i(T,p,w)}{z_i\phi_i(T,p,z)}
     *       = -\ln\sum_iY_i,
     * \f]
     * so \f$\sum_iY_i>1\f$ proves that \f$z\f$ is unstable. A sum at or below
     * one passes this trial within tolerance. A trial that does not converge
     * gives Stability::Indeterminate rather than a stability claim.
     *
     * \param[in] fs Fluid state containing \f$T\f$, \f$p\f$, \f$z\f$, and the EOS region.
     * \param[in] z Composition of the phase being tested.
     * \param[in] knownPhaseIdx EOS phase/root used by the known phase and trial.
     * \param[in] K Wilson equilibrium-ratio estimate at the trial pressure.
     * \param[in] knownIsLiquid Selects the heavy or light Wilson trial direction.
     */
    static Stability knownPhaseStability(const FluidState& fs,
                                         const CompVec& z,
                                         const unsigned knownPhaseIdx,
                                         const CompVec& K,
                                         const bool knownIsLiquid)
    {
        const auto trial = solve(fs, z, knownPhaseIdx, knownPhaseIdx,
                                 trialAmounts(K, z, !knownIsLiquid), maxSubstitutions);
        if (trial.status != Status::Converged) {
            return Stability::Indeterminate;
        }
        return trial.sum > 1.0 + stabilityTolerance ? Stability::Unstable : Stability::Stable;
    }

private:
    // Substitution passes between acceleration attempts.
    static constexpr int accelerationInterval_ = 4;
    // Upper bound for the acceleration eigenvalue ratio. Keeping it below one
    // bounds r / (1 - r), the extrapolation factor.
    static constexpr Scalar maxAccelerationRatio_ = 0.98;
    // Step in ln Y used to finite-difference the Jacobian; this perturbs Y
    // relatively rather than by a fixed absolute amount.
    static constexpr Scalar jacobianStep_ = 1.0e-5;

    // The residual R(u) of solve() at log trial amounts u.
    class Residual
    {
    public:
        Residual(const FluidState& fs,
                 const CompVec& z,
                 const unsigned trialPhase)
            : z_(z)
            , trial_(fs)
            , trialPhase_(trialPhase)
            , cache_(fs.eosRegionIndex())
            , target_(0.0)
        {}

        // Cache the known fugacities before the first trial changes the composition.
        bool setKnownPhase(const unsigned knownPhase)
        {
            cache_.updatePhase(trial_, knownPhase);
            if (!resolvableRoot(trial_, cache_, knownPhase)) {
                return false;
            }
            for (int c = 0; c < numComponents; ++c) {
                if (z_[c] > 0.0) {
                    target_[c] = std::log(z_[c])
                        + std::log(FluidSystem::fugacityCoefficient(trial_, cache_, knownPhase, c));
                }
            }
            return true;
        }

        // False for an unresolved root or a non-finite amount, sum or residual.
        bool operator()(const Vector& u, Vector& r)
        {
            CompVec amounts{};
            Scalar total = 0.0;
            for (int c = 0; c < numComponents; ++c) {
                amounts[c] = z_[c] > 0.0 ? std::exp(u[c]) : Scalar{0};
                if (z_[c] > 0.0 && !positiveFinite(amounts[c])) {
                    return false;
                }
                total += amounts[c];
            }
            if (!positiveFinite(total)) {
                return false;
            }
            for (int c = 0; c < numComponents; ++c) {
                trial_.setMoleFraction(trialPhase_, c, amounts[c] / total);
            }
            const int unchanged = cacheInitialized_
                ? ParameterCache::Temperature | ParameterCache::Pressure : ParameterCache::None;
            cache_.updatePhase(trial_, trialPhase_, unchanged);
            cacheInitialized_ = true;
            if (!resolvableRoot(trial_, cache_, trialPhase_)) {
                return false;
            }
            for (int c = 0; c < numComponents; ++c) {
                if (z_[c] > 0.0) {
                    const Scalar phi
                        = FluidSystem::fugacityCoefficient(trial_, cache_, trialPhase_, c);
                    r[c] = u[c] + std::log(phi) - target_[c];
                }
                else {
                    r[c] = u[c];
                }
                if (!std::isfinite(r[c])) {
                    return false;
                }
            }
            return true;
        }

    private:
        const CompVec& z_;
        FluidState trial_;
        unsigned trialPhase_;
        ParameterCache cache_;
        // ln z_i + ln phi_i^known(z)
        Vector target_;
        bool cacheInitialized_ = false;
    };

    static Result trialAt_(const Status status, const CompVec& z, const Vector& u)
    {
        Result out{status, {}, Scalar{0}};
        for (int c = 0; c < numComponents; ++c) {
            out.Y[c] = z[c] > 0.0 ? std::exp(u[c]) : Scalar{0};
            out.sum += out.Y[c];
        }
        return out;
    }

    /*!
     * \brief Apply bounded dominant-eigenvalue extrapolation to a fixed-point
     *        iterate in logarithmic variables.
     *
     * Let \f$d^n=u^{n+1}-u^n\f$ be the current update and \f$d^{n-1}\f$ the
     * previous one. The dominant contraction factor and the remaining
     * geometric-series correction are estimated as
     * \f[
     *     r = \frac{d^n\mathbin{\cdot}d^{n-1}}
     *              {d^{n-1}\mathbin{\cdot}d^{n-1}},
     *     \qquad
     *     \Delta u_i = \frac{r}{1-r}d_i^n.
     * \f]
     * Only aligned updates (\f$r>0\f$) are accelerated. The estimate is capped
     * at maxAccelerationRatio_ and each correction at \f$\ln 2\f$, so one
     * extrapolation changes an amount by at most a factor of two.
     */
    static void accelerate_(Vector& u, const Vector& d, const Vector& dPrev)
    {
        const Scalar num = d.dot(dPrev);
        const Scalar den = dPrev.dot(dPrev);
        if (!positiveFinite(den) || !positiveFinite(num)) {
            return;
        }
        const Scalar ratio = std::min(num / den, maxAccelerationRatio_);
        const Scalar remaining = ratio / (1.0 - ratio);
        for (int c = 0; c < numComponents; ++c) {
            u[c] += limitLogStep(remaining * d[c]);
        }
    }

    // Successive substitution u <- u - R(u), extrapolated by accelerate_()
    // every accelerationInterval_ passes. If the last pass leaves the region
    // where R is finite, u falls back to the iterate before it.
    static Status substitute_(Residual& residual, Vector& u, const int passes)
    {
        Vector r;
        Vector dPrev(0.0);
        Vector evaluated = u;
        for (int iter = 0; iter < passes; ++iter) {
            if (!residual(u, r)) {
                return Status::Failed;
            }
            if (r.infinity_norm() < nonlinearTolerance) {
                return Status::Converged;
            }
            evaluated = u;
            Vector d = r;
            d *= -1.0;
            u += d;
            if (iter % accelerationInterval_ == accelerationInterval_ - 1) {
                accelerate_(u, d, dPrev);
            }
            dPrev = d;
        }
        if (!residual(u, r)) {
            u = evaluated;
        }
        return Status::Unconverged;
    }

    // Forward-difference Jacobian of R at u, where R(u) = r. False when a
    // perturbed residual is not finite.
    static bool jacobian_(Residual& residual, const Vector& u, const Vector& r, Matrix& jac)
    {
        for (int c = 0; c < numComponents; ++c) {
            Vector v = u;
            v[c] += jacobianStep_;
            Vector perturbed;
            if (!residual(v, perturbed)) {
                return false;
            }
            for (int row = 0; row < numComponents; ++row) {
                jac[row][c] = (perturbed[row] - r[row]) / jacobianStep_;
            }
        }
        return true;
    }

    // Move u along the Newton step, capped at two in the log variables and
    // halved until it reduces |R|_inf. False, with u unchanged, when no step
    // does or the Jacobian is singular.
    static bool dampedNewtonStep_(Residual& residual,
                                  const Matrix& jac,
                                  const Vector& r,
                                  Vector& u)
    {
        Vector step;
        try {
            jac.solve(step, r);
        }
        catch (const Dune::FMatrixError&) {
            return false;
        }
        constexpr int maxBacktracks = 10;
        const Scalar norm = r.infinity_norm();
        const Scalar stepNorm = step.infinity_norm();
        Scalar damping = (stepNorm > 0.0) ? std::min(Scalar{1}, Scalar{2} / stepNorm) : Scalar{1};
        for (int backtrack = 0; backtrack < maxBacktracks; ++backtrack) {
            Vector v = u;
            v.axpy(-damping, step);
            Vector next;
            if (residual(v, next) && next.infinity_norm() < norm) {
                u = v;
                return true;
            }
            damping *= 0.5;
        }
        return false;
    }

    // Newton iterations on R(u) = 0. Where no damped step reduces |R|_inf, a
    // substitution step limited to ln 2 per component is taken instead.
    // Returns whether u converged; stops at a non-finite residual or Jacobian.
    static bool newton_(Residual& residual, Vector& u)
    {
        constexpr int maxNewtonIterations = 100;
        Vector r;
        for (int iter = 0; iter < maxNewtonIterations; ++iter) {
            if (!residual(u, r)) {
                return false;
            }
            if (r.infinity_norm() < nonlinearTolerance) {
                return true;
            }
            Matrix jac(0.0);
            if (!jacobian_(residual, u, r, jac)) {
                return false;
            }
            if (!dampedNewtonStep_(residual, jac, r, u)) {
                for (int c = 0; c < numComponents; ++c) {
                    u[c] -= limitLogStep(r[c]);
                }
            }
        }
        return false;
    }
};

} // namespace Opm::SaturationPressureDetail

#endif // OPM_SATURATION_PRESSURE_STATIONARY_TRIAL_HPP
