// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2023 SINTEF Digital, Mathematics and Cybernetics.

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 2 of the License, or
  (at your option) any later version.

  OPM is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.

  Consult the COPYING file in the top-level source directory of this
  module for the precise wording of the license and the list of
  copyright holders.
*/

#ifndef OPM_GENERIC_OIL_GAS_WATER_FLUIDSYSTEM_HPP
#define OPM_GENERIC_OIL_GAS_WATER_FLUIDSYSTEM_HPP

#include <opm/common/OpmLog/OpmLog.hpp>

#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableManager.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>

#include <opm/material/Constants.hpp>
#include <opm/material/constraintsolvers/ThreePhasePTFlash.hpp>
#include <opm/material/eos/CubicEOS.hpp>
#include <opm/material/eos/CubicPlusAssociation.hpp>
#include <opm/material/eos/PRParams.hpp>
#include <opm/material/eos/SRKParams.hpp>
#include <opm/material/fluidsystems/blackoilpvt/WaterPvtMultiplexer.hpp>
#include <opm/material/fluidsystems/BaseFluidSystem.hpp>
#include <opm/material/fluidsystems/PTFlashParameterCache.hpp> // TODO: this is something else need to check
#include <opm/material/viscositymodels/ViscosityModels.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace Opm {

/*!
 * \ingroup FluidSystem
 *
 * \brief The parameters of a component of GenericOilGasWaterFluidSystem.
 */
template <class Scalar>
struct CompositionalComponentParam {
    std::string name;
    Scalar molar_mass; // unit: kg/mol
    Scalar critic_temp; // unit: K
    Scalar critic_pres; // unit: parscal
    Scalar critic_vol; // unit: m^3/kmol
    Scalar acentric_factor; // unit: dimension less
    Scalar volume_shift; // dimensionless SSHIFT coefficient
    // OMEGAA and OMEGAB; unset for the constants of the equation of state
    std::optional<Scalar> omega_a;
    std::optional<Scalar> omega_b;

    CompositionalComponentParam(const std::string_view name_,
                                const Scalar molar_mass_,
                                const Scalar critic_temp_,
                                const Scalar critic_pres_,
                                const Scalar critic_vol_,
                                const Scalar acentric_factor_,
                                const Scalar volume_shift_ = 0.0,
                                const std::optional<Scalar> omega_a_ = std::nullopt,
                                const std::optional<Scalar> omega_b_ = std::nullopt)
        : name(name_)
        , molar_mass(molar_mass_)
        , critic_temp(critic_temp_)
        , critic_pres(critic_pres_)
        , critic_vol(critic_vol_)
        , acentric_factor(acentric_factor_)
        , volume_shift(volume_shift_)
        , omega_a(omega_a_)
        , omega_b(omega_b_)
    {}
};

/*!
 * \ingroup FluidSystem
 *
 * \brief The fluid of one equation-of-state region of a compositional deck,
 *        as GenericOilGasWaterFluidSystem takes it.
 */
template <class Scalar>
struct CompositionalRegionParams {
    std::vector<CompositionalComponentParam<Scalar>> components;
    //! As a packed lower triangle (1,0), (2,0), (2,1), ...; empty without BIC.
    std::vector<Scalar> interaction_coefficients;
    //! The coefficients of the Lorentz-Bray-Clark viscosity correlation.
    //! The same for every region: a deck has one LBCCOEF for all of them.
    std::array<Scalar, 5> lbc_coefficients;
};

/*!
 * \ingroup FluidSystem
 *
 * \brief The component parameters, the binary interaction coefficients and
 *        the LBC viscosity coefficients of an equation-of-state region of a
 *        deck. GenericOilGasWaterFluidSystem::initFromState() takes every region.
 *
 * It does not depend on the number of components of the fluid system, so a
 * program can read a deck before it knows that number.
 *
 * \param config the compositional configuration of the deck
 * \param eos_region the zero-based region, below the number of
 *        equation-of-state regions of the deck (TABDIMS item 9)
 *
 * \throw std::runtime_error if the deck gives neither VCRIT nor ZCRIT
 */
template <class Scalar>
CompositionalRegionParams<Scalar>
compositionalRegionParams(const CompositionalConfig& config, const std::size_t eos_region)
{
    const auto& names = config.compName();
    const auto& eos_props = config.eosProps(eos_region);
    // Absent OMEGAA and OMEGAB entries hold the constants of the EOS type.
    const auto& omega_a = config.omegaA(eos_region);
    const auto& omega_b = config.omegaB(eos_region);

    // Critical volume [m^3/mol] of a component. ZCRIT, when given, takes
    // precedence over VCRIT: Vc = Zc R Tc / Pc.
    const auto critical_volume = [&eos_props](const std::size_t compIdx) {
        if (!eos_props.critical_z_factor.empty()) {
            return eos_props.critical_z_factor[compIdx] * Constants<double>::R
                * eos_props.critical_temperature[compIdx] / eos_props.critical_pressure[compIdx];
        }
        if (eos_props.critical_volume.empty()) {
            throw std::runtime_error("The equation of state needs the critical volumes "
                                     "from VCRIT or the critical Z-factors from ZCRIT.");
        }
        return eos_props.critical_volume[compIdx];
    };

    CompositionalRegionParams<Scalar> params;
    for (std::size_t c = 0; c < config.numComps(); ++c) {
        // we use m^3/kmol for the critic volume in the flash calculation, so we multiply 1.e3
        // for the critic volume
        params.components.emplace_back(names[c],
                                       static_cast<Scalar>(eos_props.molecular_weights[c]),
                                       static_cast<Scalar>(eos_props.critical_temperature[c]),
                                       static_cast<Scalar>(eos_props.critical_pressure[c]),
                                       static_cast<Scalar>(critical_volume(c) * 1.e3),
                                       static_cast<Scalar>(eos_props.acentric_factors[c]),
                                       c < eos_props.volume_shifts.size()
                                           ? static_cast<Scalar>(eos_props.volume_shifts[c])
                                           : Scalar {0},
                                       static_cast<Scalar>(omega_a[c]),
                                       static_cast<Scalar>(omega_b[c]));
    }

    const auto& bic = eos_props.binary_interaction_coefficient;
    params.interaction_coefficients.assign(bic.begin(), bic.end());

    const auto& lbc = config.lbcCoefficients();
    std::ranges::copy(lbc, params.lbc_coefficients.begin());

    return params;
}

