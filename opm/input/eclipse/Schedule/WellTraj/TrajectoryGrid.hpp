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

#ifndef OPM_TRAJECTORY_GRID_HPP
#define OPM_TRAJECTORY_GRID_HPP

#include <array>
#include <memory>
#include <vector>

namespace Opm {

class EclipseGrid;

/// One piece of a well path inside one cell.
struct CellCrossing
{
    /// Main grid (I,J,K) location of the cell.
    std::array<int, 3> ijk{};

    /// Measured depth at which the path enters the cell.
    double startMD{};

    /// Measured depth at which the path leaves the cell.
    double endMD{};

    /// Length of the path inside the cell, along the cell's local I, J and
    /// K axes.
    std::array<double, 3> lengthInCell{};
};

/// Grid that well trajectories are intersected with.
class TrajectoryGrid
{
public:
    /// The grid must outlive this object.
    explicit TrajectoryGrid(const EclipseGrid& grid);
    ~TrajectoryGrid();

    /// Cells crossed by a path, in order of measured depth.  A cell that
    /// the path enters more than once is reported once per crossing.
    ///
    /// \param[in] points Points of the path.
    ///
    /// \param[in] mds Measured depths of the points.
    std::vector<CellCrossing>
    crossings(const std::vector<std::array<double, 3>>& points,
              const std::vector<double>&                mds) const;

private:
    const EclipseGrid& grid_;

    /// Cell search tree and merge tolerance.  Computed for the first path
    /// and kept for the following ones.
    struct SearchCache;
    std::unique_ptr<SearchCache> search_;
};

} // namespace Opm

#endif // OPM_TRAJECTORY_GRID_HPP
