// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 SINTEF Digital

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
 * \brief Tests the reservoir EOS regions of the generic compositional fluid
 *        system.
 *
 * A deck with two EOS regions is compared against a deck holding the second
 * region alone. The latter initializes a fluid system with its own static
 * data, so EOS region 2 of the former must give the same results.
 */
#include "config.h"

#define BOOST_TEST_MODULE EosRegions
#include <boost/test/unit_test.hpp>

#include <opm/material/components/C1.hpp>
#include <opm/material/components/C10.hpp>
#include <opm/material/components/ComponentCp.hpp>
#include <opm/material/components/SimpleCO2.hpp>
#include <opm/material/constraintsolvers/MixtureEnthalpy.hpp>
#include <opm/material/constraintsolvers/PHFlash.hpp>
#include <opm/material/constraintsolvers/PHFlashDerivatives.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/SaturationPressure.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <opm/common/OpmLog/LogUtil.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/StreamLog.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Python/Python.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace
{

using Scalar = double;
constexpr int numComponents = 3;

using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, numComponents, false>;
// Enabling water gives the reference its own static component data.
using ReferenceSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, numComponents, true>;
using EOSType = Opm::CompositionalConfig::EOSType;
using CompVec = std::array<Scalar, numComponents>;
// The pressure, then the overall mole fractions.
using Evaluation = Opm::DenseAd::Evaluation<Scalar, numComponents + 1>;

// The records of one EOS region for CO2, C1 and C10.
struct Region
{
    std::string_view eos;
    std::string_view mw;
    std::string_view tcrit;
    std::string_view pcrit;
    std::string_view vcrit;
    std::string_view acf;
    std::string_view bic;
    std::string_view sshift;
    std::string_view omegaa;
    std::string_view omegab;
};

constexpr Region regionOne {"PR",
                            "44.01 16.04 142.28",
                            "304.13 190.56 617.7",
                            "73.77 45.99 21.03",
                            "0.0941 0.0986 0.6098",
                            "0.2239 0.0114 0.4884",
                            "0.10 0.0 0.05",
                            "0.0 0.0 0.0",
                            "0.4570 0.4575 0.4580",
                            "0.0777 0.0778 0.0779"};

// Differs from region one in everything but the molecular weights.
constexpr Region regionTwo {"SRK",
                            "44.01 16.04 142.28",
                            "300.0 195.0 600.0",
                            "75.0 46.5 22.0",
                            "0.0950 0.0990 0.6200",
                            "0.2300 0.0120 0.4900",
                            "0.20 0.15 0.10",
                            "-0.05 0.02 0.10",
                            "0.4270 0.4275 0.4280",
                            "0.0865 0.0866 0.0867"};

// The keywords taking one record per EOS region, and the record of each.
constexpr std::array<std::pair<std::string_view, std::string_view Region::*>, 10> regionKeywords {{
    {"EOS", &Region::eos},
    {"MW", &Region::mw},
    {"TCRIT", &Region::tcrit},
    {"PCRIT", &Region::pcrit},
    {"VCRIT", &Region::vcrit},
    {"ACF", &Region::acf},
    {"BIC", &Region::bic},
    {"SSHIFT", &Region::sshift},
    {"OMEGAA", &Region::omegaa},
    {"OMEGAB", &Region::omegab},
}};

std::string
deckString(const std::vector<Region>& regions)
{
    auto deck = fmt::format(R"(
RUNSPEC
METRIC
TABDIMS
 8* {} /
OIL
GAS
DIMENS
 1 1 1 /
COMPS
 3 /
GRID
DX
 10 /
DY
 10 /
DZ
 10 /
TOPS
 1000 /
PORO
 0.2 /
PERMX
 100 /
PERMY
 100 /
PERMZ
 100 /
PROPS
CNAMES
 CO2
 C1
 C10
/
)",
                            regions.size());
    for (const auto& [keyword, records] : regionKeywords) {
        deck += fmt::format("{}\n", keyword);
        for (const auto& region : regions) {
            deck += fmt::format(" {} /\n", region.*records);
        }
    }
    return deck;
}

