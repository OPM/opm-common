/*
  Copyright 2021 Equinor ASA.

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

#define BOOST_TEST_MODULE ScheduleTests

#include <boost/test/unit_test.hpp>

#include <opm/common/utility/MemPacker.hpp>
#include <opm/common/utility/Serializer.hpp>
#include <opm/common/utility/TimeService.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>

#include <opm/input/eclipse/EclipseState/Aquifer/NumericalAquifer/NumericalAquifers.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableManager.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Schedule/Action/Actions.hpp>
#include <opm/input/eclipse/Schedule/Action/ASTNode.hpp>
#include <opm/input/eclipse/Schedule/GasLiftOpt.hpp>
#include <opm/input/eclipse/Schedule/Group/GConSale.hpp>
#include <opm/input/eclipse/Schedule/Group/GConSump.hpp>
#include <opm/input/eclipse/Schedule/Group/GroupEconProductionLimits.hpp>
#include <opm/input/eclipse/Schedule/Group/GroupSatelliteInjection.hpp>
#include <opm/input/eclipse/Schedule/Group/GSatProd.hpp>
#include <opm/input/eclipse/Schedule/Group/GuideRate.hpp>
#include <opm/input/eclipse/Schedule/Group/GuideRateConfig.hpp>
#include <opm/input/eclipse/Schedule/MSW/WellSegments.hpp>
#include <opm/input/eclipse/Schedule/Network/Balance.hpp>
#include <opm/input/eclipse/Schedule/Network/ExtNetwork.hpp>
#include <opm/input/eclipse/Schedule/OilVaporizationProperties.hpp>
#include <opm/input/eclipse/Schedule/ResCoup/ReservoirCouplingInfo.hpp>
#include <opm/input/eclipse/Schedule/RFTConfig.hpp>
#include <opm/input/eclipse/Schedule/RPTConfig.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/ScheduleState.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQActive.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQASTNode.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQConfig.hpp>
#include <opm/input/eclipse/Schedule/Well/WDFAC.hpp>
#include <opm/input/eclipse/Schedule/Well/WELDRAW.hpp>
#include <opm/input/eclipse/Schedule/Well/PAvg.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Well/WellBrineProperties.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>
#include <opm/input/eclipse/Schedule/Well/WellEconProductionLimits.hpp>
#include <opm/input/eclipse/Schedule/Well/WellFoamProperties.hpp>
#include <opm/input/eclipse/Schedule/Well/WellFractureSeeds.hpp>
#include <opm/input/eclipse/Schedule/Well/WellMatcher.hpp>
#include <opm/input/eclipse/Schedule/Well/WellMICPProperties.hpp>
#include <opm/input/eclipse/Schedule/Well/WellPolymerProperties.hpp>
#include <opm/input/eclipse/Schedule/Well/WellTestConfig.hpp>
#include <opm/input/eclipse/Schedule/Well/WellTracerProperties.hpp>
#include <opm/input/eclipse/Schedule/Well/WVFPDP.hpp>
#include <opm/input/eclipse/Schedule/Well/WVFPEXP.hpp>

#include <opm/input/eclipse/Units/Dimension.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

using namespace Opm;

std::string WTEST_deck = R"(
RUNSPEC

OIL
GAS
WATER

START             -- 0
10 MAI 2007 /
GRID
PORO
    1000*0.1 /
PERMX
    1000*1 /
PERMY
    1000*0.1 /
PERMZ
    1000*0.01 /
SCHEDULE
WELSPECS
     'DEFAULT'    'OP'   30   37  3.33       'OIL'  7*/
     'ALLOW'      'OP'   30   37  3.33       'OIL'  3*  YES /
     'BAN'        'OP'   20   51  3.92       'OIL'  3*  NO /
     'W1'         'OP'   20   51  3.92       'OIL'  3*  NO /
     'W2'         'OP'   20   51  3.92       'OIL'  3*  NO /
     'W3'         'OP'   20   51  3.92       'OIL'  3*  NO /
/

COMPDAT
 'BAN'  1  1   1   1 'OPEN' 1*    1.168   0.311   107.872 1*  1*  'Z'  21.925 /
/

WCONHIST
     'BAN'      'OPEN'      'RESV'      0.000      0.000      0.000  5* /
/

WTEST
   'ALLOW'   1   'PE' /
/

WLIST
  '*ILIST'  'NEW'  W1 /
  '*ILIST'  'ADD'  W2 /
/

DATES             -- 1
 10  JUN 2007 /
