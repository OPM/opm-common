// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 NORCE Research AS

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
*/
/*!
 * \file
 *
 * \brief The contract between a model with (p, h) as primary variables and
 *        the code that knows the fluid: a "pressure-enthalpy provider".
 *
 * A provider is a class with static functions. It turns the primary
 * variables into the secondary ones, and knows where they are valid. The
 * energy equation (see Opm::EnthalpyEnergyTerms in opm-simulators) and the
 * Newton step limiting do not depend on which fluid is behind it, so the same
 * model code can run on
 *  - raw steam tables (Opm::SteamPressureEnthalpyProvider),
 *  - a tabulated version of the same (T(p,h) and property tables), or
 *  - a compositional p-h flash.
 * A provider for a single component only has to report p and h; one with
 * more primary variables extends the interface in its own model.
 *
 * Requirements (see the concept below):
 *  - solve(p, h): a state with, for every phase index of the fluid system,
 *    saturation(phase), density(phase), enthalpy(phase) and viscosity(phase),
 *    the common temperature() of the cell, and regionId(). Density and
 *    enthalpy are on the same basis (per mass or per mole). All are
 *    Evaluations with correct derivatives wrt p and h. A phase that is absent
 *    has zero saturation but still reports properties (on the phase
 *    boundary), so that the state stays defined.
 *  - the validity range of (p, h), the largest enthalpy step that a Newton
 *    iteration should take, and an integer id of the phase region of a (p, h)
 *    point. T(p,h) and the saturations are only continuous across phase
 *    boundaries, and the id lets the Newton method stop just beyond one
 *    instead of oscillating over the kink.
 *  - initialEnthalpy(p, T, Sg) and injectionEnthalpy(phase, p, T): the
 *    enthalpies that initialisation and source terms need, from the
 *    quantities that decks provide (pressure, temperature, saturation).
 */
#ifndef OPM_PRESSURE_ENTHALPY_PROVIDER_HPP
#define OPM_PRESSURE_ENTHALPY_PROVIDER_HPP

#include <concepts>

namespace Opm {

//! What the Newton step limiter (opm-simulators) needs from a provider: the validity range and phase regions.
template <class Provider, class Scalar>
concept PressureEnthalpyLimitsPolicy = requires(const Provider& provider, Scalar p, Scalar h) {
    { provider.minPressure() } -> std::convertible_to<Scalar>;
    { provider.maxPressure() } -> std::convertible_to<Scalar>;
    //! lowest/highest enthalpy of the validity range at pressure p
    { provider.minEnthalpy(p) } -> std::convertible_to<Scalar>;
    { provider.maxEnthalpy(p) } -> std::convertible_to<Scalar>;
    //! largest allowed enthalpy change in one iteration at pressure p
    { provider.maxEnthalpyStep(p) } -> std::convertible_to<Scalar>;
    //! identifier of the phase region of (p,h); a change of the value means a phase boundary was crossed
    { provider.region(p, h) } -> std::convertible_to<int>;
};

//! The full provider contract, for the evaluation type Evaluation (with scalar type Scalar).
template <class Provider, class Evaluation, class Scalar>
concept PressureEnthalpyProvider =
    PressureEnthalpyLimitsPolicy<Provider, Scalar> &&
    requires(const Evaluation& p, const Evaluation& h, unsigned phaseIdx, Scalar pScalar, Scalar TScalar, Scalar Sg) {
        { Provider::solve(p, h).saturation(phaseIdx) } -> std::convertible_to<Evaluation>;
        { Provider::solve(p, h).density(phaseIdx) } -> std::convertible_to<Evaluation>;
        { Provider::solve(p, h).enthalpy(phaseIdx) } -> std::convertible_to<Evaluation>;
        { Provider::solve(p, h).viscosity(phaseIdx) } -> std::convertible_to<Evaluation>;
        { Provider::solve(p, h).temperature() } -> std::convertible_to<Evaluation>;
        { Provider::solve(p, h).regionId() } -> std::convertible_to<int>;
        { Provider::initialEnthalpy(pScalar, TScalar, Sg) } -> std::convertible_to<Scalar>;
        { Provider::injectionEnthalpy(phaseIdx, p, p) } -> std::convertible_to<Evaluation>;
    };

} // namespace Opm

#endif
