/*
   Copyright (C) 2013 by Andreas Lauser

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

#include <opm/input/eclipse/EclipseState/Tables/SimpleTable.hpp>

#include <opm/input/eclipse/EclipseState/Tables/ColumnSchema.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableColumn.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableSchema.hpp>

#include <opm/input/eclipse/EclipseState/Compositional/NormalizeMoleFractions.hpp>

#include <opm/input/eclipse/EclipseState/Tables/AqutabTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/BiofilmTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/CompvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/DiffMICPTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/EnkrvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/EnptvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/FlatTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/FoamadsTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/FoammobTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/GasvisctTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/GsfTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/ImkrvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/ImptvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/MiscTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/MsfnTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/OilvisctTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/OverburdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PbvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PdvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PcfactTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PermfactTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlyadsTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlydhflfTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlymaxTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlyrockTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlyshlogTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PlyviscTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PmiscTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvdgTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvdoTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RsconstTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvdsTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtgTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtgwTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtgwoTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtoTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/PvtsolTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RocktabTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RocktabhTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RockwnodTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RsvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RtempvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RvvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RvwvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/RwgsaltTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SaltSolubilityTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SaltpvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SaltvdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SgcwmisTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SgfnTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SgofTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SgwfnTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SlgofTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Sof2Table.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Sof3Table.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SorwmisTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SpecheatTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SpeciesVdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SpecrockTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SsfnTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SwfnTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/SwofTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableContainer.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TlpmixpaTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TracerVdTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/WatvisctTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/WsfTable.hpp>
#include <opm/input/eclipse/EclipseState/Tables/ZmfvdTable.hpp>

#include <opm/input/eclipse/Units/Dimension.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>
#include <opm/input/eclipse/Units/Units.hpp>

#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/C.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/D.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/G.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/P.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/R.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/V.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace {

    /// Low pressure PVT table
    ///
    /// Expected to be the first few nodes of a (saturated) property table
    /// for oil or gas.
    struct LowPressTable
    {
        /// Property sample
        using Sample = std::array<double,2>;

        /// Sampled pressure nodes from PVT table.
        Sample pressure{};

        /// Sampled mixing ratio (Rs or Rv) from PVT table.
        Sample mixingRatio{};

        /// Sampled FVF from PVT table (Bo or Bg).
        Sample formationVolumeFactor{};

        /// Sampled viscosity value from PVT table (vo or vg).
        Sample viscosity{};
    };

    /// Perform linear interpolation in two-point property table.
    ///
    /// \param[in] xi Abscissas.  Frequently pressure values.
    /// \param[in] yi Ordinates.  Frequently Rs/Rv, or Bo/Bg values.
    /// \param[in] x Interpolation point.
    ///
    /// \return Linearly interpolated/extrapolated property value 'y' at \p
    /// x.
    double linearInterpolation(const LowPressTable::Sample& xi,
                               const LowPressTable::Sample& yi,
                               const double                  x)
    {
        const auto t = (x - xi[0]) / (xi[1] - xi[0]);

        return (1.0 - t)*yi[0] + t*yi[1];
    }

    // -------------------------------------------------------------------------

    /// Limiting pressure and property values for a low pressure gas table.
    class LowGasPressureLimit
    {
    public:
        /// Compute limiting pressure and associate property values
        ///
        /// Computes the pressure at which the formation volume factor Bg is
        /// 10 times the minimum Bg value in the input table, or
        /// 1.0--whichever is larger.  Then extrapolates Rv and vg to this
        /// pressure value.  Determines that the input table needs padding
        /// if the minimum input pressure value is greater than atmospheric
        /// pressure and that the FVF extrapolated to atmospheric pressure
        /// is less than the Bg value mentioned above.
        ///
        /// \param[in] lowPressTable Sampled PVT table at low pressures
        /// values.  Mixing ratio treated as Rv (vaporised oil/gas ratio).
        void establishLowerLimit(const LowPressTable& lowPressTable);

        /// Whether or not the input table needs padding at low pressure
        /// values.
        bool needsPadding() const
        {
            return this->needsPadding_;
        }

        /// Limiting pressure value.
        double pressure() const
        {
            return this->pressure_;
        }

        /// Vaporised oil/gas ratio (Rv) at limiting pressure value.
        double vaporisedOilRatio() const
        {
            return this->rv_;
        }

        /// Formation volume factor Bg at limiting pressure value.
        double formationVolumeFactor() const
        {
            return this->formationVolumeFactor_;
        }

        /// Gas viscosity value at limiting pressure value.
        double viscosity() const
        {
            return this->viscosity_;
        }

    private:
        /// Limiting pressure value.
        double pressure_{0.0};

        /// Vaporised oil concentration at limiting pressure value.
        double rv_{0.0};

        /// Formation volume factor Bg at limiting pressure value.
        double formationVolumeFactor_{0.0};

        /// Gas viscosity at limiting pressure.
        double viscosity_{0.0};

        /// Whether or not input table needs padding at low pressures.
        bool needsPadding_{false};
    };

    void LowGasPressureLimit::establishLowerLimit(const LowPressTable& lowPressTable)
    {
        const auto& p = lowPressTable.pressure;

        const auto rv = LowPressTable::Sample {
            lowPressTable.mixingRatio[0],
            lowPressTable.mixingRatio[1],
        };

        const auto b = LowPressTable::Sample {
            1.0 / lowPressTable.formationVolumeFactor[0],  // 1 / B(0)
            1.0 / lowPressTable.formationVolumeFactor[1],  // 1 / B(1)
        };

        const auto recipBmu = LowPressTable::Sample {
            b[0] / lowPressTable.viscosity[0], // 1 / (B(0) * mu(0))
            b[1] / lowPressTable.viscosity[1], // 1 / (B(1) * mu(1))
        };

        this->formationVolumeFactor_ = std::max(10.0 / b[0], 1.0);

        this->pressure_ = linearInterpolation
            (b, p, 1.0 / this->formationVolumeFactor_);

        this->rv_ = linearInterpolation(p, rv, this->pressure_);

        this->viscosity_  = 1.0 /
            (this->formationVolumeFactor_ *
             linearInterpolation(p, recipBmu, this->pressure_));

        // We should pad the table if extrapolating the reciprocal FVF to one
        // bar yields a smaller value than (typically) 0.1 * b[0].
        {
            const auto p0 = 1.0*Opm::unit::barsa;

            this->needsPadding_ = (p[0] > p0) &&
                (linearInterpolation(p, b, p0)
                 < 1.0 / this->formationVolumeFactor_);
        }

        if (! this->needsPadding_) {
            // We should also pad the table if extrapolating the reciprocal FVF
            // yields a negative value at zero pressure.
            const auto p0 = 0.0*Opm::unit::barsa;

            this->needsPadding_ = (p[0] > p0)
                && (linearInterpolation(p, b, p0) < 0.0);

            if (this->needsPadding_) {
                // Set the limit object to contain the extra entry at zero
                // pressure we want to insert.
                this->formationVolumeFactor_ =
                    1.1 * lowPressTable.formationVolumeFactor[0];

                this->pressure_  = p0;
                this->rv_        = rv[0];
                this->viscosity_ = lowPressTable.viscosity[0];
            }
        }
    }

    // -------------------------------------------------------------------------

    /// Limiting pressure and property values for a low pressure oil table.
    class LowOilPressureLimit
    {
    public:
        /// Compute limiting pressure and associate property values
        ///
        /// Computes the pressure at which the dissolved gas/oil ratio
        /// becomes zero.  Then extrapolates Bo and vo to this pressure
        /// value.  Determines that the input table needs padding if the
        /// limiting pressure value is greater than atmospheric pressure.
        ///
        /// \param[in] lowPressTable Sampled PVT table at low pressures
        /// values.  Mixing ratio treated as Rs (dissolved gas/oil ratio).
        void establishLowerLimit(const LowPressTable& lowPressTable);

        /// Whether or not the input table needs padding at low pressure
        /// values.
        bool needsPadding() const
        {
            return this->needsPadding_;
        }

        /// Limiting pressure value.
        double pressure() const
        {
            return this->pressure_;
        }

        /// Dissolved gas/oil ratio (Rs) at limiting pressure value.
        double dissolvedGasRatio() const
        {
            return this->rs_;
        }

        /// Formation volume factor Bo.
        ///
        /// First element (index zero) is Bo at atmospheric pressure while
        /// second element (index one) is Bo at limiting pressure.
        const LowPressTable::Sample& formationVolumeFactor() const
        {
            return this->formationVolumeFactor_;
        }

        /// Oil viscosity value at limiting pressure value.
        double viscosity() const
        {
            return this->viscosity_;
        }

    private:
        /// Limiting pressure value.
        double pressure_{0.0};

        /// Dissolved gas/oil ratio at limiting pressure.
        double rs_{0.0};

        /// Formation volume factor for oil.
        LowPressTable::Sample formationVolumeFactor_{};

        /// Oil viscosity at limiting pressure.
        double viscosity_{0.0};

        /// Whether or not input table needs padding at low pressures.
        bool needsPadding_{false};
    };

    void LowOilPressureLimit::establishLowerLimit(const LowPressTable& lowPressTable)
    {
        const auto rs = LowPressTable::Sample {
            lowPressTable.mixingRatio[0],
            lowPressTable.mixingRatio[1],
        };

        if (! (rs[0] > 0.0) || ! (rs[1] > rs[0])) {
            // RsSat(p) is constant (= 0).  Dead oil case.  No need to pad
            // table.
            this->needsPadding_ = false;
            return;
        }

        const auto& p  = lowPressTable.pressure;
        const auto  p0 = 1.0*Opm::unit::barsa;

        if (! (linearInterpolation(rs, p, 0.0) < p0)) {
            // Extrapolated RsSat(p) curve goes to zero for p < p0
            // (atmospheric pressure).  No need to pad table.
            this->needsPadding_ = false;
            return;
        }

        // If we get here, the extrapolated RsSat(p) curve goes to zero for
        // pressures greater than atmospheric pressure.  Table needs padding
        // to ensure that we don't get negative Rs values when extrapolating
        // the curve during the run.  Flag this situation and compute the
        // limiting pressure/Rs/Bo/vo values.

        this->needsPadding_ = true;

        const auto b = LowPressTable::Sample {
            1.0 / lowPressTable.formationVolumeFactor[0],  // 1 / B(0)
            1.0 / lowPressTable.formationVolumeFactor[1],  // 1 / B(1)
        };

        const auto recipBmu = LowPressTable::Sample {
            b[0] / lowPressTable.viscosity[0], // 1 / (B(0) * mu(0))
            b[1] / lowPressTable.viscosity[1], // 1 / (B(1) * mu(1))
        };

        const auto smallRs = 1.0e-6;

        this->pressure_ = std::max(linearInterpolation(rs, p, smallRs), p0);
        this->rs_       = linearInterpolation(p, rs, this->pressure_);

        this->formationVolumeFactor_[0] = 1.0 / linearInterpolation(p, b, p0);
        this->formationVolumeFactor_[1] =
            1.0 / linearInterpolation(p, b, this->pressure_);

        this->viscosity_  = 1.0 /
            (this->formationVolumeFactor_[1] *
             linearInterpolation(p, recipBmu, this->pressure_));
    }

    // -------------------------------------------------------------------------

    /// Simple query interface for extracting tabulated values of saturated
    /// gas.
    ///
    /// In particular, supports querying the tabulated gas pressure and its
    /// associated formation volume factor, viscosity and vaporised oil
    /// concentration ("Rv") values.
    struct GasPropertyTableInterface
    {
        /// Retrieve gas pressure at saturated conditions
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        virtual double pressure(const std::size_t row) const = 0;

        /// Retrieve formation volume factor for gas at saturated
        /// conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        virtual double fvf(const std::size_t row) const = 0;

        /// Retrieve phase viscosity for gas at saturated conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        virtual double viscosity(const std::size_t row) const = 0;

        /// Retrieve vaporised oil concentration ("Rv") for gas at saturated
        /// conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        virtual double vaporisedOil(const std::size_t row) const = 0;
    };

    // -------------------------------------------------------------------------

    /// Padding for gas property tables at low pressure
    class LowPressureGasTablePadding
    {
    public:
        /// Constructor
        ///
        /// \param[in] Tabulated gas properties at saturated conditions
        explicit LowPressureGasTablePadding(const GasPropertyTableInterface& prop);

        /// Whether or not input table needs padding at low pressures
        bool inputNeedsPadding() const { return this->limit_.needsPadding(); }

        /// Create padding table for saturated gas PVT at low pressures.
        ///
        /// Should only be called if inputNeedsPadding() returns true.  One
        /// or two padding rows for the satured table.  Last or only row
        /// corresponds to limiting pressure.  If two rows, then first row
        /// corresponds to atmospheric pressure.
        Opm::SimpleTable padding() const;

    private:
        /// Gas pressure values in rows zero and one of input table.
        double pMin_{0.0};

        /// Limiting gas pressure and associate property values.
        LowGasPressureLimit limit_{};
    };

    LowPressureGasTablePadding::LowPressureGasTablePadding(const GasPropertyTableInterface& prop)
        : pMin_ { prop.pressure(0) }
    {
        const auto lowPressTable = LowPressTable {
            { this->pMin_, prop.pressure(1) },              // pressure
            { prop.vaporisedOil(0), prop.vaporisedOil(1) }, // mixingRatio (== Rv)
            { prop.fvf(0), prop.fvf(1) },                   // formationVolumeFactor
            { prop.viscosity(0), prop.viscosity(1) }        // viscosity
        };

        this->limit_.establishLowerLimit(lowPressTable);
    }

    Opm::SimpleTable LowPressureGasTablePadding::padding() const
    {
        auto padSchema = Opm::TableSchema{};
        padSchema.addColumn(Opm::ColumnSchema("PG" , Opm::Table::STRICTLY_INCREASING, Opm::Table::DEFAULT_NONE));
        padSchema.addColumn(Opm::ColumnSchema("RV" , Opm::Table::RANDOM, Opm::Table::DEFAULT_NONE));
        padSchema.addColumn(Opm::ColumnSchema("BG" , Opm::Table::RANDOM, Opm::Table::DEFAULT_LINEAR));
        padSchema.addColumn(Opm::ColumnSchema("MUG", Opm::Table::RANDOM, Opm::Table::DEFAULT_LINEAR));

        auto padTable = Opm::SimpleTable { std::move(padSchema) };

        const auto p0 = 1.0*Opm::unit::barsa;

        if (const auto pLimit = this->limit_.pressure(); pLimit < this->pMin_) {
            if (p0 < pLimit) {
                padTable.addRow({
                        p0,
                        this->limit_.vaporisedOilRatio(),
                        this->limit_.formationVolumeFactor() * 1.1,
                        this->limit_.viscosity()
                    }, "PAD");
            }

            padTable.addRow({
                    pLimit,
                    this->limit_.vaporisedOilRatio(),
                    this->limit_.formationVolumeFactor(),
                    this->limit_.viscosity()
                }, "PAD");
        }

        return padTable;
    }

    // -------------------------------------------------------------------------

    /// Padding for live oil property tables at low pressure.
    class LowPressureOilTablePadding
    {
    public:
        /// Constructor
        ///
        /// \param[in] Tabulated oil properties at saturated conditions
        explicit LowPressureOilTablePadding(const Opm::PvtoTable& pvto);

        /// Whether or not input table needs padding at low pressures
        bool inputNeedsPadding() const { return this->limit_.needsPadding(); }

        /// Create padding table for saturated oil PVT at low pressures.
        ///
        /// Should only be called if inputNeedsPadding() returns true.  One
        /// or two padding rows for the satured table.  Last or only row
        /// corresponds to limiting pressure.  If two rows, then first row
        /// corresponds to atmospheric pressure.  First, or only, row
        /// corresponds to an Rs value of zero.
        Opm::SimpleTable padding() const;

    private:
        /// Oil pressure values in rows zero and one of input table.
        double pMin_{0.0};

        /// Limiting oil pressure and associate pressure values.
        LowOilPressureLimit limit_{};
    };

    LowPressureOilTablePadding::LowPressureOilTablePadding(const Opm::PvtoTable& pvto)
        : pMin_ { pvto.getSaturatedTable().getColumn(1)[0] }
    {
        const auto& satTable = pvto.getSaturatedTable();

        const auto& rs = satTable.getColumn(0);
        const auto& Bo = satTable.getColumn(2);
        const auto& vo = satTable.getColumn(3);

        const auto lowPressTable = LowPressTable {
            { this->pMin_, satTable.getColumn(1)[1] }, // pressure
            { rs[0], rs[1] },   // mixingRatio (== Rs)
            { Bo[0], Bo[1] },   // formationVolumeFactor
            { vo[0], vo[1] }    // viscosity
        };

        this->limit_.establishLowerLimit(lowPressTable);
    }

    Opm::SimpleTable LowPressureOilTablePadding::padding() const
    {
        auto padSchema = Opm::TableSchema{};
        padSchema.addColumn(Opm::ColumnSchema("RS", Opm::Table::STRICTLY_INCREASING, Opm::Table::DEFAULT_NONE));
        padSchema.addColumn(Opm::ColumnSchema("P" , Opm::Table::RANDOM, Opm::Table::DEFAULT_NONE));
        padSchema.addColumn(Opm::ColumnSchema("BO", Opm::Table::RANDOM, Opm::Table::DEFAULT_LINEAR));
        padSchema.addColumn(Opm::ColumnSchema("MU", Opm::Table::RANDOM, Opm::Table::DEFAULT_LINEAR));

        auto padTable = Opm::SimpleTable { std::move(padSchema) };

        const auto p0 = 1.0*Opm::unit::barsa;

        if (const auto pLimit = this->limit_.pressure(); pLimit < this->pMin_) {
            const auto addAtmospheric = p0 < pLimit;
            if (addAtmospheric) {
                // Atmospheric pressure, zero Rs.
                padTable.addRow({
                        0.0,
                        p0,
                        this->limit_.formationVolumeFactor()[0],
                        this->limit_.viscosity()
                    }, "PAD");
            }

            // Add row for imiting pressure.  Rs at limiting pressure if we
            // added a row for the atmospheric pressure above (p0 < pLimit).
            // Zero Rs otherwise.
            const auto rsLimit = ! addAtmospheric
                ? 0.0 : this->limit_.dissolvedGasRatio();

            padTable.addRow({
                    rsLimit,
                    pLimit,
                    this->limit_.formationVolumeFactor()[1],
                    this->limit_.viscosity()
                }, "PAD");
        }

        return padTable;
    }

    // -------------------------------------------------------------------------

    /// Gas property query interface implementation for dry gas
    class DryGasTable : public GasPropertyTableInterface
    {
    public:
        /// Constructor
        ///
        /// \param[in] pvdg Tabulated gas property values for dry gas
        explicit DryGasTable(const Opm::PvdgTable& pvdg)
            : pvdg_ { pvdg }
        {}

        /// Retrieve gas pressure at saturated conditions
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        double pressure(const std::size_t row) const override;

        /// Retrieve formation volume factor for gas at saturated
        /// conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        double fvf(const std::size_t row) const override;

        /// Retrieve phase viscosity for gas at saturated conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        double viscosity(const std::size_t row) const override;

        /// Retrieve vaporised oil concentration ("Rv") for gas at saturated
        /// conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.  Ignored
        ///   for dry gas, as the vaporised oil concentration is always zero
        ///   in this case.
        double vaporisedOil([[maybe_unused]] const std::size_t row) const override
        {
            return 0.0;
        }

    private:
        /// Underlying property table.
        std::reference_wrapper<const Opm::PvdgTable> pvdg_;
    };

    double DryGasTable::pressure(const std::size_t row) const
    {
        return this->pvdg_.get().getPressureColumn()[row];
    }

    double DryGasTable::fvf(const std::size_t row) const
    {
        return this->pvdg_.get().getFormationFactorColumn()[row];
    }

    double DryGasTable::viscosity(const std::size_t row) const
    {
        return this->pvdg_.get().getViscosityColumn()[row];
    }

    // -------------------------------------------------------------------------

    /// Gas property query interface implementation for wet gas
    class WetGasTable : public GasPropertyTableInterface
    {
    public:
        /// Constructor
        ///
        /// \param[in] pvtg Tabulated gas property values for wet gas
        explicit WetGasTable(const Opm::PvtgTable& pvtg)
            : satTable_ { pvtg.getSaturatedTable() }
        {}

        /// Retrieve gas pressure at saturated conditions
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        double pressure(const std::size_t row) const override;

        /// Retrieve formation volume factor for gas at saturated
        /// conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        double fvf(const std::size_t row) const override;

        /// Retrieve phase viscosity for gas at saturated conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        double viscosity(const std::size_t row) const override;

        /// Retrieve vaporised oil concentration ("Rv") for gas at saturated
        /// conditions.
        ///
        /// \param[in] row Row index in saturated gas property table.
        ///   Typically 0 or 1 in the intended/primary use case.
        double vaporisedOil(const std::size_t row) const override;

    private:
        /// Underlying property table for wet gas at saturated conditions.
        std::reference_wrapper<const Opm::SimpleTable> satTable_;
    };

    double WetGasTable::pressure(const std::size_t row) const
    {
        return this->satTable_.get().getColumn(0)[row];
    }

    double WetGasTable::fvf(const std::size_t row) const
    {
        return this->satTable_.get().getColumn(2)[row];
    }

    double WetGasTable::viscosity(const std::size_t row) const
    {
        return this->satTable_.get().getColumn(3)[row];
    }

    double WetGasTable::vaporisedOil(const std::size_t row) const
    {
        return this->satTable_.get().getColumn(1)[row];
    }

    // -------------------------------------------------------------------------

    void makeScaledUSatTableCopy(const std::string&      tableName,
                                 const Opm::SimpleTable& src,
                                 Opm::SimpleTable&       dst)
    {
        const auto ncol = dst.numColumns();

        assert (src.numColumns() == ncol);

        auto rows = std::array {
            // Current row values and row values being prepared for next
            // addRow() call.  Role switches between the two, thus enabling
            // the "next" row to become the current row in the subsequent
            // iteration.  This means we compute each row's values exactly
            // once.
            std::vector<double>(ncol),
            std::vector<double>(ncol)
        };

        auto curr = 0*rows.size();

        for (auto col = 0*ncol; col < ncol; ++col) {
            rows[curr][col] = dst.get(col, 0);
        }

        for (auto row = 1 + 0*src.numRows(); row < src.numRows(); ++row) {
            const auto next = 1 - curr;   // => 1, 0, 1, 0, 1, ...

            // Primary variable.  Linear.
            rows[next][0] = rows[curr][0] + src.get(0, row) - src.get(0, row - 1);

            // FVF, viscosity &c.  Scaled copy.
            for (auto col = 1 + 0*ncol; col < ncol; ++col) {
                const auto scale = rows[curr][col] / src.get(col, row - 1);
                rows[next][col]  = scale * src.get(col, row);
            }

            dst.addRow(rows[next], tableName);

            curr = next;
        }
    }

} // Anonymous namespace

namespace Opm
{

namespace {
    DeckItem createPvtgItemZero(const DeckKeyword& pvtgTableInput)
    {
        return pvtgTableInput[0].getItem(0).emptyStructuralCopy();
    }

    DeckItem createPvtgItemOne(const DeckKeyword& pvtgTableInput)
    {
        return pvtgTableInput[0].getItem(1).emptyStructuralCopy();
    }

    DeckKeyword paddedPVTGTable(const SimpleTable& padding,
                                const DeckKeyword& pvtgTableInput,
                                const PvtgTable&   pvtgTable)
    {
        auto paddedTable = pvtgTableInput.emptyStructuralCopy();

        // Padding
        {
            const auto nrow = padding.numRows();
            const auto ncol = padding.numColumns();

            for (auto row = 0*nrow; row < nrow; ++row) {
                auto recordItems = std::vector {
                    createPvtgItemZero(pvtgTableInput),
                    createPvtgItemOne (pvtgTableInput)
                };

                {
                    auto& pg = recordItems.front();
                    const auto& dim = pg.getActiveDimensions();
                    pg.push_back(dim.front().convertSiToRaw(padding.get(0, row)));
                }

                {
                    auto& rest = recordItems.back();
                    const auto& dim = rest.getActiveDimensions();
                    auto n = 0*dim.size();

                    for (auto col = 1 + 0*ncol; col < ncol; ++col, n = (n + 1) % dim.size()) {
                        rest.push_back(dim[n].convertSiToRaw(padding.get(col, row)));
                    }
                }

                paddedTable.addRecord(DeckRecord { std::move(recordItems) });
            }
        }

        // Original input table
        for (auto pgIx = 0*pvtgTable.size(); pgIx < pvtgTable.size(); ++pgIx) {
            auto recordItems = std::vector {
                createPvtgItemZero(pvtgTableInput),
                createPvtgItemOne (pvtgTableInput)
            };

            {
                auto& pg = recordItems.front();
                const auto& dim = pg.getActiveDimensions();
                pg.push_back(dim.front().convertSiToRaw(pvtgTable.getArgValue(pgIx)));
            }

            {
                auto& rest = recordItems.back();
                const auto& dim = rest.getActiveDimensions();

                const auto& pgTable = pvtgTable.getUnderSaturatedTable(pgIx);
                const auto nrow = pgTable.numRows();
                const auto ncol = pgTable.numColumns();

                for (auto row = 0*nrow; row < nrow; ++row) {
                    for (auto col = 0*ncol; col < ncol; ++col) {
                        rest.push_back(dim[col].convertSiToRaw(pgTable.get(col, row)));
                    }
                }
            }

            paddedTable.addRecord(DeckRecord { std::move(recordItems) });
        }

        // Resulting padded table holds values for just a single table/PVT
        // region, even if pvtgTableInput holds tables for multiple PVT
        // regions.
        return paddedTable;
    }
} // Anonymous namespace

PvtgTable::PvtgTable(const DeckKeyword& keyword, std::size_t tableIdx)
    : PvtxTable("P")
{
    m_underSaturatedSchema.addColumn(ColumnSchema("RV", Table::STRICTLY_DECREASING, Table::DEFAULT_NONE));
    m_underSaturatedSchema.addColumn(ColumnSchema("BG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("MUG", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_saturatedSchema.addColumn(ColumnSchema("PG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("RV", Table::RANDOM, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("BG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("MUG", Table::RANDOM, Table::DEFAULT_LINEAR));

    // Run full table initialisation first.  The downside to this is that we
    // will end up throwing away and redoing that work if the table needs
    // padding at low pressure values.  On the other hand, the full table
    // initialisation procedure also checks consistency and replaces any
    // defaulted values which means we don't have to have special logic in
    // place to handle those complexities if the table does need padding.

    PvtxTable::init(keyword, tableIdx);

    if (this->size() <= 1) {
        // At most a single pressure node in the input PVTG data.  There is
        // not enough information to perform table padding, even if it might
        // be needed.  We might for instance be running in the context of a
        // unit test with incomplete data or the input might just be very
        // sparse.  In any case we can't perform table padding so just
        // return here.
        return;
    }

    if (const auto tablePadding = LowPressureGasTablePadding { WetGasTable { *this } };
        tablePadding.inputNeedsPadding())
    {
        // Note: The padded PVTG table holds values for a single table/PVT
        // region, even if 'keyword' holds tables for multiple PVT regions.
        // We therefore unconditionally pass '0' as the 'tableIdx' in this
        // case.  Moreover, PvtxTable::init() expects that both the outer
        // column and the array of undersaturated tables are empty, so clear
        // those here, once we've used their contents to form the padding
        // table.

        const auto paddedTable =
            paddedPVTGTable(tablePadding.padding(), keyword, *this);

        this->m_outerColumn = TableColumn { this->m_outerColumnSchema };
        this->m_underSaturatedTables.clear();

        PvtxTable::init(paddedTable, 0);
    }
}

PvtgTable
PvtgTable::serializationTestObject()
{
    PvtgTable result;
    static_cast<PvtxTable&>(result) = PvtxTable::serializationTestObject();

    return result;
}

bool
PvtgTable::operator==(const PvtgTable& data) const
{
    return static_cast<const PvtxTable&>(*this) == static_cast<const PvtxTable&>(data);
}

void PvtgTable::makeScaledUSatTableCopy(const std::size_t src,
                                        const std::size_t dest)
{
    assert (dest < src);
    assert (this->m_underSaturatedTables[dest].numRows() == 1);

    ::makeScaledUSatTableCopy("PVTG",
                              this->m_underSaturatedTables[src],
                              this->m_underSaturatedTables[dest]);
}

PvtgwTable::PvtgwTable(const DeckKeyword& keyword, const std::size_t tableIdx)
    : PvtxTable("P")
{
    m_underSaturatedSchema.addColumn(ColumnSchema("RW", Table::STRICTLY_DECREASING, Table::DEFAULT_NONE));
    m_underSaturatedSchema.addColumn(ColumnSchema("BG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("MUG", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_saturatedSchema.addColumn(ColumnSchema("PG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("RW", Table::RANDOM, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("BG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("MUG", Table::RANDOM, Table::DEFAULT_LINEAR));

    PvtxTable::init(keyword, tableIdx);
}

PvtgwTable
PvtgwTable::serializationTestObject()
{
    PvtgwTable result;
    static_cast<PvtxTable&>(result) = PvtxTable::serializationTestObject();

    return result;
}

bool
PvtgwTable::operator==(const PvtgwTable& data) const
{
    return static_cast<const PvtxTable&>(*this) == static_cast<const PvtxTable&>(data);
}

void PvtgwTable::makeScaledUSatTableCopy([[maybe_unused]] const std::size_t src,
                                         [[maybe_unused]] const std::size_t dest)
{}

PvtgwoTable::PvtgwoTable(const DeckKeyword& keyword, const std::size_t tableIdx)
    : PvtxTable("P")
{

    m_underSaturatedSchema.addColumn(ColumnSchema("RV", Table::STRICTLY_DECREASING, Table::DEFAULT_NONE));
    m_underSaturatedSchema.addColumn(ColumnSchema("RW", Table::STRICTLY_DECREASING, Table::DEFAULT_NONE));
    m_underSaturatedSchema.addColumn(ColumnSchema("BG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("MUG", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_saturatedSchema.addColumn(ColumnSchema("PG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("RV", Table::RANDOM, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("RW", Table::RANDOM, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("BG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("MUG", Table::RANDOM, Table::DEFAULT_LINEAR));

    PvtxTable::init(keyword, tableIdx);
}

PvtgwoTable
PvtgwoTable::serializationTestObject()
{
    PvtgwoTable result;
    static_cast<PvtxTable&>(result) = PvtxTable::serializationTestObject();

    return result;
}

bool
PvtgwoTable::operator==(const PvtgwoTable& data) const
{
    return static_cast<const PvtxTable&>(*this) == static_cast<const PvtxTable&>(data);
}

void PvtgwoTable::makeScaledUSatTableCopy([[maybe_unused]] const std::size_t src,
                                          [[maybe_unused]] const std::size_t dest)
{}

namespace {
    DeckItem createPvtoItemZero(const DeckKeyword& pvtoTableInput)
    {
        return pvtoTableInput[0].getItem(0).emptyStructuralCopy();
    }

    DeckItem createPvtoItemOne(const DeckKeyword& pvtoTableInput)
    {
        return pvtoTableInput[0].getItem(1).emptyStructuralCopy();
    }

    DeckKeyword paddedPVTOTable(const SimpleTable& padding,
                                const DeckKeyword& pvtoTableInput,
                                const PvtoTable&   pvtoTable)
    {
        auto paddedTable = pvtoTableInput.emptyStructuralCopy();

        // Padding
        {
            const auto nrow = padding.numRows();
            const auto ncol = padding.numColumns();

            for (auto row = 0*nrow; row < nrow; ++row) {
                auto recordItems = std::vector {
                    createPvtoItemZero(pvtoTableInput),
                    createPvtoItemOne (pvtoTableInput)
                };

                {
                    auto& rs = recordItems.front();
                    const auto& dim = rs.getActiveDimensions();
                    rs.push_back(dim.front().convertSiToRaw(padding.get(0, row)));
                }

                {
                    auto& rest = recordItems.back();
                    const auto& dim = rest.getActiveDimensions();
                    auto n = 0*dim.size();

                    for (auto col = 1 + 0*ncol; col < ncol; ++col, n = (n + 1) % dim.size()) {
                        rest.push_back(dim[n].convertSiToRaw(padding.get(col, row)));
                    }
                }

                paddedTable.addRecord(DeckRecord { std::move(recordItems) });
            }
        }

        // Original input table
        for (auto rsIx = 0*pvtoTable.size(); rsIx < pvtoTable.size(); ++rsIx) {
            auto recordItems = std::vector {
                createPvtoItemZero(pvtoTableInput),
                createPvtoItemOne (pvtoTableInput)
            };

            {
                auto& rs = recordItems.front();
                const auto& dim = rs.getActiveDimensions();
                rs.push_back(dim.front().convertSiToRaw(pvtoTable.getArgValue(rsIx)));
            }

            {
                auto& rest = recordItems.back();
                const auto& dim = rest.getActiveDimensions();

                const auto& rsTable = pvtoTable.getUnderSaturatedTable(rsIx);
                const auto nrow = rsTable.numRows();
                const auto ncol = rsTable.numColumns();

                for (auto row = 0*nrow; row < nrow; ++row) {
                    for (auto col = 0*ncol; col < ncol; ++col) {
                        rest.push_back(dim[col].convertSiToRaw(rsTable.get(col, row)));
                    }
                }
            }

            paddedTable.addRecord(DeckRecord { std::move(recordItems) });
        }

        // Resulting padded table holds values for just a single table/PVT
        // region, even if pvtoTableInput holds tables for multiple PVT
        // regions.
        return paddedTable;
    }
} // Anonymous namespace

PvtoTable::PvtoTable(const DeckKeyword& keyword, const std::size_t tableIdx)
    : PvtxTable("RS")
{
    m_underSaturatedSchema.addColumn(ColumnSchema("P", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_underSaturatedSchema.addColumn(ColumnSchema("BO", Table::STRICTLY_DECREASING, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("MU", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_saturatedSchema.addColumn(ColumnSchema("RS", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("P", Table::RANDOM, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("BO", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("MU", Table::RANDOM, Table::DEFAULT_LINEAR));

    // Run full table initialisation first.  The downside to this is that we
    // will end up throwing away and redoing that work if the table needs
    // padding at low pressure values.  On the other hand, the full table
    // initialisation procedure also checks consistency and replaces any
    // defaulted values which means we don't have to have special logic in
    // place to handle those complexities if the table does need padding.

    PvtxTable::init(keyword, tableIdx);

    if (this->size() <= 1) {
        // At most a single Rs node in the input PVTO data.  There is not
        // enough information to perform table padding, even if it might be
        // needed.  We might for instance be running in the context of a
        // unit test with incomplete data or the input might just be very
        // sparse.  In any case we can't perform table padding so just
        // return here.
        return;
    }

    if (const auto tablePadding = LowPressureOilTablePadding { *this };
        tablePadding.inputNeedsPadding())
    {
        // Note: The padded PVTO table holds values for a single table/PVT
        // region, even if 'keyword' holds tables for multiple PVT regions.
        // We therefore unconditionally pass '0' as the 'tableIdx' in this
        // case.  Moreover, PvtxTable::init() expects that both the outer
        // column and the array of undersaturated tables are empty, so clear
        // those here, once we've used their contents to form the padding
        // table.

        const auto paddedTable =
            paddedPVTOTable(tablePadding.padding(), keyword, *this);

        this->m_outerColumn = TableColumn { this->m_outerColumnSchema };
        this->m_underSaturatedTables.clear();

        PvtxTable::init(paddedTable, 0);
    }
}

PvtoTable
PvtoTable::serializationTestObject()
{
    PvtoTable result;
    static_cast<PvtxTable&>(result) = PvtxTable::serializationTestObject();

    return result;
}

bool
PvtoTable::operator==(const PvtoTable& data) const
{
    return static_cast<const PvtxTable&>(*this) == static_cast<const PvtxTable&>(data);
}

std::vector<PvtoTable::FlippedFVF>
PvtoTable::nonMonotonicSaturatedFVF() const
{
    auto nonmonoFVF = std::vector<FlippedFVF> {};

    const auto& Rs = this->m_saturatedTable.getColumn("RS");
    const auto& Bo = this->m_saturatedTable.getColumn("BO");

    const auto nrec = Rs.size();
    for (auto rec = 1 + 0 * nrec; rec < nrec; ++rec) {
        if (Bo[rec] > Bo[rec - 1]) {
            // Normal case, Bo increases monotonically.
            continue;
        }

        auto& flip = nonmonoFVF.emplace_back();

        flip.i = rec;
        flip.Rs[0] = Rs[rec - 1];
        flip.Rs[1] = Rs[rec];
        flip.Bo[0] = Bo[rec - 1];
        flip.Bo[1] = Bo[rec];
    }

    return nonmonoFVF;
}

void PvtoTable::makeScaledUSatTableCopy(const std::size_t src,
                                        const std::size_t dest)
{
    assert (dest < src);
    assert (this->m_underSaturatedTables[dest].numRows() == 1);

    ::makeScaledUSatTableCopy("PVTO",
                              this->m_underSaturatedTables[src],
                              this->m_underSaturatedTables[dest]);
}

PvtsolTable::PvtsolTable(const DeckKeyword& keyword, const std::size_t tableIdx)
    : PvtxTable("ZCO2")
{
    m_underSaturatedSchema.addColumn(ColumnSchema("P", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_underSaturatedSchema.addColumn(ColumnSchema("B_O", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("B_G", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("RS", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("RV", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("XVOL", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("YVOL", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("MU_O", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_underSaturatedSchema.addColumn(ColumnSchema("MU_G", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_saturatedSchema.addColumn(ColumnSchema("ZCO2", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("P", Table::INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("B_O", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("B_G", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("RS", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("RV", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("XVOL", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("YVOL", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("MU_O", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_saturatedSchema.addColumn(ColumnSchema("MU_G", Table::RANDOM, Table::DEFAULT_LINEAR));

    PvtxTable::init(keyword, tableIdx);
}

PvtsolTable
PvtsolTable::serializationTestObject()
{
    PvtsolTable result;
    static_cast<PvtxTable&>(result) = PvtxTable::serializationTestObject();

    return result;
}

bool
PvtsolTable::operator==(const PvtsolTable& data) const
{
    return static_cast<const PvtxTable&>(*this) == static_cast<const PvtxTable&>(data);
}

void PvtsolTable::makeScaledUSatTableCopy([[maybe_unused]] const std::size_t src,
                                          [[maybe_unused]] const std::size_t dest)
{}

RwgsaltTable::RwgsaltTable(const DeckKeyword& keyword, size_t tableIdx)
    : PvtxTable("P")
{
    m_underSaturatedSchema.addColumn(ColumnSchema("C_SALT", Table::INCREASING, Table::DEFAULT_NONE));
    m_underSaturatedSchema.addColumn(ColumnSchema("RVW", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_saturatedSchema.addColumn(ColumnSchema("PG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("C_SALT", Table::INCREASING, Table::DEFAULT_NONE));
    m_saturatedSchema.addColumn(ColumnSchema("RVW", Table::RANDOM, Table::DEFAULT_LINEAR));

    PvtxTable::init(keyword, tableIdx);
}

RwgsaltTable
RwgsaltTable::serializationTestObject()
{
    RwgsaltTable result;
    static_cast<PvtxTable&>(result) = PvtxTable::serializationTestObject();

    return result;
}

bool
RwgsaltTable::operator==(const RwgsaltTable& data) const
{
    return static_cast<const PvtxTable&>(*this) == static_cast<const PvtxTable&>(data);
}

void RwgsaltTable::makeScaledUSatTableCopy([[maybe_unused]] const std::size_t src,
                                           [[maybe_unused]] const std::size_t dest)
{}

SpecheatTable::SpecheatTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("TEMPERATURE", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("CV_OIL", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("CV_WATER", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("CV_GAS", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("SPECHEAT", item, tableID);
}

const TableColumn&
SpecheatTable::getTemperatureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SpecheatTable::getCvOilColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SpecheatTable::getCvWaterColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
SpecheatTable::getCvGasColumn() const
{
    return SimpleTable::getColumn(3);
}

SpecrockTable::SpecrockTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("TEMPERATURE", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("CV_ROCK", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("SPEROCK", item, tableID);
}

const TableColumn&
SpecrockTable::getTemperatureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SpecrockTable::getCvRockColumn() const
{
    return SimpleTable::getColumn(1);
}

SwofTable::SwofTable(const DeckItem& item, const bool jfunc, const int tableID)
{

    m_schema.addColumn(ColumnSchema("SW", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRW", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROW", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("PCOW", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_jfunc = jfunc;
    SimpleTable::init("SWOF", item, tableID);
}

const TableColumn&
SwofTable::getSwColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SwofTable::getKrwColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SwofTable::getKrowColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
SwofTable::getPcowColumn() const
{
    SimpleTable::assertJFuncPressure(false);
    return SimpleTable::getColumn(3);
}

const TableColumn&
SwofTable::getJFuncColumn() const
{
    SimpleTable::assertJFuncPressure(true);
    return SimpleTable::getColumn(3);
}

SgwfnTable::SgwfnTable(const DeckItem& item, const int tableID)
{

    m_schema.addColumn(ColumnSchema("SG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KRGW", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("PCGW", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("SGWFN", item, tableID);
}

const TableColumn&
SgwfnTable::getSgColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SgwfnTable::getKrgColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SgwfnTable::getKrgwColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
SgwfnTable::getPcgwColumn() const
{
    return SimpleTable::getColumn(3);
}

SgofTable::SgofTable(const DeckItem& item, const bool jfunc, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("PCOG", Table::RANDOM, Table::DEFAULT_LINEAR));

    m_jfunc = jfunc;
    SimpleTable::init("SGOF", item, tableID);
}

const TableColumn&
SgofTable::getSgColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SgofTable::getKrgColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SgofTable::getKrogColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
SgofTable::getPcogColumn() const
{
    SimpleTable::assertJFuncPressure(false);
    return SimpleTable::getColumn(3);
}

const TableColumn&
SgofTable::getJFuncColumn() const
{
    SimpleTable::assertJFuncPressure(true);
    return SimpleTable::getColumn(3);
}

SlgofTable::SlgofTable(const DeckItem& item, const bool jfunc, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SL", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRG", Table::DECREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROG", Table::INCREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("PCOG", Table::DECREASING, Table::DEFAULT_LINEAR));

    m_jfunc = jfunc;
    SimpleTable::init("SLGOF", item, tableID);

    if (getSlColumn().back() != 1.0) {
        throw std::invalid_argument("The last saturation of the SLGOF keyword must be 1!");
    }
}

const TableColumn&
SlgofTable::getSlColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SlgofTable::getKrgColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SlgofTable::getKrogColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
SlgofTable::getPcogColumn() const
{
    SimpleTable::assertJFuncPressure(false);
    return SimpleTable::getColumn(3);
}

const TableColumn&
SlgofTable::getJFuncColumn() const
{
    SimpleTable::assertJFuncPressure(true);
    return SimpleTable::getColumn(3);
}

Sof2Table::Sof2Table(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SO", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRO", Table::INCREASING, Table::DEFAULT_LINEAR));

    SimpleTable::init("SOF2", item, tableID);
}

const TableColumn&
Sof2Table::getSoColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
Sof2Table::getKroColumn() const
{
    return SimpleTable::getColumn(1);
}

Sof3Table::Sof3Table(const DeckItem& item, const int tableID)
{

    m_schema.addColumn(ColumnSchema("SO", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KROW", Table::INCREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROG", Table::INCREASING, Table::DEFAULT_LINEAR));

    SimpleTable::init("SOF3", item, tableID);
}


const TableColumn&
Sof3Table::getSoColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
Sof3Table::getKrowColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
Sof3Table::getKrogColumn() const
{
    return SimpleTable::getColumn(2);
}

namespace {

    DeckItem paddedPVDGTable(const SimpleTable& padding,
                             const DeckItem&    pvdgTableInput,
                             const PvdgTable&   pvdgTable)
    {
        auto paddedTable = pvdgTableInput.emptyStructuralCopy();

        auto addTableValue = [&paddedTable,
                              &dim = pvdgTableInput.getActiveDimensions(),
                              n = std::size_t{0}]
            (const double value) mutable
        {
            paddedTable.push_back(dim[n].convertSiToRaw(value));
            n = (n + 1) % dim.size();
        };

        // Padding
        {
            const auto columns = std::array {
                &padding.getColumn("PG"),
                &padding.getColumn("BG"),
                &padding.getColumn("MUG"),
            };

            const auto nrow = padding.numRows();
            for (auto row = 0*nrow; row < nrow; ++row) {
                for (auto* column : columns) {
                    addTableValue((*column)[row]);
                }
            }
        }

        // Original table
        {
            const auto nrow = pvdgTable.numRows();
            const auto ncol = pvdgTable.numColumns();
            for (auto row = 0*nrow; row < nrow; ++row) {
                for (auto col = 0*ncol; col < ncol; ++col) {
                    // Yes, argument order is  (col, row)
                    addTableValue(pvdgTable.get(col, row));
                }
            }
        }

        return paddedTable;
    }

} // Anonymous namespace

PvdgTable::PvdgTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("P", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("BG", Table::STRICTLY_DECREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("MUG", Table::INCREASING, Table::DEFAULT_LINEAR));

    // Run full table initialisation first.  The downside to this is that we
    // will end up throwing away and redoing that work if the table needs
    // padding at low pressure values.  On the other hand, the full table
    // initialisation procedure also checks consistency and replaces any
    // defaulted values which means we don't have to have special logic in
    // place to handle those complexities if the table does need padding.
    const auto tableName = std::string { "PVDG" };

    SimpleTable::init(tableName, item, tableID);

    if (this->numRows() <= 1) {
        // At most a single pressure node in the input PVDG data.  There is
        // not enough information to perform table padding, even if it might
        // be needed.  We might for instance be running in the context of a
        // unit test with incomplete data or the input might just be very
        // sparse.  In any case we can't perform table padding so just
        // return here.
        return;
    }

    if (const auto tablePadding = LowPressureGasTablePadding { DryGasTable { *this } };
        tablePadding.inputNeedsPadding())
    {
        SimpleTable::init(tableName, paddedPVDGTable(tablePadding.padding(), item, *this), tableID);
    }
}

const TableColumn&
PvdgTable::getPressureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PvdgTable::getFormationFactorColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
PvdgTable::getViscosityColumn() const
{
    return SimpleTable::getColumn(2);
}

PvdoTable::PvdoTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("P", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("BO", Table::STRICTLY_DECREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("MUO", Table::INCREASING, Table::DEFAULT_LINEAR));

    SimpleTable::init("PVDO", item, tableID);
}

const TableColumn&
PvdoTable::getPressureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PvdoTable::getFormationFactorColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
PvdoTable::getViscosityColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
RsconstTable::getRsColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
RsconstTable::getPbubColumn() const
{
    return SimpleTable::getColumn(1);
}

SwfnTable::SwfnTable(const DeckItem& item, const bool jfunc, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SW", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRW", Table::INCREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("PCOW", Table::DECREASING, Table::DEFAULT_LINEAR));

    m_jfunc = jfunc;
    SimpleTable::init("SWFN", item, tableID);
}

const TableColumn&
SwfnTable::getSwColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SwfnTable::getKrwColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SwfnTable::getPcowColumn() const
{
    SimpleTable::assertJFuncPressure(false);
    return SimpleTable::getColumn(2);
}

const TableColumn&
SwfnTable::getJFuncColumn() const
{
    SimpleTable::assertJFuncPressure(true);
    return SimpleTable::getColumn(2);
}


SgfnTable::SgfnTable(const DeckItem& item, const bool jfunc, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRG", Table::INCREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("PCOG", Table::INCREASING, Table::DEFAULT_LINEAR));

    m_jfunc = jfunc;
    SimpleTable::init("SGFN", item, tableID);
}


const TableColumn&
SgfnTable::getSgColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SgfnTable::getKrgColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SgfnTable::getPcogColumn() const
{
    SimpleTable::assertJFuncPressure(false);
    return SimpleTable::getColumn(2);
}

const TableColumn&
SgfnTable::getJFuncColumn() const
{
    SimpleTable::assertJFuncPressure(true);
    return SimpleTable::getColumn(2);
}

GsfTable::GsfTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SG", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRG", Table::INCREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("PCGW", Table::INCREASING, Table::DEFAULT_LINEAR));

    SimpleTable::init("GSF", item, tableID);
}


const TableColumn&
GsfTable::getSgColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
GsfTable::getKrgColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
GsfTable::getPcgwColumn() const
{
    return SimpleTable::getColumn(2);
}

WsfTable::WsfTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SW", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRW", Table::INCREASING, Table::DEFAULT_LINEAR));

    SimpleTable::init("WSF", item, tableID);
}


const TableColumn&
WsfTable::getSwColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
WsfTable::getKrwColumn() const
{
    return SimpleTable::getColumn(1);
}

SsfnTable::SsfnTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SolventFraction", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("GasRelPermMultiplier", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("SolventRelPermMultiplier", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));

    SimpleTable::init("SSFN", item, tableID);
}

const TableColumn&
SsfnTable::getSolventFractionColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SsfnTable::getGasRelPermMultiplierColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
SsfnTable::getSolventRelPermMultiplierColumn() const
{
    return SimpleTable::getColumn(2);
}

PvdsTable::PvdsTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("P", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("BG", Table::STRICTLY_DECREASING, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("MUG", Table::INCREASING, Table::DEFAULT_LINEAR));

    SimpleTable::init("PVDS", item, tableID);
}

const TableColumn&
PvdsTable::getPressureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PvdsTable::getFormationFactorColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
PvdsTable::getViscosityColumn() const
{
    return SimpleTable::getColumn(2);
}

PlyadsTable::PlyadsTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("PolymerConcentration", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("AdsorbedPolymer", Table::INCREASING, Table::DEFAULT_NONE));

    SimpleTable::init("PLYADS", item, tableID);
}


const TableColumn&
PlyadsTable::getPolymerConcentrationColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PlyadsTable::getAdsorbedPolymerColumn() const
{
    return SimpleTable::getColumn(1);
}

FoamadsTable::FoamadsTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("FoamConcentration", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("AdsorbedFoam", Table::INCREASING, Table::DEFAULT_NONE));

    SimpleTable::init("FOAMADS", item, tableID);
}

const TableColumn&
FoamadsTable::getFoamConcentrationColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
FoamadsTable::getAdsorbedFoamColumn() const
{
    return SimpleTable::getColumn(1);
}

FoammobTable::FoammobTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("FoamConcentration", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("MobilityMultiplier", Table::DECREASING, Table::DEFAULT_NONE));

    SimpleTable::init("FOAMMOB", item, tableID);
}

const TableColumn&
FoammobTable::getFoamConcentrationColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
FoammobTable::getMobilityMultiplierColumn() const
{
    return SimpleTable::getColumn(1);
}

PlymaxTable::PlymaxTable(const DeckRecord& record)
{
    m_schema.addColumn(ColumnSchema("C_POLYMER", Table::RANDOM, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("C_POLYMER_MAX", Table::RANDOM, Table::DEFAULT_NONE));

    addColumns();
    for (std::size_t colIdx = 0; colIdx < record.size(); colIdx++) {
        auto& column = getColumn(colIdx);

        column.addValue(record.getItem(colIdx).getSIDouble(0), "PLYMAX");
    }
}

RsconstTable::RsconstTable(const DeckRecord& record)
{
    m_schema.addColumn(ColumnSchema("RS", Table::RANDOM, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PBUB", Table::RANDOM, Table::DEFAULT_NONE));

    addColumns();

    // RSCONST has two items - get them by index
    const auto& rsItem = record.getItem(0);
    const auto& pbItem = record.getItem(1);

    auto& rsColumn = getColumn(0);
    auto& pbColumn = getColumn(1);

    rsColumn.addValue(rsItem.getSIDouble(0), "RSCONST");
    pbColumn.addValue(pbItem.getSIDouble(0), "RSCONST");
}

const TableColumn&
PlymaxTable::getPolymerConcentrationColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PlymaxTable::getMaxPolymerConcentrationColumn() const
{
    return SimpleTable::getColumn(1);
}

PlyrockTable::PlyrockTable(const DeckRecord& record)
{
    m_schema.addColumn(ColumnSchema("DeadPoreVolume", Table::RANDOM, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("ResidualResistanceFactor", Table::RANDOM, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("RockDensityFactor", Table::RANDOM, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("AdsorbtionIndex", Table::RANDOM, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("MaxAdsorbtion", Table::RANDOM, Table::DEFAULT_NONE));

    addColumns();
    for (std::size_t colIdx = 0; colIdx < record.size(); colIdx++) {
        auto& column = getColumn(colIdx);

        column.addValue(record.getItem(colIdx).getSIDouble(0), "PLYROCK");
    }
}

const TableColumn&
PlyrockTable::getDeadPoreVolumeColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PlyrockTable::getResidualResistanceFactorColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
PlyrockTable::getRockDensityFactorColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
PlyrockTable::getAdsorbtionIndexColumn() const
{
    return SimpleTable::getColumn(3);
}

const TableColumn&
PlyrockTable::getMaxAdsorbtionColumn() const
{
    return SimpleTable::getColumn(4);
}

PlyviscTable::PlyviscTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("PolymerConcentration", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("ViscosityMultiplier", Table::INCREASING, Table::DEFAULT_NONE));
    SimpleTable::init("PLYVISC", item, tableID);
}

const TableColumn&
PlyviscTable::getPolymerConcentrationColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PlyviscTable::getViscosityMultiplierColumn() const
{
    return SimpleTable::getColumn(1);
}

PlydhflfTable::PlydhflfTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("Temperature", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PolymerHalflife", Table::STRICTLY_DECREASING, Table::DEFAULT_NONE));

    SimpleTable::init("PLYDHFLFT", item, tableID);
}

const TableColumn&
PlydhflfTable::getTemperatureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PlydhflfTable::getPolymerHalflifeColumn() const
{
    return SimpleTable::getColumn(1);
}

PlyshlogTable::PlyshlogTable(const DeckRecord& indexRecord, const DeckRecord& dataRecord)
{

    {
        const auto& item = indexRecord.getItem<ParserKeywords::PLYSHLOG::REF_POLYMER_CONCENTRATION>();
        setRefPolymerConcentration(item.get<double>(0));
    }

    {
        const auto& item = indexRecord.getItem<ParserKeywords::PLYSHLOG::REF_SALINITY>();
        if (item.hasValue(0)) {
            setHasRefSalinity(true);
            setRefSalinity(item.get<double>(0));
        } else
            setHasRefSalinity(false);
    }

    {
        const auto& item = indexRecord.getItem<ParserKeywords::PLYSHLOG::REF_TEMPERATURE>();
        if (item.hasValue(0)) {
            setHasRefTemperature(true);
            setRefTemperature(item.get<double>(0));
        } else
            setHasRefTemperature(false);
    }

    m_schema.addColumn(ColumnSchema("WaterVelocity", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("ShearMultiplier", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("PLYSHLOG", dataRecord.getItem<ParserKeywords::PLYSHLOG::DATA>(), 1);
}

PlyshlogTable
PlyshlogTable::serializationTestObject()
{
    PlyshlogTable result;
    static_cast<SimpleTable&>(result) = SimpleTable::serializationTestObject();
    result.m_refPolymerConcentration = 1.0;
    result.m_refSalinity = 2.0;
    result.m_refTemperature = 3.0;
    result.m_hasRefSalinity = true;
    result.m_hasRefTemperature = true;

    return result;
}

double
PlyshlogTable::getRefPolymerConcentration() const
{
    return m_refPolymerConcentration;
}
double
PlyshlogTable::getRefSalinity() const
{
    return m_refSalinity;
}

double
PlyshlogTable::getRefTemperature() const
{
    return m_refTemperature;
}

void
PlyshlogTable::setRefPolymerConcentration(const double refPlymerConcentration)
{
    m_refPolymerConcentration = refPlymerConcentration;
}

void
PlyshlogTable::setRefSalinity(const double refSalinity)
{
    m_refSalinity = refSalinity;
}

void
PlyshlogTable::setRefTemperature(const double refTemperature)
{
    m_refTemperature = refTemperature;
}

bool
PlyshlogTable::hasRefSalinity() const
{
    return m_hasRefSalinity;
}

bool
PlyshlogTable::hasRefTemperature() const
{
    return m_hasRefTemperature;
}

void
PlyshlogTable::setHasRefSalinity(const bool has)
{
    m_hasRefSalinity = has;
}

void
PlyshlogTable::setHasRefTemperature(const bool has)
{
    m_hasRefTemperature = has;
}

const TableColumn&
PlyshlogTable::getWaterVelocityColumn() const
{
    return getColumn(0);
}

const TableColumn&
PlyshlogTable::getShearMultiplierColumn() const
{
    return getColumn(1);
}

bool
PlyshlogTable::operator==(const PlyshlogTable& data) const
{
    return this->SimpleTable::operator==(data) && m_refPolymerConcentration == data.m_refPolymerConcentration
        && m_refSalinity == data.m_refSalinity && m_refTemperature == data.m_refTemperature
        && m_hasRefSalinity == data.m_hasRefSalinity && m_hasRefTemperature == data.m_hasRefTemperature;
}

OilvisctTable::OilvisctTable(const DeckItem& item, const int tableID)
{

    m_schema.addColumn(ColumnSchema("Temperature", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("Viscosity", Table::DECREASING, Table::DEFAULT_NONE));
    SimpleTable::init("OILVISCT", item, tableID);
}

const TableColumn&
OilvisctTable::getTemperatureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
OilvisctTable::getOilViscosityColumn() const
{
    return SimpleTable::getColumn(1);
}

WatvisctTable::WatvisctTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("Temperature", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("Viscosity", Table::DECREASING, Table::DEFAULT_NONE));

    SimpleTable::init("WATVISCT", item, tableID);
}

const TableColumn&
WatvisctTable::getTemperatureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
WatvisctTable::getWaterViscosityColumn() const
{
    return SimpleTable::getColumn(1);
}

GasvisctTable::GasvisctTable(const DeckItem& item, const int tableID)
{

    m_schema.addColumn(ColumnSchema("Temperature", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("Viscosity", Table::RANDOM, Table::DEFAULT_NONE));
    SimpleTable::init("GASVISCT", item, tableID);
}

const TableColumn&
GasvisctTable::getTemperatureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
GasvisctTable::getGasViscosityColumn() const
{
    return SimpleTable::getColumn(1);
}

RtempvdTable::RtempvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("Depth", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("Temperature", Table::RANDOM, Table::DEFAULT_NONE));
    SimpleTable::init("RTEMPVD", item, tableID);
}

const TableColumn&
RtempvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}


const TableColumn&
RtempvdTable::getTemperatureColumn() const
{
    return SimpleTable::getColumn(1);
}

RocktabTable::RocktabTable(const DeckItem& item, bool isDirectional, bool hasStressOption,
                            const int tableID)
    : m_isDirectional(isDirectional)
{

    Table::ColumnOrderEnum POOrder;

    if (!hasStressOption)
        POOrder = Table::STRICTLY_INCREASING;
    else
        POOrder = Table::STRICTLY_DECREASING;

    m_schema.addColumn(ColumnSchema("PO", POOrder, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PV_MULT", Table::RANDOM, Table::DEFAULT_LINEAR));

    if (isDirectional) {
        m_schema.addColumn(ColumnSchema("PV_MULT_TRANX", Table::RANDOM, Table::DEFAULT_LINEAR));
        m_schema.addColumn(ColumnSchema("PV_MULT_TRANY", Table::RANDOM, Table::DEFAULT_LINEAR));
        m_schema.addColumn(ColumnSchema("PV_MULT_TRANZ", Table::RANDOM, Table::DEFAULT_LINEAR));
    } else
        m_schema.addColumn(ColumnSchema("PV_MULT_TRAN", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("ROCKTAB", item, tableID);
}

RocktabTable
RocktabTable::serializationTestObject()
{
    RocktabTable result;
    static_cast<SimpleTable&>(result) = Opm::SimpleTable::serializationTestObject();
    result.m_isDirectional = true;

    return result;
}

const TableColumn&
RocktabTable::getPressureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
RocktabTable::getPoreVolumeMultiplierColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
RocktabTable::getTransmissibilityMultiplierColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
RocktabTable::getTransmissibilityMultiplierXColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
RocktabTable::getTransmissibilityMultiplierYColumn() const
{
    if (!m_isDirectional)
        return SimpleTable::getColumn(2);
    return SimpleTable::getColumn(3);
}

const TableColumn&
RocktabTable::getTransmissibilityMultiplierZColumn() const
{
    if (!m_isDirectional)
        return SimpleTable::getColumn(2);
    return SimpleTable::getColumn(4);
}

bool
RocktabTable::operator==(const RocktabTable& data) const
{
    return this->SimpleTable::operator==(data) && m_isDirectional == data.m_isDirectional;
}

namespace {
    // Column layout shared by every ROCKTABH elastic curve as well as the
    // derived deflation/dilation curves: PO (pressure) must be strictly
    // monotonic - increasing, or decreasing under the STRESS option - while
    // the two multiplier columns are unconstrained (matches RocktabTable's
    // own, non-directional schema).
    //
    // The dilation curve is built with enforceOrder=false: Flow never reads
    // it, and the elastic curves of a real model commonly all end at the same
    // maximum pressure, which a strict ordering would reject.
    TableSchema rocktabhSchema(bool hasStressOption, bool enforceOrder = true)
    {
        TableSchema schema;
        const auto poOrder = !enforceOrder ? Table::RANDOM
            : hasStressOption ? Table::STRICTLY_DECREASING : Table::STRICTLY_INCREASING;
        schema.addColumn(ColumnSchema("PO", poOrder, Table::DEFAULT_NONE));
        schema.addColumn(ColumnSchema("PV_MULT", Table::RANDOM, Table::DEFAULT_LINEAR));
        schema.addColumn(ColumnSchema("PV_MULT_TRAN", Table::RANDOM, Table::DEFAULT_LINEAR));
        return schema;
    }
}

RocktabhTable::RocktabhTable(const DeckKeyword& keyword,
                              const std::size_t  firstRecord,
                              const std::size_t  lastRecord,
                              bool               hasStressOption,
                              const int          tableID)
    : m_deflationCurve(rocktabhSchema(hasStressOption))
    , m_dilationCurve(rocktabhSchema(hasStressOption, false))
{
    // Directional ROCKTABH (RKTRMDIR, 5 columns) is rejected by the caller
    // before this constructor runs, so the layout here is always (PRESS,
    // PORV MULT, TRAN MULT), matching rocktabhSchema() above.
    //
    // Everything below can throw a plain (location-less) exception straight
    // out of SimpleTable: item.data_size() not a multiple of the column
    // count, or a PO value breaking the schema's monotonicity - within a
    // curve when building an elastic curve itself, or across curves when
    // appending each curve's first/last row to the deflation/dilation
    // curves, which share that same schema. All of that is caught below and
    // rethrown as one consistently-worded, location-aware OpmInputError.
    std::size_t curveIdx = 0;
    try {
        for (std::size_t recordIdx = firstRecord; recordIdx < lastRecord; ++recordIdx, ++curveIdx) {
            const auto& item = keyword.getRecord(recordIdx).getItem(0);

            this->m_elasticCurves.emplace_back(rocktabhSchema(hasStressOption), "ROCKTABH", item, tableID);
            const auto& curve = this->m_elasticCurves.back();

            if (curve.numRows() < 2) {
                throw std::invalid_argument {
                    "each elastic curve must contain at least two rows"
                };
            }

            // The first/last row of this curve become the next point on the
            // deflation/dilation curves.
            const auto ncol = curve.numColumns();
            std::vector<double> firstRow(ncol);
            std::vector<double> lastRow(ncol);
            for (std::size_t col = 0; col < ncol; ++col) {
                const auto& column = curve.getColumn(col);
                firstRow[col] = column[0];
                lastRow[col]  = column[curve.numRows() - 1];
            }
            this->m_deflationCurve.addRow(firstRow, "ROCKTABH");
            this->m_dilationCurve.addRow(lastRow, "ROCKTABH");
        }

        if (this->m_elasticCurves.size() < 2) {
            throw std::invalid_argument {
                "at least two elastic curves (pressure reversals) are required "
                "for rock compaction hysteresis to be interpolated"
            };
        }
    }
    catch (const std::exception& e) {
        throw OpmInputError {
            // curveIdx has run past the last record only for the table-level
            // checks after the loop, which are not about any one curve.
            curveIdx < lastRecord - firstRecord
                ? fmt::format("For table ROCKTABH with ID {}, elastic curve {}: {}",
                              tableID + 1, curveIdx + 1, e.what())
                : fmt::format("For table ROCKTABH with ID {}: {}", tableID + 1, e.what()),
            keyword.location()
        };
    }
}

RocktabhTable
RocktabhTable::serializationTestObject()
{
    RocktabhTable result;
    result.m_elasticCurves = {SimpleTable::serializationTestObject(), SimpleTable::serializationTestObject()};
    result.m_deflationCurve = SimpleTable::serializationTestObject();
    result.m_dilationCurve = SimpleTable::serializationTestObject();

    return result;
}

std::size_t RocktabhTable::numElasticCurves() const
{
    return m_elasticCurves.size();
}

const SimpleTable& RocktabhTable::elasticCurve(std::size_t curveIdx) const
{
    return m_elasticCurves.at(curveIdx);
}

const SimpleTable& RocktabhTable::deflationCurve() const
{
    return m_deflationCurve;
}

const SimpleTable& RocktabhTable::dilationCurve() const
{
    return m_dilationCurve;
}

bool
RocktabhTable::operator==(const RocktabhTable& data) const
{
    return this->m_elasticCurves == data.m_elasticCurves
        && this->m_deflationCurve == data.m_deflationCurve
        && this->m_dilationCurve == data.m_dilationCurve;
}

RsvdTable::RsvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("RS", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("RSVD", item, tableID);
}

const TableColumn&
RsvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
RsvdTable::getRsColumn() const
{
    return SimpleTable::getColumn(1);
}

RvvdTable::RvvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("RV", Table::RANDOM, Table::DEFAULT_LINEAR));
    SimpleTable::init("RVVD", item, tableID);
}

const TableColumn&
RvvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
RvvdTable::getRvColumn() const
{
    return SimpleTable::getColumn(1);
}

RvwvdTable::RvwvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("RVWVD", Table::RANDOM, Table::DEFAULT_LINEAR));
    SimpleTable::init("RVWVD", item, tableID);
}

const TableColumn&
RvwvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
RvwvdTable::getRvwvdColumn() const
{
    return SimpleTable::getColumn(1);
}

PbvdTable::PbvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PBUB", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("PBVD", item, tableID);
}

const TableColumn&
PbvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PbvdTable::getPbubColumn() const
{
    return SimpleTable::getColumn(1);
}

PdvdTable::PdvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PDEW", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("PDVD", item, tableID);
}

const TableColumn&
PdvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PdvdTable::getPdewColumn() const
{
    return SimpleTable::getColumn(1);
}

SaltvdTable::SaltvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("SALT", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("SALTVD", item, tableID);
}

const TableColumn&
SaltvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SaltvdTable::getSaltColumn() const
{
    return SimpleTable::getColumn(1);
}

SaltpvdTable::SaltpvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("SALTP", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("SALTPVD", item, tableID);
}

const TableColumn&
SaltpvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SaltpvdTable::getSaltpColumn() const
{
    return SimpleTable::getColumn(1);
}


SaltsolTable::SaltsolTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SALTSOLUBILITY", Table::RANDOM, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("SALTDENSITY", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("SALTSOL", item, tableID);
}

const TableColumn&
SaltsolTable::getSaltsolColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SaltsolTable::getSaltdenColumn() const
{
    return SimpleTable::getColumn(1);
}


PermfactTable::PermfactTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("POROSITYCHANGE", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PERMEABILITYMULTIPLIER", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("PERMFACT", item, tableID);
}

const TableColumn&
PermfactTable::getPorosityChangeColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PermfactTable::getPermeabilityMultiplierColumn() const
{
    return SimpleTable::getColumn(1);
}

PcfactTable::PcfactTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("POROSITYCHANGE", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PCMULTIPLIER", Table::RANDOM, Table::DEFAULT_NONE));

    SimpleTable::init("PCFACT", item, tableID);
}

const TableColumn&
PcfactTable::getPorosityChangeColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PcfactTable::getPcMultiplierColumn() const
{
    return SimpleTable::getColumn(1);
}

BiofilmTable::BiofilmTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DENSITY_BIOFILM", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("MICROBIAL_DEATH_RATE", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("MAXIMUM_GROWTH_RATE", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("HALF_VELOCITY_OXYGEN", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("YIELD_GROWTH_COEFFICIENT", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("OXYGEN_CONSUMPTION_FACTOR", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("MICROBIAL_ATTACHMENT_RATE", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("DETACHMENT_RATE", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("DETACHMENT_EXPONENT", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("MAXIMUM_UREA_UTILIZATION", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("HALF_VELOCITY_UREA", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("DENSITY_CALCITE", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("YIELD_UREA_TO_CALCITE_COEFFICIENT", Table::RANDOM, Table::DEFAULT_CONST));

    SimpleTable::init("BIOFPARA", item, tableID);
}

const TableColumn&
BiofilmTable::getDensityBiofilm() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
BiofilmTable::getMicrobialDeathRate() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
BiofilmTable::getMaximumGrowthRate() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
BiofilmTable::getHalfVelocityGrowth() const
{
    return SimpleTable::getColumn(3);
}

const TableColumn&
BiofilmTable::getYieldGrowthCoefficient() const
{
    return SimpleTable::getColumn(4);
}

const TableColumn&
BiofilmTable::getOxygenConsumptionFactor() const
{
    return SimpleTable::getColumn(5);
}

const TableColumn&
BiofilmTable::getMicrobialAttachmentRate() const
{
    return SimpleTable::getColumn(6);
}

const TableColumn&
BiofilmTable::getDetachmentRate() const
{
    return SimpleTable::getColumn(7);
}

const TableColumn&
BiofilmTable::getDetachmentExponent() const
{
    return SimpleTable::getColumn(8);
}

const TableColumn&
BiofilmTable::getMaximumUreaUtilization() const
{
    return SimpleTable::getColumn(9);
}

const TableColumn&
BiofilmTable::getHalfVelocityUrea() const
{
    return SimpleTable::getColumn(10);
}

const TableColumn&
BiofilmTable::getDensityCalcite() const
{
    return SimpleTable::getColumn(11);
}

const TableColumn&
BiofilmTable::getYieldUreaToCalciteCoefficient() const
{
    return SimpleTable::getColumn(12);
}

DiffMICPTable::DiffMICPTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("MICROBIAL_DIFFUSION", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("OXYGEN_DIFFUSION", Table::RANDOM, Table::DEFAULT_CONST));
    m_schema.addColumn(ColumnSchema("UREA_DIFFUSION", Table::RANDOM, Table::DEFAULT_CONST));

    SimpleTable::init("DIFFMICP", item, tableID);
}

const TableColumn&
DiffMICPTable::getMicrobialDiffusion() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
DiffMICPTable::getOxygenDiffusion() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
DiffMICPTable::getUreaDiffusion() const
{
    return SimpleTable::getColumn(2);
}

AqutabTable::AqutabTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("TD", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("PD", Table::RANDOM, Table::DEFAULT_LINEAR));
    SimpleTable::init("AQUTAB", item, tableID);
}

const TableColumn&
AqutabTable::getTimeColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
AqutabTable::getPressureColumn() const
{
    return SimpleTable::getColumn(1);
}

EnkrvdTable::EnkrvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRWMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KRGMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KRWCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KRGCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROCRITG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROCRITW", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("ENKRVD", item, tableID);
}

const TableColumn&
EnkrvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
EnkrvdTable::getKrwmaxColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
EnkrvdTable::getKrgmaxColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
EnkrvdTable::getKromaxColumn() const
{
    return SimpleTable::getColumn(3);
}

const TableColumn&
EnkrvdTable::getKrwcritColumn() const
{
    return SimpleTable::getColumn(4);
}

const TableColumn&
EnkrvdTable::getKrgcritColumn() const
{
    return SimpleTable::getColumn(5);
}

const TableColumn&
EnkrvdTable::getKrocritgColumn() const
{
    return SimpleTable::getColumn(6);
}

const TableColumn&
EnkrvdTable::getKrocritwColumn() const
{
    return SimpleTable::getColumn(7);
}

EnptvdTable::EnptvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("SWCO", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SWCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SWMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SGCO", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SGCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SGMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SOWCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SOGCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("ENPTVD", item, tableID);
}

const TableColumn&
EnptvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
EnptvdTable::getSwcoColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
EnptvdTable::getSwcritColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
EnptvdTable::getSwmaxColumn() const
{
    return SimpleTable::getColumn(3);
}

const TableColumn&
EnptvdTable::getSgcoColumn() const
{
    return SimpleTable::getColumn(4);
}

const TableColumn&
EnptvdTable::getSgcritColumn() const
{
    return SimpleTable::getColumn(5);
}

const TableColumn&
EnptvdTable::getSgmaxColumn() const
{
    return SimpleTable::getColumn(6);
}

const TableColumn&
EnptvdTable::getSowcritColumn() const
{
    return SimpleTable::getColumn(7);
}

const TableColumn&
EnptvdTable::getSogcritColumn() const
{
    return SimpleTable::getColumn(8);
}

ImkrvdTable::ImkrvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("KRWMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KRGMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KRWCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KRGCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROCRITG", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("KROCRITW", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("IMKRVD", item, tableID);
}

const TableColumn&
ImkrvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
ImkrvdTable::getKrwmaxColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
ImkrvdTable::getKrgmaxColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
ImkrvdTable::getKromaxColumn() const
{
    return SimpleTable::getColumn(3);
}

const TableColumn&
ImkrvdTable::getKrwcritColumn() const
{
    return SimpleTable::getColumn(4);
}

const TableColumn&
ImkrvdTable::getKrgcritColumn() const
{
    return SimpleTable::getColumn(5);
}

const TableColumn&
ImkrvdTable::getKrocritgColumn() const
{
    return SimpleTable::getColumn(6);
}

const TableColumn&
ImkrvdTable::getKrocritwColumn() const
{
    return SimpleTable::getColumn(7);
}


ImptvdTable::ImptvdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("SWCO", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SWCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SWMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SGCO", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SGCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SGMAX", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SOWCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));
    m_schema.addColumn(ColumnSchema("SOGCRIT", Table::RANDOM, Table::DEFAULT_LINEAR));

    SimpleTable::init("IMPVTD", item, tableID);
}

const TableColumn&
ImptvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
ImptvdTable::getSwcoColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
ImptvdTable::getSwcritColumn() const
{
    return SimpleTable::getColumn(2);
}

const TableColumn&
ImptvdTable::getSwmaxColumn() const
{
    return SimpleTable::getColumn(3);
}

const TableColumn&
ImptvdTable::getSgcoColumn() const
{
    return SimpleTable::getColumn(4);
}

const TableColumn&
ImptvdTable::getSgcritColumn() const
{
    return SimpleTable::getColumn(5);
}

const TableColumn&
ImptvdTable::getSgmaxColumn() const
{
    return SimpleTable::getColumn(6);
}

const TableColumn&
ImptvdTable::getSowcritColumn() const
{
    return SimpleTable::getColumn(7);
}

const TableColumn&
ImptvdTable::getSogcritColumn() const
{
    return SimpleTable::getColumn(8);
}

SorwmisTable::SorwmisTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("WaterSaturation", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("MiscibleResidualOilSaturation", Table::INCREASING, Table::DEFAULT_NONE));

    SimpleTable::init("SORWMIS", item, tableID);
}

const TableColumn&
SorwmisTable::getWaterSaturationColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SorwmisTable::getMiscibleResidualOilColumn() const
{
    return SimpleTable::getColumn(1);
}

SgcwmisTable::SgcwmisTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("WaterSaturation", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("MiscibleResidualGasSaturation", Table::INCREASING, Table::DEFAULT_NONE));
    SimpleTable::init("SGCWMIS", item, tableID);
}

const TableColumn&
SgcwmisTable::getWaterSaturationColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
SgcwmisTable::getMiscibleResidualGasColumn() const
{
    return SimpleTable::getColumn(1);
}

MiscTable::MiscTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("SolventFraction", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("Miscibility", Table::INCREASING, Table::DEFAULT_NONE));
    SimpleTable::init("MISC", item, tableID);
}

const TableColumn&
MiscTable::getSolventFractionColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
MiscTable::getMiscibilityColumn() const
{
    return SimpleTable::getColumn(1);
}


PmiscTable::PmiscTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("OilPhasePressure", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("Miscibility", Table::INCREASING, Table::DEFAULT_NONE));
    SimpleTable::init("PMISC", item, tableID);
}

const TableColumn&
PmiscTable::getOilPhasePressureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
PmiscTable::getMiscibilityColumn() const
{
    return SimpleTable::getColumn(1);
}

TlpmixpaTable::TlpmixpaTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("OilPhasePressure", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("Miscibility", Table::INCREASING, Table::DEFAULT_NONE));
    SimpleTable::init("TLPMIXPA", item, tableID);
}

const TableColumn&
TlpmixpaTable::getOilPhasePressureColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
TlpmixpaTable::getMiscibilityColumn() const
{
    return SimpleTable::getColumn(1);
}

MsfnTable::MsfnTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("GasPhaseFraction", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("GasSolventRelpermMultiplier", Table::INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("OilRelpermMultiplier", Table::DECREASING, Table::DEFAULT_NONE));

    SimpleTable::init("MSFN", item, tableID);

    getColumn("GasPhaseFraction").assertUnitRange();
}


const TableColumn&
MsfnTable::getGasPhaseFractionColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
MsfnTable::getGasSolventRelpermMultiplierColumn() const
{
    return SimpleTable::getColumn(1);
}

const TableColumn&
MsfnTable::getOilRelpermMultiplierColumn() const
{
    return SimpleTable::getColumn(2);
}

RockwnodTable::RockwnodTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("Saturation", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    SimpleTable::init("ROCKWNOD", item, tableID);
}

const TableColumn&
RockwnodTable::getSaturationColumn() const
{
    return SimpleTable::getColumn(0);
}

OverburdTable::OverburdTable(const DeckItem& item, const int tableID)
{
    m_schema.addColumn(ColumnSchema("Depth", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(ColumnSchema("OverburdenPressure", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    SimpleTable::init("OVERBURD", item, tableID);
}

const TableColumn&
OverburdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
OverburdTable::getOverburdenPressureColumn() const
{
    return SimpleTable::getColumn(1);
}

SpeciesVdTable::SpeciesVdTable(const Opm::DeckItem& item, double inv_volume, const int tableID)
{
    m_schema.addColumn(Opm::ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(Opm::ColumnSchema("SPECIES_CONCENTRATION", Table::RANDOM, Table::DEFAULT_NONE));
    SimpleTable::init("SPECIESVD", item, tableID, inv_volume);
}

TracerVdTable::TracerVdTable(const Opm::DeckItem& item, double inv_volume, const int tableID)
{
    m_schema.addColumn(Opm::ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    m_schema.addColumn(Opm::ColumnSchema("TRACER_CONCENTRATION", Table::RANDOM, Table::DEFAULT_NONE));
    SimpleTable::init("TRACERVD", item, tableID, inv_volume);
}

const TableColumn&
TracerVdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
TracerVdTable::getTracerConcentration() const
{
    return SimpleTable::getColumn(1);
}

namespace
{
    /*
     * Create a compile-time sequence of integers [0,N). In C++14 this can be
     * replaced by std::index_sequence.
     */
    template <std::size_t...>
    struct seq {
        using type = seq;
    };

    template <std::size_t N, std::size_t... Is>
    struct mkseq : mkseq<N - 1, N - 1, Is...> {
    };

    template <std::size_t... Is>
    struct mkseq<0u, Is...> : seq<Is...> {
        using type = seq<Is...>;
    };

    // Convenince function for creating a 'flat table', e.g. PVTW and
    // DENSITY.  Assumes the following:
    //
    // 1. The table has vector semantics with no other to enforce
    // 2. That the following struct is implemented:
    // struct record {
    //  static constexpr std::size_t size = [number-of-members]
    //  double members ...;
    // };
    // 3. The table is declared as
    // struct table : public FlatTable< table > {
    //  using FlatTable< table >::FlatTable;
    // }
    //
    // If some field can *not* be defaulted, e.g. 0, specialise the
    // flat_props struct (in this namespace) as such:
    // template<> struct<record, 0> {
    //  static constexpr bool can_default() { return false; }
    //  static constexpr const char* errmsg() { "error message"; }
    // };
    // and the parser will throw std::invalid_argument if the field is
    // defaulted in the input.

    template <typename T, std::size_t N>
    struct flat_props
    {
        static constexpr bool can_default()
        {
            return true;
        }

        static constexpr const char* errmsg()
        {
            return "";
        }
    };

    template <typename T, std::size_t N>
    double flat_get(const DeckRecord& rec)
    {
        const auto& item = rec.getItem(N);

        if (item.defaultApplied(0) && !flat_props<T, N>::can_default()) {
            throw std::invalid_argument {
                flat_props<T, N>::errmsg()
            };
        }

        return item.getSIDouble(0);
    }

    template <typename T, std::size_t... Is>
    T flat_get(const DeckRecord& record, seq<Is...>)
    {
        return { flat_get<T, Is>(record)... };
    }

    template <typename T, std::size_t... Is>
    std::vector<T> flat_records(const DeckKeyword& kw, seq<Is...> s)
    {
        auto xs = std::vector<T> {};
        xs.reserve(kw.size());

        for (const auto& record : kw) {
            xs.push_back(flat_get<T>(record, s));
        }

        return xs;
    }

    template <>
    struct flat_props<PVTWRecord, 0>
    {
        static constexpr bool can_default()
        {
            return false;
        }

        static constexpr const char* errmsg()
        {
            return "PVTW reference pressure cannot be defaulted";
        }
    };

    constexpr const char* pvcdo_err[] = {
        "PVCDO reference pressure cannot be defaulted",
        "PVCDO oil volume factor cannot be defaulted",
        "PVCDO compressibility cannot be defaulted",
        "PVCDO viscosity cannot be defaulted",
        "PVCDO viscosibility cannot be defaulted",
    };

    template <std::size_t N>
    struct flat_props<PVCDORecord, N>
    {
        static constexpr bool can_default()
        {
            return false;
        }

        static constexpr const char* errmsg()
        {
            return pvcdo_err[N];
        }
    };

    bool all_defaulted(const DeckRecord& record)
    {
        return std::ranges::all_of(record,
                                   [](const DeckItem& item)
                                   {
                                       const auto& vstat = item.getValueStatus();
                                       return std::ranges::all_of(vstat, &value::defaulted);
                                   });
    }

} // Anonymous namespace

