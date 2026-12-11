// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 NORCE.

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
 * \brief Tests the molecular diffusion data of the generic compositional
 *        fluid system: the DIFFUSE switch and the per-component diffusion
 *        coefficients of the oil (DIFFCOIL) and gas (DIFFCGAS) phases.
 */
#include "config.h"

#define BOOST_TEST_MODULE CompositionalDiffusion
#include <boost/test/unit_test.hpp>

#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Python/Python.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <array>
#include <memory>
#include <string>

namespace {

using Scalar = double;
constexpr int numComponents = 3;
using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, numComponents, true>;

constexpr Scalar day = 86400.0;
constexpr Scalar tolerance = 1.0e-10;

// A three-phase compositional deck; runspec_extra goes into RUNSPEC and
// props_extra at the end of PROPS.
std::string deckString(const std::string& runspec_extra, const std::string& props_extra)
{
    return R"(
RUNSPEC
METRIC
TABDIMS
/
OIL
GAS
WATER
DIMENS
 1 1 1 /
COMPS
 3 /
)" + runspec_extra + R"(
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
EOS
 PR /
MW
 44.01 16.04 142.28 /
TCRIT
 304.13 190.56 617.7 /
PCRIT
 73.77 45.99 21.03 /
VCRIT
 0.0941 0.0986 0.6098 /
ACF
 0.2239 0.0114 0.4884 /
BIC
 0 0 0 /
PVTW
 75.0 1.03 4.0E-5 0.3 0.0 /
DENSITY
 800.0 1000.0 1.0 /
)" + props_extra;
}

void initFromDeck(const std::string& runspec_extra, const std::string& props_extra)
{
    const auto deck = Opm::Parser{}.parseString(deckString(runspec_extra, props_extra));
    const Opm::EclipseState eclState(deck);
    const Opm::Schedule schedule(deck, eclState, std::make_shared<Opm::Python>());
    FluidSystem::initFromState(eclState, schedule);
}

// The coefficients do not depend on the fluid state.
void checkCoefficients(const unsigned phaseIdx,
                       const std::array<Scalar, numComponents>& expected)
{
    Opm::CompositionalFluidState<Scalar, FluidSystem> fluidState;
    FluidSystem::ParameterCache<Scalar> paramCache{0}; // EOS region 1
    for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
        BOOST_TEST_CONTEXT("phase " << phaseIdx << ", component " << compIdx)
        {
            BOOST_CHECK_CLOSE(FluidSystem::diffusionCoefficient(fluidState, paramCache,
                                                                phaseIdx, compIdx),
                              expected[compIdx], tolerance);
        }
    }
}

const std::string coefficients =
    "DIFFCOIL\n 1.0E-4 2.0E-4 3.0E-4 /\n"
    "DIFFCGAS\n 0.1 0.2 0.3 /\n";

} // anonymous namespace

BOOST_AUTO_TEST_CASE(DiffusionEnabled)
{
    initFromDeck("DIFFUSE\n", coefficients);

    BOOST_CHECK(FluidSystem::enableDiffusion());

    // Input in m^2/day; the water phase has no diffusion.
    checkCoefficients(FluidSystem::oilPhaseIdx, {1.0e-4 / day, 2.0e-4 / day, 3.0e-4 / day});
    checkCoefficients(FluidSystem::gasPhaseIdx, {0.1 / day, 0.2 / day, 0.3 / day});
    checkCoefficients(FluidSystem::waterPhaseIdx, {0.0, 0.0, 0.0});
}

BOOST_AUTO_TEST_CASE(DiffusionDisabled)
{
    // Coefficients from an earlier initialization do not survive one without
    // DIFFUSE, where the keywords are ignored.
    initFromDeck("DIFFUSE\n", coefficients);
    initFromDeck("", coefficients);

    BOOST_CHECK(!FluidSystem::enableDiffusion());
    for (const unsigned phaseIdx : {FluidSystem::oilPhaseIdx,
                                    FluidSystem::gasPhaseIdx,
                                    FluidSystem::waterPhaseIdx})
    {
        checkCoefficients(phaseIdx, {0.0, 0.0, 0.0});
    }
}

BOOST_AUTO_TEST_CASE(InitResetsDiffusion)
{
    initFromDeck("DIFFUSE\n", coefficients);
    FluidSystem::init();

    BOOST_CHECK(!FluidSystem::enableDiffusion());
    checkCoefficients(FluidSystem::gasPhaseIdx, {0.0, 0.0, 0.0});
}