template <class System>
void
initFromDeck(const std::vector<Region>& regions)
{
    const auto deck = Opm::Parser {}.parseString(deckString(regions));
    const Opm::EclipseState eclState(deck);
    const Opm::Schedule schedule(deck, eclState, std::make_shared<Opm::Python>());
    System::initFromState(eclState, schedule);
}

struct Fixture
{
    Fixture()
    {
        initFromDeck<FluidSystem>({regionOne, regionTwo});
        initFromDeck<ReferenceSystem>({regionTwo});
    }
};

/// One gas composition at 150 bar and 350 K in an EOS region.
template <class System>
Opm::CompositionalFluidState<Scalar, System>
gasState(const unsigned eosRegionIdx)
{
    Opm::CompositionalFluidState<Scalar, System> fs;
    fs.setEosRegionIndex(eosRegionIdx);
    fs.setTemperature(350.0);
    fs.setPressure(System::oilPhaseIdx, 150.0e5);
    fs.setPressure(System::gasPhaseIdx, 150.0e5);
    const CompVec y {0.3, 0.6, 0.1};
    for (int c = 0; c < numComponents; ++c) {
        fs.setMoleFraction(System::oilPhaseIdx, c, y[c]);
        fs.setMoleFraction(System::gasPhaseIdx, c, y[c]);
    }
    return fs;
}

/// Gas density and fugacity coefficients of the gasState().
template <class System>
std::pair<Scalar, CompVec>
gasProperties(const unsigned eosRegionIdx)
{
    const auto fs = gasState<System>(eosRegionIdx);
    typename System::template ParameterCache<Scalar> paramCache(eosRegionIdx);
    paramCache.updatePhase(fs, System::gasPhaseIdx);

    CompVec phi {};
    for (int c = 0; c < numComponents; ++c) {
        phi[c] = System::fugacityCoefficient(fs, paramCache, System::gasPhaseIdx, c);
    }
    return {System::density(fs, paramCache, System::gasPhaseIdx), phi};
}

struct FlashResult
{
    Scalar L {};
    CompVec x {};
    CompVec y {};
};

/// Flash of one feed at 60 bar and 320 K from Wilson estimates.
template <class System>
FlashResult
flash(const unsigned eosRegionIdx)
{
    Opm::CompositionalFluidState<Scalar, System> fs;
    fs.setEosRegionIndex(eosRegionIdx);
    fs.setTemperature(320.0);
    fs.setPressure(System::oilPhaseIdx, 60.0e5);
    fs.setPressure(System::gasPhaseIdx, 60.0e5);
    const CompVec z {0.2, 0.4, 0.4};
    for (int c = 0; c < numComponents; ++c) {
        fs.setMoleFraction(c, z[c]);
        fs.setKvalue(c, fs.wilsonK_(c));
    }
    fs.setLvalue(-1.0);

    Opm::PTFlash<Scalar, System>::flash_solve_scalar(fs, Opm::PTFlashMethod::SsiNewton, 1.0e-10);

    FlashResult result {fs.L(), {}, {}};
    for (int c = 0; c < numComponents; ++c) {
        result.x[c] = fs.moleFraction(System::oilPhaseIdx, c);
        result.y[c] = fs.moleFraction(System::gasPhaseIdx, c);
    }
    return result;
}

/// The flash() feed with derivatives in the pressure and the overall composition.
template <class System>
Opm::CompositionalFluidState<Evaluation, System>
flashWithDerivatives(const unsigned eosRegionIdx)
{
    Opm::CompositionalFluidState<Evaluation, System> fs;
    fs.setEosRegionIndex(eosRegionIdx);
    fs.setTemperature(320.0);
    const auto p = Evaluation::createVariable(60.0e5, 0);
    fs.setPressure(System::oilPhaseIdx, p);
    fs.setPressure(System::gasPhaseIdx, p);
    const CompVec z {0.2, 0.4, 0.4};
    for (int c = 0; c < numComponents; ++c) {
        fs.setMoleFraction(c, Evaluation::createVariable(z[c], c + 1));
        fs.setKvalue(c, fs.wilsonK_(c));
    }
    fs.setLvalue(-1.0);

    Opm::PTFlash<Scalar, System>::solve(fs, Opm::PTFlashMethod::SsiNewton, 1.0e-10);
    return fs;
}

