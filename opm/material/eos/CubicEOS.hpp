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
#ifndef CUBIC_EOS_HPP
#define CUBIC_EOS_HPP

#include <opm/common/ErrorMacros.hpp>
#include <opm/common/Exceptions.hpp>

#include <opm/material/Constants.hpp>
#include <opm/material/common/PolynomialUtils.hpp>
#include <opm/material/common/Valgrind.hpp>

#include <fmt/format.h>

#include <cmath>
#include <limits>
#include <type_traits>

namespace Opm
{
/*!
 * \brief A two-parameter cubic equation of state in the common form
 *
 * \f[ p = \frac{RT}{V - b} - \frac{a}{(V + m_1 b)(V + m_2 b)}, \f]
 *
 * with the mixing rules and the constants \f$m_1, m_2\f$ of the chosen
 * equation (Peng-Robinson, Soave-Redlich-Kwong, ...) supplied by the
 * parameter cache. The cache carries the dimensionless
 * \f$A = a p / (RT)^2\f$ and \f$B = b p / (RT)\f$, in which the cubic is
 * solved for the compressibility factor \f$Z = pV/(RT)\f$.
 */
template<class Scalar, class FluidSystem>
class CubicEOS
{
    enum { numComponents = FluidSystem::numComponents };

    static constexpr Scalar R = Constants<Scalar>::R;

    // The fugacity coefficient is clamped so a vanishing mole fraction still
    // yields a usable fugacity.
    static constexpr Scalar maxFugacityCoefficient = 1e10;
    static constexpr Scalar minFugacityCoefficient = 1e-10;

public:
    // The molar volume is floored so that it stays positive in an unphysical
    // state.
    static constexpr Scalar minMolarVolume = 1e-7;

    /*!
     * \brief The fugacity coefficient of a component in a phase.
     *
     * For the general two-parameter cubic,
     *
     * \f[ \ln \phi_i = \frac{B_i}{B}(Z - 1) - \ln(Z - B)
     *   + \frac{A}{(m_1 - m_2) B} \ln\frac{Z + m_2 B}{Z + m_1 B}
     *     \left( \frac{2 \sum_j x_j A_{ij}}{A} - \frac{B_i}{B} \right), \f]
     *
     * evaluated at the compressibility factor of the phase's cached molar
     * volume. A finite result is clamped to a wide range so that an extreme
     * intermediate state during a flash still yields a usable value.
     *
     * \throws NumericalProblem when \f$Z \le B\f$ or \f$\ln \phi_i\f$ is not finite.
     */
    template <class FluidState, class Params, class LhsEval = typename FluidState::ValueType>
    static LhsEval computeFugacityCoefficient(const FluidState& fs,
                                              const Params& params,
                                              unsigned phaseIdx,
                                              unsigned compIdx)
    {
        // note that we normalize the component mole fractions, so
        // that their sum is 100%. This increases numerical stability
        // considerably if the fluid state is not physical.

        // extract variables
        LhsEval Vm = params.molarVolume(phaseIdx);
        LhsEval T = fs.temperature(phaseIdx);
        LhsEval p = fs.pressure(phaseIdx); // molar volume in [bar]
        LhsEval A = params.A(phaseIdx);
        LhsEval B = params.B(phaseIdx);
        LhsEval Bi = params.Bi(phaseIdx, compIdx);
        LhsEval m1 = params.m1(phaseIdx);
        LhsEval m2 = params.m2(phaseIdx);

        // Calculate Bi / B
        LhsEval Bi_B = Bi / B;

        // Calculate the compressibility factor
        LhsEval RT = R * T;
        LhsEval Z = p * Vm / RT; // compressibility factor

        // calculate sum(A_ij * x_j)
        LhsEval A_s = 0.0;
        for (unsigned compJIdx = 0; compJIdx < numComponents; ++compJIdx) {
            A_s += params.aCache(phaseIdx, compIdx, compJIdx) * fs.moleFraction(phaseIdx, compJIdx);
        }

        // calculate fugacity coefficient
        LhsEval alpha;
        LhsEval beta;
        LhsEval gamma;
        LhsEval ln_phi;
        LhsEval fugCoeff;

        alpha = -log(Z - B) + Bi_B * (Z - 1);
        beta  = log((Z + m2 * B) / (Z + m1 * B)) * A / ((m1 - m2) * B);
        gamma = (2 / A) * A_s - Bi_B;
        ln_phi = alpha + (beta * gamma);

        // At or below the covolume ln(Z - B) is not finite, and the clamps
        // below would turn that into the bound for plain scalars but pass
        // NaN on for AD values. Throw a NumericalProblem instead.
        if (!(scalarValue(Z) > scalarValue(B)) || !std::isfinite(scalarValue(ln_phi))) {
            OPM_THROW_NOLOG(
                NumericalProblem,
                fmt::format("CubicEOS::computeFugacityCoefficient: no finite fugacity "
                            "coefficient for component {} in phase {} at p = {} and T = {} "
                            "(Z = {}, B = {}, A = {}, ln(phi) = {})",
                            compIdx,
                            phaseIdx,
                            scalarValue(p),
                            scalarValue(T),
                            scalarValue(Z),
                            scalarValue(B),
                            scalarValue(A),
                            scalarValue(ln_phi)));
        }

        fugCoeff = exp(ln_phi);

        ////////
        // limit the fugacity coefficient to a reasonable range:
        //
        // on one side, we want the mole fraction to be at
        // least 10^-3 if the fugacity is at the current pressure
        //
        fugCoeff = min(maxFugacityCoefficient, fugCoeff);
        //
        // on the other hand, if the mole fraction of the component is 100%, we want the
        // fugacity to be at least 10^-3 Pa
        //
        fugCoeff = max(minFugacityCoefficient, fugCoeff);
        ///////////

        return fugCoeff;
    }

