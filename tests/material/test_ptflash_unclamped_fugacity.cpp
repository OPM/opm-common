// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 SINTEF Digital, Mathematics and Cybernetics.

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
 * \brief CubicEOS clamps a fugacity coefficient to [1e-10, 1e10]. Carbon
 *        dioxide, methane and a C20 fraction at 178 bar and 245.5 K split into
 *        two phases, but the C20 coefficients of the feed and of the liquid
 *        lie below 1e-10. Clamped, the feed's C20 fugacity was overstated, the
 *        vapour-like stability trial could not grow, and the flash called the
 *        mixture single-phase. The flash now takes the coefficients without
 *        the clamp; fugacityCoefficient() keeps it.
 */
#include "config.h"

#define BOOST_TEST_MODULE PtFlashUnclampedFugacity
#include <boost/test/unit_test.hpp>

#include <opm/material/components/C1.hpp>
#include <opm/material/components/SimpleCO2.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <array>
#include <cmath>

namespace {

using Scalar = double;
constexpr int numComponents = 3;
using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, numComponents, false>;
using Evaluation = Opm::DenseAd::Evaluation<Scalar, numComponents + 1>;
using FluidState = Opm::CompositionalFluidState<Evaluation, FluidSystem>;
using PtFlash = Opm::PTFlash<Scalar, FluidSystem>;

// Carbon dioxide, methane and the C20 pseudo-component of the SPE5 fluid.
struct Fixture
{
    Fixture()
    {
        using CompParam = typename FluidSystem::ComponentParam;
        FluidSystem::init();
        FluidSystem::addComponent(CompParam{Opm::SimpleCO2<Scalar>::name(),
                                            Opm::SimpleCO2<Scalar>::molarMass(),
                                            Opm::SimpleCO2<Scalar>::criticalTemperature(),
                                            Opm::SimpleCO2<Scalar>::criticalPressure(),
                                            Opm::SimpleCO2<Scalar>::criticalVolume(),
                                            Opm::SimpleCO2<Scalar>::acentricFactor()});
        FluidSystem::addComponent(CompParam{Opm::C1<Scalar>::name(),
                                            Opm::C1<Scalar>::molarMass(),
                                            Opm::C1<Scalar>::criticalTemperature(),
                                            Opm::C1<Scalar>::criticalPressure(),
                                            Opm::C1<Scalar>::criticalVolume(),
                                            Opm::C1<Scalar>::acentricFactor()});
        FluidSystem::addComponent(CompParam{"C20", 0.282, 766.67, 1.1170e6, 1.3412, 0.85});
        // CO2-C1, CO2-C20, C1-C20 (lower triangle by rows)
        FluidSystem::setInteractionCoefficients({0.1, 0.1, 0.05});
    }
};

constexpr std::array<Scalar, numComponents> feed {0.6, 0.2, 0.2};
constexpr Scalar pressure = 177.93103448275863e5;
constexpr Scalar temperature = 245.51724137931035;
constexpr Scalar flashTolerance = 1.e-8;

// A cold start, as at initialisation: Wilson ratios and no previous split.
// Pressure and the first two mole fractions carry derivatives.
FluidState makeColdState()
{
    FluidState fs;
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        fs.setPressure(phaseIdx, Evaluation::createVariable(pressure, 0));
    }
    fs.setTemperature(temperature);
    Evaluation last = 1.0;
    for (int compIdx = 0; compIdx < numComponents - 1; ++compIdx) {
        const auto z = Evaluation::createVariable(feed[compIdx], compIdx + 1);
        fs.setMoleFraction(compIdx, z);
        last -= z;
    }
    fs.setMoleFraction(numComponents - 1, last);
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
    }
    fs.setLvalue(-1.0);
    return fs;
}

} // anonymous namespace

BOOST_GLOBAL_FIXTURE(Fixture);