// ------------------------------------------------------------------------

template <typename RecordType>
FlatTableWithCopy<RecordType>::FlatTableWithCopy(const DeckKeyword& kw,
                                                 std::string_view   expect)
{
    if (!expect.empty() && (kw.name() != expect)) {
        throw std::invalid_argument {
            fmt::format("Keyword {} cannot be used to "
                        "initialise {} table structures",
                        kw.name(), expect)
        };
    }

    this->table_.reserve(kw.size());

    for (const auto& record : kw) {
        if (all_defaulted(record)) {
            // All-defaulted records imply table in region R is equal to
            // table in region R-1.  Table must not be defaulted in region 1
            // (i.e., when PVTNUM=1).
            if (this->table_.empty()) {
                throw OpmInputError {
                    "First record cannot be defaulted",
                    kw.location()
                };
            }

            this->table_.push_back(this->table_.back());
        }
        else {
            this->table_.push_back(flat_get<RecordType>(record, mkseq<RecordType::size>{}));
        }
    }
}

template <typename RecordType>
FlatTableWithCopy<RecordType>::
FlatTableWithCopy(std::initializer_list<RecordType> records)
    : table_{ records }
{}

// ------------------------------------------------------------------------

GravityTable::GravityTable(const DeckKeyword& kw)
    : FlatTableWithCopy(kw, ParserKeywords::GRAVITY::keywordName)
{}

