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

#define BOOST_TEST_MODULE EclipseGridTests
#include <boost/test/unit_test.hpp>

#include <opm/common/OpmLog/CounterLog.hpp>
#include <opm/common/OpmLog/LogUtil.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/utility/FileSystem.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/io/eclipse/EclFile.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>

#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/GridDims.hpp>
#include <opm/input/eclipse/EclipseState/Grid/LgrCollection.hpp>
#include <opm/input/eclipse/EclipseState/Grid/MapAxes.hpp>
#include <opm/input/eclipse/EclipseState/Grid/NNC.hpp>
#include <opm/input/eclipse/EclipseState/Grid/PinchMode.hpp>

#include <opm/input/eclipse/Units/UnitSystem.hpp>
#include <opm/input/eclipse/Units/Units.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckSection.hpp>

#include <opm/input/eclipse/Parser/Parser.hpp>

#include <array>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <math.h>
#include <memory>
#include <numbers>
#include <optional>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

#include "tests/WorkArea.hpp"

namespace {
Opm::Deck createDeckHeaders() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

Opm::Deck createDeckDIMENS() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 13 17 19/\n"
        "GRID\n"
        "EDIT\n"
        "\n";
    Opm::Parser parser;
    return parser.parseString( deckData);
}

Opm::Deck createDeckSPECGRID() {
    const char* deckData =
        "GRID\n"
        "SPECGRID \n"
        "  13 17 19 / \n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "EDIT\n"
        "\n";
    Opm::Parser parser;
    return parser.parseString( deckData);
}