    /*!
     * \brief The molar volume of a phase from the cubic in \f$Z\f$.
     *
     * \f[ Z^3 + \big((m_1 + m_2 - 1) B - 1\big) Z^2
     *   + \big(A + m_1 m_2 B^2 - (m_1 + m_2) B (B + 1)\big) Z
     *   - \big(A B + m_1 m_2 B^2 (B + 1)\big) = 0. \f]
     *
     * With three real roots the largest belongs to the vapour and the
     * smallest one above the covolume \f$B\f$ to the liquid; with one root
     * both phases share it. The volume \f$V = Z R T / p\f$ then exceeds the
     * covolume; its floor only acts in an unphysical state.
     *
     * \param fs The fluid state holding the phase's pressure and temperature.
     * \param params The parameter cache holding \f$A\f$, \f$B\f$, \f$m_1\f$ and \f$m_2\f$.
     * \param phaseIdx The phase.
     * \param isGasPhase Whether to take the vapour root when there are three.
     */
    template <class FluidState, class Params>
    static typename FluidState::ValueType computeMolarVolume(const FluidState& fs,
                                                          Params& params,
                                                          unsigned phaseIdx,
                                                          bool isGasPhase)
    {
        Valgrind::CheckDefined(fs.temperature(phaseIdx));
        Valgrind::CheckDefined(fs.pressure(phaseIdx));

        using Evaluation = typename FluidState::ValueType;

        // extract variables
        const Evaluation& T = fs.temperature(phaseIdx);
        const Evaluation& p = fs.pressure(phaseIdx);
        const Evaluation& A = params.A(phaseIdx);
        const Evaluation& B = params.B(phaseIdx);
        const Evaluation& m1 = params.m1(phaseIdx);
        const Evaluation& m2 = params.m2(phaseIdx);

        // coefficients in cubic solver
        const Evaluation a1 = 1.0;  // cubic term
        const Evaluation a2 = (m1 + m2 - 1) * B - 1;  // quadratic term
        const Evaluation a3 = A + m1 * m2 * B * B - (m1 + m2) * B * (B + 1);  // linear term
        const Evaluation a4 = -A * B - m1 * m2 * B * B * (B + 1);  // constant term
        Valgrind::CheckDefined(a1);
        Valgrind::CheckDefined(a2);
        Valgrind::CheckDefined(a3);
        Valgrind::CheckDefined(a4);

        // root of cubic equation
        Evaluation Vm = 0;
        Valgrind::SetUndefined(Vm);
        Evaluation Z[3] = {0.0, 0.0, 0.0};
        const auto numSol = cubicRoots(Z, a1, a2, a3, a4);
        const Evaluation& vapour = Z[numSol - 1];
        Evaluation liquid = Z[0];
        if constexpr (std::is_same_v<Evaluation, float>) {
            // At low pressure two roots shrink with B. Their squared
            // separation can lose half the float digits or more in the
            // cubic discriminant, even changing the reported root count.
            // For PR and RK the roots sum to at most one. A vapour root
            // above 3/4 is well separated from any two positive small roots.
            const float smallB = std::sqrt(std::sqrt(std::numeric_limits<float>::epsilon()));
            if (!isGasPhase && B < smallB && vapour > 0.75f) {
                liquid = lowPressureLiquidRoot_(vapour, a3, a4);
            }
        }

        // At Z = B the cubic is -(1 + m1)(1 + m2) B^2 < 0. Either all
        // three roots exceed B or only the largest does. Never select the
        // unstable middle root or evaluate ln(Z - B) below the covolume.
        const Evaluation& root = (isGasPhase || !(liquid > B)) ? vapour : liquid;
        const Evaluation RT_p = R * T / p;
        Vm = max(minMolarVolume, root * RT_p);

        Valgrind::CheckDefined(Vm);
        // The floor hides a NaN root behind minMolarVolume for plain scalars.
        // Throw a catchable NumericalProblem instead of aborting or
        // continuing with a meaningless volume.
        if (!std::isfinite(scalarValue(root)) || !std::isfinite(scalarValue(Vm))) {
            OPM_THROW_NOLOG(
                NumericalProblem,
                fmt::format("CubicEOS::computeMolarVolume: non-finite molar volume "
                            "for phase {} at p = {} and T = {} (Z = {}, A = {}, B = {})",
                            phaseIdx,
                            scalarValue(p),
                            scalarValue(T),
                            scalarValue(root),
                            scalarValue(A),
                            scalarValue(B)));
        }
        return Vm;
    }

private:
    // Factor the well-resolved vapour root out of the monic cubic.
    // Vieta's relations give the product and sum of the other two roots
    // without subtracting the vapour root from a nearly equal coefficient.
    static float lowPressureLiquidRoot_(const float vapour,
                                        const double linear,
                                        const double constant)
    {
        const double product = -constant / vapour;
        const double sum = (linear - product) / vapour;
        const double discriminant = sum * sum - 4 * product;
        if (sum <= 0 || discriminant < 0) {
            return vapour;
        }

        // Divide the product by the larger quadratic root to avoid
        // cancellation in the smaller one.
        return static_cast<float>(2 * product / (sum + std::sqrt(discriminant)));
    }
};  // class CubicEOS

}  // namespace Opm

#endif
