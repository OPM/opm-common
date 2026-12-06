/*
  Copyright 2017 SINTEF Digital, Mathematics and Cybernetics.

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

#define BOOST_TEST_MODULE WellConnectionsTests
#include <boost/test/unit_test.hpp>

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/StreamLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableManager.hpp>

#include <opm/input/eclipse/Schedule/MSW/SegmentHeatTransfer.hpp>
#include <opm/input/eclipse/Schedule/MSW/SICD.hpp>
#include <opm/input/eclipse/Schedule/MSW/Valve.hpp>
#include <opm/input/eclipse/Schedule/MSW/WellSegments.hpp>
#include "opm/input/eclipse/Schedule/MSW/Compsegs.hpp"
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/CompletedCells.hpp>
#include <opm/input/eclipse/Schedule/ScheduleGrid.hpp>
#include <opm/input/eclipse/Schedule/Well/Connection.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>

#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/InputErrorAction.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/W.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>

#include <cstddef>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

BOOST_AUTO_TEST_CASE(AICDWellTest)
{
    const auto dir_z = Opm::Connection::Direction::Z;
    const auto dir_x = Opm::Connection::Direction::X;
    const auto kind = Opm::Connection::CTFKind::DeckValue;

    Opm::EclipseGrid grid { 20,20,20, 1.0, 1.0, 25.0, 2500.0 };

    const auto depth = 0.0;
    const auto state = Opm::Connection::State::OPEN;

    auto ctf_props = Opm::Connection::CTFProperties{};

    ctf_props.CF = 200.0;
    ctf_props.Kh = 17.29;
    ctf_props.rw = 0.25;

    Opm::WellConnections connection_set(Opm::Connection::Order::TRACK, 10,10);
    connection_set.add({ 19, 0, 0, grid.getGlobalIndex(19,0,0), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 1, grid.getGlobalIndex(19,0,1), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 2, grid.getGlobalIndex(19,0,2), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });

    connection_set.add({ 18, 0, 1, grid.getGlobalIndex(18,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 17, 0, 1, grid.getGlobalIndex(17,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 16, 0, 1, grid.getGlobalIndex(16,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 15, 0, 1, grid.getGlobalIndex(15,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });

    BOOST_CHECK_EQUAL( 7U , connection_set.size() );

    const std::string compsegs_string = R"(
GRID

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /

SCHEDULE

WELSEGS
'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'HF-' 'HO' /
2         2      1      1    2537.5 2537.5  0.3   0.00010 /
3         3      1      2    2562.5 2562.5  0.2  0.00010 /
4         4      2      2    2737.5 2537.5  0.2  0.00010 /
6         6      2      4    3037.5 2539.5  0.2  0.00010 /
7         7      2      6    3337.5 2534.5  0.2  0.00010 /
8         8      3      7    3337.6 2534.5  0.2  0.00015 /
/

COMPSEGS
PROD01 /
20    1     1     1   2512.5   2525.0 /
20    1     2     1   2525.0   2550.0 /
20    1     3     1   2550.0   2575.0 /
19    1     2     2   2637.5   2837.5 /
18    1     2     2   2837.5   3037.5 /
17    1     2     2   3037.5   3237.5 /
16    1     2     3   3237.5   3437.5 /
/

WSEGAICD
'PROD01'  8   8   0.002   -0.7  1* 1* 0.6 1* 1* 2* 1.0 1.0 'SHUT' 0.8 0.9 1.1 1.2 1.3 1.4 0.8 /
/
)";

    Opm::Parser parser;
    Opm::Deck deck = parser.parseString(compsegs_string);

    const Opm::DeckKeyword compsegs = deck["COMPSEGS"].back();
    BOOST_CHECK_EQUAL( 8U, compsegs.size() );

    const Opm::DeckKeyword welsegs = deck["WELSEGS"].back();
    Opm::WellSegments segment_set{};
    const Opm::UnitSystem unit_system {}; // Metric by default
    segment_set.loadWELSEGS(welsegs, {}, unit_system);

    BOOST_CHECK_EQUAL(7U, segment_set.size());

    Opm::ErrorGuard   errorGuard;
    Opm::ParseContext parseContext;
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_INVALID, Opm::InputErrorAction::THROW_EXCEPTION);
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_NOT_SUPPORTED, Opm::InputErrorAction::THROW_EXCEPTION);
    Opm::CompletedCells cells(grid);
    Opm::FieldPropsManager fp(deck, Opm::Phases{true, true, true}, grid, Opm::TableManager());
    const auto new_connection_set = Opm::Compsegs::processCOMPSEGS
        (compsegs, connection_set, segment_set,
         Opm::ScheduleGrid(grid, fp, cells),
         parseContext, errorGuard,
         /* links = */ nullptr);

    // checking the ICD segment
    const Opm::DeckKeyword wsegaicd = deck["WSEGAICD"].back();
    const auto aicd_map = Opm::AutoICD::fromWSEGAICD(wsegaicd);
    BOOST_CHECK_EQUAL(1U, aicd_map.size());

    const auto it = aicd_map.begin();
    const std::string& well_name = it->first;
    BOOST_CHECK_EQUAL(well_name, "PROD01");

    const auto& aicd_vector = it->second;
    BOOST_CHECK_EQUAL(1U, aicd_vector.size());
    const int segment_number = aicd_vector[0].first;
    const Opm::AutoICD& aicd0 = aicd_vector[0].second;
    BOOST_CHECK_EQUAL(8, segment_number);

    Opm::Segment segment = segment_set.getFromSegmentNumber(segment_number);
    segment.updateAutoICD(aicd0);

    BOOST_CHECK(Opm::Segment::SegmentType::AICD == segment.segmentType());

    auto aicd = segment.autoICD();
    BOOST_CHECK(!aicd.maxAbsoluteRate().has_value());
    BOOST_CHECK(aicd.status()==Opm::ICDStatus::SHUT);
    // 0.002 bars*day*day/Volume^2
    BOOST_CHECK_EQUAL(aicd.strength(), 0.002*1.e5*86400.*86400.);
    BOOST_CHECK_EQUAL(aicd.length(), -0.7);
    BOOST_CHECK_EQUAL(aicd.densityCalibration(), 1000.25);
    // 1.45 cp
    BOOST_CHECK_EQUAL(aicd.viscosityCalibration(), 1.45 * 0.001);
    BOOST_CHECK_EQUAL(aicd.criticalValue(), 0.6);
    BOOST_CHECK_EQUAL(aicd.widthTransitionRegion(), 0.05);
    BOOST_CHECK_EQUAL(aicd.maxViscosityRatio(), 5.0);
    BOOST_CHECK_EQUAL(aicd.methodFlowScaling(), -1);
    BOOST_CHECK_EQUAL(aicd.flowRateExponent(), 1.0);
    BOOST_CHECK_EQUAL(aicd.viscExponent(), 1.0);
    BOOST_CHECK_EQUAL(aicd.oilDensityExponent(), 0.8);
    BOOST_CHECK_EQUAL(aicd.waterDensityExponent(), 0.9);
    BOOST_CHECK_EQUAL(aicd.gasDensityExponent(), 1.1);
    BOOST_CHECK_EQUAL(aicd.oilViscExponent(), 1.2);
    BOOST_CHECK_EQUAL(aicd.waterViscExponent(), 1.3);
    BOOST_CHECK_EQUAL(aicd.gasViscExponent(), 1.4);
    BOOST_CHECK_EQUAL(aicd.densityExponent(), 0.8);

    const int outlet_segment_number = segment.outletSegment();
    const double outlet_segment_length = segment_set.segmentLength(outlet_segment_number);
    // only one connection attached to the outlet segment in this case
    const Opm::Connection& connection = new_connection_set.getFromIJK(15, 0, 1);
    const auto& perf_range = connection.perf_range();
    const auto connection_length = perf_range->second - perf_range->first;
    aicd.updateScalingFactor(outlet_segment_length, connection_length);

    BOOST_CHECK_EQUAL(7U, segment_set.size());

    // updated, so it should not throw
    BOOST_CHECK_NO_THROW(aicd.scalingFactor());
    BOOST_CHECK_EQUAL(0.7, aicd.scalingFactor());

    BOOST_CHECK_EQUAL(7U, new_connection_set.size());

    const Opm::Connection& connection1 = new_connection_set.get(0);
    const int segment_number_connection1 = connection1.segment();
    const double center_depth_connection1 = connection1.depth();
    BOOST_CHECK_EQUAL(segment_number_connection1, 1);
    BOOST_CHECK_EQUAL(center_depth_connection1, 2512.5);

    const Opm::Connection& connection3 = new_connection_set.get(2);
    const int segment_number_connection3 = connection3.segment();
    const double center_depth_connection3 = connection3.depth();
    BOOST_CHECK_EQUAL(segment_number_connection3, 3);
    BOOST_CHECK_EQUAL(center_depth_connection3, 2562.5);

    const Opm::Connection& connection5 = new_connection_set.get(4);
    const int segment_number_connection5 = connection5.segment();
    const double center_depth_connection5 = connection5.depth();
    BOOST_CHECK_EQUAL(segment_number_connection5, 6);
    BOOST_CHECK_CLOSE(center_depth_connection5, 2538.83, 0.001);

    const Opm::Connection& connection6 = new_connection_set.get(5);
    const int segment_number_connection6 = connection6.segment();
    const double center_depth_connection6 = connection6.depth();
    BOOST_CHECK_EQUAL(segment_number_connection6, 6);
    BOOST_CHECK_CLOSE(center_depth_connection6,  2537.83, 0.001);

    const Opm::Connection& connection7 = new_connection_set.get(6);
    const int segment_number_connection7 = connection7.segment();
    const double center_depth_connection7 = connection7.depth();
    BOOST_CHECK_EQUAL(segment_number_connection7, 8);
    BOOST_CHECK_EQUAL(center_depth_connection7, 2534.5);
}

