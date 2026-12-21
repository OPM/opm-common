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
#ifndef CUBIC_EOS_PARAMS_HPP
#define CUBIC_EOS_PARAMS_HPP

#include <opm/common/ErrorMacros.hpp>
#include <opm/common/Exceptions.hpp>

#include <opm/material/Constants.hpp>
#include <opm/material/common/MathToolbox.hpp>
#include <opm/material/common/Valgrind.hpp>

#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>

#include <opm/material/eos/PRParams.hpp>
#include <opm/material/eos/PRSWParams.hpp>
#include <opm/material/eos/RKParams.hpp>
#include <opm/material/eos/SRKParams.hpp>

#include <array>
#include <cmath>
#include <type_traits>

#include <fmt/format.h>

namespace Opm
{

template <class ValueType, class FluidSystem, unsigned phaseIdx>
class CubicEOSParams
{
    enum { numComponents = FluidSystem::numComponents };

    using ComponentScalar = typename FluidSystem::Scalar;

    static constexpr ValueType R = Constants<ValueType>::R;

    using EOSType = CompositionalConfig::EOSType;
    using PR = Opm::PRParams<ValueType, FluidSystem>;
    using RK = Opm::RKParams<ValueType, FluidSystem>;
    using SRK = Opm::SRKParams<ValueType, FluidSystem>;
    using PRSW = Opm::PRSWParams<ValueType, FluidSystem>;

public:

    /*!
     * \brief \f$T \, d \ln A_i / dT\f$ at fixed pressure: the logarithmic temperature slope of the dimensionless attraction
     *        parameter of component compIdx (Ai() below, \f$A_i = \Omega_a p_r / T_r^2\f$), in the arithmetic of the temperature.
     *        The slope of \f$\Omega_a\f$ is that of the equation of state of the region (calcOmegaALogSlope of PRParams,
     *        SRKParams, RKParams, next to calcOmegaA, which OmegaA_ dispatches in the same way); the \f$-2\f$ is the
     *        \f$1/T_r^2\f$. Scaling \f$\Omega_a\f$ per component (OMEGAA) does not change it.
     *        The Soreide-Whitson variant of Peng-Robinson has none, since the interaction coefficients
     *        of its aqueous phase depend on the temperature as well.
     */
    template <class Eval>
    static Eval attractionLogSlope(const Eval& temperature, unsigned compIdx, unsigned eosRegionIdx)
    {
        return omegaALogSlope_(temperature, FluidSystem::eosRegion(eosRegionIdx), compIdx) - 2.0;
    }

    void setEOSType(const EOSType eos_type)
    {
        EosType_= eos_type;
    }

    //! Select the reservoir EOS region whose component properties are used.
    void setEosRegionIndex(const unsigned eosRegionIdx)
    {
        eosRegionIdx_ = eosRegionIdx;
    }

    void updatePure(ValueType temperature, ValueType pressure)
    {
        Valgrind::CheckDefined(temperature);
        Valgrind::CheckDefined(pressure);

        // Ai and Bi are the pressure times factors of the temperature and the
        // component properties, so without derivatives in either the factors have none.
        if constexpr (std::is_floating_point_v<ComponentScalar>) {
            if (!hasDerivatives(temperature)) {
                updatePure_(scalarValue(temperature), pressure);
                return;
            }
        }
        updatePure_(temperature, pressure);
    }

    template <class FluidState>
    void updateMix(const FluidState& fs)
    {
        using FlashEval = typename FluidState::ValueType;

        FlashEval newA = 0;
        FlashEval newB = 0;
        for (unsigned compIIdx = 0; compIIdx < numComponents; ++compIIdx) {
            const FlashEval moleFracI = fs.moleFraction(phaseIdx, compIIdx);
            FlashEval xi = max(0.0, min(1.0, moleFracI));
            Valgrind::CheckDefined(xi);

            for (unsigned compJIdx = 0; compJIdx < numComponents; ++compJIdx) {
                const FlashEval moleFracJ = fs.moleFraction(phaseIdx, compJIdx );
                FlashEval xj = max(0.0, min(1.0, moleFracJ));
                Valgrind::CheckDefined(xj);

                // Calculate A
                newA +=  xi * xj * aCache_[compIIdx][compJIdx];
            }

            // Calculate B
            newB += max(0.0, xi) * Bi(compIIdx);
        }

        // check once after the double loop rather than on every accumulation step
        if (!std::isfinite(scalarValue(newA)) || !std::isfinite(scalarValue(newB))) {
            OPM_THROW(NumericalProblem,
                      fmt::format("CubicEOSParams::updateMix: non-finite mixture parameters "
                                  "for phase {} (A = {}, B = {}); typically a diverged "
                                  "composition update feeding the EoS",
                                  phaseIdx, scalarValue(newA), scalarValue(newB)));
        }

        // assign A and B
        setA(decay<ValueType>(newA));
        setB(decay<ValueType>(newB));
        Valgrind::CheckDefined(A());
        Valgrind::CheckDefined(B());
    }