Opm::Deck createDeckMissingDIMS() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "GRID\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CreateMissingDIMENS_throws) {
    Opm::Deck deck;
    Opm::Parser parser;
    deck.addKeyword( Opm::DeckKeyword( parser.getKeyword("RUNSPEC" )), Opm::Ecl::RUNSPEC);
    deck.addKeyword( Opm::DeckKeyword( parser.getKeyword("GRID" )), Opm::Ecl::GRID);
    deck.addKeyword( Opm::DeckKeyword( parser.getKeyword("EDIT" )), Opm::Ecl::EDIT);

    BOOST_CHECK_THROW(Opm::EclipseGrid{ deck } , std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(MissingDimsThrows) {
    Opm::Deck deck = createDeckMissingDIMS();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(HasGridKeywords) {
    Opm::Deck deck = createDeckHeaders();
    BOOST_CHECK( !Opm::EclipseGrid::hasCornerPointKeywords( deck ));
    BOOST_CHECK( !Opm::EclipseGrid::hasCartesianKeywords( deck ));
}

BOOST_AUTO_TEST_CASE(CreateGridNoCells) {
    Opm::Deck deck = createDeckHeaders();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);

    const Opm::GridDims grid( deck);
    BOOST_CHECK_EQUAL( 10U , grid.getNX());
    BOOST_CHECK_EQUAL( 10U , grid.getNY());
    BOOST_CHECK_EQUAL( 10U , grid.getNZ());

    BOOST_CHECK_EQUAL(10U, grid[0]);
    BOOST_CHECK_EQUAL(10U, grid[2]);
    BOOST_CHECK_THROW( grid[10], std::invalid_argument);

    BOOST_CHECK_EQUAL( 1000U , grid.getCartesianSize());
}

BOOST_AUTO_TEST_CASE(CheckGridIndex) {
    Opm::EclipseGrid grid(17, 19, 41); // prime time

    auto v_start = grid.getIJK(0);
    BOOST_CHECK_EQUAL(v_start[0], 0);
    BOOST_CHECK_EQUAL(v_start[1], 0);
    BOOST_CHECK_EQUAL(v_start[2], 0);

    auto v_end = grid.getIJK(17*19*41 - 1);
    BOOST_CHECK_EQUAL(v_end[0], 16);
    BOOST_CHECK_EQUAL(v_end[1], 18);
    BOOST_CHECK_EQUAL(v_end[2], 40);

    auto v167 = grid.getIJK(167);
    BOOST_CHECK_EQUAL(v167[0], 14);
    BOOST_CHECK_EQUAL(v167[1], 9);
    BOOST_CHECK_EQUAL(v167[2], 0);
    BOOST_CHECK_EQUAL(grid.getGlobalIndex(14, 9, 0), 167U);

    auto v5723 = grid.getIJK(5723);
    BOOST_CHECK_EQUAL(v5723[0], 11);
    BOOST_CHECK_EQUAL(v5723[1], 13);
    BOOST_CHECK_EQUAL(v5723[2], 17);
    BOOST_CHECK_EQUAL(grid.getGlobalIndex(11, 13, 17), 5723U);

    BOOST_CHECK_EQUAL(std::size_t(17 * 19 * 41), grid.getCartesianSize());
}

BOOST_AUTO_TEST_CASE(CheckGridGetCenterBottomCenterNormal) {
    Opm::EclipseGrid grid(1, 1, 3, 10, 10, 10, 0);
    for(std::size_t i = 0; i < 3; ++i)
    {
        auto [center, center_bottom, normal] = grid.getCellAndBottomCenterNormal(i);
        std::array<double, 3> exp_center{5, 5, static_cast<double>(i*10+5)};
        std::array<double, 3> exp_center_bottom{5, 5, static_cast<double>((i+1)*10)};
        std::array<double, 3> exp_normal{0, 0, 100};
        for(std::size_t j = 0; j < 3; ++j)
        {
            BOOST_CHECK_CLOSE(center[j], exp_center[j], 1e-10);
            BOOST_CHECK_CLOSE(center_bottom[j], exp_center_bottom[j], 1e-10);
            BOOST_CHECK_CLOSE(normal[j], exp_normal[j], 1e-10);
        }
    }
}

namespace {

Opm::Deck createCPDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createPinchedCPDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "PINCH \n"
        "  0.2 / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createPinchedNOGAPCPDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "PINCH \n"
        "  0.2 NOGAP 5.0 / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createMinpvDefaultCPDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "MINPV \n"
        "  / \n"
        "MINPORV \n"
        "  / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createMinpvCPDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "MINPV \n"
        "  10 / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createCARTDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "DX\n"
        "1000*0.25 /\n"
        "DYV\n"
        "10*0.25 /\n"
        "DZ\n"
        "1000*0.25 /\n"
        "BOX\n"
        "1 10 1 10 1 1 /\n"
        "TOPS\n"
        "100*0.25 /\n"
        "ENDBOX\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createCARTDeckDEPTHZ() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "DXV\n"
        "10*0.25 /\n"
        "DYV\n"
        "10*0.25 /\n"
        "DZV\n"
        "10*0.25 /\n"
        "DEPTHZ\n"
        "121*0.25 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createCARTInvalidDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "DX\n"
        "1000*0.25 /\n"
        "DYV\n"
        "1000*0.25 /\n"
        "DZ\n"
        "1000*0.25 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CREATE_SIMPLE) {
    Opm::EclipseGrid grid(10,20,30);

    BOOST_CHECK_EQUAL( grid.getNX() , 10U );
    BOOST_CHECK_EQUAL( grid.getNY() , 20U );
    BOOST_CHECK_EQUAL( grid.getNZ() , 30U );
    BOOST_CHECK_EQUAL( grid.getCartesianSize() , 6000U );
}

BOOST_AUTO_TEST_CASE(DEPTHZ_EQUAL_TOPS) {
    Opm::Deck deck1 = createCARTDeck();
    Opm::Deck deck2 = createCARTDeckDEPTHZ();

    Opm::EclipseGrid grid1( deck1 );
    Opm::EclipseGrid grid2( deck2 );

    BOOST_CHECK( grid1.equal( grid2 ) );

    {
        BOOST_CHECK_THROW( grid1.getCellVolume(1000) , std::invalid_argument);
        BOOST_CHECK_THROW( grid1.getCellVolume(10,0,0) , std::invalid_argument);
        BOOST_CHECK_THROW( grid1.getCellVolume(0,10,0) , std::invalid_argument);
        BOOST_CHECK_THROW( grid1.getCellVolume(0,0,10) , std::invalid_argument);

        for (std::size_t g=0; g < 1000; g++)
            BOOST_CHECK_CLOSE( grid1.getCellVolume(g) , 0.25*0.25*0.25 , 0.001);


        for (std::size_t k= 0; k < 10; k++)
            for (std::size_t j= 0; j < 10; j++)
                for (std::size_t i= 0; i < 10; i++)
                    BOOST_CHECK_CLOSE( grid1.getCellVolume(i, j, k) , 0.25*0.25*0.25 , 0.001 );

    }

    {
        BOOST_CHECK_THROW( grid1.getCellCenter(1000) , std::invalid_argument);
        BOOST_CHECK_THROW( grid1.getCellCenter(10,0,0) , std::invalid_argument);
        BOOST_CHECK_THROW( grid1.getCellCenter(0,10,0) , std::invalid_argument);
        BOOST_CHECK_THROW( grid1.getCellCenter(0,0,10) , std::invalid_argument);

        for (std::size_t k= 0; k < 10; k++) {
            for (std::size_t j= 0; j < 10; j++) {
                for (std::size_t i= 0; i < 10; i++) {
                    auto pos = grid1.getCellCenter(i, j, k);

                    BOOST_CHECK_CLOSE( std::get<0>(pos) , i*0.25 + 0.125, 0.001);
                    BOOST_CHECK_CLOSE( std::get<1>(pos) , j*0.25 + 0.125, 0.001);
                    BOOST_CHECK_CLOSE( std::get<2>(pos) , k*0.25 + 0.125 + 0.25, 0.001);
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(HasCPKeywords) {
    Opm::Deck deck = createCPDeck();
    BOOST_CHECK(  Opm::EclipseGrid::hasCornerPointKeywords( deck ));
    BOOST_CHECK( !Opm::EclipseGrid::hasCartesianKeywords( deck ));
}

BOOST_AUTO_TEST_CASE(HasCartKeywords) {
    Opm::Deck deck = createCARTDeck();
    BOOST_CHECK( !Opm::EclipseGrid::hasCornerPointKeywords( deck ));
    BOOST_CHECK(  Opm::EclipseGrid::hasCartesianKeywords( deck ));
}

BOOST_AUTO_TEST_CASE(HasCartKeywordsDEPTHZ) {
    Opm::Deck deck = createCARTDeckDEPTHZ();
    BOOST_CHECK( !Opm::EclipseGrid::hasCornerPointKeywords( deck ));
    BOOST_CHECK(  Opm::EclipseGrid::hasCartesianKeywords( deck ));
}

BOOST_AUTO_TEST_CASE(HasINVALIDCartKeywords) {
    Opm::Deck deck = createCARTInvalidDeck();
    BOOST_CHECK( !Opm::EclipseGrid::hasCornerPointKeywords( deck ));
    BOOST_CHECK( !Opm::EclipseGrid::hasCartesianKeywords( deck ));
}

BOOST_AUTO_TEST_CASE(CreateMissingGRID_throws) {
    auto deck= createDeckHeaders();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);
}

namespace {

Opm::Deck createInvalidDXYZCARTDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "DX\n"
        "99*0.25 /\n"
        "DY\n"
        "1000*0.25 /\n"
        "DZ\n"
        "1000*0.25 /\n"
        "TOPS\n"
        "1000*0.25 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CreateCartesianGRID) {
    auto deck = createInvalidDXYZCARTDeck();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);
}

namespace {

Opm::Deck createInvalidDXYZCARTDeckDEPTHZ() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "DX\n"
        "100*0.25 /\n"
        "DY\n"
        "1000*0.25 /\n"
        "DZ\n"
        "1000*0.25 /\n"
        "DEPTHZ\n"
        "101*0.25 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CreateCartesianGRIDDEPTHZ) {
    auto deck = createInvalidDXYZCARTDeckDEPTHZ();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);
}

namespace {

Opm::Deck createOnlyTopDZCartGrid() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 5 20 /\n"
        "GRID\n"
        "DX\n"
        "1000*0.25 /\n"
        "DY\n"
        "1000*0.25 /\n"
        "DZ\n"
        "101*0.25 /\n"
        "BOX\n"
        "1 10 1 5 1 1 /\n"
        "TOPS\n"
        "50*0.25 /\n"
        "ENDBOX\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createInvalidDEPTHZDeck1 () {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 5 20 /\n"
        "GRID\n"
        "DXV\n"
        "1000*0.25 /\n"
        "DYV\n"
        "5*0.25 /\n"
        "DZV\n"
        "20*0.25 /\n"
        "DEPTHZ\n"
        "66*0.25 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CreateCartesianGRIDInvalidDEPTHZ1) {
    auto deck = createInvalidDEPTHZDeck1();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);
}

namespace {

Opm::Deck createInvalidDEPTHZDeck2 () {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 5 20 /\n"
        "GRID\n"
        "DXV\n"
        "10*0.25 /\n"
        "DYV\n"
        "5*0.25 /\n"
        "DZV\n"
        "20*0.25 /\n"
        "DEPTHZ\n"
        "67*0.25 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CreateCartesianGRIDInvalidDEPTHZ2) {
    auto deck = createInvalidDEPTHZDeck2();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(CreateCartesianGRIDOnlyTopLayerDZ) {
    Opm::Deck deck = createOnlyTopDZCartGrid();
    Opm::EclipseGrid grid( deck );
    BOOST_CHECK_EQUAL( 10U , grid.getNX( ));
    BOOST_CHECK_EQUAL(  5U , grid.getNY( ));
    BOOST_CHECK_EQUAL( 20U , grid.getNZ( ));
    BOOST_CHECK_EQUAL( 1000U , grid.getNumActive());
}

BOOST_AUTO_TEST_CASE(AllActiveExportActnum) {
    Opm::Deck deck = createOnlyTopDZCartGrid();
    Opm::EclipseGrid grid( deck );

    std::vector<int> actnum = grid.getACTNUM();

    BOOST_CHECK_EQUAL( 1000U , actnum.size());
}

namespace {

// 3x2x4 block-centred grid given by data arrays.
Opm::Deck createDTOPSArrayDeck()
{
    return Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 3 2 4 /
FIELD
GRID
TOPS
 6*8000 6*8010 6*8030 6*8060 /
DX
 24*100 /
DY
 24*200 /
DZ
 6*10 6*20 6*30 6*40 /
PORO
 24*0.25 /
EDIT
)");
}

// The same grid given with EQUALS, the layers below the first by defaulted
// box items after a BOX, and the DZ of the last two layers by one record.
Opm::Deck createDTOPSEqualsDeck()
{
    return Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 3 2 4 /
FIELD
GRID
EQUALS
 'TOPS' 8000 1 3 1 2 1 1 /
 'DX'    100 1 3 1 2 1 4 /
 'DY'    200 /
 'PORO' 0.25 /
/
BOX
 1 3 1 2 2 2 /
EQUALS
 'TOPS' 8010 /
 'DZ'     20 /
 'TOPS' 8030 1 3 1 2 3 3 /
 'DZ'     30 /
 'TOPS' 8060 1 3 1 2 4 4 /
 'DZ'     40 /
/
ENDBOX
EQUALS
 'DZ'     10 1 3 1 2 1 1 /
/
EDIT
)");
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CartesianGridFromEQUALS) {
    const auto arrayDeck = createDTOPSArrayDeck();
    const auto equalsDeck = createDTOPSEqualsDeck();

    BOOST_CHECK(Opm::EclipseGrid::hasCartesianKeywords(equalsDeck));

    const Opm::EclipseState arrayState(arrayDeck);
    const Opm::EclipseState equalsState(equalsDeck);

    const auto& arrayGrid = arrayState.getInputGrid();
    const auto& equalsGrid = equalsState.getInputGrid();

    BOOST_CHECK_EQUAL(equalsGrid.getNumActive(), 24U);
    BOOST_CHECK(arrayGrid.getCOORD() == equalsGrid.getCOORD());
    BOOST_CHECK(arrayGrid.getZCORN() == equalsGrid.getZCORN());
    BOOST_CHECK_CLOSE(equalsGrid.getCellDepth(0), 8005.0 * Opm::unit::feet, 1.0e-10);
    BOOST_CHECK_CLOSE(equalsGrid.getCellVolume(6), 100.0 * 200.0 * 20.0 * Opm::unit::cubic(Opm::unit::feet), 1.0e-10);

    BOOST_CHECK(arrayState.fieldProps().get_double("PORO") == equalsState.fieldProps().get_double("PORO"));
}

BOOST_AUTO_TEST_CASE(CartesianGridFromEQUALSTopLayerOnly) {
    // Only the top layer is given: the sizes are repeated downwards and TOPS
    // follows from DZ, as for data arrays covering the top layer only.
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 2 2 3 /
GRID
EQUALS
 'DX'   100 1 2 1 2 1 1 /
 'DY'   100 1 2 1 2 1 1 /
 'DZ'    10 1 2 1 2 1 1 /
 'TOPS' 2000 1 2 1 2 1 1 /
/
EDIT
)");

    const Opm::EclipseGrid grid(deck);
    BOOST_CHECK_EQUAL(grid.getNumActive(), 12U);
    BOOST_CHECK_CLOSE(grid.getCellDepth(0, 0, 0), 2005.0, 1.0e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1, 1, 1), 2015.0, 1.0e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(0, 1, 2), 2025.0, 1.0e-10);
    BOOST_CHECK_CLOSE(grid.getCellVolume(1, 0, 2), 100.0 * 100.0 * 10.0, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(CartesianGridEQUALSOverridesArray) {
    // Arrays and EQUALS apply in deck order.
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 2 1 2 /
GRID
EQUALS
 'DX' 50 /
/
DX
 4*100 /
DY
 4*100 /
DZ
 4*10 /
BOX
 1 2 1 1 1 1 /
TOPS
 2*2000 /
ENDBOX
EQUALS
 'DZ' 30 1 1 1 1 2 2 /
/
EDIT
)");

    const Opm::EclipseGrid grid(deck);
    BOOST_CHECK_CLOSE(grid.getCellVolume(0, 0, 0), 100.0 * 100.0 * 10.0, 1.0e-10);
    BOOST_CHECK_CLOSE(grid.getCellVolume(0, 0, 1), 100.0 * 100.0 * 30.0, 1.0e-10);
    BOOST_CHECK_CLOSE(grid.getCellVolume(1, 0, 1), 100.0 * 100.0 * 10.0, 1.0e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(0, 0, 1), 2025.0, 1.0e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1, 0, 1), 2015.0, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(CartesianGridEQUALSMissingTopLayer) {
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 2 1 2 /
GRID
DX
 4*100 /
DY
 4*100 /
DZ
 4*10 /
EQUALS
 'TOPS' 2000 1 2 1 1 2 2 /
/
EDIT
)");

    BOOST_CHECK(Opm::EclipseGrid::hasCartesianKeywords(deck));
    BOOST_CHECK_THROW(Opm::EclipseGrid{ deck }, std::invalid_argument);
}

namespace {

// A 2x2x3 grid with DZ = 10; the input appended to it starts on line 11.
Opm::Deck topsDeck(const std::string& tops)
{
    return Opm::Parser{}.parseString("RUNSPEC\nDIMENS\n 2 2 3 /\n"
                                     "GRID\nDX\n 12*100 /\nDY\n 12*100 /\nDZ\n 12*10 /\n" + tops);
}

// The error that building the grid of topsDeck(tops) stops with, or "".
std::string topsError(const std::string& tops)
{
    try {
        const Opm::EclipseGrid grid{ topsDeck(tops) };
    }
    catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

double cellTop(const Opm::EclipseGrid& grid, const std::size_t i, const std::size_t j, const std::size_t k)
{
    return grid.getCornerPos(i, j, k, 0)[2];
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(TOPS_WholeGridOrTopLayerBox) {
    const Opm::EclipseGrid full{ topsDeck("TOPS\n 4*100 4*110 4*120 /\n") };
    BOOST_CHECK_CLOSE(cellTop(full, 1, 1, 2), 120.0, 1e-10);

    // The lower layers follow from DZ when TOPS gives the top layer in a BOX,
    // defaults the lower layers, or gives them in a BOX below the top layer.
    for (const std::string tops : { "BOX\n 1 2 1 2 1 1 /\nTOPS\n 4*100 /\nENDBOX\n",
                                    "TOPS\n 4*100 8* /\n",
                                    "BOX\n 1 2 1 2 1 1 /\nTOPS\n 4*100 /\n"
                                    "BOX\n 1 2 1 2 2 3 /\nTOPS\n 8*500 /\nENDBOX\n" })
    {
        const Opm::EclipseGrid grid{ topsDeck(tops) };
        BOOST_CHECK(grid.getZCORN() == full.getZCORN());
        BOOST_CHECK(grid.getCOORD() == full.getCOORD());
    }
}

BOOST_AUTO_TEST_CASE(TOPS_TopLayerFromTwoBoxes) {
    const Opm::EclipseGrid grid{ topsDeck("BOX\n 1 1 1 2 1 1 /\nTOPS\n 2*100 /\n"
                                          "BOX\n 2 2 1 2 1 1 /\nTOPS\n 2*200 /\nENDBOX\n") };

    BOOST_CHECK_CLOSE(cellTop(grid, 0, 1, 0), 100.0, 1e-10);
    BOOST_CHECK_CLOSE(cellTop(grid, 1, 0, 0), 200.0, 1e-10);
    BOOST_CHECK_CLOSE(cellTop(grid, 0, 0, 2), 120.0, 1e-10);
    BOOST_CHECK_CLOSE(cellTop(grid, 1, 1, 2), 220.0, 1e-10);
}

BOOST_AUTO_TEST_CASE(TOPS_OneValuePerCellOfTheInputBox) {
    // Without BOX: the top layer only, and one value too many.
    const auto topLayer = topsError("TOPS\n 4*100 /\n");
    BOOST_CHECK_MESSAGE(contains(topLayer, "Problem with keyword TOPS"), topLayer);
    BOOST_CHECK_MESSAGE(contains(topLayer, "line 11"), topLayer);
    BOOST_CHECK_MESSAGE(contains(topLayer, "TOPS gives 4 values, but the grid has 12 cells"), topLayer);
    BOOST_CHECK_MESSAGE(contains(topLayer, "BOX 1 2 1 2 1 1 / ... ENDBOX"), topLayer);

    const auto tooMany = topsError("TOPS\n 13*100 /\n");
    BOOST_CHECK_MESSAGE(contains(tooMany, "TOPS gives 13 values, but the grid has 12 cells"), tooMany);

    // Inside a BOX: too few and too many.
    const auto tooFewInBox = topsError("BOX\n 1 2 1 2 1 1 /\nTOPS\n 3*100 /\nENDBOX\n");
    BOOST_CHECK_MESSAGE(contains(tooFewInBox, "line 13"), tooFewInBox);
    BOOST_CHECK_MESSAGE(contains(tooFewInBox, "TOPS gives 3 values, but BOX 1 2 1 2 1 1 has 4 cells"),
                        tooFewInBox);

    const auto tooManyInBox = topsError("BOX\n 1 2 1 2 1 1 /\nTOPS\n 12*100 /\nENDBOX\n");
    BOOST_CHECK_MESSAGE(contains(tooManyInBox, "TOPS gives 12 values, but BOX 1 2 1 2 1 1 has 4 cells"),
                        tooManyInBox);

    // A BOX that leaves cells of the top layer without a depth.
    const auto gap = topsError("BOX\n 1 2 1 1 1 1 /\nTOPS\n 2*100 /\nENDBOX\n");
    BOOST_CHECK_MESSAGE(contains(gap, "TOPS is not specified for cell (1,2,1) in the top layer"), gap);
}

BOOST_AUTO_TEST_CASE(TOPS_DPGRIDMatrixLayers) {
    // With DPGRID, TOPS may give the matrix layers only, as ZCORN may.
    const auto deck = [](const std::string& dpgrid) {
        return Opm::Parser{}.parseString("RUNSPEC\nDIMENS\n 1 1 4 /\nDUALPORO\n"
                                         "GRID\n" + dpgrid +
                                         "DX\n 4*100 /\nDY\n 4*100 /\nDZ\n 4*10 /\n"
                                         "TOPS\n 100 110 /\n");
    };

    BOOST_CHECK_NO_THROW(Opm::EclipseGrid{ deck("DPGRID\n") });
    BOOST_CHECK_THROW(Opm::EclipseGrid{ deck("") }, Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(TOPS_RadialWholeGridOrTopLayerBox) {
    // Radial grids read TOPS as Cartesian grids do; the lower layers follow from DZ.
    const auto radial = [](const std::string& tops) {
        return Opm::EclipseGrid{ Opm::Parser{}.parseString(
            "RUNSPEC\nDIMENS\n 2 2 3 /\nRADIAL\nGRID\nINRAD\n 1 /\nDRV\n 2*1 /\n"
            "DTHETAV\n 2*180 /\nDZV\n 3*10 /\n" + tops) };
    };

    const auto full = radial("TOPS\n 4*100 4*110 4*120 /\n");
    BOOST_CHECK_CLOSE(cellTop(full, 1, 1, 2), 120.0, 1e-10);

    for (const std::string tops : { "BOX\n 1 2 1 2 1 1 /\nTOPS\n 4*100 /\nENDBOX\n",
                                    "TOPS\n 4*100 4*500 4*900 /\n",
                                    "BOX\n 1 2 1 2 1 1 /\nTOPS\n 4*100 /\n"
                                    "BOX\n 1 2 1 2 2 3 /\nTOPS\n 8*500 /\nENDBOX\n" })
    {
        const auto grid = radial(tops);
        BOOST_CHECK(grid.getZCORN() == full.getZCORN());
        BOOST_CHECK(grid.getCOORD() == full.getCOORD());
    }

    BOOST_CHECK_THROW(radial("TOPS\n 4*100 /\n"), Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(CornerPointSizeMismatchCOORD) {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  725*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;
    const auto& zcorn = deck["ZCORN"].back();
    BOOST_CHECK_EQUAL( 8000U , zcorn.getDataSize( ));

    BOOST_CHECK_THROW(Opm::EclipseGrid{ deck }, std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(CornerPointSizeMismatchZCORN) {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8001*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;
    BOOST_CHECK_THROW(Opm::EclipseGrid{ deck }, std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(ResetACTNUM) {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "GRID\n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;

    Opm::EclipseGrid grid( deck);
    BOOST_CHECK_EQUAL( 1000U , grid.getNumActive());
    BOOST_CHECK_EQUAL( 1000U , grid.activeVolume().size());

    std::vector<int> actnum(1000);
    actnum[0] = 1;
    actnum[2] = 1;
    actnum[4] = 1;
    actnum[6] = 1;

    grid.resetACTNUM( actnum );

    BOOST_CHECK_EQUAL( 4U , grid.getNumActive() );
    BOOST_CHECK_EQUAL( 4U , grid.activeVolume().size());
    {
        std::vector<int> full(grid.getCartesianSize());
        std::iota(full.begin(), full.end(), 0);

        auto compressed = grid.compressedVector( full );

        BOOST_CHECK_EQUAL( compressed.size() , 4U );
        BOOST_CHECK_EQUAL( compressed[0] , 0 );
        BOOST_CHECK_EQUAL( compressed[1] , 2 );
        BOOST_CHECK_EQUAL( compressed[2] , 4 );
        BOOST_CHECK_EQUAL( compressed[3] , 6 );
    }

    {
        const auto& activeMap = grid.getActiveMap( );
        BOOST_CHECK_EQUAL( 4U , activeMap.size() );
        BOOST_CHECK_EQUAL( 0 , activeMap[0] );
        BOOST_CHECK_EQUAL( 2 , activeMap[1] );
        BOOST_CHECK_EQUAL( 4 , activeMap[2] );
        BOOST_CHECK_EQUAL( 6 , activeMap[3] );
    }

    grid.resetACTNUM();

    BOOST_CHECK_EQUAL( 1000U , grid.getNumActive() );
    {
        const auto&  activeMap = grid.getActiveMap( );
        BOOST_CHECK_EQUAL( 1000U , activeMap.size() );
        BOOST_CHECK_EQUAL( 0 , activeMap[0] );
        BOOST_CHECK_EQUAL( 1 , activeMap[1] );
        BOOST_CHECK_EQUAL( 2 , activeMap[2] );
        BOOST_CHECK_EQUAL( 999 , activeMap[999] );
    }

    actnum.assign(1000, 1);

    actnum[0] = 0;
    actnum[1] = 0;
    actnum[2] = 0;
    actnum[11] = 0;
    actnum[21] = 0;
    actnum[430] = 0;
    actnum[431] = 0;

    grid.resetACTNUM( actnum );

    std::vector<int> actMap = grid.getActiveMap();

    BOOST_CHECK_EQUAL(actMap.size(), 993U);
    BOOST_CHECK_THROW(grid.getGlobalIndex(993), std::out_of_range);
    BOOST_CHECK_EQUAL(grid.getGlobalIndex(0), 3U);
    BOOST_CHECK_EQUAL(grid.getGlobalIndex(33), 38U);
    BOOST_CHECK_EQUAL(grid.getGlobalIndex(450), 457U);
    BOOST_CHECK_EQUAL(grid.getGlobalIndex(1,2,3), 321U);
}

BOOST_AUTO_TEST_CASE(TestCP_example) {
    const char* deckData =

    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    " 3 2 1 /\n"
    "GRID\n"
    "COORD\n"
    " 2000.0000  2000.0000  2000.0000   1999.9476  2000.0000  2002.9995\n"
    " 2049.9924  2000.0000  2000.8726   2049.9400  2000.0000  2003.8722 \n"
    " 2099.9848  2000.0000  2001.7452   2099.9324  2000.0000  2004.7448 \n"
    " 2149.9772  2000.0000  2002.6179   2149.9248  2000.0000  2005.6174 \n"
    " 2000.0000  2050.0000  2000.0000   1999.9476  2050.0000  2002.9995 \n"
    " 2049.9924  2050.0000  2000.8726   2049.9400  2050.0000  2003.8722 \n"
    " 2099.9848  2050.0000  2001.7452   2099.9324  2050.0000  2004.7448 \n"
    " 2149.9772  2050.0000  2002.6179   2149.9248  2050.0000  2005.6174 \n"
    " 2000.0000  2100.0000  2000.0000   1999.9476  2100.0000  2002.9995 \n"
    " 2049.9924  2100.0000  2000.8726   2049.9400  2100.0000  2003.8722 \n"
    " 2099.9848  2100.0000  2001.7452   2099.9324  2100.0000  2004.7448 \n"
    " 2149.9772  2100.0000  2002.6179   2149.9248  2100.0000  2005.6174 / \n"
    "ZCORN\n"
    " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
    " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
    " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
    " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
    " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
    " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
    " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
    " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 / \n"
    "EDIT\n"
    "\n";

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;

    Opm::EclipseGrid grid( deck);
    BOOST_CHECK_EQUAL( 6U , grid.getNumActive());

    std::vector<int> actnum(6, 0);
    actnum[0] = 1;
    actnum[2] = 1;
    actnum[4] = 1;

    grid.resetACTNUM( actnum );

    BOOST_CHECK_EQUAL( 3U , grid.getNumActive() );
}

BOOST_AUTO_TEST_CASE(ConstructorNORUNSPEC) {
    const char* deckData =
        "GRID\n"
        "SPECGRID \n"
        "  10 10 10 / \n"
        "COORD\n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "PORO\n"
        "  1000*0.15 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    auto deck1 = parser.parseString( deckData) ;
    auto deck2 = createCPDeck();

    Opm::EclipseGrid grid1(deck1);
    Opm::EclipseGrid grid2(deck2);

    BOOST_CHECK(grid1.equal( grid2 ));
}

BOOST_AUTO_TEST_CASE(ConstructorNoSections) {
    const char* deckData =
        "DIMENS \n"
        "  10 10 10 / \n"
        "COORD \n"
        "  726*1 / \n"
        "ZCORN \n"
        "  8000*1 / \n"
        "ACTNUM \n"
        "  1000*1 / \n"
        "PORO\n"
        "  1000*0.15 /\n"
        "\n";

    Opm::Parser parser;
    auto deck1 = parser.parseString( deckData) ;
    auto deck2 = createCPDeck();

    Opm::EclipseGrid grid1(deck1);
    Opm::EclipseGrid grid2(deck2);

    BOOST_CHECK(grid1.equal( grid2 ));
}

BOOST_AUTO_TEST_CASE(ConstructorNORUNSPEC_PINCH) {
    auto deck1 = createCPDeck();
    auto deck2 = createPinchedCPDeck();
    auto deck3 = createPinchedNOGAPCPDeck();

    Opm::EclipseGrid grid1(deck1);
    Opm::EclipseGrid grid2(deck2);
    Opm::EclipseGrid grid3(deck3);

    BOOST_CHECK(!grid1.equal( grid2 ));

    BOOST_CHECK(!grid1.isPinchActive());
    BOOST_CHECK_THROW(grid1.getPinchThresholdThickness(), std::bad_optional_access);
    BOOST_CHECK(grid2.isPinchActive());
    BOOST_CHECK_EQUAL(grid2.getPinchThresholdThickness(), 0.2);
    BOOST_CHECK_EQUAL(grid2.getPinchGapMode(), Opm::PinchMode::GAP);
    BOOST_CHECK_EQUAL(grid3.getPinchGapMode(), Opm::PinchMode::NOGAP);
    BOOST_CHECK_EQUAL(grid2.getPinchMaxEmptyGap(), 1e20);
    BOOST_CHECK_EQUAL(grid3.getPinchMaxEmptyGap(), 5.0);
}

BOOST_AUTO_TEST_CASE(ConstructorMINPV) {
    auto deck1 = createCPDeck();
    auto deck3 = createMinpvCPDeck();

    Opm::EclipseGrid grid1(deck1);
    BOOST_CHECK_THROW(createMinpvDefaultCPDeck(), Opm::OpmInputError);
    Opm::EclipseGrid grid3(deck3);

    BOOST_CHECK(!grid1.equal( grid3 ));
    BOOST_CHECK_EQUAL(grid1.getMinpvMode(), Opm::MinpvMode::Inactive);
    BOOST_CHECK_EQUAL(grid3.getMinpvMode(), Opm::MinpvMode::EclSTD);
    BOOST_CHECK_EQUAL(grid3.getMinpvVector()[0], 10.0);
}

namespace {

Opm::Deck createMinpvvAddCPDeck() {
    const char* deckData =
        R"(RUNSPEC

DIMENS
 3 2 1  /
GRID
ACTNUM
  6*1 /
COORD
 2000.0000  2000.0000  2000.0000   1999.9476  2000.0000  2002.9995
 2049.9924  2000.0000  2000.8726   2049.9400  2000.0000  2003.8722
 2099.9848  2000.0000  2001.7452   2099.9324  2000.0000  2004.7448
 2149.9772  2000.0000  2002.6179   2149.9248  2000.0000  2005.6174
 2000.0000  2050.0000  2000.0000   1999.9476  2050.0000  2002.9995
 2049.9924  2050.0000  2000.8726   2049.9400  2050.0000  2003.8722
 2099.9848  2050.0000  2001.7452   2099.9324  2050.0000  2004.7448
 2149.9772  2050.0000  2002.6179   2149.9248  2050.0000  2005.6174
 2000.0000  2100.0000  2000.0000   1999.9476  2100.0000  2002.9995
 2049.9924  2100.0000  2000.8726   2049.9400  2100.0000  2003.8722
 2099.9848  2100.0000  2001.7452   2099.9324  2100.0000  2004.7448
 2149.9772  2100.0000  2002.6179   2149.9248  2100.0000  2005.6174 /
ZCORN
 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174
 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174
 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174
 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 /
MINPVV
  6*1000.0
/
ADD
  MINPVV 10.0 1* 1* 2 2 1 1 /
/
EDIT
)";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createMinpvvEqualsCPDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 3 2 1 /\n"
        "GRID\n"
        "COORD\n"
        " 2000.0000  2000.0000  2000.0000   1999.9476  2000.0000  2002.9995\n"
        " 2049.9924  2000.0000  2000.8726   2049.9400  2000.0000  2003.8722 \n"
        " 2099.9848  2000.0000  2001.7452   2099.9324  2000.0000  2004.7448 \n"
        " 2149.9772  2000.0000  2002.6179   2149.9248  2000.0000  2005.6174 \n"
        " 2000.0000  2050.0000  2000.0000   1999.9476  2050.0000  2002.9995 \n"
        " 2049.9924  2050.0000  2000.8726   2049.9400  2050.0000  2003.8722 \n"
        " 2099.9848  2050.0000  2001.7452   2099.9324  2050.0000  2004.7448 \n"
        " 2149.9772  2050.0000  2002.6179   2149.9248  2050.0000  2005.6174 \n"
        " 2000.0000  2100.0000  2000.0000   1999.9476  2100.0000  2002.9995 \n"
        " 2049.9924  2100.0000  2000.8726   2049.9400  2100.0000  2003.8722 \n"
        " 2099.9848  2100.0000  2001.7452   2099.9324  2100.0000  2004.7448 \n"
        " 2149.9772  2100.0000  2002.6179   2149.9248  2100.0000  2005.6174 / \n"
        "ZCORN\n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 / \n"
        "EQUALS \n"
        "  MINPVV 100.0 1* 1* 2 2 1 1 /\n"
        "/ \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

Opm::Deck createMinpvEqualsMinpvvCPDeck() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 3 2 1 /\n"
        "GRID\n"
        "COORD\n"
        " 2000.0000  2000.0000  2000.0000   1999.9476  2000.0000  2002.9995\n"
        " 2049.9924  2000.0000  2000.8726   2049.9400  2000.0000  2003.8722 \n"
        " 2099.9848  2000.0000  2001.7452   2099.9324  2000.0000  2004.7448 \n"
        " 2149.9772  2000.0000  2002.6179   2149.9248  2000.0000  2005.6174 \n"
        " 2000.0000  2050.0000  2000.0000   1999.9476  2050.0000  2002.9995 \n"
        " 2049.9924  2050.0000  2000.8726   2049.9400  2050.0000  2003.8722 \n"
        " 2099.9848  2050.0000  2001.7452   2099.9324  2050.0000  2004.7448 \n"
        " 2149.9772  2050.0000  2002.6179   2149.9248  2050.0000  2005.6174 \n"
        " 2000.0000  2100.0000  2000.0000   1999.9476  2100.0000  2002.9995 \n"
        " 2049.9924  2100.0000  2000.8726   2049.9400  2100.0000  2003.8722 \n"
        " 2099.9848  2100.0000  2001.7452   2099.9324  2100.0000  2004.7448 \n"
        " 2149.9772  2100.0000  2002.6179   2149.9248  2100.0000  2005.6174 / \n"
        "ZCORN\n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 / \n"
        "ACTNUM \n"
        " 1 1 1 1 1 0 /\n"
        "MINPV\n"
        " 200 /\n"
        "EQUALS \n"
        "  MINPVV 100.0 1* 1* 2 2 1 1 /\n"
        "/ \n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(MinPVV) {
    auto deck = createMinpvvAddCPDeck();
    Opm::EclipseState es( deck);
    const auto& grid = es.getInputGrid();
    std::vector<double> fp_minpvv = {1000., 1000., 1000, 1010., 1010., 1010.};

    BOOST_CHECK(grid.getMinpvMode() != Opm::MinpvMode::Inactive);

    BOOST_CHECK_EQUAL_COLLECTIONS(grid.getMinpvVector().begin(),
                                  grid.getMinpvVector().end(),
                                  fp_minpvv.begin(),
                                  fp_minpvv.end());

    BOOST_CHECK(grid.getMinpvVector()[4]==1010.0);
    BOOST_CHECK(grid.getMinpvVector()[0]==1000.0);


    auto deck1 = createMinpvvEqualsCPDeck();
    Opm::EclipseState es1( deck1);
    const auto& grid1 = es1.getInputGrid();
    std::vector<double> fp_minpvv1 = {0, 0, 0, 100, 100, 100};

    BOOST_CHECK(grid1.getMinpvMode() != Opm::MinpvMode::Inactive);

    BOOST_CHECK_EQUAL_COLLECTIONS(grid1.getMinpvVector().begin(),
                                  grid1.getMinpvVector().end(),
                                  fp_minpvv1.begin(),
                                  fp_minpvv1.end());

    BOOST_CHECK(grid1.getMinpvVector()[0]==0.0);
    BOOST_CHECK(grid1.getMinpvVector()[4]==100.0);

    auto deck2 = createMinpvEqualsMinpvvCPDeck();
    Opm::EclipseState es2( deck2);
    const auto& grid2 = es2.getInputGrid();
    std::vector<double> fp_minpvv2 = {200, 200, 200, 100, 100, 100};

    BOOST_CHECK(grid2.getMinpvMode() != Opm::MinpvMode::Inactive);

    BOOST_CHECK_EQUAL_COLLECTIONS(grid2.getMinpvVector().begin(),
                                  grid2.getMinpvVector().end(),
                                  fp_minpvv2.begin(),
                                  fp_minpvv2.end());

    BOOST_CHECK(grid2.getMinpvVector()[0]==200.0);
    BOOST_CHECK(grid2.getMinpvVector()[4]==100.0);
}

namespace {

Opm::Deck createActnumDeck() {
    const char* deckData = "RUNSPEC\n"
            "\n"
            "DIMENS \n"
            "  2 2 2 / \n"
            "GRID\n"
            "DXV\n"
            "  2*0.25 /\n"
            "DYV\n"
            "  2*0.25 /\n"
            "DZV\n"
            "  2*0.25 /\n"
            "DEPTHZ\n"
            "  9*0.25 /\n"
            "EQUALS\n"
            " ACTNUM 0 1 1 1 1 1 1 /\n"
            "/ \n"
            "PORO\n"
            "  8*0.15 /\n"
            "FLUXNUM\n"
            "8*0 /\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

/// creates a deck where the top-layer has ACTNUM = 0 and two partially
/// overlapping 2*2*2 boxes in the center, one [5,7]^3 and one [6,8]^3
/// have ACTNUM = 0
Opm::Deck createActnumBoxDeck() {
    const char* deckData = "RUNSPEC\n"
            "\n"
            "DIMENS \n"
            "  10 10 10 / \n"
            "GRID\n"
            "DXV\n"
            "  10*0.25 /\n"
            "DYV\n"
            "  10*0.25 /\n"
            "DZV\n"
            "  10*0.25 /\n"
            "DEPTHZ\n"
            "  121*0.25 /\n"
            "PORO \n"
            "  1000*0.15 /\n"
            "EQUALS\n"
            " ACTNUM 0 1 10 1 10 1 1 /\n" // disable top layer
            "/ \n"
            // start box
            "BOX\n"
            "  5 7 5 7 5 7 /\n"
            "ACTNUM \n"
            "    0 0 0 0 0 0 0 0 0\n"
            "    0 0 0 0 0 0 0 0 0\n"
            "    0 0 0 0 0 0 0 0 0\n"
            "/\n"
            "BOX\n" // don't need ENDBOX
            "  6 8 6 8 6 8 /\n"
            "ACTNUM \n"
            "    27*0\n"
            "/\n"
            "ENDBOX\n"
            // end   box
            "FLUXNUM\n"
            "1000*0 /\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(GridBoxActnum) {
    auto deck = createActnumBoxDeck();
    Opm::EclipseState es( deck);
    const auto& fp = es.fieldProps();
    const auto& grid = es.getInputGrid();

    BOOST_CHECK_NO_THROW(fp.get_int("ACTNUM"));

    std::size_t active = 10 * 10 * 10     // 1000
                    - (10 * 10 * 1)  // - top layer
                    - ( 3 *  3 * 3)  // - [5,7]^3 box
                    - ( 3 *  3 * 3)  // - [6,8]^3 box
                    + ( 2 *  2 * 2); // + inclusion/exclusion

    BOOST_CHECK_NO_THROW(grid.getNumActive());
    BOOST_CHECK_EQUAL(grid.getNumActive(), active);

    BOOST_CHECK_EQUAL(es.getInputGrid().getNumActive(), active);

    {
        std::size_t active_index = 0;
        // NB: The implementation of this test actually assumes that
        //     the loops are running with z as the outer and x as the
        //     inner direction.
        for (std::size_t z = 0; z < grid.getNZ(); z++) {
            for (std::size_t y = 0; y < grid.getNY(); y++) {
                for (std::size_t x = 0; x < grid.getNX(); x++) {
                    if (z == 0)
                        BOOST_CHECK(!grid.cellActive(x, y, z));
                    else if (x >= 4 && x <= 6 && y >= 4 && y <= 6 && z >= 4 && z <= 6)
                        BOOST_CHECK(!grid.cellActive(x, y, z));
                    else if (x >= 5 && x <= 7 && y >= 5 && y <= 7 && z >= 5 && z <= 7)
                        BOOST_CHECK(!grid.cellActive(x, y, z));
                    else {
                        std::size_t g = grid.getGlobalIndex( x,y,z );

                        BOOST_CHECK(grid.cellActive(x, y, z));
                        BOOST_CHECK_EQUAL( grid.activeIndex(x,y,z) , active_index );
                        BOOST_CHECK_EQUAL( grid.activeIndex(g) , active_index );

                        active_index++;
                    }
                }
            }
        }

        BOOST_CHECK_THROW( grid.activeIndex(0,0,0) , std::invalid_argument );
    }
}

namespace {

/// Similar to createActnumBoxDeck(), but uses a corner point grid, and
/// also used EQUALS for re-activating a cell.
/// Creates a deck where the top-layer has ACTNUM = 0 and two partially
/// overlapping 2*2*2 boxes in the center, one [5,7]^3 and one [6,8]^3
/// have ACTNUM = 0, then the cell (7,7,7) is made active using EQUALS.
Opm::Deck createActnumBoxDeck2() {
    const char* deckData = "RUNSPEC\n"
            "\n"
            "DIMENS \n"
            "  10 10 10 / \n"
            "GRID\n"
            "COORD\n"
            "  726*1 / \n"
            "ZCORN \n"
            "  8000*1 / \n"
            "PORO \n"
            "  1000*0.15 /\n"
            "EQUALS\n"
            " ACTNUM 0 1 10 1 10 1 1 /\n" // disable top layer
            "/ \n"
            // start box
            "BOX\n"
            "  5 7 5 7 5 7 /\n"
            "ACTNUM \n"
            "    0 0 0 0 0 0 0 0 0\n"
            "    0 0 0 0 0 0 0 0 0\n"
            "    0 0 0 0 0 0 0 0 0\n"
            "/\n"
            "BOX\n" // don't need ENDBOX
            "  6 8 6 8 6 8 /\n"
            "ACTNUM \n"
            "    27*0\n"
            "/\n"
            "ENDBOX\n"
            "EQUALS\n"
            " ACTNUM 1 7 7 7 7 7 7 /\n" // re-enable cell (7,7,7)
            "/ \n"
            "FLUXNUM\n"
            "1000*0 /\n"
            "EDIT\n"
            "PORV\n"
            "1000*1 /\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(GridBoxActnum2) {
    auto deck = createActnumBoxDeck2();
    Opm::EclipseState es( deck);
    const auto& fp = es.fieldProps();
    const auto& grid = es.getInputGrid();

    BOOST_CHECK_NO_THROW(fp.get_int("ACTNUM"));

    std::size_t active = 10 * 10 * 10     // 1000
                    - (10 * 10 * 1)  // - top layer
                    - ( 3 *  3 * 3)  // - [5,7]^3 box
                    - ( 3 *  3 * 3)  // - [6,8]^3 box
                    + ( 2 *  2 * 2)  // + inclusion/exclusion
                    + 1;             // cell (7,7,7)
    BOOST_CHECK_NO_THROW(grid.getNumActive());
    BOOST_CHECK_EQUAL(grid.getNumActive(), active);

    BOOST_CHECK_EQUAL(es.getInputGrid().getNumActive(), active);

    {
        std::size_t active_index = 0;
        // NB: The implementation of this test actually assumes that
        //     the loops are running with z as the outer and x as the
        //     inner direction.
        for (std::size_t z = 0; z < grid.getNZ(); z++) {
            for (std::size_t y = 0; y < grid.getNY(); y++) {
                for (std::size_t x = 0; x < grid.getNX(); x++) {
                    if (z == 0)
                        BOOST_CHECK(!grid.cellActive(x, y, z));
                    else if (x == 6 && y == 6 && z == 6) {
                        BOOST_CHECK(grid.cellActive(x, y, z));
                        BOOST_CHECK_EQUAL( grid.activeIndex(x,y,z) , active_index );
                        std::size_t g = grid.getGlobalIndex( x,y,z );
                        BOOST_CHECK_EQUAL( grid.activeIndex(g) , active_index );
                        ++active_index;
                    } else if (x >= 4 && x <= 6 && y >= 4 && y <= 6 && z >= 4 && z <= 6)
                        BOOST_CHECK(!grid.cellActive(x, y, z));
                    else if (x >= 5 && x <= 7 && y >= 5 && y <= 7 && z >= 5 && z <= 7)
                        BOOST_CHECK(!grid.cellActive(x, y, z));
                    else {
                        std::size_t g = grid.getGlobalIndex( x,y,z );

                        BOOST_CHECK(grid.cellActive(x, y, z));
                        BOOST_CHECK_EQUAL( grid.activeIndex(x,y,z) , active_index );
                        BOOST_CHECK_EQUAL( grid.activeIndex(g) , active_index );

                        active_index++;
                    }
                }
            }
        }

        BOOST_CHECK_THROW( grid.activeIndex(0,0,0) , std::invalid_argument );
    }
}

namespace {

// 5-by-1-by-5 Cartesian grid in which all cells have dimension 1-by-1-by-1
// metres.  Setup otherwise very similar to createActnumBoxDeck2, but this
// deck uses a full initial ACTNUM, followed by EQUALS to reactivate.
Opm::Deck createActnumBoxDeck3() {
    return Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
5 1 5 /
GRID
SPECGRID
5 1 5 1 F /
COORD
0 0 0  0 0 0
1 0 0  1 0 0
2 0 0  2 0 0
3 0 0  3 0 0
4 0 0  4 0 0
5 0 0  5 0 0
0 1 0  0 1 0
1 1 0  1 1 0
2 1 0  2 1 0
3 1 0  3 1 0
4 1 0  4 1 0
5 1 0  5 1 0
/
ZCORN
10*0 10*0
10*1 10*1
10*1 10*1
10*2 10*2
10*2 10*2
10*3 10*3
10*3 10*3
10*4 10*4
10*4 10*4
10*5 10*5
/
ACTNUM
1 1 1 1 1
1 1 1 1 1
1 1 1 1 1
0 0 1 1 1
0 0 1 1 1
/
EQUALS
ACTNUM   1   1 3 1 1 5 5 /
PERMX  100.0 1 5 1 1 1 5 /
PORO     0.3 1 5 1 1 1 5 /
/
COPY
PERMX PERMY /
PERMX PERMZ /
/
)");
}

Opm::Deck createActnumBoxDeck4() {
    return Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
5 1 5 /
GRID
DXV
5*1 /
DYV
1*1 /
DZV
5*1 /
DEPTHZ
12*0 /
ACTNUM
1 1 1 1 1
1 1 1 1 1
1 1 1 1 1
0 0 1 1 1
0 0 1 1 1
/
EQUALS
ACTNUM   1   1 3 1 1 5 5 /
PERMX  100.0 1 5 1 1 1 5 /
PORO     0.3 1 5 1 1 1 5 /
/
COPY
PERMX PERMY /
PERMX PERMZ /
/
)");
}

Opm::Deck createActnumBoxDeck5() {
    return Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
5 1 5 /
GRID
DX
25*1 /
DY
25*1 /
DZ
25*1 /
BOX
1 5 1 1 1 1 /
TOPS
5*0 /
ENDBOX
ACTNUM
1 1 1 1 1
1 1 1 1 1
1 1 1 1 1
0 0 1 1 1
0 0 1 1 1
/
EQUALS
ACTNUM   1   1 3 1 1 5 5 /
PERMX  100.0 1 5 1 1 1 5 /
PORO     0.3 1 5 1 1 1 5 /
/
COPY
PERMX PERMY /
PERMX PERMZ /
/
)");
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(GridBoxActnum3) {
    const auto es = Opm::EclipseState { createActnumBoxDeck3() };
    const auto& grid = es.getInputGrid();
    BOOST_CHECK_EQUAL(grid.getNumActive(), std::size_t{23});

    const auto expect = std::vector<int> {
        1, 1, 1, 1, 1,
        1, 1, 1, 1, 1,
        1, 1, 1, 1, 1,
        0, 0, 1, 1, 1,
        1, 1, 1, 1, 1,
    };

    const auto& actnum = grid.getACTNUM();
    BOOST_CHECK_EQUAL_COLLECTIONS(actnum.begin(), actnum.end(),
                                  expect.begin(), expect.end());
}

BOOST_AUTO_TEST_CASE(GridBoxActnum4) {
    const auto es = Opm::EclipseState { createActnumBoxDeck4() };
    const auto& grid = es.getInputGrid();
    BOOST_CHECK_EQUAL(grid.getNumActive(), std::size_t{23});

    const auto expect = std::vector<int> {
        1, 1, 1, 1, 1,
        1, 1, 1, 1, 1,
        1, 1, 1, 1, 1,
        0, 0, 1, 1, 1,
        1, 1, 1, 1, 1,
    };

    const auto& actnum = grid.getACTNUM();
    BOOST_CHECK_EQUAL_COLLECTIONS(actnum.begin(), actnum.end(),
                                  expect.begin(), expect.end());
}

BOOST_AUTO_TEST_CASE(GridBoxActnum5) {
    const auto es = Opm::EclipseState { createActnumBoxDeck5() };
    const auto& grid = es.getInputGrid();
    BOOST_CHECK_EQUAL(grid.getNumActive(), std::size_t{23});

    const auto expect = std::vector<int> {
        1, 1, 1, 1, 1,
        1, 1, 1, 1, 1,
        1, 1, 1, 1, 1,
        0, 0, 1, 1, 1,
        1, 1, 1, 1, 1,
    };

    const auto& actnum = grid.getACTNUM();
    BOOST_CHECK_EQUAL_COLLECTIONS(actnum.begin(), actnum.end(),
                                  expect.begin(), expect.end());
}

BOOST_AUTO_TEST_CASE(GridActnumVia3D) {
    auto deck = createActnumDeck();

    Opm::EclipseState es( deck);
    const auto& fp = es.fieldProps();
    const auto& grid = es.getInputGrid();
    Opm::EclipseGrid grid2( grid );

    std::vector<int> actnum = {1, 1, 0, 1, 1, 0, 1, 1};
    Opm::EclipseGrid grid3( grid , actnum);

    BOOST_CHECK_NO_THROW(fp.get_int("ACTNUM"));
    BOOST_CHECK_NO_THROW(grid.getNumActive());
    BOOST_CHECK_EQUAL(grid.getNumActive(), std::size_t(2 * 2 * 2 - 1));

    BOOST_CHECK_NO_THROW(grid2.getNumActive());
    BOOST_CHECK_EQUAL(grid2.getNumActive(), std::size_t(2 * 2 * 2 - 1));

    BOOST_CHECK_EQUAL(grid3.getNumActive(), 6U);
}

BOOST_AUTO_TEST_CASE(GridActnumViaState) {
    auto deck = createActnumDeck();

    BOOST_CHECK_NO_THROW( std::unique_ptr<Opm::EclipseState>(new Opm::EclipseState( deck)));
    Opm::EclipseState es( deck);
    BOOST_CHECK_EQUAL(es.getInputGrid().getNumActive(), std::size_t(2 * 2 * 2 - 1));
}

BOOST_AUTO_TEST_CASE(GridDimsSPECGRID) {
    auto deck =  createDeckSPECGRID();
    auto gd = Opm::GridDims( deck );
    BOOST_CHECK_EQUAL(gd.getNX(), 13U);
    BOOST_CHECK_EQUAL(gd.getNY(), 17U);
    BOOST_CHECK_EQUAL(gd.getNZ(), 19U);
}

BOOST_AUTO_TEST_CASE(GridDimsDIMENS) {
    auto deck =  createDeckDIMENS();
    auto gd = Opm::GridDims( deck );
    BOOST_CHECK_EQUAL(gd.getNX(), 13U);
    BOOST_CHECK_EQUAL(gd.getNY(), 17U);
    BOOST_CHECK_EQUAL(gd.getNZ(), 19U);
}

BOOST_AUTO_TEST_CASE(ProcessedCopy) {
    Opm::EclipseGrid gd(10,10,10);
    std::vector<double> zcorn;
    std::vector<int> actnum;

    zcorn = gd.getZCORN();
    actnum = gd.getACTNUM();

    Opm::EclipseGrid gd1(gd , actnum );
    BOOST_CHECK( gd.equal( gd1 ));
    {
        Opm::EclipseGrid gd2(gd , zcorn.data() , actnum );
        BOOST_CHECK( gd.equal( gd2 ));
    }

    zcorn[0] -= 1.0;
    {
        Opm::EclipseGrid gd2(gd , zcorn.data() , actnum );
        BOOST_CHECK( !gd.equal( gd2 ));
    }

    {
        Opm::EclipseGrid gd2(gd , actnum );
        BOOST_CHECK( gd.equal( gd2 ));
    }

    actnum.assign( gd.getCartesianSize() , 1U);
    actnum[0] = 0;
    {
        Opm::EclipseGrid gd2(gd , actnum );
        BOOST_CHECK( !gd.equal( gd2 ));
        BOOST_CHECK( !gd2.cellActive( 0 ));
    }
}

BOOST_AUTO_TEST_CASE(regularCartGrid) {

    int nx = 3;
    int ny = 4;
    int nz = 5;

    double dx = 25;
    double dy = 35;
    double dz = 2;

    double ref_volume = dx* dy* dz;

    Opm::EclipseGrid grid(nx, ny, nz, dx, dy, dz);

    std::array<int, 3> dims = grid.getNXYZ();

    int nCells = dims[0]*dims[1]*dims[2];

    for (int n=0; n<nCells; n++){
        BOOST_CHECK_CLOSE(grid.getCellVolume(n), ref_volume, 1e-12);
        BOOST_CHECK_CLOSE(grid.getCellThickness(n), 2.0, 1e-12);
    }

    for (int k=0; k< dims[2]; k++){
        double ref_depth = k*dz + dz/2.0;
        for (int j=0; j< dims[1]; j++){
            for (int i=0; i< dims[0]; i++){
                BOOST_CHECK_CLOSE(grid.getCellDepth(i,j,k), ref_depth, 1e-12);
            }
        }
    }

    for (int k=0; k< dims[2]; k++){
        double ref_z = k*dz + dz/2.0;
        for (int j=0; j< dims[1]; j++){
            double ref_y = j*dy + dy/2.0;
            for (int i=0; i< dims[0]; i++){
                double ref_x = i*dx + dx/2.0;
                std::array<double, 3> cc = grid.getCellCenter(i, j, k);
                BOOST_CHECK_CLOSE(cc[0], ref_x, 1e-12);
                BOOST_CHECK_CLOSE(cc[1], ref_y, 1e-12);
                BOOST_CHECK_CLOSE(cc[2], ref_z, 1e-12);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(CellDepthOverride_FromEDIT_DEPTHKeyword)
{
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 2 1 1 /
GRID
DX
 2*10 /
DY
 2*10 /
DZ
 2*10 /
TOPS
 2*100 /

EDIT
DEPTH
 2*1000 /
END
)");

    const Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();

    BOOST_CHECK_CLOSE(grid.getCellDepth(0), 1000.0, 1e-12);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1), 1000.0, 1e-12);
    BOOST_CHECK_CLOSE(grid.getCellDepth(0, 0, 0), 1000.0, 1e-12);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1, 0, 0), 1000.0, 1e-12);
}

BOOST_AUTO_TEST_CASE(CellDepthOverride_FromEDIT_EQUALSKeyword)
{
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 2 1 1 /
GRID
DX
 2*10 /
DY
 2*10 /
DZ
 2*10 /
TOPS
 2*100 /

EDIT
EQUALS
 DEPTH 2000 2 2 1 1 1 1 /
/
END
)");

    const Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();

    // Unchanged cell should keep depth from grid geometry: TOPS + 0.5 * DZ.
    BOOST_CHECK_CLOSE(grid.getCellDepth(0), 105.0, 1e-12);
    BOOST_CHECK_CLOSE(grid.getCellDepth(0, 0, 0), 105.0, 1e-12);

    // EQUALS modifies only cell (2,1,1).
    BOOST_CHECK_CLOSE(grid.getCellDepth(1), 2000.0, 1e-12);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1, 0, 0), 2000.0, 1e-12);
}

BOOST_AUTO_TEST_CASE(ZcornMapper) {

    int nx = 3;
    int ny = 4;
    int nz = 5;

    Opm::EclipseGrid grid(nx, ny, nz);
    Opm::ZcornMapper zmp = grid.zcornMapper( );

    BOOST_CHECK_THROW(zmp.index(nx,1,1,0) , std::invalid_argument);
    BOOST_CHECK_THROW(zmp.index(0,ny,1,0) , std::invalid_argument);
    BOOST_CHECK_THROW(zmp.index(0,1,nz,0) , std::invalid_argument);
    BOOST_CHECK_THROW(zmp.index(0,1,2,8) , std::invalid_argument);

    grid.fixupZCORN();

    std::vector<int> actnum = grid.getACTNUM();
    std::vector<double> zcorn = grid.getZCORN();

    zcorn[42] = zcorn[42] + 2.0;
    zcorn[96] = zcorn[96] + 2.0;

    Opm::EclipseGrid grid2(grid , zcorn.data() , actnum );
    auto points_adjusted = grid2.getZcornFixed();
    BOOST_CHECK_EQUAL( points_adjusted , 4U );

    points_adjusted = grid2.fixupZCORN();
    BOOST_CHECK_EQUAL( points_adjusted , 0U );

    zcorn = grid.getZCORN();

    BOOST_CHECK( zmp.validZCORN( zcorn ));

    // Manually destroy it - cell internal
    zcorn[ zmp.index(0,0,0,4) ] = zcorn[ zmp.index(0,0,0,0) ] - 0.1;
    BOOST_CHECK( !zmp.validZCORN( zcorn ));
    points_adjusted = zmp.fixupZCORN( zcorn );
    BOOST_CHECK_EQUAL( points_adjusted , 1U );
    BOOST_CHECK( zmp.validZCORN( zcorn ));

    // Manually destroy it - cell 2 cell
    zcorn[ zmp.index(0,0,0,4) ] = zcorn[ zmp.index(0,0,1,0) ] + 0.1;
    BOOST_CHECK( !zmp.validZCORN( zcorn ));
    points_adjusted = zmp.fixupZCORN( zcorn );
    BOOST_CHECK_EQUAL( points_adjusted , 1U );
    BOOST_CHECK( zmp.validZCORN( zcorn ));

    // Manually destroy it - cell 2 cell and cell internal
    zcorn[ zmp.index(0,0,0,4) ] = zcorn[ zmp.index(0,0,1,0) ] + 0.1;
    zcorn[ zmp.index(0,0,0,0) ] = zcorn[ zmp.index(0,0,0,4) ] + 0.1;
    BOOST_CHECK( !zmp.validZCORN( zcorn ));
    points_adjusted = zmp.fixupZCORN( zcorn );
    BOOST_CHECK_EQUAL( points_adjusted , 2U );
    BOOST_CHECK( zmp.validZCORN( zcorn ));
}

BOOST_AUTO_TEST_CASE(MoveTest) {
    int nx = 3;
    int ny = 4;
    int nz = 5;
    Opm::EclipseGrid grid1(nx,ny,nz);
    Opm::EclipseGrid grid2( std::move( grid1 )); // grid2 should be move constructed from grid1

    BOOST_CHECK( !grid1.circle( ));
}

namespace {

Opm::Deck radial_missing_INRAD() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 10 /\n"
        "RADIAL\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(RadialTest) {
    Opm::Deck deck = radial_missing_INRAD();
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, std::invalid_argument);
}

namespace {

Opm::Deck radial_keywords_DRV_size_mismatch() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "10 6 12 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "9*1 /\n"
        "DTHETAV\n"
        "6*60 /\n"
        "DZV\n"
        "12*0.25 /\n"
        "BOX\n"
        "1 10 1 6 1 1 /\n"
        "TOPS\n"
        "60*0.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  720*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

Opm::Deck radial_keywords_DZV_size_mismatch() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "10 6 12 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "10*1 /\n"
        "DTHETAV\n"
        "6*60 /\n"
        "DZV\n"
        "11*0.25 /\n"
        "BOX\n"
        "1 10 1 6 1 1 /\n"
        "TOPS\n"
        "60*0.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  720*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

Opm::Deck radial_keywords_DZ_size_mismatch() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "10 6 12 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "10*1 /\n"
        "DTHETAV\n"
        "6*60 /\n"
        "DZ\n"
        "660*0.25 /\n"
        "BOX\n"
        "1 10 1 6 1 1 /\n"
        "TOPS\n"
        "60*0.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  720*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

Opm::Deck radial_keywords_DTHETAV_size_mismatch() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "10 6 12 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "10*1 /\n"
        "DTHETAV\n"
        "5*60 /\n"
        "DZV\n"
        "12*0.25 /\n"
        "BOX\n"
        "1 10 1 6 1 1 /\n"
        "TOPS\n"
        "60*0.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  720*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

// 65 TOPS values: neither the grid nor its top layer.
Opm::Deck radial_keywords_TOPS_size_mismatch() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "10 6 12 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "10*1 /\n"
        "DTHETAV\n"
        "6*60 /\n"
        "DZV\n"
        "12*0.25 /\n"
        "TOPS\n"
        "65*0.0 /\n"
        "PORO \n"
        "  720*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

Opm::Deck radial_keywords_ANGLE_OVERFLOW() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "10 6 12 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "10*1 /\n"
        "DTHETAV\n"
        "6*70 /\n"
        "DZV\n"
        "12*0.25 /\n"
        "BOX\n"
        "1 10 1 6 1 1 /\n"
        "TOPS\n"
        "60*0.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  720*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(RadialKeywords_SIZE_ERROR) {
    BOOST_CHECK_THROW( Opm::EclipseGrid{ radial_keywords_DRV_size_mismatch() } , std::invalid_argument);
    BOOST_CHECK_THROW( Opm::EclipseGrid{ radial_keywords_DZV_size_mismatch() } , std::invalid_argument);
    BOOST_CHECK_THROW( Opm::EclipseGrid{ radial_keywords_DZ_size_mismatch() } , std::invalid_argument);
    BOOST_CHECK_THROW( Opm::EclipseGrid{ radial_keywords_TOPS_size_mismatch() } , Opm::OpmInputError);
    BOOST_CHECK_THROW( Opm::EclipseGrid{ radial_keywords_DTHETAV_size_mismatch() } , std::invalid_argument);
    BOOST_CHECK_THROW( Opm::EclipseGrid{ radial_keywords_ANGLE_OVERFLOW() } , std::invalid_argument);
}

namespace {

Opm::Deck spider_details() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "1 5 2 /\n"
        "SPIDER\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "1 /\n"
        "DTHETAV\n"
        "3*90 60 30/\n"
        "DZV\n"
        "2*1 /\n"
        "BOX\n"
        "1 1 1 5 1 1 /\n"
        "TOPS\n"
        "5*1.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  10*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(SpiderDetails) {
    Opm::Deck deck = spider_details();
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 0 , 0 ) , 0.5*(2*2 - 1)*1, 0.0001);
    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 3 , 0 ) , sqrt(3.0)*0.25*( 4 - 1 ) , 0.0001);
    auto pos0 = grid.getCellCenter(0,0,0);
    auto pos2 = grid.getCellCenter(0,2,0);

    BOOST_CHECK_CLOSE( std::get<0>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos0) , 1.50 , 0.0001);

    BOOST_CHECK_CLOSE( std::get<0>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos2) , 1.50 , 0.0001);

    {
        const auto& p0 = grid.getCornerPos( 0,0,0 , 0 );
        const auto& p6 = grid.getCornerPos( 0,0,0 , 6 );
        BOOST_CHECK_CLOSE( p0[0]*p0[0] + p0[1]*p0[1] , 1.0, 0.0001);
        BOOST_CHECK_CLOSE( p6[0]*p6[0] + p6[1]*p6[1] , 1.0, 0.0001);

        BOOST_CHECK_THROW( grid.getCornerPos( 0,0,0 , 8 ) , std::invalid_argument);
    }
}

namespace {

Opm::Deck spider_details_dz() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "1 5 2 /\n"
        "SPIDER\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "1 /\n"
        "DTHETAV\n"
        "3*90 60 30/\n"
        "DZ\n"
        "10*1 /\n"
        "BOX\n"
        "1 1 1 5 1 1 /\n"
        "TOPS\n"
        "5*1.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  10*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(SpiderDetailsDZ) {
    Opm::Deck deck = spider_details_dz();
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 0 , 0 ) , 0.5*(2*2 - 1)*1, 0.0001);
    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 3 , 0 ) , sqrt(3.0)*0.25*( 4 - 1 ) , 0.0001);
    auto pos0 = grid.getCellCenter(0,0,0);
    auto pos2 = grid.getCellCenter(0,2,0);

    BOOST_CHECK_CLOSE( std::get<0>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos0) , 1.50 , 0.0001);

    BOOST_CHECK_CLOSE( std::get<0>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos2) , 1.50 , 0.0001);

    {
        const auto& p0 = grid.getCornerPos( 0,0,0 , 0 );
        const auto& p6 = grid.getCornerPos( 0,0,0 , 6 );
        BOOST_CHECK_CLOSE( p0[0]*p0[0] + p0[1]*p0[1] , 1.0, 0.0001);
        BOOST_CHECK_CLOSE( p6[0]*p6[0] + p6[1]*p6[1] , 1.0, 0.0001);

        BOOST_CHECK_THROW( grid.getCornerPos( 0,0,0 , 8 ) , std::invalid_argument);
    }
}

