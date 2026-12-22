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

#define BOOST_TEST_MODULE GroupTests
#include <boost/test/unit_test.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/InputErrorAction.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>

#include <opm/input/eclipse/EclipseState/Aquifer/NumericalAquifer/NumericalAquifers.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Phase.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableManager.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Schedule/Group/GConSump.hpp>
#include <opm/input/eclipse/Schedule/Group/GConSale.hpp>
#include <opm/input/eclipse/Schedule/Group/Group.hpp>
#include <opm/input/eclipse/Schedule/Group/GroupEconProductionLimits.hpp>
#include <opm/input/eclipse/Schedule/Group/GroupSatelliteInjection.hpp>
#include <opm/input/eclipse/Schedule/Group/GSatProd.hpp>
#include <opm/input/eclipse/Schedule/Group/GuideRateModel.hpp>
#include <opm/input/eclipse/Schedule/Group/GuideRate.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>

#include <opm/input/eclipse/Units/Units.hpp>

#include <opm/common/utility/TimeService.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>

#include <opm/input/eclipse/Parser/Parser.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <stdexcept>

using namespace Opm;

namespace {

Schedule create_schedule(const std::string& deck_string)
{
    const auto deck = Parser{}.parseString(deck_string);

    EclipseGrid grid(10, 10, 10);
    const TableManager table(deck);
    const FieldPropsManager fp(deck, Phases{true, true, true}, grid, table);
    const Runspec runspec(deck);

    return { deck, grid, fp, NumericalAquifers{}, runspec, std::make_shared<Python>() };
}

Schedule create_schedule(const std::string& deck_string, const ParseContext& parseContext)
{
    const auto deck = Parser{}.parseString(deck_string);

    EclipseGrid grid(10, 10, 10);
    const TableManager table(deck);
    const FieldPropsManager fp(deck, Phases{true, true, true}, grid, table);
    const Runspec runspec(deck);
    ErrorGuard errors;

    return { deck, grid, fp, NumericalAquifers{}, runspec, parseContext, errors,
             std::make_shared<Python>() };
}

void check_schedule_throws_with(const std::string& deck_string,
                                const std::string& expected_message)
{
    try {
        create_schedule(deck_string);
        BOOST_ERROR("Schedule creation did not throw, expected: " + expected_message);
    }
    catch (const std::exception& e) {
        const auto msg = std::string { e.what() };
        BOOST_CHECK_MESSAGE(msg.find(expected_message) != std::string::npos,
                            "Exception message \"" << msg
                            << "\" does not contain \"" << expected_message << '"');
    }
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CreateGroup_CorrectNameAndDefaultValues) {
    Opm::Group group("G1" , 1, UnitSystem::newMETRIC());
    BOOST_CHECK_EQUAL( "G1" , group.name() );
}



BOOST_AUTO_TEST_CASE(CreateGroup_SetInjectorProducer_CorrectStatusSet) {
    Opm::Group group1("IGROUP" , 1, UnitSystem::newMETRIC());
    Opm::Group group2("PGROUP" , 2, UnitSystem::newMETRIC());

    group1.setProductionGroup();
    BOOST_CHECK(group1.isProductionGroup());
    BOOST_CHECK(!group1.isInjectionGroup());

    group2.setInjectionGroup();
    BOOST_CHECK(!group2.isProductionGroup());
    BOOST_CHECK(group2.isInjectionGroup());
}








BOOST_AUTO_TEST_CASE(GroupDoesNotHaveWell) {
    Opm::Group group("G1" , 1, UnitSystem::newMETRIC());

    BOOST_CHECK_EQUAL(false , group.hasWell("NO"));
    BOOST_CHECK_EQUAL(0U , group.numWells());
}




BOOST_AUTO_TEST_CASE(createDeckWithGEFAC) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
19 JUN 2007 /
GRID
PORO
1000*0.1  /
PERMX
1000*1 /
PERMY
1000*0.1 /
PERMZ
1000*0.01 /
SCHEDULE
WELSPECS
   'B-37T2' 'PRODUC'  9  9   1*     'OIL' 1*      1*  1*   1*  1*   1*  1*  /
   'B-43A'  'PRODUC'  8  8   1*     'OIL' 1*      1*  1*   1*  1*   1*  1*  /
  /
 COMPDAT
  'B-37T2'  9  9   1   1 'OPEN' 1*   32.948   0.311  3047.839 1*  1*  'X'  22.100 /
  'B-43A'   8  8   2   2 'OPEN' 1*   46.825   0.311  4332.346 1*  1*  'X'  22.123 /
 /
GEFAC
 'PRODUC' 0.85   /
/)";

    auto schedule = create_schedule(input);

    auto group_names = schedule.groupNames("PRODUC");
    BOOST_CHECK_EQUAL(group_names.size(), 1U);
    BOOST_CHECK_EQUAL(group_names[0], "PRODUC");

    const auto& group1 = schedule.getGroup("PRODUC", 0);
    BOOST_CHECK_EQUAL(group1.getGroupEfficiencyFactor(), 0.85);
    BOOST_CHECK(group1.useEfficiencyInNetwork());
}



BOOST_AUTO_TEST_CASE(createDeckWithWGRUPCONandWCONPROD) {

    /* Test deck with well guide rates for group control:
       GRUPCON (well guide rates for group control)
       WCONPROD (conrol data for production wells) with GRUP control mode */
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
19 JUN 2007 /
GRID
PORO
1000*0.1  /
PERMX
1000*1 /
PERMY
1000*0.1 /
PERMZ
1000*0.01 /
SCHEDULE
WELSPECS
 'B-37T2' 'PRODUC'  9  9   1*     'OIL' 1*      1*  1*   1*  1*   1*  1*  /
 'B-43A'  'PRODUC'  8  8   1*     'OIL' 1*      1*  1*   1*  1*   1*  1*  /
/
COMPDAT
 'B-37T2'  9  9   1   1 'OPEN' 1*   32.948   0.311  3047.839 1*  1*  'X'  22.100 /
 'B-43A'   8  8   2   2 'OPEN' 1*   46.825   0.311  4332.346 1*  1*  'X'  22.123 /
/
WGRUPCON
 'B-37T2'  YES 30 OIL /
 'B-43A'   YES 30 OIL /
/
WCONPROD
 'B-37T2'    'OPEN'     'GRUP'  1000  2*   2000.000  2* 1*   0 200000.000  5* /  /
 'B-43A'     'OPEN'     'GRUP'  1200  2*   3000.000  2* 1*   0  0.000      5* /  /
/)";

    auto schedule = create_schedule(input);
    const auto& currentWell = schedule.getWell("B-37T2", 0);
    const Opm::Well::WellProductionProperties& wellProductionProperties = currentWell.getProductionProperties();
    BOOST_CHECK(wellProductionProperties.controlMode == Opm::Well::ProducerCMode::GRUP);

    BOOST_CHECK_EQUAL(currentWell.isAvailableForGroupControl(), true);
    BOOST_CHECK_EQUAL(currentWell.getGuideRate(), 30);
    BOOST_CHECK(currentWell.getGuideRatePhase() == Opm::Well::GuideRateTarget::OIL);
    BOOST_CHECK_EQUAL(currentWell.getGuideRateScalingFactor(), 1.0);
}


