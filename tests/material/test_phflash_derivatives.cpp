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
 * \brief Tests for the P-H flash with derivatives (PHFlashDerivatives).
 *
 * The values are compared with PHFlash, which is not changed, and the derivatives of the temperature, the
 * liquid fraction and the phase compositions wrt (p, h, z) with central finite differences of PHFlash.
 * The AD variables are slot 0 = pressure, slot 1 = specific enthalpy, slot 2 = z of the first component.
 */
#include "config.h"

#define BOOST_TEST_MODULE PHFlashDerivatives
#include <boost/test/unit_test.hpp>

#include <opm/material/components/ComponentCp.hpp>
#include <opm/material/constraintsolvers/MixtureEnthalpy.hpp>
#include <opm/material/constraintsolvers/PHFlash.hpp>
#include <opm/material/constraintsolvers/PHFlashDerivatives.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>

#include "flashTestFixtures.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <tuple>
#include <utility>

using Scalar = double;
using Opm::EnthalpyModel;
using Opm::PTFlashMethod;
using Opm::FlashTest::FlashCase;
using Opm::FlashTest::makeInitialState;
using Opm::FlashTest::runFlash;

using FluidSystem = Opm::FlashTest::TwoComponentFluidSystem<Scalar>;
using Evaluation = Opm::FlashTest::FlashEvaluation<FluidSystem>;   // p, h, z0
using State = Opm::CompositionalFluidState<Evaluation, FluidSystem>;
using Enthalpy = Opm::MixtureEnthalpy<Scalar, FluidSystem>;
using PhFlash = Opm::PHFlash<Scalar, FluidSystem>;
using PhFlashAD = Opm::PHFlashDerivatives<Scalar, FluidSystem>;

namespace {

constexpr double ptTolerance = 1.e-8;
constexpr int oil = FluidSystem::oilPhaseIdx;
constexpr int gas = FluidSystem::gasPhaseIdx;

PhFlashAD::Config makeConfig(const EnthalpyModel model = EnthalpyModel::caloric)
{
    PhFlashAD::Config cfg;
    cfg.cpTable = Opm::FlashTest::f1CpTable();
    cfg.model = model;
    cfg.tempMin = 250.;
    cfg.tempMax = 600.;
    return cfg;
}

// the caloric mixture enthalpy [J/mol] of the feed flashed at (p, T)
double enthalpyAt(const double p, const double T, const std::array<double, 2>& z,
                  const EnthalpyModel model = EnthalpyModel::caloric)
{
    FlashCase<2> probe{"enthalpy probe", p, T, z};
    const auto outcome = runFlash<FluidSystem, Evaluation>(probe);
    return Enthalpy::mixtureEnthalpy(outcome.state, Opm::FlashTest::f1CpTable(), model);
}

// the input state of the derivative flash: p, z0 AD variables, the temperature is set by the flash
State makeInput(const double p, const double z0)
{
    State fs;
    const Evaluation pEv = Evaluation::createVariable(p, 0);
    fs.setPressure(oil, pEv);
    fs.setPressure(gas, pEv);
    const Evaluation z0Ev = Evaluation::createVariable(z0, 2);
    fs.setMoleFraction(0, z0Ev);
    fs.setMoleFraction(1, 1.0 - z0Ev);
    fs.setTemperature(Evaluation(300.0));
    return fs;
}

struct Outcome
{
    bool ok;
    State state;
};

Outcome solveWithDerivatives(const double p, const double h, const double z0, const bool useSeed = false,
                             const double guess = -1.0, const EnthalpyModel model = EnthalpyModel::caloric)
{
    Outcome out{false, makeInput(p, z0)};
    const Evaluation hEv = Evaluation::createVariable(h, 1);
    out.ok = PhFlashAD::solve(out.state, hEv, makeConfig(model), PTFlashMethod::Ssi, ptTolerance, useSeed, guess);
    return out;
}

// the reference: PHFlash on values
struct Reference
{
    double T, L, x0, y0;
};

Reference referenceAt(const double p, const double h, const double z0, const EnthalpyModel model)
{
    auto fs = makeInitialState<FluidSystem, Evaluation>(p, 300.0, {z0, 1.0 - z0});
    const bool ok = PhFlash::solve(fs, h, makeConfig(model), PTFlashMethod::Ssi, ptTolerance);
    BOOST_REQUIRE_MESSAGE(ok, "PHFlash found no solution");
    return {Opm::getValue(fs.temperature(0)), Opm::getValue(fs.L()),
            Opm::getValue(fs.moleFraction(oil, 0)), Opm::getValue(fs.moleFraction(gas, 0))};
}

// compare the derivatives wrt (p, h, z0) of the quantities with central differences of PHFlash
void checkDerivatives(const double p, const double h, const double z0, const EnthalpyModel model = EnthalpyModel::caloric)
{
    const auto out = solveWithDerivatives(p, h, z0, false, -1.0, model);
    BOOST_REQUIRE(out.ok);
    const auto& fs = out.state;

    const Reference ref = referenceAt(p, h, z0, model);
    BOOST_CHECK_SMALL(Opm::getValue(fs.temperature(0)) - ref.T, 1e-5);
    BOOST_CHECK_SMALL(Opm::getValue(fs.L()) - ref.L, 1e-6);
    BOOST_CHECK_SMALL(Opm::getValue(fs.moleFraction(oil, 0)) - ref.x0, 1e-6);
    BOOST_CHECK_SMALL(Opm::getValue(fs.moleFraction(gas, 0)) - ref.y0, 1e-6);

    BOOST_TEST_MESSAGE("p = " << p << " Pa, h = " << h << " J/mol, z0 = " << z0 << ": T = " << ref.T << " K, L = " << ref.L
                       << ", dT/d(p,h,z0) = " << fs.temperature(0).derivative(0) << " " << fs.temperature(0).derivative(1)
                       << " " << fs.temperature(0).derivative(2) << ", dL/d(p,h,z0) = " << fs.L().derivative(0) << " "
                       << fs.L().derivative(1) << " " << fs.L().derivative(2));
    const std::array<double, 3> steps = {1e-4 * p, 20.0, 1e-5};
    for (int v = 0; v < 3; ++v) {
        std::array<double, 3> up = {p, h, z0}, down = {p, h, z0};
        up[v] += steps[v];
        down[v] -= steps[v];
        const Reference a = referenceAt(up[0], up[1], up[2], model);
        const Reference b = referenceAt(down[0], down[1], down[2], model);
        const auto fd = [&](const double Reference::*member) { return (a.*member - b.*member) / (2.0 * steps[v]); };
        const auto check = [&](const char* name, const double analytic, const double numeric) {
            // relative to the size of the derivative, with a floor of the finite-difference noise
            const double scale = 1e-3 * std::max(std::abs(numeric), std::abs(analytic)) + 1e-4 * std::abs(numeric)
                + 1e-9 / steps[v];
            BOOST_CHECK_MESSAGE(std::abs(analytic - numeric) <= scale,
                                name << " d/d" << (v == 0 ? "p" : v == 1 ? "h" : "z0") << ": analytic " << analytic
                                     << " finite difference " << numeric);
        };
        check("T", fs.temperature(0).derivative(v), fd(&Reference::T));
        check("L", fs.L().derivative(v), fd(&Reference::L));
        check("x0", fs.moleFraction(oil, 0).derivative(v), fd(&Reference::x0));
        check("y0", fs.moleFraction(gas, 0).derivative(v), fd(&Reference::y0));
    }
}

} // namespace

