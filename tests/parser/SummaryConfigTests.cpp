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

#define BOOST_TEST_MODULE SummaryConfigTests

#include <boost/test/unit_test.hpp>

#include <opm/common/utility/OpmInputError.hpp>

#include <opm/io/eclipse/SummaryNode.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/SummaryConfig/SummaryConfig.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/InputErrorAction.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <fmt/format.h>

using namespace Opm;

namespace {

Deck createDeck_no_wells(const std::string& summary)
{
    const auto header = std::string { R"(RUNSPEC
START             -- 0
10 MAI 2007 /

DIMENS
 10 10 10 /
REGDIMS
  3/
GRID
DXV
  10*400 /
DYV
  10*400 /
DZV
  10*400 /
DEPTHZ
  121*2202 /
PERMX
  1000*0.25 /
COPY
  PERMX PERMY /
  PERMX PERMZ /
/
PORO
  1000*0.15 /
REGIONS
FIPNUM
200*1 300*2 500*3 /
SUMMARY
)" };

    return Parser{}.parseString(header + summary);
}

Deck createDeck(const std::string& summary)
{
    const auto header = std::string { R"(RUNSPEC
OIL
GAS
WATER
START             -- 0
10 MAI 2007 /

DIMENS
 10 10 10 /
REGDIMS
  3 3 /
AQUDIMS
4 4 1* 1* 3 200 1* 1* /
GRID
DXV
   10*400 /
DYV
   10*400 /
DZV
   10*400 /
BOX
   1 10 1 10 1 1 /
TOPS
   100*2202 /
ENDBOX
PERMX
  1000*0.25 /
COPY
  PERMX PERMY /
  PERMX PERMZ /
/
PORO
   1000*0.15 /
AQUNUM
  4       1 1 1      15000  5000  0.3  30  2700  / aq cell
  5       2 1 1     150000  9000  0.3  30  2700  / aq cell
  6       3 1 1     150000  9000  0.3  30  2700  / aq cell
  7       4 1 1     150000  9000  0.3  30  2700  / aq cell
/
AQUCON
-- #    I1 I2  J1 J2   K1  K2    Face
   4    1  1    3  5    9  10   'I-'    / connecting cells
   5    2  2    3  5    9  10   'I-'    / connecting cells
   6    3  3    3  5    9  10   'I-'    / connecting cells
   7    4  4    3  5    9  10   'I-'    / connecting cells
/
REGIONS
FIPNUM
200*1 300*2 500*3 /
FIPREG
200*10 300*20 500*30 /
FIPXYZ
200*2 300*3 500*1 /
SOLUTION
AQUCT
1    2040     1*    1000   .3    3.0e-5     1330     10     360.0   1   1* /
2    2040     1*    1000   .3    3.0e-5     1330     10     360.0   1   1* /
3    2040     1*    1000   .3    3.0e-5     1330     10     360.0   1   1* /
/
AQUANCON
1     1   10      2   10    10  10   'I-'      0.88      1  /
2     9   10     10    10    10  10   'I+'      0.88      1  /
3     9   9      8    10    8   9   'I+'      0.88      1  /
/
SCHEDULE
WELSPECS
     'W_1'        'OP'   1   1  3.33       'OIL'  7* /
     'WX2'        'OP'   2   2  3.33       'OIL'  7* /
     'W_3'        'OP'   2   5  3.92       'OIL'  7* /
     'PRODUCER' 'G'   5  5 2000 'GAS'     /
/
COMPDAT
'PRODUCER'   5  5  1  1 'OPEN' 1* -1  0.5  /
'W_1'   3    7    2    2      'OPEN'  1*          *      0.311   4332.346  2*         'X'     22.123 /
'W_1'   2    2    1    1      /
'W_1'   2    2    2    2      /
'WX2'   2    2    1    1      /
/

COMPLUMP
W_1 3 7 2 2 2 /
W_1 2 2 2 2 2 /
W_1 2 2 1 1 4 /
/

SUMMARY
)" };

    return Parser{}.parseString(header + summary);
}

std::vector<std::string> sorted_names(const SummaryConfig& summary)
{
    std::vector<std::string> ret;

    for (const auto& x : summary) {
        const auto& wgname = x.namedEntity();

        if (! wgname.empty()) {
            ret.push_back(wgname);
        }
    }

    std::ranges::sort(ret);

    return ret;
}

std::vector<std::string> sorted_keywords(const SummaryConfig& summary)
{
    std::vector<std::string> ret;

    std::ranges::transform(summary, std::back_inserter(ret),
                           [](const auto& x) { return x.keyword(); });

    std::ranges::sort(ret);

    return ret;
}

std::vector<std::string> sorted_key_names(const SummaryConfig& summary)
{
    std::vector<std::string> ret;

    std::ranges::transform(summary, std::back_inserter(ret),
                           [](const auto& x) { return x.uniqueNodeKey(); });

    std::ranges::sort(ret);

    return ret;
}

SummaryConfig createSummary(const std::string&  input,
                            const ParseContext& parseContext = ParseContext{})
{
    const auto deck = createDeck(input);
    const auto state = EclipseState { deck };

    auto errors = ErrorGuard {};

    const auto schedule = Schedule {
        deck, state, parseContext, errors,
        std::make_shared<Python>()
    };

    return {
        deck, schedule, state.fieldProps(),
        state.aquifer(), parseContext, errors
    };
}

// Deck with two groups and a well list, '*WL_PR', of one well from each
// group.  An ACTIONX block refers to a well list, '*WL_A', which is created
// only in a later report step and a UDQ refers to the well list '*WL_PR'.
std::string wlistDeck(const std::string& summary)
{
    return std::string { R"(RUNSPEC
START
  21 SEP 2020 /

DIMENS
  3 3 1 /

OIL
WATER
GAS

WELLDIMS
  4 4 4 4 /

ACTDIMS
  4 40 20 20 /

UDQDIMS
  10* 'Y' /

GRID

DXV
  3*100.0 /

DYV
  3*100.0 /

DZV
  5.0 /

DEPTHZ
  16*2000.0 /

PORO
  9*0.15 /

PERMX
  9*100.0 /

COPY
  PERMX PERMY /
  PERMX PERMZ /
/

SUMMARY
)" } + summary + R"(
SCHEDULE

GRUPTREE
  'G1' 'FIELD' /
  'G2' 'FIELD' /
/

WELSPECS
  'P1' 'G1' 1 1 1* 'OIL' /
  'P2' 'G2' 2 2 1* 'OIL' /
  'P3' 'G2' 3 3 1* 'OIL' /
/

COMPDAT
  'P1' 1 1 1 1 'OPEN' 1* 1* 0.5 /
  'P2' 2 2 1 1 'OPEN' 1* 1* 0.5 /
  'P3' 3 3 1 1 'OPEN' 1* 1* 0.5 /
/

WLIST
  '*WL_PR' 'NEW' 'P1' 'P2' /
/

UDQ
DEFINE FUGPR_T1 GGPR '*WL_PR' /
/

ACTIONX
  'ACT1' 10 1 /
  GGOR '*WL_A' > 1000.0 /
/

WELOPEN
  'P3' 'SHUT' /
/

ENDACTIO

TSTEP
  10 /

WLIST
  '*WL_A' 'NEW' 'P3' /
/

TSTEP
  10 /

END
)";
}

struct WListCase
{
    explicit WListCase(const std::string&  summary,
                       const ParseContext& parseContext = ParseContext{})
        : deck     { Parser{}.parseString(wlistDeck(summary)) }
        , es       { deck }
        , schedule { deck, es, parseContext, errors, std::make_shared<const Python>() }
        , smry     { deck, schedule, es.fieldProps(), es.aquifer(), parseContext, errors }
    {}

