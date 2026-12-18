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

  Consult the COPYING file in the top-level source directory of this
  module for the precise wording of the license and the list of
  copyright holders.
*/
/*!
 * \file
 *
 * \brief The Soreide-Whitson variant of Peng-Robinson: the alpha function of
 *        H2O, the aqueous interaction coefficients of
 *        GenericOilGasWaterFluidSystem, and their use by CubicEOSParams in the
 *        liquid phase only.
 *
 * The reference values are evaluated independently from the equations of
 * Soreide and Whitson (1992).
 */
#include "config.h"

#define BOOST_TEST_MODULE PRSWParams
#include <boost/test/unit_test.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/eos/CubicEOSParams.hpp>
#include <opm/material/eos/PRParams.hpp>
#include <opm/material/eos/PRSWParams.hpp>
#include <opm/material/fluidsystems/BaseFluidSystem.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <vector>

namespace {

constexpr double tolerance = 1.e-9; // percent

using FS = Opm::GenericOilGasWaterFluidSystem<double, 6, /*enableWater=*/false>;
using PRSW = Opm::PRSWParams<double, FS>;
using PR = Opm::PRParams<double, FS>;
using EOSType = Opm::CompositionalConfig::EOSType;
using GasWatProps = Opm::CompositionalConfig::GasWatProps;

enum Component : unsigned { C1, C3, N2, CO2, H2S, H2O };
constexpr unsigned numComponents = 6;

constexpr std::array<const char*, numComponents> names {"C1", "C3", "N2", "CO2", "H2S", "H2O"};
constexpr std::array<double, numComponents> Tc {190.6, 369.8, 126.2, 304.2, 373.2, 647.3};
constexpr std::array<double, numComponents> Pc {46.0e5, 42.5e5, 33.9e5, 73.8e5, 89.4e5, 221.2e5};
constexpr std::array<double, numComponents> omega {0.0108, 0.1524, 0.04, 0.225, 0.1, 0.344};
constexpr std::array<double, numComponents> molarMass {0.016043, 0.044097, 0.028013,
                                                       0.044010, 0.034080, 0.018015};
constexpr std::array<double, numComponents> Vc {0.099, 0.203, 0.0898, 0.094, 0.0985, 0.056};

//! The interaction coefficients of the vapour phase.
double vapourInteraction(const unsigned compI, const unsigned compJ)
{
    return (compI == compJ) ? 0.0 : 0.01 * (compI + compJ + 1);
}

//! C1, C3, N2, CO2, H2S and H2O with the Soreide-Whitson variant of
//! Peng-Robinson, set up without the GASWAT input.
void setUpComponents(const std::array<double, numComponents>& acentricFactors = omega)
{
    FS::init();
    for (unsigned c = 0; c < numComponents; ++c) {
        FS::addComponent(FS::ComponentParam(names[c], molarMass[c], Tc[c], Pc[c], Vc[c],
                                            acentricFactors[c]));
    }

    std::vector<double> bic;
    for (unsigned row = 1; row < numComponents; ++row) {
        for (unsigned column = 0; column < row; ++column) {
            bic.push_back(vapourInteraction(row, column));
        }
    }
    FS::setInteractionCoefficients(bic);
    FS::setEosType(EOSType::PRSW);
}

//! The aqueous interaction coefficient of two components in EOS region 1.
double aqueousK(const unsigned compI, const unsigned compJ, const double temperature)
{
    return FS::eosRegion(0).aqueousInteractionCoefficient(compI, compJ, temperature);
}

//! Set one aqueous coefficient b_n of a component pair.
void setAqueous(GasWatProps& props, const unsigned n, const unsigned compI,
                const unsigned compJ, const double value)
{
    auto& coefficients = props.aqueous_interaction[n];
    coefficients.resize(numComponents * (numComponents - 1) / 2);
    const auto [column, row] = std::minmax(compI, compJ);
    coefficients[row * (row - 1) / 2 + column] = value;
}

struct Fixture
{
    Fixture()
    {
        setUpComponents();
        props.water_component = H2O;
        props.nitrogen_component = N2;
        props.carbon_dioxide_component = CO2;
        props.hydrogen_sulfide_component = H2S;
        FS::setGasWat(props);
    }