BOOST_AUTO_TEST_CASE(TwoPhaseValuesAndDerivatives)
{
    const double p = Opm::FlashTest::f1Pressure, z0 = 0.5;
    const double h = enthalpyAt(p, Opm::FlashTest::f1Temperature, {z0, 1.0 - z0});
    const auto out = solveWithDerivatives(p, h, z0);
    BOOST_REQUIRE(out.ok);
    const double L = Opm::getValue(out.state.L());
    BOOST_REQUIRE_MESSAGE(L > 0.0 && L < 1.0, "the test point is not two-phase, L = " << L);
    BOOST_CHECK_SMALL(Opm::getValue(out.state.temperature(0)) - Opm::FlashTest::f1Temperature, 1e-5);
    checkDerivatives(p, h, z0);
}

BOOST_AUTO_TEST_CASE(SinglePhaseDerivatives)
{
    // a lean feed well above its dew point (vapour), and a heavy feed well below its bubble point (liquid)
    const double p = Opm::FlashTest::f1Pressure;
    for (const auto& [z0, T] : {std::pair{0.9, 540.0}, std::pair{0.1, 280.0}}) {
        const double h = enthalpyAt(p, T, {z0, 1.0 - z0});
        const auto out = solveWithDerivatives(p, h, z0);
        BOOST_REQUIRE(out.ok);
        const double L = Opm::getValue(out.state.L());
        BOOST_REQUIRE_MESSAGE(!(L > 0.0 && L < 1.0), "the test point z0 = " << z0 << ", T = " << T
                                                      << " is not single-phase, L = " << L);
        checkDerivatives(p, h, z0);
    }
}

