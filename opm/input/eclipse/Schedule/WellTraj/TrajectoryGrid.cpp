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

#include <opm/input/eclipse/Schedule/WellTraj/TrajectoryGrid.hpp>

#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/Schedule/WellTraj/RigEclipseWellLogExtractor.hpp>

#include <external/resinsight/LibCore/cvfVector3.h>
#include <external/resinsight/LibGeometry/cvfBoundingBoxTree.h>
#include <external/resinsight/ReservoirDataModel/RigWellPath.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace {

    double computeLengthThreshold(const Opm::EclipseGrid& grid)
    {
        double tolerance = 0.01;
        const std::size_t numActive = grid.getNumActive();
        if (numActive > 0) {
            double sumDZ = 0.0;
            for (std::size_t activeIndex = 0; activeIndex < numActive; ++activeIndex) {
                sumDZ += std::abs(grid.getCellThickness(grid.getGlobalIndex(activeIndex)));
            }

            tolerance = std::min(tolerance, sumDZ / numActive * 0.05);
        }

        return tolerance;
    }

} // namespace

struct Opm::TrajectoryGrid::SearchCache
{
    external::cvf::ref<external::cvf::BoundingBoxTree> tree{};
    double lengthThreshold{};
};

Opm::TrajectoryGrid::TrajectoryGrid(const EclipseGrid& grid)
    : grid_(grid)
    , search_ { std::make_unique<SearchCache>(SearchCache {
          external::RigEclipseWellLogExtractor::createCellSearchTree(grid),
          computeLengthThreshold(grid),
      }) }
{}

Opm::TrajectoryGrid::~TrajectoryGrid() = default;

std::vector<Opm::CellCrossing>
Opm::TrajectoryGrid::crossings(const std::vector<std::array<double, 3>>& points,
                               const std::vector<double>&                mds) const
{
    auto path_points = std::vector<external::cvf::Vec3d>{};
    path_points.reserve(points.size());
    for (const auto& point : points) {
        path_points.emplace_back(point[0], point[1], point[2]);
    }

    external::cvf::ref<external::RigWellPath> path { new external::RigWellPath };
    path->setWellPathPoints(path_points);
    path->setMeasuredDepths(mds);

    external::cvf::ref<external::RigEclipseWellLogExtractor> extractor {
        new external::RigEclipseWellLogExtractor {
            path.p(), this->grid_, this->search_->tree, this->search_->lengthThreshold
        }
    };

    auto result = std::vector<CellCrossing>{};
    for (const auto& intersection : extractor->cellIntersectionInfosAlongWellPath()) {
        const auto& length = intersection.intersectionLengthsInCellCS;

        result.push_back({
            .ijk = this->grid_.getIJK(intersection.globCellIndex),
            .startMD = intersection.startMD,
            .endMD = intersection.endMD,
            .lengthInCell = { length[0], length[1], length[2] },
        });
    }

    return result;
}
