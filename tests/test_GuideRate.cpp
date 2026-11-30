/*
  Copyright (c) 2020 Equinor ASA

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

#define BOOST_TEST_MODULE test_GuideRate

#include <boost/test/unit_test.hpp>

#include <opm/input/eclipse/Schedule/Group/GuideRate.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/Schedule/Group/Group.hpp>
#include <opm/input/eclipse/Schedule/Group/GuideRateConfig.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <opm/input/eclipse/Units/Units.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>
#include <utility>
#include <vector>

namespace {
    struct Setup
    {
        explicit Setup(const std::string& input)
            : Setup { Opm::Parser{}.parseString(input) }
        {}

        explicit Setup(const Opm::Deck& deck)
            : es    { deck }
            , sched { deck, es, std::make_shared<const Opm::Python>() }
            , gr    { sched }
        {}

        Opm::EclipseState es;
        Opm::Schedule     sched;
        Opm::GuideRate    gr;
    };

    Setup case_10x10x10_model4(const double damping_factor = 0.5)
    {
        const auto prolog = std::string { R"(RUNSPEC
START
  4 'AUG' 2020 /

TITLE
  Check GUIDERAT Formula Implementation

DIMENS
  10 10 10 /

OIL
GAS
WATER
DISGAS
VAPOIL

METRIC

TABDIMS
/

WELLDIMS
3 10 2 2 /

GRID

DXV
  10*100 /

DYV
  10*100 /

DZV
  10*5 /

DEPTHZ
  121*2000 /

PERMX
  1000*100 /

COPY
  PERMX PERMY /
  PERMX PERMZ /
/

MULTIPLY
  PERMZ 0.1 /
/

PORO
  1000*0.3 /

SOLUTION

PRESSURE
  1000*320 /
SOIL
  1000*0.85 /
SWAT
  1000*0.12 /
SGAS
  1000*0.03 /
RS
  1000*226.0 /
RV
  1000*0.0 /

SCHEDULE

WELSPECS
  P1 P 10 7 2002.5 OIL /
  P2 P 7 10 2002.5 OIL /
  I1 I 2  2 2002.5 GAS /
/

COMPDAT
  P1 2* 1 10 OPEN 1* 1* 0.5 /
  P2 2* 1 10 OPEN 1* 1* 0.5 /
  I1 2* 1 10 OPEN 1* 1* 0.5 /
/

WCONINJE
  'I1' 'GAS'  'OPEN'  'RATE'  200  1*  450.0 /
/

)"  };

        const auto guiderat = std::string { R"(
-- GR_{oil} = WOPP / (0.5 + (WWPP / WOPP))
-- with a user-specified damping/time-delay factor (default 0.5).
GUIDERAT
--1   2   3   4   5   6   7  8  9          10
  1.0 OIL 1.0 0.5 1.0 1.0 1* 1* YES )" } + std::to_string(damping_factor) + " /\n";

        const auto epilog = std::string { R"(
WCONPROD
  P* OPEN GRUP 150 100 15E+3 250 1* 50 /
/

WCONINJE
  I1 GAS OPEN RATE 20.0E+3 1* 500 /
/

GCONPROD
  P 'ORAT' 200.0 150.0 100.0E+3 1* 1* YES 1* FORM /
/

DATES
  5 'AUG' 2020 /
 10 'AUG' 2020 /
 20 'AUG' 2020 /
  1 'SEP' 2020 /
  1 'OCT' 2020 /
  1 'NOV' 2020 /
  1 'DEC' 2020 /
  1 'JAN' 2021 /
/

END
)" };

        return Setup { prolog + guiderat + epilog };
}
} // Namespace anonymous

// ======================================================================

BOOST_AUTO_TEST_SUITE(GuideRate_Calculations)

BOOST_AUTO_TEST_CASE(P1_First)
{
    auto cse = case_10x10x10_model4();

    const auto wopp = 1.0;
    const auto wgpp = 5.0;
    const auto wwpp = 0.1;
    const auto stm  = 0.0;
    const auto rpt  = std::size_t{1};

    cse.gr.updateGuideRateExpiration(stm, rpt);
    cse.gr.compute("P1", rpt, stm, wopp, wgpp, wwpp);

    const auto orat = 2.0;
    const auto grat = 4.0;      // == 2 * orat
    const auto wrat = 1.0;      // == orat / 2

    const auto expect_gr_oil = 1.0 / (0.5 + 0.1/1.0); // wopp / (0.5 + wwpp/wopp)

    // GR_{oil}
    {
        const auto grval = cse.gr.get("P1", Opm::Well::GuideRateTarget::OIL, { orat, grat, wrat });

        BOOST_CHECK_CLOSE(grval, expect_gr_oil, 1.0e-5);
    }

    // GR_{gas}
    {
        const auto grval = cse.gr.get("P1", Opm::Well::GuideRateTarget::GAS, { orat, grat, wrat });

        const auto expect = (grat / orat) * expect_gr_oil;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{water}
    {
        const auto grval = cse.gr.get("P1", Opm::Well::GuideRateTarget::WAT, { orat, grat, wrat });

        const auto expect = (wrat / orat) * expect_gr_oil;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(Last_Update_Time)
{
    auto cse = case_10x10x10_model4();

    // No guide rate values yet.
    BOOST_CHECK_MESSAGE(! cse.gr.lastUpdateTime().has_value(),
                        "There must be no last update time "
                        "before any guide rate is computed");

    const auto rpt = std::size_t{1};
    const auto compute = [&cse, rpt](const double stm,
                                     const std::vector<std::string>& wells,
                                     const double wopp)
    {
        cse.gr.updateGuideRateExpiration(stm, rpt);
        for (const auto& well : wells) {
            cse.gr.compute(well, rpt, stm, wopp, 5.0, 0.1);
        }
    };

    compute(0.0, { "P1" }, 1.0);
    BOOST_REQUIRE_MESSAGE(cse.gr.lastUpdateTime().has_value(),
                          "There must be a last update time "
                          "once the guide rates are computed");
    BOOST_CHECK_EQUAL(*cse.gr.lastUpdateTime(), 0.0);

    // Before the end of the update interval (1 day): the value of P1 is
    // kept, and P2 gets its first value.  The last update time is the
    // earliest of the two.
    const auto stm1 = 10.0*Opm::unit::second;
    compute(stm1, { "P1", "P2" }, 10.0);
    BOOST_CHECK_EQUAL(*cse.gr.lastUpdateTime(), 0.0);

    // Without P1, only the value of P2 is left.
    cse.gr.erase("P1");
    BOOST_CHECK_CLOSE(*cse.gr.lastUpdateTime(), stm1, 1.0e-8);

    // After the end of the update interval: the values are recomputed.
    const auto stm2 = 2.0*Opm::unit::day;
    compute(stm2, { "P1", "P2" }, 10.0);
    BOOST_CHECK_CLOSE(*cse.gr.lastUpdateTime(), stm2, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(Erase)
{
    auto cse = case_10x10x10_model4();

    const auto wopp = 1.0;
    const auto wgpp = 5.0;
    const auto wwpp = 0.1;
    const auto stm  = 0.0;
    const auto rpt  = std::size_t{1};

    cse.gr.updateGuideRateExpiration(stm, rpt);
    // NOTE: The default guide rate for the production well P1 is computed based on the GUIDERAT keyword,
    //       see WGRUPCON keyword in the manual for more information.
    cse.gr.compute("P1", rpt, stm, wopp, wgpp, wwpp);

    // Verify guide rate exists
    BOOST_CHECK(cse.gr.has("P1"));
    BOOST_CHECK(cse.gr.hasPotentials("P1"));

    // Erase guide rate
    cse.gr.erase("P1");

    // Verify guide rate no longer exists
    BOOST_CHECK(!cse.gr.has("P1"));
    BOOST_CHECK(!cse.gr.hasPotentials("P1"));

    // Re-compute guide rate for P1
    cse.gr.compute("P1", rpt, stm, wopp, wgpp, wwpp);

    // Verify guide rate exists
    BOOST_CHECK(cse.gr.has("P1"));
    BOOST_CHECK(cse.gr.hasPotentials("P1"));
}

BOOST_AUTO_TEST_CASE(P2_Second)
{
    auto cse = case_10x10x10_model4();

    {
        const auto wopp = 1.0;
        const auto wgpp = 5.0;
        const auto wwpp = 0.1;
        const auto stm  = 0.0;
        const auto rpt  = std::size_t{1};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P2", rpt, stm, wopp, wgpp, wwpp);
    }

    {
        const auto wopp = 10.0;
        const auto wgpp = 50.0;
        const auto wwpp = 1.0;
        const auto stm  = 10.0*Opm::unit::second; // Before recalculation delay
        const auto rpt  = std::size_t{1};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P2", rpt, stm, wopp, wgpp, wwpp);
    }

    const auto orat = 2.0;
    const auto grat = 4.0;      // == 2 * orat
    const auto wrat = 1.0;      // == orat / 2

    const auto expect_gr_oil_1 = 1.0 / (0.5 + 0.1/1.0); // wopp_1 / (0.5 + wwpp_1/wopp_1)

    // GR_{oil}
    {
        const auto grval = cse.gr.get("P2", Opm::Well::GuideRateTarget::OIL, { orat, grat, wrat });

        BOOST_CHECK_CLOSE(grval, expect_gr_oil_1, 1.0e-5);
    }

    // GR_{gas}
    {
        const auto grval = cse.gr.get("P2", Opm::Well::GuideRateTarget::GAS, { orat, grat, wrat });

        const auto expect = (grat / orat) * expect_gr_oil_1;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{water}
    {
        const auto grval = cse.gr.get("P2", Opm::Well::GuideRateTarget::WAT, { orat, grat, wrat });

        const auto expect = (wrat / orat) * expect_gr_oil_1;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    {
        const auto wopp = 10.0;
        const auto wgpp = 50.0;
        const auto wwpp = 1.0;
        const auto stm  = 10.0*Opm::unit::day; // After recalculation delay
        const auto rpt  = std::size_t{3};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P2", rpt, stm, wopp, wgpp, wwpp);
    }

    const auto expect_gr_oil_2 = 10.0 / (0.5 + 1.0/10.0); // wopp_2 / (0.5 + wwpp_2/wopp_2)

    // GR_{oil}
    {
        const auto grval = cse.gr.get("P2", Opm::Well::GuideRateTarget::OIL, { orat, grat, wrat });

        const auto expect = 0.5*expect_gr_oil_2 + 0.5*expect_gr_oil_1;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{gas}
    {
        const auto grval = cse.gr.get("P2", Opm::Well::GuideRateTarget::GAS, { orat, grat, wrat });

        const auto expect = (grat / orat) * (0.5*expect_gr_oil_2 + 0.5*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{water}
    {
        const auto grval = cse.gr.get("P2", Opm::Well::GuideRateTarget::WAT, { orat, grat, wrat });

        const auto expect = (wrat / orat) * (0.5*expect_gr_oil_2 + 0.5*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(P_Third)
{
    auto cse = case_10x10x10_model4();

    {
        const auto wopp = 1.0;
        const auto wgpp = 5.0;
        const auto wwpp = 0.1;
        const auto stm  = 0.0;
        const auto rpt  = std::size_t{1};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    {
        const auto wopp = 10.0;
        const auto wgpp = 50.0;
        const auto wwpp = 1.0;
        const auto stm  = 10.0*Opm::unit::day;
        const auto rpt  = std::size_t{3};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    {
        const auto wopp = 20.0;
        const auto wgpp = 100.0;
        const auto wwpp = 10.0;
        const auto stm  = 20.0*Opm::unit::day;
        const auto rpt  = std::size_t{4};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    const auto expect_gr_oil_1 =  1.0 / (0.5 +  0.1/ 1.0); // wopp_1 / (0.5 + wwpp_1/wopp_1)
    const auto expect_gr_oil_2 = 10.0 / (0.5 +  1.0/10.0); // wopp_2 / (0.5 + wwpp_2/wopp_2)
    const auto expect_gr_oil_3 = 20.0 / (0.5 + 10.0/20.0); // wopp_3 / (0.5 + wwpp_3/wopp_3)

    const auto orat = 2.0;
    const auto grat = 4.0;      // == 2 * orat
    const auto wrat = 1.0;      // == orat / 2

    // GR_{oil}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::OIL, { orat, grat, wrat });

        const auto expect = 0.5*expect_gr_oil_3 + 0.5*0.5*expect_gr_oil_2 + 0.5*0.5*expect_gr_oil_1;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{gas}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::GAS, { orat, grat, wrat });

        const auto expect = (grat / orat) * (0.5*expect_gr_oil_3 + 0.5*0.5*expect_gr_oil_2 + 0.5*0.5*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{water}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::WAT, { orat, grat, wrat });

        const auto expect = (wrat / orat) * (0.5*expect_gr_oil_3 + 0.5*0.5*expect_gr_oil_2 + 0.5*0.5*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(P_Third_df01)
{
    auto cse = case_10x10x10_model4(0.1);

    {
        const auto wopp = 1.0;
        const auto wgpp = 5.0;
        const auto wwpp = 0.1;
        const auto stm  = 0.0;
        const auto rpt  = std::size_t{1};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    {
        const auto wopp = 10.0;
        const auto wgpp = 50.0;
        const auto wwpp = 1.0;
        const auto stm  = 10.0*Opm::unit::day;
        const auto rpt  = std::size_t{3};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    {
        const auto wopp = 20.0;
        const auto wgpp = 100.0;
        const auto wwpp = 10.0;
        const auto stm  = 20.0*Opm::unit::day;
        const auto rpt  = std::size_t{4};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    const auto expect_gr_oil_1 =  1.0 / (0.5 +  0.1/ 1.0); // wopp_1 / (0.5 + wwpp_1/wopp_1)
    const auto expect_gr_oil_2 = 10.0 / (0.5 +  1.0/10.0); // wopp_2 / (0.5 + wwpp_2/wopp_2)
    const auto expect_gr_oil_3 = 20.0 / (0.5 + 10.0/20.0); // wopp_3 / (0.5 + wwpp_3/wopp_3)

    const auto orat = 2.0;
    const auto grat = 4.0;      // == 2 * orat
    const auto wrat = 1.0;      // == orat / 2

    // GR_{oil}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::OIL, { orat, grat, wrat });

        const auto expect = 0.1*expect_gr_oil_3 + 0.1*0.9*expect_gr_oil_2 + 0.9*0.9*expect_gr_oil_1;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{gas}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::GAS, { orat, grat, wrat });

        const auto expect = (grat / orat) * (0.1*expect_gr_oil_3 + 0.1*0.9*expect_gr_oil_2 + 0.9*0.9*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{water}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::WAT, { orat, grat, wrat });

        const auto expect = (wrat / orat) * (0.1*expect_gr_oil_3 + 0.1*0.9*expect_gr_oil_2 + 0.9*0.9*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(P_Third_df09)
{
    auto cse = case_10x10x10_model4(0.9);

    {
        const auto wopp = 1.0;
        const auto wgpp = 5.0;
        const auto wwpp = 0.1;
        const auto stm  = 0.0;
        const auto rpt  = std::size_t{1};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    {
        const auto wopp = 10.0;
        const auto wgpp = 50.0;
        const auto wwpp = 1.0;
        const auto stm  = 10.0*Opm::unit::day;
        const auto rpt  = std::size_t{3};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    {
        const auto wopp = 20.0;
        const auto wgpp = 100.0;
        const auto wwpp = 10.0;
        const auto stm  = 20.0*Opm::unit::day;
        const auto rpt  = std::size_t{4};

        cse.gr.updateGuideRateExpiration(stm, rpt);
        cse.gr.compute("P", rpt, stm, wopp, wgpp, wwpp);
    }

    const auto expect_gr_oil_1 =  1.0 / (0.5 +  0.1/ 1.0); // wopp_1 / (0.5 + wwpp_1/wopp_1)
    const auto expect_gr_oil_2 = 10.0 / (0.5 +  1.0/10.0); // wopp_2 / (0.5 + wwpp_2/wopp_2)
    const auto expect_gr_oil_3 = 20.0 / (0.5 + 10.0/20.0); // wopp_3 / (0.5 + wwpp_3/wopp_3)

    const auto orat = 2.0;
    const auto grat = 4.0;      // == 2 * orat
    const auto wrat = 1.0;      // == orat / 2

    // GR_{oil}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::OIL, { orat, grat, wrat });

        const auto expect = 0.9*expect_gr_oil_3 + 0.9*0.1*expect_gr_oil_2 + 0.1*0.1*expect_gr_oil_1;
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{gas}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::GAS, { orat, grat, wrat });

        const auto expect = (grat / orat) * (0.9*expect_gr_oil_3 + 0.9*0.1*expect_gr_oil_2 + 0.1*0.1*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    // GR_{water}
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::WAT, { orat, grat, wrat });

        const auto expect = (wrat / orat) * (0.9*expect_gr_oil_3 + 0.9*0.1*expect_gr_oil_2 + 0.1*0.1*expect_gr_oil_1);
        BOOST_CHECK_CLOSE(grval, expect, 1.0e-5);
    }

    const auto& sched = cse.sched;
    auto wi = sched.getWell("I1", 0);
    wi.updateWellGuideRate(true, 1.0, Opm::Well::GuideRateTarget::RAT, 1.0);
    BOOST_CHECK( wi.getGuideRatePhase() == Opm::Well::GuideRateTarget::GAS );
}

// ======================================================================
// POTN guide rate tests
// ======================================================================

namespace {
    // Minimal deck with a group using POTN guide rate.
    // Group P has two wells (P1, P2) and uses POTN for its guide rate definition.
    Setup case_potn_group()
    {
        const auto input = std::string { R"(RUNSPEC
START
  4 'AUG' 2020 /

DIMENS
  10 10 10 /

OIL
GAS
WATER
DISGAS
VAPOIL

METRIC

TABDIMS
/

WELLDIMS
3 10 2 2 /

GRID

DXV
  10*100 /
DYV
  10*100 /
DZV
  10*5 /
DEPTHZ
  121*2000 /
PERMX
  1000*100 /
COPY
  PERMX PERMY /
  PERMX PERMZ /
/
MULTIPLY
  PERMZ 0.1 /
/
PORO
  1000*0.3 /

SOLUTION

PRESSURE
  1000*320 /
SOIL
  1000*0.85 /
SWAT
  1000*0.12 /
SGAS
  1000*0.03 /
RS
  1000*226.0 /
RV
  1000*0.0 /

SCHEDULE

WELSPECS
  P1 P 10 7 2002.5 OIL /
  P2 P 7 10 2002.5 OIL /
/

COMPDAT
  P1 2* 1 10 OPEN 1* 1* 0.5 /
  P2 2* 1 10 OPEN 1* 1* 0.5 /
/

WCONPROD
  P* OPEN GRUP 150 100 15E+3 250 1* 50 /
/

GCONPROD
  P 'ORAT' 200.0 150.0 100.0E+3 1* 1* YES 1* 'POTN' /
/

DATES
  5 'AUG' 2020 /
/

END
)" };

        return Setup { input };
    }
} // Namespace anonymous

BOOST_AUTO_TEST_CASE(POTN_has_and_get)
{
    auto cse = case_potn_group();

    const auto oil_pot = 6000.0;
    const auto gas_pot = 3000.0;
    const auto wat_pot = 1000.0;
    const auto stm = 0.0; // simulation time
    const auto rpt = std::size_t{1}; // report step

    // Before compute: group P should not have a guide rate
    BOOST_CHECK(!cse.gr.has("P"));

    cse.gr.updateGuideRateExpiration(stm, rpt);
    cse.gr.compute("P", rpt, stm, oil_pot, gas_pot, wat_pot);

    // After compute: group P should have a guide rate (via potn_groups)
    BOOST_CHECK(cse.gr.has("P"));
    BOOST_CHECK(cse.gr.hasPotentials("P"));

    // get() should return the potential for each target phase (potentials fallback)
    const auto dummy_rates = Opm::GuideRate::RateVector{/*orat=*/1.0, /*grat=*/1.0, /*wrat=*/1.0};

    // OIL target -> oil potential
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::OIL, dummy_rates);
        BOOST_CHECK_CLOSE(grval, oil_pot, 1.0e-10);
    }

    // GAS target -> gas potential
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::GAS, dummy_rates);
        BOOST_CHECK_CLOSE(grval, gas_pot, 1.0e-10);
    }

    // WAT target -> water potential
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::WAT, dummy_rates);
        BOOST_CHECK_CLOSE(grval, wat_pot, 1.0e-10);
    }

    // LIQ target -> oil + water potential
    {
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::LIQ, dummy_rates);
        BOOST_CHECK_CLOSE(grval, oil_pot + wat_pot, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(POTN_erase)
{
    auto cse = case_potn_group();

    const auto oil_pot = 6000.0;
    const auto gas_pot = 3000.0;
    const auto wat_pot = 1000.0;
    const auto stm = 0.0; // simulation time
    const auto rpt = std::size_t{1}; // report step

    cse.gr.updateGuideRateExpiration(stm, rpt);
    cse.gr.compute("P", rpt, stm, oil_pot, gas_pot, wat_pot);
    BOOST_CHECK(cse.gr.has("P"));

    cse.gr.erase("P");
    BOOST_CHECK(!cse.gr.has("P"));
    BOOST_CHECK(!cse.gr.hasPotentials("P"));

    // Re-compute: should work again
    cse.gr.compute("P", rpt, stm, oil_pot, gas_pot, wat_pot);
    BOOST_CHECK(cse.gr.has("P"));
}

BOOST_AUTO_TEST_CASE(POTN_updated_potentials)
{
    auto cse = case_potn_group();

    const auto stm1 = 0.0; // simulation time
    const auto rpt = std::size_t{1}; // report step

    cse.gr.updateGuideRateExpiration(stm1, rpt);
    cse.gr.compute("P", rpt, stm1, /*oil_pot=*/6000.0, /*gas_pot=*/3000.0, /*wat_pot=*/1000.0);

    // First call: oil potential = 6000
    {
        const auto dummy_rates = Opm::GuideRate::RateVector{/*orat=*/1.0, /*grat=*/1.0, /*wrat=*/1.0};
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::OIL, dummy_rates);
        BOOST_CHECK_CLOSE(grval, 6000.0, 1.0e-10);
    }

    // Update with new potentials
    const auto stm2 = 10.0 * Opm::unit::day; // simulation time
    cse.gr.updateGuideRateExpiration(stm2, rpt);
    cse.gr.compute("P", rpt, stm2, /*oil_pot=*/4000.0, /*gas_pot=*/2000.0, /*wat_pot=*/500.0);

    // Second call: oil potential should be updated to 4000
    {
        const auto dummy_rates = Opm::GuideRate::RateVector{/*orat=*/1.0, /*grat=*/1.0, /*wrat=*/1.0};
        const auto grval = cse.gr.get("P", Opm::Group::GuideRateProdTarget::OIL, dummy_rates);
        BOOST_CHECK_CLOSE(grval, 4000.0, 1.0e-10);
    }
}