BOOST_AUTO_TEST_CASE(MultisegmentWellTest)
{
    const auto dir_z = Opm::Connection::Direction::Z;
    const auto dir_x = Opm::Connection::Direction::X;
    const auto kind = Opm::Connection::CTFKind::DeckValue;
    Opm::EclipseGrid grid { 20,20,20, 1.0, 1.0, 25.0, 2500.0 };

    const auto depth = 0.0;
    const auto state = Opm::Connection::State::OPEN;

    auto ctf_props = Opm::Connection::CTFProperties{};

    ctf_props.CF = 200.0;
    ctf_props.Kh = 17.29;
    ctf_props.rw = 0.25;

    Opm::WellConnections connection_set(Opm::Connection::Order::TRACK, 10,10);
    connection_set.add({ 19, 0, 0, grid.getGlobalIndex(19,0,0), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 1, grid.getGlobalIndex(19,0,1), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 2, grid.getGlobalIndex(19,0,2), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });

    connection_set.add({ 18, 0, 1, grid.getGlobalIndex(18,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 17, 0, 1, grid.getGlobalIndex(17,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 16, 0, 1, grid.getGlobalIndex(16,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 15, 0, 1, grid.getGlobalIndex(15,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });

    BOOST_CHECK_EQUAL( 7U , connection_set.size() );

    const std::string compsegs_string = R"(
GRID

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /

SCHEDULE

WELSEGS
'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'HF-' 'HO' /
2         2      1      1    2537.5 2537.5  0.3   0.00010 /
3         3      1      2    2562.5 2562.5  0.2  0.00010 /
4         4      2      2    2737.5 2537.5  0.2  0.00010 /
6         6      2      4    3037.5 2539.5  0.2  0.00010 /
7         7      2      6    3337.5 2534.5  0.2  0.00010 /
8         8      3      7    3337.6 2534.5  0.2  0.00015 /
/

COMPSEGS
PROD01 /
20    1     1     1   2512.5   2525.0 /
20    1     2     1   2525.0   2550.0 /
20    1     3     1   2550.0   2575.0 /
19    1     2     2   2637.5   2837.5 /
18    1     2     2   2837.5   3037.5 /
17    1     2     2   3037.5   3237.5 /
16    1     2     3   3237.5   3437.5 /
/
WSEGSICD
'PROD01'  8   8   0.002   -0.7  1* 1* 0.6 1* 1* 2* 'SHUT' /
/
)";

    Opm::Parser parser;
    Opm::Deck deck = parser.parseString(compsegs_string);

    const Opm::DeckKeyword compsegs = deck["COMPSEGS"].back();
    BOOST_CHECK_EQUAL( 8U, compsegs.size() );

    const Opm::DeckKeyword welsegs = deck["WELSEGS"].back();
    Opm::WellSegments segment_set{};
    const Opm::UnitSystem unit_system {}; // Metric by default
    segment_set.loadWELSEGS(welsegs, {}, unit_system);

    BOOST_CHECK_EQUAL(7U, segment_set.size());

    Opm::ErrorGuard   errorGuard;
    Opm::ParseContext parseContext;
    Opm::CompletedCells cells(grid);
    Opm::FieldPropsManager fp(deck, Opm::Phases{true, true, true}, grid, Opm::TableManager());
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_INVALID, Opm::InputErrorAction::THROW_EXCEPTION);
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_NOT_SUPPORTED, Opm::InputErrorAction::THROW_EXCEPTION);
    const auto new_connection_set = Opm::Compsegs::processCOMPSEGS
        (compsegs, connection_set, segment_set,
         Opm::ScheduleGrid(grid, fp, cells),
         parseContext, errorGuard,
         /* links = */ nullptr);

    // checking the ICD segment
    const Opm::DeckKeyword wsegsicd = deck["WSEGSICD"].back();
    BOOST_CHECK_EQUAL(1U, wsegsicd.size());
    const Opm::DeckRecord& record = wsegsicd.getRecord(0);
    const int start_segment = record.getItem<Opm::ParserKeywords::WSEGSICD::SEGMENT1>().get< int >(0);
    const int end_segment = record.getItem<Opm::ParserKeywords::WSEGSICD::SEGMENT2>().get< int >(0);
    BOOST_CHECK_EQUAL(8, start_segment);
    BOOST_CHECK_EQUAL(8, end_segment);

    const auto sicd_map = Opm::SICD::fromWSEGSICD(wsegsicd);

    BOOST_CHECK_EQUAL(1U, sicd_map.size());

    const auto it = sicd_map.begin();
    const std::string& well_name = it->first;
    BOOST_CHECK_EQUAL(well_name, "PROD01");

    const auto& sicd_vector = it->second;
    BOOST_CHECK_EQUAL(1U, sicd_vector.size());
    const int segment_number = sicd_vector[0].first;
    const Opm::SICD& sicd0 = sicd_vector[0].second;

    BOOST_CHECK_EQUAL(8, segment_number);

    Opm::Segment segment = segment_set.getFromSegmentNumber(segment_number);
    segment.updateSpiralICD(sicd0);

    BOOST_CHECK(Opm::Segment::SegmentType::SICD==segment.segmentType());

    auto sicd = segment.spiralICD();
    BOOST_CHECK(!sicd.maxAbsoluteRate().has_value());
    BOOST_CHECK(sicd.status()==Opm::ICDStatus::SHUT);
    // 0.002 bars*day*day/Volume^2
    BOOST_CHECK_EQUAL(sicd.strength(), 0.002*1.e5*86400.*86400.);
    BOOST_CHECK_EQUAL(sicd.length(), -0.7);
    BOOST_CHECK_EQUAL(sicd.densityCalibration(), 1000.25);
    // 1.45 cp
    BOOST_CHECK_EQUAL(sicd.viscosityCalibration(), 1.45 * 0.001);
    BOOST_CHECK_EQUAL(sicd.criticalValue(), 0.6);
    BOOST_CHECK_EQUAL(sicd.widthTransitionRegion(), 0.05);
    BOOST_CHECK_EQUAL(sicd.maxViscosityRatio(), 5.0);
    BOOST_CHECK_EQUAL(sicd.methodFlowScaling(), -1);

    const int outlet_segment_number = segment.outletSegment();
    const double outlet_segment_length = segment_set.segmentLength(outlet_segment_number);
    // only one connection attached to the outlet segment in this case
    const Opm::Connection& connection = new_connection_set.getFromIJK(15, 0, 1);
    const auto& perf_range = connection.perf_range();
    const auto connection_length = perf_range->second - perf_range->first;
    sicd.updateScalingFactor(outlet_segment_length, connection_length);

    // updated, so it should not throw
    BOOST_CHECK_NO_THROW(sicd.scalingFactor());
    BOOST_CHECK_EQUAL(0.7, sicd.scalingFactor());

    BOOST_CHECK_EQUAL(7U, segment_set.size());

    BOOST_CHECK_EQUAL(7U, new_connection_set.size());

    const Opm::Connection& connection1 = new_connection_set.get(0);
    const int segment_number_connection1 = connection1.segment();
    const double center_depth_connection1 = connection1.depth();
    BOOST_CHECK_EQUAL(segment_number_connection1, 1);
    BOOST_CHECK_EQUAL(center_depth_connection1, 2512.5);

    const Opm::Connection& connection3 = new_connection_set.get(2);
    const int segment_number_connection3 = connection3.segment();
    const double center_depth_connection3 = connection3.depth();
    BOOST_CHECK_EQUAL(segment_number_connection3, 3);
    BOOST_CHECK_EQUAL(center_depth_connection3, 2562.5);

    const Opm::Connection& connection5 = new_connection_set.get(4);
    const int segment_number_connection5 = connection5.segment();
    const double center_depth_connection5 = connection5.depth();
    BOOST_CHECK_EQUAL(segment_number_connection5, 6);
    BOOST_CHECK_CLOSE(center_depth_connection5, 2538.83, 0.001);

    const Opm::Connection& connection6 = new_connection_set.get(5);
    const int segment_number_connection6 = connection6.segment();
    const double center_depth_connection6 = connection6.depth();
    BOOST_CHECK_EQUAL(segment_number_connection6, 6);
    BOOST_CHECK_CLOSE(center_depth_connection6,  2537.83, 0.001);

    const Opm::Connection& connection7 = new_connection_set.get(6);
    const int segment_number_connection7 = connection7.segment();
    const double center_depth_connection7 = connection7.depth();
    BOOST_CHECK_EQUAL(segment_number_connection7, 8);
    BOOST_CHECK_EQUAL(center_depth_connection7, 2534.5);

}

BOOST_AUTO_TEST_CASE(SICDAfterCOMPSEGS)
{
// This test uses/modified small excerpts from reservoir simulation decks in OPM-tests.
// Source files: wells.sch3, wells.sch5
// Available from:
//   https://github.com/OPM/opm-tests/blob/master/model3/include/wells.sch3
//   https://github.com/OPM/opm-tests/blob/master/model3/include/wells.sch5
// Copyright (C) 2018 Equinor
// Licensed under the Open Database License (ODbL) v1.0
//   http://opendatacommons.org/licenses/odbl/1.0/
// Individual contents are licensed under the Database Contents License (DbCL) v1.0
//   http://opendatacommons.org/licenses/dbcl/1.0/

    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC

OIL
GAS
WATER

DIMENS
  20 20 20 /

START
1 JUL 2006 /

GRID

DXV
  20*100 /

DYV
  20*100 /

DZV
  20*10 /

DEPTHZ
  441*2000.0 /

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /
SCHEDULE
DATES             -- 1
 1 JUL 2007/
/
WELSPECS
--WELL  GROUP  IHEEL JHEEL       DREF PHASE       DRAD INFEQ SIINS XFLOW PRTAB  DENS
 'OP1' 'PROD'      4     4       2643   OIL         1*    1*  SHUT   YES    1*   SEG /
/

COMPDAT
--WELL     I     J    K1    K2 OP/SH  SATN       TRAN      WBDIA         KH       SKIN DFACT   DIR      PEQVR
--------------------------------------------------------------------------------------------------------------
 'OP1'     4     4    15    15  OPEN    1* 397.772162      0.248 24635.0747          0    1*     Y 3.42355664 /
 'OP1'     4     5    15    15  OPEN    1*  408.50499      0.248 25299.7858          0    1*     Y 3.42355614 /
 'OP1'     4     6    15    15  OPEN    1* 408.504745      0.248 25299.7802          0    1*     Y 3.42356042 /
 'OP1'     4     7    15    15  OPEN    1* 408.505053      0.248 25299.7908          0    1*     Y 3.42355664 /
 'OP1'     4     8    15    15  OPEN    1* 408.505024      0.248 25299.7891          0    1*     Y 3.42355664 /
 'OP1'     4     9    15    15  OPEN    1* 408.504802      0.248 25299.7837          0    1*     Y 3.42356042 /
 'OP1'     4    10    15    15  OPEN    1* 408.505031      0.248 25299.7894          0    1*     Y 3.42355664 /
 'OP1'     4    11    15    15  OPEN    1* 408.504922      0.248 25299.7827          0    1*     Y 3.42355664 /
 'OP1'     4    12    15    15  OPEN    1* 408.505055      0.248 25299.7904          0    1*     Y 3.42355639 /
 'OP1'     4    13    15    15  OPEN    1* 408.504994      0.248 25299.7872          0    1*     Y 3.42355664 /
 'OP1'     4    14    15    15  OPEN    1* 408.504946      0.248 25299.7842          0    1*     Y 3.42355664 /
 'OP1'     4    15    15    15  OPEN    1* 408.505053      0.248 25299.7908          0    1*     Y 3.42355664 /
 'OP1'     4    16    15    15  OPEN    1*  214.66929      0.248 13295.0368          0    1*     Y 3.42355992 /
--------------------------------------------------------------------------------------------------------------
/

WELSEGS
--WELL       TDEP       CLEN        VOL  TYPE DROPT MPMOD
 'OP1'       2643       2645         1*   ABS   HFA    1* /
--SEGS  SEGE BRNCH  SEGJ       CLEN       NDEP       TDIA      ROUGH       AREA
     2     2     1     1 2687.90045       2643      0.159    0.00015         1* /
     3     3     1     2 2767.90542       2643      0.159    0.00015         1* /
     4     4     1     3 2847.91036       2643      0.159    0.00015         1* /
     5     5     1     4 2927.91531       2643      0.159    0.00015         1* /
     6     6     1     5 3007.92027       2643      0.159    0.00015         1* /
     7     7     1     6 3087.92522       2643      0.159    0.00015         1* /
     8     8     1     7 3167.93016       2643      0.159    0.00015         1* /
     9     9     1     8 3247.93511       2643      0.159    0.00015         1* /
    10    10     1     9 3327.94006       2643      0.159    0.00015         1* /
    11    11     1    10 3407.94502       2643      0.159    0.00015         1* /
    12    12     1    11 3487.94997       2643      0.159    0.00015         1* /
    13    13     1    12 3567.95492       2643      0.159    0.00015         1* /
    14    14     1    13 3647.95988       2643      0.159    0.00015         1* /
    15    15     1    14       3650       2643      0.159    0.00015         1* /
-- ICD segments ----------------------------------------------------------------
    16    16     2     2 2688.00045       2643      0.159    0.00015         1* /
    17    17     3     3 2768.00542       2643      0.159    0.00015         1* /
    18    18     4     4 2848.01036       2643      0.159    0.00015         1* /
    19    19     5     5 2928.01531       2643      0.159    0.00015         1* /
    20    20     6     6 3008.02027       2643      0.159    0.00015         1* /
    21    21     7     7 3088.02522       2643      0.159    0.00015         1* /
    22    22     8     8 3168.03016       2643      0.159    0.00015         1* /
    23    23     9     9 3248.03511       2643      0.159    0.00015         1* /
    24    24    10    10 3328.04006       2643      0.159    0.00015         1* /
    25    25    11    11 3408.04502       2643      0.159    0.00015         1* /
    26    26    12    12 3488.04997       2643      0.159    0.00015         1* /
    27    27    13    13 3568.05492       2643      0.159    0.00015         1* /
    28    28    14    14 3648.05988       2643      0.159    0.00015         1* /
/

WSEGSICD
--WELL  SEGS  SEGE   STRENGTH      SCALE       DCAL       VCAL     WLFRAC     TWIDTH     VRATIO  CALC      RATMX OP/SH
-----------------------------------------------------------------------------------------------------------------------
 'OP1'    16    16      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    17    17      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    18    18      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    19    19      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    20    20      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    21    21      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    22    22      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    23    23      0.005         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    24    24 0.00330154         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    25    25      0.003         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    26    26      0.003         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    27    27      0.003         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
 'OP1'    28    28      0.003         12         1*         1*        0.7         1*         1*     2         1*  OPEN /
-----------------------------------------------------------------------------------------------------------------------
/

COMPSEGS
 'OP1' /
--   I     J     K BRNCH       MD_S       MD_E   DIR IJK_E       CDEP  CLEN SEGNO
     4     4    15     2 2647 2727    1*    1*       2643    1*    16 /
     4     5    15     3 2727 2807    1*    1*       2643    1*    17 /
     4     6    15     4 2807 2887    1*    1*       2643    1*    18 /
     4     7    15     5 2887 2967    1*    1*       2643    1*    19 /
     4     8    15     6 2967 3047    1*    1*       2643    1*    20 /
     4     9    15     7 3047 3127   1*    1*       2643    1*    21 /
     4    10    15     8 3127 3207    1*    1*       2643    1*    22 /
     4    11    15     9 3207 3287    1*    1*       2643    1*    23 /
     4    12    15    10 3287 3367    1*    1*       2643    1*    24 /
     4    13    15    11 3367  3447    1*    1*       2643    1*    25 /
     4    14    15    12  3447 3527    1*    1*       2643    1*    26 /
     4    15    15    13 3527  3607    1*    1*       2643    1*    27 /
     4    16    15    14  3607 3687    1*    1*       2643    1*    28 /
/

WCONPROD
--WELL OP/SH   CTL       ORAT       WRAT       GRAT       LRAT       RRAT        BHP        THP   VFP        ALQ
 'OP1'  OPEN  ORAT       3000       3000     300000       3000         1*         60          3*     /
/

DATES             -- 2
 10  JUL 2008 /
/

WELSPECS
--WELL  GROUP  IHEEL JHEEL       DREF PHASE       DRAD INFEQ SIINS XFLOW PRTAB  DENS
 'OP2' 'PROD'      4     4       2643   OIL         1*    1*  SHUT   YES    1*   SEG /
/

COMPDAT
--WELL     I     J    K1    K2 OP/SH  SATN       TRAN      WBDIA         KH       SKIN DFACT   DIR      PEQVR
--------------------------------------------------------------------------------------------------------------
 'OP2'     4     4    15    15  OPEN    1* 397.772162      0.248 24635.0747          0    1*     Y 3.42355664 /
 'OP2'     4     5    15    15  OPEN    1*  408.50499      0.248 25299.7858          0    1*     Y 3.42355614 /
 'OP2'     4     6    15    15  OPEN    1* 408.504745      0.248 25299.7802          0    1*     Y 3.42356042 /
 'OP2'     4     7    15    15  OPEN    1* 408.505053      0.248 25299.7908          0    1*     Y 3.42355664 /
 'OP2'     4     8    15    15  OPEN    1* 408.505024      0.248 25299.7891          0    1*     Y 3.42355664 /
 'OP2'     4     9    15    15  OPEN    1* 408.504802      0.248 25299.7837          0    1*     Y 3.42356042 /
 'OP2'     4    10    15    15  OPEN    1* 408.505031      0.248 25299.7894          0    1*     Y 3.42355664 /
 'OP2'     4    11    15    15  OPEN    1* 408.504922      0.248 25299.7827          0    1*     Y 3.42355664 /
 'OP2'     4    12    15    15  OPEN    1* 408.505055      0.248 25299.7904          0    1*     Y 3.42355639 /
 'OP2'     4    13    15    15  OPEN    1* 408.504994      0.248 25299.7872          0    1*     Y 3.42355664 /
 'OP2'     4    14    15    15  OPEN    1* 408.504946      0.248 25299.7842          0    1*     Y 3.42355664 /
 'OP2'     4    15    15    15  OPEN    1* 408.505053      0.248 25299.7908          0    1*     Y 3.42355664 /
 'OP2'     4    16    15    15  OPEN    1*  214.66929      0.248 13295.0368          0    1*     Y 3.42355992 /
--------------------------------------------------------------------------------------------------------------
/

WELSEGS
--WELL       TDEP       CLEN        VOL  TYPE DROPT MPMOD
 'OP2'       2643       2645         1*   ABS   HFA    1* /
--SEGS  SEGE BRNCH  SEGJ       CLEN       NDEP       TDIA      ROUGH       AREA
     2     2     1     1 2687.90045       2643      0.159    0.00015         1* /
     3     3     1     2 2767.90542       2643      0.159    0.00015         1* /
     4     4     1     3 2847.91036       2643      0.159    0.00015         1* /
     5     5     1     4 2927.91531       2643      0.159    0.00015         1* /
     6     6     1     5 3007.92027       2643      0.159    0.00015         1* /
     7     7     1     6 3087.92522       2643      0.159    0.00015         1* /
     8     8     1     7 3167.93016       2643      0.159    0.00015         1* /
     9     9     1     8 3247.93511       2643      0.159    0.00015         1* /
    10    10     1     9 3327.94006       2643      0.159    0.00015         1* /
    11    11     1    10 3407.94502       2643      0.159    0.00015         1* /
    12    12     1    11 3487.94997       2643      0.159    0.00015         1* /
    13    13     1    12 3567.95492       2643      0.159    0.00015         1* /
    14    14     1    13 3647.95988       2643      0.159    0.00015         1* /
    15    15     1    14       3650       2643      0.159    0.00015         1* /
-- ICD segments ----------------------------------------------------------------
    16    16     2     2 2699.90045       2643      0.159    0.00015         1* /
    17    17     3     3 2779.90542       2643      0.159    0.00015         1* /
    18    18     4     4 2859.91036       2643      0.159    0.00015         1* /
    19    19     5     5 2939.91531       2643      0.159    0.00015         1* /
    20    20     6     6 3019.92027       2643      0.159    0.00015         1* /
    21    21     7     7 3099.92522       2643      0.159    0.00015         1* /
    22    22     8     8 3179.93016       2643      0.159    0.00015         1* /
    23    23     9     9 3259.93511       2643      0.159    0.00015         1* /
    24    24    10    10 3339.94006       2643      0.159    0.00015         1* /
    25    25    11    11 3419.94502       2643      0.159    0.00015         1* /
    26    26    12    12 3499.94997       2643      0.159    0.00015         1* /
    27    27    13    13 3579.95492       2643      0.159    0.00015         1* /
    28    28    14    14 3659.95988       2643      0.159    0.00015         1* /
/

WSEGAICD
--WELL  SEGS  SEGE   STRENGTH      SCALE       DCAL       VCAL     WLFRAC     TWIDTH     VRATIO  CALC      RATMX     RATEXP
--          VFEXP OP/SH      ODEXP      WDEXP      GDEXP      OVEXP      WVEXP      GWEXP
-----------------------------------------------------------------------------------------------------------------------------------
 'OP2'    16    16      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    17    17      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    18    18      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    19    19      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    20    20      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    21    21      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    22    22      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    23    23      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    24    24      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    25    25      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    26    26      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    27    27      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
 'OP2'    28    28      1e-06         12       1000          1        0.7       0.05          5     2         1*        3.5
              0.3  OPEN         1*         1*         1*         1*         1*         1* /
-----------------------------------------------------------------------------------------------------------------------------------
/

COMPSEGS
 'OP2' /
--   I     J     K BRNCH       MD_S       MD_E   DIR IJK_E       CDEP  CLEN SEGNO
     4     4    15     2 2647.89796 2727.90295    1*    1*       2643    1*    16 /
     4     5    15     3 2727.90295 2807.90789    1*    1*       2643    1*    17 /
     4     6    15     4 2807.90789 2887.91282    1*    1*       2643    1*    18 /
     4     7    15     5 2887.91282 2967.91779    1*    1*       2643    1*    19 /
     4     8    15     6 2967.91779 3047.92274    1*    1*       2643    1*    20 /
     4     9    15     7 3047.92274 3127.92769    1*    1*       2643    1*    21 /
     4    10    15     8 3127.92769 3207.93264    1*    1*       2643    1*    22 /
     4    11    15     9 3207.93264 3287.93758    1*    1*       2643    1*    23 /
     4    12    15    10 3287.93758 3367.94254    1*    1*       2643    1*    24 /
     4    13    15    11 3367.94254  3447.9475    1*    1*       2643    1*    25 /
     4    14    15    12  3447.9475 3527.95244    1*    1*       2643    1*    26 /
     4    15    15    13 3527.95244  3607.9574    1*    1*       2643    1*    27 /
     4    16    15    14  3607.9574 3687.96236    1*    1*       2643    1*    28 /
/

-- modified some connection lengths to test the scaling factor
COMPSEGS
 'OP1' /
--   I     J     K BRNCH       MD_S       MD_E   DIR IJK_E       CDEP  CLEN SEGNO
     4     4    15     2 2647 2687    1*    1*       2643    1*    16 / -- modified connection length - 40
     4     5    15     3 2687 2727    1*    1*       2643    1*    17 / -- modified connection length - 40
     4     6    15     4 2727 2767    1*    1*       2643    1*    18 / -- modified connection length - 40
     4     7    15     5 2767 2847    1*    1*       2643    1*    19 / -- modified connection length - 80
     4     8    15     6 2847 3047    1*    1*       2643    1*    20 / -- modified connection length - 200
     4     9    15     7 3047 3127    1*    1*       2643    1*    21 /
     4    10    15     8 3127 3207    1*    1*       2643    1*    22 /
     4    11    15     9 3207 3287    1*    1*       2643    1*    23 /
     4    12    15    10 3287 3367    1*    1*       2643    1*    24 /
     4    13    15    11 3367  3447    1*    1*       2643    1*    25 /
     4    14    15    12  3447 3527    1*    1*       2643    1*    26 /
     4    15    15    13 3527  3607    1*    1*       2643    1*    27 /
     4    16    15    14  3607 3687    1*    1*       2643    1*    28 /
/

WCONPROD
--WELL OP/SH   CTL       ORAT       WRAT       GRAT       LRAT       RRAT        BHP        THP   VFP        ALQ
 'OP2'  OPEN  ORAT       3000       3000     300000       3000         1*        120          3* /
/

DATES             -- 3
 11  JUL 2008 /
/
)");
    const auto es    = ::Opm::EclipseState { deck };
    const auto sched = ::Opm::Schedule { deck, es };// std::make_shared<const ::Opm::Python>() };
    {
        // check well OP1 at the first report step
        const auto& well_op1 = sched.getWell("OP1", 1);
        BOOST_CHECK(well_op1.isMultiSegment());
        const auto& segment_set = well_op1.getSegments();
        BOOST_CHECK_EQUAL(segment_set.size(), 28U);
        {
            const auto& segment = segment_set.getFromSegmentNumber(15);
            BOOST_CHECK(!segment.isSpiralICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(16);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./80.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(17);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./80.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(27);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./80.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(28);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./80.);
            BOOST_CHECK(!segment.isAICD());
        }
    }

    {
        // check well OP2 at the second report step
        const auto& well_op2 = sched.getWell("OP2", 2);
        BOOST_CHECK(well_op2.isMultiSegment());
        const auto& segment_set2 = well_op2.getSegments();
        BOOST_CHECK_EQUAL(segment_set2.size(), 28U);
        {
            const auto& segment = segment_set2.getFromSegmentNumber(15);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set2.getFromSegmentNumber(16);
            BOOST_CHECK(segment.isAICD());
            BOOST_CHECK(!segment.isSpiralICD());
        }
        {
            const auto& segment = segment_set2.getFromSegmentNumber(17);
            BOOST_CHECK(segment.isAICD());
            BOOST_CHECK(!segment.isSpiralICD());
        }
        {
            const auto& segment = segment_set2.getFromSegmentNumber(27);
            BOOST_CHECK(segment.isAICD());
            BOOST_CHECK(!segment.isSpiralICD());
        }
        {
            const auto& segment = segment_set2.getFromSegmentNumber(28);
            BOOST_CHECK(segment.isAICD());
            BOOST_CHECK(!segment.isSpiralICD());
        }
    }
    {
        // check well OP1 at the second report step
        const auto& well_op1 = sched.getWell("OP1", 2);
        BOOST_CHECK(well_op1.isMultiSegment());
        const auto& segment_set = well_op1.getSegments();
        BOOST_CHECK_EQUAL(segment_set.size(), 28U);
        {
            const auto& segment = segment_set.getFromSegmentNumber(15);
            BOOST_CHECK(!segment.isSpiralICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(16);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./40.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(17);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./40.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(18);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./40.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(19);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./80.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(20);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./200.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(27);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./80.);
            BOOST_CHECK(!segment.isAICD());
        }
        {
            const auto& segment = segment_set.getFromSegmentNumber(28);
            BOOST_CHECK(segment.isSpiralICD());
            BOOST_CHECK_EQUAL(segment.spiralICD().scalingFactor(), 12./80.);
            BOOST_CHECK(!segment.isAICD());
        }
    }
}

