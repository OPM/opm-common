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

#define BOOST_TEST_MODULE Wells
#include <boost/test/unit_test.hpp>

#include <opm/output/data/Wells.hpp>
#include <opm/output/data/Groups.hpp>
#include <opm/output/eclipse/Summary.hpp>
#include <opm/output/eclipse/Inplace.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/SummaryConfig/SummaryConfig.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Units/Units.hpp>

#include <opm/common/utility/TimeService.hpp>

#include <opm/io/eclipse/ESmry.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

#include <cctype>
#include <chrono>
#include <cstddef>
#include <ctime>
#include <exception>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

#include <tests/WorkArea.hpp>

using namespace Opm;
using rt = data::Rates::opt;

namespace {
    double sm3_pr_day()
    {
        return unit::cubic(unit::meter) / unit::day;
    }

    std::string toupper(std::string input)
    {
        for (auto& c : input) {
            const auto uc = std::toupper(static_cast<unsigned char>(c));
            c = static_cast<std::string::value_type>(uc);
        }

        return input;
    }

    bool ecl_sum_has_group_var(const EclIO::ESmry* smry,
                               const std::string&  groupname,
                               const std::string&  variable)
    {
        return smry->hasKey(variable + ':' + groupname);
    }

    double ecl_sum_get_group_var(const EclIO::ESmry* smry,
                                 const int           timeIdx,
                                 const std::string&  groupname,
                                 const std::string&  variable)
    {
        return smry->get(variable + ':' + groupname)[timeIdx];
    }

} // Anonymous namespace

namespace {

std::unique_ptr<EclIO::ESmry> readsum(const std::string& base)
{
    return std::make_unique<EclIO::ESmry>(base);
}

using p_cmode = Opm::Group::ProductionCMode;
using i_cmode = Opm::Group::InjectionCMode;

/*
 * conversion factor for whenever 'day' is the unit of measure, whereas we
 * expect input in SI units (seconds)
 */
static const int day = 24 * 60 * 60;

data::Wells result_wells()
{
    /* populate with the following pattern:
     *
     * Wells are named W_1, W_2 etc, i.e. wells are 1 indexed.
     *
     * rates on a well are populated with 10 * wellidx . type (where type is
     * 0-1-2 from owg)
     *
     * bhp is wellidx.1
     * bhp is wellidx.2
     *
     * completions are 100*wellidx . type
     */

    // conversion factor Pascal (simulator output) <-> barsa
    const double ps = 100000;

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
    rates1.set( rt::productivity_index_water, -10.9 / day );
    rates1.set( rt::productivity_index_oil, -10.11 / day );
    rates1.set( rt::productivity_index_gas, -10.12 / day );
    rates1.set( rt::well_potential_water, -10.13 / day );
    rates1.set( rt::well_potential_oil, -10.14 / day );
    rates1.set( rt::well_potential_gas, -10.15 / day );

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

    /*
      The global index assigned to the completion must be manually
      syncronized with the global index in the COMPDAT keyword in the
      input deck.
    */
    data::ConnectionFiltrate con_filtrate {0.1, 1, 3, 0.4, 1.e-9, 0.2, 0.05, 10.}; // values are not tested in this test
    data::Connection well1_comp1 { 0, crates1, 1.9, 123.4, 314.15, 0.35, 0.25, 2.718e2, 0.12345, 0.0, 1.23, 0, con_filtrate };

    /*
      The completions
    */
    data::WellFiltrate well_filtrate {0.1, 1., 0.3}; // values are not tested in this test
    data::Well well1 {
        rates1, 0.1 * ps, 0.2 * ps, 0.3 * ps, 1, 1.0,
        well_filtrate,
        ::Opm::Well::Status::OPEN,
        { {well1_comp1} },
        { { segment.segNumber, segment } },
        data::CurrentControl{}
    };
    well1.current_control.isProducer = true;
    well1.current_control.prod = ::Opm::Well::ProducerCMode::BHP;

    data::Wells wellrates;

    wellrates["OPU01"] = well1;

    return wellrates;
}

data::GroupAndNetworkValues result_group_network()
{
    data::GroupAndNetworkValues grp_nwrk;
    data::GroupConstraints cgc_group;

    cgc_group.set(p_cmode::NONE, i_cmode::VREP, i_cmode::RATE);
    grp_nwrk.groupData["TEST"].currentControl = cgc_group;

    cgc_group.set(p_cmode::ORAT, i_cmode::RESV, i_cmode::REIN);
    grp_nwrk.groupData["LOWER"].currentControl = cgc_group;

    cgc_group.set(p_cmode::GRAT, i_cmode::REIN, i_cmode::VREP);
    grp_nwrk.groupData["UPPER"].currentControl = cgc_group;

    cgc_group.set(p_cmode::NONE, i_cmode::NONE, i_cmode::NONE);
    grp_nwrk.groupData["FIELD"].currentControl = cgc_group;

    return grp_nwrk;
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

    explicit setup(std::string        case_name,
                   const std::string& path = "UDQ_ACTIONX_TEST1_U.DATA")
        : deck     { Parser{}.parseFile(path) }
        , es       { deck }
        , grid     { es.getInputGrid() }
        , schedule { deck, es, std::make_shared<Python>() }
        , config   { deck, schedule, es.fieldProps(), es.aquifer() }
        , wells    { result_wells() }
        , wbp      {}
        , grp_nwrk { result_group_network() }
        , name     { toupper(std::move(case_name)) }
        , ta       { "test_summary_group_constraints" }
    {}
};

} // Anonymous namespace

