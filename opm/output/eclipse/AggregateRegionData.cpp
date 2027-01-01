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

#include <opm/output/eclipse/AggregateRegionData.hpp>

#include <opm/output/eclipse/Inplace.hpp>
#include <opm/output/eclipse/VectorItems/regrpt.hpp>

#include <opm/io/eclipse/EclUtil.hpp>

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>
#include <opm/input/eclipse/EclipseState/SimulationConfig/SimulationConfig.hpp>

#include <opm/input/eclipse/Schedule/SummaryState.hpp>

#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

    using Columns = Opm::RestartIO::Helpers::AggregateRegionData::Columns;

    namespace RegDims = Opm::RestartIO::Helpers::VectorItems::RegDims;

    // Item 16 of REGDIMS, by number of active phase columns.  Two less than
    // the number of columns in REGRPT.
    int regDimsItem16(const Columns& columns)
    {
        constexpr auto value = std::array { 5, 5, 6, 6, 7, 10 };

        return value[columns.numActive];
    }

    std::vector<int> makeRegDims(const Columns&    columns,
                                 const std::size_t numRegions,
                                 const std::size_t numRegionSets)
    {
        auto regDims = std::vector<int>(40, 0);

        const auto item16 = regDimsItem16(columns);

        regDims[RegDims::NumItems] = item16 + 2;
        regDims[RegDims::NumRegions] = static_cast<int>(numRegions);
        regDims[2] = -17;
        regDims[RegDims::NumRegionSets] = static_cast<int>(numRegionSets);
        regDims[4] = 29;
        regDims[5] = 1;

        regDims[ 9] = 1;
        regDims[10] = columns.numActive + 1;
        for (auto i = 2; i <= 5; ++i) {
            regDims[9 + i] = (i <= columns.numActive) ? i : 1;
        }

        regDims[15] = item16;
        regDims[16] = 1;
        regDims[17] = 1;

        return regDims;
    }

    // Product of the factors, or the largest std::size_t if it would
    // overflow.
    std::size_t saturatingProduct(const std::array<std::size_t, 4>& factors)
    {
        constexpr auto max = std::numeric_limits<std::size_t>::max();

        auto product = std::size_t{1};
        for (const auto factor : factors) {
            if ((factor != 0) && (product > max / factor)) {
                return max;
            }

            product *= factor;
        }

        return product;
    }

    std::size_t maximumRegionID(const Opm::EclipseState&        es,
                                const std::vector<std::string>& regionSets)
    {
        auto maxID = std::max(Opm::declaredMaxRegionID(es.runspec()), std::size_t{1});

        for (const auto& regionSet : regionSets) {
            const auto& regID = es.globalFieldProps().get_int(regionSet);
            if (! regID.empty()) {
                maxID = std::max(maxID, static_cast<std::size_t>
                                 (std::max(*std::ranges::max_element(regID), 0)));
            }
        }

        return maxID;
    }

} // Anonymous namespace

// Known for oil, oil/water, and three-phase runs.  Other combinations of
// active phases follow the same rule: the same order, and no items for
// the missing ones.
Opm::RestartIO::Helpers::AggregateRegionData::Columns
Opm::RestartIO::Helpers::AggregateRegionData::phaseColumns(const EclipseState& es)
{
    const auto& phases = es.runspec().phases();
    const auto& simCfg = es.getSimulationConfig();

    const auto oil = phases.active(Phase::OIL);
    const auto gas = phases.active(Phase::GAS);

    auto columns = Columns{};

    // Note: Column zero is not a phase.
    auto next = [&columns](const bool active)
    { return active ? ++columns.numActive : -1; };

    columns.water        = next(phases.active(Phase::WATER));
    columns.gas          = next(gas);
    columns.dissolvedGas = next(oil && gas && simCfg.hasDISGAS());
    columns.vaporizedOil = next(oil && gas && simCfg.hasVAPOIL());
    columns.oil          = next(oil);

    return columns;
}

bool Opm::RestartIO::Helpers::AggregateRegionData::
readableRegRpt(const std::vector<int>& regDims,
               const std::size_t       numRegionSetNames,
               const std::size_t       regRptSize,
               const Columns&          columns)
{
    if (regDims.size() <= 10) {
        return false;
    }

    const auto numItems      = regDims[RegDims::NumItems];
    const auto numRegions    = regDims[RegDims::NumRegions];
    const auto numRegionSets = regDims[RegDims::NumRegionSets];

    // Item 11 is the number of active phase columns plus one.  Layouts with
    // the same number of columns, such as DISGAS against VAPOIL, are not
    // told apart.
    if ((regDims[10] != columns.numActive + 1) ||
        (numItems != regDimsItem16(columns) + 2) || (numRegions <= 0) ||
        (numRegionSets <= 0) ||
        (numRegionSetNames > static_cast<std::size_t>(numRegionSets)))
    {
        return false;
    }

    // Divided, so that a damaged REGDIMS cannot overflow the product.
    const auto nreg = static_cast<std::size_t>(numRegions);
    auto size = regRptSize;
    for (const auto factor : std::array { static_cast<std::size_t>(numItems), nreg + 1,
                                          VectorItems::RegRpt::numQuantities(nreg),
                                          static_cast<std::size_t>(numRegionSets) })
    {
        if (size % factor != 0) {
            return false;
        }

        size /= factor;
    }

    return size == 1;
}

