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
 * \brief Pressure-enthalpy (p-h) flash for pure water, based on the raw
 *        IAPWS-IF97 steam tables of Opm::H2O.
 *
 * Given pressure p [Pa] and specific enthalpy h [J/kg] the flash returns the
 * temperature T, the phase region, the steam mass quality x, the steam
 * saturation S_g and the phase properties, all as Evaluations whose
 * derivatives with respect to the inputs are correct. This is what a model
 * with (p, h) as primary variables needs: T and S_g are secondary variables,
 * and the existing (p, T) property functions are called with the T found
 * here.
 *
 * - Subcooled liquid, h <= hl(p):  T from h = hl(T, p), S_g = 0.
 * - Two-phase,   hl < h < hg(p):   T = Tsat(p), x = (h-hl)/(hg-hl),
 *                                  S_g = (x/rho_g) / (x/rho_g + (1-x)/rho_l).
 * - Superheated steam, h >= hg(p): T from h = hg(T, p), S_g = 1.
 *
 * Here hl, hg are the saturated liquid and vapour enthalpies. In the single
 * phase regions T is found as a scalar (safeguarded Newton), and the
 * derivatives are then attached with one Newton step carried out in
 * Evaluation arithmetic (implicit function theorem):
 *   T = T0 + (h - h(T0, p)) / cp(T0, p).
 * Note that T(p,h) is only C0 across hl and hg, and that S_g(x) is very steep
 * near x = 0 at low pressure (rho_l/rho_g ~ 1e3).
 *
 * Validity (limits of Opm::H2O, which has no IAPWS region 3 and whose
 * Region1/Region2::isValid reject T > 623.15 K):
 *   triple point < T <= 623.15 K, p <= psat(623.15 K) = 16.53 MPa.
 * Outside this the flash throws NumericalProblem.
 */
#ifndef OPM_WATER_PH_FLASH_HPP
#define OPM_WATER_PH_FLASH_HPP

#include <opm/common/Exceptions.hpp>

#include <opm/material/components/H2O.hpp>
#include <opm/material/components/iapws/Region4.hpp>
#include <opm/material/densead/Math.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace Opm {

enum class WaterRegion { Liquid, TwoPhase, Vapor };

template <class Scalar>
class WaterPHFlash
{
public:
    using H2OType = H2O<Scalar>;
    using Region4 = IAPWS::Region4<Scalar>;

    //! Result of the flash. All quantities are SI, mass based.
    template <class Evaluation>
    struct State
    {
        WaterRegion region;
        Evaluation temperature;      //!< [K]
        Evaluation saturationTemperature; //!< Tsat(p) [K]
        Evaluation steamQuality;     //!< steam mass fraction x [-]
        Evaluation steamSaturation;  //!< S_g (volume fraction of steam) [-]
        Evaluation liquidDensity;    //!< [kg/m3], at (T,p), saturated if two-phase
        Evaluation vaporDensity;     //!< [kg/m3], at (T,p), saturated if two-phase
        Evaluation liquidEnthalpy;   //!< [J/kg]
        Evaluation vaporEnthalpy;    //!< [J/kg]
        Evaluation density;          //!< mixture mass density [kg/m3]
    };

    //! Lowest temperature of the search (triple point)
    static Scalar minTemperature()
    { return H2OType::tripleTemperature(); }

    //! Highest temperature supported by Opm::H2O's validity checks
    static constexpr Scalar maxTemperature()
    { return 623.15; }

    //! Highest pressure: saturation pressure at maxTemperature()
    static Scalar maxPressure()
    { return Region4::saturationPressure(maxTemperature()); }

    //! Lowest pressure: triple point pressure
    static Scalar minPressure()
    { return H2OType::triplePressure(); }

    //! Saturation temperature [K] at pressure p
    template <class Evaluation>
    static Evaluation saturationTemperature(const Evaluation& p)
    {
        checkPressure_(p);
        return Region4::vaporTemperature(p);
    }

    //! Lowest enthalpy [J/kg] supported at pressure p (liquid at the triple point temperature)
    template <class Evaluation>
    static Evaluation minEnthalpy(const Evaluation& p)
    { return H2OType::liquidEnthalpy(Evaluation(minTemperature()), p); }

    //! Highest enthalpy [J/kg] supported at pressure p (steam at maxTemperature())
    template <class Evaluation>
    static Evaluation maxEnthalpy(const Evaluation& p)
    { return H2OType::gasEnthalpy(Evaluation(maxTemperature()), p); }

    //! Saturated liquid enthalpy [J/kg] at pressure p
    template <class Evaluation>
    static Evaluation saturatedLiquidEnthalpy(const Evaluation& p)
    { return H2OType::liquidEnthalpy(saturationTemperature(p), p); }

    //! Saturated vapour enthalpy [J/kg] at pressure p
    template <class Evaluation>
    static Evaluation saturatedVaporEnthalpy(const Evaluation& p)
    { return H2OType::gasEnthalpy(saturationTemperature(p), p); }