namespace {

Opm::Deck radial_details() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "1 5 2 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "1 /\n"
        "DTHETAV\n"
        "3*90 60 30/\n"
        "DZV\n"
        "2*1 /\n"
        "BOX\n"
        "1 1 1 5 1 1 /\n"
        "TOPS\n"
        "5*1.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  10*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(RadialDetails) {
    Opm::Deck deck = radial_details();
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 0 , 0 ) , 0.75 * std::numbers::pi, 0.0001);
    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 3 , 0 ) , 0.5 * std::numbers::pi , 0.0001);
    auto pos0 = grid.getCellCenter(0,0,0);
    auto pos2 = grid.getCellCenter(0,2,0);

    BOOST_CHECK_CLOSE( std::get<0>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos0) , 1.50 , 0.0001);

    BOOST_CHECK_CLOSE( std::get<0>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos2) , 1.50 , 0.0001);

    {
        const auto& p0 = grid.getCornerPos( 0,0,0 , 0 );
        const auto& p6 = grid.getCornerPos( 0,0,0 , 6 );
        BOOST_CHECK_CLOSE( p0[0]*p0[0] + p0[1]*p0[1] , 1.0, 0.0001);
        BOOST_CHECK_CLOSE( p6[0]*p6[0] + p6[1]*p6[1] , 1.0, 0.0001);

        BOOST_CHECK_THROW( grid.getCornerPos( 0,0,0 , 8 ) , std::invalid_argument);
    }
}

