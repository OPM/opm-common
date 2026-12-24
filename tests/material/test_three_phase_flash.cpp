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
 * \brief The three-phase flash with the cubic-plus-association equation of
 *        state, for water with methane and n-decane, and for brine with CO2
 *        and n-decane.
 */
#include "config.h"

#define BOOST_TEST_MODULE ThreePhaseFlash
#include <boost/test/unit_test.hpp>

#include <opm/material/Constants.hpp>
#include <opm/material/constraintsolvers/ThreePhasePTFlash.hpp>
#include <opm/material/eos/CubicPlusAssociation.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Python/Python.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <random>
#include <string>

namespace
{

using Scalar = double;

template <int numComponents>
using Flash = Opm::ThreePhasePTFlash<Scalar, numComponents>;

template <class FluidSystem>
void
initFromDeck(const std::string& deckString)
{
    const auto deck = Opm::Parser {}.parseString(deckString);
    const Opm::EclipseState eclState(deck);
    const Opm::Schedule schedule(deck, eclState, std::make_shared<Opm::Python>());
    FluidSystem::initFromState(eclState, schedule);
}

std::string
deckString(const int numComponents, const std::string& props)
{
    return R"(
RUNSPEC
METRIC
TABDIMS
/
OIL
GAS
DIMENS
 1 1 1 /
COMPS
 )" + std::to_string(numComponents)
        + R"( /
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
)" + props;
}

template <class FluidSystem>
std::array<typename Flash<FluidSystem::numComponents>::Component, FluidSystem::numComponents>
components()
{
    std::array<typename Flash<FluidSystem::numComponents>::Component, FluidSystem::numComponents>
        result;
    for (int i = 0; i < FluidSystem::numComponents; ++i) {
        result[i] = {FluidSystem::molarMass(i),
                     FluidSystem::eosRegion(0).criticalTemperature(i),
                     FluidSystem::eosRegion(0).criticalPressure(i),
                     FluidSystem::eosRegion(0).criticalVolume(i) * 1e-3,
                     FluidSystem::eosRegion(0).acentricFactor(i)};
    }
    return result;
}

/*!
 * \brief Check that a split makes up the normalised feed, that the fugacity of
 *        each molecule is the same in every phase, that the ions are only in
 *        the aqueous phase, and that none of \p samples random trial phases
 *        lies below the tangent plane.
 */
template <int numComponents, class EOS>
void
checkEquilibrium(const EOS& eos,
                 const Scalar T,
                 const Scalar p,
                 const std::array<Scalar, numComponents>& feed,
                 const typename Flash<numComponents>::Result& result,
                 const int samples = 500)
{
    using F = Flash<numComponents>;
    std::array<Scalar, numComponents> z = feed;
    Scalar feedTotal = 0.0;
    for (const Scalar zi : feed) {
        feedTotal += zi;
    }
    for (auto& zi : z) {
        zi /= feedTotal;
    }
    Scalar fractions = 0.0;
    for (int j = 0; j < F::numPhases; ++j) {
        fractions += result.fractions[j];
    }
    BOOST_CHECK_CLOSE(fractions, 1.0, 1e-10);
    for (int i = 0; i < numComponents; ++i) {
        Scalar amount = 0.0;
        for (int j = 0; j < F::numPhases; ++j) {
            amount += result.fractions[j] * result.compositions[j][i];
        }
        BOOST_CHECK_SMALL(amount - z[i], 1e-12);
        if (eos.isIon(i)) {
            BOOST_CHECK_EQUAL(result.compositions[F::oleicPhaseIdx][i], 0.0);
            BOOST_CHECK_EQUAL(result.compositions[F::vapourPhaseIdx][i], 0.0);
        }
    }

    int reference = -1;
    std::array<Scalar, numComponents> d {};
    for (int j = 0; j < F::numPhases; ++j) {
        if (!result.present[j]) {
            continue;
        }
        const auto properties = eos.phaseProperties(T, p, result.compositions[j]);
        for (int i = 0; i < numComponents; ++i) {
            if (eos.isIon(i) || !(z[i] > 0.0)) {
                continue;
            }
            const Scalar lnf
                = std::log(result.compositions[j][i]) + properties.lnFugacityCoefficients[i];
            if (reference < 0) {
                d[i] = lnf;
            } else {
                BOOST_CHECK_SMALL(lnf - d[i], 1e-9);
            }
        }
        reference = j;
    }

    std::mt19937 generator(42);
    std::uniform_real_distribution<Scalar> exponent(-20.0, 0.0);
    Scalar lowest = 1.0;
    for (int sample = 0; sample < samples; ++sample) {
        std::array<Scalar, numComponents> w {};
        Scalar total = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            if (!eos.isIon(i) && z[i] > 0.0) {
                w[i] = std::exp(exponent(generator));
                total += w[i];
            }
        }
        for (auto& wi : w) {
            wi /= total;
        }
        const auto properties = eos.phaseProperties(T, p, w);
        Scalar tpd = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            if (w[i] > 0.0) {
                tpd += w[i] * (std::log(w[i]) + properties.lnFugacityCoefficients[i] - d[i]);
            }
        }
        lowest = std::min(lowest, tpd);
    }
    if (samples > 0) {
        BOOST_CHECK_GE(lowest, -1e-10);
    }
}

