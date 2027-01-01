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

#include <opm/input/eclipse/Schedule/Well/Connection.hpp>

#include <opm/io/eclipse/rst/connection.hpp>

#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>

#include <opm/input/eclipse/Schedule/ScheduleGrid.hpp>
#include <opm/input/eclipse/Schedule/Well/ConnectionEconLimits.hpp>
#include <opm/input/eclipse/Schedule/Well/FilterCake.hpp>

#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <exception>
#include <memory>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
    Opm::Connection::CTFProperties
    collectCTFProps(const Opm::RestartIO::RstConnection& rst_conn)
    {
        auto props = Opm::Connection::CTFProperties{};

        props.CF = rst_conn.cf;
        props.Kh = rst_conn.kh;
        props.Ke = 0.0;
        props.rw = rst_conn.diameter / 2;
        props.r0 = rst_conn.r0;
        props.re = 0.0;
        props.connection_length = rst_conn.length;
        props.skin_factor = rst_conn.skin_factor;
        props.d_factor = 0.0;
        props.static_dfac_corr_coeff = rst_conn.static_dfac_corr_coeff;
        props.peaceman_denom = rst_conn.denom;

        return props;
    }
}

namespace Opm
{

    Connection::CTFProperties
    Connection::CTFProperties::serializationTestObject()
    {
        auto props = Opm::Connection::CTFProperties{};

        props.CF = 1.0;
        props.Kh = 2.0;
        props.Ke = 3.0;
        props.rw = 4.0;
        props.r0 = 5.0;
        props.re = 6.0;
        props.connection_length = 7.0;
        props.skin_factor = 8.0;
        props.d_factor = 9.0;
        props.static_dfac_corr_coeff = 10.0;
        props.peaceman_denom = 11.0;

        return props;
    }

    bool Connection::CTFProperties::operator==(const CTFProperties& that) const
    {
        return (this->CF == that.CF)
            && (this->Kh == that.Kh)
            && (this->Ke == that.Ke)
            && (this->rw == that.rw)
            && (this->r0 == that.r0)
            && (this->re == that.re)
            && (this->connection_length == that.connection_length)
            && (this->skin_factor == that.skin_factor)
            && (this->d_factor == that.d_factor)
            && (this->static_dfac_corr_coeff == that.static_dfac_corr_coeff)
            && (this->peaceman_denom == that.peaceman_denom)
            ;
    }

    // =========================================================================

    Connection::Connection(const int i, const int j, const int k,
                           const std::size_t    global_index,
                           const int            complnum,
                           const State          stateArg,
                           const Direction      directionArg,
                           const CTFKind        ctf_kind,
                           const int            satTableId,
                           const double         depth,
                           const CTFProperties& ctf_props,
                           const std::size_t    sort_value,
                           const bool           defaultSatTabId,
                           int                  lgr_grid_)
        : direction        (directionArg)
        , center_depth     (depth)
        , open_state       (stateArg)
        , sat_tableId      (satTableId)
        , m_complnum       (complnum)
        , ctf_properties_  { ctf_props }
        , ijk              { i, j, k }
        , lgr_grid         { lgr_grid_ }
        , m_ctfkind        (ctf_kind)
        , m_global_index   (global_index)
        , m_sort_value     (sort_value)
        , m_defaultSatTabId(defaultSatTabId)
    {}