GravityTable::GravityTable(std::initializer_list<GRAVITYRecord> records)
    : FlatTableWithCopy(records)
{}

// ------------------------------------------------------------------------

DensityTable::DensityTable(const DeckKeyword& kw)
    : FlatTableWithCopy(kw, ParserKeywords::DENSITY::keywordName)
{}

DensityTable::DensityTable(std::initializer_list<DENSITYRecord> records)
    : FlatTableWithCopy(records)
{}

DensityTable::DensityTable(const DENSITYRecord& record, const std::size_t num_tables)
{
    this->table_.assign(num_tables, record);
}

DensityTable::DensityTable(const GravityTable& gravity)
{
    this->table_.reserve(gravity.size());

    constexpr auto default_air_density =
        1.22 * unit::kilogram / unit::cubic(unit::meter);

    constexpr auto default_water_density =
        1000.0 * unit::kilogram / unit::cubic(unit::meter);

    // Degrees API defined as
    //
    //   API = (141.5 / SG) - 131.5
    //
    // with SG being the specific gravity of oil relative to pure water.

    std::ranges::transform(gravity, std::back_inserter(this->table_),
                           [](const GRAVITYRecord& record)
                           {
                               return DENSITYRecord {
                                   (141.5 / (record.oil_api + 131.5)) * default_water_density,
                                   record.water_sg * default_water_density,
                                   record.gas_sg * default_air_density
                               };
                           });
}

