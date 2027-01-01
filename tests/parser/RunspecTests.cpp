/*
  Copyright 2016 Statoil ASA.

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

#define BOOST_TEST_MODULE RunspecTests

#include <boost/test/unit_test.hpp>

#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/EclipseState/Runspec.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>

#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/N.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/M.hpp>

#include <stdexcept>

using namespace Opm;

BOOST_AUTO_TEST_CASE(PhaseFromString) {
    BOOST_CHECK_THROW( get_phase("XXX") , std::invalid_argument );
    BOOST_CHECK_THROW( get_phase("WATE") , std::invalid_argument );
    BOOST_CHECK_THROW( get_phase("OI") , std::invalid_argument );
    BOOST_CHECK_THROW( get_phase("OILL") , std::invalid_argument );

    BOOST_CHECK_EQUAL( Phase::OIL  , get_phase("OIL") );
    BOOST_CHECK_EQUAL( Phase::WATER, get_phase("WATER") );
    BOOST_CHECK_EQUAL( Phase::WATER, get_phase("WAT") );
    BOOST_CHECK_EQUAL( Phase::GAS  , get_phase("GAS") );
    BOOST_CHECK_EQUAL( Phase::POLYMW  , get_phase("POLYMW") );
}

BOOST_AUTO_TEST_CASE(TwoPhase) {
    const std::string input = R"(
    RUNSPEC
    OIL
    WATER
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 2U, phases.size() );
    BOOST_CHECK(  phases.active( Phase::OIL ) );
    BOOST_CHECK( !phases.active( Phase::GAS ) );
    BOOST_CHECK(  phases.active( Phase::WATER ) );
    BOOST_CHECK( !phases.active( Phase::POLYMW ) );

    const auto ECL_OIL_PHASE = 1 << 0;
    const auto ECL_WATER_PHASE = 1 << 2;

    BOOST_CHECK_EQUAL( ECL_OIL_PHASE + ECL_WATER_PHASE , runspec.eclPhaseMask( ));
}

BOOST_AUTO_TEST_CASE(ThreePhase) {
    const std::string input = R"(
    RUNSPEC
    OIL
    GAS
    WATER
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 3U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( phases.active( Phase::WATER ) );

}


BOOST_AUTO_TEST_CASE(TABDIMS) {
    const std::string input = R"(
    RUNSPEC
    TABDIMS
      1 * 3 * 5 * /
    OIL
    GAS
    WATER
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& tabdims = runspec.tabdims();
    BOOST_CHECK_EQUAL( tabdims.getNumSatTables( ) , 1U );
    BOOST_CHECK_EQUAL( tabdims.getNumPVTTables( ) , 1U );
    BOOST_CHECK_EQUAL( tabdims.getNumSatNodes( ) , 3U );
    BOOST_CHECK_EQUAL( tabdims.getNumPressureNodes( ) , 20U );
    BOOST_CHECK_EQUAL( tabdims.getNumFIPRegions( ) , 5U );
    BOOST_CHECK_EQUAL( tabdims.getNumRSNodes( ) , 20U );
}

BOOST_AUTO_TEST_CASE( EndpointScalingWithoutENDSCALE ) {
    const std::string input = R"(
    RUNSPEC
    )";

    Runspec runspec( Parser{}.parseString( input ) );
    const auto& endscale = runspec.endpointScaling();

    BOOST_CHECK( !endscale );
    BOOST_CHECK( !endscale.directional() );
    BOOST_CHECK( !endscale.nondirectional() );
    BOOST_CHECK( !endscale.reversible() );
    BOOST_CHECK( !endscale.irreversible() );
}

BOOST_AUTO_TEST_CASE ( EndpointScalingWithoutENDSCALE_WithEPSProps ) {
    const auto deck = Parser{}.parseString(R"(RUNSPEC
DIMENS
10 10 3/

PROPS
SWL
300*0.125 /
END
)");

    const auto endscale = Runspec { deck }.endpointScaling();

    BOOST_CHECK_MESSAGE( static_cast<bool>(endscale),
                         "End-point scaling must be activated by SWL keyword");

    BOOST_CHECK_MESSAGE( !endscale.directional(),
                         "Directional end-point scaling must NOT "
                         "be activated by SWL keyword" );

    BOOST_CHECK_MESSAGE( endscale.nondirectional(),
                         "Non-directional end-point scaling must "
                         "be activated by SWL keyword" );

    BOOST_CHECK_MESSAGE( endscale.reversible(),
                         "Reversible nend-point scaling must "
                         "be activated by SWL keyword" );

    BOOST_CHECK_MESSAGE( !endscale.irreversible(),
                         "Irreversible end-point scaling must NOT "
                         "be activated by SWL keyword" );
}

BOOST_AUTO_TEST_CASE ( EndpointScalingWithoutENDSCALE_WithVertProps ) {
    const auto deck = Parser{}.parseString(R"(RUNSPEC
DIMENS
10 10 3/

PROPS
KRORW
300*0.25 /
END
)");

    const auto endscale = Runspec { deck }.endpointScaling();

    BOOST_CHECK_MESSAGE( static_cast<bool>(endscale),
                         "End-point scaling must be activated by KRORW keyword");

    BOOST_CHECK_MESSAGE( !endscale.directional(),
                         "Directional end-point scaling must NOT "
                         "be activated by KRORW keyword" );

    BOOST_CHECK_MESSAGE( endscale.nondirectional(),
                         "Non-directional end-point scaling must "
                         "be activated by KRORW keyword" );

    BOOST_CHECK_MESSAGE( endscale.reversible(),
                         "Reversible nend-point scaling must "
                         "be activated by KRORW keyword" );

    BOOST_CHECK_MESSAGE( !endscale.irreversible(),
                         "Irreversible end-point scaling must NOT "
                         "be activated by KRORW keyword" );
}

BOOST_AUTO_TEST_CASE( EndpointScalingDefaulted ) {
    const std::string input = R"(
    RUNSPEC
    ENDSCALE
        /
    )";

    Runspec runspec( Parser{}.parseString( input ) );
    const auto& endscale = runspec.endpointScaling();

    BOOST_CHECK( endscale );
    BOOST_CHECK( !endscale.directional() );
    BOOST_CHECK( endscale.nondirectional() );
    BOOST_CHECK( endscale.reversible() );
    BOOST_CHECK( !endscale.irreversible() );
}

BOOST_AUTO_TEST_CASE( EndpointScalingDIRECT ) {
    const std::string input = R"(
    RUNSPEC
    ENDSCALE
        DIRECT /
    )";

    Runspec runspec( Parser{}.parseString( input ) );
    const auto& endscale = runspec.endpointScaling();

    BOOST_CHECK( endscale );
    BOOST_CHECK( endscale.directional() );
    BOOST_CHECK( !endscale.nondirectional() );
    BOOST_CHECK( endscale.reversible() );
    BOOST_CHECK( !endscale.irreversible() );
}

BOOST_AUTO_TEST_CASE( EndpointScalingDIRECT_IRREVERS ) {
    const std::string input = R"(
    RUNSPEC
    ENDSCALE
        direct IRREVERS /
    )";

    Runspec runspec( Parser{}.parseString( input ) );
    const auto& endscale = runspec.endpointScaling();

    BOOST_CHECK( endscale );
    BOOST_CHECK( endscale.directional() );
    BOOST_CHECK( !endscale.nondirectional() );
    BOOST_CHECK( !endscale.reversible() );
    BOOST_CHECK( endscale.irreversible() );
}

BOOST_AUTO_TEST_CASE( SCALECRS_without_ENDSCALE ) {
    const std::string input = R"(
    RUNSPEC
    SCALECRS
        /
    )";

    Runspec runspec( Parser{}.parseString( input ) );
    const auto& endscale = runspec.endpointScaling();

    BOOST_CHECK( !endscale );
    BOOST_CHECK( !endscale.twopoint() );
    BOOST_CHECK( !endscale.threepoint() );
}

BOOST_AUTO_TEST_CASE( SCALECRS_N ) {
    const std::string N = R"(
    RUNSPEC
    ENDSCALE
        /
    SCALECRS
        N /
    )";

    const std::string defaulted = R"(
    RUNSPEC
    ENDSCALE
        /
    SCALECRS
        /
    )";

    for( const auto& input : { N, defaulted } ) {
        Runspec runspec( Parser{}.parseString( input ) );
        const auto& endscale = runspec.endpointScaling();

        BOOST_CHECK( endscale );
        BOOST_CHECK( endscale.twopoint() );
        BOOST_CHECK( !endscale.threepoint() );
    }
}

BOOST_AUTO_TEST_CASE( SCALECRS_Y ) {
    const std::string input = R"(
    RUNSPEC
    ENDSCALE
        /
    SCALECRS
        Y /
    )";

    Runspec runspec( Parser{}.parseString( input ) );
    const auto& endscale = runspec.endpointScaling();

    BOOST_CHECK( endscale );
    BOOST_CHECK( !endscale.twopoint() );
    BOOST_CHECK( endscale.threepoint() );
}

BOOST_AUTO_TEST_CASE( endpoint_scaling_throw_invalid_argument ) {

    const std::string inputs[] = {
        R"(
            RUNSPEC
            ENDSCALE
            NODIR IRREVERSIBLE / -- irreversible requires direct
        )",
        R"(
            RUNSPEC
            ENDSCALE
                * IRREVERSIBLE / -- irreversible requires direct *specified*
        )",
        R"(
            RUNSPEC
            ENDSCALE -- ENDSCALE can't take arbitrary input (takes enumeration)
                broken /
        )",
        R"(
            RUNSPEC
            ENDSCALE
                /
            SCALECRS -- SCALECRS takes YES/NO
                broken /
        )",
    };

    for( auto&& input : inputs ) {
        auto deck = Parser{}.parseString( input );
        BOOST_CHECK_THROW( Runspec{ deck }, std::invalid_argument );
    }
}

BOOST_AUTO_TEST_CASE(WELLDIMS_FullSpec)
{
    const auto input = std::string {
        R"(
RUNSPEC

WELLDIMS
   130  36  15  84 /
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wd.maxConnPerWell(), 36);   // WELLDIMS(2)
    BOOST_CHECK_EQUAL(wd.maxWellsPerGroup(), 84); // WELLDIMS(4)
    BOOST_CHECK_EQUAL(wd.maxGroupsInField(), 15); // WELLDIMS(3)
}

BOOST_AUTO_TEST_CASE(WELLDIMS_AllDefaulted)
{
    const auto input = std::string {
        R"(
RUNSPEC

WELLDIMS
/
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wd.maxConnPerWell(), 0);   // WELLDIMS(2), defaulted
    BOOST_CHECK_EQUAL(wd.maxWellsPerGroup(), 0); // WELLDIMS(4), defaulted
    BOOST_CHECK_EQUAL(wd.maxGroupsInField(), 0); // WELLDIMS(3), defaulted
}

BOOST_AUTO_TEST_CASE(WELLDIMS_MaxConn)
{
    const auto input = std::string {
        R"(
RUNSPEC

WELLDIMS
1* 36 /
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wd.maxConnPerWell(), 36);  // WELLDIMS(2)
    BOOST_CHECK_EQUAL(wd.maxWellsPerGroup(), 0); // WELLDIMS(4), defaulted
    BOOST_CHECK_EQUAL(wd.maxGroupsInField(), 0); // WELLDIMS(3), defaulted
}

BOOST_AUTO_TEST_CASE(WELLDIMS_MaxGroups)
{
    const auto input = std::string {
        R"(
RUNSPEC

WELLDIMS
2* 4 /
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wd.maxConnPerWell(), 0);   // WELLDIMS(2), defaulted
    BOOST_CHECK_EQUAL(wd.maxWellsPerGroup(), 0); // WELLDIMS(4), defaulted
    BOOST_CHECK_EQUAL(wd.maxGroupsInField(), 4); // WELLDIMS(3)
}

BOOST_AUTO_TEST_CASE(WELLDIMS_MaxWellsInGrp)
{
    const auto input = std::string {
        R"(
RUNSPEC

WELLDIMS
3* 33 /
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wd.maxConnPerWell(), 0);    // WELLDIMS(2), defaulted
    BOOST_CHECK_EQUAL(wd.maxWellsPerGroup(), 33); // WELLDIMS(4)
    BOOST_CHECK_EQUAL(wd.maxGroupsInField(), 0);  // WELLDIMS(3), defaulted
}

BOOST_AUTO_TEST_CASE(WELLDIMS_MaxWList_Dflt)
{
    const auto input = std::string { R"(
RUNSPEC

WELLDIMS
/
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wd.maxWellListsPrWell(), 1); // WELLDIMS(11), defaulted
}

BOOST_AUTO_TEST_CASE(WELLDIMS_MaxWList_Assigned)
{
    const auto input = std::string { R"(
RUNSPEC

WELLDIMS
10* 5 /
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wd.maxWellListsPrWell(), 5); // WELLDIMS(11), assigned
}

BOOST_AUTO_TEST_CASE(WELLDIMS_MaxWList_Zero)
{
    const auto input = std::string { R"(
RUNSPEC

WELLDIMS
10* 0 /
)" };

    const auto wd = Welldims {
        Parser{}.parseString(input)
    };

    // WELLDIMS(11) assigned but reset to at least 1.
    BOOST_CHECK_EQUAL(wd.maxWellListsPrWell(), 1);
}

BOOST_AUTO_TEST_CASE(WSEGDIMS_NotSpecified)
{
    const auto input = std::string {
        R"(
RUNSPEC
)" };

    const auto wsd = WellSegmentDims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wsd.maxSegmentedWells(), 0);         // WSEGDIMS1), defaulted
    BOOST_CHECK_EQUAL(wsd.maxSegmentsPerWell(), 1);        // WSEGDIMS(2), defaulted
    BOOST_CHECK_EQUAL(wsd.maxLateralBranchesPerWell(), 1); // WSEGDIMS(3), defaulted
}

BOOST_AUTO_TEST_CASE(WSEGDIMS_AllDefaulted)
{
    const auto input = std::string {
        R"(
RUNSPEC

WSEGDIMS
/
)" };

    const auto wsd = WellSegmentDims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wsd.maxSegmentedWells(), 0);         // WSEGDIMS1), defaulted
    BOOST_CHECK_EQUAL(wsd.maxSegmentsPerWell(), 1);        // WSEGDIMS(2), defaulted
    BOOST_CHECK_EQUAL(wsd.maxLateralBranchesPerWell(), 1); // WSEGDIMS(3), defaulted
}

BOOST_AUTO_TEST_CASE(WSEGDIMS_MaxSegmentedWells)
{
    const auto input = std::string {
        R"(
RUNSPEC

WSEGDIMS
  11
/
)" };

    const auto wsd = WellSegmentDims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wsd.maxSegmentedWells(), 11);        // WSEGDIMS(1)
    BOOST_CHECK_EQUAL(wsd.maxSegmentsPerWell(), 1);        // WSEGDIMS(2), defaulted
    BOOST_CHECK_EQUAL(wsd.maxLateralBranchesPerWell(), 1); // WSEGDIMS(3), defaulted
}

BOOST_AUTO_TEST_CASE(WSEGDIMS_MaxSegmentsPerWell)
{
    const auto input = std::string {
        R"(
RUNSPEC

WSEGDIMS
  1* 22
/
)" };

    const auto wsd = WellSegmentDims {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wsd.maxSegmentedWells(), 0);         // WSEGDIMS(1), defaulted
    BOOST_CHECK_EQUAL(wsd.maxSegmentsPerWell(), 22);       // WSEGDIMS(2)
    BOOST_CHECK_EQUAL(wsd.maxLateralBranchesPerWell(), 1); // WSEGDIMS(3), defaulted
}

BOOST_AUTO_TEST_CASE(WSEGDIMS_MaxLatBrPerWell)
{
    const auto input = std::string {
        R"(
RUNSPEC

WSEGDIMS
  2* 33
/
)" };

    const auto wsd = WellSegmentDims {
      Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(wsd.maxSegmentedWells(), 0);          // WSEGDIMS(1), defaulted
    BOOST_CHECK_EQUAL(wsd.maxSegmentsPerWell(), 1);         // WSEGDIMS(2), defaulted
    BOOST_CHECK_EQUAL(wsd.maxLateralBranchesPerWell(), 33); // WSEGDIMS(3)
}

BOOST_AUTO_TEST_CASE(AQUDIMS_FullSpec)
{
    const auto input = std::string {
        R"(
RUNSPEC

AQUDIMS
-- 1 2 3 4 5 6 7  8
   3 4 5 6 7 8 9 10 /
)" };

    const auto ad = AquiferDimensions {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(ad.maxAnalyticAquifers(), 7);           // AQUDIMS(5)
    BOOST_CHECK_EQUAL(ad.maxAnalyticAquiferConnections(), 8); // AQUDIMS(6)
}

BOOST_AUTO_TEST_CASE(AQUDIMS_AllDefaulted)
{
    const auto input = std::string {
        R"(
RUNSPEC

AQUDIMS
/
)" };

    const auto ad = AquiferDimensions {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(ad.maxAnalyticAquifers(), 1);           // AQUDIMS(5): Default = 1
    BOOST_CHECK_EQUAL(ad.maxAnalyticAquiferConnections(), 1); // AQUDIMS(6): Default = 1
}

BOOST_AUTO_TEST_CASE(AQUDIMS_MaxAnalyticAquifers)
{
    const auto input = std::string {
        R"(
RUNSPEC

AQUDIMS
-- 1 2 3 4 5
   4*      1729 /
)" };

    const auto ad = AquiferDimensions {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(ad.maxAnalyticAquifers(), 1729); // AQUDIMS(5)
}

BOOST_AUTO_TEST_CASE(AQUDIMS_MaxAnalyticAquiferConnections)
{
    const auto input = std::string {
        R"(
RUNSPEC

AQUDIMS
-- 1 2 3 4 5 6
   5*        42 /
)" };

    const auto ad = AquiferDimensions {
        Parser{}.parseString(input)
    };

    BOOST_CHECK_EQUAL(ad.maxAnalyticAquiferConnections(), 42); // AQUDIMS(6)
}

BOOST_AUTO_TEST_CASE( SWATINIT ) {
    const std::string input = R"(
    SWATINIT
       1000*0.25 /
    )";

    Runspec runspec( Parser{}.parseString( input ) );
    const auto& endscale = runspec.endpointScaling();
    BOOST_CHECK( endscale );
    BOOST_CHECK( !endscale.directional() );
    BOOST_CHECK( endscale.nondirectional() );
    BOOST_CHECK( endscale.reversible() );
    BOOST_CHECK( !endscale.irreversible() );

}

BOOST_AUTO_TEST_CASE(SatFunc_Family)
{
    {
        const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS

TABDIMS
/

PROPS

END
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Undefined,
                            "SatFuncControl Deck-constructor must infer Undefined when Tables missing");
    }

    {
        const auto sfctrl = ::Opm::SatFuncControls{};
        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Undefined,
                            "Default-constructed SatFuncControl must have Undefined keyword family");
    }

    {
        const auto sfctrl = ::Opm::SatFuncControls{ 5.0e-7, ::Opm::SatFuncControls::ThreePhaseOilKrModel::Default, ::Opm::SatFuncControls::KeywordFamily::Family_II };
        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Family_II,
                            "SatFuncControl constructor must assign keyword family");
    }

    {
        const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER

TABDIMS
/

PROPS

SWOF
0 0 1 0
1 1 0 0 /

SGOF
0 0 1 0
1 1 0 0 /
END
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Family_I,
                            "SatFuncControl Deck-constructor must infer Family I from SWOF/SGOF");
    }

    {
        const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
WATER

TABDIMS
/

PROPS

SWOF
0 0 1 0
1 1 0 0 /
END
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Family_I,
                            "SatFuncControl Deck-constructor must infer Family I from SWOF");
    }

    {
        const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER

TABDIMS
/

PROPS

SWOF
0 0 1 0
1 1 0 0 /

SLGOF
0 0 1 0
1 1 0 0 /
END
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Family_I,
                            "SatFuncControl Deck-constructor must infer Family I from SWOF/SLGOF");
    }

    {
        const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS
WATER

TABDIMS
/

PROPS

SWFN
0 0 0
1 1 0 /

SGFN
0 0 0
1 1 0 /

SOF3
0 0 0
1 1 1 /

END
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Family_II,
                            "SatFuncControl Deck-constructor must infer Family II from SWFN/SGFN/SOF3");
    }

    {
        const auto deck = ::Opm::Parser{}.parseString(R"(RUNSPEC
OIL
GAS

TABDIMS
/

PROPS

SGFN
0 0 0
1 1 0 /

SOF2
0 0
1 1 /

END
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_MESSAGE(sfctrl.family() == ::Opm::SatFuncControls::KeywordFamily::Family_II,
                            "SatFuncControl Deck-constructor must infer Family II from SGFN/SOF2");
    }
}

BOOST_AUTO_TEST_CASE(TolCrit)
{
    {
        const auto sfctrl = ::Opm::SatFuncControls{};
        BOOST_CHECK_CLOSE(sfctrl.minimumRelpermMobilityThreshold(), 1.0e-6, 1.0e-10);
        BOOST_CHECK_MESSAGE(sfctrl == ::Opm::SatFuncControls{},
                            "Default-constructed SatFuncControl must equal itself");
    }

    {
        const auto sfctrl = ::Opm::SatFuncControls{ 5.0e-7, ::Opm::SatFuncControls::ThreePhaseOilKrModel::Default, ::Opm::SatFuncControls::KeywordFamily::Family_II };
        BOOST_CHECK_CLOSE(sfctrl.minimumRelpermMobilityThreshold(), 5.0e-7, 1.0e-10);
        BOOST_CHECK_MESSAGE(!(sfctrl == ::Opm::SatFuncControls{}),
                            "Default-constructed SatFuncControl must NOT equal non-default");

        const auto deck = ::Opm::Parser{}.parseString(R"(
TOLCRIT
  5.0E-7 /
)");
        BOOST_CHECK_CLOSE(sfctrl.minimumRelpermMobilityThreshold(),
                          ::Opm::SatFuncControls{deck}.minimumRelpermMobilityThreshold(),
                          1.0e-10);
    }

    {
        const auto deck = ::Opm::Parser{}.parseString(R"(
RUNSPEC
END
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_CLOSE(sfctrl.minimumRelpermMobilityThreshold(), 1.0e-6, 1.0e-10);
    }

    {
        const auto deck = ::Opm::Parser{}.parseString(R"(
TOLCRIT
  5.0E-7 /
)");

        const auto rspec = ::Opm::Runspec{deck};
        const auto sfctrl = rspec.saturationFunctionControls();

        BOOST_CHECK_CLOSE(sfctrl.minimumRelpermMobilityThreshold(), 5.0e-7, 1.0e-10);
    }
}

BOOST_AUTO_TEST_CASE(Solvent) {
    const std::string input = R"(
    RUNSPEC
    OIL
    GAS
    WATER
    SOLVENT
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 4U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( phases.active( Phase::WATER ) );
    BOOST_CHECK( phases.active( Phase::SOLVENT ) );
    BOOST_CHECK( !phases.active( Phase::POLYMW) );


}

BOOST_AUTO_TEST_CASE(Polymer) {
    const std::string input = R"(
    RUNSPEC
    OIL
    GAS
    WATER
    POLYMER
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 4U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( phases.active( Phase::WATER ) );
    BOOST_CHECK( phases.active( Phase::POLYMER ) );
    BOOST_CHECK( !phases.active( Phase::POLYMW) );


}

BOOST_AUTO_TEST_CASE(PolymerMolecularWeight) {
    const std::string input = R"(
    RUNSPEC
    OIL
    WATER
    POLYMER
    POLYMW
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 4U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( !phases.active( Phase::GAS ) );
    BOOST_CHECK( phases.active( Phase::WATER ) );
    BOOST_CHECK( phases.active( Phase::POLYMER ) );
    BOOST_CHECK( phases.active( Phase::POLYMW) );
}


BOOST_AUTO_TEST_CASE(Foam) {
    const std::string input = R"(
    RUNSPEC
    OIL
    GAS
    WATER
    FOAM
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 4U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( phases.active( Phase::WATER ) );
    BOOST_CHECK( phases.active( Phase::FOAM) );

    // not in deck - default constructor.
    const auto& actdims = runspec.actdims();
    BOOST_CHECK_EQUAL(actdims.max_keywords(), 2U);
}

BOOST_AUTO_TEST_CASE(ACTDIMS) {
    const std::string input = R"(
    RUNSPEC
    ACTDIMS
       2* 13 14 /
    )";

    Parser parser;
    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& actdims = runspec.actdims();
    BOOST_CHECK_EQUAL(actdims.max_keywords(), 2U);
    BOOST_CHECK_EQUAL(actdims.max_conditions(), 14U);
}

BOOST_AUTO_TEST_CASE(Co2Storage) {
    const std::string input = R"(
    RUNSPEC
    OIL
    GAS
    CO2STORE
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 2U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( runspec.co2Storage() );


}

BOOST_AUTO_TEST_CASE(Co2Storage_watergas) {
    const std::string input = R"(
    RUNSPEC
    WATER
    GAS
    CO2STORE
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 2U, phases.size() );
    BOOST_CHECK( phases.active( Phase::WATER ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( runspec.co2Storage() );


}

BOOST_AUTO_TEST_CASE(Co2Storage_oilwater) {
    const std::string input = R"(
    RUNSPEC
    OIL
    WATER
    CO2STORE
    )";

    Parser parser;

    auto deck = parser.parseString(input);
    BOOST_CHECK_THROW( Runspec{deck}, std::runtime_error );
}

BOOST_AUTO_TEST_CASE(PorosityModel_SinglePorosityByDefault) {
    const auto deck = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    )");

    const Runspec runspec( deck );
    const auto& model = runspec.porosityModel();

    BOOST_CHECK( model.type() == PorosityModel::Type::SinglePorosity );
    BOOST_CHECK( !model.dualContinuum() );
    BOOST_CHECK( !model.dualPermeability() );
    BOOST_CHECK( !model.fracturePermeabilityScalingActive() );
    BOOST_CHECK( model == PorosityModel{} );
}

BOOST_AUTO_TEST_CASE(PorosityModel_DualPorosity) {
    const auto deck = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPORO
    )");

    const Runspec runspec( deck );
    const auto& model = runspec.porosityModel();

    BOOST_CHECK( model.type() == PorosityModel::Type::DualPorosity );
    BOOST_CHECK( model.dualContinuum() );
    BOOST_CHECK( !model.dualPermeability() );
    BOOST_CHECK( model.fracturePermeabilityScalingActive() );
}

BOOST_AUTO_TEST_CASE(PorosityModel_DualPermeability) {
    const auto deck = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPERM
    )");

    const Runspec runspec( deck );
    const auto& model = runspec.porosityModel();

    BOOST_CHECK( model.type() == PorosityModel::Type::DualPermeability );
    BOOST_CHECK( model.dualContinuum() );      // dual permeability is a dual-continuum model
    BOOST_CHECK( model.dualPermeability() );
    BOOST_CHECK( model.fracturePermeabilityScalingActive() );
}

BOOST_AUTO_TEST_CASE(PorosityModel_DualPorosityAndDualPermeabilityExclusive) {
    BOOST_CHECK_THROW( Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPORO
    DUALPERM
    )"), OpmInputError );

    BOOST_CHECK_THROW( Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPERM
    DUALPORO
    )"), OpmInputError );
}

BOOST_AUTO_TEST_CASE(PorosityModel_FracturePermeabilityScaling) {
    // Dual continuum, scaling switched off by NODPPM.
    {
        const auto deck = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPORO
    NODPPM
    )");

        const Runspec runspec( deck );
        const auto& model = runspec.porosityModel();

        BOOST_CHECK( model.type() == PorosityModel::Type::DualPorosity );
        BOOST_CHECK( !model.fracturePermeabilityScalingActive() );
    }

    // Single porosity: never active, whatever NODPPM says.
    {
        const auto deck = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    NODPPM
    )");

        const Runspec runspec( deck );
        const auto& model = runspec.porosityModel();

        BOOST_CHECK( model.type() == PorosityModel::Type::SinglePorosity );
        BOOST_CHECK( !model.fracturePermeabilityScalingActive() );
    }

    // NODPPM in the GRID section has the same effect.
    {
        const auto deck = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPORO
    GRID
    NODPPM
    )");

        const Runspec runspec( deck );
        const auto& model = runspec.porosityModel();

        BOOST_CHECK( model.type() == PorosityModel::Type::DualPorosity );
        BOOST_CHECK( !model.fracturePermeabilityScalingActive() );
    }
}

BOOST_AUTO_TEST_CASE(PorosityModel_Equality) {
    const auto dualporo = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPORO
    )");

    const auto dualporo_nodppm = Parser{}.parseString(R"(
    RUNSPEC
    OIL
    WATER
    DUALPORO
    NODPPM
    )");

    BOOST_CHECK( PorosityModel{ dualporo } == PorosityModel{ dualporo } );
    BOOST_CHECK( !(PorosityModel{ dualporo } == PorosityModel{ dualporo_nodppm }) );
    BOOST_CHECK( !(PorosityModel{ dualporo } == PorosityModel{}) );
}

BOOST_AUTO_TEST_CASE(PorosityModel_GravityDrainage) {
    const auto model = [](const std::string& runspecKeywords)
    {
        return PorosityModel{ Parser{}.parseString("RUNSPEC\nOIL\nWATER\n" + runspecKeywords) };
    };

    // GRAVDR selects the standard model in both dual-continuum models.
    BOOST_CHECK( model("DUALPORO\nGRAVDR\n").gravityDrainage()
                 == PorosityModel::GravityDrainage::Standard );
    BOOST_CHECK( model("DUALPERM\nGRAVDR\n").gravityDrainage()
                 == PorosityModel::GravityDrainage::Standard );

    // No gravity drainage without GRAVDR, and never in single porosity.
    BOOST_CHECK( model("DUALPORO\n").gravityDrainage() == PorosityModel::GravityDrainage::None );
    BOOST_CHECK( model("GRAVDR\n").gravityDrainage() == PorosityModel::GravityDrainage::None );

    BOOST_CHECK( !(model("DUALPORO\nGRAVDR\n") == model("DUALPORO\n")) );
}

BOOST_AUTO_TEST_CASE(H2Storage) {
    const std::string input = R"(
    RUNSPEC
    OIL
    GAS
    H2STORE
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 2U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( runspec.h2Storage() );


}

BOOST_AUTO_TEST_CASE(NUPCOL_DEFAULT) {
    Nupcol np;
    auto default_value = ParserKeywords::NUPCOL::NUM_ITER::defaultValue;
    auto min_value = ParserKeywords::MINNPCOL::VALUE::defaultValue;
    if (default_value > min_value)
        BOOST_CHECK_EQUAL(np.value(), default_value);
    else
        BOOST_CHECK_EQUAL(np.value(), min_value);
}


BOOST_AUTO_TEST_CASE(NUPCOL) {
    const int min_value = 3;
    Nupcol np(min_value);
    BOOST_CHECK_EQUAL(np.value(), ParserKeywords::NUPCOL::NUM_ITER::defaultValue);

    auto above = min_value + 1;
    auto below = min_value - 1;
    np.update(above);
    BOOST_CHECK_EQUAL(np.value(), above);

    np.update(below);
    BOOST_CHECK_EQUAL(np.value(), min_value);
}

BOOST_AUTO_TEST_CASE(Mech) {
    const std::string input = R"(
    RUNSPEC
    OIL
    GAS
    WATER
    MECH
    )";

    Parser parser;

    auto deck = parser.parseString(input);

    Runspec runspec( deck );
    const auto& phases = runspec.phases();
    BOOST_CHECK_EQUAL( 3U, phases.size() );
    BOOST_CHECK( phases.active( Phase::OIL ) );
    BOOST_CHECK( phases.active( Phase::GAS ) );
    BOOST_CHECK( phases.active( Phase::WATER ) );
    BOOST_CHECK( runspec.mech() );
}

BOOST_AUTO_TEST_CASE(CprTrueImpesAnalytic) {
    Parser parser;

    const Runspec without(parser.parseString("RUNSPEC\nOIL\nWATER\n"));
    BOOST_CHECK( !without.cprTrueImpesAnalytic() );

    const Runspec with(parser.parseString("RUNSPEC\nOIL\nWATER\nCPRTIA\n"));
    BOOST_CHECK( with.cprTrueImpesAnalytic() );
}

BOOST_AUTO_TEST_CASE(MechSolvTpsaLaggedTest)
{
    const std::string input = R"(
        MECH
        MECHSOLV
        TPSA LAGGED /
        )";

    Parser parser;

    auto deck = parser.parseString(input);
    Runspec runspec(deck);
    const auto& mech_solver = runspec.mechSolver();

    BOOST_CHECK(mech_solver.tpsa());
    BOOST_CHECK(mech_solver.laggedScheme());
    BOOST_CHECK(!mech_solver.fixedStressScheme());
}

BOOST_AUTO_TEST_CASE(MechSolvTpsaFixedStressTest)
{
    const std::string input = R"(
        MECH
        MECHSOLV
        TPSA FIXED-STRESS 3 7 /
        )";

    Parser parser;

    auto deck = parser.parseString(input);
    Runspec runspec(deck);
    const auto& mech_solver = runspec.mechSolver();

    BOOST_CHECK(mech_solver.tpsa());
    BOOST_CHECK(mech_solver.fixedStressScheme());
    BOOST_CHECK_EQUAL(mech_solver.fixedStressMinIter(), 3);
    BOOST_CHECK_EQUAL(mech_solver.fixedStressMaxIter(), 7);
    BOOST_CHECK(!mech_solver.laggedScheme());
}

BOOST_AUTO_TEST_CASE(SaltmcTest)
{
    const std::string input = R"(
        RUNSPEC
        CO2STORE
        GAS
        WATER
        SALTMC
        YES /
        )";

    Parser parser;

    // SALTMC with YES input
    auto deck = parser.parseString(input);
    Runspec runspec(deck);
    const auto& saltmc = runspec.multiCompSalt();

    BOOST_CHECK(saltmc.enabled());
    BOOST_CHECK(saltmc.LaliberteCooperDensity());
}

BOOST_AUTO_TEST_CASE(NetworkDims_no_network)
{
    {
        const auto nd = NetworkDims {};
        BOOST_CHECK_MESSAGE(! nd.active(),
                            "Default-constructed NetworkDims must not "
                            "represent a run with active networks");

        BOOST_CHECK_MESSAGE(! nd.extendedNetwork(),
                            "Default-constructed NetworkDims must not "
                            "represent a run with the extended network model");

        BOOST_CHECK_MESSAGE(! nd.standardNetwork(),
                            "Default-constructed NetworkDims must not "
                            "represent a run with the standard network model");
    }

    {
        const auto deck = Parser{}.parseString(R"(
TOLCRIT
  5.0E-7 /
)");
        const auto nd = Runspec{deck}.networkDimensions();

        BOOST_CHECK_MESSAGE(! nd.active(),
                            "NetworkDims from deck without networks must not "
                            "represent a run with active networks");

        BOOST_CHECK_MESSAGE(! nd.extendedNetwork(),
                            "NetworkDims from deck without networks must not "
                            "represent a run with the extended network model");

        BOOST_CHECK_MESSAGE(! nd.standardNetwork(),
                            "NetworkDims from deck without networks must not "
                            "represent a run with the standard network model");
    }
}

BOOST_AUTO_TEST_CASE(NetworkDims_Extended)
{
    const auto deck = Parser{}.parseString(R"(
NETWORK
  42 1729 /
)");
    const auto nd = Runspec{deck}.networkDimensions();

    BOOST_CHECK_MESSAGE(nd.active(),
                        "NetworkDims from deck with NETWORK keyword must "
                        "represent a run with active networks");

    BOOST_CHECK_MESSAGE(nd.extendedNetwork(),
                        "NetworkDims from deck with NETWORK keyword must "
                        "represent a run with the extended network model");

    BOOST_CHECK_MESSAGE(! nd.standardNetwork(),
                        "NetworkDims from deck with NETWORK keyword must not "
                        "represent a run with the standard network model");

    BOOST_CHECK_EQUAL(nd.maxNONodes(), 42);
    BOOST_CHECK_EQUAL(nd.maxNoBranches(), 1729);
    BOOST_CHECK_EQUAL(nd.maxNoBranchesConToNode(), 20);
}

BOOST_AUTO_TEST_CASE(NetworkDims_Standard)
{
    const auto deck = Parser{}.parseString(R"(
GRUPNET
  FIELD 12.34 /
  G 23.45 9999 /
/
)");
    const auto nd = Runspec{deck}.networkDimensions();

    BOOST_CHECK_MESSAGE(nd.active(),
                        "NetworkDims from deck with GRUPNET keyword must "
                        "represent a run with active networks");

    BOOST_CHECK_MESSAGE(! nd.extendedNetwork(),
                        "NetworkDims from deck with GRUPNET keyword must "
                        "represent a run with the extended network model");

    BOOST_CHECK_MESSAGE(nd.standardNetwork(),
                        "NetworkDims from deck without networks must not "
                        "represent a run with the standard network model");

    BOOST_CHECK_EQUAL(nd.maxNONodes(), 0);
    BOOST_CHECK_EQUAL(nd.maxNoBranches(), 0);
    BOOST_CHECK_EQUAL(nd.maxNoBranchesConToNode(), 20);
}

BOOST_AUTO_TEST_CASE(Declared_Maximum_RegionIndex_Default)
{
    const auto deck = Parser{}.parseString(R"(
TABDIMS
/
)");

    const auto maxID = declaredMaxRegionID(Runspec{deck});

    BOOST_CHECK_EQUAL(maxID, std::size_t{1});
}

BOOST_AUTO_TEST_CASE(Declared_Maximum_RegionIndex_TABDIMS)
{
    const auto deck = Parser{}.parseString(R"(
TABDIMS
  4* 5
/
)");

    const auto maxID = declaredMaxRegionID(Runspec{deck});

    BOOST_CHECK_EQUAL(maxID, std::size_t{5});
}

BOOST_AUTO_TEST_CASE(Declared_Maximum_RegionIndex_REGDIMS)
{
    const auto deck = Parser{}.parseString(R"(
REGDIMS
  3
/
)");

    const auto maxID = declaredMaxRegionID(Runspec{deck});

    BOOST_CHECK_EQUAL(maxID, std::size_t{3});
}

BOOST_AUTO_TEST_CASE(Declared_Maximum_RegionIndex_BOTH)
{
    const auto deck = Parser{}.parseString(R"(
TABDIMS
  4* 3
/
REGDIMS
  3
/
)");

    const auto maxID = declaredMaxRegionID(Runspec{deck});

    BOOST_CHECK_EQUAL(maxID, std::size_t{3});
}

BOOST_AUTO_TEST_CASE(Declared_Maximum_RegionIndex_TABDIMS_Max)
{
    const auto deck = Parser{}.parseString(R"(
TABDIMS
  4* 5
/
REGDIMS
  3
/
)");

    const auto maxID = declaredMaxRegionID(Runspec{deck});

    BOOST_CHECK_EQUAL(maxID, std::size_t{5});
}

BOOST_AUTO_TEST_CASE(Declared_Maximum_RegionIndex_REGDIMS_Max)
{
    const auto deck = Parser{}.parseString(R"(
TABDIMS
  4* 3
/
REGDIMS
  6
/
)");

    const auto maxID = declaredMaxRegionID(Runspec{deck});

    BOOST_CHECK_EQUAL(maxID, std::size_t{6});
}

BOOST_AUTO_TEST_CASE(SATOPTS_HYSTER_Any_Position)
{
    const auto hysteresis = [](const std::string& options)
    {
        const auto input = "RUNSPEC\nOIL\nWATER\nGAS\nSATOPTS\n  " + options + " /\n";
        return EclHysterConfig { Parser{}.parseString(input) }.active();
    };

    BOOST_CHECK(hysteresis("HYSTER"));
    BOOST_CHECK(hysteresis("HYSTER DIRECT"));
    BOOST_CHECK(hysteresis("DIRECT HYSTER"));
    BOOST_CHECK(hysteresis("DIRECT IRREVERS hyster"));
    BOOST_CHECK(!hysteresis("DIRECT"));
}

BOOST_AUTO_TEST_CASE(EHYSTR_ModParamTrapped_Carlson)
{
    const auto input = std::string { R"(
RUNSPEC
OIL
WATER
GAS
SATOPTS
  HYSTER /
PROPS
EHYSTR
  1* 0 1* 0.0 KR /
)" };

    const auto hyst = EclHysterConfig { Parser{}.parseString(input) };

    BOOST_CHECK(hyst.active());
    BOOST_CHECK(!hyst.activeWag());
    BOOST_CHECK_EQUAL(hyst.krHysteresisModel(), 0);

    // Item 4 is only relevant to Killough/pc hysteresis and WAG
    // hysteresis, so the default value is retained here.
    BOOST_CHECK_CLOSE(hyst.modParamTrapped(), 0.1, 1.0e-8);
}

BOOST_AUTO_TEST_CASE(EHYSTR_ModParamTrapped_WAG)
{
    const auto input = std::string { R"(
RUNSPEC
OIL
WATER
GAS
TABDIMS
/
SATOPTS
  HYSTER /
PROPS
EHYSTR
  1* 0 1* 0.0 KR /
WAGHYSTR
  1.5 0.0 YES NO NO /
)" };

    const auto hyst = EclHysterConfig { Parser{}.parseString(input) };

    BOOST_CHECK(hyst.active());
    BOOST_CHECK(hyst.activeWag());
    BOOST_CHECK_EQUAL(hyst.krHysteresisModel(), 0);
    BOOST_CHECK_EQUAL(hyst.modParamTrapped(), 0.0);
}

// The items 13 (Killough wetting-phase fix), 14 (Pc scaling) and 15 (extend the
// imbibition Krw, OPM only) are enabled by default.
BOOST_AUTO_TEST_CASE(EHYSTR_BugFixItemsDefaultOn)
{
    const auto deck = [](const std::string& items)
    {
        return Parser{}.parseString(R"(
RUNSPEC
OIL
WATER
GAS
SATOPTS
  HYSTER /
PROPS
EHYSTR
  1* 4 1* 1* BOTH )" + items + R"( /
)");
    };

    const EclHysterConfig defaults { deck("1* 1* 1* 1* 1* 1* 1* 1* 1* 1*") };
    BOOST_CHECK(defaults.fixWettingPhaseKillough());
    BOOST_CHECK(defaults.doPcScaling());
    BOOST_CHECK(defaults.extendImbibitionKrw());

    const EclHysterConfig off { deck("1* 1* 1* 1* 1* 1* 1* 0 0 0") };
    BOOST_CHECK(!off.fixWettingPhaseKillough());
    BOOST_CHECK(!off.doPcScaling());
    BOOST_CHECK(!off.extendImbibitionKrw());

    // hysteresis without an EHYSTR keyword uses the defaults as well
    const EclHysterConfig noEhystr { Parser{}.parseString("RUNSPEC\nOIL\nWATER\nGAS\nSATOPTS\n  HYSTER /\n") };
    BOOST_CHECK(noEhystr.fixWettingPhaseKillough());
    BOOST_CHECK(noEhystr.doPcScaling());
    BOOST_CHECK(noEhystr.extendImbibitionKrw());
}

BOOST_AUTO_TEST_CASE(EHYSTR_ExtendImbibitionKrw)
{
    const auto deck = [](const std::string& item15)
    {
        return Parser{}.parseString(R"(
RUNSPEC
OIL
WATER
GAS
SATOPTS
  HYSTER /
PROPS
EHYSTR
  1* 4 1* 1* BOTH 1* 1* 1* 1* 1* 1* 1* 1* 1* )" + item15 + R"( /
)");
    };

    // item 15 is OPM only and defaults to 1 (extend the imbibition Krw)
    BOOST_CHECK( EclHysterConfig { deck("1*") }.extendImbibitionKrw());
    BOOST_CHECK(!EclHysterConfig { deck("0") }.extendImbibitionKrw());
    BOOST_CHECK( EclHysterConfig { deck("1") }.extendImbibitionKrw());
    BOOST_CHECK_THROW(EclHysterConfig { deck("2") }, std::runtime_error);

    // the item is part of the comparison
    BOOST_CHECK(!(EclHysterConfig { deck("0") } == EclHysterConfig { deck("1") }));
}

BOOST_AUTO_TEST_CASE(EHYSTR_MinPcScanningWidth)
{
    const auto deck = [](const std::string& item16)
    {
        return Parser{}.parseString(R"(
RUNSPEC
OIL
WATER
GAS
SATOPTS
  HYSTER /
PROPS
EHYSTR
  1* 4 1* 1* BOTH 10* )" + item16 + R"( /
)");
    };

    // item 16 is OPM only
    BOOST_CHECK_EQUAL(EclHysterConfig { deck("1*") }.minPcScanningWidth(), 1.0e-4);
    BOOST_CHECK_EQUAL(EclHysterConfig { deck("0") }.minPcScanningWidth(), 0.0);
    BOOST_CHECK_EQUAL(EclHysterConfig { deck("0.01") }.minPcScanningWidth(), 0.01);

    // hysteresis without an EHYSTR keyword uses the default as well
    const EclHysterConfig noEhystr { Parser{}.parseString("RUNSPEC\nOIL\nWATER\nGAS\nSATOPTS\n  HYSTER /\n") };
    BOOST_CHECK_EQUAL(noEhystr.minPcScanningWidth(), 1.0e-4);

    // the item is part of the comparison
    BOOST_CHECK(!(EclHysterConfig { deck("0") } == EclHysterConfig { deck("0.01") }));
}