// stableRootPhase gives the cubic root of lower Gibbs energy of a single phase at (T, p, z): the vapour root (gas) of the
// heavy-rich feed above its dew point, the liquid root (oil) below its bubble point. It is the root on which phaseEnthalpy takes
// the residual enthalpy of the phase of a single-phase state, whatever the label of that phase. Where the cubic has a single
// root the two roots coincide and the answer is oil: the vapour point has three roots.
BOOST_AUTO_TEST_CASE(StableRootPhaseOfASinglePhaseState)
{
    const auto cfg = makeConfig(EnthalpyModel::eos_departure);
    for (const auto& [p, z0, T, expected] : {std::tuple{1e5, 0.1, 480.0, gas}, std::tuple{50e5, 0.1, 280.0, oil}}) {
        BOOST_CHECK_EQUAL(PhFlashAD::stableRootPhase(T, p, {z0, 1.0 - z0}, 0), static_cast<unsigned>(expected));

        // the phase enthalpy of the single phase of the flashed state is the departure enthalpy on that root
        const double h = enthalpyAt(p, T, {z0, 1.0 - z0}, EnthalpyModel::eos_departure);
        const auto out = solveWithDerivatives(p, h, z0, false, -1.0, EnthalpyModel::eos_departure);
        BOOST_REQUIRE(out.ok);
        const double L = Opm::getValue(out.state.L());
        BOOST_REQUIRE_MESSAGE(!(L > 0.0 && L < 1.0), "the test point z0 = " << z0 << ", T = " << T << " is not single-phase");
        const unsigned present = L > 0.5 ? oil : gas;
        BOOST_CHECK_CLOSE(Opm::getValue(PhFlashAD::phaseEnthalpy(out.state, present, cfg)),
                          Opm::getValue(Enthalpy::departurePhaseEnthalpy(out.state, present, static_cast<unsigned>(expected),
                                                                         cfg.cpTable)), 1e-8);
    }
}

// A pure component is what the simulator needs stableRootPhase for. In the mixture above the roots coincide at 280 K and
// 50 bar, so the answer is oil there anyway. Pure nC10 at 480 K has distinct roots at both pressures, so only the pressure
// changes the answer: the vapour root (gas) at 1 bar, the liquid root (oil) at 5 bar.
BOOST_AUTO_TEST_CASE(StableRootPhaseOfAPureComponent)
{
    const std::array<double, 2> decane{0.0, 1.0};
    BOOST_CHECK_EQUAL(PhFlashAD::stableRootPhase(480.0, 1e5, decane, 0), static_cast<unsigned>(gas));
    BOOST_CHECK_EQUAL(PhFlashAD::stableRootPhase(480.0, 5e5, decane, 0), static_cast<unsigned>(oil));
}

BOOST_AUTO_TEST_CASE(StartValuesDoNotChangeTheResult)
{
    const double p = Opm::FlashTest::f1Pressure, z0 = 0.5;
    const double h = enthalpyAt(p, Opm::FlashTest::f1Temperature, {z0, 1.0 - z0});
    const auto cold = solveWithDerivatives(p, h, z0);
    const auto guessed = solveWithDerivatives(p, h, z0, false, 310.0);
    // seeded by the converged split of the cold flash
    Outcome seeded{false, makeInput(p, z0)};
    for (int compIdx = 0; compIdx < 2; ++compIdx) {
        seeded.state.setKvalue(compIdx, Evaluation(Opm::getValue(cold.state.K(compIdx))));
    }
    seeded.state.setLvalue(Evaluation(Opm::getValue(cold.state.L())));
    seeded.ok = PhFlashAD::solve(seeded.state, Evaluation::createVariable(h, 1), makeConfig(), PTFlashMethod::Ssi,
                                 ptTolerance, true, Opm::getValue(cold.state.temperature(0)));
    BOOST_REQUIRE(cold.ok && guessed.ok && seeded.ok);
    const std::array<const State*, 2> others = {&guessed.state, &seeded.state};
    for (const State* other : others) {
        BOOST_CHECK_SMALL(Opm::getValue(other->temperature(0)) - Opm::getValue(cold.state.temperature(0)), 1e-6);
        BOOST_CHECK_SMALL(Opm::getValue(other->L()) - Opm::getValue(cold.state.L()), 1e-6);
        for (int v = 0; v < 3; ++v) {
            BOOST_CHECK_SMALL(other->L().derivative(v) - cold.state.L().derivative(v),
                              1e-5 * (1.0 + std::abs(cold.state.L().derivative(v))));
        }
    }
}

BOOST_AUTO_TEST_CASE(EnthalpyOutsideTheIntervalFails)
{
    const double p = Opm::FlashTest::f1Pressure, z0 = 0.5;
    const auto cfg = makeConfig();
    double hLo = 0.0, hHi = 0.0;
    for (int i = 0; i < 2; ++i) {
        const double T = i == 0 ? cfg.tempMin : cfg.tempMax;
        double h = 0.0;
        for (int c = 0; c < 2; ++c) {
            h += (c == 0 ? z0 : 1.0 - z0) * cfg.cpTable[c].enthalpyIntegral(std::clamp(T, cfg.cpTable[c].minTemperature,
                                                                                         cfg.cpTable[c].maxTemperature));
        }
        (i == 0 ? hLo : hHi) = h;
    }
    BOOST_CHECK(!solveWithDerivatives(p, hHi + 1.0e5, z0).ok);
    BOOST_CHECK(!solveWithDerivatives(p, hLo - 1.0e5, z0).ok);
}

// ---- the EOS departure model ----