BOOST_AUTO_TEST_CASE(GroupCreate) {
    Opm::Group g1("NAME", 1, UnitSystem::newMETRIC());
    Opm::Group g2("NAME", 2, UnitSystem::newMETRIC());

    BOOST_CHECK( g1.addWell("W1") );
    BOOST_CHECK( !g1.addWell("W1") );
    BOOST_CHECK( g1.addWell("W2") );
    BOOST_CHECK( g1.hasWell("W1"));
    BOOST_CHECK( g1.hasWell("W2"));
    BOOST_CHECK( !g1.hasWell("W3"));
    BOOST_CHECK_EQUAL( g1.numWells(), 2U);
    BOOST_CHECK_THROW(g1.delWell("W3"), std::invalid_argument);
    BOOST_CHECK_NO_THROW(g1.delWell("W1"));
    BOOST_CHECK_EQUAL( g1.numWells(), 1U);


    BOOST_CHECK( g2.addGroup("G1") );
    BOOST_CHECK( !g2.addGroup("G1") );
    BOOST_CHECK( g2.addGroup("G2") );

    // The children must be either all wells - or all groups.
    BOOST_CHECK_THROW(g1.addGroup("G1"), std::runtime_error);
    BOOST_CHECK_THROW(g2.addWell("W1"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(createDeckWithGCONPROD) {
    const std::string input = R"(
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
  'G3'  'FIELD' /
/

GCONPROD
  'G1' 'ORAT' 10000 3* 'RATE' 3* 'RATE' 'NONE' 'RATE'/
  'G2' 'RESV' 10000 3* 'CON' /
  'G3' 'ORAT' 10000 3*  1* /
/

TSTEP
  1 /

GCONPROD
  'G1' 'NONE' 4* 'NONE'/
  'G2' 'NONE' 4* 'NONE'/
  'G3' 'NONE' 4* 'NONE'/
/

TSTEP
  1 /

GCONPROD
  'G1' 'NONE' 10000 3* 'RATE'/
  'G2' 'NONE' 10000 3* 'WELL'/
  'G3' 'NONE' 10000 3* 'NONE'/
/

)";

    auto schedule = create_schedule(input);
    SummaryState st(TimeService::now(), 0.0);
    double metric_to_si = 1.0 / (24.0 * 3600.0);  //cubic meters / day
    double oil_rate_si = 10000 * metric_to_si;

    { // step 0
      const auto& group1 = schedule.getGroup("G1", 0);
      const auto& group2 = schedule.getGroup("G2", 0);
      const auto& group3 = schedule.getGroup("G3", 0);

      auto ctrl1 = group1.productionControls(st);
      auto ctrl2 = group2.productionControls(st);
      auto ctrl3 = group3.productionControls(st);

      BOOST_CHECK(ctrl1.group_limit_action.allRates == Group::ExceedAction::RATE);
      BOOST_CHECK(ctrl1.group_limit_action.water == Group::ExceedAction::RATE);
      BOOST_CHECK(ctrl1.group_limit_action.gas == Group::ExceedAction::NONE);
      BOOST_CHECK(ctrl1.group_limit_action.liquid == Group::ExceedAction::RATE);
      BOOST_CHECK(ctrl2.group_limit_action.allRates == Group::ExceedAction::CON);
      BOOST_CHECK(ctrl3.group_limit_action.allRates == Group::ExceedAction::NONE);
      BOOST_CHECK(ctrl1.oil_target == oil_rate_si);
      BOOST_CHECK(ctrl2.oil_target == oil_rate_si);
      BOOST_CHECK(ctrl3.oil_target == oil_rate_si);
      BOOST_CHECK(group1.has_control(Group::ProductionCMode::ORAT));
      BOOST_CHECK(group2.has_control(Group::ProductionCMode::ORAT));
      BOOST_CHECK(group3.has_control(Group::ProductionCMode::ORAT));
    }

    { // step 1
      const auto& group1 = schedule.getGroup("G1", 1);
      const auto& group2 = schedule.getGroup("G2", 1);
      const auto& group3 = schedule.getGroup("G3", 1);

      auto ctrl1 = group1.productionControls(st);
      auto ctrl2 = group2.productionControls(st);
      auto ctrl3 = group3.productionControls(st);

      BOOST_CHECK(ctrl1.group_limit_action.allRates == Group::ExceedAction::NONE);
      BOOST_CHECK(ctrl2.group_limit_action.allRates == Group::ExceedAction::NONE);
      BOOST_CHECK(ctrl3.group_limit_action.allRates == Group::ExceedAction::NONE);
      BOOST_CHECK(ctrl1.oil_target == 0);
      BOOST_CHECK(ctrl2.oil_target == 0);
      BOOST_CHECK(ctrl3.oil_target == 0);
      BOOST_CHECK(!group1.has_control(Group::ProductionCMode::ORAT));
      BOOST_CHECK(!group2.has_control(Group::ProductionCMode::ORAT));
      BOOST_CHECK(!group3.has_control(Group::ProductionCMode::ORAT));
    }

    { // step 2
      const auto& group1 = schedule.getGroup("G1", 2);
      const auto& group2 = schedule.getGroup("G2", 2);
      const auto& group3 = schedule.getGroup("G3", 2);

      auto ctrl1 = group1.productionControls(st);
      auto ctrl2 = group2.productionControls(st);
      auto ctrl3 = group3.productionControls(st);

      BOOST_CHECK(ctrl1.group_limit_action.allRates == Group::ExceedAction::RATE);
      BOOST_CHECK(ctrl2.group_limit_action.allRates == Group::ExceedAction::WELL);
      BOOST_CHECK(ctrl3.group_limit_action.allRates == Group::ExceedAction::NONE);

      BOOST_CHECK(ctrl1.oil_target == oil_rate_si);
      BOOST_CHECK(ctrl2.oil_target == oil_rate_si);
      BOOST_CHECK(ctrl3.oil_target == oil_rate_si);
      BOOST_CHECK(group1.has_control(Group::ProductionCMode::ORAT));
      BOOST_CHECK(group2.has_control(Group::ProductionCMode::ORAT));
      BOOST_CHECK(!group3.has_control(Group::ProductionCMode::ORAT));
    }
}

BOOST_AUTO_TEST_CASE(GCONPROD_Inactive_Phase) {
    // Gas-water run: an oil rate limit is ignored, a liquid rate limit
    // (water only) is kept, and an oil rate control mode is rejected.
    // FIELD units, where the dimension of a defaulted item differs from
    // that of a given one.
    const auto deck = [](const std::string& oil_limit)
    {
        return R"(
GAS
WATER
FIELD

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GCONPROD
  'G1' 'GRAT' )" + oil_limit + R"( 1* 3000 500 'RATE' /
/
)";
    };

    const auto schedule = create_schedule(deck("1000"));
    const SummaryState st(TimeService::now(), 0.0);
    const auto& group = schedule.getGroup("G1", 0);
    const auto ctrl = group.productionControls(st);

    BOOST_CHECK(!group.has_control(Group::ProductionCMode::ORAT));
    BOOST_CHECK(group.has_control(Group::ProductionCMode::GRAT));
    BOOST_CHECK(group.has_control(Group::ProductionCMode::LRAT));
    BOOST_CHECK(ctrl.cmode == Group::ProductionCMode::GRAT);

    // The ignored limit is what a defaulted item gives: no value, so that
    // it is not written as a limit to the restart file, and the same group
    // properties, so that it does not count as an update of the group.
    BOOST_CHECK(!group.productionProperties().oil_target.is_defined());

    const auto defaulted = create_schedule(deck("1*"));
    BOOST_CHECK(group.productionProperties() ==
                defaulted.getGroup("G1", 0).productionProperties());

    const std::string orat_control = R"(
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GCONPROD
  'G1' 'ORAT' 1000 /
/
)";

    check_schedule_throws_with(orat_control,
        "Control mode ORAT is not possible for group G1, because the oil phase is inactive");
}

BOOST_AUTO_TEST_CASE(TESTGuideRateModel) {
    Opm::GuideRateModel grc_default;
    BOOST_CHECK_THROW(Opm::GuideRateModel(0.0,GuideRateModel::Target::OIL, -5,0,0,0,0,0,true,1,true), std::invalid_argument);
    BOOST_CHECK_THROW(grc_default.eval("WELLA", 1,0.50,0.50), std::invalid_argument);

    Opm::GuideRateModel grc_delay(10, GuideRateModel::Target::OIL, 1,1,0,0,0,0,true,1,true);
    BOOST_CHECK_NO_THROW(grc_delay.eval("WELLA", 1.0, 0.5, 0.5));
}

