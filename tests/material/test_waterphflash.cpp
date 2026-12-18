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
 * \brief Tests for the steam-table pressure-enthalpy flash of pure water.
 */
#include "config.h"

#define BOOST_TEST_MODULE WaterPHFlash
#include <boost/test/unit_test.hpp>

#include <opm/common/Exceptions.hpp>
#include <opm/material/components/H2O.hpp>
#include <opm/material/constraintsolvers/SteamPressureEnthalpyProvider.hpp>
#include <opm/material/constraintsolvers/WaterPHFlash.hpp>
#include <opm/material/densead/Evaluation.hpp>

#include <array>
#include <stdexcept>
#include <cmath>
#include <functional>
#include <vector>

using Scalar = double;
using Eval = Opm::DenseAd::Evaluation<Scalar, 2>; // derivatives: 0 = p, 1 = h
using Flash = Opm::WaterPHFlash<Scalar>;
using H2O = Opm::H2O<Scalar>;
using Opm::WaterRegion;

namespace {

Eval var(Scalar v, int idx) { return Eval::createVariable(v, idx); }

Flash::State<Eval> flash(Scalar p, Scalar h)
{ return Flash::solve(var(p, 0), var(h, 1)); }

const std::vector<Scalar> pressures{1.0e5, 5.0e5, 2.0e6, 5.0e6, 1.0e7, 1.5e7};

} // namespace

// Subcooled liquid and superheated steam: recover a known temperature.
BOOST_AUTO_TEST_CASE(RoundTripSinglePhase)
{
    for (Scalar p : pressures) {
        const Scalar Tsat = Flash::saturationTemperature(Eval(p)).value();
        for (Scalar T : {280.0, 320.0, 400.0, Tsat - 5.0, Tsat - 0.5}) {
            if (T <= 275.0 || T >= Tsat) { continue; }
            const Scalar h = H2O::liquidEnthalpy(T, p);
            const auto s = flash(p, h);
            BOOST_CHECK(s.region == WaterRegion::Liquid);
            BOOST_CHECK_SMALL(s.temperature.value() - T, 1e-7);
            BOOST_CHECK_EQUAL(s.steamSaturation.value(), 0.0);
        }
        for (Scalar T : {Tsat + 0.5, Tsat + 5.0, 500.0, 600.0}) {
            if (T <= Tsat || T > 623.0) { continue; }
            const Scalar h = H2O::gasEnthalpy(T, p);
            const auto s = flash(p, h);
            BOOST_CHECK(s.region == WaterRegion::Vapor);
            BOOST_CHECK_SMALL(s.temperature.value() - T, 1e-7);
            BOOST_CHECK_EQUAL(s.steamSaturation.value(), 1.0);
        }
    }
}

// Two-phase: T = Tsat, mass- and volume-weighted consistency.
BOOST_AUTO_TEST_CASE(TwoPhaseConsistency)
{
    for (Scalar p : pressures) {
        const Scalar hl = Flash::saturatedLiquidEnthalpy(Eval(p)).value();
        const Scalar hg = Flash::saturatedVaporEnthalpy(Eval(p)).value();
        BOOST_REQUIRE(hg > hl);
        for (Scalar x : {1e-4, 1e-2, 0.3, 0.7, 0.99}) {
            const Scalar h = hl + x * (hg - hl);
            const auto s = flash(p, h);
            BOOST_CHECK(s.region == WaterRegion::TwoPhase);
            BOOST_CHECK_CLOSE(s.steamQuality.value(), x, 1e-8);
            BOOST_CHECK_CLOSE(s.temperature.value(),
                              Flash::saturationTemperature(Eval(p)).value(), 1e-10);
            const Scalar Sg = s.steamSaturation.value();
            const Scalar rhoL = s.liquidDensity.value();
            const Scalar rhoG = s.vaporDensity.value();
            // mass fraction of steam from saturations and densities
            BOOST_CHECK_CLOSE(Sg * rhoG / (Sg * rhoG + (1 - Sg) * rhoL), x, 1e-8);
            // mixture density
            BOOST_CHECK_CLOSE(s.density.value(), Sg * rhoG + (1 - Sg) * rhoL, 1e-8);
            // h = x hg + (1-x) hl  <=>  rho h = Sg rhoG hg + Sl rhoL hl
            const Scalar lhs = s.density.value() * h;
            const Scalar rhs = Sg * rhoG * hg + (1 - Sg) * rhoL * hl;
            BOOST_CHECK_CLOSE(lhs, rhs, 1e-8);
        }
    }
}

// T and S_g are continuous across the saturation enthalpies.
BOOST_AUTO_TEST_CASE(ContinuityAtBoundaries)
{
    for (Scalar p : pressures) {
        const Scalar hl = Flash::saturatedLiquidEnthalpy(Eval(p)).value();
        const Scalar hg = Flash::saturatedVaporEnthalpy(Eval(p)).value();
        const Scalar eps = 1e-3; // J/kg
        const auto a = flash(p, hl - eps);
        const auto b = flash(p, hl + eps);
        BOOST_CHECK_SMALL(a.temperature.value() - b.temperature.value(), 1e-5);
        BOOST_CHECK_SMALL(a.steamSaturation.value() - b.steamSaturation.value(), 1e-6);
        const auto c = flash(p, hg - eps);
        const auto d = flash(p, hg + eps);
        BOOST_CHECK_SMALL(c.temperature.value() - d.temperature.value(), 1e-5);
        BOOST_CHECK_SMALL(c.steamSaturation.value() - d.steamSaturation.value(), 1e-6);
    }
}

