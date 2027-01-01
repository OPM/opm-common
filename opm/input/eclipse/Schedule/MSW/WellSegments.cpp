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

#include <opm/input/eclipse/Schedule/MSW/WellSegments.hpp>

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>
#include <opm/common/utility/numeric/linearInterpolation.hpp>

#include <opm/input/eclipse/Schedule/MSW/AICD.hpp>
#include <opm/input/eclipse/Schedule/MSW/SICD.hpp>
#include <opm/input/eclipse/Schedule/MSW/Segment.hpp>
#include <opm/input/eclipse/Schedule/MSW/Valve.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>

#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/W.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/ranges.h>

namespace {
    void handleMissingMSWSegment(std::string_view            well_name,
                                 const int                   first_segment,
                                 const int                   last_segment,
                                 const Opm::KeywordLocation& location,
                                 const Opm::ParseContext&    parseContext,
                                 Opm::ErrorGuard&            errors)
    {
        const auto detail = (first_segment == last_segment)
            ? fmt::format("Segment {} is not defined", first_segment)
            : fmt::format("Segment range {} to {} matches no segment defined",
                          first_segment, last_segment);

        const auto msg_fmt = fmt::format(R"(Problem with keyword {{keyword}}
In {{file}} line {{line}}
{} in WELSEGS for well {}.)", detail, well_name);

        parseContext.handleError(Opm::ParseContext::SCHEDULE_MISSING_SEGMENT,
                                 msg_fmt, location, errors);
    }

    void handleMissingMSWSegment(std::string_view            well_name,
                                 const int                   segment_number,
                                 const Opm::KeywordLocation& location,
                                 const Opm::ParseContext&    parseContext,
                                 Opm::ErrorGuard&            errors)
    {
        handleMissingMSWSegment(well_name, segment_number, segment_number,
                                location, parseContext, errors);
    }

    void handleIncompatiblePDropModel(std::string_view                       well_name,
                                      const Opm::WellSegmentCompPressureDrop pdrop_model,
                                      std::string_view                       msg_header,
                                      const Opm::KeywordLocation&            location,
                                      const Opm::ParseContext&               parseContext,
                                      Opm::ErrorGuard&                       errors)
    {
        const auto msg = fmt::format("{} incompatible with segment "
                                     "pressure drop model '{}' defined in "
                                     "keyword WELSEGS for well {}.", msg_header,
                                     Opm::WellSegments::CompPressureDropToString(pdrop_model),
                                     well_name);

        parseContext.handleError(Opm::ParseContext::SCHEDULE_ICD_INCOMPATIBLE_PDROP_MODEL,
                                 msg, location, errors);
    }

    std::array<double, 3>
    trajectoryPoint(std::string_view                                         well_name,
                    const Opm::WellConnections::Trajectories&                trajectories,
                    const Opm::Segment&                                      segment,
                    const double                                             md,
                    const Opm::UnitSystem&                                   unit_system,
                    const Opm::KeywordLocation&                              location)
    {
        const auto branch = segment.branchNumber();
        const auto trajectoryPos = trajectories.find(branch);

        if ((trajectoryPos == trajectories.end()) ||
            trajectoryPos->second.measuredDepths.empty())
        {
            throw Opm::OpmInputError {
                fmt::format("Well {} has segments on branch {}, but no WELTRAJ "
                            "trajectory for that branch. Every branch used in "
                            "WELSEGS must first be defined by WELTRAJ.",
                            well_name, branch),
                location
            };
        }

        const auto& branch_trajectory = trajectoryPos->second;
        const auto& branch_mds = branch_trajectory.measuredDepths;
        const auto begin = branch_mds.front();
        const auto end = branch_mds.back();
        if ((md < begin) || (md > end)) {
            const auto length = Opm::UnitSystem::measure::length;
            throw Opm::OpmInputError {
                fmt::format("Segment {} of well {} (branch {}) has node measured depth "
                            "{:g} {}, outside its WELTRAJ trajectory range of {:g} to {:g} {}.",
                            segment.segmentNumber(), well_name, branch,
                            unit_system.from_si(length, md), unit_system.name(length),
                            unit_system.from_si(length, begin), unit_system.from_si(length, end),
                            unit_system.name(length)),
                location
            };
        }

        auto point = std::array<double, 3>{};
        for (std::size_t dim = 0; dim < point.size(); ++dim) {
            point[dim] = (branch_mds.size() < 2)
                ? branch_trajectory.coordinates[dim].front()
                : Opm::linearInterpolation(branch_mds, branch_trajectory.coordinates[dim],
                                            std::clamp(md, begin, end));
        }

        return point;
    }

    // "segment 3" or "segments 2-4, 7", merging adjacent and overlapping ranges.
    std::string formatSegmentRanges(std::vector<std::pair<int, int>> ranges)
    {
        std::ranges::sort(ranges);

        auto merged = std::vector<std::pair<int, int>>{};
        for (const auto& [first, last] : ranges) {
            if (!merged.empty() && (first <= merged.back().second + 1)) {
                merged.back().second = std::max(merged.back().second, last);
            }
            else {
                merged.emplace_back(first, last);
            }
        }

        auto parts = std::vector<std::string>{};
        for (const auto& [first, last] : merged) {
            parts.push_back((first == last) ? fmt::format("{}", first)
                                            : fmt::format("{}-{}", first, last));
        }

        const bool single = (merged.size() == 1) && (merged.front().first == merged.front().second);
        return fmt::format("{} {}", single ? "segment" : "segments", fmt::join(parts, ", "));
    }

    [[noreturn]] void throwDefaultedWelsegsDepth(std::string_view            item,
                                                 std::string_view            well_name,
                                                 const int                   first_segment,
                                                 const int                   last_segment,
                                                 const Opm::KeywordLocation& location)
    {
        throw Opm::OpmInputError {
            fmt::format("{} is defaulted for {} in WELSEGS for well {}, but the well has "
                        "no WELTRAJ trajectory to take segment node depths from. Give an "
                        "explicit {}, or define the trajectory with WELTRAJ before WELSEGS.",
                        item, formatSegmentRanges({{first_segment, last_segment}}),
                        well_name, item),
            location
        };
    }

