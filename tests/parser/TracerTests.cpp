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
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/TracerConfig.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>

#include <vector>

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

Deck createEqualsDeck(const std::string& solution,
                      const std::string& regions = {},
                      const std::string& tracers = "SEA WAT /\nOCE GAS /\n")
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
)xxx" + tracers + R"xxx(/
REGIONS
)xxx" + regions + R"xxx(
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
    BOOST_REQUIRE_EQUAL(it->free_tvdp.size(), 1U);
    BOOST_CHECK_EQUAL(it->free_tvdp.front().numColumns(), 2U);

    ++it;
    BOOST_CHECK_EQUAL(it->name, "OCE");
    BOOST_CHECK_EQUAL(it->phase, Phase::GAS);
    BOOST_CHECK_EQUAL(it->free_concentration.value().size(), 1000U);
    BOOST_CHECK_EQUAL(it->free_concentration.value().front(), 1.0);
    BOOST_CHECK_EQUAL(it->free_concentration.value().back(), 3.0);
    BOOST_CHECK(it->free_tvdp.empty());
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
    BOOST_CHECK(sea.free_tvdp.empty());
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

BOOST_AUTO_TEST_CASE(Tracer_region_arrays_are_integer_regions)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
DIMENS
  1 1 4 /
OIL
WATER
TABDIMS
/
EQLDIMS
  2 /
GRID
DXV
  100 /
DYV
  100 /
DZV
  4*10 /
DEPTHZ
  4*2000.0 /
PORO
  4*0.25 /
PERMX
  4*100 /
PERMY
  4*100 /
PERMZ
  4*10 /
REGIONS
EQLNUM
  1 1 2 2 /
TNUMFSEA
  2 2 1 1 /
COPY
  EQLNUM TNUMCT1 /
/
)");

    const auto state = EclipseState{deck};
    const auto& fp = state.fieldProps();
    BOOST_CHECK(fp.get_int("TNUMFSEA") == (std::vector<int>{2, 2, 1, 1}));
    BOOST_CHECK(fp.get_int("TNUMCT1") == (std::vector<int>{1, 1, 2, 2}));
}

BOOST_AUTO_TEST_CASE(Black_oil_tracer_has_a_depth_table_per_tracer_region)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
DIMENS
  1 1 2 /
OIL
GAS
WATER
EQLDIMS
  2 1* 1* 2 /
GRID
DXV
  100 /
DYV
  100 /
DZV
  2*10 /
DEPTHZ
  4*2000.0 /
PORO
  2*0.25 /
ACTNUM
  1 0 /
PROPS
TRACER
SEA  WAT  /
OCE  GAS  /
/
REGIONS
TNUMFOCE
  2 3 /  -- Only the inactive cell has an out-of-range region.