// Derivatives wrt (p, h) against central finite differences, all regions.
BOOST_AUTO_TEST_CASE(DerivativesMatchFiniteDifferences)
{
    struct Q { const char* name; std::function<Eval(const Flash::State<Eval>&)> get; };
    const std::vector<Q> quantities{
        {"T",    [](const auto& s) { return s.temperature; }},
        {"x",    [](const auto& s) { return s.steamQuality; }},
        {"Sg",   [](const auto& s) { return s.steamSaturation; }},
        {"rhoL", [](const auto& s) { return s.liquidDensity; }},
        {"rhoG", [](const auto& s) { return s.vaporDensity; }},
        {"rho",  [](const auto& s) { return s.density; }},
    };

    for (Scalar p : {2.0e5, 2.0e6, 1.0e7}) {
        const Scalar hl = Flash::saturatedLiquidEnthalpy(Eval(p)).value();
        const Scalar hg = Flash::saturatedVaporEnthalpy(Eval(p)).value();
        const std::array<Scalar, 3> hs{0.5 * (H2O::liquidEnthalpy(300.0, p) + hl),
                                       hl + 0.4 * (hg - hl),
                                       0.5 * (hg + H2O::gasEnthalpy(Flash::maxTemperature(), p))};
        for (Scalar h : hs) {
            const auto s0 = flash(p, h);
            const Scalar dp = 1e-4 * p; // relative steps
            const Scalar dh = 1e-4 * std::abs(h);
            // keep the perturbation inside the region
            const auto sp = flash(p + dp, h);
            const auto sm = flash(p - dp, h);
            const auto hp = flash(p, h + dh);
            const auto hm = flash(p, h - dh);
            BOOST_REQUIRE(sp.region == s0.region && sm.region == s0.region);
            BOOST_REQUIRE(hp.region == s0.region && hm.region == s0.region);
            for (const auto& q : quantities) {
                const Scalar fdp = (q.get(sp).value() - q.get(sm).value()) / (2 * dp);
                const Scalar fdh = (q.get(hp).value() - q.get(hm).value()) / (2 * dh);
                const Scalar adp = q.get(s0).derivative(0);
                const Scalar adh = q.get(s0).derivative(1);
                const Scalar scaleP = std::abs(q.get(s0).value()) / p + 1e-30;
                const Scalar scaleH = std::abs(q.get(s0).value()) / std::abs(h) + 1e-30;
                BOOST_CHECK_MESSAGE(std::abs(adp - fdp) <= 1e-4 * scaleP + 1e-4 * std::abs(fdp),
                                    q.name << " d/dp p=" << p << " h=" << h
                                           << " AD=" << adp << " FD=" << fdp);
                BOOST_CHECK_MESSAGE(std::abs(adh - fdh) <= 1e-4 * scaleH + 1e-4 * std::abs(fdh),
                                    q.name << " d/dh p=" << p << " h=" << h
                                           << " AD=" << adh << " FD=" << fdh);
            }
        }
    }
}

// Out-of-range input is reported, not silently clamped.
BOOST_AUTO_TEST_CASE(OutOfRangeThrows)
{
    BOOST_CHECK_THROW(flash(2.0e7, 1.0e6), Opm::NumericalProblem);   // > 16.5 MPa
    BOOST_CHECK_THROW(flash(1.0e2, 1.0e5), Opm::NumericalProblem);   // < triple pressure
    BOOST_CHECK_THROW(flash(1.0e5, -1.0e4), Opm::NumericalProblem);  // colder than triple point
    BOOST_CHECK_THROW(flash(1.0e5, 4.0e6), Opm::NumericalProblem);   // hotter than 623 K
}

// ---- the steam pressure-enthalpy provider ----

using Provider = Opm::SteamPressureEnthalpyProvider<Scalar>;
using FluidSystem = Opm::SteamFluidSystem<Scalar>;

static_assert(Opm::PressureEnthalpyProvider<Provider, Eval, Scalar>);