    // WELSEGS items given in the deck although the well trajectory supplies
    // the segment node depths and positions, reported as a single warning.
    class IgnoredWelsegsItems
    {
    public:
        void add(std::string_view item, const int first_segment, const int last_segment)
        {
            auto pos = std::ranges::find(this->items_, item, &Item::first);
            assert(pos != this->items_.end());
            pos->second.emplace_back(first_segment, last_segment);
        }

        void report(std::string_view well_name, const Opm::KeywordLocation& location) const
        {
            auto lines = std::string{};
            for (const auto& [item, ranges] : this->items_) {
                if (!ranges.empty()) {
                    lines += fmt::format("\n  {} ({})", item, formatSegmentRanges(ranges));
                }
            }

            if (lines.empty()) {
                return;
            }

            const auto msg_fmt = fmt::format(R"(Problem with keyword {{keyword}}
In {{file}} line {{line}}
Well {} takes its segment node depths and X/Y positions from its WELTRAJ trajectory.
The following WELSEGS items are ignored:{}
Default these items to avoid this warning.)", well_name, lines);

            Opm::OpmLog::warning(Opm::OpmInputError::format(msg_fmt, location));
        }

    private:
        using Item = std::pair<std::string_view, std::vector<std::pair<int, int>>>;

        // In keyword order, header items first.
        std::vector<Item> items_ {
            {"TOP_DEPTH", {}}, {"TOP_X", {}}, {"TOP_Y", {}},
            {"DEPTH", {}}, {"LENGTH_X", {}}, {"LENGTH_Y", {}},
        };
    };
}

namespace Opm {

    WellSegments::WellSegments(CompPressureDrop compDrop,
                               const std::vector<Segment>& segments)
       : m_comp_pressure_drop(compDrop)
    {
        for (const auto& segment : segments)
            this->addSegment(segment);
    }


    WellSegments WellSegments::serializationTestObject()
    {
        WellSegments result;
        result.m_comp_pressure_drop = CompPressureDrop::HF_;
        result.m_segments = {Opm::Segment::serializationTestObject()};
        result.segment_number_to_index = {{1, 2}};

        return result;
    }


    std::size_t WellSegments::size() const {
        return m_segments.size();
    }

    bool WellSegments::empty() const {
        return this->m_segments.empty();
    }

    int WellSegments::maxSegmentID() const
    {
        return std::accumulate(this->m_segments.begin(),
                               this->m_segments.end(), 0,
            [](const int maxID, const Segment& seg)
        {
            return std::max(maxID, seg.segmentNumber());
        });
    }

    int WellSegments::maxBranchID() const
    {
        return std::accumulate(this->m_segments.begin(),
                               this->m_segments.end(), 0,
            [](const int maxID, const Segment& seg)
        {
            return std::max(maxID, seg.branchNumber());
        });
    }

    const Segment& WellSegments::topSegment() const {
        return this->m_segments[0];
    }

    double WellSegments::depthTopSegment() const {
        return this->topSegment().depth();
    }

    double WellSegments::lengthTopSegment() const {
        return this->topSegment().totalLength();
    }

    double WellSegments::volumeTopSegment() const {
        return this->topSegment().volume();
    }


    WellSegments::CompPressureDrop WellSegments::compPressureDrop() const {
        return m_comp_pressure_drop;
    }

    const Segment& WellSegments::operator[](std::size_t idx) const {
        return m_segments[idx];
    }

    int WellSegments::segmentNumberToIndex(const int segment_number) const {
        const auto it = segment_number_to_index.find(segment_number);
        if (it != segment_number_to_index.end()) {
            return it->second;
        } else {
            return -1;
        }
    }

    void WellSegments::addSegment(const Segment& new_segment)
    {
        // Decide whether to push_back or insert
        const auto segment_number = new_segment.segmentNumber();
        const auto segment_index = segmentNumberToIndex(segment_number);
        if (segment_index < 0) {
            // New segment object.
            const auto new_index = static_cast<int>(this->size());
            this->segment_number_to_index.insert_or_assign(segment_number, new_index);
            this->m_segments.push_back(new_segment);
        }
        else {
            // Update to existing segment object.
            this->m_segments[segment_index] = new_segment;
        }
    }

    void WellSegments::addSegment(const int segment_number,
                                  const int branch,
                                  const int outlet_segment,
                                  const double depth,
                                  const double length,
                                  const double internal_diameter,
                                  const double roughness,
                                  const double cross_area,
                                  const double volume,
                                  const bool data_ready,
                                  const double node_x,
                                  const double node_y,
                                  const double wall_area,
                                  const double wall_volumetric_heat_capacity,
                                  const double wall_thermal_conductivity)
    {
        const auto segment = Segment {
            segment_number, branch, outlet_segment,
            depth, length, internal_diameter, roughness,
            cross_area, volume,
            data_ready, node_x, node_y,
            wall_area, wall_volumetric_heat_capacity, wall_thermal_conductivity
        };

        this->addSegment(segment);
    }


    void WellSegments::addWellSegmentsFromLengthsAndDepths(const std::string &wname,
                                                           const std::vector<std::pair<double, double>>& lengths_and_depths,
                                                           double diameter, const UnitSystem& unit_system)
    {
        const int branchID = 1;  // Only main branch for now.

        const double roughness = 0.0;  // Defaulted: ROUGHNESS in WELSEGS.
        const double area = std::numbers::pi * diameter * diameter / 4.0;
        const double volume = Segment::invalidValue();

        // Add segments:
        int segmentID = 2;
        for (auto [length, depth]: lengths_and_depths) {
            this->addSegment(
                segmentID, branchID, segmentID - 1, depth, length, diameter,
                roughness, area, volume, true, 0.0, 0.0
            );
            segmentID += 1;
        }

        // Fix inlets:
        for (const auto& segment : this->m_segments) {
            const int outlet_segment = segment.outletSegment();
            if (outlet_segment <= 0) { // no outlet segment
                continue;
            }

            const int outlet_segment_index = segment_number_to_index[outlet_segment];
            m_segments[outlet_segment_index].addInletSegment(segment.segmentNumber());
        }

        this->process(wname, {}, unit_system, WellSegments::LengthDepth::ABS,
                      this->depthTopSegment(), this->lengthTopSegment(), {});
    }


