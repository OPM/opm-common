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
 * \copydoc Opm::SaturationPressure
 */
#ifndef OPM_SATURATION_PRESSURE_HPP
#define OPM_SATURATION_PRESSURE_HPP

#include <opm/material/eos/CubicEOS.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>

#include <dune/common/fmatrix.hh>
#include <dune/common/fvector.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <utility>

namespace Opm {

/*!
 * \brief Computes the saturation pressure of a mixture at a given temperature
 *        from the cubic equation of state.
 *
 * The bubble-point (dew-point) pressure of a liquid (vapour) with composition
 * \f$z\f$ is the pressure where an infinitesimal vapour (liquid) phase is in
 * equilibrium with it. At fixed temperature and pressure, phase equilibrium
 * requires equal component fugacities:
 * \f[
 *     x_i\,\phi_i^L(T,p,x) = y_i\,\phi_i^V(T,p,y),
 *     \qquad
 *     K_i = \frac{y_i}{x_i} = \frac{\phi_i^L}{\phi_i^V}.
 * \f]
 * Here \f$x\f$ and \f$y\f$ are liquid and vapour mole fractions and
 * \f$\phi_i^L\f$ and \f$\phi_i^V\f$ are the EOS fugacity coefficients.
 * For a known liquid, \f$x=z\f$ and the unnormalised incipient vapour is
 * \f$Y_i=K_i z_i\f$. For a known vapour, \f$y=z\f$ and the unnormalised
 * incipient liquid is \f$X_i=z_i/K_i\f$. Consequently the saturation equations
 * are
 * \f[
 *     S_b(p) = \sum_i K_i(p)z_i = 1
 *     \quad\hbox{and}\quad
 *     S_d(p) = \sum_i \frac{z_i}{K_i(p)} = 1.
 * \f]
 * The implementation solves fugacity equality by successive substitution at
 * fixed pressure, with dominant-eigenvalue extrapolation when it contracts
 * slowly. It then solves \f$F(p)=\ln S(p)=0\f$ in \f$\ln p\f$ with fixed-point
 * or secant steps, switching to Illinois regula falsi after bracketing the
 * boundary. Trivial \f$K_i=1\f$ trials restart from the Wilson estimate at the
 * next scan pressure.
 *
 * Fugacity equality and \f$S=1\f$ also admit stationary points inside a
 * two-phase region. Candidate roots are therefore screened by a Michelsen
 * tangent-plane stability trial. With unnormalised trial amounts \f$Y_i\f$,
 * \f$S_Y=\sum_iY_i\f$, and trial composition \f$w_i=Y_i/S_Y\f$, its stationary
 * equations are
 * \f[
 *     Y_i = z_i\frac{\phi_i(T,p,z)}{\phi_i(T,p,w)}.
 * \f]
 * At a stationary point,
 * \f[
 *     \operatorname{TPD}(w)
 *       = \sum_iw_i\ln\!\frac{w_i\phi_i(T,p,w)}{z_i\phi_i(T,p,z)}
 *       = -\ln S_Y.
 * \f]
 * Therefore \f$S_Y>1\f$ proves instability; otherwise this trial does not
 * reject the candidate. The trial solver works in \f$u_i=\ln Y_i\f$ and
 * combines substitution with damped Newton steps near critical conditions.
 * Both boundaries of one envelope satisfy fugacity equality and \f$S=1\f$,
 * so an accepted candidate is also classified by its enrichment along the
 * Wilson volatility direction and must belong to the branch searched.
 *
 * A mixture may have lower and upper dew points at a given temperature.  The
 * upper (retrograde) one is the boundary crossed as pressure declines from
 * the single-phase gas region, so the dew-point search tries it first.
 * If the scan fails, a bubble-point search or continuation from a lower dew
 * point can locate the other boundary of the connected vapour/liquid envelope.
 * Continuation advances in \f$\ln p\f$, carries stationary trial amounts from
 * one pressure to the next, and brackets the sign change of \f$\ln S_Y\f$.
 * A failed scan does not establish that no root exists: near a critical point,
 * the two-phase interval can be narrower than the pressure sampling step.
 * A damped Newton stationary solve completes fixed-pressure substitutions that
 * stall near criticality. During continuation, a failed trial point does not
 * discard an existing bracket: alternate interior points are tried, and a
 * bounded forward search can cross an interval of numerical nonconvergence.
 * If a nontrivial stationary branch terminates at a critical endpoint before
 * producing a negative residual, its last point is subjected to the same EOS,
 * fugacity and stability certification as a sign-bracketed boundary.
 * Branch resolution depends on the precision of \c Scalar. The
 * double-precision validation sweep found no isolated unresolved states. In
 * single precision, the convergence thresholds share the same epsilon floor,
 * and a near-critical dew search can resolve the opposite boundary of the same
 * envelope.
 * Input compositions must contain finite, non-negative mole fractions with a
 * positive total. They are rescaled to sum to one, so they need not do so on
 * entry.
 */
template <class Scalar, class FluidSystem>
class SaturationPressure
{
    static constexpr int numComponents = FluidSystem::numComponents;
    static constexpr int oilPhaseIdx = FluidSystem::oilPhaseIdx;
    static constexpr int gasPhaseIdx = FluidSystem::gasPhaseIdx;

    using FluidState = CompositionalFluidState<Scalar, FluidSystem>;
    using ParameterCache = typename FluidSystem::template ParameterCache<Scalar>;

public:
    using CompVec = std::array<Scalar, numComponents>;

    /// Computes the bubble-point pressure of a liquid with composition \p liquid at
    /// temperature \p temp, along with the equilibrium \p vapor composition.
    /// On failure, \p press and \p vapor are both unchanged.
    /// \return whether the calculation converged
    [[nodiscard]] static bool bubblePressure(const CompVec& liquid,
                                             const Scalar temp,
                                             const unsigned eosRegionIdx,
                                             Scalar& press,
                                             CompVec& vapor)
    {
        return publish_(solve_(normalized_(liquid), temp, eosRegionIdx, Mode::Bubble),
                        press, vapor);
    }

    /// Computes the dew-point pressure of a vapour with composition \p vapor at
    /// temperature \p temp, along with the equilibrium \p liquid composition.
    /// The upper (retrograde) dew point is preferred. If its initial search
    /// fails, trace the envelope from a lower dew point or a bubble point.
    /// Return the lower point only for a pure fluid or when a bubble point
    /// establishes the other boundary of the connected vapour/liquid envelope.
    /// On failure, \p press and \p liquid are both unchanged.
    /// \return whether the calculation converged
    [[nodiscard]] static bool dewPressure(const CompVec& vapor,
                                          const Scalar temp,
                                          const unsigned eosRegionIdx,
                                          Scalar& press,
                                          CompVec& liquid)
    {
        return publish_(dewPoint_(normalized_(vapor), temp, eosRegionIdx), press, liquid);
    }

private:
    // A saturation pressure and the composition of the incipient phase there.
    struct SaturationPoint
    {
        Scalar pressure;
        CompVec incipient;
    };

    static bool publish_(const std::optional<SaturationPoint>& point,
                         Scalar& press,
                         CompVec& incipient)
    {
        if (!point) {
            return false;
        }
        press = point->pressure;
        incipient = point->incipient;
        return true;
    }

    /// The dew-point search of dewPressure() for an already normalised \p z.
    static std::optional<SaturationPoint> dewPoint_(const CompVec& z,
                                                    const Scalar temp,
                                                    const unsigned eosRegionIdx)
    {
        if (auto upper = solve_(z, temp, eosRegionIdx, Mode::DewUpper)) {
            return upper;
        }

        // A pure fluid has the same bubble and dew pressure.
        const auto lower = solve_(z, temp, eosRegionIdx, Mode::DewLower);
        if (lower && std::ranges::count_if(z, [](const Scalar zi) { return zi > 0.0; }) == 1) {
            return lower;
        }

        // An independently located bubble boundary identifies an ordinary
        // envelope without needing to trace it from the lower dew point.
        const auto bubble = solve_(z, temp, eosRegionIdx, Mode::Bubble);
        if (lower && bubble && bubble->pressure >= lower->pressure) {
            return lower;
        }

        // A lower root alone is a seed, not a fallback answer: follow the
        // envelope up to its upper dew or bubble boundary. When both dew scans
        // miss a narrow envelope, trace down from its bubble boundary instead.
        if (lower) {
            return traceEnvelope_(z, temp, eosRegionIdx, *lower, /*fromBubble=*/false);
        }
        if (bubble) {
            return traceEnvelope_(z, temp, eosRegionIdx, *bubble, /*fromBubble=*/true);
        }
        return std::nullopt;
    }