/

DATES             -- 2
 15  JUN 2007 /
/

DATES             -- 3
 20  JUN 2007 /
/


WTEST
   'ALLOW'  1  '' /
   'BAN'    1  'DGC' /
/

WLIST
  '*ILIST'  'ADD'  W3 /
/


WCONHIST
     'BAN'      'OPEN'      'RESV'      1.000      0.000      0.000  5* /
/

DATES             -- 4
 10  JUL 2007 /
/

WELSPECS
     'I1'         'OP'   20   51  3.92       'OIL'  3*  NO /
     'I2'         'OP'   20   51  3.92       'OIL'  3*  NO /
     'I3'         'OP'   20   51  3.92       'OIL'  3*  NO /
/


WCONPROD
     'BAN'      'OPEN'      'ORAT'      0.000      0.000      0.000  5* /
/


DATES             -- 5
 10  AUG 2007 /
/

WCONINJH
     'BAN'      'WATER'      1*      0 /
/

DATES             -- 6
 10  SEP 2007 /
/

WELOPEN
 'BAN' OPEN /
/

DATES             -- 7
 10  NOV 2007 /
/

WCONINJH
     'BAN'      'WATER'      1*      1.0 /
/
)";

std::string GCONSALE_deck = R"(
START             -- 0
10 MAI 2007 /
SCHEDULE

GRUPTREE
   'G1'  'FIELD' /
   'G2'  'FIELD' /
   'G4'  'FIELD' /
   'G5'  'FIELD' /
/

GCONSALE
'G1' 50000 55000 45000 WELL /
/

GECON
 'G1'  1*  200000.0  /
 'G2'  1*  200000.0  /
/

GCONSUMP
'G1' 20 50 'a_node' /
'G2' 30 60 /
/

GSATPROD
'G4' 20 /
'G5' 30 /
/
DATES             -- 1
 10  JUN 2007 /
/

DATES             -- 2
 15  JUN 2007 /
/

DATES             -- 3
 20  JUN 2007 /
/

GRUPTREE
   'G3'  'G2' /
/

GCONSALE
'G1' 12345 12345 12345 WELL /
/

GCONSUMP
'G1' 10 77 'b_node' /
'G2' 10 77 /
/

GSATPROD
'G4' 40 /
'G5' 60 /
/

DATES             -- 4
 10  JUL 2007 /
/

DATES             -- 5
 10  AUG 2007 /
/

DATES             -- 6
 10  SEP 2007 /
/

DATES             -- 7
 10  NOV 2007 /
/
)";

std::string VFP_deck1 = R"(
START             -- 0
10 MAI 2007 /
SCHEDULE

VFPINJ
5  32.9   WAT   THP METRIC   BHP /
1 3 5 /
7 11 /
1 1.5 2.5 3.5 /
2 4.5 5.5 6.5 /

DATES             -- 1
 10  JUN 2007 /
/

DATES             -- 2
 15  JUN 2007 /
/

DATES             -- 3
 20  JUN 2007 /
/

VFPINJ
5  32.9   WAT   THP METRIC   BHP /
1 3 5 /
7 11 /
1 1.5 2.5 3.4 /
2 4.5 5.5 6.4 /

DATES             -- 4
 10  JUL 2007 /
/

DATES             -- 5
 10  AUG 2007 /
/

DATES             -- 6
 10  SEP 2007 /
/

DATES             -- 7
 10  NOV 2007 /
/
)";

namespace {

Schedule make_schedule(const std::string& deck_string)
{
    const auto deck = Parser{}.parseString(deck_string);
    EclipseGrid grid(10,10,10);
    const TableManager table ( deck );
    const FieldPropsManager fp( deck, Phases{true, true, true}, grid, table);
    const Runspec runspec (deck);
    return {
        deck, grid, fp, NumericalAquifers{},
        runspec, std::make_shared<Python>()
    };
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(SerializeWTest)
{
    auto sched = make_schedule(WTEST_deck);
    Opm::Schedule sched0;

    auto wtest1 = sched[0].wtest_config();
    auto wtest2 = sched[3].wtest_config();

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }

    BOOST_CHECK( wtest1 == sched0[0].wtest_config());
    BOOST_CHECK( wtest1 == sched0[1].wtest_config());
    BOOST_CHECK( wtest1 == sched0[2].wtest_config());

    BOOST_CHECK( wtest2 == sched0[3].wtest_config());
    BOOST_CHECK( wtest2 == sched0[4].wtest_config());
    BOOST_CHECK( wtest2 == sched0[5].wtest_config());
}

BOOST_AUTO_TEST_CASE(SerializeWList)
{
    auto sched = make_schedule(WTEST_deck);
    Opm::Schedule sched0;

    auto wlm1 = sched[0].wlist_manager();
    auto wlm2 = sched[3].wlist_manager();

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }

