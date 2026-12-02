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
 * Opm::PHFlash is not changed. It returns values only: its temperature is a constant and it
 * needs a bracket search over many isothermal flashes, so it cannot be used in a Newton assembly.
 * It is used here only as a fallback for the temperature (eos_departure model, if the Newton
 * iteration does not converge). This class uses the implicit function theorem instead:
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
 * of that state. The residual of a phase, -R T^2 d/dT sum_i w_i ln(phi_i) of Opm::MixtureEnthalpy (reproduced here, that
 * class is not changed), has its partial derivatives wrt (T, p, w) by central differences of that closed
 * form, and enters the total derivative through the derivatives of T, p and w of the state (chain rule). The start
 * is the caloric temperature, and a warm start is the previous split. If the iteration does not converge
 * (it limits the step and stays inside the interval), PHFlash is used to find T* and one flash gives the derivatives.
 *
 * Contract:
 *  - the fluid state's value type is a DenseAd::Evaluation (as for PTFlash);
 *  - in: the pressure of the oil and gas phases and the overall mole fractions z (moleFraction(compIdx)), all
 *    with their derivatives; hSpec, the specified molar enthalpy [J/mol] on the datum of MixtureEnthalpy, with its
 *    derivatives. If useSeed is set the K values and L of the state are the start of the isothermal flash (a
 *    previous solution), otherwise Wilson K values and a cold start.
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

#include <opm/material/Constants.hpp>
#include <opm/material/common/MathToolbox.hpp>
#include <opm/material/components/ComponentCp.hpp>
#include <opm/material/constraintsolvers/MixtureEnthalpy.hpp>
#include <opm/material/constraintsolvers/PHFlash.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>