    Connection::Connection(const RestartIO::RstConnection& rst_connection,
                           const ScheduleGrid&             grid,
                           const FieldPropsManager&        fp)
        : direction        (rst_connection.dir)
        , center_depth     (rst_connection.depth)
        , open_state       (rst_connection.state)
        , sat_tableId      (rst_connection.drain_sat_table)
        , m_complnum       (rst_connection.completion)
        , ctf_properties_  (collectCTFProps(rst_connection))
        , ijk              (rst_connection.ijk)
        , lgr_grid         (rst_connection.lgr_grid)
        , m_ctfkind        (rst_connection.cf_kind)
        , m_global_index   (grid.get_cell(this->ijk[0], this->ijk[1], this->ijk[2]).global_index)
        , m_sort_value     (rst_connection.rst_index)
          // The restart file holds zero for a connection which uses the
          // saturation function table of its cell.
        , m_defaultSatTabId(rst_connection.drain_sat_table <= 0)
        , segment_number   (rst_connection.segment)
    {
        if (this->m_defaultSatTabId) {
            const auto active_index = grid
                .get_cell(this->ijk[0], this->ijk[1], this->ijk[2])
                .active_index();

            this->sat_tableId = fp.get_int("SATNUM")[active_index];
        }

        if (this->segment_number > 0) {
            this->m_perf_range = std::make_pair(rst_connection.segdist_start,
                                                rst_connection.segdist_end);
        }

        // m_thermal_length (COMPSEGS item 10) keeps its default: RstConnection
        // does not carry it, so a thermal MSW run restarted here begins with a
        // zero thermal length.  TODO: persist and restore it.

        // TODO: recompute re from the grid
    }

    Connection Connection::serializationTestObject()
    {
        Connection result;

        result.direction = Direction::Y;
        result.center_depth = 1.0;
        result.open_state = State::OPEN;
        result.sat_tableId = 2;
        result.m_complnum = 3;

        result.ctf_properties_ = CTFProperties::serializationTestObject();

        result.ijk = {9, 10, 11};
        result.lgr_grid ={1};

        result.m_ctfkind = CTFKind::Defaulted;
        result.m_global_index = 12;
        result.m_perf_range = std::make_pair(14,15);
        result.m_injmult = InjMult::serializationTestObject();
        result.m_sort_value = 14;
        result.m_defaultSatTabId = true;
        result.segment_number = 16;
        result.m_thermal_length = 17.0;
        result.m_wpimult = 0.123;
        result.m_subject_to_welpi = true;
        result.m_filter_cake = FilterCake::serializationTestObject();
        result.m_econ_limits = std::make_unique<ConnectionEconLimits>(
            ConnectionEconLimits::serializationTestObject());

        const auto contribution = IntervalContribution {
            .interval = { .branch = 2, .top = 12.0, .bottom = 13.0 },
            .kind = CTFKind::Defaulted,
            .ctf = CTFProperties::serializationTestObject(),
            .direction = Direction::X,
            .strongest_crossing_cf = 0.456,
        };

        result.m_interval_contributions = { contribution, contribution };
        result.m_interval_contributions.back().interval.branch = 3;

        return result;
    }

    bool Connection::sameCoordinate(const int i, const int j, const int k) const
    {
        return this->ijk == std::array { i, j, k };
    }

    int Connection::getI() const
    {
        return ijk[0];
    }

    int Connection::getJ() const
    {
        return ijk[1];
    }

    int Connection::getK() const
    {
        return ijk[2];
    }

    std::size_t Connection::global_index() const
    {
        return this->m_global_index;
    }

    bool Connection::attachedToSegment() const
    {
        return this->segment_number > 0;
    }

    std::size_t Connection::sort_value() const
    {
        return m_sort_value;
    }

    bool Connection::getDefaultSatTabId() const
    {
        return m_defaultSatTabId;
    }

    Connection::Direction Connection::dir() const
    {
        return this->direction;
    }

    const std::optional<std::pair<double, double>>&
    Connection::perf_range() const
    {
        return this->m_perf_range;
    }

    void Connection::setDefaultSatTabId(bool id)
    {
        m_defaultSatTabId = id;
    }

    double Connection::depth() const
    {
        return this->center_depth;
    }

    Connection::State Connection::state() const
    {
        return this->open_state;
    }

    int Connection::satTableId() const
    {
        return this->sat_tableId;
    }

    int Connection::complnum() const
    {
        return this->m_complnum;
    }

    void Connection::setComplnum(int complnum)
    {
        this->m_complnum = complnum;
    }

