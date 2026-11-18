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
 * \brief Pressure-enthalpy provider for pure water and steam: the raw
 *        IAPWS-IF97 flash (Opm::WaterPHFlash) with the phase slots of
 *        Opm::SteamFluidSystem (liquid in the water slot, steam in the gas
 *        slot, the oil slot is inactive). See Opm::PressureEnthalpyProvider
 *        for the contract.
 */
#ifndef OPM_STEAM_PRESSURE_ENTHALPY_PROVIDER_HPP
#define OPM_STEAM_PRESSURE_ENTHALPY_PROVIDER_HPP

#include <opm/common/ErrorMacros.hpp>

#include <opm/material/components/H2O.hpp>
#include <opm/material/constraintsolvers/PressureEnthalpyProvider.hpp>
#include <opm/material/constraintsolvers/WaterPHFlash.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/fluidsystems/SteamFluidSystem.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>

namespace Opm {

template <class Scalar>
class SteamPressureEnthalpyProvider
{
    using Flash = WaterPHFlash<Scalar>;
    using Water = H2O<Scalar>;
    using FluidSystem = SteamFluidSystem<Scalar>;

    static constexpr unsigned numPhases = FluidSystem::numPhases;
    static constexpr unsigned gasPhaseIdx = FluidSystem::gasPhaseIdx;
    static constexpr unsigned waterPhaseIdx = FluidSystem::waterPhaseIdx;
    static constexpr unsigned oilPhaseIdx = FluidSystem::oilPhaseIdx;

public:
    //! Secondary variables found from (p, h)
    template <class Evaluation>
    class State
    {
    public:
        const Evaluation& saturation(unsigned phaseIdx) const { return saturation_[phaseIdx]; }
        const Evaluation& density(unsigned phaseIdx) const { return density_[phaseIdx]; }
        const Evaluation& enthalpy(unsigned phaseIdx) const { return enthalpy_[phaseIdx]; }
        const Evaluation& viscosity(unsigned phaseIdx) const { return viscosity_[phaseIdx]; }
        const Evaluation& temperature() const { return temperature_; }
        int regionId() const { return regionId_; }

        //! steam mass fraction
        const Evaluation& steamQuality() const { return steamQuality_; }

    private:
        friend class SteamPressureEnthalpyProvider;
        std::array<Evaluation, numPhases> saturation_;
        std::array<Evaluation, numPhases> density_;
        std::array<Evaluation, numPhases> enthalpy_;
        std::array<Evaluation, numPhases> viscosity_;
        Evaluation temperature_;
        Evaluation steamQuality_;
        int regionId_{0};
    };

    // --- validity range and phase regions, used by the Newton step limiter ---

    static Scalar minPressure() { return Flash::minPressure(); }
    static Scalar maxPressure() { return Flash::maxPressure(); }
    static Scalar minEnthalpy(Scalar p) { return Flash::minEnthalpy(p); }
    static Scalar maxEnthalpy(Scalar p) { return Flash::maxEnthalpy(p); }

    //! a step is limited to a fraction of the latent heat, so a cell cannot
    //! jump across the whole two-phase region in one iteration
    static Scalar maxEnthalpyStep(Scalar p)
    {
        constexpr Scalar maxLatentFraction = 0.25;
        return maxLatentFraction * (Flash::saturatedVaporEnthalpy(p) - Flash::saturatedLiquidEnthalpy(p));
    }

    //! 0: liquid, 1: two-phase, 2: vapour
    static int region(Scalar p, Scalar h)
    {
        if (h <= Flash::saturatedLiquidEnthalpy(p)) {
            return 0;
        }
        return h >= Flash::saturatedVaporEnthalpy(p) ? 2 : 1;
    }

    // --- the flash ---

