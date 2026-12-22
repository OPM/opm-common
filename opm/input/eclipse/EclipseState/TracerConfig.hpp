/*
  Copyright (C) 2020 Equinor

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

#ifndef OPM_TRACER_CONFIG_HPP
#define OPM_TRACER_CONFIG_HPP

#include <opm/input/eclipse/EclipseState/Phase.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TracerVdTable.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Opm {

class Deck;
class FieldPropsManager;
class UnitSystem;

class TracerConfig
{
public:
    struct TracerEntry {
        std::string name;
        std::string unit_string;
        Phase phase = Phase::OIL;
        // Component that carries the tracer in a compositional run: a name from
        // CNAMES, or WATER. The phase of a hydrocarbon component tracer is unused.
        std::optional<std::string> component;
        std::optional<std::vector<double>> free_concentration;
        std::optional<std::vector<double>> solution_concentration;
        // Concentration versus depth, one table per tracer region
        std::vector<TracerVdTable> free_tvdp;
        std::vector<TracerVdTable> solution_tvdp;
        //! Molecular diffusion coefficients [m2/s] of the free tracer and of the tracer in
        //! solution (TRDIFxxx)
        double free_diffusion_coefficient = 0.0;
        double solution_diffusion_coefficient = 0.0;
        std::string fname() const {
            return this->name + "F";
        }
        std::string sname() const {
            return this->name + "S";
        }
        std::string wellfname() const {
            return "F" + this->name;
        }
        std::string wellsname() const {
            return "S" + this->name;
        }

        //! CNAMES components use a mass basis. WATER uses surface water volume.
        bool usesComponentMass() const {
            return this->component.has_value() && *this->component != "WATER";
        }

        //! Region array that selects a table of free_tvdp for each cell.
        std::string free_region() const {
            return (this->component.has_value() ? "TNUM" : "TNUMF") + this->name;
        }

        //! Region array that selects a table of solution_tvdp for each cell.
        std::string solution_region() const {
            return "TNUMS" + this->name;
        }

        TracerEntry() = default;
        TracerEntry(const std::string& name_, const std::string& unit_string_,
                    Phase phase_, std::vector<double> free_concentration_)
            : name(name_)
            , unit_string(unit_string_)
            , phase(phase_)
            , free_concentration(std::move(free_concentration_))
        {}

        TracerEntry(const std::string& name_, const std::string& unit_string_,
                    Phase phase_, std::vector<double> free_concentration_, std::vector<double> solution_concentration_)
            : name(name_)
            , unit_string(unit_string_)
            , phase(phase_)
            , free_concentration(std::move(free_concentration_))
            , solution_concentration(std::move(solution_concentration_))
        {}

        TracerEntry(const std::string& name_, const std::string& unit_string_, Phase phase_)
            : name(name_)
            , unit_string(unit_string_)
            , phase(phase_)
        {}

        bool operator==(const TracerEntry& data) const {
            return this->name == data.name &&
                   this->unit_string == data.unit_string &&
                   this->phase == data.phase &&
                   this->component == data.component &&
                   this->free_concentration == data.free_concentration &&
                   this->solution_concentration == data.solution_concentration &&
                   this->free_tvdp == data.free_tvdp &&
                   this->solution_tvdp == data.solution_tvdp &&
                   this->free_diffusion_coefficient == data.free_diffusion_coefficient &&
                   this->solution_diffusion_coefficient == data.solution_diffusion_coefficient;
        }

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(name);
            serializer(unit_string);
            serializer(phase);
            serializer(component);
            serializer(free_concentration);
            serializer(solution_concentration);
            serializer(this->free_tvdp);
            serializer(this->solution_tvdp);
            serializer(this->free_diffusion_coefficient);
            serializer(this->solution_diffusion_coefficient);
        }
    };

    TracerConfig() = default;
    /// Construct tracer configuration from the TRACER keyword and the
    /// associated initial concentration input.
    ///
    /// \param[in] unit_system Run's unit system.
    ///
    /// \param[in] deck Input deck.
    ///
    /// \param[in] field_props Field properties.  Source of the cell based
    ///   initial concentration arrays TBLKxxx, TBLKFxxx and TBLKSxxx, given
    ///   either as explicit keywords or through array operations
    ///   such as EQUALS in the SOLUTION section.
    ///
    /// \param[in] components Component names from CNAMES, empty for black-oil runs.
    TracerConfig(const UnitSystem& unit_system,
                 const Deck& deck,
                 const FieldPropsManager& field_props,
                 const std::vector<std::string>& components);

    static TracerConfig serializationTestObject();

    std::size_t size() const;
    bool empty() const;

    decltype(auto) begin() const { return this->tracers.begin(); }
    decltype(auto) end() const { return this->tracers.end(); }

    bool supportsSolutionGasTracer() const { return this->supportsSolutionGasTracer_; }
    bool supportsVaporisedOilTracer() const { return this->supportsVaporisedOilTracer_; }

    const TracerEntry& operator[](const std::string& name) const;
    const TracerEntry& operator[](std::size_t index) const;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(tracers);
        serializer(supportsSolutionGasTracer_);
        serializer(supportsVaporisedOilTracer_);
    }

    bool operator==(const TracerConfig& data) const;

    //! Find the tracer for a summary keyword, preferring full names to F/S aliases.
    const TracerEntry* findSummaryTracer(std::string_view keyword) const;

    std::string get_unit_string(const UnitSystem& unit_system, const std::string & tracer_kw) const;

private:
    //! Set the molecular diffusion coefficients of the tracers from the TRDIFxxx keywords.
    void applyDiffusion(const Deck& deck);

    std::vector<TracerEntry> tracers;

    bool supportsSolutionGasTracer_{false};
    bool supportsVaporisedOilTracer_{false};
};

} // namespace Opm

#endif // OPM_TRACER_CONFIG_HPP