    void WellSegments::loadWELSEGS(const DeckKeyword& welsegsKeyword,
                                   const WellConnections::Trajectories& trajectories,
                                   const UnitSystem& unit_system)
    {
        using Kw = ParserKeywords::WELSEGS;

        // For the first record, which provides the information for the top
        // segment and information for the whole segment set.
        const auto& record1 = welsegsKeyword.getRecord(0);

        // Meaningless value to indicate unspecified values.
        const double invalid_value = Segment::invalidValue();

        const auto& wname = record1.getItem<Kw::WELL>().getTrimmedString(0);
        const double length_top = record1.getItem<Kw::TOP_LENGTH>().getSIDouble(0);
        const double volume_top = record1.getItem<Kw::WELLBORE_VOLUME>().getSIDouble(0);
        const LengthDepth length_depth_type = LengthDepthFromString(record1.getItem<Kw::INFO_TYPE>().getTrimmedString(0));
        m_comp_pressure_drop = CompPressureDropFromString(record1.getItem<Kw::PRESSURE_COMPONENTS>().getTrimmedString(0));

        const auto nodeX_top = record1.getItem<Kw::TOP_X>().getSIDouble(0);
        const auto nodeY_top = record1.getItem<Kw::TOP_Y>().getSIDouble(0);

        const bool use_trajectory = !trajectories.empty();
        const auto& location = welsegsKeyword.location();
        auto ignored_items = IgnoredWelsegsItems{};

        if (!use_trajectory && record1.getItem<Kw::TOP_DEPTH>().defaultApplied(0)) {
            throwDefaultedWelsegsDepth("TOP_DEPTH", wname, 1, 1, location);
        }

        // Trajectory depths are assigned by process().
        const double depth_top = use_trajectory
            ? 0.0 : record1.getItem<Kw::TOP_DEPTH>().getSIDouble(0);

        if (use_trajectory) {
            const auto mainBranch = trajectories.find(1);
            if ((mainBranch == trajectories.end()) ||
                mainBranch->second.measuredDepths.empty())
            {
                throw OpmInputError {
                    fmt::format("Well {} has WELTRAJ trajectory data, but none "
                                "for the main branch. Branch 1 must be defined "
                                "before WELSEGS can position its segments.", wname),
                    location
                };
            }

            if (length_top < mainBranch->second.measuredDepths.front()) {
                const auto length = UnitSystem::measure::length;
                throw OpmInputError {
                    fmt::format("TOP_LENGTH {:g} {} in WELSEGS for well {} is less than "
                                "the starting measured depth {:g} {} of its WELTRAJ "
                                "trajectory on branch 1.",
                                unit_system.from_si(length, length_top), unit_system.name(length),
                                wname, unit_system.from_si(
                                    length, mainBranch->second.measuredDepths.front()),
                                unit_system.name(length)),
                    location
                };
            }

            // The top segment's node sits on the trajectory, just like every
            // other node, so any position given in the deck is redundant.
            for (const auto& item : {Kw::TOP_DEPTH::itemName, Kw::TOP_X::itemName, Kw::TOP_Y::itemName}) {
                if (!record1.getItem(item).defaultApplied(0)) {
                    ignored_items.add(item, 1, 1);
                }
            }
        }

        // Pipe-wall thermal properties for the whole segment set.  Individual
        // segments may override these in their own records.
        const auto wall_area_top = record1.getItem<Kw::TOP_PIPE_WALL_AREA>().getSIDouble(0);
        const auto wall_volumetric_heat_capacity_top =
            record1.getItem<Kw::TOP_PIPE_WALL_VOLUMETRIC_HEAT_CAPACITY>().getSIDouble(0);
        const auto wall_thermal_conductivity_top =
            record1.getItem<Kw::TOP_PIPE_WALL_THERMAL_CONDUCTIVITY>().getSIDouble(0);

        // The main branch is 1 instead of 0.  The segment number for top
        // segment is also 1.
        if (length_depth_type == LengthDepth::INC) {
            const auto segmentID = 1;
            const auto branchID = 1;
            const auto outletSegment = 0;
            const auto length = 0.0;
            const auto depth = 0.0;
            const auto internal_diameter = invalid_value;
            const auto roughness = invalid_value;
            const auto cross_area = invalid_value;
            const auto data_ready = false;

            this->addSegment(segmentID, branchID, outletSegment, depth, length,
                             internal_diameter, roughness, cross_area,
                             volume_top, data_ready, nodeX_top, nodeY_top,
                             wall_area_top, wall_volumetric_heat_capacity_top,
                             wall_thermal_conductivity_top);
        }
        else if (length_depth_type == LengthDepth::ABS) {
            const auto segmentID = 1;
            const auto branchID = 1;
            const auto outletSegment = 0;
            const auto internal_diameter = invalid_value;
            const auto roughness = invalid_value;
            const auto cross_area = invalid_value;
            const auto data_ready = true;

            this->addSegment(segmentID, branchID, outletSegment,
                             depth_top, length_top,
                             internal_diameter, roughness, cross_area,
                             volume_top, data_ready, nodeX_top, nodeY_top,
                             wall_area_top, wall_volumetric_heat_capacity_top,
                             wall_thermal_conductivity_top);
        }

        // Read all the information out from the DECK first then process to
        // get all the requisite information.
        for (std::size_t recordIndex = 1; recordIndex < welsegsKeyword.size(); ++recordIndex) {
            const auto& record = welsegsKeyword.getRecord(recordIndex);
            const int segment1 = record.getItem<Kw::SEGMENT1>().get<int>(0);
            const int segment2 = record.getItem<Kw::SEGMENT2>().get<int>(0);
            if (segment1 < 2) {
                throw std::logic_error {
                    fmt::format("Illegal segment 1 number in WELSEGS\n"
                                "Expected 2..NSEGMX, but got {}", segment1)
                };
            }

            if (segment2 < segment1) {
                throw std::logic_error {
                    fmt::format("Illegal segment 2 number in WELSEGS\n"
                                "Expected {}..NSEGMX, but got {}",
                                segment1, segment2)
                };
            }

            const int branch = record.getItem<Kw::BRANCH>().get<int>(0);
            if (branch < 1) {
                throw std::logic_error {
                    fmt::format("Illegal branch number input "
                                "({}) is found in WELSEGS!", branch)
                };
            }

            const double diameter = record.getItem<Kw::DIAMETER>().getSIDouble(0);
            double area = std::numbers::pi * diameter * diameter / 4.0;
            {
                const auto& itemArea = record.getItem<Kw::AREA>();
                if (itemArea.hasValue(0)) {
                    area = itemArea.getSIDouble(0);
                }
            }

            // If the length_depth_type is INC, then the length is the length of the segment,
            // If the length_depth_type is ABS, then the length is the length of the last segment node in the range.
            const double length = record.getItem<Kw::LENGTH>().getSIDouble(0);

            // If the length_depth_type is INC, then the depth is the depth change of the segment from the outlet segment.
            // If the length_depth_type is ABS, then the depth is the absolute depth of last the segment node in the range.
            if (!use_trajectory && record.getItem<Kw::DEPTH>().defaultApplied(0)) {
                throwDefaultedWelsegsDepth("DEPTH", wname, segment1, segment2, location);
            }
            const double depth = use_trajectory
                ? 0.0 : record.getItem<Kw::DEPTH>().getSIDouble(0);

            if (use_trajectory) {
                for (const auto& item : {Kw::DEPTH::itemName, Kw::LENGTH_X::itemName, Kw::LENGTH_Y::itemName}) {
                    if (!record.getItem(item).defaultApplied(0)) {
                        ignored_items.add(item, segment1, segment2);
                    }
                }
            }

            double volume = invalid_value;
            {
                const auto& itemVolume = record.getItem<Kw::VOLUME>();
                if (itemVolume.hasValue(0)) {
                    volume = itemVolume.getSIDouble(0);
                }
                else if (length_depth_type == LengthDepth::INC) {
                    volume = area * length;
                }
            }

            const double input_roughness = record.getItem<Kw::ROUGHNESS>().getSIDouble(0);
            const double safe_roughness = Segment::MAX_REL_ROUGHNESS * diameter;
            const bool too_high_roughness = input_roughness > safe_roughness;
            const double roughness = too_high_roughness ? safe_roughness : input_roughness;
            if (too_high_roughness) {
                OpmLog::warning(fmt::format("Well {} WELSEGS segment {} to {}: Too high roughness {:.3e} is found at line {} in file {}, \n"
                                            "the value is limited to {:.3e} to avoid singularity in friction factor calculation.",
                                            wname, segment1, segment2, input_roughness, location.lineno, location.filename, roughness));
            }

            const auto node_X = record.getItem<Kw::LENGTH_X>().getSIDouble(0);
            const auto node_Y = record.getItem<Kw::LENGTH_Y>().getSIDouble(0);

            // Pipe-wall thermal properties default to the values given in
            // record 1 (items 10-12) when not specified for the segment.
            const auto wall_area = record.getItem<Kw::PIPE_WALL_AREA>().hasValue(0)
                ? record.getItem<Kw::PIPE_WALL_AREA>().getSIDouble(0)
                : wall_area_top;
            const auto wall_volumetric_heat_capacity =
                record.getItem<Kw::PIPE_WALL_VOLUMETRIC_HEAT_CAPACITY>().hasValue(0)
                ? record.getItem<Kw::PIPE_WALL_VOLUMETRIC_HEAT_CAPACITY>().getSIDouble(0)
                : wall_volumetric_heat_capacity_top;
            const auto wall_thermal_conductivity =
                record.getItem<Kw::PIPE_WALL_THERMAL_CONDUCTIVITY>().hasValue(0)
                ? record.getItem<Kw::PIPE_WALL_THERMAL_CONDUCTIVITY>().getSIDouble(0)
                : wall_thermal_conductivity_top;

            for (int segment_number = segment1; segment_number <= segment2; ++segment_number) {
                // For the first or the only segment in the range is the one
                // specified in WELSEGS.  From the second segment in the
                // range, the outlet segment is the previous segment in the
                // range.
                const int outlet_segment = (segment_number == segment1)
                    ? record.getItem<Kw::JOIN_SEGMENT>().get<int>(0)
                    : segment_number - 1;

                const auto data_ready = (length_depth_type != LengthDepth::INC)
                    && (segment_number == segment2);

                this->addSegment(segment_number, branch, outlet_segment,
                                 depth, length, diameter,
                                 roughness, area, volume, data_ready,
                                 node_X, node_Y,
                                 wall_area, wall_volumetric_heat_capacity,
                                 wall_thermal_conductivity);
            }
        }

        for (const auto& segment : this->m_segments) {
            const int outlet_segment = segment.outletSegment();
            if (outlet_segment <= 0) { // no outlet segment
                continue;
            }

            const int outlet_segment_index = segment_number_to_index[outlet_segment];
            m_segments[outlet_segment_index].addInletSegment(segment.segmentNumber());
        }

        this->process(wname, trajectories, unit_system, length_depth_type,
                      depth_top, length_top, location);

        ignored_items.report(wname, location);
    }