    void Connection::setSkinFactor(double skin_factor)
    {
        auto& ctf_p = this->ctf_properties_;

        const auto peaceman_denom = ctf_p.peaceman_denom
            - ctf_p.skin_factor + skin_factor;

        ctf_p.skin_factor    = skin_factor;
        ctf_p.CF            *= ctf_p.peaceman_denom / peaceman_denom;
        ctf_p.peaceman_denom = peaceman_denom;
    }

    void Connection::setDFactor(double d_factor)
    {
        this->ctf_properties_.d_factor = d_factor;
    }

    void Connection::setKe(double Ke)
    {
        this->ctf_properties_.Ke = Ke;
    }

    void Connection::setCF(double CF)
    {
        this->ctf_properties_.CF = CF;
    }

    double Connection::wpimult() const
    {
        return this->m_wpimult;
    }

    double Connection::CF() const
    {
        return this->ctf_properties_.CF;
    }

    double Connection::Kh() const
    {
        return this->ctf_properties_.Kh;
    }

    double Connection::rw() const
    {
        return this->ctf_properties_.rw;
    }

    double Connection::r0() const
    {
        return this->ctf_properties_.r0;
    }

    double Connection::re() const
    {
        return this->ctf_properties_.re;
    }

    double Connection::connectionLength() const
    {
        return this->ctf_properties_.connection_length;
    }

    double Connection::skinFactor() const
    {
        return this->ctf_properties_.skin_factor;
    }

    double Connection::dFactor() const
    {
        return this->ctf_properties_.d_factor;
    }

    double Connection::Ke() const
    {
        return this->ctf_properties_.Ke;
    }

    void Connection::setState(State state)
    {
        this->open_state = state;
    }

    void Connection::updateSegment(const int segment_number_arg,
                                   const double center_depth_arg,
                                   const double thermal_length_arg,
                                   const std::size_t compseg_insert_index,
                                   const std::optional<std::pair<double, double>>& perf_range)
    {
        this->segment_number = segment_number_arg;
        this->center_depth = center_depth_arg;
        this->m_thermal_length = thermal_length_arg;
        this->m_sort_value = compseg_insert_index;
        this->m_perf_range = perf_range;
    }

    void Connection::updateSegmentRST(int segment_number_arg,
                                      double center_depth_arg)
    {
        this->segment_number = segment_number_arg;
        this->center_depth = center_depth_arg;
    }

    int Connection::segment() const
    {
        return this->segment_number;
    }

    double Connection::thermalLength() const
    {
        return this->m_thermal_length;
    }

    void Connection::scaleWellPi(double wellPi)
    {
        this->m_wpimult *= wellPi;
        this->ctf_properties_.CF *= wellPi;
    }

    bool Connection::prepareWellPIScaling()
    {
        const auto update = !this->m_subject_to_welpi;

        this->m_subject_to_welpi = true;

        return update;
    }

    bool Connection::applyWellPIScaling(const double scaleFactor)
    {
        if (! this->m_subject_to_welpi) {
            return false;
        }

        this->scaleWellPi(scaleFactor);
        return true;
    }

    void Connection::setStaticDFacCorrCoeff(const double c)
    {
        this->ctf_properties_.static_dfac_corr_coeff = c;
    }

    namespace {