    ErrorGuard    errors{};
    Deck          deck;
    EclipseState  es;
    Schedule      schedule;
    SummaryConfig smry;
};

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(wells_all) {
    const auto input = "WWCT\n/\n";
    const auto summary = createSummary( input );

    const auto wells = { "PRODUCER", "WX2", "W_1", "W_3" };
    const auto names = sorted_names( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            wells.begin(), wells.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(WSTATE) {
    const auto input = "WSTAT\n/\n";
    const auto summary = createSummary( input );

    const auto wells = { "PRODUCER", "WX2", "W_1", "W_3" };
    for (const auto& well : wells)
        BOOST_CHECK(summary.hasSummaryKey(fmt::format("WSTAT:{}", well)));
}


BOOST_AUTO_TEST_CASE(EMPTY) {
    auto deck = createDeck_no_wells( "" );
    auto python = std::make_shared<Python>();
    EclipseState state( deck );
    Schedule schedule(deck, state, python);
    SummaryConfig conf(deck, schedule, state.fieldProps(), state.aquifer());
    BOOST_CHECK_EQUAL( conf.size(), 0U );
}

BOOST_AUTO_TEST_CASE(wells_missingI) {
    auto python = std::make_shared<Python>();
    ParseContext parseContext;
    ErrorGuard errors;
    const auto input = "WWCT\n/\n";
    auto deck = createDeck_no_wells( input );
    parseContext.update(ParseContext::SUMMARY_UNKNOWN_WELL, InputErrorAction::THROW_EXCEPTION);
    EclipseState state( deck );
    Schedule schedule(deck, state, parseContext, errors, python );
    BOOST_CHECK_NO_THROW(SummaryConfig(deck, schedule, state.fieldProps(), state.aquifer(), parseContext, errors));
}


BOOST_AUTO_TEST_CASE(wells_select) {
    const auto input = "WWCT\n'W_1' 'WX2' /\n";
    const auto summary = createSummary( input );
    const auto wells = { "WX2", "W_1" };
    const auto names = sorted_names( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            wells.begin(), wells.end(),
            names.begin(), names.end() );

    BOOST_CHECK_EQUAL( summary.size(), 2U );
}

BOOST_AUTO_TEST_CASE(groups_all) {
    const auto summary = createSummary( "GWPR \n /\n" );
    const auto groups = { "G", "OP" };
    const auto names = sorted_names( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS( groups.begin(), groups.end(),
                                   names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(wells_pattern) {
    const auto input = "WWCT\n'W*' /\n";
    const auto summary = createSummary( input );
    const auto wells = { "WX2", "W_1", "W_3" };
    const auto names = sorted_names( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            wells.begin(), wells.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(fields) {
    const auto input = "FOPT\n";
    const auto summary = createSummary( input );
    const auto keywords = { "FOPT" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(tracer) {
    const auto input = "FTIRSEA\n WTICSEA\n'W_1'/\n WTPRSEA\n'W_3' 'WX2'/\n";
    const auto summary = createSummary( input );
    const auto keywords = { "FTIRSEA", "WTICSEA", "WTPRSEA", "WTPRSEA" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(field_oil_efficiency) {
    const auto input = "FOE\n";
    const auto summary = createSummary( input );

    BOOST_CHECK_EQUAL( true , summary.hasKeyword( "FOE"));
}

BOOST_AUTO_TEST_CASE(field_gas_efficiency) {
    const auto input = "FGE\n";
    const auto summary = createSummary( input );

    BOOST_CHECK_EQUAL( true , summary.hasKeyword( "FGE"));
    BOOST_CHECK( summary.require3DField( "GIP" ));
}

BOOST_AUTO_TEST_CASE(region_efficiency) {
    const auto input = "ROE\n"
                       "1 2 /\n"
                       "RGE\n"
                       "/\n";

    const auto summary = createSummary( input );
    const auto keywords = { "RGE", "RGE", "RGE", "ROE", "ROE" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(blocks) {
    const auto input = "BPR\n"
                       "3 3 6 /\n"
                       "4 3 6 /\n"
                       "/";
    const auto summary = createSummary( input );
    const auto keywords = { "BPR", "BPR" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(aquifer) {
    const auto input = R"(
ALQR      -- This is completely ignored
   'ALQ1' 'ALQ2' /
AAQR
 1 2 /
AAQT
 1 /
AAQP
 1  2 3/
)";
    const auto summary = createSummary( input );
    const auto keywords = { "AAQP", "AAQP", "AAQP", "AAQR", "AAQR", "AAQT" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(regions) {
    const auto input = "ROIP\n"
                       "1 2 3 /\n"
                       "RWIP\n"
                       "/\n"
                       "RGIP\n"
                       "1 2 /\n";

    const auto summary = createSummary( input );
    const auto keywords = { "RGIP", "RGIP",
                    "ROIP", "ROIP", "ROIP",
                    "RWIP", "RWIP", "RWIP" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE(region2region)
{
    const auto summary = createSummary(R"(ROFT
1 2/
/
ROFT+
1 2/
/
ROFT-
1 2/
/
ROFR
1 2/
/
ROFR+
1 2/
/
ROFR-
1 2/
/
ROFTL
1 2/
/
ROFTG
1 2/
/
RGFT
1 2/
/
RGFT+
1 2/
/
RGFT-
1 2/
/
RGFR
1 2/
/
RGFR+
1 2/
/
RGFR-
1 2/
/
RGFTL
1 2 /
/
RGFTG
1 2 /
/
RWFT
2 3 /
/
RWFT+
2 3 /
/
RWFT-
2 3 /
/
RWFR
2 3 /
/
RWFR+
2 3 /
/
RWFR-
2 3 /
/
)");

    {
        const auto expect_kw = std::vector<std::string> {
            "ROFT", "ROFT+", "ROFT-", "ROFR", "ROFR+", "ROFR-", "ROFTL", "ROFTG",
            "RGFT", "RGFT+", "RGFT-", "RGFR", "RGFR+", "RGFR-", "RGFTL", "RGFTG",
            "RGFT", "RGFT+", "RGFT-", "RGFR", "RGFR+", "RGFR-",
        };

        for (const auto& kw : expect_kw) {
            BOOST_CHECK_MESSAGE(summary.hasKeyword(kw),
                                "SummaryConfig MUST have keyword '" << kw << "'");
        }
    }

    {
        const auto kw = summary.keywords("ROFT");
        BOOST_REQUIRE_EQUAL(kw.size(), std::size_t{1});

        BOOST_CHECK_MESSAGE(kw[0].namedEntity().empty(),
                            "ROFT vector must NOT have an associated named entity");

        BOOST_CHECK_MESSAGE(kw[0].type() == SummaryConfigNode::Type::Total,
                            "ROFT must be a Cumulative Total");

        BOOST_CHECK_MESSAGE(kw[0].category() == SummaryConfigNode::Category::Region,
                            "ROFT must be a Region vector");

        const auto expect_number = 393'217; // 1 2

        BOOST_CHECK_EQUAL(kw.front().number(), expect_number);
    }

    {
        const auto kw = summary.keywords("RGFR-");
        BOOST_REQUIRE_EQUAL(kw.size(), std::size_t{1});

        BOOST_CHECK_MESSAGE(kw[0].namedEntity().empty(),
                            "RGFR- vector must NOT have an associated named entity");

        BOOST_CHECK_MESSAGE(kw[0].type() == SummaryConfigNode::Type::Rate,
                            "RGFR- must be a Rate");

        BOOST_CHECK_MESSAGE(kw[0].category() == SummaryConfigNode::Category::Region,
                            "RGFR- must be a Region vector");

        const auto expect_number = 393'217; // 1 2

        BOOST_CHECK_EQUAL(kw.front().number(), expect_number);
    }

    {
        const auto kw = summary.keywords("ROFTG");
        BOOST_REQUIRE_EQUAL(kw.size(), std::size_t{1});

        BOOST_CHECK_MESSAGE(kw[0].namedEntity().empty(),
                            "ROFTG vector must NOT have an associated named entity");

        BOOST_CHECK_MESSAGE(kw[0].type() == SummaryConfigNode::Type::Total,
                            "ROFTG must be a Cumulative Total");

        BOOST_CHECK_MESSAGE(kw[0].category() == SummaryConfigNode::Category::Region,
                            "ROFTG must be a Region vector");

        const auto expect_number = 393'217; // 1 2

        BOOST_CHECK_EQUAL(kw.front().number(), expect_number);
    }
}

BOOST_AUTO_TEST_CASE(Region_to_Region_Excluded_IxPairs)
{
    const auto summary = []()
    {
        const auto input = std::string { R"(ROFT
1 2/
3 4/ -- Region 4 out of bounds
3 1/
8 1/ -- Region 8 out of bounds
2 3/
/
RGFT
5 6/ -- Regions 5 and 6 both out of bounds
7 8/ -- Regions 7 and 8 both out of bounds
/
)" };

        auto parseContext = ParseContext{};
        parseContext.update(ParseContext::SUMMARY_REGION_TOO_LARGE,
                            InputErrorAction::IGNORE);

        return createSummary(input, parseContext);
    }();

    BOOST_REQUIRE_MESSAGE(summary.hasKeyword("ROFT"),
                          R"(SummaryConfig MUST have "ROFT" summary nodes)");

    {
        // NUM = r1 + (1<<15)*(r2 + 10)
        const auto expect = std::array {
            393217,             // 1 2
            360451,             // 3 1
            425986,             // 2 3
        };

        const auto roft_nodes = summary.keywords("ROFT");

        auto roft = std::vector<int>(roft_nodes.size());
        std::ranges::transform(roft_nodes, roft.begin(),
                               [](const auto& node) { return node.number(); });

        BOOST_REQUIRE_EQUAL(roft.size(), std::size_t{3}); // Active records only

        BOOST_CHECK_MESSAGE(std::is_permutation(roft  .begin(), roft  .end(),
                                                expect.begin(), expect.end()),
                            R"(ROFT 'NUMS' must match expected set)");
    }

    BOOST_CHECK_MESSAGE(! summary.hasKeyword("RGFT"),
                        R"(SummaryConfig must NOT have "RGFT" summary nodes)");
}

BOOST_AUTO_TEST_CASE(Region_to_Region_Excluded_IxPairs_Throw)
{
    const auto input = std::string { R"(ROFT
42 3/
/
)" };

    auto parseContext = ParseContext{};
    parseContext.update(ParseContext::SUMMARY_REGION_TOO_LARGE,
                        InputErrorAction::THROW_EXCEPTION);

    BOOST_CHECK_THROW(createSummary(input, parseContext), OpmInputError);
}

BOOST_AUTO_TEST_CASE(region2region_unsupported) {
    const auto input = std::string { R"(REFR-
2 3 /
/
RKFT
2 3 /
/
)" };

  ParseContext parseContext;

  parseContext.update(ParseContext::SUMMARY_UNHANDLED_KEYWORD, InputErrorAction::THROW_EXCEPTION);
  BOOST_CHECK_THROW( createSummary(input, parseContext), OpmInputError);
}

BOOST_AUTO_TEST_CASE(completions) {
    const auto input = "CWIR\n" // all specified
                       "'PRODUCER'  /\n"
                       "'WX2' 1 1 1 /\n"
                       "'WX2' 2 2 1 /\n"
                       "/\n"
                       "CWIT\n" // block defaulted
                       "'W_1' /\n"
                       "/\n"
                       "CGIT\n" // well defaulted
                       "* 2 2 1 /\n"
                       "/\n"
                       "CGIR\n" // all defaulted
                       " '*' /\n"
                       "/\n"
                       "CPRL\n" // all defaulted
                       " '*' /\n"
                       "/\n";

    const auto summary = createSummary( input );
    const auto keywords = { "CGIR", "CGIR", "CGIR", "CGIR", "CGIR",
                            "CGIT", "CGIT",
                            "CPRL", "CPRL", "CPRL", "CPRL", "CPRL",
                            "CWIR", "CWIR",
                            "CWIT", "CWIT", "CWIT" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );

}

BOOST_AUTO_TEST_CASE( merge ) {
    const auto input1 = "WWCT\n/\n";
    auto summary1 = createSummary( input1 );

    const auto keywords = { "FOPT", "WWCT", "WWCT", "WWCT", "WWCT" };
    const auto wells = { "PRODUCER", "WX2", "W_1", "W_3" };

    const auto input2 = "FOPT\n";
    const auto summary2 = createSummary( input2 );

    summary1.merge( summary2 );
    const auto kw_names = sorted_keywords( summary1 );
    const auto well_names = sorted_names( summary1 );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            kw_names.begin(), kw_names.end() );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            wells.begin(), wells.end(),
            well_names.begin(), well_names.end() );
}

BOOST_AUTO_TEST_CASE( merge_move ) {
    const auto input = "WWCT\n/\n";
    auto summary = createSummary( input );

    const auto keywords = { "FOPT", "WWCT", "WWCT", "WWCT", "WWCT" };
    const auto wells = { "PRODUCER", "WX2", "W_1", "W_3" };

    summary.merge( createSummary( "FOPT\n" ) );

    const auto kw_names = sorted_keywords( summary );
    const auto well_names = sorted_names( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            kw_names.begin(), kw_names.end() );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            wells.begin(), wells.end(),
            well_names.begin(), well_names.end() );
}

static const auto ALL_keywords = {
        "FAQR",  "FAQRG", "FAQT", "FAQTG", "FGIP", "FGIPG", "FGIPL",
        "FGIR",  "FGIT",  "FGOR", "FGPR",  "FGPT", "FOIP",  "FOIPG",
        "FOIPL", "FOIR",  "FOIT", "FOPR",  "FOPT", "FPR",   "FVIR",
        "FVIT",  "FVPR",  "FVPT", "FWCT",  "FWGR", "FWIP",  "FWIR",
        "FWIT",  "FWPR",  "FWPT",
        "GGIR",  "GGIT",  "GGOR", "GGPR",  "GGPT", "GOIR",  "GOIT",
        "GOPR",  "GOPT",  "GVIR", "GVIT",  "GVPR", "GVPT",  "GWCT",
        "GWGR",  "GWIR",  "GWIT", "GWPR",  "GWPT",
        "WBHP",  "WGIR",  "WGIT", "WGOR",  "WGPR", "WGPT",  "WOIR",
        "WOIT",  "WOPR",  "WOPT", "WPI",   "WTHP", "WVIR",  "WVIT",
        "WVPR",  "WVPT",  "WWCT", "WWGR",  "WWIR", "WWIT",  "WWPR",
        "WWPT",  "WGLIR",
        // ALL will not expand to these keywords yet
        "AAQR",  "AAQRG", "AAQT", "AAQTG"
};


BOOST_AUTO_TEST_CASE(summary_ALL) {

    const auto input = "ALL\n";

    const auto summary = createSummary( input );
    const auto key_names = sorted_key_names( summary );

    std::vector<std::string> all;

    for( std::string keyword: ALL_keywords ) {
        if(keyword[0]=='A' && keyword !="ALL") {
           all.push_back(keyword + ":1");
           all.push_back(keyword + ":2");
           all.push_back(keyword + ":3");
        }
        if(keyword[0]=='F') {
            all.push_back(keyword);
        }
        else if (keyword[0]=='G') {
            auto kn = keyword + ":";
            all.push_back(kn + "G");
            all.push_back(kn + "OP");
        }
        else if (keyword[0]=='W') {
            auto kn = keyword + ":";
            all.push_back(kn + "W_1");
            all.push_back(kn + "WX2");
            all.push_back(kn + "W_3");
            all.push_back(kn + "PRODUCER");
        }
    }

    std::ranges::sort(all);

    BOOST_CHECK_EQUAL_COLLECTIONS(
        all.begin(), all.end(),
        key_names.begin(), key_names.end());

    BOOST_CHECK_EQUAL( true , summary.hasKeyword( "FOPT"));
    BOOST_CHECK_EQUAL( true , summary.hasKeyword( "GGIT"));
    BOOST_CHECK_EQUAL( true , summary.hasKeyword( "WWCT"));

    BOOST_CHECK_EQUAL( false, summary.hasKeyword( "WOPP"));
    BOOST_CHECK_EQUAL( false, summary.hasKeyword( "FOPP"));

    BOOST_CHECK_EQUAL( false , summary.hasKeyword("NO-NOT-THIS"));
}



BOOST_AUTO_TEST_CASE(INVALID_WELL1) {
    ParseContext parseContext;
    const auto input = "CWIR\n"
                       "NEW-WELL /\n"
        "/\n";
    parseContext.updateKey( ParseContext::SUMMARY_UNKNOWN_WELL , InputErrorAction::THROW_EXCEPTION );
    BOOST_CHECK_THROW( createSummary( input , parseContext ) , OpmInputError);

    parseContext.updateKey( ParseContext::SUMMARY_UNKNOWN_WELL , InputErrorAction::IGNORE );
    BOOST_CHECK_NO_THROW( createSummary( input , parseContext ));
}


BOOST_AUTO_TEST_CASE(INVALID_WELL2) {
    ParseContext parseContext;
    const auto input = "WWCT\n"
        " NEW-WELL /\n";
    parseContext.updateKey( ParseContext::SUMMARY_UNKNOWN_WELL , InputErrorAction::THROW_EXCEPTION );
    BOOST_CHECK_THROW( createSummary( input , parseContext ) , OpmInputError);

    parseContext.updateKey( ParseContext::SUMMARY_UNKNOWN_WELL , InputErrorAction::IGNORE );
    BOOST_CHECK_NO_THROW( createSummary( input , parseContext ));
}

BOOST_AUTO_TEST_CASE(UNDEFINED_UDQ_WELL) {
    ParseContext parseContext;
    const auto input = "WUWCT\n"
        "/\n";
    parseContext.updateKey( ParseContext::SUMMARY_UNDEFINED_UDQ, InputErrorAction::THROW_EXCEPTION );
    BOOST_CHECK_THROW( createSummary( input , parseContext ) , OpmInputError);

    parseContext.updateKey( ParseContext::SUMMARY_UNDEFINED_UDQ, InputErrorAction::IGNORE );
    BOOST_CHECK_NO_THROW( createSummary( input , parseContext ));
}




BOOST_AUTO_TEST_CASE(INVALID_GROUP) {
    ParseContext parseContext;
    const auto input = "GWCT\n"
        " NEW-GR /\n";
    parseContext.updateKey( ParseContext::SUMMARY_UNKNOWN_GROUP , InputErrorAction::THROW_EXCEPTION );
    BOOST_CHECK_THROW( createSummary( input , parseContext ) , OpmInputError);

    parseContext.updateKey( ParseContext::SUMMARY_UNKNOWN_GROUP , InputErrorAction::IGNORE );
    BOOST_CHECK_NO_THROW( createSummary( input , parseContext ));
}

BOOST_AUTO_TEST_CASE(GROUP_KEYWORD_WELL_LIST)
{
    const auto cse = WListCase { R"(
GOPR
  '*WL_PR' 'G1' /
GWCT
  '*WL_PR' /
)" };

    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GOPR:*WL_PR"),
                        R"(Summary must configure "GOPR" for well list '*WL_PR')");
    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GOPR:G1"),
                        R"(Summary must configure "GOPR" for group 'G1')");
    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GWCT:*WL_PR"),
                        R"(Summary must configure "GWCT" for well list '*WL_PR')");
    BOOST_CHECK_MESSAGE(! cse.smry.hasSummaryKey("GOPR:G2"),
                        R"(Summary must NOT configure "GOPR" for group 'G2')");

    // The node is a group level node.
    const auto pos = std::ranges::find_if(cse.smry, [](const auto& node)
    { return node.uniqueNodeKey() == "GOPR:*WL_PR"; });

    BOOST_REQUIRE_MESSAGE(pos != cse.smry.end(), R"(Must have "GOPR:*WL_PR")");
    BOOST_CHECK_MESSAGE(pos->category() == SummaryConfigNode::Category::Group,
                        R"("GOPR:*WL_PR" must be a group level vector)");
}

BOOST_AUTO_TEST_CASE(GROUP_KEYWORD_WELL_LIST_DEFINED_IN_ACTIONX)
{
    // '*WL_X' is never created, but could have been created by an ACTIONX
    // block.  Accept the vector, even with a strict error policy.
    auto parseContext = ParseContext{};
    parseContext.update(ParseContext::SUMMARY_UNKNOWN_GROUP, InputErrorAction::THROW_EXCEPTION);

    const auto cse = WListCase { R"(
GOPR
  '*WL_X' /
)", parseContext };

    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GOPR:*WL_X"),
                        R"(Summary must configure "GOPR" for unknown well list '*WL_X')");
}

BOOST_AUTO_TEST_CASE(GROUP_KEYWORD_WELL_LIST_UNSUPPORTED)
{
    const auto input = std::string { R"(
GEFF
  '*WL_PR' /
GMCTP
  '*WL_PR' /
GOPRT
  '*WL_PR' /
)" };

    {
        auto parseContext = ParseContext{};
        parseContext.update(ParseContext::SUMMARY_UNHANDLED_KEYWORD, InputErrorAction::THROW_EXCEPTION);

        BOOST_CHECK_THROW(WListCase(input, parseContext), OpmInputError);
    }

    {
        auto parseContext = ParseContext{};
        parseContext.update(ParseContext::SUMMARY_UNHANDLED_KEYWORD, InputErrorAction::IGNORE);

        const auto cse = WListCase { input, parseContext };

        for (const auto* key : { "GEFF:*WL_PR", "GMCTP:*WL_PR", "GOPRT:*WL_PR" }) {
            BOOST_CHECK_MESSAGE(! cse.smry.hasSummaryKey(key),
                                "Summary must NOT configure " << key);
        }
    }
}

BOOST_AUTO_TEST_CASE(GROUP_KEYWORD_INVALID_WELL_LIST_NAME)
{
    // None of these are well list names, so they are missing groups.
    for (const auto* name : { "'*wl_pr'", "'*WL*'", "'*WL_PROD1'" }) {
        const auto input = fmt::format("GOPR\n  {} /\n", name);

        {
            auto parseContext = ParseContext{};
            parseContext.update(ParseContext::SUMMARY_UNKNOWN_GROUP, InputErrorAction::THROW_EXCEPTION);

            BOOST_CHECK_THROW(WListCase(input, parseContext), OpmInputError);
        }

        {
            auto parseContext = ParseContext{};
            parseContext.update(ParseContext::SUMMARY_UNKNOWN_GROUP, InputErrorAction::IGNORE);

            const auto cse = WListCase { input, parseContext };
            BOOST_CHECK_MESSAGE(cse.smry.size() == std::size_t{0},
                                "Summary must not configure vector for " << name);
        }
    }
}

BOOST_AUTO_TEST_CASE(REQUISITE_UDQ_ACTIONX_WELL_LIST)
{
    auto cse = WListCase { "FOPR\n" };

    BOOST_CHECK_MESSAGE(! cse.smry.hasSummaryKey("GGPR:*WL_PR"),
                        R"(Summary must NOT initially configure "GGPR:*WL_PR")");

    const auto newNodes = cse.smry
        .registerRequisiteUDQorActionSummaryKeys({ "GGPR", "GGOR" }, cse.es, cse.schedule);

    // UDQ: DEFINE FUGPR_T1 GGPR '*WL_PR'
    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GGPR:*WL_PR"),
                        R"(UDQ must configure "GGPR:*WL_PR")");

    // ACTIONX: GGOR '*WL_A' > 1000.0
    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GGOR:*WL_A"),
                        R"(ACTIONX must configure "GGOR:*WL_A")");

    // Bare keyword expansion over the run's groups is unchanged.
    for (const auto* key : { "GGPR:G1", "GGPR:G2", "GGPR:FIELD", "GGOR:G1" }) {
        BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey(key),
                            "Requisite keys must configure " << key);
    }

    // No cross product of keywords and well lists.
    BOOST_CHECK_MESSAGE(! cse.smry.hasSummaryKey("GGOR:*WL_PR"),
                        R"(Requisite keys must NOT configure "GGOR:*WL_PR")");
    BOOST_CHECK_MESSAGE(! cse.smry.hasSummaryKey("GGPR:*WL_A"),
                        R"(Requisite keys must NOT configure "GGPR:*WL_A")");

    const auto wlistNodes = std::ranges::count_if(newNodes, [](const auto& node)
    { return node.namedEntity().starts_with('*'); });

    BOOST_CHECK_EQUAL(wlistNodes, 2);
}

BOOST_AUTO_TEST_CASE(FLUXALL_WELL_LIST)
{
    const auto cse = WListCase { "FLUXALL\n" };

    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GGPR:*WL_PR"),
                        R"(FLUXALL must configure "GGPR:*WL_PR")");
    BOOST_CHECK_MESSAGE(cse.smry.hasSummaryKey("GGOR:*WL_A"),
                        R"(FLUXALL must configure "GGOR:*WL_A")");
}

BOOST_AUTO_TEST_CASE( REMOVE_DUPLICATED_ENTRIES ) {
    ParseContext parseContext;
    const auto input = "WGPR \n/\n"
                       "WGPR \n/\n"
                       "ALL\n";

    const auto summary = createSummary( input );
    const auto keys = sorted_key_names( summary );
    auto uniq_keys = keys;
    uniq_keys.erase( std::unique( uniq_keys.begin(),
                                  uniq_keys.end(),
                                  std::equal_to< std::string >() ),
                     uniq_keys.end() );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keys.begin(), keys.end(),
            uniq_keys.begin(), uniq_keys.end() );
}

BOOST_AUTO_TEST_CASE( ANALYTICAL_AQUIFERS ) {
    {
        const auto faulty_input = std::string {R"(
AAQT
-- Neither of these are analytic aquifers => input error
    4 5 6 7 /
)" };

        BOOST_CHECK_THROW(const auto summary = createSummary(faulty_input),
                          OpmInputError);
    }

    {
        const auto faulty_input = std::string {R"(
AAQP
-- Aquifer ID out of range => input error
    1729 /
)" };

        BOOST_CHECK_THROW(const auto summary = createSummary(faulty_input),
                          OpmInputError);
    }

    const std::string input = R"(
AAQR
    1 2 /
AAQP
    2 1 /
AAQT
    /
AAQRG
    /
AAQTG
    /
AAQTD
    /
AAQPD
    /
)";
    const auto summary = createSummary( input );

    const auto keywords = { "AAQP", "AAQP", "AAQPD", "AAQPD", "AAQPD",
                            "AAQR", "AAQR", "AAQRG", "AAQRG", "AAQRG",
                            "AAQT", "AAQT", "AAQT", "AAQTD", "AAQTD", "AAQTD",
                            "AAQTG", "AAQTG", "AAQTG"
                            };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

BOOST_AUTO_TEST_CASE( NUMERICAL_AQUIFERS )
{
    {
        const auto faulty_input = std::string {R"(
ANQR
-- Neither of these are numeric aquifers => input error
    1 2 3 /
)" };

        BOOST_CHECK_THROW(const auto summary = createSummary(faulty_input),
                          OpmInputError);
    }

    {
        const auto faulty_input = std::string {R"(
ANQP
-- Aquifer ID out of range => input error
    42 /
)" };

        BOOST_CHECK_THROW(const auto summary = createSummary(faulty_input),
                          OpmInputError);
    }

    const std::string input = R"(
ANQR
    5 /
ANQP
    4 7 /
ANQT
    /
)";
    const auto summary = createSummary( input );

    const auto keywords = { "ANQP", "ANQP", "ANQR", "ANQT", "ANQT", "ANQT", "ANQT" };
    const auto names = sorted_keywords( summary );

    BOOST_CHECK_EQUAL_COLLECTIONS(
            keywords.begin(), keywords.end(),
            names.begin(), names.end() );
}

static const auto GMWSET_keywords = {
    "GMWPT", "GMWPR", "GMWPA", "GMWPU", "GMWPG", "GMWPO", "GMWPS",
    "GMWPV", "GMWPP", "GMWPL", "GMWIT", "GMWIN", "GMWIA", "GMWIU", "GMWIG",
    "GMWIS", "GMWIV", "GMWIP", "GMWDR", "GMWDT", "GMWWO", "GMWWT"
};

BOOST_AUTO_TEST_CASE( summary_GMWSET ) {

    const auto input = "GMWSET\n";
    const auto summary = createSummary( input );
    const auto key_names = sorted_key_names( summary );

    std::vector< std::string > all;

    using namespace std::string_literals;
    for (const char* kw : GMWSET_keywords ) {
        all.emplace_back(kw + ":G"s);
        all.emplace_back(kw + ":OP"s);
    }

    std::ranges::sort(all);

    BOOST_CHECK_EQUAL_COLLECTIONS( all.begin(), all.end(),
                                   key_names.begin(), key_names.end() );

    BOOST_CHECK( summary.hasKeyword( "GMWPS" ) );
    BOOST_CHECK( summary.hasKeyword( "GMWPT" ) );
    BOOST_CHECK( summary.hasKeyword( "GMWPR" ) );

    BOOST_CHECK( !summary.hasKeyword("NO-NOT-THIS") );
}

static const auto FMWSET_keywords = {
    "FMCTF", "FMWPT", "FMWPR", "FMWPA", "FMWPU", "FMWPF", "FMWPO", "FMWPS",
    "FMWPV", "FMWPP", "FMWPL", "FMWIT", "FMWIN", "FMWIA", "FMWIU", "FMWIF",
    "FMWIS", "FMWIV", "FMWIP", "FMWDR", "FMWDT", "FMWWO", "FMWWT"
};

BOOST_AUTO_TEST_CASE( summary_FMWSET ) {

    const auto input = "FMWSET\n";
    const auto summary = createSummary( input );
    const auto key_names = sorted_key_names( summary );

    std::vector< std::string > all( FMWSET_keywords.begin(),
                                    FMWSET_keywords.end() );
    std::ranges::sort(all);

    BOOST_CHECK_EQUAL_COLLECTIONS( all.begin(), all.end(),
                                   key_names.begin(), key_names.end() );

    BOOST_CHECK( summary.hasKeyword( "FMWPS" ) );
    BOOST_CHECK( summary.hasKeyword( "FMWPT" ) );
    BOOST_CHECK( summary.hasKeyword( "FMWPR" ) );

    BOOST_CHECK( !summary.hasKeyword("NO-NOT-THIS") );
}

BOOST_AUTO_TEST_CASE(FMWPA) {
    const auto input = "FMWPA\n";
    const auto summary = createSummary( input );
    BOOST_CHECK_EQUAL(1U , summary.size() );
}





BOOST_AUTO_TEST_CASE( summary_require3DField ) {
    {
        const auto input = "WWCT\n/\n";
        const auto summary = createSummary( input );

        BOOST_CHECK( !summary.require3DField( "NO-NOT-THIS"));

        BOOST_CHECK( !summary.require3DField( "PRESSURE"));
        BOOST_CHECK( !summary.require3DField( "OIP"));
        BOOST_CHECK( !summary.require3DField( "GIP"));
        BOOST_CHECK( !summary.require3DField( "WIP"));
        BOOST_CHECK( !summary.require3DField( "OIPL"));
        BOOST_CHECK( !summary.require3DField( "OIPG"));
        BOOST_CHECK( !summary.require3DField( "GIPL"));
        BOOST_CHECK( !summary.require3DField( "GIPG"));
        BOOST_CHECK( !summary.require3DField( "SWAT"));
        BOOST_CHECK( !summary.require3DField( "SGAS"));
    }

    {
        const auto input = "BPR\n"
            "3 3 6 /\n"
            "4 3 6 /\n"
            "/";

        const auto summary = createSummary( input );
        BOOST_CHECK( summary.require3DField( "PRESSURE"));
    }


    {
        const auto input = "FPR\n";
        const auto summary = createSummary( input );
        BOOST_CHECK( summary.require3DField( "PRESSURE"));
    }


    {
        const auto input = "BSWAT\n"
            "3 3 6 /\n"
            "4 3 6 /\n"
            "/";

        const auto summary = createSummary( input );
        BOOST_CHECK( summary.require3DField( "SWAT"));
    }

    {
        const auto input = "BSGAS\n"
            "3 3 6 /\n"  // 523
            "4 3 6 /\n"  // 524
            "/";

        const auto summary = createSummary( input );
        BOOST_CHECK( summary.require3DField( "SGAS"));
        BOOST_CHECK( summary.hasSummaryKey( "BSGAS:523" ) );
    }


    {
        const auto input = "RPR\n/\n";
        const auto summary = createSummary( input );
        BOOST_CHECK( summary.require3DField( "PRESSURE"));
        BOOST_CHECK( summary.hasKeyword( "RPR" ) );
        BOOST_CHECK( summary.hasSummaryKey( "RPR:1" ) );
        BOOST_CHECK( summary.hasSummaryKey( "RPR:3" ) );
        BOOST_CHECK( !summary.hasSummaryKey( "RPR:4" ) );
    }


    {
        const auto input = "RPR\n 10 /\n";
        BOOST_CHECK_NO_THROW( createSummary( input ) );
    }



    {
        const auto input = "RGIPL\n/\n";
        const auto summary = createSummary( input );
        BOOST_CHECK( summary.require3DField( "GIPL"));
    }
}

BOOST_AUTO_TEST_CASE( require3DField_recovery_efficiency ) {
    // Each efficiency vector is requested on its own, so that no other
    // in-place vector can mask a missing dependency.
    {
        const auto summary = createSummary( "FOE\n" );
        BOOST_CHECK(  summary.require3DField( "OIP" ));
        BOOST_CHECK( !summary.require3DField( "GIP" ));
    }

    {
        const auto summary = createSummary( "FGE\n" );
        BOOST_CHECK(  summary.require3DField( "GIP" ));
        BOOST_CHECK( !summary.require3DField( "OIP" ));
    }

    {
        const auto summary = createSummary( "ROE\n/\n" );
        BOOST_CHECK(  summary.require3DField( "OIP" ));
        BOOST_CHECK( !summary.require3DField( "GIP" ));
    }

    {
        const auto summary = createSummary( "RGE\n/\n" );
        BOOST_CHECK(  summary.require3DField( "GIP" ));
        BOOST_CHECK( !summary.require3DField( "OIP" ));
    }

    {
        const auto summary = createSummary( "ROEW\n/\n" );
        BOOST_CHECK(  summary.require3DField( "OIP" ));
        BOOST_CHECK( !summary.require3DField( "GIP" ));
    }

    // Named region sets (FIPREG, FIPXYZ)
    {
        const auto summary = createSummary( "ROEW_REG\n/\n" );
        BOOST_CHECK( summary.hasSummaryKey( "ROEW_REG:10" ));
        BOOST_CHECK( summary.require3DField( "OIP" ));
    }

    {
        const auto summary = createSummary( "ROE__REG\n/\n" );
        BOOST_CHECK( summary.hasSummaryKey( "ROE__REG:10" ));
        BOOST_CHECK( summary.require3DField( "OIP" ));
    }

    {
        const auto summary = createSummary( "RGE__XYZ\n/\n" );
        BOOST_CHECK( summary.hasSummaryKey( "RGE__XYZ:3" ));
        BOOST_CHECK( summary.require3DField( "GIP" ));
    }
}


BOOST_AUTO_TEST_CASE( SUMMARY_MISC) {
    {
        const auto summary = createSummary( "TCPU\n" );
        BOOST_CHECK( summary.hasKeyword( "TCPU" ) );
    }

    {
        const auto summary = createSummary( "PERFORMA\n" );
        BOOST_CHECK( summary.hasKeyword( "ELAPSED" ) );
        BOOST_CHECK( !summary.hasKeyword("PERFORMA"));
        // EFF_TCPU is opt-in and not part of the PERFORMA set.
        BOOST_CHECK( !summary.hasKeyword( "EFF_TCPU" ) );
    }

    {
        const auto summary = createSummary( "EFF_TCPU\n" );
        BOOST_CHECK( summary.hasKeyword( "EFF_TCPU" ) );
        BOOST_CHECK( !summary.hasKeyword( "TCPU" ) );
    }
}

BOOST_AUTO_TEST_CASE(Summary_Segment)
{
    auto python = std::make_shared<Python>();
    const auto input = std::string { "SOFR_TEST.DATA" };
    const auto deck  = Parser{}.parseFile(input);
    const auto state = EclipseState { deck };

    const auto schedule = Schedule { deck, state, python};
    const auto summary  = SummaryConfig {
        deck, schedule, state.fieldProps(), state.aquifer()
    };

    // SOFR PROD01 segments 1, 10, 21.
    BOOST_CHECK(deck.hasKeyword("SOFR"));
    BOOST_CHECK(summary.hasKeyword("SOFR"));
    BOOST_CHECK(summary.hasSummaryKey("SOFR:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SOFR:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:20"));
    BOOST_CHECK(summary.hasSummaryKey("SOFR:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:26"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFR:PROD01:27"));

    BOOST_CHECK(!summary.hasSummaryKey("SOFR:INJE01:1"));

    {
        const auto sofr = std::ranges::find_if(summary,
                                               [](const SummaryConfigNode& node)
                                               { return node.keyword() == "SOFR"; });

        BOOST_REQUIRE(sofr != summary.end());

        BOOST_CHECK_MESSAGE(sofr->category() == SummaryConfigNode::Category::Segment,
            R"("SOFR" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sofr->type() == SummaryConfigNode::Type::Rate,
            R"("SOFR" keyword type must be "Rate")"
        );

        BOOST_CHECK_EQUAL(sofr->namedEntity(), "PROD01");
    }

    // SOFRF PROD01 segments 1, 10, 21.
    BOOST_CHECK(deck.hasKeyword("SOFRF"));
    BOOST_CHECK(summary.hasKeyword("SOFRF"));
    BOOST_CHECK(summary.hasSummaryKey("SOFRF:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SOFRF:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:20"));
    BOOST_CHECK(summary.hasSummaryKey("SOFRF:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:26"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:PROD01:27"));

    BOOST_CHECK(!summary.hasSummaryKey("SOFRF:INJE01:1"));

    {
        const auto sofrf =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SOFRF"; });

        BOOST_REQUIRE(sofrf != summary.end());

        BOOST_CHECK_MESSAGE(sofrf->category() == SummaryConfigNode::Category::Segment,
            R"("SOFRF" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sofrf->type() == SummaryConfigNode::Type::Rate,
            R"("SOFRF" keyword type must be "Rate")"
        );

        BOOST_CHECK_EQUAL(sofrf->namedEntity(), "PROD01");
    }

    // SOFRS PROD01 segments 1, 10, 21.
    BOOST_CHECK(deck.hasKeyword("SOFRS"));
    BOOST_CHECK(summary.hasKeyword("SOFRS"));
    BOOST_CHECK(summary.hasSummaryKey("SOFRS:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SOFRS:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:20"));
    BOOST_CHECK(summary.hasSummaryKey("SOFRS:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:26"));
    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:PROD01:27"));

    BOOST_CHECK(!summary.hasSummaryKey("SOFRS:INJE01:1"));

    {
        const auto sofrs =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SOFRS"; });

        BOOST_REQUIRE(sofrs != summary.end());

        BOOST_CHECK_MESSAGE(sofrs->category() == SummaryConfigNode::Category::Segment,
            R"("SOFRS" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sofrs->type() == SummaryConfigNode::Type::Rate,
            R"("SOFRS" keyword type must be "Rate")"
        );

        BOOST_CHECK_EQUAL(sofrs->namedEntity(), "PROD01");
    }

    // SOGR PROD01 segments 5 and 7.
    BOOST_CHECK(deck.hasKeyword("SOGR"));
    BOOST_CHECK(summary.hasKeyword("SOGR"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:4"));
    BOOST_CHECK(summary.hasSummaryKey("SOGR:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:6"));
    BOOST_CHECK(summary.hasSummaryKey("SOGR:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:9"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:26"));
    BOOST_CHECK(!summary.hasSummaryKey("SOGR:PROD01:27"));

    BOOST_CHECK(!summary.hasSummaryKey("SOGR:INJE01:1"));

    {
        const auto sogr =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SOGR"; });

        BOOST_REQUIRE(sogr != summary.end());

        BOOST_CHECK_MESSAGE(sogr->category() == SummaryConfigNode::Category::Segment,
            R"("SOGR" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sogr->type() == SummaryConfigNode::Type::Ratio,
            R"("SOGR" keyword type must be "Ratio")"
        );

        BOOST_CHECK_EQUAL(sogr->namedEntity(), "PROD01");
    }

    // SGFR in all segments of PROD01
    BOOST_CHECK(deck.hasKeyword("SGFR"));
    BOOST_CHECK(summary.hasKeyword("SGFR"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:1"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:2"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:3"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:4"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:5"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:6"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:7"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:8"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:10"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:11"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:12"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:13"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:14"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:15"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:16"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:17"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:18"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:19"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:20"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:21"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:22"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:23"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:24"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:25"));
    BOOST_CHECK(summary.hasSummaryKey("SGFR:PROD01:26"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFR:PROD01:27"));  // No such segment.

    {
        const auto sgfr =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SGFR"; });

        BOOST_REQUIRE(sgfr != summary.end());

        BOOST_CHECK_MESSAGE(sgfr->category() == SummaryConfigNode::Category::Segment,
            R"("SGFR" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sgfr->type() == SummaryConfigNode::Type::Rate,
            R"("SGFR" keyword type must be "Rate")"
        );

        BOOST_CHECK_EQUAL(sgfr->namedEntity(), "PROD01");
    }

    // SGFRF in segment 2 of PROD01
    BOOST_CHECK(deck.hasKeyword("SGFRF"));
    BOOST_CHECK(summary.hasKeyword("SGFRF"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:1"));
    BOOST_CHECK(summary.hasSummaryKey("SGFRF:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:9"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:26"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRF:PROD01:27"));  // No such segment.

    {
        const auto sgfrf =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SGFRF"; });

        BOOST_REQUIRE(sgfrf != summary.end());

        BOOST_CHECK_MESSAGE(sgfrf->category() == SummaryConfigNode::Category::Segment,
            R"("SGFRF" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sgfrf->type() == SummaryConfigNode::Type::Rate,
            R"("SGFRF" keyword type must be "Rate")"
        );

        BOOST_CHECK_EQUAL(sgfrf->namedEntity(), "PROD01");
    }

    // SGFRF in segment 3 of PROD01
    BOOST_CHECK(deck.hasKeyword("SGFRS"));
    BOOST_CHECK(summary.hasKeyword("SGFRS"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:2"));
    BOOST_CHECK(summary.hasSummaryKey("SGFRS:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:9"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:26"));
    BOOST_CHECK(!summary.hasSummaryKey("SGFRS:PROD01:27"));  // No such segment.

    {
        const auto sgfrs =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SGFRS"; });

        BOOST_REQUIRE(sgfrs != summary.end());

        BOOST_CHECK_MESSAGE(sgfrs->category() == SummaryConfigNode::Category::Segment,
            R"("SGFRS" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sgfrs->type() == SummaryConfigNode::Type::Rate,
            R"("SGFRS" keyword type must be "Rate")"
        );

        BOOST_CHECK_EQUAL(sgfrs->namedEntity(), "PROD01");
    }

    // SGOR PROD01 segment 10 only.
    BOOST_CHECK(deck.hasKeyword("SGOR"));
    BOOST_CHECK(summary.hasKeyword("SGOR"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SGOR:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SGOR:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SGOR:INJE01:10"));

    {
        const auto sgor =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SGOR"; });

        BOOST_REQUIRE(sgor != summary.end());

        BOOST_CHECK_MESSAGE(sgor->category() == SummaryConfigNode::Category::Segment,
            R"("SGOR" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sgor->type() == SummaryConfigNode::Type::Ratio,
            R"("SGOR" keyword type must be "Ratio")"
        );

        BOOST_CHECK_EQUAL(sgor->namedEntity(), "PROD01");
    }

    // SPR PROD01 segment 10 only.
    BOOST_CHECK(deck.hasKeyword("SPR"));
    BOOST_CHECK(summary.hasKeyword("SPR"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SPR:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SPR:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SPR:INJE01:10"));

    {
        const auto spr =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SPR"; });

        BOOST_REQUIRE(spr != summary.end());

        BOOST_CHECK_MESSAGE(spr->category() == SummaryConfigNode::Category::Segment,
            R"("SPR" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(spr->type() == SummaryConfigNode::Type::Pressure,
            R"("SPR" keyword type must be "Pressure")"
        );

        BOOST_CHECK_EQUAL(spr->namedEntity(), "PROD01");
    }

    // SWFR for all segments in all MS wells.
    BOOST_CHECK(deck.hasKeyword("SWFR"));
    BOOST_CHECK(summary.hasKeyword("SWFR"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:1"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:2"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:3"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:4"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:5"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:6"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:7"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:8"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:10"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:11"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:12"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:13"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:14"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:15"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:16"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:17"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:18"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:19"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:20"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:21"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:22"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:23"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:24"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:25"));
    BOOST_CHECK(summary.hasSummaryKey("SWFR:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SWFR:INJE01:1"));

    {
        const auto swfr =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SWFR"; });

        BOOST_REQUIRE(swfr != summary.end());

        BOOST_CHECK_MESSAGE(swfr->category() == SummaryConfigNode::Category::Segment,
            R"("SWFR" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(swfr->type() == SummaryConfigNode::Type::Rate,
            R"("SWFR" keyword type must be "Rate")"
        );

        BOOST_CHECK_EQUAL(swfr->namedEntity(), "PROD01");
    }

    // SWGR for segment 3 in all MS wells.
    BOOST_CHECK(deck.hasKeyword("SWGR"));
    BOOST_CHECK(summary.hasKeyword("SWGR"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:2"));
    BOOST_CHECK(summary.hasSummaryKey("SWGR:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:9"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:15"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SWGR:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SWGR:INJE01:1"));

    {
        const auto swgr =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SWGR"; });

        BOOST_REQUIRE(swgr != summary.end());

        BOOST_CHECK_MESSAGE(swgr->category() == SummaryConfigNode::Category::Segment,
            R"("SWGR" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(swgr->type() == SummaryConfigNode::Type::Ratio,
            R"("SWGR" keyword type must be "Ratio")"
        );

        BOOST_CHECK_EQUAL(swgr->namedEntity(), "PROD01");
    }

    // SPRD for all segments in all MS wells.
    BOOST_CHECK(deck.hasKeyword("SPRD"));
    BOOST_CHECK(summary.hasKeyword("SPRD"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:1"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:2"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:3"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:4"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:5"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:6"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:7"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:8"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:10"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:11"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:12"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:13"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:14"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:15"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:16"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:17"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:18"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:19"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:20"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:21"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:22"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:23"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:24"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:25"));
    BOOST_CHECK(summary.hasSummaryKey("SPRD:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SPRD:INJE01:1"));

    {
        const auto sprd =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SPRD"; });

        BOOST_REQUIRE(sprd != summary.end());

        BOOST_CHECK_MESSAGE(sprd->category() == SummaryConfigNode::Category::Segment,
            R"("SPRD" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sprd->type() == SummaryConfigNode::Type::Pressure,
            R"("SPRD" keyword type must be "Pressure")"
        );

        BOOST_CHECK_EQUAL(sprd->namedEntity(), "PROD01");
    }

    // SPRDH for all segments of MS well PROD01.
    BOOST_CHECK(deck.hasKeyword("SPRDH"));
    BOOST_CHECK(summary.hasKeyword("SPRDH"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:1"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:2"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:3"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:4"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:5"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:6"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:7"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:8"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:10"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:11"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:12"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:13"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:14"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:15"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:16"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:17"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:18"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:19"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:20"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:21"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:22"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:23"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:24"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:25"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDH:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SPRDH:INJE01:1"));

    {
        const auto sprdh =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SPRDH"; });

        BOOST_REQUIRE(sprdh != summary.end());

        BOOST_CHECK_MESSAGE(sprdh->category() == SummaryConfigNode::Category::Segment,
            R"("SPRDH" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sprdh->type() == SummaryConfigNode::Type::Pressure,
            R"("SPRDH" keyword type must be "Pressure")"
        );

        BOOST_CHECK_EQUAL(sprdh->namedEntity(), "PROD01");
    }

    // SPRDF for segments 10 and 16 of MS well PROD01.
    BOOST_CHECK(deck.hasKeyword("SPRDF"));
    BOOST_CHECK(summary.hasKeyword("SPRDF"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDF:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:15"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDF:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SPRDF:INJE01:1"));

    {
        const auto sprdf =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SPRDF"; });

        BOOST_REQUIRE(sprdf != summary.end());

        BOOST_CHECK_MESSAGE(sprdf->category() == SummaryConfigNode::Category::Segment,
            R"("SPRDF" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sprdf->type() == SummaryConfigNode::Type::Pressure,
            R"("SPRDF" keyword type must be "Pressure")"
        );

        BOOST_CHECK_EQUAL(sprdf->namedEntity(), "PROD01");
    }

    // SPRDA for segments 10 and 16 of all MS wells
    BOOST_CHECK(deck.hasKeyword("SPRDA"));
    BOOST_CHECK(summary.hasKeyword("SPRDA"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:2"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:3"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:4"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:5"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:6"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:7"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:8"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:9"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDA:PROD01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:11"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:12"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:13"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:14"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:15"));
    BOOST_CHECK(summary.hasSummaryKey("SPRDA:PROD01:16"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:17"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:18"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:19"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:20"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:21"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:22"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:23"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:24"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:25"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:PROD01:26"));

    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:INJE01:1"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:INJE01:10"));
    BOOST_CHECK(!summary.hasSummaryKey("SPRDA:INJE01:16"));

    {
        const auto sprda =
            std::ranges::find_if(summary,
                                 [](const SummaryConfigNode& node)
                                 { return node.keyword() == "SPRDA"; });

        BOOST_REQUIRE(sprda != summary.end());

        BOOST_CHECK_MESSAGE(sprda->category() == SummaryConfigNode::Category::Segment,
            R"("SPRDA" keyword category must be "Segment")"
        );

        BOOST_CHECK_MESSAGE(sprda->type() == SummaryConfigNode::Type::Pressure,
            R"("SPRDA" keyword type must be "Pressure")"
        );

        BOOST_CHECK_EQUAL(sprda->namedEntity(), "PROD01");
    }
}

BOOST_AUTO_TEST_CASE(Summary_Network) {
    // Example data adapted from opm-tests/model5/1_NETWORK_MODEL5.DATA.
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
START
  21 SEP 2020 12:34:56 /

DIMENS
  10 10 3 /

NETWORK
 3 2 /

GRID

DXV
  10*100.0
/

DYV
  10*100.0
/

DZV
  5 3 2
/

DEPTHZ
  121*2000.0
/

SUMMARY

GPR
/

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

BRANPROP
--  Downtree  Uptree   #VFP    ALQ
    B1        PLAT-A   5       1* /
    C1        PLAT-A   4       1* /
/

NODEPROP
--  Node_name  Press  autoChoke?  addGasLift?  Group_name
     PLAT-A    21.0   NO          NO           1*  /
     B1        1*     NO          NO           1*  /
     C1        1*     NO          NO           1*  /
/

TSTEP
  10*10 /
END
)");

    ErrorGuard errors;
    const auto parseContext = ParseContext{};
    const auto state = EclipseState (deck);
    const auto schedule = Schedule (deck, state, parseContext, errors, std::make_shared<const Python>());
    const auto smry = SummaryConfig(deck, schedule, state.fieldProps(), state.aquifer(), parseContext, errors);

    BOOST_CHECK_MESSAGE(deck.hasKeyword("GPR"), R"(Deck must have "GPR" keyword)");
    BOOST_CHECK_MESSAGE(smry.hasKeyword("GPR"), R"(SummaryConfig must have "GPR" keyword)");
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("GPR:PLAT-A"), R"(SummaryConfig must have "GPR:PLAT-A" key)");
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("GPR:B1"), R"(SummaryConfig must have "GPR:B1" key)");
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("GPR:C1"), R"(SummaryConfig must have "GPR:C1" key)");

    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("GPR:PROD"), R"(SummaryConfig must NOT have "GPR:PROD" key)");
    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("GPR:FIELD"), R"(SummaryConfig must NOT have "GPR:FIELD" key)");
    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("GPR:M5N"), R"(SummaryConfig must NOT have "GPR:M5N" key)");
    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("GPR:M5S"), R"(SummaryConfig must NOT have "GPR:M5S" key)");
    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("GPR:F1"), R"(SummaryConfig must NOT have "GPR:F1" key)");
    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("GPR:G1"), R"(SummaryConfig must NOT have "GPR:G1" key)");
}

BOOST_AUTO_TEST_CASE(Summary_FLUXALL_NamedObjects) {
    // FLUXALL reads its list off the deck's own expressions. Most of what it
    // finds is a bare keyword, which it expands over every object the keyword
    // can apply to, but block, connection, segment and node quantities have
    // no such expansion: there is no reading of BPR that covers every cell in
    // the model and is of any use to anybody.
    //
    // What there is, is the expression itself. This ACTIONX names a cell, a
    // connection, a segment and a node outright, and those four namings are
    // the only record anywhere of which vectors the run will want.
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
START
  21 SEP 2020 12:34:56 /

DIMENS
  10 10 3 /

OIL
WATER
GAS

NETWORK
  3 2 /

WELLDIMS
  2 10 2 2 /

WSEGDIMS
  1 10 10 /

ACTDIMS
  4 40 20 20 /

GRID

DXV
  10*100.0
/

DYV
  10*100.0
/

DZV
  5 3 2
/

DEPTHZ
  121*2000.0
/

PORO
  300*0.15
/

PERMX
  300*100.0
/

COPY
  PERMX PERMY /
  PERMX PERMZ /
/

SUMMARY

FLUXALL

SCHEDULE

GRUPTREE
  'B1' 'PLAT-A' /
/

WELSPECS
  'PROD01' 'B1' 1 1 1* 'OIL' /
/

COMPDAT
  'PROD01' 1 1 1 3 'OPEN' 1* 1* 0.5 /
/

WELSEGS
  'PROD01' 2000 2000 1* ABS /
  2 2 1 1 2100 2000 0.2 1.0E-4 /
  3 3 1 2 2200 2000 0.2 1.0E-4 /
/

COMPSEGS
  'PROD01' /
  1 1 1 1 0 100 /
  1 1 2 1 100 200 /
  1 1 3 1 200 300 /
/

BRANPROP
--  Downtree  Uptree   #VFP    ALQ
    B1        PLAT-A   5       1* /
/

NODEPROP
--  Node_name  Press  autoChoke?  addGasLift?  Group_name
     PLAT-A    21.0   NO          NO           1*  /
     B1        1*     NO          NO           1*  /
/

ACTIONX
  ACT1 10 1 /
  BPR 5 5 2 > 100 AND /
  COPR 'PROD01' 1 1 2 < -1.0 AND /
  SPR 'PROD01' 3 > 1.0 AND /
  GPR 'B1' > 1.0 /
/

WELOPEN
  'PROD01' 'SHUT' /
/

ENDACTIO

TSTEP
  10 /
END
)");

    ErrorGuard errors;
    const auto parseContext = ParseContext{};
    const auto state = EclipseState (deck);
    const auto schedule = Schedule (deck, state, parseContext, errors, std::make_shared<const Python>());
    const auto smry = SummaryConfig(deck, schedule, state.fieldProps(), state.aquifer(), parseContext, errors);

    // Cell (5,5,2) of a 10x10x3 grid, counted from one.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("BPR:145"),
                        R"(FLUXALL must configure "BPR" for the cell the condition names)");

    // Cell (1,1,2), which PROD01 perforates.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("COPR:PROD01:101"),
                        R"(FLUXALL must configure "COPR" for the connection the condition names)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("SPR:PROD01:3"),
                        R"(FLUXALL must configure "SPR" for the segment the condition names)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("GPR:B1"),
                        R"(FLUXALL must configure "GPR" for the node the condition names)");

    // And no more than that. Nothing asked for the other cells, the other
    // connections, the other segments, or the platform node, and answering a
    // question nobody put would mean answering it for every cell in the grid.
    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("BPR:1"),
                        R"(FLUXALL must not configure "BPR" for a cell nothing names)");

    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("COPR:PROD01:1"),
                        R"(FLUXALL must not configure "COPR" for a connection nothing names)");

    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("SPR:PROD01:1"),
                        R"(FLUXALL must not configure "SPR" for a segment nothing names)");

    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("GPR:PLAT-A"),
                        R"(FLUXALL must not configure "GPR" for a node nothing names)");

    // The well level keywords, meanwhile, do expand, and FLUXALL asks for the
    // rates and cumulatives a reduced run needs whether the deck mentions
    // them or not.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("WOPR:PROD01"),
                        R"(FLUXALL must configure "WOPR" for every well)");
}

BOOST_AUTO_TEST_CASE(Summary_FLUXALL_UserDefinedQuantities) {
    // A reduced run recomputes a user defined quantity from its own
    // definition, so at first sight the parent need not report one. It can
    // only recompute a UDQ whose inputs it still has, though, and the two
    // routes into this deck's UDQs are both easy to lose: WUFOUR is named by
    // an ACTIONX condition, and WUTWICE is named by WUFOUR's definition --
    // which is precisely the reference UDQDefine::required_summary() drops,
    // on the grounds that the run computes it.
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
START
  21 SEP 2020 12:34:56 /

DIMENS
  10 10 3 /

OIL
WATER
GAS

WELLDIMS
  2 10 2 2 /

UDQDIMS
  10 2 0 10 10 10 0 10 /

ACTDIMS
  4 40 20 20 /

GRID

DXV
  10*100.0
/

DYV
  10*100.0
/

DZV
  5 3 2
/

DEPTHZ
  121*2000.0
/

PORO
  300*0.15
/

PERMX
  300*100.0
/

COPY
  PERMX PERMY /
  PERMX PERMZ /
/

SUMMARY

FLUXALL

SCHEDULE

WELSPECS
  'PROD01' 'G1' 1 1 1* 'OIL' /
/

COMPDAT
  'PROD01' 1 1 1 3 'OPEN' 1* 1* 0.5 /
/

UDQ
  DEFINE WUTWICE WBHP * 2 /
  UNITS  WUTWICE BARSA /
  DEFINE WUFOUR WUTWICE * 2 /
  UNITS  WUFOUR BARSA /
/

ACTIONX
  ACT1 10 1 /
  WUFOUR 'PROD01' > 0.0 /
/

WELOPEN
  'PROD01' 'SHUT' /
/

ENDACTIO

TSTEP
  10 /
END
)");

    ErrorGuard errors;
    const auto parseContext = ParseContext{};
    const auto state = EclipseState (deck);
    const auto schedule = Schedule (deck, state, parseContext, errors, std::make_shared<const Python>());
    const auto smry = SummaryConfig(deck, schedule, state.fieldProps(), state.aquifer(), parseContext, errors);

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("WUFOUR:PROD01"),
                        R"(FLUXALL must report a UDQ an ACTIONX compares against)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("WUTWICE:PROD01"),
                        R"(FLUXALL must report a UDQ another UDQ is defined in terms of)");

    // And what the chain bottoms out in, which is what made the UDQs worth
    // reporting in the first place.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("WBHP:PROD01"),
                        R"(FLUXALL must report the summary vector at the foot of the chain)");
}

BOOST_AUTO_TEST_CASE(Summary_FLUXALL_Calendar) {
    // An ACTIONX condition on the date names DAY, MNTH and YEAR, and a month
    // by name, all of which come back as requirements. None is a parent
    // quantity -- every run knows the date -- and a month name is no summary
    // vector at all. Worse, a MNTH node in the configuration keeps the summary
    // writer from setting up the evaluator the condition needs, and the run
    // aborts with "Summary vector MNTH is unknown".
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
START
  1 JAN 2015 /

DIMENS
  10 10 3 /

OIL
WATER
GAS

WELLDIMS
  2 10 2 2 /

ACTDIMS
  4 40 20 20 /

GRID

DXV
  10*100.0
/

DYV
  10*100.0
/

DZV
  5 3 2
/

DEPTHZ
  121*2000.0
/

PORO
  300*0.15
/

PERMX
  300*100.0
/

COPY
  PERMX PERMY /
  PERMX PERMZ /
/

SUMMARY

FLUXALL

SCHEDULE

WELSPECS
  'PROD' 'G1' 1 1 1* 'OIL' /
/

COMPDAT
  'PROD' 1 1 1 3 'OPEN' 1* 1* 0.5 /
/

ACTIONX
  SHUT_PROD 1 /
  DAY > 1 AND /
  MNTH > DEC AND /
  YEAR >= 2030 AND /
  WOPR PROD < 30 /
/

WELOPEN
  'PROD' 'SHUT' /
/

ENDACTIO

TSTEP
  31 28 31 /
END
)");

    ErrorGuard errors;
    const auto parseContext = ParseContext{};
    const auto state = EclipseState (deck);
    const auto schedule = Schedule (deck, state, parseContext, errors, std::make_shared<const Python>());
    const auto smry = SummaryConfig(deck, schedule, state.fieldProps(), state.aquifer(), parseContext, errors);

    for (const auto* kw : { "DAY", "MNTH", "MONTH", "YEAR", "DEC" }) {
        BOOST_CHECK_MESSAGE(! smry.hasKeyword(kw),
                            "FLUXALL must not configure the calendar quantity " << kw);
    }

    // The rest of the condition is a parent quantity like any other.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("WOPR:PROD"),
                        R"(FLUXALL must configure "WOPR" for the well the condition names)");
}

BOOST_AUTO_TEST_CASE(Summary_FLUXALL_UserDefinedQuantities_NamedObjects) {
    // Well and group level UDQs expand over the objects they apply to, the
    // same as any other keyword. Block, connection and segment level ones
    // cannot: there is no reading of a block UDQ that covers every cell in
    // the model.
    //
    // What there is, is the statement that brought the quantity into
    // existence. A UDQ ASSIGN reads no summary vector, but its selector says
    // which objects the quantity exists for, and for these three categories
    // nothing else in the deck records that. The ACTIONX below refers to all
    // three by bare name, so the selectors are the only way to know which
    // vectors it will want.
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
START
  21 SEP 2020 12:34:56 /

DIMENS
  10 10 3 /

OIL
WATER
GAS

WELLDIMS
  2 10 2 2 /

WSEGDIMS
  1 10 10 /

UDQDIMS
  10 2 0 10 10 10 0 10 /

ACTDIMS
  4 40 20 20 /

GRID

DXV
  10*100.0
/

DYV
  10*100.0
/

DZV
  5 3 2
/

DEPTHZ
  121*2000.0
/

PORO
  300*0.15
/

PERMX
  300*100.0
/

COPY
  PERMX PERMY /
  PERMX PERMZ /
/

SUMMARY

FLUXALL

SCHEDULE

WELSPECS
  'PROD01' 'G1' 1 1 1* 'OIL' /
/

COMPDAT
  'PROD01' 1 1 1 3 'OPEN' 1* 1* 0.5 /
/

WELSEGS
  'PROD01' 2000 2000 1* ABS /
  2 2 1 1 2100 2000 0.2 1.0E-4 /
  3 3 1 2 2200 2000 0.2 1.0E-4 /
  4 4 1 3 2300 2000 0.2 1.0E-4 /
/

COMPSEGS
  'PROD01' /
  1 1 1 1 0 100 /
  1 1 2 1 100 200 /
  1 1 3 1 200 300 /
/

UDQ
  ASSIGN BUFOO 5 5 2 1.0 /
  UNITS  BUFOO BARSA /
  ASSIGN CUFOO 'PROD01' 1 1 2 1.0 /
  UNITS  CUFOO BARSA /
  ASSIGN SUFOO 'PROD01' 3 1.0 /
  UNITS  SUFOO BARSA /
  DEFINE FUBAR SUFOO 'PROD01' 2 /
  UNITS  FUBAR BARSA /
  DEFINE FUNOUNIT SUFOO 'PROD01' 3 /
/

ACTIONX
  ACT1 10 1 /
  BUFOO > 0.0 AND /
  CUFOO > 0.0 AND /
  SUFOO > 0.0 AND /
  SUFOO 'PROD01' 1 > 0.0 AND /
  FUBAR > 0.0 AND /
  FUNOUNIT > 0.0 /
/

WELOPEN
  'PROD01' 'SHUT' /
/

ENDACTIO

TSTEP
  10 /
END
)");

    ErrorGuard errors;
    const auto parseContext = ParseContext{};
    const auto state = EclipseState (deck);
    const auto schedule = Schedule (deck, state, parseContext, errors, std::make_shared<const Python>());
    const auto smry = SummaryConfig(deck, schedule, state.fieldProps(), state.aquifer(), parseContext, errors);

    // Cell (5,5,2) of a 10x10x3 grid, counted from one.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("BUFOO:145"),
                        R"(FLUXALL must report a block UDQ for the cell it is assigned to)");

    // Cell (1,1,2), which PROD01 perforates.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("CUFOO:PROD01:101"),
                        R"(FLUXALL must report a connection UDQ for the connection it is assigned to)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("SUFOO:PROD01:3"),
                        R"(FLUXALL must report a segment UDQ for the segment it is assigned to)");

    // The other two ways in, neither of which the assignment covers. FUBAR is
    // defined in terms of segment 2, and the ACTIONX names segment 1 outright
    // -- the form a real deck is most likely to use, and the one that reaches
    // a segment nothing else in the deck mentions.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("SUFOO:PROD01:2"),
                        R"(FLUXALL must report a segment UDQ another UDQ is defined in terms of)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("SUFOO:PROD01:1"),
                        R"(FLUXALL must report a segment UDQ an ACTIONX condition names in full)");

    // A UDQ with no UNITS entry is reported like any other. The summary
    // writer has always emitted an empty unit string for one of those, and a
    // deck naming this quantity in its SUMMARY section outright would get the
    // vector too, so withholding it here would be a rule of our own making.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("FUNOUNIT"),
                        R"(FLUXALL must report a UDQ that has no unit)");

    // And nowhere else. Segment 4 exists and is never named, so it stays out.
    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("BUFOO:1"),
                        R"(FLUXALL must not report a block UDQ for a cell it is not assigned to)");

    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("SUFOO:PROD01:4"),
                        R"(FLUXALL must not report a segment UDQ nothing names)");
}

