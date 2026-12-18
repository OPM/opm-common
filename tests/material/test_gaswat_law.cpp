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
 * \brief GasWatLaw with the material law of a GASWAT deck: the
 *        aqueous liquid phase takes the water relative permeability of WSF,
 *        and the gas the gas relative permeability and the gas-water
 *        capillary pressure of GSF.
 */
#include "config.h"

#define BOOST_TEST_MODULE GasWatLaw
#include <boost/test/unit_test.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/fluidmatrixinteractions/EclMaterialLawManager.hpp>
#include <opm/material/fluidmatrixinteractions/GasWatLaw.hpp>
#include <opm/material/fluidmatrixinteractions/MaterialTraits.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidstates/SimpleModularFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace {

using FluidSystem = Opm::GenericOilGasWaterFluidSystem<double, 3, /*enableWater=*/false>;

// The phase layout of the material law of the compositional simulator.
using MaterialTraits = Opm::ThreePhaseMaterialTraits<double,
                                                     /*wettingPhaseIdx=*/FluidSystem::waterPhaseIdx,
                                                     /*nonWettingPhaseIdx=*/FluidSystem::oilPhaseIdx,
                                                     /*gasPhaseIdx=*/FluidSystem::gasPhaseIdx,
                                                     /*enableHysteresis=*/true,
                                                     /*enableEndpointScaling=*/true>;
using MaterialLawManager = Opm::EclMaterialLaw::Manager<MaterialTraits>;
using MaterialLaw = MaterialLawManager::MaterialLaw;
using AqueousLaw = Opm::GasWatLaw<MaterialLaw, FluidSystem::oilPhaseIdx,
                                   FluidSystem::gasPhaseIdx>;

// Saturations in the phase layout of the material law.
using LawFluidState = Opm::SimpleModularFluidState<double, MaterialLaw::numPhases, 1, void,
                                                   false, false, false, false, true,
                                                   false, false, false>;

constexpr double tolerance = 1.e-10; // percent

const std::string deckString = R"(
RUNSPEC
METRIC
GASWAT
TABDIMS
/
DIMENS
 1 1 1 /
COMPS
 3 /
GRID
DXV
 1 /
DYV
 1 /
DZV
 1 /
TOPS
 1000 /
PERMX
 100 /
PERMY
 100 /
PERMZ
 100 /
PORO
 0.2 /
PROPS
CNAMES
 C1 CO2 H2O /
TCRIT
 190.56 304.13 647.1 /
PCRIT
 45.99 73.77 220.64 /
VCRIT
 0.0986 0.0940 0.0559 /
MW
 16.043 44.010 18.015 /
ACF
 0.0115 0.2236 0.3449 /
BIC
 0.1 0.4850 0.1896 /
WSF
-- Sw   krw
   0.2  0.0
   0.6  0.3
   1.0  1.0 /
GSF
-- Sg   krg   Pcgw
   0.0  0.0   0.0
   0.4  0.3   0.1
   0.8  1.0   0.2 /
)";

// Piecewise linear interpolation in a table, constant outside it.
double interpolate(const std::vector<std::array<double, 2>>& table, const double x)
{
    if (x <= table.front()[0]) {
        return table.front()[1];
    }
    for (std::size_t i = 1; i < table.size(); ++i) {
        if (x <= table[i][0]) {
            const auto& [x0, y0] = table[i - 1];
            const auto& [x1, y1] = table[i];
            return y0 + (y1 - y0) * (x - x0) / (x1 - x0);
        }
    }
    return table.back()[1];
}

const std::vector<std::array<double, 2>> wsf {{0.2, 0.0}, {0.6, 0.3}, {1.0, 1.0}};
const std::vector<std::array<double, 2>> gsf {{0.0, 0.0}, {0.4, 0.3}, {0.8, 1.0}};
const std::vector<std::array<double, 2>> pcgw {{0.0, 0.0}, {0.4, 0.1e5}, {0.8, 0.2e5}}; // Pa

struct Fixture
{
    Fixture()
        : eclState(Opm::Parser{}.parseString(deckString))
    {
        const auto lookup = [](const Opm::FieldPropsManager& fieldProps,
                               const std::string& name,
                               const bool needsTranslation) {
            std::vector<int> values;
            for (const auto value : fieldProps.get_int(name)) {
                values.push_back(value - needsTranslation);
            }
            return values;
        };
        const auto identity = [](const unsigned elemIdx) { return elemIdx; };
        manager.initFromState(eclState);
        manager.initParamsForElements(eclState, 1, lookup, identity);
    }