BOOST_AUTO_TEST_CASE(WrongDistanceCOMPSEGS)
{
    const auto dir_z = Opm::Connection::Direction::Z;
    const auto dir_x = Opm::Connection::Direction::X;
    const auto kind = Opm::Connection::CTFKind::DeckValue;

    Opm::EclipseGrid grid { 20,20,20, 1.0, 1.0, 25., 2500.0 };

    const auto depth = 0.0;
    const auto state = Opm::Connection::State::OPEN;

    auto ctf_props = Opm::Connection::CTFProperties{};

    ctf_props.CF = 200.0;
    ctf_props.Kh = 17.29;
    ctf_props.rw = 0.25;

    Opm::WellConnections connection_set(Opm::Connection::Order::TRACK, 10,10);
    connection_set.add({ 19, 0, 0, grid.getGlobalIndex(19,0,0), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 1, grid.getGlobalIndex(19,0,1), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 2, grid.getGlobalIndex(19,0,2), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });

    connection_set.add({ 18, 0, 1, grid.getGlobalIndex(18,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 17, 0, 1, grid.getGlobalIndex(17,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 16, 0, 1, grid.getGlobalIndex(16,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 15, 0, 1, grid.getGlobalIndex(15,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });

    BOOST_CHECK_EQUAL( 7U , connection_set.size() );

    const std::string compsegs_string =
        "GRID \n"
        "PORO \n"
        "8000*0.1 /\n"
        "PERMX \n"
        "8000*1 /\n"
        "PERMY \n"
        "8000*0.1 /\n"
        "PERMZ \n"
        "8000*0.01 /\n"
        "SCHEDULE \n"
        "WELSEGS \n"
        "'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'H--' 'HO' /\n"
        "2         2      1      1    2537.5 2537.5  0.3   0.00010 /\n"
        "3         3      1      2    2562.5 2562.5  0.2  0.00010 /\n"
        "4         4      2      2    2737.5 2537.5  0.2  0.00010 /\n"
        "6         6      2      4    3037.5 2539.5  0.2  0.00010 /\n"
        "7         7      2      6    3337.5 2534.5  0.2  0.00010 /\n"
        "/\n"
        "\n"
        "COMPSEGS\n"
        "PROD01 / \n"
        "20    1     1     1   2512.5   2525.0 /\n"
        "20    1     2     1   2525.0   2550.0 /\n"
        "20    1     3     1   2550.0   2545.0 /\n"
        "19    1     2     2   2637.5   2837.5 /\n"
        "18    1     2     2   2837.5   3037.5 /\n"
        "17    1     2     2   3037.5   3237.5 /\n"
        "16    1     2     2   3237.5   3437.5 /\n"
        "/\n";

    Opm::Parser parser;
    Opm::Deck deck = parser.parseString(compsegs_string);

    const Opm::DeckKeyword compsegs = deck["COMPSEGS"].back();
    BOOST_CHECK_EQUAL( 8U, compsegs.size() );

    const Opm::DeckKeyword welsegs = deck["WELSEGS"].back();
    Opm::WellSegments segment_set{};
    const Opm::UnitSystem unit_system {}; // Metric by default
    segment_set.loadWELSEGS(welsegs, {}, unit_system);

    BOOST_CHECK_EQUAL(6U, segment_set.size());

    Opm::ErrorGuard   errorGuard;
    Opm::ParseContext parseContext;
    Opm::CompletedCells cells(grid);
    Opm::FieldPropsManager fp(deck, Opm::Phases{true, true, true}, grid, Opm::TableManager());
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_INVALID, Opm::InputErrorAction::THROW_EXCEPTION);
    BOOST_CHECK_THROW(Opm::Compsegs::processCOMPSEGS(compsegs, connection_set, segment_set,
                                                     Opm::ScheduleGrid(grid, fp, cells),
                                                     parseContext, errorGuard, /* links = */ nullptr),
                      Opm::OpmInputError);

    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_INVALID, Opm::InputErrorAction::IGNORE);
    BOOST_CHECK_NO_THROW(Opm::Compsegs::processCOMPSEGS(compsegs, connection_set, segment_set,
                                                        Opm::ScheduleGrid(grid, fp, cells),
                                                        parseContext, errorGuard, /* links = */ nullptr));
}

BOOST_AUTO_TEST_CASE(NegativeDepthCOMPSEGS)
{
    const auto dir_z = Opm::Connection::Direction::Z;
    const auto dir_x = Opm::Connection::Direction::X;
    const auto kind = Opm::Connection::CTFKind::DeckValue;

    Opm::EclipseGrid grid { 20,20,20, 1.0, 1.0, 25.0, 2500.0 };

    const auto depth = 0.0;
    const auto state = Opm::Connection::State::OPEN;

    auto ctf_props = Opm::Connection::CTFProperties{};

    ctf_props.CF = 200.0;
    ctf_props.Kh = 17.29;
    ctf_props.rw = 0.25;

    Opm::WellConnections connection_set(Opm::Connection::Order::TRACK, 10,10);
    connection_set.add({ 19, 0, 0, grid.getGlobalIndex(19,0,0), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 1, grid.getGlobalIndex(19,0,1), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 2, grid.getGlobalIndex(19,0,2), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });

    connection_set.add({ 18, 0, 1, grid.getGlobalIndex(18,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 17, 0, 1, grid.getGlobalIndex(17,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 16, 0, 1, grid.getGlobalIndex(16,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 15, 0, 1, grid.getGlobalIndex(15,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });

    BOOST_CHECK_EQUAL( 7U , connection_set.size() );

    const std::string compsegs_string =
        "GRID \n"
        "PORO \n"
        "8000*0.1 /\n"
        "PERMX \n"
        "8000*1 /\n"
        "PERMY \n"
        "8000*0.1 /\n"
        "PERMZ \n"
        "8000*0.01 /\n"
        "SCHEDULE \n"
        "WELSEGS \n"
        "'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'H--' 'HO' /\n"
        "2         2      1      1    2537.5 2537.5  0.3   0.00010 /\n"
        "3         3      1      2    2562.5 2562.5  0.2  0.00010 /\n"
        "4         4      2      2    2737.5 2537.5  0.2  0.00010 /\n"
        "6         6      2      4    3037.5 2539.5  0.2  0.00010 /\n"
        "7         7      2      6    3337.5 2534.5  0.2  0.00010 /\n"
        "/\n"
        "\n"
        "COMPSEGS\n"
        "PROD01 / \n"
        "20    1     1     1   2512.5   2525.0 /\n"
        "20    1     2     1   2525.0   2550.0 /\n"
        "20    1     3     1   2550.0   2575.0 /\n"
        "19    1     2     2   2637.5   2837.5 2* -8./\n"
        "18    1     2     2   2837.5   3037.5 /\n"
        "17    1     2     2   3037.5   3237.5 /\n"
        "16    1     2     2   3237.5   3437.5 /\n"
        "/\n";

    Opm::Parser parser;
    Opm::Deck deck = parser.parseString(compsegs_string);

    const Opm::DeckKeyword compsegs = deck["COMPSEGS"].back();
    BOOST_CHECK_EQUAL( 8U, compsegs.size() );

    const Opm::DeckKeyword welsegs = deck["WELSEGS"].back();
    Opm::WellSegments segment_set{};
    const Opm::UnitSystem unit_system {}; // Metric by default
    segment_set.loadWELSEGS(welsegs, {}, unit_system);

    BOOST_CHECK_EQUAL(6U, segment_set.size());

    Opm::ErrorGuard   errorGuard;
    Opm::ParseContext parseContext;
    Opm::CompletedCells cells(grid);
    Opm::FieldPropsManager fp(deck, Opm::Phases{true, true, true}, grid, Opm::TableManager());
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_NOT_SUPPORTED, Opm::InputErrorAction::THROW_EXCEPTION);
    BOOST_CHECK_THROW(Opm::Compsegs::processCOMPSEGS(compsegs, connection_set, segment_set,
                                                     Opm::ScheduleGrid(grid, fp, cells),
                                                     parseContext, errorGuard, /* links = */ nullptr),
                      Opm::OpmInputError);

    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_NOT_SUPPORTED, Opm::InputErrorAction::IGNORE);
    BOOST_CHECK_NO_THROW(Opm::Compsegs::processCOMPSEGS(compsegs, connection_set, segment_set,
                                                        Opm::ScheduleGrid(grid, fp, cells),
                                                        parseContext, errorGuard, /* links = */ nullptr));
}

BOOST_AUTO_TEST_CASE(testwsegvalv)
{
    const auto dir_z = Opm::Connection::Direction::Z;
    const auto dir_x = Opm::Connection::Direction::X;
    const auto kind = Opm::Connection::CTFKind::DeckValue;
    Opm::EclipseGrid grid { 20,20,20, 1.0, 1.0, 25.0, 2500.0 };

    const auto depth = 0.0;
    const auto state = Opm::Connection::State::OPEN;

    auto ctf_props = Opm::Connection::CTFProperties{};

    ctf_props.CF = 200.0;
    ctf_props.Kh = 17.29;
    ctf_props.rw = 0.25;

    Opm::WellConnections connection_set(Opm::Connection::Order::TRACK, 10,10);
    connection_set.add({ 19, 0, 0, grid.getGlobalIndex(19,0,0), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 1, grid.getGlobalIndex(19,0,1), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 19, 0, 2, grid.getGlobalIndex(19,0,2), 1, state, dir_z, kind, 0, depth, ctf_props, 0, true });

    connection_set.add({ 18, 0, 1, grid.getGlobalIndex(18,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 17, 0, 1, grid.getGlobalIndex(17,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 16, 0, 1, grid.getGlobalIndex(16,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });
    connection_set.add({ 15, 0, 1, grid.getGlobalIndex(15,0,1), 1, state, dir_x, kind, 0, depth, ctf_props, 0, true });

    BOOST_CHECK_EQUAL( 7U , connection_set.size() );

    const std::string compsegs_string =
        "GRID \n"
        "PORO \n"
        "8000*0.1 /\n"
        "PERMX \n"
        "8000*1 /\n"
        "PERMY \n"
        "8000*0.1 /\n"
        "PERMZ \n"
        "8000*0.01 /\n"
        "SCHEDULE \n"
        "WELSEGS \n"
        "'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'HF-' 'HO' /\n"
        "2         2      1      1    2537.5 2537.5  0.3   0.00010 /\n"
        "3         3      1      2    2562.5 2562.5  0.2  0.00010 /\n"
        "4         4      2      2    2737.5 2537.5  0.2  0.00010 /\n"
        "6         6      2      4    3037.5 2539.5  0.2  0.00010 /\n"
        "7         7      2      6    3337.5 2534.5  0.2  0.00010 /\n"
        "8         8      3      6    3037.6 2539.5  0.2  0.00015 /\n"
        "9         9      4      7    3337.6 2534.5  0.2  0.00015 /\n"
        "/\n"
        "\n"
        "COMPSEGS\n"
        "PROD01 / \n"
        "20    1     1     1   2512.5   2525.0 /\n"
        "20    1     2     1   2525.0   2550.0 /\n"
        "20    1     3     1   2550.0   2575.0 /\n"
        "19    1     2     2   2637.5   2837.5 /\n"
        "18    1     2     2   2837.5   3037.5 /\n"
        "17    1     2     3   2937.5   3137.5 /\n"
        "16    1     2     4   3237.5   3437.5 /\n"
        "/\n"
        "WSEGVALV\n"
        "'PROD01'  8   0.002  5. /\n"
        "'PROD01'  9   0.001  6. 0. 1.2 0.1 8. SHUT 9./\n"
        "/\n";

    Opm::Parser parser;
    Opm::Deck deck = parser.parseString(compsegs_string);

    const Opm::DeckKeyword compsegs = deck["COMPSEGS"].back();
    BOOST_CHECK_EQUAL( 8U, compsegs.size() );

    const Opm::DeckKeyword welsegs = deck["WELSEGS"].back();
    Opm::WellSegments segment_set{};
    const Opm::UnitSystem unit_system {}; // Metric by default
    segment_set.loadWELSEGS(welsegs, {}, unit_system);

    BOOST_CHECK_EQUAL(8U, segment_set.size());

    Opm::ErrorGuard   errorGuard;
    Opm::ParseContext parseContext;
    Opm::CompletedCells cells(grid);
    Opm::FieldPropsManager fp(deck, Opm::Phases{true, true, true}, grid, Opm::TableManager());
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_INVALID, Opm::InputErrorAction::THROW_EXCEPTION);
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_NOT_SUPPORTED, Opm::InputErrorAction::THROW_EXCEPTION);
    BOOST_CHECK_NO_THROW(Opm::Compsegs::processCOMPSEGS(compsegs, connection_set, segment_set,
                                                        Opm::ScheduleGrid(grid, fp, cells),
                                                        parseContext, errorGuard, /* links = */ nullptr));

    // checking the WSEGVALV segment
    const Opm::DeckKeyword wsegvalv = deck["WSEGVALV"].back();
    BOOST_CHECK_EQUAL(2U, wsegvalv.size());

    const Opm::DeckRecord& record1 = wsegvalv.getRecord(0);
    const int seg1 = record1.getItem<Opm::ParserKeywords::WSEGVALV::SEGMENT_NUMBER>().get< int >(0);
    BOOST_CHECK_EQUAL(8, seg1);

    const Opm::DeckRecord& record2 = wsegvalv.getRecord(1);
    const int seg2 = record2.getItem<Opm::ParserKeywords::WSEGVALV::SEGMENT_NUMBER>().get< int >(0);
    BOOST_CHECK_EQUAL(9, seg2);

    const auto segvalv_map = Opm::Valve::fromWSEGVALV(wsegvalv);
    BOOST_CHECK_EQUAL(1U, segvalv_map.size());

    const auto it = segvalv_map.begin();
    const std::string& well_name = it->first;
    BOOST_CHECK_EQUAL(well_name, "PROD01");

    const auto& segvalv_vector = it->second;
    BOOST_CHECK_EQUAL(2U, segvalv_vector.size());

    const int segment_number1 = segvalv_vector[0].first;
    BOOST_CHECK_EQUAL(8, segment_number1);
    const Opm::Valve& valve1 = segvalv_vector[0].second;

    Opm::Segment segment1 = segment_set.getFromSegmentNumber(segment_number1);
    const double segment_length1 = segment_set.segmentLength(segment_number1);
    segment1.updateValve(valve1, segment_length1);
    BOOST_CHECK(Opm::Segment::SegmentType::VALVE==segment1.segmentType());

    const Opm::Valve& valv1 = segment1.valve();
    BOOST_CHECK_EQUAL(valv1.conFlowCoefficient(), 0.002);
    BOOST_CHECK_EQUAL(valv1.conCrossArea(), 5.);
    BOOST_CHECK_EQUAL(valv1.conMaxCrossArea(), 0.031415926535897934);
    BOOST_CHECK_CLOSE(valv1.pipeAdditionalLength(), 0.1, 1.e-10);
    BOOST_CHECK_EQUAL(valv1.pipeDiameter(), 0.2);
    BOOST_CHECK_EQUAL(valv1.pipeRoughness(), 0.00015);
    BOOST_CHECK_EQUAL(valv1.pipeCrossArea(), 0.031415926535897934);
    BOOST_CHECK(valv1.status()==Opm::ICDStatus::OPEN);

    const int segment_number2 = segvalv_vector[1].first;
    BOOST_CHECK_EQUAL(9, segment_number2);
    const Opm::Valve& valve2 = segvalv_vector[1].second;
    Opm::Segment segment2 = segment_set.getFromSegmentNumber(segment_number1);
    const double segment_length2 = segment_set.segmentLength(segment_number2);
    // checking the original segment input
    BOOST_CHECK_EQUAL(segment2.internalDiameter(), 0.2);
    BOOST_CHECK_EQUAL(segment2.roughness(), 0.00015);
    BOOST_CHECK_EQUAL(segment2.crossArea(), 0.031415926535897934);

    segment2.updateValve(valve2, segment_length2);
    BOOST_CHECK(Opm::Segment::SegmentType::VALVE ==segment2.segmentType());

    const Opm::Valve& valv2 = segment2.valve();
    BOOST_CHECK_EQUAL(valv2.conFlowCoefficient(), 0.001);
    BOOST_CHECK_EQUAL(valv2.conCrossArea(), 6.);
    BOOST_CHECK_EQUAL(valv2.conMaxCrossArea(), 9.);
    BOOST_CHECK_EQUAL(valv2.pipeAdditionalLength(), 0.0);
    BOOST_CHECK_EQUAL(valv2.pipeDiameter(), 1.2);
    BOOST_CHECK_EQUAL(valv2.pipeRoughness(), 0.1);
    BOOST_CHECK_EQUAL(valv2.pipeCrossArea(), 8.);
    BOOST_CHECK(valv2.status()==Opm::ICDStatus::SHUT);

    // valve changes the segment data
    BOOST_CHECK_EQUAL(segment2.internalDiameter(), valv2.pipeDiameter());
    BOOST_CHECK_EQUAL(segment2.roughness(), valv2.pipeRoughness());
    BOOST_CHECK_EQUAL(segment2.crossArea(), valv2.pipeCrossArea());
}

namespace {
    Opm::Schedule make_schedule(const std::string& fname)
    {
        Opm::Parser parser;
        Opm::Deck deck = parser.parseFile(fname);
        Opm::EclipseState st(deck);
        return Opm::Schedule(deck, st);
    }

    // Shared RUNSPEC/GRID preamble (a 20x20x20 box grid, DX = DY = 100 m,
    // DZ = 10 m) used by the thermal MSW tests below.  Each test appends its
    // own SCHEDULE section to this string.
    const std::string thermalMSWGridPreamble = R"(RUNSPEC
OIL
WATER
GAS
DIMENS
  20 20 20 /
GRID
DXV
  20*100 /
DYV
  20*100 /
DZV
  20*10 /
DEPTHZ
  441*2000.0 /
PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /
SCHEDULE
)";
} // Anonymous namespace

BOOST_AUTO_TEST_CASE(MSW_SEGMENT_LENGTH) {
    const auto& sched = make_schedule("MSW.DATA");
    const auto& well = sched.getWell("PROD01", 0);
    const auto& segments = well.getSegments();
    BOOST_CHECK_CLOSE( segments.segmentLength(1), 2512.50, 1e-5);
    BOOST_CHECK_CLOSE( segments.segmentLength(2), 25, 1e-5);
    BOOST_CHECK_CLOSE( segments.segmentLength(6), 25, 1e-5);
    BOOST_CHECK_CLOSE( segments.segmentLength(7), 200, 1e-5);

    BOOST_CHECK_CLOSE( segments.segmentDepthChange(1), 2512.50, 1e-5);
    BOOST_CHECK_CLOSE( segments.segmentDepthChange(2), 22, 1e-5);
    BOOST_CHECK_CLOSE( segments.segmentDepthChange(6), 21, 1e-5);
    BOOST_CHECK_CLOSE( segments.segmentDepthChange(7),  4, 1e-5);
}

BOOST_AUTO_TEST_CASE(MSW_BRANCH_SEGMENTS) {
    const auto& sched = make_schedule("MSW.DATA");
    const auto& well = sched.getWell("PROD01", 0);
    const auto& segments = well.getSegments();
    {
        auto seg100 = segments.branchSegments(100);
        BOOST_CHECK(seg100.empty());
    }
    {
        auto seg1 = segments.branchSegments(1);
        BOOST_CHECK_EQUAL( seg1.size(), 6U );
        const std::vector<int> expected = {1,2,3,4,5,6};
        for (std::size_t index = 0; index < seg1.size(); index++)
            BOOST_CHECK_EQUAL( expected[index], seg1[index].segmentNumber());
    }
    {
        auto seg2 = segments.branchSegments(2);
        const std::vector<int> expected = {7,8,9,10,11};
        BOOST_CHECK_EQUAL( seg2.size(), 5U );
        for (std::size_t index = 0; index < seg2.size(); index++)
            BOOST_CHECK_EQUAL( expected[index], seg2[index].segmentNumber());
    }
    {
        auto seg5 = segments.branchSegments(5);
        const std::vector<int> expected = {22,23,24,25,26};
        BOOST_CHECK_EQUAL( seg5.size(), 5U );
        for (std::size_t index = 0; index < seg5.size(); index++)
            BOOST_CHECK_EQUAL( expected[index], seg5[index].segmentNumber());
    }
}

BOOST_AUTO_TEST_CASE(Branches) {
    const auto& sched = make_schedule("MSW.DATA");
    const auto& well = sched.getWell("PROD01", 0);
    const auto& segments = well.getSegments();
    std::set<int> expected = {1,2,3,4,5};
    BOOST_CHECK( expected == segments.branches() );
}

BOOST_AUTO_TEST_CASE(MULTIPLE_WELSEGS) {
    const auto& sched1 = make_schedule("MSW.DATA");
    const auto& sched2 = make_schedule("MSW_2WELSEGS.DATA");

    const auto& well1 = sched1.getWell("PROD01", 0);
    const auto& segments1 = well1.getSegments();
    const auto& well2 = sched2.getWell("PROD01", 0);
    const auto& segments2 = well2.getSegments();

    BOOST_CHECK(segments1 == segments2);
}

BOOST_AUTO_TEST_CASE(Node_XY_ABS_Individual)
{
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
DIMENS
  20 20 20 /

GRID

DXV
  20*100 /

DYV
  20*100 /

DZV
  20*10 /

DEPTHZ
  441*2000.0 /

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /

SCHEDULE

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/

COMPDAT
 'PROD01' 20 20 1 5 'OPEN' /
/

WELSEGS
'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'HF-' 'HO' 123.456 789.012 /
2         2      1      1    2537.5 2525.5  0.3  0.00010 2* 123.456 789.012 /
3         3      1      2    2562.5 2562.5  0.2  0.00010 2* 123.456 789.012 /
4         7      2      2    2737.5 2537.5  0.2  0.00010 2* 123.456 789.012 /
8         8      3      7    3337.6 2534.5  0.2  0.00015 2* 123.456 789.012 /
/

COMPSEGS
-- Name
  'PROD01' /
-- I    J     K   Branch
  20    20     1     1   2512.5   2525.0 /
  20    20     2     1   2525.0   2550.0 /
  20    20     3     1   2550.0   2575.0 /
  20    20     4     1   2637.5   2837.5 /
  20    20     5     1   2837.5   3037.5 /
/
)");

    const auto es    = ::Opm::EclipseState { deck };
    const auto sched = ::Opm::Schedule { deck, es, std::make_shared<const ::Opm::Python>() };

    const auto& segments = sched[0].wells("PROD01").getSegments();
    for (const auto& segment : segments) {
        BOOST_CHECK_CLOSE(segment.node_X(), 123.456, 1.0e-8);
        BOOST_CHECK_CLOSE(segment.node_Y(), 789.012, 1.0e-8);
    }
    // checking the segments that input with multiple segments per record in WELSEGS
    constexpr double inc_length = (2737.5 - 2537.5) / 4.;
    constexpr double inc_depth = (2537.5 - 2525.5) / 4.;
    for (int segment_number = 4; segment_number <= 7; ++segment_number) {
        const auto& segment = segments.getFromSegmentNumber(segment_number);
        BOOST_CHECK_CLOSE(segment.depth(), 2525.5 + (segment_number - 3) * inc_depth, 1.e-8);
        BOOST_CHECK_CLOSE(segment.totalLength(), 2537.5 + (segment_number - 3) * inc_length, 1.e-8);
    }
}

BOOST_AUTO_TEST_CASE(ThermalMSW_ScheduleIntegration)
{
    // WELSEGS items 10-12 (record 1) and 13-15 (subsequent records) provide
    // the pipe-wall properties used by the thermal option.  Segment 2 sets its
    // own values while the remaining segments fall back to the record 1 values.
    //
    // COMPSEGS item 10 (THERMAL_LENGTH) provides the effective connection
    // length used by the same thermal option; connections that leave it
    // defaulted are populated with the grid-block thickness in the penetration
    // direction.
    const auto deck = ::Opm::Parser{}.parseString(thermalMSWGridPreamble + R"(
RUNSPEC
OIL
GAS
WATER

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/

COMPDAT
 'PROD01' 20 20 1 3 'OPEN' /
/

WELSEGS
'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'HF-' 'HO' 0.0 0.0 1.5 2000 50 /
2  2  1  1  2537.5 2525.5  0.3  0.00010 2* 0.0 0.0 2.5 3000 80 /
3  3  1  2  2562.5 2562.5  0.2  0.00010 2* 0.0 0.0 /
/

COMPSEGS
-- Name
  'PROD01' /
-- I    J     K   Branch  Dstart  Dend   3*    ThermLen
  20    20     1     1   2512.5   2525.0  3*   10.0 /
  20    20     2     1   2525.0   2550.0  3*   20.0 /
  20    20     3     1   2550.0   2575.0 /
/

WSEGHEAT
-- Name      Seg1 Seg2 Type Resist Target Temp Interp ContactLen
   'PROD01'   2    2   TEMP  0.02   1*    60.0  1*    5.0 /
   'PROD01'   3    3   SEG   0.04   2     1*    0.7   8.0 /
/
)");

    const auto es    = ::Opm::EclipseState { deck };
    const auto sched = ::Opm::Schedule { deck, es, std::make_shared<const ::Opm::Python>() };

    const auto& segments = sched[0].wells("PROD01").getSegments();

    // Metric to SI conversion factors for the thermal quantities.
    const double kJ  = 1.0e3;     // kJ -> J (Energy)
    const double day = 86400.0;   // day -> s  (ThermalConductivity uses /day)

    // Top segment and segment 3 use the record 1 (default) values.
    for (const int segment_number : {1, 3}) {
        const auto& segment = segments.getFromSegmentNumber(segment_number);
        BOOST_CHECK_CLOSE(segment.wallArea(), 1.5, 1.0e-8);
        BOOST_CHECK_CLOSE(segment.wallVolumetricHeatCapacity(), 2000.0 * kJ, 1.0e-8);
        BOOST_CHECK_CLOSE(segment.wallThermalConductivity(), 50.0 * kJ / day, 1.0e-8);
    }

    // Segment 2 overrides the defaults with its own record values.
    const auto& segment2 = segments.getFromSegmentNumber(2);
    BOOST_CHECK_CLOSE(segment2.wallArea(), 2.5, 1.0e-8);
    BOOST_CHECK_CLOSE(segment2.wallVolumetricHeatCapacity(), 3000.0 * kJ, 1.0e-8);
    BOOST_CHECK_CLOSE(segment2.wallThermalConductivity(), 80.0 * kJ / day, 1.0e-8);

    // COMPSEGS thermal length: explicitly specified on the first two
    // connections (metric length is in metres, so the SI value equals the
    // input value).  The third connection defaults item 10, so the grid-block
    // thickness in the connection's penetration direction (COMPDAT item 13) is
    // substituted.  Here the COMPDAT direction defaults to Z, giving the
    // vertical thickness DZ = 10 m.
    const auto& connections = sched[0].wells("PROD01").getConnections();
    BOOST_CHECK_CLOSE(connections.getFromIJK(19, 19, 0).thermalLength(), 10.0, 1.0e-8);
    BOOST_CHECK_CLOSE(connections.getFromIJK(19, 19, 1).thermalLength(), 20.0, 1.0e-8);
    BOOST_CHECK_CLOSE(connections.getFromIJK(19, 19, 2).thermalLength(), 10.0, 1.0e-8);

    // WSEGHEAT: segment 2 gets a single fixed-temperature (TEMP) coefficient,
    // segment 3 a single segment-to-segment (SEG) coefficient.  The specific
    // thermal resistance has dimension 1/ThermalConductivity, so the SI value
    // is the input scaled by day/kJ.
    using HT = ::Opm::SegmentHeatTransferCoeff;
    const auto& ht2 = segments.getFromSegmentNumber(2).heatTransfer();
    BOOST_REQUIRE_EQUAL(ht2.size(), 1);
    BOOST_CHECK(ht2[0].type() == HT::Type::TEMP);
    BOOST_CHECK_CLOSE(ht2[0].thermalResistance(), 0.02 * day / kJ, 1.0e-8);
    BOOST_REQUIRE(ht2[0].temperature().has_value());
    BOOST_CHECK_CLOSE(*ht2[0].temperature(), 60.0 + 273.15, 1.0e-8); // degC -> K
    BOOST_REQUIRE(ht2[0].contactLength().has_value());
    BOOST_CHECK_CLOSE(*ht2[0].contactLength(), 5.0, 1.0e-8);

    const auto& ht3 = segments.getFromSegmentNumber(3).heatTransfer();
    BOOST_REQUIRE_EQUAL(ht3.size(), 1);
    BOOST_CHECK(ht3[0].type() == HT::Type::SEG);
    BOOST_CHECK_CLOSE(ht3[0].thermalResistance(), 0.04 * day / kJ, 1.0e-8);
    BOOST_CHECK_EQUAL(ht3[0].targetSegment(), 2);
    BOOST_CHECK_CLOSE(ht3[0].interpolationConstant(), 0.7, 1.0e-8);
    BOOST_REQUIRE(ht3[0].contactLength().has_value());
    BOOST_CHECK_CLOSE(*ht3[0].contactLength(), 8.0, 1.0e-8);
    BOOST_CHECK(!ht3[0].temperature().has_value()); // SEG has no temperature

    // The top segment was never named in WSEGHEAT and has no coefficients.
    BOOST_CHECK(segments.getFromSegmentNumber(1).heatTransfer().empty());

    // Overlapping well-name patterns are applied in deck order.  Here 'PROD01'
    // replaces all coefficients on segment 2 with a COMP of resistance 0.01,
    // then the wildcard 'PROD*' updates that COMP to 0.02.  Applied in deck
    // order the final resistance is 0.02; if the records were instead grouped
    // and applied by sorted pattern ('PROD*' sorts before 'PROD01') the
    // replace-all would run last and leave 0.01.
    {
        const auto order_deck = ::Opm::Parser{}.parseString(thermalMSWGridPreamble + R"(
RUNSPEC
OIL
GAS
WATER

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/
COMPDAT
 'PROD01' 20 20 1 3 'OPEN' /
/
WELSEGS
'PROD01' 2512.5 2512.5 1.0e-5 'ABS' /
2  2  1  1  2537.5 2525.5  0.3  0.00010 /
3  3  1  2  2562.5 2562.5  0.2  0.00010 /
/
COMPSEGS
  'PROD01' /
  20    20     1     1   2512.5   2525.0 /
  20    20     2     1   2525.0   2550.0 /
  20    20     3     1   2550.0   2575.0 /
/
WSEGHEAT
   'PROD01' 2 2 COMP  0.01 /
   'PROD*'  2 2 COMP+ 0.02 /
/
)");

        const auto order_es    = ::Opm::EclipseState { order_deck };
        const auto order_sched = ::Opm::Schedule {
            order_deck, order_es, std::make_shared<const ::Opm::Python>()
        };

        const auto& order_ht = order_sched[0].wells("PROD01").getSegments()
            .getFromSegmentNumber(2).heatTransfer();

        BOOST_REQUIRE_EQUAL(order_ht.size(), 1);
        BOOST_CHECK(order_ht[0].type() == HT::Type::COMP);
        BOOST_CHECK_CLOSE(order_ht[0].thermalResistance(), 0.02 * day / kJ, 1.0e-8);
    }
}

namespace {
    // Extract, in deck order, the WSEGHEAT records that apply to a single well
    // name from the (pattern, record) list returned by
    // segmentHeatTransferFromWSEGHEAT().
    std::vector<::Opm::SegmentHeatTransferRecord>
    recordsForWell(const std::vector<std::pair<std::string,
                                               ::Opm::SegmentHeatTransferRecord>>& parsed,
                   const std::string& well_name)
    {
        std::vector<::Opm::SegmentHeatTransferRecord> records;
        for (const auto& [pattern, record] : parsed) {
            if (pattern == well_name) {
                records.push_back(record);
            }
        }
        return records;
    }
} // Anonymous namespace

BOOST_AUTO_TEST_CASE(WSEGHEAT_CoefficientOperations)
{
    using HT   = ::Opm::SegmentHeatTransferCoeff;
    using Type = HT::Type;
    using Op   = HT::Operation;

    // --- Type/operation parsing (WSEGHEAT item 4) --------------------------
    // A bare type replaces the existing coefficient set, a '+' suffix adds to
    // it, a '-' suffix removes from it, and NONE clears it.
    BOOST_CHECK(HT::typeFromString("COMP") == std::make_pair(Type::COMP, Op::REPLACE_ALL));
    BOOST_CHECK(HT::typeFromString("SEG")  == std::make_pair(Type::SEG,  Op::REPLACE_ALL));
    BOOST_CHECK(HT::typeFromString("TEMP") == std::make_pair(Type::TEMP, Op::REPLACE_ALL));
    BOOST_CHECK(HT::typeFromString("COMP+") == std::make_pair(Type::COMP, Op::ADD));
    BOOST_CHECK(HT::typeFromString("SEG+")  == std::make_pair(Type::SEG,  Op::ADD));
    BOOST_CHECK(HT::typeFromString("TEMP+") == std::make_pair(Type::TEMP, Op::ADD));
    BOOST_CHECK(HT::typeFromString("COMP-") == std::make_pair(Type::COMP, Op::REMOVE));
    BOOST_CHECK(HT::typeFromString("SEG-")  == std::make_pair(Type::SEG,  Op::REMOVE));
    BOOST_CHECK(HT::typeFromString("TEMP-") == std::make_pair(Type::TEMP, Op::REMOVE));
    BOOST_CHECK(HT::typeFromString("NONE")  == std::make_pair(Type::NONE, Op::CLEAR));

    // Anything else is an error.
    BOOST_CHECK_THROW(HT::typeFromString("FOO"),   std::invalid_argument);
    BOOST_CHECK_THROW(HT::typeFromString("NONE+"), std::invalid_argument);
    BOOST_CHECK_THROW(HT::typeFromString(""),      std::invalid_argument);

    // --- Applying a sequence of records to a segment -----------------------
    // A sequence of records exercising replace / add / update / remove / clear.
    const auto deck = ::Opm::Parser{}.parseString(R"(SCHEDULE
WSEGHEAT
   'W' 2 2 COMP  0.01 /
   'W' 2 2 SEG+  0.02 3 /
   'W' 2 2 SEG+  0.03 4 /
   'W' 2 2 TEMP+ 0.04 1* 70 /
   'W' 2 2 SEG+  0.05 3 /
   'W' 2 2 COMP- /
   'W' 2 2 SEG-  0   4 /
   'W' 2 2 TEMP  0.06 1* 80 /
   'W' 2 2 NONE /
/
)");

    const auto records = recordsForWell
        (::Opm::segmentHeatTransferFromWSEGHEAT(deck["WSEGHEAT"].back()), "W");
    BOOST_REQUIRE_EQUAL(records.size(), 9);

    const double kJ  = 1.0e3;
    const double day = 86400.0;

    auto findSeg = [](const std::vector<HT>& set, const int target) -> const HT*
    {
        for (const auto& c : set) {
            if ((c.type() == Type::SEG) && (c.targetSegment() == target)) {
                return &c;
            }
        }
        return nullptr;
    };

    ::Opm::Segment seg{};
    const auto& ht = seg.heatTransfer();
    BOOST_CHECK(ht.empty());

    // COMP (replace-all on an empty set) -> a single COMP coefficient.
    seg.updateHeatTransfer(records[0]);
    BOOST_REQUIRE_EQUAL(ht.size(), 1);
    BOOST_CHECK(ht[0].type() == Type::COMP);

    // SEG+ to two distinct targets -> coefficients accumulate.
    seg.updateHeatTransfer(records[1]);
    seg.updateHeatTransfer(records[2]);
    BOOST_REQUIRE_EQUAL(ht.size(), 3);

    // TEMP+ -> the one permitted external-temperature coefficient is added.
    seg.updateHeatTransfer(records[3]);
    BOOST_REQUIRE_EQUAL(ht.size(), 4);

    // SEG+ to an existing target updates in place (size unchanged).
    seg.updateHeatTransfer(records[4]);
    BOOST_REQUIRE_EQUAL(ht.size(), 4);
    {
        const auto* s3 = findSeg(ht, 3);
        BOOST_REQUIRE(s3 != nullptr);
        BOOST_CHECK_CLOSE(s3->thermalResistance(), 0.05 * day / kJ, 1.0e-8);
    }

    // COMP- removes the completion coefficient only.
    seg.updateHeatTransfer(records[5]);
    BOOST_REQUIRE_EQUAL(ht.size(), 3);
    for (const auto& c : ht) {
        BOOST_CHECK(c.type() != Type::COMP);
    }

    // SEG- removes the matching segment-to-segment coefficient (target 4).
    seg.updateHeatTransfer(records[6]);
    BOOST_REQUIRE_EQUAL(ht.size(), 2);
    BOOST_CHECK(findSeg(ht, 4) == nullptr);
    BOOST_CHECK(findSeg(ht, 3) != nullptr);

    // Bare TEMP replaces the whole set with a single TEMP coefficient.
    seg.updateHeatTransfer(records[7]);
    BOOST_REQUIRE_EQUAL(ht.size(), 1);
    BOOST_CHECK(ht[0].type() == Type::TEMP);
    BOOST_REQUIRE(ht[0].temperature().has_value());
    BOOST_CHECK_CLOSE(*ht[0].temperature(), 80.0 + 273.15, 1.0e-8);

    // NONE clears everything.
    seg.updateHeatTransfer(records[8]);
    BOOST_CHECK(ht.empty());

    // A segment may carry at most five SEG coefficients.  Feeding six SEG+
    // records to distinct targets keeps the first five and silently ignores
    // the sixth (target 7).  This reuses the same updateHeatTransfer machinery
    // on a fresh segment.
    {
        const auto cap_deck = ::Opm::Parser{}.parseString(R"(SCHEDULE
WSEGHEAT
   'W' 2 2 SEG+ 0.01 1 /
   'W' 2 2 SEG+ 0.02 3 /
   'W' 2 2 SEG+ 0.03 4 /
   'W' 2 2 SEG+ 0.04 5 /
   'W' 2 2 SEG+ 0.05 6 /
   'W' 2 2 SEG+ 0.06 7 /
/
)");

        const auto cap_records = recordsForWell
            (::Opm::segmentHeatTransferFromWSEGHEAT(cap_deck["WSEGHEAT"].back()), "W");
        BOOST_REQUIRE_EQUAL(cap_records.size(), 6);

        ::Opm::Segment cap_seg{};
        for (const auto& record : cap_records) {
            cap_seg.updateHeatTransfer(record);
        }

        const auto& cap_ht = cap_seg.heatTransfer();
        BOOST_CHECK_EQUAL(cap_ht.size(), 5);

        int n_target1 = 0, n_target7 = 0;
        for (const auto& c : cap_ht) {
            BOOST_CHECK(c.type() == Type::SEG);
            if (c.targetSegment() == 1) { ++n_target1; }
            if (c.targetSegment() == 7) { ++n_target7; }
        }
        BOOST_CHECK_EQUAL(n_target1, 1); // first one kept
        BOOST_CHECK_EQUAL(n_target7, 0); // sixth one dropped
    }
}

BOOST_AUTO_TEST_CASE(WSEGHEAT_Validation)
{
    // A three-segment well 'PROD01' to attach WSEGHEAT records to, plus a
    // regular (non-multisegment) well 'PROD02' used to check that WSEGHEAT
    // applied to a well without a segment structure is handled gracefully.
    const std::string base = thermalMSWGridPreamble + R"(
RUNSPEC
OIL
GAS
WATER

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
 'PROD02' 'P' 10 10 1* OIL /
/
COMPDAT
 'PROD01' 20 20 1 3 'OPEN' /
 'PROD02' 10 10 1 3 'OPEN' /
/
WELSEGS
'PROD01' 2512.5 2512.5 1.0e-5 'ABS' /
2  2  1  1  2537.5 2525.5  0.3  0.00010 /
3  3  1  2  2562.5 2562.5  0.2  0.00010 /
/
COMPSEGS
  'PROD01' /
  20    20     1     1   2512.5   2525.0 /
  20    20     2     1   2525.0   2550.0 /
  20    20     3     1   2550.0   2575.0 /
/
)";

    auto makeSchedule = [&base](const std::string& wsegheat)
    {
        const auto deck = ::Opm::Parser{}.parseString(base + wsegheat);
        const auto es   = ::Opm::EclipseState { deck };
        return ::Opm::Schedule {
            deck, es, std::make_shared<const ::Opm::Python>()
        };
    };

    // A TEMP coefficient requires an external temperature (item 7).
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 2 2 TEMP 0.02 /\n/\n"),
                      ::Opm::OpmInputError);

    // A SEG coefficient requires a target segment (item 6).
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 3 3 SEG 0.04 /\n/\n"),
                      ::Opm::OpmInputError);

    // A SEG coefficient whose range includes its own target segment simply
    // skips that one segment (a segment cannot exchange heat with itself); this
    // is normal usage, not a missing-segment condition, so it must never abort
    // the parse -- not even when SCHEDULE_MISSING_SEGMENT is promoted to a hard
    // error.
    BOOST_CHECK_NO_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 3 3 SEG 0.04 3 /\n/\n"));
    {
        const auto deck = ::Opm::Parser{}.parseString
            (base + "WSEGHEAT\n 'PROD01' 3 3 SEG 0.04 3 /\n/\n");
        const auto es     = ::Opm::EclipseState { deck };
        const auto python = std::make_shared<const ::Opm::Python>();

        ::Opm::ParseContext parseContext;
        parseContext.update(::Opm::ParseContext::SCHEDULE_MISSING_SEGMENT,
                            ::Opm::InputErrorAction::THROW_EXCEPTION);
        ::Opm::ErrorGuard errors;
        BOOST_CHECK_NO_THROW(::Opm::Schedule(deck, es, parseContext, errors, python));
    }

    // A SEG coefficient whose target segment (item 6) does not exist in the
    // well is a genuine missing-segment condition and is governed by the
    // SCHEDULE_MISSING_SEGMENT error handler (default WARN, so the deck still
    // loads).
    BOOST_CHECK_NO_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 2 2 SEG 0.04 99 /\n/\n"));
    {
        const auto deck = ::Opm::Parser{}.parseString
            (base + "WSEGHEAT\n 'PROD01' 2 2 SEG 0.04 99 /\n/\n");
        const auto es     = ::Opm::EclipseState { deck };
        const auto python = std::make_shared<const ::Opm::Python>();

        ::Opm::ParseContext parseContext;
        parseContext.update(::Opm::ParseContext::SCHEDULE_MISSING_SEGMENT,
                            ::Opm::InputErrorAction::THROW_EXCEPTION);
        ::Opm::ErrorGuard errors;
        BOOST_CHECK_THROW(::Opm::Schedule(deck, es, parseContext, errors, python),
                          ::Opm::OpmInputError);
    }

    // WSEGHEAT applied to a regular (non-multisegment) well is an unambiguous
    // input error: SCHEDULE_MSW_KEYWORD_ON_NON_MSW_WELL defaults to THROW, so it
    // aborts the run.  This covers both a literal well name and a wildcard that
    // also matches the MSW well.
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD02' 2 2 COMP 0.02 /\n/\n"),
                      ::Opm::OpmInputError);
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD*' 2 2 COMP 0.02 /\n/\n"),
                      ::Opm::OpmInputError);

    // The non-MSW case is governed by SCHEDULE_MSW_KEYWORD_ON_NON_MSW_WELL, not
    // by SCHEDULE_MISSING_SEGMENT: relaxing the former to WARN lets the deck load
    // (the keyword is dropped), independently of SCHEDULE_MISSING_SEGMENT.
    {
        const auto deck = ::Opm::Parser{}.parseString
            (base + "WSEGHEAT\n 'PROD02' 2 2 COMP 0.02 /\n/\n");
        const auto es     = ::Opm::EclipseState { deck };
        const auto python = std::make_shared<const ::Opm::Python>();

        ::Opm::ParseContext parseContext;
        parseContext.update(::Opm::ParseContext::SCHEDULE_MSW_KEYWORD_ON_NON_MSW_WELL,
                            ::Opm::InputErrorAction::WARN);
        ::Opm::ErrorGuard errors;
        BOOST_CHECK_NO_THROW(::Opm::Schedule(deck, es, parseContext, errors, python));
    }

    // A range (items 2-3) that extends past the highest defined segment applies
    // to the segments that do exist and does not abort, even under strict mode:
    // segment numbering may legitimately be non-contiguous, so numbers absent
    // from the range are not treated as missing segments.  PROD01 has segments
    // 1-3, so the range 1-5 applies a COMP coefficient to all three.
    {
        const auto sched = makeSchedule("WSEGHEAT\n 'PROD01' 1 5 COMP 0.05 /\n/\n");
        const auto& segs = sched[0].wells("PROD01").getSegments();
        for (const int segment_number : {1, 2, 3}) {
            BOOST_CHECK_EQUAL(segs.getFromSegmentNumber(segment_number)
                              .heatTransfer().size(), 1);
        }

        const auto deck = ::Opm::Parser{}.parseString
            (base + "WSEGHEAT\n 'PROD01' 1 5 COMP 0.05 /\n/\n");
        const auto es     = ::Opm::EclipseState { deck };
        const auto python = std::make_shared<const ::Opm::Python>();

        ::Opm::ParseContext parseContext;
        parseContext.update(::Opm::ParseContext::SCHEDULE_MISSING_SEGMENT,
                            ::Opm::InputErrorAction::THROW_EXCEPTION);
        ::Opm::ErrorGuard errors;
        BOOST_CHECK_NO_THROW(::Opm::Schedule(deck, es, parseContext, errors, python));
    }

    // A range that matches no defined segment at all is a genuine
    // missing-segment condition governed by SCHEDULE_MISSING_SEGMENT: it loads
    // with the default WARN but aborts once the key is promoted to a hard error.
    BOOST_CHECK_NO_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 8 9 COMP 0.05 /\n/\n"));
    {
        const auto deck = ::Opm::Parser{}.parseString
            (base + "WSEGHEAT\n 'PROD01' 8 9 COMP 0.05 /\n/\n");
        const auto es     = ::Opm::EclipseState { deck };
        const auto python = std::make_shared<const ::Opm::Python>();

        ::Opm::ParseContext parseContext;
        parseContext.update(::Opm::ParseContext::SCHEDULE_MISSING_SEGMENT,
                            ::Opm::InputErrorAction::THROW_EXCEPTION);
        ::Opm::ErrorGuard errors;
        BOOST_CHECK_THROW(::Opm::Schedule(deck, es, parseContext, errors, python),
                          ::Opm::OpmInputError);
    }

    // Setting or adding a coefficient requires a specific thermal resistance
    // (item 5).
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 2 2 COMP /\n/\n"),
                      ::Opm::OpmInputError);
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 2 2 COMP+ /\n/\n"),
                      ::Opm::OpmInputError);

    // Fully specified records are accepted.
    BOOST_CHECK_NO_THROW(makeSchedule("WSEGHEAT\n"
                                      " 'PROD01' 2 2 TEMP 0.02 1* 60 /\n"
                                      " 'PROD01' 3 3 SEG  0.04 2 /\n/\n"));

    // A removal ('-') only identifies an existing coefficient, so neither the
    // thermal resistance (item 5) nor, for TEMP, the external temperature
    // (item 7) need be specified.
    BOOST_CHECK_NO_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 2 2 COMP- /\n/\n"));
    BOOST_CHECK_NO_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 2 2 TEMP- /\n/\n"));
    BOOST_CHECK_NO_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 3 3 SEG- 1* 2 /\n/\n"));

    // The target segment (item 6) is still required to identify which SEG
    // coefficient a removal applies to.
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 3 3 SEG- /\n/\n"),
                      ::Opm::OpmInputError);

    // A reference to a non-existent segment is governed by the
    // SCHEDULE_MISSING_SEGMENT error handler.
    {
        const auto deck = ::Opm::Parser{}.parseString
            (base + "WSEGHEAT\n 'PROD01' 9 9 TEMP 0.02 1* 60 /\n/\n");
        const auto es     = ::Opm::EclipseState { deck };
        const auto python = std::make_shared<const ::Opm::Python>();

        // Default action is WARN -> construction succeeds.
        BOOST_CHECK_NO_THROW(::Opm::Schedule(deck, es, python));

        // Promoted to a hard error -> construction throws.
        ::Opm::ParseContext parseContext;
        parseContext.update(::Opm::ParseContext::SCHEDULE_MISSING_SEGMENT,
                            ::Opm::InputErrorAction::THROW_EXCEPTION);
        ::Opm::ErrorGuard errors;
        BOOST_CHECK_THROW(::Opm::Schedule(deck, es, parseContext, errors, python),
                          ::Opm::OpmInputError);
    }

    // An inverted segment range (item 3 < item 2) is self-inconsistent and can
    // never match a well, so it is rejected at parse time.
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 3 2 TEMP 0.02 1* 60 /\n/\n"),
                      ::Opm::OpmInputError);

    // A non-positive first segment (item 2) is likewise rejected; segment
    // numbers are 1-based.
    BOOST_CHECK_THROW(makeSchedule("WSEGHEAT\n 'PROD01' 0 2 TEMP 0.02 1* 60 /\n/\n"),
                      ::Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(Node_XY_ABS_Range)
{
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
DIMENS
  20 20 20 /

GRID

DXV
  20*100 /

DYV
  20*100 /

DZV
  20*10 /

DEPTHZ
  441*2000.0 /

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /

SCHEDULE

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/

COMPDAT
 'PROD01' 20 20 1 5 'OPEN' /
/

WELSEGS
'PROD01' 2512.5 2512.5 1.0e-5 'ABS' 'HF-' 'HO' 123.456 789.012 /
2         2      1      1    2537.5 2537.5  0.3  0.00010 2* 123.456 789.012 /
3         3      1      2    2562.5 2562.5  0.2  0.00010 2* 123.456 789.012 /
4         4      2      2    2587.5 2537.5  0.2  0.00010 2* 123.456 789.012 /
5         5      2      4    2637.5 2537.5  0.2  0.00010 2* 123.456 789.012 /
6         6      2      5    2687.5 2537.5  0.2  0.00010 2* 123.456 789.012 /
7         7      2      6    2737.5 2537.5  0.2  0.00010 2* 123.456 789.012 /
8         8      3      7    3337.6 2534.5  0.2  0.00015 2* 123.456 789.012 /
/

COMPSEGS
-- Name
  'PROD01' /
-- I    J     K   Branch
  20    20     1     1   2512.5   2525.0 /
  20    20     2     1   2525.0   2550.0 /
  20    20     3     1   2550.0   2575.0 /
  20    20     4     1   2637.5   2837.5 /
  20    20     5     1   2837.5   3037.5 /
/
)");

    const auto es    = ::Opm::EclipseState { deck };
    const auto sched = ::Opm::Schedule { deck, es, std::make_shared<const ::Opm::Python>() };

    const auto& segments = sched[0].wells("PROD01").getSegments();
    for (const auto& segment : segments) {
        BOOST_CHECK_CLOSE(segment.node_X(), 123.456, 1.0e-8);
        BOOST_CHECK_CLOSE(segment.node_Y(), 789.012, 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(Node_XY_INC_Individual)
{
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
DIMENS
  20 20 20 /

GRID

DXV
  20*100 /

DYV
  20*100 /

DZV
  20*10 /

DEPTHZ
  441*2000.0 /

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /

SCHEDULE

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/

COMPDAT
 'PROD01' 20 20 1 5 'OPEN' /
/

WELSEGS
-- Name      Dep 1          Tlen 1      Vol 1     Len&Dep     PresDrop
   PROD01     2557.18408     0.00000     1*        INC         'HF-'    'HO' 12.3 45.6 /
-- First Seg     Last Seg     Branch Num     Outlet Seg     Length       Depth Change     Diam        Rough
-- Main Stem Segments
   2             2            1              1              5.09434      4.95609          0.15200     0.0000100 2* 10.1 20.2 /
   3             3            1              2              10.21718     9.93992          0.15200     0.0000100 2* 10.1 20.2 /
   4             4            1              3              10.24573     9.96769          0.15200     0.0000100 2* 10.1 20.2 /
   5             5            1              4              10.24574     9.96770          0.15200     0.0000100 2* 10.1 20.2 /
   6             6            1              5              6.40355      6.22978          0.15200     0.0000100 2* 10.1 20.2 /
   7             7            1              6              6.40355      6.22978          0.15200     0.0000100 2* 10.1 20.2 /
   8             8            1              7              10.24567     9.96764          0.15200     0.0000100 2* 10.1 20.2 /
   9             9            1              8              10.24571     9.96767          0.15200     0.0000100 2* 10.1 20.2 /
   10            10           1              9              10.24570     9.96767          0.15200     0.0000100 2* 10.1 20.2 /
   11            11           1              10             10.24571     9.96767          0.15200     0.0000100 2* 10.1 20.2 /
   12            12           1              11             5.97902      5.81677          0.15200     0.0000100 2* 10.1 20.2 /
/

COMPSEGS
-- Name
  'PROD01' /
-- I    J     K   Branch
  20    20     1     1   2512.5   2525.0 /
  20    20     2     1   2525.0   2550.0 /
  20    20     3     1   2550.0   2575.0 /
  20    20     4     1   2637.5   2837.5 /
  20    20     5     1   2837.5   3037.5 /
/
)");

    const auto es    = ::Opm::EclipseState { deck };
    const auto sched = ::Opm::Schedule { deck, es, std::make_shared<const ::Opm::Python>() };

    auto i = 0;
    const auto& segments = sched[0].wells("PROD01").getSegments();
    for (const auto& segment : segments) {
        BOOST_CHECK_CLOSE(segment.node_X(), 12.3 + i*10.1, 1.0e-8);
        BOOST_CHECK_CLOSE(segment.node_Y(), 45.6 + i*20.2, 1.0e-8);

        ++i;
    }
}

BOOST_AUTO_TEST_CASE(Node_XY_INC_Range)
{
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
DIMENS
  20 20 20 /

GRID

DXV
  20*100 /

DYV
  20*100 /

DZV
  20*10 /

DEPTHZ
  441*2000.0 /

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /

SCHEDULE

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/

COMPDAT
 'PROD01' 20 20 1 5 'OPEN' /
/

WELSEGS
-- Name      Dep 1          Tlen 1      Vol 1     Len&Dep     PresDrop
   PROD01     2557.18408     0.00000     1*        INC         'HF-'    'HO' 12.3 45.6 /
-- First Seg     Last Seg     Branch Num     Outlet Seg     Length       Depth Change     Diam        Rough
-- Main Stem Segments
   2             12           1              1              5.09434      4.95609          0.15200     0.0000100 2* 10.1 20.2 /
/

COMPSEGS
-- Name
  'PROD01' /
-- I    J     K   Branch
  20    20     1     1   2512.5   2525.0 /
  20    20     2     1   2525.0   2550.0 /
  20    20     3     1   2550.0   2575.0 /
  20    20     4     1   2637.5   2837.5 /
  20    20     5     1   2837.5   3037.5 /
/
)");

    const auto es    = ::Opm::EclipseState { deck };
    const auto sched = ::Opm::Schedule { deck, es, std::make_shared<const ::Opm::Python>() };

    auto i = 0;
    const auto& segments = sched[0].wells("PROD01").getSegments();
    for (const auto& segment : segments) {
        BOOST_CHECK_CLOSE(segment.node_X(), 12.3 + i*10.1, 1.0e-8);
        BOOST_CHECK_CLOSE(segment.node_Y(), 45.6 + i*20.2, 1.0e-8);

        ++i;
    }
}

BOOST_AUTO_TEST_CASE(MissingCOMPSEGS)
{
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
DIMENS
  20 20 20 /

GRID

DXV
  20*100 /

DYV
  20*100 /

DZV
  20*10 /

DEPTHZ
  441*2000.0 /

PORO
    8000*0.1 /
PERMX
    8000*1 /
PERMY
    8000*0.1 /
PERMZ
    8000*0.01 /

SCHEDULE

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/

COMPDAT
 'PROD01' 20 20 1 5 'OPEN' /
/

WELSEGS
-- Name      Dep 1          Tlen 1      Vol 1     Len&Dep     PresDrop
   PROD01     2557.18408     0.00000     1*        INC         'HF-'    'HO' 12.3 45.6 /
-- First Seg     Last Seg     Branch Num     Outlet Seg     Length       Depth Change     Diam        Rough
-- Main Stem Segments
   2             12           1              1              5.09434      4.95609          0.15200     0.0000100 2* 10.1 20.2 /
/
)");

    const auto es    = ::Opm::EclipseState { deck };
    BOOST_CHECK_THROW(::Opm::Schedule(deck, es, std::make_shared<const ::Opm::Python>()), ::Opm::OpmInputError);
}