struct PhFlashResult
{
    bool solved {};
    Scalar temperature {};
    std::string messages;
};

/// PH flash of fs with the Newton stages, to the eos_departure enthalpy the
/// flashWithDerivatives() feed has at 320 K. Keeps the debug messages.
template <class System>
PhFlashResult
phFlash(Opm::CompositionalFluidState<Evaluation, System> fs)
{
    using Flash = Opm::PHFlash<Scalar, System>;
    typename Flash::Config cfg;
    cfg.cpTable = {Opm::SimpleCO2<Scalar>::idealGasHeatCapacityPolynomial(),
                   Opm::C1<Scalar>::idealGasHeatCapacityPolynomial(),
                   Opm::C10<Scalar>::idealGasHeatCapacityPolynomial()};
    cfg.model = Opm::EnthalpyModel::eos_departure;
    cfg.newtonStart = true;
    const Scalar hSpec = Opm::MixtureEnthalpy<Scalar, System>::mixtureEnthalpy(
        flashWithDerivatives<System>(fs.eosRegionIndex()), cfg.cpTable, cfg.model);

    std::ostringstream messages;
    Opm::OpmLog::addBackend("EosRegions",
                            std::make_shared<Opm::StreamLog>(messages,
                                                             Opm::Log::MessageType::Debug));
    PhFlashResult result;
    result.solved = Flash::solve(fs, hSpec, cfg, Opm::PTFlashMethod::SsiNewton, 1.0e-10, 1);
    Opm::OpmLog::removeBackend("EosRegions");
    result.temperature = Opm::getValue(fs.temperature(0));
    result.messages = messages.str();
    return result;
}

/// The flash() feed as PHFlashDerivatives takes it: the pressure and the
/// first two mole fractions are variables, the last mole fraction depends on
/// them. Derivative 1 is left to the enthalpy.
template <class System>
Opm::CompositionalFluidState<Evaluation, System>
phFeed(const unsigned eosRegionIdx)
{
    Opm::CompositionalFluidState<Evaluation, System> fs;
    fs.setEosRegionIndex(eosRegionIdx);
    fs.setTemperature(320.0);
    const auto p = Evaluation::createVariable(60.0e5, 0);
    fs.setPressure(System::oilPhaseIdx, p);
    fs.setPressure(System::gasPhaseIdx, p);
    const CompVec z {0.2, 0.4, 0.4};
    Evaluation sum = 0.0;
    for (int c = 0; c < numComponents - 1; ++c) {
        const auto zc = Evaluation::createVariable(z[c], c + 2);
        fs.setMoleFraction(c, zc);
        sum += zc;
    }
    fs.setMoleFraction(numComponents - 1, 1.0 - sum);
    return fs;
}

void
checkSameEvaluation(const Evaluation& value, const Evaluation& expected)
{
    BOOST_CHECK_CLOSE(value.value(), expected.value(), 1.0e-8);
    for (int d = 0; d < value.size(); ++d) {
        BOOST_TEST_CONTEXT("derivative " << d)
        {
            BOOST_CHECK_CLOSE(value.derivative(d), expected.derivative(d), 1.0e-8);
        }
    }
}

} // Anonymous namespace

BOOST_FIXTURE_TEST_CASE(CountsTheRegionsOfTheDeck, Fixture)
{
    BOOST_CHECK_EQUAL(FluidSystem::numEosRegions(), 2u);
    BOOST_CHECK_EQUAL(ReferenceSystem::numEosRegions(), 1u);
}

