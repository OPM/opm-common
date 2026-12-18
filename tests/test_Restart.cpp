/*
  Copyright 2014 Statoil IT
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

#define BOOST_TEST_MODULE Restart_File_IO

#include <boost/test/unit_test.hpp>

#include <opm/output/data/Cells.hpp>
#include <opm/output/data/Groups.hpp>
#include <opm/output/data/Wells.hpp>
#include <opm/output/eclipse/AggregateAquiferData.hpp>
#include <opm/output/eclipse/EclipseIO.hpp>
#include <opm/output/eclipse/RestartIO.hpp>
#include <opm/output/eclipse/RestartValue.hpp>
#include <opm/output/eclipse/VectorItems/doubhead.hpp>

#include <opm/io/eclipse/ERst.hpp>
#include <opm/io/eclipse/EclIOdata.hpp>
#include <opm/io/eclipse/OutputStream.hpp>
#include <opm/io/eclipse/RestartFileView.hpp>

#include <opm/io/eclipse/rst/state.hpp>
#include <opm/io/eclipse/rst/well.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FIPRegionStatistics.hpp>
#include <opm/input/eclipse/EclipseState/Grid/RegionSetMatcher.hpp>
#include <opm/input/eclipse/EclipseState/IOConfig/IOConfig.hpp>
#include <opm/input/eclipse/EclipseState/SummaryConfig/SummaryConfig.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Eqldims.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Schedule/Action/State.hpp>
#include <opm/input/eclipse/Schedule/MSW/SegmentMatcher.hpp>
#include <opm/input/eclipse/Schedule/MSW/WellSegments.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/ScheduleState.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQConfig.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQEnums.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQState.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>
#include <opm/input/eclipse/Schedule/Well/WellMatcher.hpp>
#include <opm/input/eclipse/Schedule/Well/WellTestState.hpp>

#include <opm/input/eclipse/Units/Units.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Utility/Functional.hpp>

#include <opm/common/utility/TimeService.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/InputErrorAction.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <tests/WorkArea.hpp>

using namespace Opm;

namespace {
    int ecl_file_get_num_named_kw(Opm::EclIO::ERst&  rst,
                                  const std::string& kw)
    {
        return std::accumulate(rst.listOfReportStepNumbers().begin(),
                               rst.listOfReportStepNumbers().end(), 0,
                               [&kw, &rst](const auto count, const auto step)
                               {
                                   const auto list = rst.listOfRstArrays(step);
                                   return count + std::ranges::count_if(list,
                                                                        [&kw](const auto& vec)
                                                                        { return std::get<0>(vec) == kw; });
                               });
    }

    EclIO::EclFile::EclEntry
    ecl_file_iget_named_kw(Opm::EclIO::ERst&  rst,
                           const std::string& kw,
                           const int          seqnum)
    {
        const auto list = rst.listOfRstArrays(seqnum);
        const auto it = std::ranges::find_if(list,
                                             [&kw](const auto& vec)
                                             { return std::get<0>(vec) == kw; });
        if (it != list.end()) {
            return *it;
        }

        return EclIO::EclFile::EclEntry{ "NoSuchKeyword", Opm::EclIO::eclArrType::MESS, 0 };
    }

    EclIO::eclArrType ecl_kw_get_type(const EclIO::EclFile::EclEntry& vec)
    {
        return std::get<1>(vec);
    }

data::GroupAndNetworkValues mkGroups()
{
    return {};
}

data::Wells mkWells()
{
    data::Rates r1, r2, rc1, rc2, rc3;
    r1.set( data::Rates::opt::wat, 5.67 );
    r1.set( data::Rates::opt::oil, 6.78 );
    r1.set( data::Rates::opt::gas, 7.89 );

    r2.set( data::Rates::opt::wat, 8.90 );
    r2.set( data::Rates::opt::oil, 9.01 );
    r2.set( data::Rates::opt::gas, 10.12 );

    rc1.set( data::Rates::opt::wat, 20.41 );
    rc1.set( data::Rates::opt::oil, 21.19 );
    rc1.set( data::Rates::opt::gas, 22.41 );

    rc2.set( data::Rates::opt::wat, 23.19 );
    rc2.set( data::Rates::opt::oil, 24.41 );
    rc2.set( data::Rates::opt::gas, 25.19 );

    rc3.set( data::Rates::opt::wat, 26.41 );
    rc3.set( data::Rates::opt::oil, 27.19 );
    rc3.set( data::Rates::opt::gas, 28.41 );

    data::Well w1, w2;
    w1.rates = r1;
    w1.thp = 1.0;
    w1.bhp = 1.23;
    w1.temperature = 3.45;
    w1.control = 1;

    /*
     *  the completion keys (active indices) and well names correspond to the
     *  input deck. All other entries in the well structures are arbitrary.
     */

    const auto lgr_grid = 0;

    Opm::data::ConnectionFiltrate con_filtrate {0.1, 1, 3, 0.4, 1.e-9, 0.2, 0.05, 10.}; // values are not used in this test
    w1.connections.push_back( { 88, rc1, 30.45, 123.4, 543.21, 0.62, 0.15, 1.0e3, 1.234, 0.0, 1.23, lgr_grid, con_filtrate } );
    w1.connections.push_back( { 288, rc2, 33.19, 123.4, 432.1, 0.26, 0.45, 2.56, 2.345, 0.0, 0.98, lgr_grid, con_filtrate } );

    w2.rates = r2;
    w2.thp = 2.0;
    w2.bhp = 2.34;
    w2.temperature = 4.56;
    w2.control = 2;
    w2.connections.push_back( { 188, rc3, 36.22, 123.4, 256.1, 0.55, 0.0125, 314.15, 3.456, 0.0, 2.46, lgr_grid, con_filtrate } );

    {
        data::Wells wellRates;

        wellRates["OP_1"] = w1;
        wellRates["OP_2"] = w2;

        return wellRates;
    }
}

data::Solution mkSolution(int numCells)
{
    using measure = UnitSystem::measure;

    auto sol = data::Solution {
        { "PRESSURE", data::CellData { measure::pressure,    {}, data::TargetType::RESTART_SOLUTION } },
        { "TEMP",     data::CellData { measure::temperature, {}, data::TargetType::RESTART_SOLUTION } },
        { "SWAT",     data::CellData { measure::identity,    {}, data::TargetType::RESTART_SOLUTION } },
        { "SGAS",     data::CellData { measure::identity,    {}, data::TargetType::RESTART_SOLUTION } },
    };

    sol.data<double>("PRESSURE").assign( numCells, 6.0 );
    sol.data<double>("TEMP").assign( numCells, 7.0 );
    sol.data<double>("SWAT").assign( numCells, 8.0 );
    sol.data<double>("SGAS").assign( numCells, 9.0 );

    fun::iota rsi( 300.0, 300.0 + numCells );
    fun::iota rvi( 400.0, 400.0 + numCells );

    sol.insert("RS", measure::identity,
               std::vector<double>{ rsi.begin(), rsi.end() },
               data::TargetType::RESTART_SOLUTION);
    sol.insert("RV", measure::identity,
               std::vector<double>{ rvi.begin(), rvi.end() },
               data::TargetType::RESTART_SOLUTION);

    return sol;
}

data::Solution mkSolutionFIP(const int numCells)
{
    using measure = UnitSystem::measure;

    auto sol = data::Solution {
        { "PRESSURE", data::CellData { measure::pressure, {}, data::TargetType::RESTART_SOLUTION } },
        { "SWAT",     data::CellData { measure::identity, {}, data::TargetType::RESTART_SOLUTION } },
        { "SGAS",     data::CellData { measure::identity, {}, data::TargetType::RESTART_SOLUTION } },
        { "FIPOIL",   data::CellData { measure::identity, {}, data::TargetType::RESTART_SOLUTION } },
        { "FIPWAT",   data::CellData { measure::identity, {}, data::TargetType::RESTART_SOLUTION } },
        { "FIPGAS",   data::CellData { measure::identity, {}, data::TargetType::RESTART_SOLUTION } },
    };

    sol.data<double>("PRESSURE").assign(numCells, 6.0);
    sol.data<double>("SWAT").assign(numCells, 8.0);
    sol.data<double>("SGAS").assign(numCells, 9.0);
    sol.data<double>("FIPOIL").assign(numCells, 10.0);
    sol.data<double>("FIPWAT").assign(numCells, 11.0);
    sol.data<double>("FIPGAS").assign(numCells, 12.0);

    return sol;
}