    //! Pass the changed GASWAT input to the fluid system.
    void apply() const
    { FS::setGasWat(props); }

    GasWatProps props {};
};

struct ReferenceState
{
    double temperature;
    double salinity;
    double waterSqrtAlpha;
    std::array<double, 5> waterInteraction; // C1, C3, N2, CO2, H2S
};

constexpr std::array references {
    ReferenceState {298.15, 0.0, 1.27573862015,
                    {-0.298954467725, -0.205918624511, -0.654855966719,
                     -0.109060692431, -0.0172593595927}},
    ReferenceState {298.15, 1.0, 1.27788775978,
                    {-0.273753608613, -0.192308317059, -0.613294631025,
                     -0.0978104503373, -0.0172593595927}},
    ReferenceState {298.15, 4.0, 1.2856134728,
                    {-0.198151031275, -0.151477394702, -0.537302757501,
                     -0.0573533559639, -0.0172593595927}},
    ReferenceState {373.15, 0.0, 1.20620624759,
                    {-0.0971337152994, -0.0765740150644, -0.391357551506,
                     -0.0272500887971, 0.0298186146838}},
    ReferenceState {373.15, 1.0, 1.20889600595,
                    {-0.0599981858325, -0.0559926544001, -0.328384334591,
                     -0.0205952553296, 0.0298186146838}},
    ReferenceState {373.15, 4.0, 1.21856513159,
                    {0.0514084025682, 0.00575142759272, -0.213242396652,
                     0.0415051586014, 0.0298186146838}},
};

constexpr std::array others {C1, C3, N2, CO2, H2S};

//! A fluid system without the inputs of the Soreide-Whitson variant.
struct PlainFluidSystem : public Opm::BaseFluidSystem<double, PlainFluidSystem>
{
    static constexpr int numComponents = 2;
    static constexpr int oilPhaseIdx = 0;
    static constexpr int gasPhaseIdx = 1;

    static double criticalTemperature(unsigned compIdx)
    { return Tc[compIdx]; }

    static double criticalPressure(unsigned compIdx)
    { return Pc[compIdx]; }

    static double acentricFactor(unsigned compIdx)
    { return omega[compIdx]; }

    static double interactionCoefficient(unsigned, unsigned)
    { return 0.0; }
};

Opm::Deck gasWatDeck()
{
    return Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
DIMENS
 1 1 1 /
GASWAT
COMPS
 6 /
TABDIMS
 1 /
GRID
DXV
 1 /
DYV
 1 /
DZV
 1 /
DEPTHZ
 4*2000 /
PROPS
CNAMES
 C1 C3 N2 CO2 H2S H2O /
TCRIT
 190.6 369.8 126.2 304.2 373.2 647.3 /
PCRIT
 46.0 42.5 33.9 73.8 89.4 221.2 /
VCRIT
 0.099 0.203 0.0898 0.094 0.0985 0.056 /
MW
 16.043 44.097 28.013 44.010 34.080 18.015 /
ACF
 0.0108 0.1524 0.04 0.225 0.1 0.344 /
BIC
 0.02
 0.03 0.04
 0.04 0.05 0.06
 0.05 0.06 0.07 0.08
 0.06 0.07 0.08 0.09 0.10 /
SALINITY
 1.0 /
BICAQ1
 10* -0.25 /
SOLUTION
SCHEDULE
END
)");
}

} // namespace

BOOST_FIXTURE_TEST_CASE(WaterAlphaFunction, Fixture)
{
    for (const auto& state : references) {
        BOOST_TEST_CONTEXT("T = " << state.temperature << ", cs = " << state.salinity)
        {
            props.salinity = state.salinity;
            apply();
            const double expected = PRSW::omegaA() * state.waterSqrtAlpha * state.waterSqrtAlpha;
            BOOST_CHECK_CLOSE(PRSW::calcOmegaA(state.temperature, FS::eosRegion(0), H2O),
                              expected, tolerance);
        }
    }
}