BOOST_AUTO_TEST_CASE(TESTGuideRateLINCOM) {
    const std::string input = R"(
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
/

GCONPROD
  'G1' 'ORAT' 10000 3* 'CON' /
  'G2' 'RESV' 10000 3* 'CON' /
/

GUIDERAT
  1*  'COMB'  1.0 1.0 /

LINCOM
  1  2  'FUWCT' /)";

    // LINCOM, which the 'COMB' guide rate target mode needs, is not supported
    check_schedule_throws_with(input, "The LINCOM keyword is not supported");
}

BOOST_AUTO_TEST_CASE(TESTGuideRate) {
    const std::string input = R"(
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
/

GCONPROD
  'G1' 'ORAT' 10000 3* 'CON' /
  'G2' 'RESV' 10000 3* 'CON' /
/

GUIDERAT
  1*  'OIL'  1.0 1.0 /

LINCOM
  1  2  'FUWCT' /

TSTEP
  1 1 1 1 1 1 1 1 1 1 1 /)";

    auto schedule = create_schedule(input);
    GuideRate gr(schedule);
}

BOOST_AUTO_TEST_CASE(TESTGSatProd) {
    const std::string input = R"(
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
/

GCONPROD
  'G1' 'ORAT' 10000 /
/

GSATPROD
   'G2' 1000 /
/

TSTEP
  1 /)";

    constexpr auto sm3d = unit::cubic(unit::meter) / unit::day;

    const auto schedule = create_schedule(input);
    const auto st = SummaryState { TimeService::now(), 0.0 };

    const auto& gsatprod = schedule[0].satelliteProduction;

    BOOST_CHECK_EQUAL(gsatprod.size(), std::size_t{1});
    BOOST_CHECK_MESSAGE(!gsatprod.has("G1"), R"(GSATPROD must NOT have values for group "G1" at time zero)");
    BOOST_CHECK_MESSAGE(gsatprod.has("G2"), R"(GSATPROD must have values for group "G2" at time zero)");

    const auto group_rates = gsatprod("G2").getRates(st);
    BOOST_CHECK_CLOSE(group_rates[GSatProd::Rate::Oil], 1000*sm3d, 1.0e-8);
    BOOST_CHECK_CLOSE(group_rates[GSatProd::Rate::Water], 0.0, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(GSatProd_NewGroup)
{
    const auto sched = create_schedule(R"(
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE
GRUPTREE
  G1 FIELD /
/

GCONPROD
  'G1' 'ORAT' 10000 /
/

GSATPROD
  'G2' 1000 500 10E3 /
/

TSTEP
  1 /
END
)");

    BOOST_CHECK_MESSAGE(sched[0].groups.has("G2"), R"(Group "G2" must exist)");

    const auto& gsatprod = sched[0].satelliteProduction;
    const auto st = SummaryState { TimeService::now(), 0.0 };

    BOOST_CHECK_EQUAL(gsatprod.size(), std::size_t{1});
    BOOST_CHECK_MESSAGE(!gsatprod.has("G1"), R"(Group "G1" must NOT have satellite production)");
    BOOST_CHECK_MESSAGE(gsatprod.has("G2"), R"(Group "G2" must have satellite production)");

    const auto gsrate = gsatprod("G2").getRates(st);

    constexpr auto sm3d = unit::cubic(unit::meter)/unit::day;

    BOOST_CHECK_CLOSE(gsrate[GSatProd::Rate::Oil], 1000*sm3d, 1.0e-8);
    BOOST_CHECK_CLOSE(gsrate[GSatProd::Rate::Water], 500*sm3d, 1.0e-8);
    BOOST_CHECK_CLOSE(gsrate[GSatProd::Rate::Gas], 10.0e3*sm3d, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(GSatProd_Status)
{
    const auto sched = create_schedule(R"(
START             -- 0
22 AUG 2025 /
SCHEDULE
GRUPTREE
  G1 FIELD /
/

TSTEP
  1 /

GSATPROD
  'G1' 1000 500 10E3 /
/

TSTEP
  1 /
END
)");

    // T = 0
    BOOST_CHECK_MESSAGE(! sched[0].groups("G1").hasSatelliteProduction(),
                        R"(Group "G1" must NOT have satellite production at time 0)");

    BOOST_CHECK_MESSAGE(! sched[0].groups("G1").hasSatelliteInjection(),
                        R"(Group "G1" must NOT have satellite injection at time 0)");

    // T = 1
    BOOST_CHECK_MESSAGE(sched[1].groups("G1").hasSatelliteProduction(),
                        R"(Group "G1" must have satellite production at time 1)");

    BOOST_CHECK_MESSAGE(! sched[1].groups("G1").hasSatelliteInjection(),
                        R"(Group "G1" must NOT have satellite injection at time 1)");
}

BOOST_AUTO_TEST_CASE(GSatProd_Leaf_Group_In_Hierarchy)
{
    const auto sched = create_schedule(R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  PLAT FIELD /
  PROD PLAT /
  SAT  PLAT /
/

WELSPECS
  'P1' 'PROD' 1 1 1* 'OIL' /
/

GSATPROD
  'SAT' 1000 500 10E3 /
/

TSTEP
  1 /
END
)");

    BOOST_CHECK_MESSAGE(sched[0].groups("SAT").hasSatelliteProduction(),
                        R"(Group "SAT" must have satellite production)");
    BOOST_CHECK_EQUAL(sched[0].groups("SAT").parent(), "PLAT");
}

BOOST_AUTO_TEST_CASE(GSatProd_Reject_Group_With_Child_Groups)
{
    const auto input = std::string { R"(
START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  PLAT FIELD /
  G1   PLAT /
/

GSATPROD
  'PLAT' 1000 500 10E3 /
/

TSTEP
  1 /
END
)" };

    check_schedule_throws_with(input, "GSATPROD cannot be applied to group PLAT since it has child groups");
}

BOOST_AUTO_TEST_CASE(GSatProd_Reject_Group_With_Wells)
{
    const auto input = std::string { R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  G1 FIELD /
/

WELSPECS
  'P1' 'G1' 1 1 1* 'OIL' /
/

GSATPROD
  'G1' 1000 500 10E3 /
/

TSTEP
  1 /
END
)" };

    check_schedule_throws_with(input, "GSATPROD cannot be applied to group G1 since it has wells");
}

BOOST_AUTO_TEST_CASE(GSatProd_Reject_Pattern_Matching_Non_Leaf_Group)
{
    const auto input = std::string { R"(
START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  SAT1 FIELD /
  SAT2 FIELD /
  SUB  SAT2 /
/

GSATPROD
  'SAT*' 1000 500 10E3 /
/

TSTEP
  1 /
END
)" };

    check_schedule_throws_with(input, "GSATPROD cannot be applied to group SAT2 since it has child groups");
}

BOOST_AUTO_TEST_CASE(GSatProd_Reject_Child_Group_Of_Satellite)
{
    const auto input = std::string { R"(
START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  SAT FIELD /
/

GSATPROD
  'SAT' 1000 500 10E3 /
/

GRUPTREE
  G1 SAT /
/

TSTEP
  1 /
END
)" };

    check_schedule_throws_with(input, "Group G1 cannot be a child of satellite group SAT");
}

BOOST_AUTO_TEST_CASE(GSatProd_Reject_Well_In_Satellite)
{
    const auto input = std::string { R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  SAT FIELD /
/

GSATPROD
  'SAT' 1000 500 10E3 /
/

WELSPECS
  'P1' 'SAT' 1 1 1* 'OIL' /
/

TSTEP
  1 /
END
)" };

    check_schedule_throws_with(input, "Cannot parent well P1 to satellite group SAT");
}

BOOST_AUTO_TEST_CASE(GSatInje_Reject_Group_With_Child_Groups)
{
    const auto input = std::string { R"(
START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  PLAT FIELD /
  G1   PLAT /
/

GSATINJE
  'PLAT' WATER 1234.56 /
/

TSTEP
  1 /
END
)" };

    check_schedule_throws_with(input, "GSATINJE cannot be applied to group PLAT since it has child groups");
}

BOOST_AUTO_TEST_CASE(GSatInje_Reject_Group_With_Wells)
{
    const auto input = std::string { R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
20 OCT 2026 /
SCHEDULE
GRUPTREE
  G1 FIELD /
/

WELSPECS
  'I1' 'G1' 1 1 1* 'WATER' /
/

GSATINJE
  'G1' WATER 1234.56 /
/

TSTEP
  1 /
END
)" };

    check_schedule_throws_with(input, "GSATINJE cannot be applied to group G1 since it has wells");
}

BOOST_AUTO_TEST_CASE(Satellite_Injection)
{
    const auto sched = create_schedule(R"(
START             -- 0
27 AUG 2025 /
SCHEDULE

GRUPTREE
  'G1' 'FIELD' /
/

GSATINJE
  'G1' GAS   1*      78910.11 1.21314 /
  'G1' WATER 1234.56 789.1011 /
/

TSTEP
  1
/
END
)");

    constexpr auto sm3d = unit::cubic(unit::meter)/unit::day;
    constexpr auto rm3d = unit::cubic(unit::meter)/unit::day;
    constexpr auto kJm = prefix::kilo*unit::joule/unit::meter;

    BOOST_REQUIRE_MESSAGE(sched[0].satelliteInjection.has("G1"),
                          R"(Satellite injection rates must be defined for "G1" at time zero)");

    BOOST_CHECK_MESSAGE(! sched[0].satelliteInjection.has("No-Such-Group"),
                        R"(Satellite injection rates must NOT be defined for "No-Such-Group" at time zero)");

    const auto& i = sched[0].satelliteInjection("G1");

    BOOST_CHECK_EQUAL(i.name(), "G1");

    {
        const auto wix = i.rateIndex(Phase::WATER);
        BOOST_REQUIRE_MESSAGE(wix.has_value(),
                              R"(Group "G1" must have satellite injection rates defined for the WATER phase)");

        const auto& rate = i[*wix];

        const auto& qs = rate.surface();
        BOOST_REQUIRE_MESSAGE(qs.has_value(),
                              R"(Group "G1" must have surface condition satellite injection rates defined for the WATER phase)");
        BOOST_CHECK_CLOSE(*qs, 1234.56*sm3d, 1.0e-8);

        const auto& qr = rate.reservoir();
        BOOST_REQUIRE_MESSAGE(qr.has_value(),
                              R"(Group "G1" must have reservoir condition satellite injection rates defined for the WATER phase)");
        BOOST_CHECK_CLOSE(*qr, 789.1011*rm3d, 1.0e-8);

        BOOST_CHECK_MESSAGE(! rate.calorific().has_value(),
                            R"(Group "G1" must NOT have satellite injection mean calorific value defined for the WATER phase)");
    }

    {
        const auto gix = i.rateIndex(Phase::GAS);
        BOOST_REQUIRE_MESSAGE(gix.has_value(),
                              R"(Group "G1" must have satellite injection rates defined for the GAS phase)");

        const auto& rate = i[*gix];

        BOOST_REQUIRE_MESSAGE(! rate.surface().has_value(),
                              R"(Group "G1" must NOT have surface condition satellite injection rates defined for the GAS phase)");

        const auto& qr = rate.reservoir();
        BOOST_REQUIRE_MESSAGE(qr.has_value(),
                              R"(Group "G1" must have reservoir condition satellite injection rates defined for the GAS phase)");
        BOOST_CHECK_CLOSE(*qr, 78910.11*rm3d, 1.0e-8);

        const auto& c = rate.calorific();
        BOOST_REQUIRE_MESSAGE(c.has_value(),
                              R"(Group "G1" must have satellite injection mean calorific value defined for the GAS phase)");
        BOOST_CHECK_CLOSE(*c, 1.21314*kJm, 1.0e-8);
    }

    BOOST_CHECK_MESSAGE(! i.rateIndex(Phase::OIL).has_value(),
                        R"(Group "G1" must NOT have satellite injection rates defined for the OIL phase)");
}

BOOST_AUTO_TEST_CASE(Satellite_Injection_Field_Units)
{
    const auto sched = create_schedule(R"(
START             -- 0
27 AUG 2025 /
FIELD

SCHEDULE

GRUPTREE
  'G1' 'FIELD' /
/

GSATINJE
  'G1' GAS   12345.6 78910.11 1.21314 /
  'G1' WATER 1234.56 789.1011 /
/

TSTEP
  1
/
END
)");

    constexpr auto mscfd = 1000*unit::cubic(unit::feet)/unit::day;
    constexpr auto stbd = unit::stb/unit::day;
    constexpr auto rbd = unit::stb/unit::day;
    constexpr auto btu_mscf = unit::btu/(1000*unit::cubic(unit::feet));

    BOOST_REQUIRE_MESSAGE(sched[0].satelliteInjection.has("G1"),
                          R"(Satellite injection rates must be defined for "G1" at time zero)");

    BOOST_CHECK_MESSAGE(! sched[0].satelliteInjection.has("No-Such-Group"),
                        R"(Satellite injection rates must NOT be defined for "No-Such-Group" at time zero)");

    const auto& i = sched[0].satelliteInjection("G1");

    BOOST_CHECK_EQUAL(i.name(), "G1");

    {
        const auto wix = i.rateIndex(Phase::WATER);
        BOOST_REQUIRE_MESSAGE(wix.has_value(),
                              R"(Group "G1" must have satellite injection rates defined for the WATER phase)");

        const auto& rate = i[*wix];

        const auto& qs = rate.surface();
        BOOST_REQUIRE_MESSAGE(qs.has_value(),
                              R"(Group "G1" must have surface condition satellite injection rates defined for the WATER phase)");
        BOOST_CHECK_CLOSE(*qs, 1234.56*stbd, 1.0e-8);

        const auto& qr = rate.reservoir();
        BOOST_REQUIRE_MESSAGE(qr.has_value(),
                              R"(Group "G1" must have reservoir condition satellite injection rates defined for the WATER phase)");
        BOOST_CHECK_CLOSE(*qr, 789.1011*rbd, 1.0e-8);

        BOOST_CHECK_MESSAGE(! rate.calorific().has_value(),
                            R"(Group "G1" must NOT have satellite injection mean calorific value defined for the WATER phase)");
    }

    {
        const auto gix = i.rateIndex(Phase::GAS);
        BOOST_REQUIRE_MESSAGE(gix.has_value(),
                              R"(Group "G1" must have satellite injection rates defined for the GAS phase)");

        const auto& rate = i[*gix];

        const auto qs = rate.surface();
        BOOST_REQUIRE_MESSAGE(qs.has_value(),
                              R"(Group "G1" must have surface condition satellite injection rates defined for the GAS phase)");
        BOOST_CHECK_CLOSE(*qs, 12345.6*mscfd, 1.0e-8);

        const auto& qr = rate.reservoir();
        BOOST_REQUIRE_MESSAGE(qr.has_value(),
                              R"(Group "G1" must have reservoir condition satellite injection rates defined for the GAS phase)");
        BOOST_CHECK_CLOSE(*qr, 78910.11*rbd, 1.0e-8);

        const auto& c = rate.calorific();
        BOOST_REQUIRE_MESSAGE(c.has_value(),
                              R"(Group "G1" must have satellite injection mean calorific value defined for the GAS phase)");
        BOOST_CHECK_CLOSE(*c, 1.21314*btu_mscf, 1.0e-8);
    }

    BOOST_CHECK_MESSAGE(! i.rateIndex(Phase::OIL).has_value(),
                        R"(Group "G1" must NOT have satellite injection rates defined for the OIL phase)");
}

BOOST_AUTO_TEST_CASE(Satellite_Injection_NewGroup)
{
    const auto sched = create_schedule(R"(
START             -- 0
27 AUG 2025 /
SCHEDULE

GSATINJE
  'G1' GAS   1*      78910.11 1.21314 /
  'G1' WATER 1234.56 789.1011 /
/

TSTEP
  1
/
END
)");

    BOOST_CHECK_MESSAGE(sched[0].groups.has("G1"), R"(Group "G1" must exist)");

    constexpr auto sm3d = unit::cubic(unit::meter)/unit::day;
    constexpr auto rm3d = unit::cubic(unit::meter)/unit::day;
    constexpr auto kJm = prefix::kilo*unit::joule/unit::meter;

    BOOST_REQUIRE_MESSAGE(sched[0].satelliteInjection.has("G1"),
                          R"(Satellite injection rates must be defined for "G1" at time zero)");

    BOOST_CHECK_MESSAGE(! sched[0].satelliteInjection.has("No-Such-Group"),
                        R"(Satellite injection rates must NOT be defined for "No-Such-Group" at time zero)");

    const auto& i = sched[0].satelliteInjection("G1");

    BOOST_CHECK_EQUAL(i.name(), "G1");

    {
        const auto wix = i.rateIndex(Phase::WATER);
        BOOST_REQUIRE_MESSAGE(wix.has_value(),
                              R"(Group "G1" must have satellite injection rates defined for the WATER phase)");

        const auto& rate = i[*wix];

        const auto& qs = rate.surface();
        BOOST_REQUIRE_MESSAGE(qs.has_value(),
                              R"(Group "G1" must have surface condition satellite injection rates defined for the WATER phase)");
        BOOST_CHECK_CLOSE(*qs, 1234.56*sm3d, 1.0e-8);

        const auto& qr = rate.reservoir();
        BOOST_REQUIRE_MESSAGE(qr.has_value(),
                              R"(Group "G1" must have reservoir condition satellite injection rates defined for the WATER phase)");
        BOOST_CHECK_CLOSE(*qr, 789.1011*rm3d, 1.0e-8);

        BOOST_CHECK_MESSAGE(! rate.calorific().has_value(),
                            R"(Group "G1" must NOT have satellite injection mean calorific value defined for the WATER phase)");
    }

    {
        const auto gix = i.rateIndex(Phase::GAS);
        BOOST_REQUIRE_MESSAGE(gix.has_value(),
                              R"(Group "G1" must have satellite injection rates defined for the GAS phase)");

        const auto& rate = i[*gix];

        BOOST_REQUIRE_MESSAGE(! rate.surface().has_value(),
                              R"(Group "G1" must NOT have surface condition satellite injection rates defined for the GAS phase)");

        const auto& qr = rate.reservoir();
        BOOST_REQUIRE_MESSAGE(qr.has_value(),
                              R"(Group "G1" must have reservoir condition satellite injection rates defined for the GAS phase)");
        BOOST_CHECK_CLOSE(*qr, 78910.11*rm3d, 1.0e-8);

        const auto& c = rate.calorific();
        BOOST_REQUIRE_MESSAGE(c.has_value(),
                              R"(Group "G1" must have satellite injection mean calorific value defined for the GAS phase)");
        BOOST_CHECK_CLOSE(*c, 1.21314*kJm, 1.0e-8);
    }

    BOOST_CHECK_MESSAGE(! i.rateIndex(Phase::OIL).has_value(),
                        R"(Group "G1" must NOT have satellite injection rates defined for the OIL phase)");
}

BOOST_AUTO_TEST_CASE(Satellite_Injection_Status)
{
    const auto sched = create_schedule(R"(
START             -- 0
22 AUG 2025 /
SCHEDULE
GRUPTREE
  G1 FIELD /
/

TSTEP
  1 /

GSATINJE
  'G1' WATER 123 1* 7.89 /
/

TSTEP
  1 /
END
)");

    // T = 0
    BOOST_CHECK_MESSAGE(! sched[0].groups("G1").hasSatelliteInjection(),
                        R"(Group "G1" must NOT have satellite injection rates at time 0)");

    BOOST_CHECK_MESSAGE(! sched[0].groups("G1").hasSatelliteProduction(),
                        R"(Group "G1" must NOT have satellite production rates at time 0)");

    // T = 1
    BOOST_CHECK_MESSAGE(sched[1].groups("G1").hasSatelliteInjection(),
                        R"(Group "G1" must have satellite injection rates at time 1)");

    BOOST_CHECK_MESSAGE(! sched[1].groups("G1").hasSatelliteProduction(),
                        R"(Group "G1" must NOT have satellite production rates at time 1)");
}

BOOST_AUTO_TEST_CASE(TESTGCONSALE) {
    const std::string input = R"(
START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
/

GECON
 'G1'  1*  200000.0  /
 'G2'  100000.0 1* 0.5 3* 'YES'  /
/

GCONSALE
  'G1' 50000 55000 45000 WELL /
/

GCONSUMP
  'G1' 20 50 'a_node' /
  'G2' 30 60 /
/)";

    auto schedule = create_schedule(input);
    double metric_to_si = 1.0 / (24.0 * 3600.0);  //cubic meters / day
    SummaryState st(TimeService::now(), 0.0);

    {
        const auto& gconsale = schedule[0].gconsale.get();
        BOOST_CHECK_EQUAL(gconsale.size(), 1U);
        BOOST_CHECK(gconsale.has("G1"));
        BOOST_CHECK(!gconsale.has("G2"));
        const GConSale::GCONSALEGroup& group = gconsale.get("G1");
        BOOST_CHECK_EQUAL(group.sales_target.get<double>(),   50000);
        BOOST_CHECK_EQUAL(group.max_sales_rate.get<double>(), 55000);
        BOOST_CHECK_EQUAL(group.min_sales_rate.get<double>(), 45000);
        BOOST_CHECK_EQUAL(group.sales_target.getSI(),   50000 * metric_to_si);
        BOOST_CHECK_EQUAL(group.max_sales_rate.getSI(), 55000 * metric_to_si);
        BOOST_CHECK_EQUAL(group.min_sales_rate.getSI(), 45000 * metric_to_si);
        BOOST_CHECK(group.max_proc == GConSale::MaxProcedure::WELL);
    }
    {
        const auto& gecon = schedule[0].gecon.get();
        BOOST_CHECK_EQUAL(gecon.size(), 2U);
        BOOST_CHECK(gecon.has_group("G1"));
        BOOST_CHECK(gecon.has_group("G2"));
        {
            const GroupEconProductionLimits::GEconGroupProp group = gecon.get_group_prop(st, "G1");
            BOOST_CHECK(group.minOilRate().has_value() == false);
            BOOST_CHECK(group.minGasRate().has_value() == true);
            if (group.minGasRate()) {
                BOOST_CHECK_EQUAL(group.minGasRate().value(), 200000.0 * metric_to_si);
            }
            BOOST_CHECK(group.maxWaterCut().has_value() == false);
            BOOST_CHECK(group.maxGasOilRatio().has_value() == false);
            BOOST_CHECK(group.maxWaterGasRatio().has_value() == false);
            BOOST_CHECK(group.workover() == GroupEconProductionLimits::EconWorkover::NONE);
            BOOST_CHECK(group.endRun() == false);
            BOOST_CHECK_EQUAL(group.maxOpenWells(), 0);
        }
        {
            const GroupEconProductionLimits::GEconGroupProp group = gecon.get_group_prop(st, "G2");
            BOOST_CHECK(group.minOilRate().has_value() == true);
            if (group.minOilRate()) {
                BOOST_CHECK_EQUAL(group.minOilRate().value(), 100000.0 * metric_to_si);
            }
            BOOST_CHECK(group.minGasRate().has_value() == false);
            BOOST_CHECK(group.maxWaterCut().has_value() == true);
            if (group.maxWaterCut()) {
                BOOST_CHECK_EQUAL(group.maxWaterCut().value(), 0.5);
            }
            BOOST_CHECK(group.maxGasOilRatio().has_value() == false);
            BOOST_CHECK(group.maxWaterGasRatio().has_value() == false);
            BOOST_CHECK(group.workover() == GroupEconProductionLimits::EconWorkover::NONE);
            BOOST_CHECK(group.endRun() == true);
            BOOST_CHECK_EQUAL(group.maxOpenWells(), 0);
        }
    }
    const auto& gconsump = schedule[0].gconsump.get();
    BOOST_CHECK_EQUAL(gconsump.size(), 2U);
    BOOST_CHECK(gconsump.has("G1"));
    BOOST_CHECK(gconsump.has("G2"));
    const GConSump::GCONSUMPGroup group1 = gconsump.get("G1");
    BOOST_CHECK_EQUAL(group1.consumption_rate.get<double>(), 20);
    BOOST_CHECK_EQUAL(group1.import_rate.get<double>(), 50);
    BOOST_CHECK_EQUAL(group1.consumption_rate.getSI(), 20 * metric_to_si);
    BOOST_CHECK_EQUAL(group1.import_rate.getSI(), 50 * metric_to_si);
    BOOST_CHECK( group1.network_node == "a_node" );

    const GConSump::GCONSUMPGroup group2 = gconsump.get("G2");
    BOOST_CHECK_EQUAL( group2.network_node.size(), 0U );



}

BOOST_AUTO_TEST_CASE(GECON_FIELD_UNITS) {
    const std::string input = R"(
START             -- 0
31 AUG 1993 /
FIELD
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GECON
 'G1'  2*  0.7  5.0  0.1  /
/)";

    auto schedule = create_schedule(input);
    SummaryState st(TimeService::now(), 0.0);

    const double gor_to_si = 178.1076066790352;     // MSCF/STB -> SM3/SM3
    const double wgr_to_si = 5.614583333333335e-03; // STB/MSCF -> SM3/SM3

    const auto& gecon = schedule[0].gecon.get();
    const GroupEconProductionLimits::GEconGroupProp group = gecon.get_group_prop(st, "G1");
    BOOST_CHECK(group.maxWaterCut().has_value());
    BOOST_CHECK_CLOSE(group.maxWaterCut().value(), 0.7, 1.0e-10);
    BOOST_CHECK(group.maxGasOilRatio().has_value());
    BOOST_CHECK_CLOSE(group.maxGasOilRatio().value(), 5.0 * gor_to_si, 1.0e-10);
    BOOST_CHECK(group.maxWaterGasRatio().has_value());
    BOOST_CHECK_CLOSE(group.maxWaterGasRatio().value(), 0.1 * wgr_to_si, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(GCONINJE_MULTIPLE_PHASES) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
/

GCONINJE
  'G1'   'WATER'   1*  1000      /
  'G1'   'GAS'     1*  1*   2000 /
  'G2'   'WATER'   1*  1000      /
/

TSTEP
  10 /

GCONINJE
  'G2'   'WATER'   1*  1000  /
  'G2'   'GAS'     1*  1*   2000  2*   'NO' /
  'G1'   'GAS'     1*  1000      /
/)";

    auto schedule = create_schedule(input);
    SummaryState st(TimeService::now(), 0.0);
    // Step 0
    {
        const auto& g1 = schedule.getGroup("G1", 0);
        BOOST_CHECK(  g1.hasInjectionControl(Phase::WATER));
        BOOST_CHECK(  g1.hasInjectionControl(Phase::GAS));
        BOOST_CHECK( !g1.hasInjectionControl(Phase::OIL));

        BOOST_CHECK(  g1.injectionGroupControlAvailable(Phase::WATER) );
        BOOST_CHECK(  g1.injectionGroupControlAvailable(Phase::GAS) );
        BOOST_CHECK(  g1.productionGroupControlAvailable() );

        g1.injectionControls(Phase::WATER, st);
        g1.injectionControls(Phase::GAS, st);
        BOOST_CHECK_THROW(g1.injectionControls(Phase::OIL, st), std::out_of_range);

        BOOST_CHECK(Phase::GAS == g1.topup_phase().value());
    }
    {
        const auto& g2 = schedule.getGroup("G2", 0);
        BOOST_CHECK( !g2.topup_phase().has_value());
        BOOST_CHECK(  g2.injectionGroupControlAvailable(Phase::WATER) );
    }
    // Step 1
    {
        const auto& g2 = schedule.getGroup("G2", 1);
        BOOST_CHECK(  g2.hasInjectionControl(Phase::WATER));
        BOOST_CHECK(  g2.hasInjectionControl(Phase::GAS));
        BOOST_CHECK( !g2.hasInjectionControl(Phase::OIL));
        BOOST_CHECK( !g2.injectionGroupControlAvailable(Phase::GAS) );

        g2.injectionControls(Phase::WATER, st);
        g2.injectionControls(Phase::GAS, st);
        BOOST_CHECK_THROW(g2.injectionControls(Phase::OIL, st), std::out_of_range);

        BOOST_CHECK(g2.topup_phase().has_value());
        BOOST_CHECK(Phase::GAS == g2.topup_phase().value());
    }
    {
        const auto& g1 = schedule.getGroup("G1", 1);
        BOOST_CHECK(!g1.topup_phase().has_value());
    }
}

BOOST_AUTO_TEST_CASE(GCONINJE_RESV_SETS_TOPUP_PHASE) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GCONINJE
  'G1'   'GAS'     'RESV' 1* 1000 /
/)";

    auto schedule = create_schedule(input);
    const auto& g1 = schedule.getGroup("G1", 0);
    BOOST_CHECK(g1.topup_phase().has_value());
    BOOST_CHECK(g1.topup_phase().value() == Phase::GAS);
}

