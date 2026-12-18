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

  Consult the COPYING file in the top-level source directory of this
  module for the precise wording of the license and the list of
  copyright holders.
*/
/*!
 * \file
 * \copydoc Opm::GasWatLaw
 */
#ifndef OPM_GAS_WAT_LAW_HPP
#define OPM_GAS_WAT_LAW_HPP

#include <opm/material/fluidmatrixinteractions/MaterialTraits.hpp>
#include <opm/material/fluidstates/SimpleModularFluidState.hpp>

#include <array>
#include <type_traits>

namespace Opm {

/*!
 * \ingroup FluidMatrixInteractions
 *
 * \brief The gas-water relations of a material law for a system whose
 *        liquid phase is the water phase of the law.
 *
 * With the GASWAT option, the aqueous phase is the liquid phase of the
 * equation of state, while the material law of the deck is a gas-water law
 * in its own phase layout. This law hands the saturations of the liquid and
 * the gas phase to the wrapped law as those of its water and gas phases,
 * with no oil, and returns the values of its water and gas phases as those
 * of the liquid and the gas phase.
 *
 * \tparam MaterialLawT The wrapped material law, with the phase indices of
 *         three-phase material traits.
 * \tparam liquidPhaseIdxV The phase index of the liquid phase.
 * \tparam gasPhaseIdxV The phase index of the gas phase.
 */
template <class MaterialLawT, int liquidPhaseIdxV, int gasPhaseIdxV>
class GasWatLaw
    : public TwoPhaseMaterialTraits<typename MaterialLawT::Scalar, liquidPhaseIdxV, gasPhaseIdxV>
{
public:
    using Traits = TwoPhaseMaterialTraits<typename MaterialLawT::Scalar, liquidPhaseIdxV, gasPhaseIdxV>;
    using MaterialLaw = MaterialLawT;
    using Params = typename MaterialLaw::Params;

    //! The index of the liquid phase, the wetting phase of the traits.
    static constexpr int liquidPhaseIdx = liquidPhaseIdxV;

    //! The index of the gas phase, the non-wetting phase of the traits.
    static constexpr int gasPhaseIdx = gasPhaseIdxV;

    /*!
     * \brief The relative permeabilities of the liquid and the gas phase.
     *
     * \param values A random access container for the relative
     *               permeabilities, indexed by liquidPhaseIdx and gasPhaseIdx.
     * \param params The parameters of the wrapped material law.
     * \param fs The fluid state with the saturations of the liquid and the
     *           gas phase.
     */
    template <class Container, class FluidState>
    static void relativePermeabilities(Container& values,
                                       const Params& params,
                                       const FluidState& fs)
    {
        using Evaluation = std::remove_cvref_t<decltype(values[0])>;

        std::array<Evaluation, MaterialLaw::numPhases> lawValues{};
        MaterialLaw::relativePermeabilities(lawValues, params, lawFluidState_<Evaluation>(fs));
        values[liquidPhaseIdx] = lawValues[MaterialLaw::wettingPhaseIdx];
        values[gasPhaseIdx] = lawValues[MaterialLaw::gasPhaseIdx];
    }

    /*!
     * \brief The capillary pressures of the liquid and the gas phase.
     *
     * \param values A random access container for the capillary pressures,
     *               indexed by liquidPhaseIdx and gasPhaseIdx; that of the
     *               gas phase is the gas-water capillary pressure.
     * \param params The parameters of the wrapped material law.
     * \param fs The fluid state with the saturations of the liquid and the
     *           gas phase.
     */
    template <class Container, class FluidState>
    static void capillaryPressures(Container& values,
                                   const Params& params,
                                   const FluidState& fs)
    {
        using Evaluation = std::remove_cvref_t<decltype(values[0])>;

        std::array<Evaluation, MaterialLaw::numPhases> lawValues{};
        MaterialLaw::capillaryPressures(lawValues, params, lawFluidState_<Evaluation>(fs));
        values[liquidPhaseIdx] = lawValues[MaterialLaw::wettingPhaseIdx];
        values[gasPhaseIdx] = lawValues[MaterialLaw::gasPhaseIdx];
    }

private:
    // The saturations in the phase layout of the wrapped law: the liquid as
    // its water phase, the gas as its gas phase, and no oil.
    template <class Evaluation>
    using LawFluidState = SimpleModularFluidState<Evaluation,
                                                  /*numPhases=*/MaterialLaw::numPhases,
                                                  /*numComponents=*/1,
                                                  /*FluidSystem=*/void,
                                                  /*storePressure=*/false,
                                                  /*storeTemperature=*/false,
                                                  /*storeComposition=*/false,
                                                  /*storeFugacity=*/false,
                                                  /*storeSaturation=*/true,
                                                  /*storeDensity=*/false,
                                                  /*storeViscosity=*/false,
                                                  /*storeEnthalpy=*/false>;

    template <class Evaluation, class FluidState>
    static LawFluidState<Evaluation> lawFluidState_(const FluidState& fs)
    {
        LawFluidState<Evaluation> lawFs;
        lawFs.setSaturation(MaterialLaw::wettingPhaseIdx, fs.saturation(liquidPhaseIdx));
        lawFs.setSaturation(MaterialLaw::nonWettingPhaseIdx, Evaluation(0.0));
        lawFs.setSaturation(MaterialLaw::gasPhaseIdx, fs.saturation(gasPhaseIdx));
        return lawFs;
    }
};

} // namespace Opm

#endif