namespace {

Opm::Deck radial_details_dz() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "1 5 2 /\n"
        "RADIAL\n"
        "GRID\n"
        "INRAD\n"
        "1 /\n"
        "DRV\n"
        "1 /\n"
        "DTHETAV\n"
        "3*90 60 30/\n"
        "DZ\n"
        "10*1 /\n"
        "BOX\n"
        "1 1 1 5 1 1 /\n"
        "TOPS\n"
        "5*1.0 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  10*0.15 /"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(RadialDetailsDZ) {
    Opm::Deck deck = radial_details_dz();
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 0 , 0 ) , 0.75 * std::numbers::pi, 0.0001);
    BOOST_CHECK_CLOSE( grid.getCellVolume( 0 , 3 , 0 ) , 0.5 * std::numbers::pi , 0.0001);
    auto pos0 = grid.getCellCenter(0,0,0);
    auto pos2 = grid.getCellCenter(0,2,0);

    BOOST_CHECK_CLOSE( std::get<0>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos0) , 0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos0) , 1.50 , 0.0001);

    BOOST_CHECK_CLOSE( std::get<0>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<1>(pos2) , -0.75 , 0.0001);
    BOOST_CHECK_CLOSE( std::get<2>(pos2) , 1.50 , 0.0001);

    {
        const auto& p0 = grid.getCornerPos( 0,0,0 , 0 );
        const auto& p6 = grid.getCornerPos( 0,0,0 , 6 );
        BOOST_CHECK_CLOSE( p0[0]*p0[0] + p0[1]*p0[1] , 1.0, 0.0001);
        BOOST_CHECK_CLOSE( p6[0]*p6[0] + p6[1]*p6[1] , 1.0, 0.0001);

        BOOST_CHECK_THROW( grid.getCornerPos( 0,0,0 , 8 ) , std::invalid_argument);
    }
}

BOOST_AUTO_TEST_CASE(CoordMapper) {
    std::size_t nx = 10;
    std::size_t ny = 7;
    Opm::CoordMapper cmp = Opm::CoordMapper( nx , ny );
    BOOST_CHECK_THROW( cmp.index(12,6,0,0), std::invalid_argument );
    BOOST_CHECK_THROW( cmp.index(10,8,0,0), std::invalid_argument );
    BOOST_CHECK_THROW( cmp.index(10,7,5,0), std::invalid_argument );
    BOOST_CHECK_THROW( cmp.index(10,5,1,2), std::invalid_argument );

    BOOST_CHECK_EQUAL( cmp.index(10,7,2,1) + 1 , cmp.size( ));
}

namespace {

Opm::Deck createCARTDeckTest3x4x2() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 3 4 2 /\n"
        "GRID\n"
        "DX\n"
        "100 120 110 100 120 110 100 120 110 100 120 110 /\n"
        "DY\n"
        "70  80  85  80  70  80  85  80  70  80  85  80 /\n"
        "DZ\n"
        "12*25 12*35 /\n"
        "BOX\n"
        "1 3 1 4 1 1 /\n"
        "TOPS\n"
        "2500 2510 2520  2520 2530 2540  2540 2550 2560  2560 2570 2580 /\n"
        "ENDBOX\n"
        "PORO \n"
        "  24*0.15 /"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CART_Deck_3x4x2) {

    Opm::Deck deck1 = createCARTDeckTest3x4x2();
    Opm::EclipseGrid grid1( deck1 );

    const std::vector<double> t_coord = grid1.getCOORD();
    const std::vector<double> t_zcorn = grid1.getZCORN();

    std::vector<float> ref_coord = {0, 0, 2500, 0, 0, 2560, 100, 0, 2510, 100, 0, 2570, 220, 0, 2520, 220, 0,
        2580, 330, 0, 2520, 330, 0, 2580, 0, 70, 2520, 0, 70, 2580, 100, 80, 2530, 100, 80, 2590, 220, 85,
        2540, 220, 85, 2600, 330, 85, 2540, 330, 85, 2600, 0, 150, 2540, 0, 150, 2600, 100, 150, 2550, 100,
        150, 2610, 220, 165, 2560, 220, 165, 2620, 330, 165, 2560, 330, 165, 2620, 0, 235, 2560, 0, 235,
        2620, 100, 230, 2570, 100, 230, 2630, 220, 235, 2580, 220, 235, 2640, 330, 235, 2580, 330, 235,
        2640, 0, 315, 2560, 0, 315, 2620, 100, 315, 2570, 100, 315, 2630, 220, 315, 2580, 220, 315, 2640,
        330, 315, 2580, 330, 315, 2640};

    std::vector<float> ref_zcorn = {2500, 2500, 2510, 2510, 2520, 2520, 2500, 2500, 2510, 2510, 2520, 2520,
        2520, 2520, 2530, 2530, 2540, 2540, 2520, 2520, 2530, 2530, 2540, 2540, 2540, 2540, 2550, 2550, 2560,
        2560, 2540, 2540, 2550, 2550, 2560, 2560, 2560, 2560, 2570, 2570, 2580, 2580, 2560, 2560, 2570, 2570,
        2580, 2580, 2525, 2525, 2535, 2535, 2545, 2545, 2525, 2525, 2535, 2535, 2545, 2545, 2545, 2545, 2555,
        2555, 2565, 2565, 2545, 2545, 2555, 2555, 2565, 2565, 2565, 2565, 2575, 2575, 2585, 2585, 2565, 2565,
        2575, 2575, 2585, 2585, 2585, 2585, 2595, 2595, 2605, 2605, 2585, 2585, 2595, 2595, 2605, 2605, 2525,
        2525, 2535, 2535, 2545, 2545, 2525, 2525, 2535, 2535, 2545, 2545, 2545, 2545, 2555, 2555, 2565, 2565,
        2545, 2545, 2555, 2555, 2565, 2565, 2565, 2565, 2575, 2575, 2585, 2585, 2565, 2565, 2575, 2575, 2585,
        2585, 2585, 2585, 2595, 2595, 2605, 2605, 2585, 2585, 2595, 2595, 2605, 2605, 2560, 2560, 2570, 2570,
        2580, 2580, 2560, 2560, 2570, 2570, 2580, 2580, 2580, 2580, 2590, 2590, 2600, 2600, 2580, 2580, 2590,
        2590, 2600, 2600, 2600, 2600, 2610, 2610, 2620, 2620, 2600, 2600, 2610, 2610, 2620, 2620, 2620, 2620,
        2630, 2630, 2640, 2640, 2620, 2620, 2630, 2630, 2640, 2640};

    BOOST_CHECK_EQUAL( t_coord.size() , ref_coord.size());

    for (std::size_t i=0; i< t_coord.size(); i++) {
        BOOST_CHECK_CLOSE( t_coord[i] , ref_coord[i], 1.0e-5);
    }

    BOOST_CHECK_EQUAL( t_zcorn.size() , ref_zcorn.size());

    for (std::size_t i=0; i< t_zcorn.size(); i++) {
        BOOST_CHECK_CLOSE( t_zcorn[i] , ref_zcorn[i], 1.0e-5);
    }
}

namespace {

Opm::Deck createCARTDeckDEPTHZ_2x3x2() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 2 3 2 /\n"
        "GRID\n"
        "DXV\n"
        "100 120 /\n"
        "DYV\n"
        "70  80  85 /\n"
        "DZV\n"
        "25 35 /\n"
        "DEPTHZ\n"
        "2500 2510 2520  2502 2512 2522  2504 2514 2524  2505 2515 2525 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    return parser.parseString( deckData) ;
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(CART_Deck_DEPTHZ_2x3x2) {

    Opm::Deck deck1 = createCARTDeckDEPTHZ_2x3x2();
    Opm::EclipseGrid grid1( deck1 );

    std::vector<double> ref_coord = { 0, 0, 2500, 0, 0, 2560, 100, 0, 2510, 100, 0, 2570, 220, 0, 2520, 220, 0,
        2580, 0, 70, 2502, 0, 70, 2562, 100, 70, 2512, 100, 70, 2572, 220, 70, 2522, 220, 70, 2582, 0, 150,
        2504, 0, 150, 2564, 100, 150, 2514, 100, 150, 2574, 220, 150, 2524, 220, 150, 2584, 0, 235, 2505, 0,
        235, 2565, 100, 235, 2515, 100, 235, 2575, 220, 235, 2525, 220, 235, 2585 };

    std::vector<double> ref_zcorn = { 2500, 2510, 2510, 2520, 2502, 2512, 2512, 2522, 2502, 2512, 2512, 2522,
        2504, 2514, 2514, 2524, 2504, 2514, 2514, 2524, 2505, 2515, 2515, 2525, 2525, 2535, 2535, 2545, 2527,
        2537, 2537, 2547, 2527, 2537, 2537, 2547, 2529, 2539, 2539, 2549, 2529, 2539, 2539, 2549, 2530, 2540,
        2540, 2550, 2525, 2535, 2535, 2545, 2527, 2537, 2537, 2547, 2527, 2537, 2537, 2547, 2529, 2539, 2539,
        2549, 2529, 2539, 2539, 2549, 2530, 2540, 2540, 2550, 2560, 2570, 2570, 2580, 2562, 2572, 2572, 2582,
        2562, 2572, 2572, 2582, 2564, 2574, 2574, 2584, 2564, 2574, 2574, 2584, 2565, 2575, 2575, 2585 };

    const std::vector<double> t_coord = grid1.getCOORD();
    const std::vector<double> t_zcorn = grid1.getZCORN();

    BOOST_CHECK_EQUAL( t_coord.size() , ref_coord.size());

    for (std::size_t i=0; i< t_coord.size(); i++) {
        BOOST_CHECK_CLOSE( t_coord[i] , ref_coord[i], 1.0e-5);
    }

    BOOST_CHECK_EQUAL( t_zcorn.size() , ref_zcorn.size());

    for (std::size_t i=0; i< t_zcorn.size(); i++) {
        BOOST_CHECK_CLOSE( t_zcorn[i] , ref_zcorn[i], 1.0e-5);
    }
}

namespace {

Opm::Deck BAD_CP_GRID() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "2 2 2 /\n"
        "GRID\n"
        "SPECGRID\n"
        " 2 2 2 1 F /\n"
        "COORD\n"
        "  2002.0000  2002.0000   100.0000   1999.8255  1999.9127   108.4935\n"
        "  2011.9939  2000.0000   100.3490   2009.8194  1999.9127   108.8425\n"
        "  2015.9878  2000.0000   100.6980   2019.8133  1999.9127   109.1915\n"
        "  2000.0000  2009.9985   100.1745   1999.8255  2009.9112   108.6681 \n"
        "  2010.9939  2011.9985   100.5235   2009.8194  2009.9112   109.0170\n"
        "  2019.9878  2009.9985   100.8725   2019.8133  2009.9112   109.3660\n"
        "  2005.0000  2019.9970   100.3490   1999.8255  2019.9097   108.8426\n"
        "  2009.9939  2019.9970   100.6980   2009.8194  2019.9097   109.1916\n"
        "  2016.9878  2019.9970   101.0470   2019.8133  2019.9097   109.5406 /\n"
        "ZCORN\n"
        "    98.0000   100.3490    97.3490   100.6980   100.1745   100.5235\n"
        "   100.5235   100.8725   100.1745   100.5235   100.5235   100.8725\n"
        "   100.3490   101.6980   101.6980   102.5470   102.4973   102.1463\n"
        "   103.2463   104.1953   103.6719   104.0209   104.0209   104.3698\n"
        "   103.6719   104.0209   104.0209   104.3698   103.8464   104.1954\n"
        "   104.1954   104.5444   103.4973   103.8463   103.8463   104.1953\n"
        "   103.6719   104.0209   104.0209   104.3698   103.6719   104.0209\n"
        "   104.0209   104.3698   103.8464   104.1954   104.1954   104.5444\n"
        "   108.4935   108.8425   108.8425   109.1915   108.6681   109.0170\n"
        "   109.0170   109.3660   108.6681   109.0170   109.0170   109.3660\n"
        "   108.8426   109.1916   109.1916   109.5406  /\n"
        "\n"
        "PORO\n"
        "  8*0.15 /\n"
        "EDIT\n";

