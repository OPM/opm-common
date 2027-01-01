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
 * \brief Regression test for Newton converging to a non-physical trivial root.
 *
 * At \f$x = y\f$ the component balance \f$z - L x - (1 - L) y\f$ no longer
 * depends on \f$L\f$, so the Newton Jacobian is singular in that direction and
 * round-off can produce a small residual at an unbounded, non-physical value of
 * \f$L\f$. Newton can therefore report convergence instead of signaling failure.
 *
 * The state recorded here is a near-pure CO2 cell taken from the
 * co2_ptflash_ecfv model test. Before the guard was added, Newton returned
 * \f$L = -2.5\cdot10^{16}\f$ and a mole fraction of \f$-0.78\f$, causing a
 * non-finite mobility. Successive substitution instead converges to coincident
 * phases with an indeterminate phase fraction. The flash must reject Newton's
 * result and reclassify the coincident state through stability analysis.
 */
#include "config.h"

#define BOOST_TEST_MODULE PtFlashTrivialRoot
#include <boost/test/unit_test.hpp>

#include <opm/material/components/C1.hpp>
#include <opm/material/components/C10.hpp>
#include <opm/material/components/SimpleCO2.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>

#include <dune/common/fvector.hh>

#include <array>
#include <cmath>
#include <limits>
#include <string_view>

using Scalar = double;
using EOSType = Opm::CompositionalConfig::EOSType;
using PTFlashMethod = Opm::PTFlashMethod;
using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 3, false>;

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

// The component parameters are static, so they are registered once per process.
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

} // anonymous namespace

BOOST_GLOBAL_FIXTURE(Fixture);

namespace {

constexpr int numComponents = FluidSystem::numComponents;
using Evaluation = Opm::DenseAd::Evaluation<Scalar, numComponents + 1>;
using FluidState = Opm::CompositionalFluidState<Evaluation, FluidSystem>;
using PtFlash = Opm::PTFlash<Scalar, FluidSystem>;
using ScalarFluidState = Opm::CompositionalFluidState<Scalar, FluidSystem>;
using ScalarComponentVector = Dune::FieldVector<Scalar, numComponents>;

class ExposedPtFlash : public PtFlash
{
public:
    using PtFlash::flash_2ph;
    using PtFlash::flashScalar_;
    using PtFlash::jacobianState_;
    using PtFlash::phasesCoincide_;
};

constexpr Scalar flashTolerance = 1.e-8;

// The positive incoming liquid fraction marks this as a warm-started two-phase
// state, so the flash skips stability analysis and uses the stored K values.
FluidState makeRecordedState()
{
    constexpr Scalar pressure = 14981770.14236617;
    constexpr Scalar temperature = 423.25;
    constexpr Scalar z[numComponents] = {0.9900000005514261,
                                         0.009000003165640235,
                                         0.0009999962829336465};
    constexpr Scalar K[numComponents] = {6.260223748149762,
                                         12.126317087860864,
                                         0.0071260520516577735};

    FluidState fs;
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        fs.setPressure(phaseIdx, pressure);
    }
    fs.setTemperature(temperature);
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setMoleFraction(compIdx, z[compIdx]);
        fs.setKvalue(compIdx, K[compIdx]);
    }
    fs.setLvalue(0.2252754135811573);
    return fs;
}

FluidState makeDifferentiatedRecordedState()
{
    auto fs = makeRecordedState();
    const auto pressure = Opm::getValue(fs.pressure(0));
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        fs.setPressure(phaseIdx, Evaluation::createVariable(pressure, 0));
    }
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        const auto composition = Opm::getValue(fs.moleFraction(compIdx));
        fs.setMoleFraction(
            compIdx, Evaluation::createVariable(composition, compIdx + 1));
    }
    return fs;
}

FluidState makePhaseTransitionState(const Scalar pressure, const Scalar liquid_fraction)
{
    constexpr Scalar temperature = 350.0;
    constexpr Scalar z[numComponents] = {0.5, 0.3, 0.2};
    constexpr Scalar K[numComponents] = {2.0, 3.0, 0.05};

    FluidState fs;
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        fs.setPressure(phaseIdx, pressure);
    }
    fs.setTemperature(temperature);
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setMoleFraction(compIdx, z[compIdx]);
        fs.setKvalue(compIdx, K[compIdx]);
    }
    fs.setLvalue(liquid_fraction);
    return fs;
}

bool isMoleFractionLike(const Evaluation& value)
{
    const Scalar scalar_value = Opm::getValue(value);
    return std::isfinite(scalar_value) && scalar_value >= -flashTolerance
        && scalar_value <= 1. + flashTolerance;
}

} // anonymous namespace