// ------------------------------------------------------------------------

PvtwTable::PvtwTable(const DeckKeyword& kw)
    : FlatTableWithCopy(kw, ParserKeywords::PVTW::keywordName)
{}

PvtwTable::PvtwTable(std::initializer_list<PVTWRecord> records)
    : FlatTableWithCopy(records)
{}

PvtwTable::PvtwTable(const PVTWRecord& record, const std::size_t num_tables)
{
    this->table_.assign(num_tables, record);
}

// ------------------------------------------------------------------------

RockTable::RockTable(const DeckKeyword& kw)
    : FlatTableWithCopy(kw, ParserKeywords::ROCK::keywordName)
{}

RockTable::RockTable(std::initializer_list<ROCKRecord> records)
    : FlatTableWithCopy(records)
{}

// ------------------------------------------------------------------------

template <typename T>
FlatTable<T>::FlatTable(const DeckKeyword& kw)
    : std::vector<T>(flat_records<T>(kw, mkseq<T::size>{}))
{}

namespace {

/// Records of two diffusion coefficients, for CO2 and H2O, from the single
/// item of a per-component diffusion keyword.
template <typename RecordType>
std::vector<RecordType> twoComponentDiffusionRecords(const DeckKeyword& kw)
{
    auto records = std::vector<RecordType>{};
    records.reserve(kw.size());

    for (const auto& record : kw) {
        const auto& values = record.getItem(0).getSIDoubleData();
        if (values.size() > 2) {
            throw OpmInputError {
                fmt::format("Keyword {} takes at most two values per record, "
                            "for CO2 and H2O, outside compositional runs, but "
                            "a record has {}.", kw.name(), values.size()),
                kw.location()
            };
        }

        // Missing trailing values take the keyword default, zero, since a
        // written deck drops trailing defaults.
        records.push_back({values.size() > 0 ? values[0] : 0.0,
                           values.size() > 1 ? values[1] : 0.0});
    }

    return records;
}

} // Anonymous namespace