    BOOST_CHECK( wlm1 == sched0[0].wlist_manager());
    BOOST_CHECK( wlm1 == sched0[1].wlist_manager());
    BOOST_CHECK( wlm1 == sched0[2].wlist_manager());

    BOOST_CHECK( wlm2 == sched0[3].wlist_manager());
    BOOST_CHECK( wlm2 == sched0[4].wlist_manager());
    BOOST_CHECK( wlm2 == sched0[5].wlist_manager());
}

BOOST_AUTO_TEST_CASE(SerializeGECON)
{
    auto sched  = make_schedule(GCONSALE_deck);
    Opm::Schedule sched0;
    auto gecon1 = sched[0].gecon.get();

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }
    BOOST_CHECK( gecon1 == sched0[0].gecon());
    BOOST_CHECK( gecon1 == sched0[1].gecon());
}

BOOST_AUTO_TEST_CASE(SerializeGCONSALE)
{
    auto sched  = make_schedule(GCONSALE_deck);
    Opm::Schedule sched0;
    auto gconsale1 = sched[0].gconsale.get();
    auto gconsale2 = sched[3].gconsale.get();

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }

    BOOST_CHECK( gconsale1 == sched0[0].gconsale());
    BOOST_CHECK( gconsale1 == sched0[1].gconsale());
    BOOST_CHECK( gconsale1 == sched0[2].gconsale());

    BOOST_CHECK( gconsale2 == sched0[3].gconsale());
    BOOST_CHECK( gconsale2 == sched0[4].gconsale());
    BOOST_CHECK( gconsale2 == sched0[5].gconsale());
}

BOOST_AUTO_TEST_CASE(SerializeGCONSUMP)
{
    auto sched  = make_schedule(GCONSALE_deck);
    Opm::Schedule sched0;
    auto gconsump1 = sched[0].gconsump.get();
    auto gconsump2 = sched[3].gconsump.get();

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }

    BOOST_CHECK( gconsump1 == sched0[0].gconsump());
    BOOST_CHECK( gconsump1 == sched0[1].gconsump());
    BOOST_CHECK( gconsump1 == sched0[2].gconsump());

    BOOST_CHECK( gconsump2 == sched0[3].gconsump());
    BOOST_CHECK( gconsump2 == sched0[4].gconsump());
    BOOST_CHECK( gconsump2 == sched0[5].gconsump());
}

BOOST_AUTO_TEST_CASE(SerializeGSatProd) {
    auto sched  = make_schedule(GCONSALE_deck);
    Opm::Schedule sched0;
    auto gsatprod1 = sched[0].satelliteProduction;
    auto gsatprod2 = sched[3].satelliteProduction;

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }

    BOOST_CHECK( gsatprod1 == sched0[0].satelliteProduction);
    BOOST_CHECK( gsatprod1 == sched0[1].satelliteProduction);
    BOOST_CHECK( gsatprod1 == sched0[2].satelliteProduction);

    BOOST_CHECK( gsatprod2 == sched0[3].satelliteProduction);
    BOOST_CHECK( gsatprod2 == sched0[4].satelliteProduction);
    BOOST_CHECK( gsatprod2 == sched0[5].satelliteProduction);
}

BOOST_AUTO_TEST_CASE(SerializeVFP) {
    auto sched = make_schedule(VFP_deck1);
    Opm::Schedule sched0;
    auto vfpinj1 = sched[0].vfpinj;
    auto vfpinj2 = sched[3].vfpinj;

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }

    BOOST_CHECK( vfpinj1 == sched0[0].vfpinj);
    BOOST_CHECK( vfpinj1 == sched0[1].vfpinj);
    BOOST_CHECK( vfpinj1 == sched0[2].vfpinj);

    BOOST_CHECK( vfpinj2 == sched0[3].vfpinj);
    BOOST_CHECK( vfpinj2 == sched0[4].vfpinj);
    BOOST_CHECK( vfpinj2 == sched0[5].vfpinj);
}