BOOST_AUTO_TEST_CASE(DepartureTwoPhaseValuesAndDerivatives)
{
    const auto model = EnthalpyModel::eos_departure;
    const double p = Opm::FlashTest::f1Pressure, z0 = 0.5;
    const double h = enthalpyAt(p, Opm::FlashTest::f1Temperature, {z0, 1.0 - z0}, model);
    const auto out = solveWithDerivatives(p, h, z0, false, -1.0, model);
    BOOST_REQUIRE(out.ok);
    const double L = Opm::getValue(out.state.L());
    BOOST_REQUIRE_MESSAGE(L > 0.0 && L < 1.0, "the test point is not two-phase, L = " << L);
    BOOST_CHECK_SMALL(Opm::getValue(out.state.temperature(0)) - Opm::FlashTest::f1Temperature, 1e-5);
    // the departure enthalpy depends on the pressure: a Joule-Thomson effect
    BOOST_CHECK(std::abs(out.state.temperature(0).derivative(0)) > 1e-9);
    checkDerivatives(p, h, z0, model);
}

BOOST_AUTO_TEST_CASE(DepartureSinglePhaseDerivatives)
{
    const auto model = EnthalpyModel::eos_departure;
    const double p = Opm::FlashTest::f1Pressure;
    for (const auto& [z0, T] : {std::pair{0.9, 540.0}, std::pair{0.1, 280.0}}) {
        const double h = enthalpyAt(p, T, {z0, 1.0 - z0}, model);
        const auto out = solveWithDerivatives(p, h, z0, false, -1.0, model);
        BOOST_REQUIRE(out.ok);
        const double L = Opm::getValue(out.state.L());
        BOOST_REQUIRE_MESSAGE(!(L > 0.0 && L < 1.0), "the test point z0 = " << z0 << ", T = " << T
                                                      << " is not single-phase, L = " << L);
        BOOST_CHECK_SMALL(Opm::getValue(out.state.temperature(0)) - T, 1e-5);
        checkDerivatives(p, h, z0, model);
    }
}

BOOST_AUTO_TEST_CASE(DepartureStartValuesDoNotChangeTheResult)
{
    const auto model = EnthalpyModel::eos_departure;
    const double p = Opm::FlashTest::f1Pressure, z0 = 0.5;
    const double h = enthalpyAt(p, Opm::FlashTest::f1Temperature, {z0, 1.0 - z0}, model);
    const auto cold = solveWithDerivatives(p, h, z0, false, -1.0, model);
    BOOST_REQUIRE(cold.ok);
    // a guess far from the solution, and the solution of a neighbouring state as the guess and the seed
    const auto far = solveWithDerivatives(p, h, z0, false, 520.0, model);
    BOOST_REQUIRE(far.ok);
    Outcome seeded{false, makeInput(p, z0)};
    for (int compIdx = 0; compIdx < 2; ++compIdx) {
        seeded.state.setKvalue(compIdx, Evaluation(Opm::getValue(cold.state.K(compIdx)) * 1.05));
    }
    seeded.state.setLvalue(Evaluation(Opm::getValue(cold.state.L()) * 0.9));
    seeded.ok = PhFlashAD::solve(seeded.state, Evaluation::createVariable(h, 1), makeConfig(model), PTFlashMethod::Ssi,
                                 ptTolerance, true, Opm::getValue(cold.state.temperature(0)) + 3.0);
    BOOST_REQUIRE(seeded.ok);
    const std::array<const State*, 2> others = {&far.state, &seeded.state};
    for (const State* other : others) {
        BOOST_CHECK_SMALL(Opm::getValue(other->temperature(0)) - Opm::getValue(cold.state.temperature(0)), 1e-5);
        for (int v = 0; v < 3; ++v) {
            BOOST_CHECK_SMALL(other->temperature(0).derivative(v) - cold.state.temperature(0).derivative(v),
                              1e-5 * (1.0 + std::abs(cold.state.temperature(0).derivative(v))));
            BOOST_CHECK_SMALL(other->L().derivative(v) - cold.state.L().derivative(v),
                              1e-4 * (1.0 + std::abs(cold.state.L().derivative(v))));
        }
    }
}

BOOST_AUTO_TEST_CASE(DepartureFailsWhereTheEnthalpyIsNotAttained)
{
    const double p = Opm::FlashTest::f1Pressure, z0 = 0.5;
    // far above the enthalpy at the hot end of the interval and below the one at the cold end
    BOOST_CHECK(!solveWithDerivatives(p, 1.0e6, z0, false, -1.0, EnthalpyModel::eos_departure).ok);
    BOOST_CHECK(!solveWithDerivatives(p, -1.0e6, z0, false, -1.0, EnthalpyModel::eos_departure).ok);
}

// ---- the values-only solution (for the update limiter of a Newton method)