        /// Combine the CTF properties of all perforation intervals in one
        /// cell.
        ///
        /// Mirrors the export-side combination rules ResInsight applies when
        /// it writes COMPDAT for a multi-lateral well (OPM/ResInsight#7049).
        /// CF, Kh and perforated length are summed. Wellbore radius and skin
        /// are CF-weighted means.
        ///
        /// The D-factor depends on its sign, which sets its meaning:
        ///
        /// - A positive D-factor is a well-level value, which WDFAC later
        ///   distributes over the connections as D * sum(CF_well) / CF.
        ///   The larger CF of the combined connection already accounts
        ///   for the merge, so the combined value is the CF-weighted mean.
        ///
        /// - A negative D-factor is a connection-level value, used as is.
        ///   The combined value is the CF-weighted mean divided by the
        ///   number N of contributions: sum(CF_i * D_i) / (N * sum(CF_i)),
        ///   as in ResInsight's combineEclipseCellCompletions()
        ///   (OPM/ResInsight#7049), which exports negative D-factors. N
        ///   parallel connections under the same drawdown act like one
        ///   connection with D = sum(CF_i^2 * D_i) / sum(CF_i)^2. The
        ///   ResInsight rule reproduces this when all CF_i are equal, or
        ///   when CF_i * D_i is the same for all i, as when a well-level
        ///   D-factor is distributed over the connections.
        ///
        /// The caller ensures that the D-factors of the contributions do not
        /// have opposite signs.
        ///
        /// If total CF is not positive, use equal weights for all means.
        Connection::CTFProperties
        combineContributionCTFs(const std::vector<Connection::IntervalContribution>& contributions)
        {
            if (contributions.size() == 1) {
                return contributions.front().ctf;
            }

            auto combined = Connection::CTFProperties{};

            auto cf_total = 0.0;
            for (const auto& contribution : contributions) {
                const auto& ctf = contribution.ctf;

                combined.CF += ctf.CF;
                combined.Kh += ctf.Kh;
                combined.connection_length += ctf.connection_length;

                cf_total += ctf.CF;
            }

            const auto weighted = cf_total > 0.0;
            for (const auto& contribution : contributions) {
                const auto& ctf = contribution.ctf;
                const auto weight = weighted ? ctf.CF : 1.0;

                combined.rw += weight * ctf.rw;
                combined.skin_factor += weight * ctf.skin_factor;
                combined.d_factor += weight * ctf.d_factor;
            }

            const auto num_contributions = static_cast<double>(contributions.size());
            const auto norm = weighted ? cf_total : num_contributions;

            combined.rw /= norm;
            combined.skin_factor /= norm;

            combined.d_factor /= norm;

            const auto connection_level =
                std::ranges::any_of(contributions, [](const auto& contribution)
                                    { return contribution.ctf.d_factor < 0.0; });
            if (connection_level) {
                // Connection-level D-factors are per-contribution values.
                // Average them across the parallel contributions; well-level
                // values are already distributed by WDFAC using combined CF.
                combined.d_factor /= num_contributions;
            }

            // Radii are taken as is. Effective permeability is set to that
            // of the strongest crossing by combineIntervalContributions().
            combined.Ke = contributions.front().ctf.Ke;
            combined.r0 = contributions.front().ctf.r0;
            combined.re = contributions.front().ctf.re;

            // peaceman_denom and static_dfac_corr_coeff are not set for
            // trajectory-based connections and are left at zero.

            return combined;
        }

    } // Anonymous namespace

    void Connection::addIntervalContribution(const IntervalContribution& contribution)
    {
        auto& contributions = this->m_interval_contributions;

        assert(std::ranges::find(contributions, contribution.interval,
                                 &IntervalContribution::interval) == contributions.end());

        // Keeping the contributions ordered makes their combination
        // independent of the order of the COMPTRAJ records.
        contributions.insert(std::ranges::upper_bound(contributions, contribution.interval, {},
                                                      &IntervalContribution::interval),
                             contribution);

        this->combineIntervalContributions();
    }

    void Connection::removeIntervalContribution(const PerforationInterval& interval)
    {
        const auto removed =
            std::erase_if(this->m_interval_contributions,
                          [&interval](const IntervalContribution& c)
                          { return c.interval == interval; });

        if (removed > 0) {
            this->combineIntervalContributions();
        }
    }

    void Connection::combineIntervalContributions()
    {
        const auto& contributions = this->m_interval_contributions;

        if (contributions.empty()) {
            return;
        }

        this->ctf_properties_ = combineContributionCTFs(contributions);

        // Strict comparison keeps the first crossing on ties, as in
        // ResInsight. Contributions are stored in interval order.
        const auto strongest = std::ranges::max_element(
            contributions, {}, &IntervalContribution::strongest_crossing_cf);
        this->direction = strongest->direction;
        this->ctf_properties_.Ke = strongest->ctf.Ke;

        // The transmissibility factor only counts as calculated if no part
        // of it was given in the input.
        this->m_ctfkind = std::ranges::all_of(contributions,
                                              [](const IntervalContribution& c)
                                              { return c.kind == CTFKind::Defaulted; })
            ? CTFKind::Defaulted
            : CTFKind::DeckValue;
    }

