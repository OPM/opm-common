/*
  Copyright (c) 2026 NORCE Norwegian Research Centre AS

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

#ifndef OPM_OUTPUT_ECLIPSE_VECTOR_REGRPT_HPP
#define OPM_OUTPUT_ECLIPSE_VECTOR_REGRPT_HPP

#include <cstddef>
#include <vector>

namespace Opm { namespace RestartIO { namespace Helpers { namespace VectorItems {

    namespace RegDims {
        enum index : std::vector<int>::size_type {
            NumItems      = 0, // Number of items in a REGRPT record
            NumRegions    = 1, // Largest region ID over all region sets
            NumRegionSets = 3, // Number of region sets (FIPFAMNA entries)
        };
    } // RegDims

    namespace RegRpt {
        // Quantities of a region set.  Each has one record for the field
        // (record zero) and one for each region.
        enum Quantity : std::size_t {
            InjectionTotal   =  7,
            ProductionTotal  =  8,
            InjectionRate    =  9,
            ProductionRate   = 10,
            CurrentInPlace   = 13,
            InitialInPlace   = 14,

            // Cumulative net flow out of each region.
            NetOutflowTotal  = 17,

            // Cumulative flow between pairs of regions, one quantity for
            // each region.  Record i of InterRegionTotal + (j - 1) is the
            // flow from region i to region j.
            InterRegionTotal = 18,
        };

        constexpr std::size_t numQuantities(const std::size_t numRegions)
        {
            return InterRegionTotal + numRegions;
        }

        // REGRPT as a matrix of records: one row per quantity and region
        // set, one column for the field and each region.
        constexpr std::size_t row(const std::size_t numRegions,
                                  const std::size_t regionSet,
                                  const std::size_t quantity)
        {
            return quantity + numQuantities(numRegions)*regionSet;
        }
    } // RegRpt

}}}} // Opm::RestartIO::Helpers::VectorItems

#endif // OPM_OUTPUT_ECLIPSE_VECTOR_REGRPT_HPP