// A warm start must reach the same phase classification as a cold stability test.
BOOST_AUTO_TEST_CASE(ColdAndWarmHybridClassifySinglePhase)
{
    auto cold = makeRecordedState();
    cold.setLvalue(-1.0);
    BOOST_REQUIRE(PtFlash::solve(cold, PTFlashMethod::SsiNewton, flashTolerance));

    auto warm = makeRecordedState();
    BOOST_REQUIRE(PtFlash::solve(warm, PTFlashMethod::SsiNewton, flashTolerance));

    BOOST_CHECK_SMALL(Opm::getValue(cold.L()), flashTolerance);
    BOOST_CHECK_SMALL(Opm::getValue(warm.L()), flashTolerance);
}

// Reclassification must avoid reconstructing the singular two-phase derivatives.
BOOST_AUTO_TEST_CASE(WarmHybridReturnsSinglePhaseDerivatives)
{
    auto fs = makeDifferentiatedRecordedState();
    BOOST_REQUIRE(PtFlash::solve(fs, PTFlashMethod::SsiNewton, flashTolerance));

    BOOST_CHECK(isMoleFractionLike(fs.L()));
    BOOST_CHECK_SMALL(Opm::getValue(fs.L()), flashTolerance);
    for (int derivativeIdx = 0; derivativeIdx < numComponents + 1; ++derivativeIdx) {
        BOOST_CHECK_SMALL(fs.L().derivative(derivativeIdx), flashTolerance);
    }
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            BOOST_CHECK(isMoleFractionLike(fs.moleFraction(phaseIdx, compIdx)));
            BOOST_CHECK_SMALL(
                Opm::getValue(fs.moleFraction(phaseIdx, compIdx)
                              - fs.moleFraction(compIdx)),
                flashTolerance);
        }
    }
}

// Both composition methods must reclassify the coincident SSI result.
BOOST_AUTO_TEST_CASE(WarmSsiAndHybridClassifySinglePhase)
{
    auto fs_ssi = makeRecordedState();
    BOOST_REQUIRE(PtFlash::solve(fs_ssi, PTFlashMethod::Ssi, flashTolerance));

    auto fs_hybrid = makeRecordedState();
    BOOST_REQUIRE(PtFlash::solve(fs_hybrid, PTFlashMethod::SsiNewton, flashTolerance));

    BOOST_CHECK_SMALL(std::abs(Opm::getValue(fs_hybrid.L()) - Opm::getValue(fs_ssi.L())),
                      flashTolerance);
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            BOOST_CHECK_SMALL(
                std::abs(Opm::getValue(fs_hybrid.moleFraction(phaseIdx, compIdx))
                         - Opm::getValue(fs_ssi.moleFraction(phaseIdx, compIdx))),
                flashTolerance);
        }
    }
}

// A rejected warm-started Newton split must be reclassified instead of escaping.
BOOST_AUTO_TEST_CASE(NewtonReassessesNonPhysicalRoot)
{
    auto fs = makeRecordedState();
    BOOST_REQUIRE(PtFlash::solve(fs, PTFlashMethod::Newton, flashTolerance));
    BOOST_CHECK_SMALL(Opm::getValue(fs.L()), flashTolerance);
}

// Invalid ratios from a diverged warm start must enter the existing stability
// recovery instead of escaping the flash.
BOOST_AUTO_TEST_CASE(NonFiniteRatiosTriggerStabilityRecovery)
{
    auto fs = makeRecordedState();
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setKvalue(compIdx, std::numeric_limits<Scalar>::infinity());
    }

    BOOST_REQUIRE(PtFlash::solve(fs, PTFlashMethod::SsiNewton, flashTolerance));
    BOOST_CHECK_SMALL(Opm::getValue(fs.L()), flashTolerance);
}

// At 970 bar this feed's cubic has two negative roots, both below the
// covolume. A floored liquid root clamped every fugacity coefficient, and
// the Newton flash failed even after its retry.
BOOST_AUTO_TEST_CASE(DenseLiquidKeepsLiquidLabel)
{
    for (const auto method :
         {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            constexpr auto z = std::array {Scalar(0.1), Scalar(0.6), Scalar(0.3)};
            FluidState fs;
            for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
                fs.setPressure(phaseIdx, 970.e5);
            }
            fs.setTemperature(400.0);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fs.setMoleFraction(compIdx, z[compIdx]);
                fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
            }
            fs.setLvalue(-1.0);

            // Check rather than require, so that every method reports.
            bool singlePhase = false;
            BOOST_CHECK_NO_THROW(
                singlePhase = PtFlash::solve(fs, method, flashTolerance));
            BOOST_CHECK(singlePhase);
            if (singlePhase) {
                BOOST_CHECK_SMALL(1.0 - Opm::getValue(fs.L()), flashTolerance);
            }
        }
    }
}

