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
 * \brief Fluid system for pure water in two phases, liquid water and steam,
 *        with the raw IAPWS-IF97 steam tables of Opm::H2O.
 *
 * One component (H2O). The liquid is stored in the water phase slot and the
 * steam in the gas slot; the oil slot is inactive. The deck therefore
 * declares WATER and GAS, and the usual gas-water saturation functions apply.
 *
 * The property functions take the phase pressure and temperature from the
 * fluid state, so they are used with the temperature found by WaterPHFlash.
 */
#ifndef OPM_STEAM_FLUID_SYSTEM_HPP
#define OPM_STEAM_FLUID_SYSTEM_HPP

#include <opm/material/components/H2O.hpp>
#include <opm/material/fluidsystems/BaseFluidSystem.hpp>
#include <opm/material/fluidsystems/NullParameterCache.hpp>

#include <string_view>

namespace Opm {

class EclipseState;
class Schedule;

template <class Scalar>
class SteamFluidSystem : public BaseFluidSystem<Scalar, SteamFluidSystem<Scalar>>
{
    using ThisType = SteamFluidSystem<Scalar>;
    using Water = H2O<Scalar>;

public:
    static constexpr bool waterEnabled = true;
    static constexpr int numPhases = 3;
    static constexpr int numComponents = 1;

    static constexpr int oilPhaseIdx = 0;
    static constexpr int gasPhaseIdx = 1;
    static constexpr int waterPhaseIdx = 2;

    static constexpr int waterCompIdx = 0;
    static constexpr int oilCompIdx = -1;
    static constexpr int gasCompIdx = -1;
    static constexpr int compositionSwitchIdx = -1;

    //! reference ("surface") conditions, as in the black-oil fluid system
    static constexpr Scalar surfaceTemperature = 288.71;  // 15.56 C
    static constexpr Scalar surfacePressure = 101325.0;

    template <class ValueType>
    using ParameterCache = NullParameterCache<ValueType>;

    //! Nothing to read from the deck: the properties come from the steam tables.
    static void initFromState(const EclipseState&, const Schedule&) {}
    static void init() {}

    static bool phaseIsActive(unsigned phaseIdx)
    { return phaseIdx == waterPhaseIdx || phaseIdx == gasPhaseIdx; }

    static std::string_view phaseName(unsigned phaseIdx)
    {
        switch (phaseIdx) {
        case waterPhaseIdx: return "liquid";
        case gasPhaseIdx: return "steam";
        default: return "inactive";
        }
    }

    static std::string_view componentName(unsigned) { return "H2O"; }

    //! molar mass [kg/mol]
    static Scalar molarMass(unsigned) { return Water::molarMass(); }

    // no dissolved gas, vaporized oil or other black-oil pseudo-component transfer
    static bool enableDissolvedGas() { return false; }
    static bool enableDissolvedGasInWater() { return false; }
    static bool enableVaporizedOil() { return false; }
    static bool enableVaporizedWater() { return false; }

    static bool isLiquid(unsigned phaseIdx) { return phaseIdx != gasPhaseIdx; }
    static bool isCompressible(unsigned) { return true; }
    static bool isIdealMixture(unsigned) { return true; }
    static bool isIdealGas(unsigned) { return false; }

    // properties at the phase pressure and temperature of the fluid state
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCacheEval = LhsEval>
    static LhsEval density(const FluidState& fs, const NullParameterCache<ParamCacheEval>&, unsigned phaseIdx)
    {
        const LhsEval T = decay<LhsEval>(fs.temperature(phaseIdx));
        const LhsEval p = decay<LhsEval>(fs.pressure(phaseIdx));
        return phaseIdx == gasPhaseIdx ? Water::gasDensity(T, p) : Water::liquidDensity(T, p);
    }

    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCacheEval = LhsEval>
    static LhsEval viscosity(const FluidState& fs, const NullParameterCache<ParamCacheEval>&, unsigned phaseIdx)
    {
        const LhsEval T = decay<LhsEval>(fs.temperature(phaseIdx));
        const LhsEval p = decay<LhsEval>(fs.pressure(phaseIdx));
        return phaseIdx == gasPhaseIdx ? Water::gasViscosity(T, p) : Water::liquidViscosity(T, p);
    }

    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCacheEval = LhsEval>
    static LhsEval enthalpy(const FluidState& fs, const NullParameterCache<ParamCacheEval>&, unsigned phaseIdx)
    {
        const LhsEval T = decay<LhsEval>(fs.temperature(phaseIdx));
        const LhsEval p = decay<LhsEval>(fs.pressure(phaseIdx));
        return phaseIdx == gasPhaseIdx ? Water::gasEnthalpy(T, p) : Water::liquidEnthalpy(T, p);
    }

    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCacheEval = LhsEval>
    static LhsEval fugacityCoefficient(const FluidState&, const NullParameterCache<ParamCacheEval>&,
                                       unsigned, unsigned)
    { return 1.0; }
};

} // namespace Opm

#endif