SOLUTION
TVDPFSEA
1000   0.0
5000   0.0 /
1000   1.0
5000   1.0 /
TVDPFOCE
1000   0.0
5000   0.0 /
1000   0.5
5000   0.5 /
TVDPSOCE
1000   0.0
5000   0.0 /
1000   0.25
5000   0.25 /
)");

    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();

    const auto& sea = tc["SEA"];
    BOOST_CHECK(!sea.component.has_value());
    BOOST_CHECK_EQUAL(sea.free_region(), "TNUMFSEA");
    BOOST_REQUIRE_EQUAL(sea.free_tvdp.size(), 2U);
    BOOST_CHECK_CLOSE(sea.free_tvdp[1].evaluate("TRACER_CONCENTRATION", 2000.0), 1.0, 1.0e-10);
    BOOST_CHECK(sea.solution_tvdp.empty());

    const auto& oce = tc["OCE"];
    BOOST_CHECK_EQUAL(oce.solution_region(), "TNUMSOCE");
    BOOST_REQUIRE_EQUAL(oce.free_tvdp.size(), 2U);
    BOOST_REQUIRE_EQUAL(oce.solution_tvdp.size(), 2U);
    BOOST_CHECK_CLOSE(oce.solution_tvdp[1].evaluate("TRACER_CONCENTRATION", 2000.0), 0.25, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(Black_oil_tracer_checks_active_regions_for_each_table)
{
    const auto free = createEqualsDeck("TVDPFOCE\n 1000 0.1 /\n", "TNUMFOCE\n 11*1 0 /\n");
    BOOST_CHECK_THROW(EclipseState{free}, OpmInputError);

    const auto solution = createEqualsDeck("TBLKFOCE\n 12*0.1 /\nTVDPSOCE\n 1000 0.2 /\n",
                                           "EQUALS\n TNUMSOCE 2 /\n/\n");
    BOOST_CHECK_THROW(EclipseState{solution}, OpmInputError);
}

BOOST_AUTO_TEST_CASE(Black_oil_free_and_solution_tracers_choose_inputs_independently)
{
    const auto freeBlock = std::string{"TBLKFOCE\n 12*0.1 /\n"};
    const auto solBlock = std::string{"TBLKSOCE\n 12*0.2 /\n"};
    const auto freeTable = std::string{"TVDPFOCE\n 1000 0.3 /\n"};
    const auto solTable = std::string{"TVDPSOCE\n 1000 0.4 /\n"};

    {
        const auto state = EclipseState{createEqualsDeck(freeBlock + freeTable + solTable)};
        const auto& tracer = state.tracer()["OCE"];
        BOOST_CHECK_EQUAL(tracer.free_concentration.value().front(), 0.1);
        BOOST_CHECK(tracer.free_tvdp.empty());
        BOOST_REQUIRE_EQUAL(tracer.solution_tvdp.size(), 1U);
        BOOST_CHECK_EQUAL(tracer.solution_tvdp.front().evaluate("TRACER_CONCENTRATION", 1000.0), 0.4);
    }
    {
        const auto state = EclipseState{createEqualsDeck(freeTable + solBlock + solTable)};
        const auto& tracer = state.tracer()["OCE"];
        BOOST_REQUIRE_EQUAL(tracer.free_tvdp.size(), 1U);
        BOOST_CHECK_EQUAL(tracer.free_tvdp.front().evaluate("TRACER_CONCENTRATION", 1000.0), 0.3);
        BOOST_CHECK_EQUAL(tracer.solution_concentration.value().front(), 0.2);
        BOOST_CHECK(tracer.solution_tvdp.empty());
    }
    {
        const auto state = EclipseState{createEqualsDeck(solTable)};
        const auto& tracer = state.tracer()["OCE"];
        BOOST_CHECK(!tracer.free_concentration);
        BOOST_CHECK(tracer.free_tvdp.empty());
        BOOST_REQUIRE_EQUAL(tracer.solution_tvdp.size(), 1U);
        BOOST_CHECK_EQUAL(tracer.solution_tvdp.front().evaluate("TRACER_CONCENTRATION", 1000.0), 0.4);
    }
    {
        const auto state = EclipseState{createEqualsDeck(solBlock)};
        BOOST_CHECK_EQUAL(state.tracer()["OCE"].solution_concentration.value().front(), 0.2);
    }
}

namespace {

Deck createCompositionalTracerDeck(const std::string& tracerInput,
                                   const std::string& names = "C1 CO2")
{
    return Parser{}.parseString(R"(RUNSPEC
DIMENS
  1 1 2 /
OIL
GAS
WATER
EQLDIMS
  2 1* 1* 2 /
COMPS
  2 /
GRID
DXV
  100 /
DYV
  100 /
DZV
  2*10 /
DEPTHZ
  4*2000.0 /
PORO
  2*0.25 /
PROPS
CNAMES
  )" + names + R"( /
TRACER
)" + tracerInput);
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(Compositional_tracer_is_associated_with_a_component)
{
    const auto deck = createCompositionalTracerDeck(R"(
CT1  CO2   /
WT   WATER /
/
SOLUTION
TVDPCT1
1000   0.0
5000   0.0 /
1000   1.0
5000   1.0 /
TBLKWT
1.0 2.0 /
EQUALS
  'TBLKWT' 3.0 1 1 1 1 2 2 /
/
)");

    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();

    const auto& ct1 = tc["CT1"];
    BOOST_CHECK_EQUAL(ct1.component.value(), "CO2");
    BOOST_CHECK_EQUAL(ct1.free_region(), "TNUMCT1");
    BOOST_REQUIRE_EQUAL(ct1.free_tvdp.size(), 2U);
    BOOST_CHECK_CLOSE(ct1.free_tvdp[1].evaluate("TRACER_CONCENTRATION", 2000.0), 1.0, 1.0e-10);

    const auto& wt = tc["WT"];
    BOOST_CHECK_EQUAL(wt.component.value(), "WATER");
    BOOST_CHECK_EQUAL(wt.phase, Phase::WATER);
    BOOST_REQUIRE(wt.free_concentration.has_value());
    BOOST_CHECK(*wt.free_concentration == (std::vector<double>{1.0, 3.0}));
}

BOOST_AUTO_TEST_CASE(Compositional_tracer_matches_trimmed_component_names)
{
    const auto deck = createCompositionalTracerDeck(R"(
CT1 CO2 /
WT  'WATER   ' /
/
)", "C1 'CO2     '");

    const auto state = EclipseState{deck};
    BOOST_CHECK_EQUAL(state.tracer()["CT1"].component.value(), "CO2");
    BOOST_CHECK_EQUAL(state.tracer()["WT"].component.value(), "WATER");
}

BOOST_AUTO_TEST_CASE(Tracer_region_tables_use_SI_depth)
{
    const auto deck = Parser{}.parseString(R"(RUNSPEC
FIELD
DIMENS
  1 1 1 /
OIL
WATER
EQLDIMS
  1 1* 1* 2 /
GRID
DXV
  100 /
DYV
  100 /
DZV
  10 /
DEPTHZ
  4*1500 /
PORO
  0.25 /
PROPS
TRACER
  SEA WAT /
/
REGIONS
TNUMFSEA
  2 /
SOLUTION
TVDPFSEA
  1000 0
  2000 0 /
  1000 0
  2000 1 /
)");

    const auto state = EclipseState{deck};
    const auto& tables = state.tracer()["SEA"].free_tvdp;
    BOOST_REQUIRE_EQUAL(tables.size(), 2U);
    // 1500 ft is 457.2 m, halfway between the two input depths.
    BOOST_CHECK_CLOSE(tables[1].evaluate("TRACER_CONCENTRATION", 457.2), 0.5, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(Compositional_tracer_needs_a_known_component)
{
    const auto deck = createCompositionalTracerDeck(R"(
CT1  GAS /
/
)");

    BOOST_CHECK_THROW(EclipseState{deck}, OpmInputError);
}

BOOST_AUTO_TEST_CASE(Compositional_tracer_checks_active_regions)
{
    const auto deck = createCompositionalTracerDeck(R"(
CT1 CO2 /
/
REGIONS
TNUMCT1
  1 3 /
SOLUTION
TVDPCT1
  1000 0.1 /
  1000 0.2 /
)");
    BOOST_CHECK_THROW(EclipseState{deck}, OpmInputError);
}

BOOST_AUTO_TEST_CASE(Tracer_region_inherits_previous_depth_table)
{
    const auto deck = createCompositionalTracerDeck(R"(
CT1 CO2 /
/
REGIONS
TNUMCT1
  1 2 /
SOLUTION
TVDPCT1
  1000 0.0
  3000 1.0 /
/
)");

    const auto state = EclipseState{deck};
    const auto& tracer = state.tracer()["CT1"];
    const auto& regions = state.fieldProps().get_int(tracer.free_region());
    BOOST_REQUIRE_EQUAL(tracer.free_tvdp.size(), 2U);
    BOOST_REQUIRE_EQUAL(regions.at(1), 2);
    const auto& table = tracer.free_tvdp.at(regions.at(1) - 1);
    BOOST_CHECK_CLOSE(table.evaluate("TRACER_CONCENTRATION", 2000.0), 0.5, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(Tracer_region_needs_first_depth_table)
{
    const auto deck = createCompositionalTracerDeck(R"(
CT1 CO2 /
/
SOLUTION
TVDPCT1
/
  1000 0.0
  3000 1.0 /
)");

    BOOST_CHECK_THROW(EclipseState{deck}, OpmInputError);
}

BOOST_AUTO_TEST_CASE(Component_tracer_summary_units_use_full_name)
{
    const auto deck = createCompositionalTracerDeck(R"(
T1  CO2   KG /
FT1 WATER MOL /
ST1 CO2   G /
/
)");

    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();
    BOOST_CHECK_EQUAL(tc.get_unit_string(state.getUnits(), "WTPTT1"), "KG");
    BOOST_CHECK_EQUAL(tc.get_unit_string(state.getUnits(), "WTPTFT1"), "MOL");
    BOOST_CHECK_EQUAL(tc.get_unit_string(state.getUnits(), "WTPTST1"), "G");
    BOOST_CHECK_EQUAL(tc.get_unit_string(state.getUnits(), "WTPCT1"), "KG/KG");
    BOOST_CHECK_EQUAL(tc.get_unit_string(state.getUnits(), "WTICFT1"), "MOL/SM3");
    BOOST_CHECK_EQUAL(tc.get_unit_string(state.getUnits(), "STFCST1"), "G/KG");
    BOOST_CHECK(tc.findSummaryTracer("WTPCFFT1") == nullptr);
}

BOOST_AUTO_TEST_CASE(Padded_component_tracer_name_uses_matching_array)
{
    const auto deck = createCompositionalTracerDeck(R"(
'CT1   ' CO2 /
/
SOLUTION
TBLKCT1
  1.0 2.0 /
)");

    const auto state = EclipseState{deck};
    const auto& tracer = state.tracer()[0];
    BOOST_CHECK_EQUAL(tracer.name, "CT1");
    BOOST_REQUIRE(tracer.free_concentration.has_value());
    BOOST_CHECK_EQUAL(tracer.free_concentration->at(1), 2.0);
}

BOOST_AUTO_TEST_CASE(Tracer_units_only_apply_to_tracer_vectors)
{
    const auto deck = createCompositionalTracerDeck(R"(
R CO2   KG /
T CO2   MOL /
H WATER G /
/
)");

    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();
    const auto& units = state.getUnits();

    // These ordinary summary vectors end with the name of a tracer.
    BOOST_CHECK(tc.get_unit_string(units, "WGVIR").empty());
    BOOST_CHECK(tc.get_unit_string(units, "GGIMT").empty());
    BOOST_CHECK(tc.get_unit_string(units, "WOPTH").empty());

    BOOST_CHECK_EQUAL(tc.get_unit_string(units, "WTPTR"), "KG");
    BOOST_CHECK_EQUAL(tc.get_unit_string(units, "GTITT"), "MOL");
    BOOST_CHECK_EQUAL(tc.get_unit_string(units, "FTPRH"), "G/DAY");
    BOOST_CHECK_EQUAL(tc.get_unit_string(units, "STFRR"), "KG/DAY");
    BOOST_CHECK_EQUAL(tc.get_unit_string(units, "STFCH"), "G/SM3");
}

BOOST_AUTO_TEST_CASE(Black_oil_tracer_arrays_require_a_phase_prefix)
{
    for (const auto* solution : {"TBLKOCE\n 12*0.5 /\n",
                                 "EQUALS\n TBLKOCE 0.5 /\n/\n",
                                 "TBLKSEA\n 12*0.5 /\n"})
    {
        const auto deck = createEqualsDeck(solution);
        BOOST_CHECK_THROW(EclipseState{deck}, OpmInputError);
    }

    for (const auto* regions : {"TNUMOCE\n 12*1 /\n",
                                "EQLNUM\n 12*1 /\nCOPY\n EQLNUM TNUMOCE /\n/\n"})
    {
        const auto deck = createEqualsDeck("TVDPFOCE\n 1000 0.1 /\n", regions);
        BOOST_CHECK_THROW(EclipseState{deck}, OpmInputError);
    }
}

BOOST_AUTO_TEST_CASE(Black_oil_tracer_names_can_overlap_prefixed_names)
{
    const auto deck = createEqualsDeck(R"(
TBLKFEA
  12*0.1 /
TBLKSEA
  12*0.2 /
)", "TNUMSEA\n 12*1 /\n", "EA GAS /\nSEA WAT /\n");

    const auto state = EclipseState{deck};
    const auto& tc = state.tracer();
    BOOST_CHECK_EQUAL(tc["EA"].free_concentration.value().front(), 0.1);
    BOOST_CHECK_EQUAL(tc["EA"].solution_concentration.value().front(), 0.2);
    BOOST_CHECK(!tc["SEA"].free_concentration.has_value());
    BOOST_CHECK_EQUAL(state.fieldProps().get_int(tc["EA"].solution_region()).front(), 1);

    BOOST_CHECK(tc.findSummaryTracer("WTPCFEA") == &tc["EA"]);
    BOOST_CHECK(tc.findSummaryTracer("WTPCSEA") == &tc["SEA"]);
}
