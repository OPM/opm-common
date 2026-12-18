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
 * \brief The derivatives that PTFlash::solve() gives a two-phase split,
 *        against fourth-order central differences of the scalar flash.
 *
 *        The oil and gas pressures are separate inputs: a capillary pressure
 *        makes their values differ, and their derivatives need not agree.
 *        Each pressure is checked on its own and with both moving together,
 *        at equal phase pressures and with the gas pressure above the oil
 *        pressure. The temperature and the overall composition are checked
 *        too. Each check runs for a split that is mostly vapour and for one
 *        that is mostly liquid.
 */
#include "config.h"

#define BOOST_TEST_MODULE PtFlashPressureDerivatives
#include <boost/test/unit_test.hpp>

#include <opm/material/components/C1.hpp>
#include <opm/material/components/C10.hpp>
#include <opm/material/components/SimpleCO2.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace {

using Scalar = double;
using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 3, false>;
using PTFlashMethod = Opm::PTFlashMethod;
using IsothermalFlash = Opm::PTFlash<Scalar, FluidSystem>;
using ThermalFlash = Opm::PTFlash<Scalar, FluidSystem, true>;

constexpr int numComponents = FluidSystem::numComponents;
constexpr auto oilPhaseIdx = FluidSystem::oilPhaseIdx;
constexpr auto gasPhaseIdx = FluidSystem::gasPhaseIdx;
constexpr std::array<std::string_view, 2 * numComponents + 1> unknownNames{
    "x0", "x1", "x2", "y0", "y1", "y2", "L"};
using Unknowns = std::array<Scalar, unknownNames.size()>;
constexpr Scalar flashTolerance = 1e-10;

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
    }
};

using Composition = std::array<Scalar, numComponents>;

// A CO2, methane and decane mixture well inside its two-phase region.
struct Feed
{
    std::string_view name;
    Composition z;
    bool mostlyLiquid;
};

constexpr std::array feeds{
    Feed{"mostly vapour", {0.76524, 0.16825, 0.06651}, false},
    Feed{"mostly liquid", {0.63175, 0.16825, 0.20000}, true},
};

constexpr Scalar baseTemperature = 394.46;
constexpr Scalar baseOilPressure = 135.42e5;

// A change of the oil pressure, the gas pressure, the temperature and the
// overall composition, and the step of its central difference: large against
// the flash tolerance, and still small for the truncation error of a
// fourth-order difference.
struct Direction
{
    std::string_view name;
    Scalar oilPressure;
    Scalar gasPressure;
    Scalar temperature;
    Scalar step;
    Composition composition{};
};

// Equilibrium ratios and liquid fraction of a split.
struct Split
{
    std::array<Scalar, numComponents> K;
    Scalar L;
};

// A state that starts from a previous split, as in the next time step, so the
// flash solves the split at the phase pressures without a stability test.
template <class Value, class FluidState = Opm::CompositionalFluidState<Value, FluidSystem>>
FluidState makeState(const Value& oilPressure,
                     const Value& gasPressure,
                     const Value& temperature,
                     const std::array<Value, numComponents>& composition,
                     const Split& start)
{
    FluidState fs;
    fs.setPressure(oilPhaseIdx, oilPressure);
    fs.setPressure(gasPhaseIdx, gasPressure);
    fs.setTemperature(temperature);
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setMoleFraction(compIdx, composition[compIdx]);
        fs.setKvalue(compIdx, start.K[compIdx]);
    }
    fs.setLvalue(start.L);
    return fs;
}

// The split at equal phase pressures, from a cold start.
Split equalPressureSplit(const Feed& feed)
{
    Opm::CompositionalFluidState<Scalar, FluidSystem> fs;
    for (const auto phaseIdx : {oilPhaseIdx, gasPhaseIdx}) {
        fs.setPressure(phaseIdx, baseOilPressure);
    }
    fs.setTemperature(baseTemperature);
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setMoleFraction(compIdx, feed.z[compIdx]);
    }
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
    }
    fs.setLvalue(-1.0);
    BOOST_REQUIRE(!IsothermalFlash::flash_solve_scalar(
        fs, PTFlashMethod::SsiNewton, flashTolerance));
    Split split{};
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        split.K[compIdx]
            = fs.moleFraction(gasPhaseIdx, compIdx) / fs.moleFraction(oilPhaseIdx, compIdx);
    }
    split.L = fs.L();
    BOOST_REQUIRE_EQUAL(split.L > 0.5, feed.mostlyLiquid);
    return split;
}

