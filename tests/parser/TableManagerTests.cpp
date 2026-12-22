/*
  Copyright (C) 2013 by Andreas Lauser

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

#define BOOST_TEST_MODULE SimpleTableTests

#include <boost/test/unit_test.hpp>

#include <opm/common/utility/OpmInputError.hpp>

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/StreamLog.hpp>

#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Deck/Deck.hpp>

// generic table classes
#include <opm/input/eclipse/EclipseState/Tables/SimpleTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableManager.hpp>

// keyword specific table classes
#include <opm/input/eclipse/EclipseState/Tables/DenT.hpp>
#include <opm/input/eclipse/EclipseState/Tables/DiffMICPTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/FlatTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/FoamadsTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/FoammobTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PbvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PdvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlyadsTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlymaxTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlyrockTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvdgTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvdoTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtgTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtoTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtxTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Regdims.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SgofTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SgwfnTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SwfnTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SwofTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TLMixpar.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Tabdims.hpp>
#include <opm/input/eclipse/EclipseState/Tables/ZmfvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/CompvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RocktabTable.hpp>

#include <opm/common/utility/MemPacker.hpp>
#include <opm/common/utility/Serializer.hpp>

#include <opm/common/utility/MemPacker.hpp>
#include <opm/common/utility/Serializer.hpp>

#include <opm/input/eclipse/Schedule/VFPProdTable.hpp>
#include <opm/input/eclipse/Schedule/VFPInjTable.hpp>

#include <opm/input/eclipse/Units/UnitSystem.hpp>
#include <opm/input/eclipse/Units/Units.hpp>

#include <cstddef>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

using namespace Opm;

namespace {

Opm::Deck createSingleRecordDeck()
{
    return Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER

TABDIMS
 2 /

PROPS
SWOF
 1 2 3 4
 5 6 7 8 /
 9 10 11 12 /

END
)");
}

Opm::Deck createSingleRecordDeckWithVd()
{
    return Opm::Parser{}.parseString(R"(RUNSPEC
WATER

TABDIMS
 2 /

ENDSCALE
2* 1 2 /

PROPS

SWFN
0.22 .0   7.0
0.3  .0   4.0
0.5  .24  2.5
0.8  .65  1.0
0.9  .83   .5
1.0  1.00  .0 /
/

IMPTVD
3000.0 6*0.1 0.31 1*0.1
9000.0 6*0.1 0.32 1*0.1/

ENPTVD
3000.0 0.20 0.20 1.0 0.0 0.04 1.0 0.18 0.22
9000.0 0.22 0.22 1.0 0.0 0.04 1.0 0.18 0.22 /

END
)");
}

Opm::Deck createSingleRecordDeckWithJFunc()
{
    return Opm::Parser{}.parseString(R"(RUNSPEC
WATER

TABDIMS
 2 /

ENDSCALE
2* 1 2 /

PROPS

JFUNC
  WATER 22.0 /

SWFN
0.22 .0   7.0
0.3  .0   4.0
0.5  .24  2.5
0.8  .65  1.0
0.9  .83   .5
1.0  1.00  .0 /
/

IMPTVD
3000.0 6*0.1 0.31 1*0.1
9000.0 6*0.1 0.32 1*0.1/

ENPTVD
3000.0 0.20 0.20 1.0 0.0 0.04 1.0 0.18 0.22
9000.0 0.22 0.22 1.0 0.0 0.04 1.0 0.18 0.22 /

END
)");
}

Opm::Deck createSingleRecordDeckWithJFuncBoth() {
    const char *deckData =
        "RUNSPEC\nENDSCALE\n2* 1 2 /\nPROPS\n"
        "JFUNC\n * 55.0 88.0 /\n" // ASTERISK MEANS DEFAULT VALUE
        "TABDIMS\n 2 /\n";
    Opm::Parser parser;
    return parser.parseString(deckData);
}

Opm::Deck createSingleRecordDeckWithFullJFunc() {
    const char *deckData =
        "RUNSPEC\nENDSCALE\n2* 1 2 /\nPROPS\n"
        "JFUNC\n WATER 2.7182 3.1416 0.6 0.7 Z /\n"
        "TABDIMS\n 2 /\n";
    Opm::Parser parser;
    return parser.parseString(deckData);
}

Opm::Deck createSingleRecordDeckWithJFuncBrokenFlag() {
    const char *deckData =
        "RUNSPEC\nENDSCALE\n2* 1 2 /\nPROPS\n"
        "JFUNC\n GARBAGE 55.0 88.0 /\n"
        "TABDIMS\n 2 /\n";
    Opm::Parser parser;
    return parser.parseString(deckData);
}

Opm::Deck createSingleRecordDeckWithJFuncBrokenDirection() {
    const char *deckData =
        "RUNSPEC\nENDSCALE\n2* 1 2 /\nPROPS\n"
        "JFUNC\n * * * * * XZ /\n"
        "TABDIMS\n 2 /\n";
    Opm::Parser parser;
    return parser.parseString(deckData);
}

Opm::Deck createDeckWithRSCONST()
{
    return Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER
METRIC

TABDIMS
  1 /

PROPS
RSCONST
  0.37 101.5 /

END
)");
}


/// used in BOOST_CHECK_CLOSE
static float epsilon() {
    return 0.00001f;
}
}

BOOST_AUTO_TEST_CASE( CreateTables ) {
    auto deck = createSingleRecordDeck();
    Opm::TableManager tables(deck);
    auto& tabdims = tables.getTabdims();
    BOOST_CHECK_EQUAL( tabdims.getNumSatTables() , 2U );
    BOOST_CHECK( !tables.useImptvd() );
    BOOST_CHECK( !tables.useEnptvd() );
}

BOOST_AUTO_TEST_CASE( CreateTablesWithVd ) {
    auto deck = createSingleRecordDeckWithVd();
    Opm::TableManager tables(deck);
    auto& tabdims = tables.getTabdims();
    BOOST_CHECK_EQUAL( tabdims.getNumSatTables() , 2U );
    BOOST_CHECK( tables.useImptvd() );
    BOOST_CHECK( tables.useEnptvd() );
}

BOOST_AUTO_TEST_CASE(CreateTablesWithRSCONST)
{
    const auto deck = createDeckWithRSCONST();
    Opm::TableManager tables(deck);

    const auto& rsconstTables = tables.getRsconstTables();
    BOOST_REQUIRE_EQUAL(rsconstTables.size(), 1U);

    const auto& rsCol = rsconstTables[0].getColumn(0);
    const auto& pbCol = rsconstTables[0].getColumn(1);

    BOOST_REQUIRE_EQUAL(rsCol.size(), 1U);
    BOOST_REQUIRE_EQUAL(pbCol.size(), 1U);

    BOOST_CHECK_CLOSE(rsCol[0], 0.37, epsilon());
    BOOST_CHECK_CLOSE(pbCol[0], 101.5 * Opm::unit::barsa, 1e-8);
}

BOOST_AUTO_TEST_CASE( CreateTablesWithJFunc ) {
    auto deck = createSingleRecordDeckWithJFunc();
    Opm::TableManager tables(deck);
    const Opm::Tabdims& tabdims = tables.getTabdims();
    BOOST_CHECK_EQUAL(tabdims.getNumSatTables(), 2U );
    BOOST_CHECK(tables.useImptvd());
    BOOST_CHECK(tables.useEnptvd());

    const auto& swfnTab = tables.getSwfnTables();

    const float swfnDataVerbatim[] =
        {0.22, 0.00, 7.00, 0.30, 0.00, 4.00, 0.50, 0.24, 2.50,
         0.80, 0.65, 1.00, 0.90, 0.83, 0.50, 1.00, 1.00, 0.00};


    for (std::size_t tab = 0; tab < swfnTab.size(); tab++) {
        const auto& t = swfnTab.getTable(tab);

       //TODO uncomment BOOST_CHECK_THROW( t.getColumn("PCOW"), std::invalid_argument );

        for (std::size_t c_idx = 0; c_idx < t.numColumns(); c_idx++) {
            const auto& col = t.getColumn(c_idx);
            for (std::size_t i = 0; i < col.size(); i++) {
                int idx = c_idx + i*3;
                BOOST_CHECK_CLOSE( col[i], swfnDataVerbatim[idx], epsilon());
            }
        }
    }

    const auto& tt = swfnTab.getTable<Opm::SwfnTable>(0);
    //TODO uncommentBOOST_CHECK_THROW(tt.getPcowColumn(), std::invalid_argument);

    const auto& col = tt.getJFuncColumn();
    for (std::size_t i = 0; i < col.size(); i++) {
        BOOST_CHECK_CLOSE(col[i], swfnDataVerbatim[i*3 + 2], epsilon());
    }

    BOOST_CHECK(tables.useJFunc());
}
/*****************************************************************/



BOOST_AUTO_TEST_CASE(SwofTable_Tests) {
    auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER

TABDIMS
2 /

PROPS

SWOF
  1 2 3 4
  5 6 7 8/
  9 10 11 12
 13 14 15 16
 17 18 19 20/

END
)");

    Opm::SwofTable swof1Table(deck["SWOF"].back().getRecord(0).getItem(0), false, 0);
    Opm::SwofTable swof2Table(deck["SWOF"].back().getRecord(1).getItem(0), false, 1);

    BOOST_CHECK_EQUAL(swof1Table.numRows(), 2U);
    BOOST_CHECK_EQUAL(swof2Table.numRows(), 3U);

    BOOST_CHECK_EQUAL(swof1Table.numColumns(), 4U);
    BOOST_CHECK_EQUAL(swof2Table.numColumns(), 4U);

    BOOST_CHECK_EQUAL(swof1Table.getSwColumn().front(), 1.0);
    BOOST_CHECK_EQUAL(swof1Table.getSwColumn().back(), 5.0);

    BOOST_CHECK_EQUAL(swof1Table.getKrwColumn().front(), 2.0);
    BOOST_CHECK_EQUAL(swof1Table.getKrwColumn().back(), 6.0);

    BOOST_CHECK_EQUAL(swof1Table.getKrowColumn().front(), 3.0);
    BOOST_CHECK_EQUAL(swof1Table.getKrowColumn().back(), 7.0);

    BOOST_CHECK_EQUAL(swof1Table.getPcowColumn().front(), 4.0e5);
    BOOST_CHECK_EQUAL(swof1Table.getPcowColumn().back(), 8.0e5);

    // for the second table, we only check the first column and trust
    // that everything else is fine...
    BOOST_CHECK_EQUAL(swof2Table.getSwColumn().front(), 9.0);
    BOOST_CHECK_EQUAL(swof2Table.getSwColumn().back(), 17.0);
}

BOOST_AUTO_TEST_CASE(PbvdTable_Tests) {
    const char *deckData =
        "EQLDIMS\n"
        "2 /\n"
        "\n"
        "PBVD\n"
        " 1 1 \n"
        " 2 1 / \n"
        "  3 2\n"
        " 2 2\n"
        " 1 2/\n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);

    Opm::PbvdTable pbvdTable1(deck["PBVD"].back().getRecord(0).getItem(0), 0);

    BOOST_CHECK_EQUAL(pbvdTable1.numRows(), 2U);
    BOOST_CHECK_EQUAL(pbvdTable1.numColumns(), 2U);
    BOOST_CHECK_EQUAL(pbvdTable1.getDepthColumn().front(), 1);
    BOOST_CHECK_EQUAL(pbvdTable1.getDepthColumn().back(), 2);
    BOOST_CHECK_EQUAL(pbvdTable1.getPbubColumn().front(), 100000); // 1 barsa

    // depth must be increasing down the column.
    BOOST_CHECK_THROW(Opm::PbvdTable pbvdTable2(deck["PBVD"].back().getRecord(1).getItem(0), 1), std::invalid_argument);
}