BOOST_AUTO_TEST_CASE(SerializeGROUPS)
{
    auto sched = make_schedule(GCONSALE_deck);
    Opm::Schedule sched0;
    auto groups1 = sched[0].groups;
    auto groups2 = sched[3].groups;

    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(sched0);
    }

    BOOST_CHECK( groups1 == sched0[0].groups);
    BOOST_CHECK( groups1 == sched0[1].groups);
    BOOST_CHECK( groups1 == sched0[2].groups);

    BOOST_CHECK( groups2 == sched0[3].groups);
    BOOST_CHECK( groups2 == sched0[4].groups);
    BOOST_CHECK( groups2 == sched0[5].groups);
}

namespace {

/// Serializer whose message buffer can be moved to another serializer, as
/// if sent between processes.
class MessageSerializer : public Opm::Serializer<Opm::Serialization::MemPacker>
{
public:
    explicit MessageSerializer(const bool persistent)
        : Opm::Serializer<Opm::Serialization::MemPacker>(packer_)
    {
        this->setPersistentPointers(persistent);
    }

    const std::vector<char>& buffer() const
    {
        return this->m_buffer;
    }

    void receive(const MessageSerializer& sender)
    {
        this->m_buffer = sender.buffer();
    }

private:
    Opm::Serialization::MemPacker packer_{};
};

struct PartialBase
{
    Opm::Schedule& schedule;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        schedule.serializePartialBase(serializer);
    }
};

struct ReportStep
{
    Opm::Schedule& schedule;
    std::size_t report_step;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        schedule.serializeReportStep(serializer, report_step);
    }
};

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(ReducedState)
{
    auto sched = make_schedule(WTEST_deck);
    const auto& full = sched[4];
    const auto reduced = full.reduced();

    BOOST_CHECK(reduced.start_time() == full.start_time());
    BOOST_CHECK(reduced.end_time() == full.end_time());
    BOOST_CHECK_EQUAL(reduced.sim_step(), full.sim_step());
    BOOST_CHECK(reduced.events() == full.events());
    BOOST_CHECK(reduced.tuning() == full.tuning());
    BOOST_CHECK(reduced.rst_config() == full.rst_config());
    BOOST_CHECK(reduced.oilvap() == full.oilvap());

    BOOST_CHECK_THROW(reduced.wells.size(), std::logic_error);
    BOOST_CHECK_THROW(reduced.wells("BAN"), std::logic_error);
    BOOST_CHECK_THROW(reduced.wells.has("BAN"), std::logic_error);
    BOOST_CHECK_THROW(reduced.groups.size(), std::logic_error);
    BOOST_CHECK_THROW(reduced.vfpprod.size(), std::logic_error);
    BOOST_CHECK_THROW(reduced.wtest_config(), std::logic_error);
    BOOST_CHECK_THROW(reduced.wlist_manager(), std::logic_error);
    BOOST_CHECK_THROW(reduced.udq(), std::logic_error);
    BOOST_CHECK_THROW(reduced.network(), std::logic_error);
    BOOST_CHECK_THROW(reduced.wellgroup_events(), std::logic_error);
    BOOST_CHECK_THROW(reduced.wellcompletion_events(), std::logic_error);
    BOOST_CHECK_THROW(reduced.geo_keywords(), std::logic_error);

    // Copies stay reduced.
    const auto copy = reduced;
    BOOST_CHECK_THROW(copy.wellgroup_events(), std::logic_error);
    BOOST_CHECK_THROW(copy.wells.size(), std::logic_error);
}

BOOST_AUTO_TEST_CASE(PartialScheduleSerialization)
{
    auto sched = make_schedule(WTEST_deck);

    // Unpacking the base into a schedule that holds everything leaves
    // nothing of it in the steps that are not held.
    auto partial = sched;
    {
        MessageSerializer sender(true);
        MessageSerializer receiver(true);
        sender.pack(PartialBase{sched});
        receiver.receive(sender);
        auto message = PartialBase{partial};
        receiver.unpack(message);
    }
    BOOST_CHECK(partial.isPartial());
    for (std::size_t step = 0; step + 1 < partial.size(); ++step) {
        BOOST_CHECK(! partial.hasReportStep(step));
        BOOST_CHECK_THROW(partial[step].wells.size(), std::logic_error);
        BOOST_CHECK_THROW(partial[step].wtest_config(), std::logic_error);
        BOOST_CHECK_THROW(partial[step].wellgroup_events(), std::logic_error);
    }

    // A partial schedule cannot be serialized in full.
    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        BOOST_CHECK_THROW(ser.pack(partial), std::logic_error);
    }

    // Unpacking a full schedule into a partial one makes it full.
    {
        Opm::Serialization::MemPacker packer;
        Opm::Serializer ser(packer);
        ser.pack(sched);
        ser.unpack(partial);
    }
    BOOST_CHECK(! partial.isPartial());
    BOOST_CHECK(partial == sched);
    for (std::size_t step = 0; step < partial.size(); ++step) {
        BOOST_CHECK_EQUAL(partial[step].wells.size(), sched[step].wells.size());
        BOOST_CHECK(partial[step].wtest_config() == sched[step].wtest_config());
        BOOST_CHECK(partial[step].wellgroup_events() == sched[step].wellgroup_events());
    }
}

