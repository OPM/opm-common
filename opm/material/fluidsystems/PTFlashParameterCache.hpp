// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2022 NORCE.
  Copyright 2022 SINTEF Digital, Mathematics and Cybernetics.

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
 * \copydoc Opm::PTFlashParameterCache
 */
#ifndef OPM_PTFlash_PARAMETER_CACHE_HPP
#define OPM_PTFlash_PARAMETER_CACHE_HPP

#include <opm/common/Exceptions.hpp>

#include <opm/material/common/Valgrind.hpp>
#include <opm/material/fluidsystems/ParameterCacheBase.hpp>
#include <opm/material/eos/CubicEOS.hpp>
#include <opm/material/eos/CubicEOSParams.hpp>

#include <fmt/format.h>

#include <array>
#include <cassert>
#include <stdexcept>

namespace Opm {

/*!
 * \ingroup Fluidsystems
 * \brief Specifies the parameter cache used by the SPE-5 fluid system.
 */
template <class Scalar, class FluidSystem>
class PTFlashParameterCache
    : public Opm::ParameterCacheBase<PTFlashParameterCache<Scalar, FluidSystem> >
{
    using ThisType = PTFlashParameterCache<Scalar, FluidSystem>;
    using ParentType = Opm::ParameterCacheBase<ThisType>;
    using CubicEOS = Opm::CubicEOS<Scalar, FluidSystem>;

    enum { numPhases = FluidSystem::numPhases };
    enum { oilPhaseIdx = FluidSystem::oilPhaseIdx };
    enum { gasPhaseIdx = FluidSystem::gasPhaseIdx };
    enum { waterPhaseIdx = FluidSystem::waterPhaseIdx };

    static constexpr bool waterEnabled = FluidSystem::waterEnabled;
    static constexpr bool hasCpa = requires(unsigned eosRegionIdx) {
        FluidSystem::eosRegion(eosRegionIdx).cpa();
    };

    static_assert(static_cast<int>(oilPhaseIdx) >= 0, "Oil phase index must be non-negative");
    static_assert(static_cast<int>(oilPhaseIdx) < static_cast<int>(numPhases),
                  "Oil phase index must be strictly less than FluidSystem's number of phases");

    static_assert(static_cast<int>(gasPhaseIdx) >= 0, "Gas phase index must be non-negative");
    static_assert(static_cast<int>(gasPhaseIdx) < static_cast<int>(numPhases),
                  "Gas phase index must be strictly less than FluidSystem's number of phases");

public:
    //! The cached parameters for the oil phase
    using OilPhaseParams = Opm::CubicEOSParams<Scalar, FluidSystem, oilPhaseIdx>;

    //! The cached parameters for the gas phase
    using GasPhaseParams = Opm::CubicEOSParams<Scalar, FluidSystem, gasPhaseIdx>;

    /*!
     * \brief Create a cache for the equation of state of a reservoir EOS region.
     *
     * \param eosRegionIdx The EOS region whose component properties and
     *                     equation of state the cache uses.
     */
    explicit PTFlashParameterCache(const unsigned eosRegionIdx)
        : eosRegionIdx_(eosRegionIdx)
    {
        // Rejects a region the fluid system does not have.
        const auto eos_type = FluidSystem::eosRegion(eosRegionIdx).eosType();

        for (unsigned phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            VmUpToDate_[phaseIdx] = false;
            Valgrind::SetUndefined(Vm_[phaseIdx]);
            Valgrind::SetUndefined(volumeShift_[phaseIdx]);
        }

        oilPhaseParams_.setEOSType(eos_type);
        gasPhaseParams_.setEOSType(eos_type);
        oilPhaseParams_.setEosRegionIndex(eosRegionIdx);
        gasPhaseParams_.setEosRegionIndex(eosRegionIdx);
    }

    /*!
     * \brief The reservoir EOS region whose component properties and
     *        equation of state the cache uses.
     */
    unsigned eosRegionIndex() const
    { return eosRegionIdx_; }

    /*!
     * \brief The component properties and equation of state of the
     *        reservoir EOS region of the cache.
     */
    decltype(auto) eosRegion() const
    { return FluidSystem::eosRegion(eosRegionIdx_); }

    /*!
     * \brief The PVT region whose water properties the fluid system returns.
     */
    unsigned pvtRegionIndex() const
    { return pvtRegionIdx_; }

    /*!
     * \brief Select the PVT region of the water properties.
     */
    void setPvtRegionIndex(const unsigned pvtRegionIdx)
    { pvtRegionIdx_ = pvtRegionIdx; }

    //! \copydoc ParameterCacheBase::updatePhase
    template <class FluidState>
    void updatePhase(const FluidState& fluidState,
                     unsigned phaseIdx,
                     int exceptQuantities = ParentType::None)
    {
        if (waterEnabled && phaseIdx == static_cast<unsigned int>(waterPhaseIdx)) {
            return;
        }

        // Every phase, the aqueous one of the three-phase flash included.
        if constexpr (hasCpa) {
            if (const auto* cpa = eosRegion().cpa()) {
                updateCpa_(*cpa, fluidState, phaseIdx);
                return;
            }
        }

        assert ((phaseIdx == static_cast<unsigned int>(oilPhaseIdx)) ||
                (phaseIdx == static_cast<unsigned int>(gasPhaseIdx)));

        updateEosParams(fluidState, phaseIdx, exceptQuantities);

        // update the phase's molar volume
        updateMolarVolume_(fluidState, phaseIdx);
    }

    //! \copydoc ParameterCacheBase::updateSingleMoleFraction
    template <class FluidState>
    void updateSingleMoleFraction(const FluidState& fluidState,
                                  unsigned phaseIdx,
                                  unsigned compIdx)
    {
        if constexpr (hasCpa) {
            if (eosRegion().cpa() != nullptr) {
                updatePhase(fluidState, phaseIdx);
                return;
            }
        }

        if (phaseIdx == oilPhaseIdx)
            oilPhaseParams_.updateSingleMoleFraction(fluidState, compIdx);
        if (phaseIdx == gasPhaseIdx)
            gasPhaseParams_.updateSingleMoleFraction(fluidState, compIdx);
        else
            return;

        // update the phase's molar volume
        updateMolarVolume_(fluidState, phaseIdx);
    }

    Scalar A(unsigned phaseIdx) const
    {
        switch (phaseIdx)
        {
        case oilPhaseIdx: return oilPhaseParams_.A();
        case gasPhaseIdx: return gasPhaseParams_.A();
        default:
            throw std::logic_error("The A parameter is only defined for "
                                   "oil and gas phases");
        };
    }

    Scalar B(unsigned phaseIdx) const
    {
        switch (phaseIdx)
        {
        case oilPhaseIdx: return oilPhaseParams_.B();
        case gasPhaseIdx: return gasPhaseParams_.B();
        default:
            throw std::logic_error("The B parameter is only defined for "
                                   "oil and gas phases");
        };
    }

    Scalar Bi(unsigned phaseIdx, unsigned compIdx) const
    {
        switch (phaseIdx)
        {
        case oilPhaseIdx: return oilPhaseParams_.Bi(compIdx);
        case gasPhaseIdx: return gasPhaseParams_.Bi(compIdx);
        default:
            throw std::logic_error("The Bi parameter is only defined for "
                                   "oil and gas phases");
        };
    }

    Scalar m1(unsigned phaseIdx) const
    {
        switch (phaseIdx)
        {
        case oilPhaseIdx: return oilPhaseParams_.m1();
        case gasPhaseIdx: return gasPhaseParams_.m1();
        default:
            throw std::logic_error("The m1 parameter is only defined for "
                                   "oil and gas phases");
        };
    }

    Scalar m2(unsigned phaseIdx) const
    {
        switch (phaseIdx)
        {
        case oilPhaseIdx: return oilPhaseParams_.m2();
        case gasPhaseIdx: return gasPhaseParams_.m2();
        default:
            throw std::logic_error("The m2 parameter is only defined for "
                                   "oil and gas phases");
        };
    }

    /*!
     * \brief TODO
     *
     * \param phaseIdx The fluid phase of interest
     * \param compIdx The component phase of interest
     * \param compJIdx Additional component index
     */
    Scalar aCache(unsigned phaseIdx, unsigned compIdx, unsigned compJIdx) const
    {
        switch (phaseIdx)
        {
        case oilPhaseIdx: return oilPhaseParams_.aCache(compIdx, compJIdx);
        case gasPhaseIdx: return gasPhaseParams_.aCache(compIdx, compJIdx);
        default:
            throw std::logic_error("The aCache parameter is only defined for "
                                   "oil and gas phase");
        };
    }

    /*!
     * \brief Returns the molar volume of a phase [m^3/mol]
     *
     * \param phaseIdx The fluid phase of interest
     */
    Scalar molarVolume(unsigned phaseIdx) const
    {
        assert(VmUpToDate_[phaseIdx]);
        return Vm_[phaseIdx];
    }

    /*!
     * \brief Phase volume translation, sum_c x_c s_c b_c [m^3/mol].
     *
     * Call updatePhase() before reading this cached value. The translation
     * is stored separately from the equation-of-state root in molarVolume().
     * correctedMolarVolume() subtracts it to obtain the physical molar volume.
     *
     * \param phaseIdx The fluid phase of interest
     */
    Scalar phaseVolumeShift(unsigned phaseIdx) const
    {
        return volumeShift_[phaseIdx];
    }

    /*!
     * \brief Molar volume after applying SSHIFT [m^3/mol].
     *
     * Density, viscosity and phase saturations use this physical volume.
     * Fugacity coefficients and equation-of-state compressibility factors
     * use the unshifted molarVolume(). At equal phase pressure and temperature,
     * the volume-translation factors cancel from the equilibrium ratios.
     *
     * \param phaseIdx The fluid phase of interest
     */
    Scalar correctedMolarVolume(unsigned phaseIdx) const
    {
        const Scalar Vm = molarVolume(phaseIdx) - phaseVolumeShift(phaseIdx);

        // Reject non-positive or NaN volumes before computing fluid properties.
        if (!(scalarValue(Vm) > 0)) {
            throw NumericalProblem(
                fmt::format("The SSHIFT volume shift of phase {} leaves a corrected "
                            "molar volume of {}, which is not positive.",
                            phaseIdx, scalarValue(Vm)));
        }
        return Vm;
    }


    /*!
     * \brief The logarithm of the fugacity coefficient of a component in a
     *        phase from the cubic-plus-association equation of state,
     *        including the SSHIFT factor \f$\exp(-s_c b_c p / (R T))\f$.
     *
     * Only set by updatePhase() when the EOS region uses that equation.
     */
    const Scalar& lnFugacityCoefficient(unsigned phaseIdx, unsigned compIdx) const
    {
        return lnFugacityCoefficients_[phaseIdx][compIdx];
    }

    /*!
     * \brief Returns the Peng-Robinson mixture parameters for the oil
     *        phase.
     */
    const OilPhaseParams& oilPhaseParams() const
    { return oilPhaseParams_; }

    /*!
     * \brief Returns the Peng-Robinson mixture parameters for the gas
     *        phase.
     */
    const GasPhaseParams& gasPhaseParams() const
    // { throw std::invalid_argument("gas phase does not exist");}
    { return gasPhaseParams_; }

    /*!
     * \brief Update all parameters required by the equation of state to
     *        calculate some quantities for the phase.
     *
     * \param fluidState The representation of the thermodynamic system of interest.
     * \param phaseIdx The index of the fluid phase of interest.
     * \param exceptQuantities The quantities of the fluid state that have not changed since the last update.
     */
    template <class FluidState>
    void updateEosParams(const FluidState& fluidState,
                         unsigned phaseIdx,
                         int exceptQuantities = ParentType::None)
    {
        assert ((phaseIdx == static_cast<unsigned int>(oilPhaseIdx)) ||
                (phaseIdx == static_cast<unsigned int>(gasPhaseIdx)));

        if (!(exceptQuantities & ParentType::Temperature))
        {
            updatePure_(fluidState, phaseIdx);
            updateMix_(fluidState, phaseIdx);
            VmUpToDate_[phaseIdx] = false;
        }
        else if (!(exceptQuantities & ParentType::Composition))
        {
            updateMix_(fluidState, phaseIdx);
            VmUpToDate_[phaseIdx] = false;
        }
        else if (!(exceptQuantities & ParentType::Pressure)) {
            VmUpToDate_[phaseIdx] = false;
        }
    }

protected:
    /*!
     * \brief Update all parameters of a phase which only depend on
     *        temperature and/or pressure.
     *
     * This usually means the parameters for the pure components.
     */
    template <class FluidState>
    void updatePure_(const FluidState& fluidState, unsigned phaseIdx)
    {
        Scalar T = decay<Scalar>(fluidState.temperature(phaseIdx));
        Scalar p = decay<Scalar>(fluidState.pressure(phaseIdx));

        switch (phaseIdx)
        {
        case oilPhaseIdx: oilPhaseParams_.updatePure(T, p); break;
        case gasPhaseIdx: gasPhaseParams_.updatePure(T, p); break;
        }
    }

    /*!
     * \brief Update all parameters of a phase which depend on the
     *        fluid composition. It is assumed that updatePure() has
     *        been called before this method.
     *
     * Here, the mixing rule kicks in.
     */
    template <class FluidState>
    void updateMix_(const FluidState& fluidState, unsigned phaseIdx)
    {
        Valgrind::CheckDefined(fluidState.averageMolarMass(phaseIdx));
        switch (phaseIdx)
        {
        case oilPhaseIdx:
            oilPhaseParams_.updateMix(fluidState);
            break;
        case gasPhaseIdx:
            gasPhaseParams_.updateMix(fluidState);
            break;
        }
    }

    template <class FluidState>
    void updateMolarVolume_(const FluidState& fluidState,
                            unsigned phaseIdx)
    {
        VmUpToDate_[phaseIdx] = true;
        volumeShift_[phaseIdx] = computeVolumeShift_(fluidState, phaseIdx);

        // calculate molar volume of the phase (we will need this for the
        // fugacity coefficients and the density anyway)
        switch (phaseIdx) {
        case gasPhaseIdx: {
            // calculate molar volumes for the given composition. although
            // this isn't a Peng-Robinson parameter strictly speaking, the
            // molar volume appears in basically every quantity the fluid
            // system can get queried, so it is okay to calculate it
            // here...
            Vm_[gasPhaseIdx] = decay<Scalar> (
                CubicEOS::computeMolarVolume(fluidState,
                                                 *this,
                                                 phaseIdx,
                                                 /*isGasPhase=*/true) );
            break;
        }
        case oilPhaseIdx: {
            // calculate molar volumes for the given composition. although
            // this isn't a Peng-Robinson parameter strictly speaking, the
            // molar volume appears in basically every quantity the fluid
            // system can get queried, so it is okay to calculate it
            // here...
            Vm_[oilPhaseIdx] = decay<Scalar> (
                CubicEOS::computeMolarVolume(fluidState,
                                                 *this,
                                                 phaseIdx,
                                                 /*isGasPhase=*/false) );

            break;
        }
        };
    }

    // The molar volume and the fugacity coefficients of a phase from the
    // cubic-plus-association equation of state, with the SSHIFT translation.
    template <class FluidState, class CPA>
    void updateCpa_(const CPA& cpa, const FluidState& fluidState, unsigned phaseIdx)
    {
        using RealScalar = typename FluidSystem::Scalar;
        const Scalar T = decay<Scalar>(fluidState.temperature(phaseIdx));
        const Scalar p = decay<Scalar>(fluidState.pressure(phaseIdx));
        std::array<Scalar, FluidSystem::numComponents> x;
        for (unsigned compIdx = 0; compIdx < FluidSystem::numComponents; ++compIdx) {
            x[compIdx] = decay<Scalar>(fluidState.moleFraction(phaseIdx, compIdx));
        }
        const auto properties = cpa.phaseProperties(T, p, x);

        const Scalar p_RT = p / (Constants<RealScalar>::R * T);
        Scalar shift = 0.0;
        for (unsigned compIdx = 0; compIdx < FluidSystem::numComponents; ++compIdx) {
            const RealScalar sb = eosRegion().volumeShift(compIdx) * cpa.component(compIdx).b;
            shift += x[compIdx] * sb;
            lnFugacityCoefficients_[phaseIdx][compIdx]
                = properties.lnFugacityCoefficients[compIdx] - sb * p_RT;
        }
        Vm_[phaseIdx] = properties.molarVolume;
        volumeShift_[phaseIdx] = shift;
        VmUpToDate_[phaseIdx] = true;
    }

    //! \brief Compute the phase volume translation, sum_c x_c s_c b_c [m^3/mol].
    template <class FluidState>
    Scalar computeVolumeShift_(const FluidState& fluidState, unsigned phaseIdx) const
    {
        Scalar shift = 0;
        // b_c from the dimensionless B_c = b_c p / (R T).
        const Scalar T = decay<Scalar>(fluidState.temperature(phaseIdx));
        const Scalar p = decay<Scalar>(fluidState.pressure(phaseIdx));
        const Scalar RT_p = Constants<Scalar>::R * T / p;

        const auto& eos_region = eosRegion();
        for (unsigned compIdx = 0; compIdx < FluidSystem::numComponents; ++compIdx) {
            const Scalar b = decay<Scalar>(Bi(phaseIdx, compIdx)) * RT_p;
            shift += decay<Scalar>(fluidState.moleFraction(phaseIdx, compIdx))
                   * eos_region.volumeShift(compIdx) * b;
        }
        return shift;
    }

    bool VmUpToDate_[numPhases];
    Scalar Vm_[numPhases];
    Scalar volumeShift_[numPhases];
    std::array<std::array<Scalar, FluidSystem::numComponents>, numPhases> lnFugacityCoefficients_;

    OilPhaseParams oilPhaseParams_;
    GasPhaseParams gasPhaseParams_;

    unsigned pvtRegionIdx_{0};
    unsigned eosRegionIdx_;
};

} // namespace Opm

#endif