// Decane with traces of CO2 and methane at 3 bar and 150 C is a single-phase
// liquid. Cold-started as at the beginning of a run, successive substitution
// and the hybrid method used to fail after the stability test instead.
BOOST_AUTO_TEST_CASE(NearPureHeavyLiquidIsSinglePhase)
{
    // The other tests use the default Peng-Robinson, also when this one stops early.
    struct RestorePengRobinson
    {
        ~RestorePengRobinson() { FluidSystem::setEosType(EOSType::PR); }
    } restorePengRobinson;

    for (const auto eos : {EOSType::PR, EOSType::SRK}) {
        FluidSystem::setEosType(eos);
        for (const auto method :
             {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
            BOOST_TEST_CONTEXT("EOS " << Opm::CompositionalConfig::eosTypeToString(eos)
                                      << ", method " << method)
            {
                constexpr Scalar trace = 1.e-8;
                constexpr auto z = std::array {trace, trace, Scalar(1. - 2. * trace)};
                FluidState fs;
                for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
                    fs.setPressure(phaseIdx, 3.e5);
                }
                fs.setTemperature(423.15);
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    fs.setMoleFraction(compIdx, z[compIdx]);
                    fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
                }
                fs.setLvalue(-1.0);

                BOOST_CHECK(PtFlash::solve(fs, method, flashTolerance));
                BOOST_CHECK_EQUAL(Opm::getValue(fs.L()), 1.0);
            }
        }
    }
}

// Out-of-range negative-flash and coincident SSI results both indicate that a
// warm-started cell has crossed into the single-phase region.
BOOST_AUTO_TEST_CASE(WarmSsiReassessesOutOfRangeSplits)
{
    constexpr Scalar pressures[] = {180.e5, 220.e5};
    for (const Scalar pressure : pressures) {
        auto cold = makePhaseTransitionState(pressure, -1.0);
        BOOST_REQUIRE(PtFlash::solve(cold, PTFlashMethod::Ssi, flashTolerance));

        auto warm = makePhaseTransitionState(pressure, 0.5);
        BOOST_REQUIRE(PtFlash::solve(warm, PTFlashMethod::Ssi, flashTolerance));

        BOOST_CHECK_SMALL(Opm::getValue(cold.L()) - 1.0, flashTolerance);
        BOOST_CHECK_SMALL(Opm::getValue(warm.L()) - 1.0, flashTolerance);
    }
}

// An out-of-range negative-flash result identifies which side of the phase
// boundary the mixture occupies; Li's approximate label must not reverse it.
BOOST_AUTO_TEST_CASE(NegativeFlashPreservesVapourDirection)
{
    for (const auto method : {PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        auto fs = makePhaseTransitionState(1.e5, 0.5);
        fs.setTemperature(400.0);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
        }

        BOOST_REQUIRE(PtFlash::solve(fs, method, flashTolerance));
        BOOST_CHECK_SMALL(Opm::getValue(fs.L()), flashTolerance);
    }
}

// A uniform K vector produces identical normalised phase compositions and must
// exercise the initial Newton guard directly.
BOOST_AUTO_TEST_CASE(NewtonRejectsCoincidentInitialPhases)
{
    constexpr Scalar pressure = 14981770.14236617;
    constexpr Scalar temperature = 423.25;
    constexpr Scalar composition[numComponents] = {0.99, 0.009, 0.001};

    ScalarFluidState fs;
    ScalarComponentVector z;
    ScalarComponentVector K;
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        fs.setPressure(phaseIdx, pressure);
        fs.setSaturation(phaseIdx, 0.5);
    }
    fs.setTemperature(temperature);
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        z[compIdx] = composition[compIdx];
        K[compIdx] = 4.0;
    }
    Scalar L = 0.5;

    const auto reports_initial_trivial_solution = [](const Opm::NumericalProblem& error) {
        return std::string_view{error.what()}.find("started from the trivial solution")
            != std::string_view::npos;
    };
    BOOST_CHECK_EXCEPTION(ExposedPtFlash::flash_2ph(
                              z, PTFlashMethod::Newton, K, L, fs, flashTolerance),
                          Opm::NumericalProblem,
                          reports_initial_trivial_solution);
}

