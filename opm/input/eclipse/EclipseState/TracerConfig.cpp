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

/// Load a cell based tracer concentration array (TBLKFxxx or TBLKSxxx)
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

} // Anonymous namespace

namespace Opm {

TracerConfig::TracerConfig([[maybe_unused]] const UnitSystem& unit_system,
                           const Deck&                        deck,
                           const FieldPropsManager&           field_props)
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

    InfoLogger logger("Tracer tables", 3);
    for (const auto& record : keyword) {
        const auto& name = record.getItem<TR::NAME>().get<std::string>(0);
        const auto phase = phase_from_string(record.getItem<TR::FLUID>().get<std::string>(0));

        double inv_volume = 1.0; // Default scaling (vol/vol).
        auto unit_string = std::string {};
        if (!record.getItem<TR::UNIT>().defaultApplied(0)) {
            // Non-default tracer units can be "anything".  For now we just
            // keep it as a "tag", and make no attempt to relate it to
            // physical quantities recognized by the simulator.  We also
            // leave the denominator of the concentration fraction as is,
            // and do not convert it to simulator-internal volume.  Thus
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

        if (auto free_concentration = load_block_concentration
                ("TBLKF" + name, deck, field_props, inv_volume, logger);
            free_concentration.has_value())
        {
            if (auto solution_concentration = load_block_concentration
                    ("TBLKS" + name, deck, field_props, inv_volume, logger);
                solution_concentration.has_value())
            {
                this->tracers.emplace_back(name,
                                           unit_string,
                                           phase,
                                           std::move(*free_concentration),
                                           std::move(*solution_concentration));
                continue;
            }

            this->tracers.emplace_back(name, unit_string, phase, std::move(*free_concentration));
            continue;
        }

        if (std::string tracer_table = "TVDPF" + name; deck.hasKeyword(tracer_table)) {
            const auto& tracer_keyword = deck[tracer_table].back();
            const auto& deck_item = tracer_keyword.getRecord(0).getItem(0);
            logger(tracer_keyword.location().format(
                "Loading tracer concentration from {keyword} in {file} line {line}"));

            if (std::string tracer_table_solution = "TVDPS" + name;
                deck.hasKeyword(tracer_table_solution))
            {
                const auto& tracer_keyword_solution = deck[tracer_table_solution].back();
                const auto& deck_item_solution = tracer_keyword_solution.getRecord(0).getItem(0);
                logger(tracer_keyword_solution.location().format(
                    "Loading tracer concentration from {keyword} in {file} line {line}"));

                this->tracers.emplace_back(
                    name,
                    unit_string,
                    phase,
                    TracerVdTable(deck_item, inv_volume, this->tracers.size()),
                    TracerVdTable(deck_item_solution, inv_volume, this->tracers.size()));
                continue;
            }

            this->tracers.emplace_back(name,
                                       unit_string,
                                       phase,
                                       TracerVdTable(deck_item, inv_volume, this->tracers.size()));
            continue;
        }

        this->tracers.emplace_back(name, unit_string, phase);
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

std::string TracerConfig::get_unit_string(const UnitSystem& unit_system,
                                         const std::string& tracer_kw) const
{
    if (tracer_kw.length() > 4 ) {
        // Check two tracer names strings to allow for tracers starting with S or F
        std::string tracer_name = tracer_kw.substr(4);
        std::string tracer_name2 = tracer_kw.substr(5);
        for (const auto& tracer : tracers) {
            if (tracer.name == tracer_name ||
                (tracer.name == tracer_name2 && (tracer_kw[4] == 'F' || tracer_kw[4] == 'S'))) {
                std::string unit_string(tracer.unit_string);
                if (tracer.unit_string != "") {
                    if (tracer_kw[3] == 'R') {
                       std::string rateName = unit_system.name(Opm::UnitSystem::measure::rate);
                       std::size_t found = rateName.find('/');
                       unit_string += rateName.substr(found);
                    }
                    else if (tracer_kw[3] == 'T') {
                    }
                    else if (tracer_kw[3] == 'C') {
                        unit_string += "/";
                        if (tracer.phase == Phase::GAS )
                            unit_string += unit_system.name(Opm::UnitSystem::measure::gas_surface_volume);
                        else /* OIL or WAT */
                            unit_string += unit_system.name(Opm::UnitSystem::measure::liquid_surface_volume);
                    }
                    else {
                        throw std::runtime_error("Tracer summary kw not recognized: " + tracer_kw);
                    }
                }
                return unit_string;
            }
        }
    }
    return std::string("");
}

} // namespace Opm
