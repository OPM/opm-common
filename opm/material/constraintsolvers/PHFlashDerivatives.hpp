// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 NORCE Research AS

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
*/
/*!
 * \file
 *
 * \brief The isenthalpic (P-H) flash with derivatives: a wrapper around the
 *        isothermal flash (Opm::PTFlash) that returns the temperature and the flashed
 *        state with derivatives wrt the variables of the fluid state it is given
 *        (pressure, enthalpy and overall composition).
 *
 * Opm::PHFlash returns values only: its temperature is a constant, found by Newton stages and a
 * bracket search over many isothermal flashes, so it cannot be used in a Newton assembly. It is
 * used here only as a fallback for the temperature (eos_departure model, if the Newton iteration
 * does not converge), and as the reference of the tests. PHFlash.hpp is not changed, but the residual
 * enthalpy that its first Newton stage uses (MixtureEnthalpy::departurePhaseEnthalpy) is now in closed
 * form, the one that this class uses. This class uses the implicit function theorem instead:
 *
 *   r(T, p, z) = H(T, p, z) - h = 0   =>   T = T* - r(T*, p, z) / H_T   (one Newton step in the arithmetic
 *                                                                        of the arguments)
 *
 * With T* the solution at the values of the arguments, the temperature T of the argument
 * type carries dT/dh = 1/H_T, dT/dp = -H_p/H_T and dT/dz_i = -H_zi/H_T, wrt whatever derivatives p, h
 * and z carry. The state is then flashed once by PTFlash with the thermal derivatives (PTFlash<..., true>),
 * which propagates the derivatives of p, T and z into the phase split, the compositions and the
 * K values.
 *
 * Caloric enthalpy model (EnthalpyModel::caloric). H = sum_i z_i h_i(T) does not depend on the phase
 * split nor on the pressure, so T* is found by a safeguarded Newton iteration on the cp polynomials without
 * any flash (H_T is the heat capacity of the mixture), and the whole call is one isothermal flash. The result is
 * the same as that of PHFlash: the same interval (limited to the fit range of every cp polynomial) and the same
 * acceptance (h has to be attained inside it).
 *
 * EOS departure model (EnthalpyModel::eos_departure). H also has the residual enthalpy of the phases, which
 * depends on the phase split, the compositions and the pressure. The iteration is a Newton iteration on T
 * where every step flashes the state at the trial temperature with the thermal derivatives of PTFlash (an
 * internal state with p, T, z as the AD variables), so that H_T, H_p and H_z are the total derivatives of
 * the flashed enthalpy, with the split and the compositions moving with T. The caloric part of H is in AD arithmetic
 * of that state. The residual of a phase is that of Opm::MixtureEnthalpy::departurePhaseEnthalpy, evaluated in the
 * arithmetic of that state, so its derivatives wrt T, p and w are complete. The start
 * is the caloric temperature, and a warm start is the previous split. If the iteration does not converge
 * (it limits the step and stays inside the interval), PHFlash is used to find T* and one flash gives the derivatives.
 *
 * Contract:
 *  - the fluid state's value type is a DenseAd::Evaluation (as for PTFlash);
 *  - every flash and the eos_departure enthalpy use the component properties and the equation of state of the
 *    state's EOS region;
 *  - in: the pressure of the oil and gas phases and the overall mole fractions z (moleFraction(compIdx)), all
 *    with their derivatives; hSpec, the specified molar enthalpy [J/mol] on the datum of MixtureEnthalpy, with its
 *    derivatives. If useSeed is set the K values and L of the state are the start of the isothermal flash (a
 *    previous solution), otherwise Wilson K values and a cold start. A seed with 0 < L < 1 makes PTFlash start from that
 *    split without its stability test (PHFlash's own warm start does not do this). The solution can have another number
 *    of phases than the seed: a seeded step across a bubble or a dew point finds the single phase, with both enthalpy
 *    models (test SeededStepAcrossABubbleOrDewPoint). A state with L = 0 or L = 1 is no seed.
 *    The K values of the seed are those of the split: K_i = y_i / x_i, set by the caller (setKvalue), as the converged
 *    solution of an earlier call gives them. The K values that a state flashed by PTFlash carries are the ones it was seeded
 *    with (often Wilson), not the converged ratios: for such a state set K_i = y_i / x_i of its phase compositions, as
 *    recordSplit_ does, before it is a seed. The compositions of the state are not read.
 *  - Under the EOS departure model the derivatives of the temperature come from the oil pressure and from
 *    z_0 ... z_(n-2) only. The last component is the dependent one, z_(n-1) = 1 - sum of the others, so a state whose
 *    z_(n-1) carries other derivatives is not supported. The pressure of the gas phase is not used for the
 *    temperature either, so both phases need the same pressure (with its derivatives). The derivatives of the phase
 *    split, the compositions and the K values (the final isothermal flash) follow from all that the state carries. Both
 *    conditions are checked: a state that does not follow them makes solve() throw std::logic_error.
 *  - out, true: temperature (all phases), L, K and the phase compositions with derivatives.
 *    false: no solution (all-zero cp table, empty interval, h not attained inside the interval, a failed
 *    flash); the state is not valid. A std::runtime_error or Dune::FMatrixError of the isothermal flash is a
 *    failure, a std::logic_error propagates.
 */
