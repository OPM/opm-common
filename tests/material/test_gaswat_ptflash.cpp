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
 * \brief The PT flash of gas-brine systems with the GASWAT input: the aqueous
 *        phase in the liquid slot, gas solubilities against literature data,
 *        phase labels, and the saturation pressures.
 */
#include "config.h"

#define BOOST_TEST_MODULE GasWatPTFlash
#include <boost/test/unit_test.hpp>

#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>

#include <opm/material/constraintsolvers/PHFlash.hpp>
#include <opm/material/constraintsolvers/PTFlash.hpp>
#include <opm/material/constraintsolvers/SaturationPressure.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/fluidstates/CompositionalFluidState.hpp>
#include <opm/material/fluidsystems/GenericOilGasWaterFluidSystem.hpp>

#include <array>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using EOSType = Opm::CompositionalConfig::EOSType;
using GasWatProps = Opm::CompositionalConfig::GasWatProps;
using PTFlashMethod = Opm::PTFlashMethod;

constexpr double flashTolerance = 1.e-12;
constexpr unsigned eosRegionIdx = 0;

struct ComponentData
{
    std::string_view name;
    double molarMass;   // kg/mol
    double Tc;          // K
    double Pc;          // Pa
    double Vc;          // m^3/kmol
    double omega;
};

constexpr ComponentData C1 {"C1", 0.016043, 190.56, 45.99e5, 0.0986, 0.0115};
constexpr ComponentData CO2 {"CO2", 0.044010, 304.13, 73.77e5, 0.0940, 0.2236};
constexpr ComponentData N2 {"N2", 0.028013, 126.20, 33.98e5, 0.0898, 0.0377};
constexpr ComponentData H2S {"H2S", 0.034080, 373.10, 89.63e5, 0.0985, 0.0942};
constexpr ComponentData H2O {"H2O", 0.018015, 647.10, 220.64e5, 0.0559, 0.3449};

// The interaction coefficients of the vapour phase with H2O of Soreide and
// Whitson (1992); that of H2S taken at a constant value.
constexpr double vapourCO2Water = 0.1896;
constexpr double vapourC1Water = 0.4850;
constexpr double vapourN2Water = 0.4778;
constexpr double vapourH2SWater = 0.13;

using Binary = Opm::GenericOilGasWaterFluidSystem<double, 2, /*enableWater=*/false>;
using Ternary = Opm::GenericOilGasWaterFluidSystem<double, 3, /*enableWater=*/false>;

//! Set up a fluid system with the given components and vapour interaction
//! coefficients, as a packed lower triangle, with GASWAT unless told not to.
template <class FS>
void setUp(const std::array<ComponentData, FS::numComponents>& components,
           const std::vector<double>& bic,
           const double salinity,
           const bool gasWat = true)
{
    FS::init();
    GasWatProps props;
    props.salinity = salinity;
    for (int c = 0; c < FS::numComponents; ++c) {
        const auto& data = components[c];
        FS::addComponent(typename FS::ComponentParam(data.name, data.molarMass, data.Tc,
                                                     data.Pc, data.Vc, data.omega));
        if (data.name == "H2O") {
            props.water_component = c;
        }
        else if (data.name == "N2") {
            props.nitrogen_component = c;
        }
        else if (data.name == "CO2") {
            props.carbon_dioxide_component = c;
        }
        else if (data.name == "H2S") {
            props.hydrogen_sulfide_component = c;
        }
    }
    FS::setInteractionCoefficients(bic);
    if (gasWat) {
        FS::setEosType(EOSType::PRSW);
        FS::setGasWat(props);
    }
}

template <class FS>
struct Flashed
{
    bool singlePhase;
    double L;
    std::array<double, FS::numComponents> x;   // aqueous, oil slot
    std::array<double, FS::numComponents> y;   // gas
    Opm::CompositionalFluidState<double, FS> state;
};