    bool Connection::fromTrajectory() const
    {
        return !this->m_interval_contributions.empty();
    }

    std::string Connection::str() const
    {
        std::stringstream ss;

        ss << "ijk: " << this->ijk[0] << ','  << this->ijk[1] << ',' << this->ijk[2] << '\n'
           << "LGR GRID " << this->lgr_grid << '\n'
           << "COMPLNUM " << this->m_complnum << '\n'
           << "CF " << this->CF() << '\n'
           << "RW " << this->rw() << '\n'
           << "R0 " << this->r0() << '\n'
           << "Re " << this->re() << '\n'
           << "connection length " << this->connectionLength() << '\n'
           << "skinf " << this->skinFactor() << '\n'
           << "dfactor " << this->dFactor() << '\n'
           << "Ke " << this->Ke() << '\n'
           << "kh " << this->Kh() << '\n'
           << "sat_tableId " << this->sat_tableId << '\n'
           << "open_state " << Connection::State2String(this->open_state) << '\n'
           << "direction " << Connection::Direction2String(this->direction) << '\n'
           << "CTF Source " << Connection::CTFKindToString(this->m_ctfkind) << '\n'
           << "segment_nr " << this->segment_number << '\n'
           << "center_depth " << this->center_depth << '\n'
           << "sort_value" << this->m_sort_value<< '\n';

        if (this->m_injmult.has_value()) {
            ss << "INJMULT " << InjMult::InjMultToString(this->m_injmult.value()) << '\n';
        }

        if (this->m_filter_cake.has_value()) {
            ss << "FilterCake " << FilterCake::filterCakeToString(this->m_filter_cake.value()) << '\n';
        }

        return ss.str();
    }

