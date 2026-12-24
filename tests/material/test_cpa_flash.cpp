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
 * \brief The cubic-plus-association equation of state, and PTFlash on
 *        GenericOilGasWaterFluidSystem with it, for water with CO2, H2S, N2
 *        and CH4, set up directly and from decks, and for brine with CO2.
 *
 * Water has two positive and two negative association sites; CO2 and H2S
 * have one positive site that bonds with water at a temperature-dependent
 * fraction of the water-water strength. The reference splits come from an
 * independent implementation of the same equations.
 */
#include "config.h"

#define BOOST_TEST_MODULE CPAFlash
#include <boost/test/unit_test.hpp>

#include <opm/common/Exceptions.hpp>
#include <opm/material/constraintsolvers/MixtureEnthalpy.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/PTFlashMethod.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/eos/CubicPlusAssociation.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Python/Python.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace
{

using Scalar = double;
using PTFlashMethod = Opm::PTFlashMethod;
constexpr Scalar flashTolerance = 1e-12;

struct ComponentData
{
    Scalar molarMass;
    Scalar criticalTemperature;
    Scalar criticalPressure;
    Scalar criticalDensity;
    Scalar acentricFactor;
    Scalar a0;
    Scalar c1;
    Scalar b;
};

const std::map<std::string, ComponentData>&
componentTable()
{
    static const std::map<std::string, ComponentData> table {
        {"H2O", {0.018015268, 647.096, 22064000.0, 322.0, 0.3442920843, 0.12277, 0.6736, 1.452e-5}},
        {"CO2", {0.0440098, 304.1282, 7377300.0, 467.600001282, 0.22394, 0.35079, 0.7602, 2.72e-5}},
        {"H2S", {0.03408088, 373.1, 9000000.0, 347.2841672, 0.1005, 0.44505, 0.60265, 2.85e-5}},
        {"N2", {0.02801348, 126.192, 3395800.0, 313.3, 0.0372, 0.138063, 0.5136, 2.64e-5}},
        {"CH4",
         {0.0160428, 190.564, 4599200.0, 162.660002678, 0.01142, 0.232038, 0.44718, 2.91e-5}},
    };
    return table;
}

template <class EOS>
std::pair<typename EOS::TemperaturePolynomial, typename EOS::TemperaturePolynomial>
pairParameters(const std::string& a, const std::string& b)
{
    using Polynomial = typename EOS::TemperaturePolynomial;
    const auto is = [&](const char* first, const char* second) {
        return (a == first && b == second) || (a == second && b == first);
    };
    // Binary interaction, then the solvation factor of the pair.
    if (is("H2O", "CO2")) {
        return {Polynomial {304.1282, {-1.04175, 1.65215, -0.515}},
                Polynomial {304.1282, {-0.6904, 0.8061}}};
    }
    if (is("H2O", "H2S")) {
        return {Polynomial {373.1, {-0.311971, 0.873717, -0.379876}},
                Polynomial {373.1, {-0.6865, 1.1472}}};
    }
    if (is("H2O", "N2")) {
        return {Polynomial {126.192, {5.275865, -8.30813, 4.2075455, -0.844736, 0.0578675}}, {}};
    }
    if (is("H2O", "CH4")) {
        return {Polynomial {190.564, {-1.817027, 1.73109, -0.364714}}, {}};
    }
    const std::map<std::pair<std::string, std::string>, Scalar> constant {
        {{"CO2", "H2S"}, 0.1},
        {{"CO2", "N2"}, -0.0712},
        {{"CO2", "CH4"}, 0.1},
        {{"H2S", "N2"}, 0.1499},
        {{"H2S", "CH4"}, 0.0852},
        {{"N2", "CH4"}, 0.0393},
    };
    for (const auto& [names, k] : constant) {
        if (is(names.first.c_str(), names.second.c_str())) {
            return {Polynomial {1.0, {k}}, {}};
        }
    }
    return {};
}

template <class FluidSystem>
void
configure(const std::array<std::string, FluidSystem::numComponents>& names,
          const typename FluidSystem::CPA::SiteFractionSolver solver,
          const typename FluidSystem::CPA::Cubic cubic = FluidSystem::CPA::Cubic::SRK)
{
    using EOS = typename FluidSystem::CPA;
    EOS eos;
    eos.setCubic(cubic);
    eos.setSiteFractionSolver(solver);
    FluidSystem::init();
    for (unsigned i = 0; i < names.size(); ++i) {
        const auto& c = componentTable().at(names[i]);
        // The critical volume in m^3/kmol.
        FluidSystem::addComponent(
            typename FluidSystem::ComponentParam {names[i],
                                                  c.molarMass,
                                                  c.criticalTemperature,
                                                  c.criticalPressure,
                                                  1e3 * c.molarMass / c.criticalDensity,
                                                  c.acentricFactor});
        eos.setComponent(i, {c.criticalTemperature, c.a0, c.c1, c.b});
        if (names[i] == "H2O") {
            eos.setAssociation(i, 2003.2, 0.0692);
            eos.addSites(i, 2, EOS::SiteType::Positive);
            eos.addSites(i, 2, EOS::SiteType::Negative);
        }
    }
    for (unsigned i = 0; i < names.size(); ++i) {
        for (unsigned j = i + 1; j < names.size(); ++j) {
            const auto [kij, solvation] = pairParameters<EOS>(names[i], names[j]);
            eos.setBinaryInteraction(i, j, kij);
            if (!solvation.coefficients.empty()) {
                const unsigned water = names[i] == "H2O" ? i : j;
                const unsigned solvent = water == i ? j : i;
                eos.addSites(solvent, 1, EOS::SiteType::Positive);
                typename EOS::CrossAssociation rule;
                rule.rule = EOS::CrossAssociation::Rule::ScaledSelf;
                rule.reference = water;
                rule.factor = solvation;
                eos.setCrossAssociation(i, j, rule);
            }
        }
    }
    FluidSystem::setCpa(eos);
}

template <class FluidSystem>
struct Split
{
    Scalar L;
    std::array<Scalar, FluidSystem::numComponents> x;
    std::array<Scalar, FluidSystem::numComponents> y;
    Scalar liquidZ;
    Scalar vapourZ;
    bool singlePhase;
};

template <class FluidSystem>
Split<FluidSystem>
flash(const Scalar T, const Scalar p, const std::array<Scalar, FluidSystem::numComponents>& z)
{
    constexpr int numComponents = FluidSystem::numComponents;
    using FluidState = Opm::CompositionalFluidState<Scalar, FluidSystem>;
    FluidState fs;
    fs.setPressure(FluidSystem::oilPhaseIdx, p);
    fs.setPressure(FluidSystem::gasPhaseIdx, p);
    fs.setTemperature(T);
    for (int i = 0; i < numComponents; ++i) {
        fs.setMoleFraction(i, z[i]);
    }
    for (int i = 0; i < numComponents; ++i) {
        fs.setKvalue(i, fs.wilsonK_(i));
    }
    fs.setLvalue(-1.0);
    Split<FluidSystem> split;
    split.singlePhase = Opm::PTFlash<Scalar, FluidSystem>::flash_solve_scalar(
        fs, PTFlashMethod::SsiNewton, flashTolerance);
    split.L = fs.L();
    typename FluidSystem::template ParameterCache<Scalar> cache(0);
    for (int i = 0; i < numComponents; ++i) {
        split.x[i] = fs.moleFraction(FluidSystem::oilPhaseIdx, i);
        split.y[i] = fs.moleFraction(FluidSystem::gasPhaseIdx, i);
    }
    cache.updatePhase(fs, FluidSystem::oilPhaseIdx);
    cache.updatePhase(fs, FluidSystem::gasPhaseIdx);
    const Scalar RT = Opm::Constants<Scalar>::R * T;
    split.liquidZ = p * cache.molarVolume(FluidSystem::oilPhaseIdx) / RT;
    split.vapourZ = p * cache.molarVolume(FluidSystem::gasPhaseIdx) / RT;
    return split;
}

template <class FluidSystem>
void
checkSplit(const Split<FluidSystem>& split, const Split<FluidSystem>& reference)
{
    constexpr Scalar tolerance = 1e-8;
    BOOST_CHECK(!split.singlePhase);
    BOOST_CHECK_CLOSE(split.L, reference.L, 100 * tolerance);
    for (int i = 0; i < FluidSystem::numComponents; ++i) {
        BOOST_CHECK_CLOSE(split.x[i], reference.x[i], 100 * tolerance);
        BOOST_CHECK_CLOSE(split.y[i], reference.y[i], 100 * tolerance);
    }
    BOOST_CHECK_CLOSE(split.liquidZ, reference.liquidZ, 100 * tolerance);
    BOOST_CHECK_CLOSE(split.vapourZ, reference.vapourZ, 100 * tolerance);
}

using WaterCO2 = Opm::GenericOilGasWaterFluidSystem<Scalar, 2, false>;
using Ternary = Opm::GenericOilGasWaterFluidSystem<Scalar, 3, false>;
using Solver2 = WaterCO2::CPA::SiteFractionSolver;
using Solver3 = Ternary::CPA::SiteFractionSolver;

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

} // namespace