BOOST_FIXTURE_TEST_CASE(OtherComponentsKeepPengRobinson, Fixture)
{
    props.salinity = 2.0;
    apply();
    for (const double temperature : {300.0, 400.0}) {
        for (const unsigned compIdx : others) {
            BOOST_CHECK(!FS::isWaterComponent(compIdx));
            BOOST_CHECK_CLOSE(PRSW::calcOmegaA(temperature, FS::eosRegion(0), compIdx),
                              PR::calcOmegaA(temperature, FS::eosRegion(0), compIdx,
                                             /*modified=*/false),
                              tolerance);
        }
    }
    BOOST_CHECK(FS::isWaterComponent(H2O));

    BOOST_CHECK_EQUAL(PRSW::omegaA(), PR::omegaA());
    BOOST_CHECK_EQUAL(PRSW::calcOmegaB(), PR::calcOmegaB());
    BOOST_CHECK_EQUAL(PRSW::calcm1(), PR::calcm1());
    BOOST_CHECK_EQUAL(PRSW::calcm2(), PR::calcm2());
}

BOOST_FIXTURE_TEST_CASE(WaterAlphaCoefficientsGiven, Fixture)
{
    // A given A2 replaces its salinity default; A1 and A3 keep theirs.
    props.salinity = 2.0;
    props.alpha_coefficients[1] = 0.98;
    apply();

    const auto& coefficients = FS::waterAlphaCoefficients();
    BOOST_CHECK_CLOSE(coefficients[0], 0.4530, tolerance);
    BOOST_CHECK_CLOSE(coefficients[1], 0.98, tolerance);
    BOOST_CHECK_CLOSE(coefficients[2], 0.0034, tolerance);

    const double temperature = 350.0;
    const double Tr = temperature / Tc[H2O];
    const double sqrtAlpha = 1.0 + 0.4530 * (1.0 - 0.98 * Tr) + 0.0034 * (1.0 / (Tr * Tr * Tr) - 1.0);
    BOOST_CHECK_CLOSE(PRSW::calcOmegaA(temperature, FS::eosRegion(0), H2O),
                      PRSW::omegaA() * sqrtAlpha * sqrtAlpha, tolerance);
}

BOOST_FIXTURE_TEST_CASE(WaterInteractionDefaults, Fixture)
{
    for (const auto& state : references) {
        BOOST_TEST_CONTEXT("T = " << state.temperature << ", cs = " << state.salinity)
        {
            props.salinity = state.salinity;
            apply();
            for (std::size_t i = 0; i < others.size(); ++i) {
                // The coefficient is symmetric in the two components.
                BOOST_CHECK_CLOSE(aqueousK(others[i], H2O, state.temperature),
                                  state.waterInteraction[i], tolerance);
                BOOST_CHECK_CLOSE(aqueousK(H2O, others[i], state.temperature),
                                  state.waterInteraction[i], tolerance);
            }
        }
    }

    BOOST_CHECK_EQUAL(aqueousK(H2O, H2O, 300.0), 0.0);
}

BOOST_FIXTURE_TEST_CASE(InteractionCoefficientsGiven, Fixture)
{
    const double temperature = 330.0;
    const double TrCO2 = temperature / Tc[CO2];

    // A given b1 replaces the default including its exponential term, and the
    // default b2 is kept.
    setAqueous(props, 0, CO2, H2O, -0.2);
    apply();
    BOOST_CHECK_CLOSE(aqueousK(H2O, CO2, temperature),
                      -0.2 + 0.23580 * TrCO2, tolerance);

    // Without H2O, the interaction coefficient of the vapour phase is the
    // default b1, and the reduced temperature is that of the first component.
    BOOST_CHECK_CLOSE(aqueousK(C3, C1, temperature),
                      FS::eosRegion(0).interactionCoefficient(C1, C3), tolerance);

    setAqueous(props, 1, C1, C3, 0.05);
    apply();
    const double TrC1 = temperature / Tc[C1];
    BOOST_CHECK_CLOSE(aqueousK(C3, C1, temperature),
                      FS::eosRegion(0).interactionCoefficient(C1, C3) + 0.05 * TrC1, tolerance);
}