#ifndef OPM_PH_FLASH_DERIVATIVES_HPP
#define OPM_PH_FLASH_DERIVATIVES_HPP

#include <opm/material/common/MathToolbox.hpp>
#include <opm/material/components/ComponentCp.hpp>
#include <opm/material/constraintsolvers/MixtureEnthalpy.hpp>
#include <opm/material/constraintsolvers/PHFlash.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>

#include <dune/common/fmatrix.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace Opm {

template <class Scalar, class FluidSystem>
struct PHFlashDerivatives {
    static constexpr int numComponents = FluidSystem::numComponents;

    using Config = PHFlashConfig<Scalar, numComponents>;
    using Enthalpy = MixtureEnthalpy<Scalar, FluidSystem>;

    /*!
     * \brief Solve H(p, T, z) = hSpec for T and flash the state at the solution, with derivatives.
     *
     * \param[in,out] fluidState see the file documentation
     * \param hSpec specified molar mixture enthalpy [J/mol], with derivatives
     * \param cfg the enthalpy model and the temperature interval (as for PHFlash)
     * \param twoPhaseMethod Two phase method to use
     * \param ptTolerance pT tolerance
     * \param useSeed use the K values and L of the state as the start of the first isothermal flash
     * \param temperatureGuess if positive, the start of the Newton iteration on T (a previous solution) [K]
     * \param verbosity Verbosity level
     * \return true on success
     */
    template <class FluidState>
    static bool solve(FluidState& fluidState,
                      const typename FluidState::ValueType& hSpec,
                      const Config& cfg,
                      const PTFlashMethod twoPhaseMethod,
                      const Scalar ptTolerance,
                      const bool useSeed = false,
                      const Scalar temperatureGuess = Scalar(-1),
                      const int verbosity = 0)
    {
        if (cfg.model == EnthalpyModel::eos_departure) {
            checkDerivativeConvention_(fluidState);
        }

        // an all-zero cp table (see PHFlash::solve) or an empty interval: no solution
        Scalar tLo = 0.0, tHi = 0.0;
        if (!searchInterval_(cfg, tLo, tHi)) {
            return false;
        }

        std::array<Scalar, numComponents> z{};
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            z[compIdx] = getValue(fluidState.moleFraction(compIdx));
        }
        const Scalar h0 = getValue(hSpec);

        Scalar T = 0.0;
        if (!startTemperature_(z, h0, cfg, tLo, tHi, temperatureGuess, T)) {
            return false;
        }

        using ValueType = typename FluidState::ValueType;
        ValueType temperature;
        // K values and L of the last isothermal flash of the Newton iteration, a start for the final one
        std::array<Scalar, numComponents> K{};
        Scalar L = -1.0;
        bool haveSplit = false;