namespace {
    // Three-segment main stem (branch 1) plus two further segments, 4 and
    // 5, whose branch numbers and outlet segments are given by the caller.
    // Each connection is explicitly attached to a single segment.
    std::string branchStructureDeck(const int branch4, const int outlet4,
                                    const int branch5, const int outlet5)
    {
        return thermalMSWGridPreamble + fmt::format(R"(
WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/
COMPDAT
 'PROD01' 20 20 1 4 'OPEN' /
/
WELSEGS
 'PROD01' 2000.0 0.0 1* 'INC' 'HFA' /
 2 2 1 1 10.0 10.0 0.1 1.0e-5 /
 3 3 1 2 10.0 10.0 0.1 1.0e-5 /
 4 4 {} {} 10.0 10.0 0.1 1.0e-5 /
 5 5 {} {} 10.0 10.0 0.1 1.0e-5 /
/
COMPSEGS
 'PROD01' /
 20 20 1 1 0.0 10.0 1* 3* 2 /
 20 20 2 1 10.0 20.0 1* 3* 3 /
 20 20 3 {} 10.0 20.0 1* 3* 4 /
 20 20 4 {} 20.0 30.0 1* 3* 5 /
/
TSTEP
 1 /
)", branch4, outlet4, branch5, outlet5, branch4, branch5);
    }