    // The saturation-pressure branch being searched.  The bubble point and the
    // upper (retrograde) dew point are approached from the high-pressure side,
    // the lower dew point from the low-pressure side.
    enum class Mode { Bubble, DewUpper, DewLower };

    enum class Stability { Stable, Unstable, Indeterminate };

    // Keep the established double-precision thresholds while making each
    // convergence test meaningful at Scalar's precision. Every threshold below
    // reaches this floor in single precision, so criteria that are orders apart
    // in double collapse onto one value there and limit float branch resolution.
    static constexpr Scalar precisionTolerance_(const Scalar minimum)
    {
        return std::max(minimum,
                        Scalar{100} * std::numeric_limits<Scalar>::epsilon());
    }

    static constexpr Scalar nonlinearTolerance_ = precisionTolerance_(Scalar{1.0e-12});
    static constexpr Scalar stabilityTolerance_ = precisionTolerance_(Scalar{1.0e-8});
    static constexpr Scalar boundaryResidualTolerance_ = precisionTolerance_(Scalar{1.0e-10});
    static constexpr Scalar boundaryPressureTolerance_ = precisionTolerance_(Scalar{1.0e-8});
    static constexpr Scalar rootVolumeTolerance_ = precisionTolerance_(Scalar{1.0e-9});
    static constexpr Scalar directionTolerance_ = precisionTolerance_(Scalar{1.0e-6});

    // Minimum L1 distance used to distinguish the incipient composition from
    // the feed; distinct EOS roots provide an independent check.
    static constexpr Scalar distinctCompositionDistance_ = 1.0e-3;
    // Maximum |K_i - 1| for a trivial trial. This is looser than
    // nonlinearTolerance_ so triviality can be detected before convergence.
    static constexpr Scalar trivialKDistance_ = 1.0e-5;
    // Number of substitution iterations between acceleration attempts. A sweep
    // resolved the most bubble and dew states with intervals from three to five.
    static constexpr int accelerationInterval_ = 4;
    // Upper bound for the acceleration eigenvalue ratio. Keeping it below one
    // bounds r / (1 - r), the extrapolation factor.
    static constexpr Scalar maxAccelerationRatio_ = 0.98;
    // Step in ln Y used to finite-difference the Jacobian; this perturbs Y
    // relatively rather than by a fixed absolute amount.
    static constexpr Scalar jacobianStep_ = 1.0e-5;

    // Rescale a composition to sum to one. The boundary residual is measured
    // against one, so a composition that sums to 1 + d cannot meet that test
    // once |d| exceeds the tolerance. Callers assemble z in floating point,
    // from a flash or from a restart file's single-precision mole fractions,
    // so it need not sum exactly.
    static CompVec normalized_(const CompVec& z)
    {
        const Scalar sum = std::accumulate(z.begin(), z.end(), Scalar{0});
        if (!positiveFinite_(sum)) {
            return z;
        }

        CompVec out{};
        std::ranges::transform(z, out.begin(),
                               [sum](const Scalar zi) { return zi / sum; });
        return out;
    }

    static bool positiveFinite_(const Scalar value)
    {
        return std::isnormal(value) && !std::signbit(value);
    }

    // Limit a logarithmic step to a factor-of-two change.
    static constexpr Scalar limitLogStep_(const Scalar step)
    {
        return std::clamp(step, -std::numbers::ln2_v<Scalar>, std::numbers::ln2_v<Scalar>);
    }

    // A state at temperature temp with both phases at composition z.
    static FluidState feedState_(const CompVec& z, const Scalar temp, const unsigned eosRegionIdx)
    {
        FluidState fs;
        fs.setEosRegionIndex(eosRegionIdx);
        fs.setTemperature(temp);
        for (int c = 0; c < numComponents; ++c) {
            fs.setMoleFraction(oilPhaseIdx, c, z[c]);
            fs.setMoleFraction(gasPhaseIdx, c, z[c]);
        }
        return fs;
    }

    static void setPressure_(FluidState& fs, const Scalar p)
    {
        fs.setPressure(oilPhaseIdx, p);
        fs.setPressure(gasPhaseIdx, p);
    }

    // Unnormalised trial amounts from equilibrium ratios: K z for a
    // vapour-like trial and z / K for a liquid-like one.
    static CompVec trialAmounts_(const CompVec& K, const CompVec& z, const bool vapourLike)
    {
        CompVec Y;
        for (int c = 0; c < numComponents; ++c) {
            Y[c] = vapourLike ? K[c] * z[c] : z[c] / K[c];
        }
        return Y;
    }

    static Scalar compositionDistance_(const CompVec& w, const CompVec& z)
    {
        Scalar distance = 0.0;
        for (int c = 0; c < numComponents; ++c) {
            distance += std::abs(w[c] - z[c]);
        }
        return distance;
    }

    // Whether w is vapour-like relative to z, from its enrichment along the
    // Wilson volatility direction D = sum_i (w_i - z_i) ln K_i: the incipient
    // phase of a bubble point has D > 0 and that of a dew point D < 0. No
    // answer when |D| is below directionTolerance_.
    static std::optional<bool> isVapourLike_(const CompVec& w,
                                             const CompVec& z,
                                             const CompVec& wilsonK)
    {
        Scalar direction = 0.0;
        for (int c = 0; c < numComponents; ++c) {
            direction += (w[c] - z[c]) * std::log(wilsonK[c]);
        }
        if (std::abs(direction) < directionTolerance_) {
            return std::nullopt;
        }
        return direction > 0.0;
    }

    // Both molar volumes are finite and clear of the EOS floor, so neither
    // root is pinned to the clamp.
    static bool physicalRoots_(const Scalar vmL, const Scalar vmV)
    {
        return positiveFinite_(vmL) && positiveFinite_(vmV)
            && std::min(vmL, vmV) > 2.0 * CubicEOS<Scalar, FluidSystem>::minMolarVolume;
    }

    /*!
     * \brief Decide whether the cubic equation of state has two distinct
     *        physical roots at one composition.
     *
     * Pure fluids and azeotropes have equal phase compositions at saturation,
     * so distinct liquid and vapour roots are their only nontriviality
     * certificate. Both roots are taken at the same composition: comparing
     * the roots at the known and incipient compositions instead lets a small
     * composition difference pass as a second root at float precision.
     *
     * \param[in] fs Fluid state supplying the temperature, pressure and EOS region.
     * \param[in] composition Composition at which both roots are evaluated.
     * \return whether both roots are physical and their molar volumes differ
     *         by more than \c rootVolumeTolerance_.
     */
    static bool rootsDistinctAtComposition_(
        const FluidState& fs,
        const CompVec& composition)
    {
        auto rootState = fs;
        for (int c = 0; c < numComponents; ++c) {
            rootState.setMoleFraction(oilPhaseIdx, c, composition[c]);
            rootState.setMoleFraction(gasPhaseIdx, c, composition[c]);
        }

        ParameterCache rootCache(fs.eosRegionIndex());
        rootCache.updatePhase(rootState, oilPhaseIdx);
        rootCache.updatePhase(rootState, gasPhaseIdx);
        const Scalar vmL = rootCache.molarVolume(oilPhaseIdx);
        const Scalar vmV = rootCache.molarVolume(gasPhaseIdx);
        return physicalRoots_(vmL, vmV)
            && std::abs(vmL - vmV) > rootVolumeTolerance_ * std::max(vmL, vmV);
    }