Opm::RestartIO::Helpers::AggregateRegionData::
AggregateRegionData(const EclipseState& es, const std::size_t maxRegRptSize)
    : columns_    { phaseColumns(es) }
    , numColumns_ { static_cast<std::size_t>(regDimsItem16(columns_) + 2) }
    , regionSets_ { regionSetNames(es) }
{
    this->numRegions_ = maximumRegionID(es, this->regionSets_);

    this->numRegionSets_ = std::max(es.runspec().regdims().getNMFIPR(),
                                    this->regionSets_.size());

    this->regDims_ = makeRegDims(this->columns_, this->numRegions_, this->numRegionSets_);

    this->requiredRegRptSize_ = saturatingProduct({
        this->numColumns_, this->numRegions_ + 1,
        this->numQuantities(), this->numRegionSets_
    });
    if (this->requiredRegRptSize_ > maxRegRptSize) {
        return;
    }

    this->fipFamNa_.resize(this->numRegionSets_);
    std::ranges::copy(this->regionSets_, this->fipFamNa_.begin());

    using WM = WindowedMatrix<double>;
    this->regRpt_.emplace(WM::NumRows    { this->numQuantities() * this->numRegionSets_ },
                          WM::NumCols    { this->numRegions_ + 1 },
                          WM::WindowSize { this->numColumns_ });

    for (const auto& regionSet : this->regionSets_) {
        auto present = std::vector<bool>(this->numRegions_ + 1, false);
        for (const auto id : es.globalFieldProps().get_int(regionSet)) {
            if (id > 0) {
                present[id] = true;
            }
        }

        auto& ids = this->regionIDs_.emplace_back();
        for (auto id = std::size_t{1}; id < present.size(); ++id) {
            if (present[id]) {
                ids.push_back(static_cast<int>(id));
            }
        }
    }
}

void Opm::RestartIO::Helpers::AggregateRegionData::
captureDynamicRegionData(const SummaryState& sumState,
                         const Inplace&      initialInplace,
                         const Inplace&      inplace,
                         const UnitSystem&   usys)
{
    if (this->regRptTooLarge()) {
        return;
    }

    auto& regRpt = *this->regRpt_;
    for (auto i = 0*regRpt.numRows(); i < regRpt.numRows(); ++i) {
        for (auto j = 0*regRpt.numCols(); j < regRpt.numCols(); ++j) {
            auto window = regRpt(i, j);
            std::fill(window.begin(), window.end(), 0.0);
        }
    }

    for (auto regionSet = 0*this->regionSets_.size();
         regionSet < this->regionSets_.size(); ++regionSet)
    {
        this->captureWellFlows(regionSet, sumState);
        this->captureInplace(regionSet, Quantity::CurrentInPlace, inplace, usys);
        this->captureInplace(regionSet, Quantity::InitialInPlace, initialInplace, usys);
        this->captureInterRegionFlows(regionSet, sumState);
    }
}

const std::vector<double>&
Opm::RestartIO::Helpers::AggregateRegionData::getRegRpt() const
{
    static const auto empty = std::vector<double>{};

    return this->regRpt_.has_value() ? this->regRpt_->data() : empty;
}

std::vector<std::string>
Opm::RestartIO::Helpers::AggregateRegionData::regionSetNames(const EclipseState& es)
{
    auto names = es.globalFieldProps().fip_regions();

    // FIPNUM always exists, even if not mentioned in the input.
    std::erase(names, "FIPNUM");

    // Names are cut to six characters, so FIPUNIT and FIPUNIX are both
    // FIPUNI.
    std::ranges::sort(names);
    names.erase(std::ranges::unique(names).begin(), names.end());

    names.insert(names.begin(), "FIPNUM");

    return names;
}