    ::Opm::Schedule makeBranchStructureSchedule(const std::string& deck_string,
                                                const ::Opm::InputErrorAction action)
    {
        const auto deck = ::Opm::Parser{}.parseString(deck_string);
        const auto es   = ::Opm::EclipseState { deck };

        auto parseContext = ::Opm::ParseContext{};
        parseContext.update(::Opm::ParseContext::SCHEDULE_WELSEGS_INVALID_BRANCH, action);

        auto errors = ::Opm::ErrorGuard{};

        return { deck, es, parseContext, errors,
                 std::make_shared<const ::Opm::Python>() };
    }

    std::string scheduleErrorMessage(const std::string& deck_string)
    {
        const auto deck = ::Opm::Parser{}.parseString(deck_string);
        const auto es   = ::Opm::EclipseState { deck };

        try {
            ::Opm::Schedule { deck, es, std::make_shared<const ::Opm::Python>() };
        }
        catch (const ::Opm::OpmInputError& e) {
            return e.what();
        }

        return "";
    }
} // Anonymous namespace

BOOST_AUTO_TEST_CASE(WELSEGS_Valid_Branch_Structure)
{
    // Branch numbers need not follow segment numbers.  Branch 3 (segment 4)
    // has a lower segment number than branch 2 (segment 5).
    const auto deck = ::Opm::Parser{}.parseString(branchStructureDeck(3, 2, 2, 3));
    const auto es   = ::Opm::EclipseState { deck };
    const auto sched = ::Opm::Schedule {
        deck, es, std::make_shared<const ::Opm::Python>()
    };

    const auto& segments = sched[0].wells("PROD01").getSegments();
    BOOST_CHECK_EQUAL(segments.size(), std::size_t{5});
    BOOST_CHECK_EQUAL(segments.getFromSegmentNumber(4).branchNumber(), 3);
    BOOST_CHECK_EQUAL(segments.getFromSegmentNumber(5).branchNumber(), 2);
}

BOOST_AUTO_TEST_CASE(WELSEGS_Branch_With_Multiple_Entry_Segments)
{
    // Segments 4 and 5 are both on branch 2, but are not connected to each
    // other.  Their outlets, segments 2 and 3, are both on branch 1.
    const auto deck_string = branchStructureDeck(2, 2, 2, 3);

    const auto msg = scheduleErrorMessage(deck_string);
    BOOST_CHECK_MESSAGE(msg.find("Invalid branch structure in WELSEGS for well PROD01") != std::string::npos, msg);
    BOOST_CHECK_MESSAGE(msg.find("Branch 2 is joined to the rest of the well through 2 segments") != std::string::npos, msg);
    BOOST_CHECK_MESSAGE(msg.find("Segment 4 (outlet segment 2 on branch 1)") != std::string::npos, msg);
    BOOST_CHECK_MESSAGE(msg.find("Segment 5 (outlet segment 3 on branch 1)") != std::string::npos, msg);

    BOOST_CHECK_THROW(makeBranchStructureSchedule(deck_string, ::Opm::InputErrorAction::THROW_EXCEPTION),
                      ::Opm::OpmInputError);

    const auto sched = makeBranchStructureSchedule(deck_string, ::Opm::InputErrorAction::IGNORE);
    BOOST_CHECK_EQUAL(sched[0].wells("PROD01").getSegments().size(), std::size_t{5});
}

BOOST_AUTO_TEST_CASE(WELSEGS_Branch_With_Fork)
{
    // Segments 3 and 4 both have segment 2 as their outlet, and all three
    // segments are on branch 1.
    const auto deck_string = branchStructureDeck(1, 2, 2, 3);

    const auto msg = scheduleErrorMessage(deck_string);
    BOOST_CHECK_MESSAGE(msg.find("Invalid branch structure in WELSEGS for well PROD01") != std::string::npos, msg);
    BOOST_CHECK_MESSAGE(msg.find("Segment 2 has 2 inlet segments on its own branch 1: 3, 4") != std::string::npos, msg);

    const auto sched = makeBranchStructureSchedule(deck_string, ::Opm::InputErrorAction::IGNORE);
    BOOST_CHECK_EQUAL(sched[0].wells("PROD01").getSegments().size(), std::size_t{5});
}

// ---------------------------------------------------------------------------
// MSW consistency checks: connections added after the initial COMPSEGS.