// An absent component has x = y = 0 and therefore an undefined K. It must not
// make a genuine split between the remaining components look trivial or create
// a 0/0 fugacity ratio in the default hybrid method.
BOOST_AUTO_TEST_CASE(HybridAllowsAbsentComponent)
{
    auto fs = makeRecordedState();
    fs.setMoleFraction(0, 0.0);
    fs.setMoleFraction(1, 0.5);
    fs.setMoleFraction(2, 0.5);
    BOOST_REQUIRE(!PtFlash::solve(fs, PTFlashMethod::SsiNewton, flashTolerance));

    BOOST_CHECK_GT(Opm::getValue(fs.L()), 0.0);
    BOOST_CHECK_LT(Opm::getValue(fs.L()), 1.0);
    for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
        BOOST_CHECK_SMALL(Opm::getValue(fs.moleFraction(phaseIdx, 0)), flashTolerance);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            BOOST_CHECK(isMoleFractionLike(fs.moleFraction(phaseIdx, compIdx)));
        }
    }
}

// An endpoint of the estimated K values is not a thermodynamic phase test.
// These warm estimates start at an endpoint or reach one during substitution,
// and collapse onto the trivial solution; the warm-start stability retry must
// still recover the equilibrium a stability-seeded flash finds.
BOOST_AUTO_TEST_CASE(EndpointEstimatesRecoverTwoPhaseEquilibrium)
{
    for (const auto method :
         {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        auto reference = makeRecordedState();
        reference.setMoleFraction(0, 0.0);
        reference.setMoleFraction(1, 0.5);
        reference.setMoleFraction(2, 0.5);
        BOOST_CHECK(!PtFlash::solve(reference, method, flashTolerance));

        for (const Scalar heavy_k : {0.8, 0.4}) {
            BOOST_TEST_CONTEXT("method " << method << ", heavy K " << heavy_k)
            {
                auto warm = makeRecordedState();
                warm.setMoleFraction(0, 0.0);
                warm.setMoleFraction(1, 0.5);
                warm.setMoleFraction(2, 0.5);
                warm.setKvalue(0, 1.0);
                warm.setKvalue(1, 2.0);
                warm.setKvalue(2, heavy_k);

                BOOST_CHECK(!PtFlash::solve(warm, method, flashTolerance));
                BOOST_CHECK_SMALL(Opm::getValue(warm.L() - reference.L()), 1.e-7);
                for (unsigned phase = 0; phase < FluidSystem::numPhases; ++phase) {
                    for (int comp = 0; comp < numComponents; ++comp) {
                        BOOST_CHECK_SMALL(Opm::getValue(warm.moleFraction(phase, comp)
                                                        - reference.moleFraction(phase, comp)),
                                          1.e-7);
                    }
                }
            }
        }
    }
}

// Newton has no split to refine from an endpoint estimate, so the Newton method
// substitutes there first. Stale Wilson estimates from 5 bar give an endpoint
// at 39 and 41 bar, where Newton started from it hits a singular Jacobian.
BOOST_AUTO_TEST_CASE(NewtonSubstitutesFromEndpointEstimate)
{
    constexpr Scalar temperature = 470.0;
    constexpr auto z = std::array {Scalar(0.1), Scalar(0.6), Scalar(0.3)};
    const auto makeWarmState = [&z, temperature](const Scalar pressure) {
        FluidState stale;
        FluidState fs;
        for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
            stale.setPressure(phaseIdx, 5.e5);
            fs.setPressure(phaseIdx, pressure);
        }
        stale.setTemperature(temperature);
        fs.setTemperature(temperature);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            fs.setMoleFraction(compIdx, z[compIdx]);
            fs.setKvalue(compIdx, stale.wilsonK_(compIdx));
        }
        fs.setLvalue(0.29);
        return fs;
    };

    for (const Scalar pressure : {39.e5, 41.e5}) {
        BOOST_TEST_CONTEXT("pressure " << pressure)
        {
            auto ssi = makeWarmState(pressure);
            auto newton = makeWarmState(pressure);
            BOOST_CHECK(
                !PtFlash::solve(ssi, PTFlashMethod::Ssi, flashTolerance));
            BOOST_CHECK(
                !PtFlash::solve(newton, PTFlashMethod::Newton, flashTolerance));
            BOOST_CHECK_SMALL(Opm::getValue(newton.L() - ssi.L()), 1.e-7);
        }
    }
}