BOOST_AUTO_TEST_CASE(GCONINJE_VREP_SETS_TOPUP_PHASE) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GCONINJE
  'G1'   'WATER'   'VREP' 3* 1.0 /
/)";

    auto schedule = create_schedule(input);
    const auto& g1 = schedule.getGroup("G1", 0);
    BOOST_CHECK(g1.topup_phase().has_value());
    BOOST_CHECK(g1.topup_phase().value() == Phase::WATER);
}

BOOST_AUTO_TEST_CASE(GCONINJE_REIN_DOES_NOT_SET_TOPUP_PHASE) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GCONINJE
  'G1'   'GAS'     'REIN' 2* 0.8 /
/)";

    auto schedule = create_schedule(input);
    const auto& g1 = schedule.getGroup("G1", 0);
    BOOST_CHECK(!g1.topup_phase().has_value());
}

BOOST_AUTO_TEST_CASE(GCONSALE_PRESERVES_EXISTING_GCONINJE_GAS_CONTROL) {
    // Regression: GCONSALE on a group must not clobber a pre-existing GCONINJE GAS
    // injection control. GCONINJE GAS REIN + GCONSALE on the same group is a valid
    // combination: GCONINJE supplies the reinjection control and its surface-rate cap
    // (item 4) and reinjection fraction (item 6); GCONSALE supplies the sales target.
    // handleGCONSALE must only ensure a GAS injection control exists, not overwrite an
    // existing one with a default (cmode=NONE, surface_max_rate=0, fraction=0).
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GCONINJE
  'G1'   'GAS'   'REIN'   4.0E6  1*  1.0 /
/

GCONSALE
  'G1'   1.0E6   1.05E6   0.99E6   RATE /
/)";

    auto schedule = create_schedule(input);
    SummaryState st(TimeService::now(), 0.0);
    const auto& g1 = schedule.getGroup("G1", 0);

    BOOST_CHECK(g1.hasInjectionControl(Phase::GAS));
    const auto ic = g1.injectionControls(Phase::GAS, st);
    // Without the fix these are clobbered to NONE / 0 / 0 by GCONSALE.
    BOOST_CHECK(ic.cmode == Group::InjectionCMode::REIN);
    BOOST_CHECK(ic.surface_max_rate > 0.0);
    BOOST_CHECK_CLOSE(ic.target_reinj_fraction, 1.0, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(GCONSALE_REQUIRES_REIN_GAS_INJECTION_CONTROL) {
    // Safeguard: when sales-gas control is active on a group, its GCONINJE GAS control must
    // be REIN or NONE (NONE imposes no competing control; RATE/RESV/VREP/FLD do).
    // SCHEDULE_GCONSALE_INVALID_INJECTION is an error by default; a ParseContext that sets it
    // to WARN mimics low parsing strictness.
    ParseContext lenient;
    lenient.update(ParseContext::SCHEDULE_GCONSALE_INVALID_INJECTION,
                   InputErrorAction::WARN);

    // REIN + GCONSALE on the same group: valid, no error.
    const std::string valid = R"(
RUNSPEC
OIL
GAS
WATER

START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'G1'  'FIELD' /
/
GCONINJE
  'G1'   'GAS'   'REIN'   4.0E6  1*  1.0 /
/
GCONSALE
  'G1'   1.0E6   1.05E6   0.99E6   RATE /
/)";
    BOOST_CHECK_NO_THROW(create_schedule(valid));

    // NONE + GCONSALE on the same group: valid (NONE is not a competing control, and
    // GCONSALE itself leaves the group with a default NONE control).
    const std::string none_ok = R"(
RUNSPEC
OIL
GAS
WATER

START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'G1'  'FIELD' /
/
GCONINJE
  'G1'   'GAS'   'NONE'   4.0E6 /
/
GCONSALE
  'G1'   1.0E6   1.05E6   0.99E6   RATE /
/)";
    BOOST_CHECK_NO_THROW(create_schedule(none_ok));

    // GCONSALE applied at two report steps: the first leaves the group with a default NONE
    // GAS control, and the second must not then flag it.
    const std::string repeated = R"(
