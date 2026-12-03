/*
  Copyright 2016 Statoil ASA.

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

#ifndef OPM_OUTPUT_GROUPS_HPP
#define OPM_OUTPUT_GROUPS_HPP

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include <opm/input/eclipse/EclipseState/Phase.hpp>
#include <opm/output/data/GuideRateValue.hpp>
#include <opm/input/eclipse/Schedule/Group/Group.hpp>

namespace Opm { namespace data {

    struct GroupConstraints {
        Opm::Group::ProductionCMode currentProdConstraint;
        Opm::Group::InjectionCMode  currentGasInjectionConstraint;
        Opm::Group::InjectionCMode  currentWaterInjectionConstraint;

        template <class MessageBufferType>
        void write(MessageBufferType& buffer) const;

        template <class MessageBufferType>
        void read(MessageBufferType& buffer);

        bool operator==(const GroupConstraints& other) const
        {
            return this->currentProdConstraint == other.currentProdConstraint &&
                   this->currentGasInjectionConstraint == other.currentGasInjectionConstraint &&
                   this->currentWaterInjectionConstraint == other.currentWaterInjectionConstraint;
        }

        inline GroupConstraints& set(Opm::Group::ProductionCMode cpc,
                                     Opm::Group::InjectionCMode  cgic,
                                     Opm::Group::InjectionCMode  cwic);

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(currentProdConstraint);
            serializer(currentGasInjectionConstraint);
            serializer(currentWaterInjectionConstraint);
        }

        static GroupConstraints serializationTestObject()
        {
            return GroupConstraints{Group::ProductionCMode::GRAT,
                                    Group::InjectionCMode::RATE,
                                    Group::InjectionCMode::RESV};
        }
    };

    struct GroupGuideRates {
        GuideRateValue production{};
        GuideRateValue injection{};

        template <class MessageBufferType>
        void write(MessageBufferType& buffer) const
        {
            this->production.write(buffer);
            this->injection .write(buffer);
        }

        template <class MessageBufferType>
        void read(MessageBufferType& buffer)
        {
            this->production.read(buffer);
            this->injection .read(buffer);
        }

        bool operator==(const GroupGuideRates& other) const
        {
            return this->production == other.production
                && this->injection  == other.injection;
        }

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(production);
            serializer(injection);
        }

        static GroupGuideRates serializationTestObject()
        {
            return GroupGuideRates{GuideRateValue::serializationTestObject(),
                                   GuideRateValue::serializationTestObject()};
        }
    };

    struct GroupData {
        GroupConstraints currentControl;
        GroupGuideRates  guideRates{};

        /// Gas consumption rate of the group and its subordinate groups,
        /// limited to the gas the group produces and imports.  SI gas surface
        /// rate, positive for consumption.  The rates of the subordinate
        /// groups are included times their efficiency factors (GEFAC); the
        /// group's own factor is not applied.  The value is read for each
        /// group, FIELD included, without summing over subordinate groups,
        /// and must be the same on all processes.  Unset when the simulator
        /// did not compute it; the summary output then uses the GCONSUMP
        /// input instead.
        std::optional<double> gasConsumptionRate{};

        template <class MessageBufferType>
        void write(MessageBufferType& buffer) const
        {
            this->currentControl.write(buffer);
            this->guideRates    .write(buffer);

            const int hasGasConsumption = this->gasConsumptionRate.has_value();
            buffer.write(hasGasConsumption);
            if (hasGasConsumption) {
                buffer.write(*this->gasConsumptionRate);
            }
        }

        template <class MessageBufferType>
        void read(MessageBufferType& buffer)
        {
            this->currentControl.read(buffer);
            this->guideRates    .read(buffer);

            int hasGasConsumption = 0;
            buffer.read(hasGasConsumption);
            if (hasGasConsumption) {
                double rate = 0.0;
                buffer.read(rate);
                this->gasConsumptionRate = rate;
            }
            else {
                this->gasConsumptionRate.reset();
            }
        }

        bool operator==(const GroupData& other) const
        {
            return this->currentControl     == other.currentControl
                && this->guideRates         == other.guideRates
                && this->gasConsumptionRate == other.gasConsumptionRate;
        }

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(currentControl);
            serializer(guideRates);
            serializer(gasConsumptionRate);
        }

        static GroupData serializationTestObject()
        {
          return GroupData{GroupConstraints::serializationTestObject(),
                           GroupGuideRates::serializationTestObject(),
                           123.4};
        }
    };

    struct NodeData {
        double pressure { 0.0 };
        double converged_pressure { 0.0 };

        template <class MessageBufferType>
        void write(MessageBufferType& buffer) const
        {
            buffer.write(this->pressure);
            buffer.write(this->converged_pressure);
        }

        template <class MessageBufferType>
        void read(MessageBufferType& buffer)
        {
            buffer.read(this->pressure);
            buffer.read(this->converged_pressure);
        }

        bool operator==(const NodeData& other) const
        {
            return this->pressure == other.pressure && this->converged_pressure == other.converged_pressure;
        }

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(pressure);
            serializer(converged_pressure);
        }

        static NodeData serializationTestObject()
        {
            return NodeData{10.0, 10.0};
        }
    };

    struct BranchData {
        double pressure_drop { 0.0 };
        double oil_rate { 0.0 };
        double water_rate { 0.0 };
        double gas_rate { 0.0 };

        template <class MessageBufferType>
        void write(MessageBufferType& buffer) const
        {
            buffer.write(this->pressure_drop);
            buffer.write(this->oil_rate);
            buffer.write(this->water_rate);
            buffer.write(this->gas_rate);
        }

        template <class MessageBufferType>
        void read(MessageBufferType& buffer)
        {
            buffer.read(this->pressure_drop);
            buffer.read(this->oil_rate);
            buffer.read(this->water_rate);
            buffer.read(this->gas_rate);
        }

        bool operator==(const BranchData& other) const
        {
            return this->pressure_drop == other.pressure_drop
                && this->oil_rate == other.oil_rate
                && this->water_rate == other.water_rate
                && this->gas_rate == other.gas_rate;
        }

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(pressure_drop);
            serializer(oil_rate);
            serializer(water_rate);
            serializer(gas_rate);
        }

        static BranchData serializationTestObject()
        {
            return BranchData{10.0, 100.0, 200.0, 20000.0};
        }
    };


    class GroupAndNetworkValues {
    public:
        std::map<std::string, GroupData> groupData {};
        std::map<std::string, NodeData>  nodeData {};
        std::map<std::string, BranchData> branchData {};
        std::map<std::string, BranchData> convergedBranchData {};

        /// Time of the last general guide rate update, in seconds since
        /// the start of the simulation.  Nullopt if not known.
        std::optional<double> guideRateLastUpdate {};

        template <class MessageBufferType>
        void write(MessageBufferType& buffer) const
        {
            this->writeMap(this->groupData, buffer);
            this->writeMap(this->nodeData, buffer);
            this->writeMap(this->branchData, buffer);
            this->writeMap(this->convergedBranchData, buffer);

            // A time is never negative, so a negative value means nullopt.
            buffer.write(this->guideRateLastUpdate.value_or(-1.0));
        }

        template <class MessageBufferType>
        void read(MessageBufferType& buffer)
        {
            this->readMap(buffer, this->groupData);
            this->readMap(buffer, this->nodeData);
            this->readMap(buffer, this->branchData);
            this->readMap(buffer, this->convergedBranchData);

            // Like the maps, merge into existing values.  The time is the
            // earliest of the times read, and a buffer without a time does
            // not clear a time read from another buffer.  This relies on
            // clear() being called before the data of all processes is
            // read, so that no time from an earlier exchange is kept.
            double lastUpdate{};
            buffer.read(lastUpdate);
            if ((lastUpdate >= 0.0) &&
                (! this->guideRateLastUpdate.has_value() ||
                 (lastUpdate < *this->guideRateLastUpdate)))
            {
                this->guideRateLastUpdate = lastUpdate;
            }
        }

        bool operator==(const GroupAndNetworkValues& other) const
        {
            return (this->groupData == other.groupData)
                && (this->nodeData  == other.nodeData)
                && (this->branchData == other.branchData)
                && (this->convergedBranchData == other.convergedBranchData)
                && (this->guideRateLastUpdate == other.guideRateLastUpdate);
        }

        void clear()
        {
            this->groupData.clear();
            this->nodeData.clear();
            this->branchData.clear();
            this->convergedBranchData.clear();
            this->guideRateLastUpdate.reset();
        }

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(groupData);
            serializer(nodeData);
            serializer(branchData);
            serializer(convergedBranchData);
            serializer(guideRateLastUpdate);
        }

        static GroupAndNetworkValues serializationTestObject()
        {
            return GroupAndNetworkValues{
                        {{"test_data", GroupData::serializationTestObject()}},
                        {{"test_node", NodeData::serializationTestObject()}},
                        {{"test_branch", BranchData::serializationTestObject()}},
                        {{"test_converged_branch", BranchData::serializationTestObject()}},
                        123.456
                   };
        }

    private:
        template <class MessageBufferType, class ValueType>
        void writeMap(const std::map<std::string, ValueType>& map,
                      MessageBufferType&                      buffer) const
        {
            const unsigned int size = map.size();
            buffer.write(size);

            for (const auto& [name, elm] : map) {
                buffer.write(name);
                elm   .write(buffer);
            }
        }

        template <class MessageBufferType, class ValueType>
        void readMap(MessageBufferType&                buffer,
                     std::map<std::string, ValueType>& map)
        {
            unsigned int size;
            buffer.read(size);

            for (std::size_t i = 0; i < size; ++i) {
                std::string name;
                buffer.read(name);

                auto elm = ValueType{};
                elm.read(buffer);

                map.emplace(name, std::move(elm));
            }
        }
    };

    /* IMPLEMENTATIONS */

    template <class MessageBufferType>
    void GroupConstraints::write(MessageBufferType& buffer) const {
        buffer.write(this->currentProdConstraint);
        buffer.write(this->currentGasInjectionConstraint);
        buffer.write(this->currentWaterInjectionConstraint);
    }

    template <class MessageBufferType>
    void GroupConstraints::read(MessageBufferType& buffer) {
        buffer.read(this->currentProdConstraint);
        buffer.read(this->currentGasInjectionConstraint);
        buffer.read(this->currentWaterInjectionConstraint);
    }

    inline GroupConstraints&
    GroupConstraints::set(Opm::Group::ProductionCMode cpc,
                          Opm::Group::InjectionCMode  cgic,
                          Opm::Group::InjectionCMode  cwic)
    {
        this->currentGasInjectionConstraint = cgic;
        this->currentWaterInjectionConstraint = cwic;
        this->currentProdConstraint = cpc;

        return *this;
    }

    /// Reservoir coupling data for Summary::eval(), passed through
    /// DynamicSimulatorState.
    ///
    /// A master run fills the rates of its master groups (production and
    /// injection), together with their potentials, lift gas, history rates
    /// and numbers of flowing wells, so that the summary vectors of the
    /// master groups and their ancestors (FOPR, GOPR, GOPP, GGLIR, GOPRH,
    /// GMWPR, ...) include what the slaves report.  A slave run fills the
    /// injection targets and production limits in force for its slave
    /// groups, so that GGIRT/GWIRT and GOPRT/GWPRT/GGPRT/GLPRT report what
    /// the master imposed.  Each run fills only its own part; the other maps
    /// stay empty.
    struct ReservoirCouplingGroupRates {
        /// Quantities of a slave group, summed over its wells with the
        /// efficiency factors of the wells and of the groups below it, as for
        /// a group rate summary vector of the slave run.
        struct ProductionRates {
            double oil{0}, gas{0}, water{0}, resv{0};
            /// Reservoir rates per phase (resv is their sum), for GVPR/GVPT.
            double resv_oil{0}, resv_gas{0}, resv_water{0};
            /// Lift gas rate, as GGLIR of the slave run.
            double gas_lift{0};
            /// Production potentials, as GOPP/GWPP/GGPP of the slave run.
            double potential_oil{0}, potential_gas{0}, potential_water{0};
            /// Production history rates, as GOPRH/GWPRH/GGPRH of the slave run.
            double history_oil{0}, history_gas{0}, history_water{0};
        };
        struct InjectionRates {
            double surface{0}, reservoir{0};
            /// Injection potential, as GWPI/GGPI/GOPI of the slave run.
            double potential{0};
            /// Injection history rate, as GWIRH/GGIRH/GOIRH of the slave run.
            double history{0};
        };
        /// Number of flowing wells of a slave group, as GMWPR/GMWIN of the
        /// slave run.
        struct FlowingWells {
            int producers{0}, injectors{0};
        };
        /// Per master-group production rates (positive values, SI units).
        std::map<std::string, ProductionRates> production;
        /// Per master-group, per-phase injection rates (SI units).
        std::map<std::string, std::map<Opm::Phase, InjectionRates>> injection;
        /// Per master-group number of flowing wells.
        std::map<std::string, FlowingWells> flowing_wells;

        /// Per slave-group, per-phase surface injection rate target in force
        /// in a slave run (SI units): the target the master imposed, combined
        /// with the slave's own GCONINJE limit as the group's GRUPSLAV flag
        /// says.  Filled by a slave run only; reported as GGIRT/GWIRT.
        std::map<std::string, std::map<Opm::Phase, double>> injection_targets;

        /// Per slave-group production rate limit in force in a slave run, by
        /// rate type (ORAT, WRAT, GRAT, LRAT; SI units): the master's limit for
        /// that rate type -- the target of its active control mode, or its
        /// share of a limit further up the master's group tree -- combined
        /// with the slave's own GCONPROD limit as the group's GRUPSLAV flag
        /// says.  Filled by a slave run only; reported as GOPRT, GWPRT, GGPRT
        /// and GLPRT.
        std::map<std::string, std::map<Opm::Group::ProductionCMode, double>> production_targets;
    };

}} // Opm::data

#endif //OPM_OUTPUT_GROUPS_HPP