    /*!
     * \brief Flash at given pressure [Pa] and specific enthalpy [J/kg].
     */
    template <class Evaluation>
    static State<Evaluation> solve(const Evaluation& p, const Evaluation& h)
    {
        State<Evaluation> s;

        const Evaluation Tsat = saturationTemperature(p);
        s.saturationTemperature = Tsat;
        s.liquidEnthalpy = H2OType::liquidEnthalpy(Tsat, p);
        s.vaporEnthalpy = H2OType::gasEnthalpy(Tsat, p);

        const Scalar hv = scalarValue_(h);
        if (hv <= scalarValue_(s.liquidEnthalpy)) {
            s.region = WaterRegion::Liquid;
            s.temperature = singlePhaseTemperature_(p, h, scalarValue_(Tsat),
                                                    minTemperature(), /*liquid=*/true);
            s.steamQuality = Evaluation(0.0);
            s.steamSaturation = Evaluation(0.0);
            s.liquidDensity = H2OType::liquidDensity(s.temperature, p);
            s.vaporDensity = H2OType::gasDensity(Tsat, p);
            s.liquidEnthalpy = h;
            s.density = s.liquidDensity;
        }
        else if (hv >= scalarValue_(s.vaporEnthalpy)) {
            s.region = WaterRegion::Vapor;
            s.temperature = singlePhaseTemperature_(p, h, scalarValue_(Tsat),
                                                    maxTemperature(), /*liquid=*/false);
            s.steamQuality = Evaluation(1.0);
            s.steamSaturation = Evaluation(1.0);
            s.liquidDensity = H2OType::liquidDensity(Tsat, p);
            s.vaporDensity = H2OType::gasDensity(s.temperature, p);
            s.vaporEnthalpy = h;
            s.density = s.vaporDensity;
        }
        else {
            s.region = WaterRegion::TwoPhase;
            s.temperature = Tsat;
            s.steamQuality = (h - s.liquidEnthalpy) / (s.vaporEnthalpy - s.liquidEnthalpy);
            s.liquidDensity = H2OType::liquidDensity(Tsat, p);
            s.vaporDensity = H2OType::gasDensity(Tsat, p);
            const Evaluation vg = s.steamQuality / s.vaporDensity;
            const Evaluation vl = (1.0 - s.steamQuality) / s.liquidDensity;
            s.steamSaturation = vg / (vg + vl);
            s.density = 1.0 / (vg + vl);
        }
        return s;
    }

private:
    template <class Evaluation>
    static Scalar scalarValue_(const Evaluation& x)
    { return MathToolbox<Evaluation>::scalarValue(x); }

    template <class Evaluation>
    static void checkPressure_(const Evaluation& p)
    {
        const Scalar pv = scalarValue_(p);
        if (!(pv >= minPressure() && pv <= maxPressure())) {
            throw NumericalProblem("WaterPHFlash: pressure " + std::to_string(pv) +
                                   " Pa outside [" + std::to_string(minPressure()) + ", " +
                                   std::to_string(maxPressure()) + "]");
        }
    }

    // single-phase specific enthalpy and heat capacity at (T,p)
    template <class Evaluation>
    static Evaluation phaseEnthalpy_(const Evaluation& T, const Evaluation& p, bool liquid)
    { return liquid ? H2OType::liquidEnthalpy(T, p) : H2OType::gasEnthalpy(T, p); }

    template <class Evaluation>
    static Evaluation phaseCp_(const Evaluation& T, const Evaluation& p, bool liquid)
    { return liquid ? H2OType::liquidHeatCapacity(T, p) : H2OType::gasHeatCapacity(T, p); }

    /*
     * Solve h = h_phase(T, p) for T in the bracket between Tsat and Tlimit.
     * Scalar safeguarded Newton, then one Newton step in Evaluation
     * arithmetic to attach d/dp and d/dh.
     */
    template <class Evaluation>
    static Evaluation singlePhaseTemperature_(const Evaluation& p,
                                              const Evaluation& h,
                                              Scalar Tsat,
                                              Scalar Tlimit,
                                              bool liquid)
    {
        const Scalar pv = scalarValue_(p);
        const Scalar hv = scalarValue_(h);

        Scalar lo = std::min(Tsat, Tlimit);
        Scalar hi = std::max(Tsat, Tlimit);

        const auto hOf = [&](Scalar T) { return phaseEnthalpy_<Scalar>(T, pv, liquid); };
        const auto cpOf = [&](Scalar T) { return phaseCp_<Scalar>(T, pv, liquid); };

        // the root must be inside the bracket (at the outer limit, too)
        // (a slack of 1e-4 J/kg accepts the limit itself, whose enthalpy is
        // only reproducible up to round-off, for example with fused multiply-add)
        const Scalar hLimit = hOf(Tlimit);
        const Scalar slack = 1.0e-9 * std::max(1.0e5, std::abs(hv));
        if (liquid ? (hv < hLimit - slack) : (hv > hLimit + slack)) {
            throw NumericalProblem("WaterPHFlash: enthalpy " + std::to_string(hv) +
                                   " J/kg is outside the supported range at p=" +
                                   std::to_string(pv) + " Pa");
        }

        // initial guess: linear from the saturation end with the cp there
        Scalar T = Tsat + (hv - hOf(Tsat)) / cpOf(Tsat);
        T = std::min(std::max(T, lo), hi);

        for (int it = 0; it < 100; ++it) {
            const Scalar r = hOf(T) - hv;
            if (std::abs(r) <= 1e-9 * std::max(1.0, std::abs(hv)) ) {
                break;
            }
            // maintain bracket: enthalpy increases with T
            if (r > 0.0) { hi = T; } else { lo = T; }
            Scalar Tn = T - r / cpOf(T);
            if (!(Tn > lo && Tn < hi)) {
                Tn = 0.5 * (lo + hi);
            }
            if (std::abs(Tn - T) < 1e-12 * T) {
                T = Tn;
                break;
            }
            T = Tn;
        }

        // attach derivatives: T = T0 + (h - h(T0,p)) / cp(T0,p)
        const Evaluation T0 = Evaluation(T);
        return T0 + (h - phaseEnthalpy_(T0, p, liquid)) / phaseCp_(T0, p, liquid);
    }
};

} // namespace Opm

#endif