BOOST_FIXTURE_TEST_CASE(EachRegionHasItsEquationOfState, Fixture)
{
    BOOST_CHECK(FluidSystem::eosRegion(0).eosType() == EOSType::PR);
    BOOST_CHECK(FluidSystem::eosRegion(1).eosType() == EOSType::SRK);
    BOOST_CHECK(ReferenceSystem::eosRegion(0).eosType() == EOSType::SRK);

    // The OMEGAA and OMEGAB defaults of a deck belong to its equations of state.
    BOOST_CHECK_THROW(FluidSystem::setEosType(EOSType::RK), std::logic_error);
    BOOST_CHECK_THROW(ReferenceSystem::setEosType(EOSType::RK), std::logic_error);
    BOOST_CHECK(FluidSystem::eosRegion(0).eosType() == EOSType::PR);
    BOOST_CHECK(ReferenceSystem::eosRegion(0).eosType() == EOSType::SRK);
}

BOOST_FIXTURE_TEST_CASE(RegionMatchesADeckOfThatRegionAlone, Fixture)
{
    const auto& region = FluidSystem::eosRegion(1);
    const auto& referenceRegion = ReferenceSystem::eosRegion(0);
    for (unsigned c = 0; c < numComponents; ++c) {
        BOOST_TEST_CONTEXT("component " << c)
        {
            BOOST_CHECK_EQUAL(region.criticalTemperature(c),
                              referenceRegion.criticalTemperature(c));
            BOOST_CHECK_EQUAL(region.criticalPressure(c), referenceRegion.criticalPressure(c));
            BOOST_CHECK_EQUAL(region.criticalVolume(c), referenceRegion.criticalVolume(c));
            BOOST_CHECK_EQUAL(region.acentricFactor(c), referenceRegion.acentricFactor(c));
            BOOST_CHECK_EQUAL(region.volumeShift(c), referenceRegion.volumeShift(c));
            BOOST_CHECK_EQUAL(region.omegaA(c).value(), referenceRegion.omegaA(c).value());
            BOOST_CHECK_EQUAL(region.omegaB(c).value(), referenceRegion.omegaB(c).value());
            for (unsigned other = 0; other < numComponents; ++other) {
                BOOST_CHECK_EQUAL(region.interactionCoefficient(c, other),
                                  referenceRegion.interactionCoefficient(c, other));
            }
        }
    }

    const auto [density, phi] = gasProperties<FluidSystem>(1);
    const auto [refDensity, refPhi] = gasProperties<ReferenceSystem>(0);
    BOOST_CHECK_CLOSE(density, refDensity, 1.0e-10);
    for (int c = 0; c < numComponents; ++c) {
        BOOST_CHECK_CLOSE(phi[c], refPhi[c], 1.0e-10);
    }
}

BOOST_FIXTURE_TEST_CASE(RegionsKeepTheirOwnProperties, Fixture)
{
    // Region one differs from region two in every critical temperature.
    for (unsigned c = 0; c < numComponents; ++c) {
        BOOST_CHECK_NE(FluidSystem::eosRegion(0).criticalTemperature(c),
                       FluidSystem::eosRegion(1).criticalTemperature(c));
    }
    BOOST_CHECK_EQUAL(FluidSystem::eosRegion(0).interactionCoefficient(0, 1), 0.10);
    BOOST_CHECK_EQUAL(FluidSystem::eosRegion(0).volumeShift(0), 0.0);
    BOOST_CHECK_EQUAL(FluidSystem::eosRegion(0).omegaA(0).value(), 0.4570);
    BOOST_CHECK_EQUAL(FluidSystem::eosRegion(0).omegaB(0).value(), 0.0777);

    const auto densityOne = gasProperties<FluidSystem>(0).first;
    const auto densityTwo = gasProperties<FluidSystem>(1).first;
    BOOST_CHECK_GT(std::abs(densityOne - densityTwo), 1.0);
}