//! The flash of a mixture from a cold start.
template <class FS>
Flashed<FS> flash(const std::array<double, FS::numComponents>& z,
                  const double pressure,
                  const double temperature,
                  const PTFlashMethod method = PTFlashMethod::SsiNewton)
{
    Opm::CompositionalFluidState<double, FS> fs;
    fs.setPressure(FS::oilPhaseIdx, pressure);
    fs.setPressure(FS::gasPhaseIdx, pressure);
    fs.setTemperature(temperature);
    for (int c = 0; c < FS::numComponents; ++c) {
        fs.setMoleFraction(c, z[c]);
    }
    for (int c = 0; c < FS::numComponents; ++c) {
        fs.setKvalue(c, fs.wilsonK_(c));
    }
    fs.setLvalue(-1.0);

    Flashed<FS> result;
    result.singlePhase = Opm::PTFlash<double, FS>::flash_solve_scalar(fs, method, flashTolerance);
    result.L = fs.L();
    for (int c = 0; c < FS::numComponents; ++c) {
        result.x[c] = fs.moleFraction(FS::oilPhaseIdx, c);
        result.y[c] = fs.moleFraction(FS::gasPhaseIdx, c);
    }
    result.state = fs;
    return result;
}

//! Moles of a solute per kg of water in the aqueous phase.
double molality(const double soluteMoleFraction, const double waterMoleFraction)
{
    return soluteMoleFraction / (waterMoleFraction * H2O.molarMass);
}

//! The solubility of a gas in water, as a molality, of a binary gas-water mixture.
double solubility(const ComponentData& gas, const double vapourBic, const double salinity,
                  const double pressure, const double temperature)
{
    setUp<Binary>({gas, H2O}, {vapourBic}, salinity);
    const auto result = flash<Binary>({0.5, 0.5}, pressure, temperature);
    BOOST_REQUIRE(!result.singlePhase);
    return molality(result.x[0], result.x[1]);
}

//! Exposes the phase label of a single phase.
class ExposedPTFlash : public Opm::PTFlash<double, Binary>
{
    using Base = Opm::PTFlash<double, Binary>;

public:
    using Base::li_single_phase_label_;
};

} // namespace

BOOST_AUTO_TEST_CASE(CO2SolubilityAgainstDuanSun)
{
    // CO2 solubility [mol/kg of water] in pure water and NaCl brine from
    // Duan, Z. and Sun, R. (2003): An improved model calculating CO2
    // solubility in pure water and aqueous NaCl solutions from 273 to 533 K
    // and from 0 to 2000 bar. Chemical Geology 193, 257-271.
    // -1 marks a missing value.
    constexpr std::array salinities {0.0, 1.0, 2.0};
    constexpr std::array temperatures {303.15, 333.15, 363.15, 393.15};
    constexpr std::array pressures {50.e5, 100.e5, 200.e5, 300.e5, 400.e5};
    constexpr double data[3][4][5] = {
        {
            {1.0811, 1.3611, 1.4889, 1.5989, 1.7005},
            {0.6695, 1.0275, 1.2344, 1.3495, 1.4478},
            {0.4952, 0.8219, 1.1308, 1.2802, 1.3954},
            {0.4157, 0.7314, 1.1100, 1.3184, 1.4700},
        },
        {
            {0.8729, 1.0958, 1.1990, 1.2910, 1.3781},
            {0.5502, 0.8405, 1.0072, 1.1012, -1.0},
            {0.4103, 0.6767, 0.9259, 1.0456, 1.1383},
            {0.3447, 0.6015, 0.9052, 1.0696, 1.1881},
        },
        {
            {0.7135, 0.8939, 0.9801, 1.0600, 1.1377},
            {0.4583, 0.6978, 0.8359, 0.9160, 0.9873},
            {0.3451, 0.5663, 0.7729, 0.8731, 0.9518},
            {0.2905, 0.5038, 0.7543, 0.8898, 0.9878},
        },
    };

    // The Soreide-Whitson equation of state is up to 16% below the data here:
    // with pure water at 60 degrees Celsius and 50 bar, and with 2 molal brine
    // at 30 degrees Celsius.  BOOST_CHECK_CLOSE also measures the difference
    // relative to the computed value, up to 19%.
    constexpr double tolerance = 20.0; // percent
    double maxDeviation = 0.0;
    for (std::size_t s = 0; s < salinities.size(); ++s) {
        for (std::size_t t = 0; t < temperatures.size(); ++t) {
            for (std::size_t p = 0; p < pressures.size(); ++p) {
                const double reference = data[s][t][p];
                if (reference < 0.0) {
                    continue;
                }
                BOOST_TEST_CONTEXT("cs = " << salinities[s] << ", T = " << temperatures[t]
                                           << ", p = " << pressures[p])
                {
                    const double m = solubility(CO2, vapourCO2Water, salinities[s],
                                                pressures[p], temperatures[t]);
                    maxDeviation = std::max(maxDeviation,
                                            100.0 * std::abs(m - reference) / reference);
                    BOOST_CHECK_CLOSE(m, reference, tolerance);
                }
            }
        }
    }
    BOOST_TEST_MESSAGE("Largest deviation from Duan and Sun (2003): " << maxDeviation << " %");
}

