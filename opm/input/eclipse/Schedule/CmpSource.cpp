/*
  Copyright 2026 Norce.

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

#include <opm/input/eclipse/Schedule/CmpSource.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/C.hpp>

#include <algorithm>
#include <cctype>

namespace Opm {

namespace {

std::string upper(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::toupper(c); });
    return s;
}

std::optional<double> optionalItemValue(const DeckItem& i)
{
    if (!i.hasValue(0)) {
        return {};
    }
    return i.getSIDouble(0);
}

using CMPSOURCEKEY = ParserKeywords::CMPSOURCE;

} // namespace

CmpSource::SourceCell::SourceCell(const DeckRecord& record)
    : component(upper(record.getItem<CMPSOURCEKEY::COMPONENT>().get<std::string>(0)))
    , rate(record.getItem<CMPSOURCEKEY::RATE>().getSIDouble(0))
    , hrate(optionalItemValue(record.getItem<CMPSOURCEKEY::HRATE>()))
    , temperature(optionalItemValue(record.getItem<CMPSOURCEKEY::TEMP>()))
{
}

CmpSource::SourceCell CmpSource::SourceCell::serializationTestObject()
{
    SourceCell result;
    result.component = "CO2";
    result.rate = 101.0;
    result.hrate = 201.0;
    result.temperature = 202.0;
    return result;
}

bool CmpSource::SourceCell::operator==(const SourceCell& other) const
{
    return this->component == other.component
        && this->rate == other.rate
        && this->hrate == other.hrate
        && this->temperature == other.temperature;
}

void CmpSource::updateSource(const DeckRecord& record)
{
    const SourceCell cell(record);
    const std::array<int, 3> ijk {record.getItem<CMPSOURCEKEY::I>().get<int>(0) - 1,
                                  record.getItem<CMPSOURCEKEY::J>().get<int>(0) - 1,
                                  record.getItem<CMPSOURCEKEY::K>().get<int>(0) - 1};
    addSourceCell(ijk, cell);
}

void CmpSource::addSourceCell(const std::array<int, 3>& ijk, const SourceCell& cell)
{
    auto [pos, inserted] = this->m_cells.try_emplace(ijk, std::vector{cell});
    if (!inserted) {
        auto it = std::find_if(pos->second.begin(), pos->second.end(),
                               [&cell](const auto& c) { return c.component == cell.component; });
        if (it != pos->second.end()) {
            *it = cell;
        } else {
            pos->second.push_back(cell);
        }
    }
}

CmpSource CmpSource::serializationTestObject()
{
    CmpSource result;
    result.m_cells = {{std::array<int, 3>{1, 1, 1}, {SourceCell::serializationTestObject()}}};
    return result;
}

bool CmpSource::hasSource(const std::array<int, 3>& ijk) const
{
    return m_cells.find(ijk) != m_cells.end();
}

const std::vector<CmpSource::SourceCell>& CmpSource::cell(const std::array<int, 3>& ijk) const
{
    static const std::vector<SourceCell> none;
    const auto it = m_cells.find(ijk);
    return it != m_cells.end() ? it->second : none;
}

const CmpSource::SourceCell* CmpSource::find_(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto name = upper(component);
    for (const auto& c : cell(ijk)) {
        if (c.component == name) {
            return &c;
        }
    }
    return nullptr;
}

double CmpSource::rate(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto* c = find_(ijk, component);
    return c ? c->rate : 0.0;
}

std::optional<double> CmpSource::hrate(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto* c = find_(ijk, component);
    return c ? c->hrate : std::nullopt;
}

std::optional<double> CmpSource::temperature(const std::array<int, 3>& ijk, const std::string& component) const
{
    const auto* c = find_(ijk, component);
    return c ? c->temperature : std::nullopt;
}

bool CmpSource::operator==(const CmpSource& other) const
{
    return this->m_cells == other.m_cells;
}

} // namespace Opm
