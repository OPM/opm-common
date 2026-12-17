/*
   Copyright 2026 Equinor ASA.

   This file is part of the Open Porous Media project (OPM).

   OPM is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   OPM is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with OPM.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "config.h"

#define BOOST_TEST_MODULE Test FluxFile
#include <boost/test/unit_test.hpp>

#include <opm/io/eclipse/EclFile.hpp>
#include <opm/io/eclipse/EclOutput.hpp>
#include <opm/io/eclipse/FluxFile.hpp>

#include <filesystem>
#include <limits>
#include <stdexcept>
#include <cmath>
#include <string>
#include <vector>

#include "WorkArea.hpp"

namespace {

Opm::EclIO::FluxFile::Data sampleData()
{
    using FluxFile = Opm::EclIO::FluxFile;

    FluxFile::Data data;
    data.header.parentNx = 20;
    data.header.parentNy = 30;
    data.header.parentNz = 10;
    data.header.boxI1 = 2;
    data.header.boxJ1 = 9;
    data.header.boxK1 = 1;
    data.header.boxNx = 19;
    data.header.boxNy = 10;
    data.header.boxNz = 10;
    data.header.numCells = 4;
    data.header.numBoundaryFaces = 2;
    data.header.numReportSteps = 2;
    data.header.numPhases = 3;
    data.header.phaseMask = static_cast<int>(FluxFile::Phase::Oil)
                          | static_cast<int>(FluxFile::Phase::Water)
                          | static_cast<int>(FluxFile::Phase::Gas);
    data.header.hasTemperature = true;
    data.header.mode = FluxFile::Mode::Both;
    data.header.sampling = FluxFile::Sampling::Averaged;
    data.header.numSummaryKeys = 2;
    data.header.numSummarySamples = 3;
    data.header.summaryPerTimestep = true;
    data.header.summaryMinSampleInterval = 86400.0;
    // The two records below carry distinct report step numbers, and this flag
    // is now recovered from that rather than read from the file.
    data.header.boundaryPerTimestep = false;
    data.header.boundaryMinSampleInterval = 43200.0;

    data.names = {"BASE", "REGION_2", "METRIC"};
    data.localToGlobal = {248, 249, 268, -1};
    data.boundaryFaces = {
        // The last three members are the exterior cell's PVT region, the depth
        // of its centre and its equilibration region. The second face
        // deliberately leaves all three unrecorded, which is how a file
        // written before they were stored reads back, and has to survive the
        // round trip as such.
        {0, 0, 247, 1.5, 0, 1606.802, 2},
        {2, 3, 288, 2.5},
    };

    // A 3x3 table over three equilibration regions. Deliberately asymmetric:
    // THPRES may be given as irreversible, and reading the pair the wrong way
    // round then silently picks the other direction's threshold.
    data.thresholdPressure = {
        0.0,     53836.49, 0.0,
        0.0,     0.0,      81483.75,
        12345.0, 0.0,      0.0,
    };
    data.summaryKeys = {"FOPR", "GGPR"};

    data.reportSteps.resize(2);
    {
        auto& step = data.reportSteps[0];
        step.reportStep = 0;
        step.simStep = 0;
        step.startTime = 0.0;
        step.stepLength = 0.5;
        step.massRates = {10.0, 11.0, 12.0, 20.0, 21.0, 22.0};
        step.pressures = {200.0, 210.0};
        step.swat = {0.15, 0.25};
        step.sgas = {0.05, 0.15};
        step.rs = {100.0, 110.0};
        step.rv = {5.0, 6.0};
        step.temperature = {330.0, 331.0};
        step.relPerm = {0.40, 0.10, 0.02, 0.35, 0.12, 0.03};
        step.capPressure = {0.0, 1.2e4, -3.0e3, 0.0, 1.1e4, -2.5e3};
        step.externalRegionSums = {
            2.0e9, 3.3e4, 1.4e3, 5.0e-3, 0.0, 0.0, 1.0e7, 0.0,
            2.1e9, 3.4e4, 1.5e3, 6.0e-3, 0.0, 0.0, 1.1e7, 0.0,
        };
    }
    {
        auto& step = data.reportSteps[1];
        step.reportStep = 1;
        step.simStep = 3;
        step.startTime = 0.5;
        step.stepLength = 28.0;
        step.massRates = {13.0, 14.0, 15.0, 23.0, 24.0, 25.0};
        step.pressures = {220.0, 230.0};
        step.swat = {0.16, 0.26};
        step.sgas = {0.06, 0.16};
        step.rs = {120.0, 130.0};
        step.rv = {7.0, 8.0};
        step.temperature = {332.0, 333.0};
        step.relPerm = {0.38, 0.11, 0.04, 0.33, 0.13, 0.05};
        step.capPressure = {0.0, 1.3e4, -3.2e3, 0.0, 1.0e4, -2.4e3};
        step.externalRegionSums = {
            1.9e9, 3.2e4, 1.3e3, 4.0e-3, 0.0, 0.0, 0.9e7, 0.0,
            2.0e9, 3.3e4, 1.4e3, 5.0e-3, 0.0, 0.0, 1.0e7, 0.0,
        };
    }

    // Two report steps, two wells and FIELD plus one group. The injector is
    // not defined at the first step, and has no reference depth, which is
    // held as NaN and has to survive the round trip as such.
    auto& wells = data.parentWells;
    wells.stepStart = {1.5e9, 1.6e9};
    wells.wells = {"P1", "I1"};
    wells.groups = {"FIELD", "G1"};
    wells.wellGroup = {2, 0, 2, 2};
    wells.wellType = {1, 0, 1, 2};
    wells.wellStatus = {1, 0, 1, 3};
    wells.wellEfficiency = {1.0, 1.0, 0.9, 1.0};
    wells.wellRefDepth = {1580.0, std::numeric_limits<double>::quiet_NaN()};
    wells.groupParent = {0, 1, 0, 1};
    wells.groupEfficiency = {1.0, 1.0, 1.0, 0.95};

    // Three triggers of two actions, one matching two wells and one none.
    auto& actions = data.parentActions;
    actions.names = {"PRMAIN1", "INJ_PI", "PRMAIN1"};
    actions.times = {86400.0 * 3.5, 86400.0 * 10.0, 86400.0 * 28.0 + 0.25};
    actions.wellCount = {0, 2, 0};
    actions.wells = {"I1", "P1"};

    // Summary samples are deliberately independent of the report-step
    // sequence: three samples spanning two report steps.
    data.summarySamples = {
        {0.5, {1000.0, 2000.0}},
        {10.0, {1100.0, 2100.0}},
        {28.5, {1200.0, 2200.0}},
    };

    return data;
}

// Append everything in one go. There is no whole-file write: a FLUX file is
// only ever produced by appending, so even a caller holding the complete data
// goes through the writer.
void writeAll(const std::string& filename,
              const bool formatted,
              const Opm::EclIO::FluxFile::Data& data)
{
    Opm::EclIO::FluxFile::Writer writer(filename, formatted, data);
    writer.appendRecords(data.reportSteps);
    writer.appendSummarySamples(data.summarySamples);
    writer.close();
}

void expectRoundTrip(const std::string& filename, const bool formatted)
{
    const auto written = sampleData();
    writeAll(filename, formatted, written);
    const auto readBack = Opm::EclIO::FluxFile::read(filename);
    BOOST_CHECK(readBack == written);
}

Opm::EclIO::FluxFile::Data gasOilData()
{
    using FluxFile = Opm::EclIO::FluxFile;

    auto data = sampleData();
    data.header.numPhases = 2;
    data.header.phaseMask = static_cast<int>(FluxFile::Phase::Oil)
                          | static_cast<int>(FluxFile::Phase::Gas);

    for (auto& step : data.reportSteps) {
        // Drop the water entry, the second of each face's three phases.
        const auto oilGas = [](const std::vector<double>& v)
        { return std::vector<double>{v[0], v[2], v[3], v[5]}; };

        step.massRates = oilGas(step.massRates);
        step.relPerm = oilGas(step.relPerm);
        step.capPressure = oilGas(step.capPressure);
        step.swat.clear();
    }

    return data;
}

} // namespace

BOOST_AUTO_TEST_CASE(BinaryRoundTrip)
{
    WorkArea work;
    expectRoundTrip("SAMPLE.FLUX", false);
}

BOOST_AUTO_TEST_CASE(FormattedRoundTrip)
{
    WorkArea work;
    expectRoundTrip("SAMPLE.FFLUX", true);
}

BOOST_AUTO_TEST_CASE(ExteriorDepthSurvivesTheRoundTrip)
{
    // A reduced run imposes the recorded pressures at the boundary face, while
    // they were measured at the centre of the cell on the far side. It carries
    // them from the one to the other using this depth, so losing it in the file
    // means imposing the exterior cell's pressure at a depth where the exterior
    // cell does not have it -- which in a dipping layer is metres of head.
    WorkArea work;

    const auto written = sampleData();
    writeAll("DEPTH.FLUX", false, written);
    const auto readBack = Opm::EclIO::FluxFile::read("DEPTH.FLUX");

    BOOST_REQUIRE_EQUAL(readBack.boundaryFaces.size(), written.boundaryFaces.size());

    BOOST_CHECK_CLOSE(readBack.boundaryFaces[0].exteriorDepth, 1606.802, 1.0e-10);

    // And a face whose depth the producer never recorded still reads back as
    // unrecorded rather than as a depth of zero, which a consumer would
    // otherwise treat as a real datum.
    BOOST_CHECK(std::isnan(readBack.boundaryFaces[1].exteriorDepth));
}

BOOST_AUTO_TEST_CASE(ThermalTransmissibilitySurvivesTheRoundTrip)
{
    WorkArea work;

    auto written = sampleData();
    writeAll("NOTHERMAL.FLUX", false, written);
    BOOST_CHECK_EQUAL(Opm::EclIO::FluxFile::read("NOTHERMAL.FLUX").boundaryFaces[0].thermalTransmissibility, 0.0);

    written.boundaryFaces[0].thermalTransmissibility = 12.5;
    writeAll("THERMAL.FLUX", false, written);
    const auto readBack = Opm::EclIO::FluxFile::read("THERMAL.FLUX");

    BOOST_REQUIRE_EQUAL(readBack.boundaryFaces.size(), written.boundaryFaces.size());
    BOOST_CHECK_CLOSE(readBack.boundaryFaces[0].thermalTransmissibility, 12.5, 1.0e-10);
    BOOST_CHECK_EQUAL(readBack.boundaryFaces[1].thermalTransmissibility, 0.0);
}

BOOST_AUTO_TEST_CASE(FluxModeKeepsTemperatures)
{
    using FluxFile = Opm::EclIO::FluxFile;
    WorkArea work;

    auto written = sampleData();
    written.header.mode = FluxFile::Mode::Flux;
    for (auto& step : written.reportSteps) {
        step.pressures.clear();
        step.swat.clear();
        step.sgas.clear();
        step.rs.clear();
        step.rv.clear();
        step.relPerm.clear();
        step.capPressure.clear();
    }

    writeAll("FLUXTEMP.FLUX", false, written);
    const auto readBack = FluxFile::read("FLUXTEMP.FLUX");

    BOOST_CHECK(readBack.header.hasTemperature);
    BOOST_REQUIRE_EQUAL(readBack.reportSteps.size(), written.reportSteps.size());
    for (std::size_t i = 0; i < written.reportSteps.size(); ++i) {
        BOOST_CHECK(readBack.reportSteps[i].pressures.empty());
        BOOST_CHECK(readBack.reportSteps[i].temperature == written.reportSteps[i].temperature);
    }
}

BOOST_AUTO_TEST_CASE(ThresholdPressuresSurviveTheRoundTrip)
{
    // A defaulted THPRES entry is the largest initial potential difference
    // along a whole region boundary, so a sector holding part of that boundary
    // cannot arrive at the same number and has to be handed the producer's.
    // The exterior cell's region is what pairs with the interior one to pick
    // an entry out of the table, and without it the table cannot be used.
    WorkArea work;

    const auto written = sampleData();
    writeAll("THPRES.FLUX", false, written);
    const auto readBack = Opm::EclIO::FluxFile::read("THPRES.FLUX");

    BOOST_CHECK_EQUAL_COLLECTIONS(readBack.thresholdPressure.begin(),
                                  readBack.thresholdPressure.end(),
                                  written.thresholdPressure.begin(),
                                  written.thresholdPressure.end());

    BOOST_REQUIRE_EQUAL(readBack.boundaryFaces.size(), written.boundaryFaces.size());
    BOOST_CHECK_EQUAL(readBack.boundaryFaces[0].exteriorEquilRegion, 2);

    // A face whose region the producer never recorded reads back as unrecorded
    // rather than as region zero, which is a real region and would pick a real
    // entry out of the table.
    BOOST_CHECK_EQUAL(readBack.boundaryFaces[1].exteriorEquilRegion, -1);
}

BOOST_AUTO_TEST_CASE(OnlyPresentPhasesAreWritten)
{
    WorkArea work;

    const auto written = gasOilData();
    writeAll("GASOIL.FLUX", false, written);

    Opm::EclIO::EclFile file("GASOIL.FLUX", Opm::EclIO::EclFile::Formatted{false}, true);
    BOOST_CHECK(!file.hasKey("FLXSATW"));
    BOOST_CHECK(file.hasKey("FLXSATG"));
    BOOST_CHECK(file.hasKey("FLXRS"));
    BOOST_CHECK(file.hasKey("FLXRV"));

    const auto readBack = Opm::EclIO::FluxFile::read("GASOIL.FLUX");
    BOOST_CHECK(readBack == written);
}

BOOST_AUTO_TEST_CASE(RejectsUnsupportedVersion)
{
    WorkArea work;

    Opm::EclIO::EclOutput output("BADVERSION.FLUX", false);
    output.write("FLUXHEAD", std::vector<int>{99, 20, 30, 10, 2, 9, 1, 19, 10, 10, 4, 2, 1, 3, 0, 1, 1, 7, 0, 0, 0, 0});
    output.write("FLUXNAMS", std::vector<std::string>{"BASE", "REGION_2"}, 32);
    output.write("FLUXNCNT", std::vector<int>{2, 0});
    output.write("LOC2GLOB", std::vector<int>{1, 2, 3, 4});
    output.write("FACECELL", std::vector<int>{0, 1});
    output.write("FACEDIR", std::vector<int>{0, 1});
    output.write("FACEGLNB", std::vector<int>{10, 11});
    output.write("FLUXTRAN", std::vector<double>{1.0, 2.0});
    output.write("FLXSTEP", std::vector<int>{0});
    output.write("FLXSIM", std::vector<int>{0});
    output.write("FLXTIME", std::vector<double>{0.0});
    output.write("FLXDT", std::vector<double>{1.0});
    output.write("FLXMASS", std::vector<double>{1.0, 2.0, 3.0, 4.0, 5.0, 6.0});

    BOOST_CHECK_THROW(Opm::EclIO::FluxFile::read("BADVERSION.FLUX"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(RejectsMissingRequiredArray)
{
    WorkArea work;

    Opm::EclIO::EclOutput output("MISSING.FLUX", false);
    output.write("FLUXHEAD", std::vector<int>{7, 20, 30, 10, 2, 9, 1, 19, 10, 10, 4, 2, 1, 3, 0, 1, 1, 7, 0, 0, 0, 0});
    output.write("FLUXNAMS", std::vector<std::string>{"BASE", "REGION_2"}, 32);
    output.write("FLUXNCNT", std::vector<int>{2, 0});
    output.write("LOC2GLOB", std::vector<int>{1, 2, 3, 4});
    output.write("FACECELL", std::vector<int>{0, 1});
    output.write("FACEDIR", std::vector<int>{0, 1});
    output.write("FLUXTRAN", std::vector<double>{1.0, 2.0});
    output.write("FLXSTEP", std::vector<int>{0});
    output.write("FLXSIM", std::vector<int>{0});
    output.write("FLXTIME", std::vector<double>{0.0});
    output.write("FLXDT", std::vector<double>{1.0});
    output.write("FLXMASS", std::vector<double>{1.0, 2.0, 3.0, 4.0, 5.0, 6.0});

    BOOST_CHECK_THROW(Opm::EclIO::FluxFile::read("MISSING.FLUX"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(SummarySamplesAreIndependentOfReportSteps)
{
    WorkArea work;

    const auto written = sampleData();

    // Three summary samples against two report steps: the sample series is
    // sampled at sub-report-step resolution and must survive a round trip
    // without being forced onto the report-step grid.
    BOOST_REQUIRE_EQUAL(written.summarySamples.size(), 3U);
    BOOST_REQUIRE_EQUAL(written.reportSteps.size(), 2U);

    writeAll("SMRY.FLUX", false, written);

    Opm::EclIO::EclFile file("SMRY.FLUX", Opm::EclIO::EclFile::Formatted{false}, true);
    BOOST_CHECK(file.hasKey("SMRYTIME"));
    BOOST_CHECK(file.hasKey("SMRYVALS"));
    BOOST_CHECK(file.hasKey("SMRYMINT"));

    const auto readBack = Opm::EclIO::FluxFile::read("SMRY.FLUX");
    BOOST_CHECK(readBack == written);

    BOOST_REQUIRE_EQUAL(readBack.summarySamples.size(), 3U);
    BOOST_CHECK_CLOSE(readBack.summarySamples[1].time, 10.0, 1e-12);
    BOOST_REQUIRE_EQUAL(readBack.summarySamples[1].values.size(), 2U);
    BOOST_CHECK_CLOSE(readBack.summarySamples[1].values[0], 1100.0, 1e-12);
    BOOST_CHECK_CLOSE(readBack.summarySamples[1].values[1], 2100.0, 1e-12);
    BOOST_CHECK_CLOSE(readBack.header.summaryMinSampleInterval, 86400.0, 1e-12);
    BOOST_CHECK(readBack.header.summaryPerTimestep);

    // The boundary cadence metadata travels independently of the summary data.
    BOOST_CHECK(!readBack.header.boundaryPerTimestep);
    BOOST_CHECK_CLOSE(readBack.header.boundaryMinSampleInterval, 43200.0, 1e-12);
}

BOOST_AUTO_TEST_CASE(RecordsSharingAReportStepSetTheBoundaryCadence)
{
    WorkArea work;

    // Two records under the same report step number is what sub-report-step
    // boundary output looks like, and the flag is recovered from that rather
    // than stored: the header is written before any record exists.
    auto written = sampleData();
    written.reportSteps[1].reportStep = written.reportSteps[0].reportStep;
    written.header.boundaryPerTimestep = true;

    writeAll("PERSTEP.FLUX", false, written);

    const auto readBack = Opm::EclIO::FluxFile::read("PERSTEP.FLUX");
    BOOST_CHECK(readBack.header.boundaryPerTimestep);
    BOOST_CHECK(readBack == written);
}

BOOST_AUTO_TEST_CASE(AppendingInChunksMatchesASingleBlock)
{
    WorkArea work;

    const auto expected = sampleData();

    writeAll("ONEBLOCK.FLUX", false, expected);

    // The same records, appended one block at a time, the way a running
    // simulation produces them.
    {
        Opm::EclIO::FluxFile::Writer writer("CHUNKED.FLUX", false, expected);
        for (const auto& step : expected.reportSteps) {
            writer.appendRecords({step});
        }
        for (const auto& sample : expected.summarySamples) {
            writer.appendSummarySamples({sample});
        }
        writer.close();
    }

    const auto single = Opm::EclIO::FluxFile::read("ONEBLOCK.FLUX");
    const auto chunked = Opm::EclIO::FluxFile::read("CHUNKED.FLUX");

    BOOST_CHECK(single == expected);
    BOOST_CHECK(chunked == expected);
    BOOST_CHECK(chunked == single);
}

BOOST_AUTO_TEST_CASE(ATruncatedFinalBlockIsDiscardedRatherThanFatal)
{
    WorkArea work;

    const auto expected = sampleData();

    {
        Opm::EclIO::FluxFile::Writer writer("TORN.FLUX", false, expected);
        writer.appendRecords({expected.reportSteps[0]});
        writer.appendRecords({expected.reportSteps[1]});
        writer.close();
    }

    // Chop the tail, as a run killed part way through a write would leave it.
    const auto full = std::filesystem::file_size("TORN.FLUX");
    BOOST_REQUIRE(full > 64U);
    std::filesystem::resize_file("TORN.FLUX", full - 40U);

    const auto readBack = Opm::EclIO::FluxFile::read("TORN.FLUX");

    // The first block survives intact; the damaged one is gone.
    BOOST_REQUIRE_EQUAL(readBack.reportSteps.size(), 1U);
    BOOST_CHECK(readBack.reportSteps[0] == expected.reportSteps[0]);
    BOOST_CHECK_EQUAL(readBack.header.numReportSteps, 1);
}

BOOST_AUTO_TEST_CASE(RoundTripWithoutSummarySamples)
{
    WorkArea work;

    auto written = sampleData();
    written.summaryKeys.clear();
    written.summarySamples.clear();
    written.header.numSummaryKeys = 0;
    written.header.numSummarySamples = 0;
    written.header.summaryPerTimestep = false;
    written.header.summaryMinSampleInterval = 0.0;

    writeAll("NOSMRY.FLUX", false, written);

    Opm::EclIO::EclFile file("NOSMRY.FLUX", Opm::EclIO::EclFile::Formatted{false}, true);
    BOOST_CHECK(!file.hasKey("SMRYTIME"));
    BOOST_CHECK(!file.hasKey("SMRYVALS"));

    // The boundary interval is written even when there is no summary payload.
    BOOST_CHECK(file.hasKey("FLXMINT"));

    const auto readBack = Opm::EclIO::FluxFile::read("NOSMRY.FLUX");
    BOOST_CHECK(readBack == written);
    BOOST_CHECK_CLOSE(readBack.header.boundaryMinSampleInterval, 43200.0, 1e-12);
}

BOOST_AUTO_TEST_CASE(RejectsInconsistentSummarySampleWidth)
{
    WorkArea work;

    auto data = sampleData();
    data.summarySamples[1].values.pop_back();

    BOOST_CHECK_THROW(writeAll("BADWIDTH.FLUX", false, data),
                      std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(RejectsDecreasingSummarySampleTimes)
{
    WorkArea work;

    auto data = sampleData();
    data.summarySamples[2].time = data.summarySamples[1].time - 1.0;

    BOOST_CHECK_THROW(writeAll("BADTIME.FLUX", false, data),
                      std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(RecordAndSampleCountsAreDerivedNotTrusted)
{
    WorkArea work;

    // The header is written before a single record exists, so its counts
    // cannot be right and are not read back. Whatever nonsense is in the
    // struct on the way in, what comes out is what the file actually holds.
    auto data = sampleData();
    data.header.numReportSteps = 99;
    data.header.numSummarySamples = 99;

    writeAll("COUNTS.FLUX", false, data);

    const auto readBack = Opm::EclIO::FluxFile::read("COUNTS.FLUX");
    BOOST_CHECK_EQUAL(readBack.header.numReportSteps, 2);
    BOOST_CHECK_EQUAL(readBack.header.numSummarySamples, 3);
    BOOST_CHECK_EQUAL(readBack.reportSteps.size(), 2U);
    BOOST_CHECK_EQUAL(readBack.summarySamples.size(), 3U);
}

BOOST_AUTO_TEST_CASE(ParentWellsSurviveTheRoundTrip)
{
    WorkArea work;

    const auto written = sampleData();
    for (const auto formatted : {false, true}) {
        const auto filename = formatted ? std::string{"WELLS.FFLUX"} : std::string{"WELLS.FLUX"};
        writeAll(filename, formatted, written);

        const auto readBack = Opm::EclIO::FluxFile::read(filename);
        const auto& wells = readBack.parentWells;
        BOOST_CHECK(wells == written.parentWells);

        BOOST_REQUIRE_EQUAL(wells.wells.size(), 2U);
        BOOST_CHECK_EQUAL(wells.wells[1], "I1");
        BOOST_CHECK_EQUAL(wells.groups[1], "G1");
        BOOST_CHECK_EQUAL(wells.wellGroup[1], 0);
        BOOST_CHECK_EQUAL(wells.wellType[3], 2);
        BOOST_CHECK_EQUAL(wells.wellStatus[3], 3);
        BOOST_CHECK_CLOSE(wells.wellEfficiency[2], 0.9, 1.0e-12);
        BOOST_CHECK_CLOSE(wells.groupEfficiency[3], 0.95, 1.0e-12);
        BOOST_CHECK_CLOSE(wells.wellRefDepth[0], 1580.0, 1.0e-12);
        BOOST_CHECK(std::isnan(wells.wellRefDepth[1]));
    }
}

BOOST_AUTO_TEST_CASE(ExteriorSaturationFunctionsAndOutsideSumsSurviveTheRoundTrip)
{
    WorkArea work;

    const auto written = sampleData();
    for (const auto formatted : {false, true}) {
        const auto filename = formatted ? std::string{"KRPC.FFLUX"} : std::string{"KRPC.FLUX"};
        writeAll(filename, formatted, written);

        const auto readBack = Opm::EclIO::FluxFile::read(filename);
        BOOST_REQUIRE_EQUAL(readBack.reportSteps.size(), written.reportSteps.size());

        for (std::size_t r = 0; r < written.reportSteps.size(); ++r) {
            const auto& got = readBack.reportSteps[r];
            const auto& want = written.reportSteps[r];

            BOOST_CHECK_EQUAL_COLLECTIONS(got.relPerm.begin(), got.relPerm.end(),
                                          want.relPerm.begin(), want.relPerm.end());
            BOOST_CHECK_EQUAL_COLLECTIONS(got.capPressure.begin(), got.capPressure.end(),
                                          want.capPressure.begin(), want.capPressure.end());
            BOOST_CHECK_EQUAL_COLLECTIONS(got.externalRegionSums.begin(),
                                          got.externalRegionSums.end(),
                                          want.externalRegionSums.begin(),
                                          want.externalRegionSums.end());
        }
    }
}

BOOST_AUTO_TEST_CASE(RejectsMisSizedRelPermAndCapPressure)
{
    // A record with the wrong number of values would make the whole block's
    // array the wrong size, and the file unreadable after the fact.
    WorkArea work;

    {
        auto data = sampleData();
        data.reportSteps[1].relPerm.pop_back();
        BOOST_CHECK_THROW(writeAll("BADKR.FLUX", false, data), std::invalid_argument);
    }
    {
        auto data = sampleData();
        data.reportSteps[0].capPressure.push_back(0.0);
        BOOST_CHECK_THROW(writeAll("BADPC.FLUX", false, data), std::invalid_argument);
    }
}

BOOST_AUTO_TEST_CASE(RejectsInconsistentParentActions)
{
    WorkArea work;

    const auto rejected = [](auto modify)
    {
        auto data = sampleData();
        modify(data.parentActions);
        BOOST_CHECK_THROW(writeAll("BADACT.FLUX", false, data), std::runtime_error);
        BOOST_CHECK(!std::filesystem::exists("BADACT.FLUX"));
    };

    rejected([](auto& actions) { actions.times.pop_back(); });
    rejected([](auto& actions) { actions.wellCount.push_back(0); });
    rejected([](auto& actions) { actions.wells.pop_back(); });
    rejected([](auto& actions) { actions.wellCount = {-1, 2, 1}; });

    // A negative count that the others make up for is caught on reading too.
    auto data = sampleData();
    data.parentActions = {};
    Opm::EclIO::FluxFile::Writer writer("NEGACT.FLUX", false, data);
    writer.close();
    {
        Opm::EclIO::EclOutput output("NEGACT.FLUX", false, std::ios::app);
        output.write("FLXACTN", std::vector<std::string>{"A", "B"}, 32);
        output.write("FLXACTT", std::vector<double>{1.0, 2.0});
        output.write("FLXACTC", std::vector<int>{-1, 1});
    }
    BOOST_CHECK_THROW(Opm::EclIO::FluxFile::read("NEGACT.FLUX"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(ABlockCountIsCheckedBeforeItIsUsed)
{
    // The count in FLXSEQ comes from the file. A damaged one must be reported
    // as such, not first used to size the record list.
    WorkArea work;

    for (const auto badCount : {-1, 2'000'000'000}) {
        const auto data = sampleData();
        writeAll("BADCOUNT.FLUX", false, data);

        {
            Opm::EclIO::EclOutput output("BADCOUNT.FLUX", false, std::ios::app);
            output.write("FLXSEQ", std::vector<int>{1, badCount});
            output.write("FLXSTEP", std::vector<int>{2});
            output.write("FLXSIM", std::vector<int>{4});
            output.write("FLXTIME", std::vector<double>{28.5});
            output.write("FLXDT", std::vector<double>{1.0});

            // A block after it, so that the bad one is not mistaken for the
            // torn tail of a run killed during a write.
            output.write("FLXSEQ", std::vector<int>{2, 1});
            output.write("FLXSTEP", std::vector<int>{3});
            output.write("FLXSIM", std::vector<int>{5});
            output.write("FLXTIME", std::vector<double>{29.5});
            output.write("FLXDT", std::vector<double>{1.0});
        }

        BOOST_CHECK_THROW(Opm::EclIO::FluxFile::read("BADCOUNT.FLUX"), std::runtime_error);
    }
}