BOOST_AUTO_TEST_CASE(SolubilityRisesWithPressureAndFallsWithSalinity)
{
    const struct { ComponentData gas; double bic; } gases[] = {
        {C1, vapourC1Water}, {CO2, vapourCO2Water}, {N2, vapourN2Water}, {H2S, vapourH2SWater},
    };
    constexpr double temperature = 343.15;
    for (const auto& [gas, bic] : gases) {
        BOOST_TEST_CONTEXT(gas.name)
        {
            const double low = solubility(gas, bic, 0.0, 50.e5, temperature);
            const double high = solubility(gas, bic, 0.0, 150.e5, temperature);
            const double brine = solubility(gas, bic, 2.0, 150.e5, temperature);
            BOOST_CHECK_GT(low, 0.0);
            BOOST_CHECK_GT(high, low);
            BOOST_CHECK_LT(brine, high);
        }
    }
}

BOOST_AUTO_TEST_CASE(WaterContentOfMethane)
{
    // The water content of the gas is a little above Raoult's estimate, the
    // vapour pressure of water over the pressure (12.35 kPa at 50 degrees
    // Celsius): the enhancement factor y p / p_sat of water in methane grows
    // from one with pressure and stays below 1.2 up to 50 bar.
    setUp<Binary>({C1, H2O}, {vapourC1Water}, 0.0);
    const double temperature = 323.15;
    double previous = 1.0;
    for (const double pressure : {10.e5, 20.e5, 50.e5}) {
        BOOST_TEST_CONTEXT("p = " << pressure)
        {
            const auto result = flash<Binary>({0.5, 0.5}, pressure, temperature);
            BOOST_REQUIRE(!result.singlePhase);
            const double enhancement = result.y[1] * pressure / 12.35e3;
            BOOST_CHECK_GT(enhancement, previous);
            BOOST_CHECK_LT(enhancement, 1.2);
            previous = enhancement;
        }
    }
}

BOOST_AUTO_TEST_CASE(AqueousPhaseInLiquidSlotWithEqualFugacities)
{
    setUp<Ternary>({C1, CO2, H2O}, {0.1, vapourC1Water, vapourCO2Water}, 1.0);
    const std::array z {0.3, 0.1, 0.6};
    const double pressure = 100.e5;
    const double temperature = 333.15;
    const auto result = flash<Ternary>(z, pressure, temperature);
    BOOST_REQUIRE(!result.singlePhase);
    BOOST_CHECK_GT(result.L, 0.0);
    BOOST_CHECK_LT(result.L, 1.0);

    // The aqueous phase is mostly H2O, the gas mostly C1 and CO2.
    BOOST_CHECK_GT(result.x[2], 0.95);
    BOOST_CHECK_LT(result.y[2], 0.05);

    // Each component balances, and has the same fugacity in both phases.
    const auto& fs = result.state;
    for (int c = 0; c < Ternary::numComponents; ++c) {
        BOOST_TEST_CONTEXT("component " << c)
        {
            BOOST_CHECK_CLOSE(result.L * result.x[c] + (1 - result.L) * result.y[c], z[c], 1.e-8);
            BOOST_CHECK_CLOSE(fs.fugacity(Ternary::oilPhaseIdx, c),
                              fs.fugacity(Ternary::gasPhaseIdx, c), 1.e-6);
        }
    }

    // The aqueous phase uses its own interaction coefficients: CO2 dissolves
    // far more than C1.
    BOOST_CHECK_GT(result.x[1] / result.y[1], 10.0 * result.x[0] / result.y[0]);
}