// Differentiate into the feed from zero, keeping the same phases.
template <int numComponents>
void
checkTraceDerivative(const Flash<numComponents>& flash,
                     const typename Flash<numComponents>::ComponentVector& feed,
                     const int trace,
                     const int phases)
{
    using Eval = Opm::DenseAd::Evaluation<Scalar, 1>;
    constexpr Scalar T = 323.15;
    constexpr Scalar p = 50e5;
    constexpr Scalar h = 1e-8;
    std::array<Eval, numComponents> z;
    for (int i = 0; i < numComponents; ++i) {
        z[i] = feed[i];
    }
    z[trace] = Eval::createVariable(0.0, 0);
    const auto split = flash.solve(T, Eval(p), z);
    BOOST_REQUIRE_EQUAL(split.result.numPresent(), phases);
    auto perturbed = feed;
    perturbed[trace] = h;
    const auto next = flash.solve(T, p, perturbed);
    BOOST_REQUIRE(next.present == split.result.present);
    // The Debye-Hückel correction at zero salinity is proportional to
    // sqrt(h) in the difference quotient. Extrapolate it away.
    perturbed[trace] = h / 4;
    const auto near = flash.solve(T, p, perturbed);
    BOOST_REQUIRE(near.present == split.result.present);
    const auto check = [](const Eval& value, const Scalar fine, const Scalar coarse) {
        const Scalar difference = (8 * (fine - value.value()) - (coarse - value.value())) / h;
        BOOST_CHECK_SMALL(value.derivative(0) - difference, 1e-5);
    };
    Eval total = 0.0;
    Eval recovered = 0.0;
    for (int j = 0; j < Flash<numComponents>::numPhases; ++j) {
        total += split.fractions[j];
        recovered += split.fractions[j] * split.compositions[j][trace];
        check(split.fractions[j], near.fractions[j], next.fractions[j]);
        for (int i = 0; i < numComponents; ++i) {
            check(split.compositions[j][i], near.compositions[j][i], next.compositions[j][i]);
        }
    }
    BOOST_CHECK_SMALL(total.derivative(0), 1e-10);
    BOOST_CHECK_CLOSE_FRACTION(recovered.derivative(0), 1.0, 1e-10);
}

} // namespace

