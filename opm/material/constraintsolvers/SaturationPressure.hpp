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

#include <opm/material/constraintsolvers/saturationpressure/Common.hpp>
#include <opm/material/constraintsolvers/saturationpressure/EnvelopeTracer.hpp>
#include <opm/material/constraintsolvers/saturationpressure/PressureSearch.hpp>
#include <opm/material/constraintsolvers/saturationpressure/StationaryTrial.hpp>

#include <algorithm>
#include <cmath>
#include <optional>

namespace Opm {

/*!
 * \brief Computes the saturation pressure of a mixture at a given temperature
 *        from the cubic equation of state.
 *
 * The bubble-point (dew-point) pressure of a liquid (vapour) with composition
 * \f$z\f$ is the pressure where an infinitesimal vapour (liquid) phase is in
 * equilibrium with it. Equilibrium requires equal component fugacities,
 * \f[
 *     x_i\,\phi_i^L(T,p,x) = y_i\,\phi_i^V(T,p,y),
 *     \qquad
 *     K_i = \frac{y_i}{x_i} = \frac{\phi_i^L}{\phi_i^V}.
 * \f]
 * With \f$x=z\f$ at a bubble point and \f$y=z\f$ at a dew point, the incipient
 * mole fractions \f$K_iz_i\f$ or \f$z_i/K_i\f$ must sum to one:
 * \f[
 *     S_b(p) = \sum_i K_i(p)z_i = 1
 *     \quad\hbox{or}\quad
 *     S_d(p) = \sum_i \frac{z_i}{K_i(p)} = 1.
 * \f]
 *
 * The search has four parts:
 * -# solve_() scans one branch in \f$\ln p\f$. At each pressure
 *    StationaryTrial solves fugacity equality for the incipient phase,
 *    and PressureSearch drives \f$F=\ln S\f$ to zero.
 * -# isBranchRoot_() rejects the trivial solution \f$K_i=1\f$ and a root on
 *    the other branch of the same envelope; a stability trial rejects a
 *    root where the known phase is unstable.
 * -# EnvelopeTracer follows a two-phase interval in \f$\ln p\f$ from one
 *    certified boundary to the other.
 * -# dewPoint_() tries the upper (retrograde) dew point first and falls back
 *    on the lower dew point, the bubble point, and tracing the envelope from
 *    either; with the GASWAT input, gasWatDewPoint_() selects the dew point
 *    by a reference pressure.
 *
 * A finite scan can miss a two-phase interval narrower than its step, so a
 * failed search does not establish that no saturation pressure exists. In
 * single precision a near-critical dew search can also return the opposite
 * boundary of the same envelope.
 *
 * Input compositions must contain finite, non-negative mole fractions with a
 * positive total. They are rescaled to sum to one, so they need not do so on
 * entry.
 */
template <class Scalar, class FluidSystem>
class SaturationPressure : private SaturationPressureDetail::Common<Scalar, FluidSystem>
{
    using Base = SaturationPressureDetail::Common<Scalar, FluidSystem>;
    using typename Base::SaturationPoint;
    using typename Base::Stability;
    using Base::numComponents;
    using Base::oilPhaseIdx;
    using Base::gasPhaseIdx;
    using Base::boundaryResidualTolerance;
    using Base::distinctCompositionDistance;
    using Base::positiveFinite;
    using Base::normalized;
    using Base::feedState;
    using Base::setPressure;
    using Base::trialAmounts;
    using Base::isTrivial;
    using Base::compositionDistance;
    using Base::isVapourLike;
    using Base::incipientFitsSlot;
    using Base::rootsDistinctAtComposition;
    using Base::wilsonKp;
    using Base::wilsonK;
    using PressureSearch = SaturationPressureDetail::PressureSearch<Scalar>;
    using Tracer = SaturationPressureDetail::EnvelopeTracer<Scalar, FluidSystem>;
    using Trial = SaturationPressureDetail::StationaryTrial<Scalar, FluidSystem>;

public:
    using CompVec = typename Base::CompVec;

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
        return publish_(solve_(normalized(liquid), temp, eosRegionIdx, Mode::Bubble),
                        press, vapor);
    }