    const Segment& WellSegments::getFromSegmentNumber(const int segment_number) const {
        // the index of segment in the vector of segments
        const int segment_index = segmentNumberToIndex(segment_number);
        if (segment_index < 0) {
            throw std::runtime_error {
                fmt::format("Unknown segment number {}", segment_number)
            };
        }
        return m_segments[segment_index];
    }

    void WellSegments::process(const std::string& well_name,
                               const WellConnections::Trajectories& trajectories,
                               const UnitSystem& unit_system,
                               const LengthDepth length_depth,
                               const double depth_top,
                               const double length_top,
                               const KeywordLocation& location)
    {
        if (length_depth == LengthDepth::ABS) {
            this->processABS(well_name, trajectories, unit_system, location);
        }
        else if (length_depth == LengthDepth::INC) {
            this->processINC(well_name, trajectories, depth_top, length_top,
                             unit_system, location);
        }
        else {
            throw std::logic_error {
                fmt::format("Invalid length/depth type "
                            "{} in segment data structure",
                            static_cast<int>(length_depth))
            };
        }
        this->checkSegmentDepthConsistency(well_name, unit_system);
    }

    void
    WellSegments::processABS(const std::string& well_name,
                             const WellConnections::Trajectories& trajectories,
                             const UnitSystem& unit_system,
                             const KeywordLocation& location)
    {
        // Meaningless value to indicate unspecified/uncompleted values
        const double invalid_value = Segment::invalidValue();

        orderSegments();

        const bool use_trajectory = !trajectories.empty();

        // Include the top segment only to update its coordinates from the trajectory.
        std::size_t current_index = use_trajectory ? 0 : 1;
        while (current_index < size()) {
            const auto& current_segment = this->m_segments[current_index];

            if (current_segment.dataReady()) {
                if (use_trajectory) {
                    // Take the segment node's depth and X/Y position from the
                    // trajectory rather than from the WELSEGS record.
                    const auto length = current_segment.totalLength();
                    const auto coord = trajectoryPoint(well_name, trajectories, current_segment,
                                                       length, unit_system, location);

                    this->addSegment(Segment {
                        current_segment, coord[2], length, coord[0], coord[1]
                    });
                }

                current_index++;
                continue;
            }

            const int range_begin = current_index;
            const int outlet_segment = m_segments[range_begin].outletSegment();
            const int outlet_index = segmentNumberToIndex(outlet_segment);

            assert(m_segments[outlet_index].dataReady() == true);

            std::size_t range_end = range_begin + 1;
            for (; range_end < size(); ++range_end) {
                if (m_segments[range_end].dataReady() == true) {
                    break;
                }
            }

            if (range_end >= size()) {
                throw std::logic_error(" One range records in WELSEGS is wrong. ");
            }

            // set the length and depth values in the range.
            int number_segments = range_end - range_begin + 1;
            assert(number_segments > 1); //if only 1, the information should be complete

            const double length_outlet = m_segments[outlet_index].totalLength();
            const double depth_outlet = m_segments[outlet_index].depth();

            const double length_last = m_segments[range_end].totalLength();
            const double depth_last = m_segments[range_end].depth();

            // incremental length and depth for the segments within the range
            const double length_inc = (length_last - length_outlet) / number_segments;
            const double depth_inc = (depth_last - depth_outlet) / number_segments;
            const double volume_segment = m_segments[range_end].crossArea() * length_inc;

            const auto x_outlet = m_segments[outlet_index].node_X();
            const auto y_outlet = m_segments[outlet_index].node_Y();

            const auto dx = (m_segments[range_end].node_X() - x_outlet) / number_segments;
            const auto dy = (m_segments[range_end].node_Y() - y_outlet) / number_segments;

            for (std::size_t k = range_begin; k <= range_end; ++k) {
                const auto& old_segment = this->m_segments[k];

                const auto num_inc = k - range_begin + 1;
                const auto new_length = (k == range_end)
                    ? old_segment.totalLength()
                    : length_outlet + num_inc*length_inc;

                double new_depth, new_x, new_y;
                if (use_trajectory) {
                    // Interpolated segment nodes take their depth and X/Y
                    // position from the trajectory too.
                    const auto coord = trajectoryPoint(well_name, trajectories, old_segment,
                                                       new_length, unit_system, location);
                    new_depth = coord[2];
                    new_x     = coord[0];
                    new_y     = coord[1];
                }
                else if (k == range_end) {
                    new_depth  = old_segment.depth();
                    new_x      = old_segment.node_X();
                    new_y      = old_segment.node_Y();
                }
                else {
                    new_depth  = depth_outlet  + num_inc*depth_inc;
                    new_x      = x_outlet      + num_inc*dx;
                    new_y      = y_outlet      + num_inc*dy;
                }

                const auto new_volume = (old_segment.volume() < 0.5 * invalid_value)
                    ? volume_segment
                    : old_segment.volume();

                this->addSegment(Segment {
                    old_segment, new_depth, new_length,
                    new_volume, new_x, new_y
                });
            }

            current_index = range_end + 1;
        }

        // Then update the volume for all the segments except the top
        // segment.  This is for the segments specified individually while
        // the volume is not specified.
        for (std::size_t i = 1; i < size(); ++i) {
            assert(m_segments[i].dataReady());
            if (m_segments[i].volume() == invalid_value) {
                const auto& old_segment = this->m_segments[i];
                const int outlet_segment = m_segments[i].outletSegment();
                const int outlet_index = segmentNumberToIndex(outlet_segment);
                const double segment_length = m_segments[i].totalLength() - m_segments[outlet_index].totalLength();
                const double segment_volume = m_segments[i].crossArea() * segment_length;

                Segment new_segment(old_segment, segment_volume);
                addSegment(new_segment);
            }
        }
    }