// Water, methane and n-decane, against NeqSim 3.7.0 (SystemSrkCPAstatoil,
// mixing rule 10, multiphase check) with the same parameters. NeqSim has the
// gas constant 8.3144621 J/(mol K), so a0 and b are scaled by the ratio of the
// gas constants, which leaves the reduced equation of state unchanged.
BOOST_AUTO_TEST_CASE(WaterMethaneDecane)
{
    using EOS = Opm::CubicPlusAssociation<Scalar, 3>;
    constexpr Scalar r = Opm::Constants<Scalar>::R / 8.3144621;
    EOS eos;
    eos.setCubic(EOS::Cubic::SRK);
    eos.setSiteFractionSolver(EOS::SiteFractionSolver::Exact);
    eos.setComponent(0, {647.3, 0.12277 * r * r, 0.67359, 1.4515e-5 * r});
    eos.setAssociation(0, 16655.0 / 8.3144621, 0.0692);
    eos.addSites(0, 2, EOS::SiteType::Positive);
    eos.addSites(0, 2, EOS::SiteType::Negative);
    eos.setComponent(1,
                     {190.56, 0.2333374420800086 * r * r, 0.498077724, 2.984851232640916e-5 * r});
    eos.setComponent(2, {617.7, 4.7389 * r * r, 1.13243, 1.7865e-4 * r});
    eos.setBinaryInteraction(0, 1, EOS::TemperaturePolynomial {1.0, {-0.827413423, 0.0026055}});

    using F = Flash<3>;
    const F flash(eos,
                  {{{0.018015, 647.3, 220.89e5, 5.6e-5, 0.344},
                    {0.016043, 190.56, 45.99e5, 9.86e-5, 0.0115},
                    {0.142285, 617.7, 21.1e5, 6.03e-4, 0.4884}}},
                  0);

    checkTraceDerivative(flash, {0.0, 1.0, 0.0}, 2, 1);
    checkTraceDerivative(flash, {0.3, 0.7, 0.0}, 2, 2);

    struct Reference
    {
        Scalar T;
        Scalar p;
        std::array<Scalar, 3> z;
        // Oleic, vapour and aqueous, with zero fractions for absent phases.
        std::array<Scalar, 3> fractions;
        std::array<std::array<Scalar, 3>, 3> compositions;
    };
    const std::array<Reference, 5> references {{
        {373.15,
         100e5,
         {0.5, 0.3, 0.2},
         {2.813275210014330e-01, 2.227956006773311e-01, 4.958768783212358e-01},
         {{{7.177557341642663e-03, 2.861697041356971e-01, 7.066527385226601e-01},
           {1.201121252565759e-02, 9.826066004777275e-01, 5.382186996614751e-03},
           {9.988461489746020e-01, 1.153832315788463e-03, 1.870960954992860e-08}}}},
        {323.15,
         50e5,
         {0.3, 0.4, 0.3},
         {3.666255232281000e-01, 3.345185499120923e-01, 2.988559268598077e-01},
         {{{1.236195031393680e-03, 1.811018887388327e-01, 8.176619162297736e-01},
           {2.818124024048138e-03, 9.965114449963014e-01, 6.704309796505734e-04},
           {9.991572451827972e-01, 8.427530121164719e-04, 1.805086212640355e-09}}}},
        {373.15,
         100e5,
         {0.5, 0.05, 0.45},
         {5.033148179109349e-01, 0.0, 4.966851820890650e-01},
         {{{7.007105145852103e-03, 9.892029250454591e-02, 8.940726023496020e-01},
           {},
           {9.995732469030556e-01, 4.267310522323568e-04, 2.204471213366298e-08}}}},
        {423.15,
         20e5,
         {0.6, 0.1, 0.3},
         {3.206052486833291e-01, 1.195945319632931e-01, 5.598002193533779e-01},
         {{{3.131664061355330e-02, 4.571637550589930e-02, 9.229669838805473e-01},
           {2.531041571543398e-01, 7.126819146099200e-01, 3.421392823574008e-02},
           {9.998028369510679e-01, 1.969096147799252e-04, 2.534341521680339e-07}}}},
        {373.15,
         100e5,
         {0.002, 0.7, 0.298},
         {4.155042088000073e-01, 5.844957911999927e-01, 0.0},
         {{{1.402067443661116e-03, 2.889760783605350e-01, 7.096218541958039e-01},
           {2.425056086763756e-03, 9.921871670077548e-01, 5.387776905481435e-03},
           {}}}},
    }};

    for (const auto& reference : references) {
        const auto result = flash.solve(reference.T, reference.p, reference.z);
        checkEquilibrium<3>(eos, reference.T, reference.p, reference.z, result);
        for (int j = 0; j < F::numPhases; ++j) {
            BOOST_CHECK_EQUAL(result.present[j], reference.fractions[j] > 0.0);
            BOOST_CHECK_CLOSE(result.fractions[j], reference.fractions[j], 1e-7);
            for (int i = 0; i < 3; ++i) {
                BOOST_CHECK_CLOSE(result.compositions[j][i], reference.compositions[j][i], 1e-7);
            }
        }
    }
}

// Without association sites the equation of state is its cubic, PR or SRK, and
// the flash splits water, CO2 and n-decane into aqueous, oleic and vapour
// phases with it. At 323.15 K and 100 bar the CO2 dissolves in the oil.
BOOST_AUTO_TEST_CASE(PlainCubic)
{
    using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 3, false>;
    using F = Flash<3>;
    for (const std::string cubic : {"PR", "SRK"}) {
        initFromDeck<FluidSystem>(deckString(3, "CNAMES\n H2O CO2 C10 /\nEOS\n " + cubic + R"( /
MW
 18.015268 44.0098 142.285 /
TCRIT
 647.096 304.1282 617.7 /
PCRIT
 220.64 73.773 21.1 /
VCRIT
 0.05594716 0.09411866 0.6 /
ACF
 0.3442920843 0.22394 0.4923 /
BIC
 0.19
 0.48 0.1 /
CPA
/
)"));
        const auto& eos = *FluidSystem::eosRegion(0).cpa();
        const F flash(eos, components<FluidSystem>(), 0);
        for (const Scalar T : {323.15, 373.15}) {
            for (const Scalar p : {20e5, 50e5, 100e5}) {
                BOOST_TEST_CONTEXT(cubic << " T " << T << " p " << p)
                {
                    const std::array<Scalar, 3> z {0.5, 0.3, 0.2};
                    const auto result = flash.solve(T, p, z);
                    const bool dissolved = T == 323.15 && p == 100e5;
                    BOOST_CHECK_EQUAL(result.numPresent(), dissolved ? 2 : 3);
                    BOOST_CHECK(result.present[F::oleicPhaseIdx]);
                    BOOST_REQUIRE(result.present[F::aqueousPhaseIdx]);
                    BOOST_CHECK_GT(result.compositions[F::aqueousPhaseIdx][0], 0.99);
                    checkEquilibrium<3>(eos, T, p, z, result);
                }
            }
        }
    }
}

namespace
{

// Water, CO2, Na+ and Cl- with the ePR-CPA parameters of W. Xiong et al., Int.
// J. Hydrogen Energy 179 (2025) 151656, as in test_cpa_flash, and n-decane as a
// plain Peng-Robinson component.
std::string
brineDeck(const bool decane, const std::string& siteFractions)
{
    const auto pick = [decane](const std::string& with, const std::string& without) {
        return decane ? with : without;
    };
    return pick(" H2O CO2 C10 NA CL /\n", " H2O CO2 NA CL /\n").insert(0, "CNAMES\n") + R"(EOS
 PR /
MW
 18.015268 44.0098 )"
        + pick("142.285 ", "") + R"(22.98977 35.453 /
TCRIT
 647.096 304.1282 )"
        + pick("617.7 ", "") + R"(647.096 647.096 /
PCRIT
 220.64 73.773 )"
        + pick("21.1 ", "") + R"(220.64 220.64 /
