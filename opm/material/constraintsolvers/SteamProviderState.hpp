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
 * \brief State returned by the steam pressure-enthalpy providers
 *        (Opm::SteamPressureEnthalpyProvider and the tabulated version).
 *
 * Quantities per phase slot of Opm::SteamFluidSystem (the oil slot is inactive but kept
 * defined), the common temperature of the cell and the phase region id of the provider.
 */
#ifndef OPM_STEAM_PROVIDER_STATE_HPP
#define OPM_STEAM_PROVIDER_STATE_HPP

#include <opm/material/fluidsystems/SteamFluidSystem.hpp>

#include <array>

namespace Opm {

template <class Scalar, class Evaluation>
class SteamProviderState
{
    static constexpr unsigned numPhases = SteamFluidSystem<Scalar>::numPhases;

public:
    const Evaluation& saturation(unsigned phaseIdx) const { return saturation_[phaseIdx]; }
    const Evaluation& density(unsigned phaseIdx) const { return density_[phaseIdx]; }
    const Evaluation& enthalpy(unsigned phaseIdx) const { return enthalpy_[phaseIdx]; }
    const Evaluation& viscosity(unsigned phaseIdx) const { return viscosity_[phaseIdx]; }
    const Evaluation& temperature() const { return temperature_; }
    int regionId() const { return regionId_; }

    //! steam mass fraction
    const Evaluation& steamQuality() const { return steamQuality_; }

    // used by the providers to fill the state
    void setSaturation(unsigned phaseIdx, const Evaluation& v) { saturation_[phaseIdx] = v; }
    void setDensity(unsigned phaseIdx, const Evaluation& v) { density_[phaseIdx] = v; }
    void setEnthalpy(unsigned phaseIdx, const Evaluation& v) { enthalpy_[phaseIdx] = v; }
    void setViscosity(unsigned phaseIdx, const Evaluation& v) { viscosity_[phaseIdx] = v; }
    void setTemperature(const Evaluation& v) { temperature_ = v; }
    void setSteamQuality(const Evaluation& v) { steamQuality_ = v; }
    void setRegionId(int id) { regionId_ = id; }

private:
    std::array<Evaluation, numPhases> saturation_;
    std::array<Evaluation, numPhases> density_;
    std::array<Evaluation, numPhases> enthalpy_;
    std::array<Evaluation, numPhases> viscosity_;
    Evaluation temperature_;
    Evaluation steamQuality_;
    int regionId_{0};
};

} // namespace Opm

#endif
