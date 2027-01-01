/*
  Copyright 2019 Equinor ASA.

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

#define BOOST_TEST_MODULE FieldPropsTests

#include <boost/test/unit_test.hpp>

#include <boost/version.hpp>
#if BOOST_VERSION / 100000 == 1 && BOOST_VERSION / 100 % 1000 < 71
#include <boost/test/floating_point_comparison.hpp>
#else
#include <boost/test/tools/floating_point_comparison.hpp>
#endif

#include <opm/input/eclipse/EclipseState/Grid/FieldProps.hpp>

#include <opm/common/OpmLog/CounterLog.hpp>
#include <opm/common/OpmLog/LogUtil.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/EclipseState/Aquifer/NumericalAquifer/NumericalAquifers.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Grid/SatfuncPropertyInitializers.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableManager.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <opm/input/eclipse/Units/Units.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckSection.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/InputErrorAction.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iomanip>
#include <memory>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace Opm;

BOOST_AUTO_TEST_CASE(CreateFieldProps) {
    EclipseGrid grid(10,10,10);
    Deck deck;
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    BOOST_CHECK(!fpm.try_get<double>("PORO"));
    BOOST_CHECK(!fpm.try_get<double>("PORO"));
    BOOST_CHECK(!fpm.try_get<double>("NO_SUCH_KEYWOWRD"));
    BOOST_CHECK(!fpm.try_get<int>("NO_SUCH_KEYWOWRD"));

    BOOST_CHECK_THROW(fpm.get_double("PORO"), std::out_of_range);
    BOOST_CHECK_THROW(fpm.get_global_double("PERMX"), std::out_of_range);
    BOOST_CHECK_THROW(fpm.get_copy<double>("PERMX"), std::out_of_range);
    BOOST_CHECK_THROW(fpm.get_int("NOT_SUPPORTED"), std::logic_error);
    BOOST_CHECK_THROW(fpm.get_double("NOT_SUPPORTED"), std::logic_error);

    BOOST_CHECK_THROW(fpm.get_global_double("NO1"), std::logic_error);
    BOOST_CHECK_THROW(fpm.get_global_int("NO2"), std::logic_error);
}



BOOST_AUTO_TEST_CASE(CreateFieldProps2) {
    std::string deck_string = R"(
GRID

PORO
   1000*0.10 /

BOX
  1 3 1 3 1 3 /

PORV
  27*100 /

ACTNUM
   27*1 /

PERMX
  27*0.6/


)";
    std::vector<int> actnum(1000, 1);
    for (std::size_t i=0; i< 1000; i += 2)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(10,10,10), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());

    BOOST_CHECK(!fpm.has_double("NO-PORO"));
    BOOST_CHECK(fpm.has_double("PORO"));
    const auto& poro1 = fpm.get_double("PORO");
    BOOST_CHECK_EQUAL(poro1.size(), grid.getNumActive());

    const auto& poro2 = fpm.try_get<double>("PORO");
    BOOST_CHECK(poro1 == *poro2);

    BOOST_CHECK(!fpm.has_double("NO-PORO"));

    // DEPTH is computed from grid as default
    BOOST_CHECK(fpm.has_double("DEPTH"));
    const auto& depth = fpm.get_double("DEPTH");
    BOOST_CHECK_EQUAL(depth.size(), grid.getNumActive());

    // PERMX keyword is not fully initialized
    BOOST_CHECK(!fpm.try_get<double>("PERMX"));
    BOOST_CHECK(!fpm.has_double("PERMX"));
    BOOST_CHECK_THROW(fpm.get_double("PERMX"), std::runtime_error);
    {
        const auto& keys = fpm.keys<double>();
        BOOST_CHECK_EQUAL(keys.size(), decltype(keys.size()){2});
        BOOST_CHECK(std::ranges::find(keys, "PORO")  != keys.end());
        BOOST_CHECK(std::ranges::find(keys, "PERMX") == keys.end());
        BOOST_CHECK(std::ranges::find(keys, "DEPTH") != keys.end());

        // The PORV property should be extracted with the special function
        // fp.porv() and not the general get<double>() functionality.
        BOOST_CHECK(std::ranges::find(keys, "PORV") == keys.end());
    }
    {
        const auto& keys = fpm.keys<int>();
        BOOST_CHECK_EQUAL(keys.size(), decltype(keys.size()){0});

        BOOST_CHECK(std::ranges::find(keys, "ACTNUM") == keys.end());
    }
}



BOOST_AUTO_TEST_CASE(SigmaVFieldProps) {
    // SIGMAV is a per-cell array (JSON schema: "data", no "size") -- fits FieldProps'
    // GRID::double_keywords registry exactly like PORO/PERMX.
    std::string deck_string_sigmav = R"(
GRID

PORO
   8*0.10 /

SIGMAV
  8*0.12 /
)";
    EclipseGrid grid(EclipseGrid(2,2,2));
    Deck deck_sigmav = Parser{}.parseString(deck_string_sigmav);
    FieldPropsManager fpm_sigmav(deck_sigmav, Phases{true, true, false}, grid, TableManager());

    BOOST_CHECK(fpm_sigmav.has_double("SIGMAV"));
    const auto& sigmav = fpm_sigmav.get_double("SIGMAV");
    BOOST_CHECK_EQUAL(sigmav.size(), grid.getNumActive());
    for (const auto& value : sigmav) {
        BOOST_CHECK_CLOSE(value, 0.12, 1e-10);
    }
}

BOOST_AUTO_TEST_CASE(SigmaDeckScalar) {
    // SIGMA is one record (JSON schema: "size": 1) with one item, not a per-cell array
    // like SIGMAV (schema: "data", no "size"); the parser refuses a list.
    // FieldProps::GRID::double_keywords is strictly a per-cell array registry:
    // verify_deck_data() in FieldProps.cpp requires deck_data.size() == box.size() * num_value
    // unconditionally, with no broadcast path for a single supplied value. SIGMA is
    // intentionally not registered there; in dual-continuum runs applyDualPorosityScalars
    // broadcasts its value into the SIGMAV carrier instead.
    // This test proves the raw parse of a one-value SIGMA works standalone.
    std::string deck_string_sigma = R"(
GRID

SIGMA
  0.12 /
)";
    auto deck_sigma = Parser{}.parseString(deck_string_sigma);
    BOOST_CHECK(deck_sigma.hasKeyword("SIGMA"));
    const auto sigma_value = deck_sigma["SIGMA"].back().getRecord(0).getItem(0).get<double>(0);
    BOOST_CHECK_CLOSE(sigma_value, 0.12, 1e-10);
}

BOOST_AUTO_TEST_CASE(SigmaVUnitConventions) {
    // SIGMAV has dimension 1/Length^2: 1/m^2 in METRIC, 1/ft^2 in FIELD, 1/cm^2 in LAB.
    const auto sigmav = [](const std::string& unit_convention)
    {
        const auto deck = Parser{}.parseString("RUNSPEC\n" + unit_convention + R"(
GRID

PORO
   8*0.10 /

SIGMAV
  8*0.12 /
)");
        EclipseGrid grid(2, 2, 2);
        const FieldPropsManager fpm(deck, Phases{true, true, false}, grid, TableManager());
        return fpm.get_double("SIGMAV");
    };

    const auto check = [](const std::vector<double>& values, const double length)
    {
        BOOST_CHECK_EQUAL(values.size(), std::size_t{8});
        for (const auto& value : values) {
            BOOST_CHECK_CLOSE(value, 0.12 / unit::square(length), 1e-10);
        }
    };

    check(sigmav("METRIC"), Metric::Length);
    check(sigmav("FIELD"), Field::Length);
    check(sigmav("LAB"), Lab::Length);
}

BOOST_AUTO_TEST_CASE(SigmaUnitConventions) {
    // The scalar SIGMA has the same dimension as SIGMAV.
    const auto sigma = [](const std::string& unit_convention)
    {
        const auto deck = Parser{}.parseString("RUNSPEC\n" + unit_convention + R"(
GRID

SIGMA
  0.12 /
)");
        return deck["SIGMA"].back().getRecord(0).getItem(0).getSIDouble(0);
    };

    BOOST_CHECK_CLOSE(sigma("METRIC"), 0.12 / unit::square(Metric::Length), 1e-10);
    BOOST_CHECK_CLOSE(sigma("FIELD"), 0.12 / unit::square(Field::Length), 1e-10);
    BOOST_CHECK_CLOSE(sigma("LAB"), 0.12 / unit::square(Lab::Length), 1e-10);
}


BOOST_AUTO_TEST_CASE(CreateFieldPropsForActnum) {
    std::string deck_string = R"(
GRID

BOX
  1 3 1 3 1 1 /

ACTNUM
   9*0 /

BOX
  1 3 1 2 1 1 /

ACTNUM
   6*1 /

ENDBOX

-- Re-enable (3,3,1)
EQUALS
    ACTNUM 1 3 3 3 3 1 1 /
/
)";

    Deck deck = Parser{}.parseString(deck_string);
    EclipseGrid grid{GridDims{3, 3, 1}};
    FieldProps fp(deck, grid);
    std::vector<int> expected_actnum = { 1, 1, 1,
                                         1, 1, 1,
                                         0, 0, 1  };
    auto actnum = fp.actnumRaw();
    BOOST_CHECK_EQUAL_COLLECTIONS(actnum.begin(), actnum.end(), expected_actnum.begin(), expected_actnum.end());
}


BOOST_AUTO_TEST_CASE(CreateFieldPropsForActnumButNoActnumInDeck) {
    std::string deck_string = R"(
GRID
)";

    Deck deck = Parser{}.parseString(deck_string);
    EclipseGrid grid{GridDims{3, 3, 1}};
    FieldProps fp(deck, grid);
    std::vector<int> expected_actnum = { 1, 1, 1,
                                         1, 1, 1,
                                         1, 1, 1  };
    auto actnum = fp.actnumRaw();
    BOOST_CHECK_EQUAL_COLLECTIONS(actnum.begin(), actnum.end(), expected_actnum.begin(), expected_actnum.end());
}


BOOST_AUTO_TEST_CASE(INVALID_COPY) {
    std::string deck_string = R"(
GRID

COPY
   PERMX PERMY /
/
)";

    const auto deck = Parser{}.parseString(deck_string);

    // Note: 'grid' must be mutable.
    auto grid = EclipseGrid { 10, 10, 10 };

    BOOST_CHECK_THROW(FieldPropsManager(deck, Phases{true, true, true}, grid, TableManager{}),
                      OpmInputError);
}

BOOST_AUTO_TEST_CASE(INVALID_COPY_UNDEFINED_BOX)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
TABDIMS
/
DIMENS
 10 10 10 /
PROPS
SGFN
 0.0 0.0 0.0
 0.8 1.0 0.0
/
SWFN
 0.2 0.0 0.0
 1.0 1.0 0.0
/
SOF3
 0.0 0.0 0.0
 0.8 1.0 1.0
/
EQUALS
 'SGL' 0.0 2* 2* 1 5 /
/
COPY
  SGL SWL 2* 2* 6 10 /
/
)");

    // Note: 'grid' must be mutable.
    auto grid = EclipseGrid { 10, 10, 10 };

    BOOST_CHECK_THROW(FieldPropsManager(deck, Phases{true, true, true}, grid, TableManager{deck}),
                      OpmInputError);
}

namespace {

// Deck in which PERMX is defined in layers 1-5 only, followed by a
// user-supplied GRID section tail.
std::string partiallyDefinedDeck(const std::string& tail)
{
    return R"(RUNSPEC
DIMENS
 10 10 10 /
GRID
EQUALS
 PERMX 100 2* 2* 1 5 /
/
)" + tail;
}

std::string undefinedOperationMessage(const std::string& deck_string)
{
    const auto deck = Opm::Parser{}.parseString(deck_string);

    // Note: 'grid' must be mutable.
    auto grid = Opm::EclipseGrid { 10, 10, 10 };

    try {
        Opm::FieldPropsManager(deck, Opm::Phases{true, true, true}, grid, Opm::TableManager{});
    }
    catch (const Opm::OpmInputError& e) {
        return e.what();
    }

    return {};
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(UNDEFINED_SCALAR_OPERATION_REPORTS_BOX)
{
    const auto msg = undefinedOperationMessage(partiallyDefinedDeck(R"(MINVALUE
 PERMX 50 /
/
)"));

    BOOST_CHECK_MESSAGE(msg.find("PERMX does not have an original value in 500/1000 "
                                 "active cells of the input box (1-10, 1-10, 1-10)") != std::string::npos,
                        "Message was: " << msg);
    BOOST_CHECK_MESSAGE(msg.find("MINVALUE cannot be applied") != std::string::npos,
                        "Message was: " << msg);
}

BOOST_AUTO_TEST_CASE(UNDEFINED_SCALAR_OPERATION_REPORTS_SUBBOX)
{
    const auto msg = undefinedOperationMessage(partiallyDefinedDeck(R"(ADD
 PERMX 50 2 3 4 5 4 7 /
/
)"));

    BOOST_CHECK_MESSAGE(msg.find("PERMX does not have an original value in 8/16 "
                                 "active cells of the input box (2-3, 4-5, 4-7)") != std::string::npos,
                        "Message was: " << msg);
    BOOST_CHECK_MESSAGE(msg.find("ADD cannot be applied") != std::string::npos,
                        "Message was: " << msg);
}

BOOST_AUTO_TEST_CASE(UNDEFINED_OPERATE_SOURCE_REPORTS_BOX)
{
    const auto msg = undefinedOperationMessage(partiallyDefinedDeck(R"(PORO
 1000*0.2 /
OPERATE
 PORO 1 10 1 10 1 10 MULTA PERMX 2 3 /
/
)"));

    BOOST_CHECK_MESSAGE(msg.find("Source array PERMX does not have an original value in 500/1000 "
                                 "active cells of the input box (1-10, 1-10, 1-10)") != std::string::npos,
                        "Message was: " << msg);
    BOOST_CHECK_MESSAGE(msg.find("OPERATE MULTA cannot be applied") != std::string::npos,
                        "Message was: " << msg);
}

BOOST_AUTO_TEST_CASE(UNDEFINED_OPERATER_SOURCE_REPORTS_REGION)
{
    const auto msg = undefinedOperationMessage(partiallyDefinedDeck(R"(PORO
 1000*0.2 /
OPERNUM
 1000*1 /
OPERATER
 PORO 1 MULTA PERMX 2 3 /
/
)"));

    BOOST_CHECK_MESSAGE(msg.find("Source array PERMX does not have an original value in 500/1000 "
                                 "active cells of region 1 of region set OPERNUM") != std::string::npos,
                        "Message was: " << msg);
    BOOST_CHECK_MESSAGE(msg.find("OPERATER MULTA cannot be applied") != std::string::npos,
                        "Message was: " << msg);
}

BOOST_AUTO_TEST_CASE(INVALID_COPY_PARTIALLY_DEFINED)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
TABDIMS
/
DIMENS
 10 10 10 /
PROPS
SGFN
 0.0 0.0 0.0
 0.8 1.0 0.0
/
SWFN
 0.2 0.0 0.0
 1.0 1.0 0.0
/
SOF3
 0.0 0.0 0.0
 0.8 1.0 1.0
/
EQUALS
 'SGL' 0.0 2* 2* 1 5 /
/
COPY
  SGL SWL 2* 2* 4 7 /
/
)");

    // Note: 'grid' must be mutable.
    auto grid = EclipseGrid { 10, 10, 10 };

    BOOST_CHECK_THROW(FieldPropsManager(deck, Phases{true, true, true}, grid, TableManager{deck}),
                      OpmInputError);
}

BOOST_AUTO_TEST_CASE(INVALID_ADD)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
TABDIMS
/
DIMENS
 10 10 10 /
PROPS
SGFN
 0.0 0.0 0.0
 0.8 1.0 0.0
/
SWFN
 0.2 0.0 0.0
 1.0 1.0 0.0
/
SOF3
 0.0 0.0 0.0
 0.8 1.0 1.0
/
ADD
  SGU 0.123 /
/
)");

    // Note: 'grid' must be mutable.
    auto grid = EclipseGrid { 10, 10, 10 };

    BOOST_CHECK_THROW(FieldPropsManager(deck, Phases{true, true, true}, grid, TableManager{deck}),
                      OpmInputError);
}

namespace {

// Message of the input error raised by an operation that follows ZMF in the
// SOLUTION section of a three-component deck, or an empty string if none is.
std::string compositionOperationMessage(const std::string& operation)
{
    const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
DIMENS
 4 1 1 /
COMPS
 3 /
GRID
DX
 4*10 /
DY
 4*10 /
DZ
 4*1 /
TOPS
 4*2000 /
PORO
 4*0.2 /
OPERNUM
 4*1 /
SOLUTION
PRESSURE
 4*100 /
ZMF
 4*0.1 4*0.3 4*0.6 /
)" + operation);

    // Note: 'grid' must be mutable.
    auto grid = Opm::EclipseGrid { deck };
    const auto runspec = Opm::Runspec { deck };

    try {
        Opm::FieldPropsManager(deck, runspec.phases(), grid,
                               Opm::TableManager{}, runspec.numComps());
    }
    catch (const Opm::OpmInputError& e) {
        return e.what();
    }

    return {};
}

void checkCompositionOperationRejected(const std::string& array,
                                       const std::string& operation)
{
    const auto msg = compositionOperationMessage(operation);

    BOOST_CHECK_MESSAGE(msg.find("Array " + array + " holds one value per "
                                 "component in each cell") != std::string::npos,
                        "Operation:\n" << operation << "Message was: " << msg);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(INVALID_COMPOSITION_SCALAR_OPERATION)
{
    checkCompositionOperationRejected("ZMF", R"(EQUALS
 ZMF 0.5 /
/
)");

    checkCompositionOperationRejected("ZMF", R"(MULTIPLY
 ZMF 2 /
/
)");

    // YMF has no values yet.
    checkCompositionOperationRejected("YMF", R"(EQUALS
 YMF 0.5 /
/
)");
}

BOOST_AUTO_TEST_CASE(INVALID_COMPOSITION_COPY)
{
    checkCompositionOperationRejected("ZMF", R"(COPY
 ZMF PRESSURE /
/
)");

    checkCompositionOperationRejected("ZMF", R"(COPY
 PRESSURE ZMF /
/
)");
}

BOOST_AUTO_TEST_CASE(INVALID_COMPOSITION_OPERATE)
{
    checkCompositionOperationRejected("ZMF", R"(OPERATE
 ZMF 1 4 1 1 1 1 MULTA PRESSURE 0.001 0 /
/
)");

    checkCompositionOperationRejected("ZMF", R"(OPERATE
 PRESSURE 1 4 1 1 1 1 MULTA ZMF 100 0 /
/
)");
}

BOOST_AUTO_TEST_CASE(INVALID_COMPOSITION_REGION_OPERATION)
{
    checkCompositionOperationRejected("ZMF", R"(EQUALREG
 ZMF 0.5 1 O /
/
)");

    checkCompositionOperationRejected("ZMF", R"(COPYREG
 ZMF PRESSURE 1 O /
/
)");

    checkCompositionOperationRejected("ZMF", R"(OPERATER
 ZMF 1 MULTA PRESSURE 0.001 0 /
/
)");

    checkCompositionOperationRejected("ZMF", R"(OPERATER
 PRESSURE 1 MULTA ZMF 100 0 /
/
)");
}

BOOST_AUTO_TEST_CASE(Multiply_Defaulted_MultX)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER
TABDIMS
/
DIMENS
 3 3 3 /
GRID
MULTIPLY
 'MULTX' 0.123 1 3 1 1 2 2 /
 'MULTX' 0.234 1 3 2 2 2 2 /
 'MULTX' 0.345 1 3 3 3 2 2 /
/
)");

    // Note: 'grid' must be mutable in FieldPropsManager constructor.
    auto grid = EclipseGrid { 3, 3, 3 };

    const auto fpMgr = FieldPropsManager {
        deck, Phases{true, true, true}, grid, TableManager{deck}
    };

    const auto& multX = fpMgr.get_double("MULTX");

    const auto expect = std::vector {
        1.0, 1.0, 1.0,
        1.0, 1.0, 1.0,
        1.0, 1.0, 1.0,

        0.123, 0.123, 0.123,
        0.234, 0.234, 0.234,
        0.345, 0.345, 0.345,

        1.0, 1.0, 1.0,
        1.0, 1.0, 1.0,
        1.0, 1.0, 1.0,
    };

    BOOST_CHECK_EQUAL_COLLECTIONS(multX .begin(), multX .end(),
                                  expect.begin(), expect.end());
}

BOOST_AUTO_TEST_CASE(GRID_RESET) {
    std::string deck_string = R"(
REGIONS

SATNUM
0 1 2 3 4 5 6 7 8
/
)";
    std::vector<int> actnum1 = {1,1,1,0,0,0,1,1,1};
    EclipseGrid grid(3,1,3); grid.resetACTNUM(actnum1);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& s1 = fpm.get_int("SATNUM");
    BOOST_CHECK_EQUAL(s1.size(), decltype(s1.size()){6});
    BOOST_CHECK_EQUAL(s1[0], 0);
    BOOST_CHECK_EQUAL(s1[1], 1);
    BOOST_CHECK_EQUAL(s1[2], 2);
    BOOST_CHECK_EQUAL(s1[3], 6);
    BOOST_CHECK_EQUAL(s1[4], 7);
    BOOST_CHECK_EQUAL(s1[5], 8);
    BOOST_CHECK_EQUAL(fpm.active_size(), decltype(fpm.active_size()){6});

    std::vector<int> actnum2 = {1,0,1,0,0,0,1,0,1};
    fpm.reset_actnum(actnum2);

    BOOST_CHECK_EQUAL(s1.size(), decltype(s1.size()){4});
    BOOST_CHECK_EQUAL(s1[0], 0);
    BOOST_CHECK_EQUAL(s1[1], 2);
    BOOST_CHECK_EQUAL(s1[2], 6);
    BOOST_CHECK_EQUAL(s1[3], 8);
    BOOST_CHECK_EQUAL(fpm.active_size(), decltype(fpm.active_size()){4});

    BOOST_CHECK_THROW(fpm.reset_actnum(actnum1), std::logic_error);
}

BOOST_AUTO_TEST_CASE(ADDREG) {
    std::string deck_string = R"(
GRID

PORO
   6*0.1 /

MULTNUM
 2 2 2 1 1 1 /

ADDREG
  PORO 1.0 1 M /
/

)";
    std::vector<int> actnum1 = {1,1,0,0,1,1};
    EclipseGrid grid(3,2,1); grid.resetACTNUM(actnum1);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& poro = fpm.get_double("PORO");
    BOOST_CHECK_EQUAL(poro.size(), decltype(poro.size()){4});
    BOOST_CHECK_EQUAL(poro[0], 0.10);
    BOOST_CHECK_EQUAL(poro[3], 1.10);
}



BOOST_AUTO_TEST_CASE(ASSIGN) {
    Fieldprops::FieldData<int> data({}, 100, 0);
    std::vector<int> wrong_size(50);

    BOOST_CHECK_THROW( data.default_assign( wrong_size ), std::invalid_argument );

    std::vector<int> ext_data(100);
    std::iota(ext_data.begin(), ext_data.end(), 0);
    data.default_assign( ext_data );

    BOOST_CHECK(data.valid());
    BOOST_CHECK(data.data == ext_data);
}

BOOST_AUTO_TEST_CASE(Defaulted1) {
    std::string deck_string = R"(
GRID

BOX
  1 10 1 10 1 1 /

NTG
  100*2 /

)";

    EclipseGrid grid(EclipseGrid(10,10, 2));
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& ntg = fpm.get_double("NTG");
    const auto& defaulted = fpm.defaulted<double>("NTG");

    for (std::size_t g=0; g < 100; g++) {
        BOOST_CHECK_EQUAL(ntg[g], 2);
        BOOST_CHECK_EQUAL(defaulted[g], false);

        BOOST_CHECK_EQUAL(ntg[g + 100], 1);
        BOOST_CHECK_EQUAL(defaulted[g + 100], true);
    }
}

BOOST_AUTO_TEST_CASE(Defaulted2) {
    std::string deck_string = R"(
GRID

BOX
  1 10 1 10 1 1 /

NTG
  100*2 /

)";

    std::vector<int> actnum(150, 1);
    {
        for (std::size_t i = 0; i < 50; i++)
            actnum.push_back(0);
    }
    EclipseGrid grid(EclipseGrid(10,10, 2), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& ntg = fpm.get_global_double("NTG");

    for (std::size_t g=0; g < 100; g++) {
        BOOST_CHECK_EQUAL(ntg[g], 2);
        BOOST_CHECK_EQUAL(ntg[g + 100], 1);
    }
}

BOOST_AUTO_TEST_CASE(PORV) {
    std::string deck_string = R"(
GRID

PORO
  500*0.10 /

BOX
  1 10 1 10 2 2 /

NTG
  100*2 /

ENDBOX

MULTNUM
  500*1 /

BOX
   1 10 1 10 5 5 /

MULTNUM
  100*2 /

ENDBOX

EDIT

BOX
  1 10 1 10 4 4 /

MULTPV
  100*4 /


ENDBOX

BOX
  1 10 1 10 3 3 /

PORV
  100*3 /

ENDBOX


MULTREGP
  2 8 F /  -- This should be ignored
/

MULTREGP
  2 5 M /
/

ENDBOX

)";

    EclipseGrid grid(10,10, 5);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& poro = fpm.get_double("PORO");
    const auto& ntg = fpm.get_double("NTG");
    const auto& multpv = fpm.get_double("MULTPV");
    const auto& porv = fpm.porv();

    // All cells should be active for this grid
    BOOST_CHECK_EQUAL(porv.size(), grid.getNumActive());
    BOOST_CHECK_EQUAL(porv.size(), grid.getCartesianSize());

    // k = 0: poro * V
    for (std::size_t g = 0; g < 100; g++) {
        BOOST_CHECK_CLOSE(porv[g], grid.getCellVolume(g) * poro[g], 1e-13);
        BOOST_CHECK_EQUAL(porv[g], 0.10);
        BOOST_CHECK_EQUAL(poro[g], 0.10);
        BOOST_CHECK_EQUAL(ntg[g], 1.0);
        BOOST_CHECK_EQUAL(multpv[g], 1.0);
    }

    // k = 1: poro * NTG * V
    for (std::size_t g = 100; g < 200; g++) {
        BOOST_CHECK_CLOSE(porv[g], grid.getCellVolume(g) * poro[g] * ntg[g], 1e-13);
        BOOST_CHECK_EQUAL(porv[g], 0.20);
        BOOST_CHECK_EQUAL(poro[g], 0.10);
        BOOST_CHECK_EQUAL(ntg[g], 2.0);
        BOOST_CHECK_EQUAL(multpv[g], 1.0);
    }

    // k = 2: PORV - explicitly set
    for (std::size_t g = 200; g < 300; g++) {
        BOOST_CHECK_EQUAL(poro[g], 0.10);
        BOOST_CHECK_EQUAL(ntg[g], 1.0);
        BOOST_CHECK_EQUAL(multpv[g], 1.0);
        BOOST_CHECK_EQUAL(porv[g], 3.0);
    }

    // k = 3: poro * V * multpv
    for (std::size_t g = 300; g < 400; g++) {
        BOOST_CHECK_CLOSE(porv[g], multpv[g] * grid.getCellVolume(g) * poro[g] * ntg[g], 1e-13);
        BOOST_CHECK_EQUAL(porv[g], 0.40);
        BOOST_CHECK_EQUAL(poro[g], 0.10);
        BOOST_CHECK_EQUAL(ntg[g], 1.0);
        BOOST_CHECK_EQUAL(multpv[g], 4.0);
    }

    // k = 4: poro * V * MULTREGP
    for (std::size_t g = 400; g < 500; g++) {
        BOOST_CHECK_CLOSE(porv[g], grid.getCellVolume(g) * poro[g] * 5.0, 1e-13);
        BOOST_CHECK_EQUAL(porv[g], 0.50);
        BOOST_CHECK_EQUAL(poro[g], 0.10);
    }

    std::vector<int> actnum(500, 1);
    actnum[0] = 0;
    grid.resetACTNUM(actnum);

    fpm.reset_actnum(actnum);
    auto porv_global = fpm.porv(true);
    auto porv_active = fpm.porv(false);
    BOOST_CHECK_EQUAL( porv_active.size(), grid.getNumActive());
    BOOST_CHECK_EQUAL( porv_global.size(), grid.getCartesianSize());
    BOOST_CHECK_EQUAL( porv_global[0], 0);
    for (std::size_t g = 1; g < grid.getCartesianSize(); g++) {
        BOOST_CHECK_EQUAL(porv_active[g - 1], porv_global[g]);
        BOOST_CHECK_EQUAL(porv_global[g], porv[g]);
    }
}


BOOST_AUTO_TEST_CASE(LATE_GET_SATFUNC) {
    const char* deckString =
        "RUNSPEC\n"
        "\n"
        "OIL\n"
        "GAS\n"
        "WATER\n"
        "TABDIMS\n"
        "3 /\n"
        "\n"
        "METRIC\n"
        "\n"
        "DIMENS\n"
        "3 3 3 /\n"
        "\n"
        "GRID\n"
        "\n"
        "PERMX\n"
        " 27*1000 /\n"
        "MAXVALUE\n"
        "  PERMX 100 4* 1  1/\n"
        "/\n"
        "MINVALUE\n"
        "  PERMX 10000 4* 3  3/\n"
        "/\n"
        "ACTNUM\n"
        " 0 8*1 0 8*1 0 8*1 /\n"
        "DXV\n"
        "1 1 1 /\n"
        "\n"
        "DYV\n"
        "1 1 1 /\n"
        "\n"
        "DZV\n"
        "1 1 1 /\n"
        "\n"
        "BOX\n"
        "1 3 1 3 1 1 /\n"
        "TOPS\n"
        "9*100 /\n"
        "ENDBOX\n"
        "\n"
        "PORO \n"
        "  27*0.15 /\n"
        "PROPS\n"
        "\n"
        "SWOF\n"
        // table 1
        // S_w    k_r,w    k_r,o    p_c,ow
        "  0.1    0        1.0      2.0\n"
        "  0.15   0        0.9      1.0\n"
        "  0.2    0.01     0.5      0.5\n"
        "  0.93   0.91     0.0      0.0\n"
        "/\n"
        // table 2
        // S_w    k_r,w    k_r,o    p_c,ow
        "  0.00   0        1.0      2.0\n"
        "  0.05   0.01     1.0      2.0\n"
        "  0.10   0.02     0.9      1.0\n"
        "  0.15   0.03     0.5      0.5\n"
        "  0.852  1.00     0.0      0.0\n"
        "/\n"
        // table 3
        // S_w    k_r,w    k_r,o    p_c,ow
        "  0.00   0.00     0.9      2.0\n"
        "  0.05   0.02     0.8      1.0\n"
        "  0.10   0.03     0.5      0.5\n"
        "  0.801  1.00     0.0      0.0\n"
        "/\n"
        "\n"
        "SGOF\n"
        // table 1
        // S_g    k_r,g    k_r,o    p_c,og
        "  0.00   0.00     0.9      2.0\n"
        "  0.05   0.02     0.8      1.0\n"
        "  0.10   0.03     0.5      0.5\n"
        "  0.80   1.00     0.0      0.0\n"
        "/\n"
        // table 2
        // S_g    k_r,g    k_r,o    p_c,og
        "  0.05   0.00     1.0      2\n"
        "  0.10   0.02     0.9      1\n"
        "  0.15   0.03     0.5      0.5\n"
        "  0.85   1.00     0.0      0\n"
        "/\n"
        // table 3
        // S_g    k_r,g    k_r,o    p_c,og
        "  0.1    0        1.0      2\n"
        "  0.15   0        0.9      1\n"
        "  0.2    0.01     0.5      0.5\n"
        "  0.9    0.91     0.0      0\n"
        "/\n"
        "\n"
        "REGIONS\n"
        "\n"
        "SATNUM\n"
        "9*1 9*2 9*3 /\n"
        "\n"
        "IMBNUM\n"
        "9*3 9*2 9*1 /\n"
        "\n"
        "SOLUTION\n"
        "\n"
        "SCHEDULE\n";

    Opm::Parser parser;

    auto deck = parser.parseString(deckString);
    Opm::TableManager tm(deck);
    Opm::EclipseGrid eg(deck);
    Opm::FieldPropsManager fp(deck, Phases{true, true, true}, eg, tm);

    const auto& fp_swu = fp.get_global_double("SWU");
    BOOST_CHECK_EQUAL(fp_swu[1 + 0 * 3*3], 0.93);
    BOOST_CHECK_EQUAL(fp_swu[1 + 1 * 3*3], 0.852);
    BOOST_CHECK_EQUAL(fp_swu[1 + 2 * 3*3], 0.801);

    const auto& fp_sgu = fp.get_global_double("ISGU");
    BOOST_CHECK_EQUAL(fp_sgu[1 + 0 * 3*3], 0.9);
    BOOST_CHECK_EQUAL(fp_sgu[1 + 1 * 3*3], 0.85);
    BOOST_CHECK_EQUAL(fp_sgu[1 + 2 * 3*3], 0.80);

}

BOOST_AUTO_TEST_CASE(GET_TEMP) {
    std::string deck_string = R"(
GRID

PORO
   200*0.15 /

)";

    EclipseGrid grid(10,10, 2);
    Deck deck = Parser{}.parseString(deck_string);
    std::vector<int> actnum(200, 1); actnum[0] = 0;
    grid.resetACTNUM(actnum);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());

    BOOST_CHECK(!fpm.has_double("NTG"));
    const auto& ntg = fpm.get_copy<double>("NTG");
    BOOST_CHECK(!fpm.has_double("NTG"));
    BOOST_CHECK(ntg.size() == grid.getNumActive());


    BOOST_CHECK(fpm.has_double("PORO"));
    const auto& poro1 = fpm.get_copy<double>("PORO");
    BOOST_CHECK(fpm.has_double("PORO"));
    const auto& poro2 = fpm.get_copy<double>("PORO");
    BOOST_CHECK(fpm.has_double("PORO"));
    BOOST_CHECK( poro1 == poro2 );
    BOOST_CHECK( &poro1 != &poro2 );
    BOOST_CHECK( poro1.size() == grid.getNumActive());

    BOOST_CHECK(!fpm.has_int("SATNUM"));
    const auto& satnum = fpm.get_copy<int>("SATNUM", true);
    BOOST_CHECK(!fpm.has_int("SATNUM"));
    BOOST_CHECK(satnum.size() == grid.getCartesianSize());

    //The PERMY keyword can not be default initialized
    BOOST_CHECK_THROW(fpm.get_copy<double>("PERMY"), std::out_of_range);
}

BOOST_AUTO_TEST_CASE(GET_TEMPI) {
    std::string deck_string = R"(
RUNSPEC

EQLDIMS
/
PROPS

RTEMPVD
   0.5 0
   1.5 100 /


)";

    EclipseGrid grid(1,1, 2);
    Deck deck = Parser{}.parseString(deck_string);
    Opm::TableManager tm(deck);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, tm);

    const auto& tempi = fpm.get_double("TEMPI");
    double celcius_offset = 273.15;
    BOOST_CHECK_CLOSE( tempi[0], 0 + celcius_offset , 1e-6);
    BOOST_CHECK_CLOSE( tempi[1], 100 + celcius_offset , 1e-6);
}

BOOST_AUTO_TEST_CASE(GET_SOIL) {
    const std::string deck_string = R"(
RUNSPEC

SOLUTION

SOIL
  0.8 0.25 /
)";

    EclipseGrid grid(1, 1, 2);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());

    BOOST_CHECK(fpm.has_double("SOIL"));
    const auto& soil = fpm.get_double("SOIL");
    BOOST_REQUIRE_EQUAL(soil.size(), 2U);
    BOOST_CHECK_CLOSE(soil[0], 0.8, 1e-8);
    BOOST_CHECK_CLOSE(soil[1], 0.25, 1e-8);
}

BOOST_AUTO_TEST_CASE(GridAndEdit) {
    const std::string deck_string = R"(
RUNSPEC

GRID
MULTZ
  125*2 /
MULTX
  125*2 /
MULTX
  125*2 /
PORO
  125*0.15 /
EDIT
MULTZ
  125*2 /
)";

    Opm::Parser parser;
    Opm::Deck deck = parser.parseString(deck_string);
    Opm::EclipseGrid grid(5,5,5);
    Opm::TableManager tm(deck);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, tm);

    const auto& multz = fpm.get_double("MULTZ");
    const auto& multx = fpm.get_double("MULTX");
    BOOST_CHECK_EQUAL( multz[0], 4 );
    BOOST_CHECK_EQUAL( multx[0], 2 );
}

BOOST_AUTO_TEST_CASE(OPERATE) {
    std::string deck_string = R"(
GRID

PORO
   6*1.0 /

OPERATE
    PORO   1  3   1  1   1   1  'MAXLIM'   PORO 0.50 /
    PORO   1  3   2  2   1   1  'MAXLIM'   PORO 0.25 /
/


PERMX
   6*1/

PERMY
   6*1000/

MULTZ
   6*1.0/

OPERATE
    PERMX   1  3   1  1   1   1  'MINLIM'   PERMX 2 /
    PERMX   1  3   2  2   1   1  'MINLIM'   PERMX 4 /
    PERMY   1  3   1  1   1   1  'MAXLIM'   PERMY 100 /
    PERMY   1  3   2  2   1   1  'MAXLIM'   PERMY 200 /
    PERMZ   1  3   1  1   1   1  'MULTA'    PERMY 2 1000 /
    PERMZ   1  3   2  2   1   1  'MULTA'    PERMX 3  300 /
    MULTZ 1  3   1  1   1   1  'MAXLIM'   MULTZ 0.50 /
    MULTZ 1  3   2  2   1   1  'MAXLIM'   MULTZ 0.75 /
/




)";

    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    auto to_si = [&unit_system](double raw_value) { return unit_system.to_si(UnitSystem::measure::permeability, raw_value); };
    EclipseGrid grid(3,2,1);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& poro = fpm.get_double("PORO");
    BOOST_CHECK_EQUAL(poro[0], 0.50);
    BOOST_CHECK_EQUAL(poro[3], 0.25);

    const auto& permx = fpm.get_double("PERMX");
    BOOST_CHECK_EQUAL(permx[0], to_si(2));
    BOOST_CHECK_EQUAL(permx[3], to_si(4));

    const auto& permy = fpm.get_double("PERMY");
    BOOST_CHECK_EQUAL(permy[0], to_si(100));
    BOOST_CHECK_EQUAL(permy[3], to_si(200));

    const auto& permz = fpm.get_double("PERMZ");
    for (std::size_t i = 0; i < 3; i++) {
        BOOST_CHECK_CLOSE(permz[i]  , 2*permy[i]   + to_si(1000), 1e-13);
        BOOST_CHECK_CLOSE(permz[i+3], 3*permx[i+3] + to_si(300), 1e-13);
    }

    const auto& multz = fpm.get_double("MULTZ");
    BOOST_CHECK_EQUAL(multz[0], 0.5);
    BOOST_CHECK_EQUAL(multz[3], 0.75);
}

BOOST_AUTO_TEST_CASE(OPERATE_With_Work_Arrays)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
DIMENS
1 5 1 /
GRID
DXV
100 /
DYV
5*100 /
DZV
10 /
DEPTHZ
12*2000 /
EQUALS
  PORO 0.1 /
/
OPERATE
  WORK1  1 1  3 3  1 1    INV         PORO  /       -- WORK1 = 1 / PORO
  WORK2  1 1  3 3  1 1    MAXLIM      WORK1 6.78 /  -- WORK2 = MIN(WORK1, 6.78)
  WORK2  1 1  3 3  1 1    MULTIPLY    PORO  /       -- WORK2 = PORO * WORK2
  PORO   1 1  2 4  1 1    MINLIM      WORK2 0.12 /  -- PORO  = MAX(WORK2, 0.12)
/
PROPS
EQUALS
  SWL  0.123 /
/
OPERATE
  SWCR  6*           MULTA     SWL     1.0   0.001 /  SWCR  = SWL + 0.001
  SGU   6*           MULTA     SWL    -1.0   1.0   /  SGU   = 1 - SWL
--
  WORK1 6*           MULTA     SGU     2.33  1.0   /  WORK1 = 2.33*SGU + 1
  SGCR  6*           INV       WORK1 /                SGCR  = 1 / WORK1 (= 1 / (2.33*SGU + 1))
  SGCR  2*  2 4  2*  MULTIPLY  SGU /                  SGCR  = SGU * SGCR
--
  WORK2 2*  3 3  2*  MULTA     SWL    -1.0   1.0 /    WORK2 = 1 - SWL
  WORK2 2*  2 4  2*  ADDX      WORK2  -0.002 /        WORK2 = WORK2 - 0.002 (= 1 - SWL - 0.002)
  SOWCR 6*           MAXLIM    WORK2   0.249 /        SOWCR = MIN(WORK2, 0.249)
--
  WORK3 2*  2 4  2*  MULTA     SWL    -1.0   1.0 /    WORK3 = 1 - SWL
  WORK3 2*  2 4  2*  POLY      SGCR   -1.0   1.0 /    WORK3 = WORK3 - SGCR (= 1 - SWL - SGCR)
  WORK3 2*  2 2  2*  ADDX      WORK3  -0.1   /        WORK3 = WORK3 - 0.1   (= 1 - SWL - SGCR - 0.1)
  WORK3 2*  3 3  2*  ADDX      WORK3  -0.002 /        WORK3 = WORK3 - 0.002 (= 1 - SWL - SGCR - 0.002)
  WORK3 2*  4 4  2*  ADDX      WORK3  -0.1   /        WORK3 = WORK3 - 0.1   (= 1 - SWL - SGCR - 0.1)
  SOGCR 2*  1 5  2*  MAXLIM    WORK3   0.55  /        SOGCR = MIN(WORK3, 0.55)
/
END
)");

    const auto es = EclipseState { deck };

    {
        const auto& poro = es.fieldProps().get_double("PORO");

        const auto expect = std::array {
            0.1, 0.12, 0.678, 0.12, 0.1,
        };

        BOOST_REQUIRE_EQUAL(poro.size(), expect.size());

        for (auto i = 0*poro.size(); i != poro.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("PORO[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(poro[i], expect[i], 1.0e-8);
        }
    }

    {
        const auto& sgcr = es.fieldProps().get_double("SGCR");

        const auto expect = std::array {
            // K = 1
            0.3285787981244722,  // J = 1
            0.28816360595516216, // J = 2
            0.28816360595516216, // J = 3
            0.28816360595516216, // J = 4
            0.3285787981244722,  // J = 5
        };

        BOOST_REQUIRE_EQUAL(sgcr.size(), expect.size());

        for (auto i = 0*sgcr.size(); i != sgcr.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("SGCR[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(sgcr[i], expect[i], 1.0e-8);
        }
    }

    {
        const auto& sowcr = es.fieldProps().get_double("SOWCR");

        const auto expect = std::array {
            0.0,  -0.002,  0.249,  -0.002,  0.0,
        };

        BOOST_REQUIRE_EQUAL(sowcr.size(), expect.size());

        for (auto i = 0*sowcr.size(); i != sowcr.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("SOWCR[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(sowcr[i], expect[i], 1.0e-8);
        }
    }

    {
        const auto& sogcr = es.fieldProps().get_double("SOGCR");

        const auto expect = std::array {
            0.0,
            0.4888363940448378,
            0.55,
            0.4888363940448378,
            0.0,
        };

        BOOST_REQUIRE_EQUAL(sogcr.size(), expect.size());

        for (auto i = 0*sogcr.size(); i != sogcr.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("SOGCR[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(sogcr[i], expect[i], 1.0e-8);
        }
    }
}

BOOST_AUTO_TEST_CASE(OPERATE_R_With_Work_Arrays)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
DIMENS
1 5 1 /
REGDIMS
 6* 2 /
GRID
DXV
100 /
DYV
5*100 /
DZV
10 /
DEPTHZ
12*2000 /
OPERNUM
  1 1 2 2 1 /
EQUALS
  PORO 0.1 /
/
OPERATER
  WORK1  1    INV         PORO  /       -- WORK1 = 1 / PORO
  WORK2  1    MAXLIM      WORK1 6.78 /  -- WORK2 = MIN(WORK1, 6.78)
  WORK2  1    MULTIPLY    PORO  /       -- WORK2 = PORO * WORK2
  PORO   1    MINLIM      WORK2 0.12 /  -- PORO  = MAX(WORK2, 0.12)
  PORO   2    MINLIM      WORK2 0.02 /  -- PORO  = MAX(WORK2, 0.02)
/
PROPS
EQUALREG
  SWL  0.123 1 O /
  SWL  0.234 2 O /
  SGU  0.877 1 O / -- = 1 - SWL
  SGU  0.766 2 O / -- = 1 - SWL
/
OPERATER
  WORK1  1  MULTA      SGU    2.33 1.0 / -- WORK1 = 1 + 2.33*SGU
  SGCR   1  INV        WORK1  2*       / -- SGCR  = 1/WORK1
  SGCR   1  MULTIPLY   SGU    2*       / -- SGCR = SGCR*SGU

  WORK2  2  MULTA      SGU    2.33 1.0 / -- WORK1 = 1 + 2.33*SGU
  SGCR   2  INV        WORK2  2*       / -- SGCR  = 1/WORK2
  SGCR   2  MULTIPLY   SGU    2*       / -- SGCR = SGCR*SGU

-- WORK3 = 1.0 - SWL - 0.002
-- SOWCR = min(0.249, WORK3)

  WORK3  1  MULTA     SWL     -1.0  1.0 /
  WORK3  1  ADDX      WORK3   -0.002 /
  SOWCR  1  MAXLIM    WORK3   0.249  /

-- WORK4 = 1.0 - SWL - 0.002
-- SOWCR = min(0.82, WORK4)

  WORK4  2  MULTA     SWL     -1.0  1.0 /
  WORK4  2  ADDX      WORK4   -0.002 /
  SOWCR  2  MAXLIM    WORK4   0.82  /

-- WORK5 = 1.0 - SWL - SGCR - 0.002
-- SOGCR = min(0.72, WORK5)

  WORK5  1  MULTA     SWL     -1.0  1.0 /
  WORK5  1  POLY      SGCR   -1.0  1.0   /
  WORK5  1  ADDX      WORK5   -0.002 /
  SOGCR  1  MAXLIM    WORK5   0.72  /

-- WORK6 = 1.0 - SWL - SGCR - 0.002
-- SOGCR = min(0.030, WORK6)

  WORK6  2  MULTA     SWL     -1.0  1.0 /
  WORK6  2  POLY      SGCR   -1.0  1.0   /
  WORK6  2  ADDX      WORK6   -0.002 /
  SOGCR  2  MAXLIM    WORK6   0.03  /
/
END
)");

    const auto es = EclipseState { deck };

    {
        const auto& poro = es.fieldProps().get_double("PORO");

        const auto expect = std::array {
            0.678, 0.678, 0.02, 0.02, 0.678,
        };

        BOOST_REQUIRE_EQUAL(poro.size(), expect.size());

        for (auto i = 0*poro.size(); i != poro.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("PORO[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(poro[i], expect[i], 1.0e-8);
        }
    }

    {
        const auto& sgcr = es.fieldProps().get_double("SGCR");

        const auto expect = std::array {
            0.28816360595516216,
            0.28816360595516216,
            0.27506661208425803,
            0.27506661208425803,
            0.28816360595516216,
        };

        BOOST_REQUIRE_EQUAL(sgcr.size(), expect.size());

        for (auto i = 0*sgcr.size(); i != sgcr.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("SGCR[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(sgcr[i], expect[i], 1.0e-8);
        }
    }

    {
        const auto& sowcr = es.fieldProps().get_double("SOWCR");

        const auto expect = std::array {
            0.249, 0.249, 0.764, 0.764, 0.249,
        };

        BOOST_REQUIRE_EQUAL(sowcr.size(), expect.size());

        for (auto i = 0*sowcr.size(); i != sowcr.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("SOWCR[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(sowcr[i], expect[i], 1.0e-8);
        }
    }

    {
        const auto& sogcr = es.fieldProps().get_double("SOGCR");

        const auto expect = std::array {
            0.5868363940448378,
            0.5868363940448378,
            0.03,
            0.03,
            0.5868363940448378,
        };

        BOOST_REQUIRE_EQUAL(sogcr.size(), expect.size());

        for (auto i = 0*sogcr.size(); i != sogcr.size(); ++i) {
            const auto ijk = es.getInputGrid().getIJK(i);

            BOOST_TEST_MESSAGE("SOGCR[" << i << " (= "
                               << (ijk[0] + 1) << ", "
                               << (ijk[1] + 1) << ", "
                               << (ijk[2] + 1) << ")]");

            BOOST_CHECK_CLOSE(sogcr[i], expect[i], 1.0e-8);
        }
    }
}

BOOST_AUTO_TEST_CASE(EPS_Props_Inconsistent) {
    BOOST_CHECK_THROW(const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
10 10 3 /

-- No GAS keyword

PROPS
SGCR    -- Requires 'GAS'
300*0.001 /
)"), Opm::OpmInputError);

    BOOST_CHECK_THROW(const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
10 10 3 /

OIL
GAS
-- No ENDSCALE keyword

PROPS
SOGCR    -- Requires 'ENDSCALE'
300*0.05 /
)"), Opm::OpmInputError);

    BOOST_CHECK_THROW(const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
10 10 3 /

OIL
-- GAS
ENDSCALE
/

PROPS
SOGCR    -- Requires 'GAS'
300*0.05 /
)"), Opm::OpmInputError);

    BOOST_CHECK_THROW(const auto deck = Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
10 10 3 /

-- OIL
GAS
ENDSCALE
/

PROPS
SOGCR    -- Requires 'OIL'
300*0.05 /
)"), Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(SGWFN) {
    std::string deck_string = R"(
RUNSPEC

DIMENS
6 6 3 /

WATER
GAS
CO2STORE

TABDIMS
/

GRID

DXV
  6*100.0 /
DYV
  6*100.0 /
DZV
  3*5.0 /

BOX
  1 6 1 6 1 1 /

TOPS
  36*2000.0 /

ENDBOX

PERMX
  108*100.0 /
PERMY
  108*100.0 /
PERMZ
  108*10.0 /
PORO
  108*0.3 /

PROPS

SGWFN
0.00   0.00     0.9      0.0
0.05   0.02     0.8      5.
0.10   0.03     0.5      10.0
0.80   1.00     0.0      20.0
/
)";
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(deck_string)
    };
    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.0;

    auto rtepPtr = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

    // Water end-points
    {
        const auto swl  = rtepPtr.connate .water;
        const auto swcr = rtepPtr.critical.water;
        const auto swu  = rtepPtr.maximum .water;
        BOOST_CHECK_CLOSE(swl [0], 0.2, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.2, 1.0e-10);
        BOOST_CHECK_CLOSE(swu [0], 1.0, 1.0e-10);
    }

    // Gas end-points
    {
        const auto sgl  = rtepPtr.connate .gas;
        const auto sgcr = rtepPtr.critical.gas;
        const auto sgu  = rtepPtr.maximum .gas;
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgu [0], 0.8, 1.0e-10);
    }
}

namespace {
    std::string satfunc_model_setup()
    {
        return { R"(
RUNSPEC

DIMENS
6 6 3 /

OIL
GAS
DISGAS
WATER
METRIC

TABDIMS
/

GRID

DXV
  6*100.0 /
DYV
  6*100.0 /
DZV
  3*5.0 /

BOX
  1 6 1 6 1 1 /

TOPS
  36*2000.0 /

ENDBOX

PERMX
  108*100.0 /
PERMY
  108*100.0 /
PERMZ
  108*10.0 /
PORO
  108*0.3 /

PROPS

DENSITY
  850.0  1014.1  1.02 /

)" };

    }

    std::string satfunc_family_I()
    {
        // Saturation Region 1 from opm-tests/model1/include/sattab_basemod1.sattab

        return { R"(
SWOF
0.071004 0.000000 1.000000 7.847999
0.091004 0.000001 0.882459 4.365734
0.111004 0.000046 0.775956 2.730007
0.131004 0.000251 0.679729 1.845613
0.151004 0.000739 0.593050 1.319233
0.171004 0.001631 0.515222 0.983255
0.191004 0.003052 0.445580 0.757089
0.211004 0.005126 0.383490 0.598332
0.231004 0.007976 0.328347 0.483059
0.251004 0.011727 0.279578 0.396991
0.271004 0.016503 0.236638 0.331205
0.291004 0.022430 0.199013 0.279911
0.311004 0.029632 0.166213 0.239222
0.331004 0.038234 0.137781 0.206460
0.351004 0.048361 0.113284 0.179731
0.371004 0.060138 0.092316 0.157670
0.391004 0.073691 0.074499 0.139272
0.411004 0.089145 0.059479 0.123784
0.431004 0.106626 0.046927 0.110637
0.451004 0.126260 0.036540 0.099391
0.471004 0.148171 0.028035 0.089704
0.491004 0.172487 0.021156 0.081308
0.511004 0.199332 0.015668 0.073987
0.531004 0.228832 0.011357 0.067570
0.551004 0.261115 0.008030 0.061917
0.571004 0.296305 0.005516 0.056913
0.591004 0.334530 0.003662 0.052467
0.611004 0.375914 0.002333 0.048498
0.631004 0.420585 0.001413 0.044944
0.651004 0.468668 0.000804 0.041749
0.671004 0.520291 0.000422 0.038868
0.691004 0.575579 0.000199 0.036261
0.711004 0.634659 0.000080 0.033897
0.731004 0.697657 0.000026 0.031746
0.751004 0.764701 0.000006 0.029784
0.771004 0.835916 0.000001 0.027991
0.791004 0.911429 0.000000 0.026347
0.800794 0.950000 0.000000 0.025592
0.990000 1* 0.000000 0.015139
1.000000 1.000000 0.000000 0.000000
/

SGOF
0.000000 0.000000 1.000000 0.000000
0.030000 0.000000 0.896942 0.000000
0.060000 0.002411 0.801286 0.000000
0.090000 0.008238 0.712749 0.000000
0.120000 0.016904 0.631047 0.000000
0.150000 0.028151 0.555898 0.000000
0.180000 0.041812 0.487020 0.000000
0.210000 0.057767 0.424134 0.000000
0.240000 0.075921 0.366958 0.000000
0.270000 0.096200 0.315214 0.000000
0.300000 0.118539 0.268622 0.000000
0.330000 0.142884 0.226906 0.000000
0.360000 0.169188 0.189789 0.000000
0.390000 0.197407 0.156994 0.000000
0.420000 0.227505 0.128247 0.000000
0.450000 0.259448 0.103275 0.000000
0.480000 0.293205 0.081803 0.000000
0.510000 0.328748 0.063562 0.000000
0.540000 0.366051 0.048280 0.000000
0.570000 0.405089 0.035689 0.000000
0.600000 0.445840 0.025521 0.000000
0.630000 0.488284 0.017511 0.000000
0.660000 0.532400 0.011396 0.000000
0.690000 0.578171 0.006912 0.000000
0.720000 0.625578 0.003801 0.000000
0.750000 0.674606 0.001807 0.000000
0.780000 0.725239 0.000675 0.000000
0.810000 0.777461 0.000156 0.000000
0.840000 0.831260 0.000009 0.000000
0.858996 0.866135 0.000000 0.000000
0.888996 0.922479 0.000000 0.000000
0.918996 0.980364 0.000000 0.000000
0.928996 1.000000 0.000000 0.000000
/
)" };
    }

    std::string satfunc_family_II()
    {
        // Saturation Region 1 from opm-tests/model1/include/sattab_basemod1.sattab
        // rephrased as Family II.

        return { R"(
SWFN
0.071004 0.000000 7.847999
0.091004 0.000001 4.365734
0.111004 0.000046 2.730007
0.131004 0.000251 1.845613
0.151004 0.000739 1.319233
0.171004 0.001631 0.983255
0.191004 0.003052 0.757089
0.211004 0.005126 0.598332
0.231004 0.007976 0.483059
0.251004 0.011727 0.396991
0.271004 0.016503 0.331205
0.291004 0.022430 0.279911
0.311004 0.029632 0.239222
0.331004 0.038234 0.206460
0.351004 0.048361 0.179731
0.371004 0.060138 0.157670
0.391004 0.073691 0.139272
0.411004 0.089145 0.123784
0.431004 0.106626 0.110637
0.451004 0.126260 0.099391
0.471004 0.148171 0.089704
0.491004 0.172487 0.081308
0.511004 0.199332 0.073987
0.531004 0.228832 0.067570
0.551004 0.261115 0.061917
0.571004 0.296305 0.056913
0.591004 0.334530 0.052467
0.611004 0.375914 0.048498
0.631004 0.420585 0.044944
0.651004 0.468668 0.041749
0.671004 0.520291 0.038868
0.691004 0.575579 0.036261
0.711004 0.634659 0.033897
0.731004 0.697657 0.031746
0.751004 0.764701 0.029784
0.771004 0.835916 0.027991
0.791004 0.911429 0.026347
0.800794 0.950000 0.025592
0.990000 0.997490 0.015139
1.000000 1.000000 0.000000
/

SGFN
0.000000 0.000000 0.000000
0.030000 0.000000 0.000000
0.060000 0.002411 0.000000
0.090000 0.008238 0.000000
0.120000 0.016904 0.000000
0.150000 0.028151 0.000000
0.180000 0.041812 0.000000
0.210000 0.057767 0.000000
0.240000 0.075921 0.000000
0.270000 0.096200 0.000000
0.300000 0.118539 0.000000
0.330000 0.142884 0.000000
0.360000 0.169188 0.000000
0.390000 0.197407 0.000000
0.420000 0.227505 0.000000
0.450000 0.259448 0.000000
0.480000 0.293205 0.000000
0.510000 0.328748 0.000000
0.540000 0.366051 0.000000
0.570000 0.405089 0.000000
0.600000 0.445840 0.000000
0.630000 0.488284 0.000000
0.660000 0.532400 0.000000
0.690000 0.578171 0.000000
0.720000 0.625578 0.000000
0.750000 0.674606 0.000000
0.780000 0.725239 0.000000
0.810000 0.777461 0.000000
0.840000 0.831260 0.000000
0.858996 0.866135 0.000000
0.888996 0.922479 0.000000
0.918996 0.980364 0.000000
0.928996 1.000000 0.000000
/

SOF3
0.000000 0.000000 0.000000
0.010000 0.000000 0.000000
0.040000 0.000000 0.000000
0.070000 0.000000 0.000000
0.088996 0.000000 0.000009
0.118996 0.000000 0.000156
0.148996 0.000000 0.000675
0.178996 0.000000 0.001807
0.199206 0.000000 0.003150
0.208996 0.000000 0.003801
0.228996 0.000001 0.005875
0.238996 0.000004 0.006912
0.248996 0.000006 0.008407
0.268996 0.000026 0.011396
0.288996 0.000080 0.015473
0.298996 0.000140 0.017511
0.308996 0.000199 0.020181
0.328996 0.000422 0.025521
0.348996 0.000804 0.032300
0.358996 0.001109 0.035689
0.368996 0.001413 0.039886
0.388996 0.002333 0.048280
0.408996 0.003662 0.058468
0.418996 0.004589 0.063562
0.428996 0.005516 0.069642
0.448996 0.008030 0.081803
0.468996 0.011357 0.096118
0.478996 0.013513 0.103275
0.488996 0.015668 0.111599
0.508996 0.021156 0.128247
0.528996 0.028035 0.147412
0.538996 0.032288 0.156994
0.548996 0.036540 0.167926
0.568996 0.046927 0.189789
0.588996 0.059479 0.214534
0.598996 0.066989 0.226906
0.608996 0.074499 0.240811
0.628996 0.092316 0.268622
0.648996 0.113284 0.299683
0.658996 0.125533 0.315214
0.668996 0.137781 0.332462
0.688996 0.166213 0.366958
0.708996 0.199013 0.405075
0.718996 0.217826 0.424134
0.728996 0.236638 0.445096
0.748996 0.279578 0.487020
0.768996 0.328347 0.532939
0.778996 0.355919 0.555898
0.788996 0.383490 0.580948
0.808996 0.445580 0.631047
0.828996 0.515222 0.685515
0.838996 0.554136 0.712749
0.848996 0.593050 0.742261
0.868996 0.679729 0.801286
0.888996 0.775956 0.865057
0.898996 0.829208 0.896942
0.908996 0.882459 0.931295
0.928996 1.000000 1.000000
/ )" };
    }

    std::string tolCrit(const double t)
    {
        std::ostringstream os;

        os << "TOLCRIT\n  " << std::scientific << std::setw(11) << t << "\n/\n";

        return os.str();
    }

    std::string end()
    {
        return { R"(
END
)" };
    }
} // namespace Anonymous

BOOST_AUTO_TEST_CASE(RawTableEndPoints_Family_I_TolCrit_Zero) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_I() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.0;

    auto rtepPtr = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

    // Water end-points
    {
        const auto swl  = rtepPtr.connate .water;
        const auto swcr = rtepPtr.critical.water;
        const auto swu  = rtepPtr.maximum .water;
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.071004, 1.0e-10);  // == SWL.  TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = rtepPtr.critical.oil_in_water;
        const auto sogcr = rtepPtr.critical.oil_in_gas;
        BOOST_CHECK_CLOSE(sowcr[0], 1.0 - 0.791004, 1.0e-10);  // TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(sogcr[0], 1.0 - 0.858996 - 0.071004, 1.0e-10);  // Include SWL
    }

    // Gas end-points
    {
        const auto sgl  = rtepPtr.connate .gas;
        const auto sgcr = rtepPtr.critical.gas;
        const auto sgu  = rtepPtr.maximum .gas;
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(RawTableEndPoints_Family_II_TolCrit_Zero) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_II() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.0;

    auto rtepPtr = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

    // Water end-points
    {
        const auto swl  = rtepPtr.connate .water;
        const auto swcr = rtepPtr.critical.water;
        const auto swu  = rtepPtr.maximum .water;
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.071004, 1.0e-10);  // == SWL.  TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = rtepPtr.critical.oil_in_water;
        const auto sogcr = rtepPtr.critical.oil_in_gas;
        BOOST_CHECK_CLOSE(sowcr[0], 1.0 - 0.791004, 1.0e-10);  // TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(sogcr[0], 1.0 - 0.858996 - 0.071004, 1.0e-10);  // Include SWL
    }

    // Gas end-points
    {
        const auto sgl  = rtepPtr.connate .gas;
        const auto sgcr = rtepPtr.critical.gas;
        const auto sgu  = rtepPtr.maximum .gas;
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(RawTableEndPoints_Family_I_TolCrit_Default) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_I() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = es.runspec().saturationFunctionControls()
        .minimumRelpermMobilityThreshold(); // 1.0e-6.

    auto rtepPtr = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

    // Water end-points
    {
        const auto swl  = rtepPtr.connate .water;
        const auto swcr = rtepPtr.critical.water;
        const auto swu  = rtepPtr.maximum .water;
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.091004, 1.0e-10);  // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = rtepPtr.critical.oil_in_water;
        const auto sogcr = rtepPtr.critical.oil_in_gas;
        BOOST_CHECK_CLOSE(sowcr[0], 0.228996, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT
        BOOST_CHECK_CLOSE(sogcr[0], 0.070000, 1.0e-10);  // Max So for which Krog(So) <= TOLCRIT
    }

    // Gas end-points
    {
        const auto sgl  = rtepPtr.connate .gas;
        const auto sgcr = rtepPtr.critical.gas;
        const auto sgu  = rtepPtr.maximum .gas;
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);  // Max Sg for which Krg(Sg) <= TOLCRIT
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(RawTableEndPoints_Family_II_TolCrit_Default) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_II() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = es.runspec().saturationFunctionControls()
        .minimumRelpermMobilityThreshold(); // 1.0e-6.

    auto rtepPtr = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

    // Water end-points
    {
        const auto swl  = rtepPtr.connate .water;
        const auto swcr = rtepPtr.critical.water;
        const auto swu  = rtepPtr.maximum .water;
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.091004, 1.0e-10);  // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = rtepPtr.critical.oil_in_water;
        const auto sogcr = rtepPtr.critical.oil_in_gas;
        BOOST_CHECK_CLOSE(sowcr[0], 0.228996, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT
        BOOST_CHECK_CLOSE(sogcr[0], 0.070000, 1.0e-10);  // Max So for which Krog(So) <= TOLCRIT
    }

    // Gas end-points
    {
        const auto sgl  = rtepPtr.connate .gas;
        const auto sgcr = rtepPtr.critical.gas;
        const auto sgu  = rtepPtr.maximum .gas;
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);  // Max Sg for which Krg(Sg) <= TOLCRIT
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(RawTableEndPoints_Family_I_TolCrit_Large) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_I() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.01;

    auto rtepPtr = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

    // Water end-points
    {
        const auto swl  = rtepPtr.connate .water;
        const auto swcr = rtepPtr.critical.water;
        const auto swu  = rtepPtr.maximum .water;
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.231004, 1.0e-10);  // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = rtepPtr.critical.oil_in_water;
        const auto sogcr = rtepPtr.critical.oil_in_gas;
        BOOST_CHECK_CLOSE(sowcr[0], 0.448996, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT
        BOOST_CHECK_CLOSE(sogcr[0], 0.238996, 1.0e-10);  // Max So for which Krog(So) <= TOLCRIT
    }

    // Gas end-points
    {
        const auto sgl  = rtepPtr.connate .gas;
        const auto sgcr = rtepPtr.critical.gas;
        const auto sgu  = rtepPtr.maximum .gas;
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.09, 1.0e-10);  // Max Sg for which Krg(Sg) <= TOLCRIT
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(RawTableEndPoints_Family_II_TolCrit_Large) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_II() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.01;

    auto rtepPtr = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

    // Water end-points
    {
        const auto swl  = rtepPtr.connate .water;
        const auto swcr = rtepPtr.critical.water;
        const auto swu  = rtepPtr.maximum .water;
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.231004, 1.0e-10);  // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = rtepPtr.critical.oil_in_water;
        const auto sogcr = rtepPtr.critical.oil_in_gas;
        BOOST_CHECK_CLOSE(sowcr[0], 0.448996, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT
        BOOST_CHECK_CLOSE(sogcr[0], 0.248996, 1.0e-10);  // Max So for which Krog(So) <= TOLCRIT
    }

    // Gas end-points
    {
        const auto sgl  = rtepPtr.connate .gas;
        const auto sgcr = rtepPtr.critical.gas;
        const auto sgu  = rtepPtr.maximum .gas;
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.09, 1.0e-10);  // Max Sg for which Krg(Sg) <= TOLCRIT
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);
    }
}

// SOGCR must be exactly zero when Krog vanishes at Sg = 1 - Swl, even if
// (1 - Sg) - Swl does not evaluate to zero in floating-point arithmetic.
BOOST_AUTO_TEST_CASE(RawTableEndPoints_Family_I_SOGCR_Zero_Roundoff) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + R"(
SWOF
0.078  0.0  0.236886  15.70
0.745  0.1  0.0        0.07
1.0    1.0  0.0        0.03
/

SGOF
0.0     0.0     0.236886  0.0
0.2549  0.0     0.236885  0.0
0.9149  0.9927  0.0000004 0.0
0.922   1.0     0.0       0.0
/
)" + end())
    };

    const auto& tm = es.getTableManager();
    const auto& ph = es.runspec().phases();

    for (const auto tolcrit : { 0.0, 1.0e-12, 1.0e-7 }) {
        const auto rtep = satfunc::getRawTableEndpoints(tm, ph, tolcrit);

        BOOST_CHECK_EQUAL(rtep.connate.water[0], 0.078);
        BOOST_CHECK_EQUAL(rtep.maximum.gas[0], 0.922);
        BOOST_CHECK_EQUAL(rtep.critical.oil_in_gas[0], 0.0);
    }

    // Krog(Sg = 0.9149) = 4.0e-7 <= TOLCRIT => SOGCR = 1 - 0.9149 - 0.078
    const auto rtep = satfunc::getRawTableEndpoints(tm, ph, 1.0e-6);
    BOOST_CHECK_CLOSE(rtep.critical.oil_in_gas[0], 0.0071, 1.0e-8);
}

// =====================================================================

BOOST_AUTO_TEST_CASE(RawFunctionValues_Family_I_Tolcrit_Zero) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_I() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.0;

    const auto rtepPtr  = satfunc::getRawTableEndpoints(tm, ph, tolcrit);
    const auto rfuncPtr = satfunc::getRawFunctionValues(tm, ph, rtepPtr);

    // Oil values (TOLCRIT = 0.0)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rw [0], 1.0, 1.0e-10);       // Krow(So=1-Swcr-Sgl) = Krow(So=0.928996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rg [0], 0.896942, 1.0e-10);  // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.max[0], 1.0, 1.0e-10);       // Krow(So=Somax) = Krog(So=Somax)

    // Gas values
    BOOST_CHECK_CLOSE(rfuncPtr.krg.r  [0], 0.866135, 1.0e-10); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
    BOOST_CHECK_CLOSE(rfuncPtr.krg.max[0], 1.0     , 1.0e-10); // Krg(Sgmax) = Krg(Sg=0.928996)

    // Water values
    BOOST_CHECK_CLOSE(rfuncPtr.krw.r  [0], 0.911429, 1.0e-10); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.791004)
    BOOST_CHECK_CLOSE(rfuncPtr.krw.max[0], 1.0     , 1.0e-10); // Krw(Swmax) = Krw(Sw=1)
}

BOOST_AUTO_TEST_CASE(RawFunctionValues_Family_II_Tolcrit_Zero) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_II() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.0;

    const auto rtepPtr  = satfunc::getRawTableEndpoints(tm, ph, tolcrit);
    const auto rfuncPtr = satfunc::getRawFunctionValues(tm, ph, rtepPtr);

    // Oil values
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rw [0], 1.0, 1.0e-10);      // Krow(So=1-Swcr-Sgl) = Krow(So=0.928996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rg [0], 0.896942, 1.0e-10); // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.max[0], 1.0, 1.0e-10);      // Krow(So=Somax) = Krog(So=Somax)

    // Gas values
    BOOST_CHECK_CLOSE(rfuncPtr.krg.r  [0], 0.866135, 1.0e-10); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
    BOOST_CHECK_CLOSE(rfuncPtr.krg.max[0], 1.0     , 1.0e-10); // Krg(Sgmax) = Krg(Sg=0.928996)

    // Water values
    BOOST_CHECK_CLOSE(rfuncPtr.krw.r  [0], 0.911429, 1.0e-10); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.791004)
    BOOST_CHECK_CLOSE(rfuncPtr.krw.max[0], 1.0     , 1.0e-10); // Krw(Swmax) = Krw(Sw=1)
}

BOOST_AUTO_TEST_CASE(RawFunctionValues_Family_I_Tolcrit_Default) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_I() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = es.runspec().saturationFunctionControls()
        .minimumRelpermMobilityThreshold(); // 1.0e-6.

    const auto rtepPtr  = satfunc::getRawTableEndpoints(tm, ph, tolcrit);
    const auto rfuncPtr = satfunc::getRawFunctionValues(tm, ph, rtepPtr);

    // Oil values
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rw [0], 0.882459, 1.0e-10); // Krow(So=1-Swcr-Sgl) = Krow(So=0.908996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rg [0], 0.896942, 1.0e-10); // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.max[0], 1.0, 1.0e-10);      // Krow(So=Somax) = Krog(So=Somax)

    // Gas values
    BOOST_CHECK_CLOSE(rfuncPtr.krg.r  [0], 0.866135, 1.0e-10); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
    BOOST_CHECK_CLOSE(rfuncPtr.krg.max[0], 1.0     , 1.0e-10); // Krg(Sgmax) = Krg(Sg=0.928996)

    // Water values
    BOOST_CHECK_CLOSE(rfuncPtr.krw.r  [0], 0.835916, 1.0e-10); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.771004)
    BOOST_CHECK_CLOSE(rfuncPtr.krw.max[0], 1.0     , 1.0e-10); // Krw(Swmax) = Krw(Sw=1)
}

BOOST_AUTO_TEST_CASE(RawFunctionValues_Family_II_Tolcrit_Default) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_II() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = es.runspec().saturationFunctionControls()
        .minimumRelpermMobilityThreshold(); // 1.0e-6.

    const auto rtepPtr  = satfunc::getRawTableEndpoints(tm, ph, tolcrit);
    const auto rfuncPtr = satfunc::getRawFunctionValues(tm, ph, rtepPtr);

    // Oil values
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rw [0], 0.882459, 1.0e-10); // Krow(So=1-Swcr-Sgl) = Krow(So=0.908996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rg [0], 0.896942, 1.0e-10); // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.max[0], 1.0     , 1.0e-10); // Krow(So=Somax) = Krog(So=Somax)

    // Gas values
    BOOST_CHECK_CLOSE(rfuncPtr.krg.r  [0], 0.866135, 1.0e-10); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
    BOOST_CHECK_CLOSE(rfuncPtr.krg.max[0], 1.0     , 1.0e-10); // Krg(Sgmax) = Krg(Sg=0.928996)

    // Water values
    BOOST_CHECK_CLOSE(rfuncPtr.krw.r  [0], 0.835916, 1.0e-10); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.771004)
    BOOST_CHECK_CLOSE(rfuncPtr.krw.max[0], 1.0     , 1.0e-10); // Krw(Swmax) = Krw(Sw=1)
}

BOOST_AUTO_TEST_CASE(RawFunctionValues_Family_I_Tolcrit_Large) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_I() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.01;

    const auto rtepPtr  = satfunc::getRawTableEndpoints(tm, ph, tolcrit);
    const auto rfuncPtr = satfunc::getRawFunctionValues(tm, ph, rtepPtr);

    // Oil values
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rw [0], 0.328347, 1.0e-10); // Krow(So=1-Swcr-Sgl) = Krow(So=0.768996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rg [0], 0.712749, 1.0e-10); // Krog(So=1-Sgcr-Swl) = Krog(So=0.838996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.max[0], 1.0, 1.0e-10);      // Krow(So=Somax) = Krog(So=Somax)

    // Gas values
    BOOST_CHECK_CLOSE(rfuncPtr.krg.r  [0], 0.578171, 1.0e-10); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.690000)
    BOOST_CHECK_CLOSE(rfuncPtr.krg.max[0], 1.0     , 1.0e-10); // Krg(Sgmax) = Krg(Sg=0.928996)

    // Water values
    BOOST_CHECK_CLOSE(rfuncPtr.krw.r  [0], 0.261115, 1.0e-10); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.551004)
    BOOST_CHECK_CLOSE(rfuncPtr.krw.max[0], 1.0     , 1.0e-10); // Krw(Swmax) = Krw(Sw=1)
}

BOOST_AUTO_TEST_CASE(RawFunctionValues_Family_II_Tolcrit_Large) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_II() + end())
    };

    const auto& tm      = es.getTableManager();
    const auto& ph      = es.runspec().phases();
    const auto  tolcrit = 0.01;

    const auto rtepPtr  = satfunc::getRawTableEndpoints(tm, ph, tolcrit);
    const auto rfuncPtr = satfunc::getRawFunctionValues(tm, ph, rtepPtr);

    // Oil values
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rw [0], 0.328347, 1.0e-10); // Krow(So=1-Swcr-Sgl) = Krow(So=0.768996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.rg [0], 0.712749, 1.0e-10); // Krog(So=1-Sgcr-Swl) = Krog(So=0.838996)
    BOOST_CHECK_CLOSE(rfuncPtr.kro.max[0], 1.0, 1.0e-10);      // Krow(So=Somax) = Krog(So=Somax)

    // Gas values
    BOOST_CHECK_CLOSE(rfuncPtr.krg.r  [0], 0.562914, 1.0e-10); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.680000)
    BOOST_CHECK_CLOSE(rfuncPtr.krg.max[0], 1.0     , 1.0e-10); // Krg(Sgmax) = Krg(Sg=0.928996)

    // Water values
    BOOST_CHECK_CLOSE(rfuncPtr.krw.r  [0], 0.261115, 1.0e-10); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.551004)
    BOOST_CHECK_CLOSE(rfuncPtr.krw.max[0], 1.0     , 1.0e-10); // Krw(Swmax) = Krw(Sw=1)
}

// =====================================================================

BOOST_AUTO_TEST_CASE(SatFunc_EndPts_Family_I_TolCrit_Zero) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + tolCrit(0.0) + satfunc_family_I() + end())
    };

    auto fp = es.fieldProps();

    // Water end-points
    {
        const auto swl  = fp.get_double("SWL");
        const auto swcr = fp.get_double("SWCR");
        const auto swu  = fp.get_double("SWU");
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.071004, 1.0e-10);  // == SWL.  TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);

        const auto krwr = fp.get_double("KRWR"); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.791004)
        const auto krw  = fp.get_double("KRW");  // Krw(Swmax) = Krw(Sw=1)
        BOOST_CHECK_CLOSE(krwr[0], 0.911429, 1.0e-10);
        BOOST_CHECK_CLOSE(krw [0], 1.0     , 1.0e-10);

        const auto pcw = fp.get_double("PCW");
        BOOST_CHECK_CLOSE(pcw[0], 7.847999*unit::barsa, 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = fp.get_double("SOWCR");
        const auto sogcr = fp.get_double("SOGCR");
        BOOST_CHECK_CLOSE(sowcr[0], 1.0 - 0.791004, 1.0e-10);  // TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(sogcr[0], 1.0 - 0.858996 - 0.071004, 1.0e-10);  // Include SWL

        const auto krorw = fp.get_double("KRORW");  // Krow(So=1-Swcr-Sgl) = Krow(So=0.928996)
        const auto krorg = fp.get_double("KRORG");  // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
        const auto kro   = fp.get_double("KRO");    // Krow(So=Somax) = Krog(So=Somax)
        BOOST_CHECK_CLOSE(krorw[0], 1.0, 1.0e-10);  // TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(krorg[0], 0.896942, 1.0e-10);
        BOOST_CHECK_CLOSE(kro  [0], 1.0, 1.0e-10);
    }

    // Gas end-points
    {
        const auto sgl  = fp.get_double("SGL");
        const auto sgcr = fp.get_double("SGCR");
        const auto sgu  = fp.get_double("SGU");
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);

        const auto krgr = fp.get_double("KRGR"); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
        const auto krg  = fp.get_double("KRG");  // Krg(Sgmax) = Krg(Sg=0.928996)
        BOOST_CHECK_CLOSE(krgr[0], 0.866135, 1.0e-10);
        BOOST_CHECK_CLOSE(krg [0], 1.0     , 1.0e-10);

        const auto pcg = fp.get_double("PCG");
        BOOST_CHECK_CLOSE(pcg[0], 0.0, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(SatFunc_EndPts_Family_II_TolCrit_Zero) {
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + tolCrit(0.0) + satfunc_family_II() + end())
    };

    auto fp = es.fieldProps();

    // Water end-points
    {
        const auto swl  = fp.get_double("SWL");
        const auto swcr = fp.get_double("SWCR");
        const auto swu  = fp.get_double("SWU");
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.071004, 1.0e-10);  // == SWL.  TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);

        const auto krwr = fp.get_double("KRWR"); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.791004)
        const auto krw  = fp.get_double("KRW");  // Krw(Swmax) = Krw(Sw=1)
        BOOST_CHECK_CLOSE(krwr[0], 0.911429, 1.0e-10);
        BOOST_CHECK_CLOSE(krw [0], 1.0     , 1.0e-10);

        const auto pcw = fp.get_double("PCW");
        BOOST_CHECK_CLOSE(pcw[0], 7.847999*unit::barsa, 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = fp.get_double("SOWCR");
        const auto sogcr = fp.get_double("SOGCR");
        BOOST_CHECK_CLOSE(sowcr[0], 1.0 - 0.791004, 1.0e-10);  // TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(sogcr[0], 1.0 - 0.858996 - 0.071004, 1.0e-10);  // Include SWL

        const auto krorw = fp.get_double("KRORW");  // Krow(So=1-Swcr-Sgl) = Krow(So=0.928996)
        const auto krorg = fp.get_double("KRORG");  // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
        const auto kro   = fp.get_double("KRO");    // Krow(So=Somax) = Krog(So=Somax)
        BOOST_CHECK_CLOSE(krorw[0], 1.0, 1.0e-10);  // TOLCRIT = 0.0
        BOOST_CHECK_CLOSE(krorg[0], 0.896942, 1.0e-10);
        BOOST_CHECK_CLOSE(kro  [0], 1.0, 1.0e-10);
    }

    // Gas end-points
    {
        const auto sgl  = fp.get_double("SGL");
        const auto sgcr = fp.get_double("SGCR");
        const auto sgu  = fp.get_double("SGU");
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);

        const auto krgr = fp.get_double("KRGR"); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
        const auto krg  = fp.get_double("KRG");  // Krg(Sgmax) = Krg(Sg=0.928996)
        BOOST_CHECK_CLOSE(krgr[0], 0.866135, 1.0e-10);
        BOOST_CHECK_CLOSE(krg [0], 1.0     , 1.0e-10);

        const auto pcg = fp.get_double("PCG");
        BOOST_CHECK_CLOSE(pcg[0], 0.0, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(SatFunc_EndPts_Family_I_TolCrit_Default) {
    // TOLCRIT = 1.0e-6
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_I() + end())
    };

    auto fp = es.fieldProps();

    // Water end-points
    {
        const auto swl  = fp.get_double("SWL");
        const auto swcr = fp.get_double("SWCR");
        const auto swu  = fp.get_double("SWU");
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.091004, 1.0e-10);  // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);

        const auto krwr = fp.get_double("KRWR"); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.771004)
        const auto krw  = fp.get_double("KRW");  // Krw(Swmax) = Krw(Sw=1)
        BOOST_CHECK_CLOSE(krwr[0], 0.835916, 1.0e-10);
        BOOST_CHECK_CLOSE(krw [0], 1.0     , 1.0e-10);

        const auto pcw = fp.get_double("PCW");
        BOOST_CHECK_CLOSE(pcw[0], 7.847999*unit::barsa, 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = fp.get_double("SOWCR");
        const auto sogcr = fp.get_double("SOGCR");
        BOOST_CHECK_CLOSE(sowcr[0], 1.0 - 0.771004, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT.
        BOOST_CHECK_CLOSE(sogcr[0], 1.0 - 0.858996 - 0.071004, 1.0e-10);  // Include SWL

        const auto krorw = fp.get_double("KRORW");  // Krow(So=1-Swcr-Sgl) = Krow(So=0.908996)
        const auto krorg = fp.get_double("KRORG");  // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
        const auto kro   = fp.get_double("KRO");    // Krow(So=Somax) = Krog(So=Somax)
        BOOST_CHECK_CLOSE(krorw[0], 0.882459, 1.0e-10);
        BOOST_CHECK_CLOSE(krorg[0], 0.896942, 1.0e-10);
        BOOST_CHECK_CLOSE(kro  [0], 1.0, 1.0e-10);
    }

    // Gas end-points
    {
        const auto sgl  = fp.get_double("SGL");
        const auto sgcr = fp.get_double("SGCR");
        const auto sgu  = fp.get_double("SGU");
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);

        const auto krgr = fp.get_double("KRGR"); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
        const auto krg  = fp.get_double("KRG");  // Krg(Sgmax) = Krg(Sg=0.928996)
        BOOST_CHECK_CLOSE(krgr[0], 0.866135, 1.0e-10);
        BOOST_CHECK_CLOSE(krg [0], 1.0     , 1.0e-10);

        const auto pcg = fp.get_double("PCG");
        BOOST_CHECK_CLOSE(pcg[0], 0.0, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(SatFunc_EndPts_Family_II_TolCrit_Default) {
    // TOLCRIT = 1.0e-6
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + satfunc_family_II() + end())
    };

    auto fp = es.fieldProps();

    // Water end-points
    {
        const auto swl  = fp.get_double("SWL");
        const auto swcr = fp.get_double("SWCR");
        const auto swu  = fp.get_double("SWU");
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.091004, 1.0e-10); // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);

        const auto krwr = fp.get_double("KRWR"); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.771004)
        const auto krw  = fp.get_double("KRW");  // Krw(Swmax) = Krw(Sw=1)
        BOOST_CHECK_CLOSE(krwr[0], 0.835916, 1.0e-10);
        BOOST_CHECK_CLOSE(krw [0], 1.0     , 1.0e-10);

        const auto pcw = fp.get_double("PCW");
        BOOST_CHECK_CLOSE(pcw[0], 7.847999*unit::barsa, 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = fp.get_double("SOWCR");
        const auto sogcr = fp.get_double("SOGCR");
        BOOST_CHECK_CLOSE(sowcr[0], 0.228996, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT
        BOOST_CHECK_CLOSE(sogcr[0], 0.070000, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT

        const auto krorw = fp.get_double("KRORW");  // Krow(So=1-Swcr-Sgl) = Krow(So=0.908996)
        const auto krorg = fp.get_double("KRORG");  // Krog(So=1-Sgcr-Swl) = Krog(So=0.898996)
        const auto kro   = fp.get_double("KRO");    // Krow(So=Somax) = Krog(So=Somax)
        BOOST_CHECK_CLOSE(krorw[0], 0.882459, 1.0e-10);
        BOOST_CHECK_CLOSE(krorg[0], 0.896942, 1.0e-10);
        BOOST_CHECK_CLOSE(kro  [0], 1.0     , 1.0e-10);
    }

    // Gas end-points
    {
        const auto sgl  = fp.get_double("SGL");
        const auto sgcr = fp.get_double("SGCR");  // Max Sg for which Krg(Sg) <= TOLCRIT
        const auto sgu  = fp.get_double("SGU");
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.03, 1.0e-10);
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);

        const auto krgr = fp.get_double("KRGR"); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.858996)
        const auto krg  = fp.get_double("KRG");  // Krg(Sgmax) = Krg(Sg=0.928996)
        BOOST_CHECK_CLOSE(krgr[0], 0.866135, 1.0e-10);
        BOOST_CHECK_CLOSE(krg [0], 1.0     , 1.0e-10);

        const auto pcg = fp.get_double("PCG");
        BOOST_CHECK_CLOSE(pcg[0], 0.0, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(SatFunc_EndPts_Family_I_TolCrit_Large) {
    // TOLCRIT = 0.01
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + tolCrit(0.01) + satfunc_family_I() + end())
    };

    auto fp = es.fieldProps();

    // Water end-points
    {
        const auto swl  = fp.get_double("SWL");
        const auto swcr = fp.get_double("SWCR");
        const auto swu  = fp.get_double("SWU");
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.231004, 1.0e-10);  // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);

        const auto krwr = fp.get_double("KRWR"); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.551004)
        const auto krw  = fp.get_double("KRW");  // Krw(Swmax) = Krw(Sw=1)
        BOOST_CHECK_CLOSE(krwr[0], 0.261115, 1.0e-10);
        BOOST_CHECK_CLOSE(krw [0], 1.0     , 1.0e-10);

        const auto pcw = fp.get_double("PCW");
        BOOST_CHECK_CLOSE(pcw[0], 7.847999*unit::barsa, 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = fp.get_double("SOWCR");
        const auto sogcr = fp.get_double("SOGCR");
        BOOST_CHECK_CLOSE(sowcr[0], 0.448996, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT
        BOOST_CHECK_CLOSE(sogcr[0], 0.238996, 1.0e-10);  // Max So for which Krog(So) <= TOLCRIT

        const auto krorw = fp.get_double("KRORW");  // Krow(So=1-Swcr-Sgl) = Krow(So=0.768996)
        const auto krorg = fp.get_double("KRORG");  // Krog(So=1-Sgcr-Swl) = Krog(So=0.838996)
        const auto kro   = fp.get_double("KRO");    // Krow(So=Somax) = Krog(So=Somax)
        BOOST_CHECK_CLOSE(krorw[0], 0.328347, 1.0e-10);
        BOOST_CHECK_CLOSE(krorg[0], 0.712749, 1.0e-10);
        BOOST_CHECK_CLOSE(kro  [0], 1.0, 1.0e-10);
    }

    // Gas end-points
    {
        const auto sgl  = fp.get_double("SGL");
        const auto sgcr = fp.get_double("SGCR");
        const auto sgu  = fp.get_double("SGU");
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.090000, 1.0e-10);  // Max Sg for which Krg(Sg) <= TOLCRIT
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);

        const auto krgr = fp.get_double("KRGR"); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.690000)
        const auto krg  = fp.get_double("KRG");  // Krg(Sgmax) = Krg(Sg=0.928996)
        BOOST_CHECK_CLOSE(krgr[0], 0.578171, 1.0e-10);
        BOOST_CHECK_CLOSE(krg [0], 1.0     , 1.0e-10);

        const auto pcg = fp.get_double("PCG");
        BOOST_CHECK_CLOSE(pcg[0], 0.0, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(SatFunc_EndPts_Family_II_TolCrit_Large) {
    // TOLCRIT = 0.01
    const auto es = ::Opm::EclipseState {
        ::Opm::Parser{}.parseString(satfunc_model_setup() + tolCrit(0.01) + satfunc_family_II() + end())
    };

    auto fp = es.fieldProps();

    // Water end-points
    {
        const auto swl  = fp.get_double("SWL");
        const auto swcr = fp.get_double("SWCR");
        const auto swu  = fp.get_double("SWU");
        BOOST_CHECK_CLOSE(swl [0], 0.071004, 1.0e-10);
        BOOST_CHECK_CLOSE(swcr[0], 0.231004, 1.0e-10);  // Max Sw for which Krw(Sw) <= TOLCRIT
        BOOST_CHECK_CLOSE(swu [0], 1.0     , 1.0e-10);

        const auto krwr = fp.get_double("KRWR"); // Krw(Sw=1-Sowcr-Sgl) = Krw(Sw=0.551004)
        const auto krw  = fp.get_double("KRW");  // Krw(Swmax) = Krw(Sw=1)
        BOOST_CHECK_CLOSE(krwr[0], 0.261115, 1.0e-10);
        BOOST_CHECK_CLOSE(krw [0], 1.0     , 1.0e-10);

        const auto pcw = fp.get_double("PCW");
        BOOST_CHECK_CLOSE(pcw[0], 7.847999*unit::barsa, 1.0e-10);
    }

    // Oil end-points
    {
        const auto sowcr = fp.get_double("SOWCR");
        const auto sogcr = fp.get_double("SOGCR");
        BOOST_CHECK_CLOSE(sowcr[0], 0.448996, 1.0e-10);  // Max So for which Krow(So) <= TOLCRIT
        BOOST_CHECK_CLOSE(sogcr[0], 0.248996, 1.0e-10);  // Max So for which Krog(So) <= TOLCRIT

        const auto krorw = fp.get_double("KRORW");  // Krow(So=1-Swcr-Sgl) = Krow(So=0.768996)
        const auto krorg = fp.get_double("KRORG");  // Krog(So=1-Sgcr-Swl) = Krog(So=0.838996)
        const auto kro   = fp.get_double("KRO");    // Krow(So=Somax) = Krog(So=Somax)
        BOOST_CHECK_CLOSE(krorw[0], 0.328347, 1.0e-10);
        BOOST_CHECK_CLOSE(krorg[0], 0.712749, 1.0e-10);
        BOOST_CHECK_CLOSE(kro  [0], 1.0, 1.0e-10);
    }

    // Gas end-points
    {
        const auto sgl  = fp.get_double("SGL");
        const auto sgcr = fp.get_double("SGCR");
        const auto sgu  = fp.get_double("SGU");
        BOOST_CHECK_CLOSE(sgl [0], 0.0, 1.0e-10);
        BOOST_CHECK_CLOSE(sgcr[0], 0.090000, 1.0e-10);  // Max Sg for which Krg(Sg) <= TOLCRIT
        BOOST_CHECK_CLOSE(sgu [0], 0.928996, 1.0e-10);

        const auto krgr = fp.get_double("KRGR"); // Krg(Sg=1-Sogcr-Swl) = Krg(Sg=0.680000)
        const auto krg  = fp.get_double("KRG");  // Krg(Sgmax) = Krg(Sg=0.928996)
        BOOST_CHECK_CLOSE(krgr[0], 0.562914, 1.0e-10);
        BOOST_CHECK_CLOSE(krg [0], 1.0     , 1.0e-10);

        const auto pcg = fp.get_double("PCG");
        BOOST_CHECK_CLOSE(pcg[0], 0.0, 1.0e-10);
    }
}

// =====================================================================

BOOST_AUTO_TEST_CASE(Equivalent_FIP_Keys) {
    std::string deck_string = R"(
GRID

PORO
   200*0.15 /

REGIONS

FIPUNIT
  100*1 100*2 /

FIPUNIX
  100*3 100*4 /
)";

    EclipseGrid grid { 10, 10, 2 };
    const Deck deck = Parser{}.parseString(deck_string);

    BOOST_CHECK_MESSAGE(deck.hasKeyword("FIPUNIT"),
                        R"(Input deck must have "FIPUNIT" region set)");

    BOOST_CHECK_MESSAGE(deck.hasKeyword("FIPUNIX"),
                        R"(Input deck must have "FIPUNIX" region set)");

    const FieldPropsManager fpm {
        deck, Phases{true, true, true}, grid, TableManager()
    };

    const auto& fipuni = fpm.get_int("FIPUNI");
    auto expect = std::vector<int>(100, 3);
    {
        const auto l2 = std::vector<int>(100, 4);
        expect.insert(expect.end(), l2.begin(), l2.end());
    };

    // FIPUNI <=> FIPUNIX
    BOOST_CHECK_EQUAL_COLLECTIONS(fipuni.begin(), fipuni.end(),
                                  expect.begin(), expect.end());
}

BOOST_AUTO_TEST_CASE(GET_FIPXYZ) {
    std::string deck_string = R"(
GRID

PORO
   200*0.15 /

REGIONS

FIPNUM
  200*1 /

FIPXYZ
  100*1 100*2 /
)";

    EclipseGrid grid(10,10, 2);
    Deck deck = Parser{}.parseString(deck_string);
    BOOST_CHECK(deck.hasKeyword("FIPXYZ"));
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& fipxyz = fpm.get_int("FIPXYZ");
    BOOST_CHECK_EQUAL(fipxyz[0],   1);
    BOOST_CHECK_EQUAL(fipxyz[100], 2);
}

BOOST_AUTO_TEST_CASE(GLOBAL_FIELD1) {
    std::string deck_string = R"(
GRID

PORO
   27*0.10 /

ACTNUM
   9*1 9*0 9*1 /

MULTZ
  0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 /

)";
    std::vector<int> actnum(27, 1);
    for (std::size_t i=9; i< 18; i++)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(3,3,3), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());

    auto multz_global = fpm.get_global_double("MULTZ");
    for (std::size_t index = 0; index < multz_global.size(); index++)
        BOOST_CHECK_EQUAL(index * 1.0, multz_global[index]);
}

BOOST_AUTO_TEST_CASE(GLOBAL_FIELD2)
{
    std::string deck_string = R"(
GRID

PORO
   27*0.10 /

ACTNUM
   9*1 9*0 9*1 /

MULTZ
  0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 /

EDIT

MULTZ
  0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 /

)";
    std::vector<int> actnum(27, 1);
    for (std::size_t i=9; i< 18; i++)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(3,3,3), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());

    auto multz_global = fpm.get_global_double("MULTZ");
    for (std::size_t index = 0; index < multz_global.size(); index++)
        BOOST_CHECK_EQUAL(index * index * 1.0, multz_global[index]);
}

BOOST_AUTO_TEST_CASE(GLOBAL_FIELD3)
{
    std::string deck_string = R"(
GRID

PORO
   27*0.10 /

ACTNUM
   9*1 9*0 9*1 /

MULTZ
  0   1  2  3  4  5  6  7  8
  9*0
  18 19 20 21 22 23 24 25 26 /

EQUALS
   MULTZ 99 1 3 1 3 2 2 /
/


)";
    std::vector<int> actnum(27, 1);
    for (std::size_t i=9; i< 18; i++)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(3,3,3), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());

    auto multz_global = fpm.get_global_double("MULTZ");
    for (std::size_t index = 0; index < multz_global.size(); index++) {
        if (index <= 8 || index >= 18)
            BOOST_CHECK_EQUAL(index * 1.0, multz_global[index]);
        else
            BOOST_CHECK_EQUAL(99, multz_global[index]);
    }
}

namespace {
FieldPropsManager make_fp(const std::string& deck_string) {
    std::vector<int> actnum(27, 1);
    for (std::size_t i=9; i< 18; i++)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(3,3,3), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    return FieldPropsManager(deck, Phases{true, true, true}, grid, TableManager());
}
}

BOOST_AUTO_TEST_CASE(GLOBAL_UNSUPPORTED) {
    // Operations involving two keywords cannot update a global keyword.
    const std::string invalid_copy { R"(
GRID

PORO
   27*0.10 /

ACTNUM
   9*1 9*0 9*1 /

MULTX
 27*1.0 /

COPY
   MULTX MULTZ /
/

)" };

    // Cannot update a global keyword with the OPERATE keyword
    const std::string invalid_operate { R"(
GRID

PORO
   27*0.10 /

ACTNUM
   9*1 9*0 9*1 /

MULTZ
 27*1.0 /

OPERATE
   MULTZ 1  3   1  1   1   1  'MAXLIM'   MULTX 0.50 /
/

)" };

    BOOST_CHECK_THROW(make_fp(invalid_copy), std::logic_error);
    BOOST_CHECK_THROW(make_fp(invalid_operate), std::logic_error);
}

BOOST_AUTO_TEST_CASE(GLOBAL_SUPPORTED) {
    // Test COPY with global MULTZ
    const std::string valid_copy { R"(
GRID

PORO
   27*0.10 /

ACTNUM
   9*1 9*0 9*1 /

MULTZ
 27*1.0 /

COPY
   MULTZ MULTX /
/

)" };

    // Test COPY with global MULTZ with inactive cells
    const std::string valid_copy_inactive { R"(
GRID

PORO
   3*0 21*0.10 3*0/

ACTNUM
   9*1 9*0 9*1 /

MULTZ
 27*1.0 /

COPY
   MULTZ MULTX /
/

)" };

    // Test EQUALREG on global MULTZ
    const std::string valid_region { R"(
GRID

PORO
   27*0.10 /

ACTNUM
   9*1 9*0 9*1 /

MULTZ
 27*1.0 /

FLUXNUM
   27*1 /

EQUALREG
   MULTZ 2.0 1 F/
/

)" };

    // Test EQUALREG on global MULTZ with inactive cells
    const std::string valid_region_inactive { R"(
GRID

PORO
   3*0.0 21*0.10 3*0.0/

ACTNUM
   9*1 9*0 9*1 /

MULTZ
 27*1.0 /

FLUXNUM
   27*1 /

EQUALREG
   MULTZ 2.0 1 F/
/

)" };
    {
        const auto& fp = make_fp(valid_copy);

        const auto& multz_fp = fp.get_double_field_data("MULTZ");
        const auto& multz_status = multz_fp.global_value_status;
        const auto& multz_data = multz_fp.global_data;
        const auto& multx_data = fp.get_global_double("MULTX");

        BOOST_CHECK(multz_data);
        BOOST_CHECK_EQUAL(multz_data->size(), multx_data.size());

        for(auto i = std::size_t(0); i < multz_data->size(); ++i)
            if ((*multz_status)[i] != value::status::uninitialized)
                BOOST_CHECK_EQUAL((*multz_data)[i], multx_data[i]);
    }
    {
        const auto& fp = make_fp(valid_copy_inactive);

        const auto& multz_fp = fp.get_double_field_data("MULTZ");
        const auto& multz_status = multz_fp.global_value_status;
        const auto& multz_data = multz_fp.global_data;
        const auto& multx_data = fp.get_global_double("MULTX");

        BOOST_CHECK(multz_data);
        BOOST_CHECK_EQUAL(multz_data->size(), multx_data.size());

        for(auto i = std::size_t(0); i < multz_data->size(); ++i)
            if ((*multz_status)[i] != value::status::uninitialized)
                BOOST_CHECK_EQUAL((*multz_data)[i], multx_data[i]);
    }
    {
        const auto& fp = make_fp(valid_region);

        const auto& multz_data = fp.get_global_double("MULTZ");
        std::vector<double> multz_expected = {
            2, 2, 2, 2, 2, 2, 2, 2, 2,
            1, 1, 1, 1, 1, 1, 1, 1, 1,
            2, 2, 2, 2, 2, 2, 2, 2, 2};

        for(auto i = std::size_t(0); i < multz_data.size(); ++i)
            BOOST_CHECK_EQUAL(multz_data[i], multz_expected[i]);
    }

    {
        const auto& fp = make_fp(valid_region_inactive);

        const auto& multz_data = fp.get_global_double("MULTZ");
        std::vector<double> multz_expected = {
            0, 0, 0, 2, 2, 2, 2, 2, 2,
            1, 1, 1, 1, 1, 1, 1, 1, 1,
            2, 2, 2, 2, 2, 2, 0, 0, 0};

        for(auto i = std::size_t(0); i < multz_data.size(); ++i)
            if (i > 2 && i < 24)
                BOOST_CHECK_EQUAL(multz_data[i], multz_expected[i]);
    }
}

BOOST_AUTO_TEST_CASE(EQUALREG_PVTNUM) {
     const std::string valid_pvtnum_region { R"(
GRID

PORO
    27*0.10 /

ACTNUM
    27*1 /

PVTNUM
    27*1 /

FLUXNUM
    27*1 /

EQUALREG
    PVTNUM 2 1 F/
/

)" };

     const std::string valid_pvtnum_addreg { R"(
GRID

PORO
    27*0.10 /

ACTNUM
    27*1 /

PVTNUM
    27*1 /

FLUXNUM
    27*1 /

ADDREG
    PVTNUM 2 1 F/
/

)" };

     const std::string valid_pvtnum_multireg { R"(
GRID

PORO
    27*0.10 /

ACTNUM
    27*1 /

PVTNUM
    27*1 /

FLUXNUM
    27*1 /

MULTIREG
    PVTNUM 2 1 F/
/

)" };

     const auto& fp = make_fp(valid_pvtnum_region);
     const auto& pvtnum = fp.get_int("PVTNUM");

     for (const auto value : pvtnum) {
          BOOST_CHECK_EQUAL(value, 2);
     }

     {
        const auto& addreg_fp = make_fp(valid_pvtnum_addreg);
        const auto& addreg_pvtnum = addreg_fp.get_int("PVTNUM");

        for (const auto value : addreg_pvtnum) {
               BOOST_CHECK_EQUAL(value, 3);
          }
     }

     {
        const auto& multireg_fp = make_fp(valid_pvtnum_multireg);
        const auto& multireg_pvtnum = multireg_fp.get_int("PVTNUM");

        for (const auto value : multireg_pvtnum) {
               BOOST_CHECK_EQUAL(value, 2);
          }
     }
}



BOOST_AUTO_TEST_CASE(TRAN_Calculator) {
    std::string deck_string = R"(
GRID

PORO
   300*0.10 /

EDIT

TRANX
  300*0.10 /

BOX
  1 10 1 10 1 1 /

TRANX
   100*0.20 /

ENDBOX

MULTIPLY
  TRANY  2.0 /
/

ADD
  TRANY 3 1 10 1 10 2 2 /
/

MAXVALUE
  TRANZ 0 1 10 1 10 1 1 /
/

MINVALUE
  TRANZ 3 1 10 1 10 2 2 /
/

)";
    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    auto to_si = [&unit_system](double raw_value) { return unit_system.to_si(UnitSystem::measure::transmissibility, raw_value); };
    std::vector<int> actnum(300, 1);
    for (std::size_t i=0; i< 300; i += 2)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(10,10,3), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    std::vector<double> tranx( grid.getNumActive() );
    std::vector<double> trany( grid.getNumActive(), to_si(1.0) );
    std::vector<double> tranz( grid.getNumActive(), to_si(1.0) );
    BOOST_CHECK(!fpm.has_double("TRANX"));

    BOOST_CHECK_THROW(fpm.apply_tran("TRANA", tranx), std::out_of_range);
    BOOST_CHECK(!fpm.tran_active("TRANA"));

    fpm.apply_tran("TRANX", tranx);
    fpm.apply_tran("TRANY", trany);
    fpm.apply_tran("TRANZ", tranz);

    for (std::size_t k=0; k < 3; k++) {
        for (std::size_t j=0; j < 10; j++) {
            for (std::size_t i=0; i < 10; i++) {
                if (grid.cellActive(i,j,k)) {
                    auto a = grid.activeIndex(i,j,k);

                    if (k==0)
                        BOOST_CHECK_CLOSE(tranx[a], to_si(0.20), 1e-13);
                    else
                        BOOST_CHECK_CLOSE(tranx[a], to_si(0.10), 1e-13);

                    if (k == 0)
                        BOOST_CHECK_CLOSE(trany[a], to_si(2.0), 1e-13);
                    else if (k == 1)
                        BOOST_CHECK_CLOSE(trany[a], to_si(5.0), 1e-13);
                    else if (k == 2)
                        BOOST_CHECK_CLOSE(trany[a], to_si(2.0), 1e-13);

                    if (k==0)
                        BOOST_CHECK(tranz[a] <= to_si(0));
                    else if (k == 1)
                        BOOST_CHECK(tranz[a] >= to_si(3.0));
                    else if (k == 2)
                        BOOST_CHECK_CLOSE(tranz[a], to_si(1.0), 1e-13);
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(TRAN_KEYS) {
    std::string deck_string = R"(
GRID

PORO
   300*0.10 /

EDIT

EQUALS
  TRANX 0 1 1 1 1 1 1 /
/

)";
    EclipseGrid grid(10,10,3);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());

    const auto& keys = fpm.keys<double>();
    // DEPTH, PORO and TRANX
    BOOST_CHECK_EQUAL(keys.size(), 3);

    BOOST_CHECK_THROW( fpm.get_double_field_data("TRANX0"), std::exception );
    BOOST_CHECK_NO_THROW( fpm.get_double_field_data("TRANX0", true));
}




BOOST_AUTO_TEST_CASE(TRAN2) {
    std::string deck_string = R"(
GRID

PORO
   1000*0.10 /

EDIT

EQUALS
  TRANX 1  1 10 1 10 1 1 /
  TRANX 2  1 10 1 10 2 2 /
  TRANX 3  1 10 1 10 3 3 /
  TRANX 4  1 10 1 10 4 4 /
  TRANX 5  1 10 1 10 5 5 /
  TRANX 6  1 10 1 10 6 6 /
  TRANX 7  1 10 1 10 7 7 /
  TRANX 8  1 10 1 10 8 8 /
  TRANX 9  1 10 1 10 9 9 /
  TRANX 10 1 10 1 10 10 10 /
  TRANY 1  1 10 1 10 1 1 /
  TRANY 2  1 10 1 10 2 2 /
  TRANY 3  1 10 1 10 3 3 /
  TRANY 4  1 10 1 10 4 4 /
  TRANY 5  1 10 1 10 5 5 /
  TRANY 6  1 10 1 10 6 6 /
  TRANY 7  1 10 1 10 7 7 /
  TRANY 8  1 10 1 10 8 8 /
  TRANY 9  1 10 1 10 9 9 /
  TRANY 10 1 10 1 10 10 10 /
  TRANZ 1  1 10 1 10 1 1 /
  TRANZ 2  1 10 1 10 2 2 /
  TRANZ 3  1 10 1 10 3 3 /
  TRANZ 4  1 10 1 10 4 4 /
  TRANZ 5  1 10 1 10 5 5 /
  TRANZ 6  1 10 1 10 6 6 /
  TRANZ 7  1 10 1 10 7 7 /
  TRANZ 8  1 10 1 10 8 8 /
  TRANZ 9  1 10 1 10 9 9 /
  TRANZ 10 1 10 1 10 10 10 /
/

MULTIPLY
  TRANX 1  1 10 1 10 1 1 /
  TRANX 2  1 10 1 10 2 2 /
  TRANX 3  1 10 1 10 3 3 /
  TRANX 4  1 10 1 10 4 4 /
  TRANX 5  1 10 1 10 5 5 /
  TRANX 6  1 10 1 10 6 6 /
  TRANX 7  1 10 1 10 7 7 /
  TRANX 8  1 10 1 10 8 8 /
  TRANX 9  1 10 1 10 9 9 /
  TRANX 10 1 10 1 10 10 10 /
  TRANZ 1  1 10 1 10 1 1 /
  TRANZ 2  1 10 1 10 2 2 /
  TRANZ 3  1 10 1 10 3 3 /
  TRANZ 4  1 10 1 10 4 4 /
  TRANZ 5  1 10 1 10 5 5 /
  TRANZ 6  1 10 1 10 6 6 /
  TRANZ 7  1 10 1 10 7 7 /
  TRANZ 8  1 10 1 10 8 8 /
  TRANZ 9  1 10 1 10 9 9 /
  TRANZ 10 1 10 1 10 10 10 /
  TRANZ 1  1 10 1 10 1 1 /
  TRANZ 2  1 10 1 10 2 2 /
  TRANZ 3  1 10 1 10 3 3 /
  TRANZ 4  1 10 1 10 4 4 /
  TRANZ 5  1 10 1 10 5 5 /
  TRANZ 6  1 10 1 10 6 6 /
  TRANZ 7  1 10 1 10 7 7 /
  TRANZ 8  1 10 1 10 8 8 /
  TRANZ 9  1 10 1 10 9 9 /
  TRANZ 10 1 10 1 10 10 10 /
/

MULTIPLY
  TRANX 1  1 10 1 10 1 1 /
  TRANX 2  1 10 1 10 2 2 /
  TRANX 3  1 10 1 10 3 3 /
  TRANX 4  1 10 1 10 4 4 /
  TRANX 5  1 10 1 10 5 5 /
  TRANX 6  1 10 1 10 6 6 /
  TRANX 7  1 10 1 10 7 7 /
  TRANX 8  1 10 1 10 8 8 /
  TRANX 9  1 10 1 10 9 9 /
  TRANX 10 1 10 1 10 10 10/
/

)";
    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    auto to_si = [&unit_system](double raw_value) { return unit_system.to_si(UnitSystem::measure::transmissibility, raw_value); };
    std::vector<int> actnum(1000, 1);
    for (std::size_t i=0; i< 1000; i += 2)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(10,10,10), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    std::vector<double> tranx( grid.getNumActive() );
    std::vector<double> trany( grid.getNumActive() );
    std::vector<double> tranz( grid.getNumActive() );

    fpm.apply_tran("TRANX", tranx);
    fpm.apply_tran("TRANY", trany);
    fpm.apply_tran("TRANZ", tranz);

    for (std::size_t k=0; k < 10; k++) {
        for (std::size_t j=0; j < 10; j++) {
            for (std::size_t i=0; i < 10; i++) {
                if (grid.cellActive(i,j,k)) {
                    auto a = grid.activeIndex(i,j,k);
                    BOOST_CHECK_CLOSE( tranx[a], to_si( (k+1)*(k+1)*(k+1)) , 1e-6);
                    BOOST_CHECK_CLOSE( trany[a], to_si( k+1 ) , 1e-6);
                    BOOST_CHECK_CLOSE( tranz[a], to_si( (k+1)*(k+1)*(k+1) ), 1e-6);
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(TRAN_OPERATE_UNSUPPORTED) {
    std::string deck_string = R"(
GRID

PORO
   1000*0.10 /

EDIT


OPERATE
    TRANX 1  3   2  2   1   1  'MAXLIM'   PORO 0.25 /
/
)";
    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    std::vector<int> actnum(1000, 1);
    for (std::size_t i=0; i< 1000; i += 2)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(10,10,10), actnum);
    Deck deck = Parser{}.parseString(deck_string);
    BOOST_CHECK_THROW( FieldPropsManager(deck, Phases{true, true, true}, grid, TableManager()), std::logic_error );
}

BOOST_AUTO_TEST_CASE(TRAN_REGION_UNSUPPORTED) {
    std::string deck_base = R"(
GRID

PORO
   1000*0.10 /

EDIT
)";

    std::string multireg = R"(
MULTIREG
    TRANX 1.0 1 /
/
)";

    std::string equalreg = R"(
EQUALREG
    TRANX 1.0 1 /
/
)";

    std::string addreg = R"(
ADDREG
    TRANX 1.0 1 /
/
)";

    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    std::vector<int> actnum(1000, 1);
    for (std::size_t i=0; i< 1000; i += 2)
        actnum[i] = 0;
    EclipseGrid grid(EclipseGrid(10,10,10), actnum);

    for (const auto& region_op : { multireg, equalreg, addreg }) {
        Deck deck = Parser{}.parseString(deck_base + region_op);
        BOOST_CHECK_THROW( FieldPropsManager(deck, Phases{true, true, true}, grid, TableManager()), std::logic_error );
    }
}

BOOST_AUTO_TEST_CASE(OPERATION_VALID_KEYWORD) {
    std::string deck_string1 = R"(
GRID

PORO
   200*0.15 /

REGIONS

FIPNUM
  200*1 /

MAXVALUE
   POROX  0.25 /
/

)";


    std::string deck_string2 = R"(
GRID

PORO
   200*0.15 /

REGIONS

FIPNUM
  200*1 /

MAXVALUE
   TRANX 0.25 /
   TRANY 0.25 /
   TRANZ 0.25 /
/

)";

    std::string deck_string3 = R"(
GRID

PORO
   200*0.15 /

REGIONS

FIPXYZ
  200*1 /

MAXVALUE
   FIPXYZ 5 /
/

)";
    EclipseGrid grid(10,10, 2);
    Deck deck1 = Parser{}.parseString(deck_string1);
    Deck deck2 = Parser{}.parseString(deck_string2);
    Deck deck3 = Parser{}.parseString(deck_string3);

    // This case should throw because we refer to unsupported keyword POROX
    BOOST_CHECK_THROW( FieldPropsManager(deck1, Phases{true, true, true}, grid, TableManager()), OpmInputError );

    // This is legitimate and should not throw; however the keywords TRANX,
    // TRANY and TRANZ are not supported in the normal sense and some special
    // casing will be required.
    BOOST_CHECK_NO_THROW( FieldPropsManager(deck2, Phases{true, true, true}, grid, TableManager()));

    // This is legitimate and should not throw; however the FIPXYZ is an
    // autogenerated keyword and (maybe ??) not supported in the normal sense
    // and some special casing might be required.
    BOOST_CHECK_NO_THROW( FieldPropsManager(deck3, Phases{true, true, true}, grid, TableManager()));
}

BOOST_AUTO_TEST_CASE(REGION_OPERATION) {
    const std::string deck_string1 { R"(
GRID

PORO
   200*0.15 /

PERMX
   200*1 /

REGIONS

FIPNUM
  200*1 /

MULTNUM
  50*1 50*2 100*3 /

EDIT

MULTIREG
   PERMX 1 1 M/
   PERMX 2 2 M/
   PERMX 3 3 M/
/

COPYREG
   PERMX  PERMY  1 M /
   PERMX  PERMY  2 M /
   PERMX  PERMY  3 M /
/

)" };

    auto to_si = [unit_system = UnitSystem{UnitSystem::UnitType::UNIT_TYPE_METRIC}]
        (double raw_value)
    {
        return unit_system.to_si(UnitSystem::measure::permeability, raw_value);
    };

    // Note: 'grid' must be mutable.
    auto grid = EclipseGrid { 10, 10, 2 };

    const auto deck1 = Parser{}.parseString(deck_string1);
    const auto fp = FieldPropsManager {
        deck1, Phases{true, true, true}, grid, TableManager{}
    };

    const auto& permx = fp.get_double("PERMX");
    const auto& permy = fp.get_double("PERMY");
    const auto& multn = fp.get_int("MULTNUM");
    for (std::size_t g = 0; g < 200; g++) {
        BOOST_CHECK_CLOSE(to_si(multn[g]), permx[g], 1e-5);
        BOOST_CHECK_EQUAL(permx[g], permy[g]);
    }
}

BOOST_AUTO_TEST_CASE(OPERATE_RADIAL_PERM) {
    std::string deck_string = R"(
GRID

PORO
   6*1.0 /

OPERATE
    PORO   1  3   1  1   1   1  'MAXLIM'   PORO 0.50 /
    PORO   1  3   2  2   1   1  'MAXLIM'   PORO 0.25 /
/


PERMR
   6*1/

PERMTHT
   6*1000/

OPERATE
    PERMR   1  3   1  1   1   1  'MINLIM'   PERMR 2 /
    PERMR   1  3   2  2   1   1  'MINLIM'   PERMR 4 /
    PERMTHT   1  3   1  1   1   1  'MAXLIM'   PERMTHT 100 /
    PERMTHT   1  3   2  2   1   1  'MAXLIM'   PERMTHT 200 /
    PERMZ   1  3   1  1   1   1  'MULTA'    PERMTHT 2 1000 /
    PERMZ   1  3   2  2   1   1  'MULTA'    PERMR 3  300 /
/




)";

    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    auto to_si = [&unit_system](double raw_value) { return unit_system.to_si(UnitSystem::measure::permeability, raw_value); };
    EclipseGrid grid(3,2,1);
    Deck deck = Parser{}.parseString(deck_string);
    FieldPropsManager fpm(deck, Phases{true, true, true}, grid, TableManager());
    const auto& poro = fpm.get_double("PORO");
    BOOST_CHECK_EQUAL(poro[0], 0.50);
    BOOST_CHECK_EQUAL(poro[3], 0.25);

    const auto& permx = fpm.get_double("PERMX");
    BOOST_CHECK_EQUAL(permx[0], to_si(2));
    BOOST_CHECK_EQUAL(permx[3], to_si(4));

    const auto& permy = fpm.get_double("PERMY");
    BOOST_CHECK_EQUAL(permy[0], to_si(100));
    BOOST_CHECK_EQUAL(permy[3], to_si(200));

    const auto& permz = fpm.get_double("PERMZ");
    for (std::size_t i = 0; i < 3; i++) {
        BOOST_CHECK_CLOSE(permz[i]  , 2*permy[i]   + to_si(1000), 1e-13);
        BOOST_CHECK_CLOSE(permz[i+3], 3*permx[i+3] + to_si(300), 1e-13);
    }

    BOOST_CHECK(permx == fpm.get_double("PERMR"));
    BOOST_CHECK(permy == fpm.get_double("PERMTHT"));
}

BOOST_AUTO_TEST_CASE(REGION_OPERATION_RADIAL_PERM) {
    std::string deck_string1 = R"(
GRID

PORO
   200*0.15 /

PERMR
   200*1 /

REGIONS

FIPNUM
  200*1 /

MULTNUM
  50*1 50*2 100*3 /

EDIT

MULTIREG
   PERMR 1 1 M/
   PERMR 2 2 M/
   PERMR 3 3 M/
/

COPYREG
   PERMR  PERMTHT  1 M  /
   PERMR  PERMTHT  2 M  /
   PERMR  PERMTHT  3 M  /
/

)";

    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    auto to_si = [&unit_system](double raw_value) { return unit_system.to_si(UnitSystem::measure::permeability, raw_value); };
    EclipseGrid grid(10,10, 2);
    Deck deck1 = Parser{}.parseString(deck_string1);
    FieldPropsManager fp(deck1, Phases{true, true, true}, grid, TableManager());
    const auto& permx = fp.get_double("PERMX");
    const auto& permy = fp.get_double("PERMY");
    const auto& multn = fp.get_int("MULTNUM");
    for (std::size_t g = 0; g < 200; g++) {
        BOOST_CHECK_CLOSE(to_si(multn[g]), permx[g], 1e-5);
        BOOST_CHECK_EQUAL(permx[g], permy[g]);
    }

    BOOST_CHECK(permx == fp.get_double("PERMR"));
    BOOST_CHECK(permy == fp.get_double("PERMTHT"));
}

BOOST_AUTO_TEST_CASE(REGION_OPERATION_MIXED_PERM) {
    std::string deck_string1 = R"(
GRID

PORO
   200*0.15 /

PERMX
   200*1 /

REGIONS

FIPNUM
  200*1 /

MULTNUM
  50*1 50*2 100*3 /

EDIT

MULTIREG
   PERMR 1 1 M/
   PERMX 2 2 M/
   PERMR 3 3 M/
/

COPYREG
   PERMR  PERMTHT  1 M  /
   PERMR  PERMY  2 M  /
   PERMX  PERMY  3 M  /
/

)";

    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    auto to_si = [&unit_system](double raw_value) { return unit_system.to_si(UnitSystem::measure::permeability, raw_value); };
    EclipseGrid grid(10,10, 2);
    Deck deck1 = Parser{}.parseString(deck_string1);
    TableManager tables;
    FieldPropsManager fp(deck1, Phases{true, true, true}, grid, tables);
    const auto& permx = fp.get_double("PERMX");
    const auto& permy = fp.get_double("PERMY");
    const auto& multn = fp.get_int("MULTNUM");
    for (std::size_t g = 0; g < 200; g++) {
        BOOST_CHECK_CLOSE(to_si(multn[g]), permx[g], 1e-5);
        BOOST_CHECK_EQUAL(permx[g], permy[g]);
    }

    BOOST_CHECK(permx == fp.get_double("PERMR"));
    BOOST_CHECK(permy == fp.get_double("PERMTHT"));

    FieldPropsManager fp2(deck1, Phases{true, true, true}, grid, tables);
    BOOST_CHECK( fp == fp2 );
    BOOST_CHECK( FieldPropsManager::rst_cmp(fp, fp2) );


    const auto& ntg = fp2.get_double("NTG");
    BOOST_CHECK( !(fp == fp2) );
    BOOST_CHECK( FieldPropsManager::rst_cmp(fp, fp2) );
    (void) ntg;

    const auto& satnum = fp.get_int("SATNUM");
    BOOST_CHECK( !(fp == fp2) );
    BOOST_CHECK( FieldPropsManager::rst_cmp(fp, fp2) );
    (void) satnum;
}

BOOST_AUTO_TEST_CASE(SCHEDULE_MULTZ) {
    std::string deck_string1 = R"(
GRID

PORO
   200*0.15 /

PERMX
   200*1 /

REGIONS

FIPNUM
  200*1 /

MULTNUM
  50*1 50*2 100*3 /


EDIT

MULTZ
  200*3 /

SCHEDULE

TSTEP
  1 /

BOX
   1 10 1 10 1 1 /


MULTZ
  100*2 /

ENDBOX

TSTEP
 1 /

BOX
   1 10 1 10 2 2 /


MULTZ
  100*4 /

ENDBOX

TSTEP
  10 /

MULTZ
  100*2 100*4/

MULTZ
  200*10 /

)";

    UnitSystem unit_system(UnitSystem::UnitType::UNIT_TYPE_METRIC);
    EclipseGrid grid(10,10, 2);
    Deck deck = Parser{}.parseString(deck_string1);
    TableManager tables;
    FieldPropsManager fp(deck, Phases{true, true, true}, grid, tables);
    Runspec runspec (deck);
    const Schedule sched {
        deck, grid, fp, NumericalAquifers{},
        runspec, std::make_shared<Python>()
    };

    const auto& multz0 = fp.get_double("MULTZ");
    for (std::size_t k=0; k < 2; k++) {
        for (std::size_t ij=0; ij < 100; ij++)
            BOOST_CHECK_EQUAL(multz0[ij + k*100], 3.0);
    }

    // Observe that the MULTZ multiplier is reset to 1.0 for every timestep

    const auto& sched1 = sched[1];
    fp.apply_schedule_keywords(sched1.geo_keywords());
    const auto& multz1 = fp.get_double("MULTZ");
    for (std::size_t ij=0; ij < 100; ij++) {
        BOOST_CHECK_EQUAL(multz1[ij]      , 2.0);
        BOOST_CHECK_EQUAL(multz1[ij + 100], 1.0);
    }


    const auto& sched2 = sched[2];
    fp.apply_schedule_keywords(sched2.geo_keywords());
    const auto& multz2 = fp.get_double("MULTZ");
    for (std::size_t ij=0; ij < 100; ij++) {
        BOOST_CHECK_EQUAL(multz2[ij]      , 1.0);
        BOOST_CHECK_EQUAL(multz2[ij + 100], 4.0);
    }


    const auto& sched3 = sched[3];
    fp.apply_schedule_keywords(sched3.geo_keywords());
    for (std::size_t ij=0; ij < 100; ij++) {
        BOOST_CHECK_EQUAL(multz2[ij]      , 20.0);
        BOOST_CHECK_EQUAL(multz2[ij + 100], 40.0);
    }
}

namespace {

Opm::Deck dualPorosityRegionsDeck(const std::string& runspecExtra,
                                  const std::string& dimens,
                                  const std::string& gridProps,
                                  const std::string& tail)
{
    const std::string deckData =
        "RUNSPEC\n"
        "OIL\n"
        "WATER\n" +
        runspecExtra +
        "DIMENS\n"
        " " + dimens + " /\n"
        "DUALPORO\n"
        "GRID\n" +
        gridProps +
        tail +
        "\n";
    return Opm::Parser{}.parseString(deckData);
}

const std::string dpRegionGrid1x1x2 =
    "DX\n 2*100 /\n"
    "DY\n 2*100 /\n"
    "DZ\n 2*10 /\n"
    "TOPS\n 2*2000 /\n"
    "PORO\n 0.20 0.01 /\n"
    "PERMX\n 1.0 1000.0 /\n";

} // anonymous namespace

BOOST_AUTO_TEST_CASE(DualPorosityRegionArraysPerContinuum) {
    // Matrix cell reads table 1, fracture cell table 2 — through the plain
    // region machinery, no dual-porosity special case anywhere.
    auto deck = dualPorosityRegionsDeck(
        "TABDIMS\n 2 2 /\n"
        "EQLDIMS\n 2 /\n",
        "1 1 2", dpRegionGrid1x1x2,
        "REGIONS\n"
        "SATNUM\n 1 2 /\n"
        "PVTNUM\n 1 2 /\n"
        "EQLNUM\n 1 2 /\n");
    Opm::EclipseState es(deck);
    const auto& fpm = es.fieldProps();

    for (const auto* kw : {"SATNUM", "PVTNUM", "EQLNUM"}) {
        const auto& reg = fpm.get_int(kw);
        BOOST_REQUIRE_EQUAL(reg.size(), 2U);
        BOOST_CHECK_EQUAL(reg[0], 1);
        BOOST_CHECK_EQUAL(reg[1], 2);
    }
}

BOOST_AUTO_TEST_CASE(DualPorosityRegionDefaultsSharedTable) {
    // No REGIONS section: both continua fall back to table 1 everywhere.
    auto deck = dualPorosityRegionsDeck("", "1 1 2", dpRegionGrid1x1x2, "");
    Opm::EclipseState es(deck);
    const auto& fpm = es.fieldProps();

    for (const auto* kw : {"SATNUM", "PVTNUM", "EQLNUM"}) {
        const auto& reg = fpm.get_int(kw);
        BOOST_REQUIRE_EQUAL(reg.size(), 2U);
        BOOST_CHECK_EQUAL(reg[0], 1);
        BOOST_CHECK_EQUAL(reg[1], 1);
    }
}

BOOST_AUTO_TEST_CASE(DualPorosityRegionsAlignWithTwinHalves) {
    // 2x1x4: regions assigned half-by-half must agree with the grid's own
    // matrix/fracture classification for every cell.
    const std::string props =
        "DX\n 8*100 /\n"
        "DY\n 8*100 /\n"
        "DZ\n 8*10 /\n"
        "TOPS\n 2*2000 2*2010 2*2000 2*2010 /\n"
        "PORO\n 4*0.20 4*0.01 /\n"
        "PERMX\n 4*1.0 4*1000.0 /\n";
    auto deck = dualPorosityRegionsDeck(
        "TABDIMS\n 2 2 /\n",
        "2 1 4", props,
        "REGIONS\n"
        "SATNUM\n 4*1 4*2 /\n");
    Opm::EclipseState es(deck);
    const auto& grid = es.getInputGrid();
    const auto& satnum = es.fieldProps().get_int("SATNUM");

    BOOST_REQUIRE_EQUAL(satnum.size(), grid.getCartesianSize());
    for (std::size_t g = 0; g < satnum.size(); ++g) {
        BOOST_CHECK_EQUAL(satnum[g] == 2, grid.isFractureCell(g));
    }
}

BOOST_AUTO_TEST_CASE(DualPorosityTwoSaturationTablesLoad) {
    // The documented convention: matrix keeps a curved table, the fracture
    // gets its own straight-line zero-capillary table. Both must load.
    auto deck = dualPorosityRegionsDeck(
        "TABDIMS\n 2 2 /\n",
        "1 1 2", dpRegionGrid1x1x2,
        "REGIONS\n"
        "SATNUM\n 1 2 /\n"
        "PROPS\n"
        "SWOF\n"
        "  0.20 0.000 1.000 0.9\n"
        "  0.80 0.600 0.000 0.1 /\n"
        "  0.00 0.000 1.000 0.0\n"
        "  1.00 1.000 0.000 0.0 /\n");
    Opm::EclipseState es(deck);
    BOOST_CHECK_EQUAL(es.getTableManager().getSwofTables().size(), 2U);
}

namespace {

// Warnings logged while the deck builds an EclipseState.
std::size_t warningsBuilding(const std::string& deckData)
{
    auto counter = std::make_shared<Opm::CounterLog>(Opm::Log::MessageType::Warning);
    Opm::OpmLog::addBackend("FIELDPROPS_TEST_COUNTER", counter);
    {
        const auto deck = Opm::Parser{}.parseString(deckData);
        const Opm::EclipseState es{ deck };
    }
    Opm::OpmLog::removeBackend("FIELDPROPS_TEST_COUNTER");
    return counter->numMessages(Opm::Log::MessageType::Warning);
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(DPGRIDKeepsFractureValuesSetByBoxAndEquals) {
    // DPGRID gives a fracture cell the deck leaves unset the value of its own
    // matrix cell, not that of the top layer. Fracture cells set by BOX ... ENDBOX
    // or by EQUALS keep their values, MULTIPLY acts on the copied value, and the
    // fracture cells that take the matrix porosity are reported in a warning.
    const auto deckData = [](const std::string& fracturePoro) {
        return std::string{
            "RUNSPEC\n"
            "OIL\nWATER\n"
            "DIMENS\n 2 1 4 /\n"
            "DUALPORO\n"
            "GRID\n"
            "DPGRID\n"
            "DX\n 8*100 /\n"
            "DY\n 8*100 /\n"
            "DZ\n 8*10 /\n"
            "TOPS\n 8*2000 /\n"
            "BOX\n 1 2 1 1 1 2 /\n"            // matrix layers
            "PORO\n 0.20 0.25 0.30 0.35 /\n"
            "PERMX\n 5.0 7.0 9.0 11.0 /\n"
            "ENDBOX\n"
            "BOX\n 1 1 1 1 3 3 /\n"            // fracture cell (1,1,3)
            "PORO\n 0.02 /\n"
            "ENDBOX\n"
            "MULTIPLY\n"
            " 'PORO' 0.1 1 1 1 1 4 4 /\n"      // fracture cell (1,1,4)
            "/\n"
            "EQUALS\n"
            " 'PERMX' 500.0 2 2 1 1 4 4 /\n"   // fracture cell (2,1,4)
        } + fracturePoro + "/\n\n";
    };

    const auto deck = Opm::Parser{}.parseString(deckData(""));
    const Opm::EclipseState es{ deck };
    const auto& fpm = es.fieldProps();

    // Cells in order: (1,1,1) (2,1,1) (1,1,2) (2,1,2) are matrix,
    // (1,1,3) (2,1,3) (1,1,4) (2,1,4) their fracture cells.
    const auto& poro = fpm.get_double("PORO");
    BOOST_CHECK_CLOSE(poro[4], 0.02, 1e-10);    // set by BOX: kept
    BOOST_CHECK_CLOSE(poro[5], 0.25, 1e-10);    // unset: from (2,1,1)
    BOOST_CHECK_CLOSE(poro[6], 0.03, 1e-10);    // from (1,1,2), then MULTIPLY 0.1
    BOOST_CHECK_CLOSE(poro[7], 0.35, 1e-10);    // unset: from (2,1,2), not the top layer

    const auto& permx = fpm.get_double("PERMX");
    BOOST_CHECK_CLOSE(permx[4], permx[0], 1e-10);          // unset: from (1,1,1)
    BOOST_CHECK_CLOSE(permx[5], permx[1], 1e-10);          // unset: from (2,1,1)
    BOOST_CHECK_CLOSE(permx[6], permx[2], 1e-10);          // unset: from (1,1,2)
    BOOST_CHECK_CLOSE(permx[7], 100.0 * permx[0], 1e-10);  // set by EQUALS (500 mD): kept

    // Two fracture cells take the matrix porosity: one more warning than when
    // the deck gives the porosity of those two cells.
    BOOST_CHECK_EQUAL(warningsBuilding(deckData("")),
                      warningsBuilding(deckData(" 'PORO' 0.03 2 2 1 1 3 4 /\n")) + 1);
}

BOOST_AUTO_TEST_CASE(SigmaFillsTheCellsSigmavLeavesUnset) {
    // SIGMAV set for some cells by BOX ... ENDBOX and by EQUALS keeps those values;
    // the scalar SIGMA fills the other cells.
    const auto deck = Opm::Parser{}.parseString(
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 3 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "DX\n 6*100 /\n"
        "DY\n 6*100 /\n"
        "DZ\n 6*10 /\n"
        "TOPS\n 6*2000 /\n"
        "PORO\n 3*0.20 3*0.01 /\n"
        "PERMX\n 3*1.0 3*1000.0 /\n"
        "SIGMA\n 0.1 /\n"
        "BOX\n 2 2 1 1 1 1 /\n"
        "SIGMAV\n 0.3 /\n"
        "ENDBOX\n"
        "EQUALS\n"
        " 'SIGMAV' 0.5 3 3 1 1 1 1 /\n"
        "/\n"
        "\n");
    const Opm::EclipseState es{ deck };

    const auto& sigmav = es.fieldProps().get_double("SIGMAV");
    BOOST_REQUIRE_EQUAL(sigmav.size(), 6U);
    BOOST_CHECK_CLOSE(sigmav[0], 0.1, 1e-10);      // from SIGMA
    BOOST_CHECK_CLOSE(sigmav[1], 0.3, 1e-10);      // set by BOX
    BOOST_CHECK_CLOSE(sigmav[2], 0.5, 1e-10);      // set by EQUALS
}

BOOST_AUTO_TEST_CASE(NegativeSigmavNamesTheCell) {
    // A negative SIGMAV stops the input, and the message gives the cell as (I, J, K).
    const auto deck = Opm::Parser{}.parseString(
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 3 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "DX\n 6*100 /\n"
        "DY\n 6*100 /\n"
        "DZ\n 6*10 /\n"
        "TOPS\n 6*2000 /\n"
        "PORO\n 3*0.20 3*0.01 /\n"
        "PERMX\n 3*1.0 3*1000.0 /\n"
        "SIGMAV\n 4*0.1 -0.2 0.1 /\n"
        "\n");
    BOOST_CHECK_EXCEPTION(Opm::EclipseState{ deck }, Opm::OpmInputError,
                          [](const Opm::OpmInputError& e)
                          {
                              return std::string{ e.what() }.find("cell (2, 1, 2) has -0.2")
                                  != std::string::npos;
                          });
}

namespace {

Opm::Deck sigmaArrayDeck(const std::string& gridKeywords)
{
    return Opm::Parser{}.parseString(
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 3 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "DX\n 6*100 /\n"
        "DY\n 6*100 /\n"
        "DZ\n 6*10 /\n"
        "TOPS\n 6*2000 /\n"
        "PORO\n 3*0.20 3*0.01 /\n"
        "PERMX\n 3*1.0 3*1000.0 /\n"
        + gridKeywords + "\n");
}

Opm::Deck singlePorositySigmaDeck(const std::string& gridKeywords)
{
    return Opm::Parser{}.parseString(
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 3 1 1 /\n"
        "GRID\n"
        "DX\n 3*100 /\n"
        "DY\n 3*100 /\n"
        "DZ\n 3*10 /\n"
        "TOPS\n 3*2000 /\n"
        "PORO\n 3*0.20 /\n"
        "PERMX\n 3*1.0 /\n"
        + gridKeywords + "\n");
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(SigmaListIsRefused) {
    // SIGMA takes one value for the whole grid: the parser refuses a list,
    // whether it gives one value per matrix cell or per cell, a repeat count,
    // two different values or a defaulted second entry.
    for (const auto* values : { "3*0.1", "6*0.1", "0.1 0.2", "0.1 1*", "2*" }) {
        BOOST_CHECK_THROW(sigmaArrayDeck(std::string{ "SIGMA\n " } + values + " /\n"), Opm::OpmInputError);
    }

    // Also in a single-porosity deck, which does not use SIGMA.
    BOOST_CHECK_THROW(singlePorositySigmaDeck("SIGMA\n 3*0.1 /\n"), Opm::OpmInputError);
}

BOOST_AUTO_TEST_CASE(DefaultedSigmaValueGivesNoCoupling) {
    // A defaulted SIGMA value is taken as 0: on a 2x1x2 deck, SIGMA 1*
    // leaves the grid without coupling, and a warning says that the value is
    // defaulted.
    const auto deckData = [](const std::string& sigma) {
        return std::string{
            "RUNSPEC\n"
            "OIL\nWATER\n"
            "DIMENS\n 2 1 2 /\n"
            "DUALPORO\n"
            "GRID\n"
            "DX\n 4*100 /\n"
            "DY\n 4*100 /\n"
            "DZ\n 4*10 /\n"
            "TOPS\n 4*2000 /\n"
            "PORO\n 2*0.20 2*0.01 /\n"
            "PERMX\n 2*1.0 2*1000.0 /\n"
            "SIGMA\n "
        } + sigma + " /\n";
    };

    const Opm::EclipseState es{ Opm::Parser{}.parseString(deckData("1*")) };
    const auto& sigmav = es.fieldProps().get_double("SIGMAV");
    BOOST_REQUIRE_EQUAL(sigmav.size(), 4U);
    for (const auto value : sigmav) {
        BOOST_CHECK_EQUAL(value, 0.0);
    }
    BOOST_CHECK(es.getInputNNC().input().empty());

    BOOST_CHECK_EQUAL(warningsBuilding(deckData("1*")), 1U);
    BOOST_CHECK_EQUAL(warningsBuilding(deckData("")), 1U);
    BOOST_CHECK_EQUAL(warningsBuilding(deckData("0.1")), 0U);
}

BOOST_AUTO_TEST_CASE(SigmaListMessageGivesTheCount) {
    // The parser's message names SIGMA and gives the number of values.
    BOOST_CHECK_EXCEPTION(sigmaArrayDeck("SIGMA\n 3*0.1 /\n"),
                          Opm::OpmInputError,
                          [](const Opm::OpmInputError& e)
                          {
                              return std::string{ e.what() }.find("Record contains too many items in keyword "
                                                                  "SIGMA. Expected 1 items, found 3.")
                                  != std::string::npos;
                          });
}

BOOST_AUTO_TEST_CASE(SigmaListWithExtraDataIgnoredTakesTheFirstValue) {
    // A parse context that ignores extra data keeps the first value of a
    // list, as for any other keyword that takes one item.
    Opm::ParseContext parseContext;
    parseContext.update(Opm::ParseContext::PARSE_EXTRA_DATA, Opm::InputErrorAction::IGNORE);
    Opm::ErrorGuard errors;
    const auto deck = Opm::Parser{}.parseString("RUNSPEC\n"
                                                "OIL\nWATER\n"
                                                "DIMENS\n 3 1 2 /\n"
                                                "DUALPORO\n"
                                                "GRID\n"
                                                "DX\n 6*100 /\n"
                                                "DY\n 6*100 /\n"
                                                "DZ\n 6*10 /\n"
                                                "TOPS\n 6*2000 /\n"
                                                "PORO\n 3*0.20 3*0.01 /\n"
                                                "PERMX\n 3*1.0 3*1000.0 /\n"
                                                "SIGMA\n 0.1 0.2 /\n",
                                                parseContext, errors);
    const Opm::EclipseState es{ deck };
    const auto& sigmav = es.fieldProps().get_double("SIGMAV");
    BOOST_REQUIRE_EQUAL(sigmav.size(), 6U);
    for (const auto value : sigmav) {
        BOOST_CHECK_CLOSE(value, 0.1, 1e-10);
    }
}

BOOST_AUTO_TEST_CASE(SigmaValueFillsEveryCell) {
    // One SIGMA value fills SIGMAV in every cell, matrix and fracture.
    const Opm::EclipseState es{ sigmaArrayDeck("SIGMA\n 0.1 /\n") };

    const auto& sigmav = es.fieldProps().get_double("SIGMAV");
    BOOST_REQUIRE_EQUAL(sigmav.size(), 6U);
    for (const auto value : sigmav) {
        BOOST_CHECK_CLOSE(value, 0.1, 1e-10);
    }
}

BOOST_AUTO_TEST_CASE(NegativeSigmaIsRefused) {
    // A negative SIGMA value stops the input.
    BOOST_CHECK_EXCEPTION(Opm::EclipseState{ sigmaArrayDeck("SIGMA\n -0.1 /\n") },
                          Opm::OpmInputError,
                          [](const Opm::OpmInputError& e)
                          {
                              return std::string{ e.what() }.find("The SIGMA value cannot be negative.")
                                  != std::string::npos;
                          });
}

BOOST_AUTO_TEST_CASE(SigmaValueWithoutDualPorosityIsAccepted) {
    // One SIGMA value in a single-porosity deck does not stop the input; that
    // run does not use SIGMA, so SIGMAV stays unset.
    const Opm::EclipseState es{ singlePorositySigmaDeck("SIGMA\n 0.1 /\n") };
    BOOST_CHECK(!es.fieldProps().has_double("SIGMAV"));
}

BOOST_AUTO_TEST_CASE(DzmtrxFillsTheCellsDzmtrxvLeavesUnset) {
    // The whole-grid block height DZMTRX fills DZMTRXV, and a cell that the
    // deck sets through DZMTRXV keeps its value.
    const Opm::EclipseState es{ sigmaArrayDeck("DZMTRX\n 5.0 /\n"
                                               "EQUALS\n"
                                               " 'DZMTRXV' 8.0 3 3 1 1 1 1 /\n"
                                               "/\n") };

    const auto& dzmtrxv = es.fieldProps().get_double("DZMTRXV");
    BOOST_REQUIRE_EQUAL(dzmtrxv.size(), 6U);
    BOOST_CHECK_CLOSE(dzmtrxv[0], 5.0, 1e-10);     // from DZMTRX
    BOOST_CHECK_CLOSE(dzmtrxv[1], 5.0, 1e-10);     // from DZMTRX
    BOOST_CHECK_CLOSE(dzmtrxv[2], 8.0, 1e-10);     // set by EQUALS
    BOOST_CHECK_CLOSE(dzmtrxv[3], 5.0, 1e-10);     // fracture cell, from DZMTRX
}

BOOST_AUTO_TEST_CASE(DzmtrxAndDzmtrxvInputErrors) {
    // DZMTRX takes one value; neither a DZMTRX nor a DZMTRXV value may be
    // negative, and a negative DZMTRXV value names its cell as (I, J, K) and
    // the keyword that set it.
    const auto refusedWith = [](const std::string& gridKeywords, const std::string& text)
    {
        BOOST_CHECK_EXCEPTION(Opm::EclipseState{ sigmaArrayDeck(gridKeywords) },
                              Opm::OpmInputError,
                              [&text](const Opm::OpmInputError& e)
                              {
                                  return std::string{ e.what() }.find(text) != std::string::npos;
                              });
    };

    refusedWith("DZMTRX\n 2*5.0 /\n", "DZMTRX takes one value for the whole grid, not 2");
    refusedWith("DZMTRX\n -1.0 /\n", "The DZMTRX value cannot be negative");
    refusedWith("DZMTRXV\n 4*1.0 -2.0 1.0 /\n", "cell (2, 1, 2) has -2");
    refusedWith("DZMTRXV\n 4*1.0 -2.0 1.0 /\n", "Problem with keyword DZMTRXV");
    refusedWith("DZMTRX\n 5.0 /\n"
                "EQUALS\n 'DZMTRXV' -3.0 1 1 1 1 1 1 /\n/\n", "Problem with keyword EQUALS");
    refusedWith("DZMTRXV\n 6*5.0 /\n"
                "MULTIPLY\n 'DZMTRXV' -1.0 2 2 1 1 1 1 /\n/\n", "Problem with keyword MULTIPLY");
    refusedWith("DZMTRXV\n 6*5.0 /\n"
                "MULTIPLY\n 'DZMTRXV' -1.0 2 2 1 1 1 1 /\n/\n", "cell (2, 1, 1) has -5");
    refusedWith("DZMTRXV\n 6*5.0 /\n"
                "EQUALREG\n 'DZMTRXV' -3.0 1 M /\n/\n", "Problem with keyword EQUALREG");
    refusedWith("DZMTRXV\n 6*5.0 /\n"
                "EQUALREG\n 'DZMTRXV' -3.0 1 M /\n/\n", "the last keyword that sets DZMTRXV");
}

BOOST_AUTO_TEST_CASE(DzmtrxvOnTheMatrixHalfOnly) {
    // A block height given for the matrix cells only gives a complete DZMTRXV:
    // the cells the deck does not set have height 0.
    const Opm::EclipseState es{ sigmaArrayDeck("EQUALS\n"
                                               " 'DZMTRXV' 8.0 1 3 1 1 1 1 /\n"
                                               "/\n") };

    BOOST_REQUIRE(es.fieldProps().has_double("DZMTRXV"));
    const auto& dzmtrxv = es.fieldProps().get_double("DZMTRXV");
    BOOST_REQUIRE_EQUAL(dzmtrxv.size(), 6U);
    for (std::size_t cell = 0; cell < 3; ++cell) {
        BOOST_CHECK_CLOSE(dzmtrxv[cell], 8.0, 1e-10);     // matrix, set by EQUALS
    }
    for (std::size_t cell = 3; cell < 6; ++cell) {
        BOOST_CHECK_EQUAL(dzmtrxv[cell], 0.0);            // fracture, not set
    }
}

BOOST_AUTO_TEST_CASE(DPGRIDCopiesDefaultedProperties) {
    // Properties given for the matrix half only follow onto the fracture
    // twins; explicitly-supplied fracture values are kept.
    const std::string deckData =
        "RUNSPEC\n"
        "OIL\nWATER\n"
        "DIMENS\n 2 1 2 /\n"
        "DUALPORO\n"
        "GRID\n"
        "DPGRID\n"
        "DX\n 4*100 /\n"
        "DY\n 4*100 /\n"
        "DZ\n 4*10 /\n"
        "TOPS\n 4*2000 /\n"
        "PERMX\n 5.0 7.0 2* /\n"          // fracture half defaulted -> copied
        "PORO\n 0.20 0.20 0.01 0.01 /\n"  // fracture given -> kept
        "\n";
    auto deck = Opm::Parser{}.parseString(deckData);
    Opm::EclipseState es(deck);
    const auto& fpm = es.fieldProps();

    const auto& permx_si = fpm.get_double("PERMX");
    // PERMX is stored in SI internally; compare fracture vs matrix twins.
    BOOST_CHECK_CLOSE(permx_si[2], permx_si[0], 1e-10);
    BOOST_CHECK_CLOSE(permx_si[3], permx_si[1], 1e-10);
    BOOST_CHECK_GT(permx_si[1], permx_si[0]);   // 7 > 5 preserved

    const auto& poro = fpm.get_double("PORO");
    BOOST_CHECK_CLOSE(poro[2], 0.01, 1e-10);    // explicit fracture value kept
    BOOST_CHECK_CLOSE(poro[0], 0.20, 1e-10);
}

namespace {

// ZMF of a three-component 4x1x1 grid whose third cell is inactive.  The
// SOLUTION section is supplied by the caller.
std::vector<double> activeZMF(const std::string& solution)
{
    const auto deck = Opm::Parser{}.parseString(R"(
RUNSPEC
OIL
GAS
DIMENS
 4 1 1 /
COMPS
 3 /
GRID
DX
 4*10 /
DY
 4*10 /
DZ
 4*1 /
TOPS
 4*2000 /
ACTNUM
 1 1 0 1 /
PORO
 4*0.2 /
SOLUTION
)" + solution);

    Opm::EclipseGrid grid(deck);
    BOOST_REQUIRE_EQUAL(grid.getNumActive(), 3U);

    const Opm::Runspec runspec(deck);
    const Opm::FieldPropsManager fpm(deck, runspec.phases(), grid,
                                     Opm::TableManager(), runspec.numComps());

    return fpm.get_double("ZMF");
}

// Component-major over the active cells: the first component of each
// active cell, then the second, then the third.
void checkActiveZMF(const std::vector<double>& zmf)
{
    const auto expected = std::vector<double> {
        0.10, 0.20, 0.40,
        0.30, 0.50, 0.35,
        0.60, 0.30, 0.25,
    };

    BOOST_REQUIRE_EQUAL(zmf.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        BOOST_CHECK_CLOSE(zmf[i], expected[i], 1e-10);
    }
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(ZMFSkipsInactiveCells) {
    checkActiveZMF(activeZMF(R"(
ZMF
 0.10 0.20 0.30 0.40
 0.30 0.50 0.60 0.35
 0.60 0.30 0.10 0.25 /
)"));
}

BOOST_AUTO_TEST_CASE(ZMFInBoxes) {
    // Both boxes are smaller than the grid, and the second one holds the
    // inactive cell.
    checkActiveZMF(activeZMF(R"(
BOX
 1 2 1 1 1 1 /
ZMF
 0.10 0.20
 0.30 0.50
 0.60 0.30 /
BOX
 3 4 1 1 1 1 /
ZMF
 0.30 0.40
 0.60 0.35
 0.10 0.25 /
ENDBOX
)"));
}

namespace {

// A 3x2x1 grid in two saturation regions: SATNUM is 1 in the first row of
// cells and 2 in the second.  The water tables end at saturations 0.93 and
// 0.852, the table values of SWU.  The BOX keywords below hold the cells
// 1-2 of both rows, that is the cells 0, 1, 3 and 4.
std::string satfuncBoxDeck(const std::string& grid, const std::string& props)
{
    return R"(RUNSPEC
OIL
WATER
TABDIMS
 2 /
DIMENS
 3 2 1 /
GRID
DXV
 3*1 /
DYV
 2*1 /
DZV
 1 /
TOPS
 6*100 /
PERMX
 6*100 /
PORO
 6*0.2 /
)" + grid + R"(
PROPS
SWOF
 0.1   0.0  1.0  0.0
 0.93  1.0  0.0  0.0 /
 0.0   0.0  1.0  0.0
 0.852 1.0  0.0  0.0 /
)" + props + R"(
REGIONS
SATNUM
 3*1 3*2 /
)";
}

// Values of a double keyword, and the warnings logged while the field
// properties are built.
std::pair<std::vector<double>, std::size_t>
doubleWithWarnings(const std::string& deckData, const std::string& keyword)
{
    const auto deck = Parser{}.parseString(deckData);
    EclipseGrid grid(deck);
    const TableManager tables(deck);

    auto counter = std::make_shared<CounterLog>(Log::MessageType::Warning);
    OpmLog::addBackend("SATFUNC_BOX_COUNTER", counter);
    const FieldPropsManager fpm(deck, Phases{true, false, true}, grid, tables);
    OpmLog::removeBackend("SATFUNC_BOX_COUNTER");

    return { fpm.get_double(keyword), counter->numMessages(Log::MessageType::Warning) };
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(SatfuncShortBoxTakesTableValues) {
    // Three values for four cells: the last box cell (region 2) is
    // defaulted and takes the table value.
    const auto [swu, warnings] = doubleWithWarnings(satfuncBoxDeck("", R"(
BOX
 1 2 1 2 1 1 /
SWU
 0.95 0.95 0.95 /
ENDBOX
)"), "SWU");

    const auto expected = std::vector<double> {
        0.95, 0.95, 0.93,
        0.95, 0.852, 0.852,
    };
    BOOST_CHECK_EQUAL_COLLECTIONS(swu.begin(), swu.end(), expected.begin(), expected.end());
    BOOST_CHECK_EQUAL(warnings, 1U);
}

BOOST_AUTO_TEST_CASE(SatfuncShortArrayWithoutBoxThrows) {
    // Without a BOX the array must cover the whole grid.
    const auto deck = Parser{}.parseString(satfuncBoxDeck("", R"(
SWU
 0.95 0.95 0.95 /
)"));
    EclipseGrid grid(deck);
    BOOST_CHECK_THROW(FieldPropsManager(deck, Phases{true, false, true}, grid, TableManager{deck}),
                      std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(SatfuncDefaultedEntryTakesTableValue) {
    // The second box cell (region 1) is set by the first SWU, then
    // defaulted.  It takes the table value, the cells outside the box keep
    // the first SWU.
    const auto [swu, warnings] = doubleWithWarnings(satfuncBoxDeck("", R"(
SWU
 6*0.5 /
BOX
 1 2 1 2 1 1 /
SWU
 0.95 1* 0.95 0.95 /
ENDBOX
)"), "SWU");

    const auto expected = std::vector<double> {
        0.95, 0.93, 0.5,
        0.95, 0.95, 0.5,
    };
    BOOST_CHECK_EQUAL_COLLECTIONS(swu.begin(), swu.end(), expected.begin(), expected.end());
    BOOST_CHECK_EQUAL(warnings, 1U);

    // The same for a short box after EQUALS.
    const auto [swu2, warnings2] = doubleWithWarnings(satfuncBoxDeck("", R"(
EQUALS
 SWU 0.5 /
/
BOX
 1 2 1 2 1 1 /
SWU
 0.95 0.95 0.95 /
ENDBOX
)"), "SWU");

    const auto expected2 = std::vector<double> {
        0.95, 0.95, 0.5,
        0.95, 0.852, 0.5,
    };
    BOOST_CHECK_EQUAL_COLLECTIONS(swu2.begin(), swu2.end(), expected2.begin(), expected2.end());
    BOOST_CHECK_EQUAL(warnings2, 1U);
}

BOOST_AUTO_TEST_CASE(NonSatfuncShortBoxThrowsDefaultedEntryKeepsValue) {
    // Other keywords still need one value per box cell ...
    const auto deck = Parser{}.parseString(satfuncBoxDeck(R"(
BOX
 1 2 1 2 1 1 /
PORO
 0.25 0.25 0.25 /
ENDBOX
)", ""));
    EclipseGrid grid(deck);
    BOOST_CHECK_THROW(FieldPropsManager(deck, Phases{true, false, true}, grid, TableManager{deck}),
                      std::invalid_argument);

    // ... and a defaulted entry keeps the earlier value.
    const auto [poro, warnings] = doubleWithWarnings(satfuncBoxDeck(R"(
BOX
 1 2 1 2 1 1 /
PORO
 0.25 1* 0.25 0.25 /
ENDBOX
)", ""), "PORO");

    const auto expected = std::vector<double> {
        0.25, 0.2, 0.2,
        0.25, 0.25, 0.2,
    };
    BOOST_CHECK_EQUAL_COLLECTIONS(poro.begin(), poro.end(), expected.begin(), expected.end());
    BOOST_CHECK_EQUAL(warnings, 0U);
}