// Newton can reach the trivial root again after the stability retry. This
// state is two-phase, so Newton may fail on it but must not report one phase.
BOOST_AUTO_TEST_CASE(RetryRejectsNewtonTrivialRoot)
{
    constexpr auto z = std::array {Scalar(0.64496973076836983), Scalar(0.035832069958223252),
                                   Scalar(0.31919819927340687)};
    constexpr auto K = std::array {Scalar(1.3358649522511163), Scalar(1.4550115090329607),
                                   Scalar(0.57519955699825431)};
    const auto makeWarmState = [&z, &K]() {
        FluidState fs;
        for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
            fs.setPressure(phaseIdx, 12763009.333978247);
        }
        fs.setTemperature(519.46257482288365);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            fs.setMoleFraction(compIdx, z[compIdx]);
            fs.setKvalue(compIdx, K[compIdx]);
        }
        fs.setLvalue(0.13865234839438245);
        return fs;
    };

    auto hybrid = makeWarmState();
    BOOST_REQUIRE(
        !PtFlash::solve(hybrid, PTFlashMethod::SsiNewton, flashTolerance));

    auto newton = makeWarmState();
    try {
        BOOST_CHECK(
            !PtFlash::solve(newton, PTFlashMethod::Newton, flashTolerance));
    } catch (const Opm::NumericalProblem&) {
        // Failing is acceptable here; a single-phase answer is not.
    }
}

// Warm ratios near one can make substitution converge to the split with its
// phases in the opposite slots; the oil slot must still hold the heavier phase.
BOOST_AUTO_TEST_CASE(NearUnitWarmStartKeepsHeavierPhaseAsOil)
{
    constexpr auto z = std::array {Scalar(0.76524), Scalar(0.16825), Scalar(0.06651)};
    constexpr auto nearUnitK = std::array {Scalar(0.99), Scalar(1.01), Scalar(1.02)};
    const auto makeState = [&z](const Scalar liquid_fraction) {
        FluidState fs;
        for (unsigned phaseIdx = 0; phaseIdx < FluidSystem::numPhases; ++phaseIdx) {
            fs.setPressure(phaseIdx, 135.42e5);
        }
        fs.setTemperature(394.46);
        for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
            fs.setMoleFraction(compIdx, z[compIdx]);
            fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
        }
        fs.setLvalue(liquid_fraction);
        return fs;
    };

    auto reference = makeState(-1.0);
    BOOST_REQUIRE(
        !PtFlash::solve(reference, PTFlashMethod::Ssi, flashTolerance));

    for (const auto method :
         {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            auto warm = makeState(0.5);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                warm.setKvalue(compIdx, nearUnitK[compIdx]);
            }
            BOOST_CHECK(!PtFlash::solve(warm, method, flashTolerance));
            BOOST_CHECK_SMALL(Opm::getValue(warm.L() - reference.L()), 1.e-7);
            for (unsigned phase = 0; phase < FluidSystem::numPhases; ++phase) {
                for (int comp = 0; comp < numComponents; ++comp) {
                    BOOST_CHECK_SMALL(Opm::getValue(warm.moleFraction(phase, comp)
                                                    - reference.moleFraction(phase, comp)),
                                      1.e-7);
                }
            }
        }
    }
}

// With unequal phase pressures the relabelled phases were in equilibrium at
// each other's pressure. The split must be solved again at the slot pressures.
BOOST_AUTO_TEST_CASE(RelabelledSplitKeepsEquilibriumAtPhasePressures)
{
    constexpr auto z = std::array {Scalar(0.76524), Scalar(0.16825), Scalar(0.06651)};
    constexpr auto nearUnitK = std::array {Scalar(0.99), Scalar(1.01), Scalar(1.02)};
    for (const auto method :
         {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            FluidState fs;
            fs.setPressure(FluidSystem::oilPhaseIdx, 135.42e5);
            fs.setPressure(FluidSystem::gasPhaseIdx, 136.42e5);
            fs.setTemperature(394.46);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fs.setMoleFraction(compIdx, z[compIdx]);
                fs.setKvalue(compIdx, nearUnitK[compIdx]);
            }
            fs.setLvalue(0.5);
            BOOST_REQUIRE(!PtFlash::solve(fs, method, flashTolerance));

            // The decane-rich phase stays in the oil slot.
            BOOST_CHECK_GT(Opm::getValue(fs.moleFraction(FluidSystem::oilPhaseIdx, 2)),
                           Opm::getValue(fs.moleFraction(FluidSystem::gasPhaseIdx, 2)));
            FluidSystem::ParameterCache<Evaluation> paramCache(/*eosRegionIdx=*/0);
            paramCache.updatePhase(fs, FluidSystem::oilPhaseIdx);
            paramCache.updatePhase(fs, FluidSystem::gasPhaseIdx);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                const auto fugacity = [&](const unsigned phaseIdx) {
                    return fs.moleFraction(phaseIdx, compIdx) * fs.pressure(phaseIdx)
                        * FluidSystem::fugacityCoefficient(fs, paramCache, phaseIdx, compIdx);
                };
                BOOST_CHECK_SMALL(Opm::getValue(fugacity(FluidSystem::oilPhaseIdx)
                                                / fugacity(FluidSystem::gasPhaseIdx))
                                      - 1.0,
                                  1.e-6);
            }
        }
    }
}