        if (cfg.model == EnthalpyModel::caloric) {
            // the temperature with derivatives: one Newton step in the arithmetic of the arguments (the implicit function theorem)
            const ValueType Tstar(T);
            ValueType hMix(0.0);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                hMix += fluidState.moleFraction(compIdx) * cfg.cpTable[compIdx].enthalpyIntegral(Tstar);
            }
            const Scalar slope = heatCapacity_(z, cfg, T);
            if (!(slope > 0.0)) {
                return false;
            }
            temperature = Tstar - (hMix - hSpec) / slope;
        }
        else {
            std::array<Scalar, numComponents + 1> sensitivity{};   // dH/dp, dH/dT, dH/dz_0 ..
            Scalar Tnew = 0.0;
            bool converged = newton_(fluidState, h0, cfg, twoPhaseMethod, ptTolerance, useSeed, tLo, tHi, T, z,
                                     Tnew, sensitivity, K, L, haveSplit, verbosity);
            if (!converged) {
                // PHFlash finds the temperature (on a copy: it changes the state), one flash gives the derivatives
                FluidState copy = fluidState;
                const bool ok = PHFlash<Scalar, FluidSystem>::solve(copy, h0, cfg, twoPhaseMethod, ptTolerance, verbosity);
                if (!ok) {
                    return false;
                }
                Tnew = getValue(copy.temperature(0));
                haveSplit = false;
                if (!evaluate_(fluidState, Tnew, z, h0, cfg, twoPhaseMethod, ptTolerance, false, K, L, haveSplit,
                               sensitivity, verbosity).has_value()) {
                    return false;
                }
            }
            const Scalar HT = sensitivity[1];
            if (!(HT > 0.0)) {
                return false;
            }
            // T = Tnew + (h - h0) / H_T - H_p / H_T (p - p0) - sum_i H_zi / H_T (z_i - z_i0), i < numComponents - 1
            const auto& pEv = fluidState.pressure(FluidSystem::oilPhaseIdx);
            temperature = ValueType(Tnew) + (hSpec - h0) / HT - (pEv - getValue(pEv)) * (sensitivity[0] / HT);
            for (int compIdx = 0; compIdx < numComponents - 1; ++compIdx) {
                const auto& zi = fluidState.moleFraction(compIdx);
                temperature -= (zi - getValue(zi)) * (sensitivity[2 + compIdx] / HT);
            }
        }
        fluidState.setTemperature(temperature);

        // Start of the final isothermal flash
        if (haveSplit) {
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fluidState.setKvalue(compIdx, ValueType(K[compIdx]));
            }
            fluidState.setLvalue(ValueType(L));
        }
        else if (!useSeed || cfg.model != EnthalpyModel::caloric) {
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fluidState.setKvalue(compIdx, fluidState.wilsonK_(compIdx));
            }
            fluidState.setLvalue(ValueType(-1.0));
        }

        const bool seeded = haveSplit || (useSeed && cfg.model == EnthalpyModel::caloric);
        const auto flash = [&]() { return tryPtFlash_(fluidState, twoPhaseMethod, ptTolerance, verbosity); };
        if (flash()) {
            return true;
        }
        if (!seeded) {
            return false;
        }
        // a flash that fails from the seed is repeated from the cold start
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            fluidState.setKvalue(compIdx, fluidState.wilsonK_(compIdx));
        }
        fluidState.setLvalue(ValueType(-1.0));
        return flash();
    }

    //! The solution of solveValues(): the temperature and the split (L, and K if the state has two phases)
    struct Solution
    {
        Scalar temperature = 0.0;
        Scalar L = -1.0;
        bool hasSplit = false;
        std::array<Scalar, numComponents> K{};
    };

    /*!
     * \brief The temperature and the split of the solution of solve() at the values of the arguments, without derivatives and
     *        without the final flash of the state: the same iteration (start, seeds, fallback to PHFlash), but nothing is
     *        computed for the derivatives of the result. For callers that need the phase region and the starting values for the
     *        next solution (the update limiter of a Newton method), not the state.
     *
     * \param fluidState the pressure and the overall mole fractions (values are used); the K values and L if useSeed is set
     * \param h0 Initial entalphy
     * \param cfg the enthalpy model and the temperature interval (as for PHFlash)
     * \param twoPhaseMethod Two phase method to use
     * \param ptTolerance pT tolerance
     * \param useSeed use the K values and L of the state as the start of the first isothermal flash
     * \param temperatureGuess Initial temperature guess
     * \param verbosity Verbosity level
     * \return nothing where solve() would return false
     */
    template <class FluidState>
    static std::optional<Solution> solveValues(const FluidState& fluidState,
                                               const Scalar h0,
                                               const Config& cfg,
                                               const PTFlashMethod twoPhaseMethod,
                                               const Scalar ptTolerance,
                                               const bool useSeed = false,
                                               const Scalar temperatureGuess = Scalar(-1),
                                               const int verbosity = 0)
    {
        Scalar tLo = 0.0, tHi = 0.0;
        if (!searchInterval_(cfg, tLo, tHi)) {
            return std::nullopt;
        }
        std::array<Scalar, numComponents> z{};
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            z[compIdx] = getValue(fluidState.moleFraction(compIdx));
        }

        Scalar T = 0.0;
        if (!startTemperature_(z, h0, cfg, tLo, tHi, temperatureGuess, T)) {
            return std::nullopt;
        }

        Solution sol;
        std::array<Scalar, numComponents> K{};
        Scalar L = -1.0, Lvalue = -1.0;
        bool haveSplit = false;
        Scalar Tsolution = T;
        if (cfg.model != EnthalpyModel::caloric) {
            std::array<Scalar, numComponents + 1> sensitivity{};
            const bool converged = newton_(fluidState, h0, cfg, twoPhaseMethod, ptTolerance, useSeed, tLo, tHi, T, z,
                                           Tsolution, sensitivity, K, L, haveSplit, verbosity, &Lvalue);
            if (!converged) {
                // PHFlash finds the temperature (on a copy: it changes the state), one flash gives the split
                FluidState copy = fluidState;
                if (!PHFlash<Scalar, FluidSystem>::solve(copy, h0, cfg, twoPhaseMethod, ptTolerance, verbosity)) {
                    return std::nullopt;
                }
                Tsolution = getValue(copy.temperature(0));
                haveSplit = false;
                if (!flashSplit_(fluidState, Tsolution, z, twoPhaseMethod, ptTolerance, false, K, L, haveSplit, Lvalue,
                                 verbosity)) {
                    return std::nullopt;
                }
            }
        }
        else {
            // the caloric model: the one isothermal flash, from the seed of the state if useSeed is set, as solve() does
            if (useSeed) {
                loadSeed_(fluidState, K, L, haveSplit);
            }
            if (!flashSplit_(fluidState, Tsolution, z, twoPhaseMethod, ptTolerance, useSeed, K, L, haveSplit, Lvalue,
                             verbosity)) {
                return std::nullopt;
            }
        }
        sol.temperature = Tsolution;
        sol.L = Lvalue;
        sol.hasSplit = haveSplit;
        sol.K = K;
        return sol;
    }

    /*!
     * \brief Molar enthalpy [J/mol] of the phase phaseIdx of a state flashed by solve(), with the derivatives of the state, under
     *        the model of cfg: the caloric part and, for eos_departure, the residual part (on the own cubic root of a
     *        two-phase state, on the root of lower Gibbs energy for the phase that is present in a single-phase state; an
     *        absent phase gets its caloric part only: its weight is zero).
     */
    template <class FluidState>
    static typename FluidState::ValueType phaseEnthalpy(const FluidState& state, const unsigned phaseIdx, const Config& cfg)
    {
        if (cfg.model != EnthalpyModel::eos_departure) {
            return Enthalpy::phaseEnthalpy(state, phaseIdx, cfg.cpTable);
        }
        const Scalar Lv = getValue(state.L());
        if (Lv > 0.0 && Lv < 1.0) {
            return Enthalpy::departurePhaseEnthalpy(state, phaseIdx, cfg.cpTable);
        }
        if ((Lv > 0.0) == (phaseIdx == static_cast<unsigned>(FluidSystem::oilPhaseIdx))) {
            // the phase of a single-phase state: on the root of lower Gibbs energy, not on that of its label
            return Enthalpy::departurePhaseEnthalpy(state, phaseIdx, Enthalpy::stableRootIdx(state, phaseIdx),
                                                    cfg.cpTable);
        }
        return Enthalpy::phaseEnthalpy(state, phaseIdx, cfg.cpTable);   // the absent phase: its weight is zero
    }

    //! The phase index (oil: the liquid root, gas: the vapour root) of the cubic root of lower Gibbs energy of a single phase of
    //! composition w at (T, p). A single-phase state is labelled by a correlation that does not look at the pressure; the
    //! phase enthalpy of a simulator needs the root that is stable. Where the cubic has a single root the two roots coincide and
    //! the answer is oil.
    static unsigned stableRootPhase(const Scalar T, const Scalar p, const std::array<Scalar, numComponents>& w, const unsigned eosRegionIdx)
    {
        CompositionalFluidState<Scalar, FluidSystem> state;
        state.setEosRegionIndex(eosRegionIdx);
        state.setTemperature(T);
        state.setPressure(FluidSystem::oilPhaseIdx, p);
        state.setPressure(FluidSystem::gasPhaseIdx, p);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            state.setMoleFraction(FluidSystem::oilPhaseIdx, compIdx, w[compIdx]);
        }
        return Enthalpy::stableRootIdx(state, FluidSystem::oilPhaseIdx);
    }

