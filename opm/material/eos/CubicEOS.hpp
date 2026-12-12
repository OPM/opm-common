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

#include <array>
#include <cmath>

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
        const auto terms = phaseTerms_<LhsEval>(fs, params, phaseIdx);
        return fugacityCoefficient_(terms, fs, params, phaseIdx, compIdx);
    }

    /*!
     * \brief The fugacity coefficients of all components in a phase.
     *
     * Each is the one computeFugacityCoefficient() gives. The terms that do
     * not depend on the component are evaluated once for the phase.
     */
    template <class FluidState, class Params, class LhsEval = typename FluidState::ValueType>
    static void computeFugacityCoefficients(const FluidState& fs,
                                            const Params& params,
                                            unsigned phaseIdx,
                                            std::array<LhsEval, numComponents>& fugCoeffs)
    {
        const auto terms = phaseTerms_<LhsEval>(fs, params, phaseIdx);
        for (unsigned compIdx = 0; compIdx < numComponents; ++compIdx) {
            fugCoeffs[compIdx] = fugacityCoefficient_(terms, fs, params, phaseIdx, compIdx);
        }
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
        int numSol = cubicRoots(Z, a1, a2, a3, a4);

        // pick correct root
        const Evaluation RT_p = R * T / p;
        // cubicRoots() returns one or three roots; with one, both phase
        // labels use it.
        Evaluation root = Z[0];
        if (numSol == 3) {
            // the EOS has three intersections with the pressure,
            // i.e. the molar volume of gas is the largest one and the
            // molar volume of liquid is the smallest one above the covolume.
            // A root at or below B is not a phase: its volume is unphysical
            // and ln(Z - B) is undefined. The cubic is -(1 + m1)(1 + m2) B^2 < 0
            // at Z = B, so either all three roots exceed B or only Z[2] does;
            // the middle root, which is unstable, is never taken.
            root = (isGasPhase || !(Z[0] > B)) ? Z[2] : Z[0];
        }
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
    //! The terms of \f$\ln \phi_i\f$ that all components of a phase share.
    template <class LhsEval>
    struct PhaseTerms
    {
        LhsEval p;
        LhsEval T;
        LhsEval A;
        LhsEval B;
        LhsEval Z;
        LhsEval ZMinusOne;
        LhsEval logZMinusB;
        LhsEval beta;
        LhsEval twoOverA;
    };

    template <class LhsEval, class FluidState, class Params>
    static PhaseTerms<LhsEval>
    phaseTerms_(const FluidState& fs, const Params& params, unsigned phaseIdx)
    {
        PhaseTerms<LhsEval> terms;
        const LhsEval Vm = params.molarVolume(phaseIdx);
        terms.T = fs.temperature(phaseIdx);
        terms.p = fs.pressure(phaseIdx);
        terms.A = params.A(phaseIdx);
        terms.B = params.B(phaseIdx);
        const LhsEval m1 = params.m1(phaseIdx);
        const LhsEval m2 = params.m2(phaseIdx);

        const LhsEval RT = R * terms.T;
        terms.Z = terms.p * Vm / RT; // compressibility factor
        terms.ZMinusOne = terms.Z - 1;
        terms.logZMinusB = log(terms.Z - terms.B);
        terms.beta = log((terms.Z + m2 * terms.B) / (terms.Z + m1 * terms.B)) * terms.A
            / ((m1 - m2) * terms.B);
        terms.twoOverA = 2 / terms.A;
        return terms;
    }

    template <class LhsEval, class FluidState, class Params>
    static LhsEval fugacityCoefficient_(const PhaseTerms<LhsEval>& terms,
                                        const FluidState& fs,
                                        const Params& params,
                                        unsigned phaseIdx,
                                        unsigned compIdx)
    {
        const LhsEval Bi = params.Bi(phaseIdx, compIdx);
        const LhsEval Bi_B = Bi / terms.B;

        // calculate sum(A_ij * x_j)
        LhsEval A_s = 0.0;
        for (unsigned compJIdx = 0; compJIdx < numComponents; ++compJIdx) {
            A_s += params.aCache(phaseIdx, compIdx, compJIdx) * fs.moleFraction(phaseIdx, compJIdx);
        }

        const LhsEval alpha = -terms.logZMinusB + Bi_B * terms.ZMinusOne;
        const LhsEval gamma = terms.twoOverA * A_s - Bi_B;
        const LhsEval ln_phi = alpha + (terms.beta * gamma);

        // At or below the covolume ln(Z - B) is not finite, and the clamps
        // below would turn that into the bound for plain scalars but pass
        // NaN on for AD values. Throw a NumericalProblem instead.
        if (!(scalarValue(terms.Z) > scalarValue(terms.B)) || !std::isfinite(scalarValue(ln_phi))) {
            OPM_THROW_NOLOG(
                NumericalProblem,
                fmt::format("CubicEOS::computeFugacityCoefficient: no finite fugacity "
                            "coefficient for component {} in phase {} at p = {} and T = {} "
                            "(Z = {}, B = {}, A = {}, ln(phi) = {})",
                            compIdx,
                            phaseIdx,
                            scalarValue(terms.p),
                            scalarValue(terms.T),
                            scalarValue(terms.Z),
                            scalarValue(terms.B),
                            scalarValue(terms.A),
                            scalarValue(ln_phi)));
        }

        LhsEval fugCoeff = exp(ln_phi);

        // Limit the fugacity coefficient to a reasonable range: a mole
        // fraction of at least 1e-3 at the current pressure on one side, a
        // fugacity of at least 1e-3 Pa for a pure component on the other.
        fugCoeff = min(maxFugacityCoefficient, fugCoeff);
        fugCoeff = max(minFugacityCoefficient, fugCoeff);

        return fugCoeff;
    }

};  // class CubicEOS

}  // namespace Opm

#endif
