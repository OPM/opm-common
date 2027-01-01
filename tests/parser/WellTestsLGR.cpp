/*
  Copyright 2013 Statoil ASA.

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


#define BOOST_TEST_MODULE WellTestLGR
#include <boost/test/unit_test.hpp>

#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/Units/Units.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>
#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>

#include <opm/input/eclipse/Python/Python.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>

#define private public
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#undef private

#include <opm/input/eclipse/Schedule/ScheduleTypes.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQActive.hpp>
#include <opm/input/eclipse/Schedule/Well/Connection.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/common/utility/TimeService.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/F.hpp>

#include <algorithm>

#define TOLERANCE_PERCENT 0.01
using namespace Opm;

std::unordered_map<std::string, std::size_t> create_label_mapper(const EclipseGrid& ecl_grid)
{
    std::unordered_map<std::string, std::size_t> label_to_index;
    std::size_t index = 0;
    for (const std::string& label : ecl_grid.get_all_lgr_labels())
    {
        label_to_index[label] = index;
        index++;
    }
    return label_to_index;
}


namespace {

// 3x3x1 grid with LGR1 on cell (1,1) and LGR2 on cell (3,3); the SCHEDULE
// section is given.
std::string twoLgrDeck(const std::string& schedule)
{
    return R"(RUNSPEC
DIMENS
3 3 1 /
GRID
CARFIN
-- NAME I1-I2 J1-J2 K1-K2 NX NY NZ
'LGR1'  1  1  1  1  1  1  3  3  1 /
ENDFIN
CARFIN
-- NAME I1-I2 J1-J2 K1-K2 NX NY NZ
'LGR2'  3  3  3  3  1  1  3  3  1 /
ENDFIN

INIT
DX
   	9*1000 /
DY
	9*1000 /
DZ
	9*50 /

TOPS
	9*8325 /

PORO
   	9*0.3 /

PERMX
	9*500 /

PERMY
	9*200 /

PERMZ
	9*200 /

SCHEDULE
)" + schedule;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(WellLGR)
{
    const auto deck = Parser{}.parseString(twoLgrDeck(R"(RUNSPEC
OIL
GAS
WATER

WELSPECL
-- Item #: 1	 2	3	4	5	 6 7
	'PROD'	'G1' 'LGR2'	3	2	8400	'OIL' /
	'INJ'	'G1' 'LGR1'	1	1	8335	'GAS' /
/
COMPDATL
-- Item #: 1	2	3	4	5	6	7	8	9 10
	'PROD' 'LGR2'	3	1	1	1	'OPEN'	1*	1*	0.5 /
	'INJ'  'LGR1'   1	1	1	1	'OPEN'	1*	1*	0.5 /
/
)"));

    auto es    = EclipseState { deck };
    auto& grid = es.getInputGrid();
    auto test1 = grid.get_lgr_children_gridim();
    auto test2 = grid.get_all_lgr_labels();

    const auto sched = Schedule { deck, es };

    BOOST_CHECK_EQUAL(sched.getWell("PROD", 0).is_lgr_well(), true);
    BOOST_CHECK_EQUAL(sched.getWell("INJ", 0).is_lgr_well(), true);
    BOOST_CHECK_EQUAL(sched.getWell("PROD", 0).get_lgr_well_tag().value(), "LGR2");
    BOOST_CHECK_EQUAL(sched.getWell("INJ", 0).get_lgr_well_tag().value(), "LGR1");
}


// A COMPDATL record must give its connections in the well's own local grid:
// the connection is placed in the local grid named in WELSPECL.
BOOST_AUTO_TEST_CASE(WellLGRConnectionInOtherLGR)
{
    const auto deck = Parser{}.parseString(twoLgrDeck(R"(RUNSPEC
OIL
GAS
WATER

WELSPECL
	'PROD'	'G1' 'LGR2'	3	2	8400	'OIL' /
/
COMPDATL
	'PROD' 'LGR1'	3	1	1	1	'OPEN'	1*	1*	0.5 /
/
)"));

    const auto es = EclipseState { deck };
    BOOST_CHECK_THROW((Schedule { deck, es }), OpmInputError);
}

// A well in the global grid (WELSPECS) cannot get a COMPDATL connection.
BOOST_AUTO_TEST_CASE(GlobalWellConnectionInLGR)
{
    const auto deck = Parser{}.parseString(twoLgrDeck(R"(RUNSPEC
OIL
GAS
WATER

WELSPECS
	'PROD'	'G1' 2	2	8400	'OIL' /
/
COMPDATL
	'PROD' 'LGR1'	1	1	1	1	'OPEN'	1*	1*	0.5 /
/
)"));

    const auto es = EclipseState { deck };
    BOOST_CHECK_THROW((Schedule { deck, es }), OpmInputError);
}

// A well in a local grid (WELSPECL) cannot get a COMPDAT connection.
BOOST_AUTO_TEST_CASE(WellLGRConnectionInGlobalGrid)
{
    const auto deck = Parser{}.parseString(twoLgrDeck(R"(RUNSPEC
OIL
GAS
WATER

WELSPECL
	'PROD'	'G1' 'LGR2'	3	2	8400	'OIL' /
/
COMPDAT
	'PROD'	2	2	1	1	'OPEN'	1*	1*	0.5 /
/
)"));

    const auto es = EclipseState { deck };
    BOOST_CHECK_THROW((Schedule { deck, es }), OpmInputError);
}



BOOST_AUTO_TEST_CASE(WellLGRDepthHalf)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
DIMENS
3 3 1 /
GRID
CARFIN
-- NAME I1-I2 J1-J2 K1-K2 NX NY NZ
'LGR1'  1  1  1  1  1  1  2  1  2 /
ENDFIN
CARFIN
-- NAME I1-I2 J1-J2 K1-K2 NX NY NZ
'LGR2'  3  3  3  3  1  1  2  1  2 /
ENDFIN

INIT
DX
   	9*1000 /
DY
	9*1000 /
DZ
	9*50 /

TOPS
	9*8325 /

PORO
   	9*0.3 /

PERMX
	9*500 /

PERMY
	9*200 /

PERMZ
	9*200 /

SCHEDULE
WELSPECL
-- Item #: 1	 2	3	4	5	 6 7
	'PROD'	'G1' 'LGR2'	2	1	8400	'OIL' /
	'INJ'	'G1' 'LGR1'	2	1	8335	'GAS' /
/
COMPDATL
-- Item #: 1	2	3	4	5	6	7	8	9 10
	'PROD' 'LGR2'	2	1	1	1	'OPEN'	1*	1*	0.5 /
	'INJ'  'LGR1'   2	1	2	2	'OPEN'	1*	1*	0.5 /
/
)");

    auto es    = EclipseState { deck };
    auto& grid = es.getInputGrid();
    auto test1 = grid.get_lgr_children_gridim();
    auto test2 = grid.get_all_lgr_labels();

    const auto sched = Schedule { deck, es };

    auto mapper = create_label_mapper(grid);

    auto cell1 = sched.completed_cells_lgr[mapper["LGR2"]].get(1, 0, 0);
    auto cell2 = sched.completed_cells_lgr[mapper["LGR1"]].get(1, 0, 1);

    auto dim_original =  grid.getCellDimensions(0, 0,0);

    auto dim_cell1 = cell1.dimensions;
    auto dim_cell2 = cell2.dimensions;

    BOOST_CHECK_EQUAL(cell1.depth,8337.5);
    BOOST_CHECK_EQUAL(cell2.depth,8362.5);
    BOOST_CHECK_EQUAL(dim_original[0]/2,dim_cell1[0]);
    BOOST_CHECK_EQUAL(dim_original[1]/1,dim_cell1[1]);
    BOOST_CHECK_EQUAL(dim_original[2]/2,dim_cell1[2]);
    BOOST_CHECK_EQUAL_COLLECTIONS(dim_cell1.begin(), dim_cell1.end(), dim_cell2.begin(), dim_cell2.end());
}


BOOST_AUTO_TEST_CASE(WellLGRDepthThird)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
DIMENS
3 3 1 /
GRID
CARFIN
-- NAME I1-I2 J1-J2 K1-K2 NX NY NZ
'LGR1'  1  1  1  1  1  1  3  1  3 /
ENDFIN
CARFIN
-- NAME I1-I2 J1-J2 K1-K2 NX NY NZ
'LGR2'  3  3  3  3  1  1  3  1  3 /
ENDFIN

INIT
DX
   	9*1000 /
DY
	9*1000 /
DZ
	9*50 /

TOPS
	9*8325 /

PORO
   	9*0.3 /

PERMX
	9*500 /

PERMY
	9*200 /

PERMZ
	9*200 /

SCHEDULE
WELSPECL
-- Item #: 1	 2	3	4	5	 6 7
	'PROD'	'G1' 'LGR2'	2	1	8400	'OIL' /
	'INJ'	'G1' 'LGR1'	2	1	8335	'GAS' /
/
COMPDATL
-- Item #: 1	2	3	4	5	6	7	8	9 10
	'PROD' 'LGR2'	3	1	1	1	'OPEN'	1*	1*	0.5 /
	'INJ'  'LGR1'   3	1	3	3	'OPEN'	1*	1*	0.5 /
/
)");

    auto es    = EclipseState { deck };
    auto& grid = es.getInputGrid();
    auto test1 = grid.get_lgr_children_gridim();
    auto test2 = grid.get_all_lgr_labels();

    const auto sched = Schedule { deck, es };

    auto mapper = create_label_mapper(grid);

    auto cell1 = sched.completed_cells_lgr[mapper["LGR2"]].get(2, 0, 0);
    auto cell2 = sched.completed_cells_lgr[mapper["LGR1"]].get(2, 0, 2);
    auto dim_original =  grid.getCellDimensions(0, 0,0);

    auto dim_cell1 = cell1.dimensions;
    auto dim_cell2 = cell2.dimensions;

    BOOST_CHECK_CLOSE(cell1.depth, 8333.333333, TOLERANCE_PERCENT);
    BOOST_CHECK_CLOSE(cell2.depth,8366.666666, TOLERANCE_PERCENT);

    const auto tol = 1e-8;
    BOOST_CHECK_CLOSE(dim_original[0]/3,dim_cell1[0],tol);
    BOOST_CHECK_CLOSE(dim_original[1]/1,dim_cell1[1],tol);
    BOOST_CHECK_CLOSE(dim_original[2]/3,dim_cell1[2], tol);
    BOOST_REQUIRE_EQUAL(dim_cell1.size(), dim_cell2.size());

    for (std::size_t i = 0; i < dim_cell1.size(); ++i) {
        BOOST_TEST_MESSAGE("Cell dimension " << i);
        BOOST_CHECK_CLOSE(dim_cell1[i], dim_cell2[i], tol);
    }
}

namespace {
    // 3x3x1 grid with one LGR and enough SCHEDULE to advance two report
    // steps; the LGRON/LGROFF lines are injected between the steps.
    std::string lgrOnOffDeck(const std::string& stepOne,
                             const std::string& stepTwo)
    {
        return R"(RUNSPEC
DIMENS
3 3 1 /
GRID
CARFIN
'LGR1'  1  1  1  1  1  1  3  3  1 /
ENDFIN
INIT
DX
   	9*1000 /
DY
	9*1000 /
DZ
	9*50 /
TOPS
	9*8325 /
PORO
   	9*0.3 /
PERMX
	9*500 /
PERMY
	9*200 /
PERMZ
	9*200 /
SCHEDULE
)" + stepOne + R"(
TSTEP
10 /
)" + stepTwo + R"(
TSTEP
10 /
)";
    }
} // anonymous namespace

BOOST_AUTO_TEST_CASE(LgrOnOffSchedule)
{
    // Default: a refinement never mentioned is active.
    {
        const auto deck = Parser{}.parseString(lgrOnOffDeck("", ""));
        const auto es = EclipseState { deck };
        const auto sched = Schedule { deck, es };
        BOOST_CHECK(sched[0].lgr_active("LGR1"));
        BOOST_CHECK(sched[1].lgr_active("LGR1"));
    }

    // Off at the start, on again at the second report step; the setting
    // persists across steps in between.
    {
        const auto deck = Parser{}.parseString(
            lgrOnOffDeck("LGROFF\n'LGR1' /\n", "LGRON\n'LGR1' /\n"));
        const auto es = EclipseState { deck };
        const auto sched = Schedule { deck, es };
        BOOST_CHECK(! sched[0].lgr_active("LGR1"));
        BOOST_CHECK(sched[1].lgr_active("LGR1"));
    }

    // Off stays off when never switched back on.
    {
        const auto deck = Parser{}.parseString(
            lgrOnOffDeck("LGROFF\n'LGR1' /\n", ""));
        const auto es = EclipseState { deck };
        const auto sched = Schedule { deck, es };
        BOOST_CHECK(! sched[0].lgr_active("LGR1"));
        BOOST_CHECK(! sched[1].lgr_active("LGR1"));
    }

    // A name the grid does not know is a deck error.
    {
        const auto deck = Parser{}.parseString(
            lgrOnOffDeck("LGRON\n'NOSUCH' /\n", ""));
        const auto es = EclipseState { deck };
        BOOST_CHECK_THROW((Schedule { deck, es }), OpmInputError);
    }
}

// WELSPECL must name a local grid refinement of the run.
BOOST_AUTO_TEST_CASE(WellLGRUnknownLocalGrid)
{
    const auto deck = Parser{}.parseString(
        lgrOnOffDeck("WELSPECL\n'PROD' 'G1' 'NOSUCH' 1 1 8400 'OIL' /\n/\n", ""));
    const auto es = EclipseState { deck };
    BOOST_CHECK_THROW((Schedule { deck, es }), OpmInputError);
}

BOOST_AUTO_TEST_CASE(WellCompletedInsideAndOutsideABox)
{
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
DIMENS
 3 3 3 /
OIL
WATER
START
 1 'JAN' 2020 /
GRID
CARFIN
 'LGR1' 2 2 2 2 2 2 3 3 3 /
ENDFIN
DX
 27*100 /
DY
 27*100 /
DZ
 27*10 /
BOX
 1 3 1 3 1 1 /
TOPS
 9*1000 /
ENDBOX
PORO
 27*0.2 /
PERMX
 27*100 /
PERMY
 27*100 /
PERMZ
 27*10 /
SCHEDULE
WELSPECS
 'P' 'G' 2 2 1* 'OIL' /
/
COMPDAT
 'P' 2 2 1 2 'OPEN' /
/
)");
    const auto es = Opm::EclipseState { deck };
    auto sched = Opm::Schedule { deck, es };
    sched.refineConnectionsIntoLgrs(es.getLgrs());

    const auto& well = sched.getWell("P", 0);
    BOOST_CHECK(well.is_lgr_well());

    std::size_t global = 0, refined = 0;
    for (const auto& conn : well.getConnections()) {
        if (conn.get_lgr_level() == 0) {
            ++global;
            BOOST_CHECK_EQUAL(conn.getK(), 0);
        }
        else {
            ++refined;
            BOOST_CHECK_EQUAL(conn.get_lgr_level(), 1);
        }
    }
    BOOST_CHECK_EQUAL(global, std::size_t{1});
    BOOST_CHECK(refined > 0);
    BOOST_CHECK_EQUAL(well.getConnections().outputAllGrids(es.getInputGrid()).size(),
                      global + refined);
}

// A connection's grid number counts nested LGRs as well, so its grid must be found by name.
BOOST_AUTO_TEST_CASE(WellCompletedInNestedLgr)
{
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
DIMENS
 3 3 2 /
OIL
WATER
START
 1 'JAN' 2020 /
GRID
CARFIN
 'LGR1' 2 2 2 2 1 1 3 3 3 /
ENDFIN
CARFIN
 'NEST1' 2 2 2 2 2 2 3 3 3 1* 'LGR1' /
ENDFIN
DX
 18*100 /
DY
 18*100 /
DZ
 18*10 /
BOX
 1 3 1 3 1 1 /
TOPS
 9*1000 /
ENDBOX
PORO
 18*0.2 /
PERMX
 18*100 /
PERMY
 18*100 /
PERMZ
 18*10 /
SCHEDULE
WELSPECS
 'P' 'G' 2 2 1* 'OIL' /
/
COMPDAT
 'P' 2 2 1 1 'OPEN' /
/
)");
    const auto es = Opm::EclipseState { deck };
    auto sched = Opm::Schedule { deck, es };
    sched.refineConnectionsIntoLgrs(es.getLgrs());

    const auto& conns = sched.getWell("P", 0).getConnections();
    const auto nested = std::ranges::count_if(conns, [](const auto& c) { return c.get_lgr_level() == 2; });
    BOOST_CHECK(nested > 0);
    BOOST_CHECK_EQUAL(conns.outputAllGrids(es.getInputGrid()).size(), conns.size());
}

// A connection moved into an LGR keeps its filter cake and injection multiplier.
BOOST_AUTO_TEST_CASE(RefinedConnectionKeepsDamage)
{
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
DIMENS
 3 3 1 /
OIL
WATER
START
 1 'JAN' 2020 /
GRID
CARFIN
 'LGR1' 2 2 2 2 1 1 3 3 3 /
ENDFIN
DX
 9*100 /
DY
 9*100 /
DZ
 9*10 /
TOPS
 9*1000 /
PORO
 9*0.2 /
PERMX
 9*100 /
PERMY
 9*100 /
PERMZ
 9*10 /
SCHEDULE
WELSPECS
 'I' 'G' 2 2 1* 'WATER' /
/
COMPDAT
 'I' 2 2 1 1 'OPEN' /
/
WCONINJE
 'I' 'WATER' 'OPEN' 'RATE' 1000 /
/
WINJDAM
 'I' 'LINEAR' 1.0e-3 0.2 1* 30.0 2 2 1 /
/
WINJMULT
 'I' 300.0 0.5 'CIRR' 2 2 1 /
/
)");
    const auto es = Opm::EclipseState { deck };
    auto sched = Opm::Schedule { deck, es };
    sched.refineConnectionsIntoLgrs(es.getLgrs());

    double area = 0.0;
    std::size_t refined = 0;
    for (const auto& conn : sched.getWell("I", 0).getConnections()) {
        BOOST_REQUIRE_EQUAL(conn.get_lgr_level(), 1);
        ++refined;
        BOOST_REQUIRE(conn.filterCakeActive());
        BOOST_CHECK(conn.getFilterCake().geometry == Opm::FilterCake::FilterCakeGeometry::LINEAR);
        area += conn.getFilterCakeArea();
        BOOST_REQUIRE(conn.activeInjMult());
        BOOST_CHECK_CLOSE(conn.injmult().multiplier_gradient, 0.5 / Opm::unit::barsa, 1e-10);
    }
    BOOST_CHECK(refined > 1);
    BOOST_CHECK_CLOSE(area, 30.0, 1e-10);
}