BOOST_AUTO_TEST_CASE(PartialSchedule)
{
    auto sched = make_schedule(WTEST_deck);
    const auto num_steps = sched.size();
    BOOST_REQUIRE(num_steps > 4);

    MessageSerializer sender(true);
    MessageSerializer receiver(true);

    Opm::Schedule partial;
    sender.pack(PartialBase{sched});
    receiver.receive(sender);
    { auto message = PartialBase{partial}; receiver.unpack(message); }
    BOOST_CHECK_EQUAL(receiver.unresolvedPointers(), std::size_t{0});

    BOOST_CHECK(! sched.isPartial());
    BOOST_CHECK(partial.isPartial());
    BOOST_CHECK_EQUAL(partial.size(), num_steps);
    BOOST_CHECK(partial.back() == sched.back());
    BOOST_CHECK(partial.hasReportStep(num_steps - 1));
    BOOST_CHECK(partial.getUnits() == sched.getUnits());
    BOOST_CHECK(partial.getStartTime() == sched.getStartTime());
    for (std::size_t step = 0; step + 1 < num_steps; ++step) {
        BOOST_CHECK(! partial.hasReportStep(step));
        BOOST_CHECK(partial[step].start_time() == sched[step].start_time());
        BOOST_CHECK(partial[step].events() == sched[step].events());
        BOOST_CHECK(partial[step].rst_config() == sched[step].rst_config());
        BOOST_CHECK_THROW(partial[step].wells.size(), std::logic_error);
        BOOST_CHECK_THROW(partial.getWell("BAN", step), std::logic_error);
    }

    // Send the report steps in order, as the simulator does, keeping only a
    // window of recent steps.
    for (std::size_t step = 0; step < num_steps; ++step) {
        sender.pack(ReportStep{sched, step});
        const auto persistent_size = sender.buffer().size();
        receiver.receive(sender);
        { auto message = ReportStep{partial, 0}; receiver.unpack(message); }
        BOOST_CHECK_EQUAL(receiver.unresolvedPointers(), std::size_t{0});
        BOOST_CHECK(partial.hasReportStep(step));
        BOOST_CHECK(partial[step] == sched[step]);
        BOOST_CHECK(partial.getWell("BAN", step) == sched.getWell("BAN", step));

        MessageSerializer full(false);
        full.pack(ReportStep{sched, step});
        BOOST_CHECK_LT(persistent_size, full.buffer().size());

        partial.dropReportSteps(0, step);
        if (step > 0) {
            BOOST_CHECK(! partial.hasReportStep(step - 1) || (step - 1 == num_steps - 1));
        }
        receiver.prunePersistentPointers();
        sender.prunePersistentPointers();
    }
    BOOST_CHECK(partial.hasReportStep(num_steps - 1));
    BOOST_CHECK(partial.back() == sched.back());

    // Report steps 1 and 2 have the same wells, so sending step 2 after step 1
    // takes only references to them.
    {
        MessageSerializer sender2(true);
        MessageSerializer receiver2(true);
        Opm::Schedule partial2;
        sender2.pack(PartialBase{sched});
        receiver2.receive(sender2);
        { auto message = PartialBase{partial2}; receiver2.unpack(message); }

        sender2.pack(ReportStep{sched, 1});
        const auto size1 = sender2.buffer().size();
        receiver2.receive(sender2);
        { auto message = ReportStep{partial2, 0}; receiver2.unpack(message); }
        sender2.pack(ReportStep{sched, 2});
        const auto size2 = sender2.buffer().size();
        receiver2.receive(sender2);
        { auto message = ReportStep{partial2, 0}; receiver2.unpack(message); }
        BOOST_CHECK_EQUAL(receiver2.unresolvedPointers(), std::size_t{0});
        BOOST_CHECK(partial2[2] == sched[2]);

        MessageSerializer full(false);
        full.pack(ReportStep{sched, 2});
        BOOST_TEST_MESSAGE("Report step 2: " << full.buffer().size()
                           << " bytes in full, " << size1 << " bytes after the base, "
                           << size2 << " bytes after report step 1");
        BOOST_CHECK_LT(size2, size1);
        BOOST_CHECK_LT(5 * size2, full.buffer().size());
    }
}