VCRIT
 0.05594716 0.09411866 )"
        + pick("0.6 ", "") + R"(0.05594716 0.05594716 /
ACF
 0.3442920843 0.22394 )"
        + pick("0.4923 ", "") + R"(0.3442920843 0.3442920843 /
SSHIFT
 0 0 )" + pick("0 ", "")
        + R"(0.8976081698468154 0.6144013634426928 /
)" + pick("BIC\n 0\n 0.05 0.1\n 0 0 0\n 0 0 0 0 /\n", "")
        + R"(CPACOMP
 H2O 2 2 1* 2007.0 0.0670 1.45 0.0145 0.5990 /
 CO2 1* 1 /
 NA 5* 5.365 0.03721 0.5990 /
 CL 5* 5.365 0.02347 0.5990 /
/
CPACROSS
 CO2 H2O SOLVATION -0.4683 0.592 /
/
CPABIC
 CO2 H2O -0.7765267 1.2879732 -0.4054684 /
 H2O NA 1.440796 -5.986945 5.7533726 /
 H2O CL 1.440796 -5.986945 5.7533726 /
 CO2 NA 2.206146 -3.951117 2.385086 /
 CO2 CL 2.206146 -3.951117 2.385086 /
/
CPAION
 NA 1 3.09 2.395 /
 CL -1 2.65 1.425 /
/
CPADIEL
 H2O 1.4497 1.855 3.185 -0.92 /
/
CPA
 )" + siteFractions
        + " /\n";
}

using Brine = Opm::GenericOilGasWaterFluidSystem<Scalar, 4, false>;
using BrineOil = Opm::GenericOilGasWaterFluidSystem<Scalar, 5, false>;

} // namespace

BOOST_AUTO_TEST_CASE(FlashInFloat)
{
    using FluidSystem = Opm::GenericOilGasWaterFluidSystem<float, 5, false>;
    initFromDeck<FluidSystem>(deckString(5, brineDeck(true, "EXACT")));
    const auto flash = FluidSystem::threePhaseFlash(0, 1e-5f);
    const auto result = flash.solve(323.15f, 1e5f, {0.0f, 1.0f, 0.0f, 0.0f, 0.0f});
    BOOST_REQUIRE_EQUAL(result.numPresent(), 1);
    BOOST_CHECK_EQUAL(result.fractions[Flash<5>::vapourPhaseIdx], 1.0f);
}

// Brine with CO2 and n-decane in three phases: the ions stay in the aqueous
// phase, and they lower the CO2 it holds.
BOOST_AUTO_TEST_CASE(BrineCO2Decane)
{
    initFromDeck<BrineOil>(deckString(5, brineDeck(true, "EXACT")));
    using F = Flash<5>;
    const auto& eos = *BrineOil::eosRegion(0).cpa();
    const F flash(eos, components<BrineOil>(), 0);

    const Scalar T = 323.15;
    const Scalar p = 50e5;
    // 1 mol of NaCl per kg of water.
    const Scalar ions = 0.5 * 0.018015268;
    const std::array<Scalar, 5> brine {0.5, 0.3, 0.2, ions, ions};
    const std::array<Scalar, 5> water {0.5, 0.3, 0.2, 0.0, 0.0};
    const auto withIons = flash.solve(T, p, brine);
    const auto withoutIons = flash.solve(T, p, water);
    BOOST_REQUIRE_EQUAL(withIons.numPresent(), 3);
    BOOST_REQUIRE_EQUAL(withoutIons.numPresent(), 3);
    checkEquilibrium<5>(eos, T, p, brine, withIons);
    checkEquilibrium<5>(eos, T, p, water, withoutIons);
    BOOST_CHECK_LT(withIons.compositions[F::aqueousPhaseIdx][1],
                   withoutIons.compositions[F::aqueousPhaseIdx][1]);
}