BOOST_AUTO_TEST_CASE(Summary_FLUXALL_ObjectLookup) {
    // Objects that exist only in some sense: a FIELD group, a well as a
    // network node, a connection an ACTIONX opens, segment numbers with gaps,
    // a region set other than FIPNUM, and an action that is later redefined.
    const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
START
  21 SEP 2020 12:34:56 /

DIMENS
  10 10 3 /

OIL
WATER
GAS

NETWORK
  3 2 /

WELLDIMS
  2 10 2 2 /

WSEGDIMS
  1 10 10 /

UDQDIMS
  10 2 0 10 10 10 0 10 /

ACTDIMS
  4 40 20 20 /

GRID

DXV
  10*100.0
/

DYV
  10*100.0
/

DZV
  5 3 2
/

DEPTHZ
  121*2000.0
/

PORO
  300*0.15
/

PERMX
  300*100.0
/

COPY
  PERMX PERMY /
  PERMX PERMZ /
/

REGIONS

FIPNUM
  300*1 /

FIPXYZ
  150*1 150*2 /

SUMMARY

FLUXALL

SCHEDULE

GRUPTREE
  'B1' 'PLAT-A' /
/

WELSPECS
  'PROD01' 'B1' 1 1 1* 'OIL' /
/

COMPDAT
  'PROD01' 1 1 1 3 'OPEN' 1* 1* 0.5 /
/

WELSEGS
  'PROD01' 2000 2000 1* ABS /
  10 10 1 1 2100 2000 0.2 1.0E-4 /
/

COMPSEGS
  'PROD01' /
  1 1 1 1 0 100 /
  1 1 2 1 100 200 /
  1 1 3 1 200 300 /
/

BRANPROP
--  Downtree  Uptree   #VFP    ALQ
    B1        PLAT-A   5       1* /
/

NODEPROP
--  Node_name  Press  autoChoke?  addGasLift?  Group_name
     PLAT-A    21.0   NO          NO           1*  /
     B1        1*     NO          NO           1*  /
/

UDQ
  DEFINE FURPR RPR 1 /
  UNITS  FURPR BARSA /
/

ACTIONX
  ACT1 10 1 /
  BPR 5 5 2 > 100 /
/

WELOPEN
  'PROD01' 'SHUT' /
/

ENDACTIO

ACTIONX
  ACT2 10 1 /
  GOPR 'FIELD' > 1.0 AND /
  GPR 'PROD01' > 1.0 AND /
  SPR 'PROD01' 10 > 1.0 AND /
  SPR 'PROD01' 2 > 1.0 AND /
  COPR 'PROD01' 2 2 2 > 0.0 /
/

COMPDAT
  'PROD01' 2 2 2 2 'OPEN' 1* 1* 0.5 /
/

ENDACTIO

TSTEP
  10 /

ACTIONX
  ACT1 10 1 /
  BPR 6 6 2 > 100 /
/

WELOPEN
  'PROD01' 'SHUT' /
/

ENDACTIO

TSTEP
  10 /
END
)");

    ErrorGuard errors;
    const auto parseContext = ParseContext{};
    const auto state = EclipseState (deck);
    const auto schedule = Schedule (deck, state, parseContext, errors, std::make_shared<const Python>());
    const auto smry = SummaryConfig(deck, schedule, state.fieldProps(), state.aquifer(), parseContext, errors);

    // Cells (5,5,2) and (6,6,2): both versions of ACT1.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("BPR:145"),
                        R"(FLUXALL must configure "BPR" for the first definition of an action)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("BPR:156"),
                        R"(FLUXALL must configure "BPR" for the redefinition of an action)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("GOPR:FIELD"),
                        R"(FLUXALL must configure "GOPR" for the FIELD group)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("GPR:PROD01"),
                        R"(FLUXALL must configure "GPR" for a well in a network group)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("SPR:PROD01:10"),
                        R"(FLUXALL must configure "SPR" by segment number)");

    BOOST_CHECK_MESSAGE(!smry.hasSummaryKey("SPR:PROD01:2"),
                        R"(FLUXALL must not configure "SPR" for a segment that does not exist)");

    // Cell (2,2,2), connected by the action.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("COPR:PROD01:112"),
                        R"(FLUXALL must configure "COPR" for a connection an action opens)");

    // An unsuffixed RPR in a UDQ reads every region set.
    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("RPR:1"),
                        R"(FLUXALL must configure "RPR" for FIPNUM)");

    BOOST_CHECK_MESSAGE(smry.hasSummaryKey("RPR__XYZ:1") && smry.hasSummaryKey("RPR__XYZ:2"),
                        R"(FLUXALL must configure "RPR__XYZ" for region set FIPXYZ)");
}