BOOST_AUTO_TEST_CASE(WaterCO2Split)
{
    configure<WaterCO2>({"H2O", "CO2"}, Solver2::Exact);
    checkSplit(flash<WaterCO2>(323.15, 100e5, {0.5, 0.5}),
               {5.086337462832e-01,
                {0.979216473083, 0.020783526917},
                {0.003942999461, 0.996057000539},
                6.920295661332e-02,
                4.403662314477e-01,
                false});

    configure<WaterCO2>({"H2O", "CO2"}, Solver2::ExplicitSolvation);
    checkSplit(flash<WaterCO2>(323.15, 100e5, {0.5, 0.5}),
               {5.088613499674e-01,
                {0.978765574556, 0.021234425444},
                {0.003958206975, 0.996041793025},
                6.923607463874e-02,
                4.354420459579e-01,
                false});
    checkSplit(flash<WaterCO2>(303.15, 50e5, {0.5, 0.5}),
               {5.091729639744e-01,
                {0.980648456317, 0.019351543683},
                {0.001386066435, 0.998613933565},
                3.636432125644e-02,
                7.246429644853e-01,
                false});
    checkSplit(flash<WaterCO2>(373.15, 200e5, {0.7, 0.3}),
               {7.088046488797e-01,
                {0.979543351708, 0.020456648292},
                {0.019557724766, 0.980442275234},
                1.240515941411e-01,
                5.984974113832e-01,
                false});
}

BOOST_AUTO_TEST_CASE(TernarySplits)
{
    configure<Ternary>({"H2O", "CO2", "CH4"}, Solver3::Exact);
    checkSplit(flash<Ternary>(323.15, 100e5, {0.5, 0.3, 0.2}),
               {5.052944275699e-01,
                {9.871693867220e-01, 1.213221564780e-02, 6.983976301815e-04},
                {0.002403065354, 0.594029409444, 0.403567525202},
                6.862231063048e-02,
                7.530405201907e-01,
                false});

    configure<Ternary>({"H2O", "H2S", "N2"}, Solver3::ExplicitSolvation);
    checkSplit(flash<Ternary>(350.0, 80e5, {0.6, 0.3, 0.1}),
               {6.188042750261e-01,
                {9.635009420318e-01, 3.622226663182e-02, 2.767913363749e-04},
                {0.009920095718, 0.728196798577, 0.261883105705},
                5.323371127607e-02,
                7.586470652440e-01,
                false});

    configure<Ternary>({"H2O", "H2S", "N2"}, Solver3::Exact);
    checkSplit(flash<Ternary>(350.0, 80e5, {0.6, 0.3, 0.1}),
               {6.176167379561e-01,
                {9.653185669799e-01, 3.441009287118e-02, 2.713401488969e-04},
                {0.009945768947, 0.728974770491, 0.261079460562},
                5.312375612517e-02,
                7.591011697677e-01,
                false});
}

BOOST_AUTO_TEST_CASE(SinglePhase)
{
    configure<WaterCO2>({"H2O", "CO2"}, Solver2::Exact);
    // Less CO2 than the aqueous phase dissolves, and less water than the
    // CO2-rich phase holds.
    const auto liquid = flash<WaterCO2>(323.15, 100e5, {0.99, 0.01});
    BOOST_CHECK(liquid.singlePhase);
    BOOST_CHECK_EQUAL(liquid.L, 1.0);
    const auto vapour = flash<WaterCO2>(323.15, 100e5, {0.002, 0.998});
    BOOST_CHECK(vapour.singlePhase);
    BOOST_CHECK_EQUAL(vapour.L, 0.0);
}

// At constant temperature and pressure, sum_i x_i d ln(phi_i) = 0 for any
// change of composition, and sum_i x_i d ln(phi_i) / dp = (Z - 1) / p. Both
// hold for the exact site fractions, with either cubic, and test the
// derivatives of the molar volume and the site fractions through the fugacity
// coefficients.
BOOST_AUTO_TEST_CASE(GibbsDuhem)
{
    for (const auto cubic : {Ternary::CPA::Cubic::SRK, Ternary::CPA::Cubic::PR}) {
        configure<Ternary>({"H2O", "CO2", "CH4"}, Solver3::Exact, cubic);
        using Evaluation = Opm::DenseAd::Evaluation<Scalar, 4>;
        const Scalar T = 323.15;
        const Scalar p = 100e5;
        const std::vector<std::array<Scalar, 3>> compositions {
            {9.871693867220e-01, 1.213221564780e-02, 6.983976301815e-04},
            {0.002403065354, 0.594029409444, 0.403567525202},
            {0.5, 0.3, 0.2},
        };
        for (const auto& composition : compositions) {
            std::array<Evaluation, 3> x;
            for (int i = 0; i < 3; ++i) {
                x[i] = Evaluation::createVariable(composition[i], i);
            }
            const auto pEval = Evaluation::createVariable(p, 3);
            const auto props
                = Ternary::eosRegion(0).cpa()->phaseProperties(Evaluation(T), pEval, x);
            const Scalar Z = p * props.molarVolume.value() / (Opm::Constants<Scalar>::R * T);
            Scalar pressureSum = 0.0;
            for (int i = 0; i < 3; ++i) {
                pressureSum += composition[i] * props.lnFugacityCoefficients[i].derivative(3);
            }
            BOOST_CHECK_CLOSE(pressureSum, (Z - 1.0) / p, 1e-6);
            for (int j = 1; j < 3; ++j) {
                Scalar sum = 0.0;
                Scalar scale = 0.0;
                for (int i = 0; i < 3; ++i) {
                    const auto& lnPhi = props.lnFugacityCoefficients[i];
                    const Scalar term
                        = composition[i] * (lnPhi.derivative(j) - lnPhi.derivative(0));
                    sum += term;
                    scale += std::abs(term);
                }
                BOOST_CHECK_SMALL(sum, 1e-9 * scale);
            }
        }
    }
}

// The derivatives of the fugacity coefficients against central differences,
// for both site fraction solvers and on both sides of the split.
BOOST_AUTO_TEST_CASE(FugacityDerivatives)
{
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, 5>;
    for (const auto solver : {Solver3::Exact, Solver3::ExplicitSolvation}) {
        configure<Ternary>({"H2O", "H2S", "N2"}, solver);
        const auto& eos = *Ternary::eosRegion(0).cpa();
        const std::array<Scalar, 5> base {350.0, 80e5, 0.6, 0.3, 0.1};
        for (const auto& composition : {std::array<Scalar, 3> {0.96, 0.035, 0.005},
                                        std::array<Scalar, 3> {0.01, 0.73, 0.26}}) {
            auto point = base;
            std::copy(composition.begin(), composition.end(), point.begin() + 2);
            const auto evaluate = [&](const std::array<Scalar, 5>& at) {
                std::array<Scalar, 3> x {at[2], at[3], at[4]};
                return eos.phaseProperties(at[0], at[1], x).lnFugacityCoefficients;
            };
            std::array<Evaluation, 3> x;
            for (int i = 0; i < 3; ++i) {
                x[i] = Evaluation::createVariable(point[2 + i], 2 + i);
            }
            const auto props = eos.phaseProperties(Evaluation::createVariable(point[0], 0),
                                                   Evaluation::createVariable(point[1], 1),
                                                   x);
            for (int var = 0; var < 5; ++var) {
                const Scalar h = 1e-6 * (var < 2 ? point[var] : 1.0);
                auto plus = point;
                auto minus = point;
                plus[var] += h;
                minus[var] -= h;
                const auto lnPhiPlus = evaluate(plus);
                const auto lnPhiMinus = evaluate(minus);
                for (int i = 0; i < 3; ++i) {
                    const Scalar difference = (lnPhiPlus[i] - lnPhiMinus[i]) / (2 * h);
                    const Scalar derivative = props.lnFugacityCoefficients[i].derivative(var);
                    BOOST_CHECK_MESSAGE(std::abs(derivative - difference)
                                            <= 1e-6 * std::max(std::abs(difference), 1e-8 / h),
                                        "d ln(phi_" << i << ") / d var " << var << ": "
                                                    << derivative << " against " << difference);
                }
            }
        }
    }
}

