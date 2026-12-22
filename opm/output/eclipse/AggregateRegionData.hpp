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

#ifndef OPM_AGGREGATE_REGION_DATA_HPP
#define OPM_AGGREGATE_REGION_DATA_HPP

#include <opm/io/eclipse/PaddedOutputString.hpp>

#include <opm/output/eclipse/VectorItems/regrpt.hpp>
#include <opm/output/eclipse/WindowedArray.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Opm {
    class EclipseState;
    class Inplace;
    class SummaryState;
    class UnitSystem;
} // namespace Opm

namespace Opm { namespace RestartIO { namespace Helpers {

/// Restart file representation of per-region quantities.
///
/// Forms the REGDIMS, FIPFAMNA, and REGRPT arrays.  REGRPT has one block for
/// each fluid-in-place region set.  A block is a sequence of quantities (see
/// VectorItems::RegRpt), and a quantity has one record for the field (record
/// zero) and one for each region.  The items (columns) of a record are
/// mostly the phases.  Items whose meaning is unknown are zero.
class AggregateRegionData
{
public:
    using Quantity = VectorItems::RegRpt::Quantity;

    /// Zero-based item indices within a record.  Dissolved gas and
    /// vaporized oil are absent (-1) unless active in the run, as are the
    /// items of any inactive phase.
    struct Columns
    {
        int water{-1};
        int gas{-1};
        int dissolvedGas{-1};
        int vaporizedOil{-1};
        int oil{-1};

        /// Number of active items above.
        int numActive{0};
    };

    /// Default limit on the number of REGRPT values.  The size grows with
    /// the square of the number of regions.
    static constexpr std::size_t defaultMaxRegRptSize = 10'000'000;

    /// Constructor.
    ///
    /// Forms REGDIMS, and sizes REGRPT and forms FIPFAMNA unless REGRPT
    /// would exceed \p maxRegRptSize.
    ///
    /// \param[in] es Run's static description.
    ///
    /// \param[in] maxRegRptSize Largest number of REGRPT values.  Above it,
    /// REGRPT is left empty and is not filled.
    explicit AggregateRegionData(const EclipseState& es,
                                 std::size_t maxRegRptSize = defaultMaxRegRptSize);

    /// Fill REGRPT.
    ///
    /// \param[in] sumState Summary vectors, in output units.
    ///
    /// \param[in] initialInplace Initial in-place volumes, in SI units.
    ///
    /// \param[in] inplace Current in-place volumes, in SI units.
    ///
    /// \param[in] usys Output unit system.
    void captureDynamicRegionData(const SummaryState& sumState,
                                  const Inplace&      initialInplace,
                                  const Inplace&      inplace,
                                  const UnitSystem&   usys);

    /// Names of the run's region sets in output order: FIPNUM, followed by
    /// the user defined region sets in alphabetical order.
    static std::vector<std::string> regionSetNames(const EclipseState& es);

    /// Item indices of the run's active phases.
    static Columns phaseColumns(const EclipseState& es);

    /// Whether REGDIMS, FIPFAMNA and REGRPT of a restart file can be read
    /// with the item indices of a run: the sizes agree with REGDIMS, and the
    /// records have the width that the run's phases give.
    ///
    /// \param[in] regDims REGDIMS of the file.
    ///
    /// \param[in] numRegionSetNames Number of FIPFAMNA entries.
    ///
    /// \param[in] regRptSize Number of REGRPT values.
    ///
    /// \param[in] columns Item indices of the run's active phases.
    static bool readableRegRpt(const std::vector<int>& regDims,
                               std::size_t             numRegionSetNames,
                               std::size_t             regRptSize,
                               const Columns&          columns);

    const Columns& columns() const { return this->columns_; }

    /// REGRPT record of a region, or of the field (region zero).  Throws
    /// std::bad_optional_access if REGRPT exceeds the size limit.
    ///
    /// \param[in] regionSet Zero-based region set index.
    /// \param[in] quantity Quantity within the region set.
    /// \param[in] region Region ID.  Zero for the field.
    WindowedMatrix<double>::ReadWindow
    record(const std::size_t regionSet,
           const std::size_t quantity,
           const std::size_t region) const
    {
        return this->regRpt_.value()(this->row(regionSet, quantity), region);
    }

    const std::vector<int>& getRegDims() const { return this->regDims_; }

    const std::vector<EclIO::PaddedOutputString<8>>& getFipFamNa() const
    { return this->fipFamNa_; }

    /// REGRPT values.  Empty if REGRPT exceeds the size limit.
    const std::vector<double>& getRegRpt() const;

    /// Number of REGRPT values the run needs, whether allocated or not.
    std::size_t requiredRegRptSize() const { return this->requiredRegRptSize_; }

    /// Whether REGRPT exceeds the size limit and is left empty.
    bool regRptTooLarge() const { return ! this->regRpt_.has_value(); }

private:
    Columns columns_{};
    std::size_t numColumns_{};
    std::size_t numRegions_{};
    std::size_t numRegionSets_{};
    std::vector<std::string> regionSets_{};

    /// Region IDs that occur in each region set, sorted.
    std::vector<std::vector<int>> regionIDs_{};

    std::vector<int> regDims_{};
    std::vector<EclIO::PaddedOutputString<8>> fipFamNa_{};
    std::size_t requiredRegRptSize_{};

    /// One window per record.  Rows are the quantities of all region sets,
    /// columns the field and the regions.
    std::optional<WindowedMatrix<double>> regRpt_{};

    std::size_t numQuantities() const
    {
        return VectorItems::RegRpt::numQuantities(this->numRegions_);
    }

    std::size_t row(const std::size_t regionSet, const std::size_t quantity) const
    {
        return VectorItems::RegRpt::row(this->numRegions_, regionSet, quantity);
    }

    double& item(const std::size_t regionSet,
                 const std::size_t quantity,
                 const std::size_t region,
                 const int         column)
    {
        return (*this->regRpt_)(this->row(regionSet, quantity), region)[column];
    }

    void captureWellFlows(const std::size_t regionSet, const SummaryState& sumState);

    void captureInplace(const std::size_t regionSet,
                        const Quantity    quantity,
                        const Inplace&    inplace,
                        const UnitSystem& usys);

    void captureInterRegionFlows(const std::size_t regionSet, const SummaryState& sumState);

    /// Assign region value and add it to the field level value.
    void assign(const std::size_t regionSet,
                const std::size_t quantity,
                const std::size_t region,
                const int         column,
                const double      value);
};

}}} // namespace Opm::RestartIO::Helpers

#endif // OPM_AGGREGATE_REGION_DATA_HPP