BOOST_AUTO_TEST_CASE(ValuesOnlySolutionAgreesWithTheSolutionWithDerivatives)
{
    const std::array<std::pair<double, double>, 3> cases = {{{0.5, 300.0}, {0.9, 540.0}, {0.1, 280.0}}};   // {z0, T}
    for (const auto model : {EnthalpyModel::caloric, EnthalpyModel::eos_departure}) {
        for (const auto& [z0, T] : cases) {
            const double p = Opm::FlashTest::f1Pressure;
            const double h = enthalpyAt(p, T, {z0, 1.0 - z0}, model);
            const auto full = solveWithDerivatives(p, h, z0, false, -1.0, model);
            BOOST_REQUIRE(full.ok);

            State input = makeInput(p, z0);
            const auto values = PhFlashAD::solveValues(input, h, makeConfig(model), PTFlashMethod::Ssi, ptTolerance);
            BOOST_REQUIRE(values.has_value());
            BOOST_CHECK_SMALL(values->temperature - Opm::getValue(full.state.temperature(0)), 1e-5);
            const double L = Opm::getValue(full.state.L());
            BOOST_CHECK_SMALL(values->L - L, 1e-6);
            BOOST_CHECK_EQUAL(values->hasSplit, L > 0.0 && L < 1.0);
            if (values->hasSplit) {
                // K of a flashed state is the seed of the flash: the converged ratios are those of the compositions of the phases
                for (int c = 0; c < 2; ++c) {
                    const double K = Opm::getValue(full.state.moleFraction(gas, c)) / Opm::getValue(full.state.moleFraction(oil, c));
                    BOOST_CHECK_SMALL(values->K[c] - K, 1e-5 * (1.0 + K));
                }
            }

            // from a seed, with a guess: the same
            State seededInput = makeInput(p, z0);
            if (values->hasSplit) {
                for (int c = 0; c < 2; ++c) {
                    seededInput.setKvalue(c, Evaluation(values->K[c] * 1.1));
                }
                seededInput.setLvalue(Evaluation(values->L * 0.9));
            }
            const auto seeded = PhFlashAD::solveValues(seededInput, h, makeConfig(model), PTFlashMethod::Ssi, ptTolerance,
                                                       values->hasSplit, values->temperature + 3.0);
            BOOST_REQUIRE(seeded.has_value());
            BOOST_CHECK_SMALL(seeded->temperature - values->temperature, 1e-5);
            BOOST_CHECK_SMALL(seeded->L - values->L, 1e-6);
        }
    }
}