BOOST_AUTO_TEST_CASE(PdvdTable_Tests) {
    const char *deckData =
        "EQLDIMS\n"
        "2 /\n"
        "\n"
        "PDVD\n"
        " 1 1 \n"
        " 2 1 / \n"
        "  3 2\n"
        " 2 2\n"
        " 1 2/\n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);

    Opm::PdvdTable pdvdTable1(deck["PDVD"].back().getRecord(0).getItem(0), 0);

    BOOST_CHECK_EQUAL(pdvdTable1.numRows(), 2U);
    BOOST_CHECK_EQUAL(pdvdTable1.numColumns(), 2U);
    BOOST_CHECK_EQUAL(pdvdTable1.getDepthColumn().front(), 1);
    BOOST_CHECK_EQUAL(pdvdTable1.getDepthColumn().back(), 2);
    BOOST_CHECK_EQUAL(pdvdTable1.getPdewColumn().front(), 100000); // 1 barsa

    // depth must be increasing down the column.
    BOOST_CHECK_THROW(Opm::PdvdTable pdvdTable2(deck["PDVD"].back().getRecord(1).getItem(0), 1), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(SgwfnTable_Tests) {
    const char *deckData =
        "TABDIMS\n"
        "2 /\n"
        "\n"
        "SGWFN\n"
        " 1 2 3 4\n"
        " 5 6 7 8/\n"
        "  9 10 11 12\n"
        " 13 14 15 16\n"
        " 17 18 19 20/\n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);


    Opm::SgwfnTable sgwfn1Table(deck["SGWFN"].back().getRecord(0).getItem(0), 0);
    Opm::SgwfnTable sgwfn2Table(deck["SGWFN"].back().getRecord(1).getItem(0), 1);

    BOOST_CHECK_EQUAL(sgwfn1Table.numRows(), 2U);
    BOOST_CHECK_EQUAL(sgwfn2Table.numRows(), 3U);

    BOOST_CHECK_EQUAL(sgwfn1Table.numColumns(), 4U);
    BOOST_CHECK_EQUAL(sgwfn2Table.numColumns(), 4U);

    BOOST_CHECK_EQUAL(sgwfn1Table.getSgColumn().front(), 1.0);
    BOOST_CHECK_EQUAL(sgwfn1Table.getSgColumn().back(), 5.0);

    BOOST_CHECK_EQUAL(sgwfn1Table.getKrgColumn().front(), 2.0);
    BOOST_CHECK_EQUAL(sgwfn1Table.getKrgColumn().back(), 6.0);

    BOOST_CHECK_EQUAL(sgwfn1Table.getKrgwColumn().front(), 3.0);
    BOOST_CHECK_EQUAL(sgwfn1Table.getKrgwColumn().back(), 7.0);

    BOOST_CHECK_EQUAL(sgwfn1Table.getPcgwColumn().front(), 4.0e5);
    BOOST_CHECK_EQUAL(sgwfn1Table.getPcgwColumn().back(), 8.0e5);

    // for the second table, we only check the first column and trust
    // that everything else is fine...
    BOOST_CHECK_EQUAL(sgwfn2Table.getSgColumn().front(), 9.0);
    BOOST_CHECK_EQUAL(sgwfn2Table.getSgColumn().back(), 17.0);
}

BOOST_AUTO_TEST_CASE(SgofTable_Tests) {
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
GAS
OIL

TABDIMS
2 /

SGOF
  1 2 3 4
  5 6 7 8/
  9 10 11 12
 13 14 15 16
 17 18 19 20/

END
)");

    Opm::SgofTable sgof1Table(deck["SGOF"].back().getRecord(0).getItem(0), false, 0);
    Opm::SgofTable sgof2Table(deck["SGOF"].back().getRecord(1).getItem(0), false, 1);

    BOOST_CHECK_EQUAL(sgof1Table.numRows(), 2U);
    BOOST_CHECK_EQUAL(sgof2Table.numRows(), 3U);

    BOOST_CHECK_EQUAL(sgof1Table.numColumns(), 4U);
    BOOST_CHECK_EQUAL(sgof2Table.numColumns(), 4U);

    BOOST_CHECK_EQUAL(sgof1Table.getSgColumn().front(), 1.0);
    BOOST_CHECK_EQUAL(sgof1Table.getSgColumn().back(), 5.0);

    BOOST_CHECK_EQUAL(sgof1Table.getKrgColumn().front(), 2.0);
    BOOST_CHECK_EQUAL(sgof1Table.getKrgColumn().back(), 6.0);

    BOOST_CHECK_EQUAL(sgof1Table.getKrogColumn().front(), 3.0);
    BOOST_CHECK_EQUAL(sgof1Table.getKrogColumn().back(), 7.0);

    BOOST_CHECK_EQUAL(sgof1Table.getPcogColumn().front(), 4.0e5);
    BOOST_CHECK_EQUAL(sgof1Table.getPcogColumn().back(), 8.0e5);

    // for the second table, we only check the first column and trust
    // that everything else is fine...
    BOOST_CHECK_EQUAL(sgof2Table.getSgColumn().front(), 9.0);
    BOOST_CHECK_EQUAL(sgof2Table.getSgColumn().back(), 17.0);
}

BOOST_AUTO_TEST_CASE(PlyadsTable_Tests) {
    {
        const char *correctDeckData =
            "TABDIMS\n"
            "/\n"
            "PLYADS\n"
            "0.00    0.0 \n"
            "0.25    0.000010\n"
            "0.50    0.000018\n"
            "0.75    0.000023\n"
            "1.00    0.000027\n"
            "1.25    0.000030\n"
            "1.50    0.000030\n"
            "1.75    0.000030\n"
            "2.00    0.000030\n"
            "3.00    0.000030 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(correctDeckData);
        const auto& plyadsKeyword = deck["PLYADS"].back();
        Opm::PlyadsTable plyadsTable(plyadsKeyword.getRecord(0).getItem(0), 0);


        BOOST_CHECK_CLOSE(plyadsTable.getPolymerConcentrationColumn().front(), 0.0, 1e-6);
        BOOST_CHECK_CLOSE(plyadsTable.getPolymerConcentrationColumn().back(), 3.0, 1e-6);

        BOOST_CHECK_CLOSE(plyadsTable.getAdsorbedPolymerColumn().front(), 0.0, 1e-6);
        BOOST_CHECK_CLOSE(plyadsTable.getAdsorbedPolymerColumn().back(), 0.000030, 1e-6);
    }

    {
        // first column not strictly monotonic
        const char *incorrectDeckData =
            "TABDIMS\n"
            "/\n"
            "PLYADS\n"
            "0.00    0.0 \n"
            "0.00    0.000010\n"
            "0.50    0.000018\n"
            "0.75    0.000023\n"
            "1.00    0.000027\n"
            "1.25    0.000030\n"
            "1.50    0.000030\n"
            "1.75    0.000030\n"
            "2.00    0.000030\n"
            "3.00    0.000030 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(incorrectDeckData);
        const auto& plyadsKeyword = deck["PLYADS"].back();

        BOOST_CHECK_THROW(Opm::PlyadsTable(plyadsKeyword.getRecord(0).getItem(0), 0), std::invalid_argument);
    }

    {
        // second column not monotonic
        const char *incorrectDeckData =
            "TABDIMS\n"
            "/\n"
            "PLYADS\n"
            "0.00    0.0 \n"
            "0.25    0.000010\n"
            "0.50    0.000018\n"
            "0.75    0.000023\n"
            "1.00    0.000027\n"
            "1.25    0.000030\n"
            "1.50    0.000030\n"
            "1.75    0.000030\n"
            "2.00    0.000030\n"
            "3.00    0.000029 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(incorrectDeckData);
        const auto& plyadsKeyword = deck["PLYADS"].back();

        BOOST_CHECK_THROW(Opm::PlyadsTable(plyadsKeyword.getRecord(0).getItem(0), 0), std::invalid_argument);
    }
}

BOOST_AUTO_TEST_CASE(PlyshlogTable_SizeRequirements) {
    const auto parseDeck = [](const char* data)
    {
        return Opm::Parser{}.parseString(data);
    };

    const auto checkThrowsInputError = [&parseDeck](const char* data)
    {
        const auto deck = parseDeck(data);
        BOOST_CHECK_THROW(Opm::TableManager{deck}, Opm::OpmInputError);
    };

    {
        const auto deck = parseDeck(R"(
TABDIMS
-- NTSFUN NTPVT NSSFUN NPPVT
   1      1     100    3 /
PLYSHLOG
1.0 3.0 /
0.0000001 1.0
1.0       1.2 /
)" );

        const auto tableManager = Opm::TableManager{deck};
        const auto& tables = tableManager.getPlyshlogTables();
        const auto& table = tables.getTable<Opm::PlyshlogTable>(0);
        BOOST_CHECK_EQUAL(table.numRows(), 2U);
    }

    {
        const auto deck = parseDeck(R"(
TABDIMS
-- NTSFUN NTPVT NSSFUN NPPVT
   1      1     100    3 /
PLYSHLOG
1.0 3.0 /
0.0000001 1.0
1.0       1.2
1000.0    2.4 /
)" );

        const auto tableManager = Opm::TableManager{deck};
        const auto& tables = tableManager.getPlyshlogTables();
        const auto& table = tables.getTable<Opm::PlyshlogTable>(0);
        BOOST_CHECK_EQUAL(table.numRows(), 3U);
    }

    checkThrowsInputError(R"(
TABDIMS
-- NTSFUN NTPVT NSSFUN NPPVT
   1      1     100    3 /
PLYSHLOG
1.0 3.0 /
0.0000001 1.0 /
)" );

    checkThrowsInputError(R"(
TABDIMS
-- NTSFUN NTPVT NSSFUN NPPVT
   1      1     100    3 /
PLYSHLOG
1.0 3.0 /
0.0000001 1.0
1.0       1.2
1000.0    2.4
2000.0    2.5 /
)" );

    checkThrowsInputError(R"(
TABDIMS
-- NTSFUN NTPVT NSSFUN NPPVT
   1      1     100    3 /
PLYSHLOG
1.0 3.0 /
0.0000001 1.0
1.0 /
)" );

    checkThrowsInputError(R"(
TABDIMS
-- NTSFUN NTPVT NSSFUN NPPVT
   1      1     100    3 /
PLYSHLOG
1.0 3.0 /
0.0000001 1.0
1.0       * /
)" );
}

BOOST_AUTO_TEST_CASE(FoamadsTable_Tests) {
    {
        const char *correctDeckData =
            "TABDIMS\n"
            "/\n"
            "FOAMADS\n"
            "0.00    0.0 \n"
            "0.25    0.000010\n"
            "0.50    0.000018\n"
            "0.75    0.000023\n"
            "1.00    0.000027\n"
            "1.25    0.000030\n"
            "1.50    0.000030\n"
            "1.75    0.000030\n"
            "2.00    0.000030\n"
            "3.00    0.000030 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(correctDeckData);
        const auto& foamadsKeyword = deck["FOAMADS"].back();
        Opm::FoamadsTable foamadsTable(foamadsKeyword.getRecord(0).getItem(0), 0);


        BOOST_CHECK_CLOSE(foamadsTable.getFoamConcentrationColumn().front(), 0.0, 1e-6);
        BOOST_CHECK_CLOSE(foamadsTable.getFoamConcentrationColumn().back(), 3.0, 1e-6);

        BOOST_CHECK_CLOSE(foamadsTable.getAdsorbedFoamColumn().front(), 0.0, 1e-6);
        BOOST_CHECK_CLOSE(foamadsTable.getAdsorbedFoamColumn().back(), 0.000030, 1e-6);
    }

    {
        // first column not strictly monotonic
        const char *incorrectDeckData =
            "TABDIMS\n"
            "/\n"
            "FOAMADS\n"
            "0.00    0.0 \n"
            "0.00    0.000010\n"
            "0.50    0.000018\n"
            "0.75    0.000023\n"
            "1.00    0.000027\n"
            "1.25    0.000030\n"
            "1.50    0.000030\n"
            "1.75    0.000030\n"
            "2.00    0.000030\n"
            "3.00    0.000030 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(incorrectDeckData);
        const auto& foamadsKeyword = deck["FOAMADS"].back();

        BOOST_CHECK_THROW(Opm::FoamadsTable(foamadsKeyword.getRecord(0).getItem(0), 0), std::invalid_argument);
    }

    {
        // second column not monotonic
        const char *incorrectDeckData =
            "TABDIMS\n"
            "/\n"
            "FOAMADS\n"
            "0.00    0.0 \n"
            "0.25    0.000010\n"
            "0.50    0.000018\n"
            "0.75    0.000023\n"
            "1.00    0.000027\n"
            "1.25    0.000030\n"
            "1.50    0.000030\n"
            "1.75    0.000030\n"
            "2.00    0.000030\n"
            "3.00    0.000029 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(incorrectDeckData);
        const auto& foamadsKeyword = deck["FOAMADS"].back();

        BOOST_CHECK_THROW(Opm::FoamadsTable(foamadsKeyword.getRecord(0).getItem(0), 0), std::invalid_argument);
    }
}

BOOST_AUTO_TEST_CASE(FoammobTable_Tests) {
    {
        const char *correctDeckData =
            "TABDIMS\n"
            "/\n"
            "FOAMMOB\n"
            "0.00    1.0 \n"
            "0.01    0.5\n"
            "0.02    0.1\n"
            "0.03    0.1 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(correctDeckData);
        const auto& foammobKeyword = deck["FOAMMOB"].back();
        Opm::FoammobTable foammobTable(foammobKeyword.getRecord(0).getItem(0), 0);


        BOOST_CHECK_CLOSE(foammobTable.getFoamConcentrationColumn().front(), 0.0, 1e-6);
        BOOST_CHECK_CLOSE(foammobTable.getFoamConcentrationColumn().back(), 0.03, 1e-6);

        BOOST_CHECK_CLOSE(foammobTable.getMobilityMultiplierColumn().front(), 1.0, 1e-6);
        BOOST_CHECK_CLOSE(foammobTable.getMobilityMultiplierColumn().back(), 0.1, 1e-6);
    }

    {
        // first column not strictly monotonic
        const char *incorrectDeckData =
            "TABDIMS\n"
            "/\n"
            "FOAMMOB\n"
            "0.00    1.0 \n"
            "0.01    0.5\n"
            "0.02    0.1\n"
            "0.02    0.1 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(incorrectDeckData);
        const auto& foammobKeyword = deck["FOAMMOB"].back();

        BOOST_CHECK_THROW(Opm::FoammobTable(foammobKeyword.getRecord(0).getItem(0), 0), std::invalid_argument);
    }

    {
        // second column not monotonic
        const char *incorrectDeckData =
            "TABDIMS\n"
            "/\n"
            "FOAMMOB\n"
            "0.00    1.0 \n"
            "0.01    0.5\n"
            "0.02    0.1\n"
            "0.03    0.11 /\n";
        Opm::Parser parser;
        auto deck = parser.parseString(incorrectDeckData);
        const auto& foammobKeyword = deck["FOAMMOB"].back();

        BOOST_CHECK_THROW(Opm::FoammobTable(foammobKeyword.getRecord(0).getItem(0), 0), std::invalid_argument);
    }
}

BOOST_AUTO_TEST_CASE(PvdoTable_Tests) {
    // PVDO tables from opm-tests/model6/0_BASE_MODEL6.DATA .
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER
TABDIMS
1 2 /
PROPS
DENSITY
   924.1      1026.0      1.03446 /
   924.1      1026.0      1.03446 /
PVDO
 23.0  1.10770  52.630
 27.5  1.08610  53.660
 32.1  1.06460  54.730
 50.0  1.06350  58.940
/
/ -- Copied from table 1
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& pvdo = tmgr.getPvdoTables();
    BOOST_REQUIRE_EQUAL(pvdo.size(), std::size_t{2});

    {
        const auto& t1 = pvdo.getTable<PvdoTable>(0);

        const auto& p = t1.getPressureColumn();
        BOOST_REQUIRE_EQUAL(p.size(), std::size_t{4});
        BOOST_CHECK_CLOSE(p[0], 2.3e6, 1.0e-8);
        BOOST_CHECK_CLOSE(p[1], 2.75e6, 1.0e-8);
        BOOST_CHECK_CLOSE(p[2], 3.21e6, 1.0e-8);
        BOOST_CHECK_CLOSE(p[3], 5.0e6, 1.0e-8);

        const auto& B = t1.getFormationFactorColumn();
        BOOST_REQUIRE_EQUAL(B.size(), std::size_t{4});
        BOOST_CHECK_CLOSE(B[0], 1.10770, 1.0e-8);
        BOOST_CHECK_CLOSE(B[1], 1.08610, 1.0e-8);
        BOOST_CHECK_CLOSE(B[2], 1.06460, 1.0e-8);
        BOOST_CHECK_CLOSE(B[3], 1.06350, 1.0e-8);

        const auto& mu = t1.getViscosityColumn();
        BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{4});
        BOOST_CHECK_CLOSE(mu[0], 52.630e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[1], 53.660e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[2], 54.730e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[3], 58.940e-3, 1.0e-8);
    }

    {
        const auto& t2 = pvdo.getTable<PvdoTable>(1);

        const auto& p = t2.getPressureColumn();
        BOOST_REQUIRE_EQUAL(p.size(), std::size_t{4});
        BOOST_CHECK_CLOSE(p[0], 2.3e6, 1.0e-8);
        BOOST_CHECK_CLOSE(p[1], 2.75e6, 1.0e-8);
        BOOST_CHECK_CLOSE(p[2], 3.21e6, 1.0e-8);
        BOOST_CHECK_CLOSE(p[3], 5.0e6, 1.0e-8);

        const auto& B = t2.getFormationFactorColumn();
        BOOST_REQUIRE_EQUAL(B.size(), std::size_t{4});
        BOOST_CHECK_CLOSE(B[0], 1.10770, 1.0e-8);
        BOOST_CHECK_CLOSE(B[1], 1.08610, 1.0e-8);
        BOOST_CHECK_CLOSE(B[2], 1.06460, 1.0e-8);
        BOOST_CHECK_CLOSE(B[3], 1.06350, 1.0e-8);

        const auto& mu = t2.getViscosityColumn();
        BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{4});
        BOOST_CHECK_CLOSE(mu[0], 52.630e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[1], 53.660e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[2], 54.730e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[3], 58.940e-3, 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(PvdgTable_Tests) {
    // PVT tables from opm-tests/model5/include/pvt_live_oil_dgas.ecl .
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER
TABDIMS
1 2 /
PROPS
DENSITY
   924.1      1026.0      1.03446 /
   924.1      1026.0      1.03446 /
PVDG
-- Table number: 1
    10.0000    0.266161     0.0108
    15.0000    0.127259     0.0116
    25.0000    0.062022     0.0123 /
/ -- Copied from table 1
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& pvdg = tmgr.getPvdgTables();
    BOOST_REQUIRE_EQUAL(pvdg.size(), std::size_t{2});

    // Table 1 padded to low pressure of 1 bar by inserting two new rows:
    // p=p0=1 bar and p=pLim=2 bar.
    {
        const auto& t1 = pvdg.getTable<PvdgTable>(0);

        const auto& p = t1.getPressureColumn();
        BOOST_REQUIRE_EQUAL(p.size(), std::size_t{5});
        BOOST_CHECK_CLOSE(p[0],  1.0       *unit::barsa, 1.0e-8);
        BOOST_CHECK_CLOSE(p[1],  5.87719759*unit::barsa, 5.0e-8);
        BOOST_CHECK_CLOSE(p[2], 10.0       *unit::barsa, 1.0e-8);
        BOOST_CHECK_CLOSE(p[3], 15.0       *unit::barsa, 1.0e-8);
        BOOST_CHECK_CLOSE(p[4], 25.0       *unit::barsa, 1.0e-8);

        const auto& B = t1.getFormationFactorColumn();
        BOOST_REQUIRE_EQUAL(B.size(), std::size_t{5});
        BOOST_CHECK_CLOSE(B[0], 2.927771, 1.0e-8);
        BOOST_CHECK_CLOSE(B[1], 2.66161 , 1.0e-8);
        BOOST_CHECK_CLOSE(B[2], 0.266161, 1.0e-8);
        BOOST_CHECK_CLOSE(B[3], 0.127259, 1.0e-8);
        BOOST_CHECK_CLOSE(B[4], 0.062022, 1.0e-8);

        const auto& mu = t1.getViscosityColumn();
        BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{5});
        constexpr auto cP = prefix::centi*unit::Poise;
        BOOST_CHECK_CLOSE(mu[0], 4.93296634e-3*cP, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[1], 4.93296634e-3*cP, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[2], 0.0108*cP       , 1.0e-8);
        BOOST_CHECK_CLOSE(mu[3], 0.0116*cP       , 1.0e-8);
        BOOST_CHECK_CLOSE(mu[4], 0.0123*cP       , 1.0e-8);
    }

    {
        const auto& t2 = pvdg.getTable<PvdgTable>(1);

        const auto& p = t2.getPressureColumn();
        BOOST_REQUIRE_EQUAL(p.size(), std::size_t{5});
        BOOST_CHECK_CLOSE(p[0],  1.0       *unit::barsa, 1.0e-8);
        BOOST_CHECK_CLOSE(p[1],  5.87719759*unit::barsa, 5.0e-8);
        BOOST_CHECK_CLOSE(p[2], 10.0       *unit::barsa, 1.0e-8);
        BOOST_CHECK_CLOSE(p[3], 15.0       *unit::barsa, 1.0e-8);
        BOOST_CHECK_CLOSE(p[4], 25.0       *unit::barsa, 1.0e-8);

        const auto& B = t2.getFormationFactorColumn();
        BOOST_REQUIRE_EQUAL(B.size(), std::size_t{5});
        BOOST_CHECK_CLOSE(B[0], 2.927771, 1.0e-8);
        BOOST_CHECK_CLOSE(B[1], 2.66161 , 1.0e-8);
        BOOST_CHECK_CLOSE(B[2], 0.266161, 1.0e-8);
        BOOST_CHECK_CLOSE(B[3], 0.127259, 1.0e-8);
        BOOST_CHECK_CLOSE(B[4], 0.062022, 1.0e-8);

        const auto& mu = t2.getViscosityColumn();
        BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{5});
        constexpr auto cP = prefix::centi*unit::Poise;
        BOOST_CHECK_CLOSE(mu[0], 4.93296634e-3*cP, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[1], 4.93296634e-3*cP, 1.0e-8);
        BOOST_CHECK_CLOSE(mu[2], 0.0108*cP       , 1.0e-8);
        BOOST_CHECK_CLOSE(mu[3], 0.0116*cP       , 1.0e-8);
        BOOST_CHECK_CLOSE(mu[4], 0.0123*cP       , 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(PvtoTable_Tests) {
    // PVT tables from opm-tests/model5/include/pvt_live_oil_dgas.ecl .
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
TABDIMS
1 2 /
PROPS
DENSITY
   924.1      1026.0      1.03446 /
   924.1      1026.0      1.03446 /
PVTO
-- Table number: 1
     3.9140      10.000   1.102358     2.8625
                 15.000   1.101766     2.9007
                 25.000   1.100611     2.9695 /

     7.0500      15.000   1.112540     2.6589
                 25.000   1.111313     2.7221
                 45.000   1.108952     2.8374 /
/
/ -- Copied from region 1
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& pvto = tmgr.getPvtoTables();
    BOOST_REQUIRE_EQUAL(pvto.size(), std::size_t{2});

    {
        const auto& t1 = pvto[0];

        BOOST_REQUIRE_EQUAL(t1.size(), std::size_t{2});

        const auto& satTbl = t1.getSaturatedTable();
        {
            BOOST_REQUIRE_EQUAL(satTbl.numRows(), std::size_t{2});
            BOOST_REQUIRE_EQUAL(satTbl.numColumns(), std::size_t{4});

            const auto& rs = satTbl.getColumn(0);
            BOOST_CHECK_CLOSE(rs[0], 3.914, 1.0e-8);
            BOOST_CHECK_CLOSE(rs[1], 7.05, 1.0e-8);

            const auto& p = satTbl.getColumn(1);
            BOOST_CHECK_CLOSE(p[0], 1.0e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 1.5e6, 1.0e-8);

            const auto& B = satTbl.getColumn(2);
            BOOST_CHECK_CLOSE(B[0], 1.102358, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.11254, 1.0e-8);

            const auto& mu = satTbl.getColumn(3);
            BOOST_CHECK_CLOSE(mu[0], 2.8625e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.6589e-3, 1.0e-8);
        }

        {
            const auto& u1 = t1.getUnderSaturatedTable(0);
            BOOST_REQUIRE_EQUAL(u1.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u1.numColumns(), std::size_t{3});

            const auto& p = u1.getColumn(0);
            BOOST_REQUIRE_EQUAL(p.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(p[0], 1.0e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 1.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 2.5e6, 1.0e-8);

            const auto& B = u1.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.102358, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.101766, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.100611, 1.0e-8);

            const auto& mu = u1.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.8625e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.9007e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 2.9695e-3, 1.0e-8);
        }

        {
            const auto& u2 = t1.getUnderSaturatedTable(1);
            BOOST_REQUIRE_EQUAL(u2.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u2.numColumns(), std::size_t{3});

            const auto& p = u2.getColumn(0);
            BOOST_REQUIRE_EQUAL(p.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(p[0], 1.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 2.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 4.5e6, 1.0e-8);

            const auto& B = u2.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.112540, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.111313, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.108952, 1.0e-8);

            const auto& mu = u2.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.6589e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.7221e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 2.8374e-3, 1.0e-8);
        }
    }

    {
        const auto& t2 = pvto[1];

        BOOST_REQUIRE_EQUAL(t2.size(), std::size_t{2});

        const auto& satTbl = t2.getSaturatedTable();
        {
            BOOST_REQUIRE_EQUAL(satTbl.numRows(), std::size_t{2});
            BOOST_REQUIRE_EQUAL(satTbl.numColumns(), std::size_t{4});

            const auto& rs = satTbl.getColumn(0);
            BOOST_CHECK_CLOSE(rs[0], 3.914, 1.0e-8);
            BOOST_CHECK_CLOSE(rs[1], 7.05, 1.0e-8);

            const auto& p = satTbl.getColumn(1);
            BOOST_CHECK_CLOSE(p[0], 1.0e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 1.5e6, 1.0e-8);

            const auto& B = satTbl.getColumn(2);
            BOOST_CHECK_CLOSE(B[0], 1.102358, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.11254, 1.0e-8);

            const auto& mu = satTbl.getColumn(3);
            BOOST_CHECK_CLOSE(mu[0], 2.8625e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.6589e-3, 1.0e-8);
        }

        {
            const auto& u1 = t2.getUnderSaturatedTable(0);
            BOOST_REQUIRE_EQUAL(u1.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u1.numColumns(), std::size_t{3});

            const auto& p = u1.getColumn(0);
            BOOST_REQUIRE_EQUAL(p.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(p[0], 1.0e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 1.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 2.5e6, 1.0e-8);

            const auto& B = u1.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.102358, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.101766, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.100611, 1.0e-8);

            const auto& mu = u1.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.8625e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.9007e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 2.9695e-3, 1.0e-8);
        }

        {
            const auto& u2 = t2.getUnderSaturatedTable(1);
            BOOST_REQUIRE_EQUAL(u2.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u2.numColumns(), std::size_t{3});

            const auto& p = u2.getColumn(0);
            BOOST_REQUIRE_EQUAL(p.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(p[0], 1.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 2.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 4.5e6, 1.0e-8);

            const auto& B = u2.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.112540, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.111313, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.108952, 1.0e-8);

            const auto& mu = u2.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.6589e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.7221e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 2.8374e-3, 1.0e-8);
        }
    }
}