    Opm::Parser parser;
    return parser.parseString( deckData);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(SAVE_FIELD_UNITS) {

    const char* deckData =

        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 4 4 3 /\n"
        "FIELD\n"
        "GRID\n"
        "DX\n"
        " 48*300 /\n"
        "DY\n"
        " 48*300 /\n"
        "DZ\n"
        " 16*20 16*30 16*50 / \n"
        "BOX\n"
        " 1 4 1 4 1 1 /\n"
        "TOPS\n"
        " 16*8325 / \n"
        "ENDBOX\n"
        "PORO\n"
        "  48*0.15 /\n"
        "EDIT\n"
        "\n";

    std::vector<float> ref2_mapaxes = {0.0, 101.1, 0.0, 0.0, 102.2, 0.0 };
    std::vector<float> ref3_mapaxes = {0.0, 102.2, 0.0, 0.0, 103.3, 0.0 };

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;

    Opm::EclipseState es(deck);
    Opm::UnitSystem units = es.getDeckUnitSystem();
    const auto length = ::Opm::UnitSystem::measure::length;

    const auto& grid1 = es.getInputGrid();

    Opm::NNC nnc(grid1,  deck);
    {
        WorkArea work;

        time_t timer;
        time(&timer);

        std::string fileName = "TMP.EGRID";
        const bool formatted = false;
        grid1.save(fileName, formatted, nnc.input(), units);

        Opm::EclIO::EclFile file1(fileName);

        // Values getZCORNed from the grid needs to be converted from SI to Field units
        // and then converted from double to single precissions before comparing with values saved to
        // the EGRID file

        // check coord
        const std::vector<float> coord_egrid = file1.get<float>("COORD");
        std::vector<double> coord_input_si = grid1.getCOORD();

        BOOST_CHECK(coord_egrid.size() == coord_input_si.size());

        std::vector<float> coord_input_f;
        coord_input_f.reserve(coord_input_si.size());

        for (std::size_t n = 0; n < coord_egrid.size(); n++) {
            coord_input_f.push_back(static_cast<float>(units.from_si(length, coord_input_si[n])));
            BOOST_CHECK_CLOSE(coord_input_f[n], coord_egrid[n], 1e-6);
        }

        // check zcorn
        const std::vector<float> zcorn_egrid = file1.get<float>("ZCORN");
        std::vector<double> zcorn_input_si = grid1.getZCORN();

        BOOST_CHECK(zcorn_egrid.size() == zcorn_input_si.size());

        std::vector<float> zcorn_input_f;
        zcorn_input_f.reserve(zcorn_input_si.size());

        for (std::size_t n = 0; n < zcorn_egrid.size(); n++) {
            zcorn_input_f.push_back(static_cast<float>(units.from_si(length, zcorn_input_si[n])));
            BOOST_CHECK_CLOSE(zcorn_input_f[n], zcorn_egrid[n], 1e-6);
        }

        BOOST_CHECK(file1.hasKey("GRIDUNIT"));
        const std::vector<std::string> gridunits = file1.get<std::string>("GRIDUNIT");

        BOOST_CHECK(gridunits[0] == "FEET");

        // input deck do not hold MAPAXES or MAPUNITS entries. Below keywords should not be written to EGRID file
        BOOST_CHECK(!file1.hasKey("MAPAXES"));
        BOOST_CHECK(!file1.hasKey("MAPUNITS"));

        // this deck do not have any nnc. Below keywords should not be written to EGRID file
        BOOST_CHECK(!file1.hasKey("NNCHEAD"));
        BOOST_CHECK(!file1.hasKey("NNC1"));
        BOOST_CHECK(!file1.hasKey("NNC2"));

        // testing deck in field units and MAPUNITS in METRES
        const char* deckData2 =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            " 4 4 3 /\n"
            "FIELD\n"
            "GRID\n"
            "MAPUNITS\n"
            " METRES /\n"
            "MAPAXES\n"
            " 0.0  101.1  0.0  0.0  102.2  0.0  /\n"
            "DX\n"
            " 48*300 /\n"
            "DY\n"
            " 48*300 /\n"
            "DZ\n"
            " 16*20 16*30 16*50 / \n"
            "BOX\n"
            " 1 4 1 4 1 1 /\n"
            "TOPS\n"
            " 16*8325 / \n"
            "ENDBOX\n"
            "PORO\n"
            "  48*0.15 /\n"
            "EDIT\n"
            "\n";

        auto deck2 = parser.parseString(deckData2);

        Opm::EclipseState es2(deck2);
        const auto& grid2 = es2.getInputGrid();
        Opm::NNC nnc2(grid2, deck2);


        std::string fileName2 = "TMP2.FEGRID";

        grid2.save(fileName2, true, nnc2.input(), units);

        Opm::EclIO::EclFile file2(fileName2);

        const std::vector<std::string>& test_mapunits2 = file2.get<std::string>("MAPUNITS");
        BOOST_CHECK(test_mapunits2[0] == "METRES");

        const std::vector<float>& test_mapaxes2 = file2.get<float>("MAPAXES");

        BOOST_CHECK(test_mapaxes2.size() == ref2_mapaxes.size());

        for (std::size_t n = 0; n < ref2_mapaxes.size(); n++) {
            BOOST_CHECK_EQUAL(ref2_mapaxes[n], test_mapaxes2[n]);
        }

        // testing deck in field units and MAPUNITS in FEET
        const char* deckData3 =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            " 4 4 3 /\n"
            "FIELD\n"
            "GRID\n"
            "MAPUNITS\n"
            " FEET /\n"
            "MAPAXES\n"
            " 0.0  102.2  0.0  0.0  103.3  0.0  /\n"
            "DX\n"
            " 48*300 /\n"
            "DY\n"
            " 48*300 /\n"
            "DZ\n"
            " 16*20 16*30 16*50 / \n"
            "BOX\n"
            " 1 4 1 4 1 1 /\n"
            "TOPS\n"
            " 16*8325 / \n"
            "ENDBOX\n"
            "PORO\n"
            "  48*0.15 /\n"
            "EDIT\n"
            "\n";

        auto deck3 = parser.parseString(deckData3);

        Opm::EclipseState es3(deck3);
        Opm::UnitSystem units3 = es.getDeckUnitSystem();
        const auto& grid3 = es3.getInputGrid();
        Opm::NNC nnc3(grid3, deck3);


        std::string fileName3 = "TMP3.FEGRID";

        grid3.save(fileName3, true, nnc3.input(), units3);

        Opm::EclIO::EclFile file3(fileName3);

        const std::vector<std::string>& test_mapunits3 = file3.get<std::string>("MAPUNITS");
        BOOST_CHECK(test_mapunits3[0] == "FEET");

        const std::vector<float>& test_mapaxes3 = file3.get<float>("MAPAXES");

        BOOST_CHECK(test_mapaxes3.size() == ref3_mapaxes.size());

        for (std::size_t n = 0; n < ref3_mapaxes.size(); n++) {
            BOOST_CHECK(ref3_mapaxes[n] == test_mapaxes3[n]);
        }
    }
}

BOOST_AUTO_TEST_CASE(SAVE_METRIC_UNITS) {

    const char* deckData1 =

        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 4 4 3 /\n"
        "GRID\n"
        "MAPAXES\n"
        " 0.0 45000.0 0.0 0.0 720000.0 0.0 / \n"
        "MAPUNITS\n"
        " METRES / \n"
        "DX\n"
        " 48*300 /\n"
        "DY\n"
        " 48*300 /\n"
        "DZ\n"
        " 16*20 16*30 16*50 / \n"
        "BOX\n"
        " 1 4 1 4 1 1 /\n"
        "TOPS\n"
        " 16*8325 / \n"
        "ENDBOX\n"
        "NNC\n"
        " 2 2 1  2 3 2   0.95 / \n"
        " 3 2 1  3 3 2   1.05 / \n"
        " 4 2 1  4 3 2   1.15 / \n"
        "/ \n"
        "PORO\n"
        "  48*0.15 /\n"
        "EDIT\n"
        "\n";

    std::vector<float> ref_mapaxes1 = { 0.0, 45000.0, 0.0, 0.0, 720000.0, 0.0 };
    std::vector<float> ref_mapaxes2 = { 0.0, 450.0, 0.0, 0.0, 7200.0, 0.0 };

    Opm::Parser parser;
    auto deck1 = parser.parseString( deckData1) ;

    Opm::EclipseState es1(deck1);
    Opm::UnitSystem units1 = es1.getDeckUnitSystem();
    const auto length = ::Opm::UnitSystem::measure::length;

    const auto& grid1 = es1.getInputGrid();
    Opm::NNC nnc(grid1, deck1);

    time_t timer;
    time(&timer);

    {
        WorkArea work;
        std::string fileName = "TMP.FEGRID";
        const bool formatted = true;
        grid1.save(fileName, formatted, nnc.input(), units1);

        Opm::EclIO::EclFile file1(fileName);

        // Values getZCORNed from the grid have same units as input deck (metric), however these needs to be
        // converted from double to single precissions before comparing with values saved to the EGRID file

        // check coord
        const std::vector<float> coord_egrid = file1.get<float>("COORD");
        std::vector<double> coord_input_si = grid1.getCOORD();

        BOOST_CHECK(coord_egrid.size() == coord_input_si.size());

        std::vector<float> coord_input_f;
        coord_input_f.reserve(coord_input_si.size());

        for (std::size_t n = 0; n < coord_egrid.size(); n++) {
            coord_input_f.push_back(static_cast<float>(units1.from_si(length, coord_input_si[n])));
            BOOST_CHECK_CLOSE(coord_input_f[n], coord_egrid[n], 1e-6);
        }

        // check zcorn
        const std::vector<float> zcorn_egrid = file1.get<float>("ZCORN");
        std::vector<double> zcorn_input_si = grid1.getZCORN();

        BOOST_CHECK(zcorn_egrid.size() == zcorn_input_si.size());

        std::vector<float> zcorn_input_f;
        zcorn_input_f.reserve(zcorn_input_si.size());

        for (std::size_t n = 0; n < zcorn_egrid.size(); n++) {
            zcorn_input_f.push_back(static_cast<float>(units1.from_si(length, zcorn_input_si[n])));
            BOOST_CHECK_CLOSE(zcorn_input_f[n], zcorn_egrid[n], 1e-6);
        }

        BOOST_CHECK(file1.hasKey("GRIDUNIT"));
        const std::vector<std::string> gridunits = file1.get<std::string>("GRIDUNIT");

        BOOST_CHECK(gridunits[0] == "METRES");

        BOOST_CHECK(file1.hasKey("MAPAXES"));
        std::vector<float> mapaxes = file1.get<float>("MAPAXES");

        for (std::size_t n = 0; n < 6; n++) {
            BOOST_CHECK_CLOSE(mapaxes[n], ref_mapaxes1[n], 1e-6);
        }

        BOOST_CHECK(file1.hasKey("MAPUNITS"));
        BOOST_CHECK(gridunits[0] == "METRES");

        BOOST_CHECK(file1.hasKey("NNCHEAD"));
        const std::vector<int> nnchead = file1.get<int>("NNCHEAD");

        BOOST_CHECK(nnchead[0] == static_cast<int>(nnc.input().size()));

        std::vector<int> ref_nnc1 = {6, 7, 8};
        std::vector<int> ref_nnc2 = {26, 27, 28};

        BOOST_CHECK(file1.hasKey("NNC1"));
        BOOST_CHECK(file1.hasKey("NNC2"));

        const std::vector<int> nnc1 = file1.get<int>("NNC1");
        const std::vector<int> nnc2 = file1.get<int>("NNC2");

        BOOST_CHECK(nnc1.size() == nnc2.size());

        for (std::size_t n = 0; n < nnc1.size(); n++) {
            BOOST_CHECK(nnc1[n] == ref_nnc1[n]);
        }

        for (std::size_t n = 0; n < nnc2.size(); n++) {
            BOOST_CHECK(nnc2[n] == ref_nnc2[n]);
        }

        // testing deck in metric units with mapaxes in field units
        const char* deckData2 =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            " 4 4 3 /\n"
            "GRID\n"
            "MAPAXES\n"
            " 0.0 450.0 0.0 0.0 7200.0 0.0 / \n"
            "MAPUNITS\n"
            " FEET / \n"
            "DX\n"
            " 48*300 /\n"
            "DY\n"
            " 48*300 /\n"
            "DZ\n"
            " 16*20 16*30 16*50 / \n"
            "BOX\n"
            " 1 4 1 4 1 1 /\n"
            "TOPS\n"
            " 16*8325 / \n"
            "ENDBOX\n"
            "NNC\n"
            " 2 2 1  2 3 2   0.95 / \n"
            " 3 2 1  3 3 2   1.05 / \n"
            " 4 2 1  4 3 2   1.15 / \n"
            "/ \n"
            "PORO\n"
            "  48*0.15 /\n"
            "EDIT\n"
            "\n";

        auto deck2 = parser.parseString(deckData2);

        Opm::EclipseState es2(deck2);
        Opm::UnitSystem units2 = es2.getDeckUnitSystem();

        const auto& grid2 = es2.getInputGrid();
        // Opm::NNC nnc( deck2 );

        std::string fileName2 = "TMP2.FEGRID";

        grid2.save(fileName2, true, nnc.input(), units2);

        Opm::EclIO::EclFile file2(fileName2);

        const std::vector<std::string>& test_mapunits2 = file2.get<std::string>("MAPUNITS");
        BOOST_CHECK(test_mapunits2[0] == "FEET");

        const std::vector<float>& test_mapaxes2 = file2.get<float>("MAPAXES");

        BOOST_CHECK(test_mapaxes2.size() == ref_mapaxes2.size());

        for (std::size_t n = 0; n < ref_mapaxes2.size(); n++) {
            BOOST_CHECK(ref_mapaxes2[n] == test_mapaxes2[n]);
        }
    }
}

BOOST_AUTO_TEST_CASE(CalcCellDims) {

    Opm::Deck deck = BAD_CP_GRID();
    Opm::EclipseGrid grid( deck );

    std::array<int, 3> dims = grid.getNXYZ();

    std::size_t nCells = dims[0]*dims[1]*dims[2];

    std::vector<double> dz_ref = { 0.33223500E+01, 0.40973248E+01, 0.32474000E+01, 0.28723750E+01, 0.49961748E+01, 0.49961748E+01,
                                   0.49961748E+01, 0.49961748E+01
                                 };

    std::vector<double> dx_ref = { 0.10309320E+02, 0.70301223E+01, 0.84377403E+01, 0.85725355E+01, 0.10140956E+02, 0.89693098E+01,
                                   0.94102650E+01, 0.94102678E+01
                                 };

    std::vector<double> dy_ref = { 0.99226236E+01, 0.10826077E+02, 0.93370037E+01, 0.93144703E+01, 0.10008223E+02, 0.10302064E+02,
                                   0.97221985E+01, 0.97221985E+01
                                 };

    std::vector<double> depth_ref = { 0.10142293E+03, 0.10190942E+03, 0.10230995E+03, 0.10284644E+03, 0.10625719E+03,
                                      0.10660616E+03, 0.10643174E+03, 0.10678072E+03
                                    };

    for (std::size_t n=0; n<nCells; n++) {

        BOOST_CHECK_CLOSE( grid.getCellThickness(n) , dz_ref[n], 1e-5 );

        std::array<double, 3> cellDims = grid.getCellDims(n);

        BOOST_CHECK_CLOSE( cellDims[0] , dx_ref[n], 1e-5 );
        BOOST_CHECK_CLOSE( cellDims[1] , dy_ref[n], 1e-5 );
        BOOST_CHECK_CLOSE( cellDims[2] , dz_ref[n], 1e-5 );

        BOOST_CHECK_CLOSE( grid.getCellDepth(n) , depth_ref[n], 1e-5 );
    }

    for (int k = 0; k < dims[2]; k++) {
        for (int j = 0; j < dims[1]; j++) {
            for (int i = 0; i < dims[0]; i++) {
                std::size_t globInd = i + j*dims[0] + k*dims[0]*dims[1];
                BOOST_CHECK_CLOSE( grid.getCellThickness(i, j, k) , dz_ref[globInd], 1e-5 );

                std::array<double, 3> cellDims = grid.getCellDims(i, j, k);

                BOOST_CHECK_CLOSE( cellDims[0] , dx_ref[globInd], 1e-5 );
                BOOST_CHECK_CLOSE( cellDims[1] , dy_ref[globInd], 1e-5 );
                BOOST_CHECK_CLOSE( cellDims[2] , dz_ref[globInd], 1e-5 );

                BOOST_CHECK_CLOSE( grid.getCellDepth(i, j, k) , depth_ref[globInd], 1e-5 );
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(TESTCP_ACTNUM_UPDATE) {
    const char* deckData =

        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 3 2 1 /\n"
        "GRID\n"
        "COORD\n"
        " 2000.0000  2000.0000  2000.0000   1999.9476  2000.0000  2002.9995\n"
        " 2049.9924  2000.0000  2000.8726   2049.9400  2000.0000  2003.8722 \n"
        " 2099.9848  2000.0000  2001.7452   2099.9324  2000.0000  2004.7448 \n"
        " 2149.9772  2000.0000  2002.6179   2149.9248  2000.0000  2005.6174 \n"
        " 2000.0000  2050.0000  2000.0000   1999.9476  2050.0000  2002.9995 \n"
        " 2049.9924  2050.0000  2000.8726   2049.9400  2050.0000  2003.8722 \n"
        " 2099.9848  2050.0000  2001.7452   2099.9324  2050.0000  2004.7448 \n"
        " 2149.9772  2050.0000  2002.6179   2149.9248  2050.0000  2005.6174 \n"
        " 2000.0000  2100.0000  2000.0000   1999.9476  2100.0000  2002.9995 \n"
        " 2049.9924  2100.0000  2000.8726   2049.9400  2100.0000  2003.8722 \n"
        " 2099.9848  2100.0000  2001.7452   2099.9324  2100.0000  2004.7448 \n"
        " 2149.9772  2100.0000  2002.6179   2149.9248  2100.0000  2005.6174 / \n"
        "ZCORN\n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 \n"
        " 2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 / \n"
        "ACTNUM\n"
        " 0 1 1 1 0 1 / \n"
        "PORO\n"
        "  6*0.15 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;

    std::vector<int> actInDeck = {0, 1, 1, 1, 0, 1};
    std::vector<int> newAct = {1, 0, 0, 0, 1, 0};

    Opm::EclipseGrid grid1( deck);
    Opm::EclipseGrid grid2( deck, newAct.data());

    std::vector<int> actGrid1 = grid1.getACTNUM();
    std::vector<int> actGrid2 = grid2.getACTNUM();

    BOOST_CHECK( actGrid1.size() == actGrid2.size());

    for (std::size_t n=0; n< actGrid1.size(); n++) {
        BOOST_CHECK_EQUAL( actGrid1[n], actInDeck[n]);
        BOOST_CHECK_EQUAL( actGrid2[n], newAct[n]);
    }
}

BOOST_AUTO_TEST_CASE(TESTCP_ACTNUM_AQUNUM) {
    const std::string deckData = R"(
         RUNSPEC
         DIMENS
         3 2 1 /
         GRID
         COORD
         2000.0000  2000.0000  2000.0000   1999.9476  2000.0000  2002.9995
         2049.9924  2000.0000  2000.8726   2049.9400  2000.0000  2003.8722
         2099.9848  2000.0000  2001.7452   2099.9324  2000.0000  2004.7448
         2149.9772  2000.0000  2002.6179   2149.9248  2000.0000  2005.6174
         2000.0000  2050.0000  2000.0000   1999.9476  2050.0000  2002.9995
         2049.9924  2050.0000  2000.8726   2049.9400  2050.0000  2003.8722
         2099.9848  2050.0000  2001.7452   2099.9324  2050.0000  2004.7448
         2149.9772  2050.0000  2002.6179   2149.9248  2050.0000  2005.6174
         2000.0000  2100.0000  2000.0000   1999.9476  2100.0000  2002.9995
         2049.9924  2100.0000  2000.8726   2049.9400  2100.0000  2003.8722
         2099.9848  2100.0000  2001.7452   2099.9324  2100.0000  2004.7448
         2149.9772  2100.0000  2002.6179   2149.9248  2100.0000  2005.6174 /
         ZCORN
         2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
         2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
         2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
         2000.0000  2000.8726  2000.8726  2001.7452  2001.7452  2002.6179
         2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174
         2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174
         2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174
         2002.9995  2003.8722  2003.8722  2004.7448  2004.7448  2005.6174 /
         ACTNUM
          0 0 1 1 0 1 /
         PORO
          6*0.15 /
         PERMX
          6*100. /
         PERMY
          6*100. /
         PERMZ
          6*10. /
         AQUNUM
            1     1  1  1   1000000.0   10000   0.25   400    2585.00   285.00    1   1  /
            1     2  1  1   1000000.0   10000   0.25   400    2585.00   285.00    1   1  /
         /
         AQUCON
           1     3    3      2    2     1   1   'J+'      1.00      1  /
         /
         EDIT)";

    Opm::Parser parser;
    const auto deck = parser.parseString( deckData) ;
    Opm::EclipseGrid grid( deck);

    const std::vector<int>& grid_actnum = grid.getACTNUM();
    const std::vector<int> desired_actnum = {1, 1, 1, 1, 0, 1};

    BOOST_CHECK( grid_actnum.size() == desired_actnum.size() );

    for (std::size_t n=0; n< grid_actnum.size(); n++) {
        BOOST_CHECK_EQUAL( grid_actnum[n], desired_actnum[n] );
    }

    Opm::EclipseState es(deck);
    const auto& grid_actnum2 = es.getInputGrid().getACTNUM();

    BOOST_CHECK( desired_actnum.size() == grid_actnum2.size());
    for (std::size_t n=0; n< grid_actnum.size(); n++) {
        BOOST_CHECK_EQUAL( grid_actnum2[n], desired_actnum[n] );
    }
}

BOOST_AUTO_TEST_CASE(TEST_altGridConstructors) {

    const char* deckData =

        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 2 2 3 /\n"
        "GRID\n"
        "SPECGRID\n"
        " 2 2 3 1 F / \n"
        "\n"
        "COORD\n"
        "  2000.0000  2000.0000  1497.0000   1999.9127  2000.0000  1511.9977\n"
        "  2049.9924  2000.0000  1500.8726   2049.9051  2000.0000  1515.8703\n"
        "  2099.9848  2000.0000  1501.7452   2099.8975  2000.0000  1516.7430 \n"
        "  2000.0000  2050.0000  1497.0000   1999.9127  2050.0000  1511.9977\n"
        "  2049.9924  2050.0000  1500.8726   2049.9051  2050.0000  1515.8703\n"
        "  2099.9848  2050.0000  1501.7452   2099.8975  2050.0000  1516.7430\n"
        "  2000.0000  2100.0000  1497.0000   1999.9127  2100.0000  1511.9977\n"
        "  2049.9924  2100.0000  1500.8726   2049.9051  2100.0000  1515.8703\n"
        "  2099.9848  2100.0000  1501.7452   2099.8975  2100.0000  1516.7430 /\n"
        "\n"
        "ZCORN\n"
        "  1497.0000  1497.8726  1500.8726  1501.7452  1497.0000  1497.8726\n"
        "  1500.8726  1501.7452  1497.0000  1497.8726  1500.8726  1501.7452\n"
        "  1497.0000  1497.8726  1500.8726  1501.7452  1501.9992  1502.8719\n"
        "  1505.8719  1506.7445  1501.9992  1502.8719  1505.8719  1506.7445\n"
        "  1501.9992  1502.8719  1505.8719  1506.7445  1501.9992  1502.8719\n"
        "  1505.8719  1506.7445  1501.9992  1502.8719  1505.8719  1506.7445\n"
        "  1501.9992  1502.8719  1505.8719  1506.7445  1501.9992  1502.8719\n"
        "  1505.8719  1506.7445  1501.9992  1502.8719  1505.8719  1506.7445\n"
        "  1506.9985  1507.8711  1510.8711  1511.7437  1506.9985  1507.8711\n"
        "  1510.8711  1511.7437  1506.9985  1507.8711  1510.8711  1511.7437\n"
        "  1506.9985  1507.8711  1510.8711  1511.7437  1506.9985  1507.8711\n"
        "  1510.8711  1511.7437  1506.9985  1507.8711  1510.8711  1511.7437\n"
        "  1506.9985  1507.8711  1510.8711  1511.7437  1506.9985  1507.8711\n"
        "  1510.8711  1511.7437  1511.9977  1512.8703  1515.8703  1516.7430\n"
        "  1511.9977  1512.8703  1515.8703  1516.7430  1511.9977  1512.8703\n"
        "  1515.8703  1516.7430  1511.9977  1512.8703  1515.8703  1516.7430 /\n"
        "\n"
        "ACTNUM\n"
        " 1 1 1 1 1 0 1 1 1 0 1 1  /\n"
        "PORO\n"
        "  24*0.15 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;

    Opm::EclipseGrid grid1( deck);

    std::vector<int> actnum = grid1.getACTNUM();
    std::vector<double> zcorn = grid1.getZCORN();

    Opm::EclipseGrid grid2( grid1 , zcorn.data(), actnum);
    //Opm::EclipseGrid grid2( grid1 , zcorn, actnum);

    BOOST_CHECK( grid1.equal( grid2) );

    std::vector<double> emptyZcorn;

    Opm::EclipseGrid grid3( grid1 , emptyZcorn.data(), actnum);
    BOOST_CHECK( grid1.equal( grid3) );
}

namespace {

Opm::Deck BAD_CP_GRID_ACTNUM() {
    const char* deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "2 2 2 /\n"
        "GRID\n"
        "SPECGRID\n"
        " 2 2 2 1 F /\n"
        "COORD\n"
        "  2002.0000  2002.0000   100.0000   1999.8255  1999.9127   108.4935\n"
        "  2011.9939  2000.0000   100.3490   2009.8194  1999.9127   108.8425\n"
        "  2015.9878  2000.0000   100.6980   2019.8133  1999.9127   109.1915\n"
        "  2000.0000  2009.9985   100.1745   1999.8255  2009.9112   108.6681 \n"
        "  2010.9939  2011.9985   100.5235   2009.8194  2009.9112   109.0170\n"
        "  2019.9878  2009.9985   100.8725   2019.8133  2009.9112   109.3660\n"
        "  2005.0000  2019.9970   100.3490   1999.8255  2019.9097   108.8426\n"
        "  2009.9939  2019.9970   100.6980   2009.8194  2019.9097   109.1916\n"
        "  2016.9878  2019.9970   101.0470   2019.8133  2019.9097   109.5406 /\n"
        "ZCORN\n"
        "    98.0000   100.3490    97.3490   100.6980   100.1745   100.5235\n"
        "   100.5235   100.8725   100.1745   100.5235   100.5235   100.8725\n"
        "   100.3490   101.6980   101.6980   102.5470   102.4973   102.1463\n"
        "   103.2463   104.1953   103.6719   104.0209   104.0209   104.3698\n"
        "   103.6719   104.0209   104.0209   104.3698   103.8464   104.1954\n"
        "   104.1954   104.5444   103.4973   103.8463   103.8463   104.1953\n"
        "   103.6719   104.0209   104.0209   104.3698   103.6719   104.0209\n"
        "   104.0209   104.3698   103.8464   104.1954   104.1954   104.5444\n"
        "   108.4935   108.8425   108.8425   109.1915   108.6681   109.0170\n"
        "   109.0170   109.3660   108.6681   109.0170   109.0170   109.3660\n"
        "   108.8426   109.1916   109.1916   109.5406  /\n"
        "\n"
        "ACTNUM\n"
        "   1 1 1 1 0 1 0 1  /\n"
        "PORO\n"
        "  8*0.15 /\n"
        "EDIT\n";

    Opm::Parser parser;
    return parser.parseString( deckData );
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(TEST_getCellCenters) {

    Opm::Deck deck1 = BAD_CP_GRID_ACTNUM();
    Opm::EclipseGrid grid1( deck1 );

    std::vector<std::array<double, 3>> ref_centers_prev = {
        { 2.006104082026e+03, 2.005869733884e+03, 1.014229250000e+02 },
        { 2.014871600974e+03, 2.005382958337e+03, 1.019094125000e+02 },
        { 2.006149627699e+03, 2.015375548018e+03, 1.023099500000e+02 },
        { 2.014617670881e+03, 2.015373620907e+03, 1.028464375000e+02 },
        { 2.014794142285e+03, 2.005084683036e+03, 1.066061625000e+02 },
        { 2.014720614821e+03, 2.015083182885e+03, 1.067807125000e+02 }
    };

    std::vector<std::array<double, 3>> ref_dims_prev = {
        { 1.030932076324e+01, 9.922624077310e+00, 3.322350000000e+00 },
        { 7.030122275667e+00, 1.082607766242e+01, 4.097325000000e+00 },
        { 8.437740561450e+00, 9.337003646693e+00, 3.247400000000e+00 },
        { 8.572535163904e+00, 9.314470420138e+00, 2.872375000000e+00 },
        { 8.969310273018e+00, 1.030206365401e+01, 4.996175000000e+00 },
        { 9.410267880374e+00, 9.722198202980e+00, 4.996175000000e+00 }
    };

    std::vector<int> actMap = grid1.getActiveMap();

    int n = 0;
    for (auto ind : actMap) {
        std::array<double, 3> cellC = grid1.getCellCenter(ind);
        std::array<double, 3> cellD = grid1.getCellDims(ind);

        for (std::size_t i = 0; i < 3; i++) {
            BOOST_CHECK_CLOSE( ref_centers_prev[n][i], cellC[i], 1e-10);
            BOOST_CHECK_CLOSE( ref_dims_prev[n][i], cellD[i], 1e-10);
        }

        n++;
    }
}

BOOST_AUTO_TEST_CASE(LoadFromBinary) {
    BOOST_CHECK_THROW(Opm::EclipseGrid( "No/does/not/exist" ) , std::runtime_error);
}

BOOST_AUTO_TEST_CASE(TEST_constructFromEgrid) {

    const char* deckData =

        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " 10 10 3 /\n"
        "FIELD\n"
        "GRID\n"
        "DX\n"
        " 300*1000 /\n"
        "DY\n"
        " 300*1000 /\n"
        "DZ\n"
        " 100*20 100*30 100*50 / \n"
        "BOX\n"
        " 1 10 1 10 1 1 /\n"
        "TOPS\n"
        " 100*8325 / \n"
        "ENDBOX\n"
        "ACTNUM\n"
        " 44*1 3*0 7*1 3*0  243*1/\n"
        "PORO\n"
        "  300*0.15 /\n"
        "EDIT\n"
        "\n";

    Opm::Parser parser;
    auto deck = parser.parseString( deckData) ;

    Opm::EclipseGrid grid1( deck);
    Opm::EclipseGrid grid2( "SPE1CASE1.EGRID");

    // compare actnum
    std::vector<int> actGrid1 = grid1.getACTNUM();
    std::vector<int> actGrid2 = grid2.getACTNUM();

    BOOST_CHECK( actGrid1.size() == actGrid2.size() );

    for (std::size_t n= 0; n< actGrid1.size(); n++) {
        BOOST_CHECK( actGrid1[n] == actGrid2[n] );
    }

    // compare coord
    std::vector<double> coordGrid1 = grid1.getCOORD();
    std::vector<double> coordGrid2 = grid2.getCOORD();

    BOOST_CHECK( coordGrid1.size() == coordGrid2.size() );

    std::vector<double> zcornGrid1 = grid1.getZCORN();
    std::vector<double> zcornGrid2 = grid2.getZCORN();

    BOOST_CHECK( zcornGrid1.size() == zcornGrid2.size() );

    for (std::size_t n = 0; n < zcornGrid1.size(); n++){
        BOOST_CHECK_CLOSE( zcornGrid1[n], zcornGrid2[n], 1.0e-6 );
    }

    BOOST_CHECK( grid1.getCartesianSize() == grid2.getCartesianSize() );

    for (std::size_t n=0; n < grid1.getCartesianSize(); n++){
        BOOST_CHECK_CLOSE( grid1.getCellVolume(n), grid2.getCellVolume(n), 1e-6);

    }
}

BOOST_AUTO_TEST_CASE(TEST_GDFILE_1) {

    const char* deckData1 =
        "RUNSPEC\n"
        "DIMENS\n"
        "1 1 2 /\n"
        "GRID\n"
        "COORD\n"
        "10.0000    10.0000  2000.0000      9.8255    10.0000  2014.9977\n"
        "109.9848   10.0000  2001.7452    109.8102    10.0000  2016.7430\n"
        "10.0000   110.0000  2000.0000      9.8255   110.0000  2014.9977\n"
        "109.9848   110.0000  2001.7452    109.8102   110.0000  2016.7430 /\n"
        "ZCORN\n"
        "2000.0000  2001.7452  2000.0000  2001.7452  2004.9992  2006.7445\n"
        "2004.9992  2006.7445  2004.9992  2006.7445  2004.9992  2006.7445\n"
        "2014.9977  2016.7430  2014.9977  2016.7430 /\n"
        "PORO\n"
        "   2*0.15 /\n";

    Opm::Parser parser;
    auto deck1 = parser.parseString( deckData1) ;
    BOOST_CHECK_NO_THROW( Opm::EclipseGrid grid1(deck1) );
}

BOOST_AUTO_TEST_CASE(TEST_GDFILE_2) {

    const char* deckData1a =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        "2 2 2 /\n"
        "GRID\n"
        "SPECGRID\n"
        " 2 2 2 1 F /\n"
        "COORD\n"
        "  2002.0000  2002.0000   100.0000   1999.8255  1999.9127   108.4935\n"
        "  2011.9939  2000.0000   100.3490   2009.8194  1999.9127   108.8425\n"
        "  2015.9878  2000.0000   100.6980   2019.8133  1999.9127   109.1915\n"
        "  2000.0000  2009.9985   100.1745   1999.8255  2009.9112   108.6681 \n"
        "  2010.9939  2011.9985   100.5235   2009.8194  2009.9112   109.0170\n"
        "  2019.9878  2009.9985   100.8725   2019.8133  2009.9112   109.3660\n"
        "  2005.0000  2019.9970   100.3490   1999.8255  2019.9097   108.8426\n"
        "  2009.9939  2019.9970   100.6980   2009.8194  2019.9097   109.1916\n"
        "  2016.9878  2019.9970   101.0470   2019.8133  2019.9097   109.5406 /\n"
        "ZCORN\n"
        "    98.0000   100.3490    97.3490   100.6980   100.1745   100.5235\n"
        "   100.5235   100.8725   100.1745   100.5235   100.5235   100.8725\n"
        "   100.3490   101.6980   101.6980   102.5470   102.4973   102.1463\n"
        "   103.2463   104.1953   103.6719   104.0209   104.0209   104.3698\n"
        "   103.6719   104.0209   104.0209   104.3698   103.8464   104.1954\n"
        "   104.1954   104.5444   103.4973   103.8463   103.8463   104.1953\n"
        "   103.6719   104.0209   104.0209   104.3698   103.6719   104.0209\n"
        "   104.0209   104.3698   103.8464   104.1954   104.1954   104.5444\n"
        "   108.4935   108.8425   108.8425   109.1915   108.6681   109.0170\n"
        "   109.0170   109.3660   108.6681   109.0170   109.0170   109.3660\n"
        "   108.8426   109.1916   109.1916   109.5406  /\n"
        "\n"
        "ACTNUM\n"
        " 1 1 1 1 0 1 0 1 /\n"
        "PORO\n"
        "   8*0.15 /\n"
        "EDIT\n";

    Opm::Parser parser;

    std::vector<int> ref_act_egrid = {1, 1, 1, 1, 0, 1, 0, 1};
    std::vector<int> ref_act_deck3 = {1, 0, 1, 0, 1, 1, 1, 1};

    // egrid file in si units, no conversion requied by grid constructor
    std::vector<double> refDepthGrid3a = {101.42292, 101.90941, 102.30995, 102.84644, 106.25719, 106.60616, 106.43174, 106.78071 };

    // egrid file in field units, depths converted to SI units when loaded by grid constructor
    std::vector<double> refDepthGrid3b = {30.913707, 31.061988, 31.184072, 31.347594, 32.38719, 32.493558, 32.440393 };

    auto deck1a = parser.parseString( deckData1a) ;

    Opm::EclipseState es1a( deck1a );
    Opm::UnitSystem units1a = es1a.getDeckUnitSystem();

    const auto& grid1a = es1a.getInputGrid();
    Opm::NNC nnc(grid1a, deck1a);
    {
        WorkArea work;
        grid1a.save("BAD_CP_M.EGRID", false, nnc.input(), units1a);
        const char* deckData1b =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            "2 2 2 /\n"
            "FIELD\n"
            "GRID\n"
            "MAPUNITS\n"
            " METRES /\n"
            "MAPAXES\n"
            " 0.  100.  0.  0.  100.  0.  /\n"
            "SPECGRID\n"
            " 2 2 2 1 F /\n"
            "COORD\n"
            "  2002.0000  2002.0000   100.0000   1999.8255  1999.9127   108.4935\n"
            "  2011.9939  2000.0000   100.3490   2009.8194  1999.9127   108.8425\n"
            "  2015.9878  2000.0000   100.6980   2019.8133  1999.9127   109.1915\n"
            "  2000.0000  2009.9985   100.1745   1999.8255  2009.9112   108.6681 \n"
            "  2010.9939  2011.9985   100.5235   2009.8194  2009.9112   109.0170\n"
            "  2019.9878  2009.9985   100.8725   2019.8133  2009.9112   109.3660\n"
            "  2005.0000  2019.9970   100.3490   1999.8255  2019.9097   108.8426\n"
            "  2009.9939  2019.9970   100.6980   2009.8194  2019.9097   109.1916\n"
            "  2016.9878  2019.9970   101.0470   2019.8133  2019.9097   109.5406 /\n"
            "ZCORN\n"
            "    98.0000   100.3490    97.3490   100.6980   100.1745   100.5235\n"
            "   100.5235   100.8725   100.1745   100.5235   100.5235   100.8725\n"
            "   100.3490   101.6980   101.6980   102.5470   102.4973   102.1463\n"
            "   103.2463   104.1953   103.6719   104.0209   104.0209   104.3698\n"
            "   103.6719   104.0209   104.0209   104.3698   103.8464   104.1954\n"
            "   104.1954   104.5444   103.4973   103.8463   103.8463   104.1953\n"
            "   103.6719   104.0209   104.0209   104.3698   103.6719   104.0209\n"
            "   104.0209   104.3698   103.8464   104.1954   104.1954   104.5444\n"
            "   108.4935   108.8425   108.8425   109.1915   108.6681   109.0170\n"
            "   109.0170   109.3660   108.6681   109.0170   109.0170   109.3660\n"
            "   108.8426   109.1916   109.1916   109.5406  /\n"
            "\n"
            "ACTNUM\n"
            " 1 1 1 1 0 1 0 1 /\n"
            "PORO\n"
            "   8*0.15 /\n"
            "EDIT\n";

        auto deck1b = parser.parseString(deckData1b);
        Opm::EclipseState es1b(deck1b);
        Opm::UnitSystem units1b = es1b.getDeckUnitSystem();
        const auto& grid1b = es1b.getInputGrid();

        grid1b.save("BAD_CP_F.EGRID", false, nnc.input(), units1b);
        const char* deckData1 =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            "2 2 2 /\n"
            "GRID\n"
            "SPECGRID\n"
            " 2 2 2 1 F /\n"
            "COORD\n"
            "  2002.0000  2002.0000   100.0000   1999.8255  1999.9127   108.4935\n"
            "  2011.9939  2000.0000   100.3490   2009.8194  1999.9127   108.8425\n"
            "  2015.9878  2000.0000   100.6980   2019.8133  1999.9127   109.1915\n"
            "  2000.0000  2009.9985   100.1745   1999.8255  2009.9112   108.6681 \n"
            "  2010.9939  2011.9985   100.5235   2009.8194  2009.9112   109.0170\n"
            "  2019.9878  2009.9985   100.8725   2019.8133  2009.9112   109.3660\n"
            "  2005.0000  2019.9970   100.3490   1999.8255  2019.9097   108.8426\n"
            "  2009.9939  2019.9970   100.6980   2009.8194  2019.9097   109.1916\n"
            "  2016.9878  2019.9970   101.0470   2019.8133  2019.9097   109.5406 /\n"
            "ZCORN\n"
            "    98.0000   100.3490    97.3490   100.6980   100.1745   100.5235\n"
            "   100.5235   100.8725   100.1745   100.5235   100.5235   100.8725\n"
            "   100.3490   101.6980   101.6980   102.5470   102.4973   102.1463\n"
            "   103.2463   104.1953   103.6719   104.0209   104.0209   104.3698\n"
            "   103.6719   104.0209   104.0209   104.3698   103.8464   104.1954\n"
            "   104.1954   104.5444   103.4973   103.8463   103.8463   104.1953\n"
            "   103.6719   104.0209   104.0209   104.3698   103.6719   104.0209\n"
            "   104.0209   104.3698   103.8464   104.1954   104.1954   104.5444\n"
            "   108.4935   108.8425   108.8425   109.1915   108.6681   109.0170\n"
            "   109.0170   109.3660   108.6681   109.0170   109.0170   109.3660\n"
            "   108.8426   109.1916   109.1916   109.5406  /\n"
            "\n"
            "PORO\n"
            "   8*0.15 /\n"
            "EDIT\n";

        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);

        Opm::EclIO::EclFile file1("BAD_CP_M.EGRID");

        // actnum not defined in deck. keyword GDFILE not present in the DECK
        // check that coord and zcorn from deck-grid identical to coord and zcorn
        // from egrid - grid

        std::vector<double> coordGrid1 = grid1.getCOORD();
        std::vector<double> zcornGrid1 = grid1.getZCORN();
        std::vector<float> coordGrid1_f(coordGrid1.begin(), coordGrid1.end());
        std::vector<float> zcornGrid1_f(zcornGrid1.begin(), zcornGrid1.end());

        const std::vector<float> coord_egrid_f = file1.get<float>("COORD");
        const std::vector<float> zcorn_egrid_f = file1.get<float>("ZCORN");

        BOOST_CHECK(coordGrid1.size() == coord_egrid_f.size());
        BOOST_CHECK(zcornGrid1.size() == zcorn_egrid_f.size());

        for (std::size_t n = 0; n < coordGrid1.size(); n++) {
            BOOST_CHECK(coordGrid1_f[n] == coord_egrid_f[n]);
        }

        for (std::size_t n = 0; n < zcornGrid1.size(); n++) {
            BOOST_CHECK(zcornGrid1_f[n] == zcorn_egrid_f[n]);
        }

        // all cells are active, since ACTNUM not present
        std::vector<int> actGrid1 = grid1.getACTNUM();
        for (std::size_t n = 0; n < actGrid1.size(); n++) {
            BOOST_CHECK(actGrid1[n] == 1);
        }

        const char* deckData2 =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            "2 2 2 /\n"
            "GRID\n"
            "GDFILE\n"
            " 'BAD_CP_M.EGRID' /\n"
            "EDIT\n";

        auto deck2 = parser.parseString(deckData2);
        Opm::EclipseGrid grid2(deck2);

        std::vector<int> actGrid2 = grid2.getACTNUM();

        // check that actnum is reset from gdfile

        for (std::size_t n = 0; n < actGrid2.size(); n++) {
            BOOST_CHECK(actGrid2[n] == ref_act_egrid[n]);
        }

        const char* deckData3a =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            "2 2 2 /\n"
            "GRID\n"
            "ACTNUM\n"
            " 1 0 1 0 1 1 1 1 /\n"
            "MAPUNITS\n"
            " FEET /\n"
            "MAPAXES\n"
            " 0.  200.  0.  0.  200.  0.  /\n"
            "GDFILE\n"
            " 'BAD_CP_M.EGRID' /\n"
            "EDIT\n";

        auto deck3a = parser.parseString(deckData3a);
        Opm::EclipseGrid grid3a(deck3a);

        // mapunits and mapaxes define in deck (only)

        std::vector<int> actGrid3 = grid3a.getACTNUM();

        // check that actnum is reset from gdfile, ACTNUM input in deck
        // but before keyword GDFILE

        for (std::size_t n = 0; n < actGrid3.size(); n++) {
            BOOST_CHECK(actGrid3[n] == ref_act_egrid[n]);
        }

        // check that depth values are in SI units
        for (std::size_t n = 0; n < refDepthGrid3a.size(); n++) {
            BOOST_CHECK_CLOSE(grid3a.getCellDepth(n), refDepthGrid3a[n], 1e-3);
        }

        const char* deckData3b =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            "2 2 2 /\n"
            "GRID\n"
            "MAPUNITS\n"
            " FEET /\n"
            "MAPAXES\n"
            " 0.  200.  0.  0.  200.  0.  /\n"
            "GDFILE\n"
            " 'BAD_CP_F.EGRID' /\n"
            "ACTNUM\n"
            " 1 0 1 0 1 1 1 1 /\n"
            "EDIT\n";

        auto deck3b = parser.parseString(deckData3b);
        Opm::EclipseGrid grid3b(deck3b);

        // mapunits and mapaxes both in egrid and deck. Uses properties
        // from the egrid keyword gdfile input after MAPUNITS and MAPAXES

        actGrid3 = grid3b.getACTNUM();

        // check that actnum is reset from deck since input after keyword GDFILE
        for (std::size_t n = 0; n < actGrid3.size(); n++) {
            BOOST_CHECK(actGrid3[n] == ref_act_deck3[n]);
        }

        // check that depth values are converted from Field to SI units
        for (std::size_t n = 0; n < refDepthGrid3b.size(); n++) {
            BOOST_CHECK_CLOSE(grid3b.getCellDepth(n), refDepthGrid3b[n], 1e-3);
        }

        // mapunits and mapaxes both in egrid and deck. Uses properties
        // from the deck sinze these are input after GDfile

        const char* deckData3c =
            "RUNSPEC\n"
            "\n"
            "DIMENS\n"
            "2 2 2 /\n"
            "GRID\n"
            "GDFILE\n"
            " 'BAD_CP_F.EGRID' /\n"
            "MAPUNITS\n"
            " FEET /\n"
            "MAPAXES\n"
            " 0.  200.  0.  0.  200.  0.  /\n"
            "ACTNUM\n"
            " 1 0 1 0 1 1 1 1 /\n"
            "EDIT\n";

        auto deck3c = parser.parseString(deckData3c);
        Opm::EclipseGrid grid3c(deck3c);
    }
}

BOOST_AUTO_TEST_CASE(TEST_COLLAPSED_CELL) {
    Opm::EclipseGrid grid(2,2,2,1,1,0);
    for (std::size_t g = 0; g < grid.getCartesianSize(); g++)
        BOOST_CHECK_EQUAL(grid.getCellVolume(g), 0);
}

BOOST_AUTO_TEST_CASE(MAPAXES_DEFAULT) {
    Opm::MapAxes ma1;
    const double x1 = 77;
    const double y1 = 99;
    {
        double xt{x1};
        double yt{y1};

        ma1.transform(xt,yt);
        BOOST_CHECK_EQUAL(x1,xt);
        BOOST_CHECK_EQUAL(y1,yt);
    }
    {
        double xi{x1};
        double yi{y1};

        ma1.inv_transform(xi,yi);
        BOOST_CHECK_EQUAL(x1,xi);
        BOOST_CHECK_EQUAL(y1,yi);
    }
}

BOOST_AUTO_TEST_CASE(MAPAXES) {
    const double origo_x = 10;
    const double origo_y = 10;
    const double px = 5;
    const double py = 5;
    Opm::MapAxes ma( 5,5, origo_x, origo_y, 15,5 );
    double xt{px};
    double yt{py};
    ma.transform(xt,yt);
    BOOST_CHECK_EQUAL( xt, origo_x );
    BOOST_CHECK_CLOSE( yt, origo_y - std::sqrt(2) * px, 1e-8);

    double xi{xt};
    double yi{yt};
    ma.inv_transform(xi,yi);
    BOOST_CHECK_CLOSE( px, xi, 1e-8);
    BOOST_CHECK_CLOSE( py, yi, 1e-8);
}

BOOST_AUTO_TEST_CASE(MAPAXES_MAPUNITS) {
    const double feet = Opm::unit::feet;
    const double origo_x = 10;
    const double origo_y = 10;
    const double px = 5;
    const double py = 5;
    Opm::MapAxes ma( "FEET", 5/feet,5/feet, origo_x/feet, origo_y/feet, 15/feet, 5/feet );
    double xt{px};
    double yt{py};
    ma.transform(xt,yt);
    BOOST_CHECK_CLOSE( xt, origo_x , 1e-8);
    BOOST_CHECK_CLOSE( yt, origo_y - std::sqrt(2) * px, 1e-8);

    double xi{xt};
    double yi{yt};
    ma.inv_transform(xi,yi);
    BOOST_CHECK_CLOSE( px, xi, 1e-8);
    BOOST_CHECK_CLOSE( py, yi, 1e-8);

    auto mapunits = ma.mapunits();
    BOOST_CHECK_EQUAL(mapunits.value(), "FEET");
    BOOST_CHECK_THROW(Opm::MapAxes( "NO_SUCH_LENGTH_UNIT", 5,5, origo_x, origo_y, 15, 5 ), std::exception);

}

BOOST_AUTO_TEST_CASE(GRIDUNITS)
{
    const std::string deck_data = R"(
RUNSPEC
FIELD
DIMENS
 10 10 10 /
GRID
GRIDUNIT
  METRES /
DX
1000*1.0 /
DYV
10*1.0/
DZ
1000*1.0 /
BOX
1 10 1 10 1 1 /
TOPS
100*1.0 /
ENDBOX
EDIT
)";

    Opm::Parser parser;
    const auto deck = parser.parseString( deck_data ) ;
    Opm::EclipseGrid grid(deck);
    BOOST_CHECK_CLOSE(grid.getCellVolume(0), 1.0, 1e-6);
}

BOOST_AUTO_TEST_CASE(GDFILE_NO_ACTNUM) {
    Opm::Parser parser;
    auto deck = parser.parseFile("GDFILE_NO_ACTNUM.DATA");
    BOOST_CHECK_NO_THROW( Opm::EclipseState{deck} );
}

BOOST_AUTO_TEST_CASE(noGridKeywords)
{
    const std::string deck_data = R"(
RUNSPEC
DIMENS
1 5 2 /
)";

    Opm::Parser parser;
    const auto deck = parser.parseString(deck_data);

    BOOST_CHECK_EXCEPTION(Opm::EclipseGrid grid(deck), std::invalid_argument, [](const std::invalid_argument& e) {
        return e.what() == std::string(R"(The grid must be specified using one of these options:
    COORD with ZCORN creates a corner-point grid
    DEPTHZ with DXV, DYV, DZV creates a cartesian grid
    TOPS with DX/DXV, DY/DYV, DZ/DZV (as arrays or set with EQUALS) creates a cartesian grid
    RADIAL with DR/DRV, DTHETA/DTHETAV, DZ/DZV and TOPS creates a cylindrical grid
    SPIDER with DR/DRV, DTHETA/DTHETAV, DZ/DZV and TOPS creates a spider grid
    GDFILE reads a grid from file)");
    });
}

BOOST_AUTO_TEST_CASE(ambigousGridKeywords)
{
    const std::string deck_data = R"(
RUNSPEC
DIMENS
1 5 2 /
SPIDER
GRID
INRAD
1 /
DRV
1 /
DTHETAV
3*90 60 30/
DZV
2*1 /
BOX
1 1 1 5 1 1 /
TOPS
5*1.0 /
ENDBOX
DX
99*0.25 /
DY
1000*0.25 /
DZ
1000*1.0 /
PORO
10*0.15 /"
)";

    Opm::Parser parser;
    const auto deck = parser.parseString(deck_data);

    BOOST_CHECK_EXCEPTION(Opm::EclipseGrid grid(deck), std::invalid_argument, [](const std::invalid_argument& e) {
        return e.what() == std::string(R"(The specification of the grid is ambiguous:
    TOPS with DX/DXV, DY/DYV, DZ/DZV (as arrays or set with EQUALS) creates a cartesian grid
    SPIDER with DR/DRV, DTHETA/DTHETAV, DZ/DZV and TOPS creates a spider grid)");
    });
}


BOOST_AUTO_TEST_CASE(TEST_GDFILE_1_ADDZCORN) {

    const auto deckDataBase = std::string { R"(RUNSPEC

    DIMENS
    2 2 2 /
    GRID
    SPECGRID
    2 2 2 1 F /
    COORD
    2002.0000  2002.0000   100.0000   1999.8255  1999.9127   108.4935
    2011.9939  2000.0000   100.3490   2009.8194  1999.9127   108.8425
    2015.9878  2000.0000   100.6980   2019.8133  1999.9127   109.1915
    2000.0000  2009.9985   100.1745   1999.8255  2009.9112   108.6681
    2010.9939  2011.9985   100.5235   2009.8194  2009.9112   109.0170
    2019.9878  2009.9985   100.8725   2019.8133  2009.9112   109.3660
    2005.0000  2019.9970   100.3490   1999.8255  2019.9097   108.8426
    2009.9939  2019.9970   100.6980   2009.8194  2019.9097   109.1916
    2016.9878  2019.9970   101.0470   2019.8133  2019.9097   109.5406 /
    ZCORN
    98.0000   100.3490    97.3490   100.6980   100.1745   100.5235
    100.5235   100.8725   100.1745   100.5235   100.5235   100.8725
    100.3490   101.6980   101.6980   102.5470   102.4973   102.1463
    103.2463   104.1953   103.6719   104.0209   104.0209   104.3698
    103.6719   104.0209   104.0209   104.3698   103.8464   104.1954
    104.1954   104.5444   103.4973   103.8463   103.8463   104.1953
    103.6719   104.0209   104.0209   104.3698   103.6719   104.0209
    104.0209   104.3698   103.8464   104.1954   104.1954   104.5444
    108.4935   108.8425   108.8425   109.1915   108.6681   109.0170
    109.0170   109.3660   108.6681   109.0170   109.0170   109.3660
    108.8426   109.1916   109.1916   109.5406  /

    ACTNUM
    1 1 1 1 0 1 0 1 /
    )" };

    Opm::Parser parser;
    auto deck_base = parser.parseString(deckDataBase);
    Opm::EclipseGrid grid_base(deck_base);
    auto zcorn_base = grid_base.getZCORN();
    {
        const auto test1 = std::string {
            R"(ADDZCORN
            1.0 1 2 1 2 1 2 1 2 1 2/
            /
            )"
        };

        const auto deckData1 = deckDataBase + test1;
        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);
        auto zcorn = grid1.getZCORN();
        // all zcorns are moved 1.0
        for (int i = 0; i < 64; i++) {
            BOOST_CHECK_CLOSE( zcorn_base[i] + 1.0, zcorn[i], 1e-8);
        }
    }