Opm::SummaryState sim_state(const Opm::Schedule& sched)
{
    auto state = Opm::SummaryState {
        TimeService::now(),
        sched.back().udq().params().undefinedValue()
    };

    for (const auto& [wellName, wellPtr] : sched.back().wells) {
        for (const auto& connection : wellPtr->getConnections()) {
            state.update_conn_var(wellName, "CPR", connection.global_index() + 1, 111);
            if (wellPtr->isInjector()) {
                state.update_conn_var(wellName, "COIR", connection.global_index() + 1, 222);
                state.update_conn_var(wellName, "CGIR", connection.global_index() + 1, 333);
                state.update_conn_var(wellName, "CWIR", connection.global_index() + 1, 444);
                state.update_conn_var(wellName, "CVIR", connection.global_index() + 1, 555);

                state.update_conn_var(wellName, "COIT", connection.global_index() + 1, 222 * 2.0);
                state.update_conn_var(wellName, "CGIT", connection.global_index() + 1, 333 * 2.0);
                state.update_conn_var(wellName, "CWIT", connection.global_index() + 1, 444 * 2.0);
                state.update_conn_var(wellName, "CVIT", connection.global_index() + 1, 555 * 2.0);
            } else {
                state.update_conn_var(wellName, "COPR", connection.global_index() + 1, 666);
                state.update_conn_var(wellName, "CGPR", connection.global_index() + 1, 777);
                state.update_conn_var(wellName, "CWPR", connection.global_index() + 1, 888);
                state.update_conn_var(wellName, "CVPR", connection.global_index() + 1, 999);

                state.update_conn_var(wellName, "CGOR", connection.global_index() + 1, 777.0 / 666.0);

                state.update_conn_var(wellName, "COPT", connection.global_index() + 1, 555 * 2.0);
                state.update_conn_var(wellName, "CGPT", connection.global_index() + 1, 666 * 2.0);
                state.update_conn_var(wellName, "CWPT", connection.global_index() + 1, 777 * 2.0);
                state.update_conn_var(wellName, "CVPT", connection.global_index() + 1, 999 * 2.0);
            }
        }
    }

    state.update_well_var("OP_1", "WOPR", 1.0);
    state.update_well_var("OP_1", "WWPR", 2.0);
    state.update_well_var("OP_1", "WGPR", 3.0);
    state.update_well_var("OP_1", "WVPR", 4.0);
    state.update_well_var("OP_1", "WOPT", 10.0);
    state.update_well_var("OP_1", "WWPT", 20.0);
    state.update_well_var("OP_1", "WGPT", 30.0);
    state.update_well_var("OP_1", "WVPT", 40.0);
    state.update_well_var("OP_1", "WWIR", 0.0);
    state.update_well_var("OP_1", "WGIR", 0.0);
    state.update_well_var("OP_1", "WWIT", 0.0);
    state.update_well_var("OP_1", "WGIT", 0.0);
    state.update_well_var("OP_1", "WVIT", 0.0);
    state.update_well_var("OP_1", "WWCT", 0.625);
    state.update_well_var("OP_1", "WGOR", 234.5);
    state.update_well_var("OP_1", "WBHP", 314.15);
    state.update_well_var("OP_1", "WTHP", 123.45);
    state.update_well_var("OP_1", "WOPTH", 345.6);
    state.update_well_var("OP_1", "WWPTH", 456.7);
    state.update_well_var("OP_1", "WGPTH", 567.8);
    state.update_well_var("OP_1", "WWITH", 0.0);
    state.update_well_var("OP_1", "WGITH", 0.0);
    state.update_well_var("OP_1", "WGVIR", 0.0);
    state.update_well_var("OP_1", "WWVIR", 0.0);

    state.update_well_var("OP_2", "WOPR", 0.0);
    state.update_well_var("OP_2", "WWPR", 0.0);
    state.update_well_var("OP_2", "WGPR", 0.0);
    state.update_well_var("OP_2", "WVPR", 0.0);
    state.update_well_var("OP_2", "WOPT", 0.0);
    state.update_well_var("OP_2", "WWPT", 0.0);
    state.update_well_var("OP_2", "WGPT", 0.0);
    state.update_well_var("OP_2", "WVPT", 0.0);
    state.update_well_var("OP_2", "WWIR", 100.0);
    state.update_well_var("OP_2", "WGIR", 200.0);
    state.update_well_var("OP_2", "WWIT", 1000.0);
    state.update_well_var("OP_2", "WGIT", 2000.0);
    state.update_well_var("OP_2", "WVIT", 1234.5);
    state.update_well_var("OP_2", "WWCT", 0.0);
    state.update_well_var("OP_2", "WGOR", 0.0);
    state.update_well_var("OP_2", "WBHP", 400.6);
    state.update_well_var("OP_2", "WTHP", 234.5);
    state.update_well_var("OP_2", "WOPTH", 0.0);
    state.update_well_var("OP_2", "WWPTH", 0.0);
    state.update_well_var("OP_2", "WGPTH", 0.0);
    state.update_well_var("OP_2", "WWITH", 1515.0);
    state.update_well_var("OP_2", "WGITH", 3030.0);
    state.update_well_var("OP_2", "WGVIR", 1234.0);
    state.update_well_var("OP_2", "WWVIR", 4321.0);

    state.update_well_var("OP_3", "WOPR", 11.0);
    state.update_well_var("OP_3", "WWPR", 12.0);
    state.update_well_var("OP_3", "WGPR", 13.0);
    state.update_well_var("OP_3", "WVPR", 14.0);
    state.update_well_var("OP_3", "WOPT", 110.0);
    state.update_well_var("OP_3", "WWPT", 120.0);
    state.update_well_var("OP_3", "WGPT", 130.0);
    state.update_well_var("OP_3", "WVPT", 140.0);
    state.update_well_var("OP_3", "WWIR", 0.0);
    state.update_well_var("OP_3", "WGIR", 0.0);
    state.update_well_var("OP_3", "WWIT", 0.0);
    state.update_well_var("OP_3", "WGIT", 0.0);
    state.update_well_var("OP_3", "WVIT", 0.0);
    state.update_well_var("OP_3", "WWCT", 0.0625);
    state.update_well_var("OP_3", "WGOR", 1234.5);
    state.update_well_var("OP_3", "WBHP", 314.15);
    state.update_well_var("OP_3", "WTHP", 246.9);
    state.update_well_var("OP_3", "WOPTH", 2345.6);
    state.update_well_var("OP_3", "WWPTH", 3456.7);
    state.update_well_var("OP_3", "WGPTH", 4567.8);
    state.update_well_var("OP_3", "WWITH", 0.0);
    state.update_well_var("OP_3", "WGITH", 0.0);
    state.update_well_var("OP_3", "WGVIR", 0.0);
    state.update_well_var("OP_3", "WWVIR", 43.21);

    state.update_group_var("OP", "GOPR" ,     110.0);
    state.update_group_var("OP", "GWPR" ,     120.0);
    state.update_group_var("OP", "GGPR" ,     130.0);
    state.update_group_var("OP", "GVPR" ,     140.0);
    state.update_group_var("OP", "GOPT" ,    1100.0);
    state.update_group_var("OP", "GWPT" ,    1200.0);
    state.update_group_var("OP", "GGPT" ,    1300.0);
    state.update_group_var("OP", "GVPT" ,    1400.0);
    state.update_group_var("OP", "GWIR" , -   256.0);
    state.update_group_var("OP", "GGIR" , - 65536.0);
    state.update_group_var("OP", "GWIT" ,   31415.9);
    state.update_group_var("OP", "GGIT" ,   27182.8);
    state.update_group_var("OP", "GVIT" ,   44556.6);
    state.update_group_var("OP", "GWCT" ,       0.625);
    state.update_group_var("OP", "GGOR" ,    1234.5);
    state.update_group_var("OP", "GGVIR",     123.45);
    state.update_group_var("OP", "GWVIR",    1234.56);
    state.update_group_var("OP", "GOPTH",    5678.90);
    state.update_group_var("OP", "GWPTH",    6789.01);
    state.update_group_var("OP", "GGPTH",    7890.12);
    state.update_group_var("OP", "GWITH",    8901.23);
    state.update_group_var("OP", "GGITH",    9012.34);
    state.update_group_var("OP", "GGCT" ,     234.567);
    state.update_group_var("OP", "GGIMT",     345.678);

    state.update("FOPR" ,     1100.0);
    state.update("FWPR" ,     1200.0);
    state.update("FGPR" ,     1300.0);
    state.update("FVPR" ,     1400.0);
    state.update("FOPT" ,    11000.0);
    state.update("FWPT" ,    12000.0);
    state.update("FGPT" ,    13000.0);
    state.update("FVPT" ,    14000.0);
    state.update("FWIR" , -   2560.0);
    state.update("FGIR" , - 655360.0);
    state.update("FWIT" ,   314159.2);
    state.update("FGIT" ,   271828.1);
    state.update("FVIT" ,   445566.77);
    state.update("FWCT" ,        0.625);
    state.update("FGOR" ,     1234.5);
    state.update("FOPTH",    56789.01);
    state.update("FWPTH",    67890.12);
    state.update("FGPTH",    78901.23);
    state.update("FWITH",    89012.34);
    state.update("FGITH",    90123.45);
    state.update("FGCT" ,     2345.67);
    state.update("FGIMT",     3456.78);
    state.update("FGVIR",     1234.56);
    state.update("FWVIR",    12345.67);

    return state;
}

struct Setup
{
    EclipseState es;
    const EclipseGrid& grid;
    Schedule schedule;
    SummaryConfig summary_config;

    explicit Setup(const char* path)
        : Setup { Parser{}.parseFile(path) }
    {}

    explicit Setup(const Deck& deck)
        : es             { deck }
        , grid           { es.getInputGrid() }
        , schedule       { deck, es, std::make_shared<Python>() }
        , summary_config { deck, schedule, es.fieldProps(), es.aquifer() }
    {
        es.getIOConfig().setEclCompatibleRST(false);
    }
};

RestartValue
first_sim(const Setup&         setup,
          const Action::State& action_state,
          SummaryState&        st,
          UDQState&            udq_state,
          bool                 write_double)
{
    WellTestState wtest_state;
    EclipseIO eclWriter(setup.es, setup.grid, setup.schedule, setup.summary_config);

    const auto num_cells = setup.grid.getNumActive( );
    const int report_step = 1;
    const auto start_time = setup.schedule.getStartTime();
    const auto first_step = setup.schedule.simTime(report_step);

    const auto sol = mkSolution(num_cells);
    const auto wells = mkWells();
    const auto groups = mkGroups();
    const auto& udq = setup.schedule.getUDQConfig(report_step);
    auto segmentMatcherFactory = []() { return std::make_unique<SegmentMatcher>(ScheduleState{}); };
    auto regionSetMatcherFactory = []() { return std::make_unique<RegionSetMatcher>(FIPRegionStatistics {}); };

    udq.eval(report_step,
             setup.schedule.wellMatcher(report_step),
             setup.schedule[report_step].group_order(),
             segmentMatcherFactory,
             regionSetMatcherFactory,
             st, udq_state);

    RestartValue restart_value(sol, wells, groups, {});
    eclWriter.writeTimeStep(action_state,
                            wtest_state,
                            st,
                            udq_state,
                            report_step,
                            false,
                            std::chrono::duration<double> { first_step - start_time }.count(),
                            restart_value,
                            write_double);

    return restart_value;
}

RestartValue
second_sim(const Setup&                   setup,
           Action::State&                 action_state,
           SummaryState&                  summary_state,
           const std::vector<RestartKey>& solution_keys)
{
    EclipseIO writer(setup.es, setup.grid, setup.schedule, setup.summary_config);
    return writer.loadRestart(action_state, summary_state, solution_keys);
}