    void
    WellSegments::processINC(const std::string& well_name,
                             const WellConnections::Trajectories& trajectories,
                             double depth_top,
                             double length_top,
                             const UnitSystem& unit_system,
                             const KeywordLocation& location)
    {
        // Give the top segment absolute depth/length and mark it data-ready.
        Segment new_top_segment(this->m_segments[0], depth_top, length_top);
        this->addSegment(new_top_segment);

        orderSegments();

        const bool use_trajectory = !trajectories.empty();

        // Include the top segment only to update its coordinates from the trajectory.
        for (std::size_t i_index = use_trajectory ? 0 : 1; i_index < size(); ++i_index) {
            const auto& current_segment = this->m_segments[i_index];

            if (current_segment.dataReady()) {
                if (use_trajectory) {
                    // Take the segment node's depth and X/Y position from the
                    // trajectory rather than from the WELSEGS record.
                    const auto length = current_segment.totalLength();
                    const auto coord = trajectoryPoint(well_name, trajectories, current_segment,
                                                       length, unit_system, location);

                    this->addSegment(Segment {
                        current_segment, coord[2], length, coord[0], coord[1]
                    });
                }

                continue;
            }

            // Find its outlet segment
            const int outlet_segment = current_segment.outletSegment();
            const int outlet_index = segmentNumberToIndex(outlet_segment);

            // assert some information of the outlet_segment
            assert(outlet_index >= 0);
            assert(m_segments[outlet_index].dataReady());

            const double outlet_length = m_segments[outlet_index].totalLength();
            const double new_length = outlet_length + current_segment.totalLength();

            double new_x, new_y, new_depth;
            if (use_trajectory) {
                // Take the segment node's depth and X/Y position from the
                // trajectory rather than accumulating the WELSEGS increments.
                const auto coord = trajectoryPoint(well_name, trajectories, current_segment,
                                                   new_length, unit_system, location);
                new_depth = coord[2];
                new_x     = coord[0];
                new_y     = coord[1];
            } else {
                const double outlet_depth = m_segments[outlet_index].depth();
                new_depth = outlet_depth + current_segment.depth();
                new_x     = m_segments[outlet_index].node_X() + current_segment.node_X();
                new_y     = m_segments[outlet_index].node_Y() + current_segment.node_Y();
            }

            // Applying the calculated length and depth to the current segment
            this->addSegment(Segment {
                current_segment, new_depth, new_length, new_x, new_y
            });
        }
    }