    {
        const auto test1 = std::string {
            R"(ADDZCORN
            1.0 0 1 0 1 1 1 0 1 0 1/
            -1.0 1 0 1 0 2 2 1 0 1 0/
            /
            )"
        };

        const auto deckData1 = deckDataBase + test1;
        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);
        const auto zcorn = grid1.getZCORN();
        for (int i = 0; i < 64; i++) {
            if (i == 1 || i == 17) { // move right front corner of cell 1, 1 m
                BOOST_CHECK_CLOSE(zcorn_base[i] + 1.0, zcorn[i], 1e-8);
            } else if (i == 36 || i == 52) { // move left back corner of cell 2, -1m
                BOOST_CHECK_CLOSE(zcorn_base[i] - 1.0, zcorn[i], 1e-8);
            } else {
                BOOST_CHECK_CLOSE(zcorn_base[i], zcorn[i], 1e-8);
            }
        }
    }
    {
        // Move one full cell box (cell i=1,j=1,k=1) with explicit discontinuity flags.
        // This should only move that cell's 8 ZCORN entries.
        const auto test1 = std::string {
            R"(ADDZCORN
            2.0 1 1 1 1 1 1 1 1 1 1 /
            /
            )"
        };

        const auto deckData1 = deckDataBase + test1;
        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);

        const auto zcorn = grid1.getZCORN();

        auto zmap = grid1.zcornMapper();
        std::vector<char> moved(64, 0);
        for (int c = 0; c < 8; ++c) {
            moved[zmap.index(0, 0, 0, c)] = 1;
        }

        for (int i = 0; i < 64; ++i) {
            if (moved[i]) {
                BOOST_CHECK_CLOSE(zcorn_base[i] + 2.0, zcorn[i], 1e-8);
            } else {
                BOOST_CHECK_CLOSE(zcorn_base[i], zcorn[i], 1e-8);
            }
        }
    }

    {
        // Same single-corner operation repeated twice -> cumulative effect.
        const auto test1 = std::string {
            R"(ADDZCORN
            1.0 0 1 0 1 1 1 0 1 0 1 /
            0.5 0 1 0 1 1 1 0 1 0 1 /
            /
            )"
        };

        const auto deckData1 = deckDataBase + test1;
        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);

        const auto zcorn = grid1.getZCORN();

        for (int i = 0; i < 64; ++i) {
            if (i == 1 || i == 17) { // same corner as in your existing test
                BOOST_CHECK_CLOSE(zcorn_base[i] + 1.5, zcorn[i], 1e-8);
            } else {
                BOOST_CHECK_CLOSE(zcorn_base[i], zcorn[i], 1e-8);
            }
        }
    }

    {
        // Whole-grid move in two records -> cumulative everywhere.
        const auto test1 = std::string {
            R"(ADDZCORN
            1.0 1 2 1 2 1 2 1 2 1 2 /
            -0.25 1 2 1 2 1 2 1 2 1 2 /
            /
            )"
        };

        const auto deckData1 = deckDataBase + test1;
        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);

        const auto zcorn = grid1.getZCORN();

        for (int i = 0; i < 64; ++i) {
            BOOST_CHECK_CLOSE(zcorn_base[i] + 0.75, zcorn[i], 1e-8);
        }
    }

    {
        // TOP action should only move the top four corners of the selected cell.
        const auto test1 = std::string {
            R"(ADDZCORN
            2.0 1 1 1 1 1 1 1 1 1 1 TOP /
            /
            )"
        };

        const auto deckData1 = deckDataBase + test1;
        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);

        const auto zcorn = grid1.getZCORN();

        auto zmap = grid1.zcornMapper();
        std::vector<char> moved(zcorn.size(), 0);
        for (int c = 0; c < 4; ++c) {
            moved[zmap.index(0, 0, 0, c)] = 1;
        }

        for (std::size_t i = 0; i < zcorn.size(); ++i) {
            if (moved[i]) {
                BOOST_CHECK_CLOSE(zcorn_base[i] + 2.0, zcorn[i], 1e-8);
            } else {
                BOOST_CHECK_CLOSE(zcorn_base[i], zcorn[i], 1e-8);
            }
        }
    }

    {
        // BOTTOM action should only move the bottom four corners of the selected cell.
        const auto test1 = std::string {
            R"(ADDZCORN
            2.0 1 1 1 1 1 1 1 1 1 1 BOTTOM /
            /
            )"
        };

        const auto deckData1 = deckDataBase + test1;
        auto deck1 = parser.parseString(deckData1);
        Opm::EclipseGrid grid1(deck1);

        const auto zcorn = grid1.getZCORN();

        auto zmap = grid1.zcornMapper();
        std::vector<char> moved(zcorn.size(), 0);
        for (int c = 4; c < 8; ++c) {
            moved[zmap.index(0, 0, 0, c)] = 1;
        }

        for (std::size_t i = 0; i < zcorn.size(); ++i) {
            if (moved[i]) {
                BOOST_CHECK_CLOSE(zcorn_base[i] + 2.0, zcorn[i], 1e-8);
            } else {
                BOOST_CHECK_CLOSE(zcorn_base[i], zcorn[i], 1e-8);
            }
        }
    }

    {
        // Compare discontinuous vs continuous move on the same single-cell box.
        // Continuity on +I and +J should move additional shared corners.
        const auto test_discont = std::string { R"(ADDZCORN
            1.0 1 1 1 1 1 1 1 1 1 1 /
            /
            )"
        };

        const auto test_cont = std::string { R"(ADDZCORN
            1.0 1 1 1 1 1 1 1 2 1 2 /
            /
            )"
        };

        // Discontinuous case
        auto deck_discont = parser.parseString(deckDataBase + test_discont);
        Opm::EclipseGrid grid_discont(deck_discont);
        const auto z1_discont = grid_discont.getZCORN();

        // Continuous case
        auto deck_cont = parser.parseString(deckDataBase + test_cont);
        Opm::EclipseGrid grid_cont(deck_cont);
        const auto z1_cont = grid_cont.getZCORN();

        BOOST_REQUIRE_EQUAL(zcorn_base.size(), z1_discont.size());
        BOOST_REQUIRE_EQUAL(zcorn_base.size(), z1_cont.size());
        BOOST_REQUIRE_EQUAL(z1_discont.size(), z1_cont.size());

        std::vector<char> changed_discont(z1_discont.size(), 0);
        std::vector<char> changed_cont(z1_cont.size(), 0);

        std::size_t n_changed_discont = 0;
        std::size_t n_changed_cont = 0;
        constexpr double eps = 1e-12;

        for (std::size_t i = 0; i < z1_discont.size(); ++i) {
            if (std::abs(z1_discont[i] - zcorn_base[i]) > eps) {
                changed_discont[i] = 1;
                ++n_changed_discont;
            }
            if (std::abs(z1_cont[i] - zcorn_base[i]) > eps) {
                changed_cont[i] = 1;
                ++n_changed_cont;
            }
        }

        // Continuous move must affect strictly more corners than discontinuous.
        BOOST_CHECK_GT(n_changed_cont, n_changed_discont);

        // Everything moved in discontinuous case must also move in continuous case.
        for (std::size_t i = 0; i < changed_discont.size(); ++i) {
            if (changed_discont[i]) {
                BOOST_CHECK(changed_cont[i]);
            }
        }

        // And continuity should move at least one corner in each neighbor (+I and +J).
        auto zmap = grid_cont.zcornMapper();

        bool moved_in_i_neighbor = false;
        for (int c = 0; c < 8; ++c) {
            const auto idx = zmap.index(1, 0, 0, c); // cell (i=2,j=1,k=1) in 1-based terms
            if (changed_cont[idx] && !changed_discont[idx]) {
                moved_in_i_neighbor = true;
                break;
            }
        }

        bool moved_in_j_neighbor = false;
        for (int c = 0; c < 8; ++c) {
            const auto idx = zmap.index(0, 1, 0, c); // cell (i=1,j=2,k=1) in 1-based terms
            if (changed_cont[idx] && !changed_discont[idx]) {
                moved_in_j_neighbor = true;
                break;
            }
        }

        BOOST_CHECK(moved_in_i_neighbor);
        BOOST_CHECK(moved_in_j_neighbor);
    }
}

