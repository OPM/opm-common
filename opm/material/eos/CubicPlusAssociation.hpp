// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 SINTEF Digital, Mathematics and Cybernetics.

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
 * \copydoc Opm::CubicPlusAssociation
 */
#ifndef OPM_CUBIC_PLUS_ASSOCIATION_HPP
#define OPM_CUBIC_PLUS_ASSOCIATION_HPP

#include <opm/common/ErrorMacros.hpp>
#include <opm/common/Exceptions.hpp>

#include <opm/material/Constants.hpp>
#include <opm/material/common/MathToolbox.hpp>
#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace Opm
{

/*!
 * \ingroup EquationOfState
 *
 * \brief The cubic-plus-association (CPA) equation of state of
 *        G.M. Kontogeorgis et al., Ind. Eng. Chem. Res. 35 (1996) 4310.
 *
 * The pressure is the sum of a two-parameter cubic and Wertheim's
 * association term,
 *
 * \f[ p = \frac{RT}{v - b} - \frac{a}{(v + \delta_1 b)(v + \delta_2 b)}
 *       - \frac{RT}{2v} \left(1 + \rho \frac{\partial \ln g}{\partial \rho}\right)
 *         \sum_i x_i \sum_{A_i} (1 - X_{A_i}), \f]
 *
 * with the Soave-Redlich-Kwong (\f$\delta_1 = 1, \delta_2 = 0\f$) or the
 * Peng-Robinson (\f$\delta_{1,2} = 1 \pm \sqrt{2}\f$) cubic. The energy
 * parameter of a component is \f$a_i = a_{0,i} (1 + c_{1,i}(1 - \sqrt{T/T_{c,i}}))^2\f$
 * and the van der Waals mixing rules give
 * \f$a = \sum_{ij} x_i x_j a_{ij}\f$ with \f$a_{ij} = \sqrt{a_i a_j} (1 - k_{ij})\f$,
 * and \f$b = \sum_i x_i b_i\f$. A pair with a Huron-Vidal energy \f$U_{ij}(T)\f$
 * (setHuronVidalEnergy()) takes instead
 *
 * \f[ a_{ij} = \frac{1}{2} \left(\frac{a_i b_j}{b_i} + \frac{a_j b_i}{b_j}\right)
 *     - \frac{(b_i + b_j) U_{ij}}{2 \ln 2}, \f]
 *
 * the mixing rule \f$a = b (\sum_i x_i a_i / b_i - g^E / \ln 2)\f$ of M.-J. Huron
 * and J. Vidal, Fluid Phase Equilib. 3 (1979) 255, with zero non-randomness, in
 * which the pair adds \f$x_i x_j (b_i + b_j) U_{ij} / b\f$ to \f$g^E\f$.
 *
 * A component carries groups of identical association sites. A positive site
 * bonds with a negative one, and a bipolar site with any site. The fraction
 * \f$X_k\f$ of the sites in group \f$k\f$ that are not bonded satisfies
 *
 * \f[ X_k = \Big(1 + \rho \sum_l x_{c(l)} n_l X_l \Delta_{kl}\Big)^{-1}, \qquad
 *     \Delta_{kl} = g(\rho) F_{c(k)c(l)}(T), \f]
 *
 * with \f$g = 1/(1 - 1.9 \eta)\f$, \f$\eta = b/(4v)\f$, \f$n_l\f$ the number of
 * sites in group \f$l\f$ and \f$c(l)\f$ its component. A negative strength,
 * from a solvation factor below zero, gives site fractions above one.
 *
 * Two associating components cross-associate by the CR-1 rule,
 * \f$F_{ij} = (\exp(\varepsilon_{ij}/T) - 1) \beta_{ij} b_{ij}\f$ with
 * \f$\varepsilon_{ij} = (\varepsilon_i + \varepsilon_j)/2\f$,
 * \f$\beta_{ij} = \sqrt{\beta_i \beta_j}\f$ and \f$b_{ij} = (b_i + b_j)/2\f$,
 * unless setCrossAssociation() selects another rule for the pair.
 *
 * The site fractions solve the site balance exactly, or, for one
 * self-associating component and solvating components, follow the explicit
 * approximation of W. Xiong et al., J. Supercrit. Fluids (2025) 106543
 * (SiteFractionSolver::ExplicitSolvation). The ePR-CPA parameters of
 * W. Xiong et al., Int. J. Hydrogen Energy 179 (2025) 151656 for water and
 * gases were fitted with that approximation.
 *
 * Ions add the Debye-Hückel and Born terms of the ePR-CPA (DH + Born) model of
 * W. Xiong et al., Int. J. Hydrogen Energy 179 (2025) 151656, eqs. 15-21, to
 * the residual Helmholtz energy,
 *
 * \f[ A^{DH} = -\frac{k_B T V}{4\pi} \sum_i \frac{n_i z_i^2}{\sum_j n_j z_j^2} \chi_i,
 *     \qquad \chi_i = \frac{\ln(1 + \kappa\sigma_i) - \kappa\sigma_i
 *         + (\kappa\sigma_i)^2 / 2}{\sigma_i^3},
 *     \qquad \kappa^2 = \frac{e^2 N_A \sum_i n_i z_i^2}{k_B T \varepsilon_0 \varepsilon_r V}, \f]
 * \f[ A^{Born} = \frac{N_A e^2}{8 \pi \varepsilon_0} \sum_i \frac{n_i z_i^2}{r_i}
 *     \left(\frac{1}{\varepsilon_r} - 1\right), \f]
 *
 * with the charge \f$z_i\f$, the diameter \f$\sigma_i\f$ and the Born
 * radius \f$r_i\f$ of an ion. The static permittivity follows from the
 * polarizability volumes \f$\alpha_i\f$, dipole moments \f$\mu_i\f$ and
 * g-factors \f$g_i\f$ of the components,
 *
 * \f[ \frac{(2\varepsilon_r + \varepsilon_\infty)(\varepsilon_r - \varepsilon_\infty)}
 *           {\varepsilon_r (\varepsilon_\infty + 2)^2}
 *     = \frac{N_A}{9 \varepsilon_0 k_B T V} \sum_i n_i g_i \mu_i^2, \qquad
 *     \frac{\varepsilon_\infty - 1}{\varepsilon_\infty + 2}
 *     = \frac{4 \pi N_A}{3 V} \sum_i n_i \alpha_i. \f]
 *
 * The g-factor is a polynomial in the temperature, or, for a self-associating
 * component given setBondedGFactor(), follows from its bonds by eq. 15 of
 * B. Maribo-Mogensen, G.M. Kontogeorgis and K. Thomsen, J. Phys. Chem. B 117
 * (2013) 3389, with the bonds to its own sites only,
 *
 * \f[ g_i = 1 + \frac{z P_{ii} \cos\gamma}{1 + P_i \cos\theta}, \f]
 *
 * with \f$P_{ii}\f$ the fraction of its sites bonded to sites of the same
 * component and \f$P_i\f$ the fraction bonded to any site. The multisalt eCPA
 * of J. Moortgat, F.M. Coelho and A. Firoozabadi, Energy Fuels 40 (2026) 23472,
 * gives water this g-factor and the pairs with ions Huron-Vidal energies.
 *
 * The pressure and the fugacity coefficients take these terms from
 * derivatives of the Helmholtz energy by automatic differentiation.
 *
 * The molar volume of a phase is the root of the pressure equation with the
 * lower Gibbs energy. The volume and
 * the site fractions are solved in Scalar arithmetic, then corrected by one
 * Newton step in the evaluation type of the inputs. The correction leaves the
 * values unchanged and gives the derivatives of the implicit solution, so the
 * fugacity coefficients carry exact first derivatives with respect to
 * temperature, pressure and composition. Site fractions in a bonded g-factor
 * enter the pressure and the fugacity coefficients through derivatives of the
 * Helmholtz energy, and take a second Newton step for exact second derivatives.
 *
 * \tparam Scalar The floating point type of the parameters.
 * \tparam numComponents The number of components.
 */
template <class Scalar, int numComponents>
class CubicPlusAssociation
{
public:
    //! A component carries at most one positive and one negative site group,
    //! or a single bipolar one.
    static constexpr int maxSiteGroups = 2 * numComponents;

    enum class Cubic { SRK, PR };

    enum class SiteType { Positive, Negative, Bipolar };

    enum class SiteFractionSolver {
        //! Solve the site balance to convergence.
        Exact,
        //! Explicit site fractions for one self-associating component with
        //! equal numbers of positive and negative sites, and solvating
        //! components with one site group of a single type.
        ExplicitSolvation
    };

    /*!
     * \brief A polynomial \f$\sum_m c_m (T/T_{ref})^m\f$ in the reduced temperature.
     */
    struct TemperaturePolynomial
    {
        Scalar referenceTemperature {1.0};
        std::vector<Scalar> coefficients {};

        template <class Evaluation>
        Evaluation evaluate(const Evaluation& T) const
        {
            Evaluation result = 0.0;
            const Evaluation t = T / referenceTemperature;
            for (auto c = coefficients.rbegin(); c != coefficients.rend(); ++c) {
                result = result * t + *c;
            }
            return result;
        }

        Scalar derivative(const Scalar T) const
        {
            Scalar result = 0.0;
            const Scalar t = T / referenceTemperature;
            for (std::size_t m = coefficients.size(); m-- > 1;) {
                result = result * t + m * coefficients[m];
            }
            return result / referenceTemperature;
        }
    };

    /*!
     * \brief The cubic parameters of a component.
     */
    struct ComponentParams
    {
        //! Critical temperature [K], which reduces the temperature in \f$a_i(T)\f$.
        Scalar criticalTemperature {};
        //! \f$a_{0,i}\f$ [Pa m^6 / mol^2]
        Scalar a0 {};
        //! \f$c_{1,i}\f$ [-]
        Scalar c1 {};
        //! Co-volume \f$b_i\f$ [m^3 / mol]
        Scalar b {};
    };

    /*!
     * \brief The rule that gives the association strength \f$F_{ij}(T)\f$ of a
     *        pair of components.
     */
    struct CrossAssociation
    {
        enum class Rule {
            //! CR-1 when both components self-associate, otherwise none.
            Default,
            None,
            CR1,
            //! \f$F_{ij} = \sqrt{F_{ii} F_{jj}}\f$
            Elliott,
            //! \f$F_{ij} = (\exp(\varepsilon/T) - 1) \beta b_{ij}\f$ with the
            //! energy and volume given
            Parameters,
            //! \f$F_{ij} = s(T) F_{rr}\f$, with \f$r\f$ the reference component:
            //! the solvation of Z. Li and A. Firoozabadi, AIChE J. 55 (2009) 1803
            ScaledSelf
        };

        Rule rule {Rule::Default};
        //! \f$\varepsilon\f$ [K] for Rule::Parameters.
        Scalar energy {};
        //! \f$\beta\f$ [-] for Rule::Parameters.
        Scalar volume {};
        //! The component \f$r\f$ for Rule::ScaledSelf.
        unsigned reference {};
        //! The factor \f$s(T)\f$ for Rule::ScaledSelf.
        TemperaturePolynomial factor {};
    };

    /*!
     * \brief The charge and size of an ion.
     */
    struct IonParams
    {
        int charge {};
        //! Debye-Hückel diameter \f$\sigma_i\f$ [m]
        Scalar diameter {};
        //! Born radius \f$r_i\f$ [m]
        Scalar bornRadius {};
    };

    /*!
     * \brief The contribution of a component to the static permittivity.
     */
    struct DielectricParams
    {
        //! Polarizability volume \f$\alpha_i\f$ [m^3]
        Scalar polarizabilityVolume {};
        //! Dipole moment in vacuum \f$\mu_i\f$ [C m]
        Scalar dipoleMoment {};
        //! Kirkwood g-factor \f$g_i(T)\f$ [-]
        TemperaturePolynomial gFactor {};
    };

    /*!
     * \brief The g-factor of a self-associating component from its bonds, with
     *        \f$z\f$ neighbours and the angles \f$\gamma\f$ and \f$\theta\f$.
     */
    struct BondedGFactor
    {
        Scalar neighbours {};
        Scalar cosGamma {};
        Scalar cosTheta {};
    };

    template <class Evaluation>
    struct PhaseProperties
    {
        Evaluation molarVolume;
        std::array<Evaluation, numComponents> lnFugacityCoefficients;
    };

    void setCubic(const Cubic cubic)
    {
        cubic_ = cubic;
    }

    void setSiteFractionSolver(const SiteFractionSolver solver)
    {
        siteSolver_ = solver;
    }

    void setComponent(const unsigned compIdx, const ComponentParams& params)
    {
        components_.at(compIdx) = params;
    }

    const ComponentParams& component(const unsigned compIdx) const
    {
        return components_.at(compIdx);
    }

    /*!
     * \brief Set the self-association energy \f$\varepsilon_i\f$ [K] and
     *        volume \f$\beta_i\f$ [-] of a component.
     */
    void setAssociation(const unsigned compIdx, const Scalar energy, const Scalar volume)
    {
        associationEnergy_.at(compIdx) = energy;
        associationVolume_.at(compIdx) = volume;
    }

    /*!
     * \brief Add a group of \p count identical association sites to a component.
     */
    void addSites(const unsigned compIdx, const unsigned count, const SiteType type)
    {
        if (compIdx >= numComponents || count == 0) {
            throw std::invalid_argument(
                fmt::format("Invalid site group: component {}, {} sites.", compIdx, count));
        }
        for (int k = 0; k < numSiteGroups_; ++k) {
            const auto& group = groups_[k];
            if (group.component == compIdx
                && (group.type == type || group.type == SiteType::Bipolar
                    || type == SiteType::Bipolar)) {
                throw std::invalid_argument(fmt::format(
                    "Component {} already has a site group that bonds like the new one.", compIdx));
            }
        }
        groups_[numSiteGroups_++] = SiteGroup {compIdx, static_cast<Scalar>(count), type};
    }

    void setBinaryInteraction(const unsigned i, const unsigned j, const TemperaturePolynomial& kij)
    {
        kij_.at(i).at(j) = kij;
        kij_.at(j).at(i) = kij;
    }

    void setBinaryInteraction(const unsigned i, const unsigned j, const Scalar kij)
    {
        setBinaryInteraction(i, j, TemperaturePolynomial {1.0, {kij}});
    }

    /*!
     * \brief Set the Huron-Vidal energy \f$U_{ij}(T) / R\f$ [K] of a pair, which
     *        replaces its binary interaction coefficient.
     */
    void
    setHuronVidalEnergy(const unsigned i, const unsigned j, const TemperaturePolynomial& energy)
    {
        if (i == j) {
            throw std::invalid_argument(
                fmt::format("A Huron-Vidal energy needs two components, not {} twice.", i));
        }
        huronVidal_.at(i).at(j) = energy;
        huronVidal_.at(j).at(i) = energy;
    }

    void setCrossAssociation(const unsigned i, const unsigned j, const CrossAssociation& rule)
    {
        cross_.at(i).at(j) = rule;
        cross_.at(j).at(i) = rule;
    }

    void setIon(const unsigned compIdx, const IonParams& params)
    {
        if (params.charge == 0 || !(params.diameter > 0.0) || !(params.bornRadius > 0.0)) {
            throw std::invalid_argument(
                fmt::format("Invalid ion: component {}, charge {}, diameter {} m, "
                            "Born radius {} m.",
                            compIdx,
                            params.charge,
                            params.diameter,
                            params.bornRadius));
        }
        ions_.at(compIdx) = params;
        numIons_ = static_cast<int>(
            std::ranges::count_if(ions_, [](const auto& ion) { return ion.charge != 0; }));
    }

    bool isIon(const unsigned compIdx) const
    {
        return ions_.at(compIdx).charge != 0;
    }

    void setDielectric(const unsigned compIdx, const DielectricParams& params)
    {
        // In double: the square of the dipole moment underflows in float.
        constexpr double Na = Constants<double>::Na;
        const double mu = params.dipoleMoment;
        dielectric_.at(compIdx) = {
            static_cast<Scalar>(4.0 * std::numbers::pi * Na * params.polarizabilityVolume / 3.0),
            static_cast<Scalar>(Na * mu * mu / (9.0 * vacuumPermittivity_ * Constants<double>::kb)),
            params.gFactor};
    }

    //! Give a component the g-factor of its bonds in place of its polynomial.
    void setBondedGFactor(const unsigned compIdx, const BondedGFactor& params)
    {
        bondedG_.at(compIdx) = params;
    }

    /*!
     * \brief The static permittivity \f$\varepsilon_r\f$ [-] at the molar
     *        volume \p v.
     */
    template <class Evaluation, class Composition>
    Evaluation
    staticPermittivity(const Evaluation& T, const Evaluation& v, const Composition& x) const
    {
        ComponentVector<Evaluation> n;
        for (int i = 0; i < numComponents; ++i) {
            n[i] = x[i];
        }
        SiteVector<Scalar> Xs;
        Xs.fill(1.0);
        return staticPermittivity_(T, v, n, Xs);
    }

    /*!
     * \brief The Debye-Hückel and Born Helmholtz energy over \f$RT\f$ [mol]
     *        of the mole numbers \p n [mol] in the volume \p V [m^3].
     */
    template <class Evaluation>
    Evaluation electrostaticHelmholtz(const Evaluation& T,
                                      const Evaluation& V,
                                      const std::array<Evaluation, numComponents>& n) const
    {
        SiteVector<Scalar> Xs;
        Xs.fill(1.0);
        return electrostaticHelmholtz_(T, V, n, Xs);
    }

    /*!
     * \brief Check that the site groups suit the site-fraction solver.
     *
     * \throws std::invalid_argument when the explicit site fractions are
     *         selected for groups they do not describe.
     */
    void checkSiteFractionSolver() const
    {
        if (siteSolver_ == SiteFractionSolver::ExplicitSolvation) {
            explicitGroups_();
        }
    }

    /*!
     * \brief The molar volume and the logarithms of the fugacity coefficients
     *        of a phase.
     *
     * By default the root of lower Gibbs energy is used. For differences
     * about a known state, pass its unshifted molar volume to follow the
     * nearest root across a change of stability.
     *
     * \throws NumericalProblem when the pressure equation has no root.
     */
    template <class Evaluation, class Composition>
    PhaseProperties<Evaluation>
    phaseProperties(const Evaluation& T,
                    const Evaluation& p,
                    const Composition& x,
                    const std::optional<Scalar> referenceVolume = std::nullopt) const
    {
        const Scalar Tv = getValue(T);
        const Scalar pv = getValue(p);
        std::array<Scalar, numComponents> xv;
        for (int i = 0; i < numComponents; ++i) {
            xv[i] = getValue(x[i]);
        }
        const auto strengths = pairStrengths_(Tv);
        const auto mixv = mixture_(Tv, xv);

        const std::array<Root, 2> roots {
            solveVolume_(Tv, pv, xv, mixv, strengths, /*liquidStart=*/true),
            solveVolume_(Tv, pv, xv, mixv, strengths, /*liquidStart=*/false)};
        const Root* root = nullptr;
        Scalar minimum = 0.0;
        for (const auto& candidate : roots) {
            if (!candidate.converged) {
                continue;
            }
            const Scalar criterion = referenceVolume
                ? std::abs(candidate.v - *referenceVolume)
                : reducedResidualGibbs_(Tv, pv, xv, mixv, candidate);
            if (root == nullptr || criterion < minimum) {
                root = &candidate;
                minimum = criterion;
            }
        }
        if (root == nullptr) {
            OPM_THROW_NOLOG(NumericalProblem,
                            fmt::format("CPA: no molar volume at T = {} K and p = {} Pa.", Tv, pv));
        }

        PhaseProperties<Evaluation> result;
        const auto mix = mixture_(T, x);
        // The pressure at the root volume, differentiated at constant volume,
        // fixes the derivatives of the volume.
        SiteVector<Scalar> Xs = root->X;
        SiteVector<Evaluation> X;
        const Evaluation v0 = root->v;
        siteFractions_(T, v0, mix.b, x, strengths, Xs, X);
        const Evaluation p0 = pressure_(T, v0, mix, x, X);
        result.molarVolume = root->v - (p0 - p) / root->dpdv;
        siteFractions_(T, result.molarVolume, mix.b, x, strengths, Xs, X);
        result.lnFugacityCoefficients
            = lnFugacityCoefficients_(T, p, result.molarVolume, mix, x, X);
        return result;
    }

private:
    template <class Evaluation>
    using SiteVector = std::array<Evaluation, maxSiteGroups>;

    template <class Evaluation>
    using ComponentVector = std::array<Evaluation, numComponents>;

    struct SiteGroup
    {
        unsigned component {};
        Scalar count {};
        SiteType type {SiteType::Positive};
    };

    //! The association strengths of all component pairs and their
    //! temperature derivatives.
    struct PairStrengths
    {
        std::array<std::array<Scalar, numComponents>, numComponents> F {};
        std::array<std::array<Scalar, numComponents>, numComponents> dFdT {};
    };

    template <class Evaluation>
    struct Mixture
    {
        Evaluation a;
        Evaluation b;
        //! \f$S_i = \sum_j x_j a_{ij}\f$
        ComponentVector<Evaluation> S;
    };

    struct Root
    {
        Scalar v {};
        Scalar dpdv {};
        SiteVector<Scalar> X {};
        bool converged {false};
    };

    //! The Newton step at which the site fractions and the volume are
    //! converged: 1e-14, or some rounding errors of a coarser Scalar.
    static constexpr Scalar stepTolerance_
        = std::max(Scalar(1e-14), 16 * std::numeric_limits<Scalar>::epsilon());

    static constexpr Scalar R = Constants<Scalar>::R;
    //! [C]
    static constexpr Scalar elementaryCharge_ = 1.602176634e-19;
    //! [F / m]
    static constexpr Scalar vacuumPermittivity_ = 8.8541878128e-12;

    //! The terms of a component in the static permittivity.
    struct Dielectric
    {
        //! \f$4 \pi N_A \alpha_i / 3\f$ [m^3 / mol]
        Scalar polarization {};
        //! \f$N_A \mu_i^2 / (9 \varepsilon_0 k_B)\f$ [m^3 K / mol]
        Scalar orientation {};
        TemperaturePolynomial gFactor {};
    };

    std::pair<Scalar, Scalar> delta_() const
    {
        if (cubic_ == Cubic::PR) {
            return {1.0 + std::sqrt(2.0), 1.0 - std::sqrt(2.0)};
        }
        return {1.0, 0.0};
    }

    static bool bonds_(const SiteType a, const SiteType b)
    {
        return a == SiteType::Bipolar || b == SiteType::Bipolar || a != b;
    }

    template <class Evaluation, class Composition>
    Mixture<Evaluation> mixture_(const Evaluation& T, const Composition& x) const
    {
        ComponentVector<Evaluation> sqrtA;
        for (int i = 0; i < numComponents; ++i) {
            const auto& c = components_[i];
            const Evaluation alpha = 1.0 + c.c1 * (1.0 - sqrt(T / c.criticalTemperature));
            sqrtA[i] = std::sqrt(c.a0) * abs(alpha);
        }
        Mixture<Evaluation> mix;
        mix.a = 0.0;
        mix.b = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            mix.S[i] = 0.0;
            for (int j = 0; j < numComponents; ++j) {
                mix.S[i] += x[j] * crossEnergy_(i, j, sqrtA, T);
            }
            mix.a += x[i] * mix.S[i];
            mix.b += x[i] * components_[i].b;
        }
        return mix;
    }

    //! \f$a_{ij}\f$ of the van der Waals or the Huron-Vidal mixing rule.
    template <class Evaluation>
    Evaluation crossEnergy_(const int i,
                            const int j,
                            const ComponentVector<Evaluation>& sqrtA,
                            const Evaluation& T) const
    {
        const auto& energy = huronVidal_[i][j];
        if (energy.coefficients.empty()) {
            return sqrtA[i] * sqrtA[j] * (1.0 - kij_[i][j].evaluate(T));
        }
        const Scalar bi = components_[i].b;
        const Scalar bj = components_[j].b;
        return 0.5 * (sqrtA[i] * sqrtA[i] * (bj / bi) + sqrtA[j] * sqrtA[j] * (bi / bj))
            - (bi + bj) * R * energy.evaluate(T) / (2.0 * std::numbers::ln2_v<Scalar>);
    }

    typename CrossAssociation::Rule effectiveRule_(const unsigned i, const unsigned j) const
    {
        using Rule = typename CrossAssociation::Rule;
        const auto rule = cross_[i][j].rule;
        if (rule != Rule::Default) {
            return rule;
        }
        if (i == j || (associationEnergy_[i] > 0 && associationEnergy_[j] > 0)) {
            return Rule::CR1;
        }
        return Rule::None;
    }

    //! \f$(\exp(\varepsilon/T) - 1) \beta b\f$ and its temperature derivative.
    static std::pair<Scalar, Scalar>
    energyStrength_(const Scalar energy, const Scalar volume, const Scalar T)
    {
        const Scalar e = std::exp(energy / T);
        return {(e - 1.0) * volume, -e * energy / (T * T) * volume};
    }

    std::pair<Scalar, Scalar>
    pairStrength_(const unsigned i, const unsigned j, const Scalar T) const
    {
        using Rule = typename CrossAssociation::Rule;
        const Scalar bij = 0.5 * (components_[i].b + components_[j].b);
        const auto& cross = cross_[i][j];
        switch (effectiveRule_(i, j)) {
        case Rule::CR1:
            return energyStrength_(0.5 * (associationEnergy_[i] + associationEnergy_[j]),
                                   std::sqrt(associationVolume_[i] * associationVolume_[j]) * bij,
                                   T);
        case Rule::Parameters:
            return energyStrength_(cross.energy, cross.volume * bij, T);
        case Rule::Elliott: {
            const auto [Fi, dFi] = pairStrength_(i, i, T);
            const auto [Fj, dFj] = pairStrength_(j, j, T);
            const Scalar F = std::sqrt(Fi * Fj);
            return {F, F > 0 ? 0.5 * (dFi * Fj + Fi * dFj) / F : 0.0};
        }
        case Rule::ScaledSelf: {
            const auto [Fr, dFr] = pairStrength_(cross.reference, cross.reference, T);
            const Scalar s = cross.factor.evaluate(T);
            return {s * Fr, cross.factor.derivative(T) * Fr + s * dFr};
        }
        default:
            return {0.0, 0.0};
        }
    }

    PairStrengths pairStrengths_(const Scalar T) const
    {
        PairStrengths strengths;
        for (int k = 0; k < numSiteGroups_; ++k) {
            for (int l = 0; l < numSiteGroups_; ++l) {
                const unsigned i = groups_[k].component;
                const unsigned j = groups_[l].component;
                std::tie(strengths.F[i][j], strengths.dFdT[i][j]) = pairStrength_(i, j, T);
            }
        }
        return strengths;
    }

    //! \f$\Delta_{kl}\f$, zero for sites that do not bond.
    template <class Evaluation>
    Evaluation strength_(const int k,
                         const int l,
                         const PairStrengths& strengths,
                         const Evaluation& g,
                         const Evaluation& dT) const
    {
        if (!bonds_(groups_[k].type, groups_[l].type)) {
            return Evaluation(0.0);
        }
        const unsigned i = groups_[k].component;
        const unsigned j = groups_[l].component;
        return g * (strengths.F[i][j] + strengths.dFdT[i][j] * dT);
    }

    /*!
     * \brief The site fractions at a molar volume.
     *
     * \param Xs Scalar site fractions: the start of an exact solve on entry,
     *           its result on return.
     */
    template <class Evaluation, class Composition>
    void siteFractions_(const Evaluation& T,
                        const Evaluation& v,
                        const Evaluation& b,
                        const Composition& x,
                        const PairStrengths& strengths,
                        SiteVector<Scalar>& Xs,
                        SiteVector<Evaluation>& X,
                        const int newtonSteps = 1) const
    {
        if (numSiteGroups_ == 0) {
            return;
        }
        if (siteSolver_ == SiteFractionSolver::ExplicitSolvation) {
            explicitSiteFractions_(T, v, b, x, strengths, X);
            for (int k = 0; k < numSiteGroups_; ++k) {
                Xs[k] = scalarValue(X[k]);
            }
            return;
        }

        const int n = numSiteGroups_;
        const Evaluation rho = 1.0 / v;
        const Evaluation g = 1.0 / (1.0 - 1.9 * b / (4.0 * v));
        const Evaluation dT = T - scalarValue(T);

        // K_kl = rho Delta_kl x_c(l) n_l, so that X_k (1 + sum_l K_kl X_l) = 1.
        const Scalar rhoValue = scalarValue(rho);
        const Scalar gValue = scalarValue(g);
        std::array<std::array<Scalar, maxSiteGroups>, maxSiteGroups> K {};
        for (int k = 0; k < n; ++k) {
            for (int l = 0; l < n; ++l) {
                K[k][l] = rhoValue * strength_(k, l, strengths, gValue, Scalar {0.0})
                    * scalarValue(x[groups_[l].component]) * groups_[l].count;
            }
        }
        solveSiteBalance_(K, Xs);

        // Newton steps in the evaluation type, X = Xs - J^{-1} r(Xs) first.
        std::array<std::array<Scalar, maxSiteGroups>, maxSiteGroups> J {};
        for (int k = 0; k < n; ++k) {
            Scalar sum = 0.0;
            for (int l = 0; l < n; ++l) {
                sum += K[k][l] * Xs[l];
                J[k][l] = Xs[k] * K[k][l];
            }
            J[k][k] += 1.0 + sum;
            X[k] = Xs[k];
        }
        for (int step = 0; step < newtonSteps; ++step) {
            SiteVector<Evaluation> residual;
            for (int k = 0; k < n; ++k) {
                Evaluation sumEval = 0.0;
                for (int l = 0; l < n; ++l) {
                    sumEval += rho * strength_(k, l, strengths, g, dT) * x[groups_[l].component]
                        * (groups_[l].count * X[l]);
                }
                residual[k] = X[k] * (1.0 + sumEval) - 1.0;
            }
            solveLinear_(J, residual, n);
            for (int k = 0; k < n; ++k) {
                X[k] -= residual[k];
            }
        }
    }

    //! Newton's method on X_k (1 + sum_l K_kl X_l) = 1, with a damped
    //! substitution step whenever Newton leaves (0, 1], or leaves the positive
    //! numbers when a strength is negative.
    void solveSiteBalance_(const std::array<std::array<Scalar, maxSiteGroups>, maxSiteGroups>& K,
                           SiteVector<Scalar>& X) const
    {
        const int n = numSiteGroups_;
        Scalar upper = 1.0;
        for (int k = 0; k < n; ++k) {
            for (int l = 0; l < n; ++l) {
                if (K[k][l] < 0.0) {
                    upper = std::numeric_limits<Scalar>::infinity();
                }
            }
        }
        for (int k = 0; k < n; ++k) {
            if (!(X[k] > 0.0 && X[k] <= upper)) {
                X[k] = 1.0;
            }
        }
        constexpr int maxIterations = 200;
        for (int iteration = 0; iteration < maxIterations; ++iteration) {
            std::array<std::array<Scalar, maxSiteGroups>, maxSiteGroups> J {};
            SiteVector<Scalar> r {};
            SiteVector<Scalar> sums {};
            for (int k = 0; k < n; ++k) {
                sums[k] = 0.0;
                for (int l = 0; l < n; ++l) {
                    sums[k] += K[k][l] * X[l];
                    J[k][l] = X[k] * K[k][l];
                }
                J[k][k] += 1.0 + sums[k];
                r[k] = X[k] * (1.0 + sums[k]) - 1.0;
            }
            SiteVector<Scalar> step = r;
            solveLinear_(J, step, n);
            bool inside = true;
            Scalar change = 0.0;
            for (int k = 0; k < n; ++k) {
                const Scalar next = X[k] - step[k];
                inside = inside && next > 0.0 && next <= upper;
                change = std::max(change, std::abs(step[k]));
            }
            for (int k = 0; k < n; ++k) {
                X[k] = inside ? X[k] - step[k]
                              : 0.5 * (X[k] + (1.0 + sums[k] > 0.0 ? 1.0 / (1.0 + sums[k]) : 0.0));
            }
            if (inside && change < stepTolerance_) {
                return;
            }
        }
        OPM_THROW_NOLOG(NumericalProblem, "CPA: the site balance did not converge.");
    }

    /*!
     * \brief Explicit site fractions of a self-associating component \f$w\f$
     *        with \f$N\f$ positive and \f$N\f$ negative sites, and of solvating
     *        components whose sites bond with the group \f$M\f$ of \f$w\f$:
     *
     * \f[ c = N \rho x_w \Delta_{ww}, \quad X^0 = \frac{2}{1 + \sqrt{1 + 4c}}, \quad
     *     X_j = \frac{1}{1 + N \rho x_w X^0 \Delta_{wj}}, \quad
     *     d = 1 + \rho \sum_j x_j n_j X_j \Delta_{wj}, \f]
     * \f[ X_M = \frac{2}{d + \sqrt{d^2 + 4dc}}, \qquad X_P = \frac{1}{1 + c X_M}, \f]
     *
     * with \f$P\f$ the other group of \f$w\f$.
     */
    template <class Evaluation, class Composition>
    void explicitSiteFractions_(const Evaluation& T,
                                const Evaluation& v,
                                const Evaluation& b,
                                const Composition& x,
                                const PairStrengths& strengths,
                                SiteVector<Evaluation>& X) const
    {
        const auto [groupP, groupM] = explicitGroups_();
        const unsigned w = groups_[groupP].component;
        const Scalar N = groups_[groupP].count;
        const Evaluation rho = 1.0 / v;
        const Evaluation g = 1.0 / (1.0 - 1.9 * b / (4.0 * v));
        const Evaluation dT = T - scalarValue(T);
        const Evaluation c = N * rho * x[w] * strength_(groupP, groupM, strengths, g, dT);
        const Evaluation X0 = 2.0 / (1.0 + sqrt(1.0 + 4.0 * c));
        Evaluation d = 1.0;
        for (int k = 0; k < numSiteGroups_; ++k) {
            if (k == groupP || k == groupM) {
                continue;
            }
            const Evaluation delta = strength_(groupM, k, strengths, g, dT);
            X[k] = 1.0 / (1.0 + N * rho * x[w] * X0 * delta);
            d += rho * x[groups_[k].component] * groups_[k].count * X[k] * delta;
        }
        X[groupM] = 2.0 / (d + sqrt(d * d + 4.0 * d * c));
        X[groupP] = 1.0 / (1.0 + c * X[groupM]);
    }

    //! The positive and negative groups \f$P\f$ and \f$M\f$ of the
    //! self-associating component, with \f$M\f$ bonding with the solvating sites.
    std::pair<int, int> explicitGroups_() const
    {
        int groupP = -1;
        int groupM = -1;
        int solvatingType = -1;
        for (int k = 0; k < numSiteGroups_; ++k) {
            const auto& group = groups_[k];
            const bool selfAssociating = associationEnergy_[group.component] > 0;
            if (selfAssociating) {
                if (group.type == SiteType::Bipolar || (groupP >= 0 && groupM >= 0)) {
                    throw std::invalid_argument("The explicit site fractions need a single "
                                                "self-associating component with one positive "
                                                "and one negative site group.");
                }
                (groupP < 0 ? groupP : groupM) = k;
            } else {
                if (group.type == SiteType::Bipolar
                    || (solvatingType >= 0 && solvatingType != static_cast<int>(group.type))) {
                    throw std::invalid_argument("The explicit site fractions need the solvating "
                                                "sites to be all positive or all negative.");
                }
                solvatingType = static_cast<int>(group.type);
            }
        }
        if (groupP < 0 || groupM < 0 || groups_[groupP].component != groups_[groupM].component
            || groups_[groupP].count != groups_[groupM].count) {
            throw std::invalid_argument("The explicit site fractions need a self-associating "
                                        "component with equal numbers of positive and "
                                        "negative sites.");
        }
        if (solvatingType >= 0 && static_cast<int>(groups_[groupM].type) == solvatingType) {
            std::swap(groupP, groupM);
        }
        return {groupP, groupM};
    }

    template <class Evaluation>
    Evaluation staticPermittivity_(const Evaluation& T,
                                   const Evaluation& V,
                                   const ComponentVector<Evaluation>& n,
                                   const SiteVector<Scalar>& Xs) const
    {
        const auto bondedG = bondedGFactors_(T, V, n, Xs);
        Evaluation polarization = 0.0;
        Evaluation orientation = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            const auto& d = dielectric_[i];
            if (d.polarization > 0.0) {
                polarization += n[i] * d.polarization;
            }
            if (d.orientation > 0.0) {
                const Evaluation g = bondedG_[i] ? bondedG[i] : d.gFactor.evaluate(T);
                orientation += n[i] * g * d.orientation;
            }
        }
        polarization /= V;
        const Evaluation epsilonInf = (1.0 + 2.0 * polarization) / (1.0 - polarization);
        const Evaluation w
            = epsilonInf + (epsilonInf + 2.0) * (epsilonInf + 2.0) * orientation / (T * V);
        return 0.25 * (w + sqrt(w * w + 8.0 * epsilonInf * epsilonInf));
    }

    /*!
     * \brief electrostaticHelmholtz() with the scalar site fractions \p Xs at
     *        the density of \p n and \p V as the start of their solve.
     */
    template <class Evaluation>
    Evaluation electrostaticHelmholtz_(const Evaluation& T,
                                       const Evaluation& V,
                                       const ComponentVector<Evaluation>& n,
                                       const SiteVector<Scalar>& Xs) const
    {
        const Evaluation epsilon = staticPermittivity_(T, V, n, Xs);
        Evaluation chargeSum = 0.0;
        Evaluation bornSum = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            const auto& ion = ions_[i];
            if (ion.charge != 0) {
                const Scalar z2 = ion.charge * ion.charge;
                chargeSum += n[i] * z2;
                bornSum += n[i] * (z2 / ion.bornRadius);
            }
        }
        constexpr Scalar Na = Constants<Scalar>::Na;
        constexpr Scalar e2 = elementaryCharge_ * elementaryCharge_;
        constexpr Scalar pi = std::numbers::pi_v<Scalar>;
        Evaluation A
            = Na * e2 / (8.0 * pi * vacuumPermittivity_ * R) / T * bornSum * (1.0 / epsilon - 1.0);
        // The Debye-Hückel term and its first derivatives vanish without ions.
        if (scalarValue(chargeSum) > 0.0) {
            // Measure diameters in angstroms and kappa in inverse angstroms.
            // Keep dimensional constants out of the differentiated quotients
            // so squaring their denominators stays in range in float.
            constexpr Scalar length = 1e-10;
            constexpr Scalar factor
                = e2 * Na / (Constants<Scalar>::kb * vacuumPermittivity_) * length * length;
            const Evaluation kappa = sqrt(factor * chargeSum / (T * epsilon * V));
            Evaluation chiSum = 0.0;
            for (int i = 0; i < numComponents; ++i) {
                const auto& ion = ions_[i];
                if (ion.charge != 0) {
                    const Scalar sigma = ion.diameter / length;
                    chiSum += n[i] * (ion.charge * ion.charge / (sigma * sigma * sigma))
                        * debyeHuckelSum_(kappa * sigma);
                }
            }
            constexpr Scalar volume = Na * length * length * length;
            A -= V * chiSum / (4.0 * pi * volume * chargeSum);
        }
        return A;
    }

    //! The g-factors of the components with bonded g-factors, at the mole
    //! numbers \p n in the volume \p V.
    template <class Evaluation>
    ComponentVector<Evaluation> bondedGFactors_(const Evaluation& T,
                                                const Evaluation& V,
                                                const ComponentVector<Evaluation>& n,
                                                SiteVector<Scalar> Xs) const
    {
        ComponentVector<Evaluation> result {};
        if (std::ranges::none_of(bondedG_, [](const auto& g) { return g.has_value(); })) {
            return result;
        }
        Evaluation b = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            b += n[i] * components_[i].b;
        }
        const auto strengths = pairStrengths_(scalarValue(T));
        SiteVector<Evaluation> X;
        siteFractions_(T, V, b, n, strengths, Xs, X, /*newtonSteps=*/2);
        const Evaluation rho = 1.0 / V;
        const Evaluation g = 1.0 / (1.0 - 1.9 * b / (4.0 * V));
        const Evaluation dT = T - scalarValue(T);
        for (int c = 0; c < numComponents; ++c) {
            const auto& bonded = bondedG_[c];
            if (!bonded) {
                continue;
            }
            Scalar sites = 0.0;
            Evaluation own = 0.0;
            Evaluation unbonded = 0.0;
            for (int k = 0; k < numSiteGroups_; ++k) {
                if (groups_[k].component != static_cast<unsigned>(c)) {
                    continue;
                }
                Evaluation ownSum = 0.0;
                for (int l = 0; l < numSiteGroups_; ++l) {
                    if (groups_[l].component == static_cast<unsigned>(c)) {
                        ownSum += rho * strength_(k, l, strengths, g, dT) * n[c]
                            * (groups_[l].count * X[l]);
                    }
                }
                sites += groups_[k].count;
                own += groups_[k].count * X[k] * ownSum;
                unbonded += groups_[k].count * X[k];
            }
            if (sites == 0.0) {
                result[c] = 1.0;
                continue;
            }
            const Evaluation Pii = own / sites;
            const Evaluation Pi = 1.0 - unbonded / sites;
            result[c]
                = 1.0 + bonded->neighbours * Pii * bonded->cosGamma / (1.0 + Pi * bonded->cosTheta);
        }
        return result;
    }

    //! \f$\ln(1 + y) - y + y^2/2\f$, by its series where the logarithm cancels.
    template <class Evaluation>
    static Evaluation debyeHuckelSum_(const Evaluation& y)
    {
        if (scalarValue(y) < 0.1) {
            Evaluation s = 0.0;
            for (int k = 20; k >= 3; --k) {
                s = s * y + (k % 2 == 1 ? 1.0 : -1.0) / k;
            }
            return s * y * y * y;
        }
        return log(1.0 + y) - y + 0.5 * y * y;
    }

    //! \f$\partial (A^{DH} + A^{Born}) / \partial V\f$ over \f$RT\f$ at one mole of \p x.
    template <class Evaluation, class Composition>
    Evaluation electrostaticVolumeDerivative_(const Evaluation& T,
                                              const Evaluation& v,
                                              const Composition& x,
                                              const SiteVector<Scalar>& Xs) const
    {
        using VolumeEval = DenseAd::Evaluation<Evaluation, 1>;
        ComponentVector<VolumeEval> n;
        for (int i = 0; i < numComponents; ++i) {
            n[i] = VolumeEval(Evaluation(x[i]));
        }
        return electrostaticHelmholtz_(VolumeEval(T), VolumeEval::createVariable(v, 0), n, Xs)
            .derivative(0);
    }

    template <class Evaluation>
    SiteVector<Scalar> scalarSites_(const SiteVector<Evaluation>& X) const
    {
        SiteVector<Scalar> Xs;
        Xs.fill(1.0);
        for (int k = 0; k < numSiteGroups_; ++k) {
            Xs[k] = scalarValue(X[k]);
        }
        return Xs;
    }

    template <class Evaluation, class Composition>
    Evaluation unbondedSites_(const Composition& x, const SiteVector<Evaluation>& X) const
    {
        Evaluation h = 0.0;
        for (int k = 0; k < numSiteGroups_; ++k) {
            h += x[groups_[k].component] * groups_[k].count * (1.0 - X[k]);
        }
        return h;
    }

    template <class Evaluation, class Composition>
    Evaluation pressure_(const Evaluation& T,
                         const Evaluation& v,
                         const Mixture<Evaluation>& mix,
                         const Composition& x,
                         const SiteVector<Evaluation>& X) const
    {
        const auto [d1, d2] = delta_();
        Evaluation p = R * T / (v - mix.b) - mix.a / ((v + d1 * mix.b) * (v + d2 * mix.b));
        if (numSiteGroups_ > 0) {
            const Evaluation eta = mix.b / (4.0 * v);
            p -= R * T * unbondedSites_(x, X) / (2.0 * v * (1.0 - 1.9 * eta));
        }
        if (numIons_ > 0) {
            p -= R * T * electrostaticVolumeDerivative_(T, v, x, scalarSites_(X));
        }
        return p;
    }

    template <class Evaluation, class Composition>
    ComponentVector<Evaluation> lnFugacityCoefficients_(const Evaluation& T,
                                                        const Evaluation& p,
                                                        const Evaluation& v,
                                                        const Mixture<Evaluation>& mix,
                                                        const Composition& x,
                                                        const SiteVector<Evaluation>& X) const
    {
        const auto [d1, d2] = delta_();
        const Evaluation RT = R * T;
        const Evaluation& a = mix.a;
        const Evaluation& b = mix.b;
        const Evaluation L = log((v + d1 * b) / (v + d2 * b)) / (RT * b * (d1 - d2));
        const Evaluation common = -log(p * (v - b) / RT);
        const Evaluation attraction = a * v / (RT * b * (v + d1 * b) * (v + d2 * b));
        ComponentVector<Evaluation> lnPhi;
        for (int i = 0; i < numComponents; ++i) {
            const Scalar bi = components_[i].b;
            lnPhi[i] = common + bi / (v - b) - (2.0 * mix.S[i] - a * bi / b) * L - attraction * bi;
        }
        if (numSiteGroups_ > 0) {
            const Evaluation h = unbondedSites_(x, X);
            const Evaluation gTerm = 0.5 * h * 1.9 / (4.0 * v - 1.9 * b);
            for (int i = 0; i < numComponents; ++i) {
                lnPhi[i] -= gTerm * components_[i].b;
            }
            for (int k = 0; k < numSiteGroups_; ++k) {
                lnPhi[groups_[k].component] += groups_[k].count * log(X[k]);
            }
        }
        if (numIons_ > 0) {
            using CompositionEval = DenseAd::Evaluation<Evaluation, numComponents>;
            ComponentVector<CompositionEval> n;
            for (int i = 0; i < numComponents; ++i) {
                n[i] = CompositionEval::createVariable(Evaluation(x[i]), i);
            }
            const auto A = electrostaticHelmholtz_(
                CompositionEval(T), CompositionEval(v), n, scalarSites_(X));
            for (int i = 0; i < numComponents; ++i) {
                lnPhi[i] += A.derivative(i);
            }
        }
        return lnPhi;
    }

    //! \f$\sum_i x_i \ln \phi_i\f$ at a root.
    Scalar reducedResidualGibbs_(const Scalar T,
                                 const Scalar p,
                                 const std::array<Scalar, numComponents>& x,
                                 const Mixture<Scalar>& mix,
                                 const Root& root) const
    {
        const auto lnPhi = lnFugacityCoefficients_(T, p, root.v, mix, x, root.X);
        Scalar g = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            g += x[i] * lnPhi[i];
        }
        return g;
    }

    /*!
     * \brief A root of the pressure equation in \f$\beta = b / v\f$, by Newton's
     *        method safeguarded by bisection.
     *
     * The pressure exceeds \p p as \f$\beta \to 1\f$ and falls below it at
     * \f$\beta = 0\f$, and the bracket keeps these signs, so the root has a
     * pressure that falls with the volume. The liquid start is
     * \f$\beta = 0.99\f$, the vapour start the ideal gas plus the co-volume.
     */
    Root solveVolume_(const Scalar T,
                      const Scalar p,
                      const std::array<Scalar, numComponents>& x,
                      const Mixture<Scalar>& mix,
                      const PairStrengths& strengths,
                      const bool liquidStart) const
    {
        using LocalEval = DenseAd::Evaluation<Scalar, 1>;
        Mixture<LocalEval> localMix;
        localMix.a = mix.a;
        localMix.b = mix.b;

        Root root;
        root.X.fill(1.0);
        const Scalar b = mix.b;
        Scalar lower = 0.0;
        Scalar upper = 1.0;
        Scalar beta = liquidStart ? 0.99 : b * p / (R * T + b * p);
        constexpr int maxIterations = 100;
        for (int iteration = 0; iteration < maxIterations; ++iteration) {
            const Scalar v = b / beta;
            const LocalEval vEval = LocalEval::createVariable(v, 0);
            SiteVector<LocalEval> X;
            LocalEval pEval;
            try {
                siteFractions_(LocalEval(T), vEval, LocalEval(b), x, strengths, root.X, X);
                pEval = pressure_(LocalEval(T), vEval, localMix, x, X);
            } catch (const NumericalProblem&) {
                // The site balance can fail at this density even when the
                // other starting volume leads to a valid root.
                return root;
            }
            const Scalar f = pEval.value() - p;
            const Scalar dpdv = pEval.derivative(0);
            (f > 0.0 ? upper : lower) = beta;
            root.v = v;
            root.dpdv = dpdv;
            if (std::abs(f) <= 1e-10 * p) {
                root.converged = dpdv < 0.0;
                return root;
            }
            // dp/dbeta = dp/dv dv/dbeta, with dv/dbeta = -v / beta.
            const Scalar dfdbeta = -dpdv * v / beta;
            Scalar next = beta - f / dfdbeta;
            if (!(dfdbeta > 0.0) || !(next > lower && next < upper)) {
                next = 0.5 * (lower + upper);
            }
            if (std::abs(next - beta) <= stepTolerance_ * beta) {
                root.converged = dpdv < 0.0;
                return root;
            }
            beta = next;
        }
        return root;
    }

    //! Solve J y = r in place by Gaussian elimination with partial pivoting.
    template <class Evaluation>
    static void solveLinear_(std::array<std::array<Scalar, maxSiteGroups>, maxSiteGroups> J,
                             SiteVector<Evaluation>& r,
                             const int n)
    {
        for (int col = 0; col < n; ++col) {
            int pivot = col;
            for (int row = col + 1; row < n; ++row) {
                if (std::abs(J[row][col]) > std::abs(J[pivot][col])) {
                    pivot = row;
                }
            }
            std::swap(J[col], J[pivot]);
            std::swap(r[col], r[pivot]);
            for (int row = col + 1; row < n; ++row) {
                const Scalar factor = J[row][col] / J[col][col];
                for (int k = col; k < n; ++k) {
                    J[row][k] -= factor * J[col][k];
                }
                r[row] -= factor * r[col];
            }
        }
        for (int row = n - 1; row >= 0; --row) {
            for (int k = row + 1; k < n; ++k) {
                r[row] -= J[row][k] * r[k];
            }
            r[row] /= J[row][row];
        }
    }

    Cubic cubic_ {Cubic::SRK};
    SiteFractionSolver siteSolver_ {SiteFractionSolver::Exact};
    std::array<ComponentParams, numComponents> components_ {};
    std::array<Scalar, numComponents> associationEnergy_ {};
    std::array<Scalar, numComponents> associationVolume_ {};
    std::array<std::array<TemperaturePolynomial, numComponents>, numComponents> kij_ {};
    std::array<std::array<TemperaturePolynomial, numComponents>, numComponents> huronVidal_ {};
    std::array<std::array<CrossAssociation, numComponents>, numComponents> cross_ {};
    std::array<SiteGroup, maxSiteGroups> groups_ {};
    int numSiteGroups_ {0};
    std::array<IonParams, numComponents> ions_ {};
    int numIons_ {0};
    std::array<Dielectric, numComponents> dielectric_ {};
    std::array<std::optional<BondedGFactor>, numComponents> bondedG_ {};
};

} // namespace Opm

#endif // OPM_CUBIC_PLUS_ASSOCIATION_HPP
