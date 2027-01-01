/*
  Copyright 2016 Statoil ASA.

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  OPM is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "config.h"

#define BOOST_TEST_MODULE Summary_Output

#include <boost/test/unit_test.hpp>

#include <opm/output/data/Groups.hpp>
#include <opm/output/data/GuideRateValue.hpp>
#include <opm/output/data/Wells.hpp>
#include <opm/output/eclipse/Inplace.hpp>
#include <opm/output/eclipse/Summary.hpp>
#include <opm/output/eclipse/WStat.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/SummaryConfig/SummaryConfig.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>

#include <opm/input/eclipse/Units/UnitSystem.hpp>
#include <opm/input/eclipse/Units/Units.hpp>

#include <opm/io/eclipse/ERsm.hpp>
#include <opm/io/eclipse/ESmry.hpp>
#include <opm/io/eclipse/EclFile.hpp>
#include <opm/io/eclipse/EclUtil.hpp>

#include <opm/common/utility/TimeService.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/ErrorGuard.hpp>

#include <tests/WorkArea.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fmt/format.h>

using namespace Opm;
using rt = data::Rates::opt;
using p_cmode = Opm::Group::ProductionCMode;
using i_cmode = Opm::Group::InjectionCMode;

namespace {
    double kg_pr_m3()
    {
        return unit::kilogram / unit::cubic(unit::meter);
    }

    double sm3 ()
    {
        return unit::cubic(unit::meter);
    }

    double sm3_pr_day()
    {
       return unit::cubic(unit::meter) / unit::day;
    }

    double rm3_pr_day()
    {
       return unit::cubic(unit::meter) / unit::day;
    }

    double metres_per_second()
    {
        return unit::meter / unit::second;
    }

    double barsa()
    {
        return unit::barsa;
    }

    double cp()
    {
        return prefix::centi * unit::Poise;
    }

    double cp_rm3_per_db()
    {
        return cp() * unit::cubic(unit::meter)
            /  (unit::day * unit::barsa);
    }

    std::string toupper(std::string input)
    {
        for (auto& c : input) {
            const auto uc = std::toupper(static_cast<unsigned char>(c));
            c = static_cast<std::string::value_type>(uc);
        }

        return input;
    }
} // Anonymous

namespace SegmentResultHelpers {
    data::Well prod01_results();
    data::Well inje01_results();
} // SegmentResultHelpers

namespace {
/* conversion factor for whenever 'day' is the unit of measure, whereas we
 * expect input in SI units (seconds)
 */
static const int day = 24 * 60 * 60;

double liquid_PI_unit()
{
    return UnitSystem::newMETRIC().to_si(UnitSystem::measure::liquid_productivity_index, 1.0);
}

double gas_PI_unit()
{
    return UnitSystem::newMETRIC().to_si(UnitSystem::measure::gas_productivity_index, 1.0);
}

// This is quite misleading, because the values prepared in the test input
// deck are NOT used.
data::Wells result_wells(const bool w3_injector = true)
{
    // populate with the following pattern:
    //
    // Wells are named W_1, W_2 etc, i.e. wells are 1 indexed.
    //
    // rates on a well are populated with 10 * wellidx . type (where type is
    // 0-1-2 from owg)
    //
    // bhp is wellidx.1
    // bhp is wellidx.2
    //
    // completions are 100*wellidx . type

    // conversion factor Pascal (simulator output) <-> barsa
    const double ps = barsa();

    data::Rates rates1;
    rates1.set( rt::wat, -10.0 / day );
    rates1.set( rt::oil, -10.1 / day );
    rates1.set( rt::gas, -10.2 / day );
    rates1.set( rt::solvent, -10.3 / day );
    rates1.set( rt::dissolved_gas, -10.4 / day );
    rates1.set( rt::vaporized_oil, -10.5 / day );
    rates1.set( rt::reservoir_water, -10.6 / day );
    rates1.set( rt::reservoir_oil, -10.7 / day );
    rates1.set( rt::reservoir_gas, -10.8 / day );
    rates1.set( rt::productivity_index_water, 10.9*liquid_PI_unit());
    rates1.set( rt::productivity_index_oil, 10.11*liquid_PI_unit());
    rates1.set( rt::productivity_index_gas, 10.12*gas_PI_unit());
    rates1.set( rt::well_potential_water, -10.13 / day );
    rates1.set( rt::well_potential_oil, -10.14 / day );
    rates1.set( rt::well_potential_gas, -10.15 / day );
    rates1.set( rt::polymer, -10.16 / day );
    rates1.set( rt::brine, -10.17 / day );
    rates1.set( rt::tracer, -10.18 / day, "SEA" );

    data::Rates rates2;
    rates2.set( rt::wat, -20.0 / day );
    rates2.set( rt::oil, -20.1 / day );
    rates2.set( rt::gas, -20.2 / day );
    rates2.set( rt::solvent, -20.3 / day );
    rates2.set( rt::dissolved_gas, -20.4 / day );
    rates2.set( rt::vaporized_oil, -20.5 / day );
    rates2.set( rt::reservoir_water, -20.6 / day );
    rates2.set( rt::reservoir_oil, -20.7 / day );
    rates2.set( rt::reservoir_gas, -20.8 / day );
    rates2.set( rt::productivity_index_water, 20.9*liquid_PI_unit());
    rates2.set( rt::productivity_index_oil, 20.11*liquid_PI_unit());
    rates2.set( rt::productivity_index_gas, 20.12*gas_PI_unit());
    rates2.set( rt::well_potential_water, -20.13 / day );
    rates2.set( rt::well_potential_oil, -20.14 / day );
    rates2.set( rt::well_potential_gas, -20.15 / day );
    rates2.set( rt::polymer, -20.16 / day );
    rates2.set( rt::brine, -20.17 / day );
    rates2.set( rt::tracer, -20.18 / day, "SEA" );

    data::Rates rates3;
    rates3.set( rt::wat, 30.0 / day );
    rates3.set( rt::oil, 30.1 / day );
    rates3.set( rt::gas, 30.2 / day );
    rates3.set( rt::solvent, 30.3 / day );
    rates3.set( rt::dissolved_gas, 30.4 / day );
    rates3.set( rt::vaporized_oil, 30.5 / day );
    rates3.set( rt::reservoir_water, 30.6 / day );
    rates3.set( rt::reservoir_oil, 30.7 / day );
    rates3.set( rt::reservoir_gas, 30.8 / day );
    rates3.set( rt::productivity_index_water, 30.9*liquid_PI_unit());
    rates3.set( rt::productivity_index_oil, 30.11*liquid_PI_unit());
    rates3.set( rt::productivity_index_gas, 30.12*gas_PI_unit());
    rates3.set( rt::well_potential_water, 30.13 / day );
    rates3.set( rt::well_potential_oil, 30.14 / day );
    rates3.set( rt::well_potential_gas, 30.15 / day );
    rates3.set( rt::polymer, 30.16 / day );
    rates3.set( rt::brine, 30.17 / day );
    rates3.set( rt::tracer, 30.18 / day, "SEA" );
    rates3.set( rt::wat_frac, 0.1729 / day );
    rates3.set( rt::gas_frac, 271.8 / day );

    data::Rates rates6;
    rates6.set( rt::wat, 60.0 / day );
    rates6.set( rt::oil, 60.1 / day );
    rates6.set( rt::gas, 60.2 / day );
    rates6.set( rt::solvent, 60.3 / day );
    rates6.set( rt::dissolved_gas, 60.4 / day );
    rates6.set( rt::vaporized_oil, 60.5 / day );
    rates6.set( rt::reservoir_water, 60.6 / day );
    rates6.set( rt::reservoir_oil, 60.7 / day );
    rates6.set( rt::reservoir_gas, 60.8 / day );
    rates6.set( rt::productivity_index_water, 60.9*liquid_PI_unit());
    rates6.set( rt::productivity_index_oil, 60.11*liquid_PI_unit());
    rates6.set( rt::productivity_index_gas, 60.12*gas_PI_unit());
    rates6.set( rt::well_potential_water, 60.13 / day );
    rates6.set( rt::well_potential_oil, 60.14 / day );
    rates6.set( rt::well_potential_gas, 60.15 / day );
    rates6.set( rt::polymer, 60.16 / day );
    rates6.set( rt::brine, 60.17 / day );
    rates6.set( rt::tracer, 60.18 / day, "SEA" );

    /* completion rates */
    data::Rates crates1;
    crates1.set( rt::wat, -100.0 / day );
    crates1.set( rt::oil, -100.1 / day );
    crates1.set( rt::gas, -100.2 / day );
    crates1.set( rt::solvent, -100.3 / day );
    crates1.set( rt::dissolved_gas, -100.4 / day );
    crates1.set( rt::vaporized_oil, -100.5 / day );
    crates1.set( rt::reservoir_water, -100.6 / day );
    crates1.set( rt::reservoir_oil, -100.7 / day );
    crates1.set( rt::reservoir_gas, -100.8 / day );

    data::Rates crates2;
    crates2.set( rt::wat, -200.0 / day );
    crates2.set( rt::oil, -200.1 / day );
    crates2.set( rt::gas, -200.2 / day );
    crates2.set( rt::solvent, -200.3 / day );
    crates2.set( rt::dissolved_gas, -200.4 / day );
    crates2.set( rt::vaporized_oil, -200.5 / day );
    crates2.set( rt::reservoir_water, -200.6 / day );
    crates2.set( rt::reservoir_oil, -200.7 / day );
    crates2.set( rt::reservoir_gas, -200.8 / day );

    data::Rates crates3;
    crates3.set( rt::wat, 300.0 / day );
    crates3.set( rt::oil, 300.1 / day );
    crates3.set( rt::gas, 300.2 / day );
    crates3.set( rt::solvent, 300.3 / day );
    crates3.set( rt::dissolved_gas, 300.4 / day );
    crates3.set( rt::vaporized_oil, 300.5 / day );
    crates3.set( rt::reservoir_water, 300.6 / day );
    crates3.set( rt::reservoir_oil, 300.7 / day );
    crates3.set( rt::reservoir_gas, 300.8 / day );
    crates3.set( rt::polymer, 300.16 / day );
    crates3.set( rt::brine, 300.17 / day );
    crates3.set( rt::wat_frac, 0.618 / day );
    crates3.set( rt::gas_frac, 314.1 / day );

    data::Rates crates6;
    crates6.set( rt::wat, 600.0 / day );
    crates6.set( rt::oil, 600.1 / day );
    crates6.set( rt::gas, 600.2 / day );
    crates6.set( rt::solvent, 600.3 / day );
    crates6.set( rt::dissolved_gas, 600.4 / day );
    crates6.set( rt::vaporized_oil, 600.5 / day );
    crates6.set( rt::reservoir_water, 600.6 / day );
    crates6.set( rt::reservoir_oil, 600.7 / day );
    crates6.set( rt::reservoir_gas, 600.8 / day );

    // Segment vectors
    auto segment = ::Opm::data::Segment{};
    segment.rates.set(rt::wat,  123.45*sm3_pr_day());
    segment.rates.set(rt::oil,  543.21*sm3_pr_day());
    segment.rates.set(rt::gas, 1729.496*sm3_pr_day());
    {
        const auto pres_idx = Opm::data::SegmentPressures::Value::Pressure;
        segment.pressures[pres_idx] = 314.159*unit::barsa;
    }
    segment.segNumber = 1;

    // The global index assigned to the completion must be manually
    // syncronized with the global index in the COMPDAT keyword in the input
    // deck.

    // Recall: Only injecting connections go into filtration related summary
    // quantities.
    const auto zero_filtrate = data::ConnectionFiltrate {};

    const auto con_filtrate = data::ConnectionFiltrate {
        /* rate = */ 0.1*sm3_pr_day(),
        /* total = */ 1*sm3(),
        /* skin_factor = */ 3,
        /* thickness = */ 0.01*unit::meter,
        /* perm = */ 1.e-3*unit::darcy,
        /* poro = */ 0.2,
        /* radius = */ 0.05*unit::meter,
        /* area_of_flow = */ 10.0*unit::square(unit::meter),
        /* flow_factor = */ 0.75,
        /* fracture_rate = */ 0.025*sm3_pr_day()
    };

    const auto con_fracture = data::ConnectionFracture {
        .area             =  12.34*sm3(),
        .flux             =   4.56*sm3_pr_day(),
        .height           =   5.67*prefix::centi*unit::meter,
        .length           =   6.78*unit::meter,
        .WI               =  78.91011*cp_rm3_per_db(),
        .volume           =  89.1*sm3(),
        .filter_volume    =   9.101112*sm3(),
        .avg_width        =  30.48*prefix::centi*unit::meter,
        .avg_filter_width =   3.4*prefix::centi*unit::meter,
        .inj_pressure     =  34.56*unit::barsa,
        .inj_bhp          =  45.67*unit::barsa,
        .inj_wellrate     = 512.1024*sm3_pr_day()
    };

    const auto& w3_con_filtrate = w3_injector ? con_filtrate : zero_filtrate;
    const auto& w3_con_fracture = w3_injector ? con_fracture : data::ConnectionFracture{};

    data::Connection well1_comp1 { 0  , crates1, 1.9 *unit::barsa, -123.4 *rm3_pr_day(), 314.15, 0.35 , 0.25,   2.718e2, 111.222*cp_rm3_per_db(), 0.0, 1.0, 0, zero_filtrate};
    data::Connection well2_comp1 { 1  , crates2, 1.10*unit::barsa, - 23.4 *rm3_pr_day(), 212.1 , 0.78 , 0.0 ,  12.34   , 222.333*cp_rm3_per_db(), 0.0, 1.0, 0, zero_filtrate};
    data::Connection well2_comp2 { 101, crates3, 1.11*unit::barsa, -234.5 *rm3_pr_day(), 150.6 , 0.001, 0.89, 100.0    , 333.444*cp_rm3_per_db(), 0.0, 1.0, 0, con_filtrate /* output should be zero since it is a producer */};
    data::Connection well3_comp1 { 2  , crates3, 1.11*unit::barsa,  432.1 *rm3_pr_day(), 456.78, 0.0  , 0.15, 432.1    , 444.555*cp_rm3_per_db(), 0.0, 1.0, 0, w3_con_filtrate, w3_con_fracture};
    data::Connection well6_comp1 { 77 , crates6, 6.11*unit::barsa,  321.09*rm3_pr_day(), 656.78, 0.0  , 0.65, 632.1    , 555.666*cp_rm3_per_db(), 0.0, 1.0, 0, zero_filtrate};

    /*
      The completions
    */
    data::WellFiltrate zero_well_filtrate {}; // only injectors are considered for filtration related
    data::WellFiltrate well_filtrate {0.1 * sm3_pr_day(), 1 * sm3(), 0.3 * unit::ppm};
    data::Well well1 {
        rates1, 0.1 * ps, 0.2 * ps, 0.3 * ps, 1, 1.0,
        zero_well_filtrate,
        ::Opm::Well::Status::OPEN,

        { {well1_comp1} },
        { { segment.segNumber, segment } },
        data::CurrentControl{},
        data::GuideRateValue{}
    };
    well1.current_control.isProducer = true;
    well1.current_control.prod = ::Opm::Well::ProducerCMode::THP;
    well1.guide_rates.set(data::GuideRateValue::Item::Oil, 123.456*sm3_pr_day())
                     .set(data::GuideRateValue::Item::Gas, 2345.67*sm3_pr_day());

    well1.limits
        .set(data::WellControlLimits::Item::Bhp, 123.456*barsa())
        .set(data::WellControlLimits::Item::OilRate, 1618.034*sm3_pr_day())
        .set(data::WellControlLimits::Item::GasRate, 31415.926*sm3_pr_day())
        .set(data::WellControlLimits::Item::ResVRate, 2109.876*rm3_pr_day())
        .set(data::WellControlLimits::Item::LiquidRate, 2000.0*sm3_pr_day())
        .set(data::WellControlLimits::Item::WaterRate, 381.966*sm3_pr_day());

    using SegRes = decltype(well1.segments);
    using Ctrl = data::CurrentControl;
    using GRValue = data::GuideRateValue;

    data::Well well2 {
        rates2, 1.1 * ps, 1.2 * ps, 1.3 * ps, 2, 1.0,
        well_filtrate, /* well2 is a producer, it should output zero values for filtrate rated summary output */

        ::Opm::Well::Status::OPEN,

        { {well2_comp1 , well2_comp2} }, SegRes{}, Ctrl{}, GRValue{}
    };

    well2.current_control.prod = ::Opm::Well::ProducerCMode::ORAT;
    well2.guide_rates.set(GRValue::Item::Water, 654.321*sm3_pr_day());

    // No LRAT limit.
    well2.limits
        .set(data::WellControlLimits::Item::Bhp, 12.345*barsa())
        .set(data::WellControlLimits::Item::OilRate, 2121.21*sm3_pr_day())
        .set(data::WellControlLimits::Item::GasRate, 12121.2*sm3_pr_day())
        .set(data::WellControlLimits::Item::ResVRate, 121.21*rm3_pr_day())
        .set(data::WellControlLimits::Item::WaterRate, 212.121*sm3_pr_day());

    data::Well well3 {
        rates3, 2.1 * ps, 2.2 * ps, 2.3 * ps, 3, 1.0,
        well_filtrate,

        ::Opm::Well::Status::OPEN,

        { {well3_comp1} }, SegRes{}, Ctrl{}, GRValue{}
    };
    well3.limits
        .set(data::WellControlLimits::Item::Bhp, 234.5*barsa());

    well3.current_control.isProducer = !w3_injector;
    if (! well3.current_control.isProducer) { // W_3 is injector
        well3.current_control.inj = ::Opm::Well::InjectorCMode::BHP;

        // Injector, preferred phase = WATER => WRAT only.
        well3.limits
            .set(data::WellControlLimits::Item::WaterRate, 345.67*sm3_pr_day());
    }
    else {
        well3.current_control.prod = ::Opm::Well::ProducerCMode::BHP;

        auto& xc = well3.connections[0];
        xc.reservoir_rate = - xc.reservoir_rate;

        for (const auto& p : { rt::wat, rt::oil, rt::gas, rt::solvent,
                    rt::dissolved_gas, rt::vaporized_oil,
                    rt::reservoir_water, rt::reservoir_oil, rt::reservoir_gas,
                    rt::polymer, rt::brine })
        {
            xc.rates.set(p, - xc.rates.get(p));
        }

        // Only GRAT and LRAT limits.
        well3.limits
            .set(data::WellControlLimits::Item::GasRate, 34567.89*sm3_pr_day())
            .set(data::WellControlLimits::Item::LiquidRate, 333.444*sm3_pr_day());
    }

    well3.guide_rates.set(GRValue::Item::ResV, 355.113*sm3_pr_day());

    data::Well well6 {
        rates6, 2.1 * ps, 2.2 * ps, 2.3 * ps, 3, 1.0,
        well_filtrate,

        ::Opm::Well::Status::OPEN,

        { {well6_comp1} }, SegRes{}, Ctrl{}, GRValue{}
    };
    well6.current_control.isProducer = false;
    well6.current_control.inj = ::Opm::Well::InjectorCMode::GRUP;
    well6.guide_rates.set(GRValue::Item::Gas, 222.333*sm3_pr_day())
                     .set(GRValue::Item::Water, 333.444*sm3_pr_day());

    // GRAT only
    well6.limits
        .set(data::WellControlLimits::Item::GasRate, 30.0e3*sm3_pr_day());

    data::Wells wellrates;

    wellrates["W_1"] = well1;
    wellrates["W_2"] = well2;
    wellrates["W_3"] = well3;
    wellrates["W_6"] = well6;

    wellrates["INJE01"] = SegmentResultHelpers::inje01_results();
    wellrates["PROD01"] = SegmentResultHelpers::prod01_results();

    return wellrates;
}

data::GroupAndNetworkValues result_group_nwrk()
{
    using GRValue = data::GuideRateValue;

    data::GroupAndNetworkValues grp_nwrk;
    data::GroupConstraints cgc_group;

    cgc_group.set(p_cmode::NONE, i_cmode::VREP, i_cmode::RATE);
    {
        auto& grp = grp_nwrk.groupData["G_1"];
        grp.currentControl = cgc_group;

        grp.guideRates.production
            .set(GRValue::Item::Oil, 1111.2222*sm3_pr_day())
            .set(GRValue::Item::Gas, 2222.3333*sm3_pr_day())
            .set(GRValue::Item::Water, 3333.4444*sm3_pr_day())
            .set(GRValue::Item::ResV, 4444.5555*sm3_pr_day());

        grp.guideRates.injection
            .set(GRValue::Item::Gas, 9999.8888*sm3_pr_day())
            .set(GRValue::Item::Water, 8888.7777*sm3_pr_day());
    }

    cgc_group.set(p_cmode::ORAT, i_cmode::RESV, i_cmode::FLD);
    grp_nwrk.groupData["G_2"].currentControl = cgc_group;

    cgc_group.set(p_cmode::GRAT, i_cmode::REIN, i_cmode::VREP);
    grp_nwrk.groupData["G_3"].currentControl = cgc_group;

    cgc_group.set(p_cmode::NONE, i_cmode::NONE, i_cmode::NONE);
    grp_nwrk.groupData["FIELD"].currentControl = cgc_group;

    grp_nwrk.nodeData["G_1"].pressure = 33.44*Opm::unit::barsa;
    grp_nwrk.nodeData["G_2"].pressure = 23.45*Opm::unit::barsa;
    grp_nwrk.nodeData["PLAT-A"].pressure = 21.0*Opm::unit::barsa;

    grp_nwrk.nodeData["G_1"].converged_pressure = 33.45*Opm::unit::barsa;
    grp_nwrk.nodeData["G_2"].converged_pressure = 23.46*Opm::unit::barsa;
    grp_nwrk.nodeData["PLAT-A"].converged_pressure = 21.0*Opm::unit::barsa;

    grp_nwrk.branchData["G_1"].pressure_drop = 12.44*Opm::unit::barsa;
    grp_nwrk.branchData["G_1"].oil_rate = 123.456*sm3_pr_day();
    grp_nwrk.branchData["G_1"].water_rate = 23.456*sm3_pr_day();
    grp_nwrk.branchData["G_1"].gas_rate = 12345.6*sm3_pr_day();

    grp_nwrk.convergedBranchData["G_1"].pressure_drop = 12.45*Opm::unit::barsa;
    grp_nwrk.convergedBranchData["G_1"].oil_rate = 123.457*sm3_pr_day();
    grp_nwrk.convergedBranchData["G_1"].water_rate = 23.457*sm3_pr_day();
    grp_nwrk.convergedBranchData["G_1"].gas_rate = 12345.7*sm3_pr_day();


    return grp_nwrk;
}

std::unique_ptr< EclIO::ESmry > readsum( const std::string& base ) {
    return std::make_unique<EclIO::ESmry>(base);
}

bool ecl_sum_has_key( const EclIO::ESmry* smry,
                      const std::string&  key )
{
    return smry->hasKey(key);
}

bool ecl_sum_has_field_var( const EclIO::ESmry* smry,
                            const std::string&  variable )
{
    return smry->hasKey(variable);
}

double ecl_sum_get_field_var(const EclIO::ESmry* smry,
                             const int           timeIdx,
                             const std::string&  var)
{
    return smry->get(var)[timeIdx];
}

bool ecl_sum_has_general_var( const EclIO::ESmry* smry,
                              const std::string&  variable)
{
    return smry->hasKey(variable);
}

double ecl_sum_get_general_var(const EclIO::ESmry* smry,
                               const int           timeIdx,
                               const std::string&  var)
{
    return smry->get(var)[timeIdx];
}

double ecl_sum_get_well_var( const EclIO::ESmry* smry,
                             const int           timeIdx,
                             const std::string&  wellname,
                             const std::string&  variable )
{
    return smry->get(fmt::format("{}:{}", variable, wellname))[timeIdx];
}

double ecl_sum_get_group_var( const EclIO::ESmry* smry,
                              const int           timeIdx,
                              const std::string&  groupname,
                              const std::string&  variable )
{
    return smry->get(fmt::format("{}:{}", variable, groupname))[timeIdx];
}

double ecl_sum_get_well_completion_var( const EclIO::ESmry* smry,
                                        const int           timeIdx,
                                        const std::string&  wellname,
                                        const std::string&  variable,
                                        const int           completion)
{
    return smry->get(fmt::format("{}:{}:{}", variable, wellname, completion))[timeIdx];
}

double ecl_sum_get_well_connection_var( const EclIO::ESmry* smry,
                                        const int           timeIdx,
                                        const std::string&  wellname,
                                        const std::string&  variable,
                                        const int           i,
                                        const int           j,
                                        const int           k)
{
    return smry->get(fmt::format("{}:{}:{},{},{}", variable, wellname, i, j, k))[timeIdx];
}

bool ecl_sum_has_well_connection_var( const EclIO::ESmry* smry,
                                      const std::string&  wellname,
                                      const std::string&  variable,
                                      const int           i,
                                      const int           j,
                                      const int           k)
{
    const auto key = fmt::format("{}:{}:{},{},{}", variable, wellname, i, j, k);
    return ecl_sum_has_key(smry, key);
}

struct setup
{
    Deck deck;
    EclipseState es;
    const EclipseGrid& grid;
    Schedule schedule;
    SummaryConfig config;
    data::Wells wells;
    data::WellBlockAveragePressures wbp;
    data::GroupAndNetworkValues grp_nwrk;
    std::string name;
    WorkArea ta;

    // ------------------------------------------------------------------------

    setup(std::string        case_name,
          const std::string& path = "summary_deck.DATA",
          const bool         w3_injector = true)
        : deck     { Parser{}.parseFile(path) }
        , es       { deck }
        , grid     { es.getInputGrid() }
        , schedule { deck, es, std::make_shared<Python>() }
        , config   { deck, schedule, es.fieldProps(), es.aquifer() }
        , wells    { result_wells(w3_injector) }
        , wbp      {}
        , grp_nwrk { result_group_nwrk() }
        , name     { toupper(std::move(case_name)) }
        , ta       { "summary_test" }
    {}
};

} // Anonymous namespace

BOOST_AUTO_TEST_SUITE(Summary)

// Tests read the deck, write (synthetic) summary output, read the summary
// output, and compare those values with the input.

BOOST_AUTO_TEST_CASE(PhysicalOutputSequenceBeyondScheduleSize)
{
    setup cfg {"summary_output_sequence"};

    auto writer = out::Summary {cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name};

    const auto st
        = SummaryState {TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()};

    // Deliberately use the first output step outside the Schedule's valid index range.
    const auto outputStep = static_cast<int>(cfg.schedule.size());
    writer.add_timestep(st,
                        /* report_step = */ 1,
                        /* ministep_id = */ 0,
                        /* isSubstep = */ true,
                        outputStep);

    BOOST_CHECK_NO_THROW(writer.write());

    auto summaryFile = EclIO::EclFile {cfg.name + ".UNSMRY"};
    auto sequence = std::optional<int> {};
    const auto& arrayNames = summaryFile.arrayNames();
    for (auto index = std::size_t {0}; index < arrayNames.size(); ++index) {
        if (arrayNames[index] == "SEQHDR") {
            sequence = summaryFile.get<int>(static_cast<int>(index)).front();
            break;
        }
    }

    BOOST_REQUIRE(sequence.has_value());
    BOOST_CHECK_EQUAL(*sequence, outputStep);
}

BOOST_AUTO_TEST_CASE(LGR_summaryconfig_grid_ctor_populates_NUMS)
{
    // The production EclipseGrid ctor must wire an LGR-aware CellIndexMapper
    // internally, so an explicit-(I,J,K) LC* record resolves to
    // NUMS == grid-local linearised Cartesian cell index + 1.
    //
    // The global-only convenience ctor leaves node.number ==
    // SummaryNode::default_number, which makes the runtime LgrConnectionValue
    // evaluator emit nothing — that is exactly the production gap this closes.
    const std::string lgr_conn_deck = R"(
RUNSPEC
TITLE
   LGR_SUMMARY_PR4D_TEST
DIMENS
   3 1 1 /
TABDIMS
/
EQLDIMS
/
OIL
GAS
WATER
DISGAS
FIELD
START
   1 'JAN' 2015 /
WELLDIMS
   2 1 1 2 /
UNIFOUT
GRID
CARFIN
'LGR1'  1  1  1  1  1  1  3  3  1 /
ENDFIN
CARFIN
'LGR2'  3  3  1  1  1  1  3  3  1 /
ENDFIN
DX
   3*2333 /
DY
   3*3500 /
DZ
   3*50 /
TOPS
   3*8325 /
PORO
   3*0.3 /
PERMX
   3*500 /
PERMY
   3*250 /
PERMZ
   3*200 /
PROPS
PVTW
   4017.55 1.038 3.22E-6 0.318 0.0 /
ROCK
   14.7 3E-6 /
SWOF
   0.12 0.0   1.0  0.0
   1.0  1.0   0.0  0.0 /
PVDO
   400  1.0627  1.180
   800  1.0483  1.181 /
PVDG
   400  5.9e-3  0.013
   800  2.95e-3 0.014 /
DENSITY
   53.0  64.79  0.0702 /
SOLUTION
EQUIL
   8400.0  4800.0  8450.0  0.0  8335.0  0.0 /
SUMMARY
LCOPR
   'LGR2'  'PROD'  3 3 1 /
/
SCHEDULE
WELSPECL
   'PROD'  'G1'  'LGR2'  3  3  8400  'OIL' /
/
COMPDATL
   'PROD'  'LGR2'  3  3  1  1  'OPEN'  1*  1*  0.5 /
/
WCONPROD
   'PROD'  'OPEN'  'ORAT'  20000  4*  1000 /
/
TSTEP
   1 /
)";

    WorkArea ta { "lgr_summary_pr4d" };

    const auto deck   = Parser{}.parseString(lgr_conn_deck);
    const auto es     = EclipseState{ deck };
    const auto& grid  = es.getInputGrid();
    const auto  sched = Schedule{ deck, es, std::make_shared<Python>() };

    // LGR2 is 3x3x1; the LCOPR record is at (3,3,1) → (i,j,k)=(2,2,0).
    const int expected_nums =
        static_cast<int>(grid.getLGRCell("LGR2").getGlobalIndex(2, 2, 0)) + 1;

    // SummaryConfig stays decoupled from EclipseGrid: the client supplies an
    // LGR-aware GridDims callback (global dims for "", the LGR's own dims for a
    // known label, default GridDims otherwise) through the std::function ctor.
    const auto lgrDims = [&grid](const std::string& gridID) -> GridDims {
        if (gridID.empty()) {
            return GridDims{ grid.getNX(), grid.getNY(), grid.getNZ() };
        }
        const auto labels = grid.get_all_lgr_labels();
        if (std::ranges::find(labels, gridID) == labels.end()) {
            return GridDims{};
        }
        const auto& lgr = grid.getLGRCell(gridID);
        return GridDims{ lgr.getNX(), lgr.getNY(), lgr.getNZ() };
    };

    auto parseCtx = ParseContext{};
    auto errors   = ErrorGuard{};
    const auto config = SummaryConfig{
        deck, sched, es.fieldProps(), es.aquifer(), parseCtx, errors, lgrDims
    };

    BOOST_CHECK_MESSAGE(config.hasKeyword("LCOPR"),
                        R"(We must have nodes for "LCOPR".)");
    const auto lcopr = config.keywords("LCOPR");
    BOOST_REQUIRE_EQUAL(lcopr.size(), std::size_t{1});
    BOOST_CHECK_EQUAL(lcopr.front().number(), expected_nums);

    // Contrast: the global-only convenience ctor leaves NUMS unset.
    const auto config_global =
        SummaryConfig{ deck, sched, es.fieldProps(), es.aquifer() };
    BOOST_REQUIRE_MESSAGE(config_global.hasKeyword("LCOPR"),
                          R"(Global-only ctor still registers "LCOPR".)");
    const auto lcopr_global = config_global.keywords("LCOPR");
    BOOST_REQUIRE_EQUAL(lcopr_global.size(), std::size_t{1});
    BOOST_CHECK_EQUAL(lcopr_global.front().number(),
                      Opm::EclIO::SummaryNode::default_number);
}