BOOST_AUTO_TEST_SUITE_END() // GuideRate_Calculations

// ======================================================================
// Entries that no longer apply
// ======================================================================

namespace {
    // Update interval of one day.
    const auto stale_entry_guiderat = std::string { R"(
GUIDERAT
--1   2   3   4   5   6   7  8  9   10
  1.0 OIL 1.0 0.5 1.0 1.0 1* 1* YES 0.5 /
)" };

    std::string stale_entry_deck(const std::string& groups,
                                 const std::string& step1_schedule,
                                 const std::string& step2_schedule,
                                 const std::string& guiderat = stale_entry_guiderat)
    {
        return std::string { R"(RUNSPEC
START
  4 'AUG' 2020 /

DIMENS
  10 10 10 /

OIL
GAS
WATER
DISGAS
VAPOIL

METRIC

TABDIMS
/

WELLDIMS
3 10 3 2 /

GRID

DXV
  10*100 /
DYV
  10*100 /
DZV
  10*5 /
DEPTHZ
  121*2000 /
PERMX
  1000*100 /
COPY
  PERMX PERMY /
  PERMX PERMZ /
/
MULTIPLY
  PERMZ 0.1 /
/
PORO
  1000*0.3 /

SOLUTION

PRESSURE
  1000*320 /
SOIL
  1000*0.85 /
SWAT
  1000*0.12 /
SGAS
  1000*0.03 /
RS
  1000*226.0 /
RV
  1000*0.0 /

SCHEDULE

)" } + groups + R"(
WELSPECS
  P1 G1 10 7 2002.5 OIL /
  P2 G2 7 10 2002.5 OIL /
/

COMPDAT
  P1 2* 1 10 OPEN 1* 1* 0.5 /
  P2 2* 1 10 OPEN 1* 1* 0.5 /
/

WCONPROD
  P* OPEN GRUP 150 100 15E+3 250 1* 50 /
/

)" + guiderat + step1_schedule + R"(
DATES
  5 'AUG' 2020 /
 10 'AUG' 2020 /
/

)" + step2_schedule + R"(
DATES
 20 'AUG' 2020 /
/

END
)";
    }