// At unequal phase pressures the relabelled split is solved again, and the
// Newton Jacobian of that solve is the one returned with it.
BOOST_AUTO_TEST_CASE(RelabelledSplitReturnsTheJacobianOfItsSolve)
{
    constexpr auto z = std::array {Scalar(0.76524), Scalar(0.16825), Scalar(0.06651)};
    constexpr auto nearUnitK = std::array {Scalar(0.99), Scalar(1.01), Scalar(1.02)};
    for (const auto method : {PTFlashMethod::Newton, PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            ScalarFluidState fs;
            fs.setPressure(FluidSystem::oilPhaseIdx, 135.42e5);
            fs.setPressure(FluidSystem::gasPhaseIdx, 136.42e5);
            fs.setTemperature(394.46);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fs.setMoleFraction(compIdx, z[compIdx]);
                fs.setKvalue(compIdx, nearUnitK[compIdx]);
            }
            fs.setLvalue(0.5);
            const auto result
                = ExposedPtFlash::flashScalar_(fs, method, flashTolerance, 0);
            BOOST_REQUIRE(!result.single_phase);
            BOOST_REQUIRE(result.newton_jacobian.has_value());
            BOOST_CHECK(result.newton_jacobian->state == ExposedPtFlash::jacobianState_(fs));
        }
    }
}

// flash_solve_scalar() returns the fugacity coefficients of a relabelled split,
// although the swap leaves those of the old slots and Newton stores none.
BOOST_AUTO_TEST_CASE(RelabelledSplitStoresItsFugacityCoefficients)
{
    constexpr auto z = std::array {Scalar(0.76524), Scalar(0.16825), Scalar(0.06651)};
    constexpr auto nearUnitK = std::array {Scalar(0.99), Scalar(1.01), Scalar(1.02)};
    for (const Scalar gasPressure : {135.42e5, 136.42e5}) {
        for (const auto method :
             {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
            BOOST_TEST_CONTEXT("method " << method << ", gas pressure "
                                         << gasPressure)
            {
                ScalarFluidState fs;
                fs.setPressure(FluidSystem::oilPhaseIdx, 135.42e5);
                fs.setPressure(FluidSystem::gasPhaseIdx, gasPressure);
                fs.setTemperature(394.46);
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    fs.setMoleFraction(compIdx, z[compIdx]);
                    fs.setKvalue(compIdx, nearUnitK[compIdx]);
                }
                fs.setLvalue(0.5);
                BOOST_REQUIRE(
                    !PtFlash::flash_solve_scalar(fs, method, flashTolerance));
                for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                    BOOST_CHECK_SMALL(fs.fugacity(FluidSystem::oilPhaseIdx, compIdx)
                                              / fs.fugacity(FluidSystem::gasPhaseIdx, compIdx)
                                          - 1.0,
                                      1.e-6);
                }
            }
        }
    }
}

