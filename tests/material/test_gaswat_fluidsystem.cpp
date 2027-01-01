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
 * \brief The GASWAT mode of GenericOilGasWaterFluidSystem: the aqueous
 *        liquid phase.
 */
#include "config.h"

#define BOOST_TEST_MODULE GasWatFluidSystem
#include <boost/test/unit_test.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <array>
#include <stdexcept>

namespace {

using FS = Opm::GenericOilGasWaterFluidSystem<double, 3, /*enableWater=*/false>;
using FSWithWater = Opm::GenericOilGasWaterFluidSystem<double, 3, /*enableWater=*/true>;
using GasWatProps = Opm::CompositionalConfig::GasWatProps;

enum Component : unsigned { C1, CO2, H2O };
constexpr unsigned numComponents = 3;

constexpr std::array<const char*, numComponents> names {"C1", "CO2", "H2O"};
constexpr std::array<double, numComponents> molarMass {0.016043, 0.044010, 0.018015};
constexpr std::array<double, numComponents> Tc {190.6, 304.2, 647.3};
constexpr std::array<double, numComponents> Pc {46.0e5, 73.8e5, 221.2e5};
constexpr std::array<double, numComponents> Vc {0.099, 0.094, 0.056};
constexpr std::array<double, numComponents> omega {0.0108, 0.225, 0.344};

template <class FluidSystem>
void addComponents()
{
    FluidSystem::init();
    for (unsigned c = 0; c < numComponents; ++c) {
        FluidSystem::addComponent(typename FluidSystem::ComponentParam(names[c], molarMass[c], Tc[c],
                                                                       Pc[c], Vc[c], omega[c]));
    }
    FluidSystem::setInteractionCoefficients({0.02, 0.0, 0.1});
}

GasWatProps gasWatProps()
{
    GasWatProps props;
    props.water_component = H2O;
    props.carbon_dioxide_component = CO2;
    return props;
}

Opm::Deck gasWatDeck()
{
    return Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
DIMENS
 1 1 1 /
GASWAT
COMPS
 3 /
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
 C1 CO2 H2O /
TCRIT
 190.6 304.2 647.3 /
PCRIT
 46.0 73.8 221.2 /
VCRIT
 0.099 0.094 0.056 /
MW
 16.043 44.010 18.015 /
ACF
 0.0108 0.225 0.344 /
BIC
 0.02 0.0 0.1 /
SOLUTION
SCHEDULE
END
)");
}

} // namespace

BOOST_AUTO_TEST_CASE(GasWatModeAndPhaseNames)
{
    addComponents<FS>();
    BOOST_CHECK(!FS::isGasWat());
    BOOST_CHECK_EQUAL(FS::phaseName(FS::oilPhaseIdx), "o");
    BOOST_CHECK_EQUAL(FS::phaseName(FS::gasPhaseIdx), "g");

    FS::setGasWat(gasWatProps());
    BOOST_CHECK(FS::isGasWat());
    BOOST_CHECK_EQUAL(FS::phaseName(FS::oilPhaseIdx), "w");
    BOOST_CHECK_EQUAL(FS::phaseName(FS::gasPhaseIdx), "g");

    // init() discards the GASWAT input.
    addComponents<FS>();
    BOOST_CHECK(!FS::isGasWat());
}

BOOST_AUTO_TEST_CASE(CpaAndGasWatAreMutuallyExclusive)
{
    addComponents<FS>();
    FS::setCpa(FS::CPA{});
    BOOST_CHECK_THROW(FS::setGasWat(gasWatProps()), std::logic_error);
    BOOST_CHECK_THROW(FS::setEosType(FS::EOSType::PRSW), std::logic_error);
    BOOST_CHECK(!FS::isGasWat());
    BOOST_CHECK(FS::eosRegion(0).cpa() != nullptr);

    addComponents<FS>();
    FS::setGasWat(gasWatProps());
    BOOST_CHECK_THROW(FS::setCpa(FS::CPA{}), std::logic_error);
    BOOST_CHECK(FS::isGasWat());
    BOOST_CHECK(FS::eosRegion(0).cpa() == nullptr);

    addComponents<FS>();
    FS::setEosType(FS::EOSType::PRSW);
    BOOST_CHECK_THROW(FS::setCpa(FS::CPA{}), std::logic_error);
}

BOOST_AUTO_TEST_CASE(GasWatModeFromDeck)
{
    // Loading a GASWAT deck must discard a previous CPA configuration.
    addComponents<FS>();
    FS::setCpa(FS::CPA{});
    const auto deck = gasWatDeck();
    const Opm::EclipseState eclState {deck};
    const Opm::Schedule schedule {deck, eclState};
    BOOST_REQUIRE_NO_THROW(FS::initFromState(eclState, schedule));
    BOOST_CHECK(FS::eosRegion(0).cpa() == nullptr);
    BOOST_CHECK(FS::eosRegion(0).eosType() == FS::EOSType::PRSW);
    BOOST_CHECK(FS::isGasWat());
    BOOST_CHECK(FS::isWaterComponent(H2O));
    BOOST_CHECK_EQUAL(FS::phaseName(FS::oilPhaseIdx), "w");
}

BOOST_AUTO_TEST_CASE(WaterPhaseRejectsGasWat)
{
    addComponents<FSWithWater>();
    BOOST_CHECK_THROW(FSWithWater::setGasWat(gasWatProps()), std::logic_error);
    BOOST_CHECK(!FSWithWater::isGasWat());

    const auto deck = gasWatDeck();
    const Opm::EclipseState eclState {deck};
    const Opm::Schedule schedule {deck, eclState};
    BOOST_CHECK_THROW(FSWithWater::initFromState(eclState, schedule), std::runtime_error);
}
