/*
  Copyright 2013 Statoil ASA.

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

#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>
#include <opm/input/eclipse/EclipseState/Grid/Carfin.hpp>
#include <opm/input/eclipse/EclipseState/Grid/LgrCollection.hpp>

#include <opm/io/eclipse/rst/connection.hpp>

#include <opm/common/OpmLog/KeywordLocation.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>
#include <opm/common/utility/numeric/linearInterpolation.hpp>

#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Grid/GridDims.hpp>

#include <opm/input/eclipse/Schedule/ScheduleGrid.hpp>
#include <opm/input/eclipse/Schedule/MSW/Compsegs.hpp>
#include <opm/input/eclipse/Schedule/Well/Connection.hpp>
#include <opm/input/eclipse/Schedule/Well/TrackOrderingTSP.hpp>
#include <opm/input/eclipse/Schedule/Well/WDFAC.hpp>

#include <opm/input/eclipse/Units/Dimension.hpp>
#include <opm/input/eclipse/Units/Units.hpp>

#include <opm/input/eclipse/Deck/DeckRecord.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/C.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/W.hpp>

#include <opm/input/eclipse/Schedule/WellTraj/TrajectoryGrid.hpp>
#include "WellTrajInfo.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <map>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace {

    // The points of a trajectory, and their measured depths, from measured
    // depth top to bot.  The end points are interpolated.
    std::pair<std::vector<std::array<double, 3>>, std::vector<double>>
    trajectoryPoints(const std::array<std::vector<double>, 3>& coords,
                     const std::vector<double>&                mds,
                     std::optional<double>                     top_opt = std::nullopt,
                     std::optional<double>                     bot_opt = std::nullopt)
    {
        const double top = top_opt.value_or(mds.front());
        const double bot = bot_opt.value_or(mds.back());

        assert((mds.front() <= top) && (top <= bot) && (bot <= mds.back()));

        std::vector<std::array<double, 3>> points;
        std::vector<double> measured_depths;

        points.reserve(coords[0].size());
        measured_depths.reserve(coords[0].size());

        std::array<double, 3> p_top, p_bot;
        for (std::size_t i = 0; i < 3; ++i) {
            p_top[i] = Opm::linearInterpolation(mds, coords[i], top);
            p_bot[i] = Opm::linearInterpolation(mds, coords[i], bot);
        }

        points.push_back(p_top);
        measured_depths.push_back(top);

        for (std::size_t i = 0; i < coords[0].size(); ++i) {
            if ((mds[i] > top) && (mds[i] < bot)) {
                points.push_back({ coords[0][i], coords[1][i], coords[2][i] });
                measured_depths.push_back(mds[i]);
            }
        }

        points.push_back(p_bot);
        measured_depths.push_back(bot);

        return { std::move(points), std::move(measured_depths) };
    }

    std::pair<std::vector<std::array<double, 3>>, std::vector<double>>
    trajectoryPointsForInterval(const std::array<std::vector<double>, 3>& coords,
                                const std::vector<double>&                mds,
                                const std::string&                        well,
                                const int                                 branch,
                                const Opm::KeywordLocation&               location,
                                const double                              top,
                                const double                              bot)
    {
        if ((top < mds.front()) || (bot > mds.back()) || (bot < top)) {
            throw Opm::OpmInputError {
                fmt::format("The perforation interval from {} to {} of branch {} "
                            "of well {} is not contained in the branch's trajectory, "
                            "which covers measured depths {} to {}.",
                            top, bot, branch, well, mds.front(), mds.back()),
                location
            };
        }

        return trajectoryPoints(coords, mds, top, bot);
    }
    // Compute direction permutation corresponding to completion's
    // direction.  First two elements of return value are directions
    // perpendicular to completion while last element is direction
    // along completion.
    std::array<std::size_t, 3>
    directionIndices(const Opm::Connection::Direction direction)
    {
        switch (direction) {
        case Opm::Connection::Direction::X:
            return {{ 1, 2, 0 }};

        case Opm::Connection::Direction::Y:
            return {{ 2, 0, 1}};

        case Opm::Connection::Direction::Z:
            return {{ 0, 1, 2 }};
        }

        // All enum values should be handled above. Therefore we should
        // never reach this one. Anyway for the sake of reduced warnings we
        // throw an exception.
        throw std::invalid_argument {
            fmt::format("Unhandled direction enumeration value '{}'",
                        Opm::Connection::Direction2String(direction))
        };
    }

    // Permute (diagonal) permeability components according to
    // completion's direction.
    std::array<double, 3>
    permComponents(const Opm::Connection::Direction direction,
                   const std::array<double,3>&      perm)
    {
        const auto p = directionIndices(direction);

        return {{ perm[ p[0] ] ,
                  perm[ p[1] ] ,
                  perm[ p[2] ] }};
    }

    // Permute cell's geometric extent according to completion's
    // direction.  Honour net-to-gross ratio.
    //
    // Note: 'extent' is intentionally accepted by modifiable value
    // rather than reference-to-const to support NTG manipulation.
    std::array<double, 3>
    effectiveExtent(const Opm::Connection::Direction direction,
                    const double                     ntg,
                    std::array<double,3>             extent)
    {
        // Vertical extent affected by net-to-gross ratio.
        extent[2] *= ntg;

        const auto p = directionIndices(direction);

        return {{ extent[ p[0] ] ,
                  extent[ p[1] ] ,
                  extent[ p[2] ] }};
    }

    void diagnoseZeroPermConnectionSkipped(const Opm::KeywordLocation&      location,
                                           std::string_view                 wname,
                                           std::span<const int, 3>          ijk_1based,
                                           std::span<const double, 3>       perm,
                                           const Opm::Connection::Direction direction,
                                           const Opm::ParseContext&         parseContext,
                                           Opm::ErrorGuard&                 errors)
    {
        constexpr auto dirs = std::array {
            Opm::Connection::Direction::X,
            Opm::Connection::Direction::Y,
            Opm::Connection::Direction::Z,
        };

        const auto dirIdx = directionIndices(direction);

        const auto toMD = [&perm](const std::size_t i)
        {
            constexpr auto md = Opm::prefix::milli*Opm::unit::darcy;

            // 'perm' is already permuted according to 'direction', so index directly.
            return Opm::unit::convert::to(perm[i], md);
        };

        const auto dirStr = [&dirs, &dirIdx](const std::size_t i)
        {
            return Opm::Connection::Direction2String(dirs[dirIdx[i]]);
        };

        const auto msg_fmt = fmt::format(R"(Problem with keyword {{keyword}}
In {{file}} line {{line}}
Connection ({},{},{}) (direction '{}') for well {} ignored because
   PERM{}={:.3e} mD and PERM{}={:.3e} mD.)",
                                         ijk_1based[0], ijk_1based[1], ijk_1based[2],
                                         dirStr(2), wname,
                                         dirStr(0), toMD(0),
                                         dirStr(1), toMD(1));

        parseContext.handleError(Opm::ParseContext::SCHEDULE_COMPDAT_ZERO_PERM,
                                 msg_fmt, location, errors);
    }

    // Compute Peaceman's effective radius of single completion.
    double effectiveRadius(const std::array<double,3>& K,
                           const std::array<double,3>& D)
    {
        const double K01   = K[0] / K[1];
        const double K10   = K[1] / K[0];

        const double D0_sq = D[0] * D[0];
        const double D1_sq = D[1] * D[1];

        const double num = std::sqrt((std::sqrt(K10) * D0_sq) +
                                     (std::sqrt(K01) * D1_sq));
        const double den = std::pow(K01, 0.25) + std::pow(K10, 0.25);

        // Note: Analytic constant 0.28 derived for infintely sized
        // formation with repeating well placement.
        return 0.28 * (num / den);
    }

    double peacemanDenominator(const double r0,
                               const double rw,
                               const double skin_factor)
    {
        return std::log(r0 / std::min(rw, r0)) + skin_factor;
    }

    double peacemanDenominator(const Opm::Connection::CTFProperties& ctf_props)
    {
        return peacemanDenominator(ctf_props.r0, ctf_props.rw, ctf_props.skin_factor);
    }

    double staticForchheimerCoefficient(const Opm::Connection::CTFProperties& ctf_props,
                                        const double                          porosity,
                                        const Opm::WDFAC&                     wdfac)
    {
        if (const auto valid_input = (ctf_props.Ke > 0.0) &&
            (ctf_props.connection_length * ctf_props.rw > 0.0);
            ! valid_input)
        {
            // Not valid input--e.g., Ke=0 or connection_length=0.
            return 0.0;
        }

        // Reference/background permeability against which to scale cell
        // permeability for model evaluation.
        constexpr auto Kref = 1.0*Opm::prefix::milli*Opm::unit::darcy;

        const auto& corr_coeff = wdfac.getDFactorCorrelationCoefficients();

        return corr_coeff.coeff_a
            * std::pow(ctf_props.Ke / Kref, corr_coeff.exponent_b)
            * std::pow(porosity           , corr_coeff.exponent_c)
            * ctf_props.Ke / (ctf_props.connection_length * ctf_props.rw);
    }

    // ResInsight's calculateCellMainDirection: compare fractions of the cell
    // crossed along each local axis. All ties fall back to Z.
    Opm::Connection::Direction
    trajectoryDirection(const std::array<double, 3>& lengths,
                        const std::array<double, 3>& dimensions)
    {
        const auto x = std::abs(lengths[0] / dimensions[0]);
        const auto y = std::abs(lengths[1] / dimensions[1]);
        const auto z = std::abs(lengths[2] / dimensions[2]);
        if ((x > y) && (x > z)) {
            return Opm::Connection::Direction::X;
        }
        if ((y > x) && (y > z)) {
            return Opm::Connection::Direction::Y;
        }
        return Opm::Connection::Direction::Z;
    }

    // Calculate permeability thickness Kh for line segment in a cell for x,y,z directions
    std::array<double, 3>
    permThickness(const std::array<double, 3>& effective_connection,
                  const std::array<double,3>& cell_perm,
                  const double                ntg)
    {
        auto perm_thickness = std::array {
            effective_connection[0],
            effective_connection[1],
            effective_connection[2] * ntg,
        };

        const auto direction = std::array {
            Opm::Connection::Direction::X,
            Opm::Connection::Direction::Y,
            Opm::Connection::Direction::Z,
        };

        std::ranges::transform(direction, perm_thickness, perm_thickness.begin(),
                               [&cell_perm](const Opm::Connection::Direction d,
                                            const double                     h)
                               {
                                   const auto K = permComponents(d, cell_perm);

                                   return std::sqrt(K[0] * K[1]) * h;
                               });

        return perm_thickness;
    }

    // Calculate directional (x,y,z) peaceman connection factors CFx, CFy,
    // CFz.  A direction that the trajectory does not cross, or that has no
    // permeability across it, contributes nothing.
    std::array<double, 3>
    connectionFactor(const std::array<double,3>& cell_perm,
                     const std::array<double,3>& cell_size,
                     const double                ntg,
                     const std::array<double,3>& Kh,
                     const double                rw,
                     const double                skin_factor)
    {
        auto connection_factor = std::array<double, 3>{};

        const auto direction = std::array {
            Opm::Connection::Direction::X,
            Opm::Connection::Direction::Y,
            Opm::Connection::Direction::Z,
        };

        std::ranges::transform(direction, Kh, connection_factor.begin(),
                               [&cell_perm, &cell_size, ntg, rw, skin_factor]
                               (const Opm::Connection::Direction d,
                                const double                     kh)
                               {
                                   constexpr auto angle = 2 * std::numbers::pi;

                                   const auto K = permComponents(d, cell_perm);
                                   if (! ((kh > 0.0) && (K[0] > 0.0) && (K[1] > 0.0))) {
                                       return 0.0;
                                   }

                                   const auto D = effectiveExtent(d, ntg, cell_size);
                                   const auto r0 = effectiveRadius(K, D);

                                   return angle * kh / peacemanDenominator(r0, rw, skin_factor);
                               });

        return connection_factor;
    }

    // The (I,J,K) location of the first active cell that a trajectory
    // enters, if it enters any.
    std::optional<std::array<int, 3>>
    firstActiveCell(const std::array<std::vector<double>, 3>& coords,
                    const std::vector<double>&                mds,
                    const Opm::ScheduleGrid&                  grid)
    {
        const auto& trajectory_grid = grid.get_trajectory_grid();
        const auto [points, path_mds] = trajectoryPoints(coords, mds);

        for (const auto& crossing : trajectory_grid.crossings(points, path_mds)) {
            const auto& ijk = crossing.ijk;

            if (grid.get_cell(ijk[0], ijk[1], ijk[2]).is_active()) {
                return ijk;
            }
        }

        return std::nullopt;
    }

} // anonymous namespace

namespace Opm {

    WellConnections::WellConnections(const Connection::Order order,
                                     const int               headIArg,
                                     const int               headJArg)
        : m_ordering(order)
        , headI     (headIArg)
        , headJ     (headJArg)
    {}

    WellConnections::WellConnections(const Connection::Order        order,
                                     const int                      headIArg,
                                     const int                      headJArg,
                                     const std::vector<Connection>& connections)
        : m_ordering   (order)
        , headI        (headIArg)
        , headJ        (headJArg)
        , m_connections(connections)
    {}

    WellConnections WellConnections::serializationTestObject()
    {
        WellConnections result;
        result.m_ordering = Connection::Order::DEPTH;
        result.headI = 1;
        result.headJ = 2;
        result.m_connections = {Connection::serializationTestObject()};
        result.trajectories.emplace(1, Trajectory{
            .coordinates = {
                std::vector<double>{100.0, 110.0, 120.0},
                std::vector<double>{200.0, 205.0, 210.0},
                std::vector<double>{300.0, 310.0, 320.0},
            },
            .measuredDepths = {0.0, 10.0, 20.0},
        });

        return result;
    }

    std::vector<std::size_t>
    WellConnections::output(const EclipseGrid& grid) const
    {
        auto out = std::vector<std::size_t>{};

        if (this->m_connections.empty()) {
            return out;
        }

        auto activeConns = std::views::iota(std::size_t{0}, this->m_connections.size())
            | std::views::filter([&grid, this](const std::size_t idx) {
                const auto& conn = this->m_connections[idx];
                return grid.isCellActive(conn.getI(), conn.getJ(), conn.getK());
            });

        out.reserve(this->m_connections.size());
        std::ranges::copy(activeConns, std::back_inserter(out));

        if (! this->m_connections[0].attachedToSegment() &&
            (this->m_ordering != Connection::Order::INPUT))
        {
            std::ranges::sort(out, [this](const auto c1, const auto c2) {
                return this->m_connections[c1].sort_value() < this->m_connections[c2].sort_value();
            });
        }

        return out;
    }

    std::vector<const Connection*>
    WellConnections::output(const EclipseGrid& grid, const int lgr_grid_number) const
    {
        auto out = std::vector<const Connection*>{};
        for (const auto& conn : this->m_connections) {
            if ((conn.get_lgr_level() == lgr_grid_number) &&
                grid.isCellActive(conn.getI(), conn.getJ(), conn.getK()))
            {
                out.push_back(&conn);
            }
        }
        if (!this->m_connections.empty() &&
            !this->m_connections[0].attachedToSegment() &&
            (this->m_ordering != Connection::Order::INPUT))
        {
            std::ranges::sort(out, [](const Connection* a, const Connection* b)
                              { return a->sort_value() < b->sort_value(); });
        }
        return out;
    }

    std::vector<std::size_t>
    WellConnections::outputAllGrids(const EclipseGrid& grid) const
    {
        auto out = std::vector<std::size_t>{};
        for (std::size_t idx = 0; idx < this->m_connections.size(); ++idx) {
            const auto& conn = this->m_connections[idx];
            const auto level = conn.get_lgr_level();
            // The grid number counts every LGR, nested ones too; getLGRCell(index) only top-level ones.
            const auto& own = (level > 0) ? grid.getLGRCell(grid.get_lgr_labels_by_number(level)) : grid;
            if (own.isCellActive(conn.getI(), conn.getJ(), conn.getK())) {
                out.push_back(idx);
            }
        }
        if (!this->m_connections.empty() &&
            !this->m_connections[0].attachedToSegment() &&
            (this->m_ordering != Connection::Order::INPUT))
        {
            std::ranges::sort(out, [this](const auto c1, const auto c2) {
                return this->m_connections[c1].sort_value() < this->m_connections[c2].sort_value();
            });
        }
        return out;
    }

    bool WellConnections::prepareWellPIScaling()
    {
        auto update = false;
        for (auto& conn : this->m_connections) {
            update = conn.prepareWellPIScaling() || update;
        }

        return update;
    }

    void WellConnections::applyWellPIScaling(const double       scaleFactor,
                                             std::vector<bool>& scalingApplicable)
    {
        scalingApplicable.resize(std::max(scalingApplicable.size(), this->m_connections.size()), true);

        auto i = std::size_t{0};
        for (auto& conn : this->m_connections) {
            if (scalingApplicable[i]) {
                scalingApplicable[i] = conn.applyWellPIScaling(scaleFactor);
            }

            ++i;
        }
    }

    void WellConnections::addConnection(const int i, const int j, const int k,
                                        const std::size_t                global_index,
                                        const int                        complnum,
                                        const Connection::State          state,
                                        const double                     depth,
                                        const Connection::CTFProperties& ctf_props,
                                        const int                        satTableId,
                                        const Connection::Direction      direction,
                                        const Connection::CTFKind        ctf_kind,
                                        const std::size_t                seqIndex,
                                        const int                        lgr_grid_number,
                                        const bool                       defaultSatTabId)
    {
        const int conn_i = (i < 0) ? this->headI : i;
        const int conn_j = (j < 0) ? this->headJ : j;

        this->m_connections.emplace_back(conn_i, conn_j, k, global_index, complnum,
                                         state, direction, ctf_kind, satTableId,
                                         depth, ctf_props, seqIndex, defaultSatTabId, lgr_grid_number);
    }

    void WellConnections::addConnection(const int i, const int j, const int k,
                                        const std::size_t                global_index,
                                        const Connection::State          state,
                                        const double                     depth,
                                        const Connection::CTFProperties& ctf_props,
                                        const int                        satTableId,
                                        const Connection::Direction      direction,
                                        const Connection::CTFKind        ctf_kind,
                                        const std::size_t                seqIndex,
                                        int                              lgr_grid_number,
                                        const bool                       defaultSatTabId)
    {
        const auto complnum = static_cast<int>(this->m_connections.size()) + 1;

        this->addConnection(i, j, k, global_index, complnum, state,
                            depth, ctf_props,
                            satTableId, direction, ctf_kind,
                            seqIndex, lgr_grid_number, defaultSatTabId);
    }

    void WellConnections::loadCOMPDATX(const DeckRecord&                 record,
                                       const std::string&                wname,
                                       const WDFAC&                      wdfac,
                                       const ScheduleGrid&               grid,
                                       const KeywordLocation&            location,
                                       const std::optional<std::string>& lgr_label,
                                       const ParseContext&               parseContext,
                                       ErrorGuard&                       errors,
                                       std::vector<int>&                 requested_open_complnums,
                                       std::vector<int>&                 requested_shut_complnums)
    {
        // Out-parameters: hold exactly the existing connections (re)opened
        // respectively shut by this record, so clear any previous contents.
        requested_open_complnums.clear();
        requested_shut_complnums.clear();

        // Shared backend for COMPDAT/COMPDATL/COMPDATM.  COMPDATX is the
        // superset keyword (same items plus the LGR item), so resolve all
        // item names against it regardless of which variant 'record' holds.
        using Kw = ParserKeywords::COMPDATX;

        const auto& itemI = record.getItem<Kw::I>();
        const auto defaulted_I = itemI.defaultApplied(0) || (itemI.get<int>(0) == 0);
        const auto I = !defaulted_I ? itemI.get<int>(0) - 1 : this->headI;

        const auto& itemJ = record.getItem<Kw::J>();
        const auto defaulted_J = itemJ.defaultApplied(0) || (itemJ.get<int>(0) == 0);
        const auto J = !defaulted_J ? itemJ.get<int>(0) - 1 : this->headJ;

        const auto K1 = record.getItem<Kw::K1>().get<int>(0) - 1;
        const auto K2 = record.getItem<Kw::K2>().get<int>(0) - 1;
        const auto state = Connection::StateFromString(record.getItem<Kw::STATE>().getTrimmedString(0));

        const auto& r0Item = record.getItem<Kw::PR>();
        const auto& CFItem = record.getItem<Kw::CONNECTION_TRANSMISSIBILITY_FACTOR>();
        const auto& diameterItem = record.getItem<Kw::DIAMETER>();
        const auto& KhItem = record.getItem<Kw::Kh>();
        const auto& satTableIdItem = record.getItem<Kw::SAT_TABLE>();
        const auto direction = Connection::DirectionFromString(record.getItem<Kw::DIR>().getTrimmedString(0));

        const auto skin_factor = record.getItem<Kw::SKIN>().getSIDouble(0);
        const auto d_factor = record.getItem<Kw::D_FACTOR>().getSIDouble(0);
        const int lgr_grid_number = grid.get_lgr_grid_number(lgr_label);

        int satTableId = -1;
        bool defaultSatTable = true;
        if (satTableIdItem.hasValue(0) && (satTableIdItem.get<int>(0) > 0)) {
            satTableId = satTableIdItem.get<int>(0);
            defaultSatTable = false;
        }

        double rw{};
        if (diameterItem.hasValue(0)) {
            rw = diameterItem.getSIDouble(0) / 2;
        }
        else {
            // The Eclipse100 manual does not specify a default value for the wellbore
            // diameter, but the Opm codebase has traditionally implemented a default
            // value of one foot. The same default value is used by Eclipse300.
            rw = 0.5*unit::feet;
        }

        // Angle of completion exposed to flow.  We assume centre
        // placement so there's complete exposure (= 2\pi).
        constexpr auto angle = 2 * std::numbers::pi;

        for (int k = K1; k <= K2; ++k) {
            const auto& cell = grid.get_cell(I, J, k, lgr_label);
            if (!cell.is_active()) {
                const auto* kw_ext = lgr_label.has_value() ? "L" : "";

                auto msg = fmt::format(R"(Problem with COMPDAT{} keyword
In {} line {}
The cell ({},{},{}) in well {} is not active and the connection will be ignored)",
                                       kw_ext, location.filename, location.lineno,
                                       I + 1, J + 1, k + 1, wname);

                OpmLog::warning(msg);
                continue;
            }

            const auto& props = cell.props;

            auto ctf_props = ::Opm::Connection::CTFProperties{};
            ctf_props.rw = rw;
            ctf_props.skin_factor = skin_factor;
            ctf_props.d_factor = d_factor;

            if (defaultSatTable) {
                satTableId = props->satnum;
            }

            ctf_props.r0 = -1.0;
            if (r0Item.hasValue(0)) {
                ctf_props.r0 = r0Item.getSIDouble(0);
            }

            ctf_props.Kh = -1.0;
            if (KhItem.hasValue(0) && (KhItem.getSIDouble(0) > 0.0)) {
                ctf_props.Kh = KhItem.getSIDouble(0);
            }

            ctf_props.CF = -1.0;
            if (CFItem.hasValue(0) && (CFItem.getSIDouble(0) > 0.0)) {
                ctf_props.CF = CFItem.getSIDouble(0);
            }

            const auto D = effectiveExtent(direction, props->ntg, cell.dimensions);
            const auto K = permComponents(direction, { props->permx, props->permy, props->permz });

            // Note: we could *arguably* skip the connection entirely if
            // Ke=0, but that's a little presumptuous if both CF and Kh are
            // provided as input values.  We'll nevertheless skip the
            // connection if Ke=0 and we actually need to compute r0 from
            // K[0] and K[1].
            ctf_props.Ke = std::sqrt(K[0] * K[1]);

            const auto ctf_kind = (ctf_props.CF < 0.0)
                ? ::Opm::Connection::CTFKind::Defaulted
                : ::Opm::Connection::CTFKind::DeckValue;

            // We start with the absolute happy path; both CF and Kh are
            // explicitly given in the deck.
            if ((ctf_props.CF > 0.0) && (ctf_props.Kh > 0.0)) {
                ctf_props.peaceman_denom = angle * ctf_props.Kh / ctf_props.CF;
                goto CF_done;
            }

            // We must calculate CF and Kh from the items in the COMPDAT
            // record and cell properties.
            if (ctf_props.r0 < 0.0) {
                if ((K[0] > 0.0) && (K[1] > 0.0)) {
                    ctf_props.r0 = effectiveRadius(K, D);
                }
                else {
                    // Zero permeability cell.  No connection.
                    diagnoseZeroPermConnectionSkipped(location, wname,
                                                      std::array {I + 1, J + 1, k + 1},
                                                      K, direction, parseContext, errors);
                    continue;
                }
            }

            if (const auto peaceman_denom = peacemanDenominator(ctf_props);
                ctf_props.Kh > 0.0)
            {
                // CF < 0
                ctf_props.CF = angle * ctf_props.Kh / peaceman_denom;
                ctf_props.peaceman_denom = peaceman_denom;
            }
            else if (ctf_props.CF > 0.0) { // Kh < 0
                if (KhItem.defaultApplied(0) || (KhItem.get<double>(0) < 0.0)) {
                    // Kh explicitly defaulted.  Derive compatible Kh value
                    // from specified CTF, r0, rw, and skin factor.
                    ctf_props.Kh = ctf_props.CF * peaceman_denom / angle;
                }
                else {
                    // Kh = 0 entered in item 10 of COMPDAT.  Compute Kh
                    // from permeability and length of perforation interval
                    // and request a compatible pressure equivalent radius
                    // (r0) be calculated.
                    ctf_props.Kh = ctf_props.Ke * D[2];

                    // Defer r0 calculation to CF_done: r0 < 0 case.
                    ctf_props.r0 = -1.0;
                }

                ctf_props.peaceman_denom = angle * ctf_props.Kh / ctf_props.CF;
            }
            else {              // (CF < 0) && (Kh < 0)
                ctf_props.Kh = ctf_props.Ke * D[2];
                ctf_props.CF = angle * ctf_props.Kh / peaceman_denom;
                ctf_props.peaceman_denom = peaceman_denom;
            }

        CF_done:
            if (ctf_props.r0 < 0.0) {
                ctf_props.r0 = RestartIO::RstConnection::
                    inverse_peaceman(ctf_props.CF, ctf_props.Kh,
                                     ctf_props.rw,
                                     ctf_props.skin_factor);
            }

            // Length of the well perforation interval.
            //
            // Note: Zero if Ke=0, as that's (most) compatible with the
            // definition
            //
            //    Kh = Ke * D[2]
            //
            // when neither CF nor Kh are defined in the input (or for the
            // special case COMPDAT(10)=0).  This is also the most
            // reasonable definition for the Forchheimer D-factor
            // correlation calculation as a zero effective permeability or
            // connection length should give a zero-valued D-factor.
            ctf_props.connection_length = (ctf_props.Ke > 0.0)
                ? ctf_props.Kh / ctf_props.Ke
                : 0.0;

            // Area equivalent radius of the grid block.  Used by the
            // PolymerMW module.
            ctf_props.re = std::sqrt(D[0] * D[1] / angle * 2);

            ctf_props.static_dfac_corr_coeff =
                staticForchheimerCoefficient(ctf_props, props->poro, wdfac);

            const auto prev = std::ranges::find_if(this->m_connections,
                                                  [I, J, k](const Connection& c)
                                                  { return c.sameCoordinate(I, J, k); });

            if (prev == this->m_connections.end()) {
                const std::size_t noConn = this->m_connections.size();
                this->addConnection(I, J, k, cell.global_index, state,
                                    cell.depth, ctf_props, satTableId,
                                    direction, ctf_kind, noConn,
                                    lgr_grid_number, defaultSatTable);
            }
            else {
                const auto compl_num = prev->complnum();
                const auto css_ind = prev->sort_value();
                const auto conSegNo = prev->segment();
                const auto perf_range = prev->perf_range();
                const auto thermal_length = prev->thermalLength();

                if (state == Connection::State::OPEN) {
                    // Report existing connections this record opens, so the
                    // caller can raise a REQUEST_OPEN_COMPLETION event.  We
                    // report regardless of the previously recorded state: at
                    // run time the connection may be shut (e.g. by WTEST) while
                    // the schedule still records it OPEN, yet the explicit OPEN
                    // request must still reach the simulator.
                    requested_open_complnums.push_back(compl_num);
                }
                else {
                    // The connection is explicitly shut (or set to AUTO) by
                    // this record.  Report it so the caller can clear any
                    // pending REQUEST_OPEN_COMPLETION event raised for the same
                    // connection earlier in this keyword.
                    requested_shut_complnums.push_back(compl_num);
                }

                *prev = Connection {
                    I, J, k, cell.global_index, compl_num,
                    state, direction, ctf_kind, satTableId,
                    cell.depth, ctf_props,
                    css_ind, defaultSatTable, lgr_grid_number
                };

                prev->updateSegment(conSegNo, cell.depth, thermal_length,
                                    css_ind, perf_range);
            }
        }
    }

    void WellConnections::loadCOMPDAT(const DeckRecord&      record,
                                      const std::string&     wname,
                                      const WDFAC&           wdfac,
                                      const ScheduleGrid&    grid,
                                      const KeywordLocation& location,
                                      const ParseContext&    parseContext,
                                      ErrorGuard&            errors,
                                      std::vector<int>&      requested_open_complnums,
                                      std::vector<int>&      requested_shut_complnums)
    {
        // No LGR tag when processing the main grid COMPDAT keyword.
        const auto lgr_tag = std::optional<std::string>{}; // == nullopt.

        this->loadCOMPDATX(record, wname, wdfac, grid, location,
                           lgr_tag, parseContext, errors,
                           requested_open_complnums, requested_shut_complnums);
    }

    void WellConnections::loadCOMPDATL(const DeckRecord&      record,
                                       const std::string&     wname,
                                       const WDFAC&           wdfac,
                                       const ScheduleGrid&    grid,
                                       const KeywordLocation& location,
                                       const ParseContext&    parseContext,
                                       ErrorGuard&            errors,
                                       std::vector<int>&      requested_open_complnums,
                                       std::vector<int>&      requested_shut_complnums)
    {
        // We're processing a local grid's connection data (COMPDATL or
        // COMPDATM keyword).  Convey this information to the keyword
        // handler.
        const auto lgr_tag = std::make_optional
            (record.getItem<ParserKeywords::COMPDATX::LGR>().getTrimmedString(0));

        this->loadCOMPDATX(record, wname, wdfac, grid, location,
                           lgr_tag, parseContext, errors,
                           requested_open_complnums, requested_shut_complnums);
    }

    void
    WellConnections::loadCOMPTRAJ(const DeckRecord&      record,
                                  const std::string&     wname,
                                  const ScheduleGrid&    grid,
                                  const KeywordLocation& location,
                                  WellTrajInfo&          wellTraj)
    {
        using Kw = ParserKeywords::COMPTRAJ;

        if (grid.get_grid() == nullptr) {
            throw OpmInputError {
                fmt::format("Well {}: COMPTRAJ cannot be processed without grid geometry. "
                            "This can occur during schedule re-evaluation after an ACTIONX triggers.",
                            wname),
                location
            };
        }

        const auto branch = record.getItem<Kw::BRANCH_NUMBER>().get<int>(0);

        if (branch <= 0) {
            throw OpmInputError {
                fmt::format("Branch number {} for well {} must be a positive "
                            "integer. Branch 1 is the main branch.", branch, wname),
                location
            };
        }

        if (! this->trajectories.contains(branch)) {
            throw OpmInputError {
                fmt::format("Well {} has no WELTRAJ trajectory for branch {}. "
                            "Every branch referenced by COMPTRAJ must first be "
                            "defined by WELTRAJ.", wname, branch),
                location
            };
        }

        const auto& perf_top = record.getItem<Kw::PERF_TOP>();
        const auto& perf_bot = record.getItem<Kw::PERF_BOT>();
        const auto interval = Connection::PerforationInterval {
            .branch = branch,
            .top = perf_top.getSIDouble(0),
            .bottom = perf_bot.getSIDouble(0),
        };
        const auto& trajectory = this->trajectories.at(branch);
        const auto& mds = trajectory.measuredDepths;

        // Report the interval in the deck's units.  getSIDouble() converts
        // the items' values to SI in place, so get<double>() cannot be used.
        const auto& length = perf_top.getActiveDimensions().front();
        const auto deck_top = length.convertSiToRaw(interval.top);
        const auto deck_bottom = length.convertSiToRaw(interval.bottom);

        if (! ((mds.front() <= interval.top) && (interval.top <= interval.bottom) &&
               (interval.bottom <= mds.back())))
        {
            throw OpmInputError {
                fmt::format("The perforation interval from {:g} to {:g} of branch {} of well {} "
                            "is not contained in the branch's trajectory, which covers measured "
                            "depths {:g} to {:g}.",
                            deck_top, deck_bottom,
                            branch, wname, length.convertSiToRaw(mds.front()),
                            length.convertSiToRaw(mds.back())),
                location
            };
        }

        // When WELSPECS defaults the well head's I/J location, it is that
        // of the first active cell entered by the main branch's trajectory,
        // irrespective of the perforation intervals and record order.
        if (((this->headI < 0) || (this->headJ < 0)) && this->trajectories.contains(1)) {
            const auto& mainBranch = this->trajectories.at(1);
            const auto head = firstActiveCell(mainBranch.coordinates,
                                              mainBranch.measuredDepths, grid);

            if (head.has_value()) {
                if (this->headI < 0) { this->headI = (*head)[0]; }
                if (this->headJ < 0) { this->headJ = (*head)[1]; }
            }
        }

        const auto& CFItem = record.getItem<Kw::CONNECTION_TRANSMISSIBILITY_FACTOR>();
        const auto& diameterItem = record.getItem<Kw::DIAMETER>();
        const auto& KhItem = record.getItem<Kw::Kh>();
        const auto skin_factor = record.getItem<Kw::SKIN>().getSIDouble(0);
        const auto d_factor = record.getItem<Kw::D_FACTOR>().getSIDouble(0);
        const auto& satTableIdItem = record.getItem<Kw::SAT_TABLE>();
        const auto state = Connection::StateFromString(record.getItem<Kw::STATE>().getTrimmedString(0));

        int satTableId = -1;
        bool defaultSatTable = true;
        if (satTableIdItem.hasValue(0) && (satTableIdItem.get<int>(0) > 0)) {
            satTableId = satTableIdItem.get<int>(0);
            defaultSatTable = false;
        }

        double rw{};
        if (diameterItem.hasValue(0)) {
            rw = diameterItem.getSIDouble(0) / 2;
        }
        else {
            // The Eclipse100 manual does not specify a default value for the wellbore
            // diameter, but the Opm codebase has traditionally implemented a default
            // value of one foot. The same default value is used by Eclipse300.
            rw = 0.5*unit::feet;
        }

        auto deck_CF = -1.0;
        if (CFItem.hasValue(0) && (CFItem.getSIDouble(0) > 0.0)) {
            deck_CF = CFItem.getSIDouble(0);
        }

        auto deck_Kh = -1.0;
        if (KhItem.hasValue(0) && (KhItem.getSIDouble(0) > 0.0)) {
            deck_Kh = KhItem.getSIDouble(0);
        }

        // Unless both are given in the record, CF and Kh are calculated
        // from the cell properties.
        const auto ctf_kind = ((deck_CF < 0.0) && (deck_Kh < 0.0))
            ? Connection::CTFKind::Defaulted
            : Connection::CTFKind::DeckValue;

        if ((ctf_kind == Connection::CTFKind::DeckValue) &&
            ! ((deck_CF > 0.0) && (deck_Kh > 0.0)))
        {
            throw OpmInputError {
                fmt::format("CF and Kh items for well {} must both be specified "
                            "or both defaulted/negative", wname),
                location
            };
        }

        // A record repeating the perforation interval of an earlier one
        // replaces all of that interval's contributions, including those to
        // cells that it no longer perforates.
        assert(std::ranges::all_of(this->m_connections,
                                   [](const Connection& connection) {
                                       return connection.fromTrajectory();
                                   }));
        for (auto& connection : this->m_connections) {
            connection.removeIntervalContribution(interval);
        }

        // The grid that the trajectory is intersected with.
        const auto& trajectory_grid = grid.get_trajectory_grid();

        // Calulate the x,y,z coordinates of the begin and end of a perforation
        const auto [points, path_mds] =
            trajectoryPointsForInterval(trajectory.coordinates, mds,
                                        wname, branch, location,
                                        interval.top, interval.bottom);

        // This gives the intersected grid cells, the measured depths at
        // which the trajectory enters and leaves them, and the lengths of
        // the trajectory in them.
        const auto intersections = trajectory_grid.crossings(points, path_mds);
        wellTraj.trajectoryConnections.clear();

        // The trajectory may enter the same cell more than once.  Collect
        // the pieces of the trajectory in each cell, with the cells in the
        // order in which the trajectory first enters them.
        auto cell_pieces = std::vector<std::vector<std::size_t>>{};
        {
            auto cell_slot = std::map<std::array<int, 3>, std::size_t>{};

            for (std::size_t is = 0; is < intersections.size(); ++is) {
                const auto [slot, is_new] =
                    cell_slot.try_emplace(intersections[is].ijk,
                                          cell_pieces.size());

                if (is_new) {
                    cell_pieces.emplace_back();
                }

                cell_pieces[slot->second].push_back(is);
            }
        }

        // Number new connections past the existing ones.  Counting the
        // existing connections does not do, as re-specifying an interval
        // may have removed some of them.
        auto next_complnum = 1;
        auto next_sort_value = std::size_t{0};
        for (const auto& connection : this->m_connections) {
            next_complnum = std::max(next_complnum, connection.complnum() + 1);
            next_sort_value = std::max(next_sort_value, connection.sort_value() + 1);
        }

        for (std::size_t ic = 0; ic < cell_pieces.size(); ++ic) {
            const auto& pieces = cell_pieces[ic];
            const auto& ijk = intersections[pieces.front()].ijk;

            const auto& cell = grid.get_cell(ijk[0], ijk[1], ijk[2]);

            if (!cell.is_active()) {
                const auto msg = fmt::format(R"(Problem with COMPTRAJ keyword
In {} line {}
The cell ({},{},{}) in well {} is not active and the connection will be ignored)",
                                             location.filename,
                                             location.lineno,
                                             ijk[0] + 1,
                                             ijk[1] + 1,
                                             ijk[2] + 1, wname);
                OpmLog::warning(msg);

                continue;
            }

            const auto& props = cell.props;

            auto ctf_props = Connection::CTFProperties{};
            ctf_props.rw = rw;
            ctf_props.skin_factor = skin_factor;
            ctf_props.d_factor = d_factor;
            ctf_props.r0 = -1.0;
            ctf_props.re = -1.0;

            if (defaultSatTable) {
                satTableId = props->satnum;
            }

            const auto cell_perm = std::array {
                props->permx, props->permy, props->permz
            };

            if (!std::ranges::all_of(cell.dimensions, [](const double d)
                                    { return std::isfinite(d) && (d != 0.0); }))
            {
                OpmLog::warning(fmt::format(
                    "COMPTRAJ in {} line {}: cell ({},{},{}) of well {} has "
                    "non-finite or zero dimensions. The connection will be ignored",
                    location.filename, location.lineno,
                    ijk[0] + 1, ijk[1] + 1, ijk[2] + 1, wname));
                continue;
            }

            auto direction = trajectoryDirection(
                intersections[pieces.front()].lengthInCell, cell.dimensions);
            auto strongest_crossing_cf = -1.0;

            if (ctf_kind == Connection::CTFKind::DeckValue) {
                // The values given in the record apply once to each cell,
                // however often the trajectory enters it.
                ctf_props.CF = deck_CF;
                ctf_props.Kh = deck_Kh;
                strongest_crossing_cf = deck_CF;
            }
            else {
                // We must calculate CF and Kh from the items in the
                // COMPTRAJ record and cell properties.  Every piece of the
                // trajectory in the cell contributes.
                for (const auto is : pieces) {
                    const auto& connection_vector =
                        intersections[is].lengthInCell;

                    const auto perm_thickness =
                        permThickness(connection_vector, cell_perm, props->ntg);

                    const auto connection_factor =
                        connectionFactor(cell_perm, cell.dimensions, props->ntg,
                                         perm_thickness, rw, skin_factor);

                    ctf_props.connection_length +=
                        std::sqrt(connection_vector[0] * connection_vector[0] +
                                  connection_vector[1] * connection_vector[1] +
                                  connection_vector[2] * connection_vector[2]);

                    const auto crossing_cf = std::hypot(connection_factor[0],
                                                        connection_factor[1],
                                                        connection_factor[2]);
                    ctf_props.CF += crossing_cf;
                    if (crossing_cf > strongest_crossing_cf) {
                        strongest_crossing_cf = crossing_cf;
                        direction = trajectoryDirection(connection_vector, cell.dimensions);
                    }

                    ctf_props.Kh += std::hypot(perm_thickness[0],
                                               perm_thickness[1],
                                               perm_thickness[2]);
                }
            }

            if (! (std::isfinite(ctf_props.CF) && std::isfinite(ctf_props.Kh) &&
                   (ctf_props.CF > 0.0) && (ctf_props.Kh >= 0.0)))
            {
                // No permeability across the trajectory, or degenerate cell
                // geometry.  A single non-finite contribution would poison
                // the combined CTF of every interval reaching this cell, so
                // leave it out entirely.
                OpmLog::warning(fmt::format(R"(Problem with COMPTRAJ keyword
In {} line {}
The interval from {:g} to {:g} of branch {} of well {} yields a zero or non-representable connection transmissibility factor ({:g}) or Kh ({:g}) in cell ({},{},{}). This interval does not connect the cell)",
                                            location.filename, location.lineno,
                                            deck_top, deck_bottom,
                                            branch, wname,
                                            CFItem.getActiveDimensions().front()
                                                .convertSiToRaw(ctf_props.CF),
                                            KhItem.getActiveDimensions().front()
                                                .convertSiToRaw(ctf_props.Kh),
                                            ijk[0] + 1, ijk[1] + 1, ijk[2] + 1));

                continue;
            }

            // Todo: check what needs to be done for polymerMW module, see
            // loadCOMPDAT used by the PolymerMW module

            {
                const auto K = permComponents(direction, cell_perm);
                ctf_props.Ke = std::sqrt(K[0] * K[1]);
            }

            for (const auto is : pieces) {
                const auto& piece = intersections[is];
                const double center_md = 0.5 * (piece.startMD + piece.endMD);

                wellTraj.trajectoryConnections.push_back({
                    .branch = branch,
                    .startMD = piece.startMD,
                    .endMD = piece.endMD,
                    .centerTVD = linearInterpolation(trajectory.measuredDepths,
                                                    trajectory.coordinates[2],
                                                    center_md),
                    .ijk = { ijk[0], ijk[1], ijk[2] },
                });
            }

            const auto contribution = Connection::IntervalContribution {
                .interval = interval,
                .kind = ctf_kind,
                .ctf = ctf_props,
                .direction = direction,
                .strongest_crossing_cf = strongest_crossing_cf,
            };

            const auto prev =
                std::ranges::find_if(this->m_connections,
                                     [&ijk](const Connection& c)
                                     { return c.sameCoordinate(ijk[0], ijk[1], ijk[2]); });

            if (prev == this->m_connections.end()) {
                this->addConnection(ijk[0], ijk[1], ijk[2],
                                    cell.global_index, next_complnum++, state,
                                    cell.depth, ctf_props, satTableId,
                                    direction, ctf_kind,
                                    next_sort_value++, 0,
                                    defaultSatTable);

                this->m_connections.back().addIntervalContribution(contribution);
            }
            else {
                const auto compl_num = prev->complnum();
                const auto css_ind = prev->sort_value();
                const auto conSegNo = prev->segment();
                const auto center_depth = prev->depth();
                const auto perf_range = prev->perf_range();
                const auto thermal_length = prev->thermalLength();

                // The connection is rebuilt so that this record's state and
                // saturation table win.  The contributions of the other
                // intervals perforating the cell are kept.  This record's
                // interval was removed from them above.
                const auto others = prev->intervalContributions();
                const auto shared = ! others.empty();

                // Positive D-factors are well-level and negative D-factors
                // are connection-level values, which cannot be combined.
                const auto opposite_d_factor =
                    std::ranges::any_of(others, [d_factor](const auto& other)
                                        { return other.ctf.d_factor * d_factor < 0.0; });
                if (opposite_d_factor) {
                    throw OpmInputError {
                        fmt::format("Cell ({},{},{}) of well {} is perforated by several "
                                    "COMPTRAJ intervals with D-factors of opposite sign. "
                                    "A positive D-factor is a well-level value and a "
                                    "negative D-factor a connection-level value; they "
                                    "cannot be combined in one connection.",
                                    ijk[0] + 1, ijk[1] + 1, ijk[2] + 1, wname),
                        location
                    };
                }

                // There is only one state and saturation table per
                // connection, so this record changes those of the other
                // intervals perforating the cell too.
                if (shared && (state != prev->state())) {
                    OpmLog::warning(fmt::format(R"(Problem with COMPTRAJ keyword
In {} line {}
Cell ({},{},{}) of well {} is perforated by several COMPTRAJ intervals. The interval from {:g} to {:g} of branch {} changes the state of the cell from {} to {}, for all of them)",
                                                location.filename, location.lineno,
                                                ijk[0] + 1, ijk[1] + 1, ijk[2] + 1, wname,
                                                deck_top, deck_bottom,
                                                branch,
                                                Connection::State2String(prev->state()),
                                                Connection::State2String(state)));
                }

                if (shared && (satTableId != prev->satTableId())) {
                    OpmLog::warning(fmt::format(R"(Problem with COMPTRAJ keyword
In {} line {}
Cell ({},{},{}) of well {} is perforated by several COMPTRAJ intervals. The interval from {:g} to {:g} of branch {} changes the saturation table of the cell from {} to {}, for all of them)",
                                                location.filename, location.lineno,
                                                ijk[0] + 1, ijk[1] + 1, ijk[2] + 1, wname,
                                                deck_top, deck_bottom,
                                                branch, prev->satTableId(), satTableId));
                }

                *prev = Connection {
                    ijk[0], ijk[1], ijk[2],
                    cell.global_index, compl_num,
                    state, direction, ctf_kind, satTableId,
                    cell.depth, ctf_props,
                    css_ind, defaultSatTable
                };

                // An attached connection keeps the depth of its attachment,
                // unless this record's crossing replaces it.
                prev->updateSegment(conSegNo, center_depth, thermal_length,
                                    css_ind, perf_range);

                for (const auto& other : others) {
                    prev->addIntervalContribution(other);
                }
                prev->addIntervalContribution(contribution);
            }
        }

        // Cell grouping above is only for transmissibility calculations.
        // Keep one COMPSEGS row for every trajectory crossing, in MD order.
        std::ranges::stable_sort(wellTraj.trajectoryConnections, {},
                                 [](const Compsegs::TrajectoryConnection& connection)
                                 { return std::tie(connection.startMD, connection.endMD); });

        // The old interval's contributions were removed before adding its
        // replacements. Warn about and remove connections that now have no
        // contributions from any interval; keep those still perforated.
        for (const auto& connection : this->m_connections) {
            if (!connection.intervalContributions().empty()) {
                continue;
            }

            OpmLog::warning(fmt::format(R"(Problem with COMPTRAJ keyword
In {} line {}
The interval from {:g} to {:g} of branch {} of well {} no longer perforates cell ({},{},{}), which no other COMPTRAJ interval perforates. The connection is removed)",
                                        location.filename, location.lineno,
                                        deck_top, deck_bottom,
                                        branch, wname,
                                        connection.getI() + 1, connection.getJ() + 1,
                                        connection.getK() + 1));
        }

        std::erase_if(this->m_connections,
                      [](const Connection& c) { return c.intervalContributions().empty(); });
    }

    void WellConnections::loadWELTRAJ(const DeckRecord& record,
                                      [[maybe_unused]] const std::string&     wname,
                                      [[maybe_unused]] const ScheduleGrid&    grid,
                                      [[maybe_unused]] const KeywordLocation& location)
    {
        using Kw = ParserKeywords::WELTRAJ;

        const auto branch = record.getItem<Kw::BRANCH_NUMBER>().get<int>(0);

        if (branch <= 0) {
            throw OpmInputError {
                fmt::format("Branch number {} for well {} must be a positive "
                            "integer. Branch 1 is the main branch.", branch, wname),
                location
            };
        }

        const auto* ecl_grid = grid.get_grid();
        if (ecl_grid == nullptr) {
            throw OpmInputError {
                fmt::format("Well {}: WELTRAJ cannot be processed without grid geometry. "
                            "This can occur during schedule re-evaluation after an ACTIONX triggers.",
                            wname),
                location
            };
        }

        double x = record.getItem<Kw::X>().getSIDouble(0);
        double y = record.getItem<Kw::Y>().getSIDouble(0);

        if (const auto& mapaxes = ecl_grid->getMapAxes();
            mapaxes.has_value())
        {
            mapaxes->inv_transform(x, y);
        }

        auto& trajectory = this->trajectories[branch];
        trajectory.coordinates[0].push_back(x);
        trajectory.coordinates[1].push_back(y);
        trajectory.coordinates[2].push_back(record.getItem<Kw::TVD>().getSIDouble(0));
        trajectory.measuredDepths.push_back(record.getItem<Kw::MD>().getSIDouble(0));
    }

    void WellConnections::applyDFactorCorrelation(const ScheduleGrid& grid,
                                                  const WDFAC&        wdfac)
    {
        for (auto& conn : this->m_connections) {
            const auto& complCell = grid.get_cell(conn.getI(), conn.getJ(), conn.getK());
            if (! complCell.is_active()) {
                continue;
            }

            conn.setStaticDFacCorrCoeff
                (staticForchheimerCoefficient(conn.ctfProperties(),
                                              complCell.props->poro, wdfac));
        }
    }

    std::size_t WellConnections::size() const
    {
        return m_connections.size();
    }

    std::size_t WellConnections::num_open() const
    {
        return std::ranges::count_if(this->m_connections,
                                     [] (const Connection& c)
                                     { return c.state() == Connection::State::OPEN; });
    }

    bool WellConnections::empty() const
    {
        return this->size() == std::size_t{0};
    }

    const Connection& WellConnections::get(std::size_t index) const
    {
        return (*this)[index];
    }

    const Connection& WellConnections::operator[](std::size_t index) const
    {
        return this->m_connections.at(index);
    }

    const Connection& WellConnections::lowest() const
    {
        if (this->m_connections.empty()) {
            throw std::logic_error("Tried to get lowest connection from empty set");
        }

        const auto max_iter =
            std::ranges::max_element(this->m_connections,
                                     [](const Connection& c1, const Connection& c2)
                                     { return c1.depth() < c2.depth(); });

        return *max_iter;
    }

    bool WellConnections::hasGlobalIndex(std::size_t global_index) const
    {
        return std::ranges::any_of(*this,
                                   [global_index](const Connection& conn)
                                   { return conn.global_index() == global_index; });
    }

    const Connection&
    WellConnections::getFromIJK(const int i, const int j, const int k) const
    {
        for (std::size_t ic = 0; ic < size(); ++ic) {
            if (get(ic).sameCoordinate(i, j, k)) {
                return get(ic);
            }
        }

        throw std::runtime_error(" the connection is not found! \n ");
    }

    const Connection& WellConnections::getFromGlobalIndex(std::size_t global_index) const
    {
        auto conn_iter =
            std::ranges::find_if(*this,
                                 [global_index] (const Connection& conn)
                                 { return conn.global_index() == global_index; });

        if (conn_iter == this->end()) {
            throw std::logic_error(fmt::format("No connection with global index {}", global_index));
        }

        return *conn_iter;
    }

    Connection& WellConnections::getFromIJK(const int i, const int j, const int k)
    {
        for (std::size_t ic = 0; ic < size(); ++ic) {
            if (get(ic).sameCoordinate(i, j, k)) {
                return this->m_connections[ic];
            }
        }

        throw std::runtime_error(" the connection is not found! \n ");
    }

    Connection* WellConnections::maybeGetFromGlobalIndex(const std::size_t global_index)
    {
        auto conn_iter =
            std::ranges::find_if(*this,
                                 [global_index] (const Connection& conn)
                                 { return conn.global_index() == global_index; });

        if (conn_iter == this->end()) {
            return nullptr;
        }

        return &*conn_iter;
    }

    bool WellConnections::allConnectionsShut() const
    {
        if (this->empty()) {
            return false;
        }

        return std::ranges::all_of(this->m_connections,
                                   [](const Connection& c)
                                   { return c.state() == Connection::State::SHUT; });
    }

    void WellConnections::order()
    {
        if (m_connections.empty()) {
            return;
        }

        if (this->m_connections[0].attachedToSegment()) {
            this->orderMSW();
        }
        else if (this->m_ordering == Connection::Order::TRACK) {
            this->orderTRACK();
        }
        else if (this->m_ordering == Connection::Order::DEPTH) {
            this->orderDEPTH();
        }
    }

    void WellConnections::orderMSW()
    {
        std::ranges::sort(this->m_connections,
                          [](const Opm::Connection& conn1, const Opm::Connection& conn2)
                          { return conn1.sort_value() < conn2.sort_value(); });
    }

    void WellConnections::orderTRACK()
    {
        if (this->m_connections.size() < 2) {
            return;
        }

        const auto tsp = TrackOrderingTSP { this->headI, this->headJ };
        const auto indices = tsp.order(this->m_connections);

        auto reordered = std::vector<Connection>{};
        reordered.reserve(this->m_connections.size());
        for (const auto idx : indices) {
            reordered.push_back(std::move(this->m_connections[idx]));
        }

        this->m_connections.swap(reordered);
    }

    void WellConnections::orderDEPTH()
    {
        std::ranges::sort(this->m_connections,
                          [](const Opm::Connection& conn1, const Opm::Connection& conn2)
                          { return conn1.depth() < conn2.depth(); });
    }

    bool WellConnections::operator==(const WellConnections& rhs) const
    {
        return this->sameMetaData(rhs)
            && std::ranges::equal(*this, rhs);
    }

    bool WellConnections::operator!=(const WellConnections& rhs) const
    {
        return ! (*this == rhs);
    }

    bool WellConnections::isSameExceptForOrdering(const WellConnections& rhs) const
    {
        return this->sameMetaData(rhs)
            && std::ranges::is_permutation(this->m_connections, rhs.m_connections);
    }

    double WellConnections::segment_perf_length(int segment) const
    {
        double perf_length = 0;
        for (const auto& conn : this->m_connections) {
            if (conn.segment() == segment) {
                const auto& [start_seg, end_seg] = *conn.perf_range();
                perf_length += end_seg - start_seg;
            }
        }

        return perf_length;
    }

    int WellConnections::getHeadI() const
    {
        return this->headI;
    }

    int WellConnections::getHeadJ() const
    {
        return this->headJ;
    }

    const WellConnections::Trajectories& WellConnections::getTrajectories() const
    {
        return this->trajectories;
    }

    std::optional<int>
    getCompletionNumberFromGlobalConnectionIndex(const WellConnections& connections,
                                                 const std::size_t      global_index)
    {
        const auto connPos =
            std::ranges::find_if(connections,
                                 [global_index](const Connection& conn)
                                 { return conn.global_index() == global_index; });

        if (connPos == connections.end()) {
            // No connection exists with the requisite 'global_index'
            return {};
        }

        return { connPos->complnum() };
    }

namespace {

    // One refined column of a box in one direction: its local index and the
    // fraction of the parent cell it covers.
    struct RefinedCol { int local; double fracLo; double fracHi; };

    std::vector<RefinedCol> columnsOfParent(const Carfin& box, const std::size_t dim,
                                            const int parentOffset)
    {
        const auto cols = box.refinedColumns(dim);
        std::vector<RefinedCol> out;
        if (! cols.count.empty()) {
            const int first = cols.firstColumn[parentOffset];
            for (int c = 0; c < cols.count[parentOffset]; ++c) {
                out.push_back({ first + c, cols.fracLo[first + c], cols.fracHi[first + c] });
            }
            return out;
        }
        const int lo = (dim == 0) ? box.I1() : (dim == 1) ? box.J1() : box.K1();
        const int hi = (dim == 0) ? box.I2() : (dim == 1) ? box.J2() : box.K2();
        const int n  = (dim == 0) ? box.NX() : (dim == 1) ? box.NY() : box.NZ();
        const int f  = n / (hi - lo + 1);
        for (int c = 0; c < f; ++c) {
            out.push_back({ parentOffset * f + c, double(c) / f, double(c + 1) / f });
        }
        return out;
    }

    struct Placed {
        std::string lgr;
        std::array<int,3> ijk{};
        double fracAlong{1.0};      // share of the parent's length along the connection
        double fracLateral{1.0};    // product of the lateral shares
        std::array<int,3> dims{};   // the LGR's dimensions, for a local Cartesian index
    };

    // Place a cell given in `box`'s parent coordinates into `box` and, where a
    // nested box covers the result, into that one: the centre column laterally,
    // every column along `axis`.
    void placeInBox(const LgrCollection& lgrs, const Carfin& box,
                    const std::array<int,3>& parentCell, const int axis,
                    double fracAlong, double fracLateral, std::vector<Placed>& out)
    {
        const std::array<int,3> lo{ box.I1(), box.J1(), box.K1() };
        const std::array<int,3> dims{ box.NX(), box.NY(), box.NZ() };
        std::array<std::vector<RefinedCol>,3> cols;
        for (std::size_t d = 0; d < 3; ++d) {
            cols[d] = columnsOfParent(box, d, parentCell[d] - lo[d]);
        }
        // Lateral directions: the centre column (the upper-middle one for an
        // even count, which is the child on the +side of the well's face).
        std::array<int,3> fixedIdx{};
        double lateral = fracLateral;
        for (int d = 0; d < 3; ++d) {
            if (d == axis) continue;
            const auto& c = cols[d][cols[d].size() / 2];
            fixedIdx[d] = c.local;
            lateral *= (c.fracHi - c.fracLo);
        }
        for (const auto& c : cols[axis]) {
            std::array<int,3> ijk = fixedIdx;
            ijk[axis] = c.local;
            const double along = fracAlong * (c.fracHi - c.fracLo);
            bool nested = false;
            for (std::size_t i = 0; i < lgrs.size(); ++i) {
                const auto& child = lgrs.getLgr(i);
                if (child.PARENT_NAME() != box.NAME()) continue;
                if (ijk[0] >= child.I1() && ijk[0] <= child.I2() &&
                    ijk[1] >= child.J1() && ijk[1] <= child.J2() &&
                    ijk[2] >= child.K1() && ijk[2] <= child.K2()) {
                    placeInBox(lgrs, child, ijk, axis, along, lateral, out);
                    nested = true;
                    break;
                }
            }
            if (! nested) {
                out.push_back({ box.NAME(), ijk, along, lateral, dims });
            }
        }
    }

} // anonymous namespace

    bool WellConnections::refineIntoLgrs(const LgrCollection& lgrs,
                                         const std::function<int(const std::string&)>& gridNumberOf,
                                         std::set<std::string>& lgrNames)
    {
        if (lgrs.size() == 0 || this->m_connections.empty()) {
            return false;
        }
        std::vector<Connection> refined;
        bool changed = false;
        for (const auto& conn : this->m_connections) {
            const Carfin* top = nullptr;
            if (conn.get_lgr_level() == 0) {
                for (std::size_t i = 0; i < lgrs.size(); ++i) {
                    const auto& box = lgrs.getLgr(i);
                    if (box.PARENT_NAME() != "GLOBAL") continue;
                    if (conn.getI() >= box.I1() && conn.getI() <= box.I2() &&
                        conn.getJ() >= box.J1() && conn.getJ() <= box.J2() &&
                        conn.getK() >= box.K1() && conn.getK() <= box.K2()) {
                        top = &box;
                        break;
                    }
                }
            }
            if (top == nullptr) {
                refined.push_back(conn);
                continue;
            }
            const int axis = (conn.dir() == Connection::Direction::X) ? 0
                : (conn.dir() == Connection::Direction::Y) ? 1 : 2;
            std::vector<Placed> placed;
            placeInBox(lgrs, *top, { conn.getI(), conn.getJ(), conn.getK() }, axis, 1.0, 1.0, placed);
            for (const auto& pl : placed) {
                auto props = conn.ctfProperties();
                const double r0Old = props.r0;
                props.Kh *= pl.fracAlong;
                props.connection_length *= pl.fracAlong;
                props.r0 *= std::sqrt(pl.fracLateral);
                props.re *= std::sqrt(pl.fracLateral);
                if (conn.kind() == Connection::CTFKind::DeckValue) {
                    // The deck's number is honoured in total: split by length.
                    props.CF *= pl.fracAlong;
                }
                else {
                    // Peaceman: CF ~ Kh / (ln(r0/rw) + S), with r0 following
                    // the child's lateral size.
                    const double denomOld = (props.peaceman_denom > 0.0)
                        ? props.peaceman_denom
                        : ((r0Old > props.rw && props.rw > 0.0) ? std::log(r0Old / props.rw) + props.skin_factor : 0.0);
                    const double denomNew = (props.r0 > props.rw && props.rw > 0.0)
                        ? std::log(props.r0 / props.rw) + props.skin_factor : 0.0;
                    props.CF *= pl.fracAlong;
                    if (denomOld > 0.0 && denomNew > 0.0) {
                        props.CF *= denomOld / denomNew;
                        props.peaceman_denom = denomNew;
                    }
                }
                const std::size_t localCart = static_cast<std::size_t>(pl.ijk[0])
                    + static_cast<std::size_t>(pl.ijk[1]) * pl.dims[0]
                    + static_cast<std::size_t>(pl.ijk[2]) * pl.dims[0] * pl.dims[1];
                refined.emplace_back(pl.ijk[0], pl.ijk[1], pl.ijk[2], localCart,
                                     static_cast<int>(refined.size()) + 1,
                                     conn.state(), conn.dir(), conn.kind(),
                                     conn.satTableId(), conn.depth(), props,
                                     conn.sort_value(), conn.getDefaultSatTabId(),
                                     gridNumberOf(pl.lgr));
                lgrNames.insert(pl.lgr);
                changed = true;
            }
        }
        if (changed) {
            this->m_connections = std::move(refined);
        }
        return changed;
    }

    bool WellConnections::sameMetaData(const WellConnections& rhs) const
    {
        return (this->m_ordering == rhs.m_ordering)
            && (this->headI == rhs.headI)
            && (this->headJ == rhs.headJ)
            && (this->trajectories == rhs.trajectories)
            ;
    }
}
