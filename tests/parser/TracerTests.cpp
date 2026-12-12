/*
  Copyright 2019 SINTEF Digital, Mathematics and Cybernetics.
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

#define BOOST_TEST_MODULE TracerTests

#include <boost/test/unit_test.hpp>

#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/TracerConfig.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

using namespace Opm;

namespace {

Deck createDeck()
{
    // Using a raw string literal with xxx as delimiter.
    return Parser{}.parseString(R"xxx(RUNSPEC
DIMENS
 10 10 10 /
TABDIMS
3 /
GRID
DX
1000*0.25 /
DY
1000*0.25 /
DZ
1000*0.25 /
BOX
1 10 1 10 1 1 /
TOPS
100*0.25 /
ENDBOX
EQLDIMS
 3 1 1 /

PROPS

TRACERS
--  oil  water  gas  env
    1*   1      1    1*   /
TRACER
SEA  WAT  /
OCE  GAS /
/
TVDPFSEA
1000   0.0
5000   0.0 /

SOLUTION

TBLKFOCE
400*1.0 300*2.0 300*3.0 /
)xxx");

}

Deck createEqualsDeck(const std::string& solution)
{
    return Parser{}.parseString(R"xxx(RUNSPEC
DIMENS
 3 2 2 /
TABDIMS
3 /
OIL
GAS
WATER
DISGAS
GRID
DX
12*100 /
DY
12*100 /
DZ
12*10 /
BOX
 1 3  1 2  1 1 /
TOPS
6*2000 /
ENDBOX
PORO
12*0.3 /
PERMX
12*100 /
EQLDIMS
 3 1 1 /

PROPS

TRACERS
--  oil  water  gas  env
    1*   1      1    1*   /
TRACER
SEA  WAT  /
OCE  GAS /
/

SOLUTION
)xxx" + solution);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(TracerConfigTest)
{
    const auto deck = createDeck();
    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();
    BOOST_CHECK_EQUAL(tc.size(), 2U);

    BOOST_CHECK_MESSAGE(! tc.supportsSolutionGasTracer(), "Solution gas tracer should not be supported");
    BOOST_CHECK_MESSAGE(! tc.supportsVaporisedOilTracer(), "Vaporised oil tracer should not be supported");

    auto it = tc.begin();
    BOOST_CHECK_EQUAL(it->name, "SEA");
    BOOST_CHECK_EQUAL(it->phase, Phase::WATER);
    BOOST_CHECK(!it->free_concentration.has_value());
    BOOST_CHECK_EQUAL(it->free_tvdp.value().numColumns(), 2U);

    ++it;
    BOOST_CHECK_EQUAL(it->name, "OCE");
    BOOST_CHECK_EQUAL(it->phase, Phase::GAS);
    BOOST_CHECK_EQUAL(it->free_concentration.value().size(), 1000U);
    BOOST_CHECK_EQUAL(it->free_concentration.value().front(), 1.0);
    BOOST_CHECK_EQUAL(it->free_concentration.value().back(), 3.0);
    BOOST_CHECK(!it->free_tvdp.has_value());
}

BOOST_AUTO_TEST_CASE(TracerEqualsInitTest)
{
    // TBLKF/TBLKS given with EQUALS instead of the explicit TBLK keywords
    const auto deck = createEqualsDeck(R"xxx(
EQUALS
  'TBLKFSEA'  0.5   /
  'TBLKFOCE'  0.1   1 3  1 2  1 1 /
  'TBLKFOCE'  0.2   1 3  1 2  2 2 /
  'TBLKSOCE'  0.0   1 3  1 2  1 2 /
  'TBLKSOCE'  0.3   2 2  1 1  1 2 /
/
)xxx");
    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();
    BOOST_REQUIRE_EQUAL(tc.size(), 2U);

    const auto& sea = tc["SEA"];
    BOOST_REQUIRE(sea.free_concentration.has_value());
    BOOST_CHECK(!sea.solution_concentration.has_value());
    BOOST_CHECK(!sea.free_tvdp.has_value());
    BOOST_REQUIRE_EQUAL(sea.free_concentration->size(), 12U);
    for (const auto& c : *sea.free_concentration) {
        BOOST_CHECK_EQUAL(c, 0.5);
    }

    const auto& oce = tc["OCE"];
    BOOST_REQUIRE(oce.free_concentration.has_value());
    BOOST_REQUIRE(oce.solution_concentration.has_value());
    BOOST_REQUIRE_EQUAL(oce.free_concentration->size(), 12U);
    BOOST_REQUIRE_EQUAL(oce.solution_concentration->size(), 12U);
    for (std::size_t k = 0; k < 2; ++k) {
        for (std::size_t ij = 0; ij < 6; ++ij) {
            const auto cell = k*6 + ij;
            BOOST_CHECK_EQUAL((*oce.free_concentration)[cell], (k == 0) ? 0.1 : 0.2);
            BOOST_CHECK_EQUAL((*oce.solution_concentration)[cell], (ij == 1) ? 0.3 : 0.0);
        }
    }
}

BOOST_AUTO_TEST_CASE(TracerEqualsModifiesTBLKTest)
{
    // EQUALS/ADD/MULTIPLY on top of an explicit TBLK keyword, with BOX
    const auto deck = createEqualsDeck(R"xxx(
TBLKFSEA
  12*1.0 /
BOX
  1 1  1 2  1 2 /
EQUALS
  'TBLKFSEA'  4.0 /
/
ENDBOX
ADD
  'TBLKFSEA'  1.0   3 3  1 2  1 2 /
/
MULTIPLY
  'TBLKFSEA'  10.0  1 3  1 2  2 2 /
/
)xxx");
    const auto state = EclipseState{deck};
    const auto& sea = state.tracer()["SEA"];
    BOOST_REQUIRE(sea.free_concentration.has_value());

    const auto& c = *sea.free_concentration;
    BOOST_REQUIRE_EQUAL(c.size(), 12U);
    // Layer 1: i=1 -> 4, i=2 -> 1, i=3 -> 2
    BOOST_CHECK_EQUAL(c[0], 4.0); BOOST_CHECK_EQUAL(c[1], 1.0); BOOST_CHECK_EQUAL(c[2], 2.0);
    BOOST_CHECK_EQUAL(c[3], 4.0); BOOST_CHECK_EQUAL(c[4], 1.0); BOOST_CHECK_EQUAL(c[5], 2.0);
    // Layer 2: same, multiplied by 10
    BOOST_CHECK_EQUAL(c[6], 40.0); BOOST_CHECK_EQUAL(c[7], 10.0); BOOST_CHECK_EQUAL(c[8], 20.0);
    BOOST_CHECK_EQUAL(c[9], 40.0); BOOST_CHECK_EQUAL(c[10], 10.0); BOOST_CHECK_EQUAL(c[11], 20.0);
}

BOOST_AUTO_TEST_CASE(TracerEqualsPartialInitTest)
{
    // A TBLK array defined with EQUALS must cover all cells
    const auto deck = createEqualsDeck(R"xxx(
EQUALS
  'TBLKFSEA'  0.5   1 3  1 2  1 1 /
/
)xxx");
    BOOST_CHECK_THROW(EclipseState{deck}, std::exception);
}

namespace {

Deck createDiffusionDeck(const std::string& trdif, const std::string& unit = "METRIC")
{
    return Parser{}.parseString(R"xxx(RUNSPEC
DIMENS
 10 10 10 /
TABDIMS
3 /
)xxx" + unit + R"xxx(
GRID
DX
1000*0.25 /
DY
1000*0.25 /
DZ
1000*0.25 /
BOX
  1 10  1 10  1 1 /
TOPS
  100*0.25 /
ENDBOX
EQLDIMS
 3 1 1 /

PROPS

TRACERS
--  oil  water  gas  env
    1*   1      1    1*   /
TRACER
SEA  WAT  /
OCE  GAS /
/
)xxx" + trdif);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(TracerDiffusionTest)
{
    // Different coefficients for the free tracer and the tracer in solution
    const auto deck = createDiffusionDeck("TRDIFSEA\n 1.0E-9 2.0E-9 /\n");
    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();

    // METRIC input is m2/day, stored in SI (m2/s)
    BOOST_CHECK_CLOSE(tc["SEA"].free_diffusion_coefficient, 1.0e-9 / 86400.0, 1e-6);
    BOOST_CHECK_CLOSE(tc["SEA"].solution_diffusion_coefficient, 2.0e-9 / 86400.0, 1e-6);
    // Tracers without a TRDIFxxx keyword have no diffusion
    BOOST_CHECK_EQUAL(tc["OCE"].free_diffusion_coefficient, 0.0);
    BOOST_CHECK_EQUAL(tc["OCE"].solution_diffusion_coefficient, 0.0);
}

BOOST_AUTO_TEST_CASE(TracerDiffusionSolutionDefaultTest)
{
    // The coefficient of the tracer in solution defaults to the one of the free tracer
    for (const auto* record : {"TRDIFOCE\n 3.0E-9 /\n", "TRDIFOCE\n 3.0E-9 1* /\n"}) {
        const auto state = EclipseState{createDiffusionDeck(record)};
        const auto& tracer = state.tracer()["OCE"];
        BOOST_CHECK_CLOSE(tracer.free_diffusion_coefficient, 3.0e-9 / 86400.0, 1e-6);
        BOOST_CHECK_EQUAL(tracer.solution_diffusion_coefficient, tracer.free_diffusion_coefficient);
    }

    // Both coefficients can be given for several tracers, and 0 for the free tracer only
    const auto state = EclipseState{createDiffusionDeck("TRDIFSEA\n 1.0E-9 /\nTRDIFOCE\n 0.0 4.0E-9 /\n")};
    BOOST_CHECK_CLOSE(state.tracer()["SEA"].free_diffusion_coefficient, 1.0e-9 / 86400.0, 1e-6);
    BOOST_CHECK_EQUAL(state.tracer()["OCE"].free_diffusion_coefficient, 0.0);
    BOOST_CHECK_CLOSE(state.tracer()["OCE"].solution_diffusion_coefficient, 4.0e-9 / 86400.0, 1e-6);
}

BOOST_AUTO_TEST_CASE(TracerDiffusionUnitTest)
{
    // LAB: cm2/hr -> m2/s
    const auto deck = createDiffusionDeck("TRDIFSEA\n 36.0 72.0 /\n", "LAB");
    const auto state = EclipseState{deck};
    BOOST_CHECK_CLOSE(state.tracer()["SEA"].free_diffusion_coefficient, 36.0e-4 / 3600.0, 1e-6);
    BOOST_CHECK_CLOSE(state.tracer()["SEA"].solution_diffusion_coefficient, 72.0e-4 / 3600.0, 1e-6);
}

BOOST_AUTO_TEST_CASE(TracerDiffusionErrorTest)
{
    // Negative diffusion coefficients
    BOOST_CHECK_THROW(EclipseState{createDiffusionDeck("TRDIFSEA\n -1.0E-9 /\n")}, OpmInputError);
    BOOST_CHECK_THROW(EclipseState{createDiffusionDeck("TRDIFSEA\n 1.0E-9 -2.0E-9 /\n")}, OpmInputError);

    // TRDIFxxx for a tracer that is not declared in TRACER is ignored, with a warning
    BOOST_CHECK_NO_THROW(EclipseState{createDiffusionDeck("TRDIFXXX\n 1.0E-9 /\n")});
}

BOOST_AUTO_TEST_CASE(TracerDiffusionWithoutTracerTest)
{
    // TRDIFxxx requires tracers declared with TRACER (requires clause of the keyword)
    BOOST_CHECK_THROW(Parser{}.parseString(R"xxx(RUNSPEC
DIMENS
 10 10 10 /
TABDIMS
3 /
GRID
DX
1000*0.25 /
DY
1000*0.25 /
DZ
1000*0.25 /
BOX
  1 10  1 10  1 1 /
TOPS
  100*0.25 /
ENDBOX
EQLDIMS
 3 1 1 /

PROPS

TRDIFSEA
 1.0E-9 /
)xxx"), OpmInputError);
}

BOOST_AUTO_TEST_CASE(SolutionGasSupportTest)
{
    const auto deck = Parser{}.parseString(R"xxx(RUNSPEC
DIMENS
  5 1 2 /
OIL
GAS
WATER
DISGAS
TABDIMS
/
EQLDIMS
  3 1 1 /
TRACERS
--  oil  water  gas  env
  1*  1      1    1*   /
GRID
DXV
  5*100 /
DYV
  1*100 /
DZV
  5 10 /
DEPTHZ
  12*2000.0 /
EQUALS
  PORO 0.25 /
  PERMX 100 /
  PERMY 100 /
  PERMZ 10 /
/
PROPS
TRACER
SEA  WAT  /
OCE  GAS /
/
TVDPFSEA
1000   0.0
5000   0.0 /
TBLKFOCE
10*0.0 /
)xxx");

    const auto tc = EclipseState{deck}.tracer();

    BOOST_CHECK_MESSAGE(tc.supportsSolutionGasTracer(), "Solution gas tracer should be supported");
    BOOST_CHECK_MESSAGE(! tc.supportsVaporisedOilTracer(), "Vaporised oil tracer should not be supported");
}

BOOST_AUTO_TEST_CASE(VaporisedOilSupportTest)
{
    const auto deck = Parser{}.parseString(R"xxx(RUNSPEC
DIMENS
  5 1 2 /
OIL
GAS
WATER
VAPOIL
TABDIMS
/
EQLDIMS
  3 1 1 /
TRACERS
--  oil  water  gas  env
  1*  1      1    1*   /
GRID
DXV
  5*100 /
DYV
  1*100 /
DZV
  5 10 /
DEPTHZ
  12*2000.0 /
EQUALS
  PORO 0.25 /
  PERMX 100 /
  PERMY 100 /
  PERMZ 10 /
/
PROPS
TRACER
SEA  WAT  /
OCE  GAS  /
/
TVDPFSEA
1000   0.0
5000   0.0 /
TBLKFOCE
10*0.0 /
)xxx");

    const auto tc = EclipseState{deck}.tracer();

    BOOST_CHECK_MESSAGE(! tc.supportsSolutionGasTracer(), "Solution gas tracer should not be supported");
    BOOST_CHECK_MESSAGE(tc.supportsVaporisedOilTracer(), "Vaporised oil tracer should be supported");
}
