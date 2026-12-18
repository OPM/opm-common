// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2022 NORCE.
  Copyright 2022 SINTEF Digital, Mathematics and Cybernetics.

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
 * \copydoc Opm::PTFlash
 */
#ifndef OPM_PT_FLASH_HPP
#define OPM_PT_FLASH_HPP

#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/constraintsolvers/RachfordRice.hpp>
#include <opm/material/fluidmatrixinteractions/NullMaterial.hpp>
#include <opm/material/fluidmatrixinteractions/MaterialTraits.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/common/MathToolbox.hpp>
#include <opm/material/common/Valgrind.hpp>
#include <opm/material/Constants.hpp>
#include <opm/material/eos/CubicEOS.hpp>

#include <opm/common/ErrorMacros.hpp>
#include <opm/common/Exceptions.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>

#include <dune/common/fvector.hh>
#include <dune/common/fmatrix.hh>
#include <dune/common/classname.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>

#include <fmt/format.h>
#include <fmt/ranges.h>

namespace Opm::PTFlashConcepts {

// Inheriting a batch method must not bypass a derived type's per-component
// customization. Only the type named by the alias opts in.
template <class System, class State, class Cache>
concept SupportsBatchFugacity =
    std::same_as<System, typename System::BatchFugacitySystem>
    && requires (State& state, const Cache& cache, const unsigned phaseIdx,
                 std::array<typename State::ValueType, System::numComponents>& coefficients) {
        System::fugacityCoefficients(state, cache, phaseIdx, coefficients);
    };

template <class State, class Composition>
concept SupportsBatchComposition =
    std::same_as<State, typename State::BatchCompositionState>
    && requires (State& state, const unsigned phaseIdx, const Composition& composition) {
        state.setMoleFractions(phaseIdx, composition);
    };

} // namespace Opm::PTFlashConcepts

namespace Opm {

/*!
 * \brief Determines the phase compositions, pressures and saturations
 *        given the total mass of all components for the chiwoms problem.
 *
 */
template <class Scalar, class FluidSystem, bool isThermal = false>
class PTFlash
{
    static constexpr int numPhases = FluidSystem::numPhases;
    static constexpr int numComponents = FluidSystem::numComponents;
    enum { oilPhaseIdx = FluidSystem::oilPhaseIdx};
    enum { gasPhaseIdx = FluidSystem::gasPhaseIdx};
    enum { waterPhaseIdx = FluidSystem::waterPhaseIdx};
    static constexpr int numMiscibleComponents = FluidSystem::numMiscibleComponents;
    static constexpr int numMisciblePhases = FluidSystem::numMisciblePhases; //oil, gas
    static constexpr int numEq = numMisciblePhases + numMisciblePhases * numMiscibleComponents;


    // Tangent-plane distance below which a trial phase does not split off.
    // Close to a critical point an unstable feed lowers it by as little as
    // 1e-7 well inside the two-phase region.
    static constexpr Scalar stabilityTolerance = 1e-8;
    // Successive substitution has converged, or has collapsed onto the
    // trivial solution with all equilibrium ratios at one.
    static constexpr Scalar substitutionTolerance = 1e-10;
    static constexpr Scalar trivialSolutionTolerance = 1e-5;

public:
    /*!
     * \brief Calculates the fluid state from the global mole fractions of the components and the phase pressures
     *
     * The flash uses the component properties and the equation of state of
     * the state's EOS region.
     */
    template <class FluidState>
    static bool solve(FluidState& fluid_state,
                      PTFlashMethod twoPhaseMethod,
                      Scalar flash_tolerance,
                      int verbosity = 0)
    {
        using ScalarFluidState = CompositionalFluidState<Scalar, FluidSystem>;
        // Solve on a value-only copy; derivatives are reconstructed on the
        // caller's state after the scalar flash has converged.
        ScalarFluidState scalar_state;
        scalar_state.setEosRegionIndex(fluid_state.eosRegionIndex());

        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            scalar_state.setKvalue(compIdx, Opm::getValue(fluid_state.K(compIdx)));
            scalar_state.setMoleFraction(compIdx, Opm::getValue(fluid_state.moleFraction(compIdx)));
        }

        scalar_state.setLvalue(Opm::getValue(fluid_state.L()));
        scalar_state.setPressure(FluidSystem::oilPhaseIdx,
                                 Opm::getValue(fluid_state.pressure(FluidSystem::oilPhaseIdx)));
        scalar_state.setPressure(FluidSystem::gasPhaseIdx,
                                 Opm::getValue(fluid_state.pressure(FluidSystem::gasPhaseIdx)));

        scalar_state.setTemperature(Opm::getValue(fluid_state.temperature(0)));

        const auto [is_single_phase, newton_jacobian]
            = flashScalar_(scalar_state, twoPhaseMethod, flash_tolerance, verbosity);

        updateDerivatives_(scalar_state, fluid_state, is_single_phase, newton_jacobian);

        return is_single_phase;
    } //end solve

    /*!
     * \brief Calculates the chemical equilibrium from the component
     *        fugacities in a phase.
     *
     * This is a convenience method which assumes that the capillary pressure is
     * zero...
     */
    template <class FluidState, class ComponentVector>
    static void solve(FluidState& fluid_state,
                      const ComponentVector& globalMolarities,
                      Scalar tolerance = 0.0)
    {
        using MaterialTraits = NullMaterialTraits<Scalar, numPhases>;
        using MaterialLaw = NullMaterial<MaterialTraits>;
        using MaterialLawParams = typename MaterialLaw::Params;

        MaterialLawParams matParams;
        solve<MaterialLaw>(fluid_state, matParams, globalMolarities, tolerance);
    }

    /*!
     * \brief The isothermal flash on a scalar fluid state, without derivatives.
     *
     * The stages are:
     * -# a stability test when the state does not already carry a two-phase
     *    split (\f$L \le 0\f$ or \f$L \ge 1\f$), which either declares the
     *    mixture single-phase or returns starting equilibrium ratios; each
     *    trial phase is evaluated at the pressure of the phase it is tested against;
     * -# for a two-phase mixture, the Rachford-Rice equation for the
     *    starting liquid fraction, then the phase compositions from
     *    equality of fugacities by successive substitution and/or Newton;
     * -# a split whose gas phase has the higher Li pseudo-critical temperature
     *    is relabelled, and solved again when the phase pressures differ;
     * -# a finite negative-flash liquid fraction, or substitution that ends at
     *    a Rachford-Rice endpoint, is labelled single-phase: liquid for
     *    \f$L \ge 1\f$ and vapour for \f$L \le 0\f$;
     * -# a rejected split, or coincident phases from a warm start, triggers a
     *    new stability test from Wilson estimates and at most one retry; and
     * -# for a mixture the stability test finds single-phase, Li's phase label.
     *
     * The state also receives the fugacity coefficients of the phase
     * compositions it returns, which are the feed for a single phase.
     *
     * \return Whether the mixture is single-phase.
     */
    template <typename FluidState>
    static bool flash_solve_scalar(FluidState& fluid_state,
                                   PTFlashMethod twoPhaseMethod,
                                   const Scalar flash_tolerance,
                                   const int verbosity = 0)
    {
        const bool is_single_phase
            = flashScalar_(fluid_state, twoPhaseMethod, flash_tolerance, verbosity)
                  .single_phase;
        // The solve leaves those of its last evaluation, which need not be the result.
        using ParamCache =
            typename FluidSystem::template ParameterCache<typename FluidState::ValueType>;
        ParamCache param_cache(fluid_state.eosRegionIndex());
        for (unsigned phaseIdx = 0; phaseIdx < numMisciblePhases; ++phaseIdx) {
            param_cache.updatePhase(fluid_state, phaseIdx);
            updateFugacityCoefficients_(fluid_state, param_cache, phaseIdx);
        }
        return is_single_phase;
    }

protected:
    static constexpr std::size_t numFlashUnknowns = numMisciblePhases * numMiscibleComponents + 1;
    // x, y and L, then both phase pressures and the temperature.
    using JacobianState = std::array<Scalar, numFlashUnknowns + 3>;

    //! The composition Jacobian dF/d(x, y, L) where newtonComposition_()
    //! converged, and the state it was assembled at.
    struct NewtonJacobian
    {
        Dune::FieldMatrix<Scalar, numFlashUnknowns, numFlashUnknowns> jacobian;
        JacobianState state;
    };

    //! A scalar flash result, with the composition Jacobian when Newton
    //! finished the split.
    struct ScalarFlashResult
    {
        bool single_phase;
        std::optional<NewtonJacobian> newton_jacobian;
    };

    //! flash_solve_scalar(), also returning the composition Jacobian when
    //! Newton finished the split.
    template <typename FluidState>
    static ScalarFlashResult flashScalar_(FluidState& fluid_state,
                                          PTFlashMethod twoPhaseMethod,
                                          const Scalar flash_tolerance,
                                          const int verbosity)
    {
        std::optional<NewtonJacobian> newton_jacobian;
        // States without a physical two-phase fraction require stability
        // analysis. Every completed split is classified below.
        bool is_single_phase = false;
        bool is_negative_flash = false;
        auto L_scalar = fluid_state.L();
        using ScalarVector = Dune::FieldVector<Scalar, numComponents>;
        ScalarVector K_scalar, z_scalar;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            K_scalar[compIdx] = fluid_state.K(compIdx);
            z_scalar[compIdx] = fluid_state.moleFraction(compIdx);
        }