BOOST_AUTO_TEST_CASE(well_keywords)
{
    setup cfg( "test_summary_well" );

    // Force to run in a directory, to make sure the basename with
    // leading path works.
    cfg.ta.makeSubDir( "PATH" );
    cfg.name = "PATH/CASE";

    {
        using Quantity = data::WellBlockAvgPress::Quantity;

        {
            auto& wbp = cfg.wbp.values["W_1"];

            wbp[Quantity::WBP]  = 123.456*unit::barsa;
            wbp[Quantity::WBP4] = 123.567*unit::barsa;
            wbp[Quantity::WBP5] = 123.678*unit::barsa;
            wbp[Quantity::WBP9] = 123.789*unit::barsa;
        }

        {
            auto& wbp = cfg.wbp.values["W_2"];

            wbp[Quantity::WBP]  = 12.31*unit::barsa;
            wbp[Quantity::WBP4] = 12.34*unit::barsa;
            wbp[Quantity::WBP5] = 12.35*unit::barsa;
            wbp[Quantity::WBP9] = 12.39*unit::barsa;
        }

        {
            auto& wbp = cfg.wbp.values["W_3"];

            wbp[Quantity::WBP]  = 1.21*unit::barsa;
            wbp[Quantity::WBP4] = 1.24*unit::barsa;
            wbp[Quantity::WBP5] = 1.25*unit::barsa;
            wbp[Quantity::WBP9] = 1.29*unit::barsa;
        }

        {
            auto& wbp = cfg.wbp.values["W_6"];

            wbp[Quantity::WBP]  = 1.1*unit::barsa;
            wbp[Quantity::WBP4] = 1.4*unit::barsa;
            wbp[Quantity::WBP5] = 1.5*unit::barsa;
            wbp[Quantity::WBP9] = 1.9*unit::barsa;
        }
    }

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    /* Production rates */
    BOOST_CHECK_CLOSE( 10.0, ecl_sum_get_well_var( resp, 1, "W_1", "WWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.18, ecl_sum_get_well_var( resp, 1, "W_1", "WTPRSEA" ), 1e-5 );

    BOOST_CHECK_CLOSE( 20.0, ecl_sum_get_well_var( resp, 1, "W_2", "WWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.18, ecl_sum_get_well_var( resp, 1, "W_2", "WTPRSEA" ), 1e-5 );

    BOOST_CHECK_CLOSE( 10.1, ecl_sum_get_well_var( resp, 1, "W_1", "WOPR" ), 1e-5 );

    BOOST_CHECK_CLOSE( 20.1, ecl_sum_get_well_var( resp, 1, "W_2", "WOPR" ), 1e-5 );

    BOOST_CHECK_CLOSE( 10.2, ecl_sum_get_well_var( resp, 1, "W_1", "WGPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.8, ecl_sum_get_well_var( resp, 1, "W_1", "WGVPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2, ecl_sum_get_well_var( resp, 1, "W_2", "WGPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.8, ecl_sum_get_well_var( resp, 1, "W_2", "WGVPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.0 + 10.1, ecl_sum_get_well_var( resp, 1, "W_1", "WLPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.0 + 20.1, ecl_sum_get_well_var( resp, 1, "W_2", "WLPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.3, ecl_sum_get_well_var( resp, 1, "W_1", "WNPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.3, ecl_sum_get_well_var( resp, 1, "W_2", "WNPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.16, ecl_sum_get_well_var( resp, 1, "W_1", "WCPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.17, ecl_sum_get_well_var( resp, 1, "W_1", "WSPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.4, ecl_sum_get_well_var( resp, 1, "W_1", "WGPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.4, ecl_sum_get_well_var( resp, 1, "W_2", "WGPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 - 10.4, ecl_sum_get_well_var( resp, 1, "W_1", "WGPRF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2 - 20.4, ecl_sum_get_well_var( resp, 1, "W_2", "WGPRF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.6 + 10.7 + 10.8,
                                    ecl_sum_get_well_var( resp, 1, "W_1", "WVPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.6 + 20.7 + 20.8,
                                    ecl_sum_get_well_var( resp, 1, "W_2", "WVPR" ), 1e-5 );

    BOOST_CHECK_CLOSE( 10.5, ecl_sum_get_well_var( resp, 1, "W_1", "WOPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.5, ecl_sum_get_well_var( resp, 1, "W_2", "WOPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.1 - 10.5), ecl_sum_get_well_var( resp, 1, "W_1", "WOPRF" ), 1e-5 );
    BOOST_CHECK_CLOSE( (20.1 - 20.5), ecl_sum_get_well_var( resp, 1, "W_2", "WOPRF" ), 1e-5 );

    BOOST_CHECK_CLOSE( -10.13, ecl_sum_get_well_var( resp, 1, "W_1", "WWPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -10.14, ecl_sum_get_well_var( resp, 1, "W_1", "WOPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -10.15, ecl_sum_get_well_var( resp, 1, "W_1", "WGPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -20.13, ecl_sum_get_well_var( resp, 1, "W_2", "WWPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -20.14, ecl_sum_get_well_var( resp, 1, "W_2", "WOPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -20.15, ecl_sum_get_well_var( resp, 1, "W_2", "WGPP" ), 1e-5 );
    BOOST_CHECK_CLOSE(  30.13, ecl_sum_get_well_var( resp, 1, "W_3", "WWPI" ), 1e-5 );
    BOOST_CHECK_CLOSE(  60.15, ecl_sum_get_well_var( resp, 1, "W_6", "WGPI" ), 1e-5 );

    BOOST_CHECK_CLOSE( 10.9 , ecl_sum_get_well_var( resp, 1, "W_1", "WPIW" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 10.11, ecl_sum_get_well_var( resp, 1, "W_1", "WPIO" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 10.12, ecl_sum_get_well_var( resp, 1, "W_1", "WPIG" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 10.11, ecl_sum_get_well_var( resp, 1, "W_1", "WPI"  ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 21.01, ecl_sum_get_well_var( resp, 1, "W_1", "WPIL" ), 1.0e-5 );

    BOOST_CHECK_CLOSE(10.1 / (123.456 - 0.1), ecl_sum_get_well_var( resp, 1, "W_1", "WPI1" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(10.1 / (123.567 - 0.1), ecl_sum_get_well_var( resp, 1, "W_1", "WPI4" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(10.1 / (123.678 - 0.1), ecl_sum_get_well_var( resp, 1, "W_1", "WPI5" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(10.1 / (123.789 - 0.1), ecl_sum_get_well_var( resp, 1, "W_1", "WPI9" ), 1.0e-5 );

    BOOST_CHECK_CLOSE(20.1 / (12.31 - 1.1), ecl_sum_get_well_var(resp, 1, "W_2", "WPI1"), 1.0e-5);

    BOOST_CHECK_CLOSE(-30.0 / (1.24 - 2.1), ecl_sum_get_well_var(resp, 1, "W_3", "WPI4"), 1.0e-5);

    BOOST_CHECK_CLOSE(-60.2 / (1.9  - 2.1), ecl_sum_get_well_var(resp, 1, "W_6", "WPI9"), 1.0e-5);

    BOOST_CHECK_CLOSE( 20.9 , ecl_sum_get_well_var( resp, 1, "W_2", "WPIW" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 20.11, ecl_sum_get_well_var( resp, 1, "W_2", "WPIO" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 20.12, ecl_sum_get_well_var( resp, 1, "W_2", "WPIG" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 20.11, ecl_sum_get_well_var( resp, 1, "W_2", "WPI"  ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 41.01, ecl_sum_get_well_var( resp, 1, "W_2", "WPIL" ), 1.0e-5 );

    BOOST_CHECK_CLOSE( 30.9 , ecl_sum_get_well_var( resp, 1, "W_3", "WPIW" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 30.11, ecl_sum_get_well_var( resp, 1, "W_3", "WPIO" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 30.12, ecl_sum_get_well_var( resp, 1, "W_3", "WPIG" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 30.9 , ecl_sum_get_well_var( resp, 1, "W_3", "WPI"  ), 1.0e-5 );

    BOOST_CHECK_CLOSE(  60.9 , ecl_sum_get_well_var( resp, 1, "W_6", "WPIW" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(  60.11, ecl_sum_get_well_var( resp, 1, "W_6", "WPIO" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(  60.12, ecl_sum_get_well_var( resp, 1, "W_6", "WPIG" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(  60.12, ecl_sum_get_well_var( resp, 1, "W_6", "WPI"  ), 1.0e-5 );

    BOOST_CHECK_CLOSE( 123.456, ecl_sum_get_well_var(resp, 1, "W_1", "WOPGR"), 1.0e-5);
    BOOST_CHECK_CLOSE(2345.67 , ecl_sum_get_well_var(resp, 1, "W_1", "WGPGR"), 1.0e-5);
    BOOST_CHECK_CLOSE( 654.321, ecl_sum_get_well_var(resp, 1, "W_2", "WWPGR"), 1.0e-5);
    BOOST_CHECK_CLOSE( 222.333, ecl_sum_get_well_var(resp, 1, "W_6", "WGIGR"), 1.0e-5);
    BOOST_CHECK_CLOSE( 333.444, ecl_sum_get_well_var(resp, 1, "W_6", "WWIGR"), 1.0e-5);

    /* Production totals */
    BOOST_CHECK_CLOSE( 10.0, ecl_sum_get_well_var( resp, 1, "W_1", "WWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.18, ecl_sum_get_well_var( resp, 1, "W_1", "WTPTSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.0, ecl_sum_get_well_var( resp, 1, "W_2", "WWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.18, ecl_sum_get_well_var( resp, 1, "W_2", "WTPTSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1, ecl_sum_get_well_var( resp, 1, "W_1", "WOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1, ecl_sum_get_well_var( resp, 1, "W_2", "WOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2, ecl_sum_get_well_var( resp, 1, "W_1", "WGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2, ecl_sum_get_well_var( resp, 1, "W_2", "WGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.3, ecl_sum_get_well_var( resp, 1, "W_1", "WNPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.3, ecl_sum_get_well_var( resp, 1, "W_2", "WNPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.0 + 10.1), ecl_sum_get_well_var( resp, 1, "W_1", "WLPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( (20.0 + 20.1), ecl_sum_get_well_var( resp, 1, "W_2", "WLPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.5, ecl_sum_get_well_var( resp, 1, "W_1", "WOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.5, ecl_sum_get_well_var( resp, 1, "W_2", "WOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.1 - 10.5), ecl_sum_get_well_var( resp, 1, "W_1", "WOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( (20.1 - 20.5), ecl_sum_get_well_var( resp, 1, "W_2", "WOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.6 + 10.7 + 10.8,
                                        ecl_sum_get_well_var( resp, 1, "W_1", "WVPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.6 + 20.7 + 20.8,
                                        ecl_sum_get_well_var( resp, 1, "W_2", "WVPT" ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * 10.0, ecl_sum_get_well_var( resp, 2, "W_1", "WWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.18, ecl_sum_get_well_var( resp, 2, "W_1", "WTPTSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.0, ecl_sum_get_well_var( resp, 2, "W_2", "WWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.1, ecl_sum_get_well_var( resp, 2, "W_1", "WOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.1, ecl_sum_get_well_var( resp, 2, "W_2", "WOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.2, ecl_sum_get_well_var( resp, 2, "W_1", "WGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.2, ecl_sum_get_well_var( resp, 2, "W_2", "WGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( ( 20.0 + 20.1 ), ecl_sum_get_well_var( resp, 2, "W_2", "WLPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (20.0 + 20.1), ecl_sum_get_well_var( resp, 2, "W_2", "WLPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.3, ecl_sum_get_well_var( resp, 2, "W_1", "WNPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.3, ecl_sum_get_well_var( resp, 2, "W_2", "WNPT" ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * 10.4, ecl_sum_get_well_var( resp, 2, "W_1", "WGPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.4, ecl_sum_get_well_var( resp, 2, "W_2", "WGPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * ( 10.2 - 10.4 ), ecl_sum_get_well_var( resp, 2, "W_1", "WGPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * ( 20.2 - 20.4 ), ecl_sum_get_well_var( resp, 2, "W_2", "WGPTF" ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * 10.5, ecl_sum_get_well_var( resp, 2, "W_1", "WOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.5, ecl_sum_get_well_var( resp, 2, "W_2", "WOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * ( 10.1 - 10.5 ), ecl_sum_get_well_var( resp, 2, "W_1", "WOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * ( 20.1 - 20.5 ), ecl_sum_get_well_var( resp, 2, "W_2", "WOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.6 + 10.7 + 10.8),
                                        ecl_sum_get_well_var( resp, 2, "W_1", "WVPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (20.6 + 20.7 + 20.8),
                                        ecl_sum_get_well_var( resp, 2, "W_2", "WVPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.16, ecl_sum_get_well_var( resp, 2, "W_1", "WCPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.17, ecl_sum_get_well_var( resp, 2, "W_1", "WSPT" ), 1e-5 );

    /* Production rates (history) */
    BOOST_CHECK_CLOSE( 10, ecl_sum_get_well_var( resp, 1, "W_1", "WWPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20, ecl_sum_get_well_var( resp, 1, "W_2", "WWPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1, ecl_sum_get_well_var( resp, 1, "W_1", "WOPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1, ecl_sum_get_well_var( resp, 1, "W_2", "WOPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2, ecl_sum_get_well_var( resp, 1, "W_1", "WGPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2, ecl_sum_get_well_var( resp, 1, "W_2", "WGPRH" ), 1e-5 );

    /* Production totals (history) */
    BOOST_CHECK_CLOSE( 2 * 10.0, ecl_sum_get_well_var( resp, 2, "W_1", "WWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.0, ecl_sum_get_well_var( resp, 2, "W_2", "WWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.1, ecl_sum_get_well_var( resp, 2, "W_1", "WOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.1, ecl_sum_get_well_var( resp, 2, "W_2", "WOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 10.2, ecl_sum_get_well_var( resp, 2, "W_1", "WGPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 20.2, ecl_sum_get_well_var( resp, 2, "W_2", "WGPTH" ), 1e-5 );

    /* Injection rates */
    BOOST_CHECK_CLOSE( 30.0, ecl_sum_get_well_var( resp, 1, "W_3", "WWIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.18, ecl_sum_get_well_var( resp, 1, "W_3", "WTIRSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.6, ecl_sum_get_well_var( resp, 1, "W_3", "WWVIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.8, ecl_sum_get_well_var( resp, 1, "W_3", "WGVIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.2, ecl_sum_get_well_var( resp, 1, "W_3", "WGIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.3, ecl_sum_get_well_var( resp, 1, "W_3", "WNIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.16, ecl_sum_get_well_var( resp, 1, "W_3", "WCIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.17, ecl_sum_get_well_var( resp, 1, "W_3", "WSIR" ), 1e-5 );

    /* Injection totals */
    BOOST_CHECK_CLOSE( 30.0, ecl_sum_get_well_var( resp, 1, "W_3", "WWIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.18, ecl_sum_get_well_var( resp, 1, "W_3", "WTITSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.2, ecl_sum_get_well_var( resp, 1, "W_3", "WGIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.3, ecl_sum_get_well_var( resp, 1, "W_3", "WNIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.16, ecl_sum_get_well_var( resp, 1, "W_3", "WCIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( (30.6 + 30.7 + 30.8),
                       ecl_sum_get_well_var( resp, 1, "W_3", "WVIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 30.0, ecl_sum_get_well_var( resp, 2, "W_3", "WWIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 30.18, ecl_sum_get_well_var( resp, 2, "W_3", "WTITSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 30.2, ecl_sum_get_well_var( resp, 2, "W_3", "WGIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 30.3, ecl_sum_get_well_var( resp, 2, "W_3", "WNIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 30.16, ecl_sum_get_well_var( resp, 2, "W_3", "WCIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 30.17, ecl_sum_get_well_var( resp, 2, "W_3", "WSIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2* (30.6 + 30.7 + 30.8),
                       ecl_sum_get_well_var( resp, 2, "W_3", "WVIT" ), 1e-5 );

    /* Injection rates (history) */
    BOOST_CHECK_CLOSE( 30.0, ecl_sum_get_well_var( resp, 1, "W_3", "WWIRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,    ecl_sum_get_well_var( resp, 1, "W_3", "WGIRH" ), 1e-5 );

    /* Injection totals (history) */
    BOOST_CHECK_CLOSE( 30.0, ecl_sum_get_well_var( resp, 1, "W_3", "WWITH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,    ecl_sum_get_well_var( resp, 1, "W_3", "WGITH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 60.0, ecl_sum_get_well_var( resp, 2, "W_3", "WWITH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,    ecl_sum_get_well_var( resp, 2, "W_3", "WGITH" ), 1e-5 );

    // ---------------------------------------------------------------------------
    // Targets/limits

    // W_1
    BOOST_CHECK_CLOSE( 123.456, ecl_sum_get_well_var(resp, 1, "W_1", "WBHPT" ), 1.0e-5 );

    // Production limits
    BOOST_CHECK_CLOSE(  1618.034, ecl_sum_get_well_var(resp, 1, "W_1", "WOPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 31415.926, ecl_sum_get_well_var(resp, 1, "W_1", "WGPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(  2000.0  , ecl_sum_get_well_var(resp, 1, "W_1", "WLPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(  2109.876, ecl_sum_get_well_var(resp, 1, "W_1", "WVPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(   381.966, ecl_sum_get_well_var(resp, 1, "W_1", "WWPRT" ), 1.0e-5 );

    // Injection limits.  Note: W_1 is producer => all WxIRT values zero.
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_1", "WOIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_1", "WGIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_1", "WVIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_1", "WWIRT" ), 1.0e-5 );

    // W_2
    BOOST_CHECK_CLOSE( 12.345, ecl_sum_get_well_var(resp, 1, "W_2", "WBHPT" ), 1.0e-5 );

    // Production limits.  LRAT unset => 0.0
    BOOST_CHECK_CLOSE(  2121.21 , ecl_sum_get_well_var(resp, 1, "W_2", "WOPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 12121.2  , ecl_sum_get_well_var(resp, 1, "W_2", "WGPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(     0.0  , ecl_sum_get_well_var(resp, 1, "W_2", "WLPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(   121.21 , ecl_sum_get_well_var(resp, 1, "W_2", "WVPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(   212.121, ecl_sum_get_well_var(resp, 1, "W_2", "WWPRT" ), 1.0e-5 );

    // Injection limits.  Note: W_2 is producer => all WxIRT values zero.
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WOIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WGIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WVIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WWIRT" ), 1.0e-5 );

    // W_3
    BOOST_CHECK_CLOSE( 234.5, ecl_sum_get_well_var(resp, 1, "W_3", "WBHPT" ), 1.0e-5 );

    // Production limits.  W_3 is injector => all WxPRT values zero.
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_3", "WOPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_3", "WGPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_3", "WLPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_3", "WVPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_3", "WWPRT" ), 1.0e-5 );

    // Injection limits.  Note: W_3 is WATER injector => WWIRT non-zero, others zero.
    BOOST_CHECK_CLOSE(   0.0 , ecl_sum_get_well_var(resp, 1, "W_3", "WOIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(   0.0 , ecl_sum_get_well_var(resp, 1, "W_3", "WGIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(   0.0 , ecl_sum_get_well_var(resp, 1, "W_3", "WVIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 345.67, ecl_sum_get_well_var(resp, 1, "W_3", "WWIRT" ), 1.0e-5 );

    // W_6.  RATE constrained GAS injector.  Others 0.0.
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_6", "WBHPT" ), 1.0e-5 );

    // Production limits.  W_6 is injector => all WxPRT values zero.
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_6", "WOPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_6", "WGPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_6", "WLPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_6", "WVPRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var(resp, 1, "W_6", "WWPRT" ), 1.0e-5 );

    // Injection limits.  Note: W_6 is GAS injector => WGIRT non-zero, others zero.
    BOOST_CHECK_CLOSE(  0.0  , ecl_sum_get_well_var(resp, 1, "W_6", "WOIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 30.0e3, ecl_sum_get_well_var(resp, 1, "W_6", "WGIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(  0.0  , ecl_sum_get_well_var(resp, 1, "W_6", "WVIRT" ), 1.0e-5 );
    BOOST_CHECK_CLOSE(  0.0  , ecl_sum_get_well_var(resp, 1, "W_6", "WWIRT" ), 1.0e-5 );

    // ---------------------------------------------------------------------------
    // WWCT - water cut
    const double wwcut1 = 10.0 / ( 10.0 + 10.1 );
    const double wwcut2 = 20.0 / ( 20.0 + 20.1 );
    const double wwcut3 = 0;

    BOOST_CHECK_CLOSE( wwcut1, ecl_sum_get_well_var( resp, 1, "W_1", "WWCT" ), 1e-5 );
    BOOST_CHECK_CLOSE( wwcut2, ecl_sum_get_well_var( resp, 1, "W_2", "WWCT" ), 1e-5 );
    BOOST_CHECK_CLOSE( wwcut3, ecl_sum_get_well_var( resp, 1, "W_3", "WWCT" ), 1e-5 );

    /* Tracer concentration */
    const double wtpc1 = 10.18 / 10.0;
    const double wtpc2 = 20.18 / 20.0;
    const double wtic3 = 30.18 / 30.0;
    BOOST_CHECK_CLOSE( wtpc1, ecl_sum_get_well_var( resp, 1, "W_1", "WTPCSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( wtpc2, ecl_sum_get_well_var( resp, 1, "W_2", "WTPCSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( wtic3, ecl_sum_get_well_var( resp, 1, "W_3", "WTICSEA" ), 1e-5 );

    /* gas-oil ratio */
    const double wgor1 = 10.2 / 10.1;
    const double wgor2 = 20.2 / 20.1;
    const double wgor3 = 0;

    BOOST_CHECK_CLOSE( wgor1, ecl_sum_get_well_var( resp, 1, "W_1", "WGOR" ), 1e-5 );
    BOOST_CHECK_CLOSE( wgor2, ecl_sum_get_well_var( resp, 1, "W_2", "WGOR" ), 1e-5 );
    BOOST_CHECK_CLOSE( wgor3, ecl_sum_get_well_var( resp, 1, "W_3", "WGOR" ), 1e-5 );

    BOOST_CHECK_CLOSE( wgor1, ecl_sum_get_well_var( resp, 1, "W_1", "WGORH" ), 1e-5 );
    BOOST_CHECK_CLOSE( wgor2, ecl_sum_get_well_var( resp, 1, "W_2", "WGORH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,     ecl_sum_get_well_var( resp, 1, "W_3", "WGORH" ), 1e-5 );

    /* oil-gas ratio */
    const double wogr1 = 10.1 / 10.2;
    const double wogr2 = 20.1 / 20.2;
    const double wogr3 = 0.0;

    BOOST_CHECK_CLOSE(wogr1, ecl_sum_get_well_var(resp, 1, "W_1", "WOGR"), 1.0e-5);
    BOOST_CHECK_CLOSE(wogr2, ecl_sum_get_well_var(resp, 1, "W_2", "WOGR"), 1.0e-5);
    BOOST_CHECK_CLOSE(wogr3, ecl_sum_get_well_var(resp, 1, "W_3", "WOGR"), 1.0e-5);

    /* WGLR - gas-liquid rate */
    const double wglr1 = 10.2 / ( 10.0 + 10.1 );
    const double wglr2 = 20.2 / ( 20.0 + 20.1 );
    const double wglr3 = 0;

    BOOST_CHECK_CLOSE( wglr1, ecl_sum_get_well_var( resp, 1, "W_1", "WGLR" ), 1e-5 );
    BOOST_CHECK_CLOSE( wglr2, ecl_sum_get_well_var( resp, 1, "W_2", "WGLR" ), 1e-5 );
    BOOST_CHECK_CLOSE( wglr3, ecl_sum_get_well_var( resp, 1, "W_3", "WGLR" ), 1e-5 );

    BOOST_CHECK_CLOSE( wglr1, ecl_sum_get_well_var( resp, 1, "W_1", "WGLRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( wglr2, ecl_sum_get_well_var( resp, 1, "W_2", "WGLRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0, ecl_sum_get_well_var( resp, 1, "W_3", "WGLRH" ), 1e-5 );

    // WWGRH - water/gas ratio based on observed rates
    const double wwgr1 = 10.0 / 10.2;
    const double wwgr2 = 20.0 / 20.2;
    const double wwgr3 = 0.0;

    BOOST_CHECK_CLOSE(wwgr1, ecl_sum_get_well_var(resp, 1, "W_1", "WWGRH"), 1.0e-5);
    BOOST_CHECK_CLOSE(wwgr2, ecl_sum_get_well_var(resp, 1, "W_2", "WWGRH"), 1.0e-5);
    BOOST_CHECK_CLOSE(wwgr3, ecl_sum_get_well_var(resp, 1, "W_3", "WWGRH"), 1.0e-5);

    /* BHP */
    BOOST_CHECK_CLOSE( 0.1, ecl_sum_get_well_var( resp, 1, "W_1", "WBHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.1, ecl_sum_get_well_var( resp, 1, "W_2", "WBHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.1, ecl_sum_get_well_var( resp, 1, "W_3", "WBHP" ), 1e-5 );

    // WBP
    BOOST_CHECK_CLOSE( 123.456, ecl_sum_get_well_var( resp, 1, "W_1", "WBP"  ), 1e-5 );
    BOOST_CHECK_CLOSE( 123.567, ecl_sum_get_well_var( resp, 1, "W_1", "WBP4" ), 1e-5 );
    BOOST_CHECK_CLOSE( 123.678, ecl_sum_get_well_var( resp, 1, "W_1", "WBP5" ), 1e-5 );
    BOOST_CHECK_CLOSE( 123.789, ecl_sum_get_well_var( resp, 1, "W_1", "WBP9" ), 1e-5 );

    BOOST_CHECK_CLOSE(12.31, ecl_sum_get_well_var(resp, 1, "W_2", "WBP" ), 1.0e-5);
    BOOST_CHECK_CLOSE(12.34, ecl_sum_get_well_var(resp, 1, "W_2", "WBP4"), 1.0e-5);
    BOOST_CHECK_CLOSE(12.35, ecl_sum_get_well_var(resp, 1, "W_2", "WBP5"), 1.0e-5);
    BOOST_CHECK_CLOSE(12.39, ecl_sum_get_well_var(resp, 1, "W_2", "WBP9"), 1.0e-5);

    BOOST_CHECK_CLOSE(1.21, ecl_sum_get_well_var(resp, 1, "W_3", "WBP" ), 1.0e-5);
    BOOST_CHECK_CLOSE(1.24, ecl_sum_get_well_var(resp, 1, "W_3", "WBP4"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.25, ecl_sum_get_well_var(resp, 1, "W_3", "WBP5"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.29, ecl_sum_get_well_var(resp, 1, "W_3", "WBP9"), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_5", "WBP" ), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_5", "WBP4"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_5", "WBP5"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_5", "WBP9"), 1.0e-5);

    BOOST_CHECK_CLOSE(1.1, ecl_sum_get_well_var(resp, 1, "W_6", "WBP" ), 1.0e-5);
    BOOST_CHECK_CLOSE(1.4, ecl_sum_get_well_var(resp, 1, "W_6", "WBP4"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.5, ecl_sum_get_well_var(resp, 1, "W_6", "WBP5"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.9, ecl_sum_get_well_var(resp, 1, "W_6", "WBP9"), 1.0e-5);

    /* THP */
    BOOST_CHECK_CLOSE( 0.2, ecl_sum_get_well_var( resp, 1, "W_1", "WTHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.2, ecl_sum_get_well_var( resp, 1, "W_2", "WTHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.2, ecl_sum_get_well_var( resp, 1, "W_3", "WTHP" ), 1e-5 );

    /* BHP (history) */
    BOOST_CHECK_CLOSE( 0.1, ecl_sum_get_well_var( resp, 1, "W_1", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.1, ecl_sum_get_well_var( resp, 1, "W_2", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.1, ecl_sum_get_well_var( resp, 1, "W_3", "WBHPH" ), 1e-5 );

    /* THP (history) */
    BOOST_CHECK_CLOSE( 0.2, ecl_sum_get_well_var( resp, 1, "W_1", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.2, ecl_sum_get_well_var( resp, 1, "W_2", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.2, ecl_sum_get_well_var( resp, 1, "W_3", "WTHPH" ), 1e-5 );

    /* State */
    BOOST_CHECK_CLOSE( WStat::numeric::PROD, ecl_sum_get_well_var(resp, 1,"W_1", "WSTAT"), 1e-5 );
    BOOST_CHECK_CLOSE( WStat::numeric::PROD, ecl_sum_get_well_var(resp, 1,"W_2", "WSTAT"), 1e-5 );
    BOOST_CHECK_CLOSE( WStat::numeric::INJ, ecl_sum_get_well_var(resp, 1,"W_3", "WSTAT"), 1e-5 );
}

BOOST_AUTO_TEST_CASE(well_performance_events)
{
    setup cfg { "test_summary_well_performance_events" };

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    // No events on the first step.
    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    // Distinct values, so that each vector pins the field it reads rather
    // than merely agreeing with it.  Only connsOpened and connsClosed take a
    // count in a real run; the rest are zero or one.
    cfg.wells.at("W_1").performanceEvents = data::WellPerformanceEvents {
        /* drilled            = */ 1,
        /* connsOpened        = */ 2,
        /* connsClosed        = */ 3,
        /* closedToBottom     = */ 4,
        /* stopped            = */ 5,
        /* injectorToProducer = */ 6,
        /* producerToInjector = */ 7,
        /* shut               = */ 8,
    };

    cfg.wells.at("W_2").performanceEvents = data::WellPerformanceEvents {
        /* drilled            = */ 0,
        /* connsOpened        = */ 0,
        /* connsClosed        = */ 2,
        /* closedToBottom     = */ 1,
        /* stopped            = */ 1,
        /* injectorToProducer = */ 1,
        /* producerToInjector = */ 0,
        /* shut               = */ 1,
    };

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.write();

    const auto res = readsum(cfg.name);
    const auto* resp = res.get();

    // Step 0: every indicator is zero.
    for (const auto* well : { "W_1", "W_2", "W_3" }) {
        for (const auto* vector : { "WPWE0", "WPWE1", "WPWE2", "WPWE3",
                                    "WPWE4", "WPWE5", "WPWE6", "WPWE7" })
        {
            BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 0, well, vector), 1.0e-5);
        }
    }

    BOOST_CHECK_CLOSE(1.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE0"), 1.0e-5);
    BOOST_CHECK_CLOSE(2.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE1"), 1.0e-5);
    BOOST_CHECK_CLOSE(3.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE2"), 1.0e-5);
    BOOST_CHECK_CLOSE(4.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE3"), 1.0e-5);
    BOOST_CHECK_CLOSE(5.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE4"), 1.0e-5);
    BOOST_CHECK_CLOSE(6.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE5"), 1.0e-5);
    BOOST_CHECK_CLOSE(7.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE6"), 1.0e-5);
    BOOST_CHECK_CLOSE(8.0, ecl_sum_get_well_var(resp, 1, "W_1", "WPWE7"), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WPWE0"), 1.0e-5);
    BOOST_CHECK_CLOSE(2.0, ecl_sum_get_well_var(resp, 1, "W_2", "WPWE2"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.0, ecl_sum_get_well_var(resp, 1, "W_2", "WPWE3"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.0, ecl_sum_get_well_var(resp, 1, "W_2", "WPWE4"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.0, ecl_sum_get_well_var(resp, 1, "W_2", "WPWE5"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WPWE6"), 1.0e-5);
    BOOST_CHECK_CLOSE(1.0, ecl_sum_get_well_var(resp, 1, "W_2", "WPWE7"), 1.0e-5);

    // W_3 has no reported events.
    for (const auto* vector : { "WPWE0", "WPWE1", "WPWE2", "WPWE3",
                                "WPWE4", "WPWE5", "WPWE6", "WPWE7" })
    {
        BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_3", vector), 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(well_keywords_dynamic_close)
{
    setup cfg( "test_summary_well" );

    // Force to run in a directory, to make sure the basename with
    // leading path works.
    cfg.ta.makeSubDir( "PATH" );
    cfg.name = "PATH/CASE";

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    cfg.wells.at("W_2").dynamicStatus = ::Opm::Well::Status::SHUT;
    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    cfg.wells.at("W_2").dynamicStatus = ::Opm::Well::Status::OPEN;
    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    /* State */
    BOOST_CHECK_CLOSE( WStat::numeric::SHUT, ecl_sum_get_well_var(resp, 1,"W_2", "WSTAT"), 1e-5 );
    BOOST_CHECK_CLOSE( WStat::numeric::PROD, ecl_sum_get_well_var(resp, 2,"W_2", "WSTAT"), 1e-5 );

    /* Production rates */
    BOOST_CHECK_CLOSE(  0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE(  0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WTPRSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE(  0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPR" ), 1e-5 );

    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WGPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WGVPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WLPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WNPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WGPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WGPRF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WVPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPRF" ), 1e-5 );

    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WPIW" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WPIO" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WPIG" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WPI"  ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WPIL" ), 1.0e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WWPGR"), 1.0e-5);

    /* Production totals */
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WTPTSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WNPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WLPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WVPT" ), 1e-5 );

    BOOST_CHECK_CLOSE( 20.0, ecl_sum_get_well_var( resp, 2, "W_2", "WWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1, ecl_sum_get_well_var( resp, 2, "W_2", "WOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2, ecl_sum_get_well_var( resp, 2, "W_2", "WGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.0 + 20.1, ecl_sum_get_well_var( resp, 2, "W_2", "WLPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.0 + 20.1, ecl_sum_get_well_var( resp, 2, "W_2", "WLPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.3, ecl_sum_get_well_var( resp, 2, "W_2", "WNPT" ), 1e-5 );

    BOOST_CHECK_CLOSE( 20.4, ecl_sum_get_well_var( resp, 2, "W_2", "WGPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2 - 20.4, ecl_sum_get_well_var( resp, 2, "W_2", "WGPTF" ), 1e-5 );

    BOOST_CHECK_CLOSE( 20.5, ecl_sum_get_well_var( resp, 2, "W_2", "WOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1 - 20.5, ecl_sum_get_well_var( resp, 2, "W_2", "WOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( (20.6 + 20.7 + 20.8),
                       ecl_sum_get_well_var( resp, 2, "W_2", "WVPT" ), 1e-5 );

    /* Production rates (history) */
    BOOST_CHECK_CLOSE( 20.0, ecl_sum_get_well_var( resp, 0, "W_2", "WWPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1, ecl_sum_get_well_var( resp, 0, "W_2", "WOPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2, ecl_sum_get_well_var( resp, 0, "W_2", "WGPRH" ), 1e-5 );

    // Historical rates are zero in shut/stopped wells
    BOOST_CHECK_CLOSE(  0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WWPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE(  0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE(  0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WGPRH" ), 1e-5 );

    BOOST_CHECK_CLOSE( 20.0, ecl_sum_get_well_var( resp, 2, "W_2", "WWPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1, ecl_sum_get_well_var( resp, 2, "W_2", "WOPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2, ecl_sum_get_well_var( resp, 2, "W_2", "WGPRH" ), 1e-5 );

    /* Production totals (history) */
    // Step 0: Elapsed time = 0
    BOOST_CHECK_CLOSE( 0.0 * 20.0, ecl_sum_get_well_var( resp, 0, "W_2", "WWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0 * 20.1, ecl_sum_get_well_var( resp, 0, "W_2", "WOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0 * 20.2, ecl_sum_get_well_var( resp, 0, "W_2", "WGPTH" ), 1e-5 );

    // Step 1: Elapsed time = 1 day, flow rates = 0.0
    BOOST_CHECK_CLOSE( 0.0*20.0 + 1.0*0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0*20.1 + 1.0*0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0*20.2 + 1.0*0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WGPTH" ), 1e-5 );

    // Step 2: Elapsed time = 2 day, flow rates = 20.x
    BOOST_CHECK_CLOSE( 0.0*20.0 + 1.0*0.0 + 1.0*20.0, ecl_sum_get_well_var( resp, 2, "W_2", "WWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0*20.1 + 1.0*0.0 + 1.0*20.1, ecl_sum_get_well_var( resp, 2, "W_2", "WOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0*20.2 + 1.0*0.0 + 1.0*20.2, ecl_sum_get_well_var( resp, 2, "W_2", "WGPTH" ), 1e-5 );

    /* WWCT - water cut */
    const double wwcut = 20.0 / ( 20.0 + 20.1 );

    BOOST_CHECK_CLOSE( wwcut, ecl_sum_get_well_var( resp, 0, "W_2", "WWCT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0  , ecl_sum_get_well_var( resp, 1, "W_2", "WWCT" ), 1e-5 );
    BOOST_CHECK_CLOSE( wwcut, ecl_sum_get_well_var( resp, 2, "W_2", "WWCT" ), 1e-5 );

    /* gas-oil ratio */
    const double wgor = 20.2 / 20.1;

    BOOST_CHECK_CLOSE( wgor, ecl_sum_get_well_var( resp, 0, "W_2", "WGOR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0 , ecl_sum_get_well_var( resp, 1, "W_2", "WGOR" ), 1e-5 );
    BOOST_CHECK_CLOSE( wgor, ecl_sum_get_well_var( resp, 2, "W_2", "WGOR" ), 1e-5 );

    /* WGLR - gas-liquid rate */
    const double wglr = 20.2 / ( 20.0 + 20.1 );

    BOOST_CHECK_CLOSE( wglr, ecl_sum_get_well_var( resp, 0, "W_2", "WGLR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0 , ecl_sum_get_well_var( resp, 1, "W_2", "WGLR" ), 1e-5 );
    BOOST_CHECK_CLOSE( wglr, ecl_sum_get_well_var( resp, 2, "W_2", "WGLR" ), 1e-5 );

    /* BHP */
    BOOST_CHECK_CLOSE( 1.1, ecl_sum_get_well_var( resp, 0, "W_2", "WBHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WBHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.1, ecl_sum_get_well_var( resp, 2, "W_2", "WBHP" ), 1e-5 );

    /* THP */
    BOOST_CHECK_CLOSE( 1.2, ecl_sum_get_well_var( resp, 0, "W_2", "WTHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WTHP" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.2, ecl_sum_get_well_var( resp, 2, "W_2", "WTHP" ), 1e-5 );

    /* BHP (history) */
    BOOST_CHECK_CLOSE( 1.1, ecl_sum_get_well_var( resp, 0, "W_2", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.1, ecl_sum_get_well_var( resp, 2, "W_2", "WBHPH" ), 1e-5 );

    /* THP (history) */
    BOOST_CHECK_CLOSE( 1.2, ecl_sum_get_well_var( resp, 0, "W_2", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.0, ecl_sum_get_well_var( resp, 1, "W_2", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.2, ecl_sum_get_well_var( resp, 2, "W_2", "WTHPH" ), 1e-5 );

    /* filtrate related summary */
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 0, "W_1", "WINJFVR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_1", "WINJFVR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 2, "W_1", "WINJFVR"), 1.e-5 );

    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 0, "W_1", "WINJFVT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_1", "WINJFVT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 2, "W_1", "WINJFVT"), 1.e-5 );

    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 0, "W_1", "WINJFC"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_1", "WINJFC"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 2, "W_1", "WINJFC"), 1.e-5 );

    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 0, "W_2", "WINJFVR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_2", "WINJFVR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 2, "W_2", "WINJFVR"), 1.e-5 );

    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 0, "W_2", "WINJFVT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_2", "WINJFVT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 2, "W_2", "WINJFVT"), 1.e-5 );

    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 0, "W_2", "WINJFC"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_2", "WINJFC"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 2, "W_2", "WINJFC"), 1.e-5 );

    BOOST_CHECK_CLOSE( 0.1, ecl_sum_get_well_var( resp, 0, "W_3", "WINJFVR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.1, ecl_sum_get_well_var( resp, 1, "W_3", "WINJFVR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.1, ecl_sum_get_well_var( resp, 2, "W_3", "WINJFVR"), 1.e-5 );

    BOOST_CHECK_CLOSE( 1., ecl_sum_get_well_var( resp, 0, "W_3", "WINJFVT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 1., ecl_sum_get_well_var( resp, 1, "W_3", "WINJFVT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 1., ecl_sum_get_well_var( resp, 2, "W_3", "WINJFVT"), 1.e-5 );

    BOOST_CHECK_CLOSE( 0.3, ecl_sum_get_well_var( resp, 0, "W_3", "WINJFC"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.3, ecl_sum_get_well_var( resp, 1, "W_3", "WINJFC"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.3, ecl_sum_get_well_var( resp, 2, "W_3", "WINJFC"), 1.e-5 );

    /* fracture filtrate injection rates [CW]FCFFVIR, [CW]FCWFVIR, [CW]FCFVIR */
    // W_1 is a producer => all zero
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_1", "WFCFFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_1", "WFCWFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_1", "WFCFVIR"),  1.e-5 );

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_1", "WWIRFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 2, "W_1", "WWIRFRAC"), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_1", "WWITFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 2, "W_1", "WWITFRAC"), 1.0e-5);

    // W_2 is a producer => all zero
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_2", "WFCFFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_2", "WFCWFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_var( resp, 1, "W_2", "WFCFVIR"),  1.e-5 );

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WWIRFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 2, "W_2", "WWIRFRAC"), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 1, "W_2", "WWITFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_var(resp, 2, "W_2", "WWITFRAC"), 1.0e-5);

    // W_3 is an injector with fracture_rate=0.025 m3/day and well rate=0.1 m3/day
    BOOST_CHECK_CLOSE( 0.025, ecl_sum_get_well_var( resp, 1, "W_3", "WFCFFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.025, ecl_sum_get_well_var( resp, 2, "W_3", "WFCFFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.1,   ecl_sum_get_well_var( resp, 1, "W_3", "WFCWFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.1,   ecl_sum_get_well_var( resp, 2, "W_3", "WFCWFVIR"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.125, ecl_sum_get_well_var( resp, 1, "W_3", "WFCFVIR"),  1.e-5 );
    BOOST_CHECK_CLOSE( 0.125, ecl_sum_get_well_var( resp, 2, "W_3", "WFCFVIR"),  1.e-5 );

    BOOST_CHECK_CLOSE(0.1729, ecl_sum_get_well_var(resp, 1, "W_3", "WWIRFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.1729, ecl_sum_get_well_var(resp, 2, "W_3", "WWIRFRAC"), 1.0e-5);

    BOOST_CHECK_CLOSE(0.1729, ecl_sum_get_well_var(resp, 1, "W_3", "WWITFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.3458, ecl_sum_get_well_var(resp, 2, "W_3", "WWITFRAC"), 1.0e-5);

    // Gas routed into fractures (gas injectors)
    BOOST_CHECK_CLOSE(271.8, ecl_sum_get_well_var(resp, 1, "W_3", "WGIRFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(271.8, ecl_sum_get_well_var(resp, 2, "W_3", "WGIRFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(271.8, ecl_sum_get_well_var(resp, 1, "W_3", "WGITFRAC"), 1.0e-5);
    BOOST_CHECK_CLOSE(543.6, ecl_sum_get_well_var(resp, 2, "W_3", "WGITFRAC"), 1.0e-5);

    // WFCFVIR == WFCFFVIR + WFCWFVIR
    BOOST_CHECK_CLOSE( ecl_sum_get_well_var( resp, 1, "W_3", "WFCFFVIR")
                     + ecl_sum_get_well_var( resp, 1, "W_3", "WFCWFVIR"),
                       ecl_sum_get_well_var( resp, 1, "W_3", "WFCFVIR"), 1.e-5 );

    /* fracture filtrate cumulative volumes [CW]FCFFVIT, [CW]FCWFVIT, [CW]FCFVIT */
    // W_3 cumulative volumes: rate * dt (1 day per step)
    BOOST_CHECK_CLOSE( 0.025, ecl_sum_get_well_var( resp, 1, "W_3", "WFCFFVIT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.05,  ecl_sum_get_well_var( resp, 2, "W_3", "WFCFFVIT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.1,   ecl_sum_get_well_var( resp, 1, "W_3", "WFCWFVIT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.2,   ecl_sum_get_well_var( resp, 2, "W_3", "WFCWFVIT"), 1.e-5 );
    BOOST_CHECK_CLOSE( 0.125, ecl_sum_get_well_var( resp, 1, "W_3", "WFCFVIT"),  1.e-5 );
    BOOST_CHECK_CLOSE( 0.25,  ecl_sum_get_well_var( resp, 2, "W_3", "WFCFVIT"),  1.e-5 );

    // WFCFVIT == WFCFFVIT + WFCWFVIT
    BOOST_CHECK_CLOSE( ecl_sum_get_well_var( resp, 1, "W_3", "WFCFFVIT")
                     + ecl_sum_get_well_var( resp, 1, "W_3", "WFCWFVIT"),
                       ecl_sum_get_well_var( resp, 1, "W_3", "WFCFVIT"), 1.e-5 );
    BOOST_CHECK_CLOSE( ecl_sum_get_well_var( resp, 2, "W_3", "WFCFFVIT")
                     + ecl_sum_get_well_var( resp, 2, "W_3", "WFCWFVIT"),
                       ecl_sum_get_well_var( resp, 2, "W_3", "WFCFVIT"), 1.e-5 );

    // Dump summary object as RSM file, load the new RSM file and compare.
    {
        std::string rsm_file = "TEST.RSM";
        std::filesystem::path rsm_path{rsm_file};
        resp->write_rsm_file(rsm_path);

        Opm::EclIO::ERsm rsm(rsm_file);
        BOOST_CHECK(cmp(*resp, rsm));
    }
}

BOOST_AUTO_TEST_CASE(well_keywords_history_to_prediction)
{
    // Regression test for the predictionMode() guard in bhp_history()/
    // thp_history() (Summary.cpp): WBHPH/WTHPH must drop to zero as soon as
    // a well leaves history mode (WCONHIST/WCONINJH -> WCONPROD/WCONINJE),
    // and must report the (new) historical values again once the well is
    // switched back to history mode. Covers both a producer and an injector.
    const std::string deck_string = R"(
RUNSPEC
TITLE
   SUMMARY_HISTORY_TO_PREDICTION_TEST
DIMENS
   1 1 1 /
TABDIMS
/
EQLDIMS
/
OIL
GAS
WATER
DISGAS
FIELD
START
   1 'JAN' 2015 /
WELLDIMS
   2 1 1 2 /
UNIFOUT
GRID
DX
   2333 /
DY
   3500 /
DZ
   50 /
TOPS
   8325 /
PORO
   0.3 /
PERMX
   500 /
PERMY
   250 /
PERMZ
   200 /
PROPS
PVTW
   4017.55 1.038 3.22E-6 0.318 0.0 /
ROCK
   14.7 3E-6 /
SWOF
   0.12 0.0   1.0  0.0
   1.0  1.0   0.0  0.0 /
PVDO
   400  1.0627  1.180
   800  1.0483  1.181 /
PVDG
   400  5.9e-3  0.013
   800  2.95e-3 0.014 /
DENSITY
   53.0  64.79  0.0702 /
SOLUTION
EQUIL
   8400.0  4800.0  8450.0  0.0  8335.0  0.0 /
SUMMARY
WBHPH
/
WTHPH
/
SCHEDULE
WELSPECS
   'PROD'  'G1'  1  1  8400  'OIL'   /
   'INJ'   'G1'  1  1  8400  'WATER' /
/
COMPDAT
   'PROD'  1  1  1  1  'OPEN'  1*  1*  0.5 /
   'INJ'   1  1  1  1  'OPEN'  1*  1*  0.5 /
/
-- Report step 0: both wells in history mode.
WCONHIST
--  WELL   STATUS CMODE  ORAT  WRAT GRAT VFP ALQ THP  BHP
    'PROD' OPEN   ORAT   100.0 0.0  0.0  2*      20.0 150.0 /
/
WCONINJH
--  WELL  TYPE  STATUS RATE  BHP   THP
    'INJ' WATER OPEN   200.0 250.0 25.0 /
/
TSTEP
   1 /
-- Report step 1: switch both wells to prediction mode.
WCONPROD
--  WELL   STATUS CMODE ORAT WRAT GRAT LRAT RESV BHP
    'PROD' OPEN   ORAT  90.0 4*                  140.0 /
/
WCONINJE
--  WELL  TYPE  STATUS CMODE RATE  1* BHP
    'INJ' WATER OPEN   RATE  180.0 1* 240.0 /
/
TSTEP
   1 /
-- Report step 2: switch both wells back to history mode, with new values.
WCONHIST
    'PROD' OPEN   ORAT   95.0  0.0   0.0  2*      21.0 151.0 /
/
WCONINJH
    'INJ' WATER OPEN   190.0 251.0 26.0 /
/
TSTEP
   1 /
)";

    WorkArea ta { "summary_history_to_prediction" };

    const auto deck     = Parser{}.parseString(deck_string);
    const auto es       = EclipseState{ deck };
    const auto& grid    = es.getInputGrid();
    const auto schedule = Schedule{ deck, es, std::make_shared<Python>() };
    auto config = SummaryConfig{ deck, schedule, es.fieldProps(), es.aquifer() };

    const std::string name = "HISTORY_TO_PREDICTION";
    auto writer = out::Summary { config, es, grid, schedule, name };

    auto st = SummaryState {
        TimeService::now(), es.runspec().udqParams().undefinedValue()
    };

    auto wells     = data::Wells{};
    auto wbp       = data::WellBlockAveragePressures{};
    auto grp_nwrk  = data::GroupAndNetworkValues{};

    auto values = out::Summary::DynamicSimulatorState{};
    values.well_solution         = &wells;
    values.wbp                   = &wbp;
    values.group_and_nwrk_solution = &grp_nwrk;

    // Summary::eval()'s report_step is one-based and maps internally to
    // sim_step = report_step - 1 (clamped at 0), which is the index actually
    // used to look up well/schedule state. Passing 1, 2, 3 here samples
    // schedule (sim_step) indices 0, 1, 2 -- the history, prediction, and
    // back-to-history states set up above -- while add_timestep's report_step
    // controls the (zero-based) output step recorded in the summary file.
    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 3, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    const auto res = readsum(name);
    const auto* resp = res.get();

    // Producer 'PROD': history (150.0/20.0) -> prediction (0.0) -> history (151.0/21.0)
    BOOST_CHECK_CLOSE( 150.0, ecl_sum_get_well_var( resp, 0, "PROD", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0, ecl_sum_get_well_var( resp, 1, "PROD", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 151.0, ecl_sum_get_well_var( resp, 2, "PROD", "WBHPH" ), 1e-5 );

    BOOST_CHECK_CLOSE(  20.0, ecl_sum_get_well_var( resp, 0, "PROD", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0, ecl_sum_get_well_var( resp, 1, "PROD", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE(  21.0, ecl_sum_get_well_var( resp, 2, "PROD", "WTHPH" ), 1e-5 );

    // Injector 'INJ': history (250.0/25.0) -> prediction (0.0) -> history (251.0/26.0)
    BOOST_CHECK_CLOSE( 250.0, ecl_sum_get_well_var( resp, 0, "INJ", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0, ecl_sum_get_well_var( resp, 1, "INJ", "WBHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 251.0, ecl_sum_get_well_var( resp, 2, "INJ", "WBHPH" ), 1e-5 );

    BOOST_CHECK_CLOSE(  25.0, ecl_sum_get_well_var( resp, 0, "INJ", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0, ecl_sum_get_well_var( resp, 1, "INJ", "WTHPH" ), 1e-5 );
    BOOST_CHECK_CLOSE(  26.0, ecl_sum_get_well_var( resp, 2, "INJ", "WTHPH" ), 1e-5 );
}

BOOST_AUTO_TEST_CASE(well_control_mode_drawdown)
{
    setup cfg("test_summary_wmctl_drawdown");

    // W_1 is held back by its maximum allowable drawdown.  The limit is
    // imposed as a liquid rate constraint, so its active control is LRAT,
    // but the mode it reports is drawdown control.
    {
        auto& ctrl = cfg.wells["W_1"].current_control;
        ctrl.isProducer      = true;
        ctrl.prod            = ::Opm::Well::ProducerCMode::LRAT;
        ctrl.drawdownLimited = true;
    }

    // W_2 is on the same rate control, but for its own reasons, and must
    // keep reporting that control.
    {
        auto& ctrl = cfg.wells["W_2"].current_control;
        ctrl.isProducer      = true;
        ctrl.prod            = ::Opm::Well::ProducerCMode::LRAT;
        ctrl.drawdownLimited = false;
    }

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    for (auto rptStep = 0; rptStep < 3; ++rptStep) {
        writer.eval(rptStep, rptStep*day, values, st);
        writer.add_timestep(st, rptStep, rptStep, false);
    }

    writer.write();

    const auto res = readsum(cfg.name);

    // 12 == drawdown control, 4 == liquid rate control.
    BOOST_CHECK_CLOSE(ecl_sum_get_well_var(res.get(), 1, "W_1", "WMCTL"), 12.0, 1.0e-5);
    BOOST_CHECK_CLOSE(ecl_sum_get_well_var(res.get(), 1, "W_2", "WMCTL"),  4.0, 1.0e-5);
}

BOOST_AUTO_TEST_CASE(udq_keywords)
{
    setup cfg("test_summary_udq");

    const auto udqUndef = cfg.es.runspec().udqParams().undefinedValue();

    auto st = SummaryState { TimeService::now(), udqUndef };

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    for (auto rptStep = 0; rptStep < 3; ++rptStep) {
        writer.eval(rptStep, rptStep*day, values, st);

        const auto isSubstep = false;
        writer.add_timestep(st, rptStep, rptStep, isSubstep);
    }

    writer.write();

    const auto res = readsum(cfg.name);

    BOOST_CHECK_CLOSE(ecl_sum_get_well_var(res.get(), 1, "W_1", "WUBHP"), udqUndef, 1.0e-5);
    BOOST_CHECK_CLOSE(ecl_sum_get_well_var(res.get(), 1, "W_3", "WUBHP"), udqUndef, 1.0e-5);

#if 0
    BOOST_CHECK_EQUAL( std::string(ecl_sum_get_unit(resp, "WUBHP:W_1")), "BARSA");
#endif
}

BOOST_AUTO_TEST_CASE(group_keywords)
{
    setup cfg("test_summary_group");


    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    /* Production rates */
    BOOST_CHECK_CLOSE( 10.0 + 20.0, ecl_sum_get_group_var( resp, 1, "G_1", "GWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.18 + 20.18, ecl_sum_get_group_var( resp, 1, "G_1", "GTPRSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 + 20.1, ecl_sum_get_group_var( resp, 1, "G_1", "GOPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 + 20.2, ecl_sum_get_group_var( resp, 1, "G_1", "GGPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.3 + 20.3, ecl_sum_get_group_var( resp, 1, "G_1", "GNPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.4 + 20.4, ecl_sum_get_group_var( resp, 1, "G_1", "GGPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE((10.2 - 10.4) + (20.2 - 20.4),
                                    ecl_sum_get_group_var( resp, 1, "G_1", "GGPRF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.5 + 20.5, ecl_sum_get_group_var( resp, 1, "G_1", "GOPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE((10.1 - 10.5) + (20.1 - 20.5),
                                    ecl_sum_get_group_var( resp, 1, "G_1", "GOPRF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.6 + 10.7 + 10.8 + 20.6 + 20.7 + 20.8,
                                    ecl_sum_get_group_var( resp, 1, "G_1", "GVPR" ), 1e-5 );

    BOOST_CHECK_CLOSE( -10.13 - 20.13, ecl_sum_get_group_var( resp, 1, "G_1", "GWPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -10.14 - 20.14, ecl_sum_get_group_var( resp, 1, "G_1", "GOPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -10.15 - 20.15, ecl_sum_get_group_var( resp, 1, "G_1", "GGPP" ), 1e-5 );
    BOOST_CHECK_CLOSE(  30.13 + 60.13, ecl_sum_get_group_var( resp, 1, "G_2", "GWPI" ), 1e-5 );
    BOOST_CHECK_CLOSE(  30.15 + 60.15, ecl_sum_get_group_var( resp, 1, "G_2", "GGPI" ), 1e-5 );

    BOOST_CHECK_CLOSE( 10.16 + 20.16, ecl_sum_get_group_var( resp, 1, "G_1", "GCPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.17 + 20.17, ecl_sum_get_group_var( resp, 1, "G_1", "GSPR" ), 1e-5 );

    BOOST_CHECK_CLOSE(1111.2222, ecl_sum_get_group_var(resp, 1, "G_1", "GOPGR"), 1.0e-5);
    BOOST_CHECK_CLOSE(2222.3333, ecl_sum_get_group_var(resp, 1, "G_1", "GGPGR"), 1.0e-5);
    BOOST_CHECK_CLOSE(3333.4444, ecl_sum_get_group_var(resp, 1, "G_1", "GWPGR"), 1.0e-5);
    BOOST_CHECK_CLOSE(4444.5555, ecl_sum_get_group_var(resp, 1, "G_1", "GVPGR"), 1.0e-5);

    BOOST_CHECK_CLOSE(9999.8888, ecl_sum_get_group_var(resp, 1, "G_1", "GGIGR"), 1.0e-5);
    BOOST_CHECK_CLOSE(8888.7777, ecl_sum_get_group_var(resp, 1, "G_1", "GWIGR"), 1.0e-5);

    /* Production totals */
    BOOST_CHECK_CLOSE( 10.0 + 20.0, ecl_sum_get_group_var( resp, 1, "G_1", "GWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.18 + 20.18, ecl_sum_get_group_var( resp, 1, "G_1", "GTPTSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 + 20.1, ecl_sum_get_group_var( resp, 1, "G_1", "GOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 + 20.2, ecl_sum_get_group_var( resp, 1, "G_1", "GGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.3 + 20.3, ecl_sum_get_group_var( resp, 1, "G_1", "GNPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.4 + 20.4, ecl_sum_get_group_var( resp, 1, "G_1", "GGPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.5 + 20.5, ecl_sum_get_group_var( resp, 1, "G_1", "GOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.1 - 10.5) + (20.1 - 20.5), ecl_sum_get_group_var( resp, 1, "G_1", "GOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.2 - 10.4) + (20.2 - 20.4), ecl_sum_get_group_var( resp, 1, "G_1", "GGPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.6 + 10.7 + 10.8 + 20.6 + 20.7 + 20.8,
                                    ecl_sum_get_group_var( resp, 1, "G_1", "GVPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.16 + 20.16, ecl_sum_get_group_var( resp, 1, "G_1", "GCPT" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.0 + 20.0), ecl_sum_get_group_var( resp, 2, "G_1", "GWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.1 + 20.1), ecl_sum_get_group_var( resp, 2, "G_1", "GOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.2 + 20.2), ecl_sum_get_group_var( resp, 2, "G_1", "GGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.3 + 20.3), ecl_sum_get_group_var( resp, 2, "G_1", "GNPT" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.4 + 20.4), ecl_sum_get_group_var( resp, 2, "G_1", "GGPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.5 + 20.5), ecl_sum_get_group_var( resp, 2, "G_1", "GOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * ((10.2 - 10.4) + (20.2 - 20.4)), ecl_sum_get_group_var( resp, 2, "G_1", "GGPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * ((10.1 - 10.5) + (20.1 - 20.5)), ecl_sum_get_group_var( resp, 2, "G_1", "GOPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.6 + 10.7 + 10.8 + 20.6 + 20.7 + 20.8),
                                    ecl_sum_get_group_var( resp, 2, "G_1", "GVPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.16 + 20.16), ecl_sum_get_group_var( resp, 2, "G_1", "GCPT" ), 1e-5 );
    /* Production rates (history) */
    BOOST_CHECK_CLOSE( 10.0 + 20.0, ecl_sum_get_group_var( resp, 1, "G_1", "GWPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 + 20.1, ecl_sum_get_group_var( resp, 1, "G_1", "GOPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 + 20.2, ecl_sum_get_group_var( resp, 1, "G_1", "GGPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.0 + 10.1 + 20.0 + 20.1,
                                    ecl_sum_get_group_var( resp, 1, "G_1", "GLPRH" ), 1e-5 );

    /* Production totals (history) */
    BOOST_CHECK_CLOSE( (10.0 + 20.0), ecl_sum_get_group_var( resp, 1, "G_1", "GWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,             ecl_sum_get_group_var( resp, 1, "G_2", "GWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.1 + 20.1), ecl_sum_get_group_var( resp, 1, "G_1", "GOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,             ecl_sum_get_group_var( resp, 1, "G_2", "GOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.2 + 20.2), ecl_sum_get_group_var( resp, 1, "G_1", "GGPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,             ecl_sum_get_group_var( resp, 1, "G_2", "GGPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.0 + 20.0 + 10.1 + 20.1),
                                      ecl_sum_get_group_var( resp, 1, "G_1", "GLPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 0,             ecl_sum_get_group_var( resp, 1, "G_2", "GLPTH" ), 1e-5 );

    /* Production targets */
    BOOST_CHECK_CLOSE( 30.1 , ecl_sum_get_group_var( resp, 1, "G_3", "GVPRT" ), 1e-5 );

    /* Injection rates */
    BOOST_CHECK_CLOSE( 30.0 + 60.0, ecl_sum_get_group_var( resp, 1, "G_2", "GWIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.18 + 60.18, ecl_sum_get_group_var( resp, 1, "G_2", "GTIRSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.2 + 60.2, ecl_sum_get_group_var( resp, 1, "G_2", "GGIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.3 + 60.3, ecl_sum_get_group_var( resp, 1, "G_2", "GNIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.16 + 60.16, ecl_sum_get_group_var( resp, 1, "G_2", "GCIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.17 + 60.17, ecl_sum_get_group_var( resp, 1, "G_2", "GSIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( (30.6 + 30.7 + 30.8 + 60.6 + 60.7 + 60.8),
                       ecl_sum_get_group_var( resp, 1, "G_2", "GVIR" ), 1e-5 );

    /* Injection totals */
    BOOST_CHECK_CLOSE( 30.0 + 60.0, ecl_sum_get_group_var( resp, 1, "G_2", "GWIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.18 + 60.18, ecl_sum_get_group_var( resp, 1, "G_2", "GTITSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.2 + 60.2, ecl_sum_get_group_var( resp, 1, "G_2", "GGIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.3 + 60.3, ecl_sum_get_group_var( resp, 1, "G_2", "GNIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.16 + 60.16, ecl_sum_get_group_var( resp, 1, "G_2", "GCIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( (30.6 + 30.7 + 30.8 + 60.6 + 60.7 + 60.8),
                       ecl_sum_get_group_var( resp, 1, "G_2", "GVIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.0 + 60.0), ecl_sum_get_group_var( resp, 2, "G_2", "GWIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.2 + 60.2), ecl_sum_get_group_var( resp, 2, "G_2", "GGIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.3 + 60.3), ecl_sum_get_group_var( resp, 2, "G_2", "GNIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.16 + 60.16), ecl_sum_get_group_var( resp, 2, "G_2", "GCIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.17 + 60.17), ecl_sum_get_group_var( resp, 2, "G_2", "GSIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.6 + 30.7 + 30.8 + 60.6 + 60.7 + 60.8),
                       ecl_sum_get_group_var( resp, 2, "G_2", "GVIT" ), 1e-5 );

    /* Injection totals (history) */
    BOOST_CHECK_CLOSE( 30.0, ecl_sum_get_group_var( resp, 1, "G_2", "GWITH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30000.,    ecl_sum_get_group_var( resp, 1, "G_2", "GGITH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 60.0, ecl_sum_get_group_var( resp, 2, "G_2", "GWITH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 60000.,    ecl_sum_get_group_var( resp, 2, "G_2", "GGITH" ), 1e-5 );

    /* gwct - water cut */
    const double gwcut1 = (10.0 + 20.0) / ( 10.0 + 10.1 + 20.0 + 20.1 );
    const double gwcut2 = 0;
    BOOST_CHECK_CLOSE( gwcut1, ecl_sum_get_group_var( resp, 1, "G_1", "GWCT" ), 1e-5 );
    BOOST_CHECK_CLOSE( gwcut2, ecl_sum_get_group_var( resp, 1, "G_2", "GWCT" ), 1e-5 );

    BOOST_CHECK_CLOSE( gwcut1, ecl_sum_get_group_var( resp, 1, "G_1", "GWCTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( gwcut2, ecl_sum_get_group_var( resp, 1, "G_2", "GWCTH" ), 1e-5 );

    /* Tracer concentration */
    const double gtpcg1 = (10.18 + 20.18) / ( 10.0 + 20.0 );
    const double gticg2 = (30.18 + 60.18) / ( 30.0 + 60.0 );
    BOOST_CHECK_CLOSE( gtpcg1, ecl_sum_get_group_var( resp, 1, "G_1", "GTPCSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( gticg2, ecl_sum_get_group_var( resp, 1, "G_2", "GTICSEA" ), 1e-5 );

    /* ggor - gas-oil ratio */
    const double ggor1 = (10.2 + 20.2) / (10.1 + 20.1);
    const double ggor2 = 0;
    BOOST_CHECK_CLOSE( ggor1, ecl_sum_get_group_var( resp, 1, "G_1", "GGOR" ), 1e-5 );
    BOOST_CHECK_CLOSE( ggor2, ecl_sum_get_group_var( resp, 1, "G_2", "GGOR" ), 1e-5 );

    BOOST_CHECK_CLOSE( ggor1, ecl_sum_get_group_var( resp, 1, "G_1", "GGORH" ), 1e-5 );
    BOOST_CHECK_CLOSE( ggor2, ecl_sum_get_group_var( resp, 1, "G_2", "GGORH" ), 1e-5 );

    /* gwgr - water-gas ratio */
    const double gwgr1 = (10.0 + 20.0) / (10.2 + 20.2);
    const double gwgr2 = 0;
    BOOST_CHECK_CLOSE( gwgr1, ecl_sum_get_group_var( resp, 1, "G_1", "GWGR" ), 1e-5 );
    BOOST_CHECK_CLOSE( gwgr2, ecl_sum_get_group_var( resp, 1, "G_2", "GWGR" ), 1e-5 );

    const double gglr1 = (10.2 + 20.2) / ( 10.0 + 10.1 + 20.0 + 20.1 );
    const double gglr2 = 0;
    BOOST_CHECK_CLOSE( gglr1, ecl_sum_get_group_var( resp, 1, "G_1", "GGLR" ), 1e-5 );
    BOOST_CHECK_CLOSE( gglr2, ecl_sum_get_group_var( resp, 1, "G_2", "GGLR" ), 1e-5 );

    BOOST_CHECK_CLOSE( gglr1, ecl_sum_get_group_var( resp, 1, "G_1", "GGLRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( gglr2, ecl_sum_get_group_var( resp, 1, "G_2", "GGLRH" ), 1e-5 );


    BOOST_CHECK_EQUAL( 0, ecl_sum_get_group_var( resp, 1, "G_1", "GMWIN" ) );
    BOOST_CHECK_EQUAL( 2, ecl_sum_get_group_var( resp, 1, "G_1", "GMWPR" ) );
    BOOST_CHECK_EQUAL( 2, ecl_sum_get_group_var( resp, 1, "G_2", "GMWIN" ) );
    BOOST_CHECK_EQUAL( 0, ecl_sum_get_group_var( resp, 1, "G_2", "GMWPR" ) );
}

BOOST_AUTO_TEST_CASE(group_group)
{
    setup cfg("test_summary_group_group", "group_group.DATA");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    /* Production rates */
    BOOST_CHECK_CLOSE( 10.0 , ecl_sum_get_well_var( resp, 1, "W_1", "WWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.0 , ecl_sum_get_group_var( resp, 1, "G_1", "GWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 , ecl_sum_get_well_var( resp, 1, "W_1", "WOPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 , ecl_sum_get_group_var( resp, 1, "G_1", "GOPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 , ecl_sum_get_well_var( resp, 1, "W_1", "WGPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 , ecl_sum_get_group_var( resp, 1, "G_1", "GGPR" ), 1e-5 );

    BOOST_CHECK_CLOSE( 20.0 , ecl_sum_get_well_var( resp, 1, "W_2", "WWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.0 , ecl_sum_get_group_var( resp, 1, "G_2", "GWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1 , ecl_sum_get_well_var( resp, 1, "W_2", "WOPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.1 , ecl_sum_get_group_var( resp, 1, "G_2", "GOPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2 , ecl_sum_get_well_var( resp, 1, "W_2", "WGPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 20.2 , ecl_sum_get_group_var( resp, 1, "G_2", "GGPR" ), 1e-5 );


    // Production totals
    for (int step = 1; step <= 2; step++) {
        BOOST_CHECK( ecl_sum_get_group_var( resp , step , "G_1" , "GWPT" ) == ecl_sum_get_well_var( resp , step , "W_1" , "WWPT"));
        BOOST_CHECK( ecl_sum_get_group_var( resp , step , "G_1" , "GOPT" ) == ecl_sum_get_well_var( resp , step , "W_1" , "WOPT"));
        BOOST_CHECK( ecl_sum_get_group_var( resp , step , "G_1" , "GGPT" ) == ecl_sum_get_well_var( resp , step , "W_1" , "WGPT"));

        BOOST_CHECK( ecl_sum_get_group_var( resp , step , "G_2" , "GWPT" ) == ecl_sum_get_well_var( resp , step , "W_2" , "WWPT"));
        BOOST_CHECK( ecl_sum_get_group_var( resp , step , "G_2" , "GOPT" ) == ecl_sum_get_well_var( resp , step , "W_2" , "WOPT"));
        BOOST_CHECK( ecl_sum_get_group_var( resp , step , "G_2" , "GGPT" ) == ecl_sum_get_well_var( resp , step , "W_2" , "WGPT"));
    }

    for (const auto& gvar : {"GGPR", "GOPR", "GWPR"})
        BOOST_CHECK_CLOSE( ecl_sum_get_group_var( resp , 1 , "G" , gvar) ,
                           ecl_sum_get_group_var( resp , 1 , "G_1" , gvar) + ecl_sum_get_group_var( resp , 1 , "G_2" , gvar) , 1e-5);

    for (int step = 1; step <= 2; step++) {
        for (const auto& gvar : {"GGPT", "GOPT", "GWPT"})
            BOOST_CHECK_CLOSE( ecl_sum_get_group_var( resp , step , "G" , gvar) ,
                               ecl_sum_get_group_var( resp , step , "G_1" , gvar) + ecl_sum_get_group_var( resp , step , "G_2" , gvar) , 1e-5);
    }
}

namespace {
    data::Wells glir_alq_data()
    {
        auto wells = data::Wells{};

        using opt = data::Rates::opt;
        auto& b1h = wells["B-1H"];
        auto& b2h = wells["B-2H"];
        auto& b3h = wells["B-3H"];

        b1h.rates.set(opt::alq, 1234.56*unit::cubic(unit::meter)/unit::day);
        b2h.rates.set(opt::alq, 2345.67*unit::cubic(unit::meter)/unit::day);
        b3h.rates.set(opt::alq, 3456.78*unit::cubic(unit::meter)/unit::day);

        return wells;
    }
} // Anonymous namespace

BOOST_AUTO_TEST_CASE(GLIR_and_ALQ)
{
    const auto deck  = Parser{}.parseFile("2_WLIFT_MODEL5_NOINC.DATA");
    const auto es    = EclipseState { deck };
    const auto sched = Schedule { deck, es, std::make_shared<Python>() };
    const auto name  = "glir_and_alq";
    auto cfg         = SummaryConfig { deck, sched, es.fieldProps(), es.aquifer() };

    WorkArea ta{ "summary_test" };
    ta.makeSubDir(name);

    auto writer = out::Summary { cfg, es, es.getInputGrid(), sched, name };

    auto st = SummaryState {
        TimeService::now(), es.runspec().udqParams().undefinedValue()
    };

    const auto wellData = glir_alq_data();

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &wellData;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum(name);
    const auto* resp = res.get();

    BOOST_CHECK_CLOSE(1234.56, ecl_sum_get_well_var(resp, 1, "B-1H", "WGLIR"), 1.0e-5);
    BOOST_CHECK_CLOSE(2345.67, ecl_sum_get_well_var(resp, 1, "B-2H", "WGLIR"), 1.0e-5);
    BOOST_CHECK_CLOSE(3456.78, ecl_sum_get_well_var(resp, 1, "B-3H", "WGLIR"), 1.0e-5);

    BOOST_CHECK_CLOSE(1234.56 + 2345.67 + 3456.78,
                      ecl_sum_get_group_var(resp, 1, "B1", "GGLIR"), 1.0e-5);

    BOOST_CHECK_EQUAL(ecl_sum_get_well_var(resp, 1, "B-1H", "WGLIR"), ecl_sum_get_well_var(resp, 1, "B-1H", "WALQ"));
    BOOST_CHECK_EQUAL(ecl_sum_get_well_var(resp, 1, "B-2H", "WGLIR"), ecl_sum_get_well_var(resp, 1, "B-2H", "WALQ"));
    BOOST_CHECK_EQUAL(ecl_sum_get_well_var(resp, 1, "B-3H", "WGLIR"), ecl_sum_get_well_var(resp, 1, "B-3H", "WALQ"));
}

BOOST_AUTO_TEST_CASE(connection_kewords)
{
    setup cfg("test_summary_connection");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    /* Production rates */
    BOOST_CHECK_CLOSE( 100.0,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "CWPR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 100.1,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "COPR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 100.2,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "CGPR", 1, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 1.9,       ecl_sum_get_well_connection_var( resp, 1, "W_1", "CPR",  1, 1, 1), 1e-5);

    BOOST_CHECK_CLOSE( 100.2-100.4,ecl_sum_get_well_connection_var( resp, 1, "W_1", "CGFRF", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 100.4,      ecl_sum_get_well_connection_var( resp, 1, "W_1", "CGFRS", 1, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 100.1-100.5,ecl_sum_get_well_connection_var( resp, 1, "W_1", "COFRF", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 100.5,      ecl_sum_get_well_connection_var( resp, 1, "W_1", "COFRS", 1, 1, 1 ), 1e-5 );


    BOOST_CHECK_MESSAGE(! ecl_sum_has_well_connection_var( resp, "W_1", "CVPR", 1, 1, 1 ),
                        "Summary vector CVPR must NOT exist for connection 1,1,1 of well W_1");

    BOOST_CHECK_CLOSE(  23.4,     ecl_sum_get_well_connection_var( resp, 1, "W_2", "CVPR", 2, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 234.5,     ecl_sum_get_well_connection_var( resp, 2, "W_2", "CVPR", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0,     ecl_sum_get_well_connection_var( resp, 1, "W_3", "CVPR", 3, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE(ecl_sum_get_well_completion_var(resp, 1, "W_1", "WOPRL", 1), ecl_sum_get_well_connection_var(resp, 1, "W_1", "COPR", 1,1,1), 1e-5);
    BOOST_CHECK_CLOSE(ecl_sum_get_well_completion_var(resp, 1, "W_2", "WOPRL", 2), ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPR", 2,1,1) +
                                                                        ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPR", 2,1,2), 1e-5);
    BOOST_CHECK_CLOSE(ecl_sum_get_well_completion_var(resp, 1, "W_3", "WOPRL", 3), ecl_sum_get_well_connection_var(resp, 1, "W_3", "COPR", 3,1,1), 1e-5);
    BOOST_CHECK_EQUAL(ecl_sum_get_well_completion_var(resp, 1, "W_2", "WOPRL", 2), ecl_sum_get_well_completion_var(resp, 1, "W_2", "WOFRL", 2));

    BOOST_CHECK_CLOSE(ecl_sum_get_well_completion_var(resp, 1, "W_1", "WOPRL", 1), ecl_sum_get_well_connection_var(resp, 1, "W_1", "COPRL", 1,1,1), 1e-5);
    BOOST_CHECK_CLOSE(ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPRL", 2, 1, 1), ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPR", 2,1,1) +
                                                                                         ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPR", 2,1,2), 1e-5);
    BOOST_CHECK_CLOSE(ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPRL", 2, 1, 2), ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPR", 2,1,1) +
                                                                                         ecl_sum_get_well_connection_var(resp, 1, "W_2", "COPR", 2,1,2), 1e-5);

    // Flow ratios
    BOOST_CHECK_CLOSE( 100.2 / 100.1, ecl_sum_get_well_connection_var( resp, 1, "W_1", "CGOR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0,         ecl_sum_get_well_connection_var( resp, 1, "W_6", "CGOR", 8, 8, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 100.0 / 100.2, ecl_sum_get_well_connection_var( resp, 1, "W_1", "CWGR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0,         ecl_sum_get_well_connection_var( resp, 1, "W_6", "CWGR", 8, 8, 1 ), 1e-5 );

    /* Production totals */
    BOOST_CHECK_CLOSE( 100.0,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "CWPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 100.1,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "COPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 100.2,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "CGPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 100.3,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "CNPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 100.0, ecl_sum_get_well_connection_var( resp, 2, "W_1", "CWPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 100.1, ecl_sum_get_well_connection_var( resp, 2, "W_1", "COPT", 1, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * 100.2, ecl_sum_get_well_connection_var( resp, 2, "W_1", "CGPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 200.2, ecl_sum_get_well_connection_var( resp, 2, "W_2", "CGPT", 2, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0        , ecl_sum_get_well_connection_var( resp, 2, "W_3", "CGPT", 3, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 1 * 100.2, ecl_sum_get_well_connection_var( resp, 1, "W_1", "CGPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1 * 200.2, ecl_sum_get_well_connection_var( resp, 1, "W_2", "CGPT", 2, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0        , ecl_sum_get_well_connection_var( resp, 1, "W_3", "CGPT", 3, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * 100.3, ecl_sum_get_well_connection_var( resp, 2, "W_1", "CNPT", 1, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 1.0 * 123.4,     ecl_sum_get_well_connection_var( resp, 1, "W_1", "CVPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.0 *  23.4,     ecl_sum_get_well_connection_var( resp, 1, "W_2", "CVPT", 2, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.0 * 234.5,     ecl_sum_get_well_connection_var( resp, 1, "W_2", "CVPT", 2, 1, 2 ), 1e-5 );

    BOOST_CHECK_MESSAGE(! ecl_sum_has_well_connection_var( resp, "W_3", "CVPT", 3, 1, 1 ),
                        "Summary vector CVPT must NOT exist for connection 3,1,1 of well W_3");

    BOOST_CHECK_CLOSE( 2.0 * 123.4,     ecl_sum_get_well_connection_var( resp, 2, "W_1", "CVPT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.0 *  23.4,     ecl_sum_get_well_connection_var( resp, 2, "W_2", "CVPT", 2, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.0 * 234.5,     ecl_sum_get_well_connection_var( resp, 2, "W_2", "CVPT", 2, 1, 2 ), 1e-5 );

    /* Injection rates */
    BOOST_CHECK_CLOSE( 300.0,       ecl_sum_get_well_connection_var( resp, 1, "W_3", "CWIR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 300.2,       ecl_sum_get_well_connection_var( resp, 1, "W_3", "CGIR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 300.16, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CCIR", 3, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE(   0.0,     ecl_sum_get_well_connection_var( resp, 1, "W_2", "CVIR", 2, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE(   0.0,     ecl_sum_get_well_connection_var( resp, 2, "W_2", "CVIR", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 432.1,     ecl_sum_get_well_connection_var( resp, 1, "W_3", "CVIR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 321.09,    ecl_sum_get_well_connection_var( resp, 1, "W_6", "CVIR", 8, 8, 1 ), 1e-5 );

    /* Injection totals */
    BOOST_CHECK_CLOSE( 300.0,       ecl_sum_get_well_connection_var( resp, 1, "W_3", "CWIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 300.2,       ecl_sum_get_well_connection_var( resp, 1, "W_3", "CGIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 300.3,       ecl_sum_get_well_connection_var( resp, 1, "W_3", "CNIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 300.16, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CCIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 300.0,   ecl_sum_get_well_connection_var( resp, 2, "W_3", "CWIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 300.2,   ecl_sum_get_well_connection_var( resp, 2, "W_3", "CGIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 300.3,   ecl_sum_get_well_connection_var( resp, 2, "W_3", "CNIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * 300.16,
                                    ecl_sum_get_well_connection_var( resp, 2, "W_3", "CCIT", 3, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 1.0 * 432.1,  ecl_sum_get_well_connection_var( resp, 1, "W_3", "CVIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1.0 * 321.09, ecl_sum_get_well_connection_var( resp, 1, "W_6", "CVIT", 8, 8, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.0 * 432.1,  ecl_sum_get_well_connection_var( resp, 2, "W_3", "CVIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 2.0 * 321.09, ecl_sum_get_well_connection_var( resp, 2, "W_6", "CVIT", 8, 8, 1 ), 1e-5 );

    /* Solvent flow rate + or - Note OPM uses negative values for producers, while CNFR outputs positive
    values for producers*/
    BOOST_CHECK_CLOSE( -300.3,     ecl_sum_get_well_connection_var( resp, 1, "W_3", "CNFR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE(  200.3,     ecl_sum_get_well_connection_var( resp, 1, "W_2", "CNFR", 2, 1, 1 ), 1e-5 );

    /* filtrate injection related summary keywords */
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CINJFVR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_1", "CINJFVR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CINJFVT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_1", "CINJFVT", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCSKIN", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_1", "CFCSKIN", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCWIDTH", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_1", "CFCWIDTH", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCPERM", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_1", "CFCPERM", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCPORO", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_1", "CFCPORO", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCRAD", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_1", "CFCRAD", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCAOF", 1, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CINJFVR", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CINJFVR", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CINJFVT", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CINJFVT", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCSKIN", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CFCSKIN", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCWIDTH", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CFCWIDTH", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCPERM", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CFCPERM", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCPORO", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CFCPORO", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCRAD", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CFCRAD", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCAOF", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 2, "W_2", "CFCAOF", 2, 1, 2 ), 1e-5 );

    BOOST_CHECK_CLOSE( 0.1, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CINJFVR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.1, ecl_sum_get_well_connection_var( resp, 2, "W_3", "CINJFVR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1., ecl_sum_get_well_connection_var( resp, 1, "W_3", "CINJFVT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1., ecl_sum_get_well_connection_var( resp, 2, "W_3", "CINJFVT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 3., ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCSKIN", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 3., ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCSKIN", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.01, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCWIDTH", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.01, ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCWIDTH", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1., ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCPERM", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 1., ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCPERM", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.2, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCPORO", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.2, ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCPORO", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.05, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCRAD", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.05, ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCRAD", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 10., ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCAOF", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 10., ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCAOF", 3, 1, 1 ), 1e-5 );

    /* fracture filtrate connection rates [CW]FCFFVIR, [CW]FCWFVIR, [CW]FCFVIR */
    // W_1 is a producer => all zero
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCFFVIR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCWFVIR", 1, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_1", "CFCFVIR",  1, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CWIRFRAC", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CWIRFRAC", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CWITFRAC", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CWITFRAC", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRAREA", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRAREA", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRFLUX", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRFLUX", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRHEIGH", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRHEIGH", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRLENGT", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRLENGT", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRWI", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRWI", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRVOLUM", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRVOLUM", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRFVOLU", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRFVOLU", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRAVGW", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRAVGW", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRAVGFW", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRAVGFW", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRINJPR", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRINJPR", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRINJBH", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRINJBH", 1, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CFRINJRA", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0, ecl_sum_get_well_connection_var(resp, 2, "W_1", "CFRINJRA", 1, 1, 1), 1.0e-5);

    // W_2 is a producer => all zero (well2_comp2 has con_filtrate but W_2 is producer)
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCFFVIR", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCWFVIR", 2, 1, 2 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0., ecl_sum_get_well_connection_var( resp, 1, "W_2", "CFCFVIR",  2, 1, 2 ), 1e-5 );

    // W_3 connection 1: fracture_rate=0.025 m3/day, well rate=0.1 m3/day
    BOOST_CHECK_CLOSE( 0.025, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFFVIR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.025, ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCFFVIR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.1,   ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCWFVIR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.1,   ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCWFVIR", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.125, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFVIR",  3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.125, ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCFVIR",  3, 1, 1 ), 1e-5 );

    // CFCFVIR == CFCFFVIR + CFCWFVIR
    BOOST_CHECK_CLOSE( ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFFVIR", 3, 1, 1 )
                     + ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCWFVIR", 3, 1, 1 ),
                       ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFVIR",  3, 1, 1 ), 1e-5 );

    /* fracture filtrate connection cumulative volumes [CW]FCFFVIT, [CW]FCWFVIT, [CW]FCFVIT */
    // W_3 cumulative volumes: rate * dt (1 day per step)
    BOOST_CHECK_CLOSE( 0.025, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFFVIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.05,  ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCFFVIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.1,   ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCWFVIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.2,   ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCWFVIT", 3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.125, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFVIT",  3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( 0.25,  ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCFVIT",  3, 1, 1 ), 1e-5 );

    // CFCFVIT == CFCFFVIT + CFCWFVIT
    BOOST_CHECK_CLOSE( ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFFVIT", 3, 1, 1 )
                     + ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCWFVIT", 3, 1, 1 ),
                       ecl_sum_get_well_connection_var( resp, 1, "W_3", "CFCFVIT",  3, 1, 1 ), 1e-5 );
    BOOST_CHECK_CLOSE( ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCFFVIT", 3, 1, 1 )
                     + ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCWFVIT", 3, 1, 1 ),
                       ecl_sum_get_well_connection_var( resp, 2, "W_3", "CFCFVIT",  3, 1, 1 ), 1e-5 );

    BOOST_CHECK_CLOSE(0.618, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CWIRFRAC", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.618, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CWIRFRAC", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.618, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CWITFRAC", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(1.236, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CWITFRAC", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(314.1, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CGIRFRAC", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(314.1, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CGIRFRAC", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(314.1, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CGITFRAC", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(628.2, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CGITFRAC", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(12.34, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRAREA", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(12.34, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRAREA", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(4.56, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRFLUX", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(4.56, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRFLUX", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.0567, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRHEIGH", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.0567, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRHEIGH", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(6.78, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRLENGT", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(6.78, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRLENGT", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(78.91011, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRWI", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(78.91011, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRWI", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(89.1, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRVOLUM", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(89.1, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRVOLUM", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(9.101112, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRFVOLU", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(9.101112, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRFVOLU", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.3048, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRAVGW", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.3048, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRAVGW", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(0.034, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRAVGFW", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(0.034, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRAVGFW", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(34.56, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRINJPR", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(34.56, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRINJPR", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(45.67, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRINJBH", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(45.67, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRINJBH", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(512.1024, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CFRINJRA", 3, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(512.1024, ecl_sum_get_well_connection_var(resp, 2, "W_3", "CFRINJRA", 3, 1, 1), 1.0e-5);
}

BOOST_AUTO_TEST_CASE(DATE)
{
    setup cfg("test_summary_DATE");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 3, /* secs_elapsed = */ 18.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 3, /* ministep_id = */ 3, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 4, /* secs_elapsed = */ 22.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 4, /* ministep_id = */ 4, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    {
        const auto& days = resp->get_at_rstep("DAY");

        BOOST_REQUIRE_EQUAL(days.size(), std::size_t{4});

        BOOST_CHECK_CLOSE(days[0], 11, 1.0e-6);
        BOOST_CHECK_CLOSE(days[1], 12, 1.0e-6);
        BOOST_CHECK_CLOSE(days[2], 28, 1.0e-6);
        BOOST_CHECK_CLOSE(days[3],  1, 1.0e-6);
    }

    {
        const auto& month = resp->get_at_rstep("MONTH");

        BOOST_REQUIRE_EQUAL(month.size(), std::size_t{4});

        BOOST_CHECK_CLOSE(month[0], 5, 1.0e-6);
        BOOST_CHECK_CLOSE(month[1], 5, 1.0e-6);
        BOOST_CHECK_CLOSE(month[2], 5, 1.0e-6);
        BOOST_CHECK_CLOSE(month[3], 6, 1.0e-6);
    }

    {
        const auto& year = resp->get_at_rstep("YEAR");

        BOOST_REQUIRE_EQUAL(year.size(), std::size_t{4});

        BOOST_CHECK_CLOSE(year[0], 2007, 1.0e-6);
        BOOST_CHECK_CLOSE(year[1], 2007, 1.0e-6);
        BOOST_CHECK_CLOSE(year[2], 2007, 1.0e-6);
        BOOST_CHECK_CLOSE(year[3], 2007, 1.0e-6);
    }
}

BOOST_AUTO_TEST_CASE(field_keywords)
{
    setup cfg( "test_summary_field" );

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto single_values = out::Summary::
        DynamicSimulatorState::GlobalProcessParameters {};

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;
    values.single_values = &single_values;

    {
        single_values.insert_or_assign("FPR" , 123.45*barsa());
        single_values.insert_or_assign("FPRH", 123.45*barsa());
        single_values.insert_or_assign("FPRP", 109.87*barsa());
        single_values.insert_or_assign("FHPV", 123.45e6*sm3());

        writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);
    }

    {
        single_values.insert_or_assign("FPR" , 121.21*barsa());
        single_values.insert_or_assign("FPRH", 121.21*barsa());
        single_values.insert_or_assign("FPRP", 111.11*barsa());
        single_values.insert_or_assign("FHPV", 123.21e6*sm3());

        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);
    }

    {
        single_values.insert_or_assign("FPR" , 101.98*barsa());
        single_values.insert_or_assign("FPRH", 101.98*barsa());
        single_values.insert_or_assign("FPRP",  99.98*barsa());
        single_values.insert_or_assign("FHPV", 121.21e6*sm3());

        writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);
    }

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    /* Production rates */
    BOOST_CHECK_CLOSE( 10.0 + 20.0, ecl_sum_get_field_var( resp, 1, "FWPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.18 + 20.18, ecl_sum_get_field_var( resp, 1, "FTPRSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 + 20.1, ecl_sum_get_field_var( resp, 1, "FOPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 + 20.2, ecl_sum_get_field_var( resp, 1, "FGPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.0 + 20.0 + 10.1 + 20.1,
                                    ecl_sum_get_field_var( resp, 1, "FLPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.6 + 10.7 + 10.8 + 20.6 + 20.7 + 20.8,
                                    ecl_sum_get_field_var( resp, 1, "FVPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.4 + 20.4,
                                    ecl_sum_get_field_var( resp, 1, "FGPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 - 10.4 + 20.2 - 20.4,
                                    ecl_sum_get_field_var( resp, 1, "FGPRF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.5 + 20.5,
                                    ecl_sum_get_field_var( resp, 1, "FOPRS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 - 10.5 + 20.1 - 20.5,
                                    ecl_sum_get_field_var( resp, 1, "FOPRF" ), 1e-5 );

    BOOST_CHECK_CLOSE( -10.13 - 20.13, ecl_sum_get_field_var( resp, 1, "FWPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -10.14 - 20.14, ecl_sum_get_field_var( resp, 1, "FOPP" ), 1e-5 );
    BOOST_CHECK_CLOSE( -10.15 - 20.15, ecl_sum_get_field_var( resp, 1, "FGPP" ), 1e-5 );
    BOOST_CHECK_CLOSE(  30.15 + 60.15, ecl_sum_get_field_var( resp, 1, "FGPI" ), 1e-5 );
    BOOST_CHECK_CLOSE(  30.13 + 60.13, ecl_sum_get_field_var( resp, 1, "FWPI" ), 1e-5 );

    BOOST_CHECK_CLOSE(  10.16 + 20.16, ecl_sum_get_field_var( resp, 1, "FCPR" ), 1e-5 );
    BOOST_CHECK_CLOSE(  10.17 + 20.17, ecl_sum_get_field_var( resp, 1, "FSPR" ), 1e-5 );

    /* Production totals */
    BOOST_CHECK_CLOSE( 10.0 + 20.0, ecl_sum_get_field_var( resp, 1, "FWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.18 + 20.18, ecl_sum_get_field_var( resp, 1, "FTPTSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 + 20.1, ecl_sum_get_field_var( resp, 1, "FOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 + 20.2, ecl_sum_get_field_var( resp, 1, "FGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.0 + 20.0 + 10.1 + 20.1,
                                    ecl_sum_get_field_var( resp, 1, "FLPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.6 + 10.7 + 10.8 + 20.6 + 20.7 + 20.8,
                                    ecl_sum_get_field_var( resp, 1, "FVPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.4 + 20.4,
                                    ecl_sum_get_field_var( resp, 1, "FGPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 - 10.4 + 20.2 - 20.4,
                                    ecl_sum_get_field_var( resp, 1, "FGPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.5 + 20.5,
                                    ecl_sum_get_field_var( resp, 1, "FOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 - 10.5 + 20.1 - 20.5,
                                    ecl_sum_get_field_var( resp, 1, "FOPTF" ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * (10.0 + 20.0), ecl_sum_get_field_var( resp, 2, "FWPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.18 + 20.18), ecl_sum_get_field_var( resp, 2, "FTPTSEA" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.1 + 20.1), ecl_sum_get_field_var( resp, 2, "FOPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.2 + 20.2), ecl_sum_get_field_var( resp, 2, "FGPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.0 + 20.0 + 10.1 + 20.1),
                                    ecl_sum_get_field_var( resp, 2, "FLPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.6 + 10.7 + 10.8 + 20.6 + 20.7 + 20.8),
                                    ecl_sum_get_field_var( resp, 2, "FVPT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.4 + 20.4),
                                    ecl_sum_get_field_var( resp, 2, "FGPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.2 - 10.4 + 20.2 - 20.4),
                                    ecl_sum_get_field_var( resp, 2, "FGPTF" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.5 + 20.5),
                                    ecl_sum_get_field_var( resp, 2, "FOPTS" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.1 - 10.5 + 20.1 - 20.5),
                                    ecl_sum_get_field_var( resp, 2, "FOPTF" ), 1e-5 );

    BOOST_CHECK_CLOSE(  2 * (10.16 + 20.16), ecl_sum_get_field_var( resp, 2, "FCPT" ), 1e-5 );
    BOOST_CHECK_CLOSE(  2 * (10.17 + 20.17), ecl_sum_get_field_var( resp, 2, "FSPT" ), 1e-5 );

    /* Production rates (history) */
    BOOST_CHECK_CLOSE( 10.0 + 20.0, ecl_sum_get_field_var( resp, 1, "FWPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.1 + 20.1, ecl_sum_get_field_var( resp, 1, "FOPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.2 + 20.2, ecl_sum_get_field_var( resp, 1, "FGPRH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 10.0 + 10.1 + 20.0 + 20.1,
                                    ecl_sum_get_field_var( resp, 1, "FLPRH" ), 1e-5 );

    /* Production totals (history) */
    BOOST_CHECK_CLOSE( (10.0 + 20.0), ecl_sum_get_field_var( resp, 1, "FWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.1 + 20.1), ecl_sum_get_field_var( resp, 1, "FOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.2 + 20.2), ecl_sum_get_field_var( resp, 1, "FGPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( (10.0 + 20.0 + 10.1 + 20.1),
                                      ecl_sum_get_field_var( resp, 1, "FLPTH" ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * (10.0 + 20.0), ecl_sum_get_field_var( resp, 2, "FWPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.1 + 20.1), ecl_sum_get_field_var( resp, 2, "FOPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.2 + 20.2), ecl_sum_get_field_var( resp, 2, "FGPTH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (10.0 + 20.0 + 10.1 + 20.1),
                                          ecl_sum_get_field_var( resp, 2, "FLPTH" ), 1e-5 );

    /* Injection rates */
    BOOST_CHECK_CLOSE( 30.0 + 60., ecl_sum_get_field_var( resp, 1, "FWIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.2 + 60.2, ecl_sum_get_field_var( resp, 1, "FGIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.6 + 30.7 + 30.8 + 60.6 + 60.7 + 60.8, ecl_sum_get_field_var( resp, 1, "FVIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.16 + 60.16, ecl_sum_get_field_var( resp, 1, "FCIR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.17 + 60.17, ecl_sum_get_field_var( resp, 1, "FSIR" ), 1e-5 );

    /* Injection totals */
    BOOST_CHECK_CLOSE( 30.0 + 60.,     ecl_sum_get_field_var( resp, 1, "FWIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.2 + 60.2,    ecl_sum_get_field_var( resp, 1, "FGIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.6 + 30.7 + 30.8 + 60.6 + 60.7 + 60.8, ecl_sum_get_field_var( resp, 1, "FVIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 30.16 + 60.16,  ecl_sum_get_field_var( resp, 1, "FCIT" ), 1e-5 );

    BOOST_CHECK_CLOSE( 2 * (30.0 + 60.0), ecl_sum_get_field_var( resp, 2, "FWIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.2 + 60.2), ecl_sum_get_field_var( resp, 2, "FGIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.6 + 30.7 + 30.8 + 60.6 + 60.7 + 60.8), ecl_sum_get_field_var( resp, 2, "FVIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.16 + 60.16),  ecl_sum_get_field_var( resp, 2, "FCIT" ), 1e-5 );
    BOOST_CHECK_CLOSE( 2 * (30.17 + 60.17),  ecl_sum_get_field_var( resp, 2, "FSIT" ), 1e-5 );

    /* Injection totals (history) */
    BOOST_CHECK_CLOSE( 30.0, ecl_sum_get_field_var( resp, 1, "FWITH" ), 1e-5 );
    BOOST_CHECK_CLOSE( 60.0, ecl_sum_get_field_var( resp, 2, "FWITH" ), 1e-5 );

    /* Production targets */
    BOOST_CHECK_CLOSE( 30.1 , ecl_sum_get_field_var( resp, 1, "FVPRT" ), 1e-5 );

    /* fwct - water cut */
    const double wcut = (10.0 + 20.0) / ( 10.0 + 10.1 + 20.0 + 20.1 );
    BOOST_CHECK_CLOSE( wcut, ecl_sum_get_field_var( resp, 1, "FWCT" ), 1e-5 );
    BOOST_CHECK_CLOSE( wcut, ecl_sum_get_field_var( resp, 1, "FWCTH" ), 1e-5 );

    /* ggor - gas-oil ratio */
    const double ggor = (10.2 + 20.2) / (10.1 + 20.1);
    BOOST_CHECK_CLOSE( ggor, ecl_sum_get_field_var( resp, 1, "FGOR" ), 1e-5 );
    BOOST_CHECK_CLOSE( ggor, ecl_sum_get_field_var( resp, 1, "FGORH" ), 1e-5 );

    /* fwgr - water-gas ratio */
    const double fwgr = (10.0 + 20.0) / (10.2 + 20.2);
    BOOST_CHECK_CLOSE( fwgr, ecl_sum_get_field_var( resp, 1, "FWGR" ), 1e-5 );

    // Pressures
    BOOST_CHECK_CLOSE(123.45, ecl_sum_get_field_var(resp, 0, "FPR"), 1.0e-5);
    BOOST_CHECK_CLOSE(121.21, ecl_sum_get_field_var(resp, 1, "FPR"), 1.0e-5);
    BOOST_CHECK_CLOSE(101.98, ecl_sum_get_field_var(resp, 2, "FPR"), 1.0e-5);

    BOOST_CHECK_CLOSE(123.45, ecl_sum_get_field_var(resp, 0, "FPRH"), 1.0e-5);
    BOOST_CHECK_CLOSE(121.21, ecl_sum_get_field_var(resp, 1, "FPRH"), 1.0e-5);
    BOOST_CHECK_CLOSE(101.98, ecl_sum_get_field_var(resp, 2, "FPRH"), 1.0e-5);

    BOOST_CHECK_CLOSE(109.87, ecl_sum_get_field_var(resp, 0, "FPRP"), 1.0e-5);
    BOOST_CHECK_CLOSE(111.11, ecl_sum_get_field_var(resp, 1, "FPRP"), 1.0e-5);
    BOOST_CHECK_CLOSE( 99.98, ecl_sum_get_field_var(resp, 2, "FPRP"), 1.0e-5);

    // Volumes
    BOOST_CHECK_CLOSE(123.45e6, ecl_sum_get_field_var(resp, 0, "FHPV"), 1.0e-5);
    BOOST_CHECK_CLOSE(123.21e6, ecl_sum_get_field_var(resp, 1, "FHPV"), 1.0e-5);
    BOOST_CHECK_CLOSE(121.21e6, ecl_sum_get_field_var(resp, 2, "FHPV"), 1.0e-5);
}

#if 0
BOOST_AUTO_TEST_CASE(report_steps_time) {
    setup cfg( "test_summary_report_steps_time" );

    out::Summary writer(cfg.config, fg.es, cfg.grid, cfg.schedule, cfg.name);
    SummaryState st(TimeService::now(), cfg.es.runspec().udqParams().undefinedValue());
    writer.eval( st, 1, 2 *  day, cfg.wells, cfg.wbp, cfg.grp_nwrk, {}, {}, {}, {});
    writer.add_timestep(st, 0, 0, false);
    writer.eval( st, 1, 5 *  day, cfg.wells, cfg.wbp, cfg.grp_nwrk, {}, {}, {}, {});
    writer.add_timestep(st, 1, 1, false);
    writer.eval( st, 2, 10 * day, cfg.wells, cfg.wbp, cfg.grp_nwrk, {}, {}, {}, {});
    writer.add_timestep(st, 2, 2, false);
    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK( ecl_sum_has_report_step( resp, 1 ) );
    BOOST_CHECK( ecl_sum_has_report_step( resp, 2 ) );
    BOOST_CHECK( !ecl_sum_has_report_step( resp, 3 ) );

    BOOST_CHECK_EQUAL( ecl_sum_iget_sim_days( resp, 0 ), 2 );
    BOOST_CHECK_EQUAL( ecl_sum_iget_sim_days( resp, 1 ), 5 );
    BOOST_CHECK_EQUAL( ecl_sum_iget_sim_days( resp, 2 ), 10 );
    BOOST_CHECK_EQUAL( ecl_sum_get_sim_length( resp ), 10 );
}
#endif

BOOST_AUTO_TEST_CASE(skip_unknown_var)
{
    setup cfg("test_summary_skip_unknown_var");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 5.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 10.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    /* verify that some non-supported keywords aren't written to the file */
    BOOST_CHECK( !ecl_sum_has_field_var( resp, "FOPP2" ) );
}

BOOST_AUTO_TEST_CASE(region_vars)
{
    setup cfg("region_vars");

    auto region_values = out::Summary::
        DynamicSimulatorState::RegionParameters{};

    {
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            values[r - 1] = r *1.0;
        }
        region_values["RPR"] = values;
    }
    {
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            values[r - 1] = r * r * 2.5;
        }
        region_values["RPRH"] = values;
    }
    {
        double area = cfg.grid.getNX() * cfg.grid.getNY();
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            if (r == 10)
                area -= 1;

            values[r - 1] = area *  2*r * 1.0;
        }
        region_values["ROIP"] = values;
    }
    {
        double area = cfg.grid.getNX() * cfg.grid.getNY();
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            if (r == 10)
                area -= 1;

            values[r - 1] = area * 2.2*r * 1.0;
        }
        region_values["RWIP"] = values;
    }
    {
        double area = cfg.grid.getNX() * cfg.grid.getNY();
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            if (r == 10)
                area -= 1;

            values[r - 1] = area *   2.1*r * 1.0;
        }
        region_values["RGIP"] = values;
    }
    {
        double area = cfg.grid.getNX() * cfg.grid.getNY();
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            if (r == 10)
                area -= 1;

            values[r - 1] = area *  (2*r - 1) * 1.0;
        }
        region_values["ROIPL"] = values;
    }
    {
        double area = cfg.grid.getNX() * cfg.grid.getNY();
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            if (r == 10)
                area -= 1;

            values[r - 1] = area *  (2*r + 1 ) * 1.0;
        }
        region_values["ROIPG"] = values;
    }
    {
        double area = cfg.grid.getNX() * cfg.grid.getNY();
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            if (r == 10)
                area -= 1;

            values[r - 1] = area *  (2.1*r - 1) * 1.0;
        }
        region_values["RGIPL"] = values;
    }
    {
        double area = cfg.grid.getNX() * cfg.grid.getNY();
        std::vector<double> values(10, 0.0);
        for (std::size_t r=1; r <= 10; r++) {
            if (r == 10)
                area -= 1;

            values[r - 1] = area *  (2.1*r + 1) * 1.0;
        }
        region_values["RGIPG"] = values;
    }

    {
        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        auto st = SummaryState {
            TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};

        values.region_values = &region_values;

        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 2.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 0, /* isSubstep = */ false);

        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 5.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

        writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 10.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

        writer.write();
    }

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPR:1"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPR:10"));
    BOOST_CHECK(!ecl_sum_has_general_var(resp, "RPR:21"));

    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:1"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:2"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:3"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:4"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:5"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:6"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:7"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:8"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:9"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "RPRH:10"));
    BOOST_CHECK(!ecl_sum_has_general_var(resp, "RPRH:21"));

    UnitSystem units( UnitSystem::UnitType::UNIT_TYPE_METRIC );

    for (std::size_t r=1; r <= 10; r++) {
        std::string rpr_key   = "RPR:"   + std::to_string( r );
        std::string rprh_key  = "RPRH:"  + std::to_string( r );
        std::string roip_key  = "ROIP:"  + std::to_string( r );
        std::string rwip_key  = "RWIP:"  + std::to_string( r );
        std::string rgip_key  = "RGIP:"  + std::to_string( r );
        std::string roipl_key = "ROIPL:" + std::to_string( r );
        std::string roipg_key = "ROIPG:" + std::to_string( r );
        std::string rgipl_key = "RGIPL:" + std::to_string( r );
        std::string rgipg_key = "RGIPG:" + std::to_string( r );
        double area = cfg.grid.getNX() * cfg.grid.getNY();

        BOOST_CHECK_CLOSE(r *     1.0, units.to_si(UnitSystem::measure::pressure, ecl_sum_get_general_var(resp, 1, rpr_key)) , 1.0e-5);
        BOOST_CHECK_CLOSE(r * r * 2.5, units.to_si(UnitSystem::measure::pressure, ecl_sum_get_general_var(resp, 1, rprh_key)), 1.0e-5);

        // There is one inactive cell in the bottom layer.
        if (r == 10)
            area -= 1;

        BOOST_CHECK_CLOSE( area *  2*r * 1.0       , units.to_si( UnitSystem::measure::volume   , ecl_sum_get_general_var( resp, 1, roip_key.c_str())) , 1e-5);
        BOOST_CHECK_CLOSE( area * (2*r - 1) * 1.0  , units.to_si( UnitSystem::measure::volume   , ecl_sum_get_general_var( resp, 1, roipl_key.c_str())) , 1e-5);
        BOOST_CHECK_CLOSE( area * (2*r + 1 ) * 1.0 , units.to_si( UnitSystem::measure::volume   , ecl_sum_get_general_var( resp, 1, roipg_key.c_str())) , 1e-5);
        BOOST_CHECK_CLOSE( area *  2.1*r * 1.0     , units.to_si( UnitSystem::measure::volume   , ecl_sum_get_general_var( resp, 1, rgip_key.c_str())) , 1e-5);
        BOOST_CHECK_CLOSE( area * (2.1*r - 1) * 1.0, units.to_si( UnitSystem::measure::volume   , ecl_sum_get_general_var( resp, 1, rgipl_key.c_str())) , 1e-5);
        BOOST_CHECK_CLOSE( area * (2.1*r + 1) * 1.0, units.to_si( UnitSystem::measure::volume   , ecl_sum_get_general_var( resp, 1, rgipg_key.c_str())) , 1e-5);
        BOOST_CHECK_CLOSE( area *  2.2*r * 1.0     , units.to_si( UnitSystem::measure::volume   , ecl_sum_get_general_var( resp, 1, rwip_key.c_str())) , 1e-5);
    }
}

BOOST_AUTO_TEST_CASE(recovery_efficiency)
{
    setup cfg("recovery_efficiency");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto initial = Inplace{};
    auto current = Inplace{};
    for (std::size_t r = 1; r <= 10; ++r) {
        initial.add("FIPNUM", Inplace::Phase::OIL, r, 100.0 * r);
        current.add("FIPNUM", Inplace::Phase::OIL, r,  75.0 * r);

        // No initial gas in region 10 => RGE should be zero there.
        initial.add("FIPNUM", Inplace::Phase::GAS, r, (r == 10) ? 0.0 : 200.0 * r);
        current.add("FIPNUM", Inplace::Phase::GAS, r,  50.0 * r);
    }

    // FOE and FGE are computed by the simulator and passed through.
    auto single_values = out::Summary::
        DynamicSimulatorState::GlobalProcessParameters {};
    single_values.insert_or_assign("FOE", 0.25);
    single_values.insert_or_assign("FGE", 0.6);

    auto values = out::Summary::DynamicSimulatorState{};
    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;
    values.single_values = &single_values;
    values.inplace.current = &current;
    values.inplace.initial = &initial;

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 0, /* isSubstep = */ false);
    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK_CLOSE(ecl_sum_get_field_var(resp, 0, "FOE"), 0.25, 1.0e-5);
    BOOST_CHECK_CLOSE(ecl_sum_get_field_var(resp, 0, "FGE"), 0.6, 1.0e-5);

    for (std::size_t r = 1; r <= 10; ++r) {
        const auto roe_key = "ROE:" + std::to_string(r);
        const auto rge_key = "RGE:" + std::to_string(r);

        BOOST_REQUIRE_MESSAGE(ecl_sum_has_general_var(resp, roe_key.c_str()),
                              "Summary file must have " << roe_key);
        BOOST_REQUIRE_MESSAGE(ecl_sum_has_general_var(resp, rge_key.c_str()),
                              "Summary file must have " << rge_key);

        BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, roe_key.c_str()), 0.25, 1.0e-5);

        const auto expect_rge = (r == 10) ? 0.0 : 0.75;
        BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, rge_key.c_str()), expect_rge, 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(region_production)
{
    setup cfg("region_production");

    {
        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        auto st = SummaryState {
            TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};

        values.well_solution = &cfg.wells;
        values.wbp = &cfg.wbp;
        values.group_and_nwrk_solution = &cfg.grp_nwrk;

        writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

        writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

        writer.write();
    }

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK( ecl_sum_has_general_var( resp , "ROPR:1"));
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var( resp , 1 , "ROPR:1" ) ,
                      ecl_sum_get_general_var( resp , 1 , "COPR:W_1:1,1,1") +
                      ecl_sum_get_general_var( resp , 1 , "COPR:W_2:2,1,1") +
                      ecl_sum_get_general_var( resp , 1 , "COPR:W_3:3,1,1"), 1e-5);



    BOOST_CHECK( ecl_sum_has_general_var( resp , "RGPT:1"));
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var( resp , 2 , "RGPT:1" ) ,
                      ecl_sum_get_general_var( resp , 2 , "CGPT:W_1:1,1,1") +
                      ecl_sum_get_general_var( resp , 2 , "CGPT:W_2:2,1,1") +
                      ecl_sum_get_general_var( resp , 2 , "CGPT:W_3:3,1,1"), 1e-5);
}

BOOST_AUTO_TEST_CASE(region_total_in_udq_counted_once)
{
    auto ropt = [](setup& cfg)
    {
        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        auto st = SummaryState {
            TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};
        values.well_solution = &cfg.wells;
        values.wbp = &cfg.wbp;
        values.group_and_nwrk_solution = &cfg.grp_nwrk;

        writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

        return st.get_region_var("FIPNUM", "ROPT", 1);
    };

    // In its own scope: setup's work area changes the working directory.
    auto expect = 0.0;
    {
        setup inSummary { "region_total_in_summary" };
        expect = ropt(inSummary);
    }
    BOOST_REQUIRE_GT(expect, 0.0);

    WorkArea wa { "region_total_in_udq" };
    wa.copyIn("summary_deck.DATA");

    const auto replace = [](const std::string& from, const std::string& to)
    {
        auto deck = std::string{};
        {
            std::ifstream is { "summary_deck.DATA" };
            deck.assign(std::istreambuf_iterator<char>{is}, {});
        }

        const auto pos = deck.find(from);
        BOOST_REQUIRE(pos != std::string::npos);
        deck.replace(pos, from.size(), to);

        std::ofstream { "summary_deck.DATA" } << deck;
    };

    // ROPT in SUMMARY, and as ROPT_NUM in a UDQ.
    replace("UDQ\n", "UDQ\n  DEFINE FUROPT ROPT_NUM 1 /\n");
    {
        setup inBoth { "region_total_in_udq" };
        BOOST_CHECK_CLOSE(ropt(inBoth), expect, 1.0e-8);
    }

    // ROPT not in SUMMARY, but used as ROPT_NUM in a UDQ.
    replace("\nROPT\n/\n", "\n");
    {
        setup inUdq { "region_total_in_udq" };
        BOOST_CHECK_CLOSE(ropt(inUdq), expect, 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(region_solution_gas_with_disgas)
{
    auto rgprs = [](const std::string& name, const std::string& regionSet = "FIPNUM")
    {
        setup cfg { name };

        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        auto st = SummaryState {
            TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};
        values.well_solution = &cfg.wells;
        values.wbp = &cfg.wbp;
        values.group_and_nwrk_solution = &cfg.grp_nwrk;

        writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

        return st.region_ids(regionSet, "RGPRS").empty()
            ? std::optional<double>{}
            : std::optional<double>{st.get_region_var(regionSet, "RGPRS", 1)};
    };

    auto insertBefore = [](const std::string& anchor, const std::string& text)
    {
        auto deck = std::string{};
        {
            std::ifstream is { "summary_deck.DATA" };
            deck.assign(std::istreambuf_iterator<char>{is}, {});
        }

        const auto pos = deck.find(anchor);
        BOOST_REQUIRE(pos != std::string::npos);
        deck.insert(pos, text);

        std::ofstream { "summary_deck.DATA" } << deck;
    };

    // Not evaluated without dissolved gas.
    BOOST_CHECK(! rgprs("region_solution_gas_no_disgas").has_value());

    WorkArea wa { "region_solution_gas_with_disgas" };
    wa.copyIn("summary_deck.DATA");
    insertBefore("WATER\n", "DISGAS\n");

    // Producing connections W_1:1,1,1 and W_2:2,1,1 in region 1.
    {
        const auto value = rgprs("region_solution_gas_with_disgas");
        BOOST_REQUIRE(value.has_value());
        BOOST_CHECK_CLOSE(*value, 100.4 + 200.4, 1.0e-5);
    }

    // W_1's efficiency factor applies as in RGPR.
    insertBefore("COMPLUMP\n", "WEFAC\n  'W_1' 0.5 /\n/\n\n");
    {
        const auto value = rgprs("region_solution_gas_with_disgas");
        BOOST_REQUIRE(value.has_value());
        BOOST_CHECK_CLOSE(*value, 0.5*100.4 + 200.4, 1.0e-5);
    }

    // Also when SUMMARY names the vector of a region set with a three
    // character name, which has no '_' before the name.  FIPABC is a copy
    // of FIPNUM.
    insertBefore("ROPT\n", "RGPRSABC\n  1 /\n");
    {
        const auto value = rgprs("region_solution_gas_with_disgas", "FIPABC");
        BOOST_REQUIRE(value.has_value());
        BOOST_CHECK_CLOSE(*value, 0.5*100.4 + 200.4, 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(region_set_name_with_minus)
{
    WorkArea wa { "region_set_name_with_minus" };
    wa.copyIn("summary_deck.DATA");
    {
        auto deck = std::string{};
        {
            std::ifstream is { "summary_deck.DATA" };
            deck.assign(std::istreambuf_iterator<char>{is}, {});
        }

        // FIP-A has the same regions as FIP_A.
        const auto pos = deck.find("COPY\n");
        BOOST_REQUIRE(pos != std::string::npos);
        deck.insert(pos, "FIP-A\n  500*1\n  500*2\n/\n\n");

        std::ofstream { "summary_deck.DATA" } << deck;
    }

    setup cfg { "region_set_name_with_minus" };

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};
    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

    const auto expect = st.get_region_var("FIP_A", "ROPT", 1);
    BOOST_REQUIRE_GT(expect, 0.0);
    BOOST_CHECK_CLOSE(st.get_region_var("FIP-A", "ROPT", 1), expect, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(region_production_udef_regset)
{
    setup cfg("region_vars_udef_regset");

    {
        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        auto st = SummaryState {
            TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};

        values.well_solution = &cfg.wells;
        values.wbp = &cfg.wbp;
        values.group_and_nwrk_solution = &cfg.grp_nwrk;

        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 2.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 0, /* isSubstep = */ true);

        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 5.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

        writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 10.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

        writer.write();
    }

    auto res = readsum(cfg.name);
    const auto* resp = res.get();

    BOOST_CHECK(!ecl_sum_has_general_var(resp, "ROPR__A:1"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "ROPR__A:2"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "ROPR__BC:1"));
    BOOST_CHECK(!ecl_sum_has_general_var(resp, "ROPR__BC:2"));
    BOOST_CHECK(!ecl_sum_has_general_var(resp, "ROPR__BC:3"));
    BOOST_CHECK( ecl_sum_has_general_var(resp, "ROPR__BC:4"));

    // All connections in top two layers => _A:2 = 0 at all times.
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROPR__A:2"), 0.0, 1e-5);

    // All connections in top two layers => _BC:1 = 0 at all times.
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROPR__BC:1"), 0.0, 1e-5);

    // All connections top two layers => _BC:4 = full rate at all times
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROPR__BC:4"),
                      100.1 + 200.1, 1e-5);
}

BOOST_AUTO_TEST_CASE(region_injection)
{
    setup cfg("region_injection");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK( ecl_sum_has_general_var( resp , "RWIR:1"));
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var( resp , 1 , "RWIR:1" ) ,
                      ecl_sum_get_general_var( resp , 1 , "CWIR:W_1:1,1,1") +
                      ecl_sum_get_general_var( resp , 1 , "CWIR:W_2:2,1,1") +
                      ecl_sum_get_general_var( resp , 1 , "CWIR:W_3:3,1,1"), 1e-5);

    BOOST_CHECK( ecl_sum_has_general_var( resp , "RGIT:1"));
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var( resp , 2 , "RGIT:1" ) ,
                      ecl_sum_get_general_var( resp , 2 , "CGIT:W_1:1,1,1") +
                      ecl_sum_get_general_var( resp , 2 , "CGIT:W_2:2,1,1") +
                      ecl_sum_get_general_var( resp , 2 , "CGIT:W_3:3,1,1"), 1e-5);
}

namespace {
    Opm::data::InterRegFlowMap::FlowRates ireg_flow_1_11()
    {
        using Component = Opm::data::InterRegFlowMap::Component;
        auto rates = Opm::data::InterRegFlowMap::FlowRates{};

        rates[Component::Oil] = 1.234f;
        rates[Component::Gas] = 23.45f;
        rates[Component::Water] = 0.543f;
        rates[Component::Disgas] = 20.45f;
        rates[Component::Vapoil] = 0.004f;

        return rates;
    }

    Opm::data::InterRegFlowMap::FlowRates ireg_flow_1_2()
    {
        using Component = Opm::data::InterRegFlowMap::Component;
        auto rates = Opm::data::InterRegFlowMap::FlowRates{};

        rates[Component::Oil] = 0.1234f;
        rates[Component::Gas] = -2.345f;
        rates[Component::Water] = 1.729f;
        rates[Component::Disgas] = -0.345f;
        rates[Component::Vapoil] = 0.0004f;

        return rates;
    }

    Opm::data::InterRegFlowMap::FlowRates ireg_flow_9_10()
    {
        using Component = Opm::data::InterRegFlowMap::Component;
        auto rates = Opm::data::InterRegFlowMap::FlowRates{};

        rates[Component::Oil] = -0.271828f;
        rates[Component::Gas] = 3.1415926f;
        rates[Component::Water] = 11.2233f;
        rates[Component::Disgas] = 3.0f;
        rates[Component::Vapoil] = 11.0f;

        return rates;
    }

    Opm::data::InterRegFlowMap::FlowRates ireg_flow_2_12()
    {
        using Component = Opm::data::InterRegFlowMap::Component;
        auto rates = Opm::data::InterRegFlowMap::FlowRates{};

        rates[Component::Oil] = 4.32f;
        rates[Component::Gas] = 10.98f;
        rates[Component::Water] = 54.321f;
        rates[Component::Disgas] = 7.65f;
        rates[Component::Vapoil] = 1.32f;

        return rates;
    }

    Opm::data::InterRegFlowMap::FlowRates ireg_flow_5_6()
    {
        using Component = Opm::data::InterRegFlowMap::Component;
        auto rates = Opm::data::InterRegFlowMap::FlowRates{};

        rates[Component::Oil] = 0.56f;
        rates[Component::Gas] = 6.5f;
        rates[Component::Water] = 0.065f;
        rates[Component::Disgas] = 5.6f;
        rates[Component::Vapoil] = 0.42f;

        return rates;
    }

    Opm::out::Summary::DynamicSimulatorState::InterRegFlowValues
    interRegionFlows()
    {
        auto values = Opm::out::Summary::
            DynamicSimulatorState::InterRegFlowValues{};

        for (const auto* regset : { "NUM", "ABC", }) {
            auto& ireg = values[fmt::format("FIP{}", regset)];

            ireg.addConnection(0, 10, ireg_flow_1_11());
            ireg.addConnection(0,  1, ireg_flow_1_2 ());
            ireg.addConnection(8,  9, ireg_flow_9_10());
            ireg.addConnection(1, 11, ireg_flow_2_12());
            ireg.addConnection(4,  5, ireg_flow_5_6 ());

            ireg.compress(20);
        }

        return values;
    }
}

BOOST_AUTO_TEST_CASE(inter_region_flows)
{
    auto cfg = setup{ "inter_region_flows" };

    {
        auto st = SummaryState {
            TimeService::now(),
            cfg.es.runspec().udqParams().undefinedValue()
        };

        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        const auto iregFlows = interRegionFlows();

        auto values = out::Summary::DynamicSimulatorState{};

        values.well_solution = &cfg.wells;
        values.wbp = &cfg.wbp;
        values.group_and_nwrk_solution = &cfg.grp_nwrk;

        values.interreg_flows = &iregFlows;

        for (auto i = 0; i < 3; ++i) {
            writer.eval(i, i*day, values, st);

            writer.add_timestep(st, i, i, /* isSubstep = */ false);
        }

        writer.write();
    }

    const auto res = readsum(cfg.name);
    const auto* resp = res.get();

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFT:1-11"),
                        "Summary data must have ROFT:1-11");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFT:1-11"), 0 * 86400.0f * 1.234f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROFT:1-11"), 1 * 86400.0f * 1.234f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "ROFT:1-11"), 2 * 86400.0f * 1.234f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFT:1-2"),
                        "Summary data must have ROFT:1-2");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFT:1-2"), 0 * 86400.0f * 0.1234f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROFT:1-2"), 1 * 86400.0f * 0.1234f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "ROFT:1-2"), 2 * 86400.0f * 0.1234f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFT:9-10"),
                        "Summary data must have ROFT:9-10");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFT:9-10"), 0 * 86400.0f * (-0.271828f), 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROFT:9-10"), 1 * 86400.0f * (-0.271828f), 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "ROFT:9-10"), 2 * 86400.0f * (-0.271828f), 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RWFR-:2-12"),
                        "Summary data must have RWFR-:2-12");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RWFR-:2-12"), 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RWFR-:2-12"), 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RWFR-:2-12"), 0.0f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RWFR+:2-12"),
                        "Summary data must have RWFR+:2-12");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RWFR+:2-12"), 54.321f * 86400.0, 5.0e-6f); // SM3/s -> SM3/d
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RWFR+:2-12"), 54.321f * 86400.0, 5.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RWFR+:2-12"), 54.321f * 86400.0, 5.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFTG:5-6"),
                        "Summary data must have RGFTG:5-6");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFTG:5-6"), 0 * 86400.0f * 0.9f, 5.0e-5f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RGFTG:5-6"), 1 * 86400.0f * 0.9f, 5.0e-5f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RGFTG:5-6"), 2 * 86400.0f * 0.9f, 5.0e-5f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFTG:1-20"),
                        "Summary data must have RGFTG:1-20");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFTG:1-20"), 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RGFTG:1-20"), 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RGFTG:1-20"), 0.0f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFTG:5-6"),
                        "Summary data must have ROFTG:5-6");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFTG:5-6"), 0 * 86400.0f * 0.42f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROFTG:5-6"), 1 * 86400.0f * 0.42f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "ROFTG:5-6"), 2 * 86400.0f * 0.42f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFTL:5-6"),
                        "Summary data must have RGFTL:5-6");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFTL:5-6"), 0 * 86400.0f * 5.6f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RGFTL:5-6"), 1 * 86400.0f * 5.6f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RGFTL:5-6"), 2 * 86400.0f * 5.6f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFTL:5-6"),
                        "Summary data must have ROFTL:5-6");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFTL:5-6"), 0 * 86400.0f * 0.14f, 1.0e-5f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROFTL:5-6"), 1 * 86400.0f * 0.14f, 1.0e-5f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "ROFTL:5-6"), 2 * 86400.0f * 0.14f, 1.0e-5f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFR:2-12"),
                        "Summary data must have RGFR:2-12");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFR:2-12"), 86400.0f * 10.98f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RGFR:2-12"), 86400.0f * 10.98f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RGFR:2-12"), 86400.0f * 10.98f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFR:9-10"),
                        "Summary data must have RGFR:9-10");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFR:9-10"), 86400.0f * 3.1415926f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RGFR:9-10"), 86400.0f * 3.1415926f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RGFR:9-10"), 86400.0f * 3.1415926f, 1.0e-6f);
}

BOOST_AUTO_TEST_CASE(inter_region_flow_unconnected_pair)
{
    WorkArea wa { "inter_region_flow_unconnected_pair" };
    wa.copyIn("summary_deck.DATA");
    {
        auto deck = std::string{};
        {
            std::ifstream is { "summary_deck.DATA" };
            deck.assign(std::istreambuf_iterator<char>{is}, {});
        }

        // Regions 1 and 3 share no connection in interRegionFlows().
        const auto keyword = std::string { "ROFT\n" };
        const auto pos = deck.find(keyword + " 1 11 /\n");
        BOOST_REQUIRE(pos != std::string::npos);
        deck.insert(pos + keyword.size(), " 1  3 /\n");

        std::ofstream { "summary_deck.DATA" } << deck;
    }

    setup cfg { "inter_region_flow_unconnected_pair" };

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    const auto iregFlows = interRegionFlows();

    auto values = out::Summary::DynamicSimulatorState{};
    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;
    values.interreg_flows = &iregFlows;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

    // Stored as zero: the restart file's net outflow needs every pair.
    const auto pair = EclIO::combineSummaryNumbers(1, 3);
    BOOST_REQUIRE(st.has_region_var("FIPNUM", "ROFT", pair));
    BOOST_CHECK_EQUAL(st.get_region_var("FIPNUM", "ROFT", pair), 0.0);
}

BOOST_AUTO_TEST_CASE(inter_region_flows_user_def_regset)
{
    auto cfg = setup{ "inter_region_flows" };

    {
        auto st = SummaryState {
            TimeService::now(),
            cfg.es.runspec().udqParams().undefinedValue()
        };

        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        const auto iregFlows = interRegionFlows();

        auto values = out::Summary::DynamicSimulatorState{};

        values.well_solution = &cfg.wells;
        values.wbp = &cfg.wbp;
        values.group_and_nwrk_solution = &cfg.grp_nwrk;

        values.interreg_flows = &iregFlows;

        for (auto i = 0; i < 3; ++i) {
            writer.eval(i, i*day, values, st);

            writer.add_timestep(st, i, i, /* isSubstep = */ false);
        }

        writer.write();
    }

    const auto res = readsum(cfg.name);
    const auto* resp = res.get();

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFT+ABC:1-2"),
                        "Summary data must have ROFT+ABC:1-2");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFT+ABC:1-2"), 0 * 86400.0f * 0.1234f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROFT+ABC:1-2"), 1 * 86400.0f * 0.1234f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "ROFT+ABC:1-2"), 2 * 86400.0f * 0.1234f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFT-ABC:1-2"),
                        "Summary data must have ROFT+ABC:1-2");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFT-ABC:1-2"), 0 * 86400.0f * 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "ROFT-ABC:1-2"), 1 * 86400.0f * 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "ROFT-ABC:1-2"), 2 * 86400.0f * 0.0f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFT+ABC:1-2"),
                        "Summary data must have RGFT+ABC:1-2");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFT+ABC:1-2"), 0 * 86400.0f * 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RGFT+ABC:1-2"), 1 * 86400.0f * 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RGFT+ABC:1-2"), 2 * 86400.0f * 0.0f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFT-ABC:1-2"),
                        "Summary data must have RGFT+ABC:1-2");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFT-ABC:1-2"), 0 * 86400.0f * (-2.345f), 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RGFT-ABC:1-2"), 1 * 86400.0f * (-2.345f), 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RGFT-ABC:1-2"), 2 * 86400.0f * (-2.345f), 1.0e-6f);

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RWFT+ABC:1-2"), 0 * 86400.0f * 1.729f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RWFT+ABC:1-2"), 1 * 86400.0f * 1.729f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RWFT+ABC:1-2"), 2 * 86400.0f * 1.729f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RWFT-ABC:1-2"),
                        "Summary data must have RWFT+ABC:1-2");

    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RWFT-ABC:1-2"), 0 * 86400.0f * 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 1, "RWFT-ABC:1-2"), 1 * 86400.0f * 0.0f, 1.0e-6f);
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 2, "RWFT-ABC:1-2"), 2 * 86400.0f * 0.0f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "ROFR_ABC:2-12"),
                        "Summary data must have ROFR_ABC:2-12");
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "ROFR_ABC:2-12"),
                      86400.0f * 4.32f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RGFR_ABC:2-12"),
                        "Summary data must have RGFR_ABC:2-12");
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RGFR_ABC:2-12"),
                      86400.0f * 10.98f, 1.0e-6f);

    BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, "RWFR_ABC:2-12"),
                        "Summary data must have RWFR_ABC:2-12");
    BOOST_CHECK_CLOSE(ecl_sum_get_general_var(resp, 0, "RWFR_ABC:2-12"),
                      86400.0f * 54.321f, 5.0e-6f);
}

BOOST_AUTO_TEST_CASE(BLOCK_VARIABLES)
{
    setup cfg { "block_quantities" };

    auto block_values = out::Summary::DynamicSimulatorState::BlockValues{};
    for (auto r = 1; r <= 10; ++r) {
        block_values.insert_or_assign(std::make_pair("BPR", (r - 1)*100 + 1), r*1.0*barsa());
    }

    block_values.insert_or_assign(std::make_pair("BSWAT", 1), 8.0);
    block_values.insert_or_assign(std::make_pair("BSGAS", 1), 9.0);
    block_values.insert_or_assign(std::make_pair("BOSAT", 1), 0.91);
    block_values.insert_or_assign(std::make_pair("BWKR",  2), 0.81);
    block_values.insert_or_assign(std::make_pair("BOKR",  2), 0.71);
    block_values.insert_or_assign(std::make_pair("BKRO",  2), 0.73);
    block_values.insert_or_assign(std::make_pair("BKROW", 3), 0.68);
    block_values.insert_or_assign(std::make_pair("BKROG", 4), 0.82);
    block_values.insert_or_assign(std::make_pair("BGKR",  2), 0.61);
    block_values.insert_or_assign(std::make_pair("BKRG",  2), 0.63);
    block_values.insert_or_assign(std::make_pair("BKRW",  2), 0.51);
    block_values.insert_or_assign(std::make_pair("BWPC", 11), 0.53*barsa());
    block_values.insert_or_assign(std::make_pair("BGPC", 11), 5.3*barsa());
    block_values.insert_or_assign(std::make_pair("BVWAT", 1), 4.1*cp());
    block_values.insert_or_assign(std::make_pair("BWVIS", 1), 4.3*cp());
    block_values.insert_or_assign(std::make_pair("BVGAS", 1), 0.031*cp());
    block_values.insert_or_assign(std::make_pair("BGVIS", 1), 0.037*cp());
    block_values.insert_or_assign(std::make_pair("BVOIL", 1), 31.0*cp());
    block_values.insert_or_assign(std::make_pair("BOVIS", 1), 33.0*cp());

    block_values.emplace(std::piecewise_construct, std::forward_as_tuple("BDENG", 1), std::forward_as_tuple(210.98*kg_pr_m3()));
    block_values.emplace(std::piecewise_construct, std::forward_as_tuple("BDENW", 1), std::forward_as_tuple(987.65*kg_pr_m3()));
    block_values.emplace(std::piecewise_construct, std::forward_as_tuple("BODEN", 1), std::forward_as_tuple(890.12*kg_pr_m3()));

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.block_values = &block_values;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 3, /* secs_elapsed = */ 3.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 3, /* ministep_id = */ 3, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 4, /* secs_elapsed = */ 4.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 4, /* ministep_id = */ 4, /* isSubstep = */ false);

    writer.write();

    auto res = readsum(cfg.name);
    const auto* resp = res.get();

    for (auto r = 1; r <= 10; ++r) {
        const auto bpr_key = fmt::format("BPR:1,1,{}", r);

        BOOST_CHECK_MESSAGE(ecl_sum_has_general_var(resp, bpr_key),
                            "Block Pressure Variable " << bpr_key
                            << " must exist in summary output");

        BOOST_CHECK_CLOSE(r * 1.0, ecl_sum_get_general_var(resp, 1, bpr_key), 1e-5);
    }

    // Cell (2,1,10) is not active
    BOOST_CHECK_MESSAGE(! ecl_sum_has_general_var(resp, "BPR:2,1,10"),
                        "Block Pressure Variable BPR:2,1,10 must NOT exist");

    BOOST_CHECK_CLOSE(8.0 , ecl_sum_get_general_var(resp, 1, "BSWAT:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(9.0 , ecl_sum_get_general_var(resp, 1, "BSGAS:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.91, ecl_sum_get_general_var(resp, 1, "BOSAT:1,1,1"), 1.0e-5);

    BOOST_CHECK_CLOSE(210.98, ecl_sum_get_general_var(resp, 1, "BDENG:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(987.65, ecl_sum_get_general_var(resp, 1, "BDENW:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(890.12, ecl_sum_get_general_var(resp, 1, "BODEN:1,1,1"), 1.0e-5);

    BOOST_CHECK_CLOSE(0.81, ecl_sum_get_general_var(resp, 1, "BWKR:2,1,1") , 1.0e-5);
    BOOST_CHECK_CLOSE(0.71, ecl_sum_get_general_var(resp, 1, "BOKR:2,1,1") , 1.0e-5);
    BOOST_CHECK_CLOSE(0.73, ecl_sum_get_general_var(resp, 1, "BKRO:2,1,1") , 1.0e-5);
    BOOST_CHECK_CLOSE(0.82, ecl_sum_get_general_var(resp, 1, "BKROG:4,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.68, ecl_sum_get_general_var(resp, 1, "BKROW:3,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.61, ecl_sum_get_general_var(resp, 1, "BGKR:2,1,1") , 1.0e-5);
    BOOST_CHECK_CLOSE(0.63, ecl_sum_get_general_var(resp, 1, "BKRG:2,1,1") , 1.0e-5);
    BOOST_CHECK_CLOSE(0.51, ecl_sum_get_general_var(resp, 1, "BKRW:2,1,1") , 1.0e-5);

    BOOST_CHECK_CLOSE(0.53, ecl_sum_get_general_var(resp, 1, "BWPC:1,2,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(5.3 , ecl_sum_get_general_var(resp, 1, "BGPC:1,2,1"), 1.0e-5);

    BOOST_CHECK_CLOSE(4.1  , ecl_sum_get_general_var(resp, 1, "BVWAT:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(4.3  , ecl_sum_get_general_var(resp, 1, "BWVIS:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.031, ecl_sum_get_general_var(resp, 1, "BVGAS:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(0.037, ecl_sum_get_general_var(resp, 1, "BGVIS:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(31.0 , ecl_sum_get_general_var(resp, 1, "BVOIL:1,1,1"), 1.0e-5);
    BOOST_CHECK_CLOSE(33.0 , ecl_sum_get_general_var(resp, 1, "BOVIS:1,1,1"), 1.0e-5);

    BOOST_CHECK_CLOSE(111.222, ecl_sum_get_well_connection_var(resp, 1, "W_1", "CTFAC", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(222.333, ecl_sum_get_well_connection_var(resp, 1, "W_2", "CTFAC", 2, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(333.444, ecl_sum_get_well_connection_var(resp, 1, "W_2", "CTFAC", 2, 1, 2), 1.0e-5);
    BOOST_CHECK_CLOSE(444.555, ecl_sum_get_well_connection_var(resp, 1, "W_3", "CTFAC", 3, 1, 1), 1.0e-5);

    BOOST_CHECK_CLOSE(111.222, ecl_sum_get_well_connection_var(resp, 3, "W_1", "CTFAC", 1, 1, 1), 1.0e-5);
    BOOST_CHECK_CLOSE(111.222, ecl_sum_get_well_connection_var(resp, 4, "W_1", "CTFAC", 1, 1, 1), 1.0e-5);
}

BOOST_AUTO_TEST_CASE(NODE_VARIABLES)
{
    setup cfg("test_summary_node");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK_CLOSE( 21.0 , ecl_sum_get_group_var( resp, 1, "PLAT-A", "GPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 33.44, ecl_sum_get_group_var( resp, 1, "G_1", "GPR" ), 1e-5 );
    BOOST_CHECK_CLOSE( 23.45, ecl_sum_get_group_var( resp, 1, "G_2", "GPR" ), 1e-5 );

    BOOST_CHECK_CLOSE( 21.0 , ecl_sum_get_group_var( resp, 1, "PLAT-A", "GPR2" ), 1e-5 );
    BOOST_CHECK_CLOSE( 33.45, ecl_sum_get_group_var( resp, 1, "G_1", "GPR2" ), 1e-5 );
    BOOST_CHECK_CLOSE( 23.46, ecl_sum_get_group_var( resp, 1, "G_2", "GPR2" ), 1e-5 );

    BOOST_CHECK_CLOSE( 12.44 , ecl_sum_get_group_var( resp, 1, "G_1", "GPRB" ), 1e-5 );
    BOOST_CHECK_CLOSE( 12.45, ecl_sum_get_group_var( resp, 1, "G_1", "GPRB2" ), 1e-5 );

    BOOST_CHECK_CLOSE( 123.456, ecl_sum_get_group_var( resp, 1, "G_1", "GOPRNB" ), 1e-5 );
    BOOST_CHECK_CLOSE( 23.456,  ecl_sum_get_group_var( resp, 1, "G_1", "GWPRNB" ), 1e-5 );
    BOOST_CHECK_CLOSE( 12345.6, ecl_sum_get_group_var( resp, 1, "G_1", "GGPRNB" ), 1e-5 );
    BOOST_CHECK_CLOSE( 146.912, ecl_sum_get_group_var( resp, 1, "G_1", "GLPRNB" ), 1e-5 );

    BOOST_CHECK_CLOSE( 123.457, ecl_sum_get_group_var( resp, 1, "G_1", "GOPRNB2" ), 1e-5 );
    BOOST_CHECK_CLOSE( 23.457,  ecl_sum_get_group_var( resp, 1, "G_1", "GWPRNB2" ), 1e-5 );
    BOOST_CHECK_CLOSE( 12345.7, ecl_sum_get_group_var( resp, 1, "G_1", "GGPRNB2" ), 1e-5 );
    BOOST_CHECK_CLOSE( 146.914, ecl_sum_get_group_var( resp, 1, "G_1", "GLPRNB2" ), 1e-5 );
}

/*
  The SummaryConfig.require3DField( ) implementation is slightly ugly:

  1. Which 3D fields are required is implicitly given by the
     implementation of the Summary() class here in opm-output.

  2. The implementation of the SummaryConfig.require3DField( ) is
     based on a hardcoded list in SummaryConfig.cpp - i.e. there is a
     inverse dependency between the opm-parser and opm-output modules.

  The test here just to ensure that *something* breaks if the
  opm-parser implementation is changed/removed.
*/

BOOST_AUTO_TEST_CASE(require3D)
{
    const setup cfg("XXXX");

    const auto& summaryConfig = cfg.config;

    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("PRESSURE"), R"(3D dynamic property "PRESSURE" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("SGAS"), R"(3D dynamic property "SGAS" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("SWAT"), R"(3D dynamic property "SWAT" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("WIP"), R"(3D dynamic property "WIP" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("GIP"), R"(3D dynamic property "GIP" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("OIP"), R"(3D dynamic property "OIP" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("OIPL"), R"(3D dynamic property "OIPL" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("OIPG"), R"(3D dynamic property "OIPG" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("GIPL"), R"(3D dynamic property "GIPL" MUST be required)");
    BOOST_CHECK_MESSAGE(summaryConfig.require3DField("GIPG"), R"(3D dynamic property "GIPG" MUST be required)");
}

BOOST_AUTO_TEST_CASE(MISC)
{
    setup cfg( "test_misc");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK_MESSAGE(ecl_sum_has_key(resp, "TCPU"), R"(Summary vector "TCPU" MUST exist)");
}

BOOST_AUTO_TEST_CASE(EXTRA)
{
    setup cfg( "test_extra");

    {
        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        auto st = SummaryState {
            TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};

        values.well_solution = &cfg.wells;

        {
            const auto single_values = out::Summary::
                DynamicSimulatorState::GlobalProcessParameters {
                std::pair { std::string { "TCPU" }, 0.0 },
            };

            values.single_values = &single_values;

            writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
            writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);
        }

        {
            const auto single_values = out::Summary::
                DynamicSimulatorState::GlobalProcessParameters {
                std::pair { std::string { "TCPU" }, 1.0 },
            };

            values.single_values = &single_values;

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
            writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);
        }

        {
            const auto single_values = out::Summary::
                DynamicSimulatorState::GlobalProcessParameters {
                std::pair { std::string { "TCPU" }, 2.0 },
            };

            values.single_values = &single_values;

            writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
            writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);
        }

        // Add a not-recognized key; that is OK.
        {
            const auto single_values = out::Summary::
                DynamicSimulatorState::GlobalProcessParameters {
                std::pair { std::string { "MISSING" }, 2.0 },
            };

            values.single_values = &single_values;

            BOOST_CHECK_NO_THROW(writer.eval(/* report_step = */ 3, /* secs_elapsed = */ 3.0*day, values, st));

            BOOST_CHECK_NO_THROW(writer.add_timestep(st, /* report_step = */ 3, /* ministep_id = */ 3, /* isSubstep = */ false));
        }

        values.single_values = nullptr;
        writer.eval(/* report_step = */ 4, /* secs_elapsed = */ 4.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

        writer.write();
    }

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    BOOST_CHECK_MESSAGE(ecl_sum_has_key(resp , "TCPU"), R"(Summary vector "TCPU" MUST exist)");

    BOOST_CHECK_CLOSE(1, ecl_sum_get_general_var(resp, 1, "TCPU"), 0.001);
    BOOST_CHECK_CLOSE(2, ecl_sum_get_general_var(resp, 2, "TCPU"), 0.001);

    // Not passed explicitly in timesteps 3 and 4 - the TCPU value will
    // therefore stay at the value assigned at step 2--it is a "state"
    // variable after all.
    BOOST_CHECK_CLOSE(2, ecl_sum_get_general_var(resp, 4, "TCPU"), 0.001);

    BOOST_CHECK_MESSAGE(ecl_sum_get_general_var(resp, 4, "FOPR") > 0.0,
                        R"(Summary vector "FOPR" must be positive)");
}

struct MessageBuffer
{
  std::stringstream str_;

  template <class T>
  void read( T& value )
  {
    str_.read( (char *) &value, sizeof(value) );
  }

  template <class T>
  void write( const T& value )
  {
    str_.write( (const char *) &value, sizeof(value) );
  }

  void write( const std::string& str)
  {
      int size = str.size();
      write(size);
      for (int k = 0; k < size; ++k) {
          write(str[k]);
      }
  }

  void read( std::string& str)
  {
      int size = 0;
      read(size);
      str.resize(size);
      for (int k = 0; k < size; ++k) {
          read(str[k]);
      }
  }

};

BOOST_AUTO_TEST_CASE(READ_WRITE_WELLDATA)
{
            Opm::data::Wells wellRates = result_wells();

            MessageBuffer buffer;
            wellRates.write(buffer);

            Opm::data::Wells wellRatesCopy;
            wellRatesCopy.read(buffer);

            BOOST_CHECK_CLOSE( wellRatesCopy.get( "W_1" , rt::tracer, "SEA") , wellRates.get( "W_1" , rt::tracer, "SEA"), 1e-16);

            BOOST_CHECK_CLOSE( wellRatesCopy.get( "W_1" , rt::wat) , wellRates.get( "W_1" , rt::wat), 1e-16);
            BOOST_CHECK_CLOSE( wellRatesCopy.get( "W_2" , 101 , rt::wat) , wellRates.get( "W_2" , 101 , rt::wat), 1e-16);

            const auto& seg = wellRatesCopy.at("W_1").segments.at(1);
            BOOST_CHECK_CLOSE(seg.rates.get(rt::wat),  123.45*sm3_pr_day(), 1.0e-10);
            BOOST_CHECK_CLOSE(seg.rates.get(rt::oil),  543.21*sm3_pr_day(), 1.0e-10);
            BOOST_CHECK_CLOSE(seg.rates.get(rt::gas), 1729.496*sm3_pr_day(), 1.0e-10);
            const auto pres_idx = Opm::data::SegmentPressures::Value::Pressure;
            BOOST_CHECK_CLOSE(seg.pressures[pres_idx], 314.159*unit::barsa, 1.0e-10);
            BOOST_CHECK_EQUAL(seg.segNumber, 1U);

            // No data for segment 10 of well W_2 (or no such segment).
            const auto& W2 = wellRatesCopy.at("W_2");
            BOOST_CHECK_THROW(static_cast<void>(W2.segments.at(10)), std::out_of_range);

            const auto& W6 = wellRatesCopy.at("W_6");
            const auto& curr = W6.current_control;
            BOOST_CHECK_MESSAGE(!curr.isProducer, "W_6 must be an injector");
            BOOST_CHECK_MESSAGE(curr.prod == ::Opm::Well::ProducerCMode::CMODE_UNDEFINED, "W_6 must have an undefined producer control");
            BOOST_CHECK_MESSAGE(curr.inj == ::Opm::Well::InjectorCMode::GRUP, "W_6 must be on GRUP control");

            BOOST_CHECK_MESSAGE(W2.dynamicStatus == ::Opm::Well::Status::OPEN,
                                "W_2 must be dynamically open (dynamicStatus == OPEN)");
}

// Well/group tree structure (SUMMARY_EFF_FAC.DATA):
//
//    W* are wells, G* are groups.
//
//                         +-------+
//                         | FIELD |
//                         +---+---+
//                             |
//                  +----------+-----------------+
//                  |                            |
//             +----+---+                   +----+---+
//             |    G   |                   |   G_4  |
//             +----+---+                   +----+---+
//                  |                            |
//         +--------+----------+          +------+-------+
//         |                   |          |              |
//    +----+---+          +----+---+  +---+----+    +----+---+
//    |   G_1  |          |   G_2  |  |   G_3  |    |   G_5  |
//    +----+---+          +----+---+  +---+----+    +--------+
//         |                   |          |
//    +----+---+          +----+---+  +---+----+
//    |   W_1  |          |   W_2  |  |   W_3  |
//    +----+---+          +----+---+  +--------+
//

BOOST_AUTO_TEST_CASE(efficiency_factor)
{
        // W_3 is a producer in SUMMARY_EFF_FAC.DATA
        setup cfg("test_efficiency_factor", "SUMMARY_EFF_FAC.DATA", false);

        auto writer = out::Summary {
            cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
        };

        auto st = SummaryState {
            TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};

        values.well_solution = &cfg.wells;
        values.wbp = &cfg.wbp;
        values.group_and_nwrk_solution = &cfg.grp_nwrk;

        writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

        writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

        writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
        writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

        writer.write();

        auto res = readsum( cfg.name );
        const auto* resp = res.get();

        /* No WEFAC assigned to W_1 */
        BOOST_CHECK_CLOSE(     123.4, ecl_sum_get_well_connection_var( resp, 1, "W_1", "CVPT", 1, 1, 1 ), 1e-5 );
        BOOST_CHECK_CLOSE( 2 * 123.4, ecl_sum_get_well_connection_var( resp, 2, "W_1", "CVPT", 1, 1, 1 ), 1e-5 );

        BOOST_CHECK_CLOSE( 100.2 / 100.1, ecl_sum_get_well_connection_var( resp, 1, "W_1", "CGOR", 1, 1, 1 ), 1e-5 );
        BOOST_CHECK_CLOSE( 100.2 / 100.1, ecl_sum_get_well_connection_var( resp, 2, "W_1", "CGOR", 1, 1,
 1 ), 1e-5 );

        BOOST_CHECK_CLOSE( 10.1, ecl_sum_get_well_var( resp, 1, "W_1", "WOPT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 2 * 10.1, ecl_sum_get_well_var( resp, 2, "W_1", "WOPT" ), 1e-5 );

        BOOST_CHECK_CLOSE( 1.0, ecl_sum_get_well_var( resp, 1, "W_1", "WEFF" ), 1.0e-5 );
        BOOST_CHECK_CLOSE( 1.0, ecl_sum_get_well_var( resp, 2, "W_1", "WEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 1.0, ecl_sum_get_well_var( resp, 1, "W_1", "WEFFG" ), 1.0e-5 );
        BOOST_CHECK_CLOSE( 1.0, ecl_sum_get_well_var( resp, 2, "W_1", "WEFFG" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 10.1, ecl_sum_get_well_var( resp, 1, "W_1", "WOPR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 10.1, ecl_sum_get_well_var( resp, 1, "W_1", "WOPT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 2 * 10.1, ecl_sum_get_well_var( resp, 2, "W_1", "WOPT" ), 1e-5 );

        BOOST_CHECK_CLOSE( -10.13, ecl_sum_get_group_var( resp, 1, "G_1", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.14, ecl_sum_get_group_var( resp, 1, "G_1", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.15, ecl_sum_get_group_var( resp, 1, "G_1", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0 , ecl_sum_get_group_var( resp, 1, "G_1", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0 , ecl_sum_get_group_var( resp, 1, "G_1", "GGPI" ), 1e-5 );

        BOOST_CHECK_CLOSE( -10.13, ecl_sum_get_group_var( resp, 2, "G_1", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.14, ecl_sum_get_group_var( resp, 2, "G_1", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.15, ecl_sum_get_group_var( resp, 2, "G_1", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0 , ecl_sum_get_group_var( resp, 2, "G_1", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0 , ecl_sum_get_group_var( resp, 2, "G_1", "GGPI" ), 1e-5 );

        BOOST_CHECK_CLOSE( 1.0, ecl_sum_get_group_var( resp, 1, "G_1", "GEFF" ), 1.0e-5 );
        BOOST_CHECK_CLOSE( 1.0, ecl_sum_get_group_var( resp, 2, "G_1", "GEFF" ), 1.0e-5 );

        /* WEFAC 0.2 assigned to W_2.
         * W_2 assigned to group G2. GEFAC G2 = 0.01 */
        BOOST_CHECK_CLOSE( 20.1, ecl_sum_get_well_var( resp, 1, "W_2", "WOPR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 20.1 * 0.2 * 0.01, ecl_sum_get_well_var( resp, 1, "W_2", "WOPT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 2 * 20.1 * 0.2 * 0.01, ecl_sum_get_well_var( resp, 2, "W_2", "WOPT" ), 1e-5 );
        BOOST_CHECK_CLOSE(  23.4,     ecl_sum_get_well_connection_var( resp, 1, "W_2", "CVPR", 2, 1, 1 ), 1e-5 );
        BOOST_CHECK_CLOSE( 234.5,     ecl_sum_get_well_connection_var( resp, 2, "W_2", "CVPR", 2, 1, 2 ), 1e-5 );

        BOOST_CHECK_CLOSE( 0.2, ecl_sum_get_well_var( resp, 1, "W_2", "WEFF" ), 1.0e-5 );
        BOOST_CHECK_CLOSE( 0.2, ecl_sum_get_well_var( resp, 2, "W_2", "WEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 0.2 * 0.01, ecl_sum_get_well_var( resp, 1, "W_2", "WEFFG" ), 1.0e-5 );
        BOOST_CHECK_CLOSE( 0.2 * 0.01, ecl_sum_get_well_var( resp, 2, "W_2", "WEFFG" ), 1.0e-5 );

        BOOST_CHECK_CLOSE(      23.4 * 0.2 * 0.01, ecl_sum_get_well_connection_var( resp, 1, "W_2", "CVPT", 2, 1, 1 ), 1e-5 );
        BOOST_CHECK_CLOSE( 2 * 234.5 * 0.2 * 0.01, ecl_sum_get_well_connection_var( resp, 2, "W_2", "CVPT", 2, 1, 2 ), 1e-5 );

        BOOST_CHECK_CLOSE( -20.13 * 0.2, ecl_sum_get_group_var( resp, 1, "G_2", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -20.14 * 0.2, ecl_sum_get_group_var( resp, 1, "G_2", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -20.15 * 0.2, ecl_sum_get_group_var( resp, 1, "G_2", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0       , ecl_sum_get_group_var( resp, 1, "G_2", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0       , ecl_sum_get_group_var( resp, 1, "G_2", "GGPI" ), 1e-5 );

        BOOST_CHECK_CLOSE(   0.0       , ecl_sum_get_group_var( resp, 1, "G_2", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0       , ecl_sum_get_group_var( resp, 1, "G_2", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.01      , ecl_sum_get_group_var( resp, 1, "G_2", "GEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( -10.13 - (20.13 * 0.2 * 0.01), ecl_sum_get_group_var( resp, 1, "G", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.14 - (20.14 * 0.2 * 0.01), ecl_sum_get_group_var( resp, 1, "G", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.15 - (20.15 * 0.2 * 0.01), ecl_sum_get_group_var( resp, 1, "G", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0                        , ecl_sum_get_group_var( resp, 1, "G", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0                        , ecl_sum_get_group_var( resp, 1, "G", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   1.0                        , ecl_sum_get_group_var( resp, 1, "G", "GEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( -20.13 * 0.2, ecl_sum_get_group_var( resp, 2, "G_2", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -20.14 * 0.2, ecl_sum_get_group_var( resp, 2, "G_2", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -20.15 * 0.2, ecl_sum_get_group_var( resp, 2, "G_2", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0       , ecl_sum_get_group_var( resp, 2, "G_2", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0       , ecl_sum_get_group_var( resp, 2, "G_2", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.01      , ecl_sum_get_group_var( resp, 2, "G_2", "GEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( -10.13 - (20.13 * 0.2 * 0.01), ecl_sum_get_group_var( resp, 2, "G", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.14 - (20.14 * 0.2 * 0.01), ecl_sum_get_group_var( resp, 2, "G", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( -10.15 - (20.15 * 0.2 * 0.01), ecl_sum_get_group_var( resp, 2, "G", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0                        , ecl_sum_get_group_var( resp, 2, "G", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   0.0                        , ecl_sum_get_group_var( resp, 2, "G", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(   1.0                        , ecl_sum_get_group_var( resp, 2, "G", "GEFF" ), 1.0e-5 );

        /* WEFAC 0.3 assigned to W_3.
         * W_3 assigned to group G3. GEFAC G_3 = 0.02
         * G_3 assigned to group G4. GEFAC G_4 = 0.03*/
        BOOST_CHECK_CLOSE( 300.2 / 300.1, ecl_sum_get_well_connection_var( resp, 1, "W_3", "CGOR", 3, 1, 1 ), 1e-5 );

        BOOST_CHECK_CLOSE( 300.2 / 300.1, ecl_sum_get_well_connection_var( resp, 2, "W_3", "CGOR", 3, 1, 1 ), 1e-5 );

        BOOST_CHECK_CLOSE( 0.3, ecl_sum_get_well_var( resp, 1, "W_3", "WEFF" ), 1.0e-5 );
        BOOST_CHECK_CLOSE( 0.3, ecl_sum_get_well_var( resp, 2, "W_3", "WEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 0.3 * 0.02 * 0.03, ecl_sum_get_well_var( resp, 1, "W_3", "WEFFG" ), 1.0e-5 );
        BOOST_CHECK_CLOSE( 0.3 * 0.02 * 0.04, ecl_sum_get_well_var( resp, 2, "W_3", "WEFFG" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 432.1 * 0.3 * 0.02 * 0.03,
                           ecl_sum_get_well_connection_var( resp, 1, "W_3", "CVPT", 3, 1, 1 ), 1e-5 );
        BOOST_CHECK_CLOSE( 432.1 * 0.3 * 0.02 * 0.03 +
                           432.1 * 0.3 * 0.02 * 0.04,
                           ecl_sum_get_well_connection_var( resp, 2, "W_3", "CVPT", 3, 1, 1 ), 1e-5 );

        BOOST_CHECK_CLOSE( 30.1, ecl_sum_get_well_var( resp, 1, "W_3", "WOIR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03, ecl_sum_get_well_var( resp, 1, "W_3", "WOIT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03 + 30.1 * 0.3 * 0.02 * 0.04, ecl_sum_get_well_var( resp, 2, "W_3", "WOIT" ), 1e-5 );

        BOOST_CHECK_CLOSE( 30.13 * 0.3, ecl_sum_get_group_var( resp, 1, "G_3", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.14 * 0.3, ecl_sum_get_group_var( resp, 1, "G_3", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.15 * 0.3, ecl_sum_get_group_var( resp, 1, "G_3", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0       , ecl_sum_get_group_var( resp, 1, "G_3", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0       , ecl_sum_get_group_var( resp, 1, "G_3", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.02      , ecl_sum_get_group_var( resp, 1, "G_3", "GEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 30.13 * 0.3 * 0.02, ecl_sum_get_group_var( resp, 1, "G_4", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.14 * 0.3 * 0.02, ecl_sum_get_group_var( resp, 1, "G_4", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.15 * 0.3 * 0.02, ecl_sum_get_group_var( resp, 1, "G_4", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0              , ecl_sum_get_group_var( resp, 1, "G_4", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0              , ecl_sum_get_group_var( resp, 1, "G_4", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.03             , ecl_sum_get_group_var( resp, 1, "G_4", "GEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 30.13 * 0.3, ecl_sum_get_group_var( resp, 2, "G_3", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.14 * 0.3, ecl_sum_get_group_var( resp, 2, "G_3", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.15 * 0.3, ecl_sum_get_group_var( resp, 2, "G_3", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0       , ecl_sum_get_group_var( resp, 2, "G_3", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0       , ecl_sum_get_group_var( resp, 2, "G_3", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.02      , ecl_sum_get_group_var( resp, 2, "G_3", "GEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( 30.13 * 0.3 * 0.02, ecl_sum_get_group_var( resp, 2, "G_4", "GWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.14 * 0.3 * 0.02, ecl_sum_get_group_var( resp, 2, "G_4", "GOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.15 * 0.3 * 0.02, ecl_sum_get_group_var( resp, 2, "G_4", "GGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0              , ecl_sum_get_group_var( resp, 2, "G_4", "GWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.0              , ecl_sum_get_group_var( resp, 2, "G_4", "GGPI" ), 1e-5 );
        BOOST_CHECK_CLOSE(  0.04             , ecl_sum_get_group_var( resp, 2, "G_4", "GEFF" ), 1.0e-5 );

        BOOST_CHECK_CLOSE( - 10.13
                           - (20.13 * 0.2 * 0.01)
                           + (30.13 * 0.3 * 0.02)*0.03, ecl_sum_get_field_var( resp, 1, "FWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( - 10.14
                           - (20.14 * 0.2 * 0.01)
                           + (30.14 * 0.3 * 0.02)*0.03, ecl_sum_get_field_var( resp, 1, "FOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( - 10.15
                           - (20.15 * 0.2 * 0.01)
                           + (30.15 * 0.3 * 0.02)*0.03, ecl_sum_get_field_var( resp, 1, "FGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 0.0                        , ecl_sum_get_field_var( resp, 1, "FWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE( 0.0                        , ecl_sum_get_field_var( resp, 1, "FGPI" ), 1e-5 );

        BOOST_CHECK_CLOSE( - 10.13
                           - (20.13 * 0.2 * 0.01)
                           + (30.13 * 0.3 * 0.02)*0.04, ecl_sum_get_field_var( resp, 2, "FWPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( - 10.14
                           - (20.14 * 0.2 * 0.01)
                           + (30.14 * 0.3 * 0.02)*0.04, ecl_sum_get_field_var( resp, 2, "FOPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( - 10.15
                           - (20.15 * 0.2 * 0.01)
                           + (30.15 * 0.3 * 0.02)*0.04, ecl_sum_get_field_var( resp, 2, "FGPP" ), 1e-5 );
        BOOST_CHECK_CLOSE( 0.0                        , ecl_sum_get_field_var( resp, 2, "FWPI" ), 1e-5 );
        BOOST_CHECK_CLOSE( 0.0                        , ecl_sum_get_field_var( resp, 2, "FGPI" ), 1e-5 );

        /* WEFAC 0.2 assigned to W_2.
         * W_2 assigned to group G2. GEFAC G2 = 0.01 */
        BOOST_CHECK_CLOSE( 20.1 * 0.2, ecl_sum_get_group_var( resp, 1, "G_2", "GOPR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 20.1 * 0.2 * 0.01, ecl_sum_get_group_var( resp, 1, "G_2", "GOPT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 2 * 20.1 * 0.2 * 0.01, ecl_sum_get_group_var( resp, 2, "G_2", "GOPT" ), 1e-5 );

        /* WEFAC 0.3 assigned to W_3.
         * W_3 assigned to group G3. GEFAC G_3 = 0.02
         * G_3 assigned to group G4. GEFAC G_4 = 0.03*/
        BOOST_CHECK_CLOSE( 30.1 * 0.3, ecl_sum_get_group_var( resp, 1, "G_3", "GOIR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03, ecl_sum_get_group_var( resp, 1, "G_3", "GOIT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03 + 30.1 * 0.3 * 0.02 * 0.04, ecl_sum_get_group_var( resp, 2, "G_3", "GOIT" ), 1e-5 );

        /* WEFAC 0.3 assigned to W_3.
         * W_3 assigned to group G3. GEFAC G_3 = 0.02
         * G_3 assigned to group G4. GEFAC G_4 = 0.03
         * The rate for a group is calculated including WEFAC and GEFAC for subgroups */
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02, ecl_sum_get_group_var( resp, 1, "G_4", "GOIR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03, ecl_sum_get_group_var( resp, 1, "G_4", "GOIT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03 + 30.1 * 0.3 * 0.02 * 0.04, ecl_sum_get_group_var( resp, 2, "G_4", "GOIT" ), 1e-5 );

        BOOST_CHECK_CLOSE( 10.1 + 20.1 * 0.2 * 0.01, ecl_sum_get_field_var( resp, 1, "FOPR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 10.1 + 20.1 * 0.2 * 0.01, ecl_sum_get_field_var( resp, 1, "FOPT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 2 * (10.1 + 20.1 * 0.2 * 0.01), ecl_sum_get_field_var( resp, 2, "FOPT" ), 1e-5 );

        BOOST_CHECK_CLOSE(100.1 + (200.1 * 0.2 * 0.01) + (300.1 * 0.3 * 0.02 * 0.03),
                          ecl_sum_get_general_var(resp, 1, "ROPT_ABC:1"), 1e-5);

        BOOST_CHECK_CLOSE(2 * (100.1 + (200.1 * 0.2 * 0.01)) + (300.1 * 0.3 * 0.02 * (0.03 + 0.04)),
                          ecl_sum_get_general_var(resp, 2, "ROPT_ABC:1"), 1e-5);

        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03, ecl_sum_get_field_var( resp, 1, "FOIR" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03, ecl_sum_get_field_var( resp, 1, "FOIT" ), 1e-5 );
        BOOST_CHECK_CLOSE( 30.1 * 0.3 * 0.02 * 0.03 + 30.1 * 0.3 * 0.02 * 0.04, ecl_sum_get_field_var( resp, 2, "FOIT" ), 1e-5 );

        BOOST_CHECK_CLOSE( 200.1 * 0.2 * 0.01
                           + 300.1 * 0.3 * 0.02 * 0.03,
                           ecl_sum_get_general_var( resp , 1 , "ROPR:1" ) , 1e-5);

        BOOST_CHECK_CLOSE( 100.1, ecl_sum_get_general_var( resp , 1 , "ROPR:2" ) , 1e-5);

        BOOST_CHECK_CLOSE( 300 * 0.2 * 0.01, ecl_sum_get_general_var( resp , 1 , "RWIR:1" ) , 1e-5);

        BOOST_CHECK_CLOSE( 200.1, ecl_sum_get_well_connection_var( resp, 1, "W_2", "COPR", 2, 1, 1 ), 1e-5 );
        BOOST_CHECK_CLOSE( 200.1 * 0.2 * 0.01, ecl_sum_get_well_connection_var( resp, 1, "W_2", "COPT", 2, 1, 1 ), 1e-5 );
}

BOOST_AUTO_TEST_CASE(Test_SummaryState)
{
    Opm::SummaryState st(TimeService::now(), 0.0);
    st.update("WWCT:OP_2", 100);
    BOOST_CHECK_CLOSE(st.get("WWCT:OP_2"), 100, 1e-5);
    BOOST_CHECK_THROW(st.get("NO_SUCH_KEY"), std::out_of_range);
    BOOST_CHECK(st.has("WWCT:OP_2"));
    BOOST_CHECK(!st.has("NO_SUCH_KEY"));
    BOOST_CHECK_EQUAL(st.get("WWCT:OP_99", -1), -1);

    st.update_well_var("OP1", "WWCT", 0.75);
    st.update_well_var("OP2", "WWCT", 0.75);
    st.update_well_var("OP3", "WOPT", 0.75);
    st.update_well_var("OP3", "WGPR", 0.75);
    BOOST_CHECK( st.has_well_var("OP1", "WWCT"));
    BOOST_CHECK_EQUAL( st.get_well_var("OP1", "WWCT"), 0.75);
    BOOST_CHECK_EQUAL( st.get_well_var("OP1", "WWCT"), st.get("WWCT:OP1"));
    const auto& wopr_wells = st.wells("WOPR");
    BOOST_CHECK_EQUAL( wopr_wells.size() , 0U);

    BOOST_CHECK_EQUAL( st.get_well_var("OP99", "WWCT", 0.50), 0.50);
    BOOST_CHECK( st.has_well_var("WWCT") );
    BOOST_CHECK( !st.has_well_var("NO_SUCH_VARIABLE") );

    const auto& wwct_wells = st.wells("WWCT");
    BOOST_CHECK_EQUAL( wwct_wells.size(), 2U);

    st.update_group_var("G1", "GWCT", 0.25);
    st.update_group_var("G2", "GWCT", 0.25);
    st.update_group_var("G3", "GOPT", 0.25);
    BOOST_CHECK( st.has_group_var("G1", "GWCT"));
    BOOST_CHECK_EQUAL( st.get_group_var("G1", "GWCT"), 0.25);
    BOOST_CHECK_EQUAL( st.get_group_var("G1", "GWCT"), st.get("GWCT:G1"));
    BOOST_CHECK_EQUAL( st.get_group_var("G99", "GWCT", 1.00), 1.00);
    BOOST_CHECK( !st.has_group_var("NO_SUCH_VARIABLE"));
    BOOST_CHECK( st.has_group_var("GWCT"));
    const auto& gopr_groups = st.groups("GOPR");
    BOOST_CHECK_EQUAL( gopr_groups.size() , 0U);

    const auto& gwct_groups = st.groups("GWCT");
    BOOST_CHECK_EQUAL( gwct_groups.size(), 2U);
    BOOST_CHECK_EQUAL(std::ranges::count(gwct_groups, "G1"), 1U);
    BOOST_CHECK_EQUAL(std::ranges::count(gwct_groups, "G2"), 1U);
    const auto& all_groups = st.groups();
    BOOST_CHECK_EQUAL( all_groups.size(), 3U);
    BOOST_CHECK_EQUAL(std::ranges::count(all_groups, "G1"), 1U);
    BOOST_CHECK_EQUAL(std::ranges::count(all_groups, "G2"), 1U);
    BOOST_CHECK_EQUAL(std::ranges::count(all_groups, "G3"), 1U);

    const auto& all_wells = st.wells();
    BOOST_CHECK_EQUAL( all_wells.size(), 3U);
    BOOST_CHECK_EQUAL(std::ranges::count(all_wells, "OP1"), 1U);
    BOOST_CHECK_EQUAL(std::ranges::count(all_wells, "OP2"), 1U);
    BOOST_CHECK_EQUAL(std::ranges::count(all_wells, "OP3"), 1U);

    // The well 'OP_2' which was indirectly added with the
    // st.update("WWCT:OP_2", 100) call is *not* counted as a well!
    BOOST_CHECK_EQUAL(st.num_wells(), 3U);


    BOOST_CHECK( st.erase("WWCT:OP2") );
    BOOST_CHECK( !st.has("WWCT:OP2") );
    BOOST_CHECK( !st.erase("WWCT:OP2") );

    BOOST_CHECK( st.erase_well_var("OP1", "WWCT") );
    BOOST_CHECK( !st.has_well_var("OP1", "WWCT"));
    BOOST_CHECK( !st.has("WWCT:OP1") );

    BOOST_CHECK( st.erase_group_var("G1", "GWCT") );
    BOOST_CHECK( !st.has_group_var("G1", "GWCT"));
    BOOST_CHECK( !st.has("GWCT:G1") );

    BOOST_CHECK(!st.has_conn_var("OP2", "COPR", 100));
    st.update_conn_var("OP2", "COPR", 100, 123);
    BOOST_CHECK(st.has_conn_var("OP2", "COPR", 100));
    BOOST_CHECK_EQUAL(st.get_conn_var("OP2", "COPR", 100), 123);
    BOOST_CHECK_EQUAL(st.get_conn_var("OP2", "COPR", 101, 99), 99);
}

// -------------------------------------------------------------------------
// LGR well evaluator tests
// -------------------------------------------------------------------------

namespace {

// Minimal deck: 3x1x1 global grid, two CARFINs (LGR1 at col 1, LGR2 at col 3),
// producer PROD placed via WELSPECL in LGR2, injector INJ in LGR1.
// Requests both W* and LW* vectors so values can be compared.
const std::string lgr_well_deck = R"(
RUNSPEC
TITLE
   LGR_SUMMARY_PR3_TEST
DIMENS
   3 1 1 /
TABDIMS
/
EQLDIMS
/
OIL
GAS
WATER
DISGAS
FIELD
START
   1 'JAN' 2015 /
WELLDIMS
   2 1 1 2 /
UNIFOUT
GRID
CARFIN
'LGR1'  1  1  1  1  1  1  3  3  1 /
ENDFIN
CARFIN
'LGR2'  3  3  1  1  1  1  3  3  1 /
ENDFIN
DX
   3*2333 /
DY
   3*3500 /
DZ
   3*50 /
TOPS
   3*8325 /
PORO
   3*0.3 /
PERMX
   3*500 /
PERMY
   3*250 /
PERMZ
   3*200 /
PROPS
PVTW
   4017.55 1.038 3.22E-6 0.318 0.0 /
ROCK
   14.7 3E-6 /
SWOF
   0.12 0.0   1.0  0.0
   1.0  1.0   0.0  0.0 /
PVDO
   400  1.0627  1.180
   800  1.0483  1.181 /
PVDG
   400  5.9e-3  0.013
   800  2.95e-3 0.014 /
DENSITY
   53.0  64.79  0.0702 /
SOLUTION
EQUIL
   8400.0  4800.0  8450.0  0.0  8335.0  0.0 /
SUMMARY
WOPR
   'PROD'
/
WBHP
   'PROD'
/
LWOPR
   'LGR2'  'PROD' /
/
LWBHP
   'LGR2'  'PROD' /
/
SCHEDULE
WELSPECL
   'PROD'  'G1'  'LGR2'  3  3  8400  'OIL' /
/
COMPDATL
   'PROD'  'LGR2'  3  3  1  1  'OPEN'  1*  1*  0.5 /
/
WCONPROD
   'PROD'  'OPEN'  'ORAT'  20000  4*  1000 /
/
TSTEP
   1 /
)";

} // anonymous namespace

BOOST_AUTO_TEST_CASE(LGR_well_factory_dispatch)
{
    // Verify that the Factory routes LW* nodes to LgrWellValue (not unknownParameter).
    // We confirm this indirectly: after eval(), the LW* key must be present in
    // SummaryState with the same value as the equivalent W* key.
    WorkArea ta { "lgr_summary_pr3" };

    const auto deck     = Parser{}.parseString(lgr_well_deck);
    const auto es       = EclipseState{ deck };
    const auto& grid    = es.getInputGrid();
    const auto  sched   = Schedule{ deck, es, std::make_shared<Python>() };
    auto        config  = SummaryConfig{ deck, sched, es.fieldProps(), es.aquifer() };

    // Build minimal well solution: PROD produces 100 STB/day oil at 5000 psia.
    auto wells = data::Wells{};
    {
        auto& prod = wells["PROD"];
        prod.rates.set(rt::oil,   100.0 * unit::stb / unit::day);
        prod.rates.set(rt::gas,   0.0);
        prod.rates.set(rt::wat,   0.0);
        prod.bhp = 5000.0 * unit::psia;
        prod.thp = 0.0;
    }

    auto wbp      = data::WellBlockAveragePressures{};
    auto grp_nwrk = data::GroupAndNetworkValues{};

    auto writer = out::Summary { config, es, grid, sched, "LGR_PR3_CASE" };
    auto st     = SummaryState { TimeService::now(),
                                 es.runspec().udqParams().undefinedValue() };

    auto values                   = out::Summary::DynamicSimulatorState{};
    values.well_solution          = &wells;
    values.wbp                    = &wbp;
    values.group_and_nwrk_solution = &grp_nwrk;

    writer.eval(1, 1.0 * day, values, st);

    // LW* key must be populated — non-zero means LgrWellValue ran (not unknownParameter).
    BOOST_CHECK(st.has_well_var("PROD", "LWOPR"));
    BOOST_CHECK(st.has_well_var("PROD", "LWBHP"));

    // LW* value must equal the corresponding W* value for the same well.
    BOOST_CHECK_CLOSE(st.get_well_var("PROD", "LWOPR"),
                      st.get_well_var("PROD", "WOPR"), 1e-5);
    BOOST_CHECK_CLOSE(st.get_well_var("PROD", "LWBHP"),
                      st.get_well_var("PROD", "WBHP"), 1e-5);
}

BOOST_AUTO_TEST_CASE(LGR_well_wrong_lgr_produces_no_value)
{
    // Verify that an LW* node with the wrong LGR name produces no output.
    // PROD is in LGR2; requesting LWOPR for 'LGR1' must yield nothing.
    const std::string wrong_lgr_deck = R"(
RUNSPEC
TITLE
   LGR_SUMMARY_WRONG_LGR
DIMENS
   3 1 1 /
TABDIMS
/
EQLDIMS
/
OIL
GAS
WATER
DISGAS
FIELD
START
   1 'JAN' 2015 /
WELLDIMS
   2 1 1 2 /
UNIFOUT
GRID
CARFIN
'LGR1'  1  1  1  1  1  1  3  3  1 /
ENDFIN
CARFIN
'LGR2'  3  3  1  1  1  1  3  3  1 /
ENDFIN
DX
   3*2333 /
DY
   3*3500 /
DZ
   3*50 /
TOPS
   3*8325 /
PORO
   3*0.3 /
PERMX
   3*500 /
PERMY
   3*250 /
PERMZ
   3*200 /
PROPS
PVTW
   4017.55 1.038 3.22E-6 0.318 0.0 /
ROCK
   14.7 3E-6 /
SWOF
   0.12 0.0   1.0  0.0
   1.0  1.0   0.0  0.0 /
PVDO
   400  1.0627  1.180
   800  1.0483  1.181 /
PVDG
   400  5.9e-3  0.013
   800  2.95e-3 0.014 /
DENSITY
   53.0  64.79  0.0702 /
SOLUTION
EQUIL
   8400.0  4800.0  8450.0  0.0  8335.0  0.0 /
SUMMARY
-- PROD is in LGR2; request for LGR1 must produce no value.
LWOPR
   'LGR1'  'PROD' /
/
SCHEDULE
WELSPECL
   'PROD'  'G1'  'LGR2'  3  3  8400  'OIL' /
/
COMPDATL
   'PROD'  'LGR2'  3  3  1  1  'OPEN'  1*  1*  0.5 /
/
WCONPROD
   'PROD'  'OPEN'  'ORAT'  20000  4*  1000 /
/
TSTEP
   1 /
)";

    WorkArea ta { "lgr_summary_wrong_lgr" };

    const auto deck     = Parser{}.parseString(wrong_lgr_deck);
    const auto es       = EclipseState{ deck };
    const auto& grid    = es.getInputGrid();
    const auto  sched   = Schedule{ deck, es, std::make_shared<Python>() };
    auto        config  = SummaryConfig{ deck, sched, es.fieldProps(), es.aquifer() };

    auto wells = data::Wells{};
    {
        auto& prod = wells["PROD"];
        prod.rates.set(rt::oil, 100.0 * unit::stb / unit::day);
        prod.bhp = 5000.0 * unit::psia;
    }

    auto wbp      = data::WellBlockAveragePressures{};
    auto grp_nwrk = data::GroupAndNetworkValues{};

    auto writer = out::Summary { config, es, grid, sched, "LGR_PR3_WRONG" };
    auto st     = SummaryState { TimeService::now(),
                                 es.runspec().udqParams().undefinedValue() };

    auto values                    = out::Summary::DynamicSimulatorState{};
    values.well_solution           = &wells;
    values.wbp                     = &wbp;
    values.group_and_nwrk_solution = &grp_nwrk;

    writer.eval(1, 1.0 * day, values, st);

    // LWOPR for wrong LGR must not appear as a non-zero well var.
    // If the key is present it should be 0.0 (no evaluation ran).
    if (st.has_well_var("PROD", "LWOPR")) {
        BOOST_CHECK_EQUAL(st.get_well_var("PROD", "LWOPR"), 0.0);
    }
}

BOOST_AUTO_TEST_CASE(LGR_connection_factory_dispatch)
{
    // Verify that the Factory routes LC* nodes to LgrConnectionValue
    // (not unknownParameter / not generic FunctionRelation).  We confirm
    // this indirectly: after eval(), each LC* key must be present in
    // SummaryState with the value that we attached to the matching LGR
    // connection via data::Connection::{lgr_grid,index}, for every
    // per-connection evaluator.
    const std::string lgr_conn_deck = R"(
RUNSPEC
TITLE
   LGR_CONNECTION_SUMMARY
DIMENS
   3 1 1 /
TABDIMS
/
EQLDIMS
/
OIL
GAS
WATER
DISGAS
FIELD
START
   1 'JAN' 2015 /
WELLDIMS
   2 1 1 2 /
UNIFOUT
GRID
CARFIN
'LGR1'  1  1  1  1  1  1  3  3  1 /
ENDFIN
CARFIN
'LGR2'  3  3  1  1  1  1  3  3  1 /
ENDFIN
DX
   3*2333 /
DY
   3*3500 /
DZ
   3*50 /
TOPS
   3*8325 /
PORO
   3*0.3 /
PERMX
   3*500 /
PERMY
   3*250 /
PERMZ
   3*200 /
PROPS
PVTW
   4017.55 1.038 3.22E-6 0.318 0.0 /
ROCK
   14.7 3E-6 /
SWOF
   0.12 0.0   1.0  0.0
   1.0  1.0   0.0  0.0 /
PVDO
   400  1.0627  1.180
   800  1.0483  1.181 /
PVDG
   400  5.9e-3  0.013
   800  2.95e-3 0.014 /
DENSITY
   53.0  64.79  0.0702 /
SOLUTION
EQUIL
   8400.0  4800.0  8450.0  0.0  8335.0  0.0 /
SUMMARY
LCOPR
   'LGR2'  'PROD'  3 3 1 /
/
LCPR
   'LGR2'  'PROD'  3 3 1 /
/
LCVPR
   'LGR2'  'PROD'  3 3 1 /
/
LCTFAC
   'LGR2'  'PROD'  3 3 1 /
/
LCDFAC
   'LGR2'  'PROD'  3 3 1 /
/
LCPI
   'LGR2'  'PROD'  3 3 1 /
/
LCFRAREA
   'LGR1'  'INJ'  3 3 1 /
/
LCINJFVR
   'LGR1'  'INJ'  3 3 1 /
/
LCFRPMAX
   'LGR1'  'INJ'  3 3 1 /
/
SCHEDULE
WELSPECL
   'PROD'  'G1'  'LGR2'  3  3  8400  'OIL' /
   'INJ'   'G1'  'LGR1'  3  3  8400  'WATER' /
/
COMPDATL
   'PROD'  'LGR2'  3  3  1  1  'OPEN'  1*  1*  0.5 /
   'INJ'   'LGR1'  3  3  1  1  'OPEN'  1*  1*  0.5 /
/
WCONPROD
   'PROD'  'OPEN'  'ORAT'  20000  4*  1000 /
/
WCONINJE
   'INJ'  'WATER'  'OPEN'  'RATE'  1000 /
/
TSTEP
   1 /
)";

    WorkArea ta { "lgr_connection_summary" };

    const auto deck    = Parser{}.parseString(lgr_conn_deck);
    const auto es      = EclipseState{ deck };
    const auto& grid   = es.getInputGrid();
    const auto  sched  = Schedule{ deck, es, std::make_shared<Python>() };

    // SummaryConfig's default constructor uses a global-only CellIndexMapper
    // — that leaves LCOPR's node.number == default_number.  Provide an
    // LGR-aware mapper so the (LGR, I, J, K) record resolves to a real
    // (grid-local linearised Cartesian + 1) NUMS key.
    auto lgrMapper = [&grid](const std::string& gridID) -> GridDims {
        if (gridID.empty()) {
            return GridDims{ grid.getNX(), grid.getNY(), grid.getNZ() };
        }
        const auto& lgr = grid.getLGRCell(gridID);
        return GridDims{ lgr.getNX(), lgr.getNY(), lgr.getNZ() };
    };

    auto parseCtx = ParseContext{};
    auto errors   = ErrorGuard{};
    auto config = SummaryConfig{
        deck, sched, es.fieldProps(), es.aquifer(),
        parseCtx, errors, lgrMapper
    };

    // LGR id: declaration order + 1 (0 reserved for GLOBAL).
    const int lgr_id = static_cast<int>(grid.get_lgr_cell_index("LGR2")) + 1;

    // Grid-local linearised Cartesian cell index, 0-based.
    // LGR2 is 3x3x1 and the connection is at (3,3,1) → (i,j,k) = (2,2,0).
    const std::size_t gridLocalCellIndex = grid.getLGRCell("LGR2").getGlobalIndex(2, 2, 0);

    // INJ's connection is at (3,3,1) of LGR1: the same grid-local index in
    // another LGR, so only the (lgr_grid, index) pair tells them apart.
    const int lgr1_id = static_cast<int>(grid.get_lgr_cell_index("LGR1")) + 1;
    BOOST_REQUIRE_EQUAL(grid.getLGRCell("LGR1").getGlobalIndex(2, 2, 0), gridLocalCellIndex);

    // Build connection-level result for PROD's single LGR connection.
    const double conn_oil_rate = 100.0 * unit::stb / unit::day;

    auto wells = data::Wells{};
    {
        auto& prod = wells["PROD"];
        prod.rates.set(rt::oil, conn_oil_rate);
        prod.rates.set(rt::gas, 0.0);
        prod.rates.set(rt::wat, 0.0);
        prod.bhp = 5000.0 * unit::psia;
        prod.thp = 0.0;

        // Same grid-local index in LGR1, listed first: a match on the
        // index alone would pick this connection.
        auto decoy = data::Connection{};
        decoy.index    = gridLocalCellIndex;
        decoy.lgr_grid = lgr1_id;
        decoy.rates.set(rt::oil, 1.0 * unit::stb / unit::day);
        decoy.pressure = 1000.0 * unit::psia;
        prod.connections.push_back(std::move(decoy));

        auto conn = data::Connection{};
        conn.index    = gridLocalCellIndex;
        conn.lgr_grid = lgr_id;
        conn.rates.set(rt::oil, conn_oil_rate);
        conn.rates.set(rt::gas, 0.0);
        conn.rates.set(rt::wat, 0.0);
        conn.rates.set(rt::productivity_index_oil, 3.5e-10);
        conn.pressure       = 5000.0 * unit::psia;
        conn.reservoir_rate = 42.0 * unit::stb / unit::day;
        conn.trans_factor   = 1.5e-12;
        conn.d_factor       = 2.5e-5;
        prod.connections.push_back(std::move(conn));
    }
    {
        auto& inj = wells["INJ"];
        inj.current_control.isProducer = false;
        inj.bhp = 6000.0 * unit::psia;

        auto conn = data::Connection{};
        conn.index    = gridLocalCellIndex;
        conn.lgr_grid = lgr1_id;
        conn.fracture.area   = 12.5;
        conn.filtrate.rate   = 2.5e-4;
        conn.fract.numCells  = 1;
        conn.fract.press.max = 7000.0 * unit::psia;
        inj.connections.push_back(std::move(conn));
    }

    auto wbp      = data::WellBlockAveragePressures{};
    auto grp_nwrk = data::GroupAndNetworkValues{};

    auto writer = out::Summary { config, es, grid, sched, "LGR_CONNECTION_CASE" };
    auto st     = SummaryState { TimeService::now(),
                                 es.runspec().udqParams().undefinedValue() };

    auto values                    = out::Summary::DynamicSimulatorState{};
    values.well_solution           = &wells;
    values.wbp                     = &wbp;
    values.group_and_nwrk_solution = &grp_nwrk;

    writer.eval(1, 1.0 * day, values, st);

    // LC* key must be populated — non-zero means LgrConnectionValue ran
    // (and matched on (lgr_grid, index) instead of falling through to 0).
    // Producer convention: rate is stored as negative; unit system is FIELD,
    // so the rate is reported in STB/day (= 100).
    const std::size_t conn_number = gridLocalCellIndex + 1; // node.number is 1-based
    BOOST_CHECK(st.has_conn_var("PROD", "LCOPR", conn_number));
    BOOST_CHECK_CLOSE(st.get_conn_var("PROD", "LCOPR", conn_number),
                      -100.0, 1e-5);

    // The other per-connection evaluators, read back in SI.
    const auto& usys = es.getUnits();
    const auto siValue = [&usys, &st, conn_number](const std::string& wellName,
                                                   const std::string& keyword,
                                                   const UnitSystem::measure m)
    {
        BOOST_REQUIRE(st.has_conn_var(wellName, keyword, conn_number));
        return usys.to_si(m, st.get_conn_var(wellName, keyword, conn_number));
    };

    using M = UnitSystem::measure;
    BOOST_CHECK_CLOSE(siValue("PROD", "LCPR", M::pressure), 5000.0 * unit::psia, 1e-5);
    BOOST_CHECK_CLOSE(siValue("PROD", "LCVPR", M::rate), -42.0 * unit::stb / unit::day, 1e-5);
    BOOST_CHECK_CLOSE(siValue("PROD", "LCTFAC", M::transmissibility), 1.5e-12, 1e-5);
    BOOST_CHECK_CLOSE(siValue("PROD", "LCDFAC", M::dfactor), 2.5e-5, 1e-5);
    BOOST_CHECK_CLOSE(siValue("PROD", "LCPI", M::liquid_productivity_index), 3.5e-10, 1e-5);
    BOOST_CHECK_CLOSE(siValue("INJ", "LCFRAREA", M::area), 12.5, 1e-5);
    BOOST_CHECK_CLOSE(siValue("INJ", "LCINJFVR", M::geometric_volume_rate), 2.5e-4, 1e-5);
    BOOST_CHECK_CLOSE(siValue("INJ", "LCFRPMAX", M::pressure), 7000.0 * unit::psia, 1e-5);
}

BOOST_AUTO_TEST_CASE(LGR_block_factory_dispatch)
{
    // Verify four things at once for LB* block-summary vectors:
    //   (1) the Factory routes LB* nodes to LgrBlockValue (not unknownParameter,
    //       not falling through to global isBlockValue and being rejected on the
    //       global cellActive check);
    //   (2) values are picked up from DynamicSimulatorState::lgr_block_values
    //       under the (keyword, grid level, level-local Cartesian index) key;
    //   (3) two LB* nodes in *different* LGRs that share the same keyword and
    //       the same level-local Cartesian index do NOT collide in SummaryState
    //       (each LGR's value lands in its own unique_key, disambiguated by
    //       SummaryNode::display_name returning the LGR name for Block nodes);
    //   (4) the SMSPEC names the cell of each LGR block and connection vector
    //       inside its local grid (NUMLX/NUMLY/NUMLZ), so ESmry gives every
    //       vector its own key.
    const std::string lgr_block_deck = R"(
RUNSPEC
TITLE
   LGR_BLOCK_FACTORY_DISPATCH
DIMENS
   3 1 1 /
TABDIMS
/
EQLDIMS
/
OIL
GAS
WATER
DISGAS
FIELD
START
   1 'JAN' 2015 /
WELLDIMS
   1 1 1 1 /
UNIFOUT
GRID
CARFIN
'LGR1'  1  1  1  1  1  1  3  3  1 /
ENDFIN
CARFIN
'LGR2'  3  3  1  1  1  1  3  3  1 /
ENDFIN
DX
   3*2333 /
DY
   3*3500 /
DZ
   3*50 /
TOPS
   3*8325 /
PORO
   3*0.3 /
PERMX
   3*500 /
PERMY
   3*250 /
PERMZ
   3*200 /
PROPS
PVTW
   4017.55 1.038 3.22E-6 0.318 0.0 /
ROCK
   14.7 3E-6 /
SWOF
   0.12 0.0   1.0  0.0
   1.0  1.0   0.0  0.0 /
PVDO
   400  1.0627  1.180
   800  1.0483  1.181 /
PVDG
   400  5.9e-3  0.013
   800  2.95e-3 0.014 /
DENSITY
   53.0  64.79  0.0702 /
SOLUTION
EQUIL
   8400.0  4800.0  8450.0  0.0  8335.0  0.0 /
SUMMARY
LBPR
   'LGR1'  3 3 1 /
   'LGR2'  3 3 1 /
   'LGR1'  2 3 1 /
/
LCPR
   'LGR2'  'PROD'  1 1 1 /
/
SCHEDULE
WELSPECL
   'PROD'  'G1'  'LGR2'  1  1  8400  'OIL' /
/
COMPDATL
   'PROD'  'LGR2'  1  1  1  1  'OPEN'  1*  1*  0.5 /
/
WCONPROD
   'PROD'  'OPEN'  'ORAT'  20000  4*  1000 /
/
TSTEP
   1 /
)";

    WorkArea ta { "lgr_block_factory_dispatch" };

    const auto deck   = Parser{}.parseString(lgr_block_deck);
    const auto es     = EclipseState{ deck };
    const auto& grid  = es.getInputGrid();
    const auto  sched = Schedule{ deck, es, std::make_shared<Python>() };

    // LGR-aware mapper so the (LGR, I, J, K) records resolve to a
    // level-local linearised Cartesian + 1 NUMS key.
    auto lgrMapper = [&grid](const std::string& gridID) -> GridDims {
        if (gridID.empty()) {
            return GridDims{ grid.getNX(), grid.getNY(), grid.getNZ() };
        }
        const auto& lgr = grid.getLGRCell(gridID);
        return GridDims{ lgr.getNX(), lgr.getNY(), lgr.getNZ() };
    };

    auto parseCtx = ParseContext{};
    auto errors   = ErrorGuard{};
    auto config = SummaryConfig{
        deck, sched, es.fieldProps(), es.aquifer(),
        parseCtx, errors, lgrMapper
    };

    // Both LGRs are 3x3x1 with the LBPR record at (3,3,1) -> (i,j,k) = (2,2,0)
    // -> the SAME level-local linearised Cartesian index for both.  This is
    // the scenario the SummaryNode::display_name LGR disambiguator exists to
    // handle (two unique_keys, not one shared key that overwrites).
    const std::size_t levelLocalCellIndex =
        grid.getLGRCell("LGR1").getGlobalIndex(2, 2, 0);
    BOOST_REQUIRE_EQUAL(levelLocalCellIndex,
                        grid.getLGRCell("LGR2").getGlobalIndex(2, 2, 0));

    const int level_lgr1 = static_cast<int>(grid.get_lgr_cell_index("LGR1")) + 1;
    const int level_lgr2 = static_cast<int>(grid.get_lgr_cell_index("LGR2")) + 1;
    BOOST_REQUIRE_NE(level_lgr1, level_lgr2);

    // Fabricate distinct pressures for each LGR cell, supplied in SI so the
    // evaluator's from_si on the BPR unit (Pressure) converts to PSIA under
    // the deck's FIELD unit system.
    const double pSI_lgr1 = 100.0 * unit::psia;
    const double pSI_lgr2 = 250.0 * unit::psia;

    auto lgr_blocks = out::Summary::DynamicSimulatorState::LgrBlockValues{};
    lgr_blocks[std::make_tuple(std::string{"LBPR"}, level_lgr1,
                               static_cast<int>(levelLocalCellIndex))] = pSI_lgr1;
    lgr_blocks[std::make_tuple(std::string{"LBPR"}, level_lgr2,
                               static_cast<int>(levelLocalCellIndex))] = pSI_lgr2;

    auto wbp      = data::WellBlockAveragePressures{};
    auto grp_nwrk = data::GroupAndNetworkValues{};
    auto wells    = data::Wells{};

    auto writer = out::Summary { config, es, grid, sched, "LGR_BLOCK_DISPATCH" };
    auto st     = SummaryState { TimeService::now(),
                                 es.runspec().udqParams().undefinedValue() };

    auto values                    = out::Summary::DynamicSimulatorState{};
    values.well_solution           = &wells;
    values.wbp                     = &wbp;
    values.group_and_nwrk_solution = &grp_nwrk;
    values.lgr_block_values        = &lgr_blocks;

    writer.eval(1, 1.0 * day, values, st);

    // Two SummaryState keys, one per LGR, both populated.  unique_key for a
    // Block+lgr node is "KEYWORD:LGRNAME:number" (level-local Cartesian + 1).
    const std::size_t node_number = levelLocalCellIndex + 1;
    const auto key_lgr1 = "LBPR:LGR1:" + std::to_string(node_number);
    const auto key_lgr2 = "LBPR:LGR2:" + std::to_string(node_number);

    BOOST_REQUIRE_NE(key_lgr1, key_lgr2);  // disambiguation is real, not a coincidence
    BOOST_CHECK(st.has(key_lgr1));
    BOOST_CHECK(st.has(key_lgr2));
    BOOST_CHECK_CLOSE(st.get(key_lgr1), 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get(key_lgr2), 250.0, 1e-5);

    // Global B* path is untouched when lgr_block_values is empty/absent:
    // a parallel run with a global BPR keyword and no lgr_block_values
    // population must still see the global BlockValues map (asserted
    // indirectly by the +/- zero changes to the global block path here:
    // no global B* requested in this deck, no global block_values supplied,
    // and the eval above completes without throwing).

    // (4) SMSPEC cell of each LGR block and connection vector, one-based.
    // I, J and K of (2,3,1) differ, so a swapped axis changes the key.
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);
    writer.write();

    const auto smry = readsum("LGR_BLOCK_DISPATCH");
    BOOST_CHECK(smry->hasKey("LBPR:LGR1:3,3,1"));
    BOOST_CHECK(smry->hasKey("LBPR:LGR2:3,3,1"));
    BOOST_CHECK(smry->hasKey("LBPR:LGR1:2,3,1"));
    BOOST_CHECK(smry->hasKey("LCPR:LGR2:PROD:1,1,1"));
    BOOST_CHECK(! smry->hasKey("LBPR:LGR1:0,0,0"));
}

BOOST_AUTO_TEST_SUITE_END() // Summary

// ####################################################################

namespace {
    Opm::SummaryState calculateRestartVectors(const setup& config)
    {
        // Intentional copy.
        auto smcfg = config.config;

        ::Opm::out::Summary smry {
            smcfg, config.es, config.grid,
            config.schedule, "Ignore.This"
        };

        auto st = SummaryState {
            TimeService::now(), config.es.runspec().udqParams().undefinedValue()
        };

        auto values = out::Summary::DynamicSimulatorState{};

        values.well_solution = &config.wells;
        values.wbp = &config.wbp;
        values.group_and_nwrk_solution = &config.grp_nwrk;

        smry.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
        smry.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
        smry.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);

        return st;
    }

    auto calculateRestartVectors()
        -> decltype(calculateRestartVectors({"test.Restart"}))
    {
        return calculateRestartVectors({"test.Restart"});
    }

    auto calculateRestartVectorsEffFac()
        -> decltype(calculateRestartVectors({"test.Restart.EffFac",
                                             "SUMMARY_EFF_FAC.DATA", false}))
    {
        // W_3 is a producer in SUMMARY_EFF_FAC.DATA
        const auto w3_injector = false;

        return calculateRestartVectors({
            "test.Restart.EffFac", "SUMMARY_EFF_FAC.DATA", w3_injector
        });
    }

    auto calculateRestartVectorsSegment()
        -> decltype(calculateRestartVectors({"test.Restart.Segment",
                                             "SOFR_TEST.DATA"}))
    {
        return calculateRestartVectors({
            "test.Restart.Segment", "SOFR_TEST.DATA"
        });
    }

    std::vector<std::string> restartVectors()
    {
        return {
            "WPR", "OPR", "GPR", "VPR",
            "WPT", "OPT", "GPT", "VPT",
            "WIR", "GIR", "WIT", "GIT",
            "GOR", "WCT",
        };
    }

    std::vector<std::string> activeWells()
    {
        return { "W_1", "W_2", "W_3" };
    }

    std::vector<std::string> activeGroups()
    {
        return { "G_1", "G_2" };
    }

    std::vector<std::string> activeGroupsEffFac()
    {
        return { "G_1", "G", "G_2", "G_3", "G_4", "G_5" };
    }
} // Anonymous namespace

// ====================================================================

BOOST_AUTO_TEST_SUITE(Restart)

BOOST_AUTO_TEST_CASE(Well_Vectors_Present)
{
    const auto rstrt = calculateRestartVectors();

    for (const auto& vector : restartVectors()) {
        for (const auto& w : activeWells()) {
            BOOST_CHECK( rstrt.has("W" + vector + ':' + w));
            BOOST_CHECK(!rstrt.has("W" + vector));
        }
    }

    for (const auto& w : activeWells()) {
        BOOST_CHECK( rstrt.has("WBHP:" + w));
        BOOST_CHECK(!rstrt.has("WBHP"));
    }
}

// --------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(Well_Vectors_Correct)
{
    const auto rstrt = calculateRestartVectors();

    // W_1 (Producer)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("WWPR:W_1"), 10.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPR:W_1"), 10.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPR:W_1"), 10.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPR:W_1"), 10.6 + 10.7 + 10.8, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("WWPT:W_1"), 2 * 1.0 * 10.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPT:W_1"), 2 * 1.0 * 10.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPT:W_1"), 2 * 1.0 * 10.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPT:W_1"), 2 * 1.0 * (10.6 + 10.7 + 10.8), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("WWIR:W_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIR:W_1"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("WWIT:W_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIT:W_1"), 0.0, 1.0e-10);

        // BHP
        BOOST_CHECK_CLOSE(rstrt.get("WBHP:W_1"), 0.1, 1.0e-10);  // Bars

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("WWCT:W_1"), 10.0 / (10.0 + 10.1), 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("WGOR:W_1"), 10.2 / 10.1, 1.0e-10);
    }

    // W_2 (Producer)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("WWPR:W_2"), 20.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPR:W_2"), 20.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPR:W_2"), 20.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPR:W_2"), 20.6 + 20.7 + 20.8, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("WWPT:W_2"), 2 * 1.0 * 20.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPT:W_2"), 2 * 1.0 * 20.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPT:W_2"), 2 * 1.0 * 20.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPT:W_2"), 2 * 1.0 * (20.6 + 20.7 + 20.8), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("WWIR:W_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIR:W_2"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("WWIT:W_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIT:W_2"), 0.0, 1.0e-10);

        // BHP
        BOOST_CHECK_CLOSE(rstrt.get("WBHP:W_2"), 1.1, 1.0e-10);  // Bars

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("WWCT:W_2"), 20.0 / (20.0 + 20.1), 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("WGOR:W_2"), 20.2 / 20.1, 1.0e-10);
    }

    // W_3 (Injector)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("WWPR:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPR:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPR:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPR:W_3"), 0.0, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("WWPT:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPT:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPT:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPT:W_3"), 0.0, 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("WWIR:W_3"), 30.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIR:W_3"), 30.2, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("WWIT:W_3"), 2 * 1.0 * 30.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIT:W_3"), 2 * 1.0 * 30.2, 1.0e-10);

        // BHP
        BOOST_CHECK_CLOSE(rstrt.get("WBHP:W_3"), 2.1, 1.0e-10);  // Bars

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("WWCT:W_3"), 0.0, 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("WGOR:W_3"), 0.0, 1.0e-10);
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(Group_Vectors_Present)
{
    const auto& rstrt = calculateRestartVectors();

    for (const auto& vector : restartVectors()) {
        for (const auto& g : activeGroups()) {
            BOOST_CHECK( rstrt.has("G" + vector + ':' + g));
            BOOST_CHECK(!rstrt.has("G" + vector));
        }
    }
}

// --------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(Group_Vectors_Correct)
{
    const auto rstrt = calculateRestartVectors();

    // G_1 (Producer, W_1 + W_2)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("GWPR:G_1"), 10.0 + 20.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPR:G_1"), 10.1 + 20.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPR:G_1"), 10.2 + 20.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPR:G_1"),
                          (10.6 + 10.7 + 10.8) +
                          (20.6 + 20.7 + 20.8), 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("GWPT:G_1"), 2 * 1.0 * (10.0 + 20.0), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPT:G_1"), 2 * 1.0 * (10.1 + 20.1), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPT:G_1"), 2 * 1.0 * (10.2 + 20.2), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPT:G_1"),
                          2 * 1.0 *
                          ((10.6 + 10.7 + 10.8) +
                           (20.6 + 20.7 + 20.8)), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("GWIR:G_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIR:G_1"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("GWIT:G_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIT:G_1"), 0.0, 1.0e-10);

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("GWCT:G_1"),
                          (10.0 + 20.0) / ((10.0 + 10.1) + (20.0 + 20.1)), 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("GGOR:G_1"),
                          (10.2 + 20.2) / (10.1 + 20.1), 1.0e-10);
    }

    // G_2 (Injector, W_3)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("GWPR:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPR:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPR:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPR:G_2"), 0.0, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("GWPT:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPT:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPT:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPT:G_2"), 0.0, 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("GWIR:G_2"), 30.0 + 60.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIR:G_2"), 30.2 + 60.2, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("GWIT:G_2"), 2 * 1.0 * (30.0 + 60.0), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIT:G_2"), 2 * 1.0 * (30.2 + 60.2), 1.0e-10);

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("GWCT:G_2"), 0.0, 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("GGOR:G_2"), 0.0, 1.0e-10);
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(Field_Vectors_Present)
{
    const auto& rstrt = calculateRestartVectors();

    for (const auto& vector : restartVectors()) {
        BOOST_CHECK( rstrt.has("F" + vector));
        BOOST_CHECK(!rstrt.has("F" + vector + ":FIELD"));
    }
}

// --------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(Field_Vectors_Correct)
{
    const auto rstrt = calculateRestartVectors();

    // Production rates (F = G_1 = W_1 + W_2)
    BOOST_CHECK_CLOSE(rstrt.get("FWPR"), 10.0 + 20.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FOPR"), 10.1 + 20.1, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FGPR"), 10.2 + 20.2, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FVPR"),
                      (10.6 + 10.7 + 10.8) +
                      (20.6 + 20.7 + 20.8), 1.0e-10);

    // Production cumulative totals (F = G_1 = W_1 + W_2)
    BOOST_CHECK_CLOSE(rstrt.get("FWPT"), 2 * 1.0 * (10.0 + 20.0), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FOPT"), 2 * 1.0 * (10.1 + 20.1), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FGPT"), 2 * 1.0 * (10.2 + 20.2), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FVPT"),
                      2 * 1.0 *
                      ((10.6 + 10.7 + 10.8) +
                       (20.6 + 20.7 + 20.8)), 1.0e-10);

    // Injection rates (F = G_2 = W_3)
    BOOST_CHECK_CLOSE(rstrt.get("FWIR"), (30.0 + 60.0), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FGIR"), (30.2 + 60.2), 1.0e-10);

    // Injection totals (F = G_2 = W_3)
    BOOST_CHECK_CLOSE(rstrt.get("FWIT"), 2 * 1.0 * (30.0 + 60.0), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FGIT"), 2 * 1.0 * (30.2 + 60.2), 1.0e-10);

    // Water cut (F = G_1 = W_1 + W_2)
    BOOST_CHECK_CLOSE(rstrt.get("FWCT"),
                      (10.0 + 20.0) / ((10.0 + 10.1) + (20.0 + 20.1)), 1.0e-10);

    // Producing gas/oil ratio (F = G_1 = W_1 + W_2)
    BOOST_CHECK_CLOSE(rstrt.get("FGOR"),
                      (10.2 + 20.2) / (10.1 + 20.1), 1.0e-10);
}

BOOST_AUTO_TEST_SUITE_END() // Restart

// ####################################################################

BOOST_AUTO_TEST_SUITE(Restart_EffFac)

BOOST_AUTO_TEST_CASE(Well_Vectors_Correct)
{
    const auto rstrt = calculateRestartVectorsEffFac();

    // W_1 (Producer, efficiency factor = 1--no difference)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("WWPR:W_1"), 10.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPR:W_1"), 10.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPR:W_1"), 10.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPR:W_1"), 10.6 + 10.7 + 10.8, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("WWPT:W_1"), 2 * 1.0 * 10.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPT:W_1"), 2 * 1.0 * 10.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPT:W_1"), 2 * 1.0 * 10.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPT:W_1"), 2 * 1.0 * (10.6 + 10.7 + 10.8), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("WWIR:W_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIR:W_1"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("WWIT:W_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIT:W_1"), 0.0, 1.0e-10);

        // BHP
        BOOST_CHECK_CLOSE(rstrt.get("WBHP:W_1"), 0.1, 1.0e-10);  // Bars

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("WWCT:W_1"), 10.0 / (10.0 + 10.1), 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("WGOR:W_1"), 10.2 / 10.1, 1.0e-10);
    }

    // W_2 (Producer, efficiency factor = 0.2)
    {
        const auto wefac = 0.2;
        const auto gefac = 0.01;

        // Production rates (unaffected by WEFAC)
        BOOST_CHECK_CLOSE(rstrt.get("WWPR:W_2"), 20.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPR:W_2"), 20.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPR:W_2"), 20.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPR:W_2"), (20.6 + 20.7 + 20.8), 1.0e-10);

        // Production cumulative totals (affected by WEFAC and containing GEFAC)
        BOOST_CHECK_CLOSE(rstrt.get("WWPT:W_2"), 2 * 1.0 * wefac * gefac * 20.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPT:W_2"), 2 * 1.0 * wefac * gefac * 20.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPT:W_2"), 2 * 1.0 * wefac * gefac * 20.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPT:W_2"), 2 * 1.0 * wefac * gefac * (20.6 + 20.7 + 20.8), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("WWIR:W_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIR:W_2"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("WWIT:W_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIT:W_2"), 0.0, 1.0e-10);

        // BHP
        BOOST_CHECK_CLOSE(rstrt.get("WBHP:W_2"), 1.1, 1.0e-10);  // Bars

        // Water cut (unaffected by WEFAC)
        BOOST_CHECK_CLOSE(rstrt.get("WWCT:W_2"), 20.0 / (20.0 + 20.1), 1.0e-10);

        // Producing gas/oil ratio (unaffected by WEFAC)
        BOOST_CHECK_CLOSE(rstrt.get("WGOR:W_2"), 20.2 / 20.1, 1.0e-10);
    }

    // W_3 (Injector, efficiency factor = 0.3)
    {
        const auto wefac = 0.3;
        const auto gefac = 0.02; // G_3

        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("WWPR:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPR:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPR:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPR:W_3"), 0.0, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("WWPT:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WOPT:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGPT:W_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WVPT:W_3"), 0.0, 1.0e-10);

        // Injection rates (unaffected by WEFAC)
        BOOST_CHECK_CLOSE(rstrt.get("WWIR:W_3"), 30.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("WGIR:W_3"), 30.2, 1.0e-10);

        // Injection totals (affected by WEFAC and containing GEFAC)
        //    GEFAC(G_4) = 0.03 at sim_step = 1
        //    GEFAC(G_4) = 0.04 at sim_step = 2
        BOOST_CHECK_CLOSE(rstrt.get("WWIT:W_3"),
                          30.0 * wefac * gefac *
                          ((1.0 * 0.03) + (1.0 * 0.04)), 1.0e-10);

        BOOST_CHECK_CLOSE(rstrt.get("WGIT:W_3"),
                          30.2 * wefac * gefac *
                          ((1.0 * 0.03) + (1.0 * 0.04)), 1.0e-10);

        // BHP
        BOOST_CHECK_CLOSE(rstrt.get("WBHP:W_3"), 2.1, 1.0e-10);  // Bars

        // Water cut (zero for injectors)
        BOOST_CHECK_CLOSE(rstrt.get("WWCT:W_3"), 0.0, 1.0e-10);

        // Producing gas/oil ratio (zero for injectors)
        BOOST_CHECK_CLOSE(rstrt.get("WGOR:W_3"), 0.0, 1.0e-10);
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(Group_Vectors_Present)
{
    const auto& rstrt = calculateRestartVectorsEffFac();

    for (const auto& vector : restartVectors()) {
        for (const auto& g : activeGroupsEffFac()) {
            BOOST_CHECK( rstrt.has("G" + vector + ':' + g));
            BOOST_CHECK(!rstrt.has("G" + vector));
        }
    }
}

// --------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(Group_Vectors_Correct)
{
    const auto rstrt = calculateRestartVectorsEffFac();

    // G_1 (Producer, W_1, GEFAC = 1--no change)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("GWPR:G_1"), 10.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPR:G_1"), 10.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPR:G_1"), 10.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPR:G_1"), (10.6 + 10.7 + 10.8), 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("GWPT:G_1"), 2 * 1.0 * 10.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPT:G_1"), 2 * 1.0 * 10.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPT:G_1"), 2 * 1.0 * 10.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPT:G_1"),
                          2 * 1.0 * (10.6 + 10.7 + 10.8), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("GWIR:G_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIR:G_1"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("GWIT:G_1"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIT:G_1"), 0.0, 1.0e-10);

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("GWCT:G_1"),
                          10.0 / (10.0 + 10.1), 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("GGOR:G_1"),
                          10.2 / 10.1, 1.0e-10);
    }

    // G_2 (Producer, W_2, GEFAC = 0.01)
    {
        const auto wefac = 0.2;
        const auto gefac = 0.01;

        // Production rates (affected by WEFAC)
        BOOST_CHECK_CLOSE(rstrt.get("GWPR:G_2"), wefac * 20.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPR:G_2"), wefac * 20.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPR:G_2"), wefac * 20.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPR:G_2"), wefac * (20.6 + 20.7 + 20.8), 1.0e-10);

        // Production cumulative totals (affected by both WEFAC and GEFAC)
        BOOST_CHECK_CLOSE(rstrt.get("GWPT:G_2"), 2 * 1.0 * gefac * wefac * 20.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPT:G_2"), 2 * 1.0 * gefac * wefac * 20.1, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPT:G_2"), 2 * 1.0 * gefac * wefac * 20.2, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPT:G_2"), 2 * 1.0 * gefac * wefac * (20.6 + 20.7 + 20.8), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("GWIR:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIR:G_2"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("GWIT:G_2"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIT:G_2"), 0.0, 1.0e-10);

        // Water cut (unaffected by WEFAC or GEFAC since G_2 = W_2)
        BOOST_CHECK_CLOSE(rstrt.get("GWCT:G_2"), 20.0 / (20.0 + 20.1), 1.0e-10);

        // Producing gas/oil ratio (unaffected by WEFAC or GEFAC since G_2 = W_2)
        BOOST_CHECK_CLOSE(rstrt.get("GGOR:G_2"), 20.2 / 20.1, 1.0e-10);
    }

    // G (Producer, G_1 + G_2)
    {
        const auto gwefac = 0.01 * 0.2;

        BOOST_CHECK_CLOSE(rstrt.get("GWPR:G"), 10.0 + (gwefac * 20.0), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPR:G"), 10.1 + (gwefac * 20.1), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPR:G"), 10.2 + (gwefac * 20.2), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPR:G"),
                                    (10.6 + 10.7 + 10.8) +
                          (gwefac * (20.6 + 20.7 + 20.8)), 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("GWPT:G"),
                          2 * 1.0 * (10.0 + (gwefac * 20.0)), 1.0e-10);

        BOOST_CHECK_CLOSE(rstrt.get("GOPT:G"),
                          2 * 1.0 * (10.1 + (gwefac * 20.1)), 1.0e-10);

        BOOST_CHECK_CLOSE(rstrt.get("GGPT:G"),
                          2 * 1.0 * (10.2 + (gwefac * 20.2)), 1.0e-10);

        BOOST_CHECK_CLOSE(rstrt.get("GVPT:G"),
                          2 * 1.0 *
                         (          (10.6 + 10.7 + 10.8) +
                          (gwefac * (20.6 + 20.7 + 20.8))), 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("GWIR:G"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIR:G"), 0.0, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("GWIT:G"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIT:G"), 0.0, 1.0e-10);

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("GWCT:G"),
                          (10.0 +        (gwefac *  20.0)) /
                          (10.0 + 10.1 + (gwefac * (20.0 + 20.1))), 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("GGOR:G"),
                          (10.2 + (gwefac * 20.2)) /
                          (10.1 + (gwefac * 20.1)), 1.0e-10);
    }

    // G_3 (Injector, W_3)
    {
        const auto wefac   = 0.3;
        const auto gefac_3 = 0.02;

        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("GWPR:G_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPR:G_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPR:G_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPR:G_3"), 0.0, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("GWPT:G_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPT:G_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPT:G_3"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPT:G_3"), 0.0, 1.0e-10);

        // Injection rates
        BOOST_CHECK_CLOSE(rstrt.get("GWIR:G_3"), wefac * 30.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIR:G_3"), wefac * 30.2, 1.0e-10);

        // Injection totals
        BOOST_CHECK_CLOSE(rstrt.get("GWIT:G_3"),
                          30.0 * gefac_3 * wefac *
                          ((1.0 * 0.03) + (1.0 * 0.04)), 1.0e-10);

        BOOST_CHECK_CLOSE(rstrt.get("GGIT:G_3"),
                          30.2 * gefac_3 * wefac *
                          ((1.0 * 0.03) + (1.0 * 0.04)), 1.0e-10);

        // Water cut (zero for injectors)
        BOOST_CHECK_CLOSE(rstrt.get("GWCT:G_3"), 0.0, 1.0e-10);

        // Producing gas/oil ratio (zero for injectors)
        BOOST_CHECK_CLOSE(rstrt.get("GGOR:G_3"), 0.0, 1.0e-10);
    }

    // G_4 (Injector, G_3, GEFAC = 0.03 and 0.04)
    {
        // Production rates
        BOOST_CHECK_CLOSE(rstrt.get("GWPR:G_4"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPR:G_4"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPR:G_4"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPR:G_4"), 0.0, 1.0e-10);

        // Production cumulative totals
        BOOST_CHECK_CLOSE(rstrt.get("GWPT:G_4"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GOPT:G_4"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGPT:G_4"), 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GVPT:G_4"), 0.0, 1.0e-10);

        // Injection rates (at sim_step = 2)
        BOOST_CHECK_CLOSE(rstrt.get("GWIR:G_4"), 0.02 * 0.3 * 30.0, 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get("GGIR:G_4"), 0.02 * 0.3 * 30.2, 1.0e-10);

        // Injection totals (GEFAC(G_4) = 0.03 at sim_step = 1,
        //                   GEFAC(G_4) = 0.04 at sim_step = 2)
        BOOST_CHECK_CLOSE(rstrt.get("GWIT:G_4"),
                          30.0 * 0.3 * 0.02 *
                          ((0.03 * 1.0) + (0.04 * 1.0)), 1.0e-10);

        BOOST_CHECK_CLOSE(rstrt.get("GGIT:G_4"),
                          30.2 * 0.3 * 0.02 *
                          ((0.03 * 1.0) + (0.04 * 1.0)), 1.0e-10);

        // Water cut
        BOOST_CHECK_CLOSE(rstrt.get("GWCT:G_4"), 0.0, 1.0e-10);

        // Producing gas/oil ratio
        BOOST_CHECK_CLOSE(rstrt.get("GGOR:G_4"), 0.0, 1.0e-10);
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(Field_Vectors_Correct)
{
    const auto rstrt = calculateRestartVectorsEffFac();

    // Field = G + G_4
    const auto efac_G = 0.01 * 0.2;

    BOOST_CHECK_CLOSE(rstrt.get("FWPR"), 10.0 + (efac_G * 20.0), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FOPR"), 10.1 + (efac_G * 20.1), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FGPR"), 10.2 + (efac_G * 20.2), 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FVPR"),
                                (10.6 + 10.7 + 10.8) +
                      (efac_G * (20.6 + 20.7 + 20.8)), 1.0e-10);

    // Production cumulative totals
    BOOST_CHECK_CLOSE(rstrt.get("FWPT"),
                      2 * 1.0 * (10.0 + (efac_G * 20.0)), 1.0e-10);

    BOOST_CHECK_CLOSE(rstrt.get("FOPT"),
                      2 * 1.0 * (10.1 + (efac_G * 20.1)), 1.0e-10);

    BOOST_CHECK_CLOSE(rstrt.get("FGPT"),
                      2 * 1.0 * (10.2 + (efac_G * 20.2)), 1.0e-10);

    BOOST_CHECK_CLOSE(rstrt.get("FVPT"),
                      2 * 1.0 *
                      (          (10.6 + 10.7 + 10.8) +
                       (efac_G * (20.6 + 20.7 + 20.8))), 1.0e-10);

    // Injection rates (at sim_step = 2, GEFAC(G_4) = 0.04)
    BOOST_CHECK_CLOSE(rstrt.get("FWIR"), 0.02 * 0.04 * 0.3 * 30.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FGIR"), 0.02 * 0.04 * 0.3 * 30.2, 1.0e-10);

    // Injection totals (GEFAC(G_4) = 0.03 at sim_step = 1,
    //                   GEFAC(G_4) = 0.04 at sim_step = 2)
    BOOST_CHECK_CLOSE(rstrt.get("FWIT"),
                      30.0 * 0.3 * 0.02 *
                      ((0.03 * 1.0) + (0.04 * 1.0)), 1.0e-10);

    BOOST_CHECK_CLOSE(rstrt.get("FGIT"),
                      30.2 * 0.3 * 0.02 *
                      ((0.03 * 1.0) + (0.04 * 1.0)), 1.0e-10);

    // Water cut
    BOOST_CHECK_CLOSE(rstrt.get("FWCT"),
                      (10.0 +        (efac_G *  20.0)) /
                      (10.0 + 10.1 + (efac_G * (20.0 + 20.1))), 1.0e-10);

    // Producing gas/oil ratio
    BOOST_CHECK_CLOSE(rstrt.get("FGOR"),
                      (10.2 + (efac_G * 20.2)) /
                      (10.1 + (efac_G * 20.1)), 1.0e-10);
}

// --------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(Field_Gas_Consumption_Import_Totals)
{
    // The SUMMARY section of SUMMARY_EFF_FAC.DATA lists neither FGCT nor
    // FGIMT, but the restart file needs both to restore FGST.
    const auto rstrt = calculateRestartVectorsEffFac();

    BOOST_REQUIRE_MESSAGE(rstrt.has("FGCT"),
                          "FGCT must be evaluated for the restart file");
    BOOST_REQUIRE_MESSAGE(rstrt.has("FGIMT"),
                          "FGIMT must be evaluated for the restart file");

    // GCONSUMP, over two days:
    //   G_1 consumes 1.5 and imports 2.5, efficiency factor 1;
    //   G_3 consumes 3.5 and imports 4.5, GEFAC 0.02, and
    //   G_5 consumes 5.5 and imports 6.5, GEFAC 0.05, both below G_4,
    //   whose GEFAC is 0.03 on the first day and 0.04 on the second.
    const auto efac_G_4 = 1.0 * 0.03 + 1.0 * 0.04;
    BOOST_CHECK_CLOSE(rstrt.get("FGCT"),
                      2 * 1.0 * 1.5 + (3.5 * 0.02 + 5.5 * 0.05) * efac_G_4,
                      1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("FGIMT"),
                      2 * 1.0 * 2.5 + (4.5 * 0.02 + 6.5 * 0.05) * efac_G_4,
                      1.0e-10);
}

BOOST_AUTO_TEST_CASE(Group_Gas_Consumption_Import_Totals)
{
    // The SUMMARY section of SUMMARY_EFF_FAC.DATA lists neither GGCT nor
    // GGIMT, but the restart file needs both to restore GGST.
    const auto rstrt = calculateRestartVectorsEffFac();

    BOOST_REQUIRE_MESSAGE(rstrt.has("GGCT:G_1"),
                          "GGCT must be evaluated for the restart file");
    BOOST_REQUIRE_MESSAGE(rstrt.has("GGIMT:G_1"),
                          "GGIMT must be evaluated for the restart file");

    // GCONSUMP: G_1 consumes 1.5 and imports 2.5 (efficiency factor 1),
    // over two days.
    BOOST_CHECK_CLOSE(rstrt.get("GGCT:G_1"),  2 * 1.0 * 1.5, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("GGIMT:G_1"), 2 * 1.0 * 2.5, 1.0e-10);

    // G_3 (GEFAC 0.02) and G_5 (GEFAC 0.05, no wells) are below G_4,
    // whose GEFAC is 0.03 on the first day and 0.04 on the second.  As
    // in GGPT, a group's totals include its own efficiency factor and
    // those of all groups above it.
    const auto efac_G_4 = 1.0 * 0.03 + 1.0 * 0.04;
    BOOST_CHECK_CLOSE(rstrt.get("GGCT:G_3"),  3.5 * 0.02 * efac_G_4, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("GGIMT:G_3"), 4.5 * 0.02 * efac_G_4, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("GGCT:G_5"),  5.5 * 0.05 * efac_G_4, 1.0e-10);
    BOOST_CHECK_CLOSE(rstrt.get("GGIMT:G_5"), 6.5 * 0.05 * efac_G_4, 1.0e-10);

    // So the group totals add up the group tree.
    for (const auto* vector : { "GGCT", "GGIMT" }) {
        BOOST_TEST_MESSAGE("Vector: " << vector);
        const auto v = std::string { vector };
        BOOST_CHECK_CLOSE(rstrt.get(v + ":G_4"),
                          rstrt.get(v + ":G_3") + rstrt.get(v + ":G_5"), 1.0e-10);
        BOOST_CHECK_CLOSE(rstrt.get('F' + v.substr(1)),
                          rstrt.get(v + ":G") + rstrt.get(v + ":G_4"), 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(Group_Gas_Sales_Totals)
{
    // The gas sales total of a group is evaluated so that
    // GGST = GGPT - GGIT + GGIMT - GGCT holds for every group, also with
    // efficiency factors, which is what allows restoring it at restart.
    const auto rstrt = calculateRestartVectorsEffFac();

    for (const auto* vector : { "GGST", "GSGT" }) {
        BOOST_TEST_MESSAGE("Vector: " << vector);
        const auto key = [vector](const std::string& group)
        { return std::string { vector } + ':' + group; };

        // G_1: producer W_1, efficiency factors 1, gas consumption and
        // import.
        BOOST_CHECK_CLOSE(rstrt.get(key("G_1")),
                          2 * 1.0 * 10.2 + 2 * 1.0 * 2.5 - 2 * 1.0 * 1.5,
                          1.0e-10);

        // G_2: producer W_2, WEFAC = 0.2, GEFAC = 0.01.  The group's
        // efficiency factor is applied once, as in GGPT.
        BOOST_CHECK_CLOSE(rstrt.get(key("G_2")),
                          2 * 1.0 * 0.01 * 0.2 * 20.2, 1.0e-10);

        // G_3: injector W_3, WEFAC = 0.3, GEFAC = 0.02, below G_4 whose
        // GEFAC changes from 0.03 to 0.04, with gas consumption and
        // import.  The parent's efficiency factors are included, as in
        // GGIT.
        BOOST_CHECK_CLOSE(rstrt.get(key("G_3")),
                          (- 30.2 * 0.3 + (4.5 - 3.5)) * 0.02
                          * ((1.0 * 0.03) + (1.0 * 0.04)),
                          1.0e-10);

        // The identity used at restart holds for every group.
        for (const auto* group : { "G_1", "G_2", "G_3", "G_4", "G_5", "G" }) {
            BOOST_TEST_MESSAGE("Group: " << group);
            const auto grp = std::string { group };
            BOOST_CHECK_CLOSE(rstrt.get(key(grp)),
                              rstrt.get("GGPT:" + grp) - rstrt.get("GGIT:" + grp)
                              + rstrt.get("GGIMT:" + grp) - rstrt.get("GGCT:" + grp),
                              1.0e-10);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END() // Restart_EffFac

// ####################################################################

namespace {
    void fill_surface_rates(const std::size_t id,
                            const double      sign,
                            data::Rates&      rates)
    {
        const auto topRate = id * 1000*sm3_pr_day();

        rates.set(data::Rates::opt::wat          , sign * (topRate + 100*sm3_pr_day()));
        rates.set(data::Rates::opt::oil          , sign * (topRate + 200*sm3_pr_day()));
        rates.set(data::Rates::opt::gas          , sign * (topRate + 400*sm3_pr_day()));
        rates.set(data::Rates::opt::dissolved_gas, sign * (topRate + 350*sm3_pr_day()));
        rates.set(data::Rates::opt::vaporized_oil, sign *             10*sm3_pr_day() );
    }

    void fill_density(data::Segment& segment)
    {
        using I = data::SegmentPhaseDensity::Item;

        segment.density
            .set(I::Oil,                  876.54*kg_pr_m3())
            .set(I::Gas,                  109.87*kg_pr_m3())
            .set(I::Water,                987.65*kg_pr_m3())
            .set(I::Mixture,              975.31*kg_pr_m3())
            .set(I::MixtureWithExponents, 864.20*kg_pr_m3());
    }

    void fill_velocity(const std::size_t segnum,
                       const double      sign,
                       data::Segment&    segment)
    {
        using I = data::SegmentPhaseQuantity::Item;

        const auto vel = (12.0 - 1.0*(segnum - 1))*metres_per_second();

        const auto v_oil = vel;
        const auto v_wat = vel;
        const auto v_gas = (segnum < 11) ? vel : 0.0; // No free gas in segments 11..26.

        segment.velocity
            .set(I::Oil,   sign * v_oil)
            .set(I::Gas,   sign * v_gas)
            .set(I::Water, sign * v_wat);
    }

    void fill_holdup_fraction(const std::size_t segnum,
                              data::Segment&    segment)
    {
        using I = data::SegmentPhaseQuantity::Item;

        const auto resv_oil = 200.0 - 5*(segnum - 1);
        const auto resv_wat = 100.0 - 2*(segnum - 1);
        const auto resv_gas = (segnum < 11) // No free gas in segments 11..26
            ? 5000.0 - 100*(segnum - 1)
            : 0.0;

        const auto resv_tot = resv_oil + resv_wat + resv_gas;

        segment.holdup
            .set(I::Oil,   resv_oil / resv_tot)
            .set(I::Gas,   resv_gas / resv_tot)
            .set(I::Water, resv_wat / resv_tot);
    }

    void fill_viscosity(const std::size_t segnum,
                        data::Segment&    segment)
    {
        using I = data::SegmentPhaseQuantity::Item;

        segment.viscosity
            .set(I::Oil,   (100.0 + segnum) /  100.0 * cp())
            .set(I::Gas,   (100.0 + segnum) / 1000.0 * cp())
            .set(I::Water, (100.0 + segnum) /  300.0 * cp());
    }

    std::size_t numSegProd01()
    {
        return 26;
    }

    data::Connection conn_results(const std::size_t connID,
                                  const std::size_t cellID,
                                  const double      sign)
    {
        auto res = data::Connection{};

        res.index = cellID;

        fill_surface_rates(connID, sign, res.rates);

        // Not meant to be realistic, other than possibly order of magnitude.
        res.pressure       = (200.0 + connID)*unit::barsa;
        res.reservoir_rate = (125.0 + connID)*sm3_pr_day();
        res.cell_pressure  = (250.0 + cellID)*unit::barsa;

        return res;
    }

    data::Segment seg_results(const std::size_t segID, const double sign)
    {
        auto res = data::Segment{};

        fill_surface_rates(segID, sign, res.rates);
        fill_density(res);
        fill_velocity(segID, sign, res);
        fill_holdup_fraction(segID, res);
        fill_viscosity(segID, res);

        const auto pres_idx = Opm::data::SegmentPressures::Value::Pressure;
        res.pressures[pres_idx] = (100.0 + segID)*unit::barsa;

        res.segNumber = segID;

        return res;
    }

    std::unordered_map<std::size_t, data::Segment> prod01_seg_results()
    {
        auto res = std::unordered_map<std::size_t, data::Segment>{};

        // Flow's producer rates are negative (positive fluxes well -> reservoir).
        const auto sign = -1.0;

        for (auto nSeg = numSegProd01(), segID = 0*nSeg;
             segID < nSeg; ++segID)
        {
            res[segID + 1] = seg_results(segID + 1, sign);
        }

        return res;
    }

    std::vector<data::Connection> prod01_conn_results()
    {
        auto res = std::vector<data::Connection>{};
        res.reserve(26);

        const auto cellID = std::vector<std::size_t> {
             99, // IJK = (10, 10,  1)
            199, // IJK = (10, 10,  2)
            299, // IJK = (10, 10,  3)
            399, // IJK = (10, 10,  4)
            499, // IJK = (10, 10,  5)
            599, // IJK = (10, 10,  6)

            198, // IJK = ( 9, 10,  2)
            197, // IJK = ( 8, 10,  2)
            196, // IJK = ( 7, 10,  2)
            195, // IJK = ( 6, 10,  2)
            194, // IJK = ( 5, 10,  2)

            289, // IJK = (10,  9,  3)
            279, // IJK = (10,  8,  3)
            269, // IJK = (10,  7,  3)
            259, // IJK = (10,  6,  3)
            249, // IJK = (10,  5,  3)

            498, // IJK = ( 9, 10,  5)
            497, // IJK = ( 8, 10,  5)
            496, // IJK = ( 7, 10,  5)
            495, // IJK = ( 6, 10,  5)
            494, // IJK = ( 5, 10,  5)

            589, // IJK = (10,  9,  6)
            579, // IJK = (10,  8,  6)
            569, // IJK = (10,  7,  6)
            559, // IJK = (10,  6,  6)
            549, // IJK = (10,  5,  6)
        };

        // Flow's producer rates are negative (positive fluxes well -> reservoir).
        const auto sign = -1.0;

        for (auto nConn = cellID.size(), connID = 0*nConn;
             connID < nConn; ++connID)
        {
            res.push_back(conn_results(connID, cellID[connID], sign));
        }

        return res;
    }

    std::vector<data::Connection> inje01_conn_results()
    {
        auto res = std::vector<data::Connection>{};
        res.reserve(3);

        const auto cellID = std::vector<std::size_t> {
            600, // IJK = ( 1,  1,  7)
            700, // IJK = ( 1,  1,  8)
            800, // IJK = ( 1,  1,  9)
        };

        // Flow's injection rates are positive (positive fluxes well -> reservoir).
        const auto sign = +1.0;

        for (auto nConn = cellID.size(), connID = 0*nConn;
             connID < nConn; ++connID)
        {
            res.push_back(conn_results(connID, cellID[connID], sign));
        }

        return res;
    }

    std::string genKeyPROD01(const std::string& vector,
                             const std::size_t  segID)
    {
        return vector + ":PROD01:" + std::to_string(segID);
    }
} // Anonymous

data::Well SegmentResultHelpers::prod01_results()
{
    auto res = data::Well{};

    fill_surface_rates(0, -1.0, res.rates);

    res.bhp         = 123.45*unit::barsa;
    res.thp         = 60.221409*unit::barsa;
    res.temperature = 298.15;
    res.control     = 0;

    res.dynamicStatus = ::Opm::Well::Status::OPEN;

    res.connections = prod01_conn_results();
    res.segments    = prod01_seg_results();

    return res;
}

data::Well SegmentResultHelpers::inje01_results()
{
    auto res = data::Well{};

    fill_surface_rates(0, 1.0, res.rates);

    res.bhp         = 543.21*unit::barsa;
    res.thp         = 256.821*unit::barsa;
    res.temperature = 298.15;
    res.control     = 0;

    res.dynamicStatus = ::Opm::Well::Status::OPEN;

    res.connections = inje01_conn_results();

    return res;
}

// ====================================================================

BOOST_AUTO_TEST_SUITE(Restart_Segment)

BOOST_AUTO_TEST_CASE(Vectors_Present)
{
    const auto rstrt = calculateRestartVectorsSegment();

    for (const auto* vector : { "SGFR", "SOFR", "SPR", "SWFR"}) {
        for (auto nSeg = numSegProd01(), segID = 0*nSeg;
             segID < nSeg; ++segID)
        {
            BOOST_CHECK(rstrt.has(genKeyPROD01(vector, segID + 1)));
        }

        BOOST_CHECK(!rstrt.has(genKeyPROD01(vector, 27)));
        BOOST_CHECK(!rstrt.has(vector + std::string{":INJE01:1"}));
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(Pressure_Correct)
{
    const auto rstrt = calculateRestartVectorsSegment();
    for (auto nSeg = numSegProd01(), segID = 0*nSeg;
         segID < nSeg; ++segID)
    {
        const auto& key = genKeyPROD01("SPR", segID + 1);

        // Pressure value converted to METRIC output units (bars).
        BOOST_CHECK_CLOSE(rstrt.get(key), 100.0 + (segID + 1), 1.0e-10);
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(OilRate_Correct)
{
    const auto rstrt = calculateRestartVectorsSegment();
    for (auto nSeg = numSegProd01(), segID = 0*nSeg;
         segID < nSeg; ++segID)
    {
        const auto& key = genKeyPROD01("SOFR", segID + 1);

        // Producer rates positive in 'rstrt', converted to METRIC
        // output units (SM3/day).
        BOOST_CHECK_CLOSE(rstrt.get(key), 1000.0*(segID + 1) + 200, 1.0e-10);
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(GasRate_Correct)
{
    const auto rstrt = calculateRestartVectorsSegment();
    for (auto nSeg = numSegProd01(), segID = 0*nSeg;
         segID < nSeg; ++segID)
    {
        const auto& key = genKeyPROD01("SGFR", segID + 1);

        // Producer rates positive in 'rstrt', converted to METRIC
        // output units (SM3/day).
        BOOST_CHECK_CLOSE(rstrt.get(key), 1000.0*(segID + 1) + 400, 1.0e-10);
    }
}

// ====================================================================

BOOST_AUTO_TEST_CASE(WaterRate_Correct)
{
    const auto rstrt = calculateRestartVectorsSegment();
    for (auto nSeg = numSegProd01(), segID = 0*nSeg;
         segID < nSeg; ++segID)
    {
        const auto& key = genKeyPROD01("SWFR", segID + 1);

        // Producer rates positive in 'rstrt', converted to METRIC
        // output units (SM3/day).
        BOOST_CHECK_CLOSE(rstrt.get(key), 1000.0*(segID + 1) + 100, 1.0e-10);
    }
}

// ====================================================================

namespace {
    bool hasSegmentVariable_Prod01(const Opm::EclIO::ESmry* ecl_sum,
                                   const char*              vector,
                                   const int                segID)
    {
        const auto lookup_kw = genKeyPROD01(vector, segID);

        return ecl_sum_has_general_var(ecl_sum, lookup_kw);
    }

    double getSegmentVariable_Prod01(const Opm::EclIO::ESmry* ecl_sum,
                                     const int                timeIdx,
                                     const char*              vector,
                                     const int                segID)
    {
        const auto lookup_kw = genKeyPROD01(vector, segID);

        return ecl_sum_get_general_var(ecl_sum, timeIdx, lookup_kw);
    }
} // Anonymous

BOOST_AUTO_TEST_CASE(Write_Read)
{
    setup config{"test.Restart.Segment.RW", "SOFR_TEST.DATA"};

    auto writer = ::Opm::out::Summary {
        config.config, config.es, config.grid, config.schedule
    };

    auto st = SummaryState {
        TimeService::now(), config.es.runspec().udqParams().undefinedValue()
    };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &config.wells;
    values.wbp = &config.wbp;
    values.group_and_nwrk_solution = &config.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 2, /* ministep_id = */ 2, /* isSubstep = */ false);

    writer.write();

    auto res = readsum("SOFR_TEST");
    const auto* resp = res.get();

    const int timeIdx = 2;

    // Rate Setup
    //
    // const auto topRate = id * 1000*sm3_pr_day();
    // rates.set(data::Rates::opt::wat          , sign * (topRate + 100*sm3_pr_day()));
    // rates.set(data::Rates::opt::oil          , sign * (topRate + 200*sm3_pr_day()));
    // rates.set(data::Rates::opt::gas          , sign * (topRate + 400*sm3_pr_day()));
    // rates.set(data::Rates::opt::dissolved_gas, sign * (topRate + 350*sm3_pr_day()));
    // rates.set(data::Rates::opt::vaporized_oil, sign * (topRate +  10*sm3_pr_day()));
    //
    // Pressure Setup
    // res.pressure = (100.0 + segID)*unit::barsa;
    //
    // Note: Producer rates reported as positive.
    //
    // -----------------------------------------------------------------
    //
    // SOFR_TEST Summary Section:
    //
    //   SUMMARY
    //
    // SOFR
    //   'PROD01'  1 /
    //   'PROD01'  10 /
    //   'PROD01'  21 /
    // /
    //
    // SODEN
    //   'PROD01'  1 /
    // /
    //
    // SOFT
    //   'PROD01'  1 /
    //   'PROD01'  10 /
    //   'PROD01'  21 /
    // /
    //
    // SOHF
    //   'PROD01'  1 /
    //   'PROD01'  10 /
    //   'PROD01'  21 /
    // /
    //
    // SOFV
    //   'PROD01'  1 /
    //   'PROD01'  10 /
    //   'PROD01'  21 /
    // /
    //
    // SOVIS
    //   'PROD01'  1 /
    //   'PROD01'  10 /
    //   'PROD01'  21 /
    // /
    //
    // SOFRF
    //   'PROD01'  1 /
    //   'PROD01'  10 /
    //   'PROD01'  21 /
    // /
    //
    // SOFRS
    //   'PROD01'  1 /
    //   'PROD01'  10 /
    //   'PROD01'  21 /
    // /
    //
    // SOGR
    //   'PROD01' 5 /
    //   'PROD01' 7 /
    // /
    //
    // SGFR
    //   'PROD01' /
    // /
    //
    // SGDEN
    //   'PROD01'  1 /
    // /
    //
    // SGFT
    //   'PROD01' /
    // /
    //
    // SGHF
    //   'PROD01' /
    // /
    //
    // SGFV
    //   'PROD01' /
    // /
    //
    // SGVIS
    //   'PROD01' /
    // /
    //
    // SGFRF
    //   'PROD01'  2 /
    // /
    //
    // SGFRS
    //   'PROD01'  3 /
    // /
    //
    // SGOR
    //   1* 10 /
    // /
    //
    // SPR
    //   1*  10 /
    // /
    //
    // SWFR
    // /
    //
    // SWDEN
    //   'PROD01'  1 /
    // /
    //
    // SWFT
    // /
    //
    // SWHF
    // /
    //
    // SWFV
    // /
    //
    // SWVIS
    // /
    //
    // SWGR
    //   1* 3 /
    // /
    //
    // SPRD
    // /
    //
    // SPRDH
    //  'PROD01' /
    // /
    //
    // SPRDF
    //  'PROD01' 10 /
    //  'PROD01' 16 /
    // /
    //
    // SPRDA
    //  1* 10 /
    //  1* 16 /
    // /
    //
    // SDENM
    //   'PROD01'  1 /
    // /
    //
    // SMDEN
    //   'PROD01'  1 /
    // /

    // Segment 1:
    //    SOFR, SODEN, SOFT, SOHF, SOVF, SOVIS, SOFRF, SOFRS,
    //    SGFR, SGDEN, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWDEN, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    //    SDENM, SMDEN,
    {
        const auto segID = 1;

        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFR", segID),
                          segID*1000.0 + 200.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SODEN", segID),
                          876.54, 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SOFT", segID),
                          0.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SOFT", segID),
                          1.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SOFT", segID),
                          2.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOHF", segID),
                          200.0 / (200.0 + 100.0 + 5000.0), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFV", segID),
                          12.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOVIS", segID),
                          (100.0 + 1) / 100.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRF", segID),
                          segID*1000.0 + 190.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRS", segID),
                          10.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGDEN", segID),
                          109.87, 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          5000.0 / (200.0 + 100.0 + 5000.0), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + 1) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWDEN", segID),
                          987.65, 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          100.0 / (200.0 + 100.0 + 5000.0), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + 1) / 300.0, 2.5e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SDENM", segID),
                          975.31, 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SMDEN", segID),
                          864.20, 3.0e-6);
    }

    // Segment 2:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS, SGFRF
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 2;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 2.5e-6);
    }

    // Segment 3:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS, SGFRS
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    //    SWGR,
    {
        const auto segID = 3;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFRS", segID),
                          segID*1000.0 + 350.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 2.5e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWGR", segID),
                          (segID*1000.0 + 100.0) / (segID*1000.0 + 400.0), 3.0e-6);
    }

    // Segment 4:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 4;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 2.5e-6);
    }

    // Segment 5:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    //    SOGR
    {
        const auto segID = 5;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 2.5e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOGR", segID),
                          (segID*1000.0 + 200.0) / (segID*1000.0 + 400.0), 2.5e-6);
    }

    // Segment 6:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    //    SOGR
    {
        const auto segID = 6;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 3.0e-6);
    }

    // Segment 7:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    //    SOGR
    {
        const auto segID = 7;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 3.5e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOGR", segID),
                          (segID*1000.0 + 200.0) / (segID*1000.0 + 400.0), 2.0e-6);
    }

    // Segment 8:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 8;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 9:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 9;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 10:
    //    SOFR, SOFT, SOHF, SOVF, SOVIS, SOFRF, SOFRS,
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SGOR,
    //    SPR, SPRD, SPRDH,
    {
        const auto segID = 10;

        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFR", segID),
                          segID*1000.0 + 200.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SOFT", segID),
                          0.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SOFT", segID),
                          1.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SOFT", segID),
                          2.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOHF", segID),
                          ( 200.0 -   5.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOVIS", segID),
                          (100.0 + segID) / 100.0, 2.5e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRF", segID),
                          segID*1000.0 + 190.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRS", segID),
                          10.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRF", segID),
                          segID*1000.0 + 190.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRS", segID),
                          10.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          (5000.0 - 100.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 3.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          ( 100.0 -   2.0*(segID - 1)) /
                          ( 200.0 -   5.0*(segID - 1) +
                            100.0 -   2.0*(segID - 1) +
                           5000.0 - 100.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SPR", segID),
                          100.0 + segID, 1.0e-10);
    }

    // Segment 11:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 11;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 12:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 12;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 13:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 13;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 14:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 14;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 15:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 15;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 16:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 16;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 17:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 17;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 18:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 18;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 19:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 19;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 20:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 20;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 21:
    //    SOFR, SOFT, SOHF, SOVF, SOVIS, SOFRF, SOFRS,
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 21;

        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFR", segID),
                          segID*1000.0 + 200.0, 1.0e-10);
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFR", segID),
                          segID*1000.0 + 200.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SOFT", segID),
                          0.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SOFT", segID),
                          1.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SOFT", segID),
                          2.0*(segID*1000.0 + 200.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOHF", segID),
                          ( 200.0 - 5.0*(segID - 1)) /
                          ( 200.0 - 5.0*(segID - 1) +
                            100.0 - 2.0*(segID - 1)), 2.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOVIS", segID),
                          (100.0 + segID) / 100.0, 3.5e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRF", segID),
                          segID*1000.0 + 190.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SOFRS", segID),
                          10.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 22:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 22;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 23:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 23;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 24:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 24;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 25:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 25;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 26:
    //    SGFR, SGFT, SGHF, SGVF, SGVIS,
    //    SWFR, SWFT, SWHF, SWFV, SWVIS,
    //    SPRD, SPRDH,
    {
        const auto segID = 26;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK( hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFR", segID),
                          segID*1000.0 + 400.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SGFT", segID),
                          0.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SGFT", segID),
                          1.0*(segID*1000.0 + 400.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SGFT", segID),
                          2.0*(segID*1000.0 + 400.0), 1.0e-10);

        // Gas holdup fraction = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGHF", segID),
                          0.0, 1.0e-6);

        // Flow velocity = 0.  No free gas.
        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGFV", segID),
                          0.0, 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SGVIS", segID),
                          (100.0 + segID) / 1000.0, 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFR", segID),
                          segID*1000.0 + 100.0, 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 0, "SWFT", segID),
                          0.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 1, "SWFT", segID),
                          1.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, 2, "SWFT", segID),
                          2.0*(segID*1000.0 + 100.0), 1.0e-10);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWHF", segID),
                          (100.0 - 2.0*(segID - 1)) /
                          (200.0 - 5.0*(segID - 1) +
                           100.0 - 2.0*(segID - 1)), 5.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWFV", segID),
                          12.0 - 1.0*(segID - 1), 1.0e-6);

        BOOST_CHECK_CLOSE(getSegmentVariable_Prod01(resp, timeIdx, "SWVIS", segID),
                          (100.0 + segID) / 300.0, 4.0e-6);
    }

    // Segment 256: No such segment
    {
        const auto segID = 256;

        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SODEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOFRS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGDEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRF", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGFRS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWFR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWDEN", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWFT" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWHF" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWFV" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWVIS", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPR"  , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPRD" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SPRDH", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SGOR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SOGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SWGR" , segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SDENM", segID));
        BOOST_CHECK(!hasSegmentVariable_Prod01(resp, "SMDEN", segID));
    }
}

BOOST_AUTO_TEST_CASE(Restart_Only_Values_On_Request)
{
    const auto config = setup { "test.Restart.Segment.Lazy", "SOFR_TEST.DATA" };

    auto smcfg = config.config;
    const auto smry = out::Summary {
        smcfg, config.es, config.grid, config.schedule, "Ignore.This"
    };

    auto values = out::Summary::DynamicSimulatorState{};
    values.well_solution = &config.wells;
    values.wbp = &config.wbp;
    values.group_and_nwrk_solution = &config.grp_nwrk;

    const auto undefined = config.es.runspec().udqParams().undefinedValue();
    auto lazy = SummaryState { TimeService::now(), undefined };
    auto full = SummaryState { TimeService::now(), undefined };
    for (const auto step : { 0, 1 }) {
        smry.eval(step, step*day, values, lazy, /* restart_only_vectors = */ false);
        smry.eval(step, step*day, values, full, /* restart_only_vectors = */ true);
    }

    // SOFR for segments 1, 10 and 21 and SGFR for all segments are in the
    // SUMMARY section.  SOFR for the other segments and SPR are only
    // needed in restart files.
    BOOST_CHECK(lazy.has(genKeyPROD01("SOFR", 1)));
    BOOST_CHECK(lazy.has(genKeyPROD01("SGFR", 2)));
    BOOST_CHECK(!lazy.has(genKeyPROD01("SOFR", 2)));
    BOOST_CHECK(!lazy.has(genKeyPROD01("SPR", 2)));
    BOOST_CHECK(full.has(genKeyPROD01("SOFR", 2)));
    BOOST_CHECK(full.has(genKeyPROD01("SPR", 2)));
    BOOST_CHECK_EQUAL(lazy.get(genKeyPROD01("SOFR", 1)), full.get(genKeyPROD01("SOFR", 1)));

    const auto sent = smry.withoutRestartOnlyValues(full);
    BOOST_CHECK(sent.has_segment_var("PROD01", "SOFR", 1));
    BOOST_CHECK(sent.has_segment_var("PROD01", "SGFR", 2));
    BOOST_CHECK(!sent.has_segment_var("PROD01", "SOFR", 2));
    BOOST_CHECK(!sent.has(genKeyPROD01("SOFR", 2)));
    BOOST_CHECK(!sent.has(genKeyPROD01("SPR", 2)));
    BOOST_CHECK_EQUAL(sent.get(genKeyPROD01("SOFR", 10)), full.get(genKeyPROD01("SOFR", 10)));
    BOOST_CHECK_EQUAL(sent.get_segment_var("PROD01", "SOFR", 10),
                      full.get_segment_var("PROD01", "SOFR", 10));
    BOOST_CHECK_EQUAL(sent.get("WOPR:PROD01"), full.get("WOPR:PROD01"));
}

BOOST_AUTO_TEST_CASE(Restart_Only_Values_Used_By_Earlier_Action)
{
    // SPR of segment 2 is otherwise only needed in restart files.  The first
    // definition of ACT1 uses it, the later one, which replaces it, does not.
    auto input = std::string{};
    {
        std::ifstream is("SOFR_TEST.DATA");
        input.assign(std::istreambuf_iterator<char>{is}, std::istreambuf_iterator<char>{});
    }
    const auto pos = input.rfind("TSTEP");
    BOOST_REQUIRE(pos != std::string::npos);
    input.insert(pos, R"(
ACTIONX
  ACT1 10 /
  SPR 'PROD01' 2 > 1.0 /
/
WELOPEN
  'PROD01' 'OPEN' /
/
ENDACTIO

TSTEP
  1 /

ACTIONX
  ACT1 10 /
  WOPR 'PROD01' > 1.0 /
/
WELOPEN
  'PROD01' 'OPEN' /
/
ENDACTIO

)");

    const auto deck = Parser{}.parseString(input);
    const auto es = EclipseState { deck };
    const auto schedule = Schedule { deck, es, std::make_shared<Python>() };
    auto smcfg = SummaryConfig { deck, schedule, es.fieldProps(), es.aquifer() };
    const auto smry = out::Summary {
        smcfg, es, es.getInputGrid(), schedule, "Ignore.This"
    };

    const auto wells = result_wells();
    const auto wbp = data::WellBlockAveragePressures{};
    const auto grp_nwrk = result_group_nwrk();
    auto values = out::Summary::DynamicSimulatorState{};
    values.well_solution = &wells;
    values.wbp = &wbp;
    values.group_and_nwrk_solution = &grp_nwrk;

    auto st = SummaryState { TimeService::now(), es.runspec().udqParams().undefinedValue() };
    smry.eval(1, 1.0*day, values, st, /* restart_only_vectors = */ false);

    BOOST_CHECK(st.has(genKeyPROD01("SPR", 2)));
    BOOST_CHECK(!st.has(genKeyPROD01("SOFR", 2)));
    BOOST_CHECK(smry.withoutRestartOnlyValues(st).has(genKeyPROD01("SPR", 2)));
}

BOOST_AUTO_TEST_SUITE_END() // Restart_Segment

// =====================================================================

BOOST_AUTO_TEST_SUITE(Summary_State)

BOOST_AUTO_TEST_CASE(SummaryState_TOTAL)
{
    SummaryState st(TimeService::now(), 0.0);
    st.update("FOPR", 100);
    BOOST_CHECK_EQUAL(st.get("FOPR"), 100);
    st.update("FOPR", 100);
    BOOST_CHECK_EQUAL(st.get("FOPR"), 100);
    st.update("WOPR:OP1", 100);
    BOOST_CHECK_EQUAL(st.get("WOPR:OP1"), 100);
    st.update("WOPR:OP1", 100);
    BOOST_CHECK_EQUAL(st.get("WOPR:OP1"), 100);

    st.update("FOPT", 100);
    BOOST_CHECK_EQUAL(st.get("FOPT"), 100);
    st.update("FOPT", 100);
    BOOST_CHECK_EQUAL(st.get("FOPT"), 200);
    st.update("WOPT:OP1", 100);
    BOOST_CHECK_EQUAL(st.get("WOPT:OP1"), 100);
    st.update("WOPT:OP1", 100);
    BOOST_CHECK_EQUAL(st.get("WOPT:OP1"), 200);

    st.update_well_var("OP1", "WOPR", 100);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WOPR"), 100);
    st.update_well_var("OP1", "WOPR", 100);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WOPR"), 100);

    st.update_well_var("OP1", "WWCT", 0.50);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WWCT"), 0.50);
    st.update_well_var("OP1", "WWCT", 0.50);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WWCT"), 0.50);

    st.update_well_var("OP1", "WOPT", 100);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WOPT"), 100);
    st.update_well_var("OP1", "WOPT", 100);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WOPT"), 200);

    st.update_well_var("OP1", "WOPTH", 100);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WOPTH"), 100);
    st.update_well_var("OP1", "WOPTH", 100);
    BOOST_CHECK_EQUAL(st.get_well_var("OP1", "WOPTH"), 200);

    st.update_group_var("G1", "GOPTH", 100);
    BOOST_CHECK_EQUAL(st.get_group_var("G1", "GOPTH"), 100);
    st.update_group_var("G1", "GOPTH", 100);
    BOOST_CHECK_EQUAL(st.get_group_var("G1", "GOPTH"), 200);

    st.update("FOPTH", 100);
    BOOST_CHECK_EQUAL(st.get("FOPTH"), 100);
    st.update("FOPTH", 100);
    BOOST_CHECK_EQUAL(st.get("FOPTH"), 200);

    st.update("WGPTS", 100);
    BOOST_CHECK_EQUAL(st.get("WGPTS"), 100);
    st.update("WGPTS", 100);
    BOOST_CHECK_EQUAL(st.get("WGPTS"), 200);

    st.update_elapsed(100);
    BOOST_CHECK_EQUAL(st.get_elapsed(), 100);
    st.update_elapsed(100);
    BOOST_CHECK_EQUAL(st.get_elapsed(), 200);
}

BOOST_AUTO_TEST_CASE(append_summary_state)
{
    auto now = TimeService::now();
    SummaryState st1(now, 0.0);
    SummaryState st2(now, 0.0);
    SummaryState st_both(now, 0.0);

    st1.update_elapsed(1000);
    st1.update("FOPT", 100);
    st1.update_well_var("OP_1", "WOPR", 1000);
    st1.update_group_var("G1", "GOPR", 1000);

    st2.update("FGPT", 100);
    st2.update_well_var("OP_1", "GOPR", 2000);
    st1.update_group_var("G1", "WOPR", 3000);
    st2.update_region_var("FIPNUM", "ROIP", 3, 4000);

    st_both.append(st1);
    BOOST_CHECK_EQUAL(st_both, st1);

    st_both.append(st2);
    BOOST_CHECK_EQUAL(st_both.get("FGPT"), 100);
    BOOST_CHECK_EQUAL(st_both.get_well_var("OP_1", "GOPR"), 2000);
    BOOST_CHECK_EQUAL(st_both.get_group_var("G1", "WOPR"), 3000);

    // Region values must come across too, not only the flat "ROIP:3" entry.
    BOOST_CHECK(st_both.has_region_var("FIPNUM", "ROIP", 3));
    BOOST_CHECK_EQUAL(st_both.get_region_var("FIPNUM", "ROIP", 3), 4000);
}

BOOST_AUTO_TEST_CASE(SummaryState_withoutConnectionAndSegmentValues)
{
    SummaryState st(TimeService::now());
    st.update("FGPT", 100);
    st.update_well_var("OP_1", "WOPR", 10);
    st.update_well_var("OP_1", "WOPRL__1", 7);
    st.set("WOPRL:OP_1:1", 7);
    st.update_group_var("G1", "GOPR", 20);
    st.update_region_var("FIPNUM", "ROIP", 3, 30);
    st.update_conn_var("OP_1", "COPR", 42, 1);
    st.update_conn_var("OP_1", "COPR", 43, 4);
    st.update_conn_var("OP_1", "COPT", 42, 2);
    st.update_segment_var("OP_1", "SOFR", 5, 3);
    st.update_segment_var("OP_1", "SOFR", 6, 5);
    st.update_segment_var("OP_1", "SUVAL", 5, 0.5);
    st.update_conn_var("P:1", "COPR", 42, 8);
    st.update_segment_var("P:1", "SOFR", 5, 9);
    st.update_segment_var("P:1", "SOFR", 6, 10);

    const auto copy = st.withoutConnectionAndSegmentValues([](const std::string& key)
    {
        // "WOPRL:OP_1:1" is not a connection or segment value.
        return (key == "COPR:OP_1:42") || (key == "SOFR:OP_1:5")
            || (key == "WOPRL:OP_1:1") || (key == "SOFR:P:1:5");
    });

    BOOST_CHECK(!copy.has_conn_var("OP_1", "COPR", 42));
    BOOST_CHECK(!copy.has_segment_var("OP_1", "SOFR", 5));
    BOOST_CHECK(!copy.has("COPR:OP_1:42"));
    BOOST_CHECK(!copy.has("SOFR:OP_1:5"));
    BOOST_CHECK(!copy.has_segment_var("P:1", "SOFR", 5));
    BOOST_CHECK(!copy.has("SOFR:P:1:5"));

    BOOST_CHECK_EQUAL(copy.get_conn_var("OP_1", "COPR", 43), 4);
    BOOST_CHECK_EQUAL(copy.get("COPR:OP_1:43"), 4);
    BOOST_CHECK_EQUAL(copy.get_conn_var("OP_1", "COPT", 42), 2);
    BOOST_CHECK_EQUAL(copy.get_segment_var("OP_1", "SOFR", 6), 5);
    BOOST_CHECK_EQUAL(copy.get_segment_var("OP_1", "SUVAL", 5), 0.5);
    BOOST_CHECK_EQUAL(copy.get_conn_var("P:1", "COPR", 42), 8);
    BOOST_CHECK_EQUAL(copy.get_segment_var("P:1", "SOFR", 6), 10);
    BOOST_CHECK_EQUAL(copy.get("SOFR:P:1:6"), 10);
    BOOST_CHECK_EQUAL(copy.get("FGPT"), 100);
    BOOST_CHECK_EQUAL(copy.get_well_var("OP_1", "WOPR"), 10);
    BOOST_CHECK_EQUAL(copy.get("WOPRL:OP_1:1"), 7);
    BOOST_CHECK_EQUAL(copy.get_group_var("G1", "GOPR"), 20);
    BOOST_CHECK_EQUAL(copy.get_region_var("FIPNUM", "ROIP", 3), 30);
    BOOST_CHECK_EQUAL(copy.get_elapsed(), st.get_elapsed());
    BOOST_CHECK_EQUAL(copy.size(), st.size() - 3);

    // Receivers append the copy.
    SummaryState other(TimeService::now());
    other.append(copy);
    BOOST_CHECK_EQUAL(other.get("FGPT"), 100);
    BOOST_CHECK_EQUAL(other.get_segment_var("OP_1", "SOFR", 6), 5);
    BOOST_CHECK(!other.has("SOFR:OP_1:5"));
}

BOOST_AUTO_TEST_CASE(has_region_var_any_region)
{
    SummaryState st(TimeService::now(), 0.0);

    BOOST_CHECK(! st.has_region_var("ROIP"));

    st.update_region_var("FIPNUM", "ROIP", 3, 4000);

    BOOST_CHECK(st.has_region_var("ROIP"));
    BOOST_CHECK(! st.has_region_var("RGIP"));

    // Region set specific spellings normalise to the base keyword.
    BOOST_CHECK(st.has_region_var("ROIP_ABC"));
}

BOOST_AUTO_TEST_CASE(has_segment_var_any_segment)
{
    SummaryState st(TimeService::now(), 0.0);

    BOOST_CHECK(! st.has_segment_var("SOFR"));

    st.update_segment_var("OP_1", "SOFR", 2, 123.4);

    BOOST_CHECK(st.has_segment_var("SOFR"));
    BOOST_CHECK(! st.has_segment_var("SGFR"));
}

BOOST_AUTO_TEST_SUITE_END() // Summary_State

// ====================================================================

BOOST_AUTO_TEST_SUITE(ReservoirCoupling)

// Test that reservoir coupling group rates flow through
// DynamicSimulatorState to Summary::eval() and appear in FOPR/GOPR.
BOOST_AUTO_TEST_CASE(RC_GroupRates_In_Summary)
{
    setup cfg("test_summary_rc_rates");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    // Set up RC group rates for group G_1 (production only, no wells)
    const double oil_rate_si = 100.0 / day;  // 100 SM3/day in SI (m3/s)
    const double gas_rate_si = 50000.0 / day;
    const double water_rate_si = 20.0 / day;

    data::ReservoirCouplingGroupRates rc_rates;
    rc_rates.production["G_1"] = {
        .oil = oil_rate_si, .gas = gas_rate_si, .water = water_rate_si, .resv = 0.0
    };

    // Use empty well data. The master has no wells, so all production
    // should come from the RC group rates via satellite_rate.
    auto values = out::Summary::DynamicSimulatorState{};
    values.group_and_nwrk_solution = &cfg.grp_nwrk;
    values.rc_group_rates = &rc_rates;
    // Note: well_solution in "values" deliberately left as nullptr (no wells on master)

    writer.eval(/*report_step=*/0, /*secs_elapsed=*/0.0 * day, values, st);
    writer.eval(/*report_step=*/1, /*secs_elapsed=*/1.0 * day, values, st);

    // GOPR:G_1 should reflect the RC production rate (converted to SM3/day)
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GOPR"), oil_rate_si / sm3_pr_day(), 1e-5);

    // FOPR should include the RC rate accumulated up from G_1 through
    // the group tree to FIELD via accum_groups / satellite_rate.
    BOOST_CHECK_CLOSE(st.get("FOPR"), oil_rate_si / sm3_pr_day(), 1e-5);
}

// Test that the other master group quantities reported by the slaves
// (reservoir rates, lift gas, potentials, history rates, flowing wells)
// appear in the group summary vectors and are accumulated up to FIELD.
// No coupled run: the quantities a reservoir coupling master would pass to
// Summary::eval() are set directly for G_1, which stands in for a master group.
BOOST_AUTO_TEST_CASE(RC_GroupQuantities_In_Summary)
{
    setup cfg("test_summary_rc_quantities");

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    data::ReservoirCouplingGroupRates rc_rates;
    auto& prod = rc_rates.production["G_1"];
    prod.oil = 100.0 * sm3_pr_day();
    prod.resv_oil = 110.0 * rm3_pr_day();
    prod.resv_gas = 30.0 * rm3_pr_day();
    prod.resv_water = 20.0 * rm3_pr_day();
    prod.resv = prod.resv_oil + prod.resv_gas + prod.resv_water;
    prod.gas_lift = 5000.0 * sm3_pr_day();
    prod.potential_oil = 300.0 * sm3_pr_day();
    prod.potential_gas = 40000.0 * sm3_pr_day();
    prod.potential_water = 60.0 * sm3_pr_day();
    prod.history_oil = 90.0 * sm3_pr_day();
    prod.history_gas = 45000.0 * sm3_pr_day();
    prod.history_water = 25.0 * sm3_pr_day();

    rc_rates.injection["G_1"][Phase::WATER] = {
        .surface = 200.0 * sm3_pr_day(), .reservoir = 210.0 * rm3_pr_day(),
        .potential = 700.0 * sm3_pr_day(), .history = 250.0 * sm3_pr_day()
    };

    rc_rates.flowing_wells["G_1"] = { .producers = 3, .injectors = 2 };

    // No well data: everything comes from the master group quantities.
    auto values = out::Summary::DynamicSimulatorState{};
    values.group_and_nwrk_solution = &cfg.grp_nwrk;
    values.rc_group_rates = &rc_rates;

    writer.eval(/*report_step=*/0, /*secs_elapsed=*/0.0 * day, values, st);
    writer.eval(/*report_step=*/1, /*secs_elapsed=*/1.0 * day, values, st);

    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GVPR"), 160.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GVIR"), 210.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGLIR"), 5000.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GOPP"), 300.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGPP"), 40000.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GWPP"), 60.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GWPI"), 700.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GOPRH"), 90.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGPRH"), 45000.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GWIRH"), 250.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GOPTH"), 90.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GWITH"), 250.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GMWPR"), 3.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GMWIN"), 2.0, 1e-5);

    // Accumulated through the group tree to FIELD.
    BOOST_CHECK_CLOSE(st.get("FOPP"), 300.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get("FOPRH"), 90.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get("FMWPR"), 3.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get("FMWIN"), 2.0, 1e-5);
}

// Test that the totals built on the master group quantities apply the same
// group efficiency factors as GOPT: the group's own and its ancestors'.
// No coupled run: the quantities a reservoir coupling master would pass to
// Summary::eval() are set directly for G_3, which stands in for a master group.
// G_3 has GEFAC 0.02 and its parent G_4 GEFAC 0.03/0.04 (SUMMARY_RC_EFF_FAC.DATA).
// The exact factor depends on the schedule step, so the totals are checked
// against GOPT, which accumulates the oil rate with the cumulative factor.
BOOST_AUTO_TEST_CASE(RC_GroupTotals_EfficiencyFactors)
{
    setup cfg("test_summary_rc_eff_fac", "SUMMARY_RC_EFF_FAC.DATA", false);

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    data::ReservoirCouplingGroupRates rc_rates;
    auto& prod = rc_rates.production["G_3"];
    prod.oil = 100.0 * sm3_pr_day();
    prod.resv_oil = 110.0 * rm3_pr_day();
    prod.resv_gas = 30.0 * rm3_pr_day();
    prod.resv_water = 20.0 * rm3_pr_day();
    prod.resv = prod.resv_oil + prod.resv_gas + prod.resv_water;
    prod.history_oil = 90.0 * sm3_pr_day();
    prod.gas_lift = 5000.0 * sm3_pr_day();
    prod.potential_gas = 40000.0 * sm3_pr_day();
    rc_rates.injection["G_3"][Phase::WATER] = {
        .surface = 200.0 * sm3_pr_day(), .reservoir = 210.0 * rm3_pr_day(),
        .potential = 0.0, .history = 0.0
    };

    // No well data: everything comes from the master group quantities.
    auto values = out::Summary::DynamicSimulatorState{};
    values.group_and_nwrk_solution = &cfg.grp_nwrk;
    values.rc_group_rates = &rc_rates;

    writer.eval(/*report_step=*/0, /*secs_elapsed=*/0.0 * day, values, st);
    writer.eval(/*report_step=*/1, /*secs_elapsed=*/1.0 * day, values, st);

    // The rates do not include the group's own efficiency factor.
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GOPR"), 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GVPR"), 160.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GVIR"), 210.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GOPRH"), 90.0, 1e-5);

    // GGLIR is a rate: no efficiency factor of the group or its ancestors.
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GGLIR"), 5000.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GGPP"), 40000.0, 1e-5);
    // G_3's own factor scales its contribution to G_4 (GEFAC 0.02), as for GOPR.
    BOOST_CHECK_CLOSE(st.get_group_var("G_4", "GGLIR"), 5000.0 * 0.02, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_4", "GGPP"), 40000.0 * 0.02, 1e-5);
    BOOST_CHECK_CLOSE(st.get("FGLIR"), 5000.0 * 0.02 * 0.03, 1e-5);

    // The totals include it, and the factor is not 1 here.
    const double gopt = st.get_group_var("G_3", "GOPT");
    BOOST_CHECK(gopt > 0.0);
    BOOST_CHECK(gopt < 0.5 * 100.0);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GVPT"), gopt * 160.0 / 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GVIT"), gopt * 210.0 / 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GOPTH"), gopt * 90.0 / 100.0, 1e-5);

    // Likewise at the parent group and at FIELD.
    const double gopt4 = st.get_group_var("G_4", "GOPT");
    BOOST_CHECK_CLOSE(st.get_group_var("G_4", "GVPT"), gopt4 * 160.0 / 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_4", "GVIT"), gopt4 * 210.0 / 100.0, 1e-5);
    const double fopt = st.get("FOPT");
    BOOST_CHECK_CLOSE(st.get("FVPT"), fopt * 160.0 / 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get("FVIT"), fopt * 210.0 / 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get("FOPTH"), fopt * 90.0 / 100.0, 1e-5);
}

// Master groups and satellite groups in the same model: the satellite
// production must not hide the master group rates.
BOOST_AUTO_TEST_CASE(RC_MasterAndSatelliteGroups)
{
    setup cfg("test_summary_rc_eff_fac_sat", "SUMMARY_RC_EFF_FAC_SAT.DATA", false);

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState {
        TimeService::now(), cfg.es.runspec().udqParams().undefinedValue()
    };

    data::ReservoirCouplingGroupRates rc_rates;
    auto& prod = rc_rates.production["G_3"];
    prod.oil = 100.0 * sm3_pr_day();
    prod.potential_oil = 300.0 * sm3_pr_day();

    auto values = out::Summary::DynamicSimulatorState{};
    values.group_and_nwrk_solution = &cfg.grp_nwrk;
    values.rc_group_rates = &rc_rates;

    writer.eval(/*report_step=*/0, /*secs_elapsed=*/0.0 * day, values, st);
    writer.eval(/*report_step=*/1, /*secs_elapsed=*/1.0 * day, values, st);

    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GOPR"), 100.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_3", "GOPP"), 300.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("SAT", "GOPR"), 50.0, 1e-5);
    BOOST_CHECK_CLOSE(st.get_group_var("G_4", "GOPR"), 100.0 * 0.02, 1e-5);
    BOOST_CHECK_CLOSE(st.get("FOPR"), 50.0 + 100.0 * 0.02 * 0.03, 1e-5);
}

BOOST_AUTO_TEST_SUITE_END() // ReservoirCoupling
