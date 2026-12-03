// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 Equinor ASA.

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
 *
 * \brief The cubic ideal-gas heat-capacity polynomial of a component and its
 *        closed-form enthalpy integral.
 *
 * The coefficients of a species live on its component class, for example
 * C1::idealGasHeatCapacityPolynomial(). This header holds the equations shared
 * by all of them and the enthalpy datum.
 *
 * Units are SI: temperature [K], molar heat capacity [J/(mol K)], molar
 * enthalpy [J/mol]. The datum is the ideal gas at the reference temperature
 * T0: every component's ideal-gas enthalpy is zero there, at any pressure.
 */
#ifndef OPM_COMPONENT_CP_HPP
#define OPM_COMPONENT_CP_HPP

#include <array>

namespace Opm {

/*!
 * \brief Cubic ideal-gas heat-capacity polynomial of one component:
 *        cp(T) = c0 + c1*T + c2*T^2 + c3*T^3   [J/(mol K)]
 *
 * The coefficients are a fit over [minTemperature, maxTemperature]. The
 * polynomial is not valid outside that range, where it may even turn
 * negative, so a solver that searches in temperature has to stay inside it.
 */
template <class Scalar>
struct ComponentCp {
    Scalar c0, c1, c2, c3;
    Scalar minTemperature; //!< lower end of the fit range [K]
    Scalar maxTemperature; //!< upper end of the fit range [K]

    //! The reference temperature T0 of the enthalpy datum [K].
    static constexpr Scalar referenceTemperature() { return 298.15; }

    /*!
     * \brief The heat capacity of the linear form of the specific-heat keywords (SPECHG and
     *        SPECHH), cp(T) = A + B (T - Tref): c0 = A - B Tref, c1 = B and c2 = c3 = 0.
     *
     * The enthalpy integral keeps its datum, T0 = referenceTemperature(), whatever Tref is: it
     * differs from A (T - Tref) + 0.5 B (T - Tref)^2 by a constant of the component. That does
     * not change an energy balance when one heat capacity is shared by all phases, as for the
     * ideal gas of the pressure-enthalpy formulation, where the constant cancels in the
     * differences of the enthalpy. It would not for heat capacities of different phases
     * (SPECHA and SPECHG): each phase would get a constant of its own, and the difference of the
     * enthalpies of oil and gas would no longer be that of the keywords, which is HEATVAPS at the
     * standard temperature.
     *
     * \param A the heat capacity at Tref [J/(mol K)]: per mole, so SPECHG of
     *          CompositionalConfig::specificHeatGasA() [J/(kg K)] times the molar mass of the
     *          component [kg/mol]
     * \param B its slope [J/(mol K^2)]: SPECHH of CompositionalConfig::specificHeatGasB()
     *          [J/(kg K^2)] times the molar mass [kg/mol]
     * \param Tref the temperature at which cp = A [K] (the standard temperature of STCOND)
     * \param tMin the lower end of the temperature range in which the heat capacity is used [K]
     * \param tMax the upper end of that range [K]
     * \return the heat capacity of the component, per mole
     */
    static constexpr ComponentCp fromSpecificHeat(const Scalar A,
                                                  const Scalar B,
                                                  const Scalar Tref,
                                                  const Scalar tMin,
                                                  const Scalar tMax)
    { return {A - B * Tref, B, Scalar(0), Scalar(0), tMin, tMax}; }

    //! cp(T) [J/(mol K)]. Generic in the evaluation type (double or AD).
    template <class Eval>
    Eval heatCapacity(const Eval& T) const
    {
        return c0 + c1*T + c2*T*T + c3*T*T*T;
    }

    /*!
     * \brief Ideal-gas enthalpy h(T) = int_{T0}^{T} cp dT' [J/mol] in closed
     *        form, with T0 = referenceTemperature(), so h(T0) = 0.
     */
    template <class Eval>
    Eval enthalpyIntegral(const Eval& T) const
    {
        constexpr Scalar T0 = referenceTemperature();
        return c0*(T - T0)
             + c1/2*(T*T - T0*T0)
             + c2/3*(T*T*T - T0*T0*T0)
             + c3/4*(T*T*T*T - T0*T0*T0*T0);
    }
};

//! Per-component cp table for an N-component fluid system, indexed like the
//! fluid system's component indices.
template <class Scalar, int numComponents>
using CpTable = std::array<ComponentCp<Scalar>, numComponents>;

} // namespace Opm

#endif // OPM_COMPONENT_CP_HPP
