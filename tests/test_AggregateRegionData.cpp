/*
  Copyright (c) 2026 NORCE Norwegian Research Centre AS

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

#define BOOST_TEST_MODULE Aggregate_Region_Data

#include <boost/test/unit_test.hpp>

#include <opm/output/eclipse/AggregateRegionData.hpp>

#include <opm/output/eclipse/VectorItems/regrpt.hpp>

#include <opm/output/eclipse/Inplace.hpp>

#include <opm/io/eclipse/EclUtil.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/common/utility/TimeService.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {
    using Opm::RestartIO::Helpers::AggregateRegionData;
    using Quantity = Opm::RestartIO::Helpers::VectorItems::RegRpt::Quantity;

    // Three cells.  Region sets FIPNUM (regions 1, 2, 3) and FIPCOL (regions
    // 1, 1, 2).  Three declared region sets unless otherwise specified.
    Opm::EclipseState makeState(const std::string& phases,
                                const std::string& regdims = "3 3",
                                const std::string& regions = "")
    {
        return Opm::EclipseState { Opm::Parser{}.parseString(R"(RUNSPEC
DIMENS
  3 1 1 /
METRIC
)" + phases + R"(
REGDIMS
  )" + regdims + R"( /
GRID
DXV
  3*100 /
DYV
  100 /
DZV
  10 /
TOPS
  3*2000 /
PORO
  3*0.3 /
PERMX
  3*100 /
COPY
  PERMX PERMY /
  PERMX PERMZ /
/
PROPS
REGIONS
FIPNUM
  1 2 3 /
FIPCOL
  1 1 2 /
)" + regions) };
    }

    Opm::SummaryState makeSummaryState()
    {
        return Opm::SummaryState { Opm::TimeService::now(), 0.0 };
    }
} // Anonymous namespace

BOOST_AUTO_TEST_SUITE(Static_Arrays)

namespace {
    void checkDims(const std::string&      phases,
                   const std::vector<int>& expect10To16)
    {
        const auto data = AggregateRegionData { makeState(phases) };
        const auto& dims = data.getRegDims();

        BOOST_REQUIRE_EQUAL(dims.size(), std::size_t{40});

        BOOST_CHECK_EQUAL(dims[0], expect10To16.back() + 2);
        BOOST_CHECK_EQUAL(dims[1], 3);
        BOOST_CHECK_EQUAL(dims[2], -17);
        BOOST_CHECK_EQUAL(dims[3], 3);
        BOOST_CHECK_EQUAL(dims[4], 29);
        BOOST_CHECK_EQUAL(dims[5], 1);

        BOOST_CHECK_EQUAL_COLLECTIONS(dims.begin() + 9, dims.begin() + 16,
                                      expect10To16.begin(), expect10To16.end());

        BOOST_CHECK_EQUAL(dims[16], 1);
        BOOST_CHECK_EQUAL(dims[17], 1);
        BOOST_CHECK(std::all_of(dims.begin() + 18, dims.end(),
                                [](const int i) { return i == 0; }));

        // #region sets * #quantities * #records * #columns
        BOOST_CHECK_EQUAL(data.getRegRpt().size(),
                          static_cast<std::size_t>(3 * (3 + 18) * (3 + 1) * dims[0]));
    }
}

BOOST_AUTO_TEST_CASE(RegDims)
{
    checkDims("OIL\nGAS\nWATER\nDISGAS\nVAPOIL", { 1, 6, 2, 3, 4, 5, 10 });
    checkDims("OIL\nGAS\nWATER\nDISGAS"        , { 1, 5, 2, 3, 4, 1,  7 });
    checkDims("OIL\nGAS\nWATER"                , { 1, 4, 2, 3, 1, 1,  6 });
    checkDims("OIL\nWATER"                     , { 1, 3, 2, 1, 1, 1,  6 });
    checkDims("OIL"                            , { 1, 2, 1, 1, 1, 1,  5 });
}

BOOST_AUTO_TEST_CASE(Phase_Columns)
{
    {
        const auto data = AggregateRegionData { makeState("OIL\nGAS\nWATER\nDISGAS\nVAPOIL") };
        BOOST_CHECK_EQUAL(data.columns().water       , 1);
        BOOST_CHECK_EQUAL(data.columns().gas         , 2);
        BOOST_CHECK_EQUAL(data.columns().dissolvedGas, 3);
        BOOST_CHECK_EQUAL(data.columns().vaporizedOil, 4);
        BOOST_CHECK_EQUAL(data.columns().oil         , 5);
    }

    {
        const auto data = AggregateRegionData { makeState("OIL\nWATER") };
        BOOST_CHECK_EQUAL(data.columns().water       ,  1);
        BOOST_CHECK_EQUAL(data.columns().gas         , -1);
        BOOST_CHECK_EQUAL(data.columns().dissolvedGas, -1);
        BOOST_CHECK_EQUAL(data.columns().vaporizedOil, -1);
        BOOST_CHECK_EQUAL(data.columns().oil         ,  2);
    }
}

BOOST_AUTO_TEST_CASE(Region_Set_Names)
{
    const auto data = AggregateRegionData { makeState("OIL\nWATER") };

    // FIPNUM first, then user defined sets, then those declared but unused.
    const auto& names = data.getFipFamNa();
    BOOST_REQUIRE_EQUAL(names.size(), std::size_t{3});
    BOOST_CHECK_EQUAL(names[0].c_str(), "FIPNUM  ");
    BOOST_CHECK_EQUAL(names[1].c_str(), "FIPCOL  ");
    BOOST_CHECK_EQUAL(names[2].c_str(), "        ");
}

BOOST_AUTO_TEST_CASE(Region_Set_Names_Same_Prefix)
{
    const auto es = makeState("OIL\nWATER", "3 4", R"(FIPUNIT
  1 1 2 /
FIPUNIX
  1 2 2 /
)");

    const auto names = AggregateRegionData::regionSetNames(es);
    BOOST_REQUIRE_EQUAL(names.size(), std::size_t{3});
    BOOST_CHECK_EQUAL(names[0], "FIPNUM");
    BOOST_CHECK_EQUAL(names[1], "FIPCOL");
    BOOST_CHECK_EQUAL(names[2], "FIPUNI");
}

BOOST_AUTO_TEST_CASE(More_Regions_Than_Declared)
{
    const auto data = AggregateRegionData { makeState("OIL\nWATER", "1 1") };

    BOOST_CHECK_EQUAL(data.getRegDims()[1], 3);
    BOOST_CHECK_EQUAL(data.getRegDims()[3], 2);
}

BOOST_AUTO_TEST_CASE(Readable_RegRpt)
{
    const auto data = AggregateRegionData { makeState("OIL\nGAS\nWATER\nDISGAS") };
    const auto& dims = data.getRegDims();
    const auto& cols = data.columns();
    const auto names = data.getFipFamNa().size();
    const auto size  = data.getRegRpt().size();

    BOOST_CHECK(AggregateRegionData::readableRegRpt(dims, names, size, cols));

    // Fewer names than declared region sets.
    BOOST_CHECK(AggregateRegionData::readableRegRpt(dims, names - 1, size, cols));

    // REGRPT not of the size that REGDIMS gives.
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(dims, names, size - 1, cols));
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(dims, names, size + dims[0], cols));
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(dims, names + 1, size, cols));

    // REGDIMS without the number of region sets.
    const auto shortDims = std::vector<int>(dims.begin(), dims.begin() + 3);
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(shortDims, names, size, cols));

    auto narrow = dims;
    --narrow[0];
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(narrow, names, size, cols));

    auto large = dims;
    large[1] = std::numeric_limits<int>::max();
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(large, names, size, cols));

    // Written without GAS: two columns, same record width as three.
    const auto oilWater = AggregateRegionData { makeState("OIL\nWATER") };
    const auto& owDims = oilWater.getRegDims();
    const auto ogw = AggregateRegionData { makeState("OIL\nGAS\nWATER") };
    BOOST_CHECK_EQUAL(owDims[0], ogw.getRegDims()[0]);
    BOOST_CHECK(AggregateRegionData::readableRegRpt(ogw.getRegDims(), ogw.getFipFamNa().size(),
                                                    ogw.getRegRpt().size(), ogw.columns()));
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(owDims, oilWater.getFipFamNa().size(),
                                                      oilWater.getRegRpt().size(), ogw.columns()));

    // Restarted with DISGAS off: three items, not four.
    const auto other = AggregateRegionData { makeState("OIL\nGAS\nWATER") }.columns();
    BOOST_CHECK(! AggregateRegionData::readableRegRpt(dims, names, size, other));
}

BOOST_AUTO_TEST_SUITE_END() // Static_Arrays

// ---------------------------------------------------------------------------

BOOST_AUTO_TEST_SUITE(Dynamic_Values)

BOOST_AUTO_TEST_CASE(Well_Flows)
{
    auto data = AggregateRegionData { makeState("OIL\nGAS\nWATER\nDISGAS") };

    auto st = makeSummaryState();
    st.update_region_var("FIPNUM", "ROPT", 1, 10.0);
    st.update_region_var("FIPNUM", "ROPT", 3, 5.0);
    st.update_region_var("FIPNUM", "RWIT", 2, 7.0);
    st.update_region_var("FIPNUM", "RGPR", 2, 3.0);
    st.update_region_var("FIPNUM", "RGPTS", 1, 6.0);
    st.update_region_var("FIPNUM", "RGPRS", 2, 2.0);
    st.update_region_var("FIPNUM", "RGIR", 1, 4.0);
    st.update_region_var("FIPNUM", "ROIT", 2, 8.0);
    st.update_region_var("FIPNUM", "ROIR", 3, 1.5);
    st.update_region_var("FIPCOL", "ROPT", 1, 10.0);

    data.captureDynamicRegionData(st, {}, {}, Opm::UnitSystem::newMETRIC());

    const auto& x = data.getRegRpt();
    BOOST_CHECK_CLOSE(data.record(0, Quantity::ProductionTotal, 0)[4], 15.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::ProductionTotal, 1)[4], 10.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::ProductionTotal, 3)[4],  5.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::InjectionTotal , 2)[1],  7.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::ProductionRate , 2)[2],  3.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::InjectionRate  , 1)[2],  4.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(1, Quantity::ProductionTotal, 1)[4], 10.0, 1.0e-10);

    // Oil injection.
    BOOST_CHECK_CLOSE(data.record(0, Quantity::InjectionTotal , 2)[4],  8.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::InjectionRate  , 3)[4],  1.5, 1.0e-10);

    // Dissolved gas.
    BOOST_CHECK_CLOSE(data.record(0, Quantity::ProductionTotal, 1)[3],  6.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::ProductionRate , 2)[3],  2.0, 1.0e-10);

    // FIPCOL region 1 oil production total, by position in the array:
    // 4 + 9*(1 + 4*(8 + 21*1)), with 9 items, 4 records and 21 quantities.
    BOOST_CHECK_CLOSE(x[1057], 10.0, 1.0e-10);

    // Ten region values, and nine field values.
    BOOST_CHECK_EQUAL(std::ranges::count_if(x, [](const double v) { return v != 0.0; }), 19);
}

BOOST_AUTO_TEST_CASE(In_Place)
{
    using Phase = Opm::Inplace::Phase;

    auto data = AggregateRegionData { makeState("OIL\nGAS\nWATER\nDISGAS\nVAPOIL") };

    auto initial = Opm::Inplace{};
    auto current = Opm::Inplace{};

    initial.add("FIPNUM", Phase::OIL, 1, 100.0);
    initial.add("FIPNUM", Phase::OIL, 2, 200.0);
    current.add("FIPNUM", Phase::OIL, 1,  90.0);
    current.add("FIPNUM", Phase::WATER, 1, 11.0);
    current.add("FIPNUM", Phase::GAS, 1, 12.0);
    current.add("FIPNUM", Phase::GasInLiquidPhase, 1, 13.0);
    current.add("FIPNUM", Phase::OilInGasPhase, 1, 14.0);
    current.add("FIPCOL", Phase::OIL, 2,  30.0);

    data.captureDynamicRegionData(makeSummaryState(), initial, current,
                                  Opm::UnitSystem::newFIELD());

    const auto stb  = 0.158987294928;     // [m^3]
    const auto mscf = 28.316846592;       // [m^3]

    BOOST_CHECK_CLOSE(data.record(0, Quantity::InitialInPlace, 0)[5], 300.0 / stb, 1.0e-6);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::InitialInPlace, 2)[5], 200.0 / stb, 1.0e-6);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::CurrentInPlace, 1)[1],  11.0 / stb, 1.0e-6);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::CurrentInPlace, 1)[2],  12.0 / mscf, 1.0e-6);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::CurrentInPlace, 1)[3],  13.0 / mscf, 1.0e-6);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::CurrentInPlace, 1)[4],  14.0 / stb, 1.0e-6);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::CurrentInPlace, 1)[5],  90.0 / stb, 1.0e-6);
    BOOST_CHECK_CLOSE(data.record(1, Quantity::CurrentInPlace, 2)[5],  30.0 / stb, 1.0e-6);
}

BOOST_AUTO_TEST_CASE(Inter_Region_Flows)
{
    auto data = AggregateRegionData { makeState("OIL\nWATER") };

    // Pair 1-3 is missing for oil.
    auto st = makeSummaryState();
    st.update_region_var("FIPNUM", "ROFT", Opm::EclIO::combineSummaryNumbers(1, 2),  5.0);
    st.update_region_var("FIPNUM", "ROFT", Opm::EclIO::combineSummaryNumbers(3, 2), -2.0);

    data.captureDynamicRegionData(st, {}, {}, Opm::UnitSystem::newMETRIC());

    const auto first = static_cast<std::size_t>(Quantity::InterRegionTotal);

    BOOST_CHECK_CLOSE(data.record(0, first + 1, 1)[2],  5.0, 1.0e-10); // 1 -> 2
    BOOST_CHECK_CLOSE(data.record(0, first + 0, 2)[2], -5.0, 1.0e-10); // 2 -> 1
    BOOST_CHECK_CLOSE(data.record(0, first + 1, 3)[2], -2.0, 1.0e-10); // 3 -> 2
    BOOST_CHECK_CLOSE(data.record(0, first + 2, 2)[2],  2.0, 1.0e-10); // 2 -> 3

    // Known for region 2 only.
    BOOST_CHECK_EQUAL(data.record(0, Quantity::NetOutflowTotal, 1)[2],  0.0);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::NetOutflowTotal, 2)[2], -3.0, 1.0e-10);
    BOOST_CHECK_EQUAL(data.record(0, Quantity::NetOutflowTotal, 3)[2],  0.0);
}

BOOST_AUTO_TEST_CASE(Net_Outflow_Own_Regions)
{
    // Five regions declared, three in FIPNUM, two in FIPCOL.
    auto data = AggregateRegionData { makeState("OIL\nWATER", "5 3") };

    auto st = makeSummaryState();
    st.update_region_var("FIPNUM", "ROFT", Opm::EclIO::combineSummaryNumbers(1, 2), 5.0);
    st.update_region_var("FIPNUM", "ROFT", Opm::EclIO::combineSummaryNumbers(1, 3), 1.0);
    st.update_region_var("FIPNUM", "ROFT", Opm::EclIO::combineSummaryNumbers(2, 3), 0.0);
    st.update_region_var("FIPCOL", "ROFT", Opm::EclIO::combineSummaryNumbers(2, 1), 4.0);

    data.captureDynamicRegionData(st, {}, {}, Opm::UnitSystem::newMETRIC());

    BOOST_CHECK_CLOSE(data.record(0, Quantity::NetOutflowTotal, 1)[2],  6.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::NetOutflowTotal, 2)[2], -5.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(0, Quantity::NetOutflowTotal, 3)[2], -1.0, 1.0e-10);

    BOOST_CHECK_CLOSE(data.record(1, Quantity::NetOutflowTotal, 1)[2], -4.0, 1.0e-10);
    BOOST_CHECK_CLOSE(data.record(1, Quantity::NetOutflowTotal, 2)[2],  4.0, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(Repeated_Capture)
{
    auto data = AggregateRegionData { makeState("OIL\nWATER") };

    auto st = makeSummaryState();
    st.update_region_var("FIPNUM", "ROPT", 1, 10.0);
    data.captureDynamicRegionData(st, {}, {}, Opm::UnitSystem::newMETRIC());

    // No values remain from the first capture.
    data.captureDynamicRegionData(makeSummaryState(), {}, {}, Opm::UnitSystem::newMETRIC());
    BOOST_CHECK(std::ranges::all_of(data.getRegRpt(), [](const double v) { return v == 0.0; }));
}

BOOST_AUTO_TEST_CASE(Size_Limit)
{
    const auto es = makeState("OIL\nWATER");
    const auto size = AggregateRegionData { es }.getRegRpt().size();

    auto data = AggregateRegionData { es, size - 1 };
    BOOST_CHECK(data.regRptTooLarge());
    BOOST_CHECK(data.getRegRpt().empty());
    BOOST_CHECK_EQUAL(data.requiredRegRptSize(), size);
    BOOST_CHECK_THROW(data.record(0, Quantity::ProductionTotal, 1), std::bad_optional_access);

    auto st = makeSummaryState();
    st.update_region_var("FIPNUM", "ROPT", 1, 10.0);
    data.captureDynamicRegionData(st, {}, {}, Opm::UnitSystem::newMETRIC());
    BOOST_CHECK(data.getRegRpt().empty());

    BOOST_CHECK(! AggregateRegionData(es, size).regRptTooLarge());
    BOOST_CHECK(data.getFipFamNa().empty());
}

BOOST_AUTO_TEST_SUITE_END() // Dynamic_Values