    // P1 in group G1, P2 in group G2, all with FORM guide rates.  P2
    // becomes a water injector from report step 2.
    Setup case_producer_becomes_injector()
    {
        return Setup { stale_entry_deck(R"(
GRUPTREE
  G1 FIELD /
  G2 FIELD /
/
)",
            R"(
GCONPROD
  G1 'ORAT' 200.0 150.0 100.0E+3 1* 1* YES 1* FORM /
  G2 'ORAT' 200.0 150.0 100.0E+3 1* 1* YES 1* FORM /
/
)",
            R"(
WCONINJE
  P2 WATER OPEN RATE 100.0 1* 500 /
/
)") };
    }

    // Groups G1 (well P1) and G2 (well P2).  G1 has a FORM guide rate
    // throughout, G2 has the guide rate settings in 'g2_step1' (items 9
    // and 10 of GCONPROD) at report step 1, and those in 'g2_step2' from
    // report step 2.
    Setup case_group_changes_guide_rate(const std::string& g2_step2,
                                        const std::string& g2_step1 = "1* FORM")
    {
        return Setup { stale_entry_deck(R"(
GRUPTREE
  G1 FIELD /
  G2 FIELD /
/
)",
            R"(
GCONPROD
  G1 'ORAT' 200.0 150.0 100.0E+3 1* 1* YES 1* FORM /
  G2 'ORAT' 200.0 150.0 100.0E+3 1* 1* YES )" + g2_step1 + R"( /
/
)",
            "GCONPROD\n  G2 'ORAT' 200.0 150.0 100.0E+3 1* 1* YES " + g2_step2 + " /\n/\n") };
    }

    // One run of the guide rate update: the expiration check, then
    // compute() for each named well and group with the same potentials.
    void run_update(Setup& cse,
                    const std::vector<std::string>& names,
                    const double sim_time,
                    const std::size_t report_step,
                    const double oil_pot)
    {
        cse.gr.updateGuideRateExpiration(sim_time, report_step);
        for (const auto& name : names) {
            cse.gr.compute(name, report_step, sim_time, oil_pot, 5.0, 0.1);
        }
    }

    double oil_guide_rate(const Setup& cse, const std::string& name)
    {
        return cse.gr.get(name, Opm::GuideRateModel::Target::OIL,
                          Opm::GuideRate::RateVector { 2.0, 4.0, 1.0 });
    }

    // Check that the formula guide rates of 'checked' are kept for the
    // update interval that starts with the general update at t2, and
    // recomputed when the interval has run out.  The potential grows at
    // each call, so a recomputed guide rate is larger than the kept one.
    void check_update_interval(Setup& cse,
                               const std::vector<std::string>& names,
                               const std::vector<std::string>& checked,
                               const double t2)
    {
        const auto day = Opm::unit::day;

        auto gr_t2 = std::vector<double>{};
        for (const auto& name : checked) {
            gr_t2.push_back(oil_guide_rate(cse, name));
        }

        for (const auto& [dt, oil_pot] : { std::pair { 0.25*day,  8.0 },
                                           std::pair { 0.5*day,  32.0 } })
        {
            run_update(cse, names, t2 + dt, 2, oil_pot);
            for (std::size_t i = 0; i < checked.size(); ++i) {
                BOOST_TEST_INFO(checked[i] << " at t2 + " << dt/day << " day");
                BOOST_CHECK_EQUAL(oil_guide_rate(cse, checked[i]), gr_t2[i]);
            }
        }

        run_update(cse, names, t2 + 1.0*day, 2, 64.0);
        for (std::size_t i = 0; i < checked.size(); ++i) {
            BOOST_CHECK_MESSAGE(oil_guide_rate(cse, checked[i]) > gr_t2[i],
                                "Guide rate of " << checked[i] << " must be "
                                "recomputed when the update interval has run out");
        }
    }
} // Anonymous namespace