    template <class Evaluation>
    static State<Evaluation> solve(const Evaluation& p, const Evaluation& h)
    {
        const auto st = Flash::solve(p, h);

        State<Evaluation> s;
        s.regionId_ = static_cast<int>(st.region);
        s.temperature_ = st.temperature;
        s.steamQuality_ = st.steamQuality;

        // a phase that is absent is evaluated on the saturation line
        const Evaluation& Tsat = st.saturationTemperature;
        const Evaluation Tl = st.region == WaterRegion::Vapor ? Tsat : st.temperature;
        const Evaluation Tg = st.region == WaterRegion::Liquid ? Tsat : st.temperature;
        const Evaluation muL = Water::liquidViscosity(Tl, p);
        const Evaluation muG = Water::gasViscosity(Tg, p);

        s.saturation_[gasPhaseIdx] = st.steamSaturation;
        s.saturation_[waterPhaseIdx] = 1.0 - st.steamSaturation;
        s.saturation_[oilPhaseIdx] = Evaluation(0.0);
        s.density_[gasPhaseIdx] = st.vaporDensity;
        s.density_[waterPhaseIdx] = st.liquidDensity;
        s.enthalpy_[gasPhaseIdx] = st.vaporEnthalpy;
        s.enthalpy_[waterPhaseIdx] = st.liquidEnthalpy;
        s.viscosity_[gasPhaseIdx] = muG;
        s.viscosity_[waterPhaseIdx] = muL;
        // inactive oil slot: keep the state defined
        s.density_[oilPhaseIdx] = st.liquidDensity;
        s.enthalpy_[oilPhaseIdx] = st.liquidEnthalpy;
        s.viscosity_[oilPhaseIdx] = muL;
        return s;
    }

    // --- initialisation and sources ---

    /*!
     * \brief Mixture enthalpy [J/kg] of a cell given by pressure, temperature
     *        and steam saturation (the quantities of the deck).
     *
     * 0 < Sg < 1 is two-phase at the saturation temperature (T is not used),
     * Sg >= 1 is steam, Sg <= 0 is liquid. Throws std::invalid_argument if
     * the pressure is outside the tables or if T is inconsistent with the
     * phase given by Sg.
     */
    static Scalar initialEnthalpy(Scalar p, Scalar T, Scalar Sg)
    {
        if (!(p >= minPressure() && p <= maxPressure())) {
            OPM_THROW(std::invalid_argument,
                      "Pressure " + std::to_string(p) + " Pa is outside the steam table range");
        }
        const Scalar Tsat = Flash::saturationTemperature(p);
        if (Sg > 0.0 && Sg < 1.0) {
            // two-phase: steam mass fraction from the saturation
            const Scalar hl = Flash::saturatedLiquidEnthalpy(p);
            const Scalar hg = Flash::saturatedVaporEnthalpy(p);
            const Scalar rhoL = Water::liquidDensity(Tsat, p);
            const Scalar rhoG = Water::gasDensity(Tsat, p);
            const Scalar x = Sg * rhoG / (Sg * rhoG + (1.0 - Sg) * rhoL);
            return hl + x * (hg - hl);
        }
        if (Sg >= 1.0) {
            if (T < Tsat) {
                OPM_THROW(std::invalid_argument,
                          "SGAS=1 but TEMPI " + std::to_string(T) +
                          " K is below the saturation temperature " + std::to_string(Tsat) + " K");
            }
            return Water::gasEnthalpy(T, p);
        }
        if (T > Tsat) {
            OPM_THROW(std::invalid_argument,
                      "SGAS=0 but TEMPI " + std::to_string(T) +
                      " K is above the saturation temperature " + std::to_string(Tsat) +
                      " K: give SGAS=1 for steam");
        }
        return Water::liquidEnthalpy(T, p);
    }

    /*!
     * \brief Enthalpy of phase phaseIdx injected at temperature T: liquid is
     *        not injected above, and steam not below, the saturation temperature.
     */
    template <class Evaluation>
    static Evaluation injectionEnthalpy(unsigned phaseIdx, const Evaluation& p, const Evaluation& T)
    {
        const Evaluation Tsat = Flash::saturationTemperature(p);
        if (phaseIdx == gasPhaseIdx) {
            return Water::gasEnthalpy(max(T, Tsat), p);
        }
        return Water::liquidEnthalpy(min(T, Tsat), p);
    }
};

} // namespace Opm

#endif
