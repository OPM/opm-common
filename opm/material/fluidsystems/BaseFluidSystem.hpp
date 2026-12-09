// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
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
/*!
 * \file
 * \copydoc Opm::BaseFluidSystem
 */
#ifndef OPM_BASE_FLUID_SYSTEM_HPP
#define OPM_BASE_FLUID_SYSTEM_HPP

#include <opm/common/utility/DemangledType.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Opm {

/*!
 * \ingroup Fluidsystems
 * \brief The base class for all fluid systems.
 */
template <class ScalarT, class Implementation>
class BaseFluidSystem
{
public:
    /*!
     * \brief The type used for scalar quantities.
     */
    typedef ScalarT Scalar;

    /*!
     * \brief The type of the fluid system's parameter cache
     *
     * The parameter cache can be used to avoid re-calculating expensive parameters for
     * multiple quantities. Be aware that what the parameter cache actually does is
     * specific for each fluid system and that it is opaque outside the fluid system.
     */
    template <class Evaluation>
    struct ParameterCache {
        ParameterCache() = delete; // derived fluid systems must specify this class!
    };

    //! Number of chemical species in the fluid system
    static const int numComponents = -1000;

    //! Number of fluid phases in the fluid system
    static const int numPhases = -2000;

    /*!
     * \brief Return the human readable name of a fluid phase
     *
     * \copydoc Doxygen::phaseIdxParam
     */
    static std::string_view phaseName(unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("phaseName"));
    }

    /*!
     * \brief Return whether a phase is liquid
     *
     * \copydoc Doxygen::phaseIdxParam
     */
    static bool isLiquid(unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("isLiquid"));
    }

    /*!
     * \brief Returns true if and only if a fluid phase is assumed to
     *        be an ideal mixture.
     *
     * We define an ideal mixture as a fluid phase where the fugacity
     * coefficients of all components times the pressure of the phase
     * are independent on the fluid composition. This assumption is true
     * if Henry's law and Rault's law apply. If you are unsure what
     * this function should return, it is safe to return false. The
     * only damage done will be (slightly) increased computation times
     * in some cases.
     *
     * \copydoc Doxygen::phaseIdxParam
     */
    static bool isIdealMixture(unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("isIdealMixture"));
    }

    /*!
     * \brief Returns true if and only if a fluid phase is assumed to
     *        be compressible.
     *
     * Compressible means that the partial derivative of the density
     * to the fluid pressure is always larger than zero.
     *
     * \copydoc Doxygen::phaseIdxParam
     */
    static bool isCompressible(unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("isCompressible"));
    }

    /*!
     * \brief Returns true if and only if a fluid phase is assumed to
     *        be an ideal gas.
     *
     * \copydoc Doxygen::phaseIdxParam
     */
    static bool isIdealGas(unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("isIdealGas"));
    }

    /*!
     * \brief Return the human readable name of a component
     *
     * \copydoc Doxygen::compIdxParam
     */
    static std::string_view componentName(unsigned /*compIdx*/)
    {
        throw std::runtime_error(not_implemented("componentName"));
    }

    /*!
     * \brief Return the molar mass of a component in [kg/mol].
     *
     * \copydoc Doxygen::compIdxParam
     */
    static Scalar molarMass(unsigned /*compIdx*/)
    {
        throw std::runtime_error(not_implemented("molarMass"));
    }

    /*!
     * \brief Return the acetntric factor of a component.
     *
     * \copydoc Doxygen::compIdxParam
     */
    static Scalar acentricFactor(unsigned /*compIdx*/)
    {
        throw std::runtime_error(not_implemented("acentricFactor"));
    }

    // Defaults for a fluid system with a single reservoir EOS region. A fluid
    // system with several, or with more EOS inputs, provides its own.

    /*!
     * \brief The number of reservoir EOS regions.
     */
    static constexpr std::size_t numEosRegions()
    { return 1; }

    /*!
     * \brief The single reservoir EOS region: the fluid system's component
     *        properties, without volume translation or OMEGAA/OMEGAB.
     */
    class EosRegion
    {
    public:
        //! The equation of state.
        auto eosType() const
        { return Implementation::eosType(); }

        //! \copydoc BaseFluidSystem::acentricFactor
        Scalar acentricFactor(unsigned compIdx) const
        { return Implementation::acentricFactor(compIdx); }

        //! The critical temperature of a component [K].
        Scalar criticalTemperature(unsigned compIdx) const
        { return Implementation::criticalTemperature(compIdx); }

        //! The critical pressure of a component [Pa].
        Scalar criticalPressure(unsigned compIdx) const
        { return Implementation::criticalPressure(compIdx); }

        //! The critical volume of a component [m^3/kmol].
        Scalar criticalVolume(unsigned compIdx) const
        { return Implementation::criticalVolume(compIdx); }

        //! The binary interaction coefficient of two components.
        Scalar interactionCoefficient(unsigned comp1Idx, unsigned comp2Idx) const
        { return Implementation::interactionCoefficient(comp1Idx, comp2Idx); }

        /*!
         * \brief The interaction coefficient of two components in the aqueous
         *        phase of the Soreide-Whitson variant of Peng-Robinson.
         *
         * \param comp1Idx Component 1 index
         * \param comp2Idx Component 2 index
         * \param temperature The temperature [K].
         */
        template <class Evaluation>
        Evaluation aqueousInteractionCoefficient(unsigned /*comp1Idx*/,
                                                 unsigned /*comp2Idx*/,
                                                 const Evaluation& /*temperature*/) const
        {
            throw std::runtime_error(not_implemented("aqueousInteractionCoefficient"));
        }

        //! The dimensionless volume-translation coefficient of a component: none.
        constexpr Scalar volumeShift(unsigned /*compIdx*/) const
        { return 0; }

        //! The \f$\Omega_a\f$ of a component: the constant of the equation of state.
        constexpr std::optional<Scalar> omegaA(unsigned /*compIdx*/) const
        { return std::nullopt; }

        //! The \f$\Omega_b\f$ of a component: the constant of the equation of state.
        constexpr std::optional<Scalar> omegaB(unsigned /*compIdx*/) const
        { return std::nullopt; }
    };

    /*!
     * \brief The component properties and equation of state of a reservoir
     *        EOS region.
     *
     * \param eosRegionIdx The reservoir EOS region.
     * \throw std::out_of_range if the fluid system does not have the region
     */
    static EosRegion eosRegion(unsigned eosRegionIdx)
    {
        if (eosRegionIdx >= numEosRegions()) {
            throw std::out_of_range {
                "EOS region " + std::to_string(eosRegionIdx + 1)
                + " is selected, but the fluid system has 1."
            };
        }
        return {};
    }

    /*!
     * \brief Whether the fluid system has the GASWAT input, with an aqueous
     *        liquid phase and H2O as a component of the equation of state.
     */
    static constexpr bool isGasWat()
    { return false; }

    /*!
     * \brief Whether a component is H2O, the component with the
     *        Soreide-Whitson alpha function.
     *
     * \copydoc Doxygen::compIdxParam
     */
    static bool isWaterComponent(unsigned /*compIdx*/)
    {
        throw std::runtime_error(not_implemented("isWaterComponent"));
    }

    /*!
     * \brief The index of H2O with the GASWAT input.
     */
    static unsigned waterComponentIndex()
    {
        throw std::runtime_error(not_implemented("waterComponentIndex"));
    }

    /*!
     * \brief The coefficients \f$a_1\f$, \f$a_2\f$ and \f$a_3\f$ of the
     *        Soreide-Whitson alpha function of H2O.
     */
    static std::array<Scalar, 3> waterAlphaCoefficients()
    {
        throw std::runtime_error(not_implemented("waterAlphaCoefficients"));
    }

    /*!
     * \brief Initialize the fluid system's static parameters
     */
    static void init()
    { }

    /*!
     * \brief Calculate the density [kg/m^3] of a fluid phase
     *
     * \copydoc Doxygen::fluidSystemBaseParams
     * \copydoc Doxygen::phaseIdxParam
     */
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
    static LhsEval density(const FluidState& /*fluidState*/,
                           const ParamCache& /*paramCache*/,
                           unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("density"));
    }

    /*!
     * \brief Calculate the fugacity coefficient [Pa] of an individual
     *        component in a fluid phase
     *
     * The fugacity coefficient \f$\phi_\kappa\f$ is connected to the
     * fugacity \f$f_\kappa\f$ and the component's molarity
     * \f$x_\kappa\f$ by means of the relation
     *
     * \f[ f_\kappa = \phi_\kappa\,x_{\kappa} \f]
     *
     * \copydoc Doxygen::fluidSystemBaseParams
     * \copydoc Doxygen::phaseIdxParam
     * \copydoc Doxygen::compIdxParam
     */
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
    static LhsEval fugacityCoefficient(const FluidState& /*fluidState*/,
                                       ParamCache& /*paramCache*/,
                                       unsigned /*phaseIdx*/,
                                       unsigned /*compIdx*/)
    {
        throw std::runtime_error(not_implemented("fugacityCoefficient"));
    }

    /*!
     * \brief Calculate the dynamic viscosity of a fluid phase [Pa*s]
     *
     * \copydoc Doxygen::fluidSystemBaseParams
     * \copydoc Doxygen::phaseIdxParam
     */
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
    static LhsEval viscosity(const FluidState& /*fluidState*/,
                             ParamCache& /*paramCache*/,
                             unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("viscosity"));
    }

    /*!
     * \brief Calculate the binary molecular diffusion coefficient for
     *        a component in a fluid phase [mol^2 * s / (kg*m^3)]
     *
     * Molecular diffusion of a compoent \f$\kappa\f$ is caused by a
     * gradient of the mole fraction and follows the law
     *
     * \f[ J = - D \mathbf{grad} x^\kappa_\alpha \f]
     *
     * where \f$x_\alpha^\kappa\f$ is the component's mole fraction in
     * phase \f$\alpha\f$, \f$D\f$ is the diffusion coefficient and
     * \f$J\f$ is the diffusive flux.
     *
     * \copydoc Doxygen::fluidSystemBaseParams
     * \copydoc Doxygen::phaseIdxParam
     * \copydoc Doxygen::compIdxParam
     */
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
    static LhsEval diffusionCoefficient(const FluidState& /*fluidState*/,
                                        ParamCache& /*paramCache*/,
                                        unsigned /*phaseIdx*/,
                                        unsigned /*compIdx*/)
    {
        throw std::runtime_error(not_implemented("diffusionCoefficient"));
    }

    /*!
     * \brief Given a phase's composition, temperature, pressure and
     *        density, calculate its specific enthalpy [J/kg].
     *
     * \copydoc Doxygen::fluidSystemBaseParams
     * \copydoc Doxygen::phaseIdxParam
     */
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
    static LhsEval enthalpy(const FluidState& /*fluidState*/,
                            ParamCache& /*paramCache*/,
                            unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("enthalpy"));
    }

    /*!
     * \brief Thermal conductivity of a fluid phase [W/(m K)].
     *
     * \copydoc Doxygen::fluidSystemBaseParams
     * \copydoc Doxygen::phaseIdxParam
     */
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
    static LhsEval thermalConductivity(const FluidState& /*fluidState*/,
                                       ParamCache& /*paramCache*/,
                                       unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("thermalConductivity"));
    }

    /*!
     * \brief Specific isobaric heat capacity of a fluid phase [J/kg].
     *
     * \copydoc Doxygen::fluidSystemBaseParams
     * \copydoc Doxygen::phaseIdxParam
     */
    template <class FluidState, class LhsEval = typename FluidState::ValueType, class ParamCache>
    static LhsEval heatCapacity(const FluidState& /*fluidState*/,
                                ParamCache& /*paramCache*/,
                                unsigned /*phaseIdx*/)
    {
        throw std::runtime_error(not_implemented("heatCapacity"));
    }


    //! \brief Returns whether a fluid phase is active
    static bool phaseIsActive(unsigned /*phaseIdx*/)
    {
        return true;
    }

private:
    static std::string not_implemented(const std::string_view method)
    {
        return "Not implemented: The fluid system '" +
               getDemangledType<Implementation>() +
               "'  does not provide a " + method.data() + "() method!";
    }
};

} // namespace Opm

#endif