START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'G1'  'FIELD' /
/
GCONSALE
  'G1'   1.0E6   1.05E6   0.99E6   RATE /
/
TSTEP
  10 /
GCONSALE
  'G1'   1.1E6   1.15E6   0.95E6   RATE /
/)";
    BOOST_CHECK_NO_THROW(create_schedule(repeated));

    // RATE (non-REIN) GAS control + GCONSALE on the same group: invalid.
    const std::string invalid = R"(
RUNSPEC
OIL
GAS
WATER

START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'G1'  'FIELD' /
/
GCONINJE
  'G1'   'GAS'   'RATE'   4.0E6 /
/
GCONSALE
  'G1'   1.0E6   1.05E6   0.99E6   RATE /
/)";
    // Hard error by default.
    BOOST_CHECK_THROW(create_schedule(invalid), std::exception);
    // Downgraded to a warning at low strictness: the deck still parses.
    BOOST_CHECK_NO_THROW(create_schedule(invalid, lenient));

    // A non-REIN GAS control on a *subordinate* group (no GCONSALE on it) is fine:
    // GCONSALE is on the FIELD, and the subordinate group only distributes injection.
    const std::string subordinate = R"(
RUNSPEC
OIL
GAS
WATER

START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'G1'  'FIELD' /
/
GCONSALE
  'FIELD'   1.0E6   1.05E6   0.99E6   RATE /