BOOST_AUTO_TEST_CASE(ColdStartFindsTheSplitBelowTheClamp)
{
    {
        // The feed's C20 coefficient on its liquid root is at the clamp.
        Opm::CompositionalFluidState<Scalar, FluidSystem> fs;
        fs.setPressure(FluidSystem::oilPhaseIdx, pressure);
        fs.setTemperature(temperature);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            fs.setMoleFraction(FluidSystem::oilPhaseIdx, compIdx, feed[compIdx]);
        }
        typename FluidSystem::template ParameterCache<Scalar> paramCache(/*eosRegionIdx=*/0);
        paramCache.updatePhase(fs, FluidSystem::oilPhaseIdx);
        BOOST_REQUIRE_EQUAL(
            FluidSystem::fugacityCoefficient(fs, paramCache, FluidSystem::oilPhaseIdx, 2), 1e-10);
    }

    for (const auto method : {Opm::PTFlashMethod::Ssi, Opm::PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            auto fs = makeColdState();
            bool singlePhase = true;
            BOOST_REQUIRE_NO_THROW(singlePhase = PtFlash::solve(fs, method, flashTolerance));
            BOOST_REQUIRE(!singlePhase);
            const Scalar L = Opm::getValue(fs.L());
            BOOST_CHECK(L > 0.0 && L < 1.0);

            // The split is in equilibrium for the coefficients without the clamp.
            typename FluidSystem::template ParameterCache<Evaluation> paramCache(
                /*eosRegionIdx=*/0);
            paramCache.updatePhase(fs, FluidSystem::oilPhaseIdx);
            paramCache.updatePhase(fs, FluidSystem::gasPhaseIdx);
            for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
                BOOST_TEST_CONTEXT("component " << compIdx)
                {
                    const Scalar x
                        = Opm::getValue(fs.moleFraction(FluidSystem::oilPhaseIdx, compIdx));
                    const Scalar y
                        = Opm::getValue(fs.moleFraction(FluidSystem::gasPhaseIdx, compIdx));
                    BOOST_CHECK_SMALL(L * x + (1.0 - L) * y - feed[compIdx], 1e-10);

                    const Scalar lnPhiL = Opm::getValue(FluidSystem::logFugacityCoefficient(
                        fs, paramCache, FluidSystem::oilPhaseIdx, compIdx));
                    const Scalar lnPhiV = Opm::getValue(FluidSystem::logFugacityCoefficient(
                        fs, paramCache, FluidSystem::gasPhaseIdx, compIdx));
                    BOOST_CHECK_SMALL(std::log(x / y) + lnPhiL - lnPhiV, 1e-6);
                }
            }
            BOOST_CHECK_LT(Opm::getValue(FluidSystem::logFugacityCoefficient(
                               fs, paramCache, FluidSystem::oilPhaseIdx, 2)),
                           std::log(1e-10));
        }
    }
}

// logFugacityCoefficient() is the logarithm of fugacityCoefficient(), volume
// shift included, and goes on below the clamp, where fugacityCoefficient()
// stops.
BOOST_AUTO_TEST_CASE(LogFugacityCoefficientIsTheCoefficientBeforeItsClamp)
{
    using ShiftedFluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 2, false>;
    using ShiftedEvaluation = Opm::DenseAd::Evaluation<Scalar, 2>;
    using CompParam = typename ShiftedFluidSystem::ComponentParam;
    ShiftedFluidSystem::init();
    ShiftedFluidSystem::addComponent(CompParam{Opm::C1<Scalar>::name(),
                                               Opm::C1<Scalar>::molarMass(),
                                               Opm::C1<Scalar>::criticalTemperature(),
                                               Opm::C1<Scalar>::criticalPressure(),
                                               Opm::C1<Scalar>::criticalVolume(),
                                               Opm::C1<Scalar>::acentricFactor(),
                                               -0.1595});
    ShiftedFluidSystem::addComponent(CompParam{"C20", 0.282, 766.67, 1.1170e6, 1.3412, 0.85, 0.1});
    ShiftedFluidSystem::setInteractionCoefficients({0.05});

    // Pressure and the methane fraction carry derivatives.
    Opm::CompositionalFluidState<ShiftedEvaluation, ShiftedFluidSystem> fs;
    const std::array<unsigned, 2> phases {ShiftedFluidSystem::oilPhaseIdx,
                                          ShiftedFluidSystem::gasPhaseIdx};
    for (const unsigned phaseIdx : phases) {
        fs.setPressure(phaseIdx, ShiftedEvaluation::createVariable(pressure, 0));
        const auto methane = ShiftedEvaluation::createVariable(0.5, 1);
        fs.setMoleFraction(phaseIdx, 0, methane);
        fs.setMoleFraction(phaseIdx, 1, 1.0 - methane);
    }
    fs.setTemperature(temperature);

    typename ShiftedFluidSystem::template ParameterCache<ShiftedEvaluation> paramCache(
        /*eosRegionIdx=*/0);
    for (const unsigned phaseIdx : phases) {
        paramCache.updatePhase(fs, phaseIdx);
        for (unsigned compIdx = 0; compIdx < 2; ++compIdx) {
            BOOST_TEST_CONTEXT("phase " << phaseIdx << ", component " << compIdx)
            {
                const auto phi
                    = ShiftedFluidSystem::fugacityCoefficient(fs, paramCache, phaseIdx, compIdx);
                const auto lnPhi
                    = ShiftedFluidSystem::logFugacityCoefficient(fs, paramCache, phaseIdx, compIdx);
                if (compIdx == 0) {
                    BOOST_CHECK_SMALL(Opm::getValue(lnPhi - Opm::log(phi)), 1e-12);
                    for (int varIdx = 0; varIdx < ShiftedEvaluation::numVars; ++varIdx) {
                        BOOST_CHECK_SMALL(lnPhi.derivative(varIdx)
                                              - phi.derivative(varIdx) / Opm::getValue(phi),
                                          1e-12 * (1.0 + std::abs(lnPhi.derivative(varIdx))));
                    }
                }
                else {
                    // Below the clamp the coefficient no longer follows the composition.
                    BOOST_CHECK_LT(Opm::getValue(lnPhi), Opm::getValue(Opm::log(phi)) - 1.0);
                    BOOST_CHECK_SMALL(phi.derivative(1), 1e-30);
                    BOOST_CHECK_NE(lnPhi.derivative(1), 0.0);
                }
            }
        }
    }
}