/*!
 * \ingroup FluidSystem
 *
 * \brief A two phase system that can contain NumComp components
 *
 * \tparam Scalar  The floating-point type that specifies the precision of the numerical operations.
 * \tparam NumComp The number of the components in the fluid system.
 * \tparam enableWater Whether there is a water phase.
 * \tparam enableCompositionalWater Whether the water phase is the aqueous
 *         phase of the three-phase flash, with water one of the components,
 *         rather than pure water.
 */
    template<class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater = false>
    class GenericOilGasWaterFluidSystem
        : public BaseFluidSystem<Scalar, GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater> > {
        static_assert(enableWater || !enableCompositionalWater,
                      "A compositional water phase needs the water phase.");

    public:
        // TODO: I do not think these should be constant in fluidsystem, will try to make it non-constant later
        //! Whether there is a phase of pure water besides the hydrocarbon phases.
        static constexpr bool waterEnabled = enableWater && !enableCompositionalWater;
        //! Whether the water phase is the aqueous phase of the three-phase flash.
        static constexpr bool compositionalWater = enableCompositionalWater;
        static constexpr int numPhases = enableWater ? 3 : 2;
        //! Reference temperature of the solid energy law (HEATCRT): the standard
        //! temperature of STCOND, as in the black-oil fluid system (15.56 C without a deck)
        static Scalar surfaceTemperature;
        static constexpr int numComponents = NumComp;
        static constexpr int numMisciblePhases = 2;
        // \Note: not totally sure when we should distinguish numMiscibleComponents and numComponents.
        // Possibly when with a dummy phase like water?
        static constexpr int numMiscibleComponents = NumComp;
        // TODO: phase location should be more general
        static constexpr int oilPhaseIdx = 0;
        static constexpr int gasPhaseIdx = 1;
        static constexpr int waterPhaseIdx = 2;

        static constexpr int waterCompIdx = -1;
        static constexpr int oilCompIdx = 0;
        static constexpr int gasCompIdx = 1;
        static constexpr int compositionSwitchIdx = -1; // equil initializer

        template <class ValueType>
        using ParameterCache = Opm::PTFlashParameterCache<ValueType, GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>>;
        using ViscosityModel = Opm::ViscosityModels<Scalar, GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>>;
        using CubicEOS = Opm::CubicEOS<Scalar, GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>>;
        using CPA = CubicPlusAssociation<Scalar, NumComp>;
        using WaterPvt = WaterPvtMultiplexer<Scalar>;
        using EOSType = CompositionalConfig::EOSType;

        using ComponentParam = CompositionalComponentParam<Scalar>;
        using DiffusionCoefficients = std::array<std::array<Scalar, NumComp>, numPhases>;

        static bool phaseIsActive(unsigned phaseIdx)
        {
            if constexpr (enableWater) {
                assert(phaseIdx < numPhases);
                return true;
            }
            else {
                if (phaseIdx == waterPhaseIdx)
                    return false;
                assert(phaseIdx < numPhases);
                return true;
            }
        }

        template<typename Param>
        static void addComponent(const Param& param)
        {
            auto& components = eos_regions_.front().components;
            // Check if the current size is less than the maximum allowed components.
            if (components.size() < numComponents) {
                components.push_back(param);
            } else {
                // Adding another component would exceed the limit.
                throw std::runtime_error {
                    fmt::format("The fluid system has reached its maximum capacity of {} "
                                "components, the component '{}' cannot be added.",
                                NumComp, param.name)
                };
            }
        }

        /*!
         * \brief Set the binary interaction coefficients of the components,
         *        for a fluid system that is configured without a deck.
         *
         * \param bic the coefficients as a packed lower triangle in the order
         *        (1,0), (2,0), (2,1), (3,0), ..., the order in which
         *        interactionCoefficient() reads them. An empty vector sets all
         *        coefficients to zero.
         *
         * \throw std::invalid_argument if bic is neither empty nor of size
         *        numComponents * (numComponents - 1) / 2
         */
        static void setInteractionCoefficients(std::vector<Scalar> bic)
        {
            const auto expected = static_cast<std::size_t>(numComponents) * (numComponents - 1) / 2;
            if (!bic.empty() && bic.size() != expected) {
                throw std::invalid_argument {
                    fmt::format("Expected {} binary interaction coefficients for {} "
                                "components, or none, got {}.",
                                expected, NumComp, bic.size())
                };
            }
            eos_regions_.front().interaction_coefficients = std::move(bic);
        }

        /*!
         * \brief Set the coefficients of the Lorentz-Bray-Clark viscosity
         *        correlation, for a fluid system that is configured without
         *        a deck. From a deck, they come from the LBCCOEF keyword.
         *        init() restores the defaults.
         */
        static void setLbcCoefficients(const std::array<Scalar, 5>& lbc)
        {
            lbc_coefficients_ = lbc;
        }

        /*!
         * \brief Set the input of the Soreide-Whitson variant of Peng-Robinson,
         *        for a fluid system that is configured without a deck.
         *
         * The aqueous interaction coefficients are evaluated from the
         * components and interaction coefficients set at the time of the call,
         * so call it after addComponent() and setInteractionCoefficients().
         * The equation of state is set with setEosType().
         *
         * \throw std::logic_error if the fluid system has a water phase or uses CPA
         * \throw std::invalid_argument if the water component is not one of
         *        the components, or a BICAQ vector is neither empty nor of size
         *        numComponents * (numComponents - 1) / 2
         * \throw std::runtime_error as aqueousInteractionCoefficient() describes
         */
        static void setGasWat(const CompositionalConfig::GasWatProps& props)
        {
            if constexpr (enableWater) {
                throw std::logic_error("The GASWAT input needs a fluid system without "
                                       "a separate water phase.");
            }
            if (!isConsistent()) {
                throw std::logic_error("The GASWAT input can only be set once all "
                                       "components are added.");
            }
            if (props.water_component < 0 || props.water_component >= numComponents) {
                throw std::invalid_argument {
                    fmt::format("The water component {} is not one of the {} components.",
                                props.water_component, NumComp)
                };
            }
            const auto expected = static_cast<std::size_t>(numComponents) * (numComponents - 1) / 2;
            for (const auto& coefficients : props.aqueous_interaction) {
                if (!coefficients.empty() && coefficients.size() != expected) {
                    throw std::invalid_argument {
                        fmt::format("Expected {} aqueous interaction coefficients for {} "
                                    "components, or none, got {}.",
                                    expected, NumComp, coefficients.size())
                    };
                }
            }

            auto& region = eos_regions_.front();
            if (region.cpa()) {
                throw std::logic_error("GASWAT cannot be combined with CPA.");
            }
            region.aqueous_interactions = aqueousInteractions_(props, region, /*eosRegionIdx=*/0);
            water_component_ = props.water_component;
            water_alpha_coefficients_ = waterAlphaCoefficients_(props);
        }

        /*!
         * \brief Initialize the fluid system using an ECL deck object
         */
        static void initFromState(const EclipseState& eclState, const Schedule& schedule)
        {
            const auto& comp_config = eclState.compositionalConfig();
            // how should we utilize the numComps from the CompositionalConfig?
            using FluidSystem = GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>;
            const std::size_t num_comps = comp_config.numComps();

            // CompositionalConfig is left empty for input the compositional path
            // cannot handle - CO2STORE and H2STORE runs return before any of it
            // is read - so reading the EOS properties below would index an empty
            // container.
            if (num_comps == 0) {
                throw std::runtime_error {
                    fmt::format("The deck has no equation-of-state description, but "
                                "this run needs a compositional fluid system with {} "
                                "components.  CO2STORE and H2STORE runs do not carry "
                                "one; use flow for those decks.", NumComp)
                };
            }

            if (num_comps != NumComp) {
                throw std::runtime_error {
                    fmt::format("The deck describes {} components, but this fluid "
                                "system was built for {}.", num_comps, NumComp)
                };
            }

            // With several reservoir EOS regions, each keeps its own properties
            // and equation of state. The molecular weights must agree: component
            // masses cross region boundaries unchanged, which would otherwise
            // change their amounts. Every region is read before the static data
            // changes, so a rejected deck leaves the fluid system as it was.
            const auto num_eos_regions = eclState.runspec().tabdims().getNumEosRes();
            const auto& molecular_weights = comp_config.eosProps(0).molecular_weights;
            std::vector<EosRegion> eos_regions;
            eos_regions.reserve(num_eos_regions);
            for (std::size_t region = 0; region < num_eos_regions; ++region) {
                if (comp_config.eosProps(region).molecular_weights != molecular_weights) {
                    throw std::runtime_error {
                        fmt::format("The molecular weights of EOS region {} differ from "
                                    "those of EOS region 1. All reservoir EOS regions "
                                    "must use the same molecular weights.", region + 1)
                    };
                }
                auto params = compositionalRegionParams<Scalar>(comp_config, region);
                auto& eos_region = eos_regions.emplace_back();
                eos_region.components = std::move(params.components);
                eos_region.interaction_coefficients = std::move(params.interaction_coefficients);
                eos_region.eos_type = comp_config.eosType(region);
                if (const auto& cpa_props = comp_config.cpaProps()) {
                    eos_region.cpa_eos = makeCpa_(*cpa_props, eos_region);
                }
            }
            if constexpr (compositionalWater) {
                const auto& components = eos_regions.front().components;
                const bool hasWater = std::ranges::any_of(
                    components, [](const auto& component) { return component.name == "H2O"; });
                if (!eos_regions.front().cpa() || !hasWater) {
                    throw std::runtime_error("The aqueous phase of the flash needs the "
                                             "cubic-plus-association equation of state "
                                             "and a component named H2O.");
                }
            }

            int water_component = -1;
            std::array<Scalar, 3> water_alpha_coefficients{};
            if (eclState.runspec().gasWat()) {
                if constexpr (enableWater) {
                    throw std::runtime_error("GASWAT makes water a component of the equation "
                                             "of state, so it needs a fluid system without "
                                             "a separate water phase.");
                }
                const auto& props = comp_config.gasWatProps();
                for (std::size_t region = 0; region < eos_regions.size(); ++region) {
                    auto& eos_region = eos_regions[region];
                    eos_region.aqueous_interactions = aqueousInteractions_(props, eos_region, region);
                }
                water_component = props.water_component;
                water_alpha_coefficients = waterAlphaCoefficients_(props);
            }

            FluidSystem::init();
            surfaceTemperature = eclState.getTableManager().stCond().temperature;
            eos_regions_ = std::move(eos_regions);
            water_component_ = water_component;
            water_alpha_coefficients_ = water_alpha_coefficients;
            eos_type_from_deck_ = true;
            std::ranges::copy(comp_config.lbcCoefficients(), lbc_coefficients_.begin());

            // Molecular diffusion of each component
            enable_diffusion_ = eclState.getSimulationConfig().isDiffusive();
            std::ranges::copy(comp_config.diffusionCoefficientsOil(),
                              diffusion_coefficients_[oilPhaseIdx].begin());
            std::ranges::copy(comp_config.diffusionCoefficientsGas(),
                              diffusion_coefficients_[gasPhaseIdx].begin());

            // Init. water pvt from deck
            waterPvt_->initFromState(eclState, schedule);

        }

        static constexpr Scalar defaultSurfaceTemperature()
        { return 273.15 + 15.56; }

        static void init()
        {
            waterPvt_ = std::make_shared<WaterPvt>();
            // Discard the previous configuration so subsequent component
            // registrations replace it.
            eos_regions_.assign(1, EosRegion{});
            eos_regions_.front().components.reserve(numComponents);
            eos_type_from_deck_ = false;
            surfaceTemperature = defaultSurfaceTemperature();
            lbc_coefficients_ = ViscosityModel::defaultLBCCoefficients();
            water_component_ = -1;
            water_alpha_coefficients_ = {};
            enable_diffusion_ = false;
            diffusion_coefficients_ = {};
        }

        /*!
        * \brief Set the pressure-volume-saturation (PVT) relations for the water phase.
        */
        static void setWaterPvt(std::shared_ptr<WaterPvt> pvtObj)
        { waterPvt_ = std::move(pvtObj); }

        //! The number of reservoir EOS regions.
        static std::size_t numEosRegions()
        { return eos_regions_.size(); }

        /*!
         * \brief The component properties and equation of state of a
         *        reservoir EOS region.
         */
        class EosRegion
        {
        public:
            //! The equation of state of the region.
            EOSType eosType() const
            { return eos_type; }

            /*!
             * \brief The acentric factor of a component [].
             *
             * \copydetails Doxygen::compIdxParam
             */
            Scalar acentricFactor(unsigned compIdx) const
            { return component_(compIdx).acentric_factor; }

            /*!
             * \brief Dimensionless volume-translation coefficient (SSHIFT).
             *
             * The component volume correction is s_c b_c, where b_c is the
             * equation-of-state covolume.
             *
             * \copydetails Doxygen::compIdxParam
             */
            Scalar volumeShift(unsigned compIdx) const
            { return component_(compIdx).volume_shift; }

            /*!
             * \brief The \f$\Omega_a\f$ of a component from OMEGAA, or nothing
             *        when the constant of the equation of state applies.
             *
             * \copydetails Doxygen::compIdxParam
             */
            std::optional<Scalar> omegaA(unsigned compIdx) const
            { return component_(compIdx).omega_a; }

            /*!
             * \brief The \f$\Omega_b\f$ of a component from OMEGAB, or nothing
             *        when the constant of the equation of state applies.
             *
             * \copydetails Doxygen::compIdxParam
             */
            std::optional<Scalar> omegaB(unsigned compIdx) const
            { return component_(compIdx).omega_b; }

            /*!
             * \brief Critical temperature of a component [K].
             *
             * \copydetails Doxygen::compIdxParam
             */
            Scalar criticalTemperature(unsigned compIdx) const
            { return component_(compIdx).critic_temp; }

            /*!
             * \brief Critical pressure of a component [Pa].
             *
             * \copydetails Doxygen::compIdxParam
             */
            Scalar criticalPressure(unsigned compIdx) const
            { return component_(compIdx).critic_pres; }

            /*!
             * \brief Critical volume of a component [m3].
             *
             * \copydetails Doxygen::compIdxParam
             */
            Scalar criticalVolume(unsigned compIdx) const
            { return component_(compIdx).critic_vol; }

            /*!
             * \brief Returns the interaction coefficient for two components.
             */
            Scalar interactionCoefficient(unsigned comp1Idx, unsigned comp2Idx) const
            {
                assert(isConsistent());
                assert(comp1Idx < numComponents);
                assert(comp2Idx < numComponents);
                if (interaction_coefficients.empty() || comp2Idx == comp1Idx) {
                    return 0.0;
                }
                // make sure row is the bigger value compared to column number
                const auto [column, row] = std::minmax(comp1Idx, comp2Idx);
                const unsigned index = (row * (row - 1) / 2 + column); // it is the current understanding
                return interaction_coefficients[index];
            }

            /*!
             * \brief The interaction coefficient of two components in the aqueous
             *        phase of the Soreide-Whitson variant of Peng-Robinson,
             *        \f$k = b_1 + b_2 T_r + b_3 T_r^2\f$.
             *
             * The coefficients \f$b_1\f$, \f$b_2\f$ and \f$b_3\f$ of a component
             * pair are those of BICAQ1, BICAQ2 and BICAQ3 when given.  The
             * defaults, with the salinity \f$c_s\f$ as the molality of NaCl in
             * mol/kg of water, are:
             *
             * - between H2O and N2,
             *   \f$b_1 = -1.70235 (1 + 0.025587 c_s^{0.75})\f$,
             *   \f$b_2 = 0.44338 (1 + 0.08126 c_s^{0.75})\f$ and \f$b_3 = 0\f$;
             * - between H2O and CO2,
             *   \f$b_1 = -0.31092 (1 + 0.15587 c_s^{0.7505})
             *          - 21.2566 \exp(-6.7222 T_r - c_s)\f$,
             *   \f$b_2 = 0.23580 (1 + 0.17837 c_s^{0.979})\f$ and \f$b_3 = 0\f$,
             *   where a given \f$b_1\f$ replaces the exponential term as well;
             * - between H2O and H2S, \f$b_1 = -0.20441\f$, \f$b_2 = 0.23426\f$ and
             *   \f$b_3 = 0\f$;
             * - between H2O and any other component, with acentric factor
             *   \f$\omega > 0\f$,
             *   \f$b_1 = (1.1120 - 1.7369 \omega^{-0.1}) (1 + 0.017407 c_s)\f$,
             *   \f$b_2 = (1.1001 + 0.8360 \omega) (1 + 0.033516 c_s)\f$ and
             *   \f$b_3 = (-0.15742 - 1.0988 \omega) (1 + 0.011478 c_s)\f$;
             *   initFromState() and setGasWat() throw a std::runtime_error when
             *   such a component needs the default but has \f$\omega \le 0\f$;
             * - between two components other than H2O, \f$b_1\f$ is
             *   interactionCoefficient(), and \f$b_2 = b_3 = 0\f$.
             *
             * \f$T_r\f$ is the reduced temperature of the component other than
             * H2O, or, for a pair without H2O, of the component with the lower
             * index.
             *
             * \param comp1Idx Component 1 index
             * \param comp2Idx Component 2 index
             * \param temperature The temperature [K].
             *
             * \throw std::logic_error for two different components without the
             *        GASWAT input
             */
            template <class Evaluation>
            Evaluation aqueousInteractionCoefficient(unsigned comp1Idx, unsigned comp2Idx,
                                                     const Evaluation& temperature) const
            {
                using std::exp;

                assert(isConsistent());
                assert(comp1Idx < numComponents);
                assert(comp2Idx < numComponents);
                if (comp1Idx == comp2Idx) {
                    return Evaluation(0.0);
                }
                const auto& coefficients = aqueous_interactions;
                if (coefficients.empty()) {
                    throw std::logic_error("The aqueous interaction coefficients need the "
                                           "GASWAT input of the fluid system.");
                }

                const auto [column, row] = std::minmax(comp1Idx, comp2Idx);
                const auto& pair = coefficients[row * (row - 1) / 2 + column];
                const Evaluation Tr = temperature / pair.critical_temperature;
                Evaluation k = Tr * (pair.b2 + Tr * pair.b3) + pair.b1;
                if (pair.exponential_b1 != 0.0) {
                    k += pair.exponential_b1 * exp(-6.7222 * Tr);
                }
                return k;
            }

            /*!
             * \brief The cubic-plus-association equation of state of the
             *        region, or nullptr when the region uses its cubic alone.
             */
            const CPA* cpa() const
            { return cpa_eos ? &*cpa_eos : nullptr; }

        private:
            friend GenericOilGasWaterFluidSystem;

            const ComponentParam& component_(unsigned compIdx) const
            {
                assert(isConsistent());
                assert(compIdx < numComponents);
                return components[compIdx];
            }

            // The coefficients of the aqueous interaction coefficient of a
            // component pair, k = b1 + exponential_b1 exp(-6.7222 Tr) + b2 Tr
            // + b3 Tr^2, with Tr = T / critical_temperature.
            struct AqueousInteraction {
                Scalar b1 = 0.0;
                Scalar b2 = 0.0;
                Scalar b3 = 0.0;
                Scalar exponential_b1 = 0.0;
                Scalar critical_temperature = 1.0;
            };

            std::vector<ComponentParam> components;
            std::vector<Scalar> interaction_coefficients;
            EOSType eos_type = EOSType::PR;
            // Empty without the GASWAT input.
            std::vector<AqueousInteraction> aqueous_interactions;
            std::optional<CPA> cpa_eos;
        };

        /*!
         * \brief The component properties and equation of state of a
         *        reservoir EOS region.
         *
         * \param eosRegionIdx The reservoir EOS region.
         * \throw std::out_of_range if the fluid system does not have the region
         */
        static const EosRegion& eosRegion(unsigned eosRegionIdx)
        {
            if (eosRegionIdx >= numEosRegions()) {
                throw std::out_of_range {
                    fmt::format("EOS region {} is selected, but the fluid system has {}.",
                                eosRegionIdx + 1, numEosRegions())
                };
            }
            return eos_regions_[eosRegionIdx];
        }

        /*!
         * \brief Set the equation of state of a fluid system set up without a
         *        deck. It is Peng-Robinson unless set here.
         *
         * A deck fills absent OMEGAA and OMEGAB entries with the constants of
         * its equation of state, so a fluid system initialised from a deck
         * keeps the deck's equation of state and rejects the call.
         */
        static void setEosType(const EOSType type)
        {
            if (eos_type_from_deck_) {
                throw std::logic_error("The equation of state of a fluid system "
                                       "initialised from a deck cannot be changed.");
            }
            if (type == EOSType::PRSW && eos_regions_.front().cpa()) {
                throw std::logic_error("PRSW cannot be combined with CPA.");
            }
            eos_regions_.front().eos_type = type;
        }

        /*!
         * \brief The component that makes a phase aqueous, named H2O.
         *
         * \throws std::runtime_error when there is no such component.
         */
        static unsigned waterComponentIndex()
        {
            for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
                if (componentName(compIdx) == "H2O") {
                    return compIdx;
                }
            }
            throw std::runtime_error("The aqueous phase needs a component named H2O.");
        }

        /*!
         * \brief The three-phase flash with the cubic-plus-association equation
         *        of state of a reservoir EOS region.
         *
         * \param tolerance The largest difference between phases in the
         *        logarithm of the fugacity of a component at convergence.
         */
        static ThreePhasePTFlash<Scalar, NumComp> threePhaseFlash(unsigned eosRegionIdx,
                                                                  Scalar tolerance)
        {
            const auto& region = eosRegion(eosRegionIdx);
            const CPA* eos = region.cpa();
            if (eos == nullptr) {
                throw std::logic_error("The three-phase flash needs the "
                                       "cubic-plus-association equation of state.");
            }
            using Flash = ThreePhasePTFlash<Scalar, NumComp>;
            std::array<typename Flash::Component, NumComp> components;
            for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
                components[compIdx] = {molarMass(compIdx),
                                       region.criticalTemperature(compIdx),
                                       region.criticalPressure(compIdx),
                                       region.criticalVolume(compIdx) * Scalar {1e-3},
                                       region.acentricFactor(compIdx)};
            }
            return Flash(*eos, components, waterComponentIndex(), tolerance);
        }

        /*!
         * \brief Whether a component stays in the liquid phase: the ions of
         *        the cubic-plus-association equation of state.
         *
         * \copydetails Doxygen::compIdxParam
         */
        static bool isNonVolatile(unsigned compIdx)
        {
            if (eos_regions_.empty()) {
                return false;
            }
            const auto* eos = eos_regions_.front().cpa();
            return eos != nullptr && eos->isIon(compIdx);
        }

        /*!
         * \brief Use the cubic-plus-association equation of state in a fluid
         *        system set up without a deck.
         *
         * The components added with addComponent() still give the starting
         * estimates and the phase labels of the flash.
         */
        static void setCpa(const CPA& eos)
        {
            if (eos_type_from_deck_) {
                throw std::logic_error("The equation of state of a fluid system "
                                       "initialised from a deck cannot be changed.");
            }
            if (isGasWat() || eos_regions_.front().eosType() == EOSType::PRSW) {
                throw std::logic_error("CPA cannot be combined with GASWAT or PRSW.");
            }
            eos.checkSiteFractionSolver();
            eos_regions_.front().cpa_eos = eos;
        }

        //! \copydoc BaseFluidSystem::molarMass
        static Scalar molarMass(unsigned compIdx)
        {
            assert(isConsistent());
            assert(compIdx < numComponents);

            return eos_regions_.front().components[compIdx].molar_mass;
        }

        /*!
         * \brief Coefficients for the Lorentz-Bray-Clark viscosity correlation.
         *
         * Defaults to the standard LBC coefficients unless modified
         * with the LBCCOEF keyword.
         */
        static const std::array<Scalar, 5>& lbcCoefficients()
        { return lbc_coefficients_; }

        /*!
         * \brief Whether the fluid system has the GASWAT input.
         *
         * The liquid phase of the equation of state, oilPhaseIdx, is then the
         * aqueous phase, and H2O is one of the components.
         */
        static bool isGasWat()
        {
            return water_component_ >= 0;
        }

        //! \copydoc BaseFluidSystem::isWaterComponent
        static bool isWaterComponent(unsigned compIdx)
        {
            return static_cast<int>(compIdx) == water_component_;
        }

        /*!
         * \brief The coefficients \f$a_1\f$, \f$a_2\f$ and \f$a_3\f$ of the
         *        Soreide-Whitson alpha function of H2O.
         *
         * Those AQCOEF does not give are \f$a_1 = 0.4530\f$,
         * \f$a_2 = 1 - 0.0103 c_s^{1.1}\f$ and \f$a_3 = 0.0034\f$, where
         * \f$c_s\f$ is the salinity, the molality of NaCl in mol/kg of water.
         */
        static const std::array<Scalar, 3>& waterAlphaCoefficients()
        {
            return water_alpha_coefficients_;
        }

        //! \copydoc BaseFluidSystem::phaseName
        static std::string_view phaseName(unsigned phaseIdx)
        {
                static const std::string_view name[] = {"o",  // oleic phase
                                                        "g",  // gas phase
                                                        "w"};  // aqueous phase

                assert(phaseIdx < numPhases);

                // With GASWAT, the liquid phase of the equation of state is aqueous
                if (isGasWat() && phaseIdx == oilPhaseIdx) {
                    return name[waterPhaseIdx];
                }

                return name[phaseIdx];
        }

        //! \copydoc BaseFluidSystem::componentName
        static std::string_view componentName(unsigned compIdx)
        {
            assert(isConsistent());
            assert(compIdx < numComponents);

            return eos_regions_.front().components[compIdx].name;
        }

        /*!
         * \copydoc BaseFluidSystem::density
         */
        template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCacheEval = LhsEval>
        static LhsEval density(const FluidState& fluidState,
                               const ParameterCache<ParamCacheEval>& paramCache,
                               unsigned phaseIdx)
        {
            assert(isConsistent());
            assert(phaseIdx < numPhases);

            if (phaseIdx == oilPhaseIdx || phaseIdx == gasPhaseIdx || compositionalWater) {
                // Density uses the translated volume; fugacity coefficients
                // use the unshifted equation-of-state root.
                const auto Vm = paramCache.correctedMolarVolume(phaseIdx);
                return decay<LhsEval>(fluidState.averageMolarMass(phaseIdx) / Vm);
            }
            else {
                const LhsEval& p = decay<LhsEval>(fluidState.pressure(phaseIdx));
                const LhsEval& T = decay<LhsEval>(fluidState.temperature(phaseIdx));
                const unsigned pvtRegionIdx = paramCache.pvtRegionIndex();
                const Scalar& rho_w_ref = waterPvt_->waterReferenceDensity(pvtRegionIdx);
                const LhsEval& bw = waterPvt_->inverseFormationVolumeFactor(pvtRegionIdx, T, p, LhsEval(0.0), LhsEval(0.0));
                return rho_w_ref * bw;
            }

            return {};
        }

        //! \copydoc BaseFluidSystem::viscosity
        template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCacheEval = LhsEval>
        static LhsEval viscosity(const FluidState& fluidState,
                                 const ParameterCache<ParamCacheEval>& paramCache,
                                 unsigned phaseIdx)
        {
            assert(isConsistent());
            assert(phaseIdx < numPhases);

            if (phaseIdx == oilPhaseIdx || phaseIdx == gasPhaseIdx) {
                // LBC is a reduced-density correlation, so use the physical
                // molar density after applying SSHIFT.
                const auto rho = density(fluidState, paramCache, phaseIdx);
                const auto molarDensity = rho / fluidState.averageMolarMass(phaseIdx);
                return decay<LhsEval>(
                    ViscosityModel::LBCWithMolarDensity(fluidState, molarDensity, phaseIdx,
                                                        paramCache.eosRegion()));
            }
            else {
                // Also the aqueous phase of the flash takes the viscosity of water.
                const LhsEval& p = decay<LhsEval>(fluidState.pressure(phaseIdx));
                const LhsEval& T = decay<LhsEval>(fluidState.temperature(phaseIdx));
                return waterPvt_->viscosity(paramCache.pvtRegionIndex(), T, p, LhsEval(0.0), LhsEval(0.0));
            }
        }

        /*!
         * \copydoc BaseFluidSystem::fugacityCoefficient
         *
         * The cubic EOS is evaluated on the unshifted root, and the SSHIFT
         * translation enters as the per-component factor exp(-p s_c b_c /
         * (R T)), written here as exp(-s_c B_c) since B_c = b_c p / (R T).
         * The factor is the same in both phases at equal phase pressure and
         * temperature, so it cancels from the equilibrium ratios and leaves
         * the phase split untouched.
         */
        template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCacheEval = LhsEval>
        static LhsEval fugacityCoefficient(const FluidState& fluidState,
                                           const ParameterCache<ParamCacheEval>& paramCache,
                                           unsigned phaseIdx,
                                           unsigned compIdx)
        {
            if (waterEnabled && phaseIdx == static_cast<unsigned int>(waterPhaseIdx))
                return LhsEval(0.0);

            assert(isConsistent());
            assert(phaseIdx < numPhases);
            assert(compIdx < numComponents);

            if (paramCache.eosRegion().cpa() != nullptr) {
                const auto phi = exp(paramCache.lnFugacityCoefficient(phaseIdx, compIdx));
                if constexpr (std::is_floating_point_v<ParamCacheEval>) {
                    return LhsEval(phi);
                } else {
                    return decay<LhsEval>(phi);
                }
            }

            const auto fugCoeff =
                CubicEOS::computeFugacityCoefficient(fluidState, paramCache, phaseIdx, compIdx);
            const auto translation =
                exp(-paramCache.eosRegion().volumeShift(compIdx)
                    * paramCache.Bi(phaseIdx, compIdx));

            return decay<LhsEval>(fugCoeff * translation);
        }

        // TODO: the following interfaces are needed by function checkFluidSystem()
        //! \copydoc BaseFluidSystem::isCompressible
        static bool isCompressible([[maybe_unused]] unsigned phaseIdx)
        {
            assert(phaseIdx < numPhases);

            return true;
        }

        //! \copydoc BaseFluidSystem::isIdealMixture
        static bool isIdealMixture([[maybe_unused]] unsigned phaseIdx)
        {
            assert(phaseIdx < numPhases);

            return false;
        }

        //! \copydoc BaseFluidSystem::isLiquid
        static bool isLiquid(unsigned phaseIdx)
        {
            assert(phaseIdx < numPhases);

            return (phaseIdx == oilPhaseIdx);
        }

        //! \copydoc BaseFluidSystem::isIdealGas
        static bool isIdealGas(unsigned phaseIdx)
        {
            assert(phaseIdx < numPhases);

            return (phaseIdx == gasPhaseIdx);
        }
        // the following funcitons are needed to compile the GenericOutputBlackoilModule
        // not implemented for this FluidSystem yet
        template <class LhsEval>
        static LhsEval convertXwGToxwG(const LhsEval&, unsigned)
        {
            assert(false && "convertXwGToxwG not implemented for GenericOilGasWaterFluidSystem!");
            return 0.;
        }
        template <class LhsEval>
        static LhsEval convertXoGToxoG(const LhsEval&, unsigned)
        {
            assert(false && "convertXoGToxoG not implemented for GenericOilGasWaterFluidSystem!");
            return 0.;
        }

        template <class LhsEval>
        static LhsEval convertxoGToXoG(const LhsEval&, unsigned)
        {
            assert(false && "convertxoGToXoG not implemented for GenericOilGasWaterFluidSystem!");
            return 0.;
        }

        template <class LhsEval>
        static LhsEval convertXgOToxgO(const LhsEval&, unsigned)
        {
            assert(false && "convertXgOToxgO not implemented for GenericOilGasWaterFluidSystem!");
            return 0.;
        }

        template <class LhsEval>
        static LhsEval convertRswToXwG(const LhsEval&, unsigned)
        {
            assert(false && "convertRswToXwG not implemented for GenericOilGasWaterFluidSystem!");
            return 0.;
        }

        template <class LhsEval>
        static LhsEval convertRvwToXgW(const LhsEval&, unsigned)
        {
            assert(false && "convertRvwToXgW not implemented for GenericOilGasWaterFluidSystem!");
            return 0.;
        }

        template <class LhsEval>
        static LhsEval convertXgWToxgW(const LhsEval&, unsigned)
        {
            assert(false && "convertXgWToxgW not implemented for GenericOilGasWaterFluidSystem!");
            return 0.;
        }

        static bool enableDissolvedGas()
        {
            return false;
        }

        static bool enableDissolvedGasInWater()
        {
            return false;
        }

        static bool enableVaporizedWater()
        {
            return false;
        }

        static bool enableVaporizedOil()
        {
            return false;
        }

        static bool enableDiffusion()
        {
            return enable_diffusion_;
        }

        /*!
         * \brief The molecular diffusion coefficient [m^2/s] of a component in
         *        a phase.
         */
        template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
        static LhsEval diffusionCoefficient(const FluidState& /*fluidState*/,
                                            ParamCache& /*paramCache*/,
                                            unsigned phaseIdx,
                                            unsigned compIdx)
        {
            assert(phaseIdx < numPhases);
            assert(compIdx < numComponents);

            return diffusion_coefficients_[phaseIdx][compIdx];
        }

    private:
        static bool isConsistent() {
            return eos_regions_.front().components.size() == NumComp;
        }

        static std::array<Scalar, 3>
        waterAlphaCoefficients_(const CompositionalConfig::GasWatProps& props)
        {
            // A1 and A3 always have values; the default of A2 depends on the
            // salinity.
            const auto& given = props.alpha_coefficients;
            return {
                static_cast<Scalar>(given[0].value()),
                static_cast<Scalar>(given[1].value_or(1.0 - 0.0103 * std::pow(props.salinity, 1.1))),
                static_cast<Scalar>(given[2].value()),
            };
        }

        // The aqueous interaction coefficients of every component pair of an
        // EOS region; see aqueousInteractionCoefficient().
        static std::vector<typename EosRegion::AqueousInteraction>
        aqueousInteractions_(const CompositionalConfig::GasWatProps& props,
                             const EosRegion& region,
                             const std::size_t eosRegionIdx)
        {
            const double cs = props.salinity;
            const int water = props.water_component;

            std::vector<typename EosRegion::AqueousInteraction> interactions;
            interactions.reserve(static_cast<std::size_t>(numComponents) * (numComponents - 1) / 2);
            for (unsigned row = 1; row < numComponents; ++row) {
                for (unsigned column = 0; column < row; ++column) {
                    const std::size_t pair = row * (row - 1) / 2 + column;
                    const auto given = [&props, pair](const std::size_t n) -> std::optional<double> {
                        const auto& coefficients = props.aqueous_interaction[n];
                        return coefficients.empty() ? std::nullopt : coefficients[pair];
                    };
                    const std::array b {given(0), given(1), given(2)};

                    const bool with_water = static_cast<int>(row) == water
                        || static_cast<int>(column) == water;
                    const unsigned other = static_cast<int>(column) == water ? row : column;
                    const auto& component = region.components[other];

                    // Default b1, b2, b3 and exponential factor: own forms for H2O
                    // with N2, CO2 or H2S, omega-based with others, gas BIC without H2O.
                    std::array<double, 4> d {0.0, 0.0, 0.0, 0.0};
                    if (b[0] && b[1] && b[2]) {
                        // All given; the defaults are not needed.
                    }
                    else if (!with_water) {
                        d[0] = region.interaction_coefficients.empty()
                            ? 0.0 : region.interaction_coefficients[pair];
                    }
                    else if (static_cast<int>(other) == props.nitrogen_component) {
                        const double scale = std::pow(cs, 0.75);
                        d[0] = -1.70235 * (1 + 0.025587 * scale);
                        d[1] = 0.44338 * (1 + 0.08126 * scale);
                    }
                    else if (static_cast<int>(other) == props.carbon_dioxide_component) {
                        d[0] = -0.31092 * (1 + 0.15587 * std::pow(cs, 0.7505));
                        d[1] = 0.23580 * (1 + 0.17837 * std::pow(cs, 0.979));
                        d[3] = -21.2566 * std::exp(-cs);
                    }
                    else if (static_cast<int>(other) == props.hydrogen_sulfide_component) {
                        d[0] = -0.20441;
                        d[1] = 0.23426;
                    }
                    else {
                        const double omega = component.acentric_factor;
                        if (!(omega > 0.0)) {
                            throw std::runtime_error {
                                fmt::format("The default aqueous interaction coefficient "
                                            "between H2O and {} in EOS region {} needs a "
                                            "positive acentric factor, but it is {}. Give "
                                            "the coefficients with BICAQ1, BICAQ2 and BICAQ3.",
                                            component.name, eosRegionIdx + 1, omega)
                            };
                        }
                        d[0] = (1.1120 - 1.7369 * std::pow(omega, -0.1)) * (1 + 0.017407 * cs);
                        d[1] = (1.1001 + 0.8360 * omega) * (1 + 0.033516 * cs);
                        d[2] = (-0.15742 - 1.0988 * omega) * (1 + 0.011478 * cs);
                    }

                    interactions.push_back({
                        .b1 = static_cast<Scalar>(b[0].value_or(d[0])),
                        .b2 = static_cast<Scalar>(b[1].value_or(d[1])),
                        .b3 = static_cast<Scalar>(b[2].value_or(d[2])),
                        .exponential_b1 = static_cast<Scalar>(b[0] ? 0.0 : d[3]),
                        .critical_temperature = component.critic_temp,
                    });
                }
            }
            return interactions;
        }

        // The cubic part takes the critical properties, OMEGAA, OMEGAB, the
        // acentric factor and BIC as the cubic alone does, unless CPACOMP and
        // CPABIC replace them.
        static CPA makeCpa_(const CompositionalConfig::CPAProps& props, const EosRegion& region)
        {
            using CPAProps = CompositionalConfig::CPAProps;
            using PR = PRParams<Scalar, GenericOilGasWaterFluidSystem>;
            using SRK = SRKParams<Scalar, GenericOilGasWaterFluidSystem>;
            constexpr Scalar R = Constants<Scalar>::R;

            const bool srk = region.eos_type == EOSType::SRK;
            const Scalar omega_a = srk ? SRK::omegaA() : PR::omegaA();
            const Scalar omega_b = srk ? SRK::calcOmegaB() : PR::calcOmegaB();

            CPA eos;
            eos.setCubic(srk ? CPA::Cubic::SRK : CPA::Cubic::PR);
            eos.setSiteFractionSolver(props.site_fractions == CPAProps::SiteFractions::Explicit
                                          ? CPA::SiteFractionSolver::ExplicitSolvation
                                          : CPA::SiteFractionSolver::Exact);

            const auto& components = region.components;
            for (int i = 0; i < numComponents; ++i) {
                const auto& c = components[i];
                const Scalar RTc = R * c.critic_temp;
                eos.setComponent(i, {
                    .criticalTemperature = c.critic_temp,
                    .a0 = c.omega_a.value_or(omega_a) * RTc * RTc / c.critic_pres,
                    .c1 = srk ? SRK::fOmega(c.acentric_factor)
                              : PR::fOmega(c.acentric_factor,
                                           region.eos_type == EOSType::PRCORR),
                    .b = c.omega_b.value_or(omega_b) * RTc / c.critic_pres,
                });
                const auto& bic = region.interaction_coefficients;
                for (int j = 0; j < i && !bic.empty(); ++j) {
                    eos.setBinaryInteraction(i, j, bic[i * (i - 1) / 2 + j]);
                }
            }

            const auto polynomial = [&components](const std::size_t first,
                                                  const std::vector<double>& coefficients) {
                return typename CPA::TemperaturePolynomial {
                    components[first].critic_temp,
                    std::vector<Scalar>(coefficients.begin(), coefficients.end())};
            };

            for (const auto& c : props.components) {
                auto params = eos.component(c.index);
                params.a0 = c.a0.value_or(params.a0);
                params.b = c.b.value_or(params.b);
                params.c1 = c.c1.value_or(params.c1);
                eos.setComponent(c.index, params);
                if (c.energy > 0.0) {
                    eos.setAssociation(c.index, c.energy, c.volume);
                }
                if (c.positive_sites > 0) {
                    eos.addSites(c.index, c.positive_sites, CPA::SiteType::Positive);
                }
                if (c.negative_sites > 0) {
                    eos.addSites(c.index, c.negative_sites, CPA::SiteType::Negative);
                }
                if (c.bipolar_sites > 0) {
                    eos.addSites(c.index, c.bipolar_sites, CPA::SiteType::Bipolar);
                }
            }

            const auto self_associates = [&props](const std::size_t index) {
                return std::ranges::any_of(props.components, [index](const auto& c)
                                           { return c.index == index && c.energy > 0.0; });
            };
            for (const auto& cross : props.cross) {
                using Rule = typename CPA::CrossAssociation::Rule;
                typename CPA::CrossAssociation rule;
                switch (cross.rule) {
                case CPAProps::CrossRule::CR1: rule.rule = Rule::CR1; break;
                case CPAProps::CrossRule::Elliott: rule.rule = Rule::Elliott; break;
                case CPAProps::CrossRule::None: rule.rule = Rule::None; break;
                case CPAProps::CrossRule::Solvation:
                    rule.rule = Rule::ScaledSelf;
                    rule.reference = self_associates(cross.pair.first) ? cross.pair.first
                                                                        : cross.pair.second;
                    rule.factor = polynomial(cross.pair.first, cross.pair.coefficients);
                    break;
                }
                eos.setCrossAssociation(cross.pair.first, cross.pair.second, rule);
            }

            for (const auto& bic : props.interaction_coefficients) {
                eos.setBinaryInteraction(bic.first, bic.second,
                                         polynomial(bic.first, bic.coefficients));
            }

            for (const auto& ion : props.ions) {
                eos.setIon(ion.index, {ion.charge, static_cast<Scalar>(ion.diameter),
                                       static_cast<Scalar>(ion.born_radius)});
            }
            for (const auto& d : props.dielectrics) {
                eos.setDielectric(d.index, {static_cast<Scalar>(d.polarizability_volume),
                                            static_cast<Scalar>(d.dipole_moment),
                                            polynomial(d.index, d.g_factor)});
            }

            eos.checkSiteFractionSolver();
            return eos;
        }

        // Every reservoir EOS region; a fluid system set up without a deck has one.
        static std::vector<EosRegion> eos_regions_;
        static bool eos_type_from_deck_;
        static std::array<Scalar, 5> lbc_coefficients_;
        static std::shared_ptr<WaterPvt> waterPvt_;
        static int water_component_;
        static std::array<Scalar, 3> water_alpha_coefficients_;
        static bool enable_diffusion_;
        static DiffusionCoefficients diffusion_coefficients_;

    public:
        static std::string printComponentParams() {
            std::string result = "Components Information:\n";
            for (const auto& param : eos_regions_.front().components) {
                result += fmt::format("Name: {}\n", param.name);
                result += fmt::format("Molar Mass: {} kg/mol\n", param.molar_mass);
                result += fmt::format("Critical Temperature: {} K\n", param.critic_temp);
                result += fmt::format("Critical Pressure: {} Pascal\n", param.critic_pres);
                result += fmt::format("Critical Volume: {} m^3/kmol\n", param.critic_vol);
                result += fmt::format("Acentric Factor: {}\n", param.acentric_factor);
                result += "---------------------------------\n";
            }
            return result;
        }
    };

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    std::vector<typename GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::EosRegion>
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::eos_regions_(1);

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    Scalar
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::surfaceTemperature =
        GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::defaultSurfaceTemperature();

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    bool
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::eos_type_from_deck_ = false;

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    std::array<Scalar, 5>
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::lbc_coefficients_ =
        ViscosityModel::defaultLBCCoefficients();

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    std::shared_ptr<WaterPvtMultiplexer<Scalar> >
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::waterPvt_;

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    int GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::water_component_ = -1;

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    std::array<Scalar, 3>
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::water_alpha_coefficients_{};

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    bool
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::enable_diffusion_ = false;

    template <class Scalar, int NumComp, bool enableWater, bool enableCompositionalWater>
    typename GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::DiffusionCoefficients
    GenericOilGasWaterFluidSystem<Scalar, NumComp, enableWater, enableCompositionalWater>::diffusion_coefficients_{};

}
#endif // OPM_GENERIC_OIL_GAS_WATER_FLUIDSYSTEM_HPP