// =====================================================================

BOOST_AUTO_TEST_SUITE(Summary)
/*
 * Tests works by reading the Deck, write the summary output, then immediately
 * read it again (with ERT), and compare the read values with the input.
 */
BOOST_AUTO_TEST_CASE(group_keywords)
{
    setup cfg( "test_summary_group_constraints");

    // Force to run in a directory, to make sure the basename with
    // leading path works.
    cfg.ta.makeSubDir( "PATH" );
    cfg.name = "PATH/CASE";

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState { TimeService::now(), 0.0 };

    auto values = out::Summary::DynamicSimulatorState{};

    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    writer.eval(/* report_step = */ 0, /* secs_elapsed = */ 0.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 0, /* ministep_id = */ 0, /* isSubstep = */ false);

    writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);
    writer.add_timestep(st, /* report_step = */ 1, /* ministep_id = */ 1, /* isSubstep = */ false);

    writer.write();

    auto res = readsum( cfg.name );
    const auto* resp = res.get();

    //BOOST_CHECK( ecl_sum_has_report_step( resp, 1 ) );
    BOOST_CHECK( ecl_sum_has_group_var( resp, "TEST", "GMCTP" ) );

    // Integer flag indicating current active group control
    BOOST_CHECK_EQUAL( static_cast<int>(ecl_sum_get_group_var( resp, 1, "TEST", "GMCTP" )), 0 );
    BOOST_CHECK_EQUAL( static_cast<int>(ecl_sum_get_group_var( resp, 1, "LOWER", "GMCTW" )), 3 );
    BOOST_CHECK_EQUAL( static_cast<int>(ecl_sum_get_group_var( resp, 1, "LOWER", "GMCTP" )), 1 );

    BOOST_CHECK_EQUAL( static_cast<int>(ecl_sum_get_group_var( resp, 1, "UPPER", "GMCTP" )), 3 );
    BOOST_CHECK_EQUAL( static_cast<int>(ecl_sum_get_group_var( resp, 1, "UPPER", "GMCTW" )), 4 );
    BOOST_CHECK_EQUAL( static_cast<int>(ecl_sum_get_group_var( resp, 1, "UPPER", "GMCTG" )), 3 );
}

BOOST_AUTO_TEST_SUITE_END()

// =====================================================================

namespace {

// RUNSPEC to PROPS of the group target test decks: two cells, three phases.
std::string targetDeckStart(const std::string& unit_system)
{
    return R"(RUNSPEC
DIMENS
 2 1 1 /
)" + unit_system + R"(
OIL
GAS
WATER
TABDIMS
/
GRID
DXV
 2*100 /
DYV
 100 /
DZV
 10 /
TOPS
 2*2000 /
EQUALS
  PORO 0.30 /
  PERMX 100 /
  PERMY 100 /
  PERMZ 10 /
/
PROPS
DENSITY
  800 1000 1.05 /
)";
}

// Two injection groups, both with a GCONINJE gas and water rate target in
// the deck.  In the test G_1 plays the reservoir coupling slave group whose
// target in force is reported by the simulator; G_2 is an ordinary group.
std::string slaveGroupDeck(const std::string& unit_system)
{
    return targetDeckStart(unit_system) + R"(SUMMARY
FGIRT
GGIRT
/
GWIRT
/
SCHEDULE
GRUPTREE
  'G_1' 'FIELD' /
  'G_2' 'FIELD' /
/
GCONINJE
  'G_1' 'GAS'   'RATE' 500 /
  'G_1' 'WATER' 'RATE' 600 /
  'G_2' 'GAS'   'RATE' 200 /
  'G_2' 'WATER' 'RATE' 300 /
/
TSTEP
 2*1 /
END
)";
}