    /// Computes the dew-point pressure of a vapour with composition \p vapor at
    /// temperature \p temp, along with the equilibrium \p liquid composition.
    /// The upper (retrograde) dew point is preferred. If its initial search
    /// fails, trace the envelope from a lower dew point or a bubble point.
    /// Return the lower point only for a pure fluid or when a bubble point
    /// establishes the other boundary of the connected vapour/liquid envelope.
    /// With the GASWAT input, water condenses from the gas as the pressure
    /// rises past its lower dew point, and a dense gas such as CO2 can dissolve
    /// the water again above an upper dew point. The lower dew point is
    /// returned, unless \p referencePressure, the pressure of the single-phase
    /// gas, lies above it: the gas is then above the envelope, and its upper
    /// dew point is returned, or the calculation fails if none is found.
    /// Without the GASWAT input \p referencePressure is not used.
    /// On failure, \p press and \p liquid are both unchanged.
    /// \return whether the calculation converged
    [[nodiscard]] static bool dewPressure(const CompVec& vapor,
                                          const Scalar temp,
                                          const unsigned eosRegionIdx,
                                          Scalar& press,
                                          CompVec& liquid,
                                          const std::optional<Scalar> referencePressure = std::nullopt)
    {
        return publish_(dewPoint_(normalized(vapor), temp, eosRegionIdx, referencePressure),
                        press, liquid);
    }

private:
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
                                                    const unsigned eosRegionIdx,
                                                    const std::optional<Scalar> referencePressure)
    {
        if (FluidSystem::isGasWat()) {
            return gasWatDewPoint_(z, temp, eosRegionIdx, referencePressure);
        }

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
            return Tracer(z, temp, eosRegionIdx).dewPoint(*lower, /*fromBubble=*/false);
        }
        if (bubble) {
            return Tracer(z, temp, eosRegionIdx).dewPoint(*bubble, /*fromBubble=*/true);
        }
        return std::nullopt;
    }

    /// The dew point of dewPressure() with the GASWAT input: the lower dew
    /// point, or the upper one when \p referencePressure lies above the lower.
    static std::optional<SaturationPoint>
    gasWatDewPoint_(const CompVec& z,
                    const Scalar temp,
                    const unsigned eosRegionIdx,
                    const std::optional<Scalar> referencePressure)
    {
        auto lower = solve_(z, temp, eosRegionIdx, Mode::DewLower);
        if (!lower || !referencePressure || !(*referencePressure > lower->pressure)) {
            return lower;
        }

        // Above its lower dew point the gas is single-phase only above an
        // upper one. Search for it from above, or else follow the envelope up
        // from the lower dew point.
        if (auto upper = solve_(z, temp, eosRegionIdx, Mode::DewUpper);
            upper && upper->pressure > lower->pressure) {
            return upper;
        }
        if (auto traced = Tracer(z, temp, eosRegionIdx).dewPoint(*lower, /*fromBubble=*/false);
            traced && traced->pressure > lower->pressure) {
            return traced;
        }
        return std::nullopt;
    }

    // The saturation-pressure branch being searched.  The bubble point and the
    // upper (retrograde) dew point are approached from the high-pressure side,
    // the lower dew point from the low-pressure side.
    enum class Mode { Bubble, DewUpper, DewLower };

    /*!
     * \brief The pressure at which Wilson's \f$K_i^W=Kp_i/p\f$ has a
     *        saturation sum of one:
     * \f[
     *     p_0^b=\sum_i z_iKp_i,
     *     \qquad
     *     p_0^d=\left(\sum_i\frac{z_i}{Kp_i}\right)^{-1}.
     * \f]
     */
    static Scalar wilsonPressure_(const CompVec& z, const CompVec& Kp, const bool dew)
    {
        Scalar p = 0.0;
        if (dew) {
            for (int c = 0; c < numComponents; ++c) {
                p += z[c] / Kp[c];
            }
            return 1.0 / p;
        }
        for (int c = 0; c < numComponents; ++c) {
            p += z[c] * Kp[c];
        }
        return p;
    }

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
     * azeotropic boundary, qualify. With the GASWAT input, \p w must also fit
     * its slot (incipientFitsSlot()). The caller still checks that the known
     * phase is stable.
     */
    static bool isBranchRoot_(const CompVec& z,
                              const CompVec& w,
                              const CompVec& K,
                              const bool bubble,
                              const bool rootsDistinct)
    {
        const auto vapourLike = isVapourLike(w, z, K);
        const bool branchMatches = vapourLike ? *vapourLike == bubble : rootsDistinct;
        const bool distinct = compositionDistance(w, z) > distinctCompositionDistance
            || rootsDistinct;
        return distinct && branchMatches
            && incipientFitsSlot(w, z, /*incipientIsVapour=*/bubble);
    }

    /*!
     * \brief Search one bubble- or dew-pressure branch.
     *
     * Bubble and upper-dew searches move down from wilsonPressure_()'s
     * bubble estimate; the lower-dew search moves upward from its dew
     * estimate.
     *
     * At each pressure Trial::solve() solves fugacity equality for the
     * incipient amounts \f$Y_i\f$, \f$K_iz_i\f$ or \f$z_i/K_i\f$. Once it
     * converges, \f$F=\ln\sum_iY_i\f$ classifies the pressure and drives the
     * PressureSearch: \f$F>0\f$ is inside the two-phase region, \f$F<0\f$ and
     * a trivial trial outside. A state with \f$F=0\f$ is returned once
     * isBranchRoot_() and Trial::knownPhaseStability() accept it.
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
        if (!positiveFinite(temp)) {
            return std::nullopt;
        }
        const CompVec Kp = wilsonKp(temp, FluidSystem::eosRegion(eosRegionIdx));
        const bool bubble = (mode == Mode::Bubble);
        const bool fromAbove = (mode != Mode::DewLower);

        Scalar p = wilsonPressure_(z, Kp, mode == Mode::DewLower);
        const auto knownPhaseIdx = bubble ? oilPhaseIdx : gasPhaseIdx;
        const auto incipientPhaseIdx = bubble ? gasPhaseIdx : oilPhaseIdx;
        // The incipient amounts carry over to the next pressure.
        CompVec Y = trialAmounts(wilsonK(Kp, p), z, bubble);
        auto fs = feedState(z, temp, eosRegionIdx);
        PressureSearch search(fromAbove);
        // A trivial trial and a rejected root are outside without a residual.
        const auto rejectPressure = [&] {
            search.markOutside(p);
            p = search.bisectOrScan(p);
            Y = trialAmounts(wilsonK(Kp, p), z, bubble);
        };
        constexpr int maxPressureIterations = 200;
        for (int outer = 0; outer < maxPressureIterations; ++outer) {
            if (!positiveFinite(p)) {
                return std::nullopt;
            }
            setPressure(fs, p);
            const auto trial = Trial::solve(fs, z, knownPhaseIdx, incipientPhaseIdx, Y,
                                            Trial::maxSubstitutions);
            if (trial.status == Trial::Status::Failed) {
                return std::nullopt;
            }
            Y = trial.Y;
            const bool converged = trial.status == Trial::Status::Converged;
            const bool rootsDistinct = converged && rootsDistinctAtComposition(fs, z);

            if (converged && isTrivial(Y, z) && !rootsDistinct) {
                rejectPressure();
                continue;
            }

            const Scalar sum = trial.sum;
            if (!positiveFinite(sum)) {
                return std::nullopt;
            }
            // S = 1 marks a saturation point only at fugacity equality.
            if (converged && std::abs(sum - 1.0) < boundaryResidualTolerance) {
                CompVec incipient;
                for (int c = 0; c < numComponents; ++c) {
                    incipient[c] = Y[c] / sum;
                }
                const CompVec K = wilsonK(Kp, p);
                if (isBranchRoot_(z, incipient, K, bubble, rootsDistinct)) {
                    switch (Trial::knownPhaseStability(fs, z, knownPhaseIdx, K, bubble)) {
                    case Stability::Stable:
                        return SaturationPoint{p, incipient};
                    case Stability::Indeterminate:
                        return std::nullopt;
                    case Stability::Unstable:
                        break;
                    }
                }
                rejectPressure();
                continue;
            }

            const Scalar f = std::log(sum);
            if (!converged) {
                // An unconverged trial steers the next pressure but leaves the
                // bracket alone.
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
        return std::nullopt;
    }
};

} // namespace Opm

#endif // OPM_SATURATION_PRESSURE_HPP