DiffCoeffWatTable::DiffCoeffWatTable(const DeckKeyword& kw)
    : FlatTable<DiffCoeffWatRecord>(twoComponentDiffusionRecords<DiffCoeffWatRecord>(kw))
{}

DiffCoeffGasTable::DiffCoeffGasTable(const DeckKeyword& kw)
    : FlatTable<DiffCoeffGasRecord>(twoComponentDiffusionRecords<DiffCoeffGasRecord>(kw))
{}

template FlatTable<DiffCoeffRecord>::FlatTable(const DeckKeyword&);
template FlatTable<PVCDORecord>::FlatTable(const DeckKeyword&);
template FlatTable<PlmixparRecord>::FlatTable(const DeckKeyword&);
template FlatTable<PlyvmhRecord>::FlatTable(const DeckKeyword&);
template FlatTable<SatFuncLETRecord>::FlatTable(const DeckKeyword&);
template FlatTable<ShrateRecord>::FlatTable(const DeckKeyword&);
template FlatTable<Stone1exRecord>::FlatTable(const DeckKeyword&);
template FlatTable<TlmixparRecord>::FlatTable(const DeckKeyword&);
template FlatTable<VISCREFRecord>::FlatTable(const DeckKeyword&);
template FlatTable<WATDENTRecord>::FlatTable(const DeckKeyword&);