// A little brine in CO2 forms an aqueous phase that holds all the ions.
BOOST_AUTO_TEST_CASE(BrineInCO2)
{
    initFromDeck<Brine>(deckString(4, brineDeck(false, "EXACT")));
    using F = Flash<4>;
    const auto& eos = *Brine::eosRegion(0).cpa();
    const F flash(eos, components<Brine>(), 0);

    const Scalar T = 323.15;
    const Scalar ions = 0.01 * 0.018015268;
    for (const Scalar p : {100e5, 200e5}) {
        const std::array<Scalar, 4> z {0.01, 0.99, ions, ions};
        const auto result = flash.solve(T, p, z);
        BOOST_REQUIRE_EQUAL(result.numPresent(), 2);
        BOOST_CHECK(result.present[F::aqueousPhaseIdx]);
        BOOST_CHECK(result.present[F::vapourPhaseIdx]);
        checkEquilibrium<4>(eos, T, p, z, result);
    }
}


// CO2 at surface conditions, below its pseudo-critical temperature, is vapour,
// on its own and over water. Traces of water and ions stay in the gas rather
// than make an aqueous phase of the gas, from a cold start and from a split
// that has one.
BOOST_AUTO_TEST_CASE(GasBelowPseudoCriticalTemperature)
{
    initFromDeck<BrineOil>(deckString(5, brineDeck(true, "EXACT")));
    using F = Flash<5>;
    const auto& eos = *BrineOil::eosRegion(0).cpa();
    const F flash(eos, components<BrineOil>(), 0);

    const Scalar T = 288.15;
    const Scalar p = 1.01325e5;
    const auto pure = flash.solve(T, p, {0.0, 1.0, 0.0, 0.0, 0.0});
    BOOST_REQUIRE_EQUAL(pure.numPresent(), 1);
    BOOST_CHECK(pure.present[F::vapourPhaseIdx]);

    const std::array<Scalar, 5> water {0.5, 0.5, 0.0, 0.0, 0.0};
    const auto overWater = flash.solve(T, p, water);
    BOOST_REQUIRE_EQUAL(overWater.numPresent(), 2);
    BOOST_CHECK(overWater.present[F::aqueousPhaseIdx]);
    BOOST_CHECK(overWater.present[F::vapourPhaseIdx]);
    checkEquilibrium<5>(eos, T, p, water, overWater);

    const std::array<Scalar, 5> z {1e-10, 1.0, 1e-10, 1e-10, 1e-10};
    const Scalar total = 1.0 + 4e-10;
    const auto cold = flash.solve(T, p, z);
    BOOST_REQUIRE_EQUAL(cold.numPresent(), 1);
    BOOST_REQUIRE(cold.present[F::vapourPhaseIdx]);
    for (int i = 0; i < 5; ++i) {
        BOOST_CHECK_CLOSE(cold.compositions[F::vapourPhaseIdx][i], z[i] / total, 1e-8);
    }

    F::Result start;
    start.present = {true, false, true};
    start.fractions = {0.95, 0.0, 0.05};
    start.compositions[F::oleicPhaseIdx] = {1e-10, 1.0, 1e-10, 0.0, 0.0};
    start.compositions[F::aqueousPhaseIdx] = {1e-10, 1.0, 1e-10, 2e-9, 2e-9};
    const auto warm = flash.solve(T, p, z, &start);
    BOOST_REQUIRE(warm.present == cold.present);
    for (int i = 0; i < 5; ++i) {
        BOOST_CHECK_CLOSE(
            warm.compositions[F::vapourPhaseIdx][i], cold.compositions[F::vapourPhaseIdx][i], 1e-8);
    }

    const auto dense = flash.solve(323.15, 150e5, z);
    BOOST_REQUIRE_EQUAL(dense.numPresent(), 1);
    BOOST_CHECK(dense.present[F::vapourPhaseIdx]);
}

