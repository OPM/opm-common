/*
  Copyright 2026 Equinor ASA.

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

#include <opm/input/eclipse/EclipseState/Grid/CheckedGridIndex.hpp>

#include <opm/common/OpmLog/KeywordLocation.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/Deck/DeckItem.hpp>

#include <cstddef>
#include <utility>

#include <fmt/format.h>

namespace Opm {

std::size_t checkedGridIndex(const DeckItem& item,
                             const std::size_t n,
                             const char direction,
                             const std::size_t recordIndex,
                             const KeywordLocation& location)
{
    if (! item.hasValue(0)) {
        throw OpmInputError {
            fmt::format("Record {}: {} is not given, and has no default value",
                        recordIndex + 1, item.name()),
            location
        };
    }

    const int value = item.get<int>(0);
    if ((value < 1) || (static_cast<std::size_t>(value) > n)) {
        throw OpmInputError {
            fmt::format("Record {}: {} = {} is outside the grid, which has {} cells "
                        "in the {} direction", recordIndex + 1, item.name(), value, n, direction),
            location
        };
    }

    return static_cast<std::size_t>(value - 1);
}

std::pair<std::size_t, std::size_t>
checkedGridIndexRange(const DeckItem& lowerItem,
                      const DeckItem& upperItem,
                      const std::size_t n,
                      const char direction,
                      const std::size_t recordIndex,
                      const KeywordLocation& location)
{
    const auto lower = checkedGridIndex(lowerItem, n, direction, recordIndex, location);
    const auto upper = checkedGridIndex(upperItem, n, direction, recordIndex, location);
    if (lower > upper) {
        throw OpmInputError {
            fmt::format("Record {}: {} = {} exceeds {} = {}", recordIndex + 1,
                        lowerItem.name(), lower + 1, upperItem.name(), upper + 1),
            location
        };
    }

    return { lower, upper };
}

} // namespace Opm