namespace {

/// Collects normalized rows so each table emits one warning.
struct NormalizedRows
{
    void add(const std::size_t row, const double sum)
    {
        if (count++ == 0) {
            firstRow = row;
            firstSum = sum;
        }
    }

    void report(const std::string& tableName,
                const int tableID,
                const KeywordLocation& location) const
    {
        if (count == 0) {
            return;
        }

        warnNormalizedMoleFractions(fmt::format("row {} of {} table {}",
                                                firstRow, tableName, tableID + 1),
                                    firstSum, count - 1, location);
    }

    std::size_t count{0};
    std::size_t firstRow{0};
    double firstSum{0.0};
};

} // Anonymous namespace

ZmfvdTable::ZmfvdTable(const DeckItem& item,
                       const int tableID,
                       const int numComponents,
                       const UnitSystem& unitSystem,
                       const KeywordLocation& location)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    for (int c = 0; c < numComponents; ++c) {
        m_schema.addColumn(ColumnSchema(fmt::format("Z_COMP{}", c),
                                        Table::RANDOM, Table::DEFAULT_NONE));
    }

    addColumns();

    const auto ncol = static_cast<std::size_t>(1 + numComponents);
    if ( item.data_size() % ncol != 0) {
        const std::string reason = fmt::format("ZMFVD table {}: number of data elements ({}) is not a "
                        "multiple of expected number of columns (1 + {} components = {})",
                        tableID + 1, item.data_size(), numComponents, ncol);
        throw OpmInputError(reason, location);
    }

    const auto nrows = item.data_size() / ncol;

    const std::string tableName {"ZMFVD"};
    std::vector<double> moles(numComponents, 0.);
    NormalizedRows normalized{};
    for (std::size_t row = 0; row < nrows; ++row) {
        // Depth column.  Every column of the keyword is declared dimensionless,
        // because the record width depends on COMPS, so convert the depth here.
        const std::size_t depthIdx = row * ncol;
        const double siDepth = unitSystem.to_si(UnitSystem::measure::length,
                                                item.get<double>(depthIdx));
        if (!std::isfinite(siDepth)) {
            throw OpmInputError(fmt::format(
                "{} table {}: depth in row {} must be finite, got {}",
                tableName, tableID + 1, row + 1, siDepth), location);
        }
        getColumn(0).addValue(siDepth, tableName);

        // Component mole-fraction columns (dimensionless)
        for (int c = 0; c < numComponents; ++c) {
            const std::size_t compIdx = row * ncol + 1 + c;
            moles[c] = item.getSIDouble(compIdx);
        }

        if (const auto sum = normalizeMoleFractions(moles,
                                                    fmt::format("row {} of {} table {}",
                                                                row + 1, tableName, tableID + 1),
                                                    location)) {
            normalized.add(row + 1, *sum);
        }

        for (int c = 0; c < numComponents; ++c) {
            getColumn(1 + c).addValue(moles[c], tableName);
        }
    }

    normalized.report(tableName, tableID, location);
}