BOOST_AUTO_TEST_CASE(MethodsAgree)
{
    setUp<Ternary>({C1, CO2, H2O}, {0.1, vapourC1Water, vapourCO2Water}, 0.5);
    const std::array z {0.2, 0.2, 0.6};
    const auto reference = flash<Ternary>(z, 150.e5, 353.15, PTFlashMethod::SsiNewton);
    BOOST_REQUIRE(!reference.singlePhase);
    for (const auto method : {PTFlashMethod::Newton, PTFlashMethod::Ssi}) {
        BOOST_TEST_CONTEXT(Opm::ptFlashMethodToString(method))
        {
            const auto result = flash<Ternary>(z, 150.e5, 353.15, method);
            BOOST_REQUIRE(!result.singlePhase);
            BOOST_CHECK_CLOSE(result.L, reference.L, 1.e-6);
            for (int c = 0; c < Ternary::numComponents; ++c) {
                BOOST_CHECK_CLOSE(result.x[c], reference.x[c], 1.e-5);
                BOOST_CHECK_CLOSE(result.y[c], reference.y[c], 1.e-5);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(SinglePhaseMixtures)
{
    setUp<Binary>({CO2, H2O}, {vapourCO2Water}, 0.0);

    // Brine with less CO2 than it can dissolve is aqueous.
    const auto brine = flash<Binary>({0.002, 0.998}, 100.e5, 323.15);
    BOOST_CHECK(brine.singlePhase);
    BOOST_CHECK_EQUAL(brine.L, 1.0);

    // CO2 with less water than it can hold is gas, also as a dense phase below
    // the critical temperature of CO2, where Li's method alone says liquid.
    for (const double temperature : {298.15, 363.15}) {
        BOOST_TEST_CONTEXT("T = " << temperature)
        {
            const auto gas = flash<Binary>({0.9995, 0.0005}, 150.e5, temperature);
            BOOST_CHECK(gas.singlePhase);
            BOOST_CHECK_EQUAL(gas.L, 0.0);
        }
    }
}

BOOST_AUTO_TEST_CASE(SinglePhaseLabel)
{
    // Li's pseudo-critical temperature of 60% H2O and 40% CO2 is about 466 K,
    // and that of 40% H2O and 60% CO2 about 401 K.
    const auto label = [](const std::array<double, 2>& z, const double temperature) {
        Opm::CompositionalFluidState<double, Binary> fs;
        fs.setTemperature(temperature);
        return ExposedPTFlash::li_single_phase_label_(
            fs, Dune::FieldVector<double, 2>{z[0], z[1]}, 0);
    };

    setUp<Binary>({CO2, H2O}, {vapourCO2Water}, 0.0);
    BOOST_CHECK_EQUAL(label({0.4, 0.6}, 400.0), 1.0);
    BOOST_CHECK_EQUAL(label({0.4, 0.6}, 500.0), 0.0);
    // Below Li's temperature, but not mostly H2O.
    BOOST_CHECK_EQUAL(label({0.6, 0.4}, 350.0), 0.0);

    // Without GASWAT, Li's method alone decides.
    setUp<Binary>({CO2, H2O}, {vapourCO2Water}, 0.0, /*gasWat=*/false);
    BOOST_CHECK_EQUAL(label({0.6, 0.4}, 350.0), 1.0);
}

BOOST_AUTO_TEST_CASE(PressureDerivatives)
{
    setUp<Ternary>({C1, CO2, H2O}, {0.1, vapourC1Water, vapourCO2Water}, 1.0);
    const std::array z {0.3, 0.1, 0.6};
    const double pressure = 100.e5;
    const double temperature = 333.15;

    using Evaluation = Opm::DenseAd::Evaluation<double, 1>;
    Opm::CompositionalFluidState<Evaluation, Ternary> fs;
    fs.setPressure(Ternary::oilPhaseIdx, Evaluation::createVariable(pressure, 0));
    fs.setPressure(Ternary::gasPhaseIdx, Evaluation::createVariable(pressure, 0));
    fs.setTemperature(Evaluation(temperature));
    for (int c = 0; c < Ternary::numComponents; ++c) {
        fs.setMoleFraction(c, Evaluation(z[c]));
    }
    for (int c = 0; c < Ternary::numComponents; ++c) {
        fs.setKvalue(c, fs.wilsonK_(c));
    }
    fs.setLvalue(-1.0);
    using Flash = Opm::PTFlash<double, Ternary>;
    BOOST_REQUIRE(!Flash::solve(fs, PTFlashMethod::SsiNewton, flashTolerance));

    const double step = 1.e3;
    const auto up = flash<Ternary>(z, pressure + step, temperature);
    const auto down = flash<Ternary>(z, pressure - step, temperature);
    BOOST_CHECK_CLOSE(fs.L().derivative(0), (up.L - down.L) / (2 * step), 1.e-3);
    for (int c = 0; c < Ternary::numComponents; ++c) {
        BOOST_TEST_CONTEXT("component " << c)
        {
            BOOST_CHECK_CLOSE(fs.moleFraction(Ternary::oilPhaseIdx, c).derivative(0),
                              (up.x[c] - down.x[c]) / (2 * step), 1.e-3);
            BOOST_CHECK_CLOSE(fs.moleFraction(Ternary::gasPhaseIdx, c).derivative(0),
                              (up.y[c] - down.y[c]) / (2 * step), 1.e-3);
        }
    }
}

BOOST_AUTO_TEST_CASE(SaturationPressures)
{
    setUp<Ternary>({C1, CO2, H2O}, {0.1, vapourC1Water, vapourCO2Water}, 1.0);
    using SaturationPressure = Opm::SaturationPressure<double, Ternary>;
    const double pressure = 100.e5;
    const double temperature = 333.15;
    const auto split = flash<Ternary>({0.3, 0.1, 0.6}, pressure, temperature);
    BOOST_REQUIRE(!split.singlePhase);

    // The aqueous phase of the split is at its bubble point, with the gas of
    // the split as the incipient phase.
    double bubble = 0.0;
    SaturationPressure::CompVec vapour {};
    BOOST_REQUIRE(SaturationPressure::bubblePressure(split.x, temperature, eosRegionIdx, bubble,
                                                     vapour));
    BOOST_CHECK_CLOSE(bubble, pressure, 1.e-3);
    for (int c = 0; c < Ternary::numComponents; ++c) {
        BOOST_CHECK_CLOSE(vapour[c], split.y[c], 1.e-2);
    }

    // The gas of the split is at its dew point, with the aqueous phase of the
    // split as the incipient phase.
    double dew = 0.0;
    SaturationPressure::CompVec liquid {};
    BOOST_REQUIRE(SaturationPressure::dewPressure(split.y, temperature, eosRegionIdx, dew, liquid));
    BOOST_CHECK_CLOSE(dew, pressure, 1.e-3);
    for (int c = 0; c < Ternary::numComponents; ++c) {
        BOOST_CHECK_CLOSE(liquid[c], split.x[c], 1.e-2);
    }
}

BOOST_AUTO_TEST_CASE(EnthalpyFlashRejectsGasWat)
{
    setUp<Binary>({CO2, H2O}, {vapourCO2Water}, 0.0);
    using PHFlash = Opm::PHFlash<double, Binary>;
    Opm::CompositionalFluidState<Opm::DenseAd::Evaluation<double, 1>, Binary> fs;
    BOOST_CHECK_THROW(PHFlash::solve(fs, 0.0, PHFlash::Config{}, PTFlashMethod::SsiNewton,
                                     flashTolerance),
                      std::logic_error);
}