// Two production groups, both with a GCONPROD oil, water, gas and liquid
// rate limit in the deck, all of them honored ('RATE').  In the slave group
// test G_1 plays the reservoir coupling slave group; G_2 is an ordinary
// group.
std::string productionGroupDeck(const std::string& unit_system)
{
    return targetDeckStart(unit_system) + R"(SUMMARY
FOPRT
GOPRT
/
GWPRT
/
GGPRT
/
GLPRT
/
SCHEDULE
GRUPTREE
  'G_1' 'FIELD' /
  'G_2' 'FIELD' /
/
GCONPROD
  'G_1' 'ORAT' 100 200 300 400 'RATE' /
  'G_2' 'ORAT'  10  20  30  40 'RATE' /
/
TSTEP
 2*1 /
END
)";
}

struct SlaveGroupSetup
{
    Deck deck;
    EclipseState es;
    const EclipseGrid& grid;
    Schedule schedule;
    SummaryConfig config;
    data::Wells wells{};
    data::WellBlockAveragePressures wbp{};
    data::GroupAndNetworkValues grp_nwrk{};
    std::string name;
    WorkArea ta;

    explicit SlaveGroupSetup(std::string case_name, const std::string& deck_string)
        : deck     { Parser{}.parseString(deck_string) }
        , es       { deck }
        , grid     { es.getInputGrid() }
        , schedule { deck, es, std::make_shared<Python>() }
        , config   { deck, schedule, es.fieldProps(), es.aquifer() }
        , name     { toupper(std::move(case_name)) }
        , ta       { "test_summary_slave_group_target" }
    {}
};

} // Anonymous namespace

BOOST_AUTO_TEST_SUITE(SlaveGroupInjectionTarget)

// A target the simulator reports for a group through the reservoir coupling
// data is reported as that group's GGIRT/GWIRT; a group without a reported
// target gets the schedule's target.  Which groups get a report is the
// reporting simulator's decision -- a slave run reports its slave groups --
// so the evaluator itself does not check group membership.
//
// Run in both METRIC and FIELD units: the reported target is in SI and must
// come out in the summary's own unit for the phase (gas: Mscf/day in FIELD,
// not the reservoir stb/day of measure::rate).
BOOST_AUTO_TEST_CASE(reported_target_wins_over_schedule)
{
    for (const auto* unit_system : { "METRIC", "FIELD" }) {
        BOOST_TEST_CONTEXT("Unit system " << unit_system) {
            SlaveGroupSetup cfg{"SLAVE_GROUP_TARGET", slaveGroupDeck(unit_system)};

            auto writer = out::Summary {
                cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
            };

            auto st = SummaryState { TimeService::now(), 0.0 };

            auto values = out::Summary::DynamicSimulatorState{};
            values.well_solution = &cfg.wells;
            values.wbp = &cfg.wbp;
            values.group_and_nwrk_solution = &cfg.grp_nwrk;

            // Targets "in force", as the simulator reports them: SI, from
            // 1234 and 2345 in the deck's own surface-rate units.
            using M = UnitSystem::measure;
            const auto& units = cfg.es.getUnits();
            auto rc = data::ReservoirCouplingGroupRates{};
            rc.injection_targets["G_1"][Phase::GAS]   = units.to_si(M::gas_surface_rate,    1234.0);
            rc.injection_targets["G_1"][Phase::WATER] = units.to_si(M::liquid_surface_rate, 2345.0);
            values.rc_group_rates = &rc;

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

            // Reported target: comes out unchanged, in the deck's units.
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGIRT"), 1234.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GWIRT"), 2345.0, 1.0e-10);

            // Ordinary group: the schedule.
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GGIRT"), 200.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GWIRT"), 300.0, 1.0e-10);

            // FIELD shares the evaluator (FGIRT) and has no report either:
            // the schedule, which gives FIELD no gas injection target.
            BOOST_CHECK_SMALL(st.get("FGIRT"), 1.0e-10);

            // No reported target any more: back to the schedule, whatever
            // the previous evaluation left in the summary state.
            values.rc_group_rates = nullptr;

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 2.0*day, values, st);

            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGIRT"), 500.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GWIRT"), 600.0, 1.0e-10);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()