// Brine diluted in CO2 leaves too little water to keep the ions dissolved. Where
// the split with the ions does not converge, the ions join the phase with the
// most water of the split without them, which still makes up the feed.
BOOST_AUTO_TEST_CASE(BrineDilutedInCO2)
{
    initFromDeck<BrineOil>(deckString(5, brineDeck(true, "EXACT")));
    using F = Flash<5>;
    const auto& eos = *BrineOil::eosRegion(0).cpa();
    const F flash(eos, components<BrineOil>(), 0, 1e-6);

    const Scalar m = 0.018015268;
    for (Scalar brine = 1e-3; brine > 1e-8; brine /= 2) {
        const Scalar ions = brine * m / (1 + 2 * m);
        const std::array<Scalar, 5> z {brine / (1 + 2 * m), 1.0 - brine, 1e-10, ions, ions};
        BOOST_TEST_CONTEXT("brine " << brine)
        {
            const auto result = flash.solve(323.15, 60e5, z);
            Scalar total = 0.0;
            for (const Scalar zi : z) {
                total += zi;
            }
            for (int i = 0; i < 5; ++i) {
                Scalar amount = 0.0;
                for (int j = 0; j < F::numPhases; ++j) {
                    amount += result.fractions[j] * result.compositions[j][i];
                }
                BOOST_CHECK_SMALL(amount - z[i] / total, 1e-12);
            }
        }
    }
}

// The split of brine and CO2 of the two-phase flash in test_cpa_flash, from an
// independent implementation of the same equations, and a single aqueous phase
// below CO2 saturation.
BOOST_AUTO_TEST_CASE(AgreesWithTwoPhaseFlash)
{
    initFromDeck<Brine>(deckString(4, brineDeck(false, "EXPLICIT")));
    using F = Flash<4>;
    const auto& eos = *Brine::eosRegion(0).cpa();
    const F flash(eos, components<Brine>(), 0);

    const Scalar T = 323.15;
    const Scalar p = 100e5;
    const std::array<Scalar, 4> z {
        7.161600606735e-01, 2.580363084786e-01, 1.290181542393e-02, 1.290181542393e-02};
    const auto split = flash.solve(T, p, z);
    BOOST_REQUIRE_EQUAL(split.numPresent(), 2);
    BOOST_REQUIRE(split.present[F::aqueousPhaseIdx] && split.present[F::vapourPhaseIdx]);
    constexpr Scalar tolerance = 1e-6;
    BOOST_CHECK_CLOSE(split.fractions[F::aqueousPhaseIdx], 7.524500212929e-01, tolerance);
    const std::array<Scalar, 4> x {
        9.505127330960e-01, 1.519444994919e-02, 1.714640847742e-02, 1.714640847742e-02};
    const std::array<Scalar, 4> y {3.824417280168e-03, 9.961755827198e-01, 0.0, 0.0};
    for (int i = 0; i < 4; ++i) {
        BOOST_CHECK_CLOSE(split.compositions[F::aqueousPhaseIdx][i], x[i], tolerance);
        BOOST_CHECK_CLOSE(split.compositions[F::vapourPhaseIdx][i], y[i], tolerance);
    }

    // Water with 1 mol/kg NaCl and CO2.
    const std::array<Scalar, 4> brine {
        9.519795339815e-01, 1.372013314815e-02, 1.715016643519e-02, 1.715016643519e-02};
    const auto single = flash.solve(T, p, brine);
    BOOST_REQUIRE_EQUAL(single.numPresent(), 1);
    BOOST_CHECK(single.present[F::aqueousPhaseIdx]);
    BOOST_CHECK_EQUAL(single.fractions[F::aqueousPhaseIdx], 1.0);
}

// Splits over temperature, pressure, water, the CO2 share of the rest and
// salinity, with both site-fraction solvers. They include the near-critical
// split of CO2 and n-decane at 373.15 K and 150 bar, a trace of n-decane in
// water, and brine that mostly evaporates into CO2, whose aqueous phase ends
// far above the solubility of salt since there is no solid phase.
BOOST_AUTO_TEST_CASE(Grid)
{
    for (const std::string sites : {"EXACT", "EXPLICIT"}) {
        initFromDeck<BrineOil>(deckString(5, brineDeck(true, sites)));
        const auto& eos = *BrineOil::eosRegion(0).cpa();
        const Flash<5> flash(eos, components<BrineOil>(), 0);
        for (const Scalar T : {323.15, 373.15, 423.15}) {
            for (const Scalar p : {5e5, 50e5, 150e5, 300e5}) {
                for (const Scalar water : {0.001, 0.1, 0.99}) {
                    for (const Scalar share : {0.0, 0.5, 0.9, 0.99}) {
                        for (const Scalar molality : {0.0, 1.0, 4.0}) {
                            const Scalar ions = water * 0.018015268 * molality;
                            const std::array<Scalar, 5> z {
                                water, (1 - water) * share, (1 - water) * (1 - share), ions, ions};
                            BOOST_TEST_CONTEXT(sites << " T " << T << " p " << p << " z " << water
                                                     << " " << share << " " << molality)
                            {
                                const auto result = flash.solve(T, p, z);
                                // Explicit site fractions break the Gibbs-Duhem
                                // relation, which the tangent plane needs.
                                checkEquilibrium<5>(
                                    eos, T, p, z, result, sites == "EXACT" ? 100 : 0);
                            }
                        }
                    }
                }
            }
        }
    }
}