    /*!
     * \brief Apply bounded dominant-eigenvalue extrapolation to a fixed-point
     *        iterate.
     *
     * Let \f$d^n=\ln v^{n+1}-\ln v^n\f$ be the current logarithmic update and
     * \f$d^{n-1}\f$ the previous one. The dominant contraction factor and the
     * remaining geometric-series correction are estimated as
     * \f[
     *     r = \frac{d^n\mathbin{\cdot}d^{n-1}}
     *              {d^{n-1}\mathbin{\cdot}d^{n-1}},
     *     \qquad
     *     \Delta\ln v_i = \frac{r}{1-r}d_i^n.
     * \f]
     * Only aligned updates (\f$r>0\f$) are accelerated. The estimate is capped
     * at 0.98 and each component correction at \f$|\Delta\ln v_i|\leq\ln 2\f$,
     * so a single extrapolation changes a positive amount by at most a factor
     * of two and cannot deliberately underflow it to zero.
     *
     * \param[in,out] values Positive fixed-point variables \f$v\f$.
     * \param[in] d Current logarithmic update \f$d^n\f$.
     * \param[in] dPrev Previous logarithmic update \f$d^{n-1}\f$.
     */
    static void accelerate_(CompVec& values, const CompVec& d, const CompVec& dPrev)
    {
        Scalar num = 0.0;
        Scalar den = 0.0;
        for (int c = 0; c < numComponents; ++c) {
            num += d[c] * dPrev[c];
            den += dPrev[c] * dPrev[c];
        }
        if (!positiveFinite_(den) || !positiveFinite_(num)) {
            return;
        }
        const Scalar ratio = std::min(num / den, maxAccelerationRatio_);
        const Scalar remaining = ratio / (1.0 - ratio);
        constexpr Scalar maxStep = std::numbers::ln2_v<Scalar>;
        CompVec next = values;
        for (int c = 0; c < numComponents; ++c) {
            if (values[c] == 0.0) { // Absent component in a stability trial.
                continue;
            }
            const Scalar step = remaining * d[c];
            if (!std::isfinite(step)) {
                return;
            }
            next[c] *= std::exp(std::clamp(step, -maxStep, maxStep));
            if (!positiveFinite_(next[c])) {
                return;
            }
        }
        values = next;
    }

    /*!
     * \brief Evaluate the pressure-independent numerator of the Wilson
     *        equilibrium-ratio estimate.
     *
     * The Wilson correlation is
     * \f[
     *     K_i^W(T,p) = \frac{p_{c,i}}{p}
     *       \exp\!\left[5.373(1+\omega_i)
     *       \left(1-\frac{T_{c,i}}{T}\right)\right]
     *       = \frac{Kp_i(T)}{p}.
     * \f]
     * This function returns \f$Kp_i(T)\f$; callers divide by pressure. Wilson
     * values initialise phase-composition iterations and the pressure scan.
     *
     * \param[in] temp Absolute temperature \f$T\f$.
     * \param[in] eosRegion Reservoir EOS region of the component properties.
     */
    static CompVec wilsonKp_(const Scalar temp, const typename FluidSystem::EosRegion& eosRegion)
    {
        CompVec Kp;
        for (int c = 0; c < numComponents; ++c) {
            Kp[c] = eosRegion.criticalPressure(c) *
                    std::exp(5.373 * (1.0 + eosRegion.acentricFactor(c)) *
                             (1.0 - eosRegion.criticalTemperature(c) / temp));
        }
        return Kp;
    }

    // The Wilson equilibrium ratios K_i^W = Kp_i / p.
    static CompVec wilsonK_(const CompVec& Kp, const Scalar p)
    {
        CompVec K;
        std::ranges::transform(Kp, K.begin(), [p](const Scalar Kpi) { return Kpi / p; });
        return K;
    }

    /*!
     * \brief Test a candidate known phase in the omitted tangent-plane trial
     *        direction.
     *
     * The method starts an additional Wilson-initialised trial on the same EOS
     * root as the known phase, covering the direction omitted by the saturation
     * iteration. For \f$w_i=Y_i/\sum_jY_j\f$, successive substitution applies
     * \f[
     *     Y_i^{n+1} = z_i
     *       \frac{\phi_i(T,p,z)}{\phi_i(T,p,w^n)}.
     * \f]
     * At a converged stationary point, \f$\sum_iY_i>1\f$ is equivalent to a
     * negative tangent-plane distance and therefore proves that \f$z\f$ is
     * unstable. A sum at or below one passes this trial within tolerance.
     * Slowly contracting trials are completed by stationaryTrial_(); numerical
     * failure produces Stability::Indeterminate rather than a stability claim.
     *
     * \param[in] fs Fluid state containing \f$T\f$, \f$p\f$, \f$z\f$, and the EOS region.
     * \param[in] z Composition of the phase being tested.
     * \param[in] knownPhaseIdx EOS phase/root used by the known phase and trial.
     * \param[in] wilsonK Wilson equilibrium-ratio estimate at the trial pressure.
     * \param[in] knownIsLiquid Selects the heavy or light Wilson trial direction.
     */
    static Stability knownPhaseStability_(const FluidState& fs,
                                          const CompVec& z,
                                          const unsigned knownPhaseIdx,
                                          const CompVec& wilsonK,
                                          const bool knownIsLiquid)
    {
        // The known phase keeps its own state; the trial takes its root type
        // through the same phase index in a second state.
        ParameterCache knownCache(fs.eosRegionIndex());
        knownCache.updatePhase(fs, knownPhaseIdx);
        CompVec lnPhiZ;
        for (int c = 0; c < numComponents; ++c) {
            lnPhiZ[c] = std::log(
                FluidSystem::fugacityCoefficient(fs, knownCache, knownPhaseIdx, c));
            if (!std::isfinite(lnPhiZ[c])) {
                return Stability::Indeterminate;
            }
        }

        // A liquid is tested against a heavier liquid, a vapour against a
        // lighter vapour: the direction the incipient-phase search leaves out.
        CompVec Y = trialAmounts_(wilsonK, z, /*vapourLike=*/!knownIsLiquid);

        auto trial = fs;
        ParameterCache trialCache(fs.eosRegionIndex());
        // Dominant-eigenvalue extrapolation, as in the saturation search.
        CompVec dPrev{};
        Scalar sumPrev = std::numeric_limits<Scalar>::quiet_NaN();
        int settled = 0;
        constexpr int maxStabilityIterations = 500;
        for (int iter = 0; iter < maxStabilityIterations; ++iter) {
            // Seed with Scalar{0} so std::accumulate stays in Scalar rather
            // than widening float instantiations to double.
            const Scalar sumY = std::accumulate(Y.begin(), Y.end(), Scalar{0});
            if (!positiveFinite_(sumY)) {
                return Stability::Indeterminate;
            }
            for (int c = 0; c < numComponents; ++c) {
                trial.setMoleFraction(knownPhaseIdx, c, Y[c] / sumY);
            }
            const int unchanged = iter == 0
                ? ParameterCache::None : ParameterCache::Temperature | ParameterCache::Pressure;
            trialCache.updatePhase(trial, knownPhaseIdx, unchanged);

            Scalar change = 0.0;
            Scalar sumNew = 0.0;
            CompVec d{};
            for (int c = 0; c < numComponents; ++c) {
                if (z[c] <= 0.0) {
                    Y[c] = 0.0;
                    continue;
                }
                const Scalar lnPhiY =
                    std::log(FluidSystem::fugacityCoefficient(trial, trialCache, knownPhaseIdx, c));
                const Scalar Ynew = std::exp(std::log(z[c]) + lnPhiZ[c] - lnPhiY);
                if (!positiveFinite_(Ynew) || !positiveFinite_(Y[c])) {
                    return Stability::Indeterminate;
                }
                change = std::max(change, std::abs(Ynew - Y[c]) / std::max(Scalar{1}, Ynew));
                d[c] = std::log(Ynew) - std::log(Y[c]);
                Y[c] = Ynew;
                sumNew += Ynew;
            }
            // At a stationary point the total decides stability. A flat total
            // during iteration does not establish stationarity: near critical
            // states use Newton to finish the slowly contracting trial.
            const auto verdict = [](const Scalar total) {
                return total > 1.0 + stabilityTolerance_
                    ? Stability::Unstable : Stability::Stable;
            };
            if (change < boundaryResidualTolerance_) {
                return verdict(sumNew);
            }
            if (std::abs(sumNew - sumPrev)
                <= nonlinearTolerance_ * std::max(Scalar{1}, sumNew)) {
                if (++settled == 8) {
                    CompVec candidate = Y;
                    Scalar total{};
                    if (stationaryTrial_(fs, z, knownPhaseIdx, knownPhaseIdx,
                                         candidate, total)) {
                        return verdict(total);
                    }
                }
            }
            else {
                settled = 0;
            }
            sumPrev = sumNew;
            if (iter % accelerationInterval_ == accelerationInterval_ - 1) {
                accelerate_(Y, d, dPrev);
            }
            dPrev = d;
        }
        Scalar total{};
        if (stationaryTrial_(fs, z, knownPhaseIdx, knownPhaseIdx, Y, total)) {
            return total > 1.0 + stabilityTolerance_
                ? Stability::Unstable : Stability::Stable;
        }
        return Stability::Indeterminate;
    }