void compare(const RestartValue&            fst,
             const RestartValue&            snd,
             const std::vector<RestartKey>& solution_keys)
{
    for (const auto& value : solution_keys) {
        auto tol = 0.00001;
        const auto& key = value.key;

        if (key == "TEMP") {
            tol *= 10.0;
        }

        auto first = fst.solution.data<double>(key).begin();
        auto second = snd.solution.data<double>(key).begin();

        for (; first != fst.solution.data<double>(key).end(); ++first, ++second) {
            BOOST_CHECK_CLOSE(*first, *second, tol);
        }
    }
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(EclipseReadWriteWellStateData)
{
    const std::vector<RestartKey> keys {
        {"PRESSURE" , UnitSystem::measure::pressure},
        {"SWAT" , UnitSystem::measure::identity},
        {"SGAS" , UnitSystem::measure::identity},
        {"TEMP" , UnitSystem::measure::temperature},
    };

    WorkArea test_area("test_restart");
    test_area.copyIn("BASE_SIM.DATA");
    test_area.copyIn("RESTART_SIM.DATA");

    Setup base_setup("BASE_SIM.DATA");
    auto st = sim_state(base_setup.schedule);
    Action::State action_state;
    UDQState udq_state(19);
    const auto state1 = first_sim( base_setup , action_state, st, udq_state, false );

    Setup restart_setup("RESTART_SIM.DATA");
    const auto state2 = second_sim( restart_setup , action_state, st , keys );
    compare(state1, state2 , keys);

    BOOST_CHECK_THROW( second_sim( restart_setup, action_state, st, {{"SOIL", UnitSystem::measure::pressure}} ) , std::runtime_error );
    BOOST_CHECK_THROW( second_sim( restart_setup, action_state, st, {{"SOIL", UnitSystem::measure::pressure, true}}) , std::runtime_error );
}

BOOST_AUTO_TEST_CASE(ECL_FORMATTED)
{
    namespace OS = ::Opm::EclIO::OutputStream;

    WorkArea test_area("test_Restart");
    test_area.copyIn("BASE_SIM.DATA");

    Setup base_setup("BASE_SIM.DATA");
    auto& io_config = base_setup.es.getIOConfig();
    {
        auto num_cells = base_setup.grid.getNumActive( );
        auto cells = mkSolution( num_cells );
        auto wells = mkWells();
        auto groups = mkGroups();
        auto sumState = sim_state(base_setup.schedule);
        auto udqState = UDQState{1};
        auto aquiferData = std::optional<Opm::RestartIO::Helpers::AggregateAquiferData>{std::nullopt};
        Action::State action_state;
        WellTestState wtest_state;
        {
            RestartValue restart_value(cells, wells, groups, {});

            io_config.setEclCompatibleRST( false );
            restart_value.addExtra("EXTRA", UnitSystem::measure::pressure, std::vector<double>{10.0,1.0,2.0,3.0});

            const auto outputDir = test_area.currentWorkingDirectory();

            {
                const auto seqnum = 1;
                auto rstFile = OS::Restart {
                    OS::ResultSet{ outputDir, "OPM_FILE" }, seqnum,
                    OS::Formatted{ false }, OS::Unified{ true }
                };

                RestartIO::save(rstFile, seqnum,
                                100,
                                restart_value,
                                base_setup.es,
                                base_setup.grid,
                                base_setup.schedule,
                                action_state,
                                wtest_state,
                                sumState,
                                udqState,
                                aquiferData,
                                true);
            }

            {
                const auto rstFile = ::Opm::EclIO::OutputStream::
                    outputFileName({outputDir, "OPM_FILE"}, "UNRST");

                EclIO::ERst rst{ rstFile };

                BOOST_CHECK_MESSAGE(rst.hasKey("SWAT"), "Restart file must have SWAT vector");
                BOOST_CHECK_MESSAGE(rst.hasKey("EXTRA"), "Restart file must have EXTRA vector");
            }

            io_config.setEclCompatibleRST( true );
            {
                const auto seqnum = 1;
                auto rstFile = OS::Restart {
                    OS::ResultSet{ outputDir, "ECL_FILE" }, seqnum,
                    OS::Formatted{ false }, OS::Unified{ true }
                };

                RestartIO::save(rstFile, seqnum,
                                100,
                                restart_value,
                                base_setup.es,
                                base_setup.grid,
                                base_setup.schedule,
                                action_state,
                                wtest_state,
                                sumState,
                                udqState,
                                aquiferData,
                                true);
            }

            {
                const auto rstFile = ::Opm::EclIO::OutputStream::
                    outputFileName({outputDir, "ECL_FILE"}, "UNRST");

                EclIO::ERst rst{ rstFile };

                BOOST_CHECK_MESSAGE(rst.hasKey("SWAT"), "Restart file must have SWAT vector");
                BOOST_CHECK_MESSAGE(!rst.hasKey("EXTRA"), "Restart file must NOT have EXTRA vector");
            }
        }
    }
}

namespace {

void compare_equal(const RestartValue&            fst,
                   const RestartValue&            snd,
                   const std::vector<RestartKey>& keys)
{
    for (const auto& value : keys) {
        const std::string& key = value.key;
        auto first = fst.solution.data<double>(key).begin();
        auto second = snd.solution.data<double>(key).begin();

        for (; first != fst.solution.data<double>(key).end(); ++first, ++second) {
            BOOST_CHECK_EQUAL(*first, *second);
        }
    }
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(EclipseReadWriteWellStateData_double)
{
    /*
      Observe that the purpose of this test is to verify that with
      write_double == true we can load solution fields which are
      bitwise equal to those we stored. Unfortunately the scaling back
      and forth between SI units and output units is enough to break
      this equality for the pressure. For this test we therefor only
      consider the saturations which have identity unit.
    */
    std::vector<RestartKey> solution_keys {RestartKey("SWAT", UnitSystem::measure::identity),
                                           RestartKey("SGAS", UnitSystem::measure::identity)};

    WorkArea test_area("test_Restart");
    test_area.copyIn("RESTART_SIM.DATA");
    test_area.copyIn("BASE_SIM.DATA");
    Setup base_setup("BASE_SIM.DATA");
    auto st = sim_state(base_setup.schedule);
    Action::State action_state;
    UDQState udq_state(1);

    auto state1 = first_sim( base_setup , action_state, st, udq_state, true);
    Setup restart_setup("RESTART_SIM.DATA");

    auto state2 = second_sim( restart_setup, action_state, st, solution_keys );
    compare_equal( state1 , state2 , solution_keys);
}

BOOST_AUTO_TEST_CASE(WriteWrongSolutionSize)
{
    namespace OS = ::Opm::EclIO::OutputStream;

    WorkArea test_area("test_Restart");
    test_area.copyIn("BASE_SIM.DATA");
    test_area.copyIn("RESTART_SIM.DATA");
    Setup setup("BASE_SIM.DATA");
    {
        auto num_cells = setup.grid.getNumActive( ) + 1;
        auto cells = mkSolution( num_cells );
        auto wells = mkWells();
        auto groups = mkGroups();
        Opm::SummaryState sumState(TimeService::now(), 0.0);
        Opm::Action::State action_state;
        Opm::UDQState udq_state(19);
        Opm::WellTestState wtest_state;
        auto aquiferData = std::optional<Opm::RestartIO::Helpers::AggregateAquiferData>{std::nullopt};

        const auto seqnum = 1;
        auto rstFile = OS::Restart {
            OS::ResultSet { test_area.currentWorkingDirectory(), "FILE" }, seqnum,
            OS::Formatted { false }, OS::Unified { true }
        };

        BOOST_CHECK_THROW( RestartIO::save(rstFile, seqnum,
                                           100,
                                           RestartValue(cells, wells, groups, {}),
                                           setup.es,
                                           setup.grid ,
                                           setup.schedule,
                                           action_state,
                                           wtest_state,
                                           sumState,
                                           udq_state,
                                           aquiferData),
                           std::runtime_error);
    }
}

BOOST_AUTO_TEST_CASE(ExtraData_KEYS)
{
    Setup setup("BASE_SIM.DATA");
    auto num_cells = setup.grid.getNumActive( );
    auto cells = mkSolution( num_cells );
    auto wells = mkWells();
    auto groups = mkGroups();
    RestartValue restart_value(cells, wells, groups, {});

    BOOST_CHECK_THROW( restart_value.addExtra("TOO-LONG-KEY", std::vector{0.0,1.0,2.0}), std::runtime_error);

    // Keys must be unique
    restart_value.addExtra("KEY", std::vector{0.0,1.0,1.0});
    BOOST_CHECK_THROW( restart_value.addExtra("KEY", std::vector{0.0,1.0,1.0}), std::runtime_error);

    /* The keys must be unique across solution and extra_data */
    BOOST_CHECK_THROW( restart_value.addExtra("PRESSURE", std::vector{0.0,1.0}), std::runtime_error);

    /* Must avoid using reserved keys like 'LOGIHEAD' */
    BOOST_CHECK_THROW( restart_value.addExtra("LOGIHEAD", std::vector{0.0,1.0}), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(ExtraData_content)
{
    namespace OS = ::Opm::EclIO::OutputStream;

    WorkArea test_area("test_Restart");
    test_area.copyIn("BASE_SIM.DATA");
    test_area.copyIn("RESTART_SIM.DATA");
    Setup setup("BASE_SIM.DATA");
    {
        Action::State action_state;
        WellTestState wtest_state;
        UDQState udq_state(10);
        auto num_cells = setup.grid.getNumActive( );
        auto cells = mkSolution( num_cells );
        auto wells = mkWells();
        auto groups = mkGroups();
        auto aquiferData = std::optional<Opm::RestartIO::Helpers::AggregateAquiferData>{std::nullopt};
        const auto& units = setup.es.getUnits();
        {
            RestartValue restart_value(cells, wells, groups, {});
            SummaryState st(TimeService::now(), 0.0);
            const auto sumState = sim_state(setup.schedule);

            restart_value.addExtra("EXTRA", UnitSystem::measure::pressure, std::vector<double>{10.0,1.0,2.0,3.0});

            const auto outputDir = test_area.currentWorkingDirectory();

            {
                const auto seqnum = 1;
                auto rstFile = OS::Restart {
                    OS::ResultSet { outputDir, "FILE" }, seqnum,
                    OS::Formatted { false }, OS::Unified{ true }
                };

                RestartIO::save(rstFile, seqnum,
                                100,
                                restart_value,
                                setup.es,
                                setup.grid,
                                setup.schedule,
                                action_state,
                                wtest_state,
                                sumState,
                                udq_state,
                                aquiferData);
            }

            const auto rstFile = ::Opm::EclIO::OutputStream::
                outputFileName({outputDir, "FILE"}, "UNRST");

            {
                EclIO::ERst rst{ rstFile };
                BOOST_CHECK_MESSAGE( rst.hasKey("EXTRA"), "Restart file is expexted to have EXTRA vector");

                const auto& ex = rst.getRestartData<double>("EXTRA", 1, 0);
                BOOST_CHECK_CLOSE( 10 , units.to_si( UnitSystem::measure::pressure, ex[0] ), 0.00001);
                BOOST_CHECK_CLOSE( units.from_si( UnitSystem::measure::pressure, 3), ex[3], 0.00001);
            }

            BOOST_CHECK_THROW( RestartIO::load( rstFile , 1 , action_state, st, {}, setup.es, setup.grid , setup.schedule,
                                                {{"NOT-THIS", UnitSystem::measure::identity, true}}) , std::runtime_error );
            {
                const auto rst_value = RestartIO::load(rstFile , 1 , action_state, st,
                                                       /* solution_keys = */ {
                                                                              RestartKey("SWAT", UnitSystem::measure::identity),
                                                                              RestartKey("NO"  , UnitSystem::measure::identity, false)
                                                       },
                                                       setup.es, setup.grid , setup.schedule,
                                                       /* extra_keys = */ {
                                                                           {"EXTRA" , UnitSystem::measure::pressure, true}  ,
                                                                           {"EXTRA2", UnitSystem::measure::identity, false}
                                                       });

                BOOST_CHECK(!rst_value.hasExtra("EXTRA2"));
                BOOST_CHECK( rst_value.hasExtra("EXTRA"));
                BOOST_CHECK_THROW(rst_value.getExtra("EXTRA2"), std::invalid_argument);
                const auto& extraval = rst_value.getExtra("EXTRA");
                const std::vector<double> expected = {10,1,2,3};

                BOOST_CHECK_EQUAL( rst_value.solution.has("NO") , false );
                for (std::size_t i=0; i < expected.size(); i++)
                    BOOST_CHECK_CLOSE(extraval[i], expected[i], 1e-5);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(Guide_Rate_Last_Update_Time)
{
    namespace OS = ::Opm::EclIO::OutputStream;
    namespace VI = ::Opm::RestartIO::Helpers::VectorItems;

    WorkArea test_area("test_Restart");
    test_area.copyIn("BASE_SIM.DATA");
    Setup setup("BASE_SIM.DATA");

    const auto outputDir = test_area.currentWorkingDirectory();

    // Writes report step 1 of a restart file with the given time of the
    // last guide rate update, and returns the restart file name.
    const auto writeRestart = [&setup, &outputDir]
        (const std::string& baseName, const std::optional<double>& lastUpdate)
    {
        Action::State action_state;
        WellTestState wtest_state;
        UDQState udq_state(10);
        auto aquiferData = std::optional<Opm::RestartIO::Helpers::AggregateAquiferData>{};

        auto groups = mkGroups();
        groups.guideRateLastUpdate = lastUpdate;

        const auto restart_value = RestartValue {
            mkSolution(setup.grid.getNumActive()), mkWells(), groups, {}
        };

        const auto seqnum = 1;
        auto rstFile = OS::Restart {
            OS::ResultSet { outputDir, baseName }, seqnum,
            OS::Formatted { false }, OS::Unified { true }
        };

        RestartIO::save(rstFile, seqnum, 20.0*unit::day, restart_value,
                        setup.es, setup.grid, setup.schedule,
                        action_state, wtest_state, sim_state(setup.schedule),
                        udq_state, aquiferData);

        return OS::outputFileName({ outputDir, baseName }, "UNRST");
    };

    const auto loadGroups = [&setup](const std::string& rstFile)
    {
        Action::State action_state;
        SummaryState st(TimeService::now(), 0.0);

        return RestartIO::load(rstFile, 1, action_state, st,
                               { RestartKey("SWAT", UnitSystem::measure::identity) },
                               setup.es, setup.grid, setup.schedule).grp_nwrk;
    };

    // The time is written in the output unit of time (days in METRIC),
    // and read back in seconds.
    {
        const auto lastUpdate = 12.5*unit::day;
        const auto rstFile = writeRestart("GR_LAST_UPDATE", lastUpdate);

        EclIO::ERst rst{ rstFile };
        const auto& doubhead = rst.getRestartData<double>("DOUBHEAD", 1, 0);
        BOOST_CHECK_CLOSE(doubhead[VI::doubhead::GRlastUpd], 12.5, 1.0e-8);

        const auto groups = loadGroups(rstFile);
        BOOST_REQUIRE_MESSAGE(groups.guideRateLastUpdate.has_value(),
                              "Restored group data must have a "
                              "time of the last guide rate update");
        BOOST_CHECK_CLOSE(*groups.guideRateLastUpdate, lastUpdate, 1.0e-8);
    }

    // Without a known time, the item keeps OPM's default value of zero,
    // which is read back as the time zero.
    {
        const auto rstFile = writeRestart("GR_LAST_UPDATE_UNKNOWN", std::nullopt);

        EclIO::ERst rst{ rstFile };
        const auto& doubhead = rst.getRestartData<double>("DOUBHEAD", 1, 0);
        BOOST_CHECK_EQUAL(doubhead[VI::doubhead::GRlastUpd], 0.0);

        const auto groups = loadGroups(rstFile);
        BOOST_REQUIRE_MESSAGE(groups.guideRateLastUpdate.has_value(),
                              "Restored group data must have a "
                              "time of the last guide rate update");
        BOOST_CHECK_EQUAL(*groups.guideRateLastUpdate, 0.0);
    }
}

BOOST_AUTO_TEST_CASE(STORE_THPRES)
{
    namespace OS = ::Opm::EclIO::OutputStream;

    WorkArea test_area("test_Restart_THPRES");
    test_area.copyIn("BASE_SIM_THPRES.DATA");
    Setup base_setup("BASE_SIM_THPRES.DATA");
    {
        auto num_cells = base_setup.grid.getNumActive( );
        auto cells = mkSolution( num_cells );
        auto wells = mkWells();
        auto groups = mkGroups();
        auto aquiferData = std::optional<Opm::RestartIO::Helpers::AggregateAquiferData>{std::nullopt};
        const auto outputDir = test_area.currentWorkingDirectory();
        {
            RestartValue restart_value(cells, wells, groups, {});
            RestartValue restart_value2(cells, wells, groups, {});

            /* Missing THPRES data in extra container. */
            /* Because it proved to difficult to update the legacy simulators
               to pass THPRES values when writing restart files this BOOST_CHECK_THROW
               had to be disabled. The RestartIO::save() function will just log a warning.

            BOOST_CHECK_THROW( RestartIO::save("FILE.UNRST", 1 ,
                                               100,
                                               restart_value,
                                               setup.es,
                                               setup.grid,
                                               setup.schedule), std::runtime_error);
            */

            restart_value.addExtra("THRESHPR", UnitSystem::measure::pressure, std::vector<double>{0.0,1.0});
            const auto sumState = sim_state(base_setup.schedule);
            Action::State action_state;
            UDQState udq_state(99);
            WellTestState wtest_state;

            /* THPRES data has wrong size in extra container. */
            {
                const auto seqnum = 1;
                auto rstFile = OS::Restart {
                    OS::ResultSet { outputDir, "FILE" }, seqnum,
                    OS::Formatted { false }, OS::Unified { true }
                };

                BOOST_CHECK_THROW( RestartIO::save(rstFile, seqnum,
                                                   100,
                                                   restart_value,
                                                   base_setup.es,
                                                   base_setup.grid,
                                                   base_setup.schedule,
                                                   action_state,
                                                   wtest_state,
                                                   sumState,
                                                   udq_state,
                                                   aquiferData),
                                   std::runtime_error);
            }

            int num_regions = base_setup.es.getTableManager().getEqldims().getNumEquilRegions();
            std::vector<double>  thpres(num_regions * num_regions, 78);
            restart_value2.addExtra("THRESHPR", UnitSystem::measure::pressure, thpres);
            restart_value2.addExtra("EXTRA", UnitSystem::measure::pressure, thpres);

            {
                const auto seqnum = 1;
                auto rstFile = OS::Restart {
                    OS::ResultSet { outputDir, "FILE2" }, seqnum,
                    OS::Formatted { false }, OS::Unified { true }
                };

                RestartIO::save(rstFile, seqnum,
                                100,
                                restart_value2,
                                base_setup.es,
                                base_setup.grid,
                                base_setup.schedule,
                                action_state,
                                wtest_state,
                                sumState,
                                udq_state,
                                aquiferData);
            }

            {
                const auto rstFile = ::Opm::EclIO::OutputStream::
                    outputFileName({outputDir, "FILE2"}, "UNRST");

                EclIO::ERst rst(rstFile);
                std::map<std::string,int> kw_pos;

                {
                    auto i = 0;
                    for (const auto& vec : rst.listOfRstArrays(1))
                        kw_pos[ std::get<0>(vec) ] = i++;
                }

                BOOST_CHECK( kw_pos["STARTSOL"] < kw_pos["THRESHPR"] );
                BOOST_CHECK( kw_pos["THRESHPR"] < kw_pos["ENDSOL"] );
                BOOST_CHECK( kw_pos["ENDSOL"] < kw_pos["EXTRA"] );

                BOOST_CHECK_EQUAL( ecl_file_get_num_named_kw(rst, "THRESHPR"), 1);
                BOOST_CHECK_EQUAL( ecl_file_get_num_named_kw(rst, "EXTRA"), 1);
                BOOST_CHECK_MESSAGE( ecl_kw_get_type(ecl_file_iget_named_kw(rst, "THRESHPR", 1)) == EclIO::eclArrType::DOUB,
                                     R"("THRESHPR" vector must have type DOUB)");
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(Restore_Cumulatives)
{
    WorkArea wa{"test_Restart"};
    wa.copyIn("BASE_SIM.DATA");
    wa.copyIn("RESTART_SIM.DATA");
    Setup setup("BASE_SIM.DATA");

    // Write fully ECLIPSE compatible output.  This also saves cumulatives.
    setup.es.getIOConfig().setEclCompatibleRST(true);

    const auto restart_value = RestartValue {
        mkSolution(setup.grid.getNumActive()),
        mkWells(),
        mkGroups(),
        {}
    };
    const auto sumState = sim_state(setup.schedule);
    UDQState udq_state(98);
    namespace OS = ::Opm::EclIO::OutputStream;

    const auto rset   = OS::ResultSet{ wa.currentWorkingDirectory(), "FILE" };
    const auto seqnum = 1;
    {
        Action::State action_state;
        WellTestState wtest_state;
        auto aquiferData = std::optional<Opm::RestartIO::Helpers::AggregateAquiferData>{std::nullopt};
        auto rstFile = OS::Restart {
            rset, seqnum, OS::Formatted{ false }, OS::Unified{ true }
        };

        RestartIO::save(rstFile, seqnum, 100, restart_value,
                        setup.es, setup.grid, setup.schedule,
                        action_state, wtest_state, sumState, udq_state, aquiferData);
    }

    Action::State action_state;
    SummaryState rstSumState(TimeService::now(), 0.0);
    RestartIO::load(OS::outputFileName(rset, "UNRST"), seqnum, action_state, rstSumState,
                    /* solution_keys = */ {
                        RestartKey("SWAT", UnitSystem::measure::identity),
                    },
                    setup.es, setup.grid, setup.schedule,
                    /* extra_keys = */ {});

    // Verify that the restored summary state has all of its requisite
    // cumulative summary vectors.

    // Producer => W*IT{,H} saved/restored as zero (0.0)
    BOOST_CHECK(rstSumState.has("WOPT:OP_1"));
    BOOST_CHECK(rstSumState.has("WGPT:OP_1"));
    BOOST_CHECK(rstSumState.has("WWPT:OP_1"));
    BOOST_CHECK(rstSumState.has("WVPT:OP_1"));
    BOOST_CHECK(rstSumState.has("WWIT:OP_1"));
    BOOST_CHECK(rstSumState.has("WGIT:OP_1"));
    BOOST_CHECK(rstSumState.has("WVIT:OP_1"));
    BOOST_CHECK(rstSumState.has("WOPTH:OP_1"));
    BOOST_CHECK(rstSumState.has("WGPTH:OP_1"));
    BOOST_CHECK(rstSumState.has("WWPTH:OP_1"));
    BOOST_CHECK(rstSumState.has("WLPTH:OP_1"));
    BOOST_CHECK(rstSumState.has("WWITH:OP_1"));
    BOOST_CHECK(rstSumState.has("WGITH:OP_1"));

    BOOST_CHECK_CLOSE(rstSumState.get("WOPT:OP_1"), 10.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGPT:OP_1"), 30.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWPT:OP_1"), 20.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WVPT:OP_1"), 40.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWIT:OP_1"),  0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGIT:OP_1"),  0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WVIT:OP_1"),  0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WOPTH:OP_1"), 345.6, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWPTH:OP_1"), 456.7, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGPTH:OP_1"), 567.8, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WLPTH:OP_1"), 345.6 + 456.7, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWITH:OP_1"),   0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGITH:OP_1"),   0.0, 1.0e-10);

    // Gas injector => W*PT{,H} saved/restored as zero (0.0)
    BOOST_CHECK(rstSumState.has("WOPT:OP_2"));
    BOOST_CHECK(rstSumState.has("WGPT:OP_2"));
    BOOST_CHECK(rstSumState.has("WWPT:OP_2"));
    BOOST_CHECK(rstSumState.has("WVPT:OP_2"));
    BOOST_CHECK(rstSumState.has("WWIT:OP_2"));
    BOOST_CHECK(rstSumState.has("WGIT:OP_2"));
    BOOST_CHECK(rstSumState.has("WVIT:OP_2"));
    BOOST_CHECK(rstSumState.has("WOPTH:OP_2"));
    BOOST_CHECK(rstSumState.has("WGPTH:OP_2"));
    BOOST_CHECK(rstSumState.has("WWPTH:OP_2"));
    BOOST_CHECK(rstSumState.has("WLPTH:OP_2"));
    BOOST_CHECK(rstSumState.has("WWITH:OP_2"));
    BOOST_CHECK(rstSumState.has("WGITH:OP_2"));

    BOOST_CHECK_CLOSE(rstSumState.get("WOPT:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGPT:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWPT:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WVPT:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWIT:OP_2"), 1000.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGIT:OP_2"), 2000.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WVIT:OP_2"), 1234.5, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WOPTH:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGPTH:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWPTH:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WLPTH:OP_2"),    0.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WWITH:OP_2"), 1515.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("WGITH:OP_2"), 3030.0, 1.0e-10);

    // Group cumulatives saved/restored for all phases
    BOOST_CHECK(rstSumState.has("GOPT:OP"));
    BOOST_CHECK(rstSumState.has("GGPT:OP"));
    BOOST_CHECK(rstSumState.has("GWPT:OP"));
    BOOST_CHECK(rstSumState.has("GVPT:OP"));
    BOOST_CHECK(rstSumState.has("GWIT:OP"));
    BOOST_CHECK(rstSumState.has("GGIT:OP"));
    BOOST_CHECK(rstSumState.has("GVIT:OP"));
    BOOST_CHECK(rstSumState.has("GOPTH:OP"));
    BOOST_CHECK(rstSumState.has("GGPTH:OP"));
    BOOST_CHECK(rstSumState.has("GWPTH:OP"));
    BOOST_CHECK(rstSumState.has("GLPTH:OP"));
    BOOST_CHECK(rstSumState.has("GWITH:OP"));
    BOOST_CHECK(rstSumState.has("GGITH:OP"));

    BOOST_CHECK_CLOSE(rstSumState.get("GOPT:OP"),  1100.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GWPT:OP"),  1200.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GGPT:OP"),  1300.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GVPT:OP"),  1400.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GWIT:OP"), 31415.9, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GGIT:OP"), 27182.8, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GVIT:OP"), 44556.6, 1.0e-10);

    BOOST_CHECK_CLOSE(rstSumState.get("GOPTH:OP"), 5678.90, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GGPTH:OP"), 7890.12, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GWPTH:OP"), 6789.01, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GLPTH:OP"), 5678.90 + 6789.01, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GWITH:OP"), 8901.23, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GGITH:OP"), 9012.34, 1.0e-10);

    // Field cumulatives saved/restored for all phases
    BOOST_CHECK(rstSumState.has("FOPT"));
    BOOST_CHECK(rstSumState.has("FGPT"));
    BOOST_CHECK(rstSumState.has("FWPT"));
    BOOST_CHECK(rstSumState.has("FVPT"));
    BOOST_CHECK(rstSumState.has("FWIT"));
    BOOST_CHECK(rstSumState.has("FGIT"));
    BOOST_CHECK(rstSumState.has("FVIT"));
    BOOST_CHECK(rstSumState.has("FOPTH"));
    BOOST_CHECK(rstSumState.has("FGPTH"));
    BOOST_CHECK(rstSumState.has("FWPTH"));
    BOOST_CHECK(rstSumState.has("FLPTH"));
    BOOST_CHECK(rstSumState.has("FWITH"));
    BOOST_CHECK(rstSumState.has("FGITH"));

    BOOST_CHECK_CLOSE(rstSumState.get("FOPT"),  11000.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FWPT"),  12000.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FGPT"),  13000.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FVPT"),  14000.0, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FWIT"), 314159.2, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FGIT"), 271828.1, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FVIT"), 445566.77, 1.0e-10);

    BOOST_CHECK_CLOSE(rstSumState.get("FOPTH"), 56789.01, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FGPTH"), 78901.23, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FWPTH"), 67890.12, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FLPTH"), 56789.01 + 67890.12, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FWITH"), 89012.34, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FGITH"), 90123.45, 1.0e-10);

    // Field gas consumption and import totals are stored in the restart
    // file.  The field gas sales total is not stored, but is derived from
    // them and the gas production and injection totals.
    BOOST_CHECK(rstSumState.has("FGCT"));
    BOOST_CHECK(rstSumState.has("FGIMT"));
    BOOST_CHECK(rstSumState.has("FGST"));
    BOOST_CHECK(rstSumState.has("FSGT"));

    BOOST_CHECK_CLOSE(rstSumState.get("FGCT"),  2345.67, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FGIMT"), 3456.78, 1.0e-10);

    const auto expectFGST = 13000.0 - 271828.1 + 3456.78 - 2345.67;
    BOOST_CHECK_CLOSE(rstSumState.get("FGST"), expectFGST, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("FSGT"), expectFGST, 1.0e-10);

    // The same holds for each group: GGST = GGPT - GGIT + GGIMT - GGCT.
    BOOST_CHECK(rstSumState.has_group_var("OP", "GGCT"));
    BOOST_CHECK(rstSumState.has_group_var("OP", "GGIMT"));
    BOOST_CHECK(rstSumState.has_group_var("OP", "GGST"));
    BOOST_CHECK(rstSumState.has_group_var("OP", "GSGT"));

    BOOST_CHECK_CLOSE(rstSumState.get("GGCT:OP"),  234.567, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GGIMT:OP"), 345.678, 1.0e-10);

    const auto expectGGST = 1300.0 - 27182.8 + 345.678 - 234.567;
    BOOST_CHECK_CLOSE(rstSumState.get("GGST:OP"), expectGGST, 1.0e-10);
    BOOST_CHECK_CLOSE(rstSumState.get("GSGT:OP"), expectGGST, 1.0e-10);
}

namespace {

void init_st(SummaryState& st)
{
    st.update_well_var("PROD1", "WOPR", 100);
    st.update_well_var("PROD1", "WLPR", 100);
    st.update_well_var("PROD2", "WOPR", 100);
    st.update_well_var("PROD2", "WLPR", 100);
    st.update_well_var("WINJ1", "WOPR", 100);
    st.update_well_var("WINJ1", "WLPR", 100);
    st.update_well_var("WINJ2", "WOPR", 100);
    st.update_well_var("WINJ2", "WLPR", 100);

    st.update_group_var("GRP1", "GOPR", 100);
    st.update_group_var("WGRP1", "GOPR", 100);
    st.update_group_var("WGRP2", "GOPR", 100);

    st.update("FLPR", 100);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(UDQ_RESTART)
{
    const std::vector<RestartKey> keys {
        {"PRESSURE" , UnitSystem::measure::pressure},
        {"SWAT" , UnitSystem::measure::identity},
        {"SGAS" , UnitSystem::measure::identity},
    };

    WorkArea test_area("test_udq_restart");
    test_area.copyIn("UDQ_BASE.DATA");
    test_area.copyIn("UDQ_RESTART.DATA");

    Setup base_setup("UDQ_BASE.DATA");
    SummaryState st1(TimeService::now(), 0.0);
    SummaryState st2(TimeService::now(), 0.0);
    Action::State action_state;
    UDQState udq_state(1);
    init_st(st1);
    const auto state1 = first_sim(base_setup, action_state, st1, udq_state, false);

    Setup restart_setup("UDQ_RESTART.DATA");
    const auto state2 = second_sim(restart_setup, action_state, st2, keys);

    BOOST_CHECK(st1.wells() == st2.wells());
    BOOST_CHECK(st1.groups() == st2.groups());

    const auto& udq = base_setup.schedule.getUDQConfig(1);
    for (const auto& well : st1.wells()) {
        for (const auto& def : udq.definitions(UDQVarType::WELL_VAR)) {
            const auto& kw = def.keyword();

            BOOST_CHECK_EQUAL(st1.has_well_var(well, kw), st2.has_well_var(well, kw));

            if (st1.has_well_var(well, def.keyword())) {
                BOOST_CHECK_EQUAL(st1.get_well_var(well, kw), st2.get_well_var(well, kw));
            }
        }
    }

    for (const auto& group : st1.groups()) {
        for (const auto& def : udq.definitions(UDQVarType::GROUP_VAR)) {
            const auto& kw = def.keyword();

            BOOST_CHECK_EQUAL(st1.has_group_var(group, kw),
                              st2.has_group_var(group, kw));

            if (st1.has_group_var(group, def.keyword())) {
                BOOST_TEST_MESSAGE("Group Vector " << kw << " for Group " << group);
                BOOST_CHECK_EQUAL(st1.get_group_var(group, kw),
                                  st2.get_group_var(group, kw));
            }
        }
    }

    for (const auto& well : st1.wells()) {
        for (const auto& def : udq.assignments(UDQVarType::WELL_VAR)) {
            const auto& kw = def.keyword();

            BOOST_CHECK_EQUAL( st1.has_well_var(well, kw), st2.has_well_var(well, kw));

            if (st1.has_well_var(well, def.keyword())) {
                BOOST_CHECK_EQUAL(st1.get_well_var(well, kw), st2.get_well_var(well, kw));
            }
        }
    }

    for (const auto& group : st1.groups()) {
        for (const auto& def : udq.assignments(UDQVarType::GROUP_VAR)) {
            const auto& kw = def.keyword();

            BOOST_CHECK_EQUAL(st1.has_group_var(group, kw), st2.has_group_var(group, kw));

            if (st1.has_group_var(group, def.keyword())) {
                BOOST_CHECK_EQUAL(st1.get_group_var(group, kw), st2.get_group_var(group, kw));
            }
        }
    }

    for (const auto& def : udq.assignments(UDQVarType::FIELD_VAR)) {
        const auto& kw = def.keyword();

        BOOST_CHECK_EQUAL(st1.has(kw), st2.has(kw));

        if (st1.has(kw)) {
            BOOST_CHECK_EQUAL(st1.get(kw), st2.get(kw));
        }
    }

    for (const auto& def : udq.definitions(UDQVarType::FIELD_VAR)) {
        const auto& kw = def.keyword();

        BOOST_CHECK_EQUAL(st1.has(kw), st2.has(kw));

        if (st1.has(kw)) {
            BOOST_CHECK_EQUAL(st1.get(kw), st2.get(kw));
        }
    }
}

namespace {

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

Opm::data::AquiferData getFetkovichAquifer(const int aquiferID = 1)
{
    auto aquifer = Opm::data::AquiferData {
        aquiferID, 123.456, 56.78, 9.0e10, 290.0, 2515.5
    };

    auto* aquFet = aquifer.typeData.create<Opm::data::AquiferType::Fetkovich>();

    aquFet->initVolume = 1.23;
    aquFet->prodIndex = 45.67;
    aquFet->timeConstant = 890.123;

    return aquifer;
}

Opm::data::AquiferData getCarterTracyAquifer(const int aquiferID = 5)
{
    auto aquifer = Opm::data::AquiferData {
        aquiferID, 123.456, 56.78, 9.0e10, 290.0, 2515.5
    };

    auto* aquCT = aquifer.typeData.create<Opm::data::AquiferType::CarterTracy>();

    aquCT->timeConstant = 987.65;
    aquCT->influxConstant = 43.21;
    aquCT->waterDensity = 1014.5;
    aquCT->waterViscosity = 0.00318;
    aquCT->dimensionless_time = 42.0;
    aquCT->dimensionless_pressure = 2.34;

    return aquifer;
}

Opm::data::AquiferData getNumericalAquifer(const int aquiferID = 2)
{
    auto aquifer = Opm::data::AquiferData {
        aquiferID, 123.456, 56.78, 9.0e10, 290.0, 2515.5
    };

    auto* aquNum = aquifer.typeData.create<Opm::data::AquiferType::Numerical>();

    aquNum->initPressure.push_back(1.234);
    aquNum->initPressure.push_back(2.345);
    aquNum->initPressure.push_back(3.4);
    aquNum->initPressure.push_back(9.876);

    return aquifer;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(ReadWrite_CarterTracy_Data)
{
    const auto src = getCarterTracyAquifer(1729);

    BOOST_CHECK_MESSAGE(src.typeData.is<Opm::data::AquiferType::CarterTracy>(),
                        "Carter Tracy aquifer must be represented as AquiferType::CarterTracy");

    MessageBuffer buffer;
    src.write(buffer);

    auto dest = Opm::data::AquiferData{};
    dest.read(buffer);

    BOOST_CHECK_MESSAGE(src == dest, "Serialised/deserialised Carter-Tracy aquifer object must be equal to source object");
}

BOOST_AUTO_TEST_CASE(ReadWrite_Fetkovich_Data)
{
    const auto src = getFetkovichAquifer(42);

    BOOST_CHECK_MESSAGE(src.typeData.is<Opm::data::AquiferType::Fetkovich>(),
                        "Fetkovich aquifer must be represented as AquiferType::Fetkovich");

    MessageBuffer buffer;
    src.write(buffer);

    auto dest = Opm::data::AquiferData{};
    dest.read(buffer);

    BOOST_CHECK_MESSAGE(src == dest, "Serialised/deserialised Fetkovich object must be equal to source object");
}

BOOST_AUTO_TEST_CASE(ReadWrite_NumericalAquifer_Data)
{
    const auto src = getNumericalAquifer(11);

    BOOST_CHECK_MESSAGE(src.typeData.is<Opm::data::AquiferType::Numerical>(),
                        "Numeric aquifer must be represented as AquiferType::Numerical");

    MessageBuffer buffer;
    src.write(buffer);

    auto dest = Opm::data::AquiferData{};
    dest.read(buffer);

    BOOST_CHECK_MESSAGE(src == dest, "Serialised/deserialised Numerical aquifer object must be equal to source object");
}

BOOST_AUTO_TEST_CASE(ReadWrite_Guide_Rate_Last_Update)
{
    const auto withTime = [](const std::optional<double>& lastUpdate)
    {
        auto values = Opm::data::GroupAndNetworkValues{};
        values.guideRateLastUpdate = lastUpdate;
        return values;
    };

    // Merging the data of several processes keeps the earliest time.  A
    // process without a time does not clear a time read from another.
    {
        MessageBuffer buffer;
        withTime(std::nullopt).write(buffer);
        withTime(20.0*Opm::unit::day).write(buffer);
        withTime(10.0*Opm::unit::day).write(buffer);
        withTime(std::nullopt).write(buffer);

        auto dest = Opm::data::GroupAndNetworkValues{};
        for (auto i = 0; i < 4; ++i) {
            dest.read(buffer);
        }

        BOOST_REQUIRE_MESSAGE(dest.guideRateLastUpdate.has_value(),
                              "Merged data must have a time of "
                              "the last guide rate update");
        BOOST_CHECK_EQUAL(*dest.guideRateLastUpdate, 10.0*Opm::unit::day);
    }

    // The time zero is a known time.
    {
        MessageBuffer buffer;
        withTime(0.0).write(buffer);

        auto dest = Opm::data::GroupAndNetworkValues{};
        dest.read(buffer);

        BOOST_REQUIRE_MESSAGE(dest.guideRateLastUpdate.has_value(),
                              "The time zero must be read back");
        BOOST_CHECK_EQUAL(*dest.guideRateLastUpdate, 0.0);
    }

    // No time anywhere: none after merging, and none after clear().
    {
        MessageBuffer buffer;
        withTime(std::nullopt).write(buffer);

        auto dest = withTime(5.0*Opm::unit::day);
        dest.clear();
        dest.read(buffer);

        BOOST_CHECK_MESSAGE(! dest.guideRateLastUpdate.has_value(),
                            "There must be no time of the last "
                            "guide rate update");
    }
}

// The gas consumption rate of a group is optional.  Both a known rate, also
// a rate of zero, and an unknown one must be read back, and what follows in
// the buffer must still be read correctly.
BOOST_AUTO_TEST_CASE(ReadWrite_Group_Gas_Consumption_Rate)
{
    auto src = Opm::data::GroupAndNetworkValues{};
    src.groupData["G_1"].gasConsumptionRate = 12.5;
    src.groupData["G_2"].gasConsumptionRate = 0.0;
    src.groupData["G_3"].gasConsumptionRate = std::nullopt;
    src.groupData["G_4"].gasConsumptionRate = 7.25;
    src.nodeData["N_1"].pressure = 123.0;
    src.guideRateLastUpdate = 10.0*Opm::unit::day;

    MessageBuffer buffer;
    src.write(buffer);

    auto dest = Opm::data::GroupAndNetworkValues{};
    dest.read(buffer);

    BOOST_CHECK_MESSAGE(dest == src, "Group and network values must be "
                        "the same after writing and reading");
    BOOST_CHECK(dest.groupData.at("G_2").gasConsumptionRate.has_value());
    BOOST_CHECK(! dest.groupData.at("G_3").gasConsumptionRate.has_value());

    // Reading an unknown rate clears a rate already in the object.
    MessageBuffer groupBuffer;
    Opm::data::GroupData{}.write(groupBuffer);

    auto group = Opm::data::GroupData{};
    group.gasConsumptionRate = 12.5;
    group.read(groupBuffer);

    BOOST_CHECK(! group.gasConsumptionRate.has_value());
}

namespace {
    void checkAllEntriesAre(const double x,
                            std::string_view arrayName,
                            const std::vector<double>& v,
                            const double tol = 1.0e-8)
    {
        auto i = 0;
        for (const auto& vi : v) {
            BOOST_TEST_MESSAGE(arrayName << '[' << (i++) << ']');
            BOOST_CHECK_CLOSE(vi, x, tol);
        }
    }
} // Anonymous namespace

BOOST_AUTO_TEST_CASE(Fluid_In_Place)
{
    namespace OS = ::Opm::EclIO::OutputStream;

    WorkArea test_area("test_Restart");
    test_area.copyIn("BASE_SIM.DATA");

    const Setup base_setup("BASE_SIM.DATA");

    const auto num_cells = base_setup.grid.getNumActive();
    const auto cells = mkSolutionFIP(num_cells);
    const auto wells = mkWells();
    const auto groups = mkGroups();
    const auto sumState = sim_state(base_setup.schedule);
    const auto udqState = UDQState{1};
    auto aquiferData = std::optional<Opm::RestartIO::Helpers::AggregateAquiferData>{std::nullopt};
    const Action::State action_state{};
    const WellTestState wtest_state{};

    const RestartValue restart_value(cells, wells, groups, {});

    const auto outputDir = test_area.currentWorkingDirectory();

    {
        const auto seqnum = 1;

        auto rstFile = OS::Restart {
            OS::ResultSet{ outputDir, "BASE_SIM" }, seqnum,
            OS::Formatted{ false }, OS::Unified{ true }
        };

        RestartIO::save(rstFile, seqnum,
                        100,
                        restart_value,
                        base_setup.es,
                        base_setup.grid,
                        base_setup.schedule,
                        action_state,
                        wtest_state,
                        sumState,
                        udqState,
                        aquiferData,
                        true);
    }

    {
        const auto rstFile = ::Opm::EclIO::OutputStream::
            outputFileName({outputDir, "BASE_SIM"}, "UNRST");

        EclIO::ERst rst{ rstFile };

        BOOST_CHECK_MESSAGE(rst.hasKey("FIPOIL"), R"(Restart file must have "FIPOIL" vector)");
        checkAllEntriesAre(10.0, "FIPOIL", rst.getRestartData<double>("FIPOIL", 1));

        BOOST_CHECK_MESSAGE(rst.hasKey("FIPWAT"), R"(Restart file must have "FIPWAT" vector)");
        checkAllEntriesAre(11.0, "FIPWAT", rst.getRestartData<double>("FIPWAT", 1));

        BOOST_CHECK_MESSAGE(rst.hasKey("FIPGAS"), R"(Restart file must have "FIPGAS" vector)");
        checkAllEntriesAre(12.0, "FIPGAS", rst.getRestartData<double>("FIPGAS", 1));

        // SFIP* "alias" arrays must be present when the data::Solution
        // object "only" provides basic FIP* result arrays.
        BOOST_CHECK_MESSAGE(rst.hasKey("SFIPOIL"), R"(Restart file must have "SFIPOIL" vector)");
        checkAllEntriesAre(10.0, "SFIPOIL", rst.getRestartData<double>("SFIPOIL", 1));

        BOOST_CHECK_MESSAGE(rst.hasKey("SFIPWAT"), R"(Restart file must have "SFIPWAT" vector)");
        checkAllEntriesAre(11.0, "SFIPWAT", rst.getRestartData<double>("SFIPWAT", 1));

        BOOST_CHECK_MESSAGE(rst.hasKey("SFIPGAS"), R"(Restart file must have "SFIPGAS" vector)");
        checkAllEntriesAre(12.0, "SFIPGAS", rst.getRestartData<double>("SFIPGAS", 1));
    }
}

namespace {
    struct CaseIO
    {
        explicit CaseIO(const std::string& input, const std::string& caseName = "ONE-GO")
            : CaseIO { Parser{}.parseString(input), caseName }
        {}

        explicit CaseIO(const Deck& deck, const std::string& caseName)
            : es     { deck }
            , sched  { deck, es }
            , sumcfg { deck, sched, es.fieldProps(), es.aquifer() }
        {
            es.getIOConfig().setBaseName(caseName);
        }

        CaseIO(const Deck& deck, const std::string& caseName,
               const ParseContext& parseContext)
            : es     { deck }
            , sched  { makeSchedule(deck, es, parseContext) }
            , sumcfg { deck, sched, es.fieldProps(), es.aquifer() }
        {
            es.getIOConfig().setBaseName(caseName);
        }

        EclipseState  es{};
        Schedule      sched{};
        SummaryConfig sumcfg{};

    private:
        static Schedule makeSchedule(const Deck&         deck,
                                     const EclipseState& es,
                                     const ParseContext& parseContext)
        {
            auto errors = ErrorGuard{};
            return { deck, es, parseContext, errors, std::make_shared<Python>() };
        }
    };

    std::pair<data::Wells, SummaryState> dynamicStateFieldWells()
    {
        auto dyn_state = std::pair<data::Wells, SummaryState> {
            std::piecewise_construct,
            std::forward_as_tuple(),
            std::forward_as_tuple(TimeService::now(), 0.0)
        };

        using o = data::Rates::opt;

        auto& xw = dyn_state.first;

        {
            const auto wname = std::string { "W2" };

            xw[wname].rates.set(o::wat, 1.0).set(o::oil, 2.0).set(o::gas, 3.0);
            xw[wname].bhp = 213.0*unit::barsa;
        }

        {
            const auto wname = std::string { "W1" };

            xw[wname].bhp = 234.0*unit::barsa;
            xw[wname].rates
                .set(o::wat, 5.0*unit::cubic(unit::meter)/unit::day)
                .set(o::oil, 0.0*unit::cubic(unit::meter)/unit::day)
                .set(o::gas, 0.0*unit::cubic(unit::meter)/unit::day);
        }

        return dyn_state;
    }

    data::Solution reservoirStateFieldWells()
    {
        auto xr = data::Solution{};

        xr.insert("PRESSURE", UnitSystem::measure::pressure,
                  std::vector {
                      400.0*unit::barsa,
                      300.0*unit::barsa,
                      200.0*unit::barsa,
                      100.0*unit::barsa,
                  },
                  data::TargetType::RESTART_SOLUTION);

        xr.insert("SWAT", UnitSystem::measure::identity,
                  std::vector { 0.75, 0.5, 0.25, 0.10, },
                  data::TargetType::RESTART_SOLUTION);

        return xr;
    }
} // Anonymous namespace

BOOST_AUTO_TEST_CASE(RestartWellSolventData)
{
    auto cse = CaseIO { R"(RUNSPEC
OIL
WATER
GAS
SOLVENT
FIELD
DIMENS
 4 1 1 /
WELLDIMS
 2 2 2 2 /
UNIFOUT
GRID
DXV
 4*100 /
DYV
 100 /
DZV
 10 /
DEPTHZ
 10*2000 /
PERMX
 4*1 /
PERMY
 4*1 /
PERMZ
 4*1 /
PORO
 4*0.1 /
SCHEDULE
RPTRST
 BASIC=2 /
WELSPECS
 'W2' 'G1' 4 1 2000 'GAS' /
 'W1' 'G2' 1 1 2000 'GAS' /
/
COMPDAT
 'W2' 4 1 1 1 OPEN 1* 32 0.3 3000 /
 'W2' 3 1 1 1 OPEN 1* 32 0.3 3000 /
 'W1' 1 1 1 1 OPEN 1* 32 0.3 3000 /
/
WCONINJE
 'W2' GAS OPEN RATE 4000 /
 'W1' GAS STOP RATE 5000 /
/
WSOLVENT
 'W1' 0.4 /
 'W2' 1.0 /
/
TSTEP
 1 /
END
)", "SOLVENT" };

    const auto check = [&cse](const bool compatible) {
        WorkArea test_area { "save_restore_solvent" };
        cse.es.getIOConfig().setEclCompatibleRST(compatible);
        {
            auto writer = EclipseIO { cse.es, cse.es.getInputGrid(), cse.sched, cse.sumcfg };
            auto summary = SummaryState{TimeService::now(), 0.0};
            summary.update_well_var("W2", "WNIT", 1250.0);
            summary.update_well_var("W1", "WNPT", 43.5);
            summary.update_conn_var("W2", "CNIT", 4, 1200.0);
            summary.update_conn_var("W2", "CNPT", 3, 17.5);
            summary.update_group_var("G1", "GNIT", 1250.0);
            summary.update_group_var("G1", "GNPT", 17.5);
            summary.update("FNIT", 1700.0);
            summary.update("FNPT", 61.0);

            // Reverse the dynamic connection order. Rates are in SI, totals in field units.
            auto wells = data::Wells{};
            wells["W1"].dynamicStatus = Well::Status::STOP;
            auto& conns = wells["W2"].connections;
            conns.resize(2);
            conns[0].index = 2;
            conns[0].rates.set(data::Rates::opt::solvent, -0.1);
            conns[1].index = 3;
            conns[1].rates.set(data::Rates::opt::solvent, 0.8);
            writer.writeTimeStep(Action::State{}, WellTestState{}, summary,
                                 UDQState{}, 1, false, unit::day,
                                 RestartValue{reservoirStateFieldWells(), wells, {}, {}});
        }

        auto view = std::make_shared<EclIO::RestartFileView>
            (std::make_shared<EclIO::ERst>("SOLVENT.UNRST"), 1);
        BOOST_CHECK_EQUAL(view->hasKeyword<double>("OPMWSOLV"), !compatible);
        BOOST_CHECK_EQUAL(view->hasKeyword<double>("OPMCSOL"), !compatible);
        const auto state = RestartIO::RstState::load(std::move(view), cse.es.runspec(), Parser{});
        BOOST_REQUIRE_EQUAL(state.wells.size(), 2u);
        for (const auto& rstWell : state.wells) {
            const auto well = Well{rstWell, 1, 0, cse.es.tracer(), cse.es.getUnits(), std::nullopt};
            const auto expected = cse.sched.getWell(well.name(), 0).getSolventFraction();
            BOOST_CHECK_EQUAL(well.getSolventFraction(), compatible ? 0.0 : expected);
            if (well.name() == "W1") {
                BOOST_CHECK(well.getStatus() == (compatible ? Well::Status::SHUT : Well::Status::STOP));
            }
            else {
                BOOST_CHECK(well.getStatus() == Well::Status::OPEN);
            }
        }

        auto summary = SummaryState{TimeService::now(), 0.0};
        auto action = Action::State{};
        const auto restart = RestartIO::load("SOLVENT.UNRST", 1, action, summary, {},
                                             cse.es, cse.es.getInputGrid(), cse.sched, {});
        const auto& well = restart.wells.at("W2");
        for (const auto& [cell, rate] : {std::pair{2, -0.1}, std::pair{3, 0.8}}) {
            const auto* conn = well.find_connection(cell);
            BOOST_REQUIRE(conn != nullptr);
            BOOST_CHECK_CLOSE(conn->rates.get(data::Rates::opt::solvent, 0.0),
                              compatible ? 0.0 : rate, 1.0e-10);
        }

        BOOST_CHECK_EQUAL(summary.get_conn_var("W2", "CNIT", 4, 0.0), compatible ? 0.0 : 1200.0);
        BOOST_CHECK_EQUAL(summary.get_conn_var("W2", "CNPT", 3, 0.0), compatible ? 0.0 : 17.5);
        BOOST_CHECK_EQUAL(summary.get_group_var("G1", "GNIT", 0.0), compatible ? 0.0 : 1250.0);
        BOOST_CHECK_EQUAL(summary.get_group_var("G1", "GNPT", 0.0), compatible ? 0.0 : 17.5);
        BOOST_CHECK_EQUAL(summary.get("FNIT", 0.0), compatible ? 0.0 : 1700.0);
        BOOST_CHECK_EQUAL(summary.get("FNPT", 0.0), compatible ? 0.0 : 61.0);
        BOOST_CHECK_EQUAL(summary.get_well_var("W2", "WNIT", 0.0), compatible ? 0.0 : 1250.0);
        BOOST_CHECK_EQUAL(summary.get_well_var("W1", "WNPT", 0.0), compatible ? 0.0 : 43.5);
        BOOST_CHECK_EQUAL(summary.get_well_var("W1", "WNIT", 0.0), 0.0);
    };

    check(false);
    check(true);
}

BOOST_AUTO_TEST_CASE(Wells_Parented_to_FIELD)
{
    const auto cse = CaseIO { R"(RUNSPEC
OIL
WATER

DIMENS
 4 1 1 /

WELLDIMS
-- MAXWELLS  MAXCONN  NGMAX  NWGMAX
   10        10       4      42 /

START         -- 0
 5 JUN 2026 /

UNIFOUT
GRID

DXV
 4*100.0 /
DYV
 100.0 /
DZV
 10.0 /
DEPTHZ
10*2000.0 /

EQUALS
  PORO  0.1 /
  PERMX 1 /
  PERMY 0.1 /
  PERMZ 0.01 /
/

SCHEDULE

RPTRST
  BASIC=2 /

DATES        -- 1
 10 JUN 2026 /
/

WELSPECS
 'W1' 'FIELD'  1 1 2873.94 'WATER' 0.00 'STD' 'SHUT' 'NO' 0 'SEG' /
 'W2' 'FIELD'  4 4 1       'OIL'   0.00 'STD' 'SHUT' 'NO' 0 'SEG' /
/

COMPDAT
 'W1'  1 1   1 1 'OPEN' 1*   32.948   0.311  3047.839 1*  1*  'X'  22.100 /
 'W2'  4 1   1 1 'OPEN' 1*   32.948   0.311  3047.839 1*  1*  'X'  22.100 /
/

WCONINJE
  'W1' 'WATER' 'OPEN' 'RATE' 4000.0 1* 850.0 /
/

WCONPROD
  'W2' 'OPEN' 'ORAT' 5000.0 4* 20.0 /
/

DATES        -- 2
 1 JUL 2026 /
/

END
)", "FIELD-WELLS" };

    const auto rstWells = [&cse]() {
        WorkArea test_area { "save_restore_wells" };

        auto writer = EclipseIO {
            cse.es, cse.es.getInputGrid(), cse.sched, cse.sumcfg
        };

        const auto& [xw, st] = dynamicStateFieldWells();

        writer.writeTimeStep(Action::State{},
                             WellTestState{},
                             st, UDQState{},
                             /* report_step = */   2,
                             /* isSubstep = */     false,
                             /* seconds_elapsed */ 26 * unit::day, // 5 June 2026 -> 1 July 2026.
                             RestartValue {
                                 /* sol = */      reservoirStateFieldWells(),
                                 /* wells = */    xw,
                                 /* grp_nwrk = */ {},
                                 /* aquifer = */  {}
                             });

        auto rstFile = std::make_shared<EclIO::RestartFileView>
            (std::make_shared<EclIO::ERst>("FIELD-WELLS.UNRST"), 2);

        return RestartIO::RstState::
            load(std::move(rstFile), cse.es.runspec(), Parser{})
            .wells;
    }();

    BOOST_REQUIRE_EQUAL(rstWells.size(), std::size_t{2});

    BOOST_CHECK_EQUAL(rstWells.front().name, "W1");
    BOOST_CHECK_EQUAL(rstWells.front().group, "FIELD");

    BOOST_CHECK_EQUAL(rstWells.back().name, "W2");
    BOOST_CHECK_EQUAL(rstWells.back().group, "FIELD");
}

// ---------------------------------------------------------------------

namespace {
    // Multisegment well PROD01 with a three-segment main stem (branch 1)
    // plus two further segments, 4 and 5, whose branch numbers and outlet
    // segments are given by the caller.  If 'restart' is true, the run is
    // restarted from report step 1 of case MSW-BRANCH.
    std::string mswBranchStructureDeck(const int  branch4, const int outlet4,
                                       const int  branch5, const int outlet5,
                                       const bool restart)
    {
        const auto b4 = std::to_string(branch4), o4 = std::to_string(outlet4);
        const auto b5 = std::to_string(branch5), o5 = std::to_string(outlet5);

        return std::string { R"(RUNSPEC
OIL
WATER
DIMENS
 1 1 4 /
WELLDIMS
 1 4 1 1 /
WSEGDIMS
 1 10 3 /
START
 1 JAN 2000 /
UNIFIN
UNIFOUT
GRID
DXV
 100.0 /
DYV
 100.0 /
DZV
 4*10.0 /
DEPTHZ
 4*2000.0 /
EQUALS
  PORO  0.1 /
  PERMX 1 /
  PERMY 1 /
  PERMZ 0.1 /
/
)" } + (restart ? R"(SOLUTION
RESTART
 'MSW-BRANCH' 1 /
)" : "") + R"(SCHEDULE
)" + (restart ? "SKIPREST\n" : "") + R"(RPTRST
 BASIC=2 /
WELSPECS
 'PROD01' 'FIELD' 1 1 1* 'OIL' /
/
COMPDAT
 'PROD01' 1 1 1 4 'OPEN' /
/
WELSEGS
 'PROD01' 2000.0 0.0 1* 'INC' 'HFA' /
 2 2 1 1 10.0 10.0 0.1 1.0e-5 /
 3 3 1 2 10.0 10.0 0.1 1.0e-5 /
 4 4 )" + b4 + " " + o4 + R"( 10.0 10.0 0.1 1.0e-5 /
 5 5 )" + b5 + " " + o5 + R"( 10.0 10.0 0.1 1.0e-5 /
/
COMPSEGS
 'PROD01' /
 1 1 1 1 0.0 10.0 1* 3* 2 /
 1 1 2 1 10.0 20.0 1* 3* 3 /
 1 1 3 )" + b4 + R"( 10.0 20.0 1* 3* 4 /
 1 1 4 )" + b5 + R"( 20.0 30.0 1* 3* 5 /
/
WCONPROD
 'PROD01' 'OPEN' 'ORAT' 100.0 4* 10.0 /
/
DATES
 1 FEB 2000 /
/
DATES
 1 MAR 2000 /
/
END
)";
    }

    // Write a restart file at report step 1 for a model loaded with
    // SCHEDULE_WELSEGS_INVALID_BRANCH = IGNORE, restart from that file, and
    // check that the restarted model has the same segment structure.
    void checkMSWRestartRoundTrip(const int branch4, const int outlet4,
                                  const int branch5, const int outlet5)
    {
        auto parseContext = ParseContext{};
        parseContext.update(ParseContext::SCHEDULE_WELSEGS_INVALID_BRANCH,
                            InputErrorAction::IGNORE);

        const auto cse = CaseIO {
            Parser{}.parseString(mswBranchStructureDeck(branch4, outlet4,
                                                        branch5, outlet5, false)),
            "MSW-BRANCH", parseContext
        };

        WorkArea test_area { "msw_branch_structure_restart" };

        {
            auto writer = EclipseIO {
                cse.es, cse.es.getInputGrid(), cse.sched, cse.sumcfg
            };

            auto xr = data::Solution{};
            xr.insert("PRESSURE", UnitSystem::measure::pressure,
                      std::vector<double>(4, 200.0*unit::barsa),
                      data::TargetType::RESTART_SOLUTION);
            xr.insert("SWAT", UnitSystem::measure::identity,
                      std::vector<double>(4, 0.25),
                      data::TargetType::RESTART_SOLUTION);

            BOOST_REQUIRE_NO_THROW(writer.writeTimeStep(Action::State{},
                                                        WellTestState{},
                                                        SummaryState{TimeService::now(), 0.0},
                                                        UDQState{},
                                                        /* report_step = */   1,
                                                        /* isSubstep = */     false,
                                                        /* seconds_elapsed */ 31 * unit::day,
                                                        RestartValue { xr, data::Wells{}, {}, {} }));
        }

        const auto rstDeck = Parser{}.parseString
            (mswBranchStructureDeck(branch4, outlet4, branch5, outlet5, true));
        const auto rstES = EclipseState { rstDeck };

        auto rstView = std::make_shared<EclIO::RestartFileView>
            (std::make_shared<EclIO::ERst>("MSW-BRANCH.UNRST"), 1);

        auto rstState = RestartIO::RstState::load(std::move(rstView),
                                                  rstES.runspec(), Parser{});

        const auto rstSched = Schedule {
            rstDeck, rstES, std::make_shared<Python>(),
            /* lowActionParsingStrictness = */ false,
            /* slave_mode = */ false, /* keepKeywords = */ true,
            /* output_interval = */ {}, &rstState
        };

        const auto& segments    = cse.sched[1].wells("PROD01").getSegments();
        const auto& rstSegments = rstSched[1].wells("PROD01").getSegments();

        BOOST_REQUIRE_EQUAL(rstSegments.size(), segments.size());

        for (const auto& segment : segments) {
            const auto& rstSegment = rstSegments.getFromSegmentNumber(segment.segmentNumber());

            BOOST_CHECK_EQUAL(rstSegment.outletSegment(), segment.outletSegment());
            BOOST_CHECK_EQUAL(rstSegment.branchNumber(), segment.branchNumber());
            BOOST_CHECK_CLOSE(rstSegment.totalLength(), segment.totalLength(), 1.0e-5);
            BOOST_CHECK_CLOSE(rstSegment.depth(), segment.depth(), 1.0e-5);
        }
    }
} // Anonymous namespace

BOOST_AUTO_TEST_CASE(MSW_Branch_With_Multiple_Entry_Segments)
{
    // Segments 4 and 5 are both on branch 2, but are not connected to each
    // other.
    checkMSWRestartRoundTrip(2, 2, 2, 3);
}

BOOST_AUTO_TEST_CASE(MSW_Branch_With_Fork)
{
    // Segments 3 and 4 both have segment 2 as their outlet, and all three
    // segments are on branch 1.
    checkMSWRestartRoundTrip(1, 2, 2, 3);
}
