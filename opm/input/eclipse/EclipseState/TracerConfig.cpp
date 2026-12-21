/*
  Copyright (C) 2020 Equinor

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

#include <config.h>

#include <opm/input/eclipse/EclipseState/TracerConfig.hpp>

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/InfoLogger.hpp>
#include <opm/common/utility/OpmInputError.hpp>
#include <opm/common/utility/String.hpp>

#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TracerVdTable.hpp>

#include <opm/input/eclipse/Units/Dimension.hpp>
#include <opm/input/eclipse/Units/Units.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/D.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/T.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/V.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

Opm::Phase phase_from_string(const std::string& phase_string)
{
    if (phase_string == "WAT") {
        return Opm::Phase::WATER;
    }

    if (phase_string == "OIL") {
        return Opm::Phase::OIL;
    }

    if (phase_string == "GAS") {
        return Opm::Phase::GAS;
    }

    throw std::invalid_argument("Tracer: invalid fluid name " + phase_string);
}

// Unit lookup also receives ordinary summary keywords such as WGVIR.
bool isTracerSummaryKeyword(const std::string_view keyword)
{
    if (keyword.size() <= 4) {
        return false;
    }

    if (keyword.starts_with("STFR") || keyword.starts_with("STFC")) {
        return true;
    }

    const auto quantity = keyword.substr(1, 3);
    return (keyword[0] == 'W' || keyword[0] == 'G' || keyword[0] == 'F')
        && (quantity == "TPR" || quantity == "TPT" || quantity == "TPC" ||
            quantity == "TIR" || quantity == "TIT" || quantity == "TIC");
}

void checkBlackOilTracerArrays(const Opm::Deck&              deck,
                               const Opm::FieldPropsManager& field_props,
                               const Opm::TracerConfig&      tracers)
{
    using Entry = Opm::TracerConfig::TracerEntry;

    for (const auto& tracer : tracers) {
        const auto& name = tracer.name;
        const auto block = "TBLK" + name;
        const auto region = "TNUM" + name;

        // Check the resulting properties so that array operations are covered too.
        const bool hasBlock = field_props.has_double(block);
        if (!hasBlock && !field_props.has_int(region)) {
            continue;
        }

        // TBLKSEA is a valid solution array for EA even if SEA is also declared.
        if ((name.starts_with('F') || name.starts_with('S')) &&
            std::ranges::find(tracers, name.substr(1), &Entry::name) != tracers.end())
        {
            continue;
        }

        const auto& array = hasBlock ? block : region;
        const auto prefix = array.substr(0, 4);
        throw Opm::OpmInputError {
            fmt::format("Invalid black-oil tracer array {0}. Use {1}F{2} for the free tracer "
                        "or {1}S{2} for the tracer in solution.", array, prefix, name),
            deck.hasKeyword(array) ? deck[array].back().location()
                                   : deck.get<Opm::ParserKeywords::TRACER>().back().location()
        };
    }
}

/// Load a cell based tracer concentration array (TBLKxxx, TBLKFxxx or TBLKSxxx)
/// from the field properties.
///
/// The array is returned on the global (Cartesian) grid.  Returns nullopt
/// if the array is not defined at all, either explicitly through the TBLK
/// keyword or through array operations such as EQUALS.
std::optional<std::vector<double>>
load_block_concentration(const std::string&            array_name,
                         const Opm::Deck&              deck,
                         const Opm::FieldPropsManager& field_props,
                         const double                  inv_volume,
                         Opm::InfoLogger&              logger)
{
    if (! field_props.has_double(array_name)) {
        return std::nullopt;
    }

    if (deck.hasKeyword(array_name)) {
        logger(deck[array_name].back().location().format(
            "Loading tracer concentration from {keyword} in {file} line {line}"));
    }
    else {
        logger(fmt::format("Loading tracer concentration from {} "
                           "defined by array operations", array_name));
    }

    auto concentration = field_props.get_global_double(array_name);

    std::ranges::transform(concentration, concentration.begin(),
                           [inv_volume](const auto& c) { return c * inv_volume; });

    return concentration;
}

// One table per tracer region
std::vector<Opm::TracerVdTable> depthTables(const Opm::Deck&              deck,
                                            const Opm::FieldPropsManager& field_props,
                                            const std::string&            table_name,
                                            const std::string&            region_name,
                                            const double                  inv_volume,
                                            Opm::InfoLogger&              logger)
{
    if (!deck.hasKeyword(table_name)) {
        return {};
    }

    const auto& keyword = deck[table_name].back();
    logger(keyword.location().format(
        "Loading tracer concentration from {keyword} in {file} line {line}"));

    auto tables = std::vector<Opm::TracerVdTable>{};
    tables.reserve(keyword.size());
    for (std::size_t table = 0; table < keyword.size(); ++table) {
        const auto& item = keyword.getRecord(table).getItem(0);
        if (item.data_size() > 0) {
            tables.emplace_back(item, inv_volume, static_cast<int>(table));
        }
        else if (!tables.empty()) {
            // As for other simple tables, an empty record repeats the preceding region.
            tables.push_back(tables.back());
        }
        else {
            throw Opm::OpmInputError {
                "The first tracer depth table cannot be defaulted", keyword.location()
            };
        }
    }

    // Check all active cells before grid distribution. A rank-local error
    // during initialization could leave other ranks waiting in a collective.
    if (field_props.has_int(region_name)) {
        for (const int region : field_props.get_int(region_name)) {
            if (region < 1 || static_cast<std::size_t>(region) > tables.size()) {
                throw Opm::OpmInputError {
                    fmt::format("{} selects region {} outside the range 1..{} for {}.",
                                region_name, region, tables.size(), table_name),
                    deck.hasKeyword(region_name) ? deck[region_name].back().location()
                                                 : keyword.location()
                };
            }
        }
    }

    return tables;
}

} // Anonymous namespace

namespace Opm {

TracerConfig::TracerConfig([[maybe_unused]] const UnitSystem& unit_system,
                           const Deck&                        deck,
                           const FieldPropsManager&           field_props,
                           const std::vector<std::string>&    components)
{
    using TR = ParserKeywords::TRACER;

    this->supportsSolutionGasTracer_ = deck.hasKeyword<ParserKeywords::DISGAS>();
    this->supportsVaporisedOilTracer_ = deck.hasKeyword<ParserKeywords::VAPOIL>();

    if (! deck.hasKeyword<TR>()) {
        return;
    }

    const auto& keyword = deck.get<TR>().back();
    OpmLog::info(
        keyword.location().format("\nInitializing tracers from {keyword} in {file} line {line}"));

    // A compositional run associates a tracer with a component and names its
    // concentration keywords after the tracer, e.g. TVDPT1. A black-oil run
    // associates it with a phase and has free and solution keywords, e.g.
    // TVDPFT1 and TVDPST1.
    const bool compositional = !components.empty();

    InfoLogger logger("Tracer tables", 3);
    for (const auto& record : keyword) {
        const auto name = record.getItem<TR::NAME>().getTrimmedString(0);
        const auto fluid = record.getItem<TR::FLUID>().getTrimmedString(0);

        auto phase = Phase::OIL;
        auto component = std::optional<std::string>{};
        if (compositional) {
            if (fluid == "WATER") {
                phase = Phase::WATER;
            }
            else if (std::ranges::find(components, fluid) == components.end()) {
                throw OpmInputError {
                    fmt::format("Tracer {} is associated with '{}', which is neither "
                                "a component in CNAMES nor WATER.", name, fluid),
                    keyword.location()
                };
            }
            component = fluid;
        }
        else {
            phase = phase_from_string(fluid);
        }
        const auto free_suffix = compositional ? name : "F" + name;

        double inv_volume = 1.0; // Default scaling (volume/volume or mass/mass).
        auto unit_string = std::string {};
        if (!record.getItem<TR::UNIT>().defaultApplied(0)) {
            // Non-default tracer units can be "anything".  For now we just
            // keep it as a "tag", and make no attempt to relate it to
            // physical quantities recognized by the simulator.  We also
            // leave the denominator of the concentration fraction as is,
            // and do not convert it to SI volume or mass.  Thus
            // concentrations will be _wrong_ in simulator units but
            // _correct_ in io-units during computations.  Since the passive
            // tracers currently considered have no physical impact, this
            // should be ok. TODO: However, for tracers where correct
            // quantity matters (e.g. chemical reactions) proper scaling
            // also for non-default tracer units will be needed.
            //
            // Correct unit names for non-default tracer units are generated
            // in the method 'get_unit_string' below, and is output by
            // "hijacking" the normal unit-name generating procedure.

            unit_string = uppercase(record.getItem<TR::UNIT>()
                                    .getTrimmedString(0));

            logger(keyword.location().format("Non-default tracer unit [" + unit_string
                                             + "] from {keyword} in {file} line {line}"));

            // Towards "proper" scaling:
            // if (phase == Phase::GAS)
            //    inv_volume =
            //    unit_system.getDimension(UnitSystem::measure::gas_surface_volume).getSIScaling();
            // else
            //    inv_volume =
            //    unit_system.getDimension(UnitSystem::measure::liquid_surface_volume).getSIScaling();
        }

        auto tracer = TracerEntry{name, unit_string, phase};
        tracer.component = component;

        // Block values take precedence independently for each concentration.
        tracer.free_concentration = load_block_concentration
            ("TBLK" + free_suffix, deck, field_props, inv_volume, logger);
        if (!tracer.free_concentration) {
            tracer.free_tvdp = depthTables(deck, field_props, "TVDP" + free_suffix,
                                           tracer.free_region(), inv_volume, logger);
        }

        if (!compositional) {
            tracer.solution_concentration = load_block_concentration
                ("TBLKS" + name, deck, field_props, inv_volume, logger);
            if (!tracer.solution_concentration) {
                tracer.solution_tvdp = depthTables(deck, field_props, "TVDPS" + name,
                                                   tracer.solution_region(), inv_volume, logger);
            }
        }

        this->tracers.push_back(std::move(tracer));
    }

    if (!compositional) {
        checkBlackOilTracerArrays(deck, field_props, *this);
    }

    this->applyDiffusion(deck);
}

void TracerConfig::applyDiffusion(const Deck& deck)
{
    using TRDIF = ParserKeywords::TRDIF;

    for (auto& tracer : this->tracers) {
        const auto keywordName = "TRDIF" + tracer.name;
        if (!deck.hasKeyword(keywordName)) {
            continue;
        }

        const auto& keyword = deck[keywordName].back();
        if (keyword.size() > 1) {
            OpmLog::warning(keyword.location().format("Only the first PVT region of {keyword} "
                                                      "in {file} line {line} is used"));
        }

        // The coefficient of the tracer in solution defaults to the one of the free tracer.
        const auto& record = keyword.getRecord(0);
        const auto& freeItem = record.getItem<TRDIF::DIFFCOEF1>();
        const auto& solutionItem = record.getItem<TRDIF::DIFFCOEF2>();
        const double free = freeItem.getSIDouble(0);
        const double solution = solutionItem.hasValue(0) ? solutionItem.getSIDouble(0) : free;
        if (free < 0.0 || solution < 0.0) {
            throw OpmInputError(fmt::format("The diffusion coefficients of tracer {} "
                                            "must not be negative", tracer.name),
                                keyword.location());
        }

        tracer.free_diffusion_coefficient = free;
        tracer.solution_diffusion_coefficient = solution;
    }

    // Diffusion keywords of tracers that are not declared are most likely a mistake
    for (const auto& keyword : deck) {
        const auto& name = keyword.name();
        if (name.size() <= 5 || !name.starts_with("TRDIF")) {
            continue;
        }

        const auto tracerName = name.substr(5);
        if (std::ranges::none_of(this->tracers,
                                 [&tracerName](const TracerEntry& tracer)
                                 { return tracer.name == tracerName; }))
        {
            OpmLog::warning(keyword.location().format("Tracer " + tracerName +
                                                      " of {keyword} in {file} line {line} "
                                                      "is not declared in TRACER"));
        }
    }
}

TracerConfig TracerConfig::serializationTestObject()
{
    TracerConfig result;

    result.tracers = {{"test", "", Phase::OIL, {1.0}}};
    result.tracers.front().free_diffusion_coefficient = 2.5e-9;
    result.tracers.front().solution_diffusion_coefficient = 3.5e-9;
    result.tracers.front().component = "C1";
    result.supportsSolutionGasTracer_ = true;
    result.supportsVaporisedOilTracer_ = true;

    return result;
}

std::size_t TracerConfig::size() const
{
    return this->tracers.size();
}

bool TracerConfig::empty() const
{
    return this->tracers.empty();
}

const TracerConfig::TracerEntry& TracerConfig::operator[](std::size_t index) const
{
    return this->tracers.at(index);
}

const TracerConfig::TracerEntry& TracerConfig::operator[](const std::string& name) const
{
    const auto iter = std::ranges::find_if(this->tracers,
                                           [&name](const TracerEntry& tracer)
                                           { return tracer.name == name; });

    if (iter == this->tracers.end()) {
        throw std::logic_error(fmt::format("No such tracer: {}", name));
    }

    return *iter;
}

bool TracerConfig::operator==(const TracerConfig& other) const
{
    return (this->tracers == other.tracers)
        && (this->supportsSolutionGasTracer_ == other.supportsSolutionGasTracer_)
        && (this->supportsVaporisedOilTracer_ == other.supportsVaporisedOilTracer_)
        ;
}

const TracerConfig::TracerEntry*
TracerConfig::findSummaryTracer(const std::string_view keyword) const
{
    if (!isTracerSummaryKeyword(keyword)) {
        return nullptr;
    }

    // A tracer name can itself start with F or S. Try the entire name first.
    const auto name = keyword.substr(4);
    const auto tracer = std::ranges::find(this->tracers, name, &TracerEntry::name);
    if (tracer != this->tracers.end()) {
        return &*tracer;
    }

    if (name.front() != 'F' && name.front() != 'S') {
        return nullptr;
    }

    // Only black-oil tracers have free and solution aliases.
    const auto base = std::ranges::find(this->tracers, name.substr(1), &TracerEntry::name);
    return (base != this->tracers.end() && !base->component.has_value()) ? &*base : nullptr;
}

std::string TracerConfig::get_unit_string(const UnitSystem& unit_system,
                                         const std::string& tracer_kw) const
{
    const auto* tracer = this->findSummaryTracer(tracer_kw);
    if (tracer == nullptr) {
        return {};
    }

    using measure = UnitSystem::measure;
    const auto& unit = tracer->unit_string;
    if (tracer_kw[3] == 'C' && tracer->usesComponentMass()) {
        const auto* mass = unit_system.name(measure::mass);
        return fmt::format("{}/{}", unit.empty() ? mass : unit, mass);
    }

    if (unit.empty()) {
        return {}; // Use the evaluator's unit.
    }

    if (tracer_kw[3] == 'R') {
        const auto rateName = std::string_view{unit_system.name(measure::rate)};
        return fmt::format("{}{}", unit, rateName.substr(rateName.find('/')));
    }

    if (tracer_kw[3] == 'C') {
        const auto volume = tracer->phase == Phase::GAS
            ? measure::gas_surface_volume : measure::liquid_surface_volume;
        return fmt::format("{}/{}", unit, unit_system.name(volume));
    }

    return unit;
}

} // namespace Opm