const TableColumn&
ZmfvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
ZmfvdTable::getMoleFractionColumn(const int componentIdx) const
{
    const int numComponents = this->numComponents();
    if (componentIdx < 0 || componentIdx >= numComponents) {
        throw std::out_of_range(fmt::format(
            "ZmfvdTable::getMoleFractionColumn: componentIdx {} out of valid range [0, {}]",
            componentIdx,
            numComponents - 1));
    }

    return SimpleTable::getColumn(1 + componentIdx);
}

CompvdTable::CompvdTable(const DeckItem& item,
                         const int tableID,
                         const int numComponents,
                         const UnitSystem& unitSystem,
                         const KeywordLocation& location)
{
    m_schema.addColumn(ColumnSchema("DEPTH", Table::STRICTLY_INCREASING, Table::DEFAULT_NONE));
    for (int c = 0; c < numComponents; ++c) {
        m_schema.addColumn(ColumnSchema(fmt::format("Z_COMP{}", c),
                                        Table::RANDOM, Table::DEFAULT_NONE));
    }
    // The phase flag is intentionally NOT added as a SimpleTable column: it is
    // a discrete label (vapor/liquid), and SimpleTable
    // columns are hard-coded to std::vector<double> with ordering/interpolation
    // semantics that do not apply.  We store it separately in phaseFlags_.
    m_schema.addColumn(ColumnSchema("PSAT", Table::RANDOM, Table::DEFAULT_NONE));

    addColumns();

    // Columns per row in the deck data: depth + Ncomps mole fractions + flag + Psat
    const auto ncol = static_cast<std::size_t>(numComponents + 3);
    if (item.data_size() % ncol != 0) {
        const std::string reason = fmt::format(
            "COMPVD table {}: number of data elements ({}) is not a multiple "
            "of expected number of columns (1 depth + {} components + 1 phase flag "
            "+ 1 Psat = {})",
            tableID + 1, item.data_size(), numComponents, ncol);
        throw OpmInputError(reason, location);
    }

    const auto nrows = item.data_size() / ncol;
    phaseFlags_.reserve(nrows);
    const auto& data = item.getSIDoubleData();

    const std::string tableName{"COMPVD"};
    std::vector<double> moles(numComponents, 0.0);
    NormalizedRows normalized{};
    for (std::size_t row = 0; row < nrows; ++row) {
        const std::size_t rowStart = row * ncol;

        // Depth column
        const double siDepth = unitSystem.to_si(UnitSystem::measure::length, data.at(rowStart));
        if (!std::isfinite(siDepth)) {
            throw OpmInputError(fmt::format(
                "{} table {}: depth in row {} must be finite, got {}",
                tableName, tableID + 1, row + 1, siDepth), location);
        }
        getColumn(0).addValue(siDepth, tableName);

        // Component mole-fraction columns (dimensionless).
        for (int c = 0; c < numComponents; ++c) {
            moles[c] = data.at(rowStart + 1 + c);
        }

        if (const auto sum = normalizeMoleFractions(moles,
                                                    fmt::format("row {} of {} table {}",
                                                                row + 1, tableName, tableID + 1),
                                                    location)) {
            normalized.add(row + 1, *sum);
        }

        for (int c = 0; c < numComponents; ++c) {
            getColumn(1 + c).addValue(moles[c], tableName);
        }

        // Phase flag: stored as a strong enum, validated to be exactly 0 or 1.
        const double flagRaw = data.at(rowStart + 1 + numComponents);
        if (flagRaw != 0.0 && flagRaw != 1.0) {
            const std::string reason = fmt::format(
                "COMPVD table {}: phase flag in row {} must be 0 (vapor) or 1 (liquid), got {}",
                tableID + 1, row + 1, flagRaw);
            throw OpmInputError(reason, location);
        }
        phaseFlags_.push_back(flagRaw == 0.0 ? Phase::Vapor : Phase::Liquid);

        // Saturation-pressure column
        const double siPsat = unitSystem.to_si(UnitSystem::measure::pressure, data.at(rowStart + 2 + numComponents));
        if (!std::isfinite(siPsat) || siPsat < 0.0) {
            throw OpmInputError(fmt::format(
                "COMPVD table {}: saturation pressure in row {} must be finite and non-negative, got {}",
                tableID + 1, row + 1, siPsat), location);
        }
        getColumn(1 + numComponents).addValue(siPsat, tableName);
    }

    normalized.report(tableName, tableID, location);
}

const TableColumn&
CompvdTable::getDepthColumn() const
{
    return SimpleTable::getColumn(0);
}

const TableColumn&
CompvdTable::getMoleFractionColumn(const int componentIdx) const
{
    const int numComponents = this->numComponents();
    if (componentIdx < 0 || componentIdx >= numComponents) {
        throw std::out_of_range(fmt::format(
            "CompvdTable::getMoleFractionColumn: componentIdx {} out of valid range [0, {}]",
            componentIdx,
            numComponents - 1));
    }

    return SimpleTable::getColumn(1 + componentIdx);
}

const TableColumn&
CompvdTable::getSaturationPressureColumn() const
{
    return SimpleTable::getColumn(1 + this->numComponents());
}

CompvdTable::Phase CompvdTable::phaseFlag(std::size_t rowIdx) const
{
    if (rowIdx >= this->phaseFlags_.size()) {
        throw std::out_of_range(fmt::format(
            "CompvdTable::phaseFlag: row index {} out of valid range [0, {}]",
            rowIdx, this->phaseFlags_.size() - 1));
    }
    return this->phaseFlags_[rowIdx];
}

} // namespace Opm