BOOST_AUTO_TEST_CASE(PvtoTable_Tests_PopulateUSat) {
    // PVT tables from opm-tests/model5/include/pvt_live_oil_dgas.ecl .
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
TABDIMS
1 1 /
PROPS
DENSITY
   924.1      1026.0      1.03446 /
PVTO
-- Table number: 1
     3.9140      10.000   1.102358     2.8625 /

     7.0500      15.000   1.112540     2.6589
                 25.000   1.111313     2.7221
                 45.000   1.108952     2.8374 /
/
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& pvto = tmgr.getPvtoTables();
    BOOST_REQUIRE_EQUAL(pvto.size(), std::size_t{1});

    {
        const auto& t1 = pvto[0];

        BOOST_REQUIRE_EQUAL(t1.size(), std::size_t{2});

        const auto& satTbl = t1.getSaturatedTable();
        {
            BOOST_REQUIRE_EQUAL(satTbl.numRows(), std::size_t{2});
            BOOST_REQUIRE_EQUAL(satTbl.numColumns(), std::size_t{4});

            const auto& rs = satTbl.getColumn(0);
            BOOST_CHECK_CLOSE(rs[0], 3.914, 1.0e-8);
            BOOST_CHECK_CLOSE(rs[1], 7.05, 1.0e-8);

            const auto& p = satTbl.getColumn(1);
            BOOST_CHECK_CLOSE(p[0], 1.0e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 1.5e6, 1.0e-8);

            const auto& B = satTbl.getColumn(2);
            BOOST_CHECK_CLOSE(B[0], 1.102358, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.11254, 1.0e-8);

            const auto& mu = satTbl.getColumn(3);
            BOOST_CHECK_CLOSE(mu[0], 2.8625e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.6589e-3, 1.0e-8);
        }

        {
            const auto& u1 = t1.getUnderSaturatedTable(0);
            BOOST_REQUIRE_EQUAL(u1.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u1.numColumns(), std::size_t{3});

            const auto& p = u1.getColumn(0);
            BOOST_REQUIRE_EQUAL(p.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(p[0], 1.0e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 2.0e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 4.0e6, 1.0e-8);

            const auto& B = u1.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.102358, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.101142, 3.0e-5);
            BOOST_CHECK_CLOSE(B[2], 1.098803, 2.0e-5);

            const auto& mu = u1.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.8625e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.9305e-3, 1.4e-3);
            BOOST_CHECK_CLOSE(mu[2], 3.0547e-3, 1.1e-3);
        }

        {
            const auto& u2 = t1.getUnderSaturatedTable(1);
            BOOST_REQUIRE_EQUAL(u2.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u2.numColumns(), std::size_t{3});

            const auto& p = u2.getColumn(0);
            BOOST_REQUIRE_EQUAL(p.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(p[0], 1.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1], 2.5e6, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 4.5e6, 1.0e-8);

            const auto& B = u2.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.112540, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.111313, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.108952, 1.0e-8);

            const auto& mu = u2.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.6589e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.7221e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 2.8374e-3, 1.0e-8);
        }
    }
}

BOOST_AUTO_TEST_CASE(PvtgTable_Tests) {
    // PVT tables from opm-tests/norne/INCLUDE/PVT/PVT-WET-GAS.INC .
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
TABDIMS
1 2 /
PROPS
DENSITY
   924.1      1026.0      1.03446 /
   924.1      1026.0      1.03446 /
PVTG
-- Table number: 1
     50.00    0.00000497   0.024958     0.01441
              0.00000248   0.024958     0.01440
              0.00000000   0.024958     0.01440 /

     70.00    0.00000521   0.017639     0.01491
              0.00000261   0.017641     0.01490
              0.00000000   0.017643     0.01490 /
/
/ -- Copied from region 1
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& pvtg = tmgr.getPvtgTables();
    BOOST_REQUIRE_EQUAL(pvtg.size(), std::size_t{2});

    {
        const auto& t1 = pvtg[0];

        // Padded to low pressure by inserting two new rows, one for p=p0=1
        // bar, and one for p=pLim=3.002 bar.
        BOOST_REQUIRE_EQUAL(t1.size(), std::size_t{4});

        {
            const auto& satTbl = t1.getSaturatedTable();

            BOOST_REQUIRE_EQUAL(satTbl.numRows(), std::size_t{4});
            BOOST_REQUIRE_EQUAL(satTbl.numColumns(), std::size_t{4});

            const auto& p = satTbl.getColumn(0);
            BOOST_CHECK_CLOSE(p[0],  1.0        *unit::barsa, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1],  3.002416073*unit::barsa, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 50.0        *unit::barsa, 1.0e-8);
            BOOST_CHECK_CLOSE(p[3], 70.0        *unit::barsa, 1.0e-8);

            const auto& rv = satTbl.getColumn(1);
            BOOST_CHECK_CLOSE(rv[0], 4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[1], 4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[2], 4.97e-6     , 1.0e-8);
            BOOST_CHECK_CLOSE(rv[3], 5.21e-6     , 1.0e-8);

            const auto& B = satTbl.getColumn(2);
            BOOST_CHECK_CLOSE(B[0], 1.1     , 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.0     , 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 0.024958, 1.0e-8);
            BOOST_CHECK_CLOSE(B[3], 0.017639, 1.0e-8);

            const auto& mu = satTbl.getColumn(3);
            constexpr auto cP = prefix::centi*unit::Poise;
            BOOST_CHECK_CLOSE(mu[0], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 0.01441*cP      , 1.0e-8);
            BOOST_CHECK_CLOSE(mu[3], 0.01491*cP      , 1.0e-8);
        }

        {
            const auto& u1 = t1.getUnderSaturatedTable(0);
            BOOST_REQUIRE_EQUAL(u1.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u1.numColumns(), std::size_t{3});

            const auto& rv = u1.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0],  4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[1],  1.916029e-06, 5.0e-7);
            BOOST_CHECK_CLOSE(rv[2], -5.639710e-07, 2.0e-6); // <-- Note: Negative

            const auto& B = u1.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.1, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.1, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.1, 1.0e-8);

            const auto& mu = u1.getColumn(2);
            constexpr auto cP = prefix::centi*unit::Poise;
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.63374795e-3*cP, 1.0e-7);
            BOOST_CHECK_CLOSE(mu[2], 2.63374795e-3*cP, 1.0e-7);
        }

        {
            const auto& u2 = t1.getUnderSaturatedTable(1);
            BOOST_REQUIRE_EQUAL(u2.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u2.numColumns(), std::size_t{3});

            const auto& rv = u2.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0],  4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[1],  1.916029e-06, 5.0e-7);
            BOOST_CHECK_CLOSE(rv[2], -5.639710e-07, 2.0e-6); // <-- Note: Negative

            const auto& B = u2.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.0, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.0, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.0, 1.0e-8);

            const auto& mu = u2.getColumn(2);
            constexpr auto cP = prefix::centi*unit::Poise;
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.63374795e-3*cP, 1.0e-7);
            BOOST_CHECK_CLOSE(mu[2], 2.63374795e-3*cP, 1.0e-7);
        }

        {
            const auto& u3 = t1.getUnderSaturatedTable(2);
            BOOST_REQUIRE_EQUAL(u3.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u3.numColumns(), std::size_t{3});

            const auto& rv = u3.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0], 0.00000497, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[1], 0.00000248, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[2], 0.00000000, 1.0e-8);

            const auto& B = u3.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 0.024958, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 0.024958, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 0.024958, 1.0e-8);

            const auto& mu = u3.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 0.01441e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 0.01440e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 0.01440e-3, 1.0e-8);
        }

        {
            const auto& u4 = t1.getUnderSaturatedTable(3);
            BOOST_REQUIRE_EQUAL(u4.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u4.numColumns(), std::size_t{3});

            const auto& rv = u4.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0], 0.00000521, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[1], 0.00000261, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[2], 0.00000000, 1.0e-8);

            const auto& B = u4.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 0.017639, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 0.017641, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 0.017643, 1.0e-8);

            const auto& mu = u4.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 0.01491e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 0.01490e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 0.01490e-3, 1.0e-8);
        }
    }

    {
        const auto& t2 = pvtg[1];

        // Padded to low pressure by inserting two new rows, one for p=p0=1
        // bar, and one for p=pLim=3.002 bar.
        BOOST_REQUIRE_EQUAL(t2.size(), std::size_t{4});

        {
            const auto& satTbl = t2.getSaturatedTable();

            BOOST_REQUIRE_EQUAL(satTbl.numRows(), std::size_t{4});
            BOOST_REQUIRE_EQUAL(satTbl.numColumns(), std::size_t{4});

            const auto& p = satTbl.getColumn(0);
            BOOST_CHECK_CLOSE(p[0],  1.0        *unit::barsa, 1.0e-8);
            BOOST_CHECK_CLOSE(p[1],  3.002416073*unit::barsa, 1.0e-8);
            BOOST_CHECK_CLOSE(p[2], 50.0        *unit::barsa, 1.0e-8);
            BOOST_CHECK_CLOSE(p[3], 70.0        *unit::barsa, 1.0e-8);

            const auto& rv = satTbl.getColumn(1);
            BOOST_CHECK_CLOSE(rv[0], 4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[1], 4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[2], 4.97e-6     , 1.0e-8);
            BOOST_CHECK_CLOSE(rv[3], 5.21e-6     , 1.0e-8);

            const auto& B = satTbl.getColumn(2);
            BOOST_CHECK_CLOSE(B[0], 1.1     , 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.0     , 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 0.024958, 1.0e-8);
            BOOST_CHECK_CLOSE(B[3], 0.017639, 1.0e-8);

            const auto& mu = satTbl.getColumn(3);
            constexpr auto cP = prefix::centi*unit::Poise;
            BOOST_CHECK_CLOSE(mu[0], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 0.01441*cP      , 1.0e-8);
            BOOST_CHECK_CLOSE(mu[3], 0.01491*cP      , 1.0e-8);
        }

        {
            const auto& u1 = t2.getUnderSaturatedTable(0);
            BOOST_REQUIRE_EQUAL(u1.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u1.numColumns(), std::size_t{3});

            const auto& rv = u1.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0],  4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[1],  1.916029e-06, 5.0e-7);
            BOOST_CHECK_CLOSE(rv[2], -5.639710e-07, 2.0e-6); // <-- Note: Negative

            const auto& B = u1.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.1, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.1, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.1, 1.0e-8);

            const auto& mu = u1.getColumn(2);
            constexpr auto cP = prefix::centi*unit::Poise;
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.63374795e-3*cP, 1.0e-7);
            BOOST_CHECK_CLOSE(mu[2], 2.63374795e-3*cP, 1.0e-7);
        }

        {
            const auto& u2 = t2.getUnderSaturatedTable(1);
            BOOST_REQUIRE_EQUAL(u2.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u2.numColumns(), std::size_t{3});

            const auto& rv = u2.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0],  4.406029e-06, 2.0e-7);
            BOOST_CHECK_CLOSE(rv[1],  1.916029e-06, 5.0e-7);
            BOOST_CHECK_CLOSE(rv[2], -5.639710e-07, 2.0e-6); // <-- Note: Negative

            const auto& B = u2.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 1.0, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 1.0, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 1.0, 1.0e-8);

            const auto& mu = u2.getColumn(2);
            constexpr auto cP = prefix::centi*unit::Poise;
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 2.63557694e-3*cP, 2.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 2.63374795e-3*cP, 1.0e-7);
            BOOST_CHECK_CLOSE(mu[2], 2.63374795e-3*cP, 1.0e-7);
        }

        {
            const auto& u3 = t2.getUnderSaturatedTable(2);
            BOOST_REQUIRE_EQUAL(u3.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u3.numColumns(), std::size_t{3});

            const auto& rv = u3.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0], 0.00000497, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[1], 0.00000248, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[2], 0.00000000, 1.0e-8);

            const auto& B = u3.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 0.024958, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 0.024958, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 0.024958, 1.0e-8);

            const auto& mu = u3.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 0.01441e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 0.01440e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 0.01440e-3, 1.0e-8);
        }

        {
            const auto& u4 = t2.getUnderSaturatedTable(3);
            BOOST_REQUIRE_EQUAL(u4.numRows(), std::size_t{3});
            BOOST_REQUIRE_EQUAL(u4.numColumns(), std::size_t{3});

            const auto& rv = u4.getColumn(0);
            BOOST_REQUIRE_EQUAL(rv.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(rv[0], 0.00000521, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[1], 0.00000261, 1.0e-8);
            BOOST_CHECK_CLOSE(rv[2], 0.00000000, 1.0e-8);

            const auto& B = u4.getColumn(1);
            BOOST_REQUIRE_EQUAL(B.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(B[0], 0.017639, 1.0e-8);
            BOOST_CHECK_CLOSE(B[1], 0.017641, 1.0e-8);
            BOOST_CHECK_CLOSE(B[2], 0.017643, 1.0e-8);

            const auto& mu = u4.getColumn(2);
            BOOST_REQUIRE_EQUAL(mu.size(), std::size_t{3});
            BOOST_CHECK_CLOSE(mu[0], 0.01491e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[1], 0.01490e-3, 1.0e-8);
            BOOST_CHECK_CLOSE(mu[2], 0.01490e-3, 1.0e-8);
        }
    }
}