// x, y and L of the scalar flash, moved by a multiple of a direction.
template <class Flash>
Unknowns scalarFlash(const Feed& feed,
                     const Scalar gasPressure,
                     const PTFlashMethod method,
                     const Split& start,
                     const Direction& direction,
                     const Scalar step)
{
    Composition composition;
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        composition[compIdx] = feed.z[compIdx] + step * direction.composition[compIdx];
    }
    auto fs = makeState<Scalar>(baseOilPressure + step * direction.oilPressure,
                                gasPressure + step * direction.gasPressure,
                                baseTemperature + step * direction.temperature,
                                composition,
                                start);
    BOOST_REQUIRE(!Flash::flash_solve_scalar(fs, method, flashTolerance));
    Unknowns unknowns{};
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        unknowns[compIdx] = fs.moleFraction(oilPhaseIdx, compIdx);
        unknowns[compIdx + numComponents] = fs.moleFraction(gasPhaseIdx, compIdx);
    }
    unknowns.back() = fs.L();
    return unknowns;
}

// solve() with one derivative per direction, against a central difference
// along each direction.
template <class Flash, std::size_t numDirections>
void checkDerivatives(const Feed& feed,
                      const Scalar gasPressure,
                      const PTFlashMethod method,
                      const std::array<Direction, numDirections>& directions)
{
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, numDirections>;
    const Split start = equalPressureSplit(feed);
    Evaluation oilPressure = baseOilPressure;
    Evaluation phaseGasPressure = gasPressure;
    Evaluation temperature = baseTemperature;
    std::array<Evaluation, numComponents> composition;
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        composition[compIdx] = feed.z[compIdx];
    }
    for (std::size_t dirIdx = 0; dirIdx < numDirections; ++dirIdx) {
        oilPressure.setDerivative(dirIdx, directions[dirIdx].oilPressure);
        phaseGasPressure.setDerivative(dirIdx, directions[dirIdx].gasPressure);
        temperature.setDerivative(dirIdx, directions[dirIdx].temperature);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            composition[compIdx].setDerivative(dirIdx, directions[dirIdx].composition[compIdx]);
        }
    }
    auto fs = makeState(oilPressure, phaseGasPressure, temperature, composition, start);
    BOOST_REQUIRE(!Flash::solve(fs, method, flashTolerance));
    std::array<Evaluation, unknownNames.size()> unknowns;
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        unknowns[compIdx] = fs.moleFraction(oilPhaseIdx, compIdx);
        unknowns[compIdx + numComponents] = fs.moleFraction(gasPhaseIdx, compIdx);
    }
    unknowns.back() = fs.L();

    for (std::size_t dirIdx = 0; dirIdx < numDirections; ++dirIdx) {
        const auto& direction = directions[dirIdx];
        const auto flashAt = [&](const Scalar steps) {
            return scalarFlash<Flash>(feed, gasPressure, method, start, direction,
                                      steps * direction.step);
        };
        const auto plus = flashAt(1);
        const auto minus = flashAt(-1);
        const auto plus2 = flashAt(2);
        const auto minus2 = flashAt(-2);
        Unknowns difference{};
        for (std::size_t idx = 0; idx < difference.size(); ++idx) {
            difference[idx] = (8 * (plus[idx] - minus[idx]) - (plus2[idx] - minus2[idx]))
                / (12 * direction.step);
        }
        const Scalar scale
            = std::abs(std::ranges::max(difference, {}, [](const Scalar d) { return std::abs(d); }));
        // A near-zero derivative is only resolved to the flash tolerance, so the
        // bound is relative to the largest one. The differences agree to a few
        // parts in ten million of it.
        for (std::size_t idx = 0; idx < difference.size(); ++idx) {
            BOOST_TEST_CONTEXT("d" << unknownNames[idx] << " along " << direction.name)
            {
                BOOST_CHECK_SMALL(unknowns[idx].derivative(dirIdx) - difference[idx],
                                  2e-6 * scale);
            }
        }
    }
}

