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
 * \brief A feed whose two stability trials reach the same stationary point
 *        must still split.
 *
 * A CO2-rich feed with C1 and C10 at 276 bar and 252 K splits into two
 * liquids, a CO2-rich one and one with 26 % C10 (tangent-plane distance
 * -0.043, checked independently from 400 trial compositions). Both stability
 * trials, the vapour-like and the liquid-like one, reach the same C10-rich
 * stationary point, so the ratios vapour trial over liquid trial are all one
 * and give the split no direction.
 *
 * A feed of one component has no direction either: both trials are the feed
 * itself. It is single phase, on the root of its cubic with the lower Gibbs
 * energy.
 *
 * From the start that coincident trials give, Newton can converge to
 * coincident phases, which solve its equations for any liquid fraction. The
 * hybrid method then finishes the split by successive substitution.
 */
#include "config.h"

#define BOOST_TEST_MODULE PtFlashCoincidentTrials
#include <boost/test/unit_test.hpp>

#include <opm/material/components/C1.hpp>
#include <opm/material/components/C10.hpp>
#include <opm/material/components/SimpleCO2.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <array>
#include <stdexcept>

using Scalar = double;
using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 3, false>;
constexpr int numComponents = FluidSystem::numComponents;

namespace {

template <class Component>
void registerComponent()
{
    using CompParam = typename FluidSystem::ComponentParam;
    FluidSystem::addComponent(CompParam{Component::name(),
                                        Component::molarMass(),
                                        Component::criticalTemperature(),
                                        Component::criticalPressure(),
                                        Component::criticalVolume(),
                                        Component::acentricFactor()});
}

struct Fixture
{
    Fixture()
    {
        FluidSystem::init();
        registerComponent<Opm::SimpleCO2<Scalar>>();
        registerComponent<Opm::C1<Scalar>>();
        registerComponent<Opm::C10<Scalar>>();
        // CO2-C1, CO2-C10, C1-C10
        FluidSystem::setInteractionCoefficients({0.1, 0.1, 0.0411});
    }
};

} // anonymous namespace

BOOST_GLOBAL_FIXTURE(Fixture);

BOOST_AUTO_TEST_CASE(CoincidentStabilityTrialsSplit)
{
    using ScalarFluidState = Opm::CompositionalFluidState<Scalar, FluidSystem>;
    using Flash = Opm::PTFlash<Scalar, FluidSystem>;
    constexpr std::array<Scalar, numComponents> z{0.888, 0.056, 0.056};

    // Plain Newton, without substitution first, does not converge from the
    // estimate of a single trial phase here.
    for (const auto method : {Opm::PTFlashMethod::Ssi, Opm::PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT(Opm::ptFlashMethodToString(method))
        {
            ScalarFluidState fs;
            fs.setPressure(FluidSystem::oilPhaseIdx, 276e5);
            fs.setPressure(FluidSystem::gasPhaseIdx, 276e5);
            fs.setTemperature(252.0);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fs.setMoleFraction(compIdx, z[compIdx]);
            }
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
            }
            fs.setLvalue(-1.0);

            bool single = true;
            BOOST_CHECK_NO_THROW(
                single = Flash::flash_solve_scalar(fs, method, 1e-8));
            BOOST_REQUIRE(!single);
            // the split of the independent check: the C10-rich liquid is the oil
            BOOST_CHECK_SMALL(fs.L() - 0.1674, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(FluidSystem::oilPhaseIdx, 0) - 0.6615, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(FluidSystem::oilPhaseIdx, 2) - 0.2611, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(FluidSystem::gasPhaseIdx, 0) - 0.9336, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(FluidSystem::gasPhaseIdx, 2) - 0.0147, 1e-3);
        }
    }
}