// The derivatives PTFlash::solve() gives the split, with respect to pressure,
// temperature and the overall composition, against central differences of the
// scalar flash.
BOOST_AUTO_TEST_CASE(FlashDerivatives)
{
    configure<Ternary>({"H2O", "CO2", "CH4"}, Solver3::Exact);
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, 4>;
    using FluidState = Opm::CompositionalFluidState<Evaluation, Ternary>;
    const std::array<Scalar, 4> point {100e5, 323.15, 0.5, 0.3};

    FluidState fs;
    const auto p = Evaluation::createVariable(point[0], 0);
    fs.setPressure(Ternary::oilPhaseIdx, p);
    fs.setPressure(Ternary::gasPhaseIdx, p);
    fs.setTemperature(Evaluation::createVariable(point[1], 1));
    const auto z0 = Evaluation::createVariable(point[2], 2);
    const auto z1 = Evaluation::createVariable(point[3], 3);
    fs.setMoleFraction(0, z0);
    fs.setMoleFraction(1, z1);
    fs.setMoleFraction(2, 1.0 - z0 - z1);
    for (int i = 0; i < 3; ++i) {
        fs.setKvalue(i, fs.wilsonK_(i));
    }
    fs.setLvalue(-1.0);
    const bool singlePhase = Opm::PTFlash<Scalar, Ternary, /*isThermal=*/true>::solve(
        fs, PTFlashMethod::SsiNewton, flashTolerance);
    BOOST_REQUIRE(!singlePhase);

    const auto unknowns = [](const Split<Ternary>& split) {
        return std::array<Scalar, 7> {
            split.x[0], split.x[1], split.x[2], split.y[0], split.y[1], split.y[2], split.L};
    };
    const auto scalarFlash = [&](const std::array<Scalar, 4>& at) {
        return unknowns(flash<Ternary>(at[1], at[0], {at[2], at[3], 1.0 - at[2] - at[3]}));
    };
    std::array<Evaluation, 7> computed;
    for (int i = 0; i < 3; ++i) {
        computed[i] = fs.moleFraction(Ternary::oilPhaseIdx, i);
        computed[3 + i] = fs.moleFraction(Ternary::gasPhaseIdx, i);
    }
    computed[6] = fs.L();

    for (int var = 0; var < 4; ++var) {
        const Scalar h = var == 0 ? 1e3 : (var == 1 ? 1e-2 : 1e-5);
        auto plus = point;
        auto minus = point;
        plus[var] += h;
        minus[var] -= h;
        const auto up = scalarFlash(plus);
        const auto down = scalarFlash(minus);
        for (int k = 0; k < 7; ++k) {
            const Scalar difference = (up[k] - down[k]) / (2 * h);
            const Scalar derivative = computed[k].derivative(var);
            BOOST_CHECK_MESSAGE(std::abs(derivative - difference)
                                    <= 1e-5 * std::abs(difference) + 1e-11 / h,
                                "unknown " << k << ", variable " << var << ": " << derivative
                                           << " against " << difference);
        }
    }
}

// The site balance and the volume of liquid and vapour water converge in
// float, to its precision.
BOOST_AUTO_TEST_CASE(ExactSolveInFloat)
{
    const auto properties = []<class S>(S, const Scalar p) {
        using EOS = Opm::CubicPlusAssociation<S, 1>;
        const auto& water = componentTable().at("H2O");
        EOS eos;
        eos.setCubic(EOS::Cubic::SRK);
        eos.setSiteFractionSolver(EOS::SiteFractionSolver::Exact);
        eos.setComponent(0, {S(water.criticalTemperature), S(water.a0), S(water.c1), S(water.b)});
        eos.setAssociation(0, S(2003.2), S(0.0692));
        eos.addSites(0, 2, EOS::SiteType::Positive);
        eos.addSites(0, 2, EOS::SiteType::Negative);
        return eos.phaseProperties(S(323.15), S(p), std::array<S, 1> {S(1.0)});
    };
    for (const Scalar p : {100e5, 0.05e5}) {
        BOOST_TEST_CONTEXT("p " << p)
        {
            const auto reference = properties(Scalar {}, p);
            const auto single = properties(float {}, p);
            BOOST_CHECK_CLOSE(single.molarVolume, reference.molarVolume, 1e-4);
            // The difference of the logarithms is the relative error of the fugacity.
            const Scalar difference
                = single.lnFugacityCoefficients[0] - reference.lnFugacityCoefficients[0];
            BOOST_CHECK_SMALL(difference, 1e-5);
        }
    }
}

// The stable volume root changes near 373.07765 K at 1 bar. The central
// difference used for an AD state straddles that change at both test points.
BOOST_AUTO_TEST_CASE(DepartureEnthalpyNearBoiling)
{
    configure<WaterCO2>({"H2O", "CO2"}, Solver2::Exact);
    using Enthalpy = Opm::MixtureEnthalpy<Scalar, WaterCO2>;
    using Eval = Opm::DenseAd::Evaluation<Scalar, 1>;
    constexpr auto phase = WaterCO2::oilPhaseIdx;
    const auto state = []<class Value>(const Value& T) {
        Opm::CompositionalFluidState<Value, WaterCO2> fs;
        fs.setTemperature(T);
        fs.setPressure(phase, 1e5);
        fs.setMoleFraction(phase, 0, 1.0);
        fs.setMoleFraction(phase, 1, 0.0);
        return fs;
    };

    const Opm::CpTable<Scalar, 2> cp {};
    for (const Scalar T : {373.07755, 373.07775}) {
        const auto reference = Enthalpy::phaseResidualEnthalpy(state(T), phase);
        const auto departure = Enthalpy::departurePhaseEnthalpy(
            state(Eval::createVariable(T, 0)), phase, cp);
        BOOST_CHECK_CLOSE_FRACTION(Enthalpy::departurePhaseEnthalpy(state(T), phase, cp),
                                   reference, 1e-6);
        BOOST_CHECK_CLOSE_FRACTION(departure.value(), reference, 1e-6);

        // A narrower stencil stays on one side of the transition.
        constexpr Scalar h = 5e-5;
        const auto derivative = (Enthalpy::phaseResidualEnthalpy(state(T + h), phase)
                                 - Enthalpy::phaseResidualEnthalpy(state(T - h), phase)) / (2 * h);
        BOOST_CHECK_CLOSE_FRACTION(departure.derivative(0), derivative, 1e-5);
    }
}