BOOST_FIXTURE_TEST_CASE(GenericCorrelationNeedsPositiveAcentricFactor, Fixture)
{
    // Hydrogen, with a negative acentric factor, in the place of propane.
    auto acentricFactors = omega;
    acentricFactors[C3] = -0.216;
    setUpComponents(acentricFactors);
    BOOST_CHECK_THROW(apply(), std::runtime_error);

    // Partly given coefficients still need the correlation ...
    setAqueous(props, 0, C3, H2O, 0.1);
    setAqueous(props, 1, C3, H2O, 0.2);
    BOOST_CHECK_THROW(apply(), std::runtime_error);

    // ... but all three do not.
    setAqueous(props, 2, C3, H2O, 0.3);
    BOOST_REQUIRE_NO_THROW(apply());
    const double Tr = 300.0 / Tc[C3];
    BOOST_CHECK_CLOSE(aqueousK(C3, H2O, 300.0),
                      0.1 + 0.2 * Tr + 0.3 * Tr * Tr, tolerance);
}

BOOST_FIXTURE_TEST_CASE(InvalidGasWatInput, Fixture)
{
    props.water_component = numComponents;
    BOOST_CHECK_THROW(apply(), std::invalid_argument);

    props.water_component = H2O;
    props.aqueous_interaction[1].resize(3);
    BOOST_CHECK_THROW(apply(), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(WithoutGasWatInput)
{
    setUpComponents();
    for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
        BOOST_CHECK(!FS::isWaterComponent(compIdx));
    }
    BOOST_CHECK_THROW(aqueousK(C1, H2O, 300.0), std::logic_error);
}

BOOST_AUTO_TEST_CASE(WaterAsOnlyComponent)
{
    // With H2O alone there is no component pair, and the liquid parameters
    // need only the zero coefficient of H2O with itself.
    using WaterFS = Opm::GenericOilGasWaterFluidSystem<double, 1, /*enableWater=*/false>;
    WaterFS::init();
    WaterFS::addComponent(WaterFS::ComponentParam(names[H2O], molarMass[H2O], Tc[H2O], Pc[H2O],
                                                  Vc[H2O], omega[H2O]));
    WaterFS::setEosType(EOSType::PRSW);
    GasWatProps props {};
    props.water_component = 0;
    WaterFS::setGasWat(props);

    BOOST_CHECK_EQUAL(WaterFS::eosRegion(0).aqueousInteractionCoefficient(0, 0, 300.0), 0.0);

    Opm::CubicEOSParams<double, WaterFS, WaterFS::oilPhaseIdx> liquid;
    liquid.setEOSType(EOSType::PRSW);
    BOOST_CHECK_NO_THROW(liquid.updatePure(300.0, 100.0e5));
}

BOOST_FIXTURE_TEST_CASE(CubicEOSParamsUsesAqueousCoefficientsInLiquid, Fixture)
{
    using LiquidParams = Opm::CubicEOSParams<double, FS, FS::oilPhaseIdx>;
    using VapourParams = Opm::CubicEOSParams<double, FS, FS::gasPhaseIdx>;

    props.salinity = 1.0;
    apply();
    const double temperature = 350.0;
    const double pressure = 100.0e5;

    LiquidParams liquid;
    liquid.setEOSType(EOSType::PRSW);
    liquid.updatePure(temperature, pressure);

    VapourParams vapour;
    vapour.setEOSType(EOSType::PRSW);
    vapour.updatePure(temperature, pressure);

    LiquidParams pengRobinson;
    pengRobinson.setEOSType(EOSType::PR);
    pengRobinson.updatePure(temperature, pressure);

    // The pure-component parameters, including the alpha function of H2O, are
    // the same in both phases.
    for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
        const double Tr = temperature / Tc[compIdx];
        const double pr = pressure / Pc[compIdx];
        const double expected =
            PRSW::calcOmegaA(temperature, FS::eosRegion(0), compIdx) * pr / (Tr * Tr);
        BOOST_CHECK_CLOSE(liquid.Ai(compIdx), expected, tolerance);
        BOOST_CHECK_CLOSE(vapour.Ai(compIdx), expected, tolerance);
    }
    BOOST_CHECK(std::abs(liquid.Ai(H2O) - pengRobinson.Ai(H2O))
                > 1.e-6 * pengRobinson.Ai(H2O));

    // Only the liquid phase takes the aqueous interaction coefficients.
    for (unsigned i = 0; i < numComponents; ++i) {
        for (unsigned j = 0; j < numComponents; ++j) {
            BOOST_TEST_CONTEXT("components " << i << " and " << j)
            {
                const double scale = std::sqrt(liquid.Ai(i) * liquid.Ai(j));
                const double aqueous = aqueousK(i, j, temperature);
                const double vapourK = FS::eosRegion(0).interactionCoefficient(i, j);
                BOOST_CHECK_CLOSE(liquid.aCache(i, j), scale * (1.0 - aqueous), tolerance);
                BOOST_CHECK_CLOSE(vapour.aCache(i, j), scale * (1.0 - vapourK), tolerance);
            }
        }
    }

    // The same with automatic differentiation, as in the flash.
    using Evaluation = Opm::DenseAd::Evaluation<double, 2>;
    Opm::CubicEOSParams<Evaluation, FS, FS::oilPhaseIdx> liquidAd;
    liquidAd.setEOSType(EOSType::PRSW);
    liquidAd.updatePure(Evaluation(temperature), Evaluation::createVariable(pressure, 0));
    for (unsigned i = 0; i < numComponents; ++i) {
        for (unsigned j = 0; j < numComponents; ++j) {
            BOOST_CHECK_CLOSE(liquidAd.aCache(i, j).value(), liquid.aCache(i, j), tolerance);
        }
    }
}