namespace {

std::string mswConsistencyDeck(const std::string& later_schedule)
{
    return std::string { R"(RUNSPEC
START
  1 JAN 2026 /
DIMENS
  20 20 20 /
OIL
WATER
GRID
DXV
  20*100 /
DYV
  20*100 /
DZV
  20*10 /
DEPTHZ
  441*2000.0 /
PORO
  8000*0.1 /
PERMX
  8000*100 /
PERMY
  8000*100 /
PERMZ
  8000*10 /

SCHEDULE

WELSPECS
 'PROD01' 'P' 20 20 1* OIL /
/

COMPDAT
 'PROD01' 20 20 1 2 'OPEN' /
/

WELSEGS
 'PROD01' 2000.0 0.0 1* INC 'HF-' 'HO' /
  2  3  1  1  10.0  10.0  0.15  1.0e-5 /
/

COMPSEGS
 'PROD01' /
  20 20 1  1   0.0 10.0 /
  20 20 2  1  10.0 20.0 /
/

WCONPROD
 'PROD01' 'OPEN' 'ORAT' 100.0 4* 50.0 /
/

TSTEP
  10 /
)" } + later_schedule;
}

std::string mswConsistencyError(const std::string&        later_schedule,
                                const Opm::InputErrorAction action = Opm::InputErrorAction::THROW_EXCEPTION)
{
    const auto deck = Opm::Parser{}.parseString(mswConsistencyDeck(later_schedule));
    const auto es = Opm::EclipseState { deck };

    auto parseContext = Opm::ParseContext{};
    parseContext.update(Opm::ParseContext::SCHEDULE_COMPSEGS_INVALID, action);

    auto errors = Opm::ErrorGuard{};

    try {
        Opm::Schedule { deck, es, parseContext, errors,
                        std::make_shared<const Opm::Python>() };
    }
    catch (const Opm::OpmInputError& e) {
        return e.what();
    }

    return {};
}

bool contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(MSW_Consistent_Well)
{
    const auto msg = mswConsistencyError(R"(
COMPDAT
 'PROD01' 20 20 1 2 'SHUT' /
/
TSTEP
  10 /
)");

    BOOST_CHECK_MESSAGE(msg.empty(), "Consistent MSW must not fail: " << msg);
}

BOOST_AUTO_TEST_CASE(MSW_Later_COMPDAT_Without_COMPSEGS)
{
    const auto later = std::string { R"(
COMPDAT
 'PROD01' 20 20 3 4 'OPEN' /
/
TSTEP
  10 /
)" };

    const auto msg = mswConsistencyError(later);

    BOOST_REQUIRE_MESSAGE(! msg.empty(), "Unlinked connections must be diagnosed");
    BOOST_TEST_MESSAGE(msg);
    BOOST_CHECK_MESSAGE(contains(msg, "PROD01"), "Message must name well: " << msg);
    BOOST_CHECK_MESSAGE(contains(msg, "not attached to any well segment"),
                        "Message must describe problem: " << msg);
    BOOST_CHECK_MESSAGE(contains(msg, "(20,20,3)") && contains(msg, "(20,20,4)"),
                        "Message must name unlinked connections: " << msg);
    BOOST_CHECK_MESSAGE(! contains(msg, "(20,20,1)") && ! contains(msg, "(20,20,2)"),
                        "Message must not name linked connections: " << msg);
    BOOST_CHECK_MESSAGE(contains(msg, "COMPDAT"),
                        "Message must name the COMPDAT keyword: " << msg);

    BOOST_CHECK_MESSAGE(mswConsistencyError(later, Opm::InputErrorAction::IGNORE).empty(),
                        "Diagnostic must honour SCHEDULE_COMPSEGS_INVALID");
}

BOOST_AUTO_TEST_CASE(MSW_Later_COMPDAT_With_COMPSEGS)
{
    const auto msg = mswConsistencyError(R"(
COMPDAT
 'PROD01' 20 20 3 3 'OPEN' /
/
WELSEGS
 'PROD01' 2000.0 0.0 1* INC 'HF-' 'HO' /
  4  4  1  3  10.0  10.0  0.15  1.0e-5 /
/
COMPSEGS
 'PROD01' /
  20 20 3  1  20.0 30.0 /
/
TSTEP
  10 /
)");

    BOOST_CHECK_MESSAGE(msg.empty(), "Fully linked new connection must not fail: " << msg);
}

BOOST_AUTO_TEST_CASE(MSW_Connection_Multiply_Linked)
{
    const auto msg = mswConsistencyError(R"(
COMPSEGS
 'PROD01' /
  20 20 1  1   0.0 10.0 1* 1* 1* 1* 2 /
  20 20 2  1  10.0 20.0 1* 1* 1* 1* 3 /
  20 20 1  1  10.0 20.0 1* 1* 1* 1* 3 /
/
TSTEP
  10 /
)");

    BOOST_REQUIRE_MESSAGE(! msg.empty(), "Multiply linked connection must be diagnosed");
    BOOST_CHECK_MESSAGE(contains(msg, "multiple segments"),
                        "Message must describe problem: " << msg);
    BOOST_CHECK_MESSAGE(contains(msg, "(20,20,1) attached to segments 2, 3"),
                        "Message must name connection and segments: " << msg);
}

BOOST_AUTO_TEST_CASE(MSW_Connection_Branch_Without_Segments)
{
    const auto msg = mswConsistencyError(R"(
COMPSEGS
 'PROD01' /
  20 20 1  2  0.0 10.0 /
/
)");

    BOOST_CHECK_MESSAGE(contains(msg, "Problem with keyword COMPSEGS\nIn "), msg);
    BOOST_CHECK_MESSAGE(contains(msg,
        "Connection (20,20,1) of well PROD01 cannot be attached to a segment: "
        "WELSEGS defines no segments on branch 2."), msg);
}

// ---------------------------------------------------------------------------
// Segment attachment of cells reached by several COMPTRAJ pieces
// ---------------------------------------------------------------------------

namespace {

    // A vertical main branch through column (3,3) and a lateral running in the
    // X direction through the middle layer.  Cell (3,3,2) is perforated by
    // both branches, cells (4,3,2) and (5,3,2) by the lateral only.
    //
    // The trajectories are chosen so that MD == TVD along the main branch and
    // the lateral is horizontal, which makes the cell/segment measured depths
    // easy to follow:
    //
    //   branch 1 : MD 2000 -> 2030, cells (3,3,1), (3,3,2), (3,3,3)
    //   branch 2 : MD 2015 -> 2215, cells (3,3,2), (4,3,2), (5,3,2)
    //
    // Segment nodes sit at the cell centres, so segments 2, 3 and 4 cover the
    // main branch cells and segments 5, 6 and 7 the lateral ones.  The main
    // branch's piece of the shared cell is closest to segment 3, the
    // lateral's piece to segment 5.
    const std::string msw_two_branch_prelude = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
-- WELL BRANCH   X      Y      TVD     MD
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
-- WELL  TOP_DEPTH TOP_LENGTH VOL  TYPE PRESSURE
  'W1'    2000      2000      1*   ABS  'HF-' /
-- SEG1 SEG2 BRANCH OUTLET LENGTH DEPTH DIAM  ROUGH
    2    2     1      1     2005   2005  0.15 1.0e-5 /
    3    3     1      2     2015   2015  0.15 1.0e-5 /
    4    4     1      3     2025   2025  0.15 1.0e-5 /
    5    5     2      2     2040   2015  0.10 1.0e-5 /
    6    6     2      5     2115   2015  0.10 1.0e-5 /
    7    7     2      6     2190   2015  0.10 1.0e-5 /
/
)";

    const std::string comptraj_main_branch = R"(COMPTRAJ
-- WELL BRANCH  TOP    BOT   REF NO STATE SAT   CF   DIAM   KH  SKIN
  'W1'    1    2000   2030   2*     1*    1*   10.0  0.15  100  0 /
/
)";

    const std::string comptraj_lateral = R"(COMPTRAJ
  'W1'    2    2015   2215   2*     1*    1*   30.0  0.10  300  0 /