// Without association sites, the equation from the deck is its cubic: the
// same critical properties, acentric factors, OMEGAA, OMEGAB, BIC and SSHIFT,
// and the same residual enthalpies. At 2000 K the Soave factor of CO2 is
// negative. Where the cubic has three roots, it gives the oil the smallest and
// the gas the largest, while both phases of CPA take the one with the lower
// Gibbs energy.
BOOST_AUTO_TEST_CASE(DeckCubicWithoutAssociation)
{
    const std::string components = R"(
CNAMES
 CO2 C1 C16 /
MW
 44.01 16.04 226.45 /
TCRIT
 304.13 190.56 723.0 /
PCRIT
 73.77 45.99 14.0 /
VCRIT
 0.0941 0.0986 0.9690 /
ACF
 0.2239 0.0114 0.7420 /
BIC
 0.10 0.12 0.05 /
SSHIFT
 -0.05 -0.15 0.08 /
OMEGAA
 0.4570 1* 0.4580 /
OMEGAB
 1* 0.0778 0.0779 /
)";
    const std::array<Scalar, 3> x {0.10, 0.30, 0.60};
    const std::array<Scalar, 3> y {0.30, 0.68, 0.02};

    const auto initialize = [&components](const std::string& eos, const bool cpa) {
        const std::string eosKeywords
            = eos == "PRCORR" ? "EOS\n PR /\nPRCORR\n" : "EOS\n " + eos + " /\n";
        initFromDeck<Ternary>(deckString(3, components + eosKeywords + (cpa ? "CPA\n/\n" : "")));
        BOOST_REQUIRE((Ternary::eosRegion(0).cpa() != nullptr) == cpa);
    };

    struct Properties
    {
        std::array<Scalar, 2> molarVolume;
        std::array<Scalar, 2> correctedMolarVolume;
        std::array<std::array<Scalar, 3>, 2> fugacityCoefficients;
        std::array<Scalar, 2> residualEnthalpy;
        std::array<Scalar, 2> departureEnthalpy;
    };
    // The mole fractions take the molar masses of the fluid system.
    const auto evaluate = [](const Scalar T,
                             const Scalar p,
                             const std::array<Scalar, 3>& oil,
                             const std::array<Scalar, 3>& gas) {
        Opm::CompositionalFluidState<Scalar, Ternary> fs;
        fs.setPressure(Ternary::oilPhaseIdx, p);
        fs.setPressure(Ternary::gasPhaseIdx, p);
        fs.setTemperature(T);
        for (int i = 0; i < 3; ++i) {
            fs.setMoleFraction(Ternary::oilPhaseIdx, i, oil[i]);
            fs.setMoleFraction(Ternary::gasPhaseIdx, i, gas[i]);
        }
        Ternary::ParameterCache<Scalar> cache(0);
        Properties properties;
        for (const int phase : {Ternary::oilPhaseIdx, Ternary::gasPhaseIdx}) {
            cache.updatePhase(fs, phase);
            properties.molarVolume[phase] = cache.molarVolume(phase);
            properties.correctedMolarVolume[phase] = cache.correctedMolarVolume(phase);
            for (int i = 0; i < 3; ++i) {
                properties.fugacityCoefficients[phase][i]
                    = Ternary::fugacityCoefficient(fs, cache, phase, i);
            }
            properties.residualEnthalpy[phase]
                = Opm::MixtureEnthalpy<Scalar, Ternary>::phaseResidualEnthalpy(fs, phase);
            // Without heat capacities the departure enthalpy is its residual part.
            properties.departureEnthalpy[phase]
                = Opm::MixtureEnthalpy<Scalar, Ternary>::departurePhaseEnthalpy(
                    fs, phase, Opm::CpTable<Scalar, 3> {});
        }
        return properties;
    };

    // The phase of CPA against a phase of the cubic.
    const auto checkSame =
        [](const Properties& cpa, const int phase, const Properties& cubic, const int cubicPhase) {
            constexpr Scalar tolerance = 1e-9;
            BOOST_CHECK_CLOSE(cpa.molarVolume[phase], cubic.molarVolume[cubicPhase], tolerance);
            BOOST_CHECK_CLOSE(
                cpa.correctedMolarVolume[phase], cubic.correctedMolarVolume[cubicPhase], tolerance);
            BOOST_CHECK_CLOSE(
                cpa.residualEnthalpy[phase], cubic.residualEnthalpy[cubicPhase], tolerance);
            // The AD temperature derivative for CPA, the closed form for the cubic.
            BOOST_CHECK_CLOSE(
                cpa.departureEnthalpy[phase], cubic.departureEnthalpy[cubicPhase], 1e-5);
            for (int i = 0; i < 3; ++i) {
                BOOST_CHECK_CLOSE(cpa.fugacityCoefficients[phase][i],
                                  cubic.fugacityCoefficients[cubicPhase][i],
                                  tolerance);
            }
        };

    for (const std::string eos : {"PR", "PRCORR", "SRK"}) {
        for (const Scalar T : {350.0, 2000.0}) {
            BOOST_TEST_CONTEXT(eos << " T " << T)
            {
                initialize(eos, false);
                const auto cubic = evaluate(T, 150e5, x, y);
                initialize(eos, true);
                const auto cpa = evaluate(T, 150e5, x, y);
                for (const int phase : {Ternary::oilPhaseIdx, Ternary::gasPhaseIdx}) {
                    checkSame(cpa, phase, cubic, phase);
                }
            }
        }
    }

    // Pure CO2 at 280 K and 50 bar, above its vapour pressure, is a liquid. The
    // vapour root that the Peng-Robinson cubic gives the gas there is
    // metastable: its fugacity is higher.
    const std::array<Scalar, 3> co2 {1.0, 0.0, 0.0};
    for (const std::string eos : {"PR", "PRCORR"}) {
        BOOST_TEST_CONTEXT(eos << " liquid CO2")
        {
            initialize(eos, false);
            const auto cubic = evaluate(280.0, 50e5, co2, co2);
            initialize(eos, true);
            const auto cpa = evaluate(280.0, 50e5, co2, co2);
            BOOST_CHECK_GT(cubic.molarVolume[Ternary::gasPhaseIdx],
                           3 * cubic.molarVolume[Ternary::oilPhaseIdx]);
            BOOST_CHECK_GT(cubic.fugacityCoefficients[Ternary::gasPhaseIdx][0],
                           cubic.fugacityCoefficients[Ternary::oilPhaseIdx][0]);
            for (const int phase : {Ternary::oilPhaseIdx, Ternary::gasPhaseIdx}) {
                checkSame(cpa, phase, cubic, Ternary::oilPhaseIdx);
            }
        }
    }
}

// The water and gas-water parameters of the ePR-CPA equation of state of
// W. Xiong et al., Int. J. Hydrogen Energy 179 (2025) 151656: water from
// Table 2, the binary interaction coefficients and solvation factors with
// water from Table 6, in the reduced temperature of the gas. The gases take
// their Peng-Robinson parameters from the critical properties.
const std::string paperWater = R"(
CPACOMP
 H2O 2 2 1* 2007.0 0.0670 1.45 0.0145 0.5990 /
 CO2 1* 1 /
/
CPACROSS
 CO2 H2O SOLVATION -0.4683 0.592 /
/
)";

BOOST_AUTO_TEST_CASE(DeckPaperParameters)
{
    const std::string waterCO2 = R"(
CNAMES
 H2O CO2 /
EOS
 PR /
MW
 18.015268 44.0098 /
TCRIT
 647.096 304.1282 /
PCRIT
 220.64 73.773 /
VCRIT
 0.05594716 0.09411866 /
ACF
 0.3442920843 0.22394 /
CPABIC
 CO2 H2O -0.7765267 1.2879732 -0.4054684 /
/
)" + paperWater;

    initFromDeck<WaterCO2>(deckString(2, waterCO2 + "CPA\n EXPLICIT /\n"));
    checkSplit(flash<WaterCO2>(323.15, 100e5, {0.5, 0.5}),
               {5.089931326609e-01,
                {9.785067511643e-01, 2.149324883565e-02},
                {3.964880176809e-03, 9.960351198232e-01},
                6.873037949913e-02,
                4.267849713554e-01,
                false});

    initFromDeck<WaterCO2>(deckString(2, waterCO2 + "CPA\n EXACT /\n"));
    checkSplit(flash<WaterCO2>(323.15, 100e5, {0.5, 0.5}),
               {5.087647384573e-01,
                {9.789515082358e-01, 2.104849176416e-02},
                {3.957354249993e-03, 9.960426457500e-01},
                6.869907048283e-02,
                4.302640293528e-01,
                false});

    // A constant BIC for CO2 and CH4, which keep their cubic interaction.
    const std::string waterCO2CH4 = R"(
CNAMES
 H2O CO2 CH4 /
EOS
 PR /
MW
 18.015268 44.0098 16.0428 /
TCRIT
 647.096 304.1282 190.564 /
PCRIT
 220.64 73.773 45.992 /
VCRIT
 0.05594716 0.09411866 0.09862840 /
ACF
 0.3442920843 0.22394 0.01142 /
BIC
 0.0 0.0 0.1 /
CPABIC
 CO2 H2O -0.7765267 1.2879732 -0.4054684 /
 CH4 H2O -1.7968327 1.785988 -0.374871 /
/
CPA
 EXPLICIT /
)" + paperWater;

    initFromDeck<Ternary>(deckString(3, waterCO2CH4));
    checkSplit(flash<Ternary>(323.15, 100e5, {0.5, 0.3, 0.2}),
               {5.054907837032e-01,
                {9.867965701096e-01, 1.249920667009e-02, 7.042232203123e-04},
                {2.393137237183e-03, 5.938853241684e-01, 4.037215385944e-01},
                6.814473017592e-02,
                7.265613804238e-01,
                false});
}

namespace
{

using Brine = Opm::GenericOilGasWaterFluidSystem<Scalar, 4, false>;

// CO2 and the ions of the ePR-CPA (DH + Born) equation of state of W. Xiong et
// al., Int. J. Hydrogen Energy 179 (2025) 151656: Na+ and Cl- from Table 2,
// with the volume translation c as SSHIFT c / b, the Born radii of eq. 17, the
// water-ion and CO2-ion interaction coefficients of Table 5 in the reduced
// temperature of the molecule and the g-factor of water of eq. 24. Water has
// a polarizability volume of 1.4497 A^3 and a dipole moment of 1.855 D.
const std::string paperBrine = R"(
CNAMES
 H2O CO2 NA CL /
EOS
 PR /
MW
 18.015268 44.0098 22.98977 35.453 /
TCRIT
 647.096 304.1282 647.096 647.096 /
PCRIT
 220.64 73.773 220.64 220.64 /
VCRIT
 0.05594716 0.09411866 0.05594716 0.05594716 /
ACF
 0.3442920843 0.22394 0.3442920843 0.3442920843 /
SSHIFT
 0 0 0.8976081698468154 0.6144013634426928 /
CPACOMP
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
)";

// Water with 1 mol/kg NaCl and CO2 at 323.15 K and 100 bar.
const std::array<Scalar, 4> brine {
    9.519795339815e-01, 1.372013314815e-02, 1.715016643519e-02, 1.715016643519e-02};

} // namespace