    bool Connection::operator==(const Connection& that) const
    {
        return (this->direction == that.direction)
            && (this->open_state == that.open_state)
            && (this->sat_tableId == that.sat_tableId)
            && (this->m_complnum == that.m_complnum)
            && (this->m_ctfkind == that.m_ctfkind)
            && (this->m_global_index == that.m_global_index)
            && (this->m_sort_value == that.m_sort_value)
            && (this->m_defaultSatTabId == that.m_defaultSatTabId)
            && (this->segment_number == that.segment_number)
            && (this->m_thermal_length == that.m_thermal_length)
            && (this->m_subject_to_welpi == that.m_subject_to_welpi)
            && (this->ijk == that.ijk)
            && (this->lgr_grid == that.lgr_grid)
            && (this->m_injmult == that.m_injmult)
            && (this->center_depth == that.center_depth)
            && (this->m_perf_range == that.m_perf_range)
            && (this->ctf_properties_ == that.ctf_properties_)
            && (this->m_filter_cake == that.m_filter_cake)
            && (this->m_econ_limits == that.m_econ_limits)
            && (this->m_interval_contributions == that.m_interval_contributions)
            ;
    }


std::string Connection::State2String(State enumValue)
{
    switch (enumValue) {
    case State::OPEN:
        return "OPEN";

    case State::AUTO:
        return "AUTO";

    case State::SHUT:
        return "SHUT";

    default:
        throw std::invalid_argument {
            "Unhandled Connection::State value " +
            std::to_string(static_cast<int>(enumValue))
        };
    }
}

Connection::State
Connection::StateFromString(std::string_view stringValue)
{
    if (stringValue == "OPEN")
        return State::OPEN;

    if (stringValue == "SHUT")
        return State::SHUT;

    if (stringValue == "STOP")
        return State::SHUT;

    if (stringValue == "AUTO")
        return State::AUTO;

    throw std::invalid_argument {
        "Unknown Connection::State string: " + std::string { stringValue }
    };
}


std::string Connection::Direction2String(const Direction enumValue)
{
    std::string stringValue;

    switch (enumValue) {
    case Direction::X:
        stringValue = "X";
        break;

    case Direction::Y:
        stringValue = "Y";
        break;

    case Direction::Z:
        stringValue = "Z";
        break;

    default:
        stringValue = std::to_string(static_cast<int>(enumValue));
        break;
    }

    return stringValue;
}

Connection::Direction Connection::DirectionFromString(std::string_view s)
{
    Direction direction;

    if      ((s == "X") || (s == "x")) { direction = Direction::X; }
    else if ((s == "Y") || (s == "y")) { direction = Direction::Y; }
    else if ((s == "Z") || (s == "z")) { direction = Direction::Z; }
    else {
        throw std::invalid_argument {
            "Unsupported completion direction "
            + std::string { s }
        };
    }

    return direction;
}


std::string Connection::Order2String(Order enumValue)
{
    switch (enumValue) {
    case Order::DEPTH:
        return "DEPTH";

    case Order::INPUT:
        return "INPUT";

    case Order::TRACK:
        return "TRACK";

    default:
        throw std::invalid_argument {
            "Unhandled Connection::Order value " +
            std::to_string(static_cast<int>(enumValue))
        };
    }
}

Connection::Order Connection::OrderFromString(std::string_view stringValue)
{
    if (stringValue == "DEPTH")
        return Order::DEPTH;

    if (stringValue == "INPUT")
        return Order::INPUT;

    if (stringValue == "TRACK")
        return Order::TRACK;

    throw std::invalid_argument {
        "Unknown Connection::Order string: " + std::string { stringValue }
    };
}

std::string Connection::CTFKindToString(const CTFKind ctf_kind)
{
    switch (ctf_kind) {
    case CTFKind::DeckValue:
        return "DeckValue";

    case CTFKind::Defaulted:
        return "Defaulted";

    case CTFKind::DynamicFracturing:
        return "DynamicFractures";
    }

    throw std::invalid_argument {
        "Unhandled CTF Kind Value: " +
        std::to_string(static_cast<std::underlying_type_t<CTFKind>>(ctf_kind))
    };
}

Connection::CTFKind Connection::kind() const
{
    return m_ctfkind;
}

const InjMult& Connection::injmult() const
{
    assert(this->activeInjMult());
    return m_injmult.value();
}

bool Connection::activeInjMult() const
{
    return this->m_injmult.has_value();
}

void Connection::setInjMult(const InjMult& inj_mult)
{
    m_injmult = inj_mult;
}

void Connection::setFilterCake(const FilterCake& filter_cake)
{
    this->m_filter_cake = filter_cake;
}

bool Connection::filterCakeActive() const
{
    return this->m_filter_cake.has_value();
}

const FilterCake& Connection::getFilterCake() const
{
    assert(this->filterCakeActive());
    return this->m_filter_cake.value();
}

double Connection::getFilterCakeRadius() const
{
    if (const auto& radius = this->getFilterCake().radius; radius.has_value()) {
        return *radius;
    }
    else {
        return this->rw();
    }
}

double Connection::getFilterCakeArea() const
{
    if (const auto& flow_area = this->getFilterCake().flow_area; flow_area.has_value()) {
        return *flow_area;
    }
    else {
        return 2*std::numbers::pi * this->getFilterCakeRadius() * this->connectionLength();
    }
}

void Connection::setEconLimits(const ConnectionEconLimits& econ_limits)
{
    this->m_econ_limits = std::make_unique<ConnectionEconLimits>(econ_limits);
}

bool Connection::hasEconLimits() const
{
    return static_cast<bool>(this->m_econ_limits);
}

const ConnectionEconLimits& Connection::econLimits() const
{
    assert(this->hasEconLimits());
    return *this->m_econ_limits.get();
}

} // end of namespace Opm