/
)";

    Opm::Deck mswTrajectoryDeck(const std::string& schedule,
                                const std::string& extra_grid = {},
                                const std::string& units = "METRIC")
    {
        return Opm::Parser{}.parseString("RUNSPEC\n" + units + R"(
START
  18 MAR 2026 /
OIL
WATER
DIMENS
  5 5 3 /
TABDIMS
/
EQLDIMS
/
WELLDIMS
  2 20 1 2 /
WSEGDIMS
  2 20 3 /
GRID
DXV
  5*100 /
DYV
  5*100 /
DZV
  3*10 /
DEPTHZ
  36*2000 /
EQUALS
  PERMX 100 /
  PERMY 100 /
  PERMZ  10 /
  PORO    0.3 /
/
)" + extra_grid + R"(
PROPS
DENSITY
  800 1000 1 /
SOLUTION
EQUIL
  2010 200 2010 1.23 1995 0.0 1* 1* -5 /
SCHEDULE
)" + schedule + R"(
TSTEP
  5*10 /
END
)");
    }

    Opm::Schedule mswTrajectorySchedule(const Opm::Deck&         deck,
                                        const Opm::ParseContext& parseContext = Opm::ParseContext{})
    {
        const auto es = Opm::EclipseState { deck };

        return Opm::Schedule {
            deck, es, parseContext, *std::make_unique<Opm::ErrorGuard>(),
            std::make_shared<Opm::Python>()
        };
    }

    Opm::Schedule mswTrajectorySchedule(const std::string&       schedule,
                                        const std::string&       extra_grid = {},
                                        const Opm::ParseContext& parseContext = Opm::ParseContext{})
    {
        return mswTrajectorySchedule(mswTrajectoryDeck(schedule, extra_grid), parseContext);
    }

    void checkMswInputError(const Opm::Deck& deck,
                            const std::string& keyword,
                            const std::string& reason)
    {
        const auto& location = deck[keyword].back().location();
        const auto expected = fmt::format(
            "Problem with keyword {}\nIn {} line {}\n{}",
            keyword, location.filename, location.lineno, reason);

        BOOST_CHECK_EXCEPTION(mswTrajectorySchedule(deck), Opm::OpmInputError,
            [&expected](const Opm::OpmInputError& error)
            {
                BOOST_CHECK_EQUAL(std::string{error.what()}, expected);
                return true;
            });
    }

    std::string mswTrajectoryWarnings(const Opm::Deck& deck)
    {
        auto warnings = std::ostringstream{};
        Opm::OpmLog::addBackend("STREAM",
            std::make_shared<Opm::StreamLog>(warnings, Opm::Log::MessageType::Warning));

        try {
            mswTrajectorySchedule(deck);
        }
        catch (...) {
            Opm::OpmLog::removeBackend("STREAM");
            throw;
        }

        Opm::OpmLog::removeBackend("STREAM");
        return warnings.str();
    }

    int segmentOfCell(const Opm::WellConnections& connections,
                      const int i, const int j, const int k)
    {
        for (const auto& conn : connections) {
            if (conn.sameCoordinate(i, j, k)) {
                return conn.segment();
            }
        }

        BOOST_FAIL(fmt::format("No connection at ({},{},{})", i, j, k));
        return -1;
    }

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Shared_Cell_Attached_Through_Lowest_Branch)
{
    const auto sched =
        mswTrajectorySchedule(msw_two_branch_prelude +
                              comptraj_main_branch + comptraj_lateral);

    const auto& well = sched.getWell("W1", 0);
    BOOST_REQUIRE(well.isMultiSegment());

    const auto& connections = well.getConnections();
    BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{5});

    // The shared cell stays attached through the main branch, although the
    // lateral's record comes last.
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 1), 3);

    for (const auto& conn : connections) {
        if (conn.sameCoordinate(2, 2, 1)) {
            BOOST_REQUIRE(conn.perf_range().has_value());
            BOOST_CHECK_CLOSE(conn.perf_range()->first, 2010.0, 1.0e-8);
            BOOST_CHECK_CLOSE(conn.perf_range()->second, 2020.0, 1.0e-8);
            BOOST_CHECK_CLOSE(conn.depth(), 2015.0, 1.0e-8);
        }
    }

    // Main branch cells above and below the lateral.
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 0), 2);
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 2), 4);

    // Cells only the lateral reaches keep their lateral segments.
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 3, 2, 1), 6);
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 4, 2, 1), 7);
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Kept_Attachment_Keeps_Its_Depth)
{
    // The main branch perforates only the top of the shared cell, so the
    // centre of its crossing lies above the cell centre.  The lateral's
    // record leaves that attachment in place, and must not move the
    // connection to the cell centre.
    const auto sched = mswTrajectorySchedule(msw_two_branch_prelude + R"(COMPTRAJ
  'W1'    1    2000   2012   2*     1*    1*   10.0  0.15  100  0 /
/
)" + comptraj_lateral);

    const auto& conn = sched.getWell("W1", 0).getConnections().getFromIJK(2, 2, 1);

    BOOST_CHECK_EQUAL(conn.segment(), 3);
    BOOST_CHECK_CLOSE(conn.depth(), 2011.0, 1.0e-8);
    BOOST_REQUIRE(conn.perf_range().has_value());
    BOOST_CHECK_CLOSE(conn.perf_range()->first, 2010.0, 1.0e-8);
    BOOST_CHECK_CLOSE(conn.perf_range()->second, 2012.0, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Interval_Wholly_Within_One_Cell_Is_Attached)
{
    const auto schedule = msw_two_branch_prelude + R"(COMPTRAJ
  'W1'    1    2002   2004   2*     1*    1*   1*  0.15  1*  0 /
/
)";
    const auto sched = mswTrajectorySchedule(schedule);
    const auto& connections = sched.getWell("W1", 0).getConnections();

    BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{1});
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 0), 2);

    const auto& conn = connections[0];
    BOOST_REQUIRE(conn.perf_range().has_value());
    BOOST_CHECK_CLOSE(conn.perf_range()->first, 2002.0, 1.0e-8);
    BOOST_CHECK_CLOSE(conn.perf_range()->second, 2004.0, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Segment_Attachment_Does_Not_Depend_On_Record_Order)
{
    for (const auto& records : {
             comptraj_main_branch + comptraj_lateral,
             comptraj_lateral + comptraj_main_branch,
         })
    {
        const auto sched = mswTrajectorySchedule(msw_two_branch_prelude + records);
        const auto& connections = sched.getWell("W1", 0).getConnections();

        BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{5});
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 1), 3);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 0), 2);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 2), 4);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 3, 2, 1), 6);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 4, 2, 1), 7);
    }
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Attachment_Matches_COMPSEGS)
{
    // COMPSEGS lists the shared cell once, through the main branch, as
    // ResInsight exports it.
    const auto reference = mswTrajectorySchedule(msw_two_branch_prelude + R"(COMPDAT
  'W1' 3 3 1 3 OPEN 1* 10.0 0.15 100 /
  'W1' 3 3 2 2 OPEN 1* 40.0 0.10 400 2* X /
  'W1' 4 3 2 2 OPEN 1* 30.0 0.10 300 2* X /
  'W1' 5 3 2 2 OPEN 1* 30.0 0.10 300 2* X /
/
COMPSEGS
  'W1' /
-- I J K BRANCH START END DIR END_IJK DEPTH
   3 3 1   1    2000 2010 Z    1*    2005 /
   3 3 2   1    2010 2020 Z    1*    2015 /
   3 3 3   1    2020 2030 Z    1*    2025 /
   4 3 2   2    2065 2165 Z    1*    2015 /
   5 3 2   2    2165 2215 Z    1*    2015 /
/
)");
    const auto& expected = reference.getWell("W1", 0).getConnections();

    const auto sched = mswTrajectorySchedule(msw_two_branch_prelude +
                                              comptraj_main_branch + comptraj_lateral);
    const auto& connections = sched.getWell("W1", 0).getConnections();
    BOOST_REQUIRE_EQUAL(connections.size(), expected.size());

    for (std::size_t i = 0; i < connections.size(); ++i) {
        const auto& actual = connections[i];
        const auto& native = expected[i];

        BOOST_CHECK_EQUAL(actual.global_index(), native.global_index());
        BOOST_CHECK_EQUAL(actual.segment(), native.segment());
        BOOST_CHECK(actual.dir() == native.dir());
        BOOST_CHECK_CLOSE(actual.depth(), native.depth(), 1.0e-8);
        BOOST_CHECK_CLOSE(actual.thermalLength(), native.thermalLength(), 1.0e-8);
        BOOST_REQUIRE(actual.perf_range().has_value());
        BOOST_REQUIRE(native.perf_range().has_value());
        BOOST_CHECK_CLOSE(actual.perf_range()->first, native.perf_range()->first, 1.0e-8);
        BOOST_CHECK_CLOSE(actual.perf_range()->second, native.perf_range()->second, 1.0e-8);
    }

    for (const auto& segment : reference.getWell("W1", 0).getSegments()) {
        const auto number = segment.segmentNumber();
        BOOST_CHECK_SMALL(connections.segment_perf_length(number) -
                          expected.segment_perf_length(number), 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_SPE1_Laterals_Match_COMPDAT_COMPSEGS)
{
    // A reduced SPE1 grid, with a horizontal lateral off the vertical
    // injector and a lateral off the deviated main bore of the producer.  The
    // classic input has the COMPDAT, WELSEGS and COMPSEGS keywords exported
    // by ResInsight for the same trajectories and completions.  The cells
    // perforated by both branches of a well, (9,9,2) and (3,3,3), are attached
    // to the main branch, so the lateral segments 6 of INJ and 11 of PROD have
    // no connection.
    //
    // The trajectory input uses the segment lengths of the classic input,
    // but defaults the segment depths and has no COMPSEGS.  Segment depths,
    // connection depths, perforated intervals and connection factors are
    // therefore all derived from the trajectories.
    const std::string grid = R"(RUNSPEC
DIMENS
  10 10 3 /
OIL
GAS
WATER
FIELD
START
  1 'JAN' 2015 /
WELLDIMS
  2 13 1 2 /
WSEGDIMS
  2 15 2 1 /
GRID
MAPUNITS
  'FEET' /
MAPAXES
  2000.0 3100.0 2000.0 3000.0 2100.0 3000.0 /
DX
  300*1000 /
DY
  300*1000 /
DZ
  100*20 100*30 100*50 /
TOPS
  100*8325 /
PORO
  300*0.3 /
PERMX
  100*500 100*50 100*200 /
PERMY
  100*500 100*50 100*200 /
PERMZ
  100*500 100*50 100*200 /
SCHEDULE
)";

    const std::string trajectory_input = R"(WELSPECS
   'INJ'   'G1'  1*  1*  1*  'GAS'  /
   'PROD'  'G1'  2   2   1*  'OIL'  /
/
WELTRAJ
-- WELNAME  IBRANCH  XCORD     YCORD     TVD      MD
   'INJ'    1        10400.00  11600.00  0.00     0.00      /
   'INJ'    1        10400.00  11600.00  8325.00  8325.00   /
   'INJ'    1        10400.00  11600.00  8360.00  8360.00   /
   'INJ'    1        10400.00  11600.00  8425.00  8425.00   /
   'INJ'    2        10400.00  11600.00  8360.00  8360.00   /
   'INJ'    2        7400.00   11600.00  8360.00  11360.00  /
   'PROD'   1        3400.00   4500.00   8325.00  8325.00   /
   'PROD'   1        3858.19   4688.67   8374.60  8822.99   /
   'PROD'   1        4436.54   5207.44   8386.17  9600.00   /
   'PROD'   1        5326.76   6005.95   8403.97  10796.00  /
   'PROD'   1        6500.00   7300.00   8410.00  12542.70  /
   'PROD'   2        4436.54   5207.44   8386.17  9600.00   /
   'PROD'   2        4550.00   5800.00   8400.00  10203.48  /
   'PROD'   2        4450.00   7500.00   8412.00  11906.46  /
   'PROD'   2        4300.00   9800.00   8418.00  14211.36  /
/
WELSEGS
-- WELNAME  TOPDEP  TOPLEN  WBORVOL  TUBOPT  PRESOPT
   INJ      1*      1*      1*       ABS     'HF-'    /
-- ISEG1  ISEG2  IBRANCH  ISEG3  LENGTH       DEPTH  ID       EPSILON
   2      2      1        1      4162.50000   1*     0.50000  0.0000328  /
   3      3      1        2      8335.00000   1*     0.50000  0.0000328  /
   4      4      1        3      8360.00000   1*     0.50000  0.0000328  /
   5      5      1        4      8400.00000   1*     0.50000  0.0000328  /
   6      6      2        4      8560.00000   1*     0.50000  0.0000328  /
   7      7      2        6      9260.00000   1*     0.50000  0.0000328  /
   8      8      2        7      10260.00000  1*     0.50000  0.0000328  /
   9      9      2        8      11060.00000  1*     0.50000  0.0000328  /
/
WELSEGS
-- WELNAME  TOPDEP  TOPLEN  WBORVOL  TUBOPT  PRESOPT
   PROD     1*      8325    1*       ABS     'HF-'    /
-- ISEG1  ISEG2  IBRANCH  ISEG3  LENGTH       DEPTH  ID       EPSILON
   2      2      1        1      8425.40121   1*     0.50000  0.0000328  /
   3      3      1        2      8687.82767   1*     0.50000  0.0000328  /
   4      4      1        3      8931.68193   1*     0.50000  0.0000328  /
   5      5      1        4      9151.40440   1*     0.50000  0.0000328  /
   6      6      1        5      9823.14983   1*     0.50000  0.0000328  /
   7      7      1        6      10572.04499  1*     0.50000  0.0000328  /
   8      8      1        7      11292.69828  1*     0.50000  0.0000328  /
   9      9      1        8      11968.03521  1*     0.50000  0.0000328  /
   10     10     1        9      12340.23101  1*     0.50000  0.0000328  /
   11     11     2        5      10001.91529  1*     0.50000  0.0000328  /
   12     12     2        11     10904.70706  1*     0.50000  0.0000328  /
   13     13     2        12     11906.55437  1*     0.50000  0.0000328  /
   14     14     2        13     12908.59043  1*     0.50000  0.0000328  /
   15     15     2        14     13810.50783  1*     0.50000  0.0000328  /
/
COMPTRAJ
-- WELNAME  IBRANCH  TOP      BOT       REF  ICOMP  STATUS  SATNUM  CONFACT  DW   KH  SKIN  DFAC
   'INJ'    1        8325.00  8425.00   1*   1*     1*      1*      1*       0.5  1*  0.1   1*    /
   'INJ'    2        8360.00  11360.00  1*   1*     1*      1*      1*       0.5  1*  0.1   1*    /
   'PROD'   1        8325.00  12542.70  1*   1*     1*      1*      1*       0.5  1*  0.1   1*    /
   'PROD'   2        9600.00  14211.36  1*   1*     1*      1*      1*       0.5  1*  0.1   1*    /
/
)";

    const std::string classic_input = R"(WELSPECS
   'INJ'   'G1'  9  9  1*  'GAS'  /
   'PROD'  'G1'  2  2  1*  'OIL'  /
/
COMPDAT
-- WELNAME  I  J  K1  K2  STATUS  SATNUM  CONFACT       DW       KH            SKIN     DFAC  DIR
   INJ      9  9  1   1   OPEN    1*      1.045264E+01  0.50000  1.000000E+04  0.10000  1*    'Z'  /
   INJ      9  9  2   2   OPEN    1*      2.359877E+01  0.50000  2.150000E+04  0.10000  1*    'X'  /
   INJ      9  9  3   3   OPEN    1*      1.045264E+01  0.50000  1.000000E+04  0.10000  1*    'Z'  /
   INJ      8  9  2   2   OPEN    1*      5.507719E+01  0.50000  5.000000E+04  0.10000  1*    'X'  /
   INJ      7  9  2   2   OPEN    1*      5.507719E+01  0.50000  5.000000E+04  0.10000  1*    'X'  /
   INJ      6  9  2   2   OPEN    1*      3.304632E+01  0.50000  3.000000E+04  0.10000  1*    'X'  /
   PROD     2  2  1   1   OPEN    1*      1.105461E+02  0.50000  1.004013E+05  0.10000  1*    'Z'  /
   PROD     2  2  2   2   OPEN    1*      1.775756E+01  0.50000  1.612756E+04  0.10000  1*    'Z'  /
   PROD     2  2  3   3   OPEN    1*      3.605043E+01  0.50000  3.273161E+04  0.10000  1*    'X'  /
   PROD     3  2  3   3   OPEN    1*      6.075008E+01  0.50000  5.515740E+04  0.10000  1*    'X'  /
   PROD     3  3  3   3   OPEN    1*      4.112398E+02  0.50000  3.733820E+05  0.10000  1*    'X'  /
   PROD     4  3  3   3   OPEN    1*      9.473933E+01  0.50000  8.601759E+04  0.10000  1*    'X'  /
   PROD     3  4  3   3   OPEN    1*      2.206671E+02  0.50000  2.003507E+05  0.10000  1*    'Y'  /
   PROD     4  4  3   3   OPEN    1*      2.227472E+02  0.50000  2.022389E+05  0.10000  1*    'Y'  /
   PROD     3  5  3   3   OPEN    1*      2.207070E+02  0.50000  2.003866E+05  0.10000  1*    'Y'  /
   PROD     5  4  3   3   OPEN    1*      7.477690E+01  0.50000  6.789220E+04  0.10000  1*    'Y'  /
   PROD     5  5  3   3   OPEN    1*      8.920220E+01  0.50000  8.098936E+04  0.10000  1*    'Y'  /
   PROD     3  6  3   3   OPEN    1*      2.207500E+02  0.50000  2.004256E+05  0.10000  1*    'Y'  /
   PROD     3  7  3   3   OPEN    1*      1.766000E+02  0.50000  1.603404E+05  0.10000  1*    'Y'  /
/
WELSEGS
-- WELNAME  TOPDEP  TOPLEN  WBORVOL  TUBOPT  PRESOPT
   INJ      0.00    0.00    1*       ABS     'HF-'    /
-- ISEG1  ISEG2  IBRANCH  ISEG3  LENGTH       DEPTH       ID       EPSILON
   2      2      1        1      4162.50000   4162.50000  0.50000  0.0000328  /
   3      3      1        2      8335.00000   8335.00000  0.50000  0.0000328  /
   4      4      1        3      8360.00000   8360.00000  0.50000  0.0000328  /
   5      5      1        4      8400.00000   8400.00000  0.50000  0.0000328  /
   6      6      2        4      8560.00000   8360.00000  0.50000  0.0000328  /
   7      7      2        6      9260.00000   8360.00000  0.50000  0.0000328  /
   8      8      2        7      10260.00000  8360.00000  0.50000  0.0000328  /
   9      9      2        8      11060.00000  8360.00000  0.50000  0.0000328  /
/
WELSEGS
-- WELNAME  TOPDEP   TOPLEN   WBORVOL  TUBOPT  PRESOPT
   PROD     8325.00  8325.00  1*       ABS     'HF-'    /
-- ISEG1  ISEG2  IBRANCH  ISEG3  LENGTH       DEPTH       ID       EPSILON
   2      2      1        1      8425.40121   8335.00000  0.50000  0.0000328  /
   3      3      1        2      8687.82767   8361.13778  0.50000  0.0000328  /
   4      4      1        3      8931.68193   8376.21847  0.50000  0.0000328  /
   5      5      1        4      9151.40440   8379.49023  0.50000  0.0000328  /
   6      6      1        5      9823.14983   8389.49113  0.50000  0.0000328  /
   7      7      1        6      10572.04499  8400.63689  0.50000  0.0000328  /
   8      8      1        7      11292.69828  8405.68471  0.50000  0.0000328  /
   9      9      1        8      11968.03521  8408.01613  0.50000  0.0000328  /
   10     10     1        9      12340.23101  8409.30103  0.50000  0.0000328  /
   11     11     2        5      10001.91529  8395.38073  0.50000  0.0000328  /
   12     12     2        11     10904.70706  8404.94118  0.50000  0.0000328  /
   13     13     2        12     11906.55437  8412.00025  0.50000  0.0000328  /
   14     14     2        13     12908.59043  8414.60870  0.50000  0.0000328  /
   15     15     2        14     13810.50783  8416.95652  0.50000  0.0000328  /
/
COMPSEGS
-- WELNAME
   INJ   /
-- I  J  K  IBRANCH  LENGTH1      LENGTH2
   9  9  1  1        8325.00000   8345.00000   /
   9  9  2  1        8345.00000   8375.00000   /
   9  9  3  1        8375.00000   8425.00000   /
   8  9  2  2        8760.00000   9760.00000   /
   7  9  2  2        9760.00000   10760.00000  /
   6  9  2  2        10760.00000  11360.00000  /
/
COMPSEGS
-- WELNAME
   PROD  /
-- I  J  K  IBRANCH  LENGTH1      LENGTH2
   2  2  1  1        8325.00000   8525.80242   /
   2  2  2  1        8525.80242   8849.85292   /
   2  2  3  1        8849.85292   9013.51094   /
   3  2  3  1        9013.51094   9289.29785   /
   3  3  3  1        9289.29785   10357.00182  /
   4  3  3  1        10357.00182  10787.08815  /
   4  4  3  1        10787.08815  11798.30840  /
   5  4  3  1        11798.30840  12137.76201  /
   5  5  3  1        12137.76201  12542.70000  /
   3  4  3  2        10403.83059  11405.58353  /
   3  5  3  2        11405.58353  12407.52522  /
   3  6  3  2        12407.52522  13409.65565  /
   3  7  3  2        13409.65565  14211.36000  /
/
)";

    const auto deck = Opm::Parser{}.parseString(grid + trajectory_input + "END\n");
    const auto sched = mswTrajectorySchedule(deck);
    const auto reference = mswTrajectorySchedule(
        Opm::Parser{}.parseString(grid + classic_input + "END\n"));

    // The classic input has lengths and depths with five decimals, and CF
    // and Kh with seven significant digits.  The 0.1% tolerance for CF and
    // Kh also covers the slightly different Darcy constant used for the
    // exported connection factors.
    const auto tolerance = deck.getActiveUnitSystem()
        .to_si(Opm::UnitSystem::measure::length, 1.0e-3);

    for (const auto* name : {"INJ", "PROD"}) {
        BOOST_TEST_CONTEXT("Well " << name) {
            const auto& well = sched.getWell(name, 0);
            const auto& expected = reference.getWell(name, 0);

            BOOST_CHECK_EQUAL(well.getHeadI(), expected.getHeadI());
            BOOST_CHECK_EQUAL(well.getHeadJ(), expected.getHeadJ());

            const auto& segments = well.getSegments();
            const auto& expected_segments = expected.getSegments();
            BOOST_REQUIRE_EQUAL(segments.size(), expected_segments.size());

            for (std::size_t i = 0; i < segments.size(); ++i) {
                const auto& actual = segments[i];
                const auto& native = expected_segments[i];

                BOOST_TEST_CONTEXT("Segment " << native.segmentNumber()) {
                    BOOST_CHECK_EQUAL(actual.segmentNumber(), native.segmentNumber());
                    BOOST_CHECK_EQUAL(actual.branchNumber(), native.branchNumber());
                    BOOST_CHECK_EQUAL(actual.outletSegment(), native.outletSegment());
                    BOOST_CHECK_SMALL(actual.totalLength() - native.totalLength(), tolerance);
                    BOOST_CHECK_SMALL(actual.depth() - native.depth(), tolerance);
                }
            }

            const auto& connections = well.getConnections();
            const auto& expected_connections = expected.getConnections();
            BOOST_REQUIRE_EQUAL(connections.size(), expected_connections.size());

            for (std::size_t i = 0; i < connections.size(); ++i) {
                const auto& actual = connections[i];
                const auto& native = expected_connections[i];

                BOOST_TEST_CONTEXT("Connection " << i + 1) {
                    BOOST_CHECK_EQUAL(actual.global_index(), native.global_index());
                    BOOST_CHECK_EQUAL(actual.segment(), native.segment());
                    BOOST_CHECK(actual.dir() == native.dir());
                    BOOST_CHECK_SMALL(actual.depth() - native.depth(), tolerance);
                    BOOST_REQUIRE(actual.perf_range().has_value());
                    BOOST_REQUIRE(native.perf_range().has_value());
                    BOOST_CHECK_SMALL(actual.perf_range()->first - native.perf_range()->first, tolerance);
                    BOOST_CHECK_SMALL(actual.perf_range()->second - native.perf_range()->second, tolerance);
                    BOOST_CHECK_CLOSE(actual.CF(), native.CF(), 0.1);
                    BOOST_CHECK_CLOSE(actual.Kh(), native.Kh(), 0.1);

                    // The completion numbers follow the COMPTRAJ records and
                    // the cells along each trajectory: 1-9 on the main branch
                    // of PROD and 10-13 on its lateral.  The classic input
                    // interleaves the two branches in COMPDAT, so it numbers
                    // the completions differently.
                    BOOST_CHECK_EQUAL(actual.complnum(), static_cast<int>(i) + 1);
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Laterals_With_Equal_Measured_Depths)
{
    // Two laterals kick off from the main branch in cell (3,3,2), one in the
    // X and one in the Y direction.  They have identical measured depths, and
    // so do their segments, so a connection can only find its segment by
    // matching the branch as well as the measured depth.
    const std::string prelude = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
-- WELL BRANCH   X      Y      TVD     MD
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
  'W1'    3     250    250    2015    2015 /
  'W1'    3     250    450    2015    2215 /
/
WELSEGS
-- WELL  TOP_DEPTH TOP_LENGTH VOL  TYPE PRESSURE
  'W1'    2000      2000      1*   ABS  'HF-' /
-- SEG1 SEG2 BRANCH OUTLET LENGTH DEPTH DIAM  ROUGH
    2    2     1      1     2005   2005  0.15 1.0e-5 /
    3    3     1      2     2015   2015  0.15 1.0e-5 /
    4    4     1      3     2025   2025  0.15 1.0e-5 /
    5    5     2      3     2040   2015  0.10 1.0e-5 /
    6    6     2      5     2115   2015  0.10 1.0e-5 /
    7    7     2      6     2190   2015  0.10 1.0e-5 /
    8    8     3      3     2040   2015  0.10 1.0e-5 /
    9    9     3      8     2115   2015  0.10 1.0e-5 /
   10   10     3      9     2190   2015  0.10 1.0e-5 /
/
)";

    const std::string comptraj_lateral_x = R"(COMPTRAJ
  'W1'    2    2015   2215   2*     1*    1*   30.0  0.10  300  0 /
/
)";

    const std::string comptraj_lateral_y = R"(COMPTRAJ
  'W1'    3    2015   2215   2*     1*    1*   30.0  0.10  300  0 /
/
)";

    // The shared cell is attached through the main branch, whatever the
    // order of the laterals' records.
    for (const auto& records : {
             comptraj_main_branch + comptraj_lateral_x + comptraj_lateral_y,
             comptraj_main_branch + comptraj_lateral_y + comptraj_lateral_x,
         })
    {
        const auto sched = mswTrajectorySchedule(prelude + records);
        const auto& well = sched.getWell("W1", 0);
        const auto& connections = well.getConnections();

        BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{7});
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 0), 2);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 1), 3);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 2), 4);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 3, 2, 1), 6);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 4, 2, 1), 7);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 3, 1), 9);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 4, 1), 10);

        // Each lateral's segment nodes follow its own trajectory.
        const auto& segments = well.getSegments();
        const auto& seg6 = segments.getFromSegmentNumber(6);
        const auto& seg9 = segments.getFromSegmentNumber(9);
        BOOST_CHECK_CLOSE(seg6.node_X(), 350.0, 1.0e-8);
        BOOST_CHECK_CLOSE(seg6.node_Y(), 250.0, 1.0e-8);
        BOOST_CHECK_CLOSE(seg9.node_X(), 250.0, 1.0e-8);
        BOOST_CHECK_CLOSE(seg9.node_Y(), 350.0, 1.0e-8);
        BOOST_CHECK_CLOSE(seg9.depth(), 2015.0, 1.0e-8);
    }

    // Without the main branch, the shared cell is attached through the lower
    // of the two laterals, although their crossings of it have the same
    // measured depths.
    for (const auto& records : {
             comptraj_lateral_x + comptraj_lateral_y,
             comptraj_lateral_y + comptraj_lateral_x,
         })
    {
        const auto sched = mswTrajectorySchedule(prelude + records);
        const auto& connections = sched.getWell("W1", 0).getConnections();

        BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{5});
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 1), 5);
    }

    // The attachment must agree with the equivalent COMPSEGS input.
    const auto reference = mswTrajectorySchedule(prelude + R"(COMPDAT
  'W1' 3 3 1 3 OPEN 1* 10.0 0.15 100 /
  'W1' 3 3 2 2 OPEN 1* 70.0 0.10 700 2* X /
  'W1' 4 3 2 2 OPEN 1* 30.0 0.10 300 2* X /
  'W1' 5 3 2 2 OPEN 1* 30.0 0.10 300 2* X /
  'W1' 3 4 2 2 OPEN 1* 30.0 0.10 300 2* Y /
  'W1' 3 5 2 2 OPEN 1* 30.0 0.10 300 2* Y /
/
COMPSEGS
  'W1' /
-- I J K BRANCH START END DIR END_IJK DEPTH
   3 3 1   1    2000 2010 Z    1*    2005 /
   3 3 2   1    2010 2020 Z    1*    2015 /
   3 3 3   1    2020 2030 Z    1*    2025 /
   4 3 2   2    2065 2165 Z    1*    2015 /
   5 3 2   2    2165 2215 Z    1*    2015 /
   3 4 2   3    2065 2165 Z    1*    2015 /
   3 5 2   3    2165 2215 Z    1*    2015 /
/
)");

    const auto sched = mswTrajectorySchedule(prelude + comptraj_main_branch +
                                              comptraj_lateral_x + comptraj_lateral_y);
    const auto& connections = sched.getWell("W1", 0).getConnections();
    const auto& expected = reference.getWell("W1", 0).getConnections();
    BOOST_REQUIRE_EQUAL(connections.size(), expected.size());

    for (const auto& native : expected) {
        const auto& actual =
            connections.getFromIJK(native.getI(), native.getJ(), native.getK());

        BOOST_CHECK_EQUAL(actual.segment(), native.segment());
        BOOST_CHECK_CLOSE(actual.depth(), native.depth(), 1.0e-8);
        BOOST_CHECK_CLOSE(actual.thermalLength(), native.thermalLength(), 1.0e-8);
        BOOST_REQUIRE(actual.perf_range().has_value());
        BOOST_REQUIRE(native.perf_range().has_value());
        BOOST_CHECK_CLOSE(actual.perf_range()->first, native.perf_range()->first, 1.0e-8);
        BOOST_CHECK_CLOSE(actual.perf_range()->second, native.perf_range()->second, 1.0e-8);
    }

    for (const auto& segment : reference.getWell("W1", 0).getSegments()) {
        const auto number = segment.segmentNumber();
        BOOST_CHECK_SMALL(connections.segment_perf_length(number) -
                          expected.segment_perf_length(number), 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Respecifying_Main_Branch_Keeps_Its_Attachment)
{
    const auto sched =
        mswTrajectorySchedule(msw_two_branch_prelude +
                              comptraj_main_branch + comptraj_lateral + R"(TSTEP
  1 /
COMPTRAJ
  'W1'    1    2000   2030   2*     SHUT   1*   20.0  0.15  200  0 /
/
)");
    const auto& before = sched.getWell("W1", 0).getConnections().getFromIJK(2, 2, 1);
    const auto& after = sched.getWell("W1", 1).getConnections().getFromIJK(2, 2, 1);

    BOOST_CHECK(before.state() == Opm::Connection::State::OPEN);
    BOOST_CHECK(after.state() == Opm::Connection::State::SHUT);
    BOOST_CHECK_EQUAL(before.segment(), 3);
    BOOST_CHECK_EQUAL(after.segment(), 3);
    BOOST_CHECK_EQUAL(after.complnum(), before.complnum());
    BOOST_CHECK_EQUAL(after.sort_value(), before.sort_value());
    BOOST_CHECK_CLOSE(after.depth(), 2015.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.thermalLength(), before.thermalLength(), 1.0e-8);
    BOOST_REQUIRE(after.perf_range().has_value());
    BOOST_REQUIRE(before.perf_range().has_value());
    BOOST_CHECK_CLOSE(after.perf_range()->first, 2010.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.perf_range()->second, 2020.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.CF() / before.CF(), 50.0 / 40.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.Kh() / before.Kh(), 500.0 / 400.0, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Removing_Last_Contribution_Leaves_Attachment_Unchanged)
{
    // The lateral's calculated CTF is not representable in the shared
    // zero-permeability cell, so no replacement COMPSEGS row is generated.
    const auto sched =
        mswTrajectorySchedule(msw_two_branch_prelude +
                              comptraj_main_branch + comptraj_lateral + R"(TSTEP
  1 /
COMPTRAJ
  'W1'    2    2015   2215   2*     1*    1*   1*  0.10  1*  0 /
/
)", R"(EQUALS
  PERMX 0 3 3 3 3 2 2 /
  PERMY 0 3 3 3 3 2 2 /
/
)");
    const auto& before = sched.getWell("W1", 0).getConnections().getFromIJK(2, 2, 1);
    const auto& connections = sched.getWell("W1", 1).getConnections();
    const auto& after = connections.getFromIJK(2, 2, 1);

    BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{5});
    BOOST_CHECK_EQUAL(before.segment(), 3);
    BOOST_CHECK_EQUAL(after.segment(), 3);
    BOOST_CHECK_EQUAL(after.complnum(), before.complnum());
    BOOST_REQUIRE_EQUAL(after.intervalContributions().size(), std::size_t{1});
    BOOST_CHECK_EQUAL(after.intervalContributions().front().interval.branch, 1);
    BOOST_CHECK_CLOSE(after.CF() / before.CF(), 10.0 / 40.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.Kh() / before.Kh(), 100.0 / 400.0, 1.0e-8);
    BOOST_REQUIRE(after.perf_range().has_value());
    BOOST_CHECK_CLOSE(after.perf_range()->first, 2010.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.perf_range()->second, 2020.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.depth(), 2015.0, 1.0e-8);
    BOOST_CHECK(before.dir() == Opm::Connection::Direction::X);
    BOOST_CHECK(after.dir() == Opm::Connection::Direction::Z);
    // No new COMPSEGS row was generated, so the attachment's thermal
    // length remains that for the previously dominant lateral's direction.
    BOOST_CHECK_CLOSE(before.thermalLength(), 100.0, 1.0e-8);
    BOOST_CHECK_CLOSE(after.thermalLength(), before.thermalLength(), 1.0e-8);
    BOOST_CHECK_CLOSE(connections.segment_perf_length(3), 10.0, 1.0e-8);
    BOOST_CHECK_SMALL(connections.segment_perf_length(5), 1.0e-8);
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Reentered_Cell_Uses_First_Crossing)
{
    // A main branch going down from the top layer into the middle one and
    // back up again.  Cell (3,3,1) is entered twice, from MD 2002 to 2010 by
    // the first interval and from MD 2030 to 2035 by the second.  Cell
    // (3,3,2) is entered once by each, from MD 2010 to 2012 and from MD
    // 2028 to 2030.
    const auto prelude = std::string { R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
-- WELL BRANCH   X      Y      TVD     MD
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2015    2015 /
  'W1'    1     260    250    2015    2025 /
  'W1'    1     260    250    2005    2035 /
/
WELSEGS
-- WELL  TOP_DEPTH TOP_LENGTH VOL  TYPE PRESSURE
  'W1'    2000      2000      1*   ABS  'HF-' /
-- SEG1 SEG2 BRANCH OUTLET LENGTH DEPTH DIAM  ROUGH
    2    2     1      1     2006   2006  0.15 1.0e-5 /
    3    3     1      2     2020   2015  0.15 1.0e-5 /
    4    4     1      3     2029   2011  0.15 1.0e-5 /
    5    5     1      4     2033   2007  0.15 1.0e-5 /
/
)" };

    const auto first = std::string { R"(
  'W1'    1    2002   2012   2*     1*    1*   10.0  0.15  100  0 /
)" };

    const auto second = std::string { R"(
  'W1'    1    2028   2035   2*     1*    1*   30.0  0.15  300  0 /
)" };

    const auto keyword = [](const std::string& records)
    { return "COMPTRAJ" + records + "/\n"; };

    // A cell is attached through its first crossing, whatever the order of
    // the records and keywords.
    const auto check_schedule = [&](const std::string& schedule)
    {
        const auto sched = mswTrajectorySchedule(prelude + schedule);
        const auto& connections = sched.getWell("W1", 0).getConnections();
        BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{2});

        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 0), 2);
        BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 1), 2);

        for (const auto& conn : connections) {
            BOOST_REQUIRE(conn.perf_range().has_value());

            const auto& [start, end] = *conn.perf_range();
            if (conn.sameCoordinate(2, 2, 0)) {
                BOOST_CHECK_CLOSE(start, 2002.0, 1.0e-8);
                BOOST_CHECK_CLOSE(end, 2010.0, 1.0e-8);
                BOOST_CHECK_CLOSE(conn.depth(), 2006.0, 1.0e-8);
            }
            else {
                BOOST_CHECK_CLOSE(start, 2010.0, 1.0e-8);
                BOOST_CHECK_CLOSE(end, 2012.0, 1.0e-8);
                BOOST_CHECK_CLOSE(conn.depth(), 2011.0, 1.0e-8);
            }
        }
    };

    check_schedule(keyword(first + second));
    check_schedule(keyword(second + first));
    check_schedule(keyword(first) + keyword(second));
    check_schedule(keyword(second) + keyword(first));

    // A single interval entering cell (3,3,1) twice, from MD 2000 to 2010
    // and from MD 2030 to 2035.
    const auto sched = mswTrajectorySchedule(prelude + keyword(R"(
  'W1'    1    2000   2035   2*     1*    1*   10.0  0.15  100  0 /
)"));
    const auto& reentered = sched.getWell("W1", 0).getConnections().getFromIJK(2, 2, 0);

    BOOST_CHECK_EQUAL(reentered.segment(), 2);
    BOOST_CHECK_CLOSE(reentered.depth(), 2005.0, 1.0e-8);
    BOOST_REQUIRE(reentered.perf_range().has_value());
    BOOST_CHECK_CLOSE(reentered.perf_range()->first, 2000.0, 1.0e-8);
    BOOST_CHECK_CLOSE(reentered.perf_range()->second, 2010.0, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Every_Connection_Is_Attached_To_A_Segment)
{
    for (const auto& schedule : {msw_two_branch_prelude + comptraj_main_branch + comptraj_lateral,
                                 msw_two_branch_prelude + comptraj_lateral + comptraj_main_branch})
    {
        const auto sched = mswTrajectorySchedule(schedule);
        const auto& connections = sched.getWell("W1", 0).getConnections();

        for (const auto& conn : connections) {
            BOOST_CHECK_GT(conn.segment(), 0);
        }
    }
}

BOOST_AUTO_TEST_CASE(Welsegs_Branch_Without_Trajectory_Is_Rejected)
{
    // Segment 5 is put on branch 3, for which WELTRAJ has no trajectory.
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
  'W1'    2000      2000      1*   ABS  'HF-' /
    2    2     1      1     2005   2005  0.15 1.0e-5 /
    3    3     1      2     2015   2015  0.15 1.0e-5 /
    4    4     1      3     2025   2025  0.15 1.0e-5 /
    5    5     3      2     2040   2015  0.10 1.0e-5 /
/
)";

    checkMswInputError(mswTrajectoryDeck(schedule), "WELSEGS",
        "Well W1 has segments on branch 3, but no WELTRAJ trajectory for that branch. "
        "Every branch used in WELSEGS must first be defined by WELTRAJ.");
}