/
GCONINJE
  'FIELD'  'GAS'  'REIN'  4.0E6  1*  1.0 /
  'G1'     'GAS'  'NONE'  2*     1.0 /
/)";
    BOOST_CHECK_NO_THROW(create_schedule(subordinate));

    // A negative sales target switches sales control off: no safeguard even with a
    // non-REIN GAS control on the group.
    const std::string sales_off = R"(
RUNSPEC
OIL
GAS
WATER

START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'G1'  'FIELD' /
/
GCONINJE
  'G1'   'GAS'   'RATE'   4.0E6 /
/
GCONSALE
  'G1'   -1.0   1.05E6   0.99E6   RATE /
/)";
    BOOST_CHECK_NO_THROW(create_schedule(sales_off));
}

BOOST_AUTO_TEST_CASE(GCONINJE_MULTIPLE_TOPUP_PHASES_RETURNS_NULLOPT) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
/

GCONINJE
  'G1'   'WATER'   'RESV' 1* 1000 /
  'G1'   'GAS'     'RESV' 1* 1000 /
/)";

    auto schedule = create_schedule(input);
    const auto& g1 = schedule.getGroup("G1", 0);
    BOOST_CHECK(!g1.topup_phase().has_value());
}

BOOST_AUTO_TEST_CASE(GCONINJE_GUIDERATE) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
/