BOOST_AUTO_TEST_CASE(CompositionalDefaultWaterPvt) {
    // Compositional runs default omitted water properties.
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
COMPS
3 /
TABDIMS
1 1 /
PROPS
END
)");

    const auto tmgr = Opm::TableManager { deck };

    const auto& pvtw = tmgr.getPvtwTable();
    BOOST_REQUIRE_EQUAL(pvtw.size(), std::size_t{1});
    BOOST_CHECK_CLOSE(pvtw[0].reference_pressure, 101325.0, 1.0e-10);
    BOOST_CHECK_CLOSE(pvtw[0].volume_factor, 1.0, 1.0e-10);
    BOOST_CHECK_CLOSE(pvtw[0].compressibility, 4.0e-5 / 101325.0, 1.0e-10);
    BOOST_CHECK_CLOSE(pvtw[0].viscosity, 0.3e-3, 1.0e-10);
    BOOST_CHECK_SMALL(pvtw[0].viscosibility, 1.0e-20);

    const auto& dens = tmgr.getDensityTable();
    BOOST_REQUIRE_EQUAL(dens.size(), std::size_t{1});
    BOOST_CHECK_CLOSE(dens[0].oil, 600.0, 1.0e-10);
    BOOST_CHECK_CLOSE(dens[0].water, 999.014, 1.0e-10);
    BOOST_CHECK_CLOSE(dens[0].gas, 1.0, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(NoDefaultWaterPvtOutsideCompositional) {
    // Black-oil runs must still supply their water properties explicitly.
    const auto blackoil = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER
TABDIMS
1 1 /
PROPS
END
)");
    const auto tm1 = Opm::TableManager { blackoil };
    BOOST_CHECK(tm1.getPvtwTable().empty());
    BOOST_CHECK(tm1.getDensityTable().empty());

    // GASWAT activates a water phase and therefore receives defaults.
    const auto gaswat = Opm::Parser{}.parseString(R"(RUNSPEC
GASWAT
COMPS
3 /
TABDIMS
1 1 /
PROPS
END
)");
    const auto tmGasWat = Opm::TableManager { gaswat };
    BOOST_REQUIRE_EQUAL(tmGasWat.getPvtwTable().size(), std::size_t{1});
    BOOST_CHECK_CLOSE(tmGasWat.getPvtwTable()[0].viscosity, 0.3e-3, 1.0e-10);
    BOOST_REQUIRE_EQUAL(tmGasWat.getDensityTable().size(), std::size_t{1});
    BOOST_CHECK_CLOSE(tmGasWat.getDensityTable()[0].water, 999.014, 1.0e-10);

    // No water phase means no water-property defaults.
    const auto nowater = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
COMPS
3 /
TABDIMS
1 1 /
PROPS
END
)");
    const auto tm2 = Opm::TableManager { nowater };
    BOOST_CHECK(tm2.getPvtwTable().empty());
    BOOST_CHECK(tm2.getDensityTable().empty());

    // The CO2/H2 storage and solution options bring their own water
    // properties, so a deck using them is left alone as well.
    for (const std::string option : { "CO2STORE", "CO2STOR", "H2STORE" }) {
        const auto deck = Opm::Parser{}.parseString("RUNSPEC\n"
                                                    "GASWAT\n"
                                                    + option + "\n"
                                                    "COMPS\n"
                                                    "3 /\n"
                                                    "TABDIMS\n"
                                                    "1 1 /\n"
                                                    "PROPS\n"
                                                    "END\n");

        const auto tm = Opm::TableManager { deck };
        BOOST_TEST_CONTEXT(option) {
            BOOST_CHECK(tm.getPvtwTable().empty());
            BOOST_CHECK(tm.getDensityTable().empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(NoDefaultWaterPvtWithCo2Store) {
    // The CO2 storage option with the water and gas phases spelled out instead
    // of through GASWAT.  The brine models supply the water properties, so this
    // deck needs neither PVTW nor DENSITY and must not be given defaults.
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
WATER
GAS
CO2STORE
COMPS
3 /
TABDIMS
1 1 /
PROPS
END
)");

    const auto tm = Opm::TableManager { deck };
    BOOST_CHECK(tm.getPvtwTable().empty());
    BOOST_CHECK(tm.getDensityTable().empty());
}

BOOST_AUTO_TEST_CASE(PvtwTable_Tests) {
    // PVT tables from opm-tests/model5/include/pvt_live_oil_dgas.ecl .
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER
TABDIMS
1 2 /
PROPS
DENSITY
   924.1      1026.0      1.03446 /
   924.1      1026.0      1.03446 /
PVTW
   79.0  1.02643  0.37876E-04  0.39831  0.74714E-04 /
/
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& pvtw = tmgr.getPvtwTable();
    BOOST_REQUIRE_EQUAL(pvtw.size(), std::size_t{2});

    {
        const auto& t1 = pvtw[0];
        BOOST_CHECK_CLOSE(t1.reference_pressure, 7.9e6, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.volume_factor, 1.02643, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.compressibility, 0.37876e-9, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.viscosity, 0.39831e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.viscosibility, 0.74714e-9, 1.0e-9);
    }

    {
        const auto& t2 = pvtw[1];
        BOOST_CHECK_CLOSE(t2.reference_pressure, 7.9e6, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.volume_factor, 1.02643, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.compressibility, 0.37876e-9, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.viscosity, 0.39831e-3, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.viscosibility, 0.74714e-9, 1.0e-9);
    }

    const auto& dens = tmgr.getDensityTable();
    BOOST_REQUIRE_EQUAL(dens.size(), std::size_t{2});

    {
        const auto& t1 = dens[0];
        BOOST_CHECK_CLOSE(t1.oil, 924.1, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.gas, 1.03446, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.water, 1026.0, 1.0e-8);
    }

    {
        const auto& t2 = dens[1];
        BOOST_CHECK_CLOSE(t2.oil, 924.1, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.gas, 1.03446, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.water, 1026.0, 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(DensityTable_Tests) {
    // PVT tables from opm-tests/model5/include/pvt_live_oil_dgas.ecl .
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER
TABDIMS
1 2 /
PROPS
DENSITY
   924.1  1026.0  1.03446 /
/ -- Copied from region 1
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& dens = tmgr.getDensityTable();
    BOOST_REQUIRE_EQUAL(dens.size(), std::size_t{2});

    {
        const auto& t1 = dens[0];
        BOOST_CHECK_CLOSE(t1.oil, 924.1, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.gas, 1.03446, 1.0e-8);
        BOOST_CHECK_CLOSE(t1.water, 1026.0, 1.0e-8);
    }

    {
        const auto& t2 = dens[1];
        BOOST_CHECK_CLOSE(t2.oil, 924.1, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.gas, 1.03446, 1.0e-8);
        BOOST_CHECK_CLOSE(t2.water, 1026.0, 1.0e-8);
    }
}

BOOST_AUTO_TEST_CASE(GravityTable_Tests) {
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER
TABDIMS
1 2 /
GRAVITY
  12.34 1.2 1.21 /
/ -- Copied from region 1
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& dens = tmgr.getDensityTable();
    BOOST_REQUIRE_EQUAL(dens.size(), std::size_t{2});

    {
        const auto& t1 = dens[0];
        BOOST_CHECK_CLOSE(  983.731924360, t1.oil  , 1.0e-8 );
        BOOST_CHECK_CLOSE( 1200.0        , t1.water, 1.0e-8 );
        BOOST_CHECK_CLOSE(    1.4762     , t1.gas  , 1.0e-8 );
    }

    {
        const auto& t2 = dens[1];
        BOOST_CHECK_CLOSE(  983.731924360, t2.oil  , 1.0e-8 );
        BOOST_CHECK_CLOSE( 1200.0        , t2.water, 1.0e-8 );
        BOOST_CHECK_CLOSE(    1.4762     , t2.gas  , 1.0e-8 );
    }
}

/**
 * Tests "happy path" for a VFPPROD table, i.e., when everything goes well
 */
BOOST_AUTO_TEST_CASE(VFPProdTable_happy_Test) {
    const char *deckData = "\
VFPPROD \n\
-- Table Depth  Rate   WFR   GFR   TAB ALQ    UNITS  BODY    \n\
-- ----- ----- ----- ----- ----- ----- --- -------- -----    \n\
      5  32.9  'LIQ' 'WCT' 'GOR' 'THP' ' ' 'METRIC' 'BHP'  / \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
7 11 /       \n\
-- WFR axis  \n\
13 17 /      \n\
-- GFR axis  \n\
19 23 /      \n\
-- ALQ axis  \n\
29 31 /      \n\
-- Table data with THP# WFR# GFR# ALQ# <values 1-num_rates> \n\
1 1 1 1 1.5 2.5 3.5 /    \n\
2 1 1 1 4.5 5.5 6.5 /    \n\
1 2 1 1 7.5 8.5 9.5 /    \n\
2 2 1 1 10.5 11.5 12.5 / \n\
1 1 2 1 13.5 14.5 15.5 / \n\
2 1 2 1 16.5 17.5 18.5 / \n\
1 2 2 1 19.5 20.5 21.5 / \n\
2 2 2 1 22.5 23.5 24.5 / \n\
1 1 1 2 25.5 26.5 27.5 / \n\
2 1 1 2 28.5 29.5 30.5 / \n\
1 2 1 2 31.5 32.5 33.5 / \n\
2 2 1 2 34.5 35.5 36.5 / \n\
1 1 2 2 37.5 38.5 39.5 / \n\
2 1 2 2 40.5 41.5 42.5 / \n\
1 2 2 2 43.5 44.5 45.5 / \n\
2 2 2 2 46.5 47.5 48.5 / \n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);
    auto units = Opm::UnitSystem::newMETRIC();
    const auto& vfpprodKeyword = deck["VFPPROD"].back();

    BOOST_CHECK_EQUAL(deck.count("VFPPROD"), 1U);

    Opm::VFPProdTable vfpprodTable(vfpprodKeyword, false, units);


    BOOST_CHECK_EQUAL(vfpprodTable.getTableNum(), 5);
    BOOST_CHECK_EQUAL(vfpprodTable.getDatumDepth(), 32.9);
    BOOST_CHECK(vfpprodTable.getFloType() == Opm::VFPProdTable::FLO_TYPE::FLO_LIQ);
    BOOST_CHECK(vfpprodTable.getWFRType() == Opm::VFPProdTable::WFR_TYPE::WFR_WCT);
    BOOST_CHECK(vfpprodTable.getGFRType() == Opm::VFPProdTable::GFR_TYPE::GFR_GOR);
    BOOST_CHECK(vfpprodTable.getALQType() == Opm::VFPProdTable::ALQ_TYPE::ALQ_UNDEF);

    //Flo axis
    {
        const std::vector<double>& flo = vfpprodTable.getFloAxis();
        BOOST_REQUIRE_EQUAL(flo.size(), 3U);

        //Unit of FLO is SM3/day, convert to SM3/second
        double conversion_factor = 1.0 / (60*60*24);
        BOOST_CHECK_EQUAL(flo[0], 1*conversion_factor);
        BOOST_CHECK_EQUAL(flo[1], 3*conversion_factor);
        BOOST_CHECK_EQUAL(flo[2], 5*conversion_factor);
    }

    //THP axis
    {
        const std::vector<double>& thp = vfpprodTable.getTHPAxis();
        BOOST_REQUIRE_EQUAL(thp.size(), 2U);

        //Unit of THP is barsa => convert to pascal
        double conversion_factor = 100000.0;
        BOOST_CHECK_EQUAL(thp[0], 7*conversion_factor);
        BOOST_CHECK_EQUAL(thp[1], 11*conversion_factor);
    }

    //WFR axis
    {
        const std::vector<double>& wfr = vfpprodTable.getWFRAxis();
        BOOST_REQUIRE_EQUAL(wfr.size(), 2U);

        //Unit of WFR is SM3/SM3
        BOOST_CHECK_EQUAL(wfr[0], 13);
        BOOST_CHECK_EQUAL(wfr[1], 17);
    }

    //GFR axis
    {
        const std::vector<double>& gfr = vfpprodTable.getGFRAxis();
        BOOST_REQUIRE_EQUAL(gfr.size(), 2U);

        //Unit of GFR is SM3/SM3
        BOOST_CHECK_EQUAL(gfr[0], 19);
        BOOST_CHECK_EQUAL(gfr[1], 23);
    }

    //ALQ axis
    {
        const std::vector<double>& alq = vfpprodTable.getALQAxis();
        BOOST_REQUIRE_EQUAL(alq.size(), 2U);

        //Unit of ALQ undefined
        BOOST_CHECK_EQUAL(alq[0], 29);
        BOOST_CHECK_EQUAL(alq[1], 31);
    }

    //The data itself
    {
        const auto size = vfpprodTable.shape();

        BOOST_CHECK_EQUAL(size[0], 2U);
        BOOST_CHECK_EQUAL(size[1], 2U);
        BOOST_CHECK_EQUAL(size[2], 2U);
        BOOST_CHECK_EQUAL(size[3], 2U);
        BOOST_CHECK_EQUAL(size[4], 3U);

        //Table given as BHP => barsa. Convert to pascal
        double conversion_factor = 100000.0;

        double index = 0.5;
        for (std::size_t a = 0; a < size[3]; ++a) {
            for (std::size_t g = 0;  g < size[2]; ++g) {
                for (std::size_t w = 0; w < size[1]; ++w) {
                    for (std::size_t t = 0; t < size[0]; ++t) {
                        for (std::size_t f = 0; f < size[4]; ++f) {
                            index += 1.0;
                            BOOST_CHECK_EQUAL(const_cast<const VFPProdTable&>(vfpprodTable)(t,w,g,a,f), index*conversion_factor);
                        }
                    }
                }
            }
        }
    }
}



/**
 * Checks that the VFPPROD table will succeed with a minimal set of
 * specified values.
 */
BOOST_AUTO_TEST_CASE(VFPProdTable_minimal_Test) {
    const char *deckData = "\
VFPPROD \n\
-- Table Depth  Rate   WFR   GFR      \n\
-- ----- ----- ----- ----- -----      \n\
      5  32.9  'LIQ' 'WCT' 'GOR'    / \n\
-- Rate axis \n\
1 /          \n\
-- THP axis  \n\
7 /          \n\
-- WFR axis  \n\
13 /         \n\
-- GFR axis  \n\
19 /         \n\
-- ALQ axis  \n\
29 /         \n\
-- Table data with THP# WFR# GFR# ALQ# <values 1-num_rates> \n\
1 1 1 1 1.5 /    \n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);
    const auto& vfpprodKeyword = deck["VFPPROD"].back();
    auto units = Opm::UnitSystem::newMETRIC();

    BOOST_CHECK_EQUAL(deck.count("VFPPROD"), 1U);

    Opm::VFPProdTable vfpprodTable(vfpprodKeyword, true , units);

    BOOST_CHECK_EQUAL(vfpprodTable.getTableNum(), 5);
    BOOST_CHECK_EQUAL(vfpprodTable.getDatumDepth(), 32.9);
    BOOST_CHECK(vfpprodTable.getFloType() == Opm::VFPProdTable::FLO_TYPE::FLO_LIQ);
    BOOST_CHECK(vfpprodTable.getWFRType() == Opm::VFPProdTable::WFR_TYPE::WFR_WCT);
    BOOST_CHECK(vfpprodTable.getGFRType() == Opm::VFPProdTable::GFR_TYPE::GFR_GOR);
    BOOST_CHECK(vfpprodTable.getALQType() == Opm::VFPProdTable::ALQ_TYPE::ALQ_GRAT);

    //Flo axis
    {
        const std::vector<double>& flo = vfpprodTable.getFloAxis();
        BOOST_REQUIRE_EQUAL(flo.size(), 1U);

        //Unit of FLO is SM3/day, convert to SM3/second
        double conversion_factor = 1.0 / (60*60*24);
        BOOST_CHECK_EQUAL(flo[0], 1*conversion_factor);
    }

    //THP axis
    {
        const std::vector<double>& thp = vfpprodTable.getTHPAxis();
        BOOST_REQUIRE_EQUAL(thp.size(), 1U);

        //Unit of THP is barsa => convert to pascal
        double conversion_factor = 100000.0;
        BOOST_CHECK_EQUAL(thp[0], 7*conversion_factor);
    }

    //WFR axis
    {
        const std::vector<double>& wfr = vfpprodTable.getWFRAxis();
        BOOST_REQUIRE_EQUAL(wfr.size(), 1U);

        //Unit of WFR is SM3/SM3
        BOOST_CHECK_EQUAL(wfr[0], 13);
    }

    //GFR axis
    {
        const std::vector<double>& gfr = vfpprodTable.getGFRAxis();
        BOOST_REQUIRE_EQUAL(gfr.size(), 1U);

        //Unit of GFR is SM3/SM3
        BOOST_CHECK_EQUAL(gfr[0], 19);
    }

    //ALQ axis. The table has been instantiated with gaslift_opt == true, which
    //implies that the ALQ_TYPE has been converted from ALQ_UNDEF to GRAT during
    //construction.
    {
        const std::vector<double>& alq = vfpprodTable.getALQAxis();
        BOOST_REQUIRE_EQUAL(alq.size(), 1U);

        const auto gas_surface_volume    = units.getDimension(UnitSystem::measure::gas_surface_volume).getSIScaling();
        const auto time                  = units.getDimension(UnitSystem::measure::time).getSIScaling();

        auto scaling_factor = gas_surface_volume / time;
        BOOST_CHECK_EQUAL(alq[0], 29 * scaling_factor);
    }

    //The data itself
    {
        const auto size = vfpprodTable.shape();

        //Table given as BHP => barsa. Convert to pascal
        double conversion_factor = 100000.0;

        BOOST_CHECK_EQUAL(size[0]*size[1]*size[2]*size[3]*size[4], 1U);
        BOOST_CHECK_EQUAL(const_cast<const VFPProdTable&>(vfpprodTable)(0,0,0,0,0), 1.5*conversion_factor);
    }
}

BOOST_AUTO_TEST_CASE(JFuncTestThrowingOnBrokenData) {
    auto deck = createSingleRecordDeckWithJFuncBrokenFlag();
    BOOST_CHECK_THROW(Opm::TableManager tm (deck), std::invalid_argument);

    auto deck2 = createSingleRecordDeckWithJFuncBrokenDirection();
    BOOST_CHECK_THROW(Opm::TableManager tm2 (deck2), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(JFuncTestThrowingGalore) {
    auto deck = createSingleRecordDeckWithVd();
    Opm::TableManager tables(deck);
    BOOST_CHECK(!tables.useJFunc());
    //TODO uncomment BOOST_CHECK_THROW(tables.getJFunc(), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(JFuncTest) {
    const auto deck = createSingleRecordDeckWithJFuncBoth();
    Opm::TableManager tables(deck);
    BOOST_CHECK(tables.useJFunc());

    const Opm::JFunc& jt = tables.getJFunc();
    BOOST_CHECK(jt.flag() == Opm::JFunc::Flag::BOTH);
    BOOST_CHECK_CLOSE(jt.owSurfaceTension(), 55.0, epsilon());
    BOOST_CHECK_CLOSE(jt.goSurfaceTension(), 88.0, epsilon());
    BOOST_CHECK_CLOSE(jt.alphaFactor(), 0.5, epsilon()); // default
    BOOST_CHECK_CLOSE(jt.betaFactor(),  0.5, epsilon());  // default
    BOOST_CHECK(jt.direction() == Opm::JFunc::Direction::XY); // default

    // full specification = WATER 2.7182 3.1416 0.6 0.7 Z
    const auto deck2 = createSingleRecordDeckWithFullJFunc();
    Opm::TableManager tables2(deck2);
    BOOST_CHECK(tables2.useJFunc());

    const auto& jt2 = tables2.getJFunc();
    BOOST_CHECK(jt2.flag() == Opm::JFunc::Flag::WATER);
    BOOST_CHECK_CLOSE(jt2.owSurfaceTension(), 2.7182, epsilon());
    BOOST_CHECK_THROW(jt2.goSurfaceTension(), std::invalid_argument);
    BOOST_CHECK_CLOSE(jt2.alphaFactor(), 0.6, epsilon()); // default
    BOOST_CHECK_CLOSE(jt2.betaFactor(),  0.7, epsilon());  // default
    BOOST_CHECK(jt2.direction() == Opm::JFunc::Direction::Z); // default
}



/**
 * Spot checks that the VFPPROD table will fail nicely when given invalid data
 */
BOOST_AUTO_TEST_CASE(VFPProdTable_sad_Test) {
    /**
     * Missing value in table
     */
    {
        const char *missing_values = "\
VFPPROD \n\
-- Table Depth  Rate   WFR   GFR      \n\
-- ----- ----- ----- ----- -----      \n\
      5  32.9  'LIQ' 'WCT' 'GOR'    / \n\
-- Rate axis \n\
1 2 /        \n\
-- THP axis  \n\
7 /          \n\
-- WFR axis  \n\
13 /         \n\
-- GFR axis  \n\
19 /         \n\
-- ALQ axis  \n\
29 /         \n\
-- Table data with THP# WFR# GFR# ALQ# <values 1-num_rates> \n\
-- Will fail, as rate axis requires two elements            \n\
1 1 1 1 1.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(missing_values);
        const auto& vfpprodKeyword = deck["VFPPROD"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPPROD"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpprodKeyword, false, units), std::invalid_argument);
    }



    /**
     * Missing items in header
     */
    {
        const char *missing_metadata = "\
VFPPROD \n\
-- Table Depth   \n\
-- ----- -----   \n\
      5  32.9  / \n\
-- Rate axis \n\
1 2 /        \n\
-- THP axis  \n\
7 /          \n\
-- WFR axis  \n\
13 /         \n\
-- GFR axis  \n\
19 /         \n\
-- ALQ axis  \n\
29 /         \n\
-- Table data with THP# WFR# GFR# ALQ# <values 1-num_rates> \n\
1 1 1 1 1.5 2.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(missing_metadata);
        const auto& vfpprodKeyword = deck["VFPPROD"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPPROD"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpprodKeyword, false, units), std::invalid_argument);
    }



    /**
     * Wrong items in header
     */
    {
        const char *wrong_metadata = "\
VFPPROD \n\
-- Table Depth   \n\
-- ----- -----   \n\
      5  32.9  'WCT' 'LIC' 'GARBAGE'    / \n\
-- Rate axis \n\
1 2 /        \n\
-- THP axis  \n\
7 /          \n\
-- WFR axis  \n\
13 /         \n\
-- GFR axis  \n\
19 /         \n\
-- ALQ axis  \n\
29 /         \n\
-- Table data with THP# WFR# GFR# ALQ# <values 1-num_rates> \n\
1 1 1 1 1.5 2.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(wrong_metadata);
        const auto& vfpprodKeyword = deck["VFPPROD"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPPROD"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpprodKeyword, false, units), std::invalid_argument);
    }



    /**
     * Wrong axes in header
     */
    {
        const char *missing_axes = "\
VFPPROD \n\
-- Table Depth   \n\
-- ----- -----   \n\
      5  32.9  'LIC' 'WCT' 'OGR'    / \n\
-- Rate axis \n\
1 2 /        \n\
-- THP axis  \n\
7 /          \n\
-- WFR axis  \n\
13 /         \n\
-- GFR axis  \n\
19 /         \n\
-- ALQ axis  \n\
-- Missing!  \n\
-- Table data with THP# WFR# GFR# ALQ# <values 1-num_rates> \n\
1 1 1 1 1.5 2.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(missing_axes);
        const auto& vfpprodKeyword = deck["VFPPROD"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPPROD"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpprodKeyword, false, units), std::invalid_argument);
    }
}

/**
 * Tests that VFPPROD tables with only one data record are handled correctly
 * matching  "constant delta pressure" sensitivity combinations
 */
BOOST_AUTO_TEST_CASE(VFPProdTable_single_line_Test) {
    const char *deckData = "\
VFPPROD \n\
-- Table Depth  Rate   WFR   GFR   TAB ALQ    UNITS  BODY    \n\
-- ----- ----- ----- ----- ----- ----- --- -------- -----    \n\
      5  32.9  'LIQ' 'WCT' 'GOR' 'THP' ' ' 'METRIC' 'BHP'  / \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
7 11 /       \n\
-- WFR axis  \n\
13 17 /      \n\
-- GFR axis  \n\
19 23 /      \n\
-- ALQ axis  \n\
29 31 /      \n\
-- Table data with THP# WFR# GFR# ALQ# <values 1-num_rates> \n\
-- Single data line: constant delta pressure will be used for missing combinations \n\
1 1 1 1 1.5 2.5 3.5 /    \n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);
    auto units = Opm::UnitSystem::newMETRIC();
    const auto& vfpprodKeyword = deck["VFPPROD"].back();

    BOOST_CHECK_EQUAL(deck.count("VFPPROD"), 1);

    Opm::VFPProdTable vfpprodTable(vfpprodKeyword, false, units);


    BOOST_CHECK_EQUAL(vfpprodTable.getTableNum(), 5);
    BOOST_CHECK_EQUAL(vfpprodTable.getDatumDepth(), 32.9);
    BOOST_CHECK(vfpprodTable.getFloType() == Opm::VFPProdTable::FLO_TYPE::FLO_LIQ);
    BOOST_CHECK(vfpprodTable.getWFRType() == Opm::VFPProdTable::WFR_TYPE::WFR_WCT);
    BOOST_CHECK(vfpprodTable.getGFRType() == Opm::VFPProdTable::GFR_TYPE::GFR_GOR);
    BOOST_CHECK(vfpprodTable.getALQType() == Opm::VFPProdTable::ALQ_TYPE::ALQ_UNDEF);

    //Flo axis
    {
        const std::vector<double>& flo = vfpprodTable.getFloAxis();
        BOOST_REQUIRE_EQUAL(flo.size(), 3);

        //Unit of FLO is SM3/day, convert to SM3/second
        double conversion_factor = 1.0 / (60*60*24);
        BOOST_CHECK_CLOSE(flo[0], 1.0 * conversion_factor, 1e-6);
        BOOST_CHECK_CLOSE(flo[1], 3.0 * conversion_factor, 1e-6);
        BOOST_CHECK_CLOSE(flo[2], 5.0 * conversion_factor, 1e-6);
    }

    //THP axis
    {
        const std::vector<double>& thp = vfpprodTable.getTHPAxis();
        BOOST_REQUIRE_EQUAL(thp.size(), 2);

        //Unit of THP is barsa => convert to pascal
        BOOST_CHECK_CLOSE(thp[0], 7.0 * unit::barsa, 1e-6);
        BOOST_CHECK_CLOSE(thp[1], 11.0 * unit::barsa, 1e-6);
    }

    //WFR axis
    {
        const std::vector<double>& wfr = vfpprodTable.getWFRAxis();
        BOOST_REQUIRE_EQUAL(wfr.size(), 2);

        //Unit of WFR is SM3/SM3
        BOOST_CHECK_CLOSE(wfr[0], 13.0, 1e-12);
        BOOST_CHECK_CLOSE(wfr[1], 17.0, 1e-12);
    }

    //GFR axis
    {
        const std::vector<double>& gfr = vfpprodTable.getGFRAxis();
        BOOST_REQUIRE_EQUAL(gfr.size(), 2);

        //Unit of GFR is SM3/SM3
        BOOST_CHECK_CLOSE(gfr[0], 19.0, 1e-12);
        BOOST_CHECK_CLOSE(gfr[1], 23.0, 1e-12);
    }

    //ALQ axis
    {
        const std::vector<double>& alq = vfpprodTable.getALQAxis();
        BOOST_REQUIRE_EQUAL(alq.size(), 2);

        //Unit of ALQ undefined
        BOOST_CHECK_CLOSE(alq[0], 29.0, 1e-12);
        BOOST_CHECK_CLOSE(alq[1], 31.0, 1e-12);
    }

    //The data itself - should be filled for all combinations
    {
        const auto size = vfpprodTable.shape();

        BOOST_CHECK_EQUAL(size[0], 2u);
        BOOST_CHECK_EQUAL(size[1], 2u);
        BOOST_CHECK_EQUAL(size[2], 2u);
        BOOST_CHECK_EQUAL(size[3], 2u);
        BOOST_CHECK_EQUAL(size[4], 3u);

        // Extract axes
        const auto& thpAxis = vfpprodTable.getTHPAxis();

        // Baseline values: the single input row corresponds to index 0 along sensitivity dims
        // baselineBhp[f] is BHP at THP index 0, WFR index 0, GFR index 0, ALQ index 0 for flow f
        std::vector<double> baselineBhp(size[4]);
        for (std::size_t iflo = 0; iflo < size[4]; ++iflo) {
            baselineBhp[iflo] = vfpprodTable(0, 0, 0, 0, iflo);
        }

        // Compute delta for each flow: delta = baselineBhp - THP_at_index0
        std::vector<double> deltaBhp(size[4]);
        for (std::size_t iflo = 0; iflo < size[4]; ++iflo) {
            deltaBhp[iflo] = baselineBhp[iflo] - thpAxis[0];
        }

        // Now enumerate all combinations and check the value is THP + delta (replicated across sensitivity dims)
        for (std::size_t a = 0; a < size[3]; ++a) {
            for (std::size_t g = 0; g < size[2]; ++g) {
                for (std::size_t w = 0; w < size[1]; ++w) {
                    for (std::size_t t = 0; t < size[0]; ++t) {
                        for (std::size_t f = 0; f < size[4]; ++f) {
                            // EXACT SAME as happy test
                            const double actual = vfpprodTable(t, w, g, a, f);
                            const double expected = thpAxis[t] + deltaBhp[f];
                            BOOST_CHECK_CLOSE(actual, expected, 1e-6);
                        }
                    }
                }
            }
        }
    }
}

/**
 * Tests constant delta pressure calculation for a simple single-line VFPPROD table.
 * This is a MINIMAL test focusing ONLY on the mathematical calculation.
 * - Simpler axes: 2 THP × 1 WFR × 1 GFR × 1 ALQ × 3 Flow = 6 total values
 */
BOOST_AUTO_TEST_CASE(VFPProdTable_single_line_simple_Test) {
    // MINIMAL CASE: Single-line table, only THP dimension needs expansion
    // All other dimensions (WFR, GFR, ALQ) have single values
    const char *deckData = "\
VFPPROD\n\
 1 1000 'LIQ' 'WCT' 'GOR' /\n\
   100.0   500.0   1000.0   /\n\
   100.0   200.0   /\n\
   0.0     /\n\
   0.0     /\n\
   0.0     /\n\
   1 1 1 1   150.0   250.0   350.0   /\n\
/\n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);
    auto units = Opm::UnitSystem::newMETRIC();
    const auto& vfpprodKeyword = deck["VFPPROD"].back();

    // Should NOT throw - single-line tables are now supported
    Opm::VFPProdTable vfpprodTable(vfpprodKeyword, false, units);

    // TEST 1: Verify constant delta pressure calculation for EACH flow rate independently
    // ---------------------------------------------------------
    // Formula: BHP(THP2) = THP2 + (BHP(THP1) - THP1)
    // ---------------------------------------------------------

    // For flow=100.0 (index 0):
    //   delta = 150.0 - 100.0 = 50.0
    //   BHP at THP=200.0: 200.0 + 50.0 = 250.0
    // Tests: vfpprodTable(THP_index=1, WFR_index=0, GFR_index=0, ALQ_index=0, Flow_index=0)
    BOOST_CHECK_CLOSE(vfpprodTable(1, 0, 0, 0, 0), 250.0 * unit::barsa, 0.001);

    // For flow=500.0 (index 1):
    //   delta = 250.0 - 100.0 = 150.0
    //   BHP at THP=200.0: 200.0 + 150.0 = 350.0
    BOOST_CHECK_CLOSE(vfpprodTable(1, 0, 0, 0, 1), 350.0 * unit::barsa, 0.001);

    // For flow=1000.0 (index 2):
    //   delta = 350.0 - 100.0 = 250.0
    //   BHP at THP=200.0: 200.0 + 250.0 = 450.0
     BOOST_CHECK_CLOSE(vfpprodTable(1, 0, 0, 0, 2), 450.0 * unit::barsa, 0.001);
}

/**
 * Tests that partial sparse tables (more than 1 but not all records) still fail.
 * Only single-line tables should be supported with constant delta pressure.
 */
BOOST_AUTO_TEST_CASE(VFPProdTable_partial_sparse_should_fail_Test) {
    // Partial table: Needs 4 lines (2 THP × 2 ALQ), provides only 2 lines
    const char *missing_values = "\
VFPPROD\n\
 1 1000 'GAS' 'WGR' 'GOR' /\n\
   1000.0  /\n\
   100.0   200.0   /\n\
   0.0     /\n\
   0.0     /\n\
   0.0     50000.0  /\n\
-- Only 2 of 4 required lines\n\
   1 1 1 1   150.0   /\n\
   2 1 1 1   250.0   /\n\
/\n";

    Opm::Parser parser;
    auto deck = parser.parseString(missing_values);
    auto units = Opm::UnitSystem::newMETRIC();
    const auto& vfpprodKeyword = deck["VFPPROD"].back();

    // Should fail because 4 entries are required while we provide 2
    // Only single-line tables get special constant delta pressure handling
    BOOST_CHECK_THROW(Opm::VFPProdTable(vfpprodKeyword, false, units), std::invalid_argument);
}




/**
 * Tests "happy path" for a VFPPROD table, i.e., when everything goes well
 */
BOOST_AUTO_TEST_CASE(VFPInjTable_happy_Test) {
    const char *deckData = "\
VFPINJ \n\
-- Table Depth  Rate   TAB  UNITS  BODY    \n\
-- ----- ----- ----- ----- ------ -----    \n\
       5  32.9   WAT   THP METRIC   BHP /  \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
7 11 /       \n\
-- Table data with THP# <values 1-num_rates> \n\
1 1.5 2.5 3.5 /    \n\
2 4.5 5.5 6.5 /    \n";

    Opm::Parser parser;
    auto deck = parser.parseString(deckData);
    const auto& vfpprodKeyword = deck["VFPINJ"].back();
    auto units = Opm::UnitSystem::newMETRIC();

    BOOST_CHECK_EQUAL(deck.count("VFPINJ"), 1U);

    Opm::VFPInjTable vfpinjTable(vfpprodKeyword, units);

    BOOST_CHECK_EQUAL(vfpinjTable.getTableNum(), 5);
    BOOST_CHECK_EQUAL(vfpinjTable.getDatumDepth(), 32.9);
    BOOST_CHECK(vfpinjTable.getFloType() == Opm::VFPInjTable::FLO_TYPE::FLO_WAT);

    //Flo axis
    {
        const std::vector<double>& flo = vfpinjTable.getFloAxis();
        BOOST_REQUIRE_EQUAL(flo.size(), 3U);

        //Unit of FLO is SM3/day, convert to SM3/second
        double conversion_factor = 1.0 / (60*60*24);
        BOOST_CHECK_EQUAL(flo[0], 1*conversion_factor);
        BOOST_CHECK_EQUAL(flo[1], 3*conversion_factor);
        BOOST_CHECK_EQUAL(flo[2], 5*conversion_factor);
    }

    //THP axis
    {
        const std::vector<double>& thp = vfpinjTable.getTHPAxis();
        BOOST_REQUIRE_EQUAL(thp.size(), 2U);

        //Unit of THP is barsa => convert to pascal
        double conversion_factor = 100000.0;
        BOOST_CHECK_EQUAL(thp[0], 7*conversion_factor);
        BOOST_CHECK_EQUAL(thp[1], 11*conversion_factor);
    }

    //The data itself
    {
        const auto size = vfpinjTable.shape();

        BOOST_CHECK_EQUAL(size[0], 2U);
        BOOST_CHECK_EQUAL(size[1], 3U);

        //Table given as BHP => barsa. Convert to pascal
        double conversion_factor = 100000.0;

        double index = 0.5;
        for (std::size_t t = 0; t < size[0]; ++t) {
            for (std::size_t f = 0; f < size[1]; ++f) {
                index += 1.0;
                BOOST_CHECK_EQUAL(const_cast<const VFPInjTable&>(vfpinjTable)(t,f), index*conversion_factor);
            }
        }
    }
}











BOOST_AUTO_TEST_CASE(TestTableContainer) {
    auto deck = createSingleRecordDeck();
    Opm::TableManager tables( deck );
    BOOST_CHECK_EQUAL( false , tables.hasTables("SGOF") );
    BOOST_CHECK_EQUAL( false , tables.hasTables("STUPID") );

    BOOST_CHECK_THROW( tables.getTables("STUPID") , std::invalid_argument);
    BOOST_CHECK_THROW( tables["STUPID"] , std::invalid_argument);
}

/**
 * Spot checks that the VFPPROD table will fail nicely when given invalid data
 */
BOOST_AUTO_TEST_CASE(VFPInjTable_sad_Test) {
    /**
     * Missing value in table
     */
    {
        const char *missing_values = "\
VFPINJ \n\
-- Table Depth  Rate   TAB  UNITS  BODY    \n\
-- ----- ----- ----- ----- ------ -----    \n\
       5  32.9   WAT   THP METRIC   BHP /  \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
7 11 /       \n\
-- Table data with THP# <values 1-num_rates> \n\
-- Will fail, as rate axis requires three elements  \n\
1 1.5 2.5 /    \n\
2 4.5 5.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(missing_values);
        const auto& vfpinjKeyword = deck["VFPINJ"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPINJ"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpinjKeyword, false, units), std::invalid_argument);
    }



    /**
     * Missing value in table #2
     */
    {
        const char *missing_values = "\
VFPINJ \n\
-- Table Depth  Rate   TAB  UNITS  BODY    \n\
-- ----- ----- ----- ----- ------ -----    \n\
       5  32.9   WAT   THP METRIC   BHP /  \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
7 11 /       \n\
-- Table data with THP# <values 1-num_rates> \n\
-- Will fail, as two entries are required                   \n\
1 1.5 2.5 3.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(missing_values);
        const auto& vfpinjKeyword = deck["VFPINJ"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPINJ"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpinjKeyword, false, units), std::invalid_argument);
    }


    /**
     * Missing items in header
     */
    {
        const char *missing_metadata = "\
VFPINJ \n\
-- Table Depth      \n\
-- ----- -----      \n\
       5  32.9   /  \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
7 11 /       \n\
-- Table data with THP# <values 1-num_rates> \n\
1 1.5 2.5 3.5 /    \n\
2 4.5 5.5 6.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(missing_metadata);
        const auto& vfpinjKeyword = deck["VFPINJ"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPINJ"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpinjKeyword, false, units), std::invalid_argument);
    }



    /**
     * Wrong items in header
     */
    {
        const char *wrong_metadata = "\
VFPINJ \n\
-- Table Depth  Rate   TAB  UNITS  BODY    \n\
-- ----- ----- ----- ----- ------ -----    \n\
       5  32.9   GOR   BHP    FOO  GAGA /  \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
7 11 /       \n\
-- Table data with THP# <values 1-num_rates> \n\
1 1.5 2.5 3.5 /    \n\
2 4.5 5.5 6.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(wrong_metadata);
        const auto& vfpinjKeyword = deck["VFPINJ"].back();
        auto units(Opm::UnitSystem::newMETRIC());
        BOOST_CHECK_EQUAL(deck.count("VFPINJ"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpinjKeyword, false, units), std::invalid_argument);
    }



    /**
     * Wrong axes in header
     */
    {
        const char *missing_axes = "\
VFPINJ \n\
-- Table Depth  Rate   TAB  UNITS  BODY    \n\
-- ----- ----- ----- ----- ------ -----    \n\
       5  32.9   WAT   THP METRIC   BHP /  \n\
-- Rate axis \n\
1 3 5 /      \n\
-- THP axis  \n\
-- Missing!  \n\
-- Table data with THP# <values 1-num_rates> \n\
1 1.5 2.5 3.5 /    \n\
2 4.5 5.5 6.5 /    \n";

        Opm::Parser parser;
        auto deck = parser.parseString(missing_axes);
        const auto& vfpinjKeyword = deck["VFPINJ"].back();
        auto units = Opm::UnitSystem::newMETRIC();
        BOOST_CHECK_EQUAL(deck.count("VFPINJ"), 1U);

        BOOST_CHECK_THROW(Opm::VFPProdTable(vfpinjKeyword, false, units), std::invalid_argument);
    }
}


BOOST_AUTO_TEST_CASE( TestPLYMWINJ ) {
    const char *inputstring =
        "PLYMWINJ \n"
        "   2   /    -- table number \n"
        "   0.0     200.0   800.0   / -- throughput values \n"
        "   0.0     1.0   2.0  3.0  / -- velocity values \n"
        "   -- the rest will be the polymer molecular weight \n"
        "   -- each row corresponds to one sample points in the throughput direction \n"
        "   20.    19.   18.   16. /\n"
        "   20.    16.   14.   12. /\n"
        "   20.    12.   8.    4. /\n"
        "/\n"
        "PLYMWINJ \n"
        "   3   /    -- table number \n"
        "   0.0     100.0  / -- throughput values \n"
        "   0.0     1.0   2.0  / -- velocity values \n"
        "   -- the rest will be the polymer molecular weight \n"
        "   -- each row corresponds to one sample points in the throughput direction \n"
        "   20.    19.   18.   /\n"
        "   20.    16.   14.   /\n"
        "/\n";

    Opm::Parser parser;
    const Opm::Deck deck = parser.parseString(inputstring);
    const Opm::TableManager tables( deck );
    const auto& plymwinjtables = tables.getPlymwinjTables();

    BOOST_CHECK_EQUAL( plymwinjtables.size(), 2U );

    BOOST_CHECK( plymwinjtables.find(1) == plymwinjtables.end() );

    {
        const auto searchtable2 = plymwinjtables.find(2);
        BOOST_CHECK( searchtable2 != plymwinjtables.end() );
        const auto& table2 = searchtable2->second;
        BOOST_CHECK_EQUAL( searchtable2->first, table2.getTableNumber() );
        BOOST_CHECK_EQUAL( table2.getTableNumber(), 2 );

        const std::vector<double>& throughputs = table2.getThroughputs();
        BOOST_CHECK_EQUAL( throughputs.size(), 3U );
        BOOST_CHECK_EQUAL( throughputs[1], 200.0 );
        const std::vector<double>& velocities = table2.getVelocities();
        BOOST_CHECK_EQUAL( velocities.size(), 4U );
        constexpr double dayinseconds = 86400.;
        BOOST_CHECK_EQUAL( velocities[2], 2.0 / dayinseconds );
        const std::vector<std::vector<double>>& mwdata = table2.getMoleWeights();

        BOOST_CHECK_EQUAL( mwdata.size(), throughputs.size() );
        for (const auto& data : mwdata) {
            BOOST_CHECK_EQUAL( data.size(), velocities.size() );
        }
        BOOST_CHECK_EQUAL(mwdata[2][3], 4.0);
        BOOST_CHECK_EQUAL(mwdata[1][1], 16.0);
    }

    {
        const auto searchtable3 = plymwinjtables.find(3);
        BOOST_CHECK( searchtable3 != plymwinjtables.end() );
        const auto& table3 = searchtable3->second;
        BOOST_CHECK_EQUAL( searchtable3->first, table3.getTableNumber() );
        BOOST_CHECK_EQUAL( table3.getTableNumber(), 3 );

        const std::vector<double>& throughputs = table3.getThroughputs();
        BOOST_CHECK_EQUAL( throughputs.size(), 2U );
        BOOST_CHECK_EQUAL( throughputs[1], 100.0 );
        const std::vector<double>& velocities = table3.getVelocities();
        BOOST_CHECK_EQUAL( velocities.size(), 3U );
        constexpr double dayinseconds = 86400.;
        BOOST_CHECK_EQUAL( velocities[2], 2.0 / dayinseconds );
        const std::vector<std::vector<double>>& mwdata = table3.getMoleWeights();

        BOOST_CHECK_EQUAL( mwdata.size(), throughputs.size() );
        for (const auto& data : mwdata) {
            BOOST_CHECK_EQUAL( data.size(), velocities.size() );
        }
        BOOST_CHECK_EQUAL(mwdata[1][2], 14.0);
        BOOST_CHECK_EQUAL(mwdata[0][0], 20.0);
    }
}

BOOST_AUTO_TEST_CASE( TestSKPRWAT ) {
    const char *inputstring =
        "SKPRWAT \n"
        "   1   /    -- table number \n"
        "   0.0     200.0   800.0   / -- throughput values \n"
        "   0.0     1.0   2.0  3.0  / -- velocity values \n"
        "   -- the rest will be the skin pressure \n"
        "   -- each row corresponds to one sample points in the throughput direction \n"
        "   20.    19.   18.   16. /\n"
        "   20.    16.   14.   12. /\n"
        "   20.    12.   8.    4. /\n"
        "/\n"
        "SKPRWAT \n"
        "   2   /    -- table number \n"
        "   0.0     100.0  / -- throughput values \n"
        "   0.0     1.0   2.0  / -- velocity values \n"
        "   -- the rest will be the skin pressure \n"
        "   -- each row corresponds to one sample points in the throughput direction \n"
        "   20.    19.   18.   /\n"
        "   20.    16.   14.   /\n"
        "/\n";



    Opm::Parser parser;
    const Opm::Deck deck = parser.parseString(inputstring);
    const Opm::TableManager tables( deck );
    const auto& skprwattables = tables.getSkprwatTables();

    BOOST_CHECK_EQUAL( skprwattables.size(), 2U );

    BOOST_CHECK( skprwattables.find(3) == skprwattables.end() );

    {
        const auto searchtable1 = skprwattables.find(1);
        BOOST_CHECK( searchtable1 != skprwattables.end() );
        const auto& table1 = searchtable1->second;
        BOOST_CHECK_EQUAL( searchtable1->first, table1.getTableNumber() );
        BOOST_CHECK_EQUAL( table1.getTableNumber(), 1 );

        const std::vector<double>& throughputs = table1.getThroughputs();
        BOOST_CHECK_EQUAL( throughputs.size(), 3U );
        BOOST_CHECK_EQUAL( throughputs[1], 200.0 );
        const std::vector<double>& velocities = table1.getVelocities();
        BOOST_CHECK_EQUAL( velocities.size(), 4U );
        constexpr double dayinseconds = 86400.;
        BOOST_CHECK_EQUAL( velocities[2], 2.0 / dayinseconds );
        const std::vector<std::vector<double>>& skindata = table1.getSkinPressures();

        BOOST_CHECK_EQUAL( skindata.size(), throughputs.size() );
        for (const auto& data : skindata) {
            BOOST_CHECK_EQUAL( data.size(), velocities.size() );
        }
        constexpr double barsa = 1.0e5;
        BOOST_CHECK_EQUAL(skindata[2][3], 4.0 * barsa);
        BOOST_CHECK_EQUAL(skindata[1][1], 16.0 * barsa);
    }

    {
        const auto searchtable2 = skprwattables.find(2);
        BOOST_CHECK( searchtable2 != skprwattables.end() );
        const auto& table2 = searchtable2->second;
        BOOST_CHECK_EQUAL( searchtable2->first, table2.getTableNumber() );
        BOOST_CHECK_EQUAL( table2.getTableNumber(), 2 );

        const std::vector<double>& throughputs = table2.getThroughputs();
        BOOST_CHECK_EQUAL( throughputs.size(), 2U );
        BOOST_CHECK_EQUAL( throughputs[1], 100.0 );
        const std::vector<double>& velocities = table2.getVelocities();
        BOOST_CHECK_EQUAL( velocities.size(), 3U );
        constexpr double dayinseconds = 86400.;
        BOOST_CHECK_EQUAL( velocities[2], 2.0 / dayinseconds );
        const std::vector<std::vector<double>>& skindata = table2.getSkinPressures();

        BOOST_CHECK_EQUAL( skindata.size(), throughputs.size() );
        for (const auto& data : skindata) {
            BOOST_CHECK_EQUAL( data.size(), velocities.size() );
        }
        constexpr double barsa = 1.0e5;
        BOOST_CHECK_EQUAL(skindata[1][2], 14.0 * barsa);
        BOOST_CHECK_EQUAL(skindata[0][0], 20.0 * barsa);
    }
}

BOOST_AUTO_TEST_CASE( TestSKPRPOLY ) {
    const char *inputstring =
        "SKPRPOLY \n"
        "   1   2.0 /    -- table number & reference concentration \n"
        "   0.0     200.0   800.0   / -- throughput values \n"
        "   0.0     1.0   2.0  3.0  / -- velocity values \n"
        "   -- the rest will be the skin pressure \n"
        "   -- each row corresponds to one sample points in the throughput direction \n"
        "   20.    19.   18.   16. /\n"
        "   20.    16.   14.   12. /\n"
        "   20.    12.   8.    4. /\n"
        "/\n"
        "SKPRPOLY \n"
        "   2   3.0 /    -- table number & reference concentration \n"
        "   0.0     100.0  / -- throughput values \n"
        "   0.0     1.0   2.0  / -- velocity values \n"
        "   -- the rest will be the skin pressure \n"
        "   -- each row corresponds to one sample points in the throughput direction \n"
        "   20.    19.   18.   /\n"
        "   20.    16.   14.   /\n"
        "/\n";

    Opm::Parser parser;
    const Opm::Deck deck = parser.parseString(inputstring);
    const Opm::TableManager tables( deck );
    const auto& skprpolytables = tables.getSkprpolyTables();

    BOOST_CHECK_EQUAL( skprpolytables.size(), 2U );

    BOOST_CHECK( skprpolytables.find(4) == skprpolytables.end() );

    {
        const auto searchtable1 = skprpolytables.find(1);
        BOOST_CHECK( searchtable1 != skprpolytables.end() );
        const auto& table1 = searchtable1->second;
        BOOST_CHECK_EQUAL( searchtable1->first, table1.getTableNumber() );
        BOOST_CHECK_EQUAL( table1.getTableNumber(), 1 );

        BOOST_CHECK_EQUAL( table1.referenceConcentration(), 2.0 );
        const std::vector<double>& throughputs = table1.getThroughputs();
        BOOST_CHECK_EQUAL( throughputs.size(), 3U );
        BOOST_CHECK_EQUAL( throughputs[1], 200.0 );
        const std::vector<double>& velocities = table1.getVelocities();
        BOOST_CHECK_EQUAL( velocities.size(), 4U );
        constexpr double dayinseconds = 86400.;
        BOOST_CHECK_EQUAL( velocities[2], 2.0 / dayinseconds );
        const std::vector<std::vector<double>>& skindata = table1.getSkinPressures();

        BOOST_CHECK_EQUAL( skindata.size(), throughputs.size() );
        for (const auto& data : skindata) {
            BOOST_CHECK_EQUAL( data.size(), velocities.size() );
        }
        constexpr double barsa = 1.0e5;
        BOOST_CHECK_EQUAL(skindata[2][3], 4.0 * barsa);
        BOOST_CHECK_EQUAL(skindata[1][1], 16.0 * barsa);
    }

    {
        const auto searchtable2 = skprpolytables.find(2);
        BOOST_CHECK( searchtable2 != skprpolytables.end() );
        const auto& table2 = searchtable2->second;
        BOOST_CHECK_EQUAL( searchtable2->first, table2.getTableNumber() );
        BOOST_CHECK_EQUAL( table2.getTableNumber(), 2 );

        BOOST_CHECK_EQUAL( table2.referenceConcentration(), 3.0 );
        const std::vector<double>& throughputs = table2.getThroughputs();
        BOOST_CHECK_EQUAL( throughputs.size(), 2U );
        BOOST_CHECK_EQUAL( throughputs[1], 100.0 );
        const std::vector<double>& velocities = table2.getVelocities();
        BOOST_CHECK_EQUAL( velocities.size(), 3U );
        constexpr double dayinseconds = 86400.;
        BOOST_CHECK_EQUAL( velocities[2], 2.0 / dayinseconds );
        const std::vector<std::vector<double>>& skindata = table2.getSkinPressures();

        BOOST_CHECK_EQUAL( skindata.size(), throughputs.size() );
        for (const auto& data : skindata) {
            BOOST_CHECK_EQUAL( data.size(), velocities.size() );
        }
        constexpr double barsa = 1.0e5;
        BOOST_CHECK_EQUAL(skindata[1][2], 14.0 * barsa);
        BOOST_CHECK_EQUAL(skindata[0][0], 20.0 * barsa);
    }
}

BOOST_AUTO_TEST_CASE( TestPLYROCK ) {
    const char *data =
        "TABDIMS\n"
        "  2 /\n"
        "\n"
        "PLYROCK\n"
        " 1 2 3 4 5 /\n"
        " 10 20 30 40 50 /\n";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    const Opm::TableContainer& plyrock = tables.getPlyrockTables();

    BOOST_CHECK_EQUAL( plyrock.size() , 2U ) ;
    const Opm::PlyrockTable& table0 = plyrock.getTable<Opm::PlyrockTable>(0);
    const Opm::PlyrockTable& table1 = plyrock.getTable<Opm::PlyrockTable>(1);

    BOOST_CHECK_EQUAL( table0.numColumns() , 5U );
    BOOST_CHECK_EQUAL( table0.getDeadPoreVolumeColumn()[0] , 1.0 );
    BOOST_CHECK_EQUAL( table0.getMaxAdsorbtionColumn()[0] , 5.0 );

    BOOST_CHECK_EQUAL( table1.numColumns() , 5U );
    BOOST_CHECK_EQUAL( table1.getDeadPoreVolumeColumn()[0] , 10.0 );
    BOOST_CHECK_EQUAL( table1.getMaxAdsorbtionColumn()[0] , 50.0 );
}


BOOST_AUTO_TEST_CASE( TestPLYMAX ) {
    const char *data =
        "REGDIMS\n"
        "  9* 2 /\n"
        "\n"
        "PLYMAX\n"
        " 1 2 /\n"
        " 10 20 /\n";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    const Opm::TableContainer& plymax = tables.getPlymaxTables();

    BOOST_CHECK_EQUAL( plymax.size() , 2U ) ;
    const Opm::PlymaxTable& table0 = plymax.getTable<Opm::PlymaxTable>(0);
    const Opm::PlymaxTable& table1 = plymax.getTable<Opm::PlymaxTable>(1);

    BOOST_CHECK_EQUAL( table0.numColumns() , 2U );
    BOOST_CHECK_EQUAL( table0.getPolymerConcentrationColumn()[0] , 1.0 );
    BOOST_CHECK_EQUAL( table0.getMaxPolymerConcentrationColumn()[0] , 2.0 );

    BOOST_CHECK_EQUAL( table1.numColumns() , 2U );
    BOOST_CHECK_EQUAL( table1.getPolymerConcentrationColumn()[0] , 10.0 );
    BOOST_CHECK_EQUAL( table1.getMaxPolymerConcentrationColumn()[0] , 20.0 );
}

BOOST_AUTO_TEST_CASE( TestParseDENSITY ) {
    const std::string data = R"(
      TABDIMS
        1* 1 /

      DENSITY
        1.1 1.2 1.3 /
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    const auto& density = tables.getDensityTable();
    BOOST_CHECK_EQUAL( 1.1, density[0].oil );
    BOOST_CHECK_EQUAL( 1.2, density[0].water );
    BOOST_CHECK_EQUAL( 1.3, density[0].gas );
}

BOOST_AUTO_TEST_CASE( TestParseGRAVITY ) {
    const auto deck = Parser{}.parseString(R"(RUNSPEC
TABDIMS
  1* 1 /

GRAVITY
  12.34 1.2 1.21 /

END
)");

    const auto tables = Opm::TableManager { deck };
    const auto& density = tables.getDensityTable();

    BOOST_CHECK_CLOSE(  983.731924360, density[0].oil  , 1.0e-8 );
    BOOST_CHECK_CLOSE( 1200.0        , density[0].water, 1.0e-8 );
    BOOST_CHECK_CLOSE(    1.4762     , density[0].gas  , 1.0e-8 );
}

BOOST_AUTO_TEST_CASE( TestParseDIFFC ) {
    const std::string data = R"(
      TABDIMS
        1* 1 /

      DIFFC
        1.1 1.2 1.3 1.4 1.5 1.6 1* 1.8/
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    const auto& diffc = tables.getDiffusionCoefficientTable();
    double conversion_factor = (60*60*24);
    BOOST_CHECK_EQUAL( 1.1, diffc[0].oil_mw );
    BOOST_CHECK_EQUAL( 1.2, diffc[0].gas_mw );
    BOOST_CHECK_CLOSE( 1.3, diffc[0].gas_in_gas*conversion_factor, epsilon());
    BOOST_CHECK_CLOSE( 1.4, diffc[0].oil_in_gas*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.5, diffc[0].gas_in_oil*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.6, diffc[0].oil_in_oil*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 0.0, diffc[0].gas_in_oil_cross_phase*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.8, diffc[0].oil_in_oil_cross_phase*conversion_factor, epsilon() );
}


BOOST_AUTO_TEST_CASE( TestParseDIFFCWATGAS ) {
    const std::string data = R"(
      GAS
      WATER
      TABDIMS
        1* 1 /

      DIFFCWAT
        1.1 1.2 /

      DIFFCGAS
        1.3 1.4 /
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    double conversion_factor = (60*60*24);

    const auto& diffcwat = tables.getDiffusionCoefficientWaterTable();
    BOOST_CHECK_CLOSE( 1.1, diffcwat[0].co2_in_water*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.2, diffcwat[0].h2o_in_water*conversion_factor, epsilon());

    const auto& diffcgas = tables.getDiffusionCoefficientGasTable();
    BOOST_CHECK_CLOSE( 1.3, diffcgas[0].co2_in_gas*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.4, diffcgas[0].h2o_in_gas*conversion_factor, epsilon() );
}

BOOST_AUTO_TEST_CASE( TestParseDIFFAWATGAS ) {
    const std::string data = R"(
      GAS
      WATER
      TABDIMS
        1* 1 /

      DIFFAWAT
        1.1 1.2 /

      DIFFAGAS
        1.3 1.4 /
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    double conversion_factor = (60*60*24);

    const auto& diffawat = tables.getDiffusionCoefficientWaterTable();
    BOOST_CHECK_CLOSE( 1.1, diffawat[0].co2_in_water*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.2, diffawat[0].h2o_in_water*conversion_factor, epsilon());

    const auto& diffagas = tables.getDiffusionCoefficientGasTable();
    BOOST_CHECK_CLOSE( 1.3, diffagas[0].co2_in_gas*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.4, diffagas[0].h2o_in_gas*conversion_factor, epsilon() );
}

BOOST_AUTO_TEST_CASE( TestParseDIFFACWATGAS ) {
    const std::string data = R"(
      GAS
      WATER
      TABDIMS
        1* 1 /

      DIFFAWAT
        1.1 1.2 /

      DIFFCGAS
        1.3 1.4 /
    )";

    Opm::Parser parser;
    BOOST_CHECK_THROW(parser.parseString(data), Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE( TestParseDIFFCAWATGAS ) {
    const std::string data = R"(
      GAS
      WATER
      TABDIMS
        1* 1 /

      DIFFCWAT
        1.1 1.2 /

      DIFFAGAS
        1.3 1.4 /
    )";

    Opm::Parser parser;
    BOOST_CHECK_THROW(parser.parseString(data), Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE( TestParseDIFFCGASWrongCount ) {
    // Outside compositional runs the gas coefficients are for CO2 and H2O.
    const std::string data = R"(
      GAS
      WATER
      TABDIMS
        1* 1 /

      DIFFCGAS
        1.3 1.4 1.5 /
    )";

    const auto deck = Opm::Parser{}.parseString(data);
    BOOST_CHECK_THROW(Opm::TableManager{deck}, Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE( TestParseDIFFCGASWithoutWater ) {
    const std::string data = R"(
      OIL
      GAS
      TABDIMS
        1* 1 /

      DIFFCGAS
        1.3 1.4 /
    )";

    const auto deck = Opm::Parser{}.parseString(data);
    BOOST_CHECK_THROW(Opm::TableManager{deck}, Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE( TestParseCompositionalDIFFCOILGAS ) {
    // A compositional run has one coefficient per component, which the
    // compositional configuration reads; the two-value tables stay empty.
    const std::string data = R"(
      RUNSPEC
      OIL
      GAS
      COMPS
        3 /
      TABDIMS
        1 1 /
      PROPS
      DIFFCOIL
        1.1 1.2 1.3 /
      DIFFCGAS
        2.1 2* /
    )";

    const auto deck = Opm::Parser{}.parseString(data);
    const auto tables = Opm::TableManager{deck};
    BOOST_CHECK(tables.getDiffusionCoefficientGasTable().empty());
    BOOST_CHECK(tables.getDiffusionCoefficientWaterTable().empty());

    const auto& gas = deck["DIFFCGAS"].back().getRecord(0).getItem(0).getSIDoubleData();
    BOOST_REQUIRE_EQUAL(gas.size(), std::size_t{3});
    BOOST_CHECK_CLOSE(2.1, gas[0] * (60*60*24), epsilon());
    BOOST_CHECK_SMALL(gas[1], 1.0e-20);
    BOOST_CHECK_SMALL(gas[2], 1.0e-20);
}

BOOST_AUTO_TEST_CASE( TestParseCompositionalDIFFCWAT ) {
    const std::string data = R"(
      RUNSPEC
      OIL
      GAS
      WATER
      COMPS
        3 /
      TABDIMS
        1 1 /
      PROPS
      DIFFCWAT
        1.1 1.2 /
    )";

    const auto deck = Opm::Parser{}.parseString(data);
    BOOST_CHECK_THROW(Opm::TableManager{deck}, Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE( TestParseStorageWithCompsDIFFCWATGAS ) {
    // CO2STORE and H2STORE are black-oil options, even with COMPS: the
    // two-value tables are read.
    for (const std::string storage : {"CO2STORE", "H2STORE"}) {
        BOOST_TEST_CONTEXT(storage)
        {
            const std::string data = R"(
              RUNSPEC
              GAS
              WATER
              )" + storage + R"(
              COMPS
                2 /
              TABDIMS
                1* 1 /
              PROPS
              DIFFCWAT
                1.1 1.2 /
              DIFFCGAS
                1.3 1.4 /
            )";

            const auto deck = Opm::Parser{}.parseString(data);
            const auto tables = Opm::TableManager{deck};
            const double conversion_factor = 60*60*24;

            const auto& diffcwat = tables.getDiffusionCoefficientWaterTable();
            BOOST_REQUIRE_EQUAL(diffcwat.size(), std::size_t{1});
            BOOST_CHECK_CLOSE(1.1, diffcwat[0].co2_in_water*conversion_factor, epsilon());
            BOOST_CHECK_CLOSE(1.2, diffcwat[0].h2o_in_water*conversion_factor, epsilon());

            const auto& diffcgas = tables.getDiffusionCoefficientGasTable();
            BOOST_REQUIRE_EQUAL(diffcgas.size(), std::size_t{1});
            BOOST_CHECK_CLOSE(1.3, diffcgas[0].co2_in_gas*conversion_factor, epsilon());
            BOOST_CHECK_CLOSE(1.4, diffcgas[0].h2o_in_gas*conversion_factor, epsilon());
        }
    }
}

BOOST_AUTO_TEST_CASE( TestParseStorageDIFFCGASRoundTrip ) {
    // A written deck drops trailing defaults, which are read back as zero.
    const std::string data = R"(
      RUNSPEC
      GAS
      WATER
      CO2STORE
      TABDIMS
        1* 1 /
      PROPS
      DIFFCGAS
        1.3 1* /
    )";

    const auto check = [](const Opm::Deck& deck)
    {
        const auto tables = Opm::TableManager{deck};
        const auto& diffcgas = tables.getDiffusionCoefficientGasTable();
        BOOST_REQUIRE_EQUAL(diffcgas.size(), std::size_t{1});
        BOOST_CHECK_CLOSE(1.3, diffcgas[0].co2_in_gas*(60*60*24), epsilon());
        BOOST_CHECK_EQUAL(diffcgas[0].h2o_in_gas, 0.0);
    };

    const auto deck = Opm::Parser{}.parseString(data);
    check(deck);

    std::ostringstream written;
    written << deck;
    check(Opm::Parser{}.parseString(written.str()));
}

BOOST_AUTO_TEST_CASE( TestParseGasWatDIFFCOIL ) {
    // With GASWAT the liquid phase is aqueous: no oil-phase coefficients.
    const std::string data = R"(
      RUNSPEC
      GASWAT
      COMPS
        2 /
      TABDIMS
        1 1 /
      PROPS
      DIFFCOIL
        1.1 1.2 /
    )";

    const auto deck = Opm::Parser{}.parseString(data);
    BOOST_CHECK_THROW(Opm::TableManager{deck}, Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE( TestParseGasWatDIFFCGAS ) {
    const std::string data = R"(
      RUNSPEC
      GASWAT
      COMPS
        2 /
      TABDIMS
        1 1 /
      PROPS
      DIFFCGAS
        1.1 1.2 /
    )";

    const auto deck = Opm::Parser{}.parseString(data);
    BOOST_CHECK_NO_THROW(Opm::TableManager{deck});
}

BOOST_AUTO_TEST_CASE( TestParseDIFFMICP ) {
    const std::string data = R"(
      MICP
      WATER
      TABDIMS
      /

      DIFFMICP
        1.1 1.2 1.3 /
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    double conversion_factor = (60*60*24);

    const auto& diffmicpTable = tables.getDiffMICPTables();
    const DiffMICPTable& diffmicp = diffmicpTable.getTable<DiffMICPTable>(0);
    BOOST_CHECK_CLOSE( 1.1, diffmicp.getMicrobialDiffusion().front()*conversion_factor, epsilon() );
    BOOST_CHECK_CLOSE( 1.2, diffmicp.getOxygenDiffusion().front()*conversion_factor, epsilon());
    BOOST_CHECK_CLOSE( 1.3, diffmicp.getUreaDiffusion().front()*conversion_factor, epsilon());
}

BOOST_AUTO_TEST_CASE(TestParsePPCWMAX) {
    const std::string data = R"(
        TABDIMS
        2 /

        PPCWMAX
        10.0 /
        1* YES/
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables(deck);

    const auto& ppcwmax = tables.getPpcwmax();
    BOOST_CHECK_CLOSE(10.0e5, ppcwmax[0].max_cap_pres, epsilon());
    BOOST_CHECK_EQUAL(false, ppcwmax[0].option);

    BOOST_CHECK_CLOSE(1e+25, ppcwmax[1].max_cap_pres, epsilon());
    BOOST_CHECK_EQUAL(true, ppcwmax[1].option);
}


BOOST_AUTO_TEST_CASE( TestParseROCK ) {
    const std::string data = R"(
      TABDIMS
        1* 2 * * 8/

      ROCK
        1.1 1.2 /
        2.1 2.2 /
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    const auto& rock = tables.getRockTable();
    BOOST_CHECK_EQUAL( 1.1 * 1e5,  rock[0].reference_pressure );
    BOOST_CHECK_EQUAL( 1.2 * 1e-5, rock[0].compressibility );

    BOOST_CHECK_EQUAL( 2.1 * 1e5,  rock[1].reference_pressure );
    BOOST_CHECK_EQUAL( 2.2 * 1e-5, rock[1].compressibility );

    BOOST_CHECK_THROW( rock.at( 2 ), std::out_of_range );
    BOOST_CHECK_EQUAL( 8U , tables.numFIPRegions( ));
}

BOOST_AUTO_TEST_CASE( TestParseROCK_WithDefault )
{
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
TABDIMS
  1* 2 /
PROPS
ROCK
  1.1 1.2 /
/ -- Copy from region 1
)");

    const auto tables = Opm::TableManager { deck };
    const auto& rock = tables.getRockTable();
    BOOST_CHECK_EQUAL(rock.size(), std::size_t{2});

    BOOST_CHECK_CLOSE(1.1e5,  rock[0].reference_pressure, 1.0e-8);
    BOOST_CHECK_CLOSE(1.2e-5, rock[0].compressibility, 1.0e-8);

    BOOST_CHECK_CLOSE(1.1e5,  rock[1].reference_pressure, 1.0e-8);
    BOOST_CHECK_CLOSE(1.2e-5, rock[1].compressibility, 1.0e-8);
}

BOOST_AUTO_TEST_CASE( TestParsePVCDO ) {
    const std::string data = R"(
      TABDIMS
        1* 1 /

      REGDIMS
        25 /

      PVCDO
        3600 1.12 1.6e-5 0.88 0.0 /
    )";

    Opm::Parser parser;
    auto deck = parser.parseString(data);
    Opm::TableManager tables( deck );
    const auto& pvcdo = tables.getPvcdoTable();

    BOOST_CHECK_CLOSE( 3600.00, pvcdo[ 0 ].reference_pressure / 1e5, 1e-5 );
    BOOST_CHECK_CLOSE( 1.12,    pvcdo[ 0 ].volume_factor, 1e-5 );
    BOOST_CHECK_CLOSE( 1.6e-5,  pvcdo[ 0 ].compressibility * 1e5, 1e-5 );
    BOOST_CHECK_CLOSE( 0.88,    pvcdo[ 0 ].viscosity * 1e3, 1e-5 );
    BOOST_CHECK_CLOSE( 0.0,     pvcdo[ 0 ].viscosibility * 1e5, 1e-5 );

    BOOST_CHECK_THROW( std::ignore = pvcdo.at( 1 ), std::out_of_range );
    BOOST_CHECK_EQUAL( 25U , tables.numFIPRegions( ));

    const std::string malformed = R"(
      TABDIMS
        1* 1 /

      PVCDO
        -- cannot be defaulted
        3600 1* 1.6e-5 0.88 0.0 /
    )";

    auto illegal_default = parser.parseString( malformed );
    BOOST_CHECK_THROW( TableManager{ illegal_default }, std::invalid_argument );
}

BOOST_AUTO_TEST_CASE( TestParseTABDIMS ) {
    const char *data =
      "TABDIMS\n"
      "  1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 /\n";
    Opm::Parser parser;
    BOOST_CHECK_NO_THROW( parser.parseString(data));
}

BOOST_AUTO_TEST_CASE (Regdims_Entries) {

    // All defaulted
    {
        const auto input = std::string {
            R"~(
REGDIMS
/
)~"     };

        const auto tabMgr = ::Opm::TableManager {
            ::Opm::Parser{}.parseString(input)
        };

        const auto& rd = tabMgr.getRegdims();

        BOOST_CHECK_EQUAL(rd.getNTFIP() , std::size_t{1});
        BOOST_CHECK_EQUAL(rd.getNMFIPR(), std::size_t{1});
        BOOST_CHECK_EQUAL(rd.getNRFREG(), std::size_t{0});
        BOOST_CHECK_EQUAL(rd.getNTFREG(), std::size_t{0});
    }

    // All user-specified
    {
        const auto input = std::string {
            R"~(
REGDIMS
  11 22 33 44 55 66 77 88 99 110
/
)~"     };

        const auto tabMgr = ::Opm::TableManager {
            ::Opm::Parser{}.parseString(input)
        };

        const auto& rd = tabMgr.getRegdims();

        BOOST_CHECK_EQUAL(rd.getNTFIP() , std::size_t{11});
        BOOST_CHECK_EQUAL(rd.getNMFIPR(), std::size_t{22});
        BOOST_CHECK_EQUAL(rd.getNRFREG(), std::size_t{33});
        BOOST_CHECK_EQUAL(rd.getNTFREG(), std::size_t{44});
    }
}




BOOST_AUTO_TEST_CASE(DENT) {
    const auto deck_string = R"(
RUNSPEC

TABDIMS
   1  3 /

PROPS

GASDENT
   1  2  3 /
   4  5  6 /
   7  8  9 /

OILDENT
   1  2  3 /
   4  5  6 /
   7  8  9 /

)";

    Opm::Parser parser;
    const auto& deck = parser.parseString(deck_string);
    Opm::TableManager tables(deck);
    Opm::DenT gd(deck["GASDENT"].back());
    Opm::DenT od(deck["OILDENT"].back());
    const auto& wd = tables.WatDenT();

    BOOST_CHECK_EQUAL(gd.size(), 3U);
    BOOST_CHECK( gd == od );
    BOOST_CHECK( wd.size() == 0);
}



BOOST_AUTO_TEST_CASE(TLMIXPAR) {
    const auto deck_string = R"(
RUNSPEC

MISCIBLE
 2 /

PROPS

TLMIXPAR
  0  0.25 /
  0.25    /

)";
    Opm::Parser parser;
    const auto& deck = parser.parseString(deck_string);
    Opm::TLMixpar tlm(deck);
    BOOST_CHECK_EQUAL(tlm.size(), 2U);

    const auto& r0 = tlm[0];
    const auto& r1 = tlm[1];

    BOOST_CHECK_EQUAL( r0.viscosity_parameter, 0);
    BOOST_CHECK_EQUAL( r0.density_parameter, 0.25);
    BOOST_CHECK_EQUAL( r1.viscosity_parameter, 0.25);
    BOOST_CHECK_EQUAL( r1.density_parameter, 0.25);

    BOOST_CHECK_THROW(tlm[2], std::out_of_range);
}


BOOST_AUTO_TEST_CASE(ZmfvdTable_TwoComponents) {
    // ZMFVD with 2 components, 2 equilibrium regions
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
COMPS
2 /
EQLDIMS
2 /
PROPS
ZMFVD
  100.0  0.5  0.5
  200.0  0.6  0.4
  300.0  0.7  0.3 /
  100.0  0.4  0.6
  200.0  0.5  0.5 /
END
)");

    const auto tmgr = Opm::TableManager { deck };
    const auto& zmfvd = tmgr.getZmfvdTables();
    BOOST_REQUIRE_EQUAL(zmfvd.size(), std::size_t{2});

    // -- Table 1 --
    {
        const auto& t1 = zmfvd.getTable<ZmfvdTable>(0);
        BOOST_CHECK_EQUAL(t1.numRows(), 3);
        BOOST_CHECK_EQUAL(t1.numColumns(), 3);  // depth + 2 components

        const auto& depth = t1.getDepthColumn();
        BOOST_REQUIRE_EQUAL(depth.size(), std::size_t{3});
        BOOST_CHECK_CLOSE(depth[0], 100.0, epsilon());
        BOOST_CHECK_CLOSE(depth[1], 200.0, epsilon());
        BOOST_CHECK_CLOSE(depth[2], 300.0, epsilon());

        const auto& z0 = t1.getMoleFractionColumn(0);
        BOOST_REQUIRE_EQUAL(z0.size(), std::size_t{3});
        BOOST_CHECK_CLOSE(z0[0], 0.5, epsilon());
        BOOST_CHECK_CLOSE(z0[1], 0.6, epsilon());
        BOOST_CHECK_CLOSE(z0[2], 0.7, epsilon());

        const auto& z1 = t1.getMoleFractionColumn(1);
        BOOST_REQUIRE_EQUAL(z1.size(), std::size_t{3});
        BOOST_CHECK_CLOSE(z1[0], 0.5, epsilon());
        BOOST_CHECK_CLOSE(z1[1], 0.4, epsilon());
        BOOST_CHECK_CLOSE(z1[2], 0.3, epsilon());

        BOOST_CHECK_THROW(t1.getMoleFractionColumn(2), std::out_of_range);
        BOOST_CHECK_THROW(t1.getMoleFractionColumn(-1), std::out_of_range);
    }

    // -- Table 2 --
    {
        const auto& t2 = zmfvd.getTable<ZmfvdTable>(1);
        BOOST_CHECK_EQUAL(t2.numRows(), 2);
        BOOST_CHECK_EQUAL(t2.numColumns(), 3);

        const auto& depth = t2.getDepthColumn();
        BOOST_REQUIRE_EQUAL(depth.size(), std::size_t{2});
        BOOST_CHECK_CLOSE(depth[0], 100.0, epsilon());
        BOOST_CHECK_CLOSE(depth[1], 200.0, epsilon());

        const auto& z0 = t2.getMoleFractionColumn(0);
        BOOST_CHECK_CLOSE(z0[0], 0.4, epsilon());
        BOOST_CHECK_CLOSE(z0[1], 0.5, epsilon());

        const auto& z1 = t2.getMoleFractionColumn(1);
        BOOST_CHECK_CLOSE(z1[0], 0.6, epsilon());
        BOOST_CHECK_CLOSE(z1[1], 0.5, epsilon());

        BOOST_CHECK_THROW(t2.getMoleFractionColumn(2), std::out_of_range);
        BOOST_CHECK_THROW(t2.getMoleFractionColumn(-1), std::out_of_range);
    }
}


BOOST_AUTO_TEST_CASE(RocktabTable_SurvivesSerialization) {
    // TableManager lifts ROCKTAB out of its container so the tables are
    // serialized as RocktabTable rather than as the SimpleTable a container
    // holds.  The lookup has to use the key the tables are stored under.
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
ROCKCOMP
  REVERS  1 /
PROPS
ROCKTAB
  100.0  1.0  1.0
  200.0  0.9  0.8
  300.0  0.8  0.6 /
END
)");

    const auto source = Opm::TableManager{ deck };
    Opm::TableManager target{};

    Opm::Serialization::MemPacker packer;
    Opm::Serializer serializer(packer);
    serializer.pack(source);
    serializer.unpack(target);

    // The values below are held in base-table columns, which a plain
    // SimpleTable answers just as well: getTable<RocktabTable>() casts
    // without checking, so only the dynamic type tells the two apart.
    const auto& base = target.getRocktabTables().getTable(0);
    BOOST_REQUIRE(dynamic_cast<const RocktabTable*>(&base) != nullptr);

    const auto& table = target.getRocktabTables().getTable<RocktabTable>(0);
    BOOST_REQUIRE_EQUAL(table.numRows(), 3);
    BOOST_CHECK_CLOSE(table.getPressureColumn()[2], 300.0 * 1.0e5, epsilon());
    BOOST_CHECK_CLOSE(table.getPoreVolumeMultiplierColumn()[2], 0.8, epsilon());
    BOOST_CHECK_CLOSE(table.getTransmissibilityMultiplierColumn()[2], 0.6, epsilon());
}

BOOST_AUTO_TEST_CASE(CompvdTable_SurvivesSerialization) {
    // A table container serializes its tables as SimpleTable, which would drop
    // the phase flags COMPVD keeps outside the table body.  That is why
    // TableManager lifts the COMPVD tables out and serializes them as their
    // own type, and why the flags have to come back from a round trip intact.
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
COMPS
3 /
EQLDIMS
1 /
PROPS
COMPVD
  100.0  0.2  0.3  0.5  0  150.0
  200.0  0.1  0.2  0.7  0  160.0
  300.0  0.4  0.1  0.5  1  170.0 /
END
)");

    const auto source = Opm::TableManager{ deck };
    Opm::TableManager target{};

    Opm::Serialization::MemPacker packer;
    Opm::Serializer serializer(packer);
    serializer.pack(source);
    serializer.unpack(target);

    const auto& table = target.getCompvdTables().getTable<CompvdTable>(0);
    BOOST_CHECK_EQUAL(table.numRows(), 3);
    BOOST_CHECK_EQUAL(table.numComponents(), 3);
    BOOST_CHECK(table.phaseFlag(0) == CompvdTable::Phase::Vapor);
    BOOST_CHECK(table.phaseFlag(1) == CompvdTable::Phase::Vapor);
    BOOST_CHECK(table.phaseFlag(2) == CompvdTable::Phase::Liquid);
    BOOST_CHECK_EQUAL(table.phaseFlags().size(), std::size_t{3});

    // The columns either side of the flag have to keep their meaning too.
    BOOST_CHECK_CLOSE(table.getDepthColumn()[2], 300.0, epsilon());
    BOOST_CHECK_CLOSE(table.getSaturationPressureColumn()[2], 170.0 * 1.0e5, epsilon());
}

BOOST_AUTO_TEST_CASE(CompvdTable_ThreeComponents) {
    // COMPVD with 3 components, 2 equilibrium regions.
    // Each row: depth, z1, z2, z3, phase-flag (0=vapor, 1=liquid), Psat.
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
COMPS
3 /
EQLDIMS
2 /
PROPS
COMPVD
  100.0  0.2  0.3  0.5  0  150.0
  200.0  0.1  0.2  0.7  0  160.0
  300.0  0.4  0.1  0.5  1  170.0 /
  100.0  0.3  0.3  0.4  0  140.0
  200.0  0.2  0.5  0.3  1  155.0 /
END
)");

    const auto tmgr = Opm::TableManager{ deck };
    const auto& compvd = tmgr.getCompvdTables();
    BOOST_REQUIRE_EQUAL(compvd.size(), std::size_t{2});

    // Pressure is in bar; SI is Pa.  150 bar = 1.5e7 Pa.
    constexpr double bar = 1.0e5;

    // -- Table 1 --
    {
        const auto& t1 = compvd.getTable<CompvdTable>(0);
        BOOST_CHECK_EQUAL(t1.numRows(), 3);
        // depth + 3 component columns + Psat (phase flag is stored separately as int)
        BOOST_CHECK_EQUAL(t1.numColumns(), 5);
        BOOST_CHECK_EQUAL(t1.numComponents(), 3);

        const auto& depth = t1.getDepthColumn();
        BOOST_REQUIRE_EQUAL(depth.size(), std::size_t{3});
        BOOST_CHECK_CLOSE(depth[0], 100.0, epsilon());
        BOOST_CHECK_CLOSE(depth[2], 300.0, epsilon());

        const auto& z0 = t1.getMoleFractionColumn(0);
        const auto& z1 = t1.getMoleFractionColumn(1);
        const auto& z2 = t1.getMoleFractionColumn(2);
        BOOST_CHECK_CLOSE(z0[2], 0.4, epsilon());
        BOOST_CHECK_CLOSE(z1[2], 0.1, epsilon());
        BOOST_CHECK_CLOSE(z2[2], 0.5, epsilon());

        BOOST_CHECK(t1.phaseFlag(0) == CompvdTable::Phase::Vapor);
        BOOST_CHECK(t1.phaseFlag(1) == CompvdTable::Phase::Vapor);
        BOOST_CHECK(t1.phaseFlag(2) == CompvdTable::Phase::Liquid);
        BOOST_REQUIRE_EQUAL(t1.phaseFlags().size(), std::size_t{3});
        BOOST_CHECK_THROW(t1.phaseFlag(3), std::out_of_range);

        const auto& psat = t1.getSaturationPressureColumn();
        BOOST_CHECK_CLOSE(psat[0], 150.0 * bar, epsilon());
        BOOST_CHECK_CLOSE(psat[1], 160.0 * bar, epsilon());
        BOOST_CHECK_CLOSE(psat[2], 170.0 * bar, epsilon());

        BOOST_CHECK_THROW(t1.getMoleFractionColumn(3), std::out_of_range);
    }

    // -- Table 2 --
    {
        const auto& t2 = compvd.getTable<CompvdTable>(1);
        BOOST_CHECK_EQUAL(t2.numRows(), 2);
        BOOST_CHECK_EQUAL(t2.numColumns(), 5);

        BOOST_CHECK(t2.phaseFlag(0) == CompvdTable::Phase::Vapor);
        BOOST_CHECK(t2.phaseFlag(1) == CompvdTable::Phase::Liquid);

        const auto& z0 = t2.getMoleFractionColumn(0);
        const auto& z1 = t2.getMoleFractionColumn(1);
        const auto& z2 = t2.getMoleFractionColumn(2);
        BOOST_CHECK_CLOSE(z0[0], 0.3, epsilon());
        BOOST_CHECK_CLOSE(z1[0], 0.3, epsilon());
        BOOST_CHECK_CLOSE(z2[0], 0.4, epsilon());
        BOOST_CHECK_CLOSE(z0[1], 0.2, epsilon());
        BOOST_CHECK_CLOSE(z1[1], 0.5, epsilon());
        BOOST_CHECK_CLOSE(z2[1], 0.3, epsilon());

        const auto& psat = t2.getSaturationPressureColumn();
        BOOST_CHECK_CLOSE(psat[0], 140.0 * bar, epsilon());
        BOOST_CHECK_CLOSE(psat[1], 155.0 * bar, epsilon());
    }
}


BOOST_AUTO_TEST_CASE(CompvdTable_InvalidPhaseFlag) {
    // Phase flag must be 0 or 1; anything else is rejected at parse time.
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
COMPS
2 /
EQLDIMS
1 /
PROPS
COMPVD
  100.0  0.5  0.5  2  150.0 /
END
)");

    BOOST_CHECK_THROW(Opm::TableManager{ deck }, Opm::OpmInputError);
}


namespace {

    std::string warningsFromTables(const std::string& deckString)
    {
        const auto deck = Opm::Parser{}.parseString(deckString);

        std::ostringstream warnings;
        Opm::OpmLog::addBackend("STREAM",
                                std::make_shared<Opm::StreamLog>(warnings, Opm::Log::MessageType::Warning));

        try {
            const auto tmgr = Opm::TableManager{ deck };
        }
        catch (...) {
            // Avoid leaving a backend that references 'warnings'.
            Opm::OpmLog::removeBackend("STREAM");
            throw;
        }

        Opm::OpmLog::removeBackend("STREAM");

        return warnings.str();
    }

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CompvdTable_RoundedCompositionIsNormalizedAndReported) {
    const std::string deckString = R"(
RUNSPEC
METRIC
COMPS
7 /
EQLDIMS
1 /
PROPS
COMPVD
  2573.5  0.73779563 0.04261 0.122439 0.04501 0.04351 0.007502 0.0011211  0  277.56 /
END
)";

    const auto deck = Opm::Parser{}.parseString(deckString);
    const auto tmgr = Opm::TableManager{ deck };
    const auto& compvd = tmgr.getCompvdTables();
    BOOST_REQUIRE_EQUAL(compvd.size(), std::size_t{1});

    const auto& table = compvd.getTable<Opm::CompvdTable>(0);
    double sum = 0.0;
    for (int c = 0; c < 7; ++c) {
        sum += table.getMoleFractionColumn(c)[0];
    }
    BOOST_CHECK_CLOSE(sum, 1.0, 1.0e-12);

    BOOST_CHECK_CLOSE(table.getMoleFractionColumn(0)[0] / table.getMoleFractionColumn(1)[0],
                      0.73779563 / 0.04261, 1.0e-10);

    const std::string text = warningsFromTables(deckString);
    BOOST_CHECK(text.find("row 1 of COMPVD table 1") != std::string::npos);
    BOOST_CHECK(text.find("0.99998") != std::string::npos);
    BOOST_CHECK(text.find("normalized") != std::string::npos);
    BOOST_CHECK(text.find("COMPVD") != std::string::npos);
    BOOST_CHECK(text.find("line") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(ZmfvdTable_ManyRoundedRowsAreReportedOnce) {
    const std::string text = warningsFromTables(R"(
RUNSPEC
METRIC
COMPS
3 /
EQLDIMS
1 /
PROPS
ZMFVD
  2000.0  0.30001 0.29999 0.39998
  2100.0  0.31001 0.28999 0.39998
  2200.0  0.32001 0.27999 0.39998
  2300.0  0.33001 0.26999 0.39998 /
END
)");

    const auto occurrences =
        [&text](const std::string& needle)
        {
            std::size_t n = 0;
            for (auto at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) {
                ++n;
            }
            return n;
        };

    BOOST_CHECK_EQUAL(occurrences("normalized"), std::size_t{1});
    BOOST_CHECK(text.find("row 1 of ZMFVD table 1") != std::string::npos);
    BOOST_CHECK(text.find("3 further compositions") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(MoleFractionToleranceBoundary) {
    // Deviations of 9e-4 and 2e-3, either side of the tolerance.
    const auto zmfvd =
        [](const std::string& composition)
        {
            return std::string{R"(
RUNSPEC
METRIC
COMPS
2 /
EQLDIMS
1 /
PROPS
ZMFVD
  2000.0 )"} + composition + R"( /
END
)";
        };

    BOOST_CHECK_NO_THROW(Opm::TableManager{ Opm::Parser{}.parseString(zmfvd("0.4995 0.4996")) });
    BOOST_CHECK(warningsFromTables(zmfvd("0.4995 0.4996")).find("normalized") != std::string::npos);

    BOOST_CHECK_THROW(Opm::TableManager{ Opm::Parser{}.parseString(zmfvd("0.499 0.499")) },
                      Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(ZmfvdTable_FieldUnitsWithThreeComponents) {
    // The DATA item holds every value of every record in one flat vector, and
    // the keyword used to declare three dimensions ("Length", "1", "1") that
    // DeckItem applies by position, as dim[index % 3].  A record is 1 + COMPS
    // wide, so the two only line up for COMPS 2.  At COMPS 3 they slip a slot
    // per row:
    //
    //   idx:  0     1    2    3      4     5    6    7
    //   val:  2000  0.3  0.3  0.4    2100  0.2  0.3  0.5
    //   dim:  Len   1    1    Len    1     1    Len  1
    //                         ^^^    ^^^
    //         a mole fraction scaled by 0.3048, and a depth left in feet.
    //
    // Reading the depth converts the whole item in place, so the fractions were
    // already mangled by the time they were read back.
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
FIELD
COMPS
3 /
EQLDIMS
1 /
PROPS
ZMFVD
  2000.0  0.3 0.3 0.4
  2100.0  0.2 0.3 0.5 /
END
)");

    const auto tmgr = Opm::TableManager{ deck };
    const auto& table = tmgr.getZmfvdTables().getTable<Opm::ZmfvdTable>(0);

    // 2000 ft and 2100 ft in metres.
    BOOST_CHECK_CLOSE(table.getDepthColumn()[0], 609.6,  1.0e-10);
    BOOST_CHECK_CLOSE(table.getDepthColumn()[1], 640.08, 1.0e-10);

    const double expected[2][3] = {{0.3, 0.3, 0.4}, {0.2, 0.3, 0.5}};
    for (std::size_t row = 0; row < 2; ++row) {
        for (int c = 0; c < 3; ++c) {
            BOOST_CHECK_CLOSE(table.getMoleFractionColumn(c)[row], expected[row][c], 1.0e-10);
        }
    }
}

BOOST_AUTO_TEST_CASE(ZmfvdTable_ExactRowIsNotReported) {
    BOOST_CHECK(warningsFromTables(R"(
RUNSPEC
METRIC
COMPS
3 /
EQLDIMS
1 /
PROPS
ZMFVD
  2000.0  0.3 0.3 0.4 /
END
)").find("normalized") == std::string::npos);
}

BOOST_AUTO_TEST_CASE(ZmfvdTable_TooFarFromOneIsRejected) {
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
COMPS
3 /
EQLDIMS
1 /
PROPS
ZMFVD
  2000.0  0.30 0.30 0.35 /
END
)");

    BOOST_CHECK_THROW(Opm::TableManager{ deck }, Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(ZmfvdTable_RoundedCompositionIsNormalized) {
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
COMPS
3 /
EQLDIMS
1 /
PROPS
ZMFVD
  2000.0  0.30001 0.29999 0.39998 /
END
)");

    const auto tmgr = Opm::TableManager{ deck };
    const auto& zmfvd = tmgr.getZmfvdTables();
    const auto& table = zmfvd.getTable<Opm::ZmfvdTable>(0);

    double sum = 0.0;
    for (int c = 0; c < 3; ++c) {
        sum += table.getMoleFractionColumn(c)[0];
    }
    BOOST_CHECK_CLOSE(sum, 1.0, 1.0e-12);
}

BOOST_AUTO_TEST_CASE(ZmfvdTable_NonFiniteMoleFractionIsRejected) {
    // The parser accepts NaN as a floating-point token.
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
COMPS
2 /
EQLDIMS
1 /
PROPS
ZMFVD
  100.0  NaN  0.5 /
END
)");

    BOOST_CHECK_THROW(Opm::TableManager{ deck }, Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(ZmfvdTable_NegativeMoleFractionIsRejected) {
    const auto make_table_manager = [](const std::string& composition) {
        const auto deck = Opm::Parser{}.parseString(std::string{R"(
RUNSPEC
METRIC
COMPS
2 /
EQLDIMS
1 /
PROPS
ZMFVD
  100.0 )"} + composition + R"( /
END
)");
        return Opm::TableManager{ deck };
    };

    // Negative fraction with an otherwise acceptable sum.
    BOOST_CHECK_THROW(make_table_manager("-0.00005 1.0"), Opm::OpmInputError);

    // Negative fraction whose total is exactly one.
    BOOST_CHECK_THROW(make_table_manager("-0.1 1.1"), Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(CompvdTable_MoleFractionsMustSumToOne) {
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
METRIC
COMPS
2 /
EQLDIMS
1 /
PROPS
COMPVD
  100.0  0.5  0.6  0  150.0 /
END
)");

    BOOST_CHECK_THROW(Opm::TableManager{ deck }, Opm::OpmInputError);
}


BOOST_AUTO_TEST_CASE(CompositionDepthTables_RejectNonFiniteDepth)
{
    for (const std::string keyword : {"ZMFVD", "COMPVD"}) {
        for (const std::string depth : {"NaN", "Inf", "-Inf"}) {
            const std::string row = depth + " 0.5 0.5" +
                ((keyword == "COMPVD") ? " 0 150" : "");
            const auto deck = Opm::Parser{}.parseString(
                "RUNSPEC\nMETRIC\nCOMPS\n2 /\nEQLDIMS\n1 /\nPROPS\n" +
                keyword + "\n" + row + " /\nEND\n");
            BOOST_CHECK_EXCEPTION(Opm::TableManager{deck}, Opm::OpmInputError,
                [&keyword](const Opm::OpmInputError& error) {
                    const std::string message = error.what();
                    return message.find(keyword) != std::string::npos &&
                           message.find("row 1") != std::string::npos &&
                           message.find("line") != std::string::npos;
                });
        }
    }
}

BOOST_AUTO_TEST_CASE(CompvdTable_RejectsInvalidSaturationPressure)
{
    // Include finite deck input whose conversion from bar to Pa overflows.
    for (const std::string pressure : {"-1", "NaN", "Inf", "-Inf", "1e308"}) {
        const auto deck = Opm::Parser{}.parseString(
            "RUNSPEC\nMETRIC\nCOMPS\n2 /\nEQLDIMS\n1 /\nPROPS\nCOMPVD\n"
            "100 0.5 0.5 0 " + pressure + " /\nEND\n");
        BOOST_CHECK_EXCEPTION(Opm::TableManager{deck}, Opm::OpmInputError,
            [](const Opm::OpmInputError& error) {
                const std::string message = error.what();
                return message.find("COMPVD") != std::string::npos &&
                       message.find("row 1") != std::string::npos &&
                       message.find("line") != std::string::npos;
            });
    }
}

BOOST_AUTO_TEST_CASE(CompositionDepthTables_FiniteBoundaryValuesRemainValid)
{
    // Negative finite depths and zero saturation pressure retain their previous
    // behavior; this change only rejects non-finite depth and invalid pressure.
    const auto zmfvd = Opm::Parser{}.parseString(
        "RUNSPEC\nMETRIC\nCOMPS\n2 /\nEQLDIMS\n1 /\nPROPS\nZMFVD\n"
        "-100 0.5 0.5 /\nEND\n");
    BOOST_CHECK_NO_THROW(Opm::TableManager{zmfvd});
    const auto compvd = Opm::Parser{}.parseString(
        "RUNSPEC\nMETRIC\nCOMPS\n2 /\nEQLDIMS\n1 /\nPROPS\nCOMPVD\n"
        "-100 0.5 0.5 0 0 /\nEND\n");
    BOOST_CHECK_NO_THROW(Opm::TableManager{compvd});
}