// solveValues starts the isothermal flash from the seed of the state, as solve() does, also with the caloric model. A converged
// flash does not depend on its start, so this checks that the two agree for seeds that are not the converged split (it does not
// show which start was used).
BOOST_AUTO_TEST_CASE(ValuesOnlySolutionStartsFromTheSeedAsTheSolutionWithDerivativesDoes)
{
    const double p = Opm::FlashTest::f1Pressure, z0 = 0.5;
    for (const auto model : {EnthalpyModel::caloric, EnthalpyModel::eos_departure}) {
        const double h = enthalpyAt(p, Opm::FlashTest::f1Temperature, {z0, 1.0 - z0}, model);
        const auto cold = solveWithDerivatives(p, h, z0, false, -1.0, model);
        BOOST_REQUIRE(cold.ok);
        const double Tcold = Opm::getValue(cold.state.temperature(0));
        const double Lcold = Opm::getValue(cold.state.L());
        BOOST_REQUIRE(Lcold > 0.0 && Lcold < 1.0);
        // seeds: the converged split, a perturbed one, and one far from it
        for (const double factor : {1.0, 1.3, 4.0}) {
            BOOST_TEST_CONTEXT("model " << static_cast<int>(model) << ", the K values of the seed times " << factor) {
                const auto seed = [&](State& fs) {
                    for (int c = 0; c < 2; ++c) {
                        fs.setKvalue(c, Evaluation(Opm::getValue(cold.state.K(c)) * (c == 0 ? factor : 1.0)));
                    }
                    fs.setLvalue(Evaluation(Lcold * 0.7));
                };
                State input = makeInput(p, z0);
                seed(input);
                const auto values = PhFlashAD::solveValues(input, h, makeConfig(model), PTFlashMethod::Ssi, ptTolerance, true, Tcold);

                Outcome full{false, makeInput(p, z0)};
                seed(full.state);
                full.ok = PhFlashAD::solve(full.state, Evaluation::createVariable(h, 1), makeConfig(model), PTFlashMethod::Ssi,
                                           ptTolerance, true, Tcold);
                BOOST_REQUIRE(values.has_value() && full.ok);
                BOOST_CHECK_SMALL(values->temperature - Opm::getValue(full.state.temperature(0)), 1e-6);
                BOOST_CHECK_SMALL(values->L - Opm::getValue(full.state.L()), 1e-6);
                BOOST_CHECK_SMALL(values->temperature - Tcold, 1e-5);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(ValuesOnlySolutionFailsWhereTheEnthalpyIsNotAttained)
{
    State input = makeInput(Opm::FlashTest::f1Pressure, 0.5);
    for (const auto model : {EnthalpyModel::caloric, EnthalpyModel::eos_departure}) {
        BOOST_CHECK(!PhFlashAD::solveValues(input, 1.0e6, makeConfig(model), PTFlashMethod::Ssi, ptTolerance));
        BOOST_CHECK(!PhFlashAD::solveValues(input, -1.0e6, makeConfig(model), PTFlashMethod::Ssi, ptTolerance));
    }
}

// ---- the derivative convention of the eos_departure model is checked

BOOST_AUTO_TEST_CASE(StatesThatBreakTheDerivativeConventionAreRefused)
{
    const auto cfg = makeConfig(EnthalpyModel::eos_departure);
    const Evaluation h = Evaluation::createVariable(2.0e3, 1);
    const auto attempt = [&](State& fs) {
        return PhFlashAD::solve(fs, h, cfg, PTFlashMethod::Ssi, ptTolerance);
    };

    // the gas pressure is another variable than the oil pressure
    State otherGasPressure = makeInput(50e5, 0.5);
    otherGasPressure.setPressure(gas, Evaluation(50e5));
    BOOST_CHECK_THROW(attempt(otherGasPressure), std::logic_error);

    // the last mole fraction is not 1 - z0 in its derivatives (nor in its value)
    State otherDerivatives = makeInput(50e5, 0.5);
    otherDerivatives.setMoleFraction(1, Evaluation(0.5));
    BOOST_CHECK_THROW(attempt(otherDerivatives), std::logic_error);
    State otherValue = makeInput(50e5, 0.5);
    otherValue.setMoleFraction(1, 0.9 - Evaluation::createVariable(0.5, 2));
    BOOST_CHECK_THROW(attempt(otherValue), std::logic_error);
}

// ---- a near-pure feed in its latent-heat window

BOOST_AUTO_TEST_CASE(NearPureFeedInTheLatentHeatWindow)
{
    // Almost pure heavy component at a subcritical pressure: with the departure model H(T) rises by the latent heat over a very
    // small temperature range, so a small Newton step does not show that the enthalpy is matched. solve() has to agree with PHFlash
    // on whether there is a solution, and give the same temperature and liquid fraction where there is one.
    const double p = 1e5;
    const auto model = EnthalpyModel::eos_departure;
    for (const double z0 : {1e-4, 1e-8}) {
        // the enthalpies of the last all-liquid and the first all-vapour state, found by a temperature scan
        double hLiquid = 0.0, hVapour = 0.0;
        bool vapour = false;
        for (double T = 445.0; T < 447.5 && !vapour; T += 0.05) {
            Opm::FlashTest::FlashCase<2> probe{"latent heat window", p, T, {z0, 1.0 - z0}};
            const auto o = runFlash<FluidSystem, Evaluation>(probe);
            const double h = Enthalpy::mixtureEnthalpy(o.state, Opm::FlashTest::f1CpTable(), model);
            if (Opm::getValue(o.state.L()) >= 1.0) {
                hLiquid = h;
            }
            else if (Opm::getValue(o.state.L()) <= 0.0) {
                hVapour = h;
                vapour = true;
            }
        }
        BOOST_REQUIRE(vapour && hVapour > hLiquid);

        for (int k = 1; k < 10; ++k) {
            const double h = hLiquid + (hVapour - hLiquid) * k / 10.0;
            const auto out = solveWithDerivatives(p, h, z0, false, -1.0, model);
            auto fs = makeInitialState<FluidSystem, Evaluation>(p, 300.0, {z0, 1.0 - z0});
            const bool referenceOk = PhFlash::solve(fs, h, makeConfig(model), PTFlashMethod::Ssi, ptTolerance);
            BOOST_CHECK_MESSAGE(out.ok == referenceOk, "z0 " << z0 << ", h " << h << ": solve " << out.ok << ", PHFlash " << referenceOk);
            if (out.ok && referenceOk) {
                BOOST_CHECK_SMALL(Opm::getValue(out.state.temperature(0)) - Opm::getValue(fs.temperature(0)), 1e-4);
                BOOST_CHECK_SMALL(Opm::getValue(out.state.L()) - Opm::getValue(fs.L()), 1e-4);
            }
        }
    }
}

// A seed with 0 < L < 1 makes the isothermal flash start from that split, without the stability test of PTFlash. A seeded step
// across a bubble or a dew point has to find the single phase that is the solution, as the cold start does.
BOOST_AUTO_TEST_CASE(SeededStepAcrossABubbleOrDewPoint)
{
    // a decane-rich feed at 10 bar: the window of two phases is inside the temperature range of the heat capacities
    const double p = 10e5, z0 = 0.05;
    const std::array<double, 2> z = {z0, 1.0 - z0};

    // the temperatures of the bubble and the dew point, from a scan
    double Tbubble = 0.0, Tdew = 0.0;
    for (double T = 255.0; T < 600.0 && Tdew == 0.0; T += 0.25) {
        Opm::FlashTest::FlashCase<2> probe{"window", p, T, z};
        const double L = Opm::getValue(Opm::FlashTest::runFlash<FluidSystem, Evaluation>(probe).state.L());
        if (Tbubble == 0.0 && L < 1.0) {
            Tbubble = T;
        }
        if (L <= 0.0) {
            Tdew = T;
        }
    }
    BOOST_REQUIRE_MESSAGE(Tbubble > 270.0 && Tdew > Tbubble + 10.0 && Tdew < 590.0, "bubble " << Tbubble << " K, dew " << Tdew << " K");

    // {the temperature of the seed, the temperature of the solution}: into the liquid, into the vapour, from the middle
    struct Step { double from, to; };
    const std::array<Step, 5> steps = {{{Tbubble + 0.5, Tbubble - 5.0}, {Tdew - 0.5, Tdew + 5.0}, {0.5 * (Tbubble + Tdew), Tbubble - 5.0},
                                        {0.5 * (Tbubble + Tdew), Tdew + 5.0}, {Tbubble + 0.5, Tdew - 0.5}}};
    for (const auto model : {EnthalpyModel::caloric, EnthalpyModel::eos_departure}) {
        for (const auto& step : steps) {
            BOOST_TEST_CONTEXT("model " << static_cast<int>(model) << ", from " << step.from << " K to " << step.to << " K") {
                const double hFrom = enthalpyAt(p, step.from, z, model);
                const double hTo = enthalpyAt(p, step.to, z, model);
                const auto start = solveWithDerivatives(p, hFrom, z0, false, -1.0, model);
                const auto cold = solveWithDerivatives(p, hTo, z0, false, -1.0, model);
                BOOST_REQUIRE_MESSAGE(start.ok && cold.ok, "start " << start.ok << ", cold " << cold.ok << ", window " << Tbubble << " to " << Tdew << " K");
                const double Lstart = Opm::getValue(start.state.L());
                BOOST_REQUIRE_MESSAGE(Lstart > 0.0 && Lstart < 1.0, "the start is not two-phase, L = " << Lstart);

                Outcome seeded{false, makeInput(p, z0)};
                for (int c = 0; c < 2; ++c) {
                    seeded.state.setKvalue(c, Evaluation(Opm::getValue(start.state.K(c))));
                }
                seeded.state.setLvalue(Evaluation(Lstart));
                seeded.ok = PhFlashAD::solve(seeded.state, Evaluation::createVariable(hTo, 1), makeConfig(model), PTFlashMethod::Ssi,
                                             ptTolerance, true, Opm::getValue(start.state.temperature(0)));
                BOOST_REQUIRE(seeded.ok);
                BOOST_CHECK_SMALL(Opm::getValue(seeded.state.temperature(0)) - Opm::getValue(cold.state.temperature(0)), 1e-5);
                BOOST_CHECK_SMALL(Opm::getValue(seeded.state.L()) - Opm::getValue(cold.state.L()), 1e-6);
                for (int v = 0; v < 3; ++v) {
                    BOOST_CHECK_SMALL(seeded.state.temperature(0).derivative(v) - cold.state.temperature(0).derivative(v),
                                      1e-4 * (1.0 + std::abs(cold.state.temperature(0).derivative(v))));
                }
            }
        }
    }
}

// ---- three components: the derivatives wrt p, h, z_0 and z_1 (z_2 is the dependent one)

namespace {

using FluidSystem3 = Opm::FlashTest::F2FluidSystem<Scalar>;   // CO2, C1, C10
using Evaluation3 = Opm::FlashTest::FlashEvaluation<FluidSystem3>;   // p, T/h, z_0, z_1
using State3 = Opm::CompositionalFluidState<Evaluation3, FluidSystem3>;
using PhFlash3 = Opm::PHFlash<Scalar, FluidSystem3>;
using PhFlashAD3 = Opm::PHFlashDerivatives<Scalar, FluidSystem3>;

struct RegisterF3Components
{
    RegisterF3Components() { Opm::FlashTest::registerF2Components<Scalar>(); }
};

// the quantities of a solution that are compared: T, L and the compositions of both phases
struct Quantities3
{
    double T, L;
    std::array<double, 3> x, y;
};

PhFlashAD3::Config makeConfig3(const EnthalpyModel model)
{
    PhFlashAD3::Config cfg;
    cfg.cpTable = Opm::FlashTest::f2CpTable();
    cfg.model = model;
    cfg.tempMin = 250.;
    cfg.tempMax = 600.;
    return cfg;
}

double enthalpyAt3(const double p, const double T, const std::array<double, 3>& z, const EnthalpyModel model)
{
    FlashCase<3> probe{"enthalpy probe", p, T, z};
    const auto outcome = runFlash<FluidSystem3, Evaluation3>(probe);
    return Opm::MixtureEnthalpy<Scalar, FluidSystem3>::mixtureEnthalpy(outcome.state, Opm::FlashTest::f2CpTable(), model);
}

// the reference: PHFlash on values
Quantities3 referenceAt3(const double p, const double h, const std::array<double, 3>& z, const EnthalpyModel model)
{
    auto fs = makeInitialState<FluidSystem3, Evaluation3>(p, 300.0, z);
    // a tight temperature tolerance: the differences of T over a step of 1e-5 in z are of the size of 1e-5 K
    auto cfg = makeConfig3(model);
    cfg.temperatureTolerance = 1e-10;
    const bool ok = PhFlash3::solve(fs, h, cfg, PTFlashMethod::Ssi, ptTolerance);
    BOOST_REQUIRE_MESSAGE(ok, "PHFlash found no solution");
    Quantities3 q{Opm::getValue(fs.temperature(0)), Opm::getValue(fs.L()), {}, {}};
    for (int c = 0; c < 3; ++c) {
        q.x[c] = Opm::getValue(fs.moleFraction(FluidSystem3::oilPhaseIdx, c));
        q.y[c] = Opm::getValue(fs.moleFraction(FluidSystem3::gasPhaseIdx, c));
    }
    return q;
}

} // namespace

BOOST_GLOBAL_FIXTURE(RegisterF3Components);

BOOST_AUTO_TEST_CASE(ThreeComponentDerivativesAgreeWithFiniteDifferences)
{
    struct Point { double p, T; std::array<double, 3> z; };
    // two phases, vapour, and two phases with another feed
    const std::array<Point, 3> points = {{{Opm::FlashTest::f2Pressure, Opm::FlashTest::f2Temperature, Opm::FlashTest::f2Z},
                                          {Opm::FlashTest::f2Pressure, 480.0, Opm::FlashTest::f2Z},
                                          {30e5, 350.0, {0.2, 0.5, 0.3}}}};
    for (const auto model : {EnthalpyModel::caloric, EnthalpyModel::eos_departure}) {
        for (const auto& pt : points) {
            BOOST_TEST_CONTEXT("model " << static_cast<int>(model) << ", p " << pt.p << " Pa, T " << pt.T << " K") {
                const double h = enthalpyAt3(pt.p, pt.T, pt.z, model);

                // the state with the derivatives: p in slot 0, h in slot 1, z_0 and z_1 in slots 2 and 3
                State3 fs;
                const Evaluation3 pEv = Evaluation3::createVariable(pt.p, 0);
                fs.setPressure(FluidSystem3::oilPhaseIdx, pEv);
                fs.setPressure(FluidSystem3::gasPhaseIdx, pEv);
                Evaluation3 sum = 0.0;
                for (int c = 0; c < 2; ++c) {
                    const Evaluation3 zi = Evaluation3::createVariable(pt.z[c], 2 + c);
                    fs.setMoleFraction(c, zi);
                    sum += zi;
                }
                fs.setMoleFraction(2, 1.0 - sum);
                fs.setTemperature(Evaluation3(300.0));
                BOOST_REQUIRE(PhFlashAD3::solve(fs, Evaluation3::createVariable(h, 1), makeConfig3(model), PTFlashMethod::Ssi,
                                                ptTolerance));

                const Quantities3 ref = referenceAt3(pt.p, h, pt.z, model);
                BOOST_CHECK_SMALL(Opm::getValue(fs.temperature(0)) - ref.T, 1e-5);
                BOOST_CHECK_SMALL(Opm::getValue(fs.L()) - ref.L, 1e-6);

                // the central differences of PHFlash wrt p, h, z_0 and z_1 (z_2 = 1 - z_0 - z_1)
                const std::array<double, 4> steps = {1e-4 * pt.p, 20.0, 1e-5, 1e-5};
                for (int v = 0; v < 4; ++v) {
                    auto shifted = [&](const double sign) {
                        double pp = pt.p, hh = h;
                        std::array<double, 3> zz = pt.z;
                        if (v == 0) { pp += sign * steps[v]; }
                        if (v == 1) { hh += sign * steps[v]; }
                        if (v >= 2) { zz[v - 2] += sign * steps[v]; zz[2] -= sign * steps[v]; }
                        return referenceAt3(pp, hh, zz, model);
                    };
                    const Quantities3 up = shifted(+1.0), down = shifted(-1.0);
                    const auto check = [&](const char* name, const double analytic, const double a, const double b) {
                        const double numeric = (a - b) / (2.0 * steps[v]);
                        const double tolerance = 1e-3 * std::max(std::abs(numeric), std::abs(analytic))
                            + 1e-4 * std::abs(numeric) + 1e-9 / steps[v];
                        BOOST_CHECK_MESSAGE(std::abs(analytic - numeric) <= tolerance,
                                            name << " d/d" << (v == 0 ? "p" : v == 1 ? "h" : v == 2 ? "z0" : "z1") << ": analytic "
                                                 << analytic << " finite difference " << numeric);
                    };
                    check("T", fs.temperature(0).derivative(v), up.T, down.T);
                    check("L", fs.L().derivative(v), up.L, down.L);
                    for (int c = 0; c < 3; ++c) {
                        check("x", fs.moleFraction(FluidSystem3::oilPhaseIdx, c).derivative(v), up.x[c], down.x[c]);
                        check("y", fs.moleFraction(FluidSystem3::gasPhaseIdx, c).derivative(v), up.y[c], down.y[c]);
                    }
                }
            }
        }
    }
}