    void WellSegments::orderSegments()
    {
        // Re-ordering the segments to make later use easier.
        //
        // Two principles
        //
        //   1. A segment's outlet segment is ordered before the segment
        //      itself.
        //
        //   2. Segments on the same branch are stored consecutively.
        //
        // Top segment always at index zero so we only reorder the segments
        // in the index range [1 .. size()).
        std::size_t current_index = 1;

        // Clear the mapping from segment number to store index.
        segment_number_to_index.clear();

        // For the top segment
        segment_number_to_index.insert_or_assign(1, 0);

        while (current_index < size()) {
            // the branch number of the last segment that is done re-ordering
            const int last_branch_number = m_segments[current_index-1].branchNumber();
            // the one need to be swapped to the current_index.
            int target_segment_index= -1;

            // looking for target_segment_index
            for (std::size_t i_index= current_index; i_index< size(); ++i_index) {
                const int outlet_segment_number = m_segments[i_index].outletSegment();
                const int outlet_segment_index = segmentNumberToIndex(outlet_segment_number);
                if (outlet_segment_index < 0) { // not found the outlet_segment in the done re-ordering segments
                    continue;
                }
                if (target_segment_index< 0) { // first time found a candidate
                    target_segment_index= i_index;
                } else { // there is already a candidate, chosing the one with the same branch number with last_branch_number
                    const int old_target_segment_index_branch = m_segments[target_segment_index].branchNumber();
                    const int new_target_segment_index_branch = m_segments[i_index].branchNumber();
                    if ((new_target_segment_index_branch == last_branch_number) &&
                        (old_target_segment_index_branch != last_branch_number))
                    {
                        // If both candidates are on the last branch, then
                        // that branch forks.  Keep the first candidate in
                        // that case.  The fork is diagnosed, with context,
                        // in checkBranchStructure().
                        target_segment_index= i_index;
                    }
                }
            }

            if (target_segment_index< 0) {
                throw std::logic_error("could not find candidate segment to swap in before the re-odering process get done !!\n");
            }

            assert(target_segment_index >= static_cast<int>(current_index));
            if (target_segment_index > static_cast<int>(current_index)) {
                std::swap(m_segments[current_index], m_segments[target_segment_index]);
            }
            const int segment_number = m_segments[current_index].segmentNumber();
            segment_number_to_index[segment_number] = current_index;
            current_index++;
        }
    }

    bool WellSegments::operator==( const WellSegments& rhs ) const {
        return this->m_comp_pressure_drop == rhs.m_comp_pressure_drop
            && this->m_segments.size() == rhs.m_segments.size()
            && this->segment_number_to_index.size() == rhs.segment_number_to_index.size()
            && std::ranges::equal(this->m_segments, rhs.m_segments)
            && std::ranges::equal(this->segment_number_to_index, rhs.segment_number_to_index);
    }

    double WellSegments::segmentLength(const int segment_number) const {
        const Segment& segment = this->getFromSegmentNumber(segment_number);
        if (segment_number == 1) // top segment
            return segment.totalLength();

        // other segments
        const Segment &outlet_segment = getFromSegmentNumber(segment.outletSegment());
        const double segment_length = segment.totalLength() - outlet_segment.totalLength();
        if (segment_length <= 0.)
            throw std::runtime_error(" non positive segment length is obtained for segment "
                                     + std::to_string(segment_number));

        return segment_length;
    }


    double WellSegments::segmentDepthChange(const int segment_number) const {
        const Segment& segment = getFromSegmentNumber(segment_number);
        if (segment_number == 1) // top segment
            return segment.depth();

        // other segments
        const Segment &outlet_segment = this->getFromSegmentNumber(segment.outletSegment());
        return segment.depth() - outlet_segment.depth();
    }

    void WellSegments::checkSegmentDepthConsistency(const std::string& well_name, const UnitSystem& unit_system) const {
        for (const auto& segment : this->m_segments) {
            const int segment_number = segment.segmentNumber();
            if (segment_number == 1) {
                continue; // not check the top segment for now
            }
            const double segment_length = this->segmentLength(segment_number);
            const double segment_depth_change = this->segmentDepthChange(segment_number);
            if (std::abs(segment_depth_change) > 1.001 * segment_length) { // 0.1% tolerance for comparison
                const std::map<std::string, std::string> unit_name_mapping = {
                        {"M", "meters"},
                        {"FT", "feet"},
                        {"CM", "cm"}
                };
                const std::string& length_unit_str = unit_name_mapping.at(unit_system.name(UnitSystem::measure::length));
                const double segment_depth_change_in_unit = unit_system.from_si(UnitSystem::measure::length, segment_depth_change);
                const double segment_length_in_unit = unit_system.from_si(UnitSystem::measure::length, segment_length);
                const std::string msg = fmt::format(" Segment {} of well {} has a depth change of {} {},"
                                                    " but it has a length of {} {}, which is unphysical.",
                                                    segment_number, well_name,
                                                    segment_depth_change_in_unit, length_unit_str,
                                                    segment_length_in_unit, length_unit_str);
                OpmLog::warning(msg);
            }
        }
    }

