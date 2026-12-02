/*
  Copyright 2023 Equinor ASA.
  Copyright 2023 Norce.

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
  along with OPM.
*/

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/S.hpp>
#include <opm/input/eclipse/Schedule/Source.hpp>

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>

namespace Opm {
namespace {

    std::string upper(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::toupper(c); });
        return s;
    }

    std::optional<double> optionalItemValue(const DeckItem& i)
    {
        if (! i.hasValue(0)) {
            return {};
        }

        return i.getSIDouble(0);
    }

    const std::vector<std::pair<std::string, SourceComponent>>& componentNames()
    {
        static const std::vector<std::pair<std::string, SourceComponent>> names = {
            {"GAS",     SourceComponent::GAS},
            {"MICR",    SourceComponent::MICR},
            {"NONE",    SourceComponent::NONE},
            {"OIL",     SourceComponent::OIL},
            {"OXYG",    SourceComponent::OXYG},
            {"POLYMER", SourceComponent::POLYMER},
            {"SOLVENT", SourceComponent::SOLVENT},
            {"UREA",    SourceComponent::UREA},
            {"WATER",   SourceComponent::WATER},
        };
        return names;
    }
}

std::string toString(const SourceComponent component)
{
    for (const auto& [name, value] : componentNames()) {
        if (value == component) {
            return name;
        }
    }
    throw std::invalid_argument("Unknown SourceComponent");
}

// SourceCell functions
// --------------------
using SOURCEKEY = ParserKeywords::SOURCE;
Source::SourceCell::SourceCell(const DeckRecord& record)
    : component(upper(record.getItem<SOURCEKEY::COMPONENT>().get<std::string>(0)))
    , rate(record.getItem<SOURCEKEY::RATE>().getSIDouble(0))
    , hrate(optionalItemValue(record.getItem<SOURCEKEY::HRATE>()))
    , temperature(optionalItemValue(record.getItem<SOURCEKEY::TEMP>()))
{
}

Source::SourceCell Source::SourceCell::serializationTestObject()
{
    SourceCell result;
    result.component = "GAS";
    result.rate = 101.0;
    result.hrate = 201.0;
    result.temperature = 202.0;
    return result;
}

bool Source::SourceCell::operator==(const Source::SourceCell& other) const
{
    return this->component == other.component
        && this->rate == other.rate
        && this->hrate == other.hrate
        && this->temperature == other.temperature
        ;
}

// Source functions
// ----------------
void Source::updateSource(const DeckRecord& record)
{
    const Source::SourceCell sourcenew(record);
    std::array<int, 3> ijk {record.getItem<SOURCEKEY::I>().get<int>(0)-1,
                             record.getItem<SOURCEKEY::J>().get<int>(0)-1,
                             record.getItem<SOURCEKEY::K>().get<int>(0)-1};

    addSourceCell(ijk, sourcenew);
}

void Source::addSourceCell(const std::array<int,3>& ijk, const SourceCell& cell)
{
    auto [cellPos, inserted] = this->m_cells.try_emplace(ijk, std::vector { cell });
    if (! inserted) {
        auto sourcePos = std::ranges::find_if(cellPos->second,
                                              [&cell](const auto& source)
                                              { return source.component == cell.component; });

        if (sourcePos != cellPos->second.end()) {
            *sourcePos = cell;
        }
        else {
            cellPos->second.push_back(cell);
        }
    }
}

Source Source::serializationTestObject()
{
    Source result;
    const std::array<int, 3> ijk = {1,1,1};
    result.m_cells = {{ijk, {SourceCell::serializationTestObject()}}};

    return result;
}

bool Source::hasSource(const std::array<int, 3>& input) const
{
    return m_cells.find(input) != m_cells.end();
}

std::optional<SourceComponent> Source::parseComponent(const std::string& name)
{
    const auto key = upper(name);
    for (const auto& [candidate, value] : componentNames()) {
        if (candidate == key) {
            return value;
        }
    }
    return std::nullopt;
}

const std::vector<Source::SourceCell>& Source::cell(const std::array<int, 3>& ijk) const
{
    static const std::vector<SourceCell> none;
    const auto it = m_cells.find(ijk);
    return it != m_cells.end() ? it->second : none;
}

const Source::SourceCell* Source::find_(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto name = upper(component);
    for (const auto& c : cell(ijk)) {
        if (c.component == name) {
            return &c;
        }
    }
    return nullptr;
}

double Source::rate(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto* c = find_(ijk, component);
    return c ? c->rate : 0.0;
}

std::optional<double> Source::hrate(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto* c = find_(ijk, component);
    return c ? c->hrate : std::nullopt;
}

std::optional<double> Source::temperature(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto* c = find_(ijk, component);
    return c ? c->temperature : std::nullopt;
}

double Source::rate(const std::array<int, 3>& ijk, const SourceComponent input) const
{
    return rate(ijk, toString(input));
}

std::optional<double> Source::hrate(const std::array<int, 3>& ijk, const SourceComponent input) const
{
    return hrate(ijk, toString(input));
}

std::optional<double> Source::temperature(const std::array<int, 3>& ijk, const SourceComponent input) const
{
    return temperature(ijk, toString(input));
}

bool Source::operator==(const Source& other) const
{
    return this->m_cells == other.m_cells;
}

} //namespace Opm
