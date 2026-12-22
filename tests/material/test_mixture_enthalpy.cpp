// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 Equinor ASA.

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
 *
 * \brief Tests for the compositional caloric data and enthalpy machinery.
 *
 * CaloricData pins the ideal-gas heat-capacity polynomials on the component
 * classes against external reference values; CaloricModel and DepartureModel
 * test the mixture enthalpy the compositional path evaluates on top of them.
 */
#include "config.h"

#define BOOST_TEST_MODULE MixtureEnthalpy
#include <boost/test/unit_test.hpp>

#include <opm/material/Constants.hpp>
#include <opm/material/components/C1.hpp>
#include <opm/material/components/C10.hpp>
#include <opm/material/components/ComponentCp.hpp>
#include <opm/material/components/H2.hpp>
#include <opm/material/components/H2O.hpp>
#include <opm/material/components/N2.hpp>
#include <opm/material/components/SimpleCO2.hpp>
#include <opm/material/constraintsolvers/MixtureEnthalpy.hpp>

#include <opm/material/fluidstates/CompositionalFluidState.hpp>

#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>

#include "flashTestFixtures.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <type_traits>

using Scalar = double;
using Opm::FlashTest::FlashCase;
using Opm::FlashTest::runFlash;
using Opm::FlashTest::f1Pressure;
using Opm::FlashTest::f1Z;
using Opm::FlashTest::h1Pressure;
using Opm::FlashTest::h1Z;

// F1: binary C1/nC10
using FluidSystemF1 = Opm::FlashTest::TwoComponentFluidSystem<Scalar>;
constexpr int numComponentsF1 = FluidSystemF1::numComponents;
using EvaluationF1 = Opm::FlashTest::FlashEvaluation<FluidSystemF1>;
using EnthalpyF1 = Opm::MixtureEnthalpy<Scalar, FluidSystemF1>;

// H1: binary C1/nC20 with volume shifts, on the generic fluid system
using FluidSystemH1 = Opm::FlashTest::H1FluidSystem<Scalar>;
constexpr int numComponentsH1 = FluidSystemH1::numComponents;
using EvaluationH1 = Opm::FlashTest::FlashEvaluation<FluidSystemH1>;
using EnthalpyH1 = Opm::MixtureEnthalpy<Scalar, FluidSystemH1>;

// The H1 components are static: register them once per process.
struct H1Components
{
    H1Components() { Opm::FlashTest::registerH1Components<Scalar>(); }
};

BOOST_GLOBAL_FIXTURE(H1Components);