// =====================================================================

BOOST_AUTO_TEST_SUITE(GroupProductionTarget)

// The GCONPROD rate limits come out as GOPRT, GWPRT, GGPRT and GLPRT in the
// deck's own units.  Run in both METRIC and FIELD units: the gas limit is a
// gas surface rate and must come out in Mscf/day in FIELD, not in the
// reservoir rb/day of measure::rate, which differs from it by a factor of
// about 178.
BOOST_AUTO_TEST_CASE(schedule_targets_in_deck_units)
{
    for (const auto* unit_system : { "METRIC", "FIELD" }) {
        BOOST_TEST_CONTEXT("Unit system " << unit_system) {
            SlaveGroupSetup cfg{"GROUP_PRODUCTION_TARGET", productionGroupDeck(unit_system)};

            auto writer = out::Summary {
                cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
            };

            auto st = SummaryState { TimeService::now(), 0.0 };

            auto values = out::Summary::DynamicSimulatorState{};
            values.well_solution = &cfg.wells;
            values.wbp = &cfg.wbp;
            values.group_and_nwrk_solution = &cfg.grp_nwrk;

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GOPRT"), 10.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GWPRT"), 20.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GGPRT"), 30.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GLPRT"), 40.0, 1.0e-10);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()

// =====================================================================

BOOST_AUTO_TEST_SUITE(SlaveGroupProductionTarget)

// A production limit the simulator reports for a group and rate type
// through the reservoir coupling data is reported as that group's GOPRT,
// GWPRT, GGPRT or GLPRT; a rate type without a reported limit, and a group
// without any, gets the schedule's limit.  As for the injection targets,
// which groups get a report is the reporting simulator's decision.
//
// Run in both METRIC and FIELD units: the reported limit is in SI and must
// come out in the summary's own unit for the rate type.
BOOST_AUTO_TEST_CASE(reported_target_wins_over_schedule)
{
    for (const auto* unit_system : { "METRIC", "FIELD" }) {
        BOOST_TEST_CONTEXT("Unit system " << unit_system) {
            SlaveGroupSetup cfg{"SLAVE_GROUP_PRODUCTION_TARGET", productionGroupDeck(unit_system)};

            auto writer = out::Summary {
                cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
            };

            auto st = SummaryState { TimeService::now(), 0.0 };

            auto values = out::Summary::DynamicSimulatorState{};
            values.well_solution = &cfg.wells;
            values.wbp = &cfg.wbp;
            values.group_and_nwrk_solution = &cfg.grp_nwrk;

            // Limits "in force" for the oil and gas rate types only, as the
            // simulator reports them: SI, from 1234 and 3456 in the deck's
            // own surface-rate units.
            using M = UnitSystem::measure;
            using CMode = Group::ProductionCMode;
            const auto& units = cfg.es.getUnits();
            auto rc = data::ReservoirCouplingGroupRates{};
            rc.production_targets["G_1"][CMode::ORAT] = units.to_si(M::liquid_surface_rate, 1234.0);
            rc.production_targets["G_1"][CMode::GRAT] = units.to_si(M::gas_surface_rate,    3456.0);
            values.rc_group_rates = &rc;

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

            // Reported limits: come out unchanged, in the deck's units.
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GOPRT"), 1234.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGPRT"), 3456.0, 1.0e-10);

            // Rate types without a reported limit: the schedule.
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GWPRT"), 200.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GLPRT"), 400.0, 1.0e-10);

            // Ordinary group: the schedule.
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GOPRT"), 10.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GGPRT"), 30.0, 1.0e-10);

            // FIELD shares the evaluator (FOPRT) and has no report either:
            // the schedule, which gives FIELD no oil limit.
            BOOST_CHECK_SMALL(st.get("FOPRT"), 1.0e-10);

            // No reported limit any more: back to the schedule, whatever the
            // previous evaluation left in the summary state.
            values.rc_group_rates = nullptr;

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 2.0*day, values, st);

            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GOPRT"), 100.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGPRT"), 300.0, 1.0e-10);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()

// =====================================================================

namespace {

// Two groups with GCONSUMP gas consumption and import, and no wells.
std::string gasConsumptionDeck(const std::string& unit_system)
{
    return targetDeckStart(unit_system) + R"(SUMMARY
FGCR
FGCT
FGSR
FGST
GGCR
/
GGIMR
/
GGSR
/
SCHEDULE
GRUPTREE
  'G_1' 'FIELD' /
  'G_2' 'FIELD' /
/
GCONSUMP
  'G_1' 800   0 /
  'G_2' 300 100 /
/
TSTEP
 2*1 /
END
)";
}

} // Anonymous namespace