BOOST_AUTO_TEST_CASE(ProcessingInstructions) {
    const std::string deck_string = R"(
RPTONLY
RUNSUM
NARROW
SEPARATE
)";

    const auto& summary_config = createSummary(deck_string);

    BOOST_CHECK(!summary_config.hasKeyword("NARROW"));
    BOOST_CHECK(!summary_config.hasKeyword("RPTONLY"));
    BOOST_CHECK(!summary_config.hasKeyword("RUNSUM"));
    BOOST_CHECK(!summary_config.hasKeyword("SEPARATE"));
    BOOST_CHECK(!summary_config.hasKeyword("SUMMARY"));
}


BOOST_AUTO_TEST_CASE(EnableRSM) {
    std::string deck_string1 = "";
    std::string deck_string2 = R"(
RUNSUM
)";
    const auto& summary_config1 = createSummary(deck_string1);
    const auto& summary_config2 = createSummary(deck_string2);

    BOOST_CHECK(!summary_config1.createRunSummary());
    BOOST_CHECK(!summary_config1.hasKeyword("RUNSUM"));

    BOOST_CHECK( summary_config2.createRunSummary());
    BOOST_CHECK(!summary_config2.hasKeyword("RUNSUM"));
}


BOOST_AUTO_TEST_CASE(FIPREG) {
    const std::string deck_string = R"(
-- Both the FIPREG and the FIPXYZ region sets have three distinct
-- values (i.e., region IDs).  Consequently, there will be three
-- separate *_REG or *XYZ summary configuration nodes for each
-- region level summary vector requested here.
RPR__REG
/

RPRP_REG
/

RPRH_REG
/

RODENXYZ
/

ROPT_REG
/

RRPV_REG
/

ROEW_REG
/

RHPV_REG
/

)";

    const auto summary_config = createSummary(deck_string);

    const auto numRegKw = 8;
    BOOST_CHECK_EQUAL(summary_config.size(), numRegKw*3);

    BOOST_CHECK( summary_config.hasKeyword("RPR__REG"));
    BOOST_CHECK( summary_config.hasKeyword("RPRP_REG"));
    BOOST_CHECK( summary_config.hasKeyword("RPRH_REG"));
    BOOST_CHECK( summary_config.hasKeyword("RODENXYZ"));
    BOOST_CHECK( summary_config.hasKeyword("ROPT_REG"));
    BOOST_CHECK( summary_config.hasKeyword("RRPV_REG"));
    BOOST_CHECK( summary_config.hasKeyword("ROEW_REG"));
    BOOST_CHECK( summary_config.hasKeyword("RHPV_REG"));
    BOOST_CHECK(!summary_config.hasKeyword("RPR"));
    BOOST_CHECK(!summary_config.match("BPR*"));
    BOOST_CHECK( summary_config.match("RPR*"));

    for (const auto& node : summary_config) {
        if (node.category() == EclIO::SummaryNode::Category::Region) {
            if (node.keyword() == "RODENXYZ") {
                BOOST_CHECK_EQUAL(node.fip_region(), "FIPXYZ");
            }
            else {
                BOOST_CHECK_EQUAL(node.fip_region(), "FIPREG");
            }
        }
    }

    {
        const auto& fip_regions = summary_config.fip_regions();
        BOOST_CHECK_EQUAL(fip_regions.size(), 2U);

        auto reg_iter = fip_regions.find("FIPREG");
        BOOST_CHECK(reg_iter != fip_regions.end());
    }

    {
        auto rpr = summary_config.keywords("RP*");
        BOOST_CHECK_EQUAL(rpr.size(), 9U);
    }

    BOOST_CHECK_MESSAGE(! summary_config.hasKeyword("COPT"),
                        R"(SummaryConfig must NOT have "COPT" vectors)");
}