// The first of these two components has the higher Li pseudo-critical
// temperature, from its large critical volume, but it is the more volatile
// one: the phase rich in it is the vapour of this split. Relabelled into the
// oil slot, that phase sat on the liquid root of the cubic, and the flash
// returned a split whose fugacities differed by a factor of 1.7e9.
BOOST_AUTO_TEST_CASE(RelabelledSplitIsAnEquilibriumAtEqualPressures)
{
    using TwoFluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 2, false>;
    using TwoEvaluation = Opm::DenseAd::Evaluation<Scalar, 3>;
    using TwoFluidState = Opm::CompositionalFluidState<TwoEvaluation, TwoFluidSystem>;
    using TwoPtFlash = Opm::PTFlash<Scalar, TwoFluidSystem>;
    using CompParam = typename TwoFluidSystem::ComponentParam;
    TwoFluidSystem::init();
    TwoFluidSystem::addComponent(CompParam{"X0", 101.59521664026643, 521.04138805586445,
                                           1274404.7070039632, 1.0001368411474036,
                                           -0.043670609585924058});
    TwoFluidSystem::addComponent(CompParam{"X1", 77.121788545329366, 490.93970876067704,
                                           7942970.5902949749, 0.10891660054492588,
                                           0.92422520826067034});
    TwoFluidSystem::setInteractionCoefficients({0.0});

    constexpr std::array<Scalar, 2> z{0.4233538973319804, 0.5766461026680196};
    TwoFluidState fs;
    for (unsigned phaseIdx = 0; phaseIdx < TwoFluidSystem::numPhases; ++phaseIdx) {
        fs.setPressure(phaseIdx, 132610.12999700662);
    }
    fs.setTemperature(310.3045933061496);
    for (unsigned compIdx = 0; compIdx < 2; ++compIdx) {
        fs.setMoleFraction(compIdx, z[compIdx]);
        fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
    }
    fs.setLvalue(-1.0);

    bool singlePhase = true;
    BOOST_REQUIRE_NO_THROW(singlePhase
                           = TwoPtFlash::solve(fs, PTFlashMethod::SsiNewton, flashTolerance));
    BOOST_REQUIRE(!singlePhase);

    typename TwoFluidSystem::template ParameterCache<TwoEvaluation> paramCache(/*eosRegionIdx=*/0);
    paramCache.updatePhase(fs, TwoFluidSystem::oilPhaseIdx);
    paramCache.updatePhase(fs, TwoFluidSystem::gasPhaseIdx);

    const Scalar L = Opm::getValue(fs.L());
    for (unsigned compIdx = 0; compIdx < 2; ++compIdx) {
        BOOST_TEST_CONTEXT("component " << compIdx) {
            const Scalar x = Opm::getValue(fs.moleFraction(TwoFluidSystem::oilPhaseIdx, compIdx));
            const Scalar y = Opm::getValue(fs.moleFraction(TwoFluidSystem::gasPhaseIdx, compIdx));
            BOOST_CHECK_SMALL(L * x + (1.0 - L) * y - z[compIdx], 1e-10);

            const Scalar phiL = Opm::getValue(TwoFluidSystem::fugacityCoefficient(
                fs, paramCache, TwoFluidSystem::oilPhaseIdx, compIdx));
            const Scalar phiV = Opm::getValue(TwoFluidSystem::fugacityCoefficient(
                fs, paramCache, TwoFluidSystem::gasPhaseIdx, compIdx));
            BOOST_CHECK_SMALL(x * phiL / (y * phiV) - 1.0, 1e-6);
        }
    }
}

namespace {

// A cold start with separate phase pressures, as with a gas-oil capillary pressure.
ScalarFluidState makeColdState(const std::array<Scalar, numComponents>& z,
                               const Scalar temperature,
                               const Scalar oilPressure,
                               const Scalar gasPressure)
{
    ScalarFluidState fs;
    fs.setPressure(FluidSystem::oilPhaseIdx, oilPressure);
    fs.setPressure(FluidSystem::gasPhaseIdx, gasPressure);
    fs.setTemperature(temperature);
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        fs.setMoleFraction(compIdx, z[compIdx]);
        fs.setKvalue(compIdx, fs.wilsonK_(compIdx));
    }
    fs.setLvalue(-1.0);
    return fs;
}

// A two-phase result in equilibrium at the phase pressures, decane-rich phase as oil.
void checkOrientedSplit(const ScalarFluidState& fs)
{
    BOOST_CHECK_GT(fs.moleFraction(FluidSystem::oilPhaseIdx, 2),
                   fs.moleFraction(FluidSystem::gasPhaseIdx, 2));
    for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
        BOOST_CHECK_SMALL(fs.fugacity(FluidSystem::oilPhaseIdx, compIdx)
                                  / fs.fugacity(FluidSystem::gasPhaseIdx, compIdx)
                              - 1.0,
                          1.e-6);
    }
}

} // anonymous namespace

// This vapour is single-phase at either phase pressure. A trial phase tested
// against the feed at the other pressure sees only the pressure ratio, which
// made the vapour unstable and labelled it liquid.
BOOST_AUTO_TEST_CASE(UnequalPressureColdStartKeepsVapour)
{
    for (const auto method :
         {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            auto fs = makeColdState({0.5, 0.2, 0.3}, 600.0, 15.e5, 16.e5);
            BOOST_CHECK(
                PtFlash::flash_solve_scalar(fs, method, flashTolerance));
            BOOST_CHECK_EQUAL(fs.L(), 0.0);
        }
    }
}