BOOST_AUTO_TEST_CASE(PureFeedIsSinglePhase)
{
    using ScalarFluidState = Opm::CompositionalFluidState<Scalar, FluidSystem>;
    using Flash = Opm::PTFlash<Scalar, FluidSystem>;
    // Pure CO2 below and above its saturation pressure (about 40 bar at
    // 278.15 K and 51 bar at 288.15 K for these parameters).
    struct State { Scalar pressure; Scalar temperature; Scalar L; };
    for (const auto& state : {State{35e5, 278.15, 0.0}, State{45e5, 288.15, 0.0}, State{100e5, 278.15, 1.0}}) {
        for (const auto method : {Opm::PTFlashMethod::Ssi, Opm::PTFlashMethod::SsiNewton}) {
            BOOST_TEST_CONTEXT(Opm::ptFlashMethodToString(method) << " at " << state.pressure
                               << " Pa and " << state.temperature << " K")
            {
                ScalarFluidState fs;
                fs.setPressure(FluidSystem::oilPhaseIdx, state.pressure);
                fs.setPressure(FluidSystem::gasPhaseIdx, state.pressure);
                fs.setTemperature(state.temperature);
                fs.setMoleFraction(0, 1.0);
                fs.setMoleFraction(1, 0.0);
                fs.setMoleFraction(2, 0.0);
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
                }
                fs.setLvalue(-1.0);

                bool single = false;
                BOOST_CHECK_NO_THROW(single = Flash::flash_solve_scalar(fs, method, 1e-8));
                BOOST_CHECK(single);
                BOOST_CHECK_EQUAL(fs.L(), state.L);
                BOOST_CHECK_EQUAL(fs.moleFraction(FluidSystem::oilPhaseIdx, 0), 1.0);
                BOOST_CHECK_EQUAL(fs.moleFraction(FluidSystem::gasPhaseIdx, 0), 1.0);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(NewtonRejectsCoincidentPhases)
{
    // Six components of a randomized flash test, a heavy pseudo-component,
    // H2S, C3, nC6, a C15 pseudo-component and water, at 277.5 bar and
    // 324.3 K. Both stability trials reach the same composition close to the
    // feed, and the split starts from the ratios of the feed to that trial,
    // 0.93 to 1.50. From there Newton converged to coincident phases, which
    // solve its equations for any liquid fraction. The interaction
    // coefficients and the state keep their full precision: rounded, Newton
    // takes another path.
    using SixFluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 6, false>;
    using SixFluidState = Opm::CompositionalFluidState<Scalar, SixFluidSystem>;
    using SixFlash = Opm::PTFlash<Scalar, SixFluidSystem>;
    using CompParam = typename SixFluidSystem::ComponentParam;
    SixFluidSystem::init();
    SixFluidSystem::addComponent(CompParam{"P3", 0.35, 820.0, 12.0e5, 1.168, 1.0});
    SixFluidSystem::addComponent(CompParam{"H2S", 0.03408, 373.53, 89.63e5, 0.09788, 0.0942});
    SixFluidSystem::addComponent(CompParam{"C3", 0.0441, 369.83, 42.48e5, 0.2009, 0.1523});
    SixFluidSystem::addComponent(CompParam{"NC6", 0.08618, 507.6, 30.25e5, 0.3696, 0.3013});
    SixFluidSystem::addComponent(CompParam{"P15", 0.206, 705.56, 13.79e5, 1.0423, 0.65});
    SixFluidSystem::addComponent(CompParam{"H2O", 0.01802, 647.096, 220.64e5, 0.05595, 0.344});
    SixFluidSystem::setInteractionCoefficients({0.1817411184530492, 0.004154729706272143, 0.03587592041339121,
                                                0.048261632100494105, 0.0843731889655779, 0.0,
                                                0.17590726248897734, 0.0, 0.19453701564692927,
                                                0.18468159967301503, 0.11315965609055584, 0.03195989190716122,
                                                0.043539792382382994, 0.17376409639415574, 0.008143506674208571});
    constexpr std::array<Scalar, 6> z{0.30183482612865953, 0.004951011249840469, 0.4190854627058628,
                                      0.1091940468918761, 0.06700972938519172, 0.09792492363856943};

    for (const auto method : {Opm::PTFlashMethod::Ssi, Opm::PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT(Opm::ptFlashMethodToString(method))
        {
            SixFluidState fs;
            fs.setPressure(SixFluidSystem::oilPhaseIdx, 27748584.286395606);
            fs.setPressure(SixFluidSystem::gasPhaseIdx, 27748584.286395606);
            fs.setTemperature(324.2783309960681);
            for (int compIdx = 0; compIdx < 6; ++compIdx) {
                fs.setMoleFraction(compIdx, z[compIdx]);
            }
            for (int compIdx = 0; compIdx < 6; ++compIdx) {
                fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
            }
            fs.setLvalue(-1.0);

            bool single = true;
            BOOST_CHECK_NO_THROW(single = SixFlash::flash_solve_scalar(fs, method, 1e-8));
            BOOST_REQUIRE(!single);
            // the split of an independent flash; the phase with 69 % of the C15
            // pseudo-component has the lower Li pseudo-critical temperature
            BOOST_CHECK_SMALL(fs.L() - 0.9058, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(SixFluidSystem::oilPhaseIdx, 0) - 0.3332, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(SixFluidSystem::oilPhaseIdx, 2) - 0.4479, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(SixFluidSystem::gasPhaseIdx, 2) - 0.1418, 1e-3);
            BOOST_CHECK_SMALL(fs.moleFraction(SixFluidSystem::gasPhaseIdx, 4) - 0.6866, 1e-3);
            for (int compIdx = 0; compIdx < 6; ++compIdx) {
                BOOST_TEST_CONTEXT("component " << compIdx)
                {
                    const Scalar x = fs.moleFraction(SixFluidSystem::oilPhaseIdx, compIdx);
                    const Scalar y = fs.moleFraction(SixFluidSystem::gasPhaseIdx, compIdx);
                    BOOST_CHECK_SMALL(fs.L() * x + (1.0 - fs.L()) * y - z[compIdx], 1e-10);
                    BOOST_CHECK_SMALL(x * fs.fugacityCoefficient(SixFluidSystem::oilPhaseIdx, compIdx)
                                          / (y * fs.fugacityCoefficient(SixFluidSystem::gasPhaseIdx, compIdx))
                                          - 1.0,
                                      1e-8);
                }
            }
        }
    }
}