// The derivatives of the phase fractions and compositions agree with central
// differences of the split in the pressure, in the mole numbers of the feed
// and in the temperature, for three, two and one phases, and for brine
// diluted in CO2 and n-decane, whose ions join a phase of the split without
// them.
BOOST_AUTO_TEST_CASE(Derivatives)
{
    initFromDeck<BrineOil>(deckString(5, brineDeck(true, "EXACT")));
    using F = Flash<5>;
    using Eval = Opm::DenseAd::Evaluation<Scalar, 7>;
    const auto& eos = *BrineOil::eosRegion(0).cpa();
    const F flash(eos, components<BrineOil>(), 0, 1e-13);

    checkTraceDerivative(flash, {0.5, 0.3, 0.2, 0.0, 0.0}, 3, 3);

    const Scalar T = 323.15;
    const Scalar ions = 0.5 * 0.018015268;
    struct State
    {
        Scalar p;
        std::array<Scalar, 5> z;
        int phases;
        bool ionsAdded;
    };
    for (const auto& [p, z, phases, ionsAdded] :
         {State {50e5, {0.5, 0.3, 0.2, ions, ions}, 3, false},
          State {100e5, {0.6, 0.39, 1e-4, ions, ions}, 2, false},
          State {150e5, {0.5, 0.05, 0.45, ions, ions}, 2, false},
          State {100e5, {0.95, 0.01, 1e-12, ions, ions}, 1, false},
          State {60e5, {4e-5, 0.9, 0.1, 7e-7, 7e-7}, 2, true}}) {
        BOOST_TEST_CONTEXT("p " << p << " CO2 " << z[1])
        {
            const Eval pEval = Eval::createVariable(p, 0);
            std::array<Eval, 5> zEval;
            for (int k = 0; k < 5; ++k) {
                zEval[k] = Eval::createVariable(z[k], k + 1);
            }
            const auto split = flash.solve(Eval::createVariable(T, 6), pEval, zEval);
            BOOST_REQUIRE_EQUAL(split.result.numPresent(), phases);
            if (ionsAdded) {
                // The ions leave the water of their phase out of equilibrium.
                std::vector<Scalar> lnf;
                for (int j = 0; j < F::numPhases; ++j) {
                    if (split.result.present[j]) {
                        const auto& x = split.result.compositions[j];
                        lnf.push_back(std::log(x[0])
                                      + eos.phaseProperties(T, p, x).lnFugacityCoefficients[0]);
                    }
                }
                BOOST_CHECK_GT(std::abs(lnf[1] - lnf[0]), 1e-6);
            } else {
                checkEquilibrium<5>(eos, T, p, z, split.result, 0);
            }

            for (int q = 0; q < 7; ++q) {
                const Scalar parameter = q == 0 ? p : q == 6 ? T : z[q - 1];
                const Scalar h = (q == 0 || q == 6 ? 1e-6 : 1e-5) * parameter;
                std::array<F::Result, 2> perturbed;
                for (int side = 0; side < 2; ++side) {
                    auto zh = z;
                    Scalar ph = p;
                    Scalar Th = T;
                    (q == 0 ? ph : q == 6 ? Th : zh[q - 1]) += side == 0 ? h : -h;
                    perturbed[side] = flash.solve(Th, ph, zh);
                    BOOST_REQUIRE(perturbed[side].present == split.result.present);
                }
                for (int j = 0; j < F::numPhases; ++j) {
                    if (!split.result.present[j]) {
                        continue;
                    }
                    const Scalar fraction
                        = (perturbed[0].fractions[j] - perturbed[1].fractions[j]) / (2 * h);
                    BOOST_CHECK_SMALL((split.fractions[j].derivative(q) - fraction) * parameter,
                                      1e-8);
                    for (int i = 0; i < 5; ++i) {
                        const Scalar composition
                            = (perturbed[0].compositions[j][i] - perturbed[1].compositions[j][i])
                            / (2 * h);
                        BOOST_CHECK_SMALL((split.compositions[j][i].derivative(q) - composition)
                                              * parameter,
                                          1e-8);
                    }
                }
            }
        }
    }
}