BOOST_AUTO_TEST_CASE(InterReg_Flows) {
    const auto deck_string = std::string { R"(
ROFT
1 2 /
/

ROFTGXYZ
1 2 /
/

RGFT_XYZ
1 2 /
/

RWFR-XYZ
1 3 /
2 3 /
/

RGFR+XYZ
1 3 /
2 3 /
/
ROFR_XYZ
1 3 /
/
RGFR_XYZ
1 3 /
/
RWFR_XYZ
1 3 /
/

RGFTL
2 3 /
/
)" };

    const auto summary_config = createSummary(deck_string);

    BOOST_CHECK_EQUAL(summary_config.size(), 11);
    BOOST_CHECK(summary_config.hasKeyword("ROFT"));
    BOOST_CHECK(summary_config.hasKeyword("ROFTGXYZ"));
    BOOST_CHECK(summary_config.hasKeyword("RGFT_XYZ"));
    BOOST_CHECK(summary_config.hasKeyword("RWFR-XYZ"));
    BOOST_CHECK(summary_config.hasKeyword("RGFR+XYZ"));
    BOOST_CHECK(summary_config.hasKeyword("ROFR_XYZ"));
    BOOST_CHECK(summary_config.hasKeyword("RGFR_XYZ"));
    BOOST_CHECK(summary_config.hasKeyword("RWFR_XYZ"));
    BOOST_CHECK(summary_config.hasKeyword("RGFTL"));

    const auto fip_regions_ireg = summary_config.fip_regions_interreg_flow();
    const auto expect = std::vector<std::string> {
        "FIPNUM", "FIPXYZ",
    };

    BOOST_CHECK_MESSAGE(std::is_permutation(fip_regions_ireg.begin(), fip_regions_ireg.end(),
                                            expect.begin(), expect.end()),
                        "Inter-regional arrays must match expected set");
}

