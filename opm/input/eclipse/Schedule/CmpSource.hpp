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

#ifndef OPM_CMPSOURCE_HPP
#define OPM_CMPSOURCE_HPP

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Opm {

class DeckRecord;

/// Sources per component (keyword CMPSOURCE), the counterpart of Source for
/// compositional runs: the component is given by its name (the component names
/// of the deck, or WATER for the aqueous phase) instead of the fixed list of
/// SourceComponent.
class CmpSource
{
public:
    struct SourceCell
    {
        std::string component{};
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

    CmpSource() = default;

    static CmpSource serializationTestObject();

    auto size() const { return this->m_cells.size(); }
    auto begin() const { return this->m_cells.begin(); }
    auto end() const { return this->m_cells.end(); }
    bool operator==(const CmpSource& other) const;

    bool hasSource(const std::array<int, 3>& ijk) const;
    /// All items of a cell (empty if the cell has none).
    const std::vector<SourceCell>& cell(const std::array<int, 3>& ijk) const;

    double rate(const std::array<int, 3>& ijk, const std::string& component) const;
    std::optional<double> hrate(const std::array<int, 3>& ijk, const std::string& component) const;
    std::optional<double> temperature(const std::array<int, 3>& ijk, const std::string& component) const;

    //! Add a record. A record replaces the whole earlier record of the same component in the same cell (also its
    //! HRATE and TEMP); the other components of the cell are kept.
    void updateSource(const DeckRecord& record);
    void addSourceCell(const std::array<int, 3>& ijk, const SourceCell& cell);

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