// The split of brine and CO2, against an independent implementation of the
// same equations. The ions stay in the liquid, and with them a single phase is
// liquid.
BOOST_AUTO_TEST_CASE(DeckBrine)
{
    initFromDeck<Brine>(deckString(4, paperBrine + "CPA\n EXPLICIT /\n"));
    BOOST_CHECK(!Brine::isNonVolatile(0) && !Brine::isNonVolatile(1));
    BOOST_CHECK(Brine::isNonVolatile(2) && Brine::isNonVolatile(3));

    // 1 mol of NaCl and 20 mol of CO2 per kg of water.
    const auto split = flash<Brine>(
        323.15,
        100e5,
        {7.161600606735e-01, 2.580363084786e-01, 1.290181542393e-02, 1.290181542393e-02});
    checkSplit(split,
               {7.524500212929e-01,
                {9.505127330960e-01, 1.519444994919e-02, 1.714640847742e-02, 1.714640847742e-02},
                {3.824417280168e-03, 9.961755827198e-01, 0.0, 0.0},
                7.055525390089e-02,
                4.271368217021e-01,
                false});
    BOOST_CHECK_EQUAL(split.y[2], 0.0);
    BOOST_CHECK_EQUAL(split.y[3], 0.0);

    // The density with the volume translation of the ions.
    Opm::CompositionalFluidState<Scalar, Brine> fs;
    fs.setPressure(Brine::oilPhaseIdx, 100e5);
    fs.setTemperature(323.15);
    Scalar molarMass = 0.0;
    for (int i = 0; i < 4; ++i) {
        fs.setMoleFraction(Brine::oilPhaseIdx, i, split.x[i]);
        molarMass += split.x[i] * Brine::molarMass(i);
    }
    Brine::ParameterCache<Scalar> cache(0);
    cache.updatePhase(fs, Brine::oilPhaseIdx);
    BOOST_CHECK_CLOSE(
        molarMass / cache.correctedMolarVolume(Brine::oilPhaseIdx), 1.036253685384e+03, 1e-6);

    // 0.3 mol of CO2 per kg of the same brine dissolves.
    const auto single = flash<Brine>(
        323.15,
        100e5,
        {9.602134441719e-01, 5.189550760188e-03, 1.729850253396e-02, 1.729850253396e-02});
    BOOST_CHECK(single.singlePhase);
    BOOST_CHECK_EQUAL(single.L, 1.0);
}

// The molar volume, the static permittivity and the fugacity coefficients
// against the independent implementation, and the mean ionic activity and
// osmotic coefficients of NaCl at 298.15 K and 1 bar. Those are 0.657 and
// 0.936 at 1 mol/kg, and 0.714 and 1.045 at 3 mol/kg, in the measurements
// tabulated by R.A. Robinson and R.H. Stokes, Electrolyte Solutions (1959).
BOOST_AUTO_TEST_CASE(BrineFugacities)
{
    initFromDeck<Brine>(deckString(4, paperBrine + "CPA\n EXPLICIT /\n"));
    const auto& eos = *Brine::eosRegion(0).cpa();
    constexpr Scalar tolerance = 1e-8;
    struct State
    {
        Scalar T;
        Scalar p;
        std::array<Scalar, 4> x;
        Scalar v;
        Scalar permittivity;
        std::array<Scalar, 4> lnPhi;
    };
    const std::array<State, 2> states {
        State {323.15,
               100e5,
               brine,
               1.892882933690e-05,
               6.092625154292e+01,
               {-6.644363366657e+00, 3.716186097264e+00, -1.048979749727e+02, -1.805058337479e+02}},
        // 4 mol/kg NaCl
        State {373.15,
               200e5,
               {8.672050788025e-01, 7.811465952794e-03, 6.249172762235e-02, 6.249172762235e-02},
               2.108888140246e-05,
               3.901179427890e+01,
               {-5.236471147274e+00, 4.459421072091e+00, -9.006433595151e+01, -1.549489256712e+02}},
    };
    for (const auto& state : states) {
        const auto props = eos.phaseProperties(state.T, state.p, state.x);
        BOOST_CHECK_CLOSE(props.molarVolume, state.v, 100 * tolerance);
        BOOST_CHECK_CLOSE(eos.staticPermittivity(state.T, props.molarVolume, state.x),
                          state.permittivity,
                          100 * tolerance);
        for (int i = 0; i < 4; ++i) {
            BOOST_CHECK_CLOSE(props.lnFugacityCoefficients[i], state.lnPhi[i], 100 * tolerance);
        }
    }

    const Scalar T = 298.15;
    const Scalar p = 1e5;
    const auto withSalt = [](const Scalar molality) {
        const Scalar water = 1.0 / 0.018015268;
        const Scalar total = water + 2.0 * molality;
        return std::array<Scalar, 4> {water / total, 0.0, molality / total, molality / total};
    };
    const auto lnPhi = [&](const std::array<Scalar, 4>& x) {
        return eos.phaseProperties(T, p, x).lnFugacityCoefficients;
    };
    const auto dilute = lnPhi(withSalt(1e-10));
    const auto pureWater = lnPhi({1.0, 0.0, 0.0, 0.0});
    for (const auto& [molality, activity, osmotic] :
         {std::tuple {1.0, 6.567433352588e-01, 9.449084896287e-01},
          std::tuple {3.0, 7.310603528755e-01, 1.061108968558e+00}}) {
        const auto x = withSalt(molality);
        const auto lnPhiSalt = lnPhi(x);
        const Scalar lnGamma = 0.5 * (lnPhiSalt[2] - dilute[2] + lnPhiSalt[3] - dilute[3]);
        BOOST_CHECK_CLOSE(std::exp(lnGamma + std::log(x[0])), activity, 1e-6);
        const Scalar lnWaterActivity = std::log(x[0]) + lnPhiSalt[0] - pureWater[0];
        BOOST_CHECK_CLOSE(-lnWaterActivity / (2.0 * molality * 0.018015268), osmotic, 1e-6);
    }
}

// The derivatives of the fugacity coefficients of brine against central
// differences, and the Gibbs-Duhem relations, which tie the pressure to the
// fugacity coefficients through the Helmholtz energy of the ions. The explicit
// site fractions do not derive from a Helmholtz energy, so the relations are
// tested with the exact ones.
BOOST_AUTO_TEST_CASE(BrineDerivatives)
{
    initFromDeck<Brine>(deckString(4, paperBrine + "CPA\n EXACT /\n"));
    const auto& eos = *Brine::eosRegion(0).cpa();
    constexpr int numVariables = 6;
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, numVariables>;
    std::array<Scalar, numVariables> point {323.15, 100e5};
    std::copy(brine.begin(), brine.end(), point.begin() + 2);

    std::array<Evaluation, 4> x;
    for (int i = 0; i < 4; ++i) {
        x[i] = Evaluation::createVariable(point[2 + i], 2 + i);
    }
    const auto props = eos.phaseProperties(
        Evaluation::createVariable(point[0], 0), Evaluation::createVariable(point[1], 1), x);
    const auto evaluate = [&](const std::array<Scalar, numVariables>& at) {
        const std::array<Scalar, 4> composition {at[2], at[3], at[4], at[5]};
        return eos.phaseProperties(at[0], at[1], composition).lnFugacityCoefficients;
    };
    for (int var = 0; var < numVariables; ++var) {
        const Scalar h = 1e-6 * (var < 2 ? point[var] : 1.0);
        auto plus = point;
        auto minus = point;
        plus[var] += h;
        minus[var] -= h;
        const auto lnPhiPlus = evaluate(plus);
        const auto lnPhiMinus = evaluate(minus);
        for (int i = 0; i < 4; ++i) {
            const Scalar difference = (lnPhiPlus[i] - lnPhiMinus[i]) / (2 * h);
            const Scalar derivative = props.lnFugacityCoefficients[i].derivative(var);
            BOOST_CHECK_MESSAGE(std::abs(derivative - difference)
                                    <= 1e-6 * std::max(std::abs(difference), 1e-7 / h),
                                "d ln(phi_" << i << ") / d var " << var << ": " << derivative
                                            << " against " << difference);
        }
    }

    const Scalar Z = point[1] * props.molarVolume.value() / (Opm::Constants<Scalar>::R * point[0]);
    Scalar pressureSum = 0.0;
    for (int i = 0; i < 4; ++i) {
        pressureSum += brine[i] * props.lnFugacityCoefficients[i].derivative(1);
    }
    BOOST_CHECK_CLOSE(pressureSum, (Z - 1.0) / point[1], 1e-6);
    for (int j = 3; j < numVariables; ++j) {
        Scalar sum = 0.0;
        Scalar scale = 0.0;
        for (int i = 0; i < 4; ++i) {
            const auto& lnPhi = props.lnFugacityCoefficients[i];
            const Scalar term = brine[i] * (lnPhi.derivative(j) - lnPhi.derivative(2));
            sum += term;
            scale += std::abs(term);
        }
        BOOST_CHECK_SMALL(sum, 1e-9 * scale);
    }
}