    bool WellSegments::updateICDScalingFactors(const WellConnections& connections)
    {
        bool update = false;
        for (auto& segment : this->m_segments) {
            if (segment.isSpiralICD() || segment.isAICD()) {
                const int segment_number = segment.segmentNumber();
                const auto outlet_segment = this->getFromSegmentNumber(segment_number).outletSegment();
                const auto outlet_segment_length = this->segmentLength(outlet_segment);
                const auto completion_length = connections.segment_perf_length(segment_number);
                update |= segment.updateICDScalingFactor(outlet_segment_length, completion_length);
            }
        }
        return update;
    }

    std::set<int> WellSegments::branches() const {
        std::set<int> bset;
        for (const auto& segment : this->m_segments)
            bset.insert( segment.branchNumber() );
        return bset;
    }

    std::vector<Segment> WellSegments::branchSegments(int branch) const {
        std::vector<Segment> segments;
        std::unordered_set<int> segment_set;
        for (const auto& segment : this->m_segments) {
            if (segment.branchNumber() == branch) {
                segments.push_back(segment);
                segment_set.insert( segment.segmentNumber() );
            }
        }


        std::size_t head_index = 0;
        while (head_index < segments.size()) {
            const auto& head_segment = segments[head_index];
            if (segment_set.count(head_segment.outletSegment()) != 0) {
                auto head_iter = std::find_if(std::next(segments.begin(), head_index), segments.end(),
                                              [&segment_set] (const Segment& segment)
                                              { return (segment_set.count(segment.outletSegment()) == 0); });

                if (head_iter == segments.end())
                    throw std::logic_error("Loop detected in branch/segment structure");
                std::swap( segments[head_index], *head_iter);
            }
            segment_set.erase( segments[head_index].segmentNumber() );
            head_index++;
        }

        return segments;
    }

    void WellSegments::checkBranchStructure(std::string_view       well_name,
                                            const KeywordLocation& location,
                                            const ParseContext&    parseContext,
                                            ErrorGuard&            errors) const
    {
        // Branch -> segments in that branch whose outlet is not on the same
        // branch (or which have no outlet, i.e., the top segment).
        auto branchEntries = std::map<int, std::vector<int>>{};

        // Segment -> inlet segments on the same branch as that segment.
        auto sameBranchInlets = std::map<int, std::vector<int>>{};

        for (const auto& segment : this->m_segments) {
            const auto branch = segment.branchNumber();
            const auto outlet = segment.outletSegment();
            const auto outletIx = (outlet > 0)
                ? this->segmentNumberToIndex(outlet) : -1;

            if ((outletIx < 0) ||
                (this->m_segments[outletIx].branchNumber() != branch))
            {
                branchEntries[branch].push_back(segment.segmentNumber());
            }
            else {
                sameBranchInlets[outlet].push_back(segment.segmentNumber());
            }
        }

        auto describeEntry = [this](const int segNum)
        {
            const auto outlet = this->getFromSegmentNumber(segNum).outletSegment();
            const auto outletIx = this->segmentNumberToIndex(outlet);

            if ((outlet <= 0) || (outletIx < 0)) {
                return fmt::format("{} (top segment)", segNum);
            }

            return fmt::format("{} (outlet segment {} on branch {})", segNum,
                               outlet, this->m_segments[outletIx].branchNumber());
        };

        auto problems = std::string{};

        for (auto& [branch, entries] : branchEntries) {
            if (entries.size() <= 1) {
                continue;
            }

            std::ranges::sort(entries);

            problems += fmt::format("\n  * Branch {} is joined to the rest of "
                                    "the well through {} segments:",
                                    branch, entries.size());

            for (const auto& segNum : entries) {
                problems += fmt::format("\n      - Segment {}", describeEntry(segNum));
            }
        }

        for (auto& [outlet, inlets] : sameBranchInlets) {
            if (inlets.size() <= 1) {
                continue;
            }

            std::ranges::sort(inlets);

            auto inletList = std::to_string(inlets.front());
            for (std::size_t i = 1; i < inlets.size(); ++i) {
                inletList += fmt::format(", {}", inlets[i]);
            }

            problems += fmt::format("\n  * Segment {} has {} inlet segments "
                                    "on its own branch {}: {}", outlet,
                                    inlets.size(),
                                    this->getFromSegmentNumber(outlet).branchNumber(),
                                    inletList);
        }

        if (problems.empty()) {
            return;
        }

        const auto msg_fmt = fmt::format(R"(Problem with keyword {{keyword}}
In {{file}} line {{line}}
Invalid branch structure in WELSEGS for well {}:{}
Each branch must be a single, unbranched chain of segments with exactly one
segment whose outlet segment is on a different branch.  Segments starting
a new chain, e.g., a new lateral or device, must be given a new branch number.
This check is controlled by SCHEDULE_WELSEGS_INVALID_BRANCH.  If relaxed,
the simulation is unaffected, but branch data in restart files may be
misinterpreted by applications other than OPM Flow.)",
                                         well_name, problems);