BOOST_FIXTURE_TEST_CASE(CacheKeepsItsRegion, Fixture)
{
    const FluidSystem::ParameterCache<Scalar> paramCache(1);
    BOOST_CHECK_EQUAL(paramCache.eosRegionIndex(), 1u);
    BOOST_CHECK_EQUAL(paramCache.pvtRegionIndex(), 0u);
}

BOOST_FIXTURE_TEST_CASE(StateKeepsItsRegion, Fixture)
{
    BOOST_CHECK_EQUAL((Opm::CompositionalFluidState<Scalar, FluidSystem> {}.eosRegionIndex()), 0u);

    const auto fs = gasState<FluidSystem>(1);
    const auto reference = gasState<ReferenceSystem>(0);
    for (unsigned c = 0; c < numComponents; ++c) {
        BOOST_CHECK_CLOSE(fs.wilsonK_(c), reference.wilsonK_(c), 1.0e-12);
    }

    // A copy of another value type takes the region with the composition.
    Opm::CompositionalFluidState<Evaluation, FluidSystem> source;
    source.setEosRegionIndex(1);
    Opm::CompositionalFluidState<Scalar, FluidSystem> copy;
    copy.assign(source);
    BOOST_CHECK_EQUAL(copy.eosRegionIndex(), 1u);
}

BOOST_FIXTURE_TEST_CASE(FlashUsesTheRegionItIsGiven, Fixture)
{
    const auto result = flash<FluidSystem>(1);
    const auto reference = flash<ReferenceSystem>(0);
    BOOST_TEST_INFO("L = " << result.L);
    BOOST_CHECK(result.L > 0.0 && result.L < 1.0);
    BOOST_CHECK_CLOSE(result.L, reference.L, 1.0e-8);
    for (int c = 0; c < numComponents; ++c) {
        BOOST_TEST_CONTEXT("component " << c)
        {
            BOOST_CHECK_CLOSE(result.x[c], reference.x[c], 1.0e-8);
            BOOST_CHECK_CLOSE(result.y[c], reference.y[c], 1.0e-8);
        }
    }

    const auto regionOneResult = flash<FluidSystem>(0);
    BOOST_CHECK_GT(std::abs(regionOneResult.L - result.L), 1.0e-3);
}

BOOST_FIXTURE_TEST_CASE(FlashDerivativesUseTheRegionOfTheState, Fixture)
{
    const auto fs = flashWithDerivatives<FluidSystem>(1);
    const auto reference = flashWithDerivatives<ReferenceSystem>(0);
    BOOST_REQUIRE(fs.L().value() > 0.0 && fs.L().value() < 1.0);
    checkSameEvaluation(fs.L(), reference.L());
    for (int c = 0; c < numComponents; ++c) {
        BOOST_TEST_CONTEXT("component " << c)
        {
            checkSameEvaluation(fs.moleFraction(FluidSystem::oilPhaseIdx, c),
                                reference.moleFraction(ReferenceSystem::oilPhaseIdx, c));
            checkSameEvaluation(fs.moleFraction(FluidSystem::gasPhaseIdx, c),
                                reference.moleFraction(ReferenceSystem::gasPhaseIdx, c));
        }
    }
}

BOOST_FIXTURE_TEST_CASE(ResidualEnthalpyUsesTheRegionOfTheState, Fixture)
{
    using Enthalpy = Opm::MixtureEnthalpy<Scalar, FluidSystem>;
    using ReferenceEnthalpy = Opm::MixtureEnthalpy<Scalar, ReferenceSystem>;
    const auto residual
        = Enthalpy::phaseResidualEnthalpy(gasState<FluidSystem>(1), FluidSystem::gasPhaseIdx);
    BOOST_CHECK_CLOSE(residual,
                      ReferenceEnthalpy::phaseResidualEnthalpy(gasState<ReferenceSystem>(0),
                                                               ReferenceSystem::gasPhaseIdx),
                      1.0e-8);
    BOOST_CHECK_GT(std::abs(residual
                            - Enthalpy::phaseResidualEnthalpy(gasState<FluidSystem>(0),
                                                              FluidSystem::gasPhaseIdx)),
                   1.0);
}