BOOST_AUTO_TEST_CASE(Welsegs_Main_Branch_Without_Trajectory_Is_Rejected)
{
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
  'W1'    2015      2015      1*   ABS  'HF-' /
    2    2     2      1     2115   1*  0.10 1.0e-5 /
/
)";

    checkMswInputError(mswTrajectoryDeck(schedule), "WELSEGS",
        "Well W1 has WELTRAJ trajectory data, but none for the main branch. "
        "Branch 1 must be defined before WELSEGS can position its segments.");
}

BOOST_AUTO_TEST_CASE(Welsegs_Segment_Node_Beyond_Trajectory_Is_Rejected)
{
    // Segment 7 sits at MD 2300, past the end of branch 2's trajectory
    // (MD 2215).  Extrapolating there would invent well geometry.
    for (const auto* units : {"METRIC", "FIELD"}) {
        for (const auto* info_type : {"ABS", "INC"}) {
            for (const bool range : {false, true}) {
                BOOST_TEST_CONTEXT(units << ", " << info_type << ", range=" << range) {
                    const bool absolute = std::string_view{info_type} == "ABS";
                    const auto lateral = range
                        ? fmt::format(" 5 7 2 2 {} 1* 0.10 1.0e-5 /\n",
                                      absolute ? 2300 : 95)
                        : fmt::format(" 5 5 2 2 {} 1* 0.10 1.0e-5 /\n"
                                      " 6 6 2 5 {} 1* 0.10 1.0e-5 /\n"
                                      " 7 7 2 6 {} 1* 0.10 1.0e-5 /\n",
                                      absolute ? 2110 : 95,
                                      absolute ? 2205 : 95,
                                      absolute ? 2300 : 95);
                    const auto schedule = fmt::format(R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
  'W1'    2000      2000      1*   {}  'HF-' /
    2    2     1      1     {}   1*  0.15 1.0e-5 /
{}
/
)", info_type, absolute ? 2015 : 15, lateral);

                    const auto* length_unit = std::string_view{units} == "FIELD" ? "FT" : "M";
                    checkMswInputError(mswTrajectoryDeck(schedule, {}, units), "WELSEGS",
                        fmt::format("Segment 7 of well W1 (branch 2) has node measured depth "
                                    "2300 {}, outside its WELTRAJ trajectory range of "
                                    "2015 to 2215 {}.", length_unit, length_unit));
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(Welsegs_Top_Node_Is_Taken_From_The_Trajectory)
{
    // TOP_X/TOP_Y are given, but the trajectory decides where the top node
    // is; the deck values are only reported and then discarded.
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
-- WELL TOP_DEPTH TOP_LENGTH VOL TYPE PRESSURE FLOW TOP_X TOP_Y
  'W1'    2000      2000     1*  ABS  'HF-'    1*   777   888 /
    2    2     1      1     2005   2005  0.15 1.0e-5 /
    3    3     1      2     2015   2015  0.15 1.0e-5 /
    4    4     1      3     2025   2025  0.15 1.0e-5 /
    5    5     2      2     2040   2015  0.10 1.0e-5 /
    6    6     2      5     2115   2015  0.10 1.0e-5 /
    7    7     2      6     2190   2015  0.10 1.0e-5 /
/
)" + comptraj_main_branch + comptraj_lateral;

    const auto sched = mswTrajectorySchedule(schedule);
    const auto& segments = sched.getWell("W1", 0).getSegments();

    BOOST_CHECK_CLOSE(segments[0].node_X(), 250.0, 1.0e-8);
    BOOST_CHECK_CLOSE(segments[0].node_Y(), 250.0, 1.0e-8);

    // The lateral runs in the X direction at constant Y, so its nodes track
    // the trajectory rather than the main branch's position.
    const auto& seg6 = segments[sched.getWell("W1", 0).getSegments().segmentNumberToIndex(6)];
    BOOST_CHECK_CLOSE(seg6.node_X(), 350.0, 1.0e-8);
    BOOST_CHECK_CLOSE(seg6.node_Y(), 250.0, 1.0e-8);
    BOOST_CHECK_CLOSE(seg6.depth(), 2015.0, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(Welsegs_Top_Node_Depth_And_Position_Are_Interpolated)
{
    for (const auto* info_type : {"ABS", "INC"}) {
        const auto schedule = fmt::format(R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     280    290    2030    2060 /
/
WELSEGS
  'W1'    1900      2010     1*  {}  'HF-'    1*   777   888 /
    2    2     1      1     {}   1*  0.15 1.0e-5 /
/
)", info_type, std::string_view{info_type} == "ABS" ? 2030 : 20);

        const auto sched = mswTrajectorySchedule(schedule);
        const auto& segments = sched.getWell("W1", 0).getSegments();
        const auto& top = segments[0];

        BOOST_CHECK_CLOSE(top.totalLength(), 2010.0, 1.0e-8);
        BOOST_CHECK_CLOSE(top.node_X(), 255.0, 1.0e-8);
        BOOST_CHECK_CLOSE(top.node_Y(), 250.0 + 40.0 / 6.0, 1.0e-8);
        BOOST_CHECK_CLOSE(top.depth(), 2005.0, 1.0e-8);
        BOOST_CHECK_CLOSE(segments[1].depth(), 2015.0, 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(Welsegs_Top_Length_Before_Trajectory_Start_Is_Rejected)
{
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
/
WELSEGS
  'W1'    2000      1990      1*   ABS  'HF-' /
    2    2     1      1     2005   2005  0.15 1.0e-5 /
/
)";

    for (const auto* units : {"METRIC", "FIELD"}) {
        const auto* length_unit = std::string_view{units} == "FIELD" ? "FT" : "M";
        checkMswInputError(mswTrajectoryDeck(schedule, {}, units), "WELSEGS",
            fmt::format("TOP_LENGTH 1990 {} in WELSEGS for well W1 is less than "
                        "the starting measured depth 2000 {} of its WELTRAJ "
                        "trajectory on branch 1.", length_unit, length_unit));
    }
}

BOOST_AUTO_TEST_CASE(Welsegs_Items_Ignored_For_A_Trajectory_Well_Are_Reported_Once)
{
    // The trajectory supplies every segment node's depth and X/Y position,
    // so explicit values for those items are listed in a single warning for
    // the whole keyword rather than one per record.
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
-- WELL TOP_DEPTH TOP_LENGTH VOL TYPE PRESSURE FLOW TOP_X TOP_Y
  'W1'    2000      2000     1*  ABS  'HF-'    1*   1*    888 /
-- SEG1 SEG2 BRANCH OUTLET LENGTH DEPTH DIAM ROUGH AREA VOL LENGTH_X
    2    2     1      1     2005   2005  0.15 1.0e-5 /
    3    4     1      2     2025   2025  0.15 1.0e-5 /
    5    5     2      2     2040   1*    0.10 1.0e-5 /
    6    6     2      5     2115   2015  0.10 1.0e-5 2*  75 /
    7    7     2      6     2190   1*    0.10 1.0e-5 2*  75 /
/
)";

    const auto deck = mswTrajectoryDeck(schedule);
    const auto warnings = mswTrajectoryWarnings(deck);

    const auto& location = deck["WELSEGS"].back().location();
    const auto expected = fmt::format(R"(Problem with keyword WELSEGS
In {} line {}
Well W1 takes its segment node depths and X/Y positions from its WELTRAJ trajectory.
The following WELSEGS items are ignored:
  TOP_DEPTH (segment 1)
  TOP_Y (segment 1)
  DEPTH (segments 2-4, 6)
  LENGTH_X (segments 6-7)
Default these items to avoid this warning.)", location.filename, location.lineno);

    BOOST_CHECK_MESSAGE(warnings.find(expected) != std::string::npos, warnings);

    const auto first = warnings.find("Problem with keyword WELSEGS");
    BOOST_CHECK_MESSAGE(warnings.find("Problem with keyword WELSEGS", first + 1) == std::string::npos,
                        warnings);
}

BOOST_AUTO_TEST_CASE(Welsegs_Depths_May_Be_Defaulted_For_A_Trajectory_Well)
{
    using Kw = Opm::ParserKeywords::WELSEGS;

    for (const auto* info_type : {"ABS", "INC"}) {
        BOOST_TEST_CONTEXT(info_type) {
            const auto schedule = fmt::format(R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     280    290    2030    2060 /
/
WELSEGS
  'W1'    1*      2010     1*  {}  'HF-' /
    2    2     1      1     {}   1*  0.15 1.0e-5 /
/
)", info_type, std::string_view{info_type} == "ABS" ? 2030 : 20);

            const auto deck = mswTrajectoryDeck(schedule);
            const auto& keyword = deck["WELSEGS"].back();
            BOOST_CHECK(!keyword.getRecord(0).getItem<Kw::TOP_DEPTH>().hasValue(0));
            BOOST_CHECK(!keyword.getRecord(1).getItem<Kw::DEPTH>().hasValue(0));

            const auto warnings = mswTrajectoryWarnings(deck);
            BOOST_CHECK_MESSAGE(warnings.find("WELSEGS") == std::string::npos, warnings);

            const auto sched = mswTrajectorySchedule(deck);
            const auto& segments = sched.getWell("W1", 0).getSegments();
            BOOST_CHECK_CLOSE(segments[0].depth(), 2005.0, 1.0e-8);
            BOOST_CHECK_CLOSE(segments[1].depth(), 2015.0, 1.0e-8);
        }
    }
}

BOOST_AUTO_TEST_CASE(Welsegs_Defaulted_Depths_Require_A_Trajectory)
{
    const auto schedule = [](std::string_view top_depth, std::string_view depth)
    {
        return fmt::format(R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELSEGS
  'W1'    {}      2000      1*   ABS  'HF-' /
    2    2     1      1     2005   2005  0.15 1.0e-5 /
    3    4     1      2     2025   {}    0.15 1.0e-5 /
/
)", top_depth, depth);
    };

    checkMswInputError(mswTrajectoryDeck(schedule("1*", "2025")), "WELSEGS",
        "TOP_DEPTH is defaulted for segment 1 in WELSEGS for well W1, but the well "
        "has no WELTRAJ trajectory to take segment node depths from. Give an explicit "
        "TOP_DEPTH, or define the trajectory with WELTRAJ before WELSEGS.");

    checkMswInputError(mswTrajectoryDeck(schedule("2000", "1*")), "WELSEGS",
        "DEPTH is defaulted for segments 3-4 in WELSEGS for well W1, but the well "
        "has no WELTRAJ trajectory to take segment node depths from. Give an explicit "
        "DEPTH, or define the trajectory with WELTRAJ before WELSEGS.");
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Branch_Without_Segments_Is_Rejected)
{
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
  'W1'    2000      2000      1*   ABS  'HF-' /
    2    4     1      1     2025   1*  0.15 1.0e-5 /
/
COMPTRAJ
  'W1'    1    2000   2030   2*     1*    1*   10.0  0.15  100  0 /
  'W1'    2    2015   2215   2*     1*    1*   30.0  0.10  300  0 /
/
)";

    for (const auto* units : {"METRIC", "FIELD"}) {
        for (const bool active : {true, false}) {
            BOOST_TEST_CONTEXT(units << ", lateral cells active=" << active) {
                const auto extra_grid = active ? "" : "EQUALS\n ACTNUM 0 1 5 1 5 2 2 /\n/\n";
                const auto* length_unit = std::string_view{units} == "FIELD" ? "FT" : "M";
                checkMswInputError(mswTrajectoryDeck(schedule, extra_grid, units), "COMPTRAJ",
                    fmt::format(
                        "Well W1: COMPTRAJ perforates branch 2 between measured depths "
                        "2015 and 2215 {}, but WELSEGS defines no segments on that branch "
                        "(defined branches: 1). COMPTRAJ connections attach to the nearest "
                        "segment node on their own branch; add the segments of branch 2 "
                        "to WELSEGS before this COMPTRAJ keyword.", length_unit));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(Welsegs_Top_Segment_Only_Is_Rejected_For_A_Trajectory_Well)
{
    // The segment structure of a grid-independent well comes from WELSEGS.
    // A WELSEGS with only its header record leaves nothing for the
    // connections to attach to except the top segment, which would put the
    // whole well on segment 1 without saying so.
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
/
WELSEGS
  'W1'    2000      2000      1*   ABS  'HF-' /
/
COMPTRAJ
  'W1'    1    2000   2030   2*     1*    1*   10.0  0.15  100  0 /
/
)";

    BOOST_CHECK_THROW(mswTrajectorySchedule(schedule), Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Connection_Sort_Values_Are_Unique)
{
    // The connections of an MSW well are sorted on their sort value, so two
    // connections sharing one leaves their relative order up to the sorting
    // algorithm.  Each COMPTRAJ record used to number its own connections
    // from zero.
    for (const auto& schedule : {msw_two_branch_prelude + comptraj_main_branch + comptraj_lateral,
                                 msw_two_branch_prelude + comptraj_lateral + comptraj_main_branch})
    {
        const auto sched = mswTrajectorySchedule(schedule);
        const auto& connections = sched.getWell("W1", 0).getConnections();

        auto sort_values = std::set<std::size_t>{};
        for (const auto& conn : connections) {
            sort_values.insert(conn.sort_value());
        }

        BOOST_CHECK_EQUAL(sort_values.size(), connections.size());
    }
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Connection_Order_Follows_Record_Order)
{
    // The shared cell (3,3,2) is attached through the main branch, so it is
    // ordered among the main branch's cells.
    const auto main_then_lateral = std::vector<std::string> {
        "(3,3,1)", "(3,3,2)", "(3,3,3)", "(4,3,2)", "(5,3,2)"
    };
    const auto lateral_then_main = std::vector<std::string> {
        "(4,3,2)", "(5,3,2)", "(3,3,1)", "(3,3,2)", "(3,3,3)"
    };

    for (const auto& [schedule, expected] : {
             std::pair { msw_two_branch_prelude + comptraj_main_branch + comptraj_lateral,
                         main_then_lateral },
             std::pair { msw_two_branch_prelude + comptraj_lateral + comptraj_main_branch,
                         lateral_then_main },
         })
    {
        const auto sched = mswTrajectorySchedule(schedule);
        const auto& connections = sched.getWell("W1", 0).getConnections();

        auto cells = std::vector<std::string>{};
        for (const auto& conn : connections) {
            cells.push_back(fmt::format("({},{},{})", conn.getI() + 1, conn.getJ() + 1, conn.getK() + 1));
        }

        BOOST_CHECK_EQUAL_COLLECTIONS(cells.begin(), cells.end(),
                                      expected.begin(), expected.end());

    }
}

BOOST_AUTO_TEST_CASE(Comptraj_MSW_Skipped_Cells_Do_Not_Break_Segment_Assignment)
{
    // A cell with no lateral permeability has no representable connection
    // factor and is left out of the well, exactly as COMPDAT leaves it out.
    // The COMPSEGS records derived from the trajectory must not keep looking
    // for the connection that was never made.
    const auto schedule = R"(WELSPECS
  'W1' 'G' 3 3 2000.0 OIL /
/
WELTRAJ
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
/
WELSEGS
  'W1'    2000      2000      1*   ABS  'HF-' /
    2    2     1      1     2005   2005  0.15 1.0e-5 /
    3    3     1      2     2015   2015  0.15 1.0e-5 /
    4    4     1      3     2025   2025  0.15 1.0e-5 /
/
COMPTRAJ
-- CF and Kh defaulted, so they are calculated from the cell properties.
  'W1'    1    2000   2030   2*     1*    1*   1*    0.15  1*   0 /
/
)";

    const auto sched = mswTrajectorySchedule(schedule, R"(EQUALS
  PERMX 0 3 3 3 3 2 2 /
  PERMY 0 3 3 3 3 2 2 /
/
)");

    const auto& connections = sched.getWell("W1", 0).getConnections();

    BOOST_REQUIRE_EQUAL(connections.size(), std::size_t{2});
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 0), 2);
    BOOST_CHECK_EQUAL(segmentOfCell(connections, 2, 2, 2), 4);
}