GCONINJE
  'G1'   'WATER'   1*  1000 /
  'G1'   'GAS'     1*  1000 /
  'G2'   'WATER'   1*  1000 /
/

TSTEP
  10 /

GCONINJE
  'G1'   'WATER'   1*  1000 3* 'YES' 1 'RATE'/
  'G1'   'GAS'     1*  1000 3* 'YES' 1 'RATE'/
  'G2'   'WATER'   1*  1000 3* 'YES' 1 'RATE'/
/

TSTEP
  10 /

GCONINJE
  'G1'   'WATER'   1*  1000 /
  'G1'   'GAS'     1*  1000 3* 'YES' 1 'RATE'/
  'G2'   'WATER'   1*  1000 3* 'YES' 1 'RATE'/
/)";

    auto schedule = create_schedule(input);
    // Step 0
    {
        GuideRate gr = GuideRate(schedule);
        const auto& g1 = schedule.getGroup("G1", 0);
        const auto& g2 = schedule.getGroup("G2", 0);
        gr.compute(g1.name(), Phase::WATER, 0, 0.0);
        gr.compute(g1.name(), Phase::GAS, 0, 0.0);
        gr.compute(g2.name(), Phase::WATER, 0, 0.0);
        gr.compute(g2.name(), Phase::GAS, 0, 0.0);
        BOOST_CHECK( !gr.has(g1.name(), Phase::WATER));
        BOOST_CHECK( !gr.has(g1.name(), Phase::GAS));
        BOOST_CHECK( !gr.has(g2.name(), Phase::WATER));
        BOOST_CHECK( !gr.has(g2.name(), Phase::GAS));
    }
    // Step 1
    {
        GuideRate gr = GuideRate(schedule);
        const auto& g1 = schedule.getGroup("G1", 1);
        const auto& g2 = schedule.getGroup("G2", 1);
        gr.compute(g1.name(), Phase::WATER, 1, std::nullopt);
        gr.compute(g1.name(), Phase::GAS, 1, std::nullopt);
        gr.compute(g2.name(), Phase::WATER, 1, std::nullopt);
        gr.compute(g2.name(), Phase::GAS, 1, std::nullopt);

        BOOST_CHECK( gr.has(g1.name(), Phase::WATER));
        BOOST_CHECK( gr.has(g1.name(), Phase::GAS));
        BOOST_CHECK( gr.has(g2.name(), Phase::WATER));
        BOOST_CHECK( !gr.has(g2.name(), Phase::GAS));

        BOOST_CHECK_EQUAL(1.0, gr.get(g1.name(), Phase::WATER));
        BOOST_CHECK_EQUAL(1.0, gr.get(g1.name(), Phase::GAS));
        BOOST_CHECK_EQUAL(1.0, gr.get(g2.name(), Phase::WATER));
        BOOST_CHECK_THROW(gr.get(g2.name(), Phase::GAS), std::logic_error);
    }
    // Step 2
    {
        GuideRate gr = GuideRate(schedule);
        const auto& g1 = schedule.getGroup("G1", 2);
        const auto& g2 = schedule.getGroup("G2", 2);
        gr.compute(g1.name(), Phase::WATER, 2, 0.0);
        gr.compute(g1.name(), Phase::GAS, 2, 0.0);
        gr.compute(g2.name(), Phase::WATER, 2, 0.0);
        gr.compute(g2.name(), Phase::GAS, 2, 0.0);
        BOOST_CHECK( !gr.has(g1.name(), Phase::WATER));
        BOOST_CHECK( gr.has(g1.name(), Phase::GAS));
        BOOST_CHECK( gr.has(g2.name(), Phase::WATER));
        BOOST_CHECK( !gr.has(g2.name(), Phase::GAS));
    }

}