private:
    // the internal state of the Newton iteration: the AD variables are p (slot 0), T (slot 1) and z_0 .. z_{n-2}
    using InternalEval = DenseAd::Evaluation<Scalar, numComponents + 1>;
    using InternalState = CompositionalFluidState<InternalEval, FluidSystem>;

    //! The derivatives of the temperature are built from the oil pressure and z_0 ... z_(n-2) (see the file documentation). A state
    //! that does not follow that convention would get wrong derivatives without any message, so it is refused (std::logic_error).
    template <class FluidState>
    static void checkDerivativeConvention_(const FluidState& fluidState)
    {
        const auto negligible = [](const auto& difference) {
            if (std::abs(getValue(difference)) > 1e-12) {
                return false;
            }
            for (int i = 0; i < difference.size(); ++i) {
                if (std::abs(difference.derivative(i)) > 1e-12) {
                    return false;
                }
            }
            return true;
        };
        if (!negligible(fluidState.pressure(FluidSystem::gasPhaseIdx) - fluidState.pressure(FluidSystem::oilPhaseIdx))) {
            throw std::logic_error("PHFlashDerivatives: the oil and gas pressures must be the same variable (value and derivatives)");
        }
        auto dependent = fluidState.moleFraction(numComponents - 1);
        dependent -= 1.0;
        for (int compIdx = 0; compIdx < numComponents - 1; ++compIdx) {
            dependent += fluidState.moleFraction(compIdx);
        }
        if (!negligible(dependent)) {
            throw std::logic_error("PHFlashDerivatives: the last mole fraction must be 1 - the sum of the others (value and derivatives)");
        }
    }

    //! the temperature interval of the search: where every cp polynomial is inside its fit range; false for an all-zero table or
    //! an empty interval
    static bool searchInterval_(const Config& cfg, Scalar& tLo, Scalar& tHi)
    {
        Scalar cpMagnitude = 0.0;
        for (const auto& cp : cfg.cpTable) {
            cpMagnitude += std::abs(cp.c0) + std::abs(cp.c1) + std::abs(cp.c2) + std::abs(cp.c3);
        }
        if (!(cpMagnitude > 0.0)) {
            return false;
        }
        tLo = cfg.tempMin;
        tHi = cfg.tempMax;
        for (const auto& cp : cfg.cpTable) {
            tLo = std::max(tLo, cp.minTemperature);
            tHi = std::min(tHi, cp.maxTemperature);
        }
        return tLo < tHi;
    }

    //! The temperature the solution starts from: the caloric temperature for the caloric model (false where h0 is not attained, which
    //! is no solution); for the departure model the guess (a previous solution, if there is one inside the interval) or else the
    //! caloric temperature, or the middle of the interval where the caloric enthalpy is not attained (the departure may shift H).
    static bool startTemperature_(const std::array<Scalar, numComponents>& z, const Scalar h0, const Config& cfg, const Scalar tLo,
                                  const Scalar tHi, const Scalar temperatureGuess, Scalar& T)
    {
        if (cfg.model != EnthalpyModel::caloric && temperatureGuess > tLo && temperatureGuess < tHi) {
            T = temperatureGuess;
            return true;
        }
        if (caloricTemperature_(z, h0, cfg, tLo, tHi, temperatureGuess, T)) {
            return true;
        }
        if (cfg.model == EnthalpyModel::caloric) {
            return false;
        }
        T = 0.5 * (tLo + tHi);
        return true;
    }

    //! The isothermal flash of the state, with the failures that mean "no solution" (a std::runtime_error or a Dune::FMatrixError)
    //! as false; any other exception propagates.
    template <class State>
    static bool tryPtFlash_(State& state, const PTFlashMethod twoPhaseMethod, const Scalar ptTolerance, const int verbosity)
    {
        try {
            PTFlash<Scalar, FluidSystem, true>::solve(state, twoPhaseMethod, ptTolerance, verbosity);
            return true;
        }
        catch (const std::runtime_error&) {
        }
        catch (const Dune::FMatrixError&) {
        }
        return false;
    }

    //! Keeps the split of a flashed state as the start of the next flash: L, and for a two-phase state the K values, which are the
    //! ratios of the converged compositions (K() of a flashed state is the seed of the flash, not a result). haveSplit tells whether
    //! the state has two phases. A component that is absent in both phases (z_i = 0) keeps its K.
    template <class State>
    static void recordSplit_(const State& state, std::array<Scalar, numComponents>& K, Scalar& L, bool& haveSplit)
    {
        const Scalar Lv = getValue(state.L());
        haveSplit = Lv > 0.0 && Lv < 1.0;
        if (!haveSplit) {
            return;
        }
        L = Lv;
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            const Scalar x = getValue(state.moleFraction(FluidSystem::oilPhaseIdx, compIdx));
            const Scalar y = getValue(state.moleFraction(FluidSystem::gasPhaseIdx, compIdx));
            if (x > 0.0 && std::isfinite(y / x)) {
                K[compIdx] = y / x;
            }
        }
    }

    //! the isothermal flash at the temperature T of the pressure and composition z of the state, for the split (values only); from
    //! the seed K, L if useSeed and haveSplit, repeated cold if that fails
    template <class FluidState>
    static bool flashSplit_(const FluidState& fluidState, const Scalar T, const std::array<Scalar, numComponents>& z,
                            const PTFlashMethod twoPhaseMethod, const Scalar ptTolerance, const bool useSeed, std::array<Scalar, numComponents>& K, Scalar& L, bool& haveSplit,
                            Scalar& liquidFraction, const int verbosity)
    {
        InternalState state;
        state.setEosRegionIndex(fluidState.eosRegionIndex());
        const Scalar p = getValue(fluidState.pressure(FluidSystem::oilPhaseIdx));
        state.setPressure(FluidSystem::oilPhaseIdx, InternalEval(p));
        state.setPressure(FluidSystem::gasPhaseIdx, InternalEval(p));
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            state.setMoleFraction(compIdx, InternalEval(z[compIdx]));
        }
        state.setTemperature(InternalEval(T));
        const auto flash = [&]() { return tryPtFlash_(state, twoPhaseMethod, ptTolerance, verbosity); };
        bool flashed = false;
        if (useSeed && haveSplit) {
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                state.setKvalue(compIdx, InternalEval(K[compIdx]));
            }
            state.setLvalue(InternalEval(L));
            flashed = flash();
        }
        if (!flashed) {
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                state.setKvalue(compIdx, state.wilsonK_(compIdx));
            }
            state.setLvalue(InternalEval(-1.0));
            if (!flash()) {
                return false;
            }
        }
        liquidFraction = getValue(state.L());
        recordSplit_(state, K, L, haveSplit);
        return true;
    }

    static Scalar enthalpyCaloric_(const std::array<Scalar, numComponents>& z, const Config& cfg, const Scalar T)
    {
        Scalar h = 0.0;
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            h += z[compIdx] * cfg.cpTable[compIdx].enthalpyIntegral(T);
        }
        return h;
    }

    static Scalar heatCapacity_(const std::array<Scalar, numComponents>& z, const Config& cfg, const Scalar T)
    {
        Scalar cp = 0.0;
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            cp += z[compIdx] * cfg.cpTable[compIdx].heatCapacity(T);
        }
        return cp;
    }

    //! safeguarded Newton iteration for the caloric H(T) = h0 on [tLo, tHi]; false if h0 is not attained there
    static bool caloricTemperature_(const std::array<Scalar, numComponents>& z, const Scalar h0, const Config& cfg,
                                    const Scalar tLo, const Scalar tHi, const Scalar guess, Scalar& result)
    {
        if (!(enthalpyCaloric_(z, cfg, tLo) <= h0 && h0 <= enthalpyCaloric_(z, cfg, tHi))) {
            return false;
        }
        Scalar lo = tLo, hi = tHi;
        Scalar T = guess > tLo && guess < tHi ? guess : 0.5 * (tLo + tHi);
        for (int it = 0; it < cfg.maxIterations; ++it) {
            const Scalar r = enthalpyCaloric_(z, cfg, T) - h0;
            if (r > 0.0) {
                hi = T;
            }
            else {
                lo = T;
            }
            const Scalar slope = heatCapacity_(z, cfg, T);
            Scalar next = slope > 0.0 ? T - r / slope : 0.5 * (lo + hi);
            if (!(next > lo && next < hi)) {
                next = 0.5 * (lo + hi);
            }
            const bool done = std::abs(next - T) <= cfg.temperatureTolerance || hi - lo <= cfg.temperatureTolerance;
            T = next;
            if (done) {
                result = T;
                return true;
            }
        }
        return false;
    }

    //! the molar enthalpy of a flashed state under the model of cfg, with derivatives (as MixtureEnthalpy::mixtureEnthalpy, which
    //! returns values): the phases weighted by L, the phase that is absent has its weight zero
    template <class State>
    static typename State::ValueType mixtureEnthalpy_(const State& state, const Config& cfg)
    {
        const auto& L = state.L();
        return L * phaseEnthalpy(state, FluidSystem::oilPhaseIdx, cfg)
            + (1.0 - L) * phaseEnthalpy(state, FluidSystem::gasPhaseIdx, cfg);
    }

    /*!
     * \brief Flash a state with the AD variables (p, T, z) at the temperature T and compute r = H - h and the sensitivities
     *        dH/dp, dH/dT, dH/dz_i of the flashed enthalpy (departure model) in `sensitivity`. Returns r, or nothing where the
     *        flash fails. K, L receive the split of a two-phase result (haveSplit).
     */
    template <class FluidState>
    static std::optional<Scalar> evaluate_(const FluidState& fluidState, const Scalar T,
                                           const std::array<Scalar, numComponents>& z, const Scalar h0, const Config& cfg,
                                           const PTFlashMethod twoPhaseMethod, const Scalar ptTolerance, const bool useSeed, std::array<Scalar, numComponents>& K, Scalar& L, bool& haveSplit,
                                           std::array<Scalar, numComponents + 1>& sensitivity, const int verbosity,
                                           Scalar* liquidFraction = nullptr)
    {
        InternalState state;
        state.setEosRegionIndex(fluidState.eosRegionIndex());
        const Scalar p = getValue(fluidState.pressure(FluidSystem::oilPhaseIdx));
        const InternalEval pEv = InternalEval::createVariable(p, 0);
        state.setPressure(FluidSystem::oilPhaseIdx, pEv);
        state.setPressure(FluidSystem::gasPhaseIdx, pEv);
        InternalEval sum = 0.0;
        for (int compIdx = 0; compIdx < numComponents - 1; ++compIdx) {
            const InternalEval zi = InternalEval::createVariable(z[compIdx], 2 + compIdx);
            state.setMoleFraction(compIdx, zi);
            sum += zi;
        }
        state.setMoleFraction(numComponents - 1, 1.0 - sum);
        state.setTemperature(InternalEval::createVariable(T, 1));

        const auto seedCold = [&]() {
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                state.setKvalue(compIdx, state.wilsonK_(compIdx));
            }
            state.setLvalue(InternalEval(-1.0));
        };

        try {
            bool flashed = false;
            if (useSeed && haveSplit) {
                // a flash that fails from the seed is repeated from the cold start
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    state.setKvalue(compIdx, InternalEval(K[compIdx]));
                }
                state.setLvalue(InternalEval(L));
                flashed = tryPtFlash_(state, twoPhaseMethod, ptTolerance, verbosity);
            }
            if (!flashed) {
                seedCold();
                PTFlash<Scalar, FluidSystem, true>::solve(state, twoPhaseMethod, ptTolerance, verbosity);
            }
            const InternalEval H = mixtureEnthalpy_(state, cfg);
            const Scalar r = H.value() - h0;
            if (!std::isfinite(r)) {
                return std::nullopt;
            }
            for (int v = 0; v < numComponents + 1; ++v) {
                sensitivity[v] = H.derivative(v);
            }
            if (liquidFraction) {
                *liquidFraction = getValue(state.L());
            }
            recordSplit_(state, K, L, haveSplit);
            return r;
        }
        catch (const std::runtime_error&) {
        }
        catch (const Dune::FMatrixError&) {
        }
        return std::nullopt;
    }

    //! The K values and L of the state as the start of the isothermal flash, if the state has two phases (0 < L < 1): what useSeed
    //! asks for. haveSplit tells whether there is a split to start from. K is taken as it is set in the state: the converged
    //! ratios y_i / x_i, which the caller has to set (see the contract at the top of the file).
    template <class FluidState>
    static void loadSeed_(const FluidState& fluidState, std::array<Scalar, numComponents>& K, Scalar& L, bool& haveSplit)
    {
        const Scalar Ls = getValue(fluidState.L());
        haveSplit = Ls > 0.0 && Ls < 1.0;
        if (haveSplit) {
            L = Ls;
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                K[compIdx] = getValue(fluidState.K(compIdx));
            }
        }
    }

    /*!
     * \brief Newton iteration on T for the departure model, from the temperature T (the caloric one). The step is limited, and
     *        the iterate stays inside a bracket of the root kept from the sign of the residual (bisection where the Newton step
     *        leaves it). At most cfg.maxIterations iterations.
     * \return true on convergence: Tnew is the temperature (within the temperature tolerance) and `sensitivity` the
     *         derivatives of H at the last evaluated temperature
     */
    template <class FluidState>
    static bool newton_(const FluidState& fluidState, const Scalar h0, const Config& cfg, const PTFlashMethod twoPhaseMethod,
                        const Scalar ptTolerance, const bool useSeed, const Scalar tLo,
                        const Scalar tHi, Scalar T, const std::array<Scalar, numComponents>& z, Scalar& Tnew,
                        std::array<Scalar, numComponents + 1>& sensitivity, std::array<Scalar, numComponents>& K, Scalar& L,
                        bool& haveSplit, const int verbosity, Scalar* liquidFraction = nullptr)
    {
        const Scalar maxStep = 0.25 * (tHi - tLo);
        if (useSeed) {
            loadSeed_(fluidState, K, L, haveSplit);
        }
        // The bracket [lo, hi] of the root, kept from the sign of the residual as in caloricTemperature_: H increases with T, but
        // where T crosses a phase boundary H(T) has a kink and a Newton step can jump across it again and again.
        Scalar lo = tLo, hi = tHi;
        for (int it = 0; it < cfg.maxIterations; ++it) {
            const auto r = evaluate_(fluidState, T, z, h0, cfg, twoPhaseMethod, ptTolerance, true, K, L, haveSplit,
                                     sensitivity, verbosity, liquidFraction);
            if (!r) {
                return false;
            }
            const Scalar HT = sensitivity[1];
            if (!(HT > 0.0)) {
                return false;
            }
            if (*r > 0.0) {
                hi = std::min(hi, T);
            }
            else {
                lo = std::max(lo, T);
            }
            Scalar step = -(*r) / HT;
            step = std::clamp(step, -maxStep, maxStep);
            Tnew = T + step;
            // a step that leaves the bracket is bisected. A step within the temperature tolerance is not: there the sign of the
            // residual is only as good as the isothermal flash, and a bracket that is wrong by that noise must not replace the
            // Newton step of an iteration that has converged.
            if (!(Tnew > lo && Tnew < hi) && std::abs(step) > cfg.temperatureTolerance) {
                Tnew = 0.5 * (lo + hi);
                step = Tnew - T;
            }
            // as PHFlash: the step is small and the enthalpy is matched (a large H_T, near a saturation jump, can make a small step a large residual)
            if (std::abs(step) <= cfg.temperatureTolerance && std::abs(*r) <= cfg.enthalpyTolerance) {
                return true;
            }
            if (hi - lo <= cfg.temperatureTolerance) {
                return false;   // the bracket closed on a jump of H without a root
            }
            T = Tnew;
        }
        return false;
    }
};

} // namespace Opm

#endif
