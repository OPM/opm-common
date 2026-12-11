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

#ifndef OPM_CHECKED_GRID_INDEX_HPP
#define OPM_CHECKED_GRID_INDEX_HPP

#include <cstddef>
#include <utility>

namespace Opm {

class DeckItem;
class KeywordLocation;

/// Zero-based index from a one-based I, J or K item of a keyword record.
///
/// \param item Deck item holding the one-based index.
/// \param n Number of grid cells in that direction.
/// \param direction 'I', 'J' or 'K', for diagnostics.
/// \param recordIndex Zero-based record number, for diagnostics.
/// \param location Location of the keyword, for diagnostics.
///
/// \throw OpmInputError unless the item has a value within the n cells.
std::size_t checkedGridIndex(const DeckItem& item,
                             std::size_t n,
                             char direction,
                             std::size_t recordIndex,
                             const KeywordLocation& location);

/// Zero-based range from a lower and an upper such item.
///
/// \throw OpmInputError as checkedGridIndex(), or if the lower index
///        exceeds the upper one.
std::pair<std::size_t, std::size_t>
checkedGridIndexRange(const DeckItem& lowerItem,
                      const DeckItem& upperItem,
                      std::size_t n,
                      char direction,
                      std::size_t recordIndex,
                      const KeywordLocation& location);

} // namespace Opm

#endif // OPM_CHECKED_GRID_INDEX_HPP