BOOST_AUTO_TEST_SUITE(GroupGasConsumption)

// The gas consumption rate the simulator reports for a group, limited to
// the gas the group has, is reported as that group's GGCR and enters its
// sales rate GGSR; a group without a reported rate gets the GCONSUMP input
// of the group and its subordinate groups.  The import rate is never
// limited.
//
// Run in both METRIC and FIELD units: the reported rate is in SI and must
// come out as a gas surface rate in the summary's own unit.
BOOST_AUTO_TEST_CASE(reported_rate_wins_over_schedule)
{
    for (const auto* unit_system : { "METRIC", "FIELD" }) {
        BOOST_TEST_CONTEXT("Unit system " << unit_system) {
            SlaveGroupSetup cfg{"GROUP_GAS_CONSUMPTION", gasConsumptionDeck(unit_system)};

            auto writer = out::Summary {
                cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
            };

            auto st = SummaryState { TimeService::now(), 0.0 };

            auto values = out::Summary::DynamicSimulatorState{};
            values.well_solution = &cfg.wells;
            values.wbp = &cfg.wbp;
            values.group_and_nwrk_solution = &cfg.grp_nwrk;

            // No reported rates: the GCONSUMP input, summed up the tree.
            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st);

            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGCR"), 800.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GGCR"), 300.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get("FGCR"), 1100.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get("FGCT"), 1100.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get("FGST"), -1000.0, 1.0e-10);

            // Rates limited by the simulator, SI, from 0 and 100 in the
            // deck's own units.  G_1 has no gas, G_2 only its import.
            using M = UnitSystem::measure;
            const auto& units = cfg.es.getUnits();
            cfg.grp_nwrk.groupData["G_1"].gasConsumptionRate = 0.0;
            cfg.grp_nwrk.groupData["G_2"].gasConsumptionRate = units.to_si(M::gas_surface_rate, 100.0);
            cfg.grp_nwrk.groupData["FIELD"].gasConsumptionRate = units.to_si(M::gas_surface_rate, 100.0);

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 2.0*day, values, st);

            BOOST_CHECK_SMALL(st.get_group_var("G_1", "GGCR"), 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GGCR"), 100.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get("FGCR"), 100.0, 1.0e-10);

            // The import is not limited.
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GGIMR"), 100.0, 1.0e-10);

            // Sales: production - injection + import - consumption.
            BOOST_CHECK_SMALL(st.get_group_var("G_1", "GGSR"), 1.0e-10);
            BOOST_CHECK_SMALL(st.get_group_var("G_2", "GGSR"), 1.0e-10);
            BOOST_CHECK_SMALL(st.get("FGSR"), 1.0e-10);

            // The totals follow the limited rates.
            BOOST_CHECK_CLOSE(st.get("FGCT"), 1200.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get("FGST"), -1000.0, 1.0e-10);

            // Groups with data, but without a reported rate: the GCONSUMP
            // input again.
            for (auto& groupData : cfg.grp_nwrk.groupData) {
                groupData.second.gasConsumptionRate.reset();
            }

            writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 3.0*day, values, st);

            BOOST_CHECK_CLOSE(st.get_group_var("G_1", "GGCR"), 800.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get_group_var("G_2", "GGCR"), 300.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get("FGCR"), 1100.0, 1.0e-10);
            BOOST_CHECK_CLOSE(st.get("FGCT"), 2300.0, 1.0e-10);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()

// =====================================================================

BOOST_AUTO_TEST_SUITE(WellListGroupVectors)