// The derivatives PTFlash::solve() gives a brine split, whose vapour has no
// ions, against central differences of the scalar flash.
BOOST_AUTO_TEST_CASE(BrineFlashDerivatives)
{
    initFromDeck<Brine>(deckString(4, paperBrine + "CPA\n EXPLICIT /\n"));
    constexpr int numVariables = 5;
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, numVariables>;
    using FluidState = Opm::CompositionalFluidState<Evaluation, Brine>;
    const std::array<Scalar, numVariables> point {
        100e5, 323.15, 7.161600606735e-01, 2.580363084786e-01, 1.290181542393e-02};

    FluidState fs;
    const auto p = Evaluation::createVariable(point[0], 0);
    fs.setPressure(Brine::oilPhaseIdx, p);
    fs.setPressure(Brine::gasPhaseIdx, p);
    fs.setTemperature(Evaluation::createVariable(point[1], 1));
    Evaluation last = 1.0;
    for (int i = 0; i < 3; ++i) {
        const auto z = Evaluation::createVariable(point[2 + i], 2 + i);
        fs.setMoleFraction(i, z);
        last -= z;
    }
    fs.setMoleFraction(3, last);
    for (int i = 0; i < 4; ++i) {
        fs.setKvalue(i, fs.wilsonK_(i));
    }
    fs.setLvalue(-1.0);
    const bool singlePhase = Opm::PTFlash<Scalar, Brine, /*isThermal=*/true>::solve(
        fs, PTFlashMethod::SsiNewton, flashTolerance);
    BOOST_REQUIRE(!singlePhase);

    constexpr int numUnknowns = 9;
    const auto unknowns = [](const Split<Brine>& split) {
        std::array<Scalar, numUnknowns> u;
        std::copy(split.x.begin(), split.x.end(), u.begin());
        std::copy(split.y.begin(), split.y.end(), u.begin() + 4);
        u[8] = split.L;
        return u;
    };
    const auto scalarFlash = [&](const std::array<Scalar, numVariables>& at) {
        return unknowns(
            flash<Brine>(at[1], at[0], {at[2], at[3], at[4], 1.0 - at[2] - at[3] - at[4]}));
    };
    std::array<Evaluation, numUnknowns> computed;
    for (int i = 0; i < 4; ++i) {
        computed[i] = fs.moleFraction(Brine::oilPhaseIdx, i);
        computed[4 + i] = fs.moleFraction(Brine::gasPhaseIdx, i);
    }
    computed[8] = fs.L();

    for (int var = 0; var < numVariables; ++var) {
        const Scalar h = var == 0 ? 1e3 : (var == 1 ? 1e-2 : 1e-5);
        auto plus = point;
        auto minus = point;
        plus[var] += h;
        minus[var] -= h;
        const auto up = scalarFlash(plus);
        const auto down = scalarFlash(minus);
        for (int k = 0; k < numUnknowns; ++k) {
            const Scalar difference = (up[k] - down[k]) / (2 * h);
            const Scalar derivative = computed[k].derivative(var);
            BOOST_CHECK_MESSAGE(std::abs(derivative - difference)
                                    <= 1e-5 * std::abs(difference) + 1e-11 / h,
                                "unknown " << k << ", variable " << var << ": " << derivative
                                           << " against " << difference);
        }
    }
}

// The pressure solve differentiates the electrostatic energy with respect to volume.
BOOST_AUTO_TEST_CASE(BrineVolumeInFloat)
{
    const auto properties = []<class S>(S) {
        using System = Opm::GenericOilGasWaterFluidSystem<S, 4, false>;
        using Eval = Opm::DenseAd::Evaluation<S, 1>;
        initFromDeck<System>(deckString(4, paperBrine + "CPA\n EXPLICIT /\n"));
        const auto& eos = *System::eosRegion(0).cpa();
        std::array<Eval, 4> x;
        std::ranges::copy(brine, x.begin());
        return eos.phaseProperties(Eval(S(323.15)), Eval::createVariable(S(100e5), 0), x);
    };
    const auto reference = properties(Scalar {});
    const auto single = properties(float {});
    BOOST_CHECK_CLOSE_FRACTION(single.molarVolume.value(), reference.molarVolume.value(), 1e-5);
    BOOST_CHECK_CLOSE_FRACTION(
        single.molarVolume.derivative(0), reference.molarVolume.derivative(0), 1e-4);
    for (int i = 0; i < 4; ++i) {
        BOOST_CHECK_CLOSE_FRACTION(single.lnFugacityCoefficients[i].value(),
                                   reference.lnFugacityCoefficients[i].value(), 1e-4);
    }
}

// The static permittivity of water in float, whose range does not hold the
// square of a dipole moment in C m.
BOOST_AUTO_TEST_CASE(PermittivityInFloat)
{
    const auto permittivity = []<class S>(S) {
        Opm::CubicPlusAssociation<S, 1> eos;
        eos.setDielectric(
            0,
            {S(1.4497e-30), S(1.855 * 3.33564095198152e-30), {S(647.096), {S(3.185), S(-0.92)}}});
        return eos.staticPermittivity(S(298.15), S(1.807e-5), std::array<S, 1> {S(1.0)});
    };
    const Scalar reference = permittivity(Scalar {});
    BOOST_CHECK_GT(reference, 50.0);
    BOOST_CHECK_CLOSE(permittivity(float {}), reference, 1e-3);
}