// A 1 bar capillary pressure shifts this split only slightly.
BOOST_AUTO_TEST_CASE(UnequalPressureColdStartFindsTheSplit)
{
    constexpr auto z = std::array {Scalar(0.05), Scalar(0.8), Scalar(0.15)};
    for (const auto method : {PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            auto reference = makeColdState(z, 360.0, 35.e5, 35.e5);
            BOOST_REQUIRE(
                !PtFlash::flash_solve_scalar(reference, method, flashTolerance));

            auto fs = makeColdState(z, 360.0, 35.e5, 36.e5);
            BOOST_REQUIRE(
                !PtFlash::flash_solve_scalar(fs, method, flashTolerance));
            BOOST_CHECK_SMALL(fs.L() - reference.L(), 0.01);
            checkOrientedSplit(fs);
        }
    }
}

// Here the swapped split fails to solve again at the phase pressures. That
// must lead to the stability retry, not out of the flash; Newton's singular
// Jacobian escaped as a Dune exception.
BOOST_AUTO_TEST_CASE(FailedRelabelledSplitReassessesStability)
{
    constexpr auto nearUnitK = std::array {Scalar(0.99), Scalar(1.01), Scalar(1.02)};
    for (const auto method :
         {PTFlashMethod::Newton, PTFlashMethod::Ssi, PTFlashMethod::SsiNewton}) {
        BOOST_TEST_CONTEXT("method " << method)
        {
            auto fs = makeColdState({0.76524, 0.16825, 0.06651}, 352.0, 125.e5, 130.e5);
            for (int compIdx = 0; compIdx < numComponents; ++compIdx) {
                fs.setKvalue(compIdx, nearUnitK[compIdx]);
            }
            fs.setLvalue(0.5);
            try {
                if (!PtFlash::flash_solve_scalar(fs, method, flashTolerance)) {
                    checkOrientedSplit(fs);
                }
            }
            catch (const Opm::NumericalProblem&) {
                BOOST_CHECK(method == PTFlashMethod::Newton);
            }
        }
    }
}

// Newton solves this swapped split back into the swapped slots. It may fail
// here, but must not return the split with the heavier phase as gas.
BOOST_AUTO_TEST_CASE(RelabelledNewtonSplitIsCheckedAgain)
{
    auto fs = makeColdState({0.1, 0.6, 0.3}, 360.0, 135.e5, 136.e5);
    try {
        BOOST_CHECK(
            !PtFlash::flash_solve_scalar(fs, PTFlashMethod::Newton, flashTolerance));
        checkOrientedSplit(fs);
    }
    catch (const Opm::NumericalProblem&) {
        // Failing is acceptable here; the swapped split is not.
    }
}

// An absent component contributes no ratio, but the remaining equal phase
// compositions must still be recognised as coincident.
BOOST_AUTO_TEST_CASE(AbsentComponentDoesNotHideCoincidentPhases)
{
    ScalarFluidState fs;
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 0, 0.0);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 0, 0.0);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 1, 0.5);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 1, 0.5);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 2, 0.5);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 2, 0.5);

    BOOST_CHECK(ExposedPtFlash::phasesCoincide_(fs));
}

// Normalisation makes a single active component identical in both phases for
// every K, so it cannot by itself establish that a Newton state is trivial.
BOOST_AUTO_TEST_CASE(SingleActiveComponentIsNotCoincident)
{
    ScalarFluidState fs;
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 0, 1.0);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 0, 1.0);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 1, 0.0);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 1, 0.0);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 2, 0.0);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 2, 0.0);

    BOOST_CHECK(!ExposedPtFlash::phasesCoincide_(fs));
}

// A non-positive component must not hide coincidence among the components
// whose phase ratio remains defined. Bounds validation rejects the bad state.
BOOST_AUTO_TEST_CASE(NonPositiveComponentDoesNotHideCoincidentPhases)
{
    ScalarFluidState fs;
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 0, -1.e-9);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 0, 1.e-9);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 1, 0.5);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 1, 0.5);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 2, 0.5);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 2, 0.5);

    BOOST_CHECK(ExposedPtFlash::phasesCoincide_(fs));
}

// Skipping an invalid component must not hide a genuine split among the
// remaining components.
BOOST_AUTO_TEST_CASE(InvalidActiveCompositionIsNotCoincident)
{
    ScalarFluidState fs;
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 0, 0.5);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 0, -0.5);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 1, 0.5);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 1, 1.5);
    fs.setMoleFraction(FluidSystem::oilPhaseIdx, 2, 0.0);
    fs.setMoleFraction(FluidSystem::gasPhaseIdx, 2, 0.0);

    BOOST_CHECK(!ExposedPtFlash::phasesCoincide_(fs));
}