namespace {

using EOSType = Opm::CompositionalConfig::EOSType;

const Scalar T0 = Opm::ComponentCp<Scalar>::referenceTemperature();

// unchecked probe helper: flash F1 at (P, T) and return the mixture enthalpy
// of the flashed state. Deliberately assertion-free: the calling test owns
// its expectations.
double mixtureEnthalpyAt(const double pressure, const double temperature)
{
    FlashCase<numComponentsF1> testCase{"enthalpy probe", pressure, temperature, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    return Opm::getValue(EnthalpyF1::mixtureEnthalpy(outcome.state, Opm::FlashTest::f1CpTable()));
}

// the composition of one phase of a flashed state, as plain doubles
template <class FluidSystem, class FluidState>
std::array<double, FluidSystem::numComponents>
phaseComposition(const FluidState& state, const unsigned phaseIdx)
{
    std::array<double, FluidSystem::numComponents> w;
    for (int compIdx = 0; compIdx < FluidSystem::numComponents; ++compIdx)
        w[compIdx] = Opm::getValue(state.moleFraction(phaseIdx, compIdx));
    return w;
}

// one phase at (T, p, w) as a plain-double state, with its parameter cache
// updated for the fluid system's equation of state
template <class FluidSystem>
struct PhaseProbe
{
    Opm::CompositionalFluidState<double, FluidSystem> fs;
    typename FluidSystem::template ParameterCache<double> paramCache;

    PhaseProbe(const double T, const double p,
               const std::array<double, FluidSystem::numComponents>& w,
               const unsigned phaseIdx)
        : paramCache(/*eosRegionIdx=*/0)
    {
        fs.setTemperature(T);
        fs.setPressure(FluidSystem::oilPhaseIdx, p);
        fs.setPressure(FluidSystem::gasPhaseIdx, p);
        for (int compIdx = 0; compIdx < FluidSystem::numComponents; ++compIdx)
            fs.setMoleFraction(phaseIdx, compIdx, w[compIdx]);
        paramCache.updatePhase(fs, phaseIdx);
    }
};

// -R T^2 sum_i w_i dln(phi_i)/dT at fixed (p, w), with the temperature
// derivative of lnPhi(T), an array of ln(phi_i), as a central finite difference
template <int numComponents, class LnPhi>
double residualByFiniteDifference(const double T,
                                  const std::array<double, numComponents>& w,
                                  const LnPhi& lnPhi)
{
    constexpr double h = 1e-3; // [K]
    const auto plus = lnPhi(T + h);
    const auto minus = lnPhi(T - h);
    double sum = 0.;
    for (int compIdx = 0; compIdx < numComponents; ++compIdx)
        sum += w[compIdx] * (plus[compIdx] - minus[compIdx]) / (2.*h);
    return -Opm::Constants<double>::R * T * T * sum;
}

// ln(phi_i) of every component from the fluid system's fugacityCoefficient
template <class FluidSystem>
std::array<double, FluidSystem::numComponents>
fluidSystemLnPhi(const double T, const double p,
                 const std::array<double, FluidSystem::numComponents>& w,
                 const unsigned phaseIdx)
{
    PhaseProbe<FluidSystem> probe(T, p, w, phaseIdx);
    std::array<double, FluidSystem::numComponents> lnPhi;
    for (int compIdx = 0; compIdx < FluidSystem::numComponents; ++compIdx) {
        lnPhi[compIdx] = std::log(FluidSystem::fugacityCoefficient(probe.fs, probe.paramCache,
                                                                   phaseIdx, compIdx));
    }
    return lnPhi;
}

// ln(phi_i) of every component of the cubic, evaluated here from its A, B,
// B_i, A_ij and Z, without the range CubicEOS limits phi_i to. The volume
// translation of the fluid system is not included.
template <class FluidSystem>
std::array<double, FluidSystem::numComponents>
cubicLnPhi(const PhaseProbe<FluidSystem>& probe,
           const std::array<double, FluidSystem::numComponents>& w,
           const unsigned phaseIdx)
{
    const auto& pc = probe.paramCache;
    const double T = probe.fs.temperature(phaseIdx);
    const double p = probe.fs.pressure(phaseIdx);
    const double A = pc.A(phaseIdx);
    const double B = pc.B(phaseIdx);
    const double m1 = pc.m1(phaseIdx);
    const double m2 = pc.m2(phaseIdx);
    const double Z = p * pc.molarVolume(phaseIdx) / (Opm::Constants<double>::R * T);

    std::array<double, FluidSystem::numComponents> lnPhi;
    for (int i = 0; i < FluidSystem::numComponents; ++i) {
        double sumA = 0.;
        for (int j = 0; j < FluidSystem::numComponents; ++j)
            sumA += pc.aCache(phaseIdx, i, j) * w[j];
        const double Bi = pc.Bi(phaseIdx, i);
        lnPhi[i] = Bi/B * (Z - 1.) - std::log(Z - B)
                 + A/((m1 - m2)*B) * std::log((Z + m2*B)/(Z + m1*B)) * (2.*sumA/A - Bi/B);
    }
    return lnPhi;
}

} // anonymous namespace

BOOST_AUTO_TEST_SUITE(CaloricData)

// The caloric equations (ComponentCp), species-blind: enthalpy is the exact
// integral of the heat-capacity polynomial, zero at the reference datum.
BOOST_AUTO_TEST_CASE(EnthalpyIntegralMatchesHeatCapacity)
{
    const Opm::ComponentCp<double> cp = Opm::C1<double>::idealGasHeatCapacityPolynomial();

    // h(T0) = 0 by construction
    BOOST_CHECK_SMALL(cp.enthalpyIntegral(T0), 1e-12);

    // dh/dT == cp(T), checked against a central finite difference
    const double T = 400.;
    const double dT = 1e-3;
    const double dhdT = (cp.enthalpyIntegral(T + dT) - cp.enthalpyIntegral(T - dT)) / (2. * dT);
    BOOST_CHECK_CLOSE(dhdT, cp.heatCapacity(T), 1e-6); // [%]
}

// The cp polynomials against external reference values, the one check that
// internal consistency cannot replace: a self-consistent test derives its
// expectation from the same coefficients it verifies, so a corrupt row
// passes it. The pinned values are the ideal-gas heat capacities of the
// reference equations of state (Setzmann & Wagner 1991 methane; Lemmon &
// Span 2006 n-decane; Span & Wagner 1996 CO2; Span et al. 2000 nitrogen;
// Wagner & Pruss 2002 water; Leachman et al. 2009 hydrogen) at five
// temperatures spanning the fit range.
BOOST_AUTO_TEST_CASE(CardsMatchReferenceIdealGasCp)
{
    constexpr std::array<double, 5> temps{250., 298.15, 350., 450., 600.};
    const struct {
        const char* name;
        Opm::ComponentCp<double> card;
        std::array<double, 5> cpRef; // [J/(mol K)] at temps[]
    } pins[] = {
        {"methane", Opm::C1<double>::idealGasHeatCapacityPolynomial(),
         {34.2675, 35.7085, 37.9628, 43.5052, 52.4919}},
        {"decane", Opm::C10<double>::idealGasHeatCapacityPolynomial(),
         {204.0430, 233.0250, 266.2081, 328.2699, 405.7329}},
        {"carbonDioxide", Opm::SimpleCO2<double>::idealGasHeatCapacityPolynomial(),
         {34.8382, 37.1408, 39.3941, 43.0700, 47.3303}},
        {"nitrogen", Opm::N2<double>::idealGasHeatCapacityPolynomial(),
         {29.1117, 29.1253, 29.1665, 29.3869, 30.1091}},
        {"water", Opm::H2O<double>::idealGasHeatCapacityPolynomial(),
         {33.4258, 33.5873, 33.8786, 34.7197, 36.3249}},
        {"hydrogen", Opm::H2<double>::idealGasHeatCapacityPolynomial(),
         {28.3227, 28.8341, 29.0864, 29.2280, 29.3287}},
    };

    for (const auto& pin : pins) {
        for (std::size_t i = 0; i < temps.size(); ++i) {
            BOOST_TEST_CONTEXT(pin.name << " at T = " << temps[i]) {
                // 1% relative: above the fit residuals (max 0.4%), an order
                // tighter than the defect class it guards
                BOOST_CHECK_CLOSE(pin.card.heatCapacity(temps[i]),
                                  pin.cpRef[i], 1.0); // [%]
            }
        }
    }
}

// Each polynomial carries the temperature range of its fit. Inside it the
// heat capacity is positive and increasing; outside it the cubics turn over.
BOOST_AUTO_TEST_CASE(CardsCarryTheirFitRange)
{
    const struct {
        const char* name;
        Opm::ComponentCp<double> card;
    } cards[] = {
        {"methane", Opm::C1<double>::idealGasHeatCapacityPolynomial()},
        {"decane", Opm::C10<double>::idealGasHeatCapacityPolynomial()},
        {"carbonDioxide", Opm::SimpleCO2<double>::idealGasHeatCapacityPolynomial()},
        {"nitrogen", Opm::N2<double>::idealGasHeatCapacityPolynomial()},
        {"water", Opm::H2O<double>::idealGasHeatCapacityPolynomial()},
        {"hydrogen", Opm::H2<double>::idealGasHeatCapacityPolynomial()},
    };

    for (const auto& c : cards) {
        BOOST_TEST_CONTEXT(c.name) {
            BOOST_CHECK_EQUAL(c.card.minTemperature, 250.);
            BOOST_CHECK_EQUAL(c.card.maxTemperature, 600.);

            double previous = c.card.heatCapacity(c.card.minTemperature);
            BOOST_CHECK_GT(previous, 0.);
            for (double T = c.card.minTemperature + 10.; T <= c.card.maxTemperature; T += 10.) {
                const double current = c.card.heatCapacity(T);
                BOOST_CHECK_MESSAGE(current > previous,
                                    "cp not increasing at T = " << T);
                previous = current;
            }
        }
    }
}

BOOST_AUTO_TEST_SUITE_END() // CaloricData

BOOST_AUTO_TEST_SUITE(CaloricModel)

// Enthalpy is strictly increasing in temperature (cp > 0) over the common fit
// range of the cp polynomials. The sweep crosses phase-regime boundaries:
// with the caloric model H is monotone however the split changes on the way.
BOOST_AUTO_TEST_CASE(MonotoneInTemperature)
{
    const auto cpTable = Opm::FlashTest::f1CpTable();
    double Tmin = cpTable[0].minTemperature;
    double Tmax = cpTable[0].maxTemperature;
    for (const auto& card : cpTable) {
        Tmin = std::max(Tmin, card.minTemperature);
        Tmax = std::min(Tmax, card.maxTemperature);
    }

    double previous = mixtureEnthalpyAt(f1Pressure, Tmin);
    for (double T = Tmin + 50.; T <= Tmax; T += 50.) {
        const double current = mixtureEnthalpyAt(f1Pressure, T);
        BOOST_CHECK_MESSAGE(current > previous,
                            "H not monotone: H(" << T << ") = " << current
                                                 << " <= H(" << T - 50. << ") = " << previous);
        previous = current;
    }
}

// The datum under the caloric model: H(T0) = 0, regardless of the phase split
// (under eos_departure it is not zero; see DepartureDatumIsIdealGasAtT0)
BOOST_AUTO_TEST_CASE(ReferenceDatum)
{
    const double H0 = mixtureEnthalpyAt(f1Pressure, T0);
    BOOST_CHECK_SMALL(H0, 1e-12);
}

// Analytic mixtureCp matches a central finite difference of the mixture
// enthalpy. The two may be compared only because the caloric H does not
// depend on the flash: the finite difference re-flashes at T+-h (a total
// derivative, split re-equilibrated), while mixtureCp is a partial derivative
// at a frozen split. Under the departure model the two legitimately differ.
BOOST_AUTO_TEST_CASE(CpVersusFiniteDifference)
{
    constexpr double T = 300.;
    constexpr double h = 1e-3; // [K]

    FlashCase<numComponentsF1> testCase{"cp probe", f1Pressure, T, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    const double cpAnalytic = Opm::getValue(
        EnthalpyF1::mixtureCp(outcome.state, Opm::FlashTest::f1CpTable()));

    const double cpFD = (mixtureEnthalpyAt(f1Pressure, T + h)
                         - mixtureEnthalpyAt(f1Pressure, T - h)) / (2.*h);

    BOOST_CHECK_CLOSE(cpAnalytic, cpFD, 1e-6); // [%]
}

// Phase-decomposed mixture enthalpy equals the feed-direct sum
// sum_i z_i*h_i(T). With the caloric model the phase split cancels exactly by
// material balance; this pins the L/x/y weighting (indexing) of the
// implementation and documents that caloric H is flash-independent.
BOOST_AUTO_TEST_CASE(PhaseDecompositionMatchesFeedSum)
{
    constexpr double T = 340.;

    FlashCase<numComponentsF1> testCase{"decomposition probe", f1Pressure, T, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    // the cancellation is only non-trivially tested on a genuine two-phase split
    BOOST_REQUIRE(!outcome.summary.single_phase);
    BOOST_REQUIRE(outcome.summary.L > 0. && outcome.summary.L < 1.);

    const auto cpTable = Opm::FlashTest::f1CpTable();
    const double viaPhases = Opm::getValue(EnthalpyF1::mixtureEnthalpy(outcome.state, cpTable));

    double viaFeed = 0.;
    for (int compIdx = 0; compIdx < numComponentsF1; ++compIdx)
        viaFeed += f1Z[compIdx] * cpTable[compIdx].enthalpyIntegral(T);

    BOOST_CHECK_CLOSE(viaPhases, viaFeed, 1e-9); // [%]
}

BOOST_AUTO_TEST_SUITE_END() // CaloricModel

// EoS-consistent departure (residual) enthalpy:
// H_res = -R*T^2 * d/dT [sum_i w_i * ln(phi_i)] per phase. This is the model
// under which the enthalpy depends on the flash result (the caloric
// cancellation tested above no longer holds).
BOOST_AUTO_TEST_SUITE(DepartureModel)

// Where no fugacity coefficient is at the range limit of CubicEOS, the
// residual equals -R T^2 sum_i w_i dln(phi_i)/dT taken from the fluid
// system's own fugacityCoefficient (finite difference at fixed P and phase
// composition). F1 is checked for every cubic EoS; the flashed state is only
// a probe point there. H1 adds the volume shift, which enters ln(phi_i), and a
// component with an acentric factor above 0.49, where PRCORR differs from PR.
BOOST_AUTO_TEST_CASE(ResidualMatchesFugacityCoefficients)
{
    constexpr double T = Opm::FlashTest::f1Temperature;

    FlashCase<numComponentsF1> caseF1{"F1 probe", f1Pressure, T, f1Z};
    const auto outcomeF1 = runFlash<FluidSystemF1, EvaluationF1>(caseF1);
    BOOST_REQUIRE(!outcomeF1.summary.single_phase);

    for (const auto eosType : {EOSType::PR, EOSType::PRCORR,
                               EOSType::SRK, EOSType::RK}) {
        FluidSystemF1::setEosType(eosType);
        for (unsigned phaseIdx : {static_cast<unsigned>(FluidSystemF1::oilPhaseIdx),
                                  static_cast<unsigned>(FluidSystemF1::gasPhaseIdx)}) {
            BOOST_TEST_CONTEXT("F1, EoS " << Opm::CompositionalConfig::eosTypeToString(eosType)
                               << ", phase " << phaseIdx) {
                const auto w = phaseComposition<FluidSystemF1>(outcomeF1.state, phaseIdx);
                const double expected = residualByFiniteDifference<numComponentsF1>(T, w,
                    [&](const double t) {
                        return fluidSystemLnPhi<FluidSystemF1>(t, f1Pressure, w, phaseIdx);
                    });
                BOOST_CHECK_CLOSE(EnthalpyF1::phaseResidualEnthalpy(outcomeF1.state, phaseIdx),
                                  expected, 1e-4); // [%]
            }
        }
    }

    for (const auto eosType : {EOSType::PR, EOSType::PRCORR}) {
        FlashCase<numComponentsH1> caseH1{"H1 probe", h1Pressure, T, h1Z};
        caseH1.eos_type = eosType;
        const auto outcomeH1 = runFlash<FluidSystemH1, EvaluationH1>(caseH1);
        BOOST_REQUIRE(!outcomeH1.summary.single_phase);

        for (unsigned phaseIdx : {static_cast<unsigned>(FluidSystemH1::oilPhaseIdx),
                                  static_cast<unsigned>(FluidSystemH1::gasPhaseIdx)}) {
            BOOST_TEST_CONTEXT("H1, EoS " << Opm::CompositionalConfig::eosTypeToString(eosType)
                               << ", phase " << phaseIdx) {
                const auto w = phaseComposition<FluidSystemH1>(outcomeH1.state, phaseIdx);
                const double expected = residualByFiniteDifference<numComponentsH1>(T, w,
                    [&](const double t) {
                        return fluidSystemLnPhi<FluidSystemH1>(t, h1Pressure, w, phaseIdx);
                    });
                BOOST_CHECK_CLOSE(EnthalpyH1::phaseResidualEnthalpy(outcomeH1.state, phaseIdx),
                                  expected, 1e-4); // [%]
            }
        }
    }
}

// In the H1 liquid at 250 K the fugacity coefficient of nC20 is below the
// range CubicEOS limits it to, so the limited value has no temperature
// derivative. The residual must still match ln(phi_i) evaluated without the
// limit (with the volume translation of the fluid system). Through the
// limited coefficients it came out at a few kJ/mol instead of about -60 kJ/mol.
BOOST_AUTO_TEST_CASE(HeavyComponentBelowFugacityLimit)
{
    constexpr double T = 250.;
    constexpr unsigned oilPhaseIdx = FluidSystemH1::oilPhaseIdx;
    constexpr unsigned heavyIdx = 1;

    for (const auto eosType : {EOSType::PR, EOSType::PRCORR}) {
        BOOST_TEST_CONTEXT("EoS " << Opm::CompositionalConfig::eosTypeToString(eosType)) {
            FlashCase<numComponentsH1> testCase{"H1 heavy liquid", h1Pressure, T, h1Z};
            testCase.eos_type = eosType;
            const auto outcome = runFlash<FluidSystemH1, EvaluationH1>(testCase);
            BOOST_REQUIRE(!outcome.summary.single_phase);
            const auto x = phaseComposition<FluidSystemH1>(outcome.state, oilPhaseIdx);

            // the case is in the limited regime
            const PhaseProbe<FluidSystemH1> probe(T, h1Pressure, x, oilPhaseIdx);
            const double phiLimited = FluidSystemH1::CubicEOS::computeFugacityCoefficient(
                probe.fs, probe.paramCache, oilPhaseIdx, heavyIdx);
            const double phiCubic = std::exp(cubicLnPhi(probe, x, oilPhaseIdx)[heavyIdx]);
            BOOST_REQUIRE_LT(phiCubic, phiLimited);

            const double expected = residualByFiniteDifference<numComponentsH1>(T, x,
                [&](const double t) {
                    const PhaseProbe<FluidSystemH1> probeAtT(t, h1Pressure, x, oilPhaseIdx);
                    auto lnPhi = cubicLnPhi(probeAtT, x, oilPhaseIdx);
                    for (int compIdx = 0; compIdx < numComponentsH1; ++compIdx) {
                        lnPhi[compIdx] -= FluidSystemH1::eosRegion(0).volumeShift(compIdx)
                                          * probeAtT.paramCache.Bi(oilPhaseIdx, compIdx);
                    }
                    return lnPhi;
                });
            const double residual = EnthalpyH1::phaseResidualEnthalpy(outcome.state, oilPhaseIdx);
            BOOST_CHECK_CLOSE(residual, expected, 1e-4); // [%]
            BOOST_CHECK_LT(residual, -40e3);             // [J/mol]: vaporization-enthalpy scale
        }
    }
}

// Ideal-gas limit: the gas-phase residual vanishes as P -> 0
BOOST_AUTO_TEST_CASE(IdealGasLimit)
{
    FlashCase<numComponentsF1> lowP{"near-vacuum probe", 1e3, Opm::FlashTest::f1Temperature, f1Z};
    FlashCase<numComponentsF1> anchor{"anchor probe", f1Pressure, Opm::FlashTest::f1Temperature, f1Z};

    const auto lowOutcome = runFlash<FluidSystemF1, EvaluationF1>(lowP);
    const auto anchorOutcome = runFlash<FluidSystemF1, EvaluationF1>(anchor);

    const double resLow = EnthalpyF1::phaseResidualEnthalpy(
        lowOutcome.state, FluidSystemF1::gasPhaseIdx);
    const double resAnchor = EnthalpyF1::phaseResidualEnthalpy(
        anchorOutcome.state, FluidSystemF1::gasPhaseIdx);

    BOOST_CHECK_LT(std::abs(resLow), 10.);   // [J/mol], near-ideal at 10 mbar
    BOOST_CHECK_LT(std::abs(resLow), 0.05 * std::abs(resAnchor));
}

// With the departure term the enthalpy couples to the split: the L-weighted
// phase decomposition still holds, but the caloric feed-sum identity breaks,
// and the liquid residual is attractive (vaporization-enthalpy scale).
BOOST_AUTO_TEST_CASE(DepartureCouplesToSplit)
{
    FlashCase<numComponentsF1> testCase{"departure anchor", f1Pressure,
                                        Opm::FlashTest::f1Temperature, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    BOOST_REQUIRE(!outcome.summary.single_phase);
    BOOST_REQUIRE(outcome.summary.L > 0. && outcome.summary.L < 1.);

    const auto cpTable = Opm::FlashTest::f1CpTable();

    // (a) decomposition consistency of the model-switch overload
    const double viaMixture = Opm::getValue(EnthalpyF1::mixtureEnthalpy(
        outcome.state, cpTable, Opm::EnthalpyModel::eos_departure));
    const double L = outcome.summary.L;
    const double hOil = Opm::getValue(EnthalpyF1::phaseEnthalpy(
                            outcome.state, FluidSystemF1::oilPhaseIdx, cpTable))
        + EnthalpyF1::phaseResidualEnthalpy(outcome.state, FluidSystemF1::oilPhaseIdx);
    const double hGas = Opm::getValue(EnthalpyF1::phaseEnthalpy(
                            outcome.state, FluidSystemF1::gasPhaseIdx, cpTable))
        + EnthalpyF1::phaseResidualEnthalpy(outcome.state, FluidSystemF1::gasPhaseIdx);
    BOOST_CHECK_CLOSE(viaMixture, L*hOil + (1. - L)*hGas, 1e-9); // [%]

    // (b) the caloric cancellation is broken: departure H differs from the
    // feed-direct ideal sum by far more than any tolerance
    double viaFeedIdeal = 0.;
    for (int compIdx = 0; compIdx < numComponentsF1; ++compIdx)
        viaFeedIdeal += f1Z[compIdx] * cpTable[compIdx].enthalpyIntegral(
            Opm::FlashTest::f1Temperature);
    BOOST_CHECK_GT(std::abs(viaMixture - viaFeedIdeal), 100.); // [J/mol]

    // (c) the liquid's residual is negative (attractive interactions)
    BOOST_CHECK_LT(EnthalpyF1::phaseResidualEnthalpy(
        outcome.state, FluidSystemF1::oilPhaseIdx), 0.);
}

// The caloric seam is untouched: the model-switch overload with
// EnthalpyModel::caloric reproduces the original caloric overload exactly.
BOOST_AUTO_TEST_CASE(CaloricSeamUnchanged)
{
    FlashCase<numComponentsF1> testCase{"seam probe", f1Pressure,
                                        Opm::FlashTest::f1Temperature, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    const auto cpTable = Opm::FlashTest::f1CpTable();

    const double viaCaloric = Opm::getValue(
        EnthalpyF1::mixtureEnthalpy(outcome.state, cpTable));
    const double viaSwitch = Opm::getValue(EnthalpyF1::mixtureEnthalpy(
        outcome.state, cpTable, Opm::EnthalpyModel::caloric));
    BOOST_CHECK_CLOSE(viaCaloric, viaSwitch, 1e-12); // [%]
}

// The datum is the ideal gas at T0, not the state at T0: with the departure
// model the enthalpy at T0 is the phase-weighted residual enthalpy of the
// flashed state (the caloric part is zero there at any pressure), not zero.
BOOST_AUTO_TEST_CASE(DepartureDatumIsIdealGasAtT0)
{
    FlashCase<numComponentsF1> testCase{"datum probe", f1Pressure, T0, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    const auto cpTable = Opm::FlashTest::f1CpTable();
    const double L = outcome.summary.L;

    const double H0 = EnthalpyF1::mixtureEnthalpy(
        outcome.state, cpTable, Opm::EnthalpyModel::eos_departure);
    double residual = 0.;
    if (L > 0.)
        residual += L * EnthalpyF1::phaseResidualEnthalpy(
            outcome.state, FluidSystemF1::oilPhaseIdx);
    if (L < 1.)
        residual += (1. - L) * EnthalpyF1::phaseResidualEnthalpy(
            outcome.state, FluidSystemF1::gasPhaseIdx);

    BOOST_CHECK_CLOSE(H0, residual, 1e-9); // [%]
    BOOST_CHECK_GT(std::abs(H0), 100.);    // [J/mol]: the residual is not part of the datum
}

// The model-switch overloads return a plain Scalar for any fluid-state value
// type: the departure part carries no derivatives, so an AD result would hold
// a derivative that looks complete but is not. The caloric-only overload keeps
// the state's value type, because its derivative is complete.
BOOST_AUTO_TEST_CASE(ModelSwitchReturnsValueOnly)
{
    FlashCase<numComponentsF1> testCase{"return-type probe", f1Pressure,
                                        Opm::FlashTest::f1Temperature, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    const auto cpTable = Opm::FlashTest::f1CpTable();
    using ValueType = std::decay_t<decltype(outcome.state)>::ValueType;

    static_assert(!std::is_same_v<ValueType, Scalar>,
                  "the probe state must be AD-valued for this check to mean anything");
    static_assert(std::is_same_v<decltype(EnthalpyF1::mixtureEnthalpy(
                                     outcome.state, cpTable,
                                     Opm::EnthalpyModel::eos_departure)),
                                 Scalar>,
                  "the model-switch mixtureEnthalpy must return a plain Scalar");
    static_assert(std::is_same_v<decltype(EnthalpyF1::phaseEnthalpy(
                                     outcome.state, FluidSystemF1::oilPhaseIdx, cpTable,
                                     Opm::EnthalpyModel::eos_departure)),
                                 Scalar>,
                  "the model-switch phaseEnthalpy must return a plain Scalar");
    static_assert(std::is_same_v<decltype(EnthalpyF1::mixtureEnthalpy(outcome.state, cpTable)),
                                 ValueType>,
                  "the caloric overload keeps the state's value type");

    // returning a plain Scalar does not change the value
    BOOST_CHECK_CLOSE(EnthalpyF1::mixtureEnthalpy(outcome.state, cpTable,
                                                  Opm::EnthalpyModel::caloric),
                      Opm::getValue(EnthalpyF1::mixtureEnthalpy(outcome.state, cpTable)),
                      1e-12); // [%]
}

// A single-phase state takes its residual on the cubic root with the lower
// Gibbs energy, whatever its phase label. F1 with z_C1 = 0.01 at 10 mbar and
// 360 K is a vapour that Li's correlation labels liquid. PTFlash does not
// converge there, so the state is set up as PTFlash leaves a single-phase
// state: both phases hold the feed.
BOOST_AUTO_TEST_CASE(SinglePhaseUsesStableRoot)
{
    constexpr double T = 360.; // [K]
    constexpr double p = 1e3;  // [Pa]
    constexpr std::array<double, numComponentsF1> z = {0.01, 0.99};
    const auto cpTable = Opm::FlashTest::f1CpTable();
    FluidSystemF1::setEosType(EOSType::PR);

    Opm::CompositionalFluidState<double, FluidSystemF1> fs;
    fs.setTemperature(T);
    for (const unsigned phaseIdx : {static_cast<unsigned>(FluidSystemF1::oilPhaseIdx),
                                    static_cast<unsigned>(FluidSystemF1::gasPhaseIdx)}) {
        fs.setPressure(phaseIdx, p);
        for (int compIdx = 0; compIdx < numComponentsF1; ++compIdx)
            fs.setMoleFraction(phaseIdx, compIdx, z[compIdx]);
    }

    // the state has three roots, and the two give very different residuals
    const double onLiquidRoot = EnthalpyF1::phaseResidualEnthalpy(
        fs, FluidSystemF1::oilPhaseIdx);
    const double onVapourRoot = EnthalpyF1::phaseResidualEnthalpy(
        fs, FluidSystemF1::gasPhaseIdx);
    BOOST_REQUIRE_LT(onLiquidRoot, -40e3);           // [J/mol]
    BOOST_REQUIRE_LT(std::abs(onVapourRoot), 100.);  // [J/mol]

    // labelled liquid (L = 1) and labelled vapour (L = 0): the vapour root either way
    for (const double L : {1., 0.}) {
        fs.setLvalue(L);
        const double hIdeal = Opm::getValue(EnthalpyF1::mixtureEnthalpy(fs, cpTable));
        const double h = EnthalpyF1::mixtureEnthalpy(fs, cpTable,
                                                     Opm::EnthalpyModel::eos_departure);
        BOOST_TEST_CONTEXT("L = " << L) {
            BOOST_CHECK_SMALL(h - hIdeal - onVapourRoot, 1e-6); // [J/mol]
        }
    }
}

// departurePhaseEnthalpy keeps the state's value type: its value is that of
// the model-switch phaseEnthalpy, and its derivatives in temperature and in a
// phase mole fraction match central differences of that value.
BOOST_AUTO_TEST_CASE(DeparturePhaseEnthalpyCarriesDerivatives)
{
    using Eval = Opm::DenseAd::Evaluation<double, 2>;
    constexpr double T = Opm::FlashTest::f1Temperature;
    const auto cpTable = Opm::FlashTest::f1CpTable();

    FlashCase<numComponentsF1> testCase{"derivative probe", f1Pressure, T, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    BOOST_REQUIRE(!outcome.summary.single_phase);

    for (const unsigned phaseIdx : {static_cast<unsigned>(FluidSystemF1::oilPhaseIdx),
                                    static_cast<unsigned>(FluidSystemF1::gasPhaseIdx)}) {
        BOOST_TEST_CONTEXT("phase " << phaseIdx) {
            const auto w = phaseComposition<FluidSystemF1>(outcome.state, phaseIdx);

            // the model-switch value at temperature t, with w_0 = w0
            const auto valueAt = [&](const double t, const double w0) {
                Opm::CompositionalFluidState<double, FluidSystemF1> fs;
                fs.setTemperature(t);
                fs.setPressure(FluidSystemF1::oilPhaseIdx, f1Pressure);
                fs.setPressure(FluidSystemF1::gasPhaseIdx, f1Pressure);
                fs.setMoleFraction(phaseIdx, 0, w0);
                fs.setMoleFraction(phaseIdx, 1, w[1]);
                return EnthalpyF1::phaseEnthalpy(fs, phaseIdx, cpTable,
                                                 Opm::EnthalpyModel::eos_departure);
            };

            // temperature in slot 0, w_0 in slot 1
            Opm::CompositionalFluidState<Eval, FluidSystemF1> fs;
            fs.setTemperature(Eval::createVariable(T, 0));
            fs.setPressure(FluidSystemF1::oilPhaseIdx, Eval(f1Pressure));
            fs.setPressure(FluidSystemF1::gasPhaseIdx, Eval(f1Pressure));
            fs.setMoleFraction(phaseIdx, 0, Eval::createVariable(w[0], 1));
            fs.setMoleFraction(phaseIdx, 1, Eval(w[1]));
            const Eval h = EnthalpyF1::departurePhaseEnthalpy(fs, phaseIdx, cpTable);

            constexpr double dT = 1e-2; // [K]
            constexpr double dw = 1e-5;
            BOOST_CHECK_SMALL(h.value() - valueAt(T, w[0]), 1e-4); // [J/mol]
            BOOST_CHECK_CLOSE(h.derivative(0),
                              (valueAt(T + dT, w[0]) - valueAt(T - dT, w[0])) / (2.*dT),
                              1e-4); // [%]
            BOOST_CHECK_CLOSE(h.derivative(1),
                              (valueAt(T, w[0] + dw) - valueAt(T, w[0] - dw)) / (2.*dw),
                              1e-4); // [%]
        }
    }
}

// The derivatives of departurePhaseEnthalpy in the temperature, the pressure and the mole fractions of the phase are those
// of the value (central differences), for every equation of state, on both cubic roots, in single-phase and two-phase
// compositions, and on a root other than that of the phase label.
template <class FS>
void checkDeparturePhaseEnthalpyDerivatives(const Opm::CpTable<double, 2>& cpTable)
{
    using Enthalpy = Opm::MixtureEnthalpy<double, FS>;
    using Eval = Opm::DenseAd::Evaluation<double, 4>; // T, p, w_0, w_1
    struct Point { double T, p; std::array<double, 2> w; };
    const std::array<Point, 5> points = {{{300.0, 50e5, {0.5, 0.5}}, {300.0, 50e5, {0.05, 0.95}}, {400.0, 80e5, {0.9, 0.1}},
                                          {350.0, 20e5, {0.99, 0.01}}, {280.0, 150e5, {0.3, 0.7}}}};
    const std::array<unsigned, 2> phases = {static_cast<unsigned>(FS::oilPhaseIdx),
                                            static_cast<unsigned>(FS::gasPhaseIdx)};

    // the value of the phase phaseIdx on the root of phase rootIdx (the model-switch phaseEnthalpy of the phase rootIdx
    // holding the composition: its sum of the logarithms of the fugacity coefficients, with the AD temperature derivative)
    const auto valueOnRoot = [&](const double T, const double p, const std::array<double, 2>& w, const unsigned rootIdx) {
        Opm::CompositionalFluidState<double, FS> fs;
        fs.setTemperature(T);
        fs.setPressure(FS::oilPhaseIdx, p);
        fs.setPressure(FS::gasPhaseIdx, p);
        fs.setMoleFraction(rootIdx, 0, w[0]);
        fs.setMoleFraction(rootIdx, 1, w[1]);
        return Enthalpy::phaseEnthalpy(fs, rootIdx, cpTable, Opm::EnthalpyModel::eos_departure);
    };

    for (const auto eos : {EOSType::PR, EOSType::PRCORR, EOSType::SRK, EOSType::RK}) {
        FS::setEosType(eos);
        for (const auto& pt : points) {
            for (const unsigned phaseIdx : phases) {
                for (const unsigned rootIdx : phases) {
                    BOOST_TEST_CONTEXT("eos " << static_cast<int>(eos) << ", T " << pt.T << ", p " << pt.p << ", w0 " << pt.w[0]
                                       << ", phase " << phaseIdx << ", root " << rootIdx) {
                        Opm::CompositionalFluidState<Eval, FS> fs;
                        fs.setTemperature(Eval::createVariable(pt.T, 0));
                        fs.setPressure(FS::oilPhaseIdx, Eval::createVariable(pt.p, 1));
                        fs.setPressure(FS::gasPhaseIdx, Eval::createVariable(pt.p, 1));
                        fs.setMoleFraction(phaseIdx, 0, Eval::createVariable(pt.w[0], 2));
                        fs.setMoleFraction(phaseIdx, 1, Eval::createVariable(pt.w[1], 3));
                        const Eval h = Enthalpy::departurePhaseEnthalpy(fs, phaseIdx, rootIdx, cpTable);

                        const double reference = valueOnRoot(pt.T, pt.p, pt.w, rootIdx);
                        BOOST_CHECK_SMALL(h.value() - reference, 1e-6 * (1.0 + std::abs(reference)));

                        const std::array<double, 4> steps = {1e-3 * pt.T, 1e-4 * pt.p, 1e-5, 1e-5};
                        for (int v = 0; v < 4; ++v) {
                            std::array<double, 4> up = {pt.T, pt.p, pt.w[0], pt.w[1]}, down = up;
                            up[v] += steps[v];
                            down[v] -= steps[v];
                            const double fd = (valueOnRoot(up[0], up[1], {up[2], up[3]}, rootIdx)
                                               - valueOnRoot(down[0], down[1], {down[2], down[3]}, rootIdx)) / (2.0 * steps[v]);
                            // the finite difference is the reference with an error of its own: relative, and the noise of the value
                            BOOST_CHECK_SMALL(h.derivative(v) - fd, 1e-5 * std::abs(fd) + 1e-7 * (1.0 + std::abs(reference)) / steps[v]);
                        }
                    }
                }
            }
        }
    }
    FS::setEosType(EOSType::PR);
}

BOOST_AUTO_TEST_CASE(DeparturePhaseEnthalpyDerivativesForEveryEquationOfState)
{
    checkDeparturePhaseEnthalpyDerivatives<FluidSystemF1>(Opm::FlashTest::f1CpTable());
}

// H1 has a volume shift on both components (SSHIFT), which enters the residual enthalpy as -p c: the value agrees with the
// model-switch phaseEnthalpy, whose sum of the logarithms of the fugacity coefficients has the term -p c / (R T), and so do
// the derivatives. (The heat capacities are those of the F1 components: the caloric part is the same in both.)
BOOST_AUTO_TEST_CASE(DeparturePhaseEnthalpyDerivativesWithAVolumeShift)
{
    BOOST_REQUIRE(FluidSystemH1::eosRegion(0).volumeShift(0) != 0.0 && FluidSystemH1::eosRegion(0).volumeShift(1) != 0.0);
    checkDeparturePhaseEnthalpyDerivatives<FluidSystemH1>(Opm::FlashTest::f1CpTable());
}

// stableRootIdx is the root with the lower sum of the logarithms of the fugacity coefficients: where the cubic has one root
// it does not matter, and the answer is one of the two phase indices.
BOOST_AUTO_TEST_CASE(StableRootIdxIsTheRootOfLowerGibbsEnergy)
{
    const auto cpTable = Opm::FlashTest::f1CpTable();
    for (const double T : {280.0, 400.0, 540.0}) {
        Opm::CompositionalFluidState<double, FluidSystemF1> fs;
        fs.setTemperature(T);
        fs.setPressure(FluidSystemF1::oilPhaseIdx, 50e5);
        fs.setPressure(FluidSystemF1::gasPhaseIdx, 50e5);
        fs.setMoleFraction(FluidSystemF1::oilPhaseIdx, 0, 0.3);
        fs.setMoleFraction(FluidSystemF1::oilPhaseIdx, 1, 0.7);
        const unsigned root = EnthalpyF1::stableRootIdx(fs, FluidSystemF1::oilPhaseIdx);
        BOOST_CHECK(root == static_cast<unsigned>(FluidSystemF1::oilPhaseIdx) || root == static_cast<unsigned>(FluidSystemF1::gasPhaseIdx));
        // the residual enthalpy on that root is the one the single-phase mixture enthalpy uses
        fs.setLvalue(1.0);
        for (int compIdx = 0; compIdx < 2; ++compIdx) {
            fs.setMoleFraction(FluidSystemF1::gasPhaseIdx, compIdx, fs.moleFraction(FluidSystemF1::oilPhaseIdx, compIdx));
        }
        const double mixture = EnthalpyF1::mixtureEnthalpy(fs, cpTable, Opm::EnthalpyModel::eos_departure);
        const double onRoot = EnthalpyF1::departurePhaseEnthalpy(fs, FluidSystemF1::oilPhaseIdx, root, cpTable);
        BOOST_CHECK_SMALL(mixture - onRoot, 1e-6 * (1.0 + std::abs(mixture)));
    }
}

BOOST_AUTO_TEST_SUITE_END() // DepartureModel

// The linear form of the specific-heat keywords: cp = A + B (T - Tref), with Tref the standard
// temperature of STCOND, and the enthalpy of the component that follows from it, with the datum
// T0 of ComponentCp.
BOOST_AUTO_TEST_CASE(SpecificHeatLinearForm)
{
    using Cp = Opm::ComponentCp<double>;
    constexpr double A = 40.0, B = 0.05;
    constexpr double T0 = Cp::referenceTemperature();
    for (const double Tref : {288.15, T0, 300.0}) {
        BOOST_TEST_CONTEXT("Tref " << Tref) {
            const auto cp = Cp::fromSpecificHeat(A, B, Tref, 250.0, 600.0);
            BOOST_CHECK_EQUAL(cp.c2, 0.0);
            BOOST_CHECK_EQUAL(cp.c3, 0.0);
            BOOST_CHECK_EQUAL(cp.minTemperature, 250.0);
            BOOST_CHECK_EQUAL(cp.maxTemperature, 600.0);
            BOOST_CHECK_CLOSE(cp.heatCapacity(Tref), A, 1e-10);
            for (const double T : {250.0, T0, 400.0, 600.0}) {
                BOOST_CHECK_CLOSE(cp.heatCapacity(T), A + B * (T - Tref), 1e-10);
                // the enthalpy differs from A (T - Tref) + 0.5 B (T - Tref)^2 by a constant of
                // the component (the datum)
                const double keyword = A * (T - Tref) + 0.5 * B * (T - Tref) * (T - Tref);
                const double keywordAtT0 = A * (T0 - Tref) + 0.5 * B * (T0 - Tref) * (T0 - Tref);
                BOOST_CHECK_SMALL(cp.enthalpyIntegral(T) - (keyword - keywordAtT0), 1e-8);
            }
            BOOST_CHECK_EQUAL(cp.enthalpyIntegral(T0), 0.0);
        }
    }
}

// The names of the enthalpy models, as a program prints them.
BOOST_AUTO_TEST_CASE(EnthalpyModelNames)
{
    BOOST_CHECK_EQUAL(Opm::enthalpyModelToString(Opm::EnthalpyModel::caloric), "caloric");
    BOOST_CHECK_EQUAL(Opm::enthalpyModelToString(Opm::EnthalpyModel::eos_departure),
                      "eos_departure");
}

namespace {

using PlainStateF1 = Opm::CompositionalFluidState<Scalar, FluidSystemF1>;

// a state of plain doubles with the composition x in the phase phaseIdx
PlainStateF1 plainState(const double pressure, const double temperature, const unsigned phaseIdx,
                        const std::array<double, numComponentsF1>& x)
{
    PlainStateF1 state;
    state.setEosRegionIndex(0);
    state.setTemperature(temperature);
    state.setPressure(FluidSystemF1::oilPhaseIdx, pressure);
    state.setPressure(FluidSystemF1::gasPhaseIdx, pressure);
    for (int compIdx = 0; compIdx < numComponentsF1; ++compIdx) {
        state.setMoleFraction(phaseIdx, compIdx, x[compIdx]);
    }
    return state;
}

} // namespace

// The partial molar enthalpies of the phases of the two-phase anchor: the Euler relation (the molar enthalpy of the phase is the
// sum of x_i H_i, since the enthalpy of a phase is homogeneous of degree one in the mole numbers), and the derivative of
// n h with respect to n_i by central differences.
BOOST_AUTO_TEST_CASE(PartialMolarEnthalpiesAreTheDerivativesOfTheMoleNumbers)
{
    FlashCase<numComponentsF1> testCase{"partial enthalpy anchor", f1Pressure, Opm::FlashTest::f1Temperature, f1Z};
    const auto outcome = runFlash<FluidSystemF1, EvaluationF1>(testCase);
    BOOST_REQUIRE(outcome.summary.L > 0. && outcome.summary.L < 1.);
    const auto cpTable = Opm::FlashTest::f1CpTable();
    const double T = Opm::FlashTest::f1Temperature;

    for (const unsigned phaseIdx : {static_cast<unsigned>(FluidSystemF1::oilPhaseIdx),
                                    static_cast<unsigned>(FluidSystemF1::gasPhaseIdx)}) {
        const auto x = phaseComposition<FluidSystemF1>(outcome.state, phaseIdx);
        const auto H = EnthalpyF1::partialMolarEnthalpies(outcome.state, phaseIdx, phaseIdx, cpTable);

        // Euler
        const auto state = plainState(f1Pressure, T, phaseIdx, x);
        const double h = Opm::getValue(EnthalpyF1::departurePhaseEnthalpy(state, phaseIdx, phaseIdx, cpTable));
        double sum = 0.;
        for (int compIdx = 0; compIdx < numComponentsF1; ++compIdx) {
            sum += x[compIdx] * H[compIdx];
        }
        BOOST_CHECK_CLOSE(sum, h, 1e-8); // [%]

        // central differences of n h(x = n / sum n) in the mole number of each component
        for (int compIdx = 0; compIdx < numComponentsF1; ++compIdx) {
            const double eps = 1e-6;
            double nh[2];
            for (int side = 0; side < 2; ++side) {
                auto n = x;
                n[compIdx] += (side == 0 ? -eps : eps);
                const double total = n[0] + n[1];
                std::array<double, numComponentsF1> xs{n[0] / total, n[1] / total};
                const auto s = plainState(f1Pressure, T, phaseIdx, xs);
                nh[side] = total * Opm::getValue(EnthalpyF1::departurePhaseEnthalpy(s, phaseIdx, phaseIdx, cpTable));
            }
            const double fd = (nh[1] - nh[0]) / (2. * eps);
            BOOST_CHECK_CLOSE(H[compIdx], fd, 1e-4); // [%]
        }
    }
}

// Where the departure vanishes (a dilute gas) the partial enthalpy of a component is its own enthalpy integral: it carries the
// datum of the component, so that a shift of the datum of one component shifts only its partial enthalpy.
BOOST_AUTO_TEST_CASE(PartialMolarEnthalpyOfADiluteGasIsTheEnthalpyIntegral)
{
    const double T = 400.;
    const auto cpTable = Opm::FlashTest::f1CpTable();
    const auto state = plainState(10., T, FluidSystemF1::gasPhaseIdx, {0.3, 0.7});
    const auto H = EnthalpyF1::partialMolarEnthalpies(state, FluidSystemF1::gasPhaseIdx, FluidSystemF1::gasPhaseIdx, cpTable);
    for (int compIdx = 0; compIdx < numComponentsF1; ++compIdx) {
        BOOST_CHECK_CLOSE(H[compIdx], cpTable[compIdx].enthalpyIntegral(T), 1e-3); // [%]
    }
}