    Opm::EclipseState eclState;
    MaterialLawManager manager;
};

} // namespace

BOOST_FIXTURE_TEST_CASE(AqueousPhaseTakesWaterRelativePermeability, Fixture)
{
    const auto& params = manager.materialLawParams(0);
    for (const double aqueous : {0.1, 0.2, 0.4, 0.6, 0.75, 0.9, 1.0}) {
        BOOST_TEST_CONTEXT("aqueous saturation " << aqueous)
        {
            Opm::CompositionalFluidState<double, FluidSystem> fs;
            fs.setSaturation(FluidSystem::oilPhaseIdx, aqueous);
            fs.setSaturation(FluidSystem::gasPhaseIdx, 1.0 - aqueous);

            std::array<double, FluidSystem::numPhases> kr {};
            AqueousLaw::relativePermeabilities(kr, params, fs);

            BOOST_CHECK_CLOSE(kr[FluidSystem::oilPhaseIdx] + 1.0,
                              interpolate(wsf, aqueous) + 1.0, tolerance);
            BOOST_CHECK_CLOSE(kr[FluidSystem::gasPhaseIdx] + 1.0,
                              interpolate(gsf, 1.0 - aqueous) + 1.0, tolerance);

            // The same as the material law with the aqueous saturation as water.
            LawFluidState saturations;
            saturations.setSaturation(MaterialLaw::wettingPhaseIdx, aqueous);
            saturations.setSaturation(MaterialLaw::nonWettingPhaseIdx, 0.0);
            saturations.setSaturation(MaterialLaw::gasPhaseIdx, 1.0 - aqueous);
            std::array<double, MaterialLaw::numPhases> direct {};
            MaterialLaw::relativePermeabilities(direct, params, saturations);
            BOOST_CHECK_EQUAL(kr[FluidSystem::oilPhaseIdx], direct[MaterialLaw::wettingPhaseIdx]);
            BOOST_CHECK_EQUAL(kr[FluidSystem::gasPhaseIdx], direct[MaterialLaw::gasPhaseIdx]);
        }
    }
}

BOOST_FIXTURE_TEST_CASE(DerivativesFollowTheAqueousSaturation, Fixture)
{
    using Evaluation = Opm::DenseAd::Evaluation<double, 1>;
    const auto& params = manager.materialLawParams(0);

    // At Sw = 0.75 and Sg = 0.25, inside a segment of each table,
    // d krw / d Sw = 0.7 / 0.4 and d krg / d Sw = -d krg / d Sg = -0.3 / 0.4.
    const Evaluation aqueous = Evaluation::createVariable(0.75, 0);
    Opm::CompositionalFluidState<Evaluation, FluidSystem> fs;
    fs.setSaturation(FluidSystem::oilPhaseIdx, aqueous);
    fs.setSaturation(FluidSystem::gasPhaseIdx, 1.0 - aqueous);

    std::array<Evaluation, FluidSystem::numPhases> kr {};
    AqueousLaw::relativePermeabilities(kr, params, fs);
    BOOST_CHECK_CLOSE(kr[FluidSystem::oilPhaseIdx].derivative(0), 0.7 / 0.4, tolerance);
    BOOST_CHECK_CLOSE(kr[FluidSystem::gasPhaseIdx].derivative(0), -0.3 / 0.4, tolerance);
}

BOOST_FIXTURE_TEST_CASE(GasTakesGasWaterCapillaryPressure, Fixture)
{
    const auto& params = manager.materialLawParams(0);
    for (const double aqueous : {0.2, 0.4, 0.6, 0.75, 1.0}) {
        BOOST_TEST_CONTEXT("aqueous saturation " << aqueous)
        {
            Opm::CompositionalFluidState<double, FluidSystem> fs;
            fs.setSaturation(FluidSystem::oilPhaseIdx, aqueous);
            fs.setSaturation(FluidSystem::gasPhaseIdx, 1.0 - aqueous);

            std::array<double, FluidSystem::numPhases> pc {};
            AqueousLaw::capillaryPressures(pc, params, fs);
            BOOST_CHECK_EQUAL(pc[FluidSystem::oilPhaseIdx], 0.0);
            BOOST_CHECK_CLOSE(pc[FluidSystem::gasPhaseIdx] + 1.0,
                              interpolate(pcgw, 1.0 - aqueous) + 1.0, tolerance);
        }
    }
}