#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>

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

    /*!
     * \brief Solve H(p, T, z) = hSpec for T and flash the state at the solution, with derivatives.
     *
     * \param[in,out] fluidState see the file documentation
     * \param hSpec specified molar mixture enthalpy [J/mol], with derivatives
     * \param cfg the enthalpy model and the temperature interval (as for PHFlash)
     * \param useSeed use the K values and L of the state as the start of the first isothermal flash
     * \param temperatureGuess if positive, the start of the Newton iteration on T (a previous solution) [K]
     * \return true on success
     */
    template <class FluidState>
    static bool solve(FluidState& fluidState,
                      const typename FluidState::ValueType& hSpec,
                      const Config& cfg,
                      const PTFlashMethod twoPhaseMethod,
                      const Scalar ptTolerance,
                      const unsigned eosRegionIdx,
                      const bool useSeed = false,
                      const Scalar temperatureGuess = Scalar(-1),
                      const int verbosity = 0)
    {
        if (cfg.model == EnthalpyModel::eos_departure) {
            checkDerivativeConvention_(fluidState);
        }

        // An all-zero table makes H identically zero (see PHFlash::solve).
        Scalar cpMagnitude = 0.0;
        for (const auto& cp : cfg.cpTable) {
            cpMagnitude += std::abs(cp.c0) + std::abs(cp.c1) + std::abs(cp.c2) + std::abs(cp.c3);
        }
        if (!(cpMagnitude > 0.0)) {
            return false;
        }

        // The search interval: where every cp polynomial is inside its fit range.
        Scalar tLo = cfg.tempMin;
        Scalar tHi = cfg.tempMax;
        for (const auto& cp : cfg.cpTable) {
            tLo = std::max(tLo, cp.minTemperature);
            tHi = std::min(tHi, cp.maxTemperature);
        }
        if (!(tLo < tHi)) {
            return false;
        }

        std::array<Scalar, numComponents> z{};
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            z[compIdx] = getValue(fluidState.moleFraction(compIdx));
        }
        const Scalar h0 = getValue(hSpec);

        // the temperature: the caloric solution for the caloric model; the start of the iteration for the departure model, which
        // is the guess (a previous solution, if there is one) or else the caloric temperature
        Scalar T = 0.0;
        const bool guessInside = temperatureGuess > tLo && temperatureGuess < tHi;
        if (cfg.model != EnthalpyModel::caloric && guessInside) {
            T = temperatureGuess;
        }
        else if (!caloricTemperature_(z, h0, cfg, tLo, tHi, temperatureGuess, T)) {
            if (cfg.model == EnthalpyModel::caloric) {
                return false;
            }
            // with the departure the caloric enthalpy need not be attained, start in the middle
            T = 0.5 * (tLo + tHi);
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
            std::array<Scalar, numComponents + 2> sensitivity{};   // dH/dp, dH/dT, dH/dz_0 ..
            Scalar Tnew = 0.0;
            bool converged = newton_(fluidState, h0, cfg, twoPhaseMethod, ptTolerance, eosRegionIdx, useSeed, tLo, tHi, T, z,
                                     Tnew, sensitivity, K, L, haveSplit, verbosity);
            if (!converged) {
                // PHFlash finds the temperature (on a copy: it changes the state), one flash gives the derivatives
                FluidState copy = fluidState;
                const bool ok = PHFlash<Scalar, FluidSystem>::solve(copy, h0, cfg, twoPhaseMethod, ptTolerance, eosRegionIdx, verbosity);
                if (!ok) {
                    return false;
                }
                Tnew = getValue(copy.temperature(0));
                haveSplit = false;
                if (!evaluate_(fluidState, Tnew, z, h0, cfg, twoPhaseMethod, ptTolerance, eosRegionIdx, false, K, L, haveSplit,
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
                fluidState.setKvalue(compIdx, fluidState.wilsonK_(compIdx, eosRegionIdx));
            }
            fluidState.setLvalue(ValueType(-1.0));
        }

        const bool seeded = haveSplit || (useSeed && cfg.model == EnthalpyModel::caloric);
        const auto flash = [&]() {
            try {
                PTFlash<Scalar, FluidSystem, true>::solve(fluidState, twoPhaseMethod, ptTolerance, eosRegionIdx, verbosity);
                return true;
            }
            catch (const std::runtime_error&) {
            }
            catch (const Dune::FMatrixError&) {
            }
            return false;
        };
        if (flash()) {
            return true;
        }
        if (!seeded) {
            return false;
        }
        // a flash that fails from the seed is repeated from the cold start
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            fluidState.setKvalue(compIdx, fluidState.wilsonK_(compIdx, eosRegionIdx));
        }
        fluidState.setLvalue(ValueType(-1.0));
        return flash();
    }

    //! The residual (departure) enthalpy of one phase [J/mol] and its partial derivatives wrt T, p and the mole fractions w_i
    struct ResidualEnthalpy
    {
        Scalar value = 0.0;
        Scalar dT = 0.0;
        Scalar dp = 0.0;
        std::array<Scalar, numComponents> dw{};
    };

    //! Whether the partial derivatives of the residual enthalpy are analytic (one evaluation in AD arithmetic, the default) or central
    //! finite differences of the closed form (the reference)
    static inline bool analyticDeparture = true;

    /*!
     * \brief The residual enthalpy of the composition w on the cubic root rootIdx at (T, p) and its partial derivatives.
     *
     * Analytic: with Z the compressibility factor of the root, A and B the (dimensionless) attraction and co-volume parameters of the
     * mixture, m1 and m2 the constants of the equation of state and c its volume translation,
     *   H_res = R T [ (Z - 1) - (T dA/dT + A) / ((m1 - m2) B) ln((Z + m2 B) / (Z + m1 B)) ] - p c,
     * evaluated once with T, p and w as the AD variables. T dA/dT follows from the temperature dependence of the attraction
     * parameters of the components (PR, PRCORR, SRK, RK) and the mixing rule of the parameter cache. The cubic root of the AD
     * evaluation is that of the cache, so the derivatives of Z are consistent with the isothermal flash.
     */
    static ResidualEnthalpy residualEnthalpyPartials(const Scalar T, const Scalar p, const std::array<Scalar, numComponents>& w,
                                                     const unsigned rootIdx, const unsigned eosRegionIdx, const bool analytic)
    {
        return analytic ? residualEnthalpyAnalytic_(T, p, w, rootIdx, eosRegionIdx) : residualEnthalpyFd_(T, p, w, rootIdx, eosRegionIdx);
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
     * \return nothing where solve() would return false
     */
    template <class FluidState>
    static std::optional<Solution> solveValues(const FluidState& fluidState,
                                               const Scalar h0,
                                               const Config& cfg,
                                               const PTFlashMethod twoPhaseMethod,
                                               const Scalar ptTolerance,
                                               const unsigned eosRegionIdx,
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
        const bool guessInside = temperatureGuess > tLo && temperatureGuess < tHi;
        if (cfg.model != EnthalpyModel::caloric && guessInside) {
            T = temperatureGuess;
        }
        else if (!caloricTemperature_(z, h0, cfg, tLo, tHi, temperatureGuess, T)) {
            if (cfg.model == EnthalpyModel::caloric) {
                return std::nullopt;
            }
            T = 0.5 * (tLo + tHi);
        }

        Solution sol;
        std::array<Scalar, numComponents> K{};
        Scalar L = -1.0, Lvalue = -1.0;
        bool haveSplit = false;
        Scalar Tsolution = T;
        if (cfg.model != EnthalpyModel::caloric) {
            std::array<Scalar, numComponents + 2> sensitivity{};
            const bool converged = newton_(fluidState, h0, cfg, twoPhaseMethod, ptTolerance, eosRegionIdx, useSeed, tLo, tHi, T, z,
                                           Tsolution, sensitivity, K, L, haveSplit, verbosity, &Lvalue);
            if (!converged) {
                // PHFlash finds the temperature (on a copy: it changes the state), one flash gives the split
                FluidState copy = fluidState;
                if (!PHFlash<Scalar, FluidSystem>::solve(copy, h0, cfg, twoPhaseMethod, ptTolerance, eosRegionIdx, verbosity)) {
                    return std::nullopt;
                }
                Tsolution = getValue(copy.temperature(0));
                haveSplit = false;
                if (!flashSplit_(fluidState, Tsolution, z, twoPhaseMethod, ptTolerance, eosRegionIdx, false, K, L, haveSplit, Lvalue,
                                 verbosity)) {
                    return std::nullopt;
                }
            }
        }
        else if (!flashSplit_(fluidState, Tsolution, z, twoPhaseMethod, ptTolerance, eosRegionIdx, useSeed, K, L, haveSplit, Lvalue,
                              verbosity)) {
            return std::nullopt;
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
    static typename FluidState::ValueType phaseEnthalpy(const FluidState& state, const unsigned phaseIdx, const Config& cfg,
                                                        const unsigned eosRegionIdx)
    {
        auto h = MixtureEnthalpy<Scalar, FluidSystem>::phaseEnthalpy(state, phaseIdx, cfg.cpTable);
        if (cfg.model != EnthalpyModel::eos_departure) {
            return h;
        }
        const Scalar Lv = getValue(state.L());
        if (Lv > 0.0 && Lv < 1.0) {
            h += phaseResidual_(state, phaseIdx, phaseIdx, eosRegionIdx);
        }
        else if ((Lv > 0.0) == (phaseIdx == static_cast<unsigned>(FluidSystem::oilPhaseIdx))) {
            const Scalar T = getValue(state.temperature(phaseIdx));
            const Scalar p = getValue(state.pressure(phaseIdx));
            std::array<Scalar, numComponents> w{};
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                w[compIdx] = getValue(state.moleFraction(phaseIdx, compIdx));
            }
            h += phaseResidual_(state, phaseIdx, stableRoot_(T, p, w, eosRegionIdx), eosRegionIdx);
        }
        return h;
    }

    /*!
     * \brief The molar enthalpy H [J/mol] of the mixture of the mole fractions z at the temperature T and the pressure of the state
     *        (the isothermal flash at T, under the model of cfg) and its sensitivities: sensitivity = {dH/dp, dH/dT, dH/dz_0, ...,
     *        dH/dz_{n-2}} (the last mole fraction follows from the sum). The split of a two-phase result is returned in K and L
     *        (haveSplit), the seed of the flash if useSeed and haveSplit are set. Nothing where the flash fails. This is what the Newton
     *        iteration of solve() evaluates at every temperature; PHFlashAqueous adds an aqueous phase to it.
     */
    template <class FluidState>
    static std::optional<Scalar> enthalpyAt(const FluidState& fluidState, const Scalar T, const std::array<Scalar, numComponents>& z,
                                            const Config& cfg, const PTFlashMethod twoPhaseMethod, const Scalar ptTolerance,
                                            const unsigned eosRegionIdx, const bool useSeed, std::array<Scalar, numComponents>& K,
                                            Scalar& L, bool& haveSplit, std::array<Scalar, numComponents + 2>& sensitivity,
                                            const int verbosity = 0, Scalar* liquidFraction = nullptr)
    {
        return evaluate_(fluidState, T, z, Scalar(0), cfg, twoPhaseMethod, ptTolerance, eosRegionIdx, useSeed, K, L, haveSplit,
                         sensitivity, verbosity, liquidFraction);
    }

    /*!
     * \brief The split of the mixture of the mole fractions z at the temperature T and the pressure of the state (values only): the liquid
     *        fraction (1 liquid, 0 gas, in between two phases) in liquidFraction, and K and L, haveSplit for a two-phase result. The seed
     *        of the flash is K and L if useSeed and haveSplit are set. False where the flash fails.
     */
    template <class FluidState>
    static bool isothermalSplit(const FluidState& fluidState, const Scalar T, const std::array<Scalar, numComponents>& z,
                                const PTFlashMethod twoPhaseMethod, const Scalar ptTolerance, const unsigned eosRegionIdx,
                                const bool useSeed, std::array<Scalar, numComponents>& K, Scalar& L, bool& haveSplit,
                                Scalar& liquidFraction, const int verbosity = 0)
    {
        return flashSplit_(fluidState, T, z, twoPhaseMethod, ptTolerance, eosRegionIdx, useSeed, K, L, haveSplit, liquidFraction,
                           verbosity);
    }

    //! the phase index (oil: the liquid root, gas: the vapour root) of the cubic root of lower Gibbs energy of a single phase of composition w
    static unsigned stableRootPhase(const Scalar T, const Scalar p, const std::array<Scalar, numComponents>& w, const unsigned eosRegionIdx)
    { return stableRoot_(T, p, w, eosRegionIdx); }

private:
    // the internal state of the Newton iteration: the AD variables are p (slot 0), T (slot 1) and z_0 .. z_{n-2}
    using InternalEval = DenseAd::Evaluation<Scalar, numComponents + 1>;
    using InternalState = CompositionalFluidState<InternalEval, FluidSystem>;
    using Enthalpy = MixtureEnthalpy<Scalar, FluidSystem>;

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

    //! the isothermal flash at the temperature T of the pressure and composition z of the state, for the split (values only); from
    //! the seed K, L if useSeed and haveSplit, repeated cold if that fails
    template <class FluidState>
    static bool flashSplit_(const FluidState& fluidState, const Scalar T, const std::array<Scalar, numComponents>& z,
                            const PTFlashMethod twoPhaseMethod, const Scalar ptTolerance, const unsigned eosRegionIdx,
                            const bool useSeed, std::array<Scalar, numComponents>& K, Scalar& L, bool& haveSplit,
                            Scalar& liquidFraction, const int verbosity)
    {
        InternalState state;
        const Scalar p = getValue(fluidState.pressure(FluidSystem::oilPhaseIdx));
        state.setPressure(FluidSystem::oilPhaseIdx, InternalEval(p));
        state.setPressure(FluidSystem::gasPhaseIdx, InternalEval(p));
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            state.setMoleFraction(compIdx, InternalEval(z[compIdx]));
        }
        state.setTemperature(InternalEval(T));
        const auto flash = [&]() {
            try {
                PTFlash<Scalar, FluidSystem, true>::solve(state, twoPhaseMethod, ptTolerance, eosRegionIdx, verbosity);
                return true;
            }
            catch (const std::runtime_error&) {
            }
            catch (const Dune::FMatrixError&) {
            }
            return false;
        };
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
                state.setKvalue(compIdx, state.wilsonK_(compIdx, eosRegionIdx));
            }
            state.setLvalue(InternalEval(-1.0));
            if (!flash()) {
                return false;
            }
        }
        const Scalar Lv = getValue(state.L());
        liquidFraction = Lv;
        haveSplit = Lv > 0.0 && Lv < 1.0;
        if (haveSplit) {
            L = Lv;
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                // K() of a flashed state is the seed of the flash, not a result: the ratios are those of the converged compositions
                const Scalar x = getValue(state.moleFraction(FluidSystem::oilPhaseIdx, compIdx));
                const Scalar y = getValue(state.moleFraction(FluidSystem::gasPhaseIdx, compIdx));
                // a component that is absent in both phases (z_i = 0) keeps its K
                if (x > 0.0 && std::isfinite(y / x)) {
                    K[compIdx] = y / x;
                }
            }
        }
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

    // ---- the residual (departure) enthalpy of a phase and its partial derivatives ----

    //! The residual enthalpy -R T^2 d/dT [sum_i w_i ln(phi_i)] [J/mol] of the composition w on the cubic root rootIdx at (T, p), and
    //! sum_i w_i ln(phi_i), in the closed form of MixtureEnthalpy (see there), with the temperature derivative from AD.
    static Scalar residualEnthalpy_(const Scalar T, const Scalar p, const std::array<Scalar, numComponents>& w,
                                    const unsigned rootIdx, const unsigned eosRegionIdx, Scalar& sumLnPhi)
    {
        using Eval1 = DenseAd::Evaluation<Scalar, 1>;
        using ParamCache = typename FluidSystem::template ParameterCache<Eval1>;

        CompositionalFluidState<Eval1, FluidSystem> seeded;
        seeded.setTemperature(Eval1::createVariable(T, 0));
        const Eval1 pe = Eval1::createConstant(p);
        seeded.setPressure(FluidSystem::oilPhaseIdx, pe);
        seeded.setPressure(FluidSystem::gasPhaseIdx, pe);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            seeded.setMoleFraction(rootIdx, compIdx, Eval1::createConstant(w[compIdx]));
        }
        ParamCache paramCache(eosRegionIdx);
        paramCache.updatePhase(seeded, rootIdx);

        const Eval1& Te = seeded.temperature(rootIdx);
        const Eval1 A = paramCache.A(rootIdx);
        const Eval1 B = paramCache.B(rootIdx);
        const Eval1 m1 = paramCache.m1(rootIdx);
        const Eval1 m2 = paramCache.m2(rootIdx);
        const Eval1 Z = pe * paramCache.molarVolume(rootIdx) / (Constants<Scalar>::R * Te);

        Eval1 sum = Z - 1.0 - log(Z - B) + A / ((m1 - m2) * B) * log((Z + m2 * B) / (Z + m1 * B));
        sum -= pe * paramCache.phaseVolumeShift(rootIdx) / (Constants<Scalar>::R * Te);
        sumLnPhi = sum.value();
        return -Constants<Scalar>::R * T * T * sum.derivative(0);
    }

    //! the cubic root of lower Gibbs energy of a single phase of composition w: the root with the lower sum_i w_i ln(phi_i)
    static unsigned stableRoot_(const Scalar T, const Scalar p, const std::array<Scalar, numComponents>& w,
                                const unsigned eosRegionIdx)
    {
        Scalar sOil = 0.0, sGas = 0.0;
        residualEnthalpy_(T, p, w, FluidSystem::oilPhaseIdx, eosRegionIdx, sOil);
        residualEnthalpy_(T, p, w, FluidSystem::gasPhaseIdx, eosRegionIdx, sGas);
        return sOil <= sGas ? FluidSystem::oilPhaseIdx : FluidSystem::gasPhaseIdx;
    }

    //! the residual enthalpy of the phase of the state, with derivatives: its partial derivatives wrt (T, p, w) at the values of the
    //! state (analytic or by central differences, see residualEnthalpyPartials), and the chain rule through the derivatives of T, p
    //! and w of the state
    template <class State>
    static typename State::ValueType phaseResidual_(const State& state, const unsigned phaseIdx, const unsigned rootIdx,
                                                    const unsigned eosRegionIdx)
    {
        using ValueType = typename State::ValueType;

        const Scalar T = getValue(state.temperature(phaseIdx));
        const Scalar p = getValue(state.pressure(phaseIdx));
        std::array<Scalar, numComponents> w{};
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            w[compIdx] = getValue(state.moleFraction(phaseIdx, compIdx));
        }
        const ResidualEnthalpy d = residualEnthalpyPartials(T, p, w, rootIdx, eosRegionIdx, analyticDeparture);

        ValueType result = ValueType(d.value) + (state.temperature(phaseIdx) - T) * d.dT + (state.pressure(phaseIdx) - p) * d.dp;
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            result += (state.moleFraction(phaseIdx, compIdx) - w[compIdx]) * d.dw[compIdx];
        }
        return result;
    }

    //! the central finite differences of the closed form (the reference of the analytic partial derivatives)
    static ResidualEnthalpy residualEnthalpyFd_(const Scalar T, const Scalar p, const std::array<Scalar, numComponents>& w,
                                                const unsigned rootIdx, const unsigned eosRegionIdx)
    {
        const auto value = [&](const Scalar Tv, const Scalar pv, const std::array<Scalar, numComponents>& wv) {
            Scalar sumLnPhi = 0.0;
            return residualEnthalpy_(Tv, pv, wv, rootIdx, eosRegionIdx, sumLnPhi);
        };
        ResidualEnthalpy d;
        d.value = value(T, p, w);
        const Scalar dTstep = 1e-4 * T;
        d.dT = (value(T + dTstep, p, w) - value(T - dTstep, p, w)) / (2.0 * dTstep);
        const Scalar dpStep = 1e-4 * p;
        d.dp = (value(T, p + dpStep, w) - value(T, p - dpStep, w)) / (2.0 * dpStep);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            auto up = w, down = w;
            Scalar step = 1e-4;
            if (w[compIdx] > 1e-8) {
                step = std::min(step, 0.5 * w[compIdx]);
                up[compIdx] += step;
                down[compIdx] -= step;
                d.dw[compIdx] = (value(T, p, up) - value(T, p, down)) / (2.0 * step);
            }
            else {
                step = 1e-6;
                up[compIdx] += step;
                d.dw[compIdx] = (value(T, p, up) - d.value) / step;
            }
        }
        return d;
    }

    //! T d ln(A_i) / dT of the attraction parameter of component i at fixed pressure: A_i is proportional to Omega_a(T) / T^2
    template <class Eval>
    static Eval attractionLogSlope_(const Eval& T, const int compIdx, const unsigned eosRegionIdx)
    {
        const auto eosType = FluidSystem::eosType(eosRegionIdx);
        using EOSType = CompositionalConfig::EOSType;
        if (eosType == EOSType::RK) {
            return Eval(-2.5);   // Omega_a ~ 1/sqrt(T)
        }
        const Scalar Tc = FluidSystem::criticalTemperature(compIdx, eosRegionIdx);
        const Scalar omega = FluidSystem::acentricFactor(compIdx, eosRegionIdx);
        Scalar f = 0.0;
        switch (eosType) {
        case EOSType::PR:
            f = 0.37464 + omega * (1.54226 + omega * (-0.26992));
            break;
        case EOSType::PRCORR:
            f = omega <= 0.49 ? 0.37464 + omega * (1.54226 + omega * (-0.26992))
                              : 0.379642 + omega * (1.48503 + omega * (-0.164423 + omega * 0.016666));
            break;
        case EOSType::SRK:
            f = 0.48 + omega * (1.574 + omega * (-0.176));
            break;
        default:
            throw std::runtime_error("PHFlashDerivatives: EOS type not implemented");
        }
        const Eval sqrtTr = sqrt(T / Tc);
        const Eval u = 1.0 + f * (1.0 - sqrtTr);
        return -f * sqrtTr / u - 2.0;
    }

    //! the residual enthalpy in AD arithmetic of T, p and w (see residualEnthalpyPartials)
    template <class Eval>
    static Eval residualEnthalpyAd_(const Eval& T, const Eval& p, const std::array<Eval, numComponents>& w, const unsigned rootIdx,
                                    const unsigned eosRegionIdx)
    {
        using ParamCache = typename FluidSystem::template ParameterCache<Eval>;

        CompositionalFluidState<Eval, FluidSystem> seeded;
        seeded.setTemperature(T);
        seeded.setPressure(FluidSystem::oilPhaseIdx, p);
        seeded.setPressure(FluidSystem::gasPhaseIdx, p);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            seeded.setMoleFraction(rootIdx, compIdx, w[compIdx]);
        }
        ParamCache paramCache(eosRegionIdx);
        paramCache.updatePhase(seeded, rootIdx);

        const Eval A = paramCache.A(rootIdx);
        const Eval B = paramCache.B(rootIdx);
        const Eval m1 = paramCache.m1(rootIdx);
        const Eval m2 = paramCache.m2(rootIdx);
        const Eval Z = p * paramCache.molarVolume(rootIdx) / (Constants<Scalar>::R * T);

        // T dA/dT at fixed (p, w), with the mole fractions limited to [0, 1] as in the mixing rule of the cache
        std::array<Eval, numComponents> slope{};
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            slope[compIdx] = attractionLogSlope_(T, compIdx, eosRegionIdx);
        }
        Eval TdAdT = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            const Eval xi = max(0.0, min(1.0, w[i]));
            for (int j = 0; j < numComponents; ++j) {
                const Eval xj = max(0.0, min(1.0, w[j]));
                TdAdT += xi * xj * paramCache.aCache(rootIdx, i, j) * 0.5 * (slope[i] + slope[j]);
            }
        }

        Eval result = Constants<Scalar>::R * T
            * ((Z - 1.0) - (TdAdT + A) / ((m1 - m2) * B) * log((Z + m2 * B) / (Z + m1 * B)));
        result -= p * paramCache.phaseVolumeShift(rootIdx);
        return result;
    }

    static ResidualEnthalpy residualEnthalpyAnalytic_(const Scalar T, const Scalar p, const std::array<Scalar, numComponents>& w,
                                                      const unsigned rootIdx, const unsigned eosRegionIdx)
    {
        using EvalK = DenseAd::Evaluation<Scalar, numComponents + 2>;   // T, p, w_0 ...
        std::array<EvalK, numComponents> wAd{};
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            wAd[compIdx] = EvalK::createVariable(w[compIdx], 2 + compIdx);
        }
        const EvalK h = residualEnthalpyAd_(EvalK::createVariable(T, 0), EvalK::createVariable(p, 1), wAd, rootIdx, eosRegionIdx);
        ResidualEnthalpy d;
        d.value = h.value();
        d.dT = h.derivative(0);
        d.dp = h.derivative(1);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            d.dw[compIdx] = h.derivative(2 + compIdx);
        }
        return d;
    }

    //! the molar enthalpy of a flashed state with the departure model, with derivatives (as MixtureEnthalpy::mixtureEnthalpy, which
    //! returns values)
    template <class State>
    static typename State::ValueType mixtureEnthalpy_(const State& state, const Config& cfg, const unsigned eosRegionIdx)
    {
        const auto& L = state.L();
        auto hOil = Enthalpy::phaseEnthalpy(state, FluidSystem::oilPhaseIdx, cfg.cpTable);
        auto hGas = Enthalpy::phaseEnthalpy(state, FluidSystem::gasPhaseIdx, cfg.cpTable);
        const Scalar Lv = getValue(L);
        if (Lv > 0.0 && Lv < 1.0) {
            hOil += phaseResidual_(state, FluidSystem::oilPhaseIdx, FluidSystem::oilPhaseIdx, eosRegionIdx);
            hGas += phaseResidual_(state, FluidSystem::gasPhaseIdx, FluidSystem::gasPhaseIdx, eosRegionIdx);
        }
        else {
            const unsigned phaseIdx = Lv > 0.0 ? FluidSystem::oilPhaseIdx : FluidSystem::gasPhaseIdx;
            const Scalar T = getValue(state.temperature(phaseIdx));
            const Scalar p = getValue(state.pressure(phaseIdx));
            std::array<Scalar, numComponents> w{};
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                w[compIdx] = getValue(state.moleFraction(phaseIdx, compIdx));
            }
            const unsigned root = stableRoot_(T, p, w, eosRegionIdx);
            (Lv > 0.0 ? hOil : hGas) += phaseResidual_(state, phaseIdx, root, eosRegionIdx);
        }
        return L * hOil + (1.0 - L) * hGas;
    }

    /*!
     * \brief Flash a state with the AD variables (p, T, z) at the temperature T and compute r = H - h and the sensitivities
     *        dH/dp, dH/dT, dH/dz_i of the flashed enthalpy (departure model) in `sensitivity`. Returns r, or nothing where the
     *        flash fails. K, L receive the split of a two-phase result (haveSplit).
     */
    template <class FluidState>
    static std::optional<Scalar> evaluate_(const FluidState& fluidState, const Scalar T,
                                           const std::array<Scalar, numComponents>& z, const Scalar h0, const Config& cfg,
                                           const PTFlashMethod twoPhaseMethod, const Scalar ptTolerance, const unsigned eosRegionIdx,
                                           const bool useSeed, std::array<Scalar, numComponents>& K, Scalar& L, bool& haveSplit,
                                           std::array<Scalar, numComponents + 2>& sensitivity, const int verbosity,
                                           Scalar* liquidFraction = nullptr)
    {
        InternalState state;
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
                state.setKvalue(compIdx, state.wilsonK_(compIdx, eosRegionIdx));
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
                try {
                    PTFlash<Scalar, FluidSystem, true>::solve(state, twoPhaseMethod, ptTolerance, eosRegionIdx, verbosity);
                    flashed = true;
                }
                catch (const std::runtime_error&) {
                }
                catch (const Dune::FMatrixError&) {
                }
            }
            if (!flashed) {
                seedCold();
                PTFlash<Scalar, FluidSystem, true>::solve(state, twoPhaseMethod, ptTolerance, eosRegionIdx, verbosity);
            }
            const InternalEval H = mixtureEnthalpy_(state, cfg, eosRegionIdx);
            const Scalar r = H.value() - h0;
            if (!std::isfinite(r)) {
                return std::nullopt;
            }
            for (int v = 0; v < numComponents + 1; ++v) {
                sensitivity[v] = H.derivative(v);
            }
            const Scalar Lv = getValue(state.L());
            if (liquidFraction) {
                *liquidFraction = Lv;
            }
            haveSplit = Lv > 0.0 && Lv < 1.0;
            if (haveSplit) {
                L = Lv;
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    // K() of a flashed state is the seed of the flash, not a result: the ratios are those of the converged compositions
                    const Scalar x = getValue(state.moleFraction(FluidSystem::oilPhaseIdx, compIdx));
                    const Scalar y = getValue(state.moleFraction(FluidSystem::gasPhaseIdx, compIdx));
                    // a component that is absent in both phases (z_i = 0) keeps its K
                    if (x > 0.0 && std::isfinite(y / x)) {
                        K[compIdx] = y / x;
                    }
                }
            }
            return r;
        }
        catch (const std::runtime_error&) {
        }
        catch (const Dune::FMatrixError&) {
        }
        return std::nullopt;
    }

    /*!
     * \brief Newton iteration on T for the departure model, from the temperature T (the caloric one). The step is limited
     *        and the iterate stays inside the interval.
     * \return true on convergence: Tnew is the temperature (within the temperature tolerance) and `sensitivity` the
     *         derivatives of H at the last evaluated temperature
     */
    template <class FluidState>
    static bool newton_(const FluidState& fluidState, const Scalar h0, const Config& cfg, const PTFlashMethod twoPhaseMethod,
                        const Scalar ptTolerance, const unsigned eosRegionIdx, const bool useSeed, const Scalar tLo,
                        const Scalar tHi, Scalar T, const std::array<Scalar, numComponents>& z, Scalar& Tnew,
                        std::array<Scalar, numComponents + 2>& sensitivity, std::array<Scalar, numComponents>& K, Scalar& L,
                        bool& haveSplit, const int verbosity, Scalar* liquidFraction = nullptr)
    {
        constexpr int maxNewtonIterations = 12;
        const Scalar maxStep = 0.25 * (tHi - tLo);
        if (useSeed) {
            // the K values and L of the state, if they are a split
            const Scalar Ls = getValue(fluidState.L());
            haveSplit = Ls > 0.0 && Ls < 1.0;
            if (haveSplit) {
                L = Ls;
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    K[compIdx] = getValue(fluidState.K(compIdx));
                }
            }
        }
        for (int it = 0; it < maxNewtonIterations; ++it) {
            const auto r = evaluate_(fluidState, T, z, h0, cfg, twoPhaseMethod, ptTolerance, eosRegionIdx, true, K, L, haveSplit,
                                     sensitivity, verbosity, liquidFraction);
            if (!r) {
                return false;
            }
            const Scalar HT = sensitivity[1];
            if (!(HT > 0.0)) {
                return false;
            }
            Scalar step = -(*r) / HT;
            step = std::clamp(step, -maxStep, maxStep);
            Tnew = T + step;
            if (!(Tnew > tLo && Tnew < tHi)) {
                return false;
            }
            // as PHFlash: the step is small and the enthalpy is matched (a large H_T, near a saturation jump, can make a small step a large residual)
            if (std::abs(step) <= cfg.temperatureTolerance && std::abs(*r) <= cfg.enthalpyTolerance) {
                return true;
            }
            T = Tnew;
        }
        return false;
    }
};

} // namespace Opm

#endif