BOOST_AUTO_TEST_CASE( WOPRL ) {
    const std::string input1 = R"(
WOPRL
   'W_1'  2 /
   'xxx'  2 /
/
)";


const std::string input2 = R"(
WOPRL
   'W_1'  2   /
   'W_1'  999 /
/
)";

    ParseContext parseContext;
    // Invalid well
    parseContext.update(ParseContext::SUMMARY_UNKNOWN_WELL, InputErrorAction::THROW_EXCEPTION);
    BOOST_CHECK_THROW(createSummary( input1, parseContext ), OpmInputError);

    // Invalid completion
    parseContext.update(ParseContext::SUMMARY_UNHANDLED_KEYWORD, InputErrorAction::THROW_EXCEPTION);
    BOOST_CHECK_THROW(createSummary( input2, parseContext ), OpmInputError);


    parseContext.update(ParseContext::SUMMARY_UNHANDLED_KEYWORD, InputErrorAction::IGNORE);
    parseContext.update(ParseContext::SUMMARY_UNKNOWN_WELL, InputErrorAction::IGNORE);
    const auto& summary_config1 = createSummary(input1, parseContext);
    BOOST_CHECK(summary_config1.hasKeyword("WOPRL__2"));
    BOOST_CHECK_EQUAL(summary_config1.size(), 1);

    const auto& summary_config2 = createSummary(input2, parseContext );
    BOOST_CHECK(summary_config2.hasKeyword("WOPRL__2"));
    BOOST_CHECK(!summary_config2.hasKeyword("WOPRL999"));
    const auto& node = summary_config2[0];
    BOOST_CHECK_EQUAL( node.number(), 2 );
    BOOST_CHECK(node.type() == EclIO::SummaryNode::Type::Rate);
}

