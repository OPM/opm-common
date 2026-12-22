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
 * \brief Tolerances, types and composition helpers shared by the saturation pressure search.
 */
#ifndef OPM_SATURATION_PRESSURE_COMMON_HPP
#define OPM_SATURATION_PRESSURE_COMMON_HPP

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

namespace Opm::SaturationPressureDetail {

enum class BoundaryKind { Bubble, Dew };
enum class ScanDirection { FromAbove, FromBelow };

// Tolerances and scalar helpers.
template <class Scalar>
struct Numerics
{
    // Floor a tolerance at a hundred machine epsilons so that Scalar can meet
    // it. In single precision every tolerance below sits at this floor.
    static constexpr Scalar precisionTolerance(const Scalar minimum)
    {
        return std::max(minimum,
                        Scalar{100} * std::numeric_limits<Scalar>::epsilon());
    }

    static constexpr Scalar nonlinearTolerance = precisionTolerance(Scalar{1.0e-12});
    static constexpr Scalar stabilityTolerance = precisionTolerance(Scalar{1.0e-8});
    static constexpr Scalar boundaryResidualTolerance = precisionTolerance(Scalar{1.0e-10});
    static constexpr Scalar boundaryPressureTolerance = precisionTolerance(Scalar{1.0e-8});
    static constexpr Scalar rootVolumeTolerance = precisionTolerance(Scalar{1.0e-9});
    static constexpr Scalar directionTolerance = precisionTolerance(Scalar{1.0e-6});

    // Minimum L1 distance used to distinguish the incipient composition from
    // the feed; distinct EOS roots provide an independent check.
    static constexpr Scalar distinctCompositionDistance = 1.0e-3;
    // Maximum |ln K_i| of a trivial trial.
    static constexpr Scalar trivialKDistance = 1.0e-5;

    static bool positiveFinite(const Scalar value)
    {
        return std::isnormal(value) && !std::signbit(value);
    }

    // Limit a logarithmic step to a factor-of-two change.
    static constexpr Scalar limitLogStep(const Scalar step)
    {
        return std::clamp(step, -std::numbers::ln2_v<Scalar>, std::numbers::ln2_v<Scalar>);
    }
};

// Types and composition helpers for one fluid system.
template <class Scalar, class FluidSystem>
struct Common
{
    using Numerics = SaturationPressureDetail::Numerics<Scalar>;

    static constexpr int numComponents = FluidSystem::numComponents;
    static constexpr int oilPhaseIdx = FluidSystem::oilPhaseIdx;
    static constexpr int gasPhaseIdx = FluidSystem::gasPhaseIdx;

    using FluidState = CompositionalFluidState<Scalar, FluidSystem>;
    using ParameterCache = typename FluidSystem::template ParameterCache<Scalar>;
    using Vector = Dune::FieldVector<Scalar, numComponents>;
    using Matrix = Dune::FieldMatrix<Scalar, numComponents, numComponents>;
    using CompVec = std::array<Scalar, numComponents>;

    // A certified boundary and the composition of its incipient phase.
    struct SaturationPoint
    {
        BoundaryKind kind;
        Scalar pressure;
        CompVec incipient;
    };

    // A stability trial uses the known EOS root for both phases.
    struct PhaseIndices
    {
        unsigned known;
        unsigned trial;
    };

    static constexpr PhaseIndices phases(const BoundaryKind kind)
    {
        if (kind == BoundaryKind::Bubble) {
            return {.known = oilPhaseIdx, .trial = gasPhaseIdx};
        }
        return {.known = gasPhaseIdx, .trial = oilPhaseIdx};
    }

    enum class Stability { Stable, Unstable, Indeterminate };

    // Rescale a composition to sum to one. The boundary test compares S with
    // one, which a composition summing to 1 + d cannot meet once |d| exceeds
    // the tolerance.
    static CompVec normalized(const CompVec& z)
    {
        return normalized(z, std::accumulate(z.begin(), z.end(), Scalar{0}));
    }

    // Stationary trials already supply the sum of the amounts.
    static CompVec normalized(const CompVec& z, const Scalar sum)
    {
        if (!Numerics::positiveFinite(sum)) {
            return z;
        }

        CompVec out{};
        std::ranges::transform(z, out.begin(),
                               [sum](const Scalar zi) { return zi / sum; });
        return out;
    }

