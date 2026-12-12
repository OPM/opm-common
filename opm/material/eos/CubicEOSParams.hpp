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
#include <opm/material/eos/RKParams.hpp>
#include <opm/material/eos/SRKParams.hpp>

#include <array>
#include <cmath>
#include <type_traits>

#include <fmt/format.h>

namespace Opm
{

template <class Scalar, class FluidSystem, unsigned phaseIdx>
class CubicEOSParams
{
    enum { numComponents = FluidSystem::numComponents };

    using Value = typename MathToolbox<Scalar>::ValueType;

    static constexpr Scalar R = Constants<Scalar>::R;

    using EOSType = CompositionalConfig::EOSType;
    using PR = Opm::PRParams<Scalar, FluidSystem>;
    using RK = Opm::RKParams<Scalar, FluidSystem>;
    using SRK = Opm::SRKParams<Scalar, FluidSystem>;

public:

    /*!
     * \brief \f$T \, d \ln A_i / dT\f$ at fixed pressure: the logarithmic temperature slope of the dimensionless attraction
     *        parameter of component compIdx (Ai() below, \f$A_i = \Omega_a p_r / T_r^2\f$), in the arithmetic of the temperature.
     *        The slope of \f$\Omega_a\f$ is that of the equation of state of the region (calcOmegaALogSlope of PRParams,
     *        SRKParams, RKParams, next to calcOmegaA, which OmegaA_ dispatches in the same way); the \f$-2\f$ is the
     *        \f$1/T_r^2\f$. Scaling \f$\Omega_a\f$ per component (OMEGAA) does not change it.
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

    void updatePure(Scalar temperature, Scalar pressure)
    {
        Valgrind::CheckDefined(temperature);
        Valgrind::CheckDefined(pressure);

        // Ai and Bi are the pressure times factors of the temperature alone, so
        // a temperature without derivatives gives factors without them.
        if (hasDerivatives_(temperature)) {
            updatePure_(temperature, pressure);
        }
        else {
            updatePure_(getValue(temperature), pressure);
        }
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
        setA(decay<Scalar>(newA));
        setB(decay<Scalar>(newB));
        Valgrind::CheckDefined(A());
        Valgrind::CheckDefined(B());
    }

    template <class FluidState>
    void updateSingleMoleFraction(const FluidState& fs,
                                  unsigned /*compIdx*/)
    {
        updateMix(fs);
    }

    Scalar aCache(unsigned compIIdx, unsigned compJIdx ) const
    {
        return aCache_[compIIdx][compJIdx];
    }

    void setAi(Scalar value, unsigned compIdx)
    {
        Ai_[compIdx] = value;
    }

    void setBi(Scalar value, unsigned compIdx)
    {
        Bi_[compIdx] = value;
    }

    Scalar Ai(unsigned compIdx) const
    {
        return Ai_[compIdx];
    }

    Scalar Bi(unsigned compIdx) const
    {
        return Bi_[compIdx];
    }

    void setA(Scalar value)
    {
        A_ = value;
    }

    void setB(Scalar value)
    {
        B_ = value;
    }

    Scalar A() const
    {
        return A_;
    }

    Scalar B() const
    {
        return B_;
    }

    Scalar m1() const
    {
        switch (EosType_) {
            case EOSType::PRCORR:
            case EOSType::PR:
                return PR::calcm1();
            case EOSType::RK:
                return RK::calcm1();
            case EOSType::SRK:
                return SRK::calcm1();
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

    Scalar m2() const
    {
        switch (EosType_) {
            case EOSType::PRCORR:
            case EOSType::PR:
                return PR::calcm2();
            case EOSType::RK:
                return RK::calcm2();
            case EOSType::SRK:
                return SRK::calcm2();
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

protected:
    std::array<Scalar, numComponents> Ai_;
    std::array<Scalar, numComponents> Bi_;
    Scalar A_;
    Scalar B_;
    std::array<std::array<Scalar, numComponents>, numComponents> aCache_;

    EOSType EosType_;
    unsigned eosRegionIdx_{0};

private:
    static bool hasDerivatives_(const Scalar& value)
    {
        if constexpr (std::is_same_v<Scalar, Value>) {
            return false;
        }
        else {
            for (int varIdx = 0; varIdx < value.size(); ++varIdx) {
                if (value.derivative(varIdx) != 0.0) {
                    return true;
                }
            }
            return false;
        }
    }

    //! \brief Ai, Bi and the cache of \f$\sqrt{A_i A_j}(1 - k_{ij})\f$, with the temperature
    //!        factors in the arithmetic of \p temperature.
    template <class TemperatureEval>
    void updatePure_(const TemperatureEval& temperature, const Scalar& pressure)
    {
        const auto& eosRegion = FluidSystem::eosRegion(eosRegionIdx_);
        std::array<TemperatureEval, numComponents> sqrtAFactor;
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            const TemperatureEval Tr = temperature / eosRegion.criticalTemperature(compIdx);
            TemperatureEval OmegaA = OmegaA_(temperature, eosRegion, compIdx);
            Value OmegaB = scalarValue(OmegaB_());
            // OMEGAA and OMEGAB replace the constants of the equation per component.
            // Fluid systems without support for them keep the constants.
            if (const auto omegaA = eosRegion.omegaA(compIdx)) {
                OmegaA *= *omegaA / constantOmegaA_();
            }
            if (const auto omegaB = eosRegion.omegaB(compIdx)) {
                OmegaB = *omegaB;
            }

            const auto criticalPressure = eosRegion.criticalPressure(compIdx);
            const Scalar pr = pressure / criticalPressure;
            const Scalar newA = OmegaA * pr / (Tr * Tr);
            const Scalar newB = OmegaB * pr / Tr;
            if (!std::isfinite(scalarValue(newA)) || !std::isfinite(scalarValue(newB))) {
                OPM_THROW(NumericalProblem,
                          "CubicEOSParams::updatePure: non-finite pure-component EoS "
                          "parameter (check the temperature/pressure input)");
            }

            setAi(newA, compIdx);
            setBi(newB, compIdx);
            Valgrind::CheckDefined(Ai(compIdx));
            Valgrind::CheckDefined(Bi(compIdx));
            sqrtAFactor[compIdx] = sqrt(OmegaA / (criticalPressure * Tr * Tr));
        }

        // sqrt(Ai Aj) = |p| sqrt(ai aj) for Ai = p ai
        const Scalar absPressure = abs(pressure);
        for (unsigned compIIdx = 0; compIIdx < numComponents; ++compIIdx) {
            for (unsigned compJIdx = 0; compJIdx < numComponents; ++compJIdx) {
                // interaction coefficient as given in SPE5
                const Value Psi = eosRegion.interactionCoefficient(compIIdx, compJIdx);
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
            case EOSType::RK:
                return RKParams<Eval, FluidSystem>::calcOmegaA(temperature, eosRegion, compIdx);
            case EOSType::SRK:
                return SRKParams<Eval, FluidSystem>::calcOmegaA(temperature, eosRegion, compIdx);
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

    Scalar OmegaB_()
    {
        switch (EosType_) {
            case EOSType::PRCORR:
            case EOSType::PR:
                return PR::calcOmegaB();
            case EOSType::RK:
                return RK::calcOmegaB();
            case EOSType::SRK:
                return SRK::calcOmegaB();
            default:
                throw std::runtime_error("EOS type not implemented!");
        }
    }

    //! \brief The \f$\Omega_a\f$ that OmegaA_() includes, before temperature scaling.
    double constantOmegaA_() const
    {
        switch (EosType_) {
        case EOSType::PRCORR:
        case EOSType::PR:
            return PR::omegaA();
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
