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
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef OPM_SOURCE_PROP_HPP
#define OPM_SOURCE_PROP_HPP

#include <array>
#include <vector>
#include <cstddef>
#include <optional>
#include <map>
#include <string>

namespace Opm {

class Deck;
class DeckRecord;

enum class SourceComponent {
     OIL,
     GAS,
     WATER,
     SOLVENT,
     POLYMER,
     MICR,
     OXYG,
     UREA,
     NONE
};

/// The name of a SourceComponent as it is written in the deck (GAS, WATER, ...).
std::string toString(SourceComponent component);

/// Sources per cell and component (keyword SOURCE). The component is stored as the name written in the deck (upper
/// case), because the names a run accepts depend on the simulator: the SourceComponent list for black-oil runs, the
/// component names (CNAMES) and WATER for compositional runs. The parser does not check the name; the simulator does,
/// with parseComponent() for the black-oil list.
class Source
{
public:
    struct SourceCell
    {
        std::string component{"NONE"};
        double rate{};
        std::optional<double> hrate{};
        std::optional<double> temperature{};

        SourceCell() = default;
        explicit SourceCell(const DeckRecord& record);

        static SourceCell serializationTestObject();

        bool operator==(const SourceCell& other) const;

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(component);
            serializer(rate);
            serializer(hrate);
            serializer(temperature);
        }
    };

    Source() = default;

    static Source serializationTestObject();

    /// The SourceComponent with this name (any case), nothing if it is not one of them.
    static std::optional<SourceComponent> parseComponent(const std::string& name);

    auto size() const { return this->m_cells.size(); }
    auto begin() const { return this->m_cells.begin(); }
    auto end() const { return this->m_cells.end(); }
    bool operator==(const Source& other) const;

    double rate(const std::array<int, 3>& ijk, SourceComponent input) const;
    std::optional<double> hrate(const std::array<int, 3>& ijk, SourceComponent input) const;
    std::optional<double> temperature(const std::array<int, 3>& ijk, SourceComponent input) const;

    /// The same by the name of the component (any case).
    double rate(const std::array<int, 3>& ijk, const std::string& component) const;
    std::optional<double> hrate(const std::array<int, 3>& ijk, const std::string& component) const;
    std::optional<double> temperature(const std::array<int, 3>& ijk, const std::string& component) const;

    bool hasSource(const std::array<int, 3>& input) const;
    /// All items of a cell (empty if the cell has none).
    const std::vector<SourceCell>& cell(const std::array<int, 3>& ijk) const;

    /// Add a record. A record replaces the whole earlier record of the same component in the same cell (also its
    /// HRATE and TEMP); the other components of the cell are kept.
    void updateSource(const DeckRecord& record);
    void addSourceCell(const std::array<int,3>& ijk, const SourceCell& cell);

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(m_cells);
    }

private:
    const SourceCell* find_(const std::array<int, 3>& ijk, const std::string& component) const;

    std::map<std::array<int, 3>, std::vector<SourceCell>> m_cells;
};

} // namespace Opm

#endif