namespace
{

// The multisalt eCPA of J. Moortgat, F.M. Coelho and A. Firoozabadi, Energy
// Fuels 40 (2026) 23472, for water, CH4, CO2, Na+, Cl- and Ca2+: SRK-CPA with
// Huron-Vidal energies for the pairs with ions, ion-ion pairs at zero energy,
// CO2 with two positive and two negative sites that solvate in water, and the
// g-factor of water from its bonds. The parameters are those of the software of
// the same authors, eCPA Flash v1.1.0 (doi:10.5281/zenodo.22212018),
// multisalt/fortran/params/paperII_III.par, with its energies in J/mol over its
// gas constant of 8.314 J/(mol K) and its polarizabilities over 4 pi eps0.
using Multisalt = Opm::CubicPlusAssociation<Scalar, 6>;
using MultisaltFS = Opm::GenericOilGasWaterFluidSystem<Scalar, 6, false>;

Multisalt
multisaltEos()
{
    using Polynomial = Multisalt::TemperaturePolynomial;
    constexpr Scalar R = 8.314;
    constexpr Scalar Tref = 298.15;
    constexpr Scalar fourPiEps0 = 4.0 * std::numbers::pi * 8.854e-12;
    Multisalt eos;
    eos.setCubic(Multisalt::Cubic::SRK);
    eos.setComponent(0, {647.29, 0.122765434383, 0.6736, 1.4515e-5});
    eos.setComponent(1, {190.56, 0.23330123281014198, 0.49795212671359995, 2.9845434940337455e-5});
    eos.setComponent(2, {304.4, 0.35078960896000005, 0.7602, 2.72e-5});
    eos.setAssociation(0, 2003.25, 1.004438e-6 / 1.4515e-5);
    eos.addSites(0, 2, Multisalt::SiteType::Positive);
    eos.addSites(0, 2, Multisalt::SiteType::Negative);
    eos.addSites(2, 2, Multisalt::SiteType::Positive);
    eos.addSites(2, 2, Multisalt::SiteType::Negative);
    Multisalt::CrossAssociation solvation;
    solvation.rule = Multisalt::CrossAssociation::Rule::ScaledSelf;
    solvation.reference = 0;
    solvation.factor = Polynomial {304.4, {-0.009094, -0.172991, 0.191728}};
    eos.setCrossAssociation(0, 2, solvation);
    eos.setBinaryInteraction(0, 1, Polynomial {647.29, {-1.7845, 5.6634, -4.0935}});
    eos.setBinaryInteraction(0, 2, Polynomial {304.4, {-1.5714, 2.1014, -0.4921}});
    eos.setBinaryInteraction(1, 2, 0.079734);
    eos.setDielectric(0, {1.6133e-40 / fourPiEps0, 6.185091e-30, {}});
    eos.setBondedGFactor(0, {4.0, 0.4466429151002713, -0.08357175116194362});
    eos.setDielectric(1, {2.6155e-40 / fourPiEps0, 0.0, {}});
    eos.setDielectric(2, {2.6946e-40 / fourPiEps0, 0.0, {}});

    // Na+, Cl- and Ca2+. The water-ion energy is
    // Uref + alpha R ((1 - T/Talpha)^2 - (1 - Tref/Talpha)^2), the CH4-ion and
    // CO2-ion energies A T / Tc + B.
    const std::array charge {1, -1, 2};
    const std::array diameter {2.63e-10, 3.571e-10, 2.7499349395317135e-10};
    const std::array bornRadius {1.54e-10, 1.99e-10, 1.6007056707623875e-10};
    const std::array a0 {0.1829765582137095, 0.8968309840773377, 1.3648614624925437};
    const std::array b {2.2936246656351728e-5, 5.741490564867032e-5, 2.6219376623551764e-5};
    const std::array polarizability {2.221e-40, 3.557e-40, 5.138e-40};
    const std::array Uref {760.39844, -1830.90908, 974.2937427717754};
    const std::array Talpha {260.75, 413.07, 492.9};
    const std::array alpha {1449.01, 1579.19, 376.77};
    const std::array A2 {16060.77, 1370.72, 2522.69};
    const std::array B2 {-1585.83, 1510.16, 17458.124121860732};
    const std::array A3 {5512.23, 8081.74, -2772.7};
    const std::array B3 {5986.83, -3107.76, 6049.666862771973};
    for (unsigned k = 0; k < 3; ++k) {
        const unsigned i = 3 + k;
        eos.setComponent(i, {Tref, a0[k], 0.0, b[k]});
        eos.setIon(i, {charge[k], diameter[k], bornRadius[k]});
        eos.setDielectric(i, {polarizability[k] / fourPiEps0, 0.0, {}});
        const Scalar s = 1.0 - Tref / Talpha[k];
        eos.setHuronVidalEnergy(0,
                                i,
                                Polynomial {1.0,
                                            {Uref[k] / R + alpha[k] * (1.0 - s * s),
                                             -2.0 * alpha[k] / Talpha[k],
                                             alpha[k] / (Talpha[k] * Talpha[k])}});
        eos.setHuronVidalEnergy(1, i, Polynomial {190.56, {B2[k] / R, A2[k] / R}});
        eos.setHuronVidalEnergy(2, i, Polynomial {304.4, {B3[k] / R, A3[k] / R}});
        for (unsigned j = i + 1; j < 6; ++j) {
            eos.setHuronVidalEnergy(i, j, Polynomial {1.0, {0.0}});
        }
    }
    return eos;
}

// The brine of the mole fractions of water, CH4 and CO2 and the molalities of
// Na+, Cl- and Ca2+ [mol/kg], with the molar mass of water of eCPA Flash.
std::array<Scalar, 6>
multisaltBrine(const std::array<Scalar, 3>& x, const Scalar na, const Scalar cl, const Scalar ca)
{
    const Scalar water = 0.01801528 * x[0];
    return {x[0], x[1], x[2], water * na, water * cl, water * ca};
}

// A split of eCPA Flash v1.1.0 (multisalt/fortran/golden/golden_paperII_III.json):
// the brine, the vapour, the fugacities [bar], and the compressibility factor
// and static permittivity of the brine.
struct MultisaltSplit
{
    Scalar T;
    Scalar p;
    std::array<Scalar, 6> x;
    std::array<Scalar, 6> y;
    std::array<Scalar, 3> fugacities;
    Scalar Z;
    Scalar permittivity;
};

const std::array<MultisaltSplit, 4>&
multisaltSplits()
{
    static const std::array<MultisaltSplit, 4> splits {{
        {285.15,
         50e5,
         multisaltBrine({8.189072487281e-01, 1.349156769374e-04, 3.923715036583e-03}, 6, 6, 0),
         {2.596885790372e-04, 5.033646219781e-01, 4.963756894428e-01},
         {1.126260496640e-02, 2.334363120373e+01, 1.884000012274e+01},
         4.915104999225e-02,
         4.865739757496e+01},
        {353.15,
         400e5,
         multisaltBrine({8.962208582897e-01, 7.030117079906e-04, 6.202111778749e-03}, 0, 4, 2),
         {4.852544741064e-03, 5.021917876088e-01, 4.929556676502e-01},
         {4.969696549741e-01, 1.992699259326e+02, 9.531908625340e+01},
         2.953915426008e-01,
         4.573159114902e+01},
        {473.15,
         150e5,
         multisaltBrine({8.973616758431e-01, 7.551934740032e-04, 4.885799573381e-03}, 3, 3, 0),
         {1.340071291096e-01, 4.408581222191e-01, 4.251347486714e-01},
         {1.341965705436e+01, 6.996744899841e+01, 5.785358523634e+01},
         9.229257393134e-02,
         2.531535472475e+01},
        {313.15,
         400e5,
         multisaltBrine({9.818100659138e-01, 2.437802667411e-03, 1.575213141879e-02}, 0, 0, 0),
         {1.162930524481e-03, 5.286687836399e-01, 4.701682858356e-01},
         {9.458234586658e-02, 1.883133277084e+02, 6.192523258324e+01},
         2.795888258730e-01,
         7.125902276408e+01},
    }};
    return splits;
}

} // namespace

// At this temperature the negative CO2 solvation strength prevents a
// solution of the site balance at the liquid start, even for dry CO2.
BOOST_AUTO_TEST_CASE(ColdCO2WithTraceWater)
{
    const auto eos = multisaltEos();
    for (const Scalar water : {0.0, 1e-4}) {
        const std::array<Scalar, 6> x {water, 0.0, 1.0 - water, 0.0, 0.0, 0.0};
        const auto gas = eos.phaseProperties(280.15, 1e5, x);
        BOOST_CHECK_CLOSE_FRACTION(gas.molarVolume, 0.0231596, 1e-5);
        BOOST_CHECK(std::isfinite(gas.lnFugacityCoefficients[0]));
        BOOST_CHECK(std::isfinite(gas.lnFugacityCoefficients[2]));
    }
}

// Force a site balance with no positive solution at either starting volume.
BOOST_AUTO_TEST_CASE(NoValidVolumeRoot)
{
    auto eos = multisaltEos();
    Multisalt::CrossAssociation solvation;
    solvation.rule = Multisalt::CrossAssociation::Rule::ScaledSelf;
    solvation.reference = 0;
    solvation.factor = Multisalt::TemperaturePolynomial {304.4, {-100.0}};
    eos.setCrossAssociation(0, 2, solvation);
    const std::array<Scalar, 6> x {0.0, 0.0, 1.0, 0.0, 0.0, 0.0};
    BOOST_CHECK_THROW(eos.phaseProperties(280.15, 1e5, x), Opm::NumericalProblem);
}

// The fugacities of both phases of splits of eCPA Flash, and the compressibility
// factor and static permittivity of the brine. eCPA Flash rounds the physical
// constants (R = 8.314 J/(mol K), N_A = 6.02e23 1/mol, k_B = 1.38e-23 J/K,
// e = 1.6e-19 C, eps0 = 8.854e-12 F/m), which moves the fugacities in brine by
// up to 0.2 %. The split at 285.15 K has a negative solvation factor of CO2.
BOOST_AUTO_TEST_CASE(MultisaltFugacities)
{
    const auto eos = multisaltEos();
    for (const auto& split : multisaltSplits()) {
        BOOST_TEST_CONTEXT("T " << split.T << ", p " << split.p)
        {
            const auto liquid = eos.phaseProperties(split.T, split.p, split.x);
            const auto vapour = eos.phaseProperties(split.T, split.p, split.y);
            for (int i = 0; i < 3; ++i) {
                const auto fugacity = [&](const auto& x, const auto& props) {
                    return x[i] * split.p * std::exp(props.lnFugacityCoefficients[i]) * 1e-5;
                };
                BOOST_CHECK_CLOSE(fugacity(split.x, liquid), split.fugacities[i], 0.25);
                BOOST_CHECK_CLOSE(fugacity(split.y, vapour), split.fugacities[i], 0.25);
            }
            BOOST_CHECK_CLOSE(split.p * liquid.molarVolume / (8.314 * split.T), split.Z, 0.03);
            BOOST_CHECK_CLOSE(eos.staticPermittivity(split.T, liquid.molarVolume, split.x),
                              split.permittivity,
                              0.03);
        }
    }
}