BOOST_AUTO_TEST_SUITE(Stale_Entries)

BOOST_AUTO_TEST_CASE(Both_Stay_Producers)
{
    auto cse = case_10x10x10_model4();
    const auto day = Opm::unit::day;
    const auto names = std::vector<std::string> { "P1", "P2" };

    run_update(cse, names, 1.0*day, 1, 1.0);
    run_update(cse, names, 6.0*day, 2, 2.0);

    BOOST_CHECK(cse.gr.has("P2"));
    check_update_interval(cse, names, { "P1" }, 6.0*day);
}

BOOST_AUTO_TEST_CASE(Producer_Becomes_Injector)
{
    auto cse = case_producer_becomes_injector();

    BOOST_REQUIRE(! cse.sched.getWell("P2", 1).isInjector());
    BOOST_REQUIRE(  cse.sched.getWell("P2", 2).isInjector());

    const auto day = Opm::unit::day;
    const auto names = std::vector<std::string> { "P1", "P2" };

    run_update(cse, names, 1.0*day, 1, 1.0);
    BOOST_CHECK(cse.gr.has("P2"));

    // General update at t2.  P2 is now an injector, so the guide rate it
    // had as a producer no longer applies.
    const auto t2 = 6.0*day;
    run_update(cse, names, t2, 2, 2.0);
    BOOST_CHECK(! cse.gr.has("P2"));
    BOOST_CHECK(cse.gr.hasPotentials("P2"));

    // P2's old entry must not make the guide rates expire at every call.
    check_update_interval(cse, names, { "P1" }, t2);
}