    template <class FluidState>
    void updateSingleMoleFraction(const FluidState& fs,
                                  unsigned /*compIdx*/)
    {
        updateMix(fs);
    }

    ValueType aCache(unsigned compIIdx, unsigned compJIdx ) const
    {
        return aCache_[compIIdx][compJIdx];
    }

    void setAi(ValueType value, unsigned compIdx)
    {
        Ai_[compIdx] = value;
    }

    void setBi(ValueType value, unsigned compIdx)
    {
        Bi_[compIdx] = value;
    }

    ValueType Ai(unsigned compIdx) const
    {
        return Ai_[compIdx];
    }

    ValueType Bi(unsigned compIdx) const
    {
        return Bi_[compIdx];
    }

    void setA(ValueType value)
    {
        A_ = value;
    }

    void setB(ValueType value)
    {
        B_ = value;
    }

    ValueType A() const
    {
        return A_;
    }

    ValueType B() const
    {
        return B_;
    }

    ValueType m1() const
    {
        switch (EosType_) {
            case EOSType::PRCORR:
            case EOSType::PR:
                return PR::calcm1();
            case EOSType::PRSW:
                return PRSW::calcm1();
            case EOSType::RK:
                return RK::calcm1();
            case EOSType::SRK:
                return SRK::calcm1();
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

    ValueType m2() const
    {
        switch (EosType_) {
            case EOSType::PRCORR:
            case EOSType::PR:
                return PR::calcm2();
            case EOSType::PRSW:
                return PRSW::calcm2();
            case EOSType::RK:
                return RK::calcm2();
            case EOSType::SRK:
                return SRK::calcm2();
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

protected:
    std::array<ValueType, numComponents> Ai_;
    std::array<ValueType, numComponents> Bi_;
    ValueType A_;
    ValueType B_;
    std::array<std::array<ValueType, numComponents>, numComponents> aCache_;

    EOSType EosType_;
    unsigned eosRegionIdx_{0};

private:
    //! \brief Ai, Bi and the cache of \f$\sqrt{A_i A_j}(1 - k_{ij})\f$, with the temperature
    //!        factors in the arithmetic of \p temperature.
    template <class TemperatureEval>
    void updatePure_(const TemperatureEval& temperature, const ValueType& pressure)
    {
        const auto& eosRegion = FluidSystem::eosRegion(eosRegionIdx_);
        std::array<TemperatureEval, numComponents> sqrtAFactor;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            const TemperatureEval Tr = temperature / eosRegion.criticalTemperature(compIdx);
            TemperatureEval OmegaA = OmegaA_(temperature, eosRegion, compIdx);
            ComponentScalar OmegaB = scalarValue(OmegaB_());
            // OMEGAA and OMEGAB replace the constants of the equation per component.
            // Fluid systems without support for them keep the constants.
            if (const auto omegaA = eosRegion.omegaA(compIdx)) {
                OmegaA *= *omegaA / constantOmegaA_();
            }
            if (const auto omegaB = eosRegion.omegaB(compIdx)) {
                OmegaB = *omegaB;
            }

            const auto criticalPressure = eosRegion.criticalPressure(compIdx);
            const ValueType pr = pressure / criticalPressure;
            const ValueType newA = OmegaA * pr / (Tr * Tr);
            const ValueType newB = OmegaB * pr / Tr;
            if (!std::isfinite(scalarValue(newA)) || !std::isfinite(scalarValue(newB))) {
                OPM_THROW(NumericalProblem,
                          "CubicEOSParams::updatePure: non-finite pure-component EoS "
                          "parameter (check the temperature/pressure input)");
            }

            setAi(newA, compIdx);
            setBi(newB, compIdx);
            Valgrind::CheckDefined(Ai(compIdx));
            Valgrind::CheckDefined(Bi(compIdx));
            // separate roots keep a small OMEGAA from underflowing in single precision
            sqrtAFactor[compIdx] = sqrt(OmegaA) / (Tr * sqrt(criticalPressure));
        }

        // sqrt(Ai Aj) = |p| sqrt(ai aj) for Ai = p ai
        const ValueType absPressure = abs(pressure);
        // The liquid phase of the Soreide-Whitson variant is aqueous and has its own interaction
        // coefficients, which depend on the temperature.
        const bool isAqueous = (EosType_ == EOSType::PRSW)
            && (phaseIdx == static_cast<unsigned>(FluidSystem::oilPhaseIdx));
        for (unsigned compIIdx = 0; compIIdx < numComponents; ++compIIdx) {
            for (unsigned compJIdx = 0; compJIdx < numComponents; ++compJIdx) {
                // Need TemperatureEval Psi in Soreide-Whitson!
                if (isAqueous) {
                    const TemperatureEval Psi
                        = eosRegion.aqueousInteractionCoefficient(compIIdx, compJIdx, temperature);
                    aCache_[compIIdx][compJIdx]
                        = absPressure * (sqrtAFactor[compIIdx] * sqrtAFactor[compJIdx] * (1 - Psi));
                    continue;
                }
                const ComponentScalar Psi = eosRegion.interactionCoefficient(compIIdx, compJIdx);
                aCache_[compIIdx][compJIdx]
                    = absPressure * (sqrtAFactor[compIIdx] * sqrtAFactor[compJIdx] * (1 - Psi));
            }
        }
    }

    template <class Eval>
    static Eval omegaALogSlope_(const Eval& temperature, const typename FluidSystem::EosRegion& eosRegion,
                                unsigned compIdx)
    {
        switch (eosRegion.eosType()) {
            case EOSType::PRCORR:
                return PR::calcOmegaALogSlope(temperature, eosRegion, compIdx, /*modified=*/true);
            case EOSType::PR:
                return PR::calcOmegaALogSlope(temperature, eosRegion, compIdx, /*modified=*/false);
            case EOSType::PRSW:
                throw std::runtime_error("The temperature slope of the attraction parameters is not "
                                         "available for the Soreide-Whitson variant of Peng-Robinson.");
            case EOSType::RK:
                return RK::calcOmegaALogSlope(temperature, eosRegion, compIdx);
            case EOSType::SRK:
                return SRK::calcOmegaALogSlope(temperature, eosRegion, compIdx);
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

    template <class Eval>
    Eval OmegaA_(const Eval& temperature, const typename FluidSystem::EosRegion& eosRegion,
                 unsigned compIdx) const
    {
        switch (EosType_) {
            case EOSType::PRCORR:
                return PRParams<Eval, FluidSystem>::calcOmegaA(temperature, eosRegion, compIdx,
                                                               /*modified=*/true);
            case EOSType::PR:
                return PRParams<Eval, FluidSystem>::calcOmegaA(temperature, eosRegion, compIdx,
                                                               /*modified=*/false);
            case EOSType::PRSW:
                return PRSWParams<Eval, FluidSystem>::calcOmegaA(temperature, eosRegion, compIdx);
            case EOSType::RK:
                return RKParams<Eval, FluidSystem>::calcOmegaA(temperature, eosRegion, compIdx);
            case EOSType::SRK:
                return SRKParams<Eval, FluidSystem>::calcOmegaA(temperature, eosRegion, compIdx);
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

    ValueType OmegaB_()
    {
        switch (EosType_) {
            case EOSType::PRCORR:
            case EOSType::PR:
                return PR::calcOmegaB();
            case EOSType::PRSW:
                return PRSW::calcOmegaB();
            case EOSType::RK:
                return RK::calcOmegaB();
            case EOSType::SRK:
                return SRK::calcOmegaB();
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

    //! \brief The \f$\Omega_a\f$ that OmegaA_() includes, before temperature scaling.
    ComponentScalar constantOmegaA_() const
    {
        switch (EosType_) {
        case EOSType::PRCORR:
        case EOSType::PR:
            return PR::omegaA();
        case EOSType::PRSW:
            return PRSW::omegaA();
        case EOSType::RK:
            return RK::omegaA();
        case EOSType::SRK:
            return SRK::omegaA();
        default:
            throw std::runtime_error("EOS type not implemented!");
        }
    }

};  // class CubicEOSParams

}  // namespace Opm

#endif