// ---------------------------------------------------------------------------
// Tests for DEPTH keyword in EDIT section
// ---------------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(CellDepthOverride_DepthNotAllowedInGRID)
{
    // DEPTH in the GRID section must be ignored: the FieldProps layer does
    // not process it there (DEPTH is only in EDIT::double_keywords), so
    // the final cell depths must remain equal to the grid-computed values.
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 2 1 1 /
GRID
DX
 2*10 /
DY
 2*10 /
DZ
 2*10 /
TOPS
 2*100 /
DEPTH
 2*9999 /
END
)");

    const Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();

    // Grid-computed depth: TOPS + 0.5 * DZ = 105 m.  DEPTH in GRID ignored.
    BOOST_CHECK_CLOSE(grid.getCellDepth(0), 105.0, 1e-12);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1), 105.0, 1e-12);
}

BOOST_AUTO_TEST_CASE(CellDepthOverride_FromEDIT_OPERATERKeyword)
{
    // OPERATER DEPTH ... ADDX DEPTH -100 in the EDIT section should
    // subtract 100 m from depths in the specified region and leave
    // depths in other regions unchanged.
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
 2 1 1 /
GRID
DX
 2*10 /
DY
 2*10 /
DZ
 2*10 /
TOPS
 2*100 /
OPERNUM
 1 2 /
EDIT
OPERATER
  DEPTH 2 ADDX DEPTH -100 0 OPERNUM /
/
END
)");

    const Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();

    // Cell 0 (region 1): depth unchanged — grid-computed TOPS + 0.5*DZ = 105 m.
    BOOST_CHECK_CLOSE(grid.getCellDepth(0), 105.0, 1e-12);

    // Cell 1 (region 2): depth shifted by -100 m → 5 m.
    BOOST_CHECK_CLOSE(grid.getCellDepth(1), 5.0, 1e-12);
}

namespace {

Opm::Deck createDualPorosityDeck(const std::string& dimens, const std::string& gridProps, bool dualporo = true)
{
    const std::string deckData =
        "RUNSPEC\n"
        "\n"
        "DIMENS\n"
        " " + dimens + " /\n" +
        (dualporo ? "DUALPORO\n" : "") +
        "GRID\n" +
        gridProps +
        "EDIT\n"
        "\n";
    Opm::Parser parser;
    return parser.parseString(deckData);
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(DualPorosityRequiresEvenNZ) {
    // DUALPORO with odd NZ must be rejected as an input error.
    const std::string props3 =
        "DX\n 3*100 /\n"
        "DY\n 3*100 /\n"
        "DZ\n 3*10 /\n"
        "TOPS\n 3*2000 /\n";
    auto odd_dp = createDualPorosityDeck("1 1 3", props3, true);
    BOOST_CHECK_THROW(Opm::EclipseGrid{ odd_dp }, Opm::OpmInputError);

    // The same grid without DUALPORO is fine — no new constraint on
    // single-porosity decks.
    auto odd_sp = createDualPorosityDeck("1 1 3", props3, false);
    BOOST_CHECK_NO_THROW(Opm::EclipseGrid{ odd_sp });

    // Even NZ with DUALPORO constructs.
    const std::string props2 =
        "DX\n 2*100 /\n"
        "DY\n 2*100 /\n"
        "DZ\n 2*10 /\n"
        "TOPS\n 2*2000 /\n";
    auto even_dp = createDualPorosityDeck("1 1 2", props2, true);
    BOOST_CHECK_NO_THROW(Opm::EclipseGrid{ even_dp });
}

BOOST_AUTO_TEST_CASE(DualPorosityIsTwinPair) {
    // One published predicate, so consumers stop composing it by hand. It answers in
    // either argument order, rejects a non-twin pair, and is false for a single-porosity
    // grid rather than throwing.
    const std::string props =
        "DX\n 24*100 /\n"
        "DY\n 24*100 /\n"
        "DZ\n 24*10 /\n"
        "TOPS\n 6*2000 6*2010 6*2000 6*2010 /\n";
    auto deck = createDualPorosityDeck("3 2 4", props, true);
    Opm::EclipseGrid grid( deck );

    const std::size_t half = grid.getCartesianSize() / 2;

    BOOST_CHECK(grid.isTwinPair(0, half));          // matrix, fracture
    BOOST_CHECK(grid.isTwinPair(half, 0));          // and the other way round
    BOOST_CHECK(!grid.isTwinPair(0, half + 1));     // a fracture cell, but not this one's twin
    BOOST_CHECK(!grid.isTwinPair(0, 1));            // two matrix cells
    BOOST_CHECK(!grid.isTwinPair(half, half + 1));  // two fracture cells

    // The static form is the same arithmetic, for consumers with no grid object.
    BOOST_CHECK_EQUAL(Opm::EclipseGrid::matrixCellCount({3, 2, 4}), half);
}

BOOST_AUTO_TEST_CASE(DualPorosityTwinApiIsTotal) {
    // The twin accessors take a global index, so they must behave the same way in a
    // release build as in a debug one. They used to be noexcept and assert-only, which
    // meant that under NDEBUG -- how the simulator ships -- matrixTwin() on a matrix cell
    // returned an underflowed index instead of complaining.
    const std::string props =
        "DX\n 24*100 /\n"
        "DY\n 24*100 /\n"
        "DZ\n 24*10 /\n"
        "TOPS\n 6*2000 6*2010 6*2000 6*2010 /\n";
    auto deck = createDualPorosityDeck("3 2 4", props, true);
    Opm::EclipseGrid grid( deck );

    const std::size_t half = grid.getCartesianSize() / 2;

    // Out of range is rejected, not silently classified.
    BOOST_CHECK_THROW(grid.isFractureCell(grid.getCartesianSize()), std::invalid_argument);

    // Each twin accessor rejects the half it does not serve.
    BOOST_CHECK_THROW(grid.matrixTwin(half - 1), std::invalid_argument);   // a matrix cell
    BOOST_CHECK_THROW(grid.fractureTwin(half), std::invalid_argument);     // a fracture cell

    // The supported directions are unchanged.
    BOOST_CHECK_NO_THROW(grid.fractureTwin(half - 1));
    BOOST_CHECK_NO_THROW(grid.matrixTwin(half));
    BOOST_CHECK_EQUAL(grid.matrixTwin(grid.fractureTwin(0)), 0U);
}

BOOST_AUTO_TEST_CASE(DualPorosityTwinMapping) {
    // 3x2x4: matrix = layers k=0,1; fracture = layers k=2,3. Co-located:
    // fracture layer depths repeat the matrix layer depths.
    const std::string props =
        "DX\n 24*100 /\n"
        "DY\n 24*100 /\n"
        "DZ\n 24*10 /\n"
        "TOPS\n 6*2000 6*2010 6*2000 6*2010 /\n";
    auto deck = createDualPorosityDeck("3 2 4", props, true);
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK(grid.dualPorosity());
    BOOST_CHECK_EQUAL(grid.matrixLayerCount(), 2U);

    const std::size_t half = grid.getCartesianSize() / 2;
    BOOST_CHECK_EQUAL(half, 12U);
    BOOST_CHECK(!grid.isFractureCell(half - 1));
    BOOST_CHECK(grid.isFractureCell(half));

    for (std::size_t g = 0; g < half; ++g) {
        const std::size_t twin = grid.fractureTwin(g);
        BOOST_CHECK_EQUAL(twin, g + half);
        BOOST_CHECK(grid.isFractureCell(twin));
        BOOST_CHECK_EQUAL(grid.matrixTwin(twin), g);
    }

    // The twin of (i,j,k) is (i,j,k + NZ/2).
    const std::size_t g_m = grid.getGlobalIndex(2, 1, 1);
    BOOST_CHECK_EQUAL(grid.fractureTwin(g_m), grid.getGlobalIndex(2, 1, 3));
}

BOOST_AUTO_TEST_CASE(DualPorosityColocatedGeometry) {
    // 1x1x2, both halves 100x100x10 at 2000 m — the smallest dual-porosity case.
    // Both continua carry the FULL block bulk volume; the fracture twin is
    // co-located (same depth, same thickness).
    const std::string props =
        "DX\n 2*100 /\n"
        "DY\n 2*100 /\n"
        "DZ\n 2*10 /\n"
        "TOPS\n 2*2000 /\n";
    auto deck = createDualPorosityDeck("1 1 2", props, true);
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK_CLOSE(grid.getCellThickness(0), 10.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellThickness(1), 10.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellVolume(std::size_t{0}), 1.0e5, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellVolume(std::size_t{1}), 1.0e5, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(0), 2005.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1), 2005.0, 1e-10);
}

BOOST_AUTO_TEST_CASE(DualPorosityDeckOffsetOverridden) {
    // The fracture system has no geometry of its own: whatever the deck says
    // for the fracture half, the physical co-location wins through the
    // twin-depth contract.
    const std::string props =
        "DX\n 2*100 /\n"
        "DY\n 2*100 /\n"
        "DZ\n 2*10 /\n"
        "TOPS\n 2000 2050 /\n";
    auto deck = createDualPorosityDeck("1 1 2", props, true);
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK(grid.dualPorosity());
    BOOST_CHECK_CLOSE(grid.getCellDepth(0), 2005.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(1), 2005.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellThickness(1), 10.0, 1e-10);
}

BOOST_AUTO_TEST_CASE(DualPorositySinglePorosityUnchanged) {
    // Without DUALPORO the new API reports single-porosity semantics and the
    // classification predicates never fire.
    const std::string props =
        "DX\n 4*100 /\n"
        "DY\n 4*100 /\n"
        "DZ\n 4*10 /\n"
        "TOPS\n 2000 2010 2020 2030 /\n";
    auto deck = createDualPorosityDeck("1 1 4", props, false);
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK(!grid.dualPorosity());
    BOOST_CHECK_EQUAL(grid.matrixLayerCount(), 4U);
    for (std::size_t g = 0; g < grid.getCartesianSize(); ++g)
        BOOST_CHECK(!grid.isFractureCell(g));
}

BOOST_AUTO_TEST_CASE(DualPorosityEgridFileShape) {
    // The written file carries geometry for the matrix half only: halved
    // layer count, matrix-half ZCORN, extended one-per-geometric-cell ACTNUM,
    // porosity-model flag set, and the coupling connection written
    // fracture-cell first — the reference-simulator file layout.
    const char* deckData =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 1 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "DX\n 2*100 /\n"
        "DY\n 2*100 /\n"
        "DZ\n 2*10 /\n"
        "TOPS\n 2*2000 /\n"
        "PORO\n 0.20 0.01 /\n"
        "PERMX\n 1.0 1000.0 /\n"
        "SIGMA\n 0.12 /\n"
        "\n";
    auto deck = Opm::Parser{}.parseString(deckData);
    Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();
    const auto units = Opm::UnitSystem::newMETRIC();

    WorkArea work;
    const std::string fileName = "DPSHAPE.EGRID";
    grid.save(fileName, false, es.getInputNNC().input(), units);

    Opm::EclIO::EclFile file(fileName);

    const auto filehead = file.get<int>("FILEHEAD");
    BOOST_CHECK_EQUAL(filehead[5], 1);      // porosity model: dual porosity

    const auto gridhead = file.get<int>("GRIDHEAD");
    BOOST_CHECK_EQUAL(gridhead[1], 1);
    BOOST_CHECK_EQUAL(gridhead[2], 1);
    BOOST_CHECK_EQUAL(gridhead[3], 1);      // halved NZ

    const auto zcorn = file.get<float>("ZCORN");
    BOOST_CHECK_EQUAL(zcorn.size(), 8U);    // one geometric cell only

    const auto actnum = file.get<int>("ACTNUM");
    BOOST_REQUIRE_EQUAL(actnum.size(), 1U);
    BOOST_CHECK_EQUAL(actnum[0], 3);        // matrix AND fracture active

    const auto nnc1 = file.get<int>("NNC1");
    const auto nnc2 = file.get<int>("NNC2");
    BOOST_REQUIRE_EQUAL(nnc1.size(), 1U);
    BOOST_CHECK_EQUAL(nnc1[0], 2);          // fracture cell first
    BOOST_CHECK_EQUAL(nnc2[0], 1);          // matrix cell second
}

BOOST_AUTO_TEST_CASE(DualPermeabilityGridBehavesAsDualPorosity) {
    // DUALPERM implies the dual-porosity grid conventions without DUALPORO in
    // the deck: odd NZ is rejected, and the twin bookkeeping is live.
    const char* oddDeck =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 1 1 3 /\n"
        "DUALPERM\n"
        "GRID\n"
        "DX\n 3*100 /\n"
        "DY\n 3*100 /\n"
        "DZ\n 3*10 /\n"
        "TOPS\n 3*2000 /\n"
        "\n";
    auto odd = Opm::Parser{}.parseString(oddDeck);
    BOOST_CHECK_THROW(Opm::EclipseGrid{ odd }, Opm::OpmInputError);

    const char* evenDeck =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 1 1 2 /\n"
        "DUALPERM\n"
        "GRID\n"
        "DX\n 2*100 /\n"
        "DY\n 2*100 /\n"
        "DZ\n 2*10 /\n"
        "TOPS\n 2*2000 /\n"
        "\n";
    auto even = Opm::Parser{}.parseString(evenDeck);
    const Opm::EclipseGrid grid{ even };
    BOOST_CHECK(grid.dualPorosity());
    BOOST_CHECK(grid.dualPermeability());
    BOOST_CHECK(grid.isFractureCell(1));
    BOOST_CHECK_EQUAL(grid.matrixTwin(1), 0U);
    BOOST_CHECK_EQUAL(grid.fractureTwin(0), 1U);
}

BOOST_AUTO_TEST_CASE(DualPermeabilityEgridPorosityModelCode) {
    // Same halved file layout as dual porosity, but the porosity-model code
    // distinguishes the two: 2 for dual permeability.
    const char* deckData =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 1 1 2 /\n"
        "DUALPERM\n"
        "GRID\n"
        "DX\n 2*100 /\n"
        "DY\n 2*100 /\n"
        "DZ\n 2*10 /\n"
        "TOPS\n 2*2000 /\n"
        "PORO\n 0.20 0.01 /\n"
        "PERMX\n 1.0 1000.0 /\n"
        "SIGMA\n 0.12 /\n"
        "\n";
    auto deck = Opm::Parser{}.parseString(deckData);
    Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();
    const auto units = Opm::UnitSystem::newMETRIC();

    WorkArea work;
    const std::string fileName = "DKSHAPE.EGRID";
    grid.save(fileName, false, es.getInputNNC().input(), units);

    Opm::EclIO::EclFile file(fileName);

    const auto filehead = file.get<int>("FILEHEAD");
    BOOST_CHECK_EQUAL(filehead[5], 2);      // porosity model: dual permeability

    const auto gridhead = file.get<int>("GRIDHEAD");
    BOOST_CHECK_EQUAL(gridhead[3], 1);      // layer count still halved

    const auto nnc1 = file.get<int>("NNC1");
    BOOST_REQUIRE_EQUAL(nnc1.size(), 1U);   // coupling still rides the NNC path
}

BOOST_AUTO_TEST_CASE(DualPorosityEgridSinglePorosityShapeUnchanged) {
    // A single-porosity grid keeps the full shape — no halving, plain ACTNUM.
    const std::string props =
        "DX\n 2*100 /\n"
        "DY\n 2*100 /\n"
        "DZ\n 2*10 /\n"
        "TOPS\n 2000 2010 /\n";
    auto deck = createDualPorosityDeck("1 1 2", props, false);
    Opm::EclipseGrid grid( deck );
    const auto units = Opm::UnitSystem::newMETRIC();

    WorkArea work;
    const std::string fileName = "SPSHAPE.EGRID";
    grid.save(fileName, false, std::vector<Opm::NNCdata>{}, units);

    Opm::EclIO::EclFile file(fileName);
    const auto filehead = file.get<int>("FILEHEAD");
    BOOST_CHECK_EQUAL(filehead[5], 0);
    const auto gridhead = file.get<int>("GRIDHEAD");
    BOOST_CHECK_EQUAL(gridhead[3], 2);
    BOOST_CHECK_EQUAL(file.get<float>("ZCORN").size(), 16U);
    BOOST_CHECK_EQUAL(file.get<int>("ACTNUM").size(), 2U);
}

BOOST_AUTO_TEST_CASE(DualPorosityDepthSurvivesAllActiveReset) {
    // The no-argument resetACTNUM() -- the all-active form, reached when a grid file
    // carries no ACTNUM -- must maintain the twin-depth override too. It did not: only
    // the ACTNUM-taking overload rebuilt it, so on that path every fracture cell reported
    // its stacked geometric depth rather than its matrix twin's.
    const std::string props =
        "DX\n 8*100 /\n"
        "DY\n 8*100 /\n"
        "DZ\n 8*10 /\n"
        "TOPS\n 4*2000 4*2010 /\n";
    auto deck = createDualPorosityDeck("2 2 2", props, true);
    Opm::EclipseGrid grid( deck );

    const std::size_t half = grid.getCartesianSize() / 2;
    std::vector<double> before;
    for (std::size_t g = half; g < grid.getCartesianSize(); ++g)
        before.push_back(grid.getCellDepth(g));

    grid.resetACTNUM();

    for (std::size_t g = half; g < grid.getCartesianSize(); ++g) {
        // co-located: the fracture cell keeps its matrix twin's depth
        BOOST_CHECK_CLOSE(grid.getCellDepth(g), grid.getCellDepth(grid.matrixTwin(g)), 1e-10);
        BOOST_CHECK_CLOSE(grid.getCellDepth(g), before[g - half], 1e-10);
    }
}

BOOST_AUTO_TEST_CASE(DualPorosityDepthSurvivesActivityChange) {
    // Field-property processing re-runs resetACTNUM after construction (e.g.
    // zero-pore-volume cells get deactivated). The ACTIVE-indexed twin-depth
    // override must be rebuilt with the new mapping — a stale vector reports
    // the wrong depth for every fracture cell behind the deactivated one.
    const char* deckData =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 2 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "DX\n 4*100 /\n"
        "DY\n 4*100 /\n"
        "DZ\n 4*10 /\n"
        "TOPS\n 4*2000 /\n"
        "PORO\n 0.20 0.0 0.01 0.01 /\n"
        "PERMX\n 1.0 1.0 1000.0 1000.0 /\n"
        "\n";
    auto deck = Opm::Parser{}.parseString(deckData);
    Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();

    // matrix cell 1 died (zero pore volume) — 3 active cells remain
    BOOST_CHECK_EQUAL(grid.getNumActive(), 3U);

    // every ACTIVE fracture cell still reports its matrix twin's depth
    BOOST_CHECK_CLOSE(grid.getCellDepth(2), 2005.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(3), 2005.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellDepth(0), 2005.0, 1e-10);
}

BOOST_AUTO_TEST_CASE(DPGRIDCopiesMatrixGeometry) {
    // DPGRID: the fracture half's cell sizes come from the matrix twins no
    // matter what the deck supplied there.
    const char* deckData =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 2 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "DPGRID\n"
        "DX\n 2*100 2*7 /\n"
        "DY\n 2*100 2*7 /\n"
        "DZ\n 2*10 2*99 /\n"
        "TOPS\n 4*2000 /\n"
        "PORO\n 0.20 0.20 0.01 0.01 /\n"
        "PERMX\n 4*1.0 /\n"
        "\n";
    auto deck = Opm::Parser{}.parseString(deckData);
    Opm::EclipseGrid grid( deck );

    BOOST_CHECK_CLOSE(grid.getCellThickness(2), 10.0, 1e-10);   // not 99
    BOOST_CHECK_CLOSE(grid.getCellThickness(3), 10.0, 1e-10);
    BOOST_CHECK_CLOSE(grid.getCellVolume(std::size_t{2}), 1.0e5, 1e-10);  // not 7*7*99
    BOOST_CHECK_CLOSE(grid.getCellDepth(2), 2005.0, 1e-10);     // twin depth contract
}

BOOST_AUTO_TEST_CASE(DPGRIDWarnsWhenFractureSizesDiffer) {
    // DPGRID gives the fracture cells the sizes of their matrix cells. Sizes the deck
    // gave for fracture cells that differ are reported in one warning; equal sizes, or
    // an array given for the matrix layer only (repeated downwards), are not.
    const auto warnings = [](const std::string& sizes) {
        auto counter = std::make_shared<Opm::CounterLog>(Opm::Log::MessageType::Warning);
        Opm::OpmLog::addBackend("DPGRID_TEST_COUNTER", counter);
        {
            const auto deck = Opm::Parser{}.parseString(
                "RUNSPEC\n"
                "OIL\nWATER\n"
                "DIMENS\n 2 1 2 /\n"
                "DUALPORO\n"
                "GRID\n"
                "DPGRID\n" +
                sizes +
                "TOPS\n 4*2000 /\n"
                "PORO\n 0.20 0.20 0.01 0.01 /\n"
                "PERMX\n 4*1.0 /\n");
            const Opm::EclipseGrid grid{ deck };
        }
        Opm::OpmLog::removeBackend("DPGRID_TEST_COUNTER");
        return counter->numMessages(Opm::Log::MessageType::Warning);
    };

    const auto same = warnings("DX\n 4*100 /\nDY\n 4*100 /\nDZ\n 4*10 /\n");
    BOOST_CHECK_EQUAL(warnings("DX\n 2*100 2*7 /\nDY\n 4*100 /\nDZ\n 2*10 2*99 /\n"), same + 1);
    BOOST_CHECK_EQUAL(warnings("DX\n 2*100 /\nDY\n 2*100 /\nDZ\n 2*10 /\n"), same);
}

BOOST_AUTO_TEST_CASE(DualPorosityGdfileRejected) {
    // A grid read back from file cannot carry the dual-continuum layout: the reader takes
    // NZ from the file header and treats any non-zero ACTNUM entry as active, so the
    // doubled grid would come back as a half-height single-porosity one. Refuse instead.
    const char* deckData =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 1 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "GDFILE\n 'SOMEGRID.EGRID' /\n"
        "PORO\n 2*0.2 /\n"
        "PERMX\n 2*1.0 /\n"
        "\n";

    Opm::Parser parser;
    const auto deck = parser.parseString( deckData );
    BOOST_CHECK_THROW( Opm::EclipseGrid{ deck }, Opm::OpmInputError );
}

namespace {

// 2x1x4 dual-porosity corner-point grid: two matrix layers on top of two
// stacked fracture layers. The pillars are not parallel, so cells at
// different depths have different volumes and the stacked fracture layers
// differ from their matrix twins. gridKeywords go into the GRID section as
// given, and ZCORN is written for the top zcornLayers layers.
Opm::Deck createDualContinuumCornerPointDeck(const std::string& gridKeywords = "",
                                             const int zcornLayers = 4)
{
    constexpr int nx = 2;
    constexpr int ny = 1;
    constexpr int nz = 4;
    constexpr double top = 2000.0;
    constexpr double dz = 10.0;

    std::ostringstream coord;
    int pillar = 0;
    for (int j = 0; j <= ny; ++j) {
        for (int i = 0; i <= nx; ++i, ++pillar) {
            const double x = 100.0 * i;
            const double y = 100.0 * j;
            const double slope = 0.05 * pillar;
            coord << (x) << ' ' << y << ' ' << top << ' '
                  << (x + slope * nz * dz) << ' ' << y << ' ' << (top + nz * dz) << '\n';
        }
    }

    std::ostringstream zcorn;
    for (int k = 0; k < zcornLayers; ++k) {
        for (int face = 0; face < 2; ++face) {
            for (int j = 0; j < ny; ++j) {
                for (int jj = 0; jj < 2; ++jj) {
                    for (int i = 0; i < 2 * nx; ++i) {
                        zcorn << (top + (k + face) * dz) << ' ';
                    }
                    zcorn << '\n';
                }
            }
        }
    }

    const std::string deckData =
        "RUNSPEC\nOIL\nWATER\nDIMENS\n 2 1 4 /\nDUALPORO\n"
        "GRID\n" + gridKeywords + "COORD\n" + coord.str() + "/\nZCORN\n" + zcorn.str() + "/\n"
        "PORO\n 8*0.2 /\nPERMX\n 8*1.0 /\n";
    return Opm::Parser{}.parseString(deckData);
}

void checkSameGeometry(const Opm::EclipseGrid& a, const std::size_t cellA,
                       const Opm::EclipseGrid& b, const std::size_t cellB)
{
    BOOST_CHECK_CLOSE(a.getCellVolume(cellA), b.getCellVolume(cellB), 1e-10);
    BOOST_CHECK_CLOSE(a.getCellThickness(cellA), b.getCellThickness(cellB), 1e-10);
    const auto ca = a.getCellCenter(cellA);
    const auto cb = b.getCellCenter(cellB);
    for (int d = 0; d < 3; ++d) {
        BOOST_CHECK_CLOSE(ca[d] + 1.0, cb[d] + 1.0, 1e-10);
    }
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(DPGRIDCornerPointMatrixHalf) {
    // DPGRID with corner-point input: ZCORN and ACTNUM may be given for the
    // matrix layers only, as model exports do. The fracture layers repeat the
    // matrix layers, stacked below them, and take the activity of their matrix
    // cells: the grid is the one of the same deck written out in full.
    const auto full = createDualContinuumCornerPointDeck("ACTNUM\n 1 0 1 1 1 0 1 1 /\n");
    const auto half = createDualContinuumCornerPointDeck("DPGRID\nACTNUM\n 1 0 1 1 /\n", 2);
    const Opm::EclipseGrid fullGrid(full);
    Opm::EclipseGrid halfGrid(half);

    BOOST_CHECK(halfGrid.getZCORN() == fullGrid.getZCORN());
    BOOST_CHECK(halfGrid.getACTNUM() == fullGrid.getACTNUM());
    BOOST_CHECK_EQUAL(halfGrid.getNumActive(), 6U);
    BOOST_CHECK_EQUAL(halfGrid.getZcornFixed(), 0U);   // the stacked layers need no repair

    // EclipseState reads ACTNUM once more, through the field properties.
    const Opm::EclipseState es(half);
    BOOST_CHECK(es.getInputGrid().getACTNUM() == fullGrid.getACTNUM());

    // Both halves given explicitly with DPGRID: the deck's grid, as without it.
    const Opm::EclipseGrid explicitGrid(
        createDualContinuumCornerPointDeck("DPGRID\nACTNUM\n 1 0 1 1 1 0 1 1 /\n"));
    BOOST_CHECK(explicitGrid.getZCORN() == fullGrid.getZCORN());
    BOOST_CHECK(explicitGrid.getACTNUM() == fullGrid.getACTNUM());
}

BOOST_AUTO_TEST_CASE(DPGRIDCornerPointMatrixHalfOnlyWithDPGRID) {
    // The matrix half alone is refused without DPGRID, for ZCORN and for ACTNUM,
    // and with DPGRID a ZCORN of any size other than the full grid or its half.
    BOOST_CHECK_THROW(Opm::EclipseGrid{ createDualContinuumCornerPointDeck("", 2) },
                      std::invalid_argument);
    BOOST_CHECK_THROW(
        Opm::EclipseGrid{ createDualContinuumCornerPointDeck("ACTNUM\n 1 0 1 1 /\n") },
        std::invalid_argument);
    BOOST_CHECK_THROW(Opm::EclipseGrid{ createDualContinuumCornerPointDeck("DPGRID\n", 3) },
                      std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(DPGRIDCornerPointMatrixHalfContinuumGrids) {
    // ZCORN and ACTNUM for the matrix layers only: both continuum grids
    // have the geometry and the activity of the matrix layers.
    const Opm::EclipseState es(
        createDualContinuumCornerPointDeck("DPGRID\nACTNUM\n 1 0 1 1 /\n", 2));
    const auto& grid = es.getInputGrid();
    const auto matrix = grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix);
    const auto fracture = grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture);

    BOOST_CHECK_EQUAL(matrix.getNumActive(), 3U);
    BOOST_CHECK_EQUAL(fracture.getNumActive(), 3U);
    BOOST_CHECK(matrix.getACTNUM() == fracture.getACTNUM());
    for (std::size_t c = 0; c < 4; ++c) {
        checkSameGeometry(fracture, c, matrix, c);
    }
}

BOOST_AUTO_TEST_CASE(ContinuumGridBlockCentred) {
    // The deck gives the fracture half different sizes. The continuum grids
    // share the matrix geometry regardless.
    const char* deckData =
        "RUNSPEC\nOIL\nWATER\nDIMENS\n 2 1 2 /\nDUALPORO\n"
        "GRID\n"
        "DX\n 2*100 2*7 /\n"
        "DY\n 2*100 2*7 /\n"
        "DZ\n 2*10 2*99 /\n"
        "TOPS\n 2*2000 2*2500 /\n"
        "PORO\n 4*0.2 /\nPERMX\n 4*1.0 /\n";
    const auto deck = Opm::Parser{}.parseString(deckData);
    const Opm::EclipseGrid grid(deck);

    const auto matrix = grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix);
    const auto fracture = grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture);