// The state of the provider is that of the flash, in the phase slots of the fluid system.
BOOST_AUTO_TEST_CASE(ProviderStateMatchesFlashAndFluidSystem)
{
    for (Scalar p : {2.0e5, 2.0e6, 1.0e7}) {
        const Scalar hl = Flash::saturatedLiquidEnthalpy(Eval(p)).value();
        const Scalar hg = Flash::saturatedVaporEnthalpy(Eval(p)).value();
        for (Scalar h : {hl - 1.0e5, hl + 0.3 * (hg - hl), hg + 1.0e5}) {
            const auto f = flash(p, h);
            const auto s = Provider::solve(var(p, 0), var(h, 1));
            BOOST_CHECK_EQUAL(s.temperature().value(), f.temperature.value());
            BOOST_CHECK_EQUAL(s.saturation(FluidSystem::gasPhaseIdx).value(), f.steamSaturation.value());
            BOOST_CHECK_CLOSE(s.saturation(FluidSystem::waterPhaseIdx).value() +
                              s.saturation(FluidSystem::gasPhaseIdx).value(), 1.0, 1e-12);
            BOOST_CHECK_EQUAL(s.saturation(FluidSystem::oilPhaseIdx).value(), 0.0);
            BOOST_CHECK_EQUAL(s.regionId(), static_cast<int>(f.region));
            BOOST_CHECK_EQUAL(s.regionId(), Provider::region(p, h));
            // derivatives are carried through
            BOOST_CHECK_EQUAL(s.temperature().derivative(0), f.temperature.derivative(0));
            BOOST_CHECK(std::isfinite(s.viscosity(FluidSystem::gasPhaseIdx).derivative(1)));
            // single-phase properties are the (p,T) properties of the fluid system
            if (s.regionId() == 0) {
                BOOST_CHECK_CLOSE(s.density(FluidSystem::waterPhaseIdx).value(),
                                  H2O::liquidDensity(f.temperature.value(), p), 1e-10);
            }
            if (s.regionId() == 2) {
                BOOST_CHECK_CLOSE(s.enthalpy(FluidSystem::gasPhaseIdx).value(), h, 1e-10);
                BOOST_CHECK_CLOSE(s.viscosity(FluidSystem::gasPhaseIdx).value(),
                                  H2O::gasViscosity(f.temperature.value(), p), 1e-10);
            }
        }
    }
}

// Initialisation from (p, T, Sg) and back through the flash.
BOOST_AUTO_TEST_CASE(ProviderInitialEnthalpyRoundTrip)
{
    const Scalar p = 3.0e6;
    const Scalar Tsat = Flash::saturationTemperature(Eval(p)).value();

    // subcooled liquid
    {
        const Scalar h = Provider::initialEnthalpy(p, 450.0, 0.0);
        const auto s = Provider::solve(Eval(p), Eval(h));
        BOOST_CHECK_EQUAL(s.regionId(), 0);
        BOOST_CHECK_SMALL(s.temperature().value() - 450.0, 1e-7);
    }
    // superheated steam
    {
        const Scalar h = Provider::initialEnthalpy(p, Tsat + 50.0, 1.0);
        const auto s = Provider::solve(Eval(p), Eval(h));
        BOOST_CHECK_EQUAL(s.regionId(), 2);
        BOOST_CHECK_SMALL(s.temperature().value() - (Tsat + 50.0), 1e-7);
    }
    // two-phase: the steam saturation is returned, T is not used
    for (Scalar Sg : {0.01, 0.4, 0.95}) {
        const Scalar h = Provider::initialEnthalpy(p, 0.0, Sg);
        const auto s = Provider::solve(Eval(p), Eval(h));
        BOOST_CHECK_EQUAL(s.regionId(), 1);
        BOOST_CHECK_CLOSE(s.saturation(FluidSystem::gasPhaseIdx).value(), Sg, 1e-8);
        BOOST_CHECK_CLOSE(s.temperature().value(), Tsat, 1e-10);
    }
    // inconsistent input and out-of-range pressure are rejected
    BOOST_CHECK_THROW(Provider::initialEnthalpy(p, Tsat + 10.0, 0.0), std::invalid_argument);
    BOOST_CHECK_THROW(Provider::initialEnthalpy(p, Tsat - 10.0, 1.0), std::invalid_argument);
    BOOST_CHECK_THROW(Provider::initialEnthalpy(2.0e7, 450.0, 0.0), std::invalid_argument);
}

// Injected liquid is not hotter, and injected steam not colder, than saturation.
BOOST_AUTO_TEST_CASE(ProviderInjectionEnthalpyIsClamped)
{
    const Scalar p = 3.0e6;
    const Scalar Tsat = Flash::saturationTemperature(Eval(p)).value();
    const Scalar hl = Flash::saturatedLiquidEnthalpy(Eval(p)).value();
    const Scalar hg = Flash::saturatedVaporEnthalpy(Eval(p)).value();

    BOOST_CHECK_CLOSE(Provider::injectionEnthalpy(FluidSystem::waterPhaseIdx, Eval(p), Eval(400.0)).value(),
                      H2O::liquidEnthalpy(400.0, p), 1e-10);
    BOOST_CHECK_CLOSE(Provider::injectionEnthalpy(FluidSystem::waterPhaseIdx, Eval(p), Eval(Tsat + 30.0)).value(),
                      hl, 1e-8);
    BOOST_CHECK_CLOSE(Provider::injectionEnthalpy(FluidSystem::gasPhaseIdx, Eval(p), Eval(Tsat + 30.0)).value(),
                      H2O::gasEnthalpy(Tsat + 30.0, p), 1e-10);
    BOOST_CHECK_CLOSE(Provider::injectionEnthalpy(FluidSystem::gasPhaseIdx, Eval(p), Eval(Tsat - 30.0)).value(),
                      hg, 1e-8);
}