// ssi+newton ends with a Newton solve, whose Jacobian the derivative pass
// reuses; ssi leaves the derivative pass to assemble it.
constexpr std::array methods{PTFlashMethod::Ssi, PTFlashMethod::SsiNewton};

// A fluid state that sets the mole fractions of a phase one at a time only.
template <class Value>
struct OneByOneFluidState : Opm::CompositionalFluidState<Value, FluidSystem>
{
    template <class Container>
    void setMoleFractions(unsigned, const Container&) = delete;
};

// These adapters inherit the batch operations but customize only the
// per-component operations that the flash must still use.
constexpr unsigned methaneIdx = 1;

struct CorrectedFluidSystem : FluidSystem
{
    template <class State, class Eval>
    static auto fugacityCoefficient(const State& fs,
                                    const ParameterCache<Eval>& cache,
                                    unsigned phaseIdx,
                                    unsigned compIdx)
    {
        const auto phi = FluidSystem::fugacityCoefficient(fs, cache, phaseIdx, compIdx);
        return phaseIdx == gasPhaseIdx && compIdx == methaneIdx ? 1.05 * phi : phi;
    }
};

template <class Value>
struct TrackingFluidState : Opm::CompositionalFluidState<Value, FluidSystem>
{
    using Base = Opm::CompositionalFluidState<Value, FluidSystem>;
    using Base::setMoleFraction;

    void setMoleFraction(unsigned phaseIdx, unsigned compIdx, const Value& value)
    {
        Base::setMoleFraction(phaseIdx, compIdx, value);
        if (phaseIdx == gasPhaseIdx && compIdx == methaneIdx) {
            gasMethane = value;
        }
    }

    Value gasMethane = 0.0;
};

} // anonymous namespace

BOOST_GLOBAL_FIXTURE(Fixture);

// Each phase pressure on its own, and both together as when the phases share
// one pressure.
BOOST_AUTO_TEST_CASE(PressureDerivativesMatchCentralDifferences)
{
    constexpr std::array directions{
        Direction{"oil pressure", 1.0, 0.0, 0.0, 3e3},
        Direction{"gas pressure", 0.0, 1.0, 0.0, 3e3},
        Direction{"both pressures", 1.0, 1.0, 0.0, 3e3},
    };
    for (const auto& feed : feeds) {
        for (const Scalar capillaryPressure : {0.0, 1e5, 5e5}) {
            for (const auto method : methods) {
                BOOST_TEST_CONTEXT(feed.name << ", method " << method << ", gas pressure "
                                             << capillaryPressure << " Pa above the oil pressure")
                {
                    checkDerivatives<IsothermalFlash>(
                        feed, baseOilPressure + capillaryPressure, method, directions);
                }
            }
        }
    }
}

// The thermal flash has the temperature as a state variable after the pressures.
BOOST_AUTO_TEST_CASE(ThermalDerivativesMatchCentralDifferences)
{
    constexpr std::array directions{
        Direction{"oil pressure", 1.0, 0.0, 0.0, 3e3},
        Direction{"gas pressure", 0.0, 1.0, 0.0, 3e3},
        Direction{"temperature", 0.0, 0.0, 1.0, 1e-1},
    };
    for (const auto& feed : feeds) {
        for (const auto method : methods) {
            BOOST_TEST_CONTEXT(feed.name << ", method " << method)
            {
                checkDerivatives<ThermalFlash>(feed, baseOilPressure + 1e5, method, directions);
            }
        }
    }
}