BOOST_AUTO_TEST_CASE(PartialScheduleUnresolved)
{
    auto sched = make_schedule(WTEST_deck);

    MessageSerializer sender(true);
    MessageSerializer receiver(true);

    Opm::Schedule partial;
    sender.pack(PartialBase{sched});
    receiver.receive(sender);
    { auto message = PartialBase{partial}; receiver.unpack(message); }

    sender.pack(ReportStep{sched, 1});
    receiver.receive(sender);
    { auto message = ReportStep{partial, 0}; receiver.unpack(message); }
    BOOST_CHECK_EQUAL(receiver.unresolvedPointers(), std::size_t{0});

    // A receiver that lost track of the objects sent before cannot resolve
    // the references to them, and must have the report step sent again in
    // full.
    receiver.clearPersistentPointers();
    sender.pack(ReportStep{sched, 2});
    receiver.receive(sender);
    { auto message = ReportStep{partial, 0}; receiver.unpack(message); }
    BOOST_CHECK_GT(receiver.unresolvedPointers(), std::size_t{0});

    sender.clearPersistentPointers();
    sender.pack(ReportStep{sched, 2});
    receiver.receive(sender);
    { auto message = ReportStep{partial, 0}; receiver.unpack(message); }
    BOOST_CHECK_EQUAL(receiver.unresolvedPointers(), std::size_t{0});
    BOOST_CHECK(partial[2] == sched[2]);

    // Objects the receiver dropped are not resolved either.
    partial.dropReportSteps(0, 3);
    receiver.prunePersistentPointers();
    sender.pack(ReportStep{sched, 1});
    receiver.receive(sender);
    { auto message = ReportStep{partial, 0}; receiver.unpack(message); }
    BOOST_CHECK_GT(receiver.unresolvedPointers(), std::size_t{0});
}

namespace {

struct Inner
{
    std::vector<int> values{};
    std::shared_ptr<std::vector<int>> nested{};

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(values);
        serializer(nested);
    }
};

struct Outer
{
    std::shared_ptr<Inner> first{};
    std::shared_ptr<Inner> second{};

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(first);
        serializer(second);
    }
};

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(PersistentPointersChangedInPlace)
{
    MessageSerializer sender(true);
    MessageSerializer receiver(true);

    auto shared = std::make_shared<std::vector<int>>(std::vector<int>{1, 2, 3});
    Outer sent;
    sent.first = std::make_shared<Inner>(Inner{{4, 5}, shared});
    sent.second = sent.first;

    Outer received;
    sender.pack(sent);
    receiver.receive(sender);
    receiver.unpack(received);
    BOOST_REQUIRE(received.first);
    BOOST_CHECK(received.first == received.second);
    BOOST_CHECK(received.first->values == sent.first->values);
    BOOST_CHECK(*received.first->nested == *shared);
    const auto first_size = sender.buffer().size();

    // Unchanged: only references.
    const auto kept = received.first;
    Outer again;
    sender.pack(sent);
    receiver.receive(sender);
    receiver.unpack(again);
    BOOST_CHECK_EQUAL(receiver.unresolvedPointers(), std::size_t{0});
    BOOST_CHECK(again.first == kept);
    BOOST_CHECK_LT(sender.buffer().size(), first_size);

    // A shared object inside an object sent before changes in place: the
    // receiver's copy changes in place too.
    shared->push_back(6);
    sender.pack(sent);
    receiver.receive(sender);
    receiver.unpack(again);
    BOOST_CHECK_EQUAL(receiver.unresolvedPointers(), std::size_t{0});
    BOOST_CHECK(again.first == kept);
    BOOST_CHECK(*kept->nested == *shared);

    // A new object.
    sent.second = std::make_shared<Inner>(Inner{{7}, nullptr});
    sender.pack(sent);
    receiver.receive(sender);
    receiver.unpack(again);
    BOOST_CHECK(again.first == kept);
    BOOST_CHECK(again.second != kept);
    BOOST_CHECK(again.second->values == std::vector<int>{7});
    BOOST_CHECK(!again.second->nested);
}