// A split started from that of the feed before it gives the split from
// scratch, over a grid of feeds whose neighbours lie both near and far apart.
BOOST_AUTO_TEST_CASE(WarmStart)
{
    initFromDeck<BrineOil>(deckString(5, brineDeck(true, "EXACT")));
    using F = Flash<5>;
    const auto& eos = *BrineOil::eosRegion(0).cpa();
    const F flash(eos, components<BrineOil>(), 0);
    for (const Scalar T : {323.15, 373.15}) {
        for (const Scalar p : {50e5, 51e5, 150e5, 152e5}) {
            std::optional<F::Result> previous;
            for (const Scalar water : {0.1, 0.12, 0.99, 0.5}) {
                for (const Scalar share : {0.5, 0.55, 0.99, 0.1}) {
                    for (const Scalar molality : {0.0, 1.0}) {
                        const Scalar ions = water * 0.018015268 * molality;
                        const std::array<Scalar, 5> z {
                            water, (1 - water) * share, (1 - water) * (1 - share), ions, ions};
                        BOOST_TEST_CONTEXT("T " << T << " p " << p << " z " << water << " " << share
                                                << " " << molality)
                        {
                            const auto cold = flash.solve(T, p, z);
                            if (previous) {
                                const auto warm = flash.solve(T, p, z, &*previous);
                                BOOST_REQUIRE(warm.present == cold.present);
                                for (int j = 0; j < F::numPhases; ++j) {
                                    BOOST_CHECK_SMALL(warm.fractions[j] - cold.fractions[j], 1e-8);
                                    for (int i = 0; i < 5; ++i) {
                                        BOOST_CHECK_SMALL(warm.compositions[j][i]
                                                              - cold.compositions[j][i],
                                                          1e-8);
                                    }
                                }
                            }
                            previous = cold;
                        }
                    }
                }
            }
        }
    }
}

// With a compositional water phase, the water slot of the fluid system holds the
// aqueous phase of the flash, whose density comes from the equation of state
// and whose viscosity is that of water.
BOOST_AUTO_TEST_CASE(CompositionalWaterPhase)
{
    using FluidSystem = Opm::GenericOilGasWaterFluidSystem<Scalar, 5, true, true>;
    static_assert(FluidSystem::numPhases == 3);
    static_assert(!FluidSystem::waterEnabled);
    auto deck = deckString(5, brineDeck(true, "EXACT") + "PVTW\n 1.0 1.0 4.0e-5 0.55 0 /\n");
    deck.replace(deck.find("GAS\n"), 4, "GAS\nWATER\n");
    initFromDeck<FluidSystem>(deck);
    BOOST_CHECK_EQUAL(FluidSystem::waterComponentIndex(), 0u);
    BOOST_CHECK(!FluidSystem::isGasWat());
    BOOST_CHECK(FluidSystem::eosRegion(0).cpa() != nullptr);

    using F = Flash<5>;
    const auto flash = FluidSystem::threePhaseFlash(0, 1e-10);
    const Scalar T = 323.15;
    const Scalar p = 50e5;
    const Scalar ions = 0.5 * 0.018015268;
    const auto result = flash.solve(T, p, {0.5, 0.3, 0.2, ions, ions});
    BOOST_REQUIRE_EQUAL(result.numPresent(), 3);

    Opm::CompositionalFluidState<Scalar, FluidSystem> fs;
    fs.setTemperature(T);
    FluidSystem::ParameterCache<Scalar> paramCache(0);
    for (int phaseIdx :
         {FluidSystem::oilPhaseIdx, FluidSystem::gasPhaseIdx, FluidSystem::waterPhaseIdx}) {
        fs.setPressure(phaseIdx, p);
        for (int i = 0; i < 5; ++i) {
            fs.setMoleFraction(phaseIdx, i, result.compositions[phaseIdx][i]);
        }
        paramCache.updatePhase(fs, phaseIdx);
        BOOST_CHECK_CLOSE(paramCache.molarVolume(phaseIdx), result.molarVolumes[phaseIdx], 1e-8);
    }
    const auto& region = FluidSystem::eosRegion(0);
    const auto& water = result.compositions[F::aqueousPhaseIdx];
    Scalar molarMass = 0.0;
    Scalar shift = 0.0;
    for (int i = 0; i < 5; ++i) {
        molarMass += water[i] * FluidSystem::molarMass(i);
        shift += water[i] * region.volumeShift(i) * region.cpa()->component(i).b;
    }
    BOOST_CHECK_CLOSE(FluidSystem::density(fs, paramCache, FluidSystem::waterPhaseIdx),
                      molarMass / (result.molarVolumes[F::aqueousPhaseIdx] - shift),
                      1e-8);
    // PVTW without viscosibility.
    BOOST_CHECK_CLOSE(
        FluidSystem::viscosity(fs, paramCache, FluidSystem::waterPhaseIdx), 0.55e-3, 1e-8);
    const Scalar phi
        = FluidSystem::fugacityCoefficient(fs, paramCache, FluidSystem::waterPhaseIdx, 1);
    BOOST_CHECK_GT(phi, 0.0);
}