BOOST_AUTO_TEST_CASE( COPRL ) {
    const std::string input1 = R"(
COPRL
   'W_1'  3 7 2 /
   'xxx'  3 7 2 /
/
)";


const std::string input2 = R"(
COPRL
   'W_1'  3 7 2   /
   'W_1'  2 6 1   /
/
)";

const std::string input3 = R"(
COPRL
   'W_1'  /
/
)";

    ParseContext parseContext;
    // Invalid well
    parseContext.update(ParseContext::SUMMARY_UNKNOWN_WELL, InputErrorAction::THROW_EXCEPTION);
    BOOST_CHECK_THROW(createSummary( input1, parseContext ), OpmInputError);

    // Invalid connection
    parseContext.update(ParseContext::SUMMARY_UNHANDLED_KEYWORD, InputErrorAction::THROW_EXCEPTION);
    BOOST_CHECK_THROW(createSummary( input2, parseContext ), OpmInputError);


    parseContext.update(ParseContext::SUMMARY_UNHANDLED_KEYWORD, InputErrorAction::IGNORE);
    parseContext.update(ParseContext::SUMMARY_UNKNOWN_WELL, InputErrorAction::IGNORE);
    const auto& summary_config1 = createSummary(input1, parseContext);
    BOOST_CHECK(summary_config1.hasKeyword("COPRL"));
    BOOST_CHECK_EQUAL(summary_config1.size(), 1);


    EclipseGrid grid(10,10,10);
    const auto g1 = grid.getGlobalIndex(1,1,0) + 1;
    const auto g2 = grid.getGlobalIndex(1,1,1) + 1;
    const auto g3 = grid.getGlobalIndex(2,6,1) + 1;

    const auto& summary_config2 = createSummary(input2, parseContext );
    BOOST_CHECK(summary_config2.hasKeyword("COPRL"));
    BOOST_CHECK_EQUAL( summary_config2.size(), 1);
    {
        const auto& node = summary_config2[0];
        BOOST_CHECK_EQUAL( node.number(),  g3);
        BOOST_CHECK(node.type() == EclIO::SummaryNode::Type::Rate);
    }


    const auto& summary_config3 = createSummary(input3, parseContext );
    BOOST_CHECK(summary_config3.hasKeyword("COPRL"));
    BOOST_CHECK_EQUAL( summary_config3.size(), 3);
    {
        const auto& node = summary_config3[0];
        BOOST_CHECK_EQUAL( node.number(),  g1);
    }
    {
        const auto& node = summary_config3[1];
        BOOST_CHECK_EQUAL( node.number(),  g2);
    }
    {
        const auto& node = summary_config3[2];
        BOOST_CHECK_EQUAL( node.number(),  g3);
    }
}