void Opm::RestartIO::Helpers::AggregateRegionData::
captureWellFlows(const std::size_t regionSet, const SummaryState& sumState)
{
    struct Vector
    {
        const char* keyword;
        Quantity quantity;
        int column;
    };

    const auto vectors = std::array {
        Vector { "RWIT", Quantity::InjectionTotal , this->columns_.water },
        Vector { "RGIT", Quantity::InjectionTotal , this->columns_.gas   },
        Vector { "ROIT", Quantity::InjectionTotal , this->columns_.oil   },
        Vector { "RWPT", Quantity::ProductionTotal, this->columns_.water },
        Vector { "RGPT", Quantity::ProductionTotal, this->columns_.gas   },
        Vector { "RGPTS", Quantity::ProductionTotal, this->columns_.dissolvedGas },
        Vector { "ROPT", Quantity::ProductionTotal, this->columns_.oil   },
        Vector { "RWIR", Quantity::InjectionRate  , this->columns_.water },
        Vector { "RGIR", Quantity::InjectionRate  , this->columns_.gas   },
        Vector { "ROIR", Quantity::InjectionRate  , this->columns_.oil   },
        Vector { "RWPR", Quantity::ProductionRate , this->columns_.water },
        Vector { "RGPR", Quantity::ProductionRate , this->columns_.gas   },
        Vector { "RGPRS", Quantity::ProductionRate, this->columns_.dissolvedGas },
        Vector { "ROPR", Quantity::ProductionRate , this->columns_.oil   },
    };

    const auto& name = this->regionSets_[regionSet];

    for (const auto& [keyword, quantity, column] : vectors) {
        // Regions without well connections have no values.
        for (const auto region : sumState.region_ids(name, keyword)) {
            if ((region >= 1) && (region <= this->numRegions_)) {
                this->assign(regionSet, quantity, region, column,
                             sumState.get_region_var(name, keyword, region));
            }
        }
    }
}

void Opm::RestartIO::Helpers::AggregateRegionData::
captureInplace(const std::size_t regionSet,
               const Quantity    quantity,
               const Inplace&    inplace,
               const UnitSystem& usys)
{
    using M = UnitSystem::measure;
    using Phase = Inplace::Phase;

    struct Item
    {
        Phase phase;
        M measure;
        int column;
    };

    const auto items = std::array {
        Item { Phase::WATER           , M::liquid_surface_volume, this->columns_.water        },
        Item { Phase::GAS             , M::gas_surface_volume   , this->columns_.gas          },
        Item { Phase::GasInLiquidPhase, M::gas_surface_volume   , this->columns_.dissolvedGas },
        Item { Phase::OilInGasPhase   , M::liquid_surface_volume, this->columns_.vaporizedOil },
        Item { Phase::OIL             , M::liquid_surface_volume, this->columns_.oil          },
    };

    const auto& name = this->regionSets_[regionSet];

    for (const auto& [phase, measure, column] : items) {
        for (auto region = std::size_t{1}; region <= this->numRegions_; ++region) {
            if (inplace.has(name, phase, region)) {
                this->assign(regionSet, quantity, region, column,
                             usys.from_si(measure, inplace.get(name, phase, region)));
            }
        }
    }
}

void Opm::RestartIO::Helpers::AggregateRegionData::
captureInterRegionFlows(const std::size_t regionSet, const SummaryState& sumState)
{
    const auto vectors = std::array {
        std::pair { "RWFT", this->columns_.water },
        std::pair { "RGFT", this->columns_.gas   },
        std::pair { "ROFT", this->columns_.oil   },
    };

    const auto& name = this->regionSets_[regionSet];
    const auto numRegions = static_cast<int>(this->numRegions_);

    for (const auto& [keyword, column] : vectors) {
        if (column < 0) { continue; }

        // Flows exist only for the pairs requested in the SUMMARY section,
        // in either direction.  Collect as flows from r1 to r2 > r1.
        auto flows = std::map<std::pair<int, int>, double>{};
        for (const auto id : sumState.region_ids(name, keyword)) {
            const auto [r1, r2] = EclIO::splitSummaryNumber(static_cast<int>(id));

            if ((r1 == r2) || (std::min(r1, r2) < 1) || (std::max(r1, r2) > numRegions)) {
                continue;
            }

            const auto flow = sumState.get_region_var(name, keyword, id);
            flows.insert_or_assign(std::minmax({r1, r2}), (r1 < r2) ? flow : -flow);
        }

        const auto& ids = this->regionIDs_[regionSet];
        const auto exists = [&ids](const int r) { return std::ranges::binary_search(ids, r); };

        auto numPairs = std::vector<std::size_t>(numRegions + 1, 0);
        auto outflow  = std::vector<double>(numRegions + 1, 0.0);

        for (const auto& [regions, flow] : flows) {
            const auto& [r1, r2] = regions;

            const auto first = static_cast<std::size_t>(Quantity::InterRegionTotal);
            this->item(regionSet, first + r2 - 1, r1, column) =  flow;
            this->item(regionSet, first + r1 - 1, r2, column) = -flow;

            if (exists(r1) && exists(r2)) {
                outflow[r1] += flow;    ++numPairs[r1];
                outflow[r2] -= flow;    ++numPairs[r2];
            }
        }

        // The net outflow of a region is known only if its flows to all
        // other regions of the set are.
        for (const auto r : ids) {
            if ((r <= numRegions) && (numPairs[r] + 1 == ids.size())) {
                this->item(regionSet, Quantity::NetOutflowTotal, r, column) = outflow[r];
            }
        }
    }
}

void Opm::RestartIO::Helpers::AggregateRegionData::
assign(const std::size_t regionSet,
       const std::size_t quantity,
       const std::size_t region,
       const int         column,
       const double      value)
{
    if (column < 0) {
        // Phase not active in this run.
        return;
    }

    this->item(regionSet, quantity, region, column)  = value;
    this->item(regionSet, quantity,      0, column) += value;
}