BOOST_FIXTURE_TEST_CASE(PhFlashUsesTheRegionOfTheState, Fixture)
{
    // The Newton stages flash states of their own. From the split at 320 K,
    // the first stage solves for the split and the temperature together;
    // without a split, the second iterates on the temperature alone. Each
    // must reach 320 K before the bracket search, as in the reference.
    const auto check = [](const auto& prepare, const bool fromSplit) {
        auto fs = flashWithDerivatives<FluidSystem>(1);
        auto reference = flashWithDerivatives<ReferenceSystem>(0);
        prepare(fs);
        prepare(reference);
        const auto result = phFlash(fs);
        const auto referenceResult = phFlash(reference);
        for (const auto* r : {&result, &referenceResult}) {
            BOOST_REQUIRE(r->solved);
            BOOST_CHECK_SMALL(r->temperature - 320.0, 1.0e-5);
            BOOST_CHECK_EQUAL(r->messages.find("solved from the incoming phase split")
                                  != std::string::npos,
                              fromSplit);
            BOOST_CHECK(r->messages.find("bracket search goes on") == std::string::npos);
        }
        BOOST_CHECK_CLOSE(result.temperature, referenceResult.temperature, 1.0e-8);
    };
    BOOST_TEST_CONTEXT("from the split")
    {
        check([](auto& fs) { fs.setTemperature(330.0); }, true);
    }
    BOOST_TEST_CONTEXT("without a split")
    {
        check(
            [](auto& fs) {
                fs.setTemperature(330.0);
                fs.setLvalue(-1.0);
            },
            false);
    }
}

BOOST_FIXTURE_TEST_CASE(PhFlashDerivativesUseTheRegionOfTheState, Fixture)
{
    // solve() iterates on the temperature with flashes of its own, and
    // solveValues() takes the split from one.
    using Flash = Opm::PHFlashDerivatives<Scalar, FluidSystem>;
    using ReferenceFlash = Opm::PHFlashDerivatives<Scalar, ReferenceSystem>;
    Flash::Config cfg;
    cfg.cpTable = {Opm::SimpleCO2<Scalar>::idealGasHeatCapacityPolynomial(),
                   Opm::C1<Scalar>::idealGasHeatCapacityPolynomial(),
                   Opm::C10<Scalar>::idealGasHeatCapacityPolynomial()};
    const auto enthalpyAt320K = [&cfg] {
        return Opm::MixtureEnthalpy<Scalar, ReferenceSystem>::mixtureEnthalpy(
            flashWithDerivatives<ReferenceSystem>(0), cfg.cpTable, cfg.model);
    };
    const auto method = Opm::PTFlashMethod::SsiNewton;

    BOOST_TEST_CONTEXT("solve")
    {
        cfg.model = Opm::EnthalpyModel::eos_departure;
        const auto hSpec = Evaluation::createVariable(enthalpyAt320K(), 1);
        auto fs = phFeed<FluidSystem>(1);
        auto reference = phFeed<ReferenceSystem>(0);
        BOOST_REQUIRE(Flash::solve(fs, hSpec, cfg, method, 1.0e-10));
        BOOST_REQUIRE(ReferenceFlash::solve(reference, hSpec, cfg, method, 1.0e-10));
        BOOST_CHECK_SMALL(reference.temperature(0).value() - 320.0, 1.0e-5);
        BOOST_REQUIRE(fs.L().value() > 0.0 && fs.L().value() < 1.0);
        checkSameEvaluation(fs.temperature(0), reference.temperature(0));
        checkSameEvaluation(fs.L(), reference.L());
        for (int c = 0; c < numComponents; ++c) {
            BOOST_TEST_CONTEXT("component " << c)
            {
                checkSameEvaluation(fs.moleFraction(FluidSystem::oilPhaseIdx, c),
                                    reference.moleFraction(ReferenceSystem::oilPhaseIdx, c));
                checkSameEvaluation(fs.moleFraction(FluidSystem::gasPhaseIdx, c),
                                    reference.moleFraction(ReferenceSystem::gasPhaseIdx, c));
            }
        }
    }
    BOOST_TEST_CONTEXT("solveValues")
    {
        cfg.model = Opm::EnthalpyModel::caloric;
        const Scalar h = enthalpyAt320K();
        const auto split = Flash::solveValues(phFeed<FluidSystem>(1), h, cfg, method, 1.0e-10);
        const auto reference
            = ReferenceFlash::solveValues(phFeed<ReferenceSystem>(0), h, cfg, method, 1.0e-10);
        BOOST_REQUIRE(split.has_value() && reference.has_value());
        BOOST_CHECK_SMALL(reference->temperature - 320.0, 1.0e-5);
        BOOST_REQUIRE(split->hasSplit);
        BOOST_CHECK_CLOSE(split->L, reference->L, 1.0e-8);
        for (int c = 0; c < numComponents; ++c) {
            BOOST_TEST_CONTEXT("component " << c)
            {
                BOOST_CHECK_CLOSE(split->K[c], reference->K[c], 1.0e-8);
            }
        }
    }
}