BOOST_AUTO_TEST_CASE(FluidSystemWithoutGasWatRejectsPRSW)
{
    Opm::CubicEOSParams<double, PlainFluidSystem, PlainFluidSystem::oilPhaseIdx> params;
    params.setEOSType(EOSType::PRSW);
    BOOST_CHECK_THROW(params.updatePure(300.0, 100.0e5), std::runtime_error);

    params.setEOSType(EOSType::PR);
    BOOST_CHECK_NO_THROW(params.updatePure(300.0, 100.0e5));
}

BOOST_AUTO_TEST_CASE(GasWatInputFromDeck)
{
    const auto deck = gasWatDeck();
    const Opm::EclipseState eclState {deck};
    const Opm::Schedule schedule {deck, eclState};
    BOOST_REQUIRE_NO_THROW(FS::initFromState(eclState, schedule));

    BOOST_CHECK(FS::eosRegion(0).eosType() == EOSType::PRSW);
    for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
        BOOST_CHECK_EQUAL(FS::isWaterComponent(compIdx), compIdx == H2O);
    }

    for (const auto& state : references) {
        if (state.salinity != 1.0) {
            continue;
        }
        BOOST_TEST_CONTEXT("T = " << state.temperature)
        {
            const double expected = PRSW::omegaA() * state.waterSqrtAlpha * state.waterSqrtAlpha;
            BOOST_CHECK_CLOSE(PRSW::calcOmegaA(state.temperature, FS::eosRegion(0), H2O),
                              expected, tolerance);

            // BICAQ1 gives b1 between C1 and H2O; b2 and b3 keep their defaults.
            const double Tr = state.temperature / Tc[C1];
            const double b2 = (1.1001 + 0.8360 * omega[C1]) * (1 + 0.033516);
            const double b3 = (-0.15742 - 1.0988 * omega[C1]) * (1 + 0.011478);
            BOOST_CHECK_CLOSE(aqueousK(C1, H2O, state.temperature),
                              -0.25 + Tr * (b2 + Tr * b3), tolerance);

            for (std::size_t i = 1; i < others.size(); ++i) {
                BOOST_CHECK_CLOSE(aqueousK(others[i], H2O, state.temperature),
                                  state.waterInteraction[i], tolerance);
            }
        }
    }
}