        parseContext.handleError(ParseContext::SCHEDULE_WELSEGS_INVALID_BRANCH,
                                 msg_fmt, location, errors);
    }

    bool WellSegments::updateWSEGAICD(std::string_view                            well_name,
                                      const std::vector<std::pair<int, AutoICD>>& aicd_pairs,
                                      const KeywordLocation&                      location,
                                      const ParseContext&                         parseContext,
                                      ErrorGuard&                                 errors)
    {
        if (aicd_pairs.empty()) {
            return false;
        }

        if (m_comp_pressure_drop == CompPressureDrop::H__) {
            handleIncompatiblePDropModel(well_name,
                                         this->m_comp_pressure_drop,
                                         "Autonomous ICDs are",
                                         location, parseContext, errors);
        }

        for (const auto& [segment_number, auto_icd] : aicd_pairs) {
            const auto seg_idx = this->segmentNumberToIndex(segment_number);

            if (seg_idx < 0) {
                handleMissingMSWSegment(well_name, segment_number,
                                        location, parseContext, errors);
                continue;
            }

            this->m_segments[seg_idx].updateAutoICD(auto_icd);
        }

        return true;
    }

    bool WellSegments::updateWSEGSICD(std::string_view                         well_name,
                                      const std::vector<std::pair<int, SICD>>& sicd_pairs,
                                      const KeywordLocation&                   location,
                                      const ParseContext&                      parseContext,
                                      ErrorGuard&                              errors)
    {
        if (sicd_pairs.empty()) {
            return false;
        }

        if (m_comp_pressure_drop == CompPressureDrop::H__) {
            handleIncompatiblePDropModel(well_name,
                                         this->m_comp_pressure_drop,
                                         "Spiral ICDs are",
                                         location, parseContext, errors);
        }

        for (const auto& [segment_number, spiral_icd] : sicd_pairs) {
            const auto seg_idx = this->segmentNumberToIndex(segment_number);

            if (seg_idx < 0) {
                handleMissingMSWSegment(well_name, segment_number,
                                        location, parseContext, errors);
                continue;
            }

            this->m_segments[seg_idx].updateSpiralICD(spiral_icd);
        }

        return true;
    }

    bool WellSegments::updateWSEGVALV(std::string_view                          well_name,
                                      const std::vector<std::pair<int, Valve>>& valve_pairs,
                                      const KeywordLocation&                    location,
                                      const ParseContext&                       parseContext,
                                      ErrorGuard&                               errors)
    {
        if (valve_pairs.empty()) {
            return false;
        }

        if (m_comp_pressure_drop == CompPressureDrop::H__) {
            handleIncompatiblePDropModel(well_name,
                                         this->m_comp_pressure_drop,
                                         "Valves are",
                                         location, parseContext, errors);
        }

        for (const auto& [segment_number, valve] : valve_pairs) {
            const auto seg_idx = this->segmentNumberToIndex(segment_number);

            if (seg_idx < 0) {
                handleMissingMSWSegment(well_name, segment_number,
                                        location, parseContext, errors);
                continue;
            }

            const double segment_length = this->segmentLength(segment_number);

            // this function can return bool
            this->m_segments[seg_idx].updateValve(valve, segment_length);
        }

        return true;
    }

    bool WellSegments::updateWSEGHEAT(std::string_view                                well_name,
                                      const std::vector<SegmentHeatTransferRecord>&   records,
                                      const KeywordLocation&                          location,
                                      const ParseContext&                             parseContext,
                                      ErrorGuard&                                     errors)
    {
        if (records.empty()) {
            return false;
        }

        bool update = false;
        for (const auto& record : records) {
            const auto& coeff = record.coefficient;

            // A SEG coefficient's target segment must itself be defined in the
            // well -- a genuine missing-segment condition.
            if ((coeff.type() == SegmentHeatTransferCoeff::Type::SEG) &&
                (this->segmentNumberToIndex(coeff.targetSegment()) < 0))
            {
                handleMissingMSWSegment(well_name, coeff.targetSegment(),
                                        location, parseContext, errors);
                continue;
            }

            // Apply to every defined segment in the inclusive range [segment1,
            // segment2].  Iterate the defined segments (numbering may be
            // non-contiguous) rather than every integer, so gaps aren't flagged
            // as missing.
            bool matched = false;
            for (auto& segment : this->m_segments) {
                const int segment_number = segment.segmentNumber();
                if ((segment_number < record.segment1) ||
                    (segment_number > record.segment2))
                {
                    continue;
                }

                matched = true;

                // A segment cannot exchange heat with itself; skip the target
                // when a SEG range includes it (normal usage, not an error).
                if ((coeff.type() == SegmentHeatTransferCoeff::Type::SEG) &&
                    (coeff.targetSegment() == segment_number))
                {
                    continue;
                }

                segment.updateHeatTransfer(record);
                update = true;
            }

            // The range names no defined segment at all -- most likely a typo
            // in item 2/3 -- so surface it as a missing-segment condition.
            if (! matched) {
                handleMissingMSWSegment(well_name, record.segment1, record.segment2,
                                        location, parseContext, errors);
            }
        }

        return update;
    }

    bool WellSegments::operator!=(const WellSegments& rhs) const
    {
        return ! (*this == rhs);
    }

const std::string WellSegments::LengthDepthToString(LengthDepth enumValue) {
    switch (enumValue) {
    case LengthDepth::INC:
        return "INC";
    case LengthDepth::ABS:
        return "ABS";
    default:
        throw std::invalid_argument("unhandled LengthDepth value");
    }
}


WellSegments::LengthDepth WellSegments::LengthDepthFromString(const std::string& string_value ) {
    if (string_value == "INC") {
        return LengthDepth::INC;
    } else if (string_value == "ABS") {
        return LengthDepth::ABS;
    } else {
        throw std::invalid_argument("Unknown enum string_value: " + string_value + " for LengthDepth");
    }
}


const std::string WellSegments::CompPressureDropToString(CompPressureDrop enumValue) {
    switch (enumValue) {
    case CompPressureDrop::HFA:
        return "HFA";
    case CompPressureDrop::HF_:
        return "HF-";
    case CompPressureDrop::H__:
        return "H--";
    default:
        throw std::invalid_argument("unhandled CompPressureDrop value");
    }
}

WellSegments::CompPressureDrop WellSegments::CompPressureDropFromString( const std::string& string_value ) {

    if (string_value == "HFA") {
        return CompPressureDrop::HFA;
    } else if (string_value == "HF-") {
        return CompPressureDrop::HF_;
    } else if (string_value == "H--") {
        return CompPressureDrop::H__;
    } else {
        throw std::invalid_argument("Unknown enum string_value: " + string_value + " for CompPressureDrop");
    }
}

const std::string WellSegments::MultiPhaseModelToString(MultiPhaseModel enumValue) {
    switch (enumValue) {
    case MultiPhaseModel::HO:
        return "HO";
    case MultiPhaseModel::DF:
        return "DF";
    default:
        throw std::invalid_argument("unhandled MultiPhaseModel value");
    }
}

WellSegments::MultiPhaseModel WellSegments::MultiPhaseModelFromString(const std::string& string_value ) {

    if ((string_value == "HO") || (string_value == "H0")) {
        return MultiPhaseModel::HO;
    } else if (string_value == "DF") {
        return MultiPhaseModel::DF;
    } else {
        throw std::invalid_argument("Unknown enum string_value: " + string_value + " for MultiPhaseModel");
    }
}

}