// The overall composition follows the pressures, and the temperature in the
// thermal flash.
BOOST_AUTO_TEST_CASE(CompositionDerivativesMatchCentralDifferences)
{
    constexpr std::array directions{
        Direction{"CO2 against decane", 0.0, 0.0, 0.0, 1e-3, {1.0, 0.0, -1.0}},
        Direction{"methane against decane", 0.0, 0.0, 0.0, 1e-3, {0.0, 1.0, -1.0}},
    };
    for (const auto& feed : feeds) {
        for (const auto method : methods) {
            BOOST_TEST_CONTEXT(feed.name << ", method " << method)
            {
                checkDerivatives<IsothermalFlash>(feed, baseOilPressure + 1e5, method, directions);
                checkDerivatives<ThermalFlash>(feed, baseOilPressure + 1e5, method, directions);
            }
        }
    }
}

// A fluid state without setMoleFractions() gets the same values and derivatives.
BOOST_AUTO_TEST_CASE(FluidStateWithoutSetMoleFractions)
{
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, 1>;
    for (const auto& feed : feeds) {
        BOOST_TEST_CONTEXT(feed.name)
        {
            const Split start = equalPressureSplit(feed);
            const auto pressure = Evaluation::createVariable(baseOilPressure, 0);
            const Evaluation temperature = baseTemperature;
            std::array<Evaluation, numComponents> composition;
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                composition[compIdx] = feed.z[compIdx];
            }
            auto fs = makeState(pressure, pressure, temperature, composition, start);
            auto oneByOne = makeState<Evaluation, OneByOneFluidState<Evaluation>>(
                pressure, pressure, temperature, composition, start);
            BOOST_REQUIRE(!IsothermalFlash::solve(fs, PTFlashMethod::SsiNewton, flashTolerance));
            BOOST_REQUIRE(
                !IsothermalFlash::solve(oneByOne, PTFlashMethod::SsiNewton, flashTolerance));
            for (const auto phaseIdx : {oilPhaseIdx, gasPhaseIdx}) {
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    const auto& expected = fs.moleFraction(phaseIdx, compIdx);
                    const auto& actual = oneByOne.moleFraction(phaseIdx, compIdx);
                    BOOST_CHECK_EQUAL(actual.value(), expected.value());
                    BOOST_CHECK_EQUAL(actual.derivative(0), expected.derivative(0));

                    // massFraction() also uses the cached sum and average molar mass.
                    const auto mass = fs.massFraction(phaseIdx, compIdx);
                    const auto reference = oneByOne.massFraction(phaseIdx, compIdx);
                    BOOST_CHECK_EQUAL(mass.value(), reference.value());
                    BOOST_CHECK_EQUAL(mass.derivative(0), reference.derivative(0));
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(DerivedFluidSystemUsesCorrectedFugacity)
{
    using Flash = Opm::PTFlash<Scalar, CorrectedFluidSystem>;
    using State = Opm::CompositionalFluidState<Scalar, CorrectedFluidSystem>;
    const auto& feed = feeds.front();
    const auto start = equalPressureSplit(feed);
    for (const auto method : methods) {
        auto fs = makeState<Scalar, State>(
            baseOilPressure, baseOilPressure, baseTemperature, feed.z, start);
        BOOST_REQUIRE(!Flash::flash_solve_scalar(fs, method, flashTolerance));

        // Both the converged split and the returned coefficient must use the correction.
        CorrectedFluidSystem::ParameterCache<Scalar> cache(fs.eosRegionIndex());
        cache.updatePhase(fs, gasPhaseIdx);
        const auto phi = CorrectedFluidSystem::fugacityCoefficient(
            fs, cache, gasPhaseIdx, methaneIdx);
        BOOST_CHECK_EQUAL(fs.fugacityCoefficient(gasPhaseIdx, methaneIdx), phi);
        const auto gasFugacity = phi * fs.pressure(gasPhaseIdx)
            * fs.moleFraction(gasPhaseIdx, methaneIdx);
        BOOST_CHECK_SMALL(gasFugacity / fs.fugacity(oilPhaseIdx, methaneIdx) - 1.0,
                          flashTolerance);
    }
}

BOOST_AUTO_TEST_CASE(DerivedFluidStateUsesCustomSetter)
{
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, 1>;
    const auto& feed = feeds.front();
    const auto pressure = Evaluation::createVariable(baseOilPressure, 0);
    std::array<Evaluation, numComponents> composition;
    std::copy(feed.z.begin(), feed.z.end(), composition.begin());
    auto fs = makeState<Evaluation, TrackingFluidState<Evaluation>>(
        pressure, pressure, baseTemperature, composition, equalPressureSplit(feed));
    BOOST_REQUIRE(!IsothermalFlash::solve(fs, PTFlashMethod::SsiNewton, flashTolerance));
    const auto& methane = fs.moleFraction(gasPhaseIdx, methaneIdx);
    BOOST_CHECK_EQUAL(fs.gasMethane.value(), methane.value());
    BOOST_CHECK_EQUAL(fs.gasMethane.derivative(0), methane.derivative(0));
}

// The methane correction depends on the phase label. A cold start must
// find the same ordered split and preserve fugacity equality after any swap.
BOOST_AUTO_TEST_CASE(CorrectedMethaneColdAndWarmStarts)
{
    using Flash = Opm::PTFlash<Scalar, CorrectedFluidSystem>;
    using State = Opm::CompositionalFluidState<Scalar, CorrectedFluidSystem>;
    for (const auto& feed : feeds) {
        const auto start = equalPressureSplit(feed);
        for (const auto method : methods) {
            BOOST_TEST_CONTEXT(feed.name << ", method " << method)
            {
                auto warm = makeState<Scalar, State>(
                    baseOilPressure, baseOilPressure, baseTemperature, feed.z, start);
                auto cold = warm;
                cold.setLvalue(-1.0);
                for (int c = 0; c < numComponents; ++c) {
                    cold.setKvalue(c, cold.wilsonK_(c));
                }

                const bool warmSingle = Flash::flash_solve_scalar(warm, method, flashTolerance);
                const bool coldSingle = Flash::flash_solve_scalar(cold, method, flashTolerance);
                BOOST_CHECK(!warmSingle);
                BOOST_CHECK(!coldSingle);
                if (warmSingle || coldSingle) {
                    continue;
                }

                BOOST_CHECK_SMALL(cold.L() - warm.L(), 1.e-8);
                BOOST_CHECK_EQUAL(cold.L() > 0.5, feed.mostlyLiquid);
                for (const auto* state : {&cold, &warm}) {
                    const auto L = state->L();
                    BOOST_CHECK_GT(state->moleFraction(oilPhaseIdx, 2),
                                   state->moleFraction(gasPhaseIdx, 2));
                    for (int c = 0; c < numComponents; ++c) {
                        const auto x = state->moleFraction(oilPhaseIdx, c);
                        const auto y = state->moleFraction(gasPhaseIdx, c);
                        BOOST_CHECK_SMALL(L * x + (1.0 - L) * y - feed.z[c], flashTolerance);
                        const auto ratio = state->fugacity(oilPhaseIdx, c)
                            / state->fugacity(gasPhaseIdx, c);
                        BOOST_CHECK_SMALL(std::log(ratio), 2 * flashTolerance);
                    }
                }
            }
        }
    }
}

// At 180 bar both uncorrected trials are trivial. The gas-only correction
// makes the vapour reference unstable to a liquid trial. The opposite trial
// confirms the liquid endpoint, even though Li's temperature labels this
// feed as vapour when the correction is bypassed.
BOOST_AUTO_TEST_CASE(CorrectedMethaneSinglePhase)
{
    using Flash = Opm::PTFlash<Scalar, CorrectedFluidSystem>;
    using State = Opm::CompositionalFluidState<Scalar, CorrectedFluidSystem>;
    const auto& feed = feeds.front();
    constexpr Scalar pressure = 180.e5;
    auto state = makeState<Scalar, State>(pressure, pressure, baseTemperature,
                                         feed.z, Split{{}, -1.0});
    for (int c = 0; c < numComponents; ++c) {
        state.setKvalue(c, state.wilsonK_(c));
    }

    BOOST_REQUIRE(Flash::flash_solve_scalar(state, PTFlashMethod::SsiNewton, flashTolerance));
    BOOST_CHECK_EQUAL(state.L(), 1.0);
    for (int c = 0; c < numComponents; ++c) {
        BOOST_CHECK_EQUAL(state.moleFraction(oilPhaseIdx, c), feed.z[c]);
    }
}