BOOST_AUTO_TEST_CASE(GCONINJE_GCONPROD) {
    const std::string input = R"(
RUNSPEC
OIL
GAS
WATER

START             -- 0
31 AUG 1993 /
SCHEDULE

GRUPTREE
  'G1'  'FIELD' /
  'G2'  'FIELD' /
/

GCONPROD
  'G1' 'ORAT' 10000 3* 'CON' 'NO'/
  'G2' 'ORAT' 10000 3* 'CON' /
/

GCONINJE
  'G1'   'WATER'     1*  1000      /
  'G2'   'WATER'     1*  1*   2000 1*  1*  'NO'/
/

TSTEP
  1 /

GCONPROD
  'G1' 'ORAT' 10000 3* 'CON' /
  'G2' 'ORAT' 10000 3* 'CON' 'NO'/
/

GCONINJE
  'G1'   'WATER'     1*  1000 3* 'NO'     /
  'G2'   'WATER'     1*  1*   2000 /
/)";

    auto schedule = create_schedule(input);
    {
        const auto& f  = schedule.getGroup("FIELD", 0);
        const auto& g1 = schedule.getGroup("G1", 0);
        const auto& g2 = schedule.getGroup("G2", 0);

        BOOST_CHECK(!f.productionGroupControlAvailable() );
        BOOST_CHECK(!f.injectionGroupControlAvailable(Phase::WATER));
        BOOST_CHECK(!f.injectionGroupControlAvailable(Phase::GAS));

        BOOST_CHECK(!g1.productionGroupControlAvailable() );
        BOOST_CHECK( g2.productionGroupControlAvailable() );
        BOOST_CHECK( g1.injectionGroupControlAvailable(Phase::WATER));
        BOOST_CHECK(!g2.injectionGroupControlAvailable(Phase::WATER));
        BOOST_CHECK( g1.injectionGroupControlAvailable(Phase::GAS));
        BOOST_CHECK( g2.injectionGroupControlAvailable(Phase::GAS));

        BOOST_CHECK(f.is_field());
        BOOST_CHECK(!g1.is_field());
    }
    {
        const auto& g1 = schedule.getGroup("G1", 1);
        const auto& g2 = schedule.getGroup("G2", 1);

        BOOST_CHECK( g1.productionGroupControlAvailable() );
        BOOST_CHECK(!g2.productionGroupControlAvailable() );
        BOOST_CHECK(!g1.injectionGroupControlAvailable(Phase::WATER));
        BOOST_CHECK( g2.injectionGroupControlAvailable(Phase::WATER));
        BOOST_CHECK( g1.injectionGroupControlAvailable(Phase::GAS));
        BOOST_CHECK( g2.injectionGroupControlAvailable(Phase::GAS));
    }
}

BOOST_AUTO_TEST_CASE(GPMAINT) {
    const auto input = R"(
OIL
GAS
WATER

SCHEDULE

GRUPTREE
 'PROD'    'FIELD' /

 'M5S'    'PLAT-A'  /
 'M5N'    'PLAT-A'  /

 'C1'     'M5N'  /
 'F1'     'M5N'  /
 'B1'     'M5S'  /
 'G1'     'M5S'  /
 /

GPMAINT
  'PROD'  'WINJ'   2  1*  100  0.25  1.0 /
  'C1'    'GINJ'   0  1*  100  0.25  1.0 /
  'F1'    'PROD'  1 1 1 1 1 /
/

TSTEP
   10 /

TSTEP
  10 /

GPMAINT
  'PROD'  'WINJ'   2  1*  100  0.25  1.0 /
/

TSTEP
 10 /

GPMAINT
  'PROD'  'NONE' /
/

TSTEP
10 /

GCONPROD
   PROD        ORAT  0     0     1*    0     RATE  YES   1*    '   '     1*    1*    1*    1*    1*    /
   FIELD       ORAT  71500 1*    1*    1*    RATE  YES   1*    '   '     1*    1*    1*    1*    1*    /
/)";

    const auto sched = create_schedule(input);
    GPMaint::State gpm_state;
    const auto T = 86400;
    const auto K = 0.25 / (86400 * 1e5);
    const double error = 100000;
    const double dt = 100000;
    const double current_rate = 65;
    {
        const auto& prod_group = sched.getGroup("PROD", 0);
        const auto& plat_group = sched.getGroup("PLAT-A", 0);
        const auto& c1_group = sched.getGroup("C1", 0);
        const auto& f1_group = sched.getGroup("F1", 0);

        const auto& gpm_prod = prod_group.gpmaint();
        BOOST_CHECK( gpm_prod );
        BOOST_CHECK(gpm_prod->flow_target() == GPMaint::FlowTarget::RESV_WINJ);
        {
            auto rate1 = gpm_prod->rate(gpm_state, current_rate, error, dt);
            BOOST_CHECK_EQUAL( rate1, current_rate + K * error );

            auto rate2 = gpm_prod->rate(gpm_state, current_rate, error, dt);
            BOOST_CHECK_EQUAL( rate2, (error + error*dt / T) * K + current_rate );

            auto rate3 = gpm_prod->rate(gpm_state, current_rate, error, dt);
            BOOST_CHECK_EQUAL( rate3, (error + 2*error*dt / T) * K + current_rate );
        }

        // This should be flagged as an injection group because the group is
        // under GPMAINT control with WINJ target.
        BOOST_CHECK( prod_group.isInjectionGroup() );
        BOOST_CHECK( f1_group.isProductionGroup() );
        BOOST_CHECK( prod_group.has_control(Phase::WATER, Group::InjectionCMode::RESV) );
        BOOST_CHECK( !prod_group.has_control(Phase::GAS, Group::InjectionCMode::RESV) );
        BOOST_CHECK( f1_group.has_control(Group::ProductionCMode::RESV) );

        {
        auto [name, number] = *gpm_prod->region();
        BOOST_CHECK_EQUAL(number, 2);
        BOOST_CHECK_EQUAL(name, "FIPNUM");
        }
        {
        const auto& gpm_c1 = c1_group.gpmaint();
        auto [name, number] = *gpm_c1->region();
        BOOST_CHECK_EQUAL(number, 0);
        BOOST_CHECK_EQUAL(name, "FIPNUM");
        }
        const auto& plat_prod = plat_group.gpmaint();
        BOOST_CHECK( !plat_prod );
    }
    {
        const auto& prod_group = sched.getGroup("PROD", 1);
        const auto& gpm_prod = prod_group.gpmaint();

        auto rate4 = gpm_prod->rate(gpm_state, current_rate, error, dt);
        BOOST_CHECK_EQUAL( rate4, (error + 3*error*dt / T) * K + current_rate );
    }
    {
        const auto& prod_group = sched.getGroup("PROD", 2);
        const auto& gpm_prod = prod_group.gpmaint();

        auto rate1 = gpm_prod->rate(gpm_state, current_rate, error, dt);
        BOOST_CHECK_EQUAL( rate1, current_rate + K*error);
    }
    {
        const auto& prod_group = sched.getGroup("PROD", 4);
        const auto& gpm_prod = prod_group.gpmaint();
        BOOST_CHECK( !gpm_prod );
    }

    BOOST_CHECK(sched[0].has_gpmaint());
}

// ============================================================
// Tests for reservoir coupling Schedule update methods
// ============================================================

BOOST_AUTO_TEST_CASE(MarkSlaveProductionGroup)
{
    auto sched = create_schedule(R"(
START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'PLAT-A' 'FIELD' /
/
TSTEP
  1 /
)");

    const auto& grp_before = sched.getGroup("PLAT-A", 0);
    BOOST_CHECK(!grp_before.isProductionGroup());

    sched.markSlaveProductionGroup(0, "PLAT-A");

    const auto& grp_after = sched.getGroup("PLAT-A", 0);
    BOOST_CHECK(grp_after.isProductionGroup());
    // No GCONPROD -> has_control should still be false
    BOOST_CHECK(!grp_after.has_control(Group::ProductionCMode::ORAT));
}

BOOST_AUTO_TEST_CASE(MarkSlaveInjectionGroup)
{
    auto sched = create_schedule(R"(
START
31 AUG 1993 /
SCHEDULE
GRUPTREE
  'PLAT-A' 'FIELD' /
/
TSTEP
  1 /
)");

    const auto& grp_before = sched.getGroup("PLAT-A", 0);
    BOOST_CHECK(!grp_before.isInjectionGroup());

    sched.markSlaveInjectionGroup(0, "PLAT-A");

    const auto& grp_after = sched.getGroup("PLAT-A", 0);
    BOOST_CHECK(grp_after.isInjectionGroup());
    // No GCONINJE -> hasInjectionControl should still be false
    BOOST_CHECK(!grp_after.hasInjectionControl(Phase::WATER));
}