BOOST_FIXTURE_TEST_CASE(BubblePressureUsesTheRegionItIsGiven, Fixture)
{
    using Solver = Opm::SaturationPressure<Scalar, FluidSystem>;
    using ReferenceSolver = Opm::SaturationPressure<Scalar, ReferenceSystem>;
    const CompVec liquid {0.1, 0.3, 0.6};
    constexpr Scalar temperature = 320.0;

    Scalar pressure {};
    CompVec vapour {};
    BOOST_REQUIRE(Solver::bubblePressure(liquid, temperature, 1, pressure, vapour));
    Scalar referencePressure {};
    CompVec referenceVapour {};
    BOOST_REQUIRE(ReferenceSolver::bubblePressure(liquid, temperature, 0, referencePressure,
                                                  referenceVapour));
    BOOST_CHECK_CLOSE(pressure, referencePressure, 1.0e-8);
    for (int c = 0; c < numComponents; ++c) {
        BOOST_CHECK_CLOSE(vapour[c], referenceVapour[c], 1.0e-8);
    }

    Scalar regionOnePressure {};
    BOOST_REQUIRE(Solver::bubblePressure(liquid, temperature, 0, regionOnePressure, vapour));
    BOOST_CHECK_GT(std::abs(regionOnePressure - pressure), 1.0e3);
}

BOOST_FIXTURE_TEST_CASE(UnknownRegionIsRejected, Fixture)
{
    using Cache = FluidSystem::ParameterCache<Scalar>;
    using ReferenceCache = ReferenceSystem::ParameterCache<Scalar>;
    BOOST_CHECK_THROW(Cache(2), std::out_of_range);
    BOOST_CHECK_THROW(ReferenceCache(1), std::out_of_range);
    BOOST_CHECK_NO_THROW(ReferenceCache(0));

    // The fluid system rejects it too.
    BOOST_CHECK_THROW(FluidSystem::eosRegion(2), std::out_of_range);
    BOOST_CHECK_THROW(ReferenceSystem::eosRegion(1), std::out_of_range);
    BOOST_CHECK_NO_THROW(FluidSystem::eosRegion(1));
}

BOOST_AUTO_TEST_CASE(RegionsMustShareTheMolecularWeights)
{
    initFromDeck<FluidSystem>({regionOne, regionTwo});
    auto heavier = regionTwo;
    heavier.mw = "44.01 16.04 150.0";
    BOOST_CHECK_THROW(initFromDeck<FluidSystem>({regionOne, heavier}), std::runtime_error);

    // The rejected deck leaves the fluid system as the previous deck set it up.
    BOOST_CHECK_EQUAL(FluidSystem::numEosRegions(), std::size_t {2});
    BOOST_CHECK_CLOSE(FluidSystem::eosRegion(1).criticalTemperature(2), 600.0, 1.0e-12);
}