BOOST_AUTO_TEST_CASE( WBP ) {
    const std::string input = R"(
MSUMERR

MSUMLINP

WBP
/

WBP4
/

WBP5
/

WBP9
/
)";

    const auto& summary_config = createSummary(input);

    BOOST_CHECK(summary_config.hasKeyword("WBP"));
    BOOST_CHECK(summary_config.hasKeyword("WBP4"));
    BOOST_CHECK(summary_config.hasKeyword("WBP5"));
    BOOST_CHECK(summary_config.hasKeyword("WBP9"));
}

BOOST_AUTO_TEST_CASE( SUMMARY_INVALID_FIPNUM ) {
    const std::string input = R"(
RPR__ABC
1 2 3 /

RWIP_REG
1 2 3 /
)";

    const std::string input_too_large = R"(
RPR
1 2 3  99 /
)";

    const std::string input_empty= R"(
RPR__REG
15 /
)";
    ParseContext parse_context;
    {
        parse_context.update(ParseContext::SUMMARY_INVALID_FIPNUM, InputErrorAction::IGNORE);
        const auto& summary_config = createSummary(input, parse_context);
        BOOST_CHECK(summary_config.hasKeyword("RWIP_REG"));
        BOOST_CHECK(!summary_config.hasKeyword("RPR__ABC"));
    }
    {
        parse_context.update(ParseContext::SUMMARY_INVALID_FIPNUM, InputErrorAction::THROW_EXCEPTION);
        BOOST_CHECK_THROW(createSummary(input, parse_context), std::exception);
    }

    {
        parse_context.update(ParseContext::SUMMARY_REGION_TOO_LARGE, InputErrorAction::THROW_EXCEPTION);
        BOOST_CHECK_THROW(createSummary(input_too_large, parse_context), std::exception);
    }

    {
        parse_context.update(ParseContext::SUMMARY_REGION_TOO_LARGE, InputErrorAction::IGNORE);
        const auto summary_config = createSummary(input_too_large, parse_context);
        BOOST_CHECK_EQUAL( summary_config.size(), 3);
    }

    {
        const auto summary_config = createSummary(input_empty, parse_context);
        BOOST_CHECK_EQUAL( summary_config.size(), 1);
    }
}

BOOST_AUTO_TEST_CASE(Compositional_Vectors)
{
    const auto input = std::string { R"(
FOPR
FODN
FGDN
FXMF
 1 /
FYMF
 2 /
FZMF
 3 /
FCHMR
 1 /
FCHMT
 2 /
FCMIR
 3 /
FCMIT
 1 /
GCHMR
 'OP' 1 /
 'G'  2 /
/
GCHMT
 'OP' 3 /
/
WZMF
 '*' 1 /
 'W_1' 2 /
/
WCMPR
 '*' 1 /
/
WHMPR
 'W_1' 'W_3' /
WHMIT
/
BXMF
 1 1 1 2 /
 1 1 3 1 /
/
BZMF
 2 3 4 1 /
/
CKFR
 'W_1' 1 1 3 3 /
/
)" };

    const auto deck = createDeck(input);
    BOOST_CHECK_EQUAL(deck["FYMF"].back().getRecord(0).getItem("COMP_NUM").get<int>(0), 2);

    const auto& gchmr = deck["GCHMR"].back();
    BOOST_REQUIRE_EQUAL(gchmr.size(), std::size_t{2});
    BOOST_CHECK_EQUAL(gchmr.getRecord(1).getItem("GROUP").getTrimmedString(0), "G");
    BOOST_CHECK_EQUAL(gchmr.getRecord(1).getItem("COMP_NUM").get<int>(0), 2);

    const auto& wzmf = deck["WZMF"].back();
    BOOST_REQUIRE_EQUAL(wzmf.size(), std::size_t{2});
    BOOST_CHECK_EQUAL(wzmf.getRecord(1).getItem("WELLS").getTrimmedString(0), "W_1");
    BOOST_CHECK_EQUAL(wzmf.getRecord(1).getItem("COMP_NUM").get<int>(0), 2);

    BOOST_CHECK_EQUAL(deck["WCMPR"].back().getRecord(0).getItem("COMP_NUM").get<int>(0), 1);
    const auto& whmpr = deck["WHMPR"].back();
    BOOST_REQUIRE_EQUAL(whmpr.size(), std::size_t{1});
    const auto& whmpr_wells = whmpr.getRecord(0).getItem("WELLS");
    BOOST_REQUIRE_EQUAL(whmpr_wells.data_size(), std::size_t{2});
    BOOST_CHECK_EQUAL(whmpr_wells.getTrimmedString(0), "W_1");
    BOOST_CHECK_EQUAL(whmpr_wells.getTrimmedString(1), "W_3");
    BOOST_CHECK_EQUAL(deck["WHMIT"].back().getRecord(0).getItem("WELLS").data_size(),
                      std::size_t{0});

    const auto& bxmf = deck["BXMF"].back();
    BOOST_REQUIRE_EQUAL(bxmf.size(), std::size_t{2});
    BOOST_CHECK_EQUAL(bxmf.getRecord(1).getItem("K").get<int>(0), 3);
    BOOST_CHECK_EQUAL(bxmf.getRecord(1).getItem("COMP_NUM").get<int>(0), 1);

    const auto& bzmf = deck["BZMF"].back();
    BOOST_REQUIRE_EQUAL(bzmf.size(), std::size_t{1});
    BOOST_CHECK_EQUAL(bzmf.getRecord(0).getItem("K").get<int>(0), 4);
    BOOST_CHECK_EQUAL(bzmf.getRecord(0).getItem("COMP_NUM").get<int>(0), 1);

    const auto& ckfr = deck["CKFR"].back();
    BOOST_REQUIRE_EQUAL(ckfr.size(), std::size_t{1});
    BOOST_CHECK_EQUAL(ckfr.getRecord(0).getItem("WELL").getTrimmedString(0), "W_1");
    BOOST_CHECK_EQUAL(ckfr.getRecord(0).getItem("COMP_NUM").get<int>(0), 3);

    // Accepted in the SUMMARY section, but not evaluated.
    const auto summary = createSummary(input);
    BOOST_CHECK_EQUAL(summary.size(), std::size_t{1});
    BOOST_CHECK(summary.hasKeyword("FOPR"));
}