        // Here, a cold start means there is no usable previous two-phase split
        // (L is outside (0, 1)); a warm start reuses previous K and L values.
        const bool is_cold_start = L_scalar <= 0 || L_scalar >= 1;
        if (is_cold_start) {
            if (verbosity >= 1) {
                OpmLog::debug("Perform stability test (L <= 0 or L >= 1)!");
            }
            phaseStabilityTest_(is_single_phase, K_scalar, fluid_state, z_scalar, verbosity);
        }
        if (verbosity >= 1) {
            OpmLog::debug(fmt::format("Inputs after stability test are K = [{}], L = [{}], z = [{}], P = {}, and T = {}",
                                     fmt::join(K_scalar, " "), L_scalar, fmt::join(z_scalar, " "),
                                     fluid_state.pressure(0), fluid_state.temperature(0)));
        }
        // Update the composition if cell is two-phase
        if (!is_single_phase) {
            const auto try_solve_split = [&](const auto& on_failure) {
                newton_jacobian.reset();
                try {
                    L_scalar = RachfordRice::solve(K_scalar, z_scalar, verbosity);
                    newton_jacobian = flash_2ph(z_scalar, twoPhaseMethod, K_scalar, L_scalar,
                                                fluid_state, flash_tolerance, verbosity);
                    keepHeavierPhaseInOilSlot_(z_scalar,
                                               twoPhaseMethod,
                                               K_scalar,
                                               L_scalar,
                                               fluid_state,
                                               flash_tolerance,
                                               verbosity,
                                               newton_jacobian);
                    return true;
                }
                catch (const NumericalProblem& error) {
                    on_failure(error);
                }
                catch (const Dune::FMatrixError& error) {
                    on_failure(error);
                }
                return false;
            };
            const auto classify_negative_flash = [&]() {
                const Scalar liquid_fraction = Opm::getValue(L_scalar);
                is_negative_flash = liquid_fraction <= 0. || liquid_fraction >= 1.;
                is_single_phase = is_negative_flash;
                if (is_negative_flash) {
                    L_scalar = liquid_fraction <= 0. ? 0. : 1.;
                }
            };

            // Rachford Rice equation to get initial L for composition solver
            const bool split_succeeded = try_solve_split([&](const auto& error) {
                if (verbosity >= 1) {
                    OpmLog::debug(fmt::format(
                        "The two-phase flash was rejected ({}); reassessing phase stability.",
                        error.what()));
                }
            });

            // Substitution ends exactly at L = 0 or 1 when it collapses the trial
            // phase. Take this before the classification below clamps L.
            const bool at_endpoint = split_succeeded && (L_scalar == 0 || L_scalar == 1);

            // A finite negative-flash root outside [0, 1] is the single-phase
            // criterion, not a failed composition solve.
            if (split_succeeded) {
                classify_negative_flash();
            }

            const bool phases_coincide = split_succeeded && phasesCoincide_(fluid_state);
            // A cold start follows an instability result; coincident phases
            // contradict it unless the split ended at an exact endpoint.
            if (phases_coincide && is_cold_start && !at_endpoint) {
                OPM_THROW_NOLOG(NumericalProblem,
                                "The two-phase flash converged to coincident phases after "
                                "stability analysis identified an unstable mixture");
            }
            // A warm start must be reassessed from Wilson estimates because its
            // stored K may be a trivial fixed point.
            if (!split_succeeded || (phases_coincide && !is_cold_start)) {
                // A coincident trial has no phase direction to preserve.
                is_negative_flash = false;
                if (phases_coincide && verbosity >= 1) {
                    OpmLog::debug("The two-phase flash converged to coincident phases; "
                                  "reassessing phase stability.");
                }

                // A uniform K vector also represents coincident normalised
                // compositions and can be a trivial fixed point of the
                // stability trials. Restart from Wilson estimates to obtain an
                // independent test.
                for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
                    K_scalar[compIdx] = fluid_state.wilsonK_(compIdx);
                }
                phaseStabilityTest_(is_single_phase, K_scalar, fluid_state, z_scalar, verbosity);
                if (!is_single_phase) {
                    // Stability found a distinct trial phase and returned a
                    // fresh K estimate. Retry the split once from that state.
                    try_solve_split([](const auto& error) {
                        OPM_THROW_NOLOG(
                            NumericalProblem,
                            fmt::format("Two-phase flash retry failed after stability "
                                        "analysis: {}",
                                        error.what()));
                    });
                    const bool retry_at_endpoint = L_scalar == 0 || L_scalar == 1;
                    classify_negative_flash();
                    if (!retry_at_endpoint && phasesCoincide_(fluid_state)) {
                        OPM_THROW_NOLOG(NumericalProblem,
                                        "The two-phase flash retry converged to coincident phases "
                                        "after stability analysis identified an unstable mixture");
                    }
                }
            }
        }
        if (is_single_phase) {
            newton_jacobian.reset();
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fluid_state.setMoleFraction(gasPhaseIdx, compIdx, z_scalar[compIdx]);
                fluid_state.setMoleFraction(oilPhaseIdx, compIdx, z_scalar[compIdx]);
            }
            if (!is_negative_flash) {
                // Cell is one-phase. Use Li's phase labeling method to see if it's liquid or vapor
                L_scalar = li_single_phase_label_(fluid_state, z_scalar, verbosity);
            }
        }
        fluid_state.setLvalue(L_scalar);
        return {is_single_phase, newton_jacobian};
    }

    //! \brief Li's pseudo-critical temperature, the critical temperatures
    //!        weighted by the critical volume each component contributes.
    template <class Composition>
    static Scalar liPseudoCriticalTemperature_(const typename FluidSystem::EosRegion& eosRegion,
                                               const Composition& composition)
    {
        Scalar volume = 0;
        Scalar weightedTemperature = 0;
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            const Scalar share
                = eosRegion.criticalVolume(compIdx) * Opm::getValue(composition(compIdx));
            volume += share;
            weightedTemperature += share * eosRegion.criticalTemperature(compIdx);
        }
        return weightedTemperature / volume;
    }

    /*!
     * \brief Put the liquid-like phase of a two-phase split in the oil slot.
     *
     * Substitution from ratios near one can converge to the split with its
     * phases in the opposite slots. The liquid-like phase is the one with the
     * higher Li pseudo-critical temperature, which also labels single phases.
     * With unequal phase pressures the swapped phases were in equilibrium at
     * each other's pressure, so the split is solved again from them.
     * \p newton_jacobian is cleared when the phases are swapped and replaced by
     * the Jacobian of the solve that follows. Only a two-phase split with
     * distinct phases is relabelled.
     *
     * \throws NumericalProblem when the split solved again is not two-phase
     *         with the liquid-like phase in the oil slot, so the caller can
     *         reassess phase stability.
     */
    template <class FlashFluidState, class ComponentVector>
    static void keepHeavierPhaseInOilSlot_(const ComponentVector& z,
                                           PTFlashMethod method,
                                           ComponentVector& K,
                                           typename FlashFluidState::ValueType& L,
                                           FlashFluidState& fluid_state,
                                           const Scalar flash_tolerance,
                                           int verbosity,
                                           std::optional<NewtonJacobian>& newton_jacobian)
    {
        const auto& eosRegion = FluidSystem::eosRegion(fluid_state.eosRegionIndex());
        const auto phaseTemperature = [&eosRegion, &fluid_state](int phaseIdx) {
            return liPseudoCriticalTemperature_(eosRegion, [&fluid_state, phaseIdx](int compIdx) {
                return fluid_state.moleFraction(phaseIdx, compIdx);
            });
        };
        const auto phasesSwapped = [&phaseTemperature] {
            return phaseTemperature(gasPhaseIdx) > phaseTemperature(oilPhaseIdx);
        };
        if (!(L > 0 && L < 1) || phasesCoincide_(fluid_state) || !phasesSwapped()) {
            return;
        }
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            const auto liquid_mole_fraction = fluid_state.moleFraction(gasPhaseIdx, compIdx);
            fluid_state.setMoleFraction(
                gasPhaseIdx, compIdx, fluid_state.moleFraction(oilPhaseIdx, compIdx));
            fluid_state.setMoleFraction(oilPhaseIdx, compIdx, liquid_mole_fraction);
        }
        L = 1 - L;
        newton_jacobian.reset();
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            const auto liquid_mole_fraction = fluid_state.moleFraction(oilPhaseIdx, compIdx);
            K[compIdx] = liquid_mole_fraction > 0
                ? fluid_state.moleFraction(gasPhaseIdx, compIdx) / liquid_mole_fraction
                : 1.0;
            fluid_state.setKvalue(compIdx, K[compIdx]);
        }
        if (verbosity >= 1) {
            OpmLog::debug(fmt::format("The split converged with its phases swapped; relabelled "
                                      "it to L = {}",
                                      L));
        }
        if (fluid_state.pressure(oilPhaseIdx) == fluid_state.pressure(gasPhaseIdx)) {
            return;
        }
        newton_jacobian = flash_2ph(z, method, K, L, fluid_state, flash_tolerance, verbosity);
        // Newton can return to the swapped split; swapping again would not end.
        if (!(L > 0 && L < 1) || phasesCoincide_(fluid_state) || phasesSwapped()) {
            OPM_THROW_NOLOG(NumericalProblem,
                            "The relabelled split did not stay two-phase with the liquid-like "
                            "phase as oil when solved again at the phase pressures");
        }
    }

    template <class Vector, class FlashFluidState>
    static typename Vector::field_type li_single_phase_label_(const FlashFluidState& fluid_state, const Vector& z, int verbosity)
    {
        const auto& eosRegion = FluidSystem::eosRegion(fluid_state.eosRegionIndex());
        const auto Tc_est = liPseudoCriticalTemperature_(eosRegion,
                                                         [&z](int compIdx) { return z[compIdx]; });

        // Get temperature
        const auto& T = fluid_state.temperature(0);

        // If temperature is below estimated critical temperature --> phase = liquid; else vapor
        typename Vector::field_type L;
        if (T < Tc_est) {
            // Liquid
            L = 1.0;

            // Print
            if (verbosity >= 1) {
                OpmLog::debug(fmt::format("Cell is single-phase, liquid (L = 1.0) due to Li's phase labeling method giving T < Tc_est ({} < {})!",
                                         T, Tc_est));
            }
        }
        else {
            // Vapor
            L = 0.0;

            // Print
            if (verbosity >= 1) {
                OpmLog::debug(fmt::format("Cell is single-phase, vapor (L = 0.0) due to Li's phase labeling method giving T >= Tc_est ({} >= {})!",
                                         T, Tc_est));
            }
        }

        return L;
    }

    /*!
     * \brief Michelsen's stability analysis of the mixture.
     *
     * A vapour-like and a liquid-like trial phase are each grown from the
     * mixture with checkStability_(). The mixture is stable, and so single
     * phase, when neither trial ends with a mole number sum above one. When
     * it is not, the trial compositions give the starting equilibrium ratios
     * \f$K_i = y_i / x_i\f$ for the two-phase flash.
     *
     * \param[out] isStable Whether the mixture stays in one phase.
     * \param[in,out] K Starting ratios in, refined ratios out for a two-phase mixture.
     * \param[in,out] fluid_state The mixture; a stable one gets \f$z\f$ as both phase compositions.
     * \param z The mixture composition.
     * \param verbosity Level of debug logging.
     */
    template <class FlashFluidState, class ComponentVector>
    static void phaseStabilityTest_(bool& isStable, ComponentVector& K, FlashFluidState& fluid_state, const ComponentVector& z, int verbosity)
    {
        bool liquid_trial_is_trivial, vapour_trial_is_trivial;
        ComponentVector liquid_trial_composition, vapour_trial_composition;
        typename FlashFluidState::ValueType liquid_trial_sum, vapour_trial_sum;
        ComponentVector vapour_trial_k = K;
        ComponentVector liquid_trial_k = K;

        // Grow a vapour-like trial from a liquid reference state.
        if (verbosity == 3 || verbosity == 4) {
            OpmLog::debug("Stability test for vapor phase:");
        }
        checkStability_(fluid_state,
                        vapour_trial_is_trivial,
                        vapour_trial_k,
                        vapour_trial_composition,
                        vapour_trial_sum,
                        z,
                        /*is_vapour_trial=*/true,
                        verbosity);
        const bool vapour_trial_finds_no_instability
            = (vapour_trial_sum < (1.0 + stabilityTolerance)) || vapour_trial_is_trivial;

        // Grow a liquid-like trial from a vapour reference state.
        if (verbosity == 3 || verbosity == 4) {
            OpmLog::debug("Stability test for liquid phase:");
        }
        checkStability_(fluid_state,
                        liquid_trial_is_trivial,
                        liquid_trial_k,
                        liquid_trial_composition,
                        liquid_trial_sum,
                        z,
                        /*is_vapour_trial=*/false,
                        verbosity);
        const bool liquid_trial_finds_no_instability
            = (liquid_trial_sum < (1.0 + stabilityTolerance)) || liquid_trial_is_trivial;

        // Neither trial phase found a negative tangent-plane distance.
        isStable = liquid_trial_finds_no_instability && vapour_trial_finds_no_instability;
        if (isStable) {
            // A single phase has the feed composition under either phase label.
            for (int compIdx=0; compIdx<numComponents; ++compIdx){
                fluid_state.setMoleFraction(gasPhaseIdx, compIdx, z[compIdx]);
                fluid_state.setMoleFraction(oilPhaseIdx, compIdx, z[compIdx]);
            }
        }
        // The two stationary trial compositions seed the equilibrium ratios.
        else {
            for (int compIdx = 0; compIdx<numComponents; ++compIdx) {
                if (Opm::getValue(z[compIdx]) > 0.) {
                    K[compIdx]
                        = vapour_trial_composition[compIdx] / liquid_trial_composition[compIdx];
                } else {
                    K[compIdx] = 1.;
                }
            }
        }
    }

    template <class ComponentVector>
    static Scalar trivialSolutionMeasure_(const ComponentVector& equilibrium_ratios)
    {
        Scalar measure = 0.;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            const Scalar equilibrium_ratio = Opm::getValue(equilibrium_ratios[compIdx]);
            if (!(equilibrium_ratio > 0.) || !std::isfinite(equilibrium_ratio)) {
                return std::numeric_limits<Scalar>::infinity();
            }
            const Scalar log_ratio = std::log(equilibrium_ratio);
            measure += log_ratio * log_ratio;
        }
        return measure;
    }

    /*!
     * \brief One trial phase of Michelsen's stability analysis.
     *
     * A trial phase with mole numbers \f$W_i = K_i z_i\f$ (vapour-like) or
     * \f$W_i = z_i / K_i\f$ (liquid-like) is driven to a stationary point of
     * the tangent-plane-distance function by successive substitution,
     *
     * \f[ K_i \leftarrow K_i R_i, \qquad
     *     R_i = \frac{f_i(\mathbf z)}{S f_i(\mathbf W / S)} \text{ (vapour)}, \quad
     *     R_i = \frac{S f_i(\mathbf W / S)}{f_i(\mathbf z)} \text{ (liquid)}, \f]
     *
     * with \f$S = \sum_i W_i\f$. The iteration has converged when
     * \f$\sum_i (R_i - 1)^2\f$ is small. It has collapsed onto the mixture
     * itself, the trivial solution, when \f$\sum_i \ln^2 K_i\f$ is small. At a
     * stationary point the tangent-plane distance of the normalised trial
     * composition is \f$-\ln S\f$, so a trial that ends with \f$S > 1\f$
     * establishes that the mixture is unstable.
     *
     * \param fluid_state The mixture at the pressure and temperature of the flash.
     * \param[out] isTrivial Whether the trial collapsed onto the mixture.
     * \param[in,out] K Starting ratios in, the trial's converged ratios out.
     * \param[out] trial_composition The normalised trial composition.
     * \param[out] trial_sum The mole number sum \f$S\f$ of the trial phase.
     * \param z The mixture composition.
     * \param is_vapour_trial Whether to grow a vapour-like or liquid-like trial.
     * \param verbosity Level of debug logging.
     */
    template <class FlashFluidState, class ComponentVector>
    static void checkStability_(const FlashFluidState& fluid_state,
                                bool& isTrivial,
                                ComponentVector& K,
                                ComponentVector& trial_composition,
                                typename FlashFluidState::ValueType& trial_sum,
                                const ComponentVector& z,
                                bool is_vapour_trial,
                                int verbosity)
    {
        using FlashEval = typename FlashFluidState::ValueType;
        using CubicEOS = typename Opm::CubicEOS<Scalar, FluidSystem>;
        using ParamCache = typename FluidSystem::template ParameterCache<FlashEval>;

        // The trial composition is evaluated on its candidate phase root. The
        // feed composition supplies the reference fugacities on the opposite
        // root: liquid for a vapour-like trial, and vapour for a liquid-like one.
        // This opposite-root choice is an implementation convention, not a
        // consequence of the tangent-plane equations.
        FlashFluidState trial_state = fluid_state;
        FlashFluidState reference_state = fluid_state;
        const int trial_phase_idx
            = is_vapour_trial ? static_cast<int>(gasPhaseIdx) : static_cast<int>(oilPhaseIdx);
        const int reference_phase_idx
            = is_vapour_trial ? static_cast<int>(oilPhaseIdx) : static_cast<int>(gasPhaseIdx);
        // Stability is a property of the mixture at its own pressure. A trial
        // at the other phase pressure would see the feed's fugacities shifted
        // by the pressure ratio, so its collapse onto the feed would end with
        // a mole number sum away from one and look like an instability.
        trial_state.setPressure(trial_phase_idx, fluid_state.pressure(reference_phase_idx));

        // An absent component has no fugacity ratio. Setting its undefined K
        // to one excludes it from both convergence measures below.
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            if (!(Opm::getValue(z[compIdx]) > 0.)) {
                K[compIdx] = 1.;
            }
        }

        // The reference state is the feed: its fugacities do not change while
        // the trial phase grows, so they are evaluated once.
        for (int compIdx=0; compIdx<numComponents; ++compIdx){
            reference_state.setMoleFraction(reference_phase_idx, compIdx, z[compIdx]);
        }
        ParamCache reference_param_cache(fluid_state.eosRegionIndex());
        reference_param_cache.updatePhase(reference_state, reference_phase_idx);
        std::array<FlashEval, numComponents> fugacity_coefficients;
        CubicEOS::computeFugacityCoefficients(
            reference_state, reference_param_cache, reference_phase_idx, fugacity_coefficients);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            reference_state.setFugacityCoefficient(
                reference_phase_idx, compIdx, fugacity_coefficients[compIdx]);
        }

        // Setup output
        if (verbosity >= 3) {
            OpmLog::debug(fmt::format("{:>10}{:>16}{:>16}", "Iteration", "K-Norm", "R-Norm"));
        }

        // Grow the trial phase out of the mixture and find a stationary point
        // of the tangent-plane-distance function.
        constexpr int max_iterations = 20000;
        for (int iteration = 0; iteration < max_iterations; ++iteration) {
            // Mole numbers of the trial phase, then its normalised composition.
            for (int compIdx=0; compIdx<numComponents; ++compIdx){
                trial_composition[compIdx]
                    = is_vapour_trial ? K[compIdx] * z[compIdx] : z[compIdx] / K[compIdx];
            }
            trial_sum = std::accumulate(
                trial_composition.begin(), trial_composition.end(), FlashEval(0.0));
            for (int compIdx=0; compIdx<numComponents; ++compIdx){
                trial_composition[compIdx] /= trial_sum;
                trial_state.setMoleFraction(trial_phase_idx, compIdx, trial_composition[compIdx]);
            }

            ParamCache trial_param_cache(fluid_state.eosRegionIndex());
            trial_param_cache.updatePhase(trial_state, trial_phase_idx);

            // Fugacity coefficients of the trial phase.
            CubicEOS::computeFugacityCoefficients(
                trial_state, trial_param_cache, trial_phase_idx, fugacity_coefficients);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                trial_state.setFugacityCoefficient(
                    trial_phase_idx, compIdx, fugacity_coefficients[compIdx]);
            }

            // The substitution factors R_i of the brief.
            ComponentVector substitution_factor;
            for (int compIdx=0; compIdx<numComponents; ++compIdx){
                if (!(Opm::getValue(z[compIdx]) > 0.)) {
                    substitution_factor[compIdx] = 1.;
                    continue;
                }
                const auto trial_fugacity = trial_state.fugacity(trial_phase_idx, compIdx);
                const auto reference_fugacity
                    = reference_state.fugacity(reference_phase_idx, compIdx);
                substitution_factor[compIdx] = is_vapour_trial
                    ? reference_fugacity / trial_fugacity / trial_sum
                    : trial_fugacity / reference_fugacity * trial_sum;
            }

            for (int compIdx=0; compIdx<numComponents; ++compIdx){
                K[compIdx] *= substitution_factor[compIdx];
            }
            Scalar substitution_residual = 0.0;
            for (int compIdx=0; compIdx<numComponents; ++compIdx){
                if (!(Opm::getValue(z[compIdx]) > 0.)) {
                    continue;
                }
                const auto substitution_error = Opm::getValue(substitution_factor[compIdx]) - 1.0;
                substitution_residual += substitution_error * substitution_error;
            }
            const Scalar trivial_residual = trivialSolutionMeasure_(K);

            // Print iteration info
            if (verbosity >= 3) {
                OpmLog::debug(fmt::format(
                    "{:>10}{:>16}{:>16}", iteration, trivial_residual, substitution_residual));
            }

            // Check convergence
            isTrivial = (trivial_residual < trivialSolutionTolerance);
            if (isTrivial || substitution_residual < substitutionTolerance) {
                return;
            }
            //todo: make sure that no mole fraction is smaller than 1e-8 ?
            //todo: take care of water!
        }
        OPM_THROW_NOLOG(NumericalProblem, " Stability test did not converge");
    }//end checkStability

    /*!
     * \brief The phase compositions from the equilibrium ratios and the
     *        liquid fraction,
     *
     * \f[ x_i = \frac{z_i}{L + (1 - L) K_i}, \qquad y_i = K_i x_i, \f]
     *
     * each renormalised to sum to one.
     */
    template <class FlashFluidState, class ComponentVector>
    static void computeLiquidVapor_(FlashFluidState& fluid_state, typename FlashFluidState::ValueType& L, ComponentVector& K, const ComponentVector& z)
    {
        // Calculate x and y, and normalize
        ComponentVector x;
        ComponentVector y;
        typename FlashFluidState::ValueType sumx=0;
        typename FlashFluidState::ValueType sumy=0;
        for (int compIdx=0; compIdx<numComponents; ++compIdx){
            x[compIdx] = z[compIdx]/(L + (1-L)*K[compIdx]);
            sumx += x[compIdx];
            y[compIdx] = (K[compIdx]*z[compIdx])/(L + (1-L)*K[compIdx]);
            sumy += y[compIdx];
        }
        x /= sumx;
        y /= sumy;

        for (int compIdx=0; compIdx<numComponents; ++compIdx){
            fluid_state.setMoleFraction(oilPhaseIdx, compIdx, x[compIdx]);
            fluid_state.setMoleFraction(gasPhaseIdx, compIdx, y[compIdx]);
        }
    }

    /*!
     * \brief The two-phase compositions by the requested method.
     *
     * \return The composition Jacobian when Newton finished the solve.
     */
    template <class FluidState, class ComponentVector>
    static auto flash_2ph(const ComponentVector& z_scalar,
                          PTFlashMethod flash_2p_method,
                          ComponentVector& K_scalar,
                          typename FluidState::ValueType& L_scalar,
                          FluidState& fluid_state_scalar,
                          const Scalar flash_tolerance,
                          int verbosity = 0) -> std::optional<NewtonJacobian> {
        if (verbosity >= 1) {
            OpmLog::debug(fmt::format("Solve the phase compositions from K = [{}] and L = {}",
                                      fmt::join(K_scalar, " "),
                                      L_scalar));
        }

        // Calculate composition using nonlinear solver
        bool converged = false;
        std::optional<NewtonJacobian> newton_jacobian;
        // An endpoint only classifies the current K estimate, and Newton has no
        // split to refine from it. Use substitution to grow or reject the
        // absent trial phase before accepting the split.
        const auto at_endpoint = [&L_scalar] { return L_scalar == 0 || L_scalar == 1; };
        const auto composition_method = (at_endpoint() && flash_2p_method == PTFlashMethod::Newton)
            ? PTFlashMethod::Ssi
            : flash_2p_method;
        switch (composition_method) {
        case PTFlashMethod::Newton:
            if (verbosity >= 1) {
                OpmLog::debug("Calculate composition using Newton.");
            }
            newton_jacobian = newtonComposition_(K_scalar, L_scalar, fluid_state_scalar, z_scalar,
                                                 flash_tolerance, verbosity);
            converged = true;
            break;

        case PTFlashMethod::Ssi:
            if (verbosity >= 1) {
                OpmLog::debug("Calculate composition using Successive Substitution.");
            }
            converged = successiveSubstitutionComposition_(K_scalar, L_scalar, fluid_state_scalar, z_scalar, false, flash_tolerance, verbosity);
            break;

        case PTFlashMethod::SsiNewton:
            converged = successiveSubstitutionComposition_(K_scalar, L_scalar, fluid_state_scalar, z_scalar, true, flash_tolerance, verbosity);
            if (!converged && at_endpoint()) {
                if (verbosity >= 1) {
                    OpmLog::debug("Successive substitution is still at a Rachford-Rice "
                                  "endpoint; continuing it instead of starting Newton.");
                }
                converged = successiveSubstitutionComposition_(K_scalar,
                                                               L_scalar,
                                                               fluid_state_scalar,
                                                               z_scalar,
                                                               false,
                                                               flash_tolerance,
                                                               verbosity);
            } else if (!converged) {
                // In this method Newton is an accelerator, not the
                // guarantee: when its composition update fails to converge —
                // or a diverged iterate makes the EoS report non-finite
                // mixing parameters — switch back to plain successive
                // substitution and finish the solve with the method that is
                // robust on these states, instead of failing the whole
                // solve. Newton throws rather than returning a bad result;
                // it may already have mutated some fluid state (e.g. via
                // computeLiquidVapor_()) before throwing, but the successive-
                // substitution fallback re-derives the composition from K and
                // L and overwrites that state, so restarting it here is safe.
                const auto fall_back_to_ssi = [&](const auto& error) {
                    if (verbosity >= 1) {
                        OpmLog::debug(fmt::format(
                            "Newton did not finish the composition update ({}); "
                            "switching back to successive substitution.", error.what()));
                    }
                    converged = successiveSubstitutionComposition_(K_scalar, L_scalar, fluid_state_scalar, z_scalar, false, flash_tolerance, verbosity);
                };
                try {
                    newton_jacobian = newtonComposition_(K_scalar, L_scalar, fluid_state_scalar,
                                                         z_scalar, flash_tolerance, verbosity);
                    converged = true;
                }
                catch (const NumericalProblem& error) {
                    fall_back_to_ssi(error);
                }
                catch (const Dune::FMatrixError& error) {
                    // FieldMatrix::solve reports a singular Jacobian with
                    // FMatrixError, which is outside the std::runtime_error hierarchy.
                    fall_back_to_ssi(error);
                }
            }
            break;
        }

        if (!converged) {
            OPM_THROW_NOLOG(NumericalProblem,
                            fmt::format("flash calculation did not get converged with {}",
                                        ptFlashMethodToString(flash_2p_method)));
        }

        // A finite L outside [0, 1] is a valid negative-flash result and is
        // classified as single-phase by flashScalar_().
        if (!std::isfinite(Opm::getValue(L_scalar))
            || !phaseCompositionsArePhysical_(fluid_state_scalar)) {
            OPM_THROW_NOLOG(
                NumericalProblem,
                fmt::format("Two-phase flash converged to a non-physical composition "
                            "with L = {} using {}",
                            Opm::getValue(L_scalar),
                            ptFlashMethodToString(flash_2p_method)));
        }
        return newton_jacobian;
    }

    template <class FlashFluidState>
    static bool phaseCompositionsArePhysical_(const FlashFluidState& fluid_state)
    {
        // Keep the variable bound independent of the fugacity-residual tolerance.
        const Scalar bound_slack
            = std::max(Scalar{1.e-8}, std::numeric_limits<Scalar>::epsilon());
        const auto is_out_of_range = [bound_slack](const Scalar value) {
            return !std::isfinite(value) || value < -bound_slack
                || value > Scalar{1} + bound_slack;
        };

        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            const auto liquid_mole_fraction
                = Opm::getValue(fluid_state.moleFraction(oilPhaseIdx, compIdx));
            const auto vapour_mole_fraction
                = Opm::getValue(fluid_state.moleFraction(gasPhaseIdx, compIdx));
            if (is_out_of_range(liquid_mole_fraction)
                || is_out_of_range(vapour_mole_fraction)) {
                return false;
            }
        }
        return true;
    }

    /*!
     * \brief Whether a candidate two-phase state has coincident phases.
     *
     * \f$\mathbf x = \mathbf y\f$ solves the fugacity and closure equations for
     * any \f$L\f$, so the component balance \f$z_i - L x_i - (1 - L) y_i\f$ loses
     * its dependence on \f$L\f$ and makes the Newton Jacobian singular in the
     * liquid-fraction direction. Round-off can then produce a small residual at
     * an unbounded, non-physical value of \f$L\f$.
     *
     * For each active component, the measure
     * \f$\sum_i (\ln(y_i/x_i))^2\f$ approaches zero as the phases coincide.
     * Computing the ratio from the phase compositions is important because
     * SSI may retain a uniformly scaled \f$K\f$ vector after normalising both
     * phases. A component whose ratio is undefined is omitted from this measure;
     * final-state bounds validation independently rejects non-physical mole
     * fractions. At least two defined ratios are required because normalising a
     * single active component makes its phase compositions equal for every K.
     */
    template <class FlashFluidState>
    static bool phasesCoincide_(const FlashFluidState& fluid_state)
    {
        Dune::FieldVector<Scalar, numComponents> equilibrium_ratios(1.);
        unsigned active_components = 0;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            const Scalar liquid_mole_fraction
                = Opm::getValue(fluid_state.moleFraction(oilPhaseIdx, compIdx));
            const Scalar vapour_mole_fraction
                = Opm::getValue(fluid_state.moleFraction(gasPhaseIdx, compIdx));
            if (!(liquid_mole_fraction > 0.) || !(vapour_mole_fraction > 0.)) {
                continue;
            }
            ++active_components;
            equilibrium_ratios[compIdx] = vapour_mole_fraction / liquid_mole_fraction;
        }
        return active_components >= 2
            && trivialSolutionMeasure_(equilibrium_ratios) < trivialSolutionTolerance;
    }

    /*!
     * \brief Newton's method for the two-phase compositions.
     *
     * The unknowns are \f$(\mathbf x, \mathbf y, L)\f$ and the residuals,
     * assembled by assembleComposition_(), are the component balances, equal
     * fugacities and the closure
     *
     * \f[ z_i - L x_i - (1 - L) y_i = 0, \qquad
     *     f_i^{L} - f_i^{V} = 0, \qquad
     *     \sum_i x_i - \sum_i y_i = 0. \f]
     *
     * The convergence test follows the assembly, so the Jacobian returned
     * belongs to the converged state.
     *
     * \throws NumericalProblem when Newton does not converge.
     */
    template <class FlashFluidState, class ComponentVector>
    static auto newtonComposition_(ComponentVector& K,
                                   typename FlashFluidState::ValueType& L,
                                   FlashFluidState& fluid_state,
                                   const ComponentVector& z,
                                   const Scalar tolerance,
                                   int verbosity) -> NewtonJacobian
    {
        constexpr std::size_t num_equations = numMisciblePhases * numMiscibleComponents + 1;
        constexpr std::size_t num_unknowns = numMisciblePhases * numMiscibleComponents + 1;
        using NewtonVector = Dune::FieldVector<Scalar, num_equations>;
        using NewtonMatrix = Dune::FieldMatrix<Scalar, num_equations, num_unknowns>;

        NewtonVector newton_step(0.);
        NewtonVector residual(0.);
        NewtonMatrix jacobian(0.);

        // Compute x and y from K, L and Z
        computeLiquidVapor_(fluid_state, L, K, z);

        // Print initial condition
        if (verbosity >= 1) {
            OpmLog::debug(fmt::format(" the current L is {}", Opm::getValue(L)));
            std::vector<Scalar> liquid_composition_values(numComponents);
            std::vector<Scalar> vapour_composition_values(numComponents);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                liquid_composition_values[compIdx]
                    = Opm::getValue(fluid_state.moleFraction(oilPhaseIdx, compIdx));
                vapour_composition_values[compIdx]
                    = Opm::getValue(fluid_state.moleFraction(gasPhaseIdx, compIdx));
            }
            OpmLog::debug(fmt::format("Initial guess: x = [{}], y = [{}], and L = {}",
                                      fmt::join(liquid_composition_values, " "),
                                      fmt::join(vapour_composition_values, " "),
                                      Opm::getValue(L)));
        }

        // Print header
        if (verbosity == 2 || verbosity == 4) {
            OpmLog::debug(fmt::format("{:>10}{:>16}{:>16}", "Iteration", "Norm2(step)", "Norm2(Residual)"));
        }

        // The iterate, kept apart from the caller's state until it converges.
        CompositionalFluidState<Scalar, FluidSystem> newton_state;
        newton_state.setEosRegionIndex(fluid_state.eosRegionIndex());
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            newton_state.setMoleFraction(
                oilPhaseIdx,
                compIdx,
                Opm::getValue(fluid_state.moleFraction(oilPhaseIdx, compIdx)));
            newton_state.setMoleFraction(
                gasPhaseIdx,
                compIdx,
                Opm::getValue(fluid_state.moleFraction(gasPhaseIdx, compIdx)));
        }
        newton_state.setLvalue(Opm::getValue(L));
        newton_state.setPressure(FluidSystem::oilPhaseIdx,
                                 Opm::getValue(fluid_state.pressure(FluidSystem::oilPhaseIdx)));
        newton_state.setPressure(FluidSystem::gasPhaseIdx,
                                 Opm::getValue(fluid_state.pressure(FluidSystem::gasPhaseIdx)));
        newton_state.setTemperature(Opm::getValue(fluid_state.temperature(0)));

        // Reject the degenerate root before assembling its singular Jacobian.
        // The hybrid method can recover by returning to successive substitution.
        if (phasesCoincide_(newton_state)) {
            OPM_THROW_NOLOG(NumericalProblem,
                            " Newton was started from the trivial solution, where the "
                            "composition Jacobian is singular in the liquid fraction");
        }

        bool converged = false;
        unsigned iteration = 0;
        constexpr unsigned max_iterations = 1000;
        while (iteration < max_iterations) {
            assembleComposition_(newton_state, z, jacobian, residual);
            if (verbosity >= 1) {
                OpmLog::debug(fmt::format(" newton residual is {}", residual.two_norm()));
            }
            converged = residual.two_norm() < tolerance;
            if (converged) {
                break;
            }

            jacobian.solve(newton_step, residual);
            constexpr Scalar damping_factor = 1.0;
            for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
                newton_state.setMoleFraction(oilPhaseIdx,
                                             compIdx,
                                             newton_state.moleFraction(oilPhaseIdx, compIdx)
                                                 - newton_step[compIdx] * damping_factor);
                newton_state.setMoleFraction(gasPhaseIdx,
                                             compIdx,
                                             newton_state.moleFraction(gasPhaseIdx, compIdx)
                                                 - newton_step[compIdx + numComponents]
                                                     * damping_factor);
            }
            newton_state.setLvalue(newton_state.L()
                                   - newton_step[num_equations - 1] * damping_factor);
            ++iteration;
        }
        if (verbosity >= 1) {
            fmt::memory_buffer buf;
            for (unsigned equation_idx = 0; equation_idx < num_equations; ++equation_idx) {
                for (unsigned unknown_idx = 0; unknown_idx < num_unknowns; ++unknown_idx) {
                    fmt::format_to(
                        std::back_inserter(buf), " {}", jacobian[equation_idx][unknown_idx]);
                }
                fmt::format_to(std::back_inserter(buf), "\n");
            }
            OpmLog::debug(fmt::to_string(buf));
        }
        if (!converged) {
            OPM_THROW_NOLOG(NumericalProblem,
                            fmt::format(" Newton composition update did not converge "
                                        "within {} iterations",
                                        max_iterations));
        }

        // A small equation residual does not enforce composition bounds. A
        // finite L outside [0, 1] remains a valid negative-flash result.
        if (!std::isfinite(newton_state.L()) || !phaseCompositionsArePhysical_(newton_state)) {
            OPM_THROW_NOLOG(NumericalProblem,
                            fmt::format(" Newton composition update converged to a non-physical "
                                        "composition with L = {}",
                                        newton_state.L()));
        }

        // Copy the converged unknowns to the caller and the explicit K/L outputs.
        for (unsigned idx = 0; idx < numComponents; ++idx) {
            const Scalar liquid_mole_fraction = newton_state.moleFraction(oilPhaseIdx, idx);
            fluid_state.setMoleFraction(FluidSystem::oilPhaseIdx, idx, liquid_mole_fraction);
            const Scalar vapour_mole_fraction = newton_state.moleFraction(gasPhaseIdx, idx);
            fluid_state.setMoleFraction(FluidSystem::gasPhaseIdx, idx, vapour_mole_fraction);
            const Scalar equilibrium_ratio = vapour_mole_fraction / liquid_mole_fraction;
            fluid_state.setKvalue(idx, equilibrium_ratio);
            K[idx] = equilibrium_ratio;
        }
        L = newton_state.L();
        fluid_state.setLvalue(L);
        return {jacobian, jacobianState_(fluid_state)};
    }

    /*!
     * \brief The scale of a fugacity residual: the larger fugacity of the
     *        component, or the oil pressure for a component absent from the
     *        feed.
     *
     * The tolerance then bounds the relative fugacity difference, as in
     * successive substitution.
     */
    static Scalar fugacityScale_(const Scalar overall_mole_fraction,
                                 const Scalar liquid_fugacity,
                                 const Scalar vapour_fugacity,
                                 const Scalar oil_pressure)
    {
        const Scalar scale = overall_mole_fraction > 0
            ? std::max(std::abs(liquid_fugacity), std::abs(vapour_fugacity))
            : 0.0;
        return scale > 0 ? scale : oil_pressure;
    }

    /*!
     * \brief The fugacities of a phase, with the derivatives its pressure,
     *        temperature and composition carry in \p fluid_state.
     */
    template <class Eval>
    static std::array<Eval, numComponents>
    phaseFugacities_(CompositionalFluidState<Eval, FluidSystem>& fluid_state,
                     const unsigned phase_idx)
    {
        typename FluidSystem::template ParameterCache<Eval> param_cache(
            fluid_state.eosRegionIndex());
        param_cache.updatePhase(fluid_state, phase_idx);
        updateFugacityCoefficients_(fluid_state, param_cache, phase_idx);
        std::array<Eval, numComponents> fugacities;
        for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
            fugacities[comp_idx] = fluid_state.fugacity(phase_idx, comp_idx);
        }
        return fugacities;
    }

    /*!
     * \brief Sets the fugacity coefficients of a phase in \p fluid_state from
     *        a parameter cache updated for that phase.
     */
    template <class FlashFluidState, class ParamCache>
    static void updateFugacityCoefficients_(FlashFluidState& fluid_state,
                                            const ParamCache& param_cache,
                                            const unsigned phase_idx)
    {
        if constexpr (PTFlashConcepts::SupportsBatchFugacity<FluidSystem, FlashFluidState, ParamCache>) {
            std::array<typename FlashFluidState::ValueType, numComponents> coefficients;
            FluidSystem::fugacityCoefficients(fluid_state, param_cache, phase_idx, coefficients);
            for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
                fluid_state.setFugacityCoefficient(phase_idx, comp_idx, coefficients[comp_idx]);
            }
        } else {
            for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
                fluid_state.setFugacityCoefficient(
                    phase_idx,
                    comp_idx,
                    FluidSystem::fugacityCoefficient(
                        fluid_state, param_cache, phase_idx, comp_idx));
            }
        }
    }

    //! The values the composition Jacobian depends on.
    template <class FlashFluidState>
    static JacobianState jacobianState_(const FlashFluidState& fluid_state)
    {
        JacobianState state{};
        for (unsigned compIdx = 0; compIdx < numMiscibleComponents; ++compIdx) {
            state[compIdx] = Opm::getValue(fluid_state.moleFraction(oilPhaseIdx, compIdx));
            state[compIdx + numMiscibleComponents]
                = Opm::getValue(fluid_state.moleFraction(gasPhaseIdx, compIdx));
        }
        // L is the last flash unknown, as in newtonComposition_().
        constexpr std::size_t liquid_fraction_idx = numFlashUnknowns - 1;
        state[liquid_fraction_idx] = Opm::getValue(fluid_state.L());
        state[liquid_fraction_idx + 1] = Opm::getValue(fluid_state.pressure(oilPhaseIdx));
        state[liquid_fraction_idx + 2] = Opm::getValue(fluid_state.pressure(gasPhaseIdx));
        state[liquid_fraction_idx + 3] = Opm::getValue(fluid_state.temperature(0));
        return state;
    }

    /*!
     * \brief The residuals of newtonComposition_() and their Jacobian in
     *        \f$\mathbf u = (\mathbf x, \mathbf y, L)\f$ at a scalar state.
     *
     * The fugacities of a phase depend on its own composition only, so each
     * phase is differentiated in its own mole fractions rather than in all
     * unknowns. The other residuals are linear in the unknowns.
     */
    template <typename FlashFluidStateScalar, typename ComponentVector>
    static void
    assembleComposition_(const FlashFluidStateScalar& fluid_state_scalar,
                         const ComponentVector& overall_composition,
                         Dune::FieldMatrix<Scalar, numFlashUnknowns, numFlashUnknowns>& jacobian,
                         Dune::FieldVector<Scalar, numFlashUnknowns>& residual)
    {
        using PhaseEval = DenseAd::Evaluation<double, numComponents>;
        std::array<std::array<PhaseEval, numComponents>, numMisciblePhases> fugacities;
        for (unsigned phase_idx = 0; phase_idx < numMisciblePhases; ++phase_idx) {
            CompositionalFluidState<PhaseEval, FluidSystem> phase_state;
            phase_state.setEosRegionIndex(fluid_state_scalar.eosRegionIndex());
            phase_state.setPressure(phase_idx, fluid_state_scalar.pressure(phase_idx));
            phase_state.setTemperature(fluid_state_scalar.temperature(0));
            std::array<PhaseEval, numComponents> composition;
            for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
                composition[comp_idx]
                    = PhaseEval(fluid_state_scalar.moleFraction(phase_idx, comp_idx), comp_idx);
            }
            phase_state.setMoleFractions(phase_idx, composition);
            fugacities[phase_idx] = phaseFugacities_(phase_state, phase_idx);
        }

        jacobian = 0.0;
        constexpr unsigned liquid_fraction_idx = numFlashUnknowns - 1;
        const Scalar liquid_fraction = fluid_state_scalar.L();
        const Scalar pref = fluid_state_scalar.pressure(oilPhaseIdx);
        Scalar liquid_composition_sum = 0.0;
        Scalar vapour_composition_sum = 0.0;
        for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
            const unsigned vapour_idx = comp_idx + numComponents;
            const Scalar liquid_mole_fraction
                = fluid_state_scalar.moleFraction(oilPhaseIdx, comp_idx);
            const Scalar vapour_mole_fraction
                = fluid_state_scalar.moleFraction(gasPhaseIdx, comp_idx);
            const Scalar overall_mole_fraction = Opm::getValue(overall_composition[comp_idx]);

            // z - L*x - (1-L) * y
            residual[comp_idx] = -overall_mole_fraction + liquid_fraction * liquid_mole_fraction
                + (1 - liquid_fraction) * vapour_mole_fraction;
            jacobian[comp_idx][comp_idx] = liquid_fraction;
            jacobian[comp_idx][vapour_idx] = 1 - liquid_fraction;
            jacobian[comp_idx][liquid_fraction_idx] = liquid_mole_fraction - vapour_mole_fraction;

            // (f_liquid - f_vapor) / max(|f_liquid|, |f_vapor|) = 0
            const auto& liquid_fugacity = fugacities[oilPhaseIdx][comp_idx];
            const auto& vapour_fugacity = fugacities[gasPhaseIdx][comp_idx];
            const Scalar inverse_scale = 1.0
                / fugacityScale_(overall_mole_fraction,
                                 liquid_fugacity.value(),
                                 vapour_fugacity.value(),
                                 pref);
            residual[vapour_idx]
                = (liquid_fugacity.value() - vapour_fugacity.value()) * inverse_scale;
            auto& fugacity_row = jacobian[vapour_idx];
            for (unsigned idx = 0; idx < numComponents; ++idx) {
                fugacity_row[idx] = liquid_fugacity.derivative(idx) * inverse_scale;
                fugacity_row[idx + numComponents]
                    = -vapour_fugacity.derivative(idx) * inverse_scale;
            }

            liquid_composition_sum += liquid_mole_fraction;
            vapour_composition_sum += vapour_mole_fraction;
            jacobian[liquid_fraction_idx][comp_idx] = 1;
            jacobian[liquid_fraction_idx][vapour_idx] = -1;
        }
        // sum(x) - sum(y) = 0
        residual[liquid_fraction_idx] = liquid_composition_sum - vapour_composition_sum;
    }

    //! The composition Jacobian of assembleComposition_() at a converged state.
    template <typename FlashFluidStateScalar>
    static Dune::FieldMatrix<Scalar, numFlashUnknowns, numFlashUnknowns>
    compositionJacobian_(const FlashFluidStateScalar& fluid_state_scalar)
    {
        Dune::FieldVector<Scalar, numComponents> overall_composition;
        for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
            overall_composition[comp_idx] = fluid_state_scalar.moleFraction(comp_idx);
        }
        Dune::FieldMatrix<Scalar, numFlashUnknowns, numFlashUnknowns> jacobian;
        Dune::FieldVector<Scalar, numFlashUnknowns> residual;
        assembleComposition_(fluid_state_scalar, overall_composition, jacobian, residual);
        return jacobian;
    }

    /*!
     * \brief Gives the converged flash result the derivatives of the caller.
     *
     * The flash is solved on scalars; the compositions it returns are then
     * functions of the caller's variables through the equations they
     * satisfy. Single-phase results need no work, as \f$x = y = z\f$.
     */
    template <typename FlashFluidStateScalar, typename FluidState>
    static void updateDerivatives_(const FlashFluidStateScalar& fluid_state_scalar,
                                   FluidState& fluid_state,
                                   bool is_single_phase,
                                   const std::optional<NewtonJacobian>& newton_jacobian)
    {
        if (!is_single_phase) {
            updateDerivativesTwoPhase_(fluid_state_scalar, fluid_state, newton_jacobian);
        } else {
            updateDerivativesSinglePhase_(fluid_state_scalar, fluid_state);
        }
    }

    /*!
     * \brief Derivatives of a two-phase result by the implicit function theorem.
     *
     * With the flash residuals \f$F(\mathbf u, \mathbf s) = 0\f$ in the
     * unknowns \f$\mathbf u = (\mathbf x, \mathbf y, L)\f$ and the state
     * variables \f$\mathbf s = (p_o, p_g, [T,] \mathbf z)\f$,
     *
     * \f[ \frac{\partial \mathbf u}{\partial \mathbf s}
     *   = - \left( \frac{\partial F}{\partial \mathbf u} \right)^{-1}
     *       \frac{\partial F}{\partial \mathbf s}, \f]
     *
     * and the chain rule through the caller's derivatives of \f$\mathbf s\f$
     * gives those of \f$\mathbf u\f$. A Newton solve that converged at exactly
     * this state already assembled \f$\partial F / \partial \mathbf u\f$.
     * Each phase is at its own pressure, and the two pressures are separate
     * state variables: a capillary pressure makes their values differ, and
     * their derivatives need not agree.
     */
    template <typename FlashFluidStateScalar, typename FluidState>
    static void updateDerivativesTwoPhase_(const FlashFluidStateScalar& fluid_state_scalar,
                                           FluidState& fluid_state,
                                           const std::optional<NewtonJacobian>& newton_jacobian)
    {
        using InputEval = typename FluidState::ValueType;
        using ComponentVector = Dune::FieldVector<InputEval, numComponents>;
        ComponentVector z;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            z[compIdx] = fluid_state.moleFraction(compIdx);
        }

        constexpr std::size_t num_equations = numMisciblePhases * numMiscibleComponents + 1;
        // The oil and gas pressures, the temperature of a thermal flash, then z.
        constexpr unsigned oil_pressure_idx = 0;
        constexpr unsigned gas_pressure_idx = 1;
        constexpr unsigned temperature_idx = 2;
        constexpr unsigned composition_offset = temperature_idx + (isThermal ? 1 : 0);
        constexpr std::size_t num_state_variables = composition_offset + numComponents;

        // dF/ds at the converged flash unknowns u = (x, y, L). There, the
        // fugacities of a phase depend on its pressure and the temperature
        // only, and z enters the component balances alone, so each phase is
        // differentiated in its pressure and the temperature only.
        using PhaseEval = DenseAd::Evaluation<double, isThermal ? 2 : 1>;
        constexpr unsigned phase_pressure_idx = 0;
        [[maybe_unused]] constexpr unsigned phase_temperature_idx = 1;
        std::array<std::array<PhaseEval, numComponents>, numMisciblePhases> fugacities;
        for (unsigned phase_idx = 0; phase_idx < numMisciblePhases; ++phase_idx) {
            CompositionalFluidState<PhaseEval, FluidSystem> phase_state;
            phase_state.setEosRegionIndex(fluid_state_scalar.eosRegionIndex());
            phase_state.setPressure(
                phase_idx, PhaseEval(fluid_state_scalar.pressure(phase_idx), phase_pressure_idx));
            if constexpr (isThermal) {
                phase_state.setTemperature(
                    PhaseEval(fluid_state_scalar.temperature(0), phase_temperature_idx));
            } else {
                phase_state.setTemperature(fluid_state_scalar.temperature(0));
            }
            std::array<Scalar, numComponents> composition;
            for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
                composition[comp_idx] = fluid_state_scalar.moleFraction(phase_idx, comp_idx);
            }
            phase_state.setMoleFractions(phase_idx, composition);
            fugacities[phase_idx] = phaseFugacities_(phase_state, phase_idx);
        }

        // The rows are ordered and scaled as in assembleComposition_().
        using StateJacobian = Dune::FieldMatrix<Scalar, num_equations, num_state_variables>;
        StateJacobian state_jacobian(0.0);
        const Scalar pref = fluid_state_scalar.pressure(oilPhaseIdx);
        for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
            state_jacobian[comp_idx][comp_idx + composition_offset] = -1;

            const auto& liquid_fugacity = fugacities[oilPhaseIdx][comp_idx];
            const auto& vapour_fugacity = fugacities[gasPhaseIdx][comp_idx];
            const Scalar inverse_scale = 1.0
                / fugacityScale_(Opm::getValue(z[comp_idx]),
                                 liquid_fugacity.value(),
                                 vapour_fugacity.value(),
                                 pref);
            auto& fugacity_row = state_jacobian[comp_idx + numComponents];
            fugacity_row[oil_pressure_idx]
                = liquid_fugacity.derivative(phase_pressure_idx) * inverse_scale;
            fugacity_row[gas_pressure_idx]
                = -vapour_fugacity.derivative(phase_pressure_idx) * inverse_scale;
            if constexpr (isThermal) {
                fugacity_row[temperature_idx]
                    = (liquid_fugacity.derivative(phase_temperature_idx)
                       - vapour_fugacity.derivative(phase_temperature_idx))
                    * inverse_scale;
            }
        }

        // dF/du, from the Newton solve if it converged at exactly this state.
        using UnknownJacobian = Dune::FieldMatrix<Scalar, num_equations, numFlashUnknowns>;
        UnknownJacobian unknown_jacobian
            = (newton_jacobian && newton_jacobian->state == jacobianState_(fluid_state_scalar))
            ? newton_jacobian->jacobian
            : compositionJacobian_(fluid_state_scalar);

        // DUNE 2.6 cannot solve directly with a matrix right-hand side, so form
        // the inverse explicitly before multiplying the state Jacobian.
        // StateJacobian xx;
        // unknown_jacobian.solve(xx, state_jacobian);
        unknown_jacobian.invert();
        state_jacobian.template leftmultiply<UnknownJacobian>(unknown_jacobian);
        // state_jacobian now stores (dF/du)^-1 dF/ds; the minus sign is
        // applied while transferring each sensitivity below.

        // Apply du/ds = -(dF/du)^-1 dF/ds, then compose it with the
        // caller's derivatives of s.
        const auto& oil_pressure = fluid_state.pressure(FluidSystem::oilPhaseIdx);
        const auto& gas_pressure = fluid_state.pressure(FluidSystem::gasPhaseIdx);
        // at the moment, the temperature is the same for both phases
        // input_temperature is not used for non-thermal case
        [[maybe_unused]] const auto& input_temperature = fluid_state.temperature(0);
        const auto with_derivatives = [&](const Scalar value, const unsigned unknown_idx) {
            const auto& sensitivity = state_jacobian[unknown_idx];
            InputEval result = value;
            for (unsigned idx = 0; idx < InputEval::numVars; ++idx) {
                double derivative = sensitivity[oil_pressure_idx] * oil_pressure.derivative(idx)
                    + sensitivity[gas_pressure_idx] * gas_pressure.derivative(idx);
                if constexpr (isThermal) {
                    derivative += sensitivity[temperature_idx] * input_temperature.derivative(idx);
                }
                for (unsigned cIdx = 0; cIdx < numComponents; ++cIdx) {
                    derivative += sensitivity[cIdx + composition_offset] * z[cIdx].derivative(idx);
                }
                result.setDerivative(idx, -derivative);
            }
            return result;
        };

        // u is ordered as x, y, then L.
        std::array<InputEval, numComponents> liquid_composition;
        std::array<InputEval, numComponents> vapour_composition;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            liquid_composition[compIdx] = with_derivatives(
                fluid_state_scalar.moleFraction(FluidSystem::oilPhaseIdx, compIdx), compIdx);
            vapour_composition[compIdx] = with_derivatives(
                fluid_state_scalar.moleFraction(FluidSystem::gasPhaseIdx, compIdx),
                compIdx + numComponents);
        }
        setPhaseMoleFractions_(fluid_state, FluidSystem::oilPhaseIdx, liquid_composition);
        setPhaseMoleFractions_(fluid_state, FluidSystem::gasPhaseIdx, vapour_composition);
        fluid_state.setLvalue(with_derivatives(fluid_state_scalar.L(), 2 * numComponents));
    } //end updateDerivativesTwoPhase

    /*!
     * \brief A single-phase result: both phases take the mixture composition,
     *        and the liquid fraction carries no derivatives.
     */
    template <typename FlashFluidStateScalar, typename FluidState>
    static void updateDerivativesSinglePhase_(const FlashFluidStateScalar& fluid_state_scalar,
                                              FluidState& fluid_state)
    {
        using InputEval = typename FluidState::ValueType;
        // Conversion from the scalar result gives the phase label zero derivatives.
        InputEval liquid_fraction = fluid_state_scalar.L();

        // A single phase uses the overall composition under both phase labels.
        std::array<InputEval, numComponents> composition;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            composition[compIdx] = fluid_state.moleFraction(compIdx);
        }
        setPhaseMoleFractions_(fluid_state, FluidSystem::oilPhaseIdx, composition);
        setPhaseMoleFractions_(fluid_state, FluidSystem::gasPhaseIdx, composition);
        fluid_state.setLvalue(liquid_fraction);
    } //end updateDerivativesSinglePhase

    /*!
     * \brief Set all mole fractions of a phase together when the state opts in.
     */
    template <class FluidState, class Composition>
    static void setPhaseMoleFractions_(FluidState& fluid_state,
                                       const unsigned phase_idx,
                                       const Composition& composition)
    {
        if constexpr (PTFlashConcepts::SupportsBatchComposition<FluidState, Composition>) {
            fluid_state.setMoleFractions(phase_idx, composition);
        } else {
            for (unsigned comp_idx = 0; comp_idx < numComponents; ++comp_idx) {
                fluid_state.setMoleFraction(phase_idx, comp_idx, composition[comp_idx]);
            }
        }
    }

    /*!
     * \brief Successive substitution for the two-phase compositions.
     *
     * Each step recomputes the compositions from the current ratios, then
     * updates the ratios by the fugacity ratio,
     *
     * \f[ K_i \leftarrow K_i \frac{f_i^{L}}{f_i^{V}}, \f]
     *
     * until \f$\| f^{L} / f^{V} - 1 \|\f$ is below tolerance. As a
     * conditioner for Newton it takes a few steps; on its own it may take
     * many.
     *
     * At a Rachford-Rice endpoint the absent phase is normalised separately,
     * so \f$y_i = K_i x_i\f$ no longer holds. There we update
     * \f$K_i = \phi_i^L p^L / (\phi_i^V p^V)\f$ directly and require the
     * relative K update to converge. An intermediate endpoint is not a
     * single-phase result: subsequent updates can recover an interior split.
     */
    template <class FlashFluidState, class ComponentVector>
    static bool successiveSubstitutionComposition_(ComponentVector& K,
                                                   typename ComponentVector::field_type& L,
                                                   FlashFluidState& fluid_state,
                                                   const ComponentVector& z,
                                                   const bool run_newton_afterwards,
                                                   const Scalar flash_tolerance,
                                                   const int verbosity)
    {
        // Limit conditioning passes before Newton; standalone substitution runs longer.
        const int max_iterations = run_newton_afterwards ? 5 : 100;

        // Print initial guess
        if (verbosity >= 1) {
            OpmLog::debug(fmt::format("Initial guess: K = [{}] and L = {}", fmt::join(K, " "), L));
        }

        if (verbosity == 2 || verbosity == 4) {
            // Print header
            const int fugacity_width = (numComponents * 12) / 2;
            const int convergence_width = fugacity_width + 7;
            OpmLog::debug(fmt::format("{:>10}{:>{}}{:>{}}",
                                      "Iteration",
                                      "fL/fV",
                                      fugacity_width,
                                      "norm2(update-1)",
                                      convergence_width));
        }
        //
        // Successive substitution loop
        //
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            if (!(Opm::getValue(z[compIdx]) > 0.)) {
                K[compIdx] = 1.;
            }
        }
        std::string rejection;
        for (int iteration = 0; iteration < max_iterations; ++iteration) {
            // Compute (normalized) liquid and vapor mole fractions
            computeLiquidVapor_(fluid_state, L, K, z);

            // Calculate fugacity coefficient
            using ParamCache = typename FluidSystem::template ParameterCache<typename FlashFluidState::ValueType>;
            ParamCache paramCache(fluid_state.eosRegionIndex());
            for (int phaseIdx=0; phaseIdx<numMisciblePhases; ++phaseIdx){
                paramCache.updatePhase(fluid_state, phaseIdx);
                updateFugacityCoefficients_(fluid_state, paramCache, phaseIdx);
            }

            // Calculate fugacity ratio
            ComponentVector fugacity_ratio;
            ComponentVector substitution_residual;
            ComponentVector next_K;
            const bool at_endpoint = L == 0 || L == 1;
            for (int compIdx=0; compIdx<numComponents; ++compIdx){
                if (!(Opm::getValue(z[compIdx]) > 0.)) {
                    fugacity_ratio[compIdx] = 1.;
                    substitution_residual[compIdx] = 0.;
                    next_K[compIdx] = 1.;
                    continue;
                }
                fugacity_ratio[compIdx] = fluid_state.fugacity(oilPhaseIdx, compIdx)
                    / fluid_state.fugacity(gasPhaseIdx, compIdx);
                if (at_endpoint) {
                    // Normalising the absent phase breaks y_i = K_i*x_i.
                    // Update from the coefficients themselves so the trial
                    // converges without an arbitrary scale factor in K.
                    next_K[compIdx] = fluid_state.fugacityCoefficient(oilPhaseIdx, compIdx)
                        * fluid_state.pressure(oilPhaseIdx)
                        / (fluid_state.fugacityCoefficient(gasPhaseIdx, compIdx)
                           * fluid_state.pressure(gasPhaseIdx));
                    substitution_residual[compIdx] = next_K[compIdx] / K[compIdx] - 1.0;
                } else {
                    next_K[compIdx] = K[compIdx] * fugacity_ratio[compIdx];
                    substitution_residual[compIdx] = fugacity_ratio[compIdx] - 1.0;
                }
            }

            // Print iteration info
            if (verbosity >= 2) {
                constexpr int precision = 5;
                constexpr int fugacity_width = precision + 3;
                constexpr int convergence_width = precision + 9;
                OpmLog::debug(fmt::format("{:>5}{:>{}.{}f}{:>{}.{}e}",
                                          iteration,
                                          fmt::join(fugacity_ratio, " "),
                                          fugacity_width,
                                          precision,
                                          substitution_residual.two_norm(),
                                          convergence_width,
                                          precision));
            }

            // Check convergence
            if (substitution_residual.two_norm() < flash_tolerance) {
                // Print info
                if (verbosity >= 1) {
                    std::vector<typename ComponentVector::field_type> liquid_composition(
                        numComponents),
                        vapour_composition(numComponents);
                    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                        liquid_composition[compIdx]
                            = fluid_state.moleFraction(oilPhaseIdx, compIdx);
                        vapour_composition[compIdx]
                            = fluid_state.moleFraction(gasPhaseIdx, compIdx);
                    }
                    OpmLog::debug(fmt::format("Solution converged to the following result :\n"
                                              "x = [{}]\n"
                                              "y = [{}]\n"
                                              "K = [{}]\n"
                                              "L = {}",
                                              fmt::join(liquid_composition, " "),
                                              fmt::join(vapour_composition, " "),
                                              fmt::join(K, " "),
                                              L));
                }
                return true;
            }
            //  If convergence is not met, K is updated in a successive substitution manner
            else {
                // Accept the new K only with its phase split, so a rejected
                // iterate leaves the last consistent K and L for the caller.
                try {
                    L = RachfordRice::solve(next_K, z, 0);
                }
                catch (const NumericalProblem& error) {
                    rejection = fmt::format("Rachford-Rice rejected successive substitution "
                                            "iterate {}: {}",
                                            iteration,
                                            error.what());
                    break;
                }
                K = next_K;
            }
        }
        // did not get converged. check whether we will do more newton later afterward
        {
            const std::string message = !rejection.empty()
                ? rejection
                : fmt::format("Successive substitution composition update did not "
                              "converge within {} iterations.",
                              max_iterations);
            // At an endpoint the caller could only continue substitution from
            // this K, which would reject the same iterate again.
            const bool rejected_at_endpoint = !rejection.empty() && (L == 0 || L == 1);
            if (!run_newton_afterwards || rejected_at_endpoint) {
                OPM_THROW_NOLOG(NumericalProblem, message);
            } else if (verbosity > 0) {
                OpmLog::debug(message);
            }
        }

        return false;
    }

};//end PTFlash

} // namespace Opm

#endif // OPM_PT_FLASH_HPP