// The derivatives of the fugacity coefficients of a brine with NaCl, CaCl2, CH4
// and CO2 against central differences, and the Gibbs-Duhem relations. The
// g-factor of water from its bonds puts the site fractions, and their second
// derivatives, into the electrostatic terms; at 285.15 K the site fractions of
// CO2 exceed one.
BOOST_AUTO_TEST_CASE(MultisaltDerivatives)
{
    const auto eos = multisaltEos();
    constexpr int numVariables = 8;
    using Evaluation = Opm::DenseAd::Evaluation<Scalar, numVariables>;
    const Scalar molality = 0.01801528 * 7.0;
    const Scalar water = (1.0 - 0.001 - 0.01) / (1.0 + molality);
    const auto x0 = multisaltBrine({water, 0.001, 0.01}, 2, 4, 1);
    for (const Scalar T : {285.15, 353.15}) {
        BOOST_TEST_CONTEXT("T " << T)
        {
            std::array<Scalar, numVariables> point {T, 100e5};
            std::copy(x0.begin(), x0.end(), point.begin() + 2);
            std::array<Evaluation, 6> x;
            for (int i = 0; i < 6; ++i) {
                x[i] = Evaluation::createVariable(point[2 + i], 2 + i);
            }
            const auto props = eos.phaseProperties(Evaluation::createVariable(point[0], 0),
                                                   Evaluation::createVariable(point[1], 1),
                                                   x);
            const auto evaluate = [&](const std::array<Scalar, numVariables>& at) {
                std::array<Scalar, 6> composition;
                std::copy(at.begin() + 2, at.end(), composition.begin());
                return eos.phaseProperties(at[0], at[1], composition).lnFugacityCoefficients;
            };
            for (int var = 0; var < numVariables; ++var) {
                const Scalar h = 1e-6 * (var < 2 ? point[var] : 1.0);
                auto plus = point;
                auto minus = point;
                plus[var] += h;
                minus[var] -= h;
                const auto lnPhiPlus = evaluate(plus);
                const auto lnPhiMinus = evaluate(minus);
                for (int i = 0; i < 6; ++i) {
                    const Scalar difference = (lnPhiPlus[i] - lnPhiMinus[i]) / (2 * h);
                    const Scalar derivative = props.lnFugacityCoefficients[i].derivative(var);
                    BOOST_CHECK_MESSAGE(std::abs(derivative - difference)
                                            <= 1e-6 * std::max(std::abs(difference), 1e-7 / h),
                                        "d ln(phi_" << i << ") / d var " << var << ": "
                                                    << derivative << " against " << difference);
                }
            }

            const Scalar Z
                = point[1] * props.molarVolume.value() / (Opm::Constants<Scalar>::R * point[0]);
            Scalar pressureSum = 0.0;
            for (int i = 0; i < 6; ++i) {
                pressureSum += x0[i] * props.lnFugacityCoefficients[i].derivative(1);
            }
            BOOST_CHECK_CLOSE(pressureSum, (Z - 1.0) / point[1], 1e-6);
            for (int j = 3; j < numVariables; ++j) {
                Scalar sum = 0.0;
                Scalar scale = 0.0;
                for (int i = 0; i < 6; ++i) {
                    const auto& lnPhi = props.lnFugacityCoefficients[i];
                    const Scalar term = x0[i] * (lnPhi.derivative(j) - lnPhi.derivative(2));
                    sum += term;
                    scale += std::abs(term);
                }
                BOOST_CHECK_SMALL(sum, 1e-9 * scale);
            }
        }
    }
}

// The multisalt eCPA from a deck with CPAHV and CPAKIRK, against the equation
// of state set up directly, and the PTFlash split of a feed made of the phases
// of a split of eCPA Flash. SSHIFT holds the ion volume shifts of eCPA Flash at
// 348.15 K, c = -(A T / 647.29 + B) cm3/mol with its A_Peni and B_Peni, over b,
// for its brine densities at that temperature
// (multisalt/fortran/golden/golden_colligative_paperII_III.json).
BOOST_AUTO_TEST_CASE(DeckMultisalt)
{
    const std::string multisalt = R"(
CNAMES
 H2O CH4 CO2 NA CL CA /
EOS
 SRK /
MW
 18.01528 16.0 44.0 23.0 35.5 40.0 /
TCRIT
 647.29 190.56 304.4 298.15 298.15 298.15 /
PCRIT
 220.6 45.992 73.8 220.6 220.6 220.6 /
VCRIT
 0.056 0.0986 0.094 0.056 0.056 0.056 /
ACF
 0.3443 0.01142 0.22394 0 0 0 /
SSHIFT
 0 0 0 1.6765279345698665 0.680778529706689 1.6187258548343797 /
CPACOMP
 H2O 2 2 1* 2003.25 0.0692 1.22765434383 0.014515 0.6736 /
 CH4 5* 2.3330123281014198 0.029845434940337455 0.49795212671359995 /
 CO2 2 2 1* 2* 3.5078960896000005 0.0272 0.7602 /
 NA 5* 1.829765582137095 0.022936246656351728 0 /
 CL 5* 8.968309840773377 0.05741490564867032 0 /
 CA 5* 13.648614624925437 0.026219376623551764 0 /
/
CPACROSS
 CO2 H2O SOLVATION -0.009094 -0.172991 0.191728 /
/
CPABIC
 H2O CH4 -1.7845 5.6634 -4.0935 /
 CO2 H2O -1.5714 2.1014 -0.4921 /
 CH4 CO2 0.079734 /
/
CPAHV
 H2O NA 1510.65972702866 -7194.09152751678 8929.36434294599 /
 CH4 NA -190.742121722396 1931.774115949 /
 CO2 NA 720.090209285542 663.005773394275 /
 H2O CL 1236.73985961592 -4949.25264531435 3877.7952220998 /
 CH4 CL 181.640606206399 164.868895838345 /
 CO2 CL -373.798412316574 972.063988453211 /
 H2O CA 435.138668401366 -989.569702982349 649.765239443543 /
 CH4 CA 2099.84653859282 303.42675006014 /
 CO2 CA 727.648167280728 -333.4977146981 /
 NA CL 0 /
 NA CA 0 /
 CL CA 0 /
/
CPAION
 NA 1 2.63 1.54 /
 CL -1 3.571 1.99 /
 CA 2 2.7499349395317135 1.6007056707623875 /
/
CPADIEL
 H2O 1.44999248752064 1.85424363384368 /
 CH4 2.35074403465582 /
 CO2 2.42183707734031 /
 NA 1.99617759547718 /
 CL 3.19693998519241 /
 CA 4.61790206463835 /
/
CPAKIRK
 H2O 4 63.4715 94.7939 /
/
CPA
 EXACT /
)";
    initFromDeck<MultisaltFS>(deckString(6, multisalt));
    const auto& deckEos = *MultisaltFS::eosRegion(0).cpa();
    const auto eos = multisaltEos();
    for (const auto& split : multisaltSplits()) {
        for (const auto& x : {split.x, split.y}) {
            const auto fromDeck = deckEos.phaseProperties(split.T, split.p, x);
            const auto direct = eos.phaseProperties(split.T, split.p, x);
            BOOST_CHECK_CLOSE(fromDeck.molarVolume, direct.molarVolume, 1e-10);
            for (int i = 0; i < 6; ++i) {
                BOOST_CHECK_SMALL(
                    fromDeck.lnFugacityCoefficients[i] - direct.lnFugacityCoefficients[i], 1e-10);
            }
        }
    }

    // 60 % of the brine of the split with CaCl2 at 353.15 K and 400 bar.
    const auto& reference = multisaltSplits()[1];
    std::array<Scalar, 6> z;
    for (int i = 0; i < 6; ++i) {
        z[i] = 0.6 * reference.x[i] + 0.4 * reference.y[i];
    }
    const auto split = flash<MultisaltFS>(reference.T, reference.p, z);
    BOOST_REQUIRE(!split.singlePhase);
    BOOST_CHECK_CLOSE(split.L, 0.6, 0.5);
    for (int i = 0; i < 6; ++i) {
        BOOST_CHECK_CLOSE(split.x[i], reference.x[i], 0.5);
        BOOST_CHECK_CLOSE(split.y[i], reference.y[i], 0.5);
    }

    // 6 m NaCl and 2 m CaCl2 at 348.15 K and 200 bar.
    for (const auto& [na, cl, ca, density] : {std::array {6.0, 6.0, 0.0, 1174.2826486245501},
                                              std::array {0.0, 4.0, 2.0, 1119.6301734613232}}) {
        const Scalar water = 1.0 / (1.0 + 0.01801528 * (na + cl + ca));
        const auto x = multisaltBrine({water, 0.0, 0.0}, na, cl, ca);
        Opm::CompositionalFluidState<Scalar, MultisaltFS> fs;
        fs.setPressure(MultisaltFS::oilPhaseIdx, 200e5);
        fs.setTemperature(348.15);
        Scalar molarMass = 0.0;
        for (int i = 0; i < 6; ++i) {
            fs.setMoleFraction(MultisaltFS::oilPhaseIdx, i, x[i]);
            molarMass += x[i] * MultisaltFS::molarMass(i);
        }
        MultisaltFS::ParameterCache<Scalar> cache(0);
        cache.updatePhase(fs, MultisaltFS::oilPhaseIdx);
        BOOST_CHECK_CLOSE(
            molarMass / cache.correctedMolarVolume(MultisaltFS::oilPhaseIdx), density, 0.02);
    }
}