    /*!
     * \brief Converge one tangent-plane stationary trial at fixed temperature
     *        and pressure.
     *
     * The unknowns are logarithmic trial amounts \f$u_i=\ln Y_i\f$, which keep
     * all present components positive. With \f$S_Y=\sum_j\exp(u_j)\f$ and
     * \f$w_i=\exp(u_i)/S_Y\f$, the nonlinear residual is
     * \f[
     *     R_i(u) = u_i + \ln\phi_i(T,p,w)
     *              - \ln z_i - \ln\phi_i(T,p,z).
     * \f]
     * Thus \f$R_i=0\f$ is the stationary equation
     * \f$Y_i=z_i\phi_i(z)/\phi_i(w)\f$. The first iterations use the equivalent
     * fixed-point update \f$u_i\leftarrow u_i-R_i\f$, limited to \f$\ln 2\f$
     * per component. The method then forms a finite-difference Jacobian in
     * \f$u\f$ and accepts damped Newton steps only when they reduce
     * \f$\lVert R\rVert_\infty\f$.
     *
     * \param[in] fs Fluid state containing the fixed \f$T\f$ and \f$p\f$, and the EOS region.
     * \param[in] z Composition and reference fugacity of the known phase.
     * \param[in] knownPhase EOS root used to evaluate \f$\phi_i(T,p,z)\f$.
     * \param[in] trialPhase EOS root used to evaluate \f$\phi_i(T,p,w)\f$.
     * \param[in,out] Y Initial and converged unnormalised trial amounts.
     * \param[out] sum Converged value of \f$S_Y=\sum_iY_i\f$.
     * \return true only when the stationary residual converges.
     */
    static bool stationaryTrial_(const FluidState& fs,
                                 const CompVec& z,
                                 const unsigned knownPhase,
                                 const unsigned trialPhase,
                                 CompVec& Y,
                                 Scalar& sum)
    {
        using Vector = Dune::FieldVector<Scalar, numComponents>;
        using Matrix = Dune::FieldMatrix<Scalar, numComponents, numComponents>;
        ParameterCache cache(fs.eosRegionIndex());
        cache.updatePhase(fs, knownPhase);
        CompVec target{};
        Vector u(0.0);
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] > 0.0) {
                if (!positiveFinite_(Y[c])) {
                    return false;
                }
                target[c] = std::log(z[c])
                    + std::log(FluidSystem::fugacityCoefficient(fs, cache, knownPhase, c));
                u[c] = std::log(Y[c]);
            }
        }
        auto trial = fs;
        bool trialCacheInitialized = false;
        const auto residual = [&z, &trial, trialPhase, &trialCacheInitialized, &cache,
                               &target = std::as_const(target)](const Vector& v, Vector& r) {
            CompVec amounts{};
            Scalar total = 0.0;
            for (int c = 0; c < numComponents; ++c) {
                amounts[c] = z[c] > 0.0 ? std::exp(v[c]) : Scalar{0};
                if (z[c] > 0.0 && !positiveFinite_(amounts[c])) {
                    return false;
                }
                total += amounts[c];
            }
            if (!positiveFinite_(total)) {
                return false;
            }
            for (int c = 0; c < numComponents; ++c) {
                trial.setMoleFraction(trialPhase, c, amounts[c] / total);
            }
            const int unchanged = trialCacheInitialized
                ? ParameterCache::Temperature | ParameterCache::Pressure : ParameterCache::None;
            cache.updatePhase(trial, trialPhase, unchanged);
            trialCacheInitialized = true;
            for (int c = 0; c < numComponents; ++c) {
                r[c] = z[c] > 0.0
                    ? v[c] + std::log(FluidSystem::fugacityCoefficient(trial, cache, trialPhase, c))
                        - target[c]
                    : v[c];
                if (!std::isfinite(r[c])) {
                    return false;
                }
            }
            return true;
        };

        // Allow substitution to converge before forming the Newton Jacobian.
        constexpr int maxTrialIterations = 100;
        constexpr int substitutionPasses = 8;
        constexpr int maxBacktracks = 10;
        for (int iter = 0; iter < maxTrialIterations; ++iter) {
            Vector r;
            if (!residual(u, r)) {
                return false;
            }
            const Scalar norm = r.infinity_norm();
            if (norm < nonlinearTolerance_) {
                sum = 0.0;
                for (int c = 0; c < numComponents; ++c) {
                    Y[c] = z[c] > 0.0 ? std::exp(u[c]) : Scalar{0};
                    sum += Y[c];
                }
                return positiveFinite_(sum);
            }

            bool accepted = false;
            if (iter >= substitutionPasses) {
                Matrix jac(0.0);
                // A fixed step in ln Y gives a relative perturbation of Y.
                constexpr Scalar h = jacobianStep_;
                for (int c = 0; c < numComponents; ++c) {
                    Vector v = u;
                    v[c] += h;
                    Vector perturbed;
                    if (!residual(v, perturbed)) {
                        return false;
                    }
                    for (int row = 0; row < numComponents; ++row) {
                        jac[row][c] = (perturbed[row] - r[row]) / h;
                    }
                }
                Vector step;
                try {
                    jac.solve(step, r);
                    // Cap the first trial step at two in the log variables.
                    const Scalar stepNorm = step.infinity_norm();
                    Scalar damping = (stepNorm > 0.0)
                        ? std::min(Scalar{1}, Scalar{2} / stepNorm)
                        : Scalar{1};
                    for (int backtrack = 0; backtrack < maxBacktracks; ++backtrack) {
                        Vector v = u;
                        v.axpy(-damping, step);
                        Vector next;
                        if (residual(v, next) && next.infinity_norm() < norm) {
                            u = v;
                            accepted = true;
                            break;
                        }
                        damping *= 0.5;
                    }
                }
                catch (const Dune::FMatrixError&) {
                    // A singular Newton system does not invalidate the
                    // substitution step or establish phase stability.
                }
            }
            if (!accepted) {
                for (int c = 0; c < numComponents; ++c) {
                    u[c] -= limitLogStep_(r[c]);
                }
            }
        }
        return false;
    }

    // The fixed inputs of an envelope trace: the feed state with both phases
    // at z, z itself, and the Wilson numerators Kp_i(T).
    struct EnvelopeTrace
    {
        FluidState feed;
        CompVec z;
        CompVec Kp;
    };

    // A converged point of the trace: q = ln p, the residual F there, and
    // the trial amounts Y of the largest residual, with sum_i Y_i = exp(F).
    struct TracePoint
    {
        Scalar lnp;
        Scalar f;
        CompVec Y;
    };

    // A certified boundary of the traced envelope, and its kind.
    struct EnvelopeBoundary
    {
        SaturationPoint point;
        bool bubble;
    };

    // The phase whose EOS root has the lower molar Gibbs energy for z, from
    // the sign of sum_i z_i ln(phi_i^L / phi_i^V).
    static std::optional<unsigned> lowerGibbsPhase_(const FluidState& fs, const CompVec& z)
    {
        ParameterCache cache(fs.eosRegionIndex());
        cache.updatePhase(fs, oilPhaseIdx);
        cache.updatePhase(fs, gasPhaseIdx);
        Scalar gibbsDifference = 0.0;
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] > 0.0) {
                gibbsDifference += z[c] * std::log(
                    FluidSystem::fugacityCoefficient(fs, cache, oilPhaseIdx, c)
                    / FluidSystem::fugacityCoefficient(fs, cache, gasPhaseIdx, c));
            }
        }
        if (!std::isfinite(gibbsDifference)) {
            return std::nullopt;
        }
        return gibbsDifference < 0.0 ? oilPhaseIdx : gasPhaseIdx;
    }

    /*!
     * \brief Evaluate the residual of the envelope trace at \f$q=\ln p\f$.
     *
     * The feed takes the EOS root of lower Gibbs energy. Both liquid-like and
     * vapour-like stationary trials are solved from the continued amounts
     * \p Y and from fresh Wilson estimates. Among nontrivial trials, the
     * residual is the largest converged value
     * \f[
     *     F(q)=\max_k\ln\!\left(\sum_iY_i^{(k)}(q)\right).
     * \f]
     * A positive value proves that the pressure lies inside the two-phase
     * interval. A residual \f$F\leq0\f$ is only returned when both trial
     * phases converged from at least one start.
     */
    static std::optional<TracePoint> envelopeResidual_(const EnvelopeTrace& trace,
                                                       const Scalar lnp,
                                                       const CompVec& Y)
    {
        const auto& z = trace.z;
        const Scalar p = std::exp(lnp);
        if (!positiveFinite_(p)) {
            return std::nullopt;
        }
        auto fs = trace.feed;
        setPressure_(fs, p);
        const auto knownPhase = lowerGibbsPhase_(fs, z);
        if (!knownPhase) {
            return std::nullopt;
        }
        Scalar best = -std::numeric_limits<Scalar>::infinity();
        CompVec bestY{};
        bool complete = true;
        for (const unsigned trialPhase : {oilPhaseIdx, gasPhaseIdx}) {
            bool converged = false;
            for (const bool wilsonStart : {false, true}) {
                CompVec candidate = Y;
                if (wilsonStart) {
                    candidate = trialAmounts_(wilsonK_(trace.Kp, p), z, trialPhase == gasPhaseIdx);
                }
                Scalar sum{};
                if (!stationaryTrial_(fs, z, *knownPhase, trialPhase, candidate, sum)) {
                    continue;
                }
                converged = true;
                // The trivial zero is not a sign for root bracketing.
                if (compositionDistance_(normalized_(candidate), z) > distinctCompositionDistance_
                    && std::log(sum) > best) {
                    best = std::log(sum);
                    bestY = candidate;
                }
            }
            complete = complete && converged;
        }
        if (!std::isfinite(best) || (best <= 0.0 && !complete)) {
            return std::nullopt;
        }
        return TracePoint{lnp, best, bestY};
    }

    /*!
     * \brief Certify the end of an envelope trace as a boundary of z.
     *
     * The trial is classified from its enrichment relative to Wilson
     * volatility,
     * \f[
     *     D=\sum_i(w_i-z_i)\ln K_i^W.
     * \f]
     * \f$D>0\f$ denotes a vapour-like incipient phase (bubble point), while
     * \f$D<0\f$ denotes a liquid-like incipient phase (dew point). Fugacity
     * equality on the liquid and vapour roots this implies, physical EOS
     * roots, and known-phase stability are checked before returning the
     * boundary. The roots are not required to be distinct: they coincide at
     * a critical endpoint, which is one of the boundaries the trace exists to
     * reach.
     */
    static std::optional<EnvelopeBoundary> certifyEnvelopeBoundary_(const EnvelopeTrace& trace,
                                                                    const TracePoint& end)
    {
        const auto& z = trace.z;
        const Scalar p = std::exp(end.lnp);
        const CompVec K = wilsonK_(trace.Kp, p);
        CompVec w = end.Y;
        for (int c = 0; c < numComponents; ++c) {
            w[c] /= std::exp(end.f);
        }
        const auto vapourLike = isVapourLike_(w, z, K);
        if (!vapourLike) {
            return std::nullopt;
        }
        const bool bubble = *vapourLike;
        const unsigned knownPhase = bubble ? oilPhaseIdx : gasPhaseIdx;
        const unsigned trialPhase = bubble ? gasPhaseIdx : oilPhaseIdx;
        auto fs = trace.feed;
        setPressure_(fs, p);
        for (int c = 0; c < numComponents; ++c) {
            fs.setMoleFraction(knownPhase, c, z[c]);
            fs.setMoleFraction(trialPhase, c, w[c]);
        }
        ParameterCache cache(fs.eosRegionIndex());
        cache.updatePhase(fs, oilPhaseIdx);
        cache.updatePhase(fs, gasPhaseIdx);
        if (!physicalRoots_(cache.molarVolume(oilPhaseIdx), cache.molarVolume(gasPhaseIdx))) {
            return std::nullopt;
        }
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] > 0.0) {
                const Scalar a = z[c] * FluidSystem::fugacityCoefficient(fs, cache, knownPhase, c);
                const Scalar b = w[c] * FluidSystem::fugacityCoefficient(fs, cache, trialPhase, c);
                if (!positiveFinite_(a) || !positiveFinite_(b)
                    || std::abs(std::log(a / b)) > stabilityTolerance_) {
                    return std::nullopt;
                }
            }
        }
        if (knownPhaseStability_(fs, z, knownPhase, K, bubble) != Stability::Stable) {
            return std::nullopt;
        }
        return EnvelopeBoundary{SaturationPoint{p, w}, bubble};
    }

    // A fixed-pressure trial can fail over a finite interval even though the
    // stationary branch converges on both sides. Probe past it from the last
    // inside point and return the first converged residual. Twenty probes
    // 0.1 apart bound the skipped interval to two units in ln(p), a pressure
    // ratio of exp(2).
    static std::optional<TracePoint> probePastGap_(const EnvelopeTrace& trace,
                                                   const TracePoint& inside,
                                                   const Scalar dir)
    {
        constexpr Scalar gapProbeSpacing = 0.1;
        constexpr int maxGapProbes = 20;
        for (int probe = 1; probe <= maxGapProbes; ++probe) {
            if (auto point = envelopeResidual_(trace, inside.lnp + dir * gapProbeSpacing * probe,
                                               inside.Y)) {
                return point;
            }
        }
        return std::nullopt;
    }

    // The residual at the given fraction of a bracket, started from trial
    // amounts interpolated in log space, which keeps them positive.
    static std::optional<TracePoint> bracketResidual_(const EnvelopeTrace& trace,
                                                      const TracePoint& inside,
                                                      const TracePoint& outside,
                                                      const Scalar fraction)
    {
        CompVec Y{};
        for (int c = 0; c < numComponents; ++c) {
            if (trace.z[c] > 0.0) {
                Y[c] = std::exp((1.0 - fraction) * std::log(inside.Y[c])
                               + fraction * std::log(outside.Y[c]));
            }
        }
        return envelopeResidual_(trace, inside.lnp + fraction * (outside.lnp - inside.lnp), Y);
    }

    /*!
     * \brief Contract a bracket of the trace residual onto \f$F=0\f$.
     *
     * A safeguarded secant step keeps every trial between 10 and 90 % of the
     * bracket, so even a flat residual contracts it. One failed fixed-pressure
     * solve does not invalidate the two converged ends: progressively finer
     * dyadic points are tried instead, 15 in all, down to 1/16 of the
     * bracket. A gap-recovered bracket can span pressures where no
     * continuation composition was found, so interpolated amounts are only a
     * starting guess for each trial.
     *
     * \return the first point within the pressure and residual tolerances.
     */
    static std::optional<TracePoint> refineBracket_(const EnvelopeTrace& trace,
                                                    TracePoint inside,
                                                    TracePoint outside)
    {
        constexpr Scalar minSecantFraction = 0.1;
        constexpr Scalar maxSecantFraction = 0.9;
        constexpr int maxAlternateLevels = 4;
        constexpr int maxBoundarySteps = 80;
        for (int iter = 0; iter < maxBoundarySteps; ++iter) {
            const Scalar secant = std::clamp(inside.f / (inside.f - outside.f),
                                             minSecantFraction, maxSecantFraction);
            auto mid = bracketResidual_(trace, inside, outside, secant);
            for (int level = 1; !mid && level <= maxAlternateLevels; ++level) {
                for (int numerator = 1; !mid && numerator < (1 << level); numerator += 2) {
                    mid = bracketResidual_(trace, inside, outside,
                                           std::ldexp(static_cast<Scalar>(numerator), -level));
                }
            }
            if (!mid) {
                return std::nullopt;
            }
            if (std::abs(outside.lnp - inside.lnp) < boundaryPressureTolerance_
                && std::abs(mid->f) < boundaryResidualTolerance_) {
                return mid;
            }
            if (mid->f > 0.0) {
                inside = *mid;
            }
            else {
                outside = *mid;
            }
        }
        return std::nullopt;
    }

    /*!
     * \brief Follow a connected two-phase interval from one known boundary to
     *        the other.
     *
     * Starting a small distance inside the seed boundary, the trace walks in
     * \f$q=\ln p\f$, carries the trial amounts between pressures, and grows
     * the step until envelopeResidual_() brackets the other boundary with
     * \f$F\leq0\f$. refineBracket_() then solves \f$F=0\f$. If the walk
     * stalls, probePastGap_() looks for the next evaluable point while
     * keeping the last inside point.
     *
     * A nontrivial branch need not change sign before it ends. Where the
     * interval closes at a critical point the incipient phase merges with the
     * known one and the trial ceases to exist, so no step ever lands outside.
     * The walk then contracts onto the boundary instead of bracketing it, and
     * a residual already within tolerance is certified where it stands.
     *
     * From a lower dew seed the trace walks upward: an upper dew point is
     * returned, whereas a bubble boundary confirms that the seed was the only
     * dew point. From a bubble seed it walks downward and accepts only a dew
     * boundary.
     *
     * \param[in] z Composition whose saturation pressure is sought.
     * \param[in] temp Absolute temperature.
     * \param[in] eosRegionIdx Reservoir EOS region of the equation of state.
     * \param[in] seed The known boundary and its equilibrium composition.
     * \param[in] fromBubble Whether the seed is a bubble rather than dew point.
     * \return the dew point with its incipient liquid, if continuation found
     *         and certified one.
     */
    static std::optional<SaturationPoint> traceEnvelope_(const CompVec& z,
                                                         const Scalar temp,
                                                         const unsigned eosRegionIdx,
                                                         const SaturationPoint& seed,
                                                         const bool fromBubble)
    {
        const EnvelopeTrace trace{feedState_(z, temp, eosRegionIdx), z,
                                  wilsonKp_(temp, FluidSystem::eosRegion(eosRegionIdx))};
        // The dew point to report when the trace ends at a certified boundary.
        const auto dewPointAt = [&trace, &seed, fromBubble](const TracePoint& end)
            -> std::optional<SaturationPoint> {
            const auto boundary = certifyEnvelopeBoundary_(trace, end);
            if (!boundary || (boundary->bubble && fromBubble)) {
                return std::nullopt;
            }
            return boundary->bubble ? seed : boundary->point;
        };

        // All steps are in ln(p). A small initial offset helps the first
        // trial remain inside the envelope, and limiting the stride reduces
        // the chance of skipping a narrow boundary as the step doubles.
        constexpr Scalar initialWalkStep = 0.01;
        constexpr Scalar maxWalkStride = 0.1;
        constexpr int maxSeedRefinements = 20;
        // With the 0.1 maximum step, 400 steps can span 40 units in ln(p),
        // including a high-pressure seed and a sub-bar dew point.
        constexpr int maxWalkSteps = 400;
        const Scalar dir = fromBubble ? Scalar{-1} : Scalar{1};
        const Scalar lnpSeed = std::log(seed.pressure);

        // Halve the seed offset until a trial lands inside the envelope.
        Scalar step = initialWalkStep;
        std::optional<TracePoint> entry;
        for (int refine = 0; refine < maxSeedRefinements; ++refine) {
            entry = envelopeResidual_(trace, lnpSeed + dir * step, seed.incipient);
            if (entry && entry->f > boundaryResidualTolerance_) {
                break;
            }
            entry.reset();
            step *= 0.5;
        }
        if (!entry) {
            return std::nullopt;
        }

        TracePoint inside = *entry;
        std::optional<TracePoint> outside;
        for (int iter = 0; iter < maxWalkSteps && !outside; ++iter) {
            auto next = envelopeResidual_(trace, inside.lnp + dir * step, inside.Y);
            if (!next) {
                step *= 0.5;
                if (step >= boundaryPressureTolerance_) {
                    continue;
                }
                if (std::abs(inside.f) < boundaryResidualTolerance_) {
                    if (auto point = dewPointAt(inside)) {
                        return point;
                    }
                }
                next = probePastGap_(trace, inside, dir);
                if (!next) {
                    return std::nullopt;
                }
                if (next->f > 0.0) {
                    inside = *next;
                    step = initialWalkStep;
                    continue;
                }
            }
            if (next->f <= 0.0) {
                outside = next;
            }
            else {
                inside = *next;
                step = std::min(maxWalkStride, Scalar{2} * step);
            }
        }
        if (!outside) {
            return std::nullopt;
        }
        const auto end = refineBracket_(trace, inside, *outside);
        return end ? dewPointAt(*end) : std::nullopt;
    }

    // Whether the fixed-pressure substitution converged, and whether every
    // K_i of the result lies within trivialKDistance_ of one.
    struct FixedPressureSolve
    {
        bool converged;
        bool trivial;
    };

    /*!
     * \brief Solve fugacity equality at the pressure of a branch search.
     *
     * Successive substitution solves
     * \f[
     *     K_i^{n+1}=\frac{\phi_i^L(z)}{\phi_i^V(y^n)}
     *         \quad\hbox{(bubble)},
     *     \qquad
     *     K_i^{n+1}=\frac{\phi_i^L(x^n)}{\phi_i^V(z)}
     *         \quad\hbox{(dew)},
     * \f]
     * with \f$y_i^n=K_i^nz_i/S_b\f$ or \f$x_i^n=z_i/(K_i^nS_d)\f$, and
     * extrapolates every accelerationInterval_ passes. A slowly contracting
     * substitution is completed by stationaryTrial_() at the same pressure.
     *
     * \param[in] feed State at the search pressure with the known phase at \p z.
     * \param[in] z Composition of the known phase.
     * \param[in] bubble Whether the known phase is the liquid.
     * \param[in,out] K Starting ratios in, the last iterate out.
     * \return the convergence of K, or no value after a non-finite iterate.
     */
    static std::optional<FixedPressureSolve> solveAtPressure_(const FluidState& feed,
                                                              const CompVec& z,
                                                              const bool bubble,
                                                              CompVec& K)
    {
        constexpr int maxSubstitutionIterations = 500;
        const auto knownPhaseIdx = bubble ? oilPhaseIdx : gasPhaseIdx;
        const auto incipientPhaseIdx = bubble ? gasPhaseIdx : oilPhaseIdx;

        auto fs = feed;
        ParameterCache paramCache(fs.eosRegionIndex());
        CompVec phiKnown;

        bool trivial = false;
        bool converged = false;
        // The previous change of ln K, for the dominant-eigenvalue
        // extrapolation below.
        CompVec dPrev{};
        for (int inner = 0; inner < maxSubstitutionIterations; ++inner) {
            if (!std::ranges::all_of(K, positiveFinite_)) {
                return std::nullopt;
            }
            const CompVec incipient = trialAmounts_(K, z, bubble);
            const Scalar sum = std::accumulate(incipient.begin(), incipient.end(), Scalar{0});
            if (!positiveFinite_(sum)) {
                return std::nullopt;
            }
            for (int c = 0; c < numComponents; ++c) {
                fs.setMoleFraction(incipientPhaseIdx, c, incipient[c] / sum);
            }

            // The known phase is fixed throughout the substitution at this pressure.
            if (inner == 0) {
                paramCache.updatePhase(fs, knownPhaseIdx);
                for (int c = 0; c < numComponents; ++c) {
                    phiKnown[c] = FluidSystem::fugacityCoefficient(
                        fs, paramCache, knownPhaseIdx, c);
                }
            }
            const int unchanged = inner == 0
                ? ParameterCache::None : ParameterCache::Temperature | ParameterCache::Pressure;
            paramCache.updatePhase(fs, incipientPhaseIdx, unchanged);

            Scalar change = 0.0;
            trivial = true;
            CompVec d;
            for (int c = 0; c < numComponents; ++c) {
                const Scalar phiIncipient = FluidSystem::fugacityCoefficient(
                    fs, paramCache, incipientPhaseIdx, c);
                const Scalar newK = bubble ? phiKnown[c] / phiIncipient
                                          : phiIncipient / phiKnown[c];
                if (!positiveFinite_(newK)) {
                    return std::nullopt;
                }
                // Relative to the magnitude of K: an absolute measure is
                // unreachable for the large K of a light component.
                change = std::max(change, std::abs(newK - K[c]) /
                                          std::max(Scalar{1}, std::abs(newK)));
                trivial = trivial && (std::abs(newK - 1.0) < trivialKDistance_);
                d[c] = std::log(newK) - std::log(K[c]);
                K[c] = newK;
            }
            if (change < nonlinearTolerance_) {
                converged = true;
                break;
            }

            if (inner % accelerationInterval_ == accelerationInterval_ - 1) {
                accelerate_(K, d, dPrev);
            }
            dPrev = d;
        }
        if (converged) {
            return FixedPressureSolve{true, trivial};
        }

        CompVec candidate = trialAmounts_(K, z, bubble);
        Scalar candidateSum{};
        if (!stationaryTrial_(fs, z, knownPhaseIdx, incipientPhaseIdx, candidate, candidateSum)) {
            return FixedPressureSolve{false, trivial};
        }
        for (int c = 0; c < numComponents; ++c) {
            fs.setMoleFraction(incipientPhaseIdx, c, candidate[c] / candidateSum);
        }
        paramCache.updatePhase(fs, incipientPhaseIdx);
        trivial = true;
        for (int c = 0; c < numComponents; ++c) {
            const Scalar phiIncipient = FluidSystem::fugacityCoefficient(
                fs, paramCache, incipientPhaseIdx, c);
            const Scalar newK = bubble ? phiKnown[c] / phiIncipient
                                      : phiIncipient / phiKnown[c];
            if (!positiveFinite_(newK)) {
                return std::nullopt;
            }
            trivial = trivial && (std::abs(newK - 1.0) < trivialKDistance_);
            K[c] = newK;
        }
        return FixedPressureSolve{true, trivial};
    }

    /*!
     * \brief The pressure iteration of a branch search, in \f$q=\ln p\f$.
     *
     * It keeps the latest trials on either side of the boundary, where
     * \f$F=\ln S\f$ is positive inside the two-phase region. A trivial or
     * rejected trial is outside without a usable \f$F\f$. Within a bracket
     * whose ends both carry \f$F\f$ the next pressure follows the Illinois
     * regula-falsi formula
     * \f[
     *     q_{n+1}=q_{out}-F_{out}
     *       \frac{q_{in}-q_{out}}{F_{in}-F_{out}}.
     * \f]
     * Before that it uses a secant through the previous trial while the slope
     * has the sign the branch implies, and otherwise the fixed-point step
     * \f$q_{n+1}=q_n\mathbin{\pm}F_n\f$. Steps are capped at a factor of two in
     * pressure and kept inside the bracket.
     */
    class PressureSearch
    {
    public:
        explicit PressureSearch(const bool fromAbove)
            : fromAbove_(fromAbove)
        {}

        void markInside(const Scalar p, const Scalar f)
        {
            // Illinois: replacing the same end twice in a row halves the
            // value kept at the other end, so regula falsi cannot stall
            // against it.
            if (haveIn_ && lastSide_ > 0 && haveFOut_) {
                fOut_ *= 0.5;
            }
            pIn_ = p;
            fIn_ = f;
            haveIn_ = true;
            lastSide_ = 1;
        }

        void markOutside(const Scalar p, const Scalar f)
        {
            if (haveOut_ && haveFOut_ && lastSide_ < 0 && haveIn_) {
                fIn_ *= 0.5;
            }
            pOut_ = p;
            fOut_ = f;
            haveOut_ = true;
            haveFOut_ = true;
            lastSide_ = -1;
        }

        // A trivial or rejected trial moves the outside end without a residual.
        void markOutside(const Scalar p)
        {
            pOut_ = p;
            haveOut_ = true;
            haveFOut_ = false;
            lastSide_ = 0;
        }

        // After a trial that marked p outside without a residual: bisect the
        // bracket if there is one, otherwise continue the scan.
        Scalar bisectOrScan(const Scalar p) const
        {
            return haveIn_ ? std::sqrt(pOut_ * pIn_)
                           : p * (fromAbove_ ? scanStep_ : Scalar{1} / scanStep_);
        }

        // The fixed-point step p S towards the root that K ~ 1/p implies.
        Scalar fixedPointStep(const Scalar p, const Scalar f) const
        {
            const Scalar lnp = std::log(p);
            return limited_(p, lnp, lnp + (fromAbove_ ? f : -f));
        }

        // The next pressure after a classified trial (p, f).
        Scalar next(const Scalar p, const Scalar f)
        {
            const Scalar lnp = std::log(p);
            Scalar lnpNext{};
            if (!regulaFalsi_(lnpNext) && !secant_(lnp, f, lnpNext)) {
                lnpNext = lnp + (fromAbove_ ? f : -f);
            }
            lnpPrev_ = lnp;
            fPrev_ = f;
            havePrev_ = true;
            return limited_(p, lnp, lnpNext);
        }

    private:
        // This scan step can skip a narrow envelope; dewPressure() tries
        // continuation from another boundary if the scan fails.
        static constexpr Scalar scanStep_ = 0.9;

        bool regulaFalsi_(Scalar& lnpNext) const
        {
            if (!haveIn_ || !haveOut_ || !haveFOut_ || fIn_ == fOut_) {
                return false;
            }
            const Scalar lnpIn = std::log(pIn_);
            const Scalar lnpOut = std::log(pOut_);
            lnpNext = lnpOut - fOut_ * (lnpIn - lnpOut) / (fIn_ - fOut_);
            return true;
        }

        // S grows towards the root: as pressure falls from above, or rises
        // from below. Only a slope of that sign gives a secant step.
        bool secant_(const Scalar lnp, const Scalar f, Scalar& lnpNext) const
        {
            if (!havePrev_ || lnp == lnpPrev_) {
                return false;
            }
            const Scalar slope = (f - fPrev_) / (lnp - lnpPrev_);
            const bool slopeOk = fromAbove_ ? (slope < -nonlinearTolerance_)
                                            : (slope > nonlinearTolerance_);
            if (slopeOk) {
                lnpNext = lnp - f / slope;
            }
            return slopeOk;
        }

        // Limit the step from lnp to a factor of two, then move a proposal
        // outside the bracket back inside it without changing either end.
        // The limit alone cannot prevent skipping an unbracketed narrow
        // envelope.
        Scalar limited_(const Scalar p, const Scalar lnp, const Scalar lnpNext) const
        {
            Scalar pNext = std::exp(lnp + limitLogStep_(lnpNext - lnp));
            if (haveIn_ && haveOut_) {
                const Scalar lo = std::min(pIn_, pOut_);
                const Scalar hi = std::max(pIn_, pOut_);
                if (!(pNext > lo && pNext < hi)) {
                    pNext = std::sqrt(lo * hi);
                }
            }
            else if (haveOut_ && ((fromAbove_ && pNext >= pOut_) ||
                                  (!fromAbove_ && pNext <= pOut_)))
            {
                pNext = std::sqrt(p * pOut_);
            }
            return pNext;
        }

        bool fromAbove_;
        // The latest inside trial, where F > 0.
        bool haveIn_ = false;
        Scalar pIn_{};
        Scalar fIn_{};
        // The latest outside trial. It carries F only after a nontrivial
        // converged trial.
        bool haveOut_ = false;
        bool haveFOut_ = false;
        Scalar pOut_{};
        Scalar fOut_{};
        // The end the latest valued trial replaced: 1 inside, -1 outside.
        int lastSide_ = 0;
        // The previous classified trial, for the secant step.
        bool havePrev_ = false;
        Scalar lnpPrev_{};
        Scalar fPrev_{};
    };

    /*!
     * \brief Whether a converged \f$S=1\f$ state of a branch search is a root
     *        of the searched branch.
     *
     * Fugacity equality also admits stationary points inside the two-phase
     * region, including nearly identical compositions on different EOS roots,
     * and a direct dew iteration can converge to the bubble boundary of z
     * (and vice versa). The incipient composition \p w therefore qualifies
     * only when it differs from z or the EOS roots are distinct, and when it
     * lies on the searched branch's side of the Wilson volatility direction.
     * Without a decisive direction only distinct roots, a pure-fluid or
     * azeotropic boundary, qualify. The caller still checks that the known
     * phase is stable.
     */
    static bool isBranchRoot_(const CompVec& z,
                              const CompVec& w,
                              const CompVec& wilsonK,
                              const bool bubble,
                              const bool rootsDistinct)
    {
        const auto vapourLike = isVapourLike_(w, z, wilsonK);
        const bool branchMatches = vapourLike ? *vapourLike == bubble : rootsDistinct;
        const bool distinct = compositionDistance_(w, z) > distinctCompositionDistance_
            || rootsDistinct;
        return distinct && branchMatches;
    }

    /*!
     * \brief Search one bubble- or dew-pressure branch.
     *
     * Wilson's \f$K_i^W=Kp_i/p\f$ supplies a pressure at which its saturation
     * sum is one:
     * \f[
     *     p_0^b=\sum_i z_iKp_i,
     *     \qquad
     *     p_0^d=\left(\sum_i\frac{z_i}{Kp_i}\right)^{-1}.
     * \f]
     * Bubble and upper-dew searches move down from the high-pressure estimate;
     * the lower-dew search moves upward from \f$p_0^d\f$.
     *
     * At each pressure solveAtPressure_() solves fugacity equality. Once it
     * converges, \f$F=\ln S\f$ classifies the pressure and drives the
     * PressureSearch: \f$F>0\f$ is inside the two-phase region and \f$F<0\f$
     * is outside. A converged \f$S=1\f$ state is returned only after rejecting
     * the trivial \f$K=1\f$ solution, confirming from
     * \f$D=\sum_i(w_i-z_i)\ln K_i^W\f$ that the incipient phase belongs to
     * the branch being searched rather than to the opposite boundary of the
     * same envelope, and certifying known-phase stability.
     *
     * A finite scan can miss a narrow phase interval, so exhausting the search
     * returns no point and never claims that the branch has no root.
     *
     * \param[in] z Known liquid composition for bubble mode, or known vapour
     *              composition for either dew mode.
     * \param[in] temp Absolute temperature.
     * \param[in] eosRegionIdx Reservoir EOS region of the equation of state.
     * \param[in] mode Branch and scan direction.
     * \return the certified boundary with the equilibrium composition of its
     *         incipient phase, if the search found one.
     */
    static std::optional<SaturationPoint> solve_(const CompVec& z,
                                                 const Scalar temp,
                                                 const unsigned eosRegionIdx,
                                                 const Mode mode)
    {
        if (!positiveFinite_(temp)) {
            return std::nullopt;
        }
        const CompVec wilsonKp = wilsonKp_(temp, FluidSystem::eosRegion(eosRegionIdx));
        const bool bubble = (mode == Mode::Bubble);
        // The bubble point and the retrograde dew point are approached from
        // the high-pressure side, the lower dew point from the low-pressure side.
        const bool fromAbove = (mode != Mode::DewLower);

        // Wilson K scales as 1/p, so its saturation sum supplies the initial
        // pressure. The upper dew search starts from the same high estimate as
        // the bubble search.
        Scalar p = 0.0;
        if (mode == Mode::DewLower) {
            for (int c = 0; c < numComponents; ++c) {
                p += z[c] / wilsonKp[c];
            }
            p = 1.0 / p;
        }
        else {
            for (int c = 0; c < numComponents; ++c) {
                p += z[c] * wilsonKp[c];
            }
        }

        CompVec K = wilsonK_(wilsonKp, p);
        auto fs = feedState_(z, temp, eosRegionIdx);
        PressureSearch search(fromAbove);
        constexpr int maxPressureIterations = 200;
        for (int outer = 0; outer < maxPressureIterations; ++outer) {
            if (!positiveFinite_(p)) {
                return std::nullopt;
            }
            setPressure_(fs, p);
            const auto solved = solveAtPressure_(fs, z, bubble, K);
            if (!solved) {
                return std::nullopt;
            }
            const bool rootsDistinct = solved->converged && rootsDistinctAtComposition_(fs, z);

            // The looser triviality tolerance can be met before K converges.
            // Only a converged trial may update the scan endpoint.
            if (solved->converged && solved->trivial && !rootsDistinct) {
                // No nontrivial trial was found. Advance the scan endpoint;
                // collapse onto one root does not establish phase stability.
                search.markOutside(p);
                p = search.bisectOrScan(p);
                K = wilsonK_(wilsonKp, p);
                continue;
            }

            const CompVec amounts = trialAmounts_(K, z, bubble);
            const Scalar sum = std::accumulate(amounts.begin(), amounts.end(), Scalar{0});
            if (!positiveFinite_(sum)) {
                return std::nullopt;
            }
            // The pressure criterion is only meaningful once the fixed-pressure
            // substitution has actually reached fugacity equality; exhausting
            // the inner loop is a failure, not a solution.
            if (solved->converged && std::abs(sum - 1.0) < boundaryResidualTolerance_) {
                CompVec incipient;
                for (int c = 0; c < numComponents; ++c) {
                    incipient[c] = amounts[c] / sum;
                }
                const CompVec wilsonK = wilsonK_(wilsonKp, p);
                if (isBranchRoot_(z, incipient, wilsonK, bubble, rootsDistinct)) {
                    const unsigned knownPhaseIdx = bubble ? oilPhaseIdx : gasPhaseIdx;
                    switch (knownPhaseStability_(fs, z, knownPhaseIdx, wilsonK, bubble)) {
                    case Stability::Stable:
                        return SaturationPoint{p, incipient};
                    case Stability::Indeterminate:
                        return std::nullopt;
                    case Stability::Unstable:
                        break;
                    }
                }
                // Reject this stationary point and continue searching.
                search.markOutside(p);
                p = search.bisectOrScan(p);
                K = wilsonK_(wilsonKp, p);
                continue;
            }

            // The incipient amount is the residual of the search: ln(sum) is
            // positive inside the two-phase region and negative outside it,
            // and the root is where it vanishes.
            const Scalar f = std::log(sum);
            if (!solved->converged) {
                // An exhausted substitution classifies nothing. Let the
                // carried-over K keep converging within the bracket.
                p = search.fixedPointStep(p, f);
                continue;
            }
            if (f > 0) {
                search.markInside(p, f);
            }
            else {
                search.markOutside(p, f);
            }
            p = search.next(p, f);
        }

        // Neither a finite scan nor collapse onto a trivial stationary point
        // proves that an upper root is absent.
        return std::nullopt;
    }
};

} // namespace Opm

#endif // OPM_SATURATION_PRESSURE_HPP