    // A state at temperature temp with both phases at composition z.
    static FluidState feedState(const CompVec& z, const Scalar temp, const unsigned eosRegionIdx)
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

    static void setPressure(FluidState& fs, const Scalar p)
    {
        fs.setPressure(oilPhaseIdx, p);
        fs.setPressure(gasPhaseIdx, p);
    }

    // A positive subnormal ratio still has a finite logarithm.
    static bool validWilsonRatio(const Scalar K)
    {
        return K > 0.0 && std::isfinite(K);
    }

    // Unnormalised amounts K z for a vapour-like trial and z / K for a
    // liquid-like one. Only components in the feed need a usable ratio.
    static std::optional<CompVec> trialAmounts(const CompVec& K, const CompVec& z,
                                               const unsigned trialPhase)
    {
        CompVec Y{};
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] == 0.0) {
                continue;
            }
            if (!validWilsonRatio(K[c])) {
                return std::nullopt;
            }
            Y[c] = trialPhase == gasPhaseIdx ? K[c] * z[c] : z[c] / K[c];
        }
        return Y;
    }

    // Every equilibrium ratio, Y_i / z_i or its inverse, lies within
    // trivialKDistance of one in log terms.
    static bool isTrivial(const CompVec& Y, const CompVec& z)
    {
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] > 0.0 && !(std::abs(std::log(Y[c] / z[c])) < Numerics::trivialKDistance)) {
                return false;
            }
        }
        return true;
    }

    static Scalar compositionDistance(const CompVec& w, const CompVec& z)
    {
        Scalar distance = 0.0;
        for (int c = 0; c < numComponents; ++c) {
            distance += std::abs(w[c] - z[c]);
        }
        return distance;
    }

    // Classify the boundary by the enrichment of w relative to z along the
    // Wilson volatility direction D = sum_i (w_i - z_i) ln K_i. The incipient
    // phase is vapour-like at a bubble point (D > 0) and liquid-like at a dew
    // point (D < 0). Distinct EOS roots can settle a neutral direction,
    // but an invalid ratio for a present component rules out either kind.
    static std::optional<BoundaryKind> boundaryKind(
        const CompVec& w, const CompVec& z, const CompVec& K,
        const std::optional<BoundaryKind> neutralKind = std::nullopt)
    {
        Scalar direction = 0.0;
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] == 0.0) {
                continue;
            }
            if (!validWilsonRatio(K[c])) {
                return std::nullopt;
            }
            direction += (w[c] - z[c]) * std::log(K[c]);
        }
        if (!std::isfinite(direction)) {
            return std::nullopt;
        }
        if (std::abs(direction) < Numerics::directionTolerance) {
            return neutralKind;
        }
        return direction > 0.0 ? BoundaryKind::Bubble : BoundaryKind::Dew;
    }

    // Both molar volumes are finite and clear of the EOS floor, so neither
    // root is pinned to the clamp.
    static bool physicalRoots(const Scalar vmL, const Scalar vmV)
    {
        return Numerics::positiveFinite(vmL) && Numerics::positiveFinite(vmV)
            && std::min(vmL, vmV) > 2.0 * CubicEOS<Scalar, FluidSystem>::minMolarVolume;
    }

    // Whether the EOS has two physical roots at one composition, with molar
    // volumes more than rootVolumeTolerance apart relative to the larger.
    // At a pure-fluid or azeotropic boundary the phase compositions are
    // equal, and distinct roots are the only sign of a nontrivial solution.
    // Both roots are taken at the same composition so that a small
    // composition difference cannot pass for a second root.
    static bool rootsDistinctAtComposition(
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
        return physicalRoots(vmL, vmV)
            && std::abs(vmL - vmV) > Numerics::rootVolumeTolerance * std::max(vmL, vmV);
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
    static CompVec wilsonKp(const Scalar temp, const typename FluidSystem::EosRegion& eosRegion)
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
    static CompVec wilsonK(const CompVec& Kp, const Scalar p)
    {
        CompVec K;
        std::ranges::transform(Kp, K.begin(), [p](const Scalar Kpi) { return Kpi / p; });
        return K;
    }
};

} // namespace Opm::SaturationPressureDetail

#endif // OPM_SATURATION_PRESSURE_COMMON_HPP