    for (const auto* g : {&matrix, &fracture}) {
        BOOST_CHECK(!g->dualPorosity());
        BOOST_CHECK(!g->dualPermeability());
        BOOST_CHECK_EQUAL(g->getNX(), 2U);
        BOOST_CHECK_EQUAL(g->getNY(), 1U);
        BOOST_CHECK_EQUAL(g->getNZ(), 1U);
        BOOST_CHECK_EQUAL(g->getNumActive(), 2U);
    }

    for (std::size_t c = 0; c < 2; ++c) {
        checkSameGeometry(matrix, c, grid, c);
        checkSameGeometry(fracture, c, grid, c);
        BOOST_CHECK_CLOSE(fracture.getCellDepth(c), 2005.0, 1e-10);
    }

    // The doubled grid is unchanged.
    BOOST_CHECK(grid.dualPorosity());
    BOOST_CHECK_EQUAL(grid.getNZ(), 2U);
}

BOOST_AUTO_TEST_CASE(ContinuumGridCornerPointSharesMatrixGeometry) {
    const auto deck = createDualContinuumCornerPointDeck();
    const Opm::EclipseGrid grid(deck);
    const std::size_t half = grid.getCartesianSize() / 2;

    const auto matrix = grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix);
    const auto fracture = grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture);

    BOOST_CHECK_EQUAL(matrix.getNZ(), 2U);
    BOOST_CHECK_EQUAL(fracture.getNZ(), 2U);
    BOOST_CHECK_EQUAL(matrix.getCartesianSize(), half);

    for (std::size_t c = 0; c < half; ++c) {
        checkSameGeometry(matrix, c, grid, c);
        checkSameGeometry(fracture, c, matrix, c);

        // The doubled grid reports the geometry of the matrix twin for a fracture
        // cell too, although its fracture layers are stacked below the matrix with
        // non-parallel pillars.
        checkSameGeometry(grid, c + half, grid, c);
    }
}

BOOST_AUTO_TEST_CASE(ContinuumGridKeepsOwnActivity) {
    const auto deck = createDualContinuumCornerPointDeck();
    // Cells 1 and 3 of the matrix and 4 and 6 (twins of 0 and 2) of the
    // fracture are inactive, so the activity differs between the halves.
    const std::vector<int> actnum{1, 0, 1, 0, 0, 1, 0, 1};
    const Opm::EclipseGrid grid(deck, actnum.data());

    const auto matrix = grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix);
    const auto fracture = grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture);

    BOOST_CHECK(matrix.getACTNUM() == (std::vector<int>{1, 0, 1, 0}));
    BOOST_CHECK(fracture.getACTNUM() == (std::vector<int>{0, 1, 0, 1}));
    BOOST_CHECK_EQUAL(matrix.getNumActive() + fracture.getNumActive(), grid.getNumActive());

    // Active indices: the matrix first, then the fracture, as in the doubled grid.
    for (std::size_t c = 0; c < 4; ++c) {
        if (matrix.cellActive(c)) {
            BOOST_CHECK_EQUAL(matrix.activeIndex(c), grid.activeIndex(c));
        }
        if (fracture.cellActive(c)) {
            BOOST_CHECK_EQUAL(fracture.activeIndex(c) + matrix.getNumActive(),
                              grid.activeIndex(c + 4));
        }
    }

    // The geometry of an inactive cell is still the matrix twin's.
    checkSameGeometry(fracture, 0, matrix, 0);
}

BOOST_AUTO_TEST_CASE(ContinuumGridSlicesMinpvAndDepthEdits) {
    const auto deck = createDualContinuumCornerPointDeck();
    const std::vector<int> actnum{1, 0, 1, 1, 1, 1, 0, 1};
    Opm::EclipseGrid grid(deck, actnum.data());

    std::vector<double> minpv(8);
    std::iota(minpv.begin(), minpv.end(), 1.0);
    grid.setMINPVV(minpv);

    // One depth per active cell, in active order: 1000, 1001, ...
    std::vector<double> depth(grid.getNumActive());
    std::iota(depth.begin(), depth.end(), 1000.0);
    grid.setDEPTH(depth);

    const auto matrix = grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix);
    const auto fracture = grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture);

    BOOST_CHECK(matrix.getMinpvVector() == (std::vector<double>{1, 2, 3, 4}));
    BOOST_CHECK(fracture.getMinpvVector() == (std::vector<double>{5, 6, 7, 8}));

    // Matrix has 3 active cells (0, 2, 3), fracture 3 (4, 5, 7).
    BOOST_REQUIRE_EQUAL(matrix.getNumActive(), 3U);
    BOOST_REQUIRE_EQUAL(fracture.getNumActive(), 3U);
    BOOST_CHECK_EQUAL(matrix.getCellDepth(0), 1000.0);
    BOOST_CHECK_EQUAL(matrix.getCellDepth(2), 1001.0);
    BOOST_CHECK_EQUAL(matrix.getCellDepth(3), 1002.0);
    BOOST_CHECK_EQUAL(fracture.getCellDepth(0), 1003.0);
    BOOST_CHECK_EQUAL(fracture.getCellDepth(1), 1004.0);
    BOOST_CHECK_EQUAL(fracture.getCellDepth(3), 1005.0);
}

BOOST_AUTO_TEST_CASE(ContinuumGridRequiresDualContinuumGrid) {
    const auto deck = createDualPorosityDeck("1 1 2",
        "DX\n 2*100 /\nDY\n 2*100 /\nDZ\n 2*10 /\nTOPS\n 2*2000 /\n", false);
    const Opm::EclipseGrid grid(deck);

    BOOST_CHECK_THROW(grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix),
                      std::invalid_argument);
    BOOST_CHECK_THROW(grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture),
                      std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(ContinuumGridRejectsLocalGridRefinement) {
    const auto deck = Opm::Parser{}.parseString(
        "RUNSPEC\nOIL\nWATER\nDIMENS\n 3 3 2 /\nDUALPORO\n"
        "GRID\n"
        "CARFIN\n'LGR1' 2 2 2 2 1 1 3 3 1 /\nENDFIN\n"
        "DX\n 18*100 /\nDY\n 18*100 /\nDZ\n 18*10 /\nTOPS\n 18*2000 /\n"
        "PORO\n 18*0.2 /\nPERMX\n 18*1.0 /\n");
    // EclipseState refuses local grid refinement in a dual-continuum run, so give
    // the grid its local grids directly.
    Opm::EclipseGrid grid(deck);
    grid.init_lgr_cells(Opm::LgrCollection{ Opm::GRIDSection{ deck }, grid, deck });
    BOOST_REQUIRE(!grid.get_all_lgr_labels().empty());

    BOOST_CHECK_THROW(grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix),
                      std::invalid_argument);
    BOOST_CHECK_THROW(grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture),
                      std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(ContinuumGridRejectsRadialGeometry) {
    const auto deck = Opm::Parser{}.parseString(
        "RUNSPEC\nOIL\nWATER\nDIMENS\n 3 2 2 /\nRADIAL\nDUALPORO\n"
        "GRID\nINRAD\n 1 /\nDRV\n 3*1 /\nDTHETAV\n 2*180 /\nDZV\n 2*10 /\n"
        "BOX\n 1 3 1 2 1 1 /\nTOPS\n 6*2000 /\nENDBOX\n"
        "PORO\n 12*0.2 /\nPERMX\n 12*1.0 /\n");
    const Opm::EclipseGrid grid(deck);

    BOOST_CHECK_THROW(grid.continuumGrid(Opm::EclipseGrid::Continuum::Matrix),
                      std::invalid_argument);
    BOOST_CHECK_THROW(grid.continuumGrid(Opm::EclipseGrid::Continuum::Fracture),
                      std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(DualPorosityFractureCellsReportTheMatrixTwinGeometry) {
    // Stacked fracture layers below the matrix: all geometric queries for a
    // fracture cell give those of its twin.
    const auto deck = createDualContinuumCornerPointDeck();
    const Opm::EclipseGrid grid(deck);

    for (std::size_t c = 0; c < 4; ++c) {
        const auto twin = c + 4;
        BOOST_CHECK_CLOSE(grid.getCellDepth(twin), grid.getCellDepth(c), 1e-12);
        BOOST_CHECK_CLOSE(grid.getCellVolume(twin), grid.getCellVolume(c), 1e-12);
        BOOST_CHECK_CLOSE(grid.getCellThickness(twin), grid.getCellThickness(c), 1e-12);
        const auto dimsTwin = grid.getCellDims(twin);
        const auto dims = grid.getCellDims(c);
        const auto centerTwin = grid.getCellCenter(twin);
        const auto center = grid.getCellCenter(c);
        for (int d = 0; d < 3; ++d) {
            BOOST_CHECK_CLOSE(dimsTwin[d], dims[d], 1e-12);
            BOOST_CHECK_CLOSE(centerTwin[d], center[d], 1e-12);
        }
    }

    // The corner positions too: the well trajectory code builds its cell search
    // from getCornerPos(). The first fracture layer lies at the top of the grid.
    for (std::size_t c = 0; c < 4; ++c) {
        const auto [i, j, k] = grid.getIJK(c + 4);
        const auto [im, jm, km] = grid.getIJK(c);
        BOOST_CHECK_EQUAL(k, km + 2);
        for (std::size_t corner = 0; corner < 8; ++corner) {
            const auto pos = grid.getCornerPos(i, j, k, corner);
            const auto posMatrix = grid.getCornerPos(im, jm, km, corner);
            for (int d = 0; d < 3; ++d) {
                BOOST_CHECK_EQUAL(pos[d], posMatrix[d]);
            }
        }
    }
    BOOST_CHECK_EQUAL(grid.getCornerPos(1, 0, 2, 0)[2], 2000.0);
    BOOST_CHECK_EQUAL(grid.getCornerPos(1, 0, 2, 4)[2], 2010.0);
}

BOOST_AUTO_TEST_CASE(DualContinuumWarnsWhenFractureSizesDiffer) {
    // Without DPGRID the sizes given for fracture cells are not used either.
    // Differing sizes are reported in one warning, at DUALPORO or DUALPERM.
    const auto warnings = [](const std::string& model, const std::string& sizes) {
        auto counter = std::make_shared<Opm::CounterLog>(Opm::Log::MessageType::Warning);
        Opm::OpmLog::addBackend("DUAL_TEST_COUNTER", counter);
        {
            const auto deck = Opm::Parser{}.parseString(
                "RUNSPEC\n"
                "OIL\nWATER\n"
                "DIMENS\n 2 1 2 /\n" +
                model + "\n"
                "GRID\n" +
                sizes +
                "TOPS\n 4*2000 /\n"
                "PORO\n 0.20 0.20 0.01 0.01 /\n"
                "PERMX\n 4*1.0 /\n");
            const Opm::EclipseGrid grid{ deck };
        }
        Opm::OpmLog::removeBackend("DUAL_TEST_COUNTER");
        return counter->numMessages(Opm::Log::MessageType::Warning);
    };

    for (const std::string model : {"DUALPORO", "DUALPERM"}) {
        const auto same = warnings(model, "DX\n 4*100 /\nDY\n 4*100 /\nDZ\n 4*10 /\n");
        BOOST_CHECK_EQUAL(warnings(model, "DX\n 2*100 2*7 /\nDY\n 4*100 /\nDZ\n 2*10 2*99 /\n"), same + 1);
        BOOST_CHECK_EQUAL(warnings(model, "DX\n 2*100 /\nDY\n 2*100 /\nDZ\n 2*10 /\n"), same);
    }
}