BOOST_AUTO_TEST_CASE(Group_Leaves_Guide_Rate_Settings)
{
    // Guide rate definition defaulted: no guide rate.
    auto cse = case_group_changes_guide_rate("1* 1*");

    BOOST_REQUIRE(  cse.sched[1].guide_rate().has_production_group("G2"));
    BOOST_REQUIRE(! cse.sched[2].guide_rate().has_production_group("G2"));

    const auto day = Opm::unit::day;
    const auto names = std::vector<std::string> { "P1", "P2", "G1", "G2" };

    run_update(cse, names, 1.0*day, 1, 1.0);
    BOOST_CHECK(cse.gr.has("G2"));

    const auto t2 = 6.0*day;
    run_update(cse, names, t2, 2, 2.0);
    BOOST_CHECK(! cse.gr.has("G2"));
    BOOST_CHECK(cse.gr.has("G1"));

    check_update_interval(cse, names, { "G1", "P1", "P2" }, t2);
}

BOOST_AUTO_TEST_CASE(Group_Changes_From_Formula_To_Potential)
{
    auto cse = case_group_changes_guide_rate("1* POTN");

    BOOST_REQUIRE(cse.sched[2].guide_rate().has_production_group("G2"));

    const auto day = Opm::unit::day;
    const auto names = std::vector<std::string> { "P1", "P2", "G1", "G2" };

    run_update(cse, names, 1.0*day, 1, 1.0);

    // With POTN, the guide rate is the potential, not the old formula
    // value.
    const auto t2 = 6.0*day;
    run_update(cse, names, t2, 2, 2.0);
    BOOST_CHECK(cse.gr.has("G2"));
    BOOST_CHECK_CLOSE(oil_guide_rate(cse, "G2"), 2.0, 1.0e-10);

    check_update_interval(cse, names, { "G1", "P1", "P2" }, t2);

    // The potential is followed at every call.
    BOOST_CHECK_CLOSE(oil_guide_rate(cse, "G2"), 64.0, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(Group_Gets_Negative_Guide_Rate)
{
    auto cse = case_group_changes_guide_rate("-1.0 OIL");

    BOOST_REQUIRE(cse.sched[2].guide_rate().has_production_group("G2"));
    BOOST_REQUIRE(cse.sched[2].guide_rate().production_group("G2").guide_rate < 0.0);

    const auto day = Opm::unit::day;
    const auto names = std::vector<std::string> { "P1", "P2", "G1", "G2" };

    run_update(cse, names, 1.0*day, 1, 1.0);
    BOOST_CHECK(cse.gr.has("G2"));

    const auto t2 = 6.0*day;
    run_update(cse, names, t2, 2, 2.0);
    BOOST_CHECK(! cse.gr.has("G2"));

    check_update_interval(cse, names, { "G1", "P1", "P2" }, t2);
}

BOOST_AUTO_TEST_CASE(Group_Leaves_Potential_Target)
{
    auto cse = case_group_changes_guide_rate("1* 1*", "1* POTN");

    BOOST_REQUIRE(  cse.sched[1].guide_rate().has_production_group("G2"));
    BOOST_REQUIRE(! cse.sched[2].guide_rate().has_production_group("G2"));

    const auto day = Opm::unit::day;
    const auto names = std::vector<std::string> { "P1", "P2", "G1", "G2" };

    run_update(cse, names, 1.0*day, 1, 1.0);
    BOOST_CHECK(cse.gr.has("G2"));

    run_update(cse, names, 6.0*day, 2, 2.0);
    BOOST_CHECK(! cse.gr.has("G2"));
    BOOST_CHECK(cse.gr.hasPotentials("G2"));
}

BOOST_AUTO_TEST_CASE(Well_Loses_Fixed_Guide_Rate_Without_Model)
{
    // No GUIDERAT.  P2 has a fixed guide rate from WGRUPCON at report
    // step 1, and a defaulted one from report step 2.
    auto cse = Setup { stale_entry_deck(R"(
GRUPTREE
  G1 FIELD /
  G2 FIELD /
/
)",
        R"(
WGRUPCON
  P2 YES 10.0 OIL /
/
)",
        R"(
WGRUPCON
  P2 YES 1* /
/
)", "") };

    BOOST_REQUIRE(! cse.sched[1].guide_rate().has_model());
    BOOST_REQUIRE(  cse.sched[1].guide_rate().well("P2").guide_rate > 0.0);
    BOOST_REQUIRE(! (cse.sched[2].guide_rate().well("P2").guide_rate > 0.0));

    const auto day = Opm::unit::day;
    const auto names = std::vector<std::string> { "P1", "P2" };

    run_update(cse, names, 1.0*day, 1, 1.0);
    BOOST_CHECK(cse.gr.has("P2"));
    BOOST_CHECK_CLOSE(oil_guide_rate(cse, "P2"), 10.0, 1.0e-10);

    run_update(cse, names, 6.0*day, 2, 2.0);
    BOOST_CHECK(! cse.gr.has("P2"));
    BOOST_CHECK(cse.gr.hasPotentials("P2"));
}

BOOST_AUTO_TEST_SUITE_END() // Stale_Entries