namespace {

// Three producers in two groups.  The well list '*WL_PR' initially holds
// P1 from G1 and P2 from G2 and gets P3 from G2 in the second report step.
// G1 has an efficiency factor of 0.5 and P2 an efficiency factor of 0.8.
//
// The UDQ requires GGPR for the well list, which the SUMMARY section does
// not request.
std::string wellListDeck()
{
    return targetDeckStart("METRIC") + R"(SUMMARY
GOPR
  '*WL_PR' 'G1' /
GOPT
  '*WL_PR' /
GGOR
  '*WL_PR' /
GSGT
  '*WL_PR' /
SCHEDULE
GRUPTREE
  'G1' 'FIELD' /
  'G2' 'FIELD' /
/
WELSPECS
  'P1' 'G1' 1 1 1* 'OIL' /
  'P2' 'G2' 2 1 1* 'OIL' /
  'P3' 'G2' 2 1 1* 'OIL' /
/
COMPDAT
  'P1' 1 1 1 1 'OPEN' 1* 1* 0.5 /
  'P2' 2 1 1 1 'OPEN' 1* 1* 0.5 /
/
GEFAC
  'G1' 0.5 /
/
WEFAC
  'P2' 0.8 /
/
WLIST
  '*WL_PR' 'NEW' 'P1' 'P2' /
/
UDQ
DEFINE FUGPR_T1 GGPR '*WL_PR' /
DEFINE FUGPT_T1 GGPT '*WL_PR' /
/
TSTEP
 1 /
WLIST
  '*WL_PR' 'ADD' 'P3' /
/
TSTEP
 1 /
END
)";
}

data::Wells wellListResults()
{
    auto producer = [](const double oil, const double gas)
    {
        auto well = data::Well{};
        well.rates.set(rt::oil, -oil*sm3_pr_day());
        well.rates.set(rt::gas, -gas*sm3_pr_day());
        well.rates.set(rt::wat, 0.0);
        return well;
    };

    auto wells = data::Wells{};
    wells["P1"] = producer(100.0, 1000.0);
    wells["P2"] = producer(200.0, 4000.0);
    wells["P3"] = producer(400.0,    0.0);

    return wells;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(accumulate_over_well_list)
{
    SlaveGroupSetup cfg{"WELL_LIST_GROUP_VECTORS", wellListDeck()};
    cfg.wells = wellListResults();

    auto writer = out::Summary {
        cfg.config, cfg.es, cfg.grid, cfg.schedule, cfg.name
    };

    auto st = SummaryState { TimeService::now(), 0.0 };

    auto values = out::Summary::DynamicSimulatorState{};
    values.well_solution = &cfg.wells;
    values.wbp = &cfg.wbp;
    values.group_and_nwrk_solution = &cfg.grp_nwrk;

    BOOST_REQUIRE_NO_THROW(writer.eval(/* report_step = */ 1, /* secs_elapsed = */ 1.0*day, values, st));

    // Rate-type group level vector applied to a well list get well
    // level efficiency factors only.  Cumulative group level vectors
    // applied to a well list get the full chain of efficiency factors.
    //
    // Rate:
    //   P1: 100, P2: 200 * 0.8 (oil)
    //   P1: 1000, P2: 4000 * 0.8 (gas)
    //
    // Cumulative:
    //   P1: 100 * 0.5 (GEFAC G1), P2: 200 * 0.8 (WEFAC P2) (oil)
    //   P1: 1000 * 0.5 (GEFAC G1), P2: 4000 * 0.8 (WEFAC P2) (gas)
    const auto gopr_1 = 100.0 + 200.0*0.8;
    const auto ggpr_1 = 1000.0 + 4000.0*0.8;
    const auto gopt_1 = 100.0*0.5 + 200.0*0.8;
    const auto ggpt_1 = 1000.0*0.5 + 4000.0*0.8;

    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GOPR"), gopr_1, 1.0e-8);
    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GOPT"), gopt_1 * 1.0, 1.0e-8);
    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GGOR"), ggpr_1 / gopr_1, 1.0e-8);
    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GGPT"), ggpt_1 * 1.0, 1.0e-8);

    // Ordinary group G1 does not apply its own efficiency factor to rates.
    BOOST_CHECK_CLOSE(st.get_group_var("G1", "GOPR"), 100.0, 1.0e-8);

    // Requested only by the UDQ.
    BOOST_REQUIRE_MESSAGE(st.has_group_var("*WL_PR", "GGPR"),
                          R"(UDQ must make "GGPR:*WL_PR" available)");
    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GGPR"), ggpr_1, 1.0e-8);

    // Sales gas total: production less injection, no GCONSUMP for a list.
    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GSGT"), ggpt_1, 1.0e-8);

    // P3 joins the well list in the second report step.
    writer.eval(/* report_step = */ 2, /* secs_elapsed = */ 2.0*day, values, st);

    const auto gopr_2 = gopr_1 + 400.0;
    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GOPR"), gopr_2, 1.0e-8);
    BOOST_CHECK_CLOSE(st.get_group_var("*WL_PR", "GOPT"), 2*gopt_1 + 1.0*400.0, 1.0e-8);
}

BOOST_AUTO_TEST_SUITE_END()
