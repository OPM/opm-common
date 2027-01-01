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
 * \copydoc Opm::ThreePhasePTFlash
 */
#ifndef OPM_THREE_PHASE_PT_FLASH_HPP
#define OPM_THREE_PHASE_PT_FLASH_HPP

#include <opm/common/ErrorMacros.hpp>
#include <opm/common/Exceptions.hpp>

#include <opm/material/densead/Evaluation.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/eos/CubicPlusAssociation.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace Opm
{

/*!
 * \ingroup ConstraintSolvers
 *
 * \brief Isothermal flash into up to three phases, aqueous, oleic and
 *        vapour, with the cubic-plus-association equation of state.
 *
 * One phase holds all the ions of a feed. It is the aqueous phase unless the
 * feed has too little water to make up most of the rest of it, as with
 * traces of water and ions in a gas.
 *
 * The phases are added one at a time. The feed, and then each split, is
 * tested for stability with trial phases without ions, and an unstable trial
 * becomes a new phase. A split is solved by successive substitution on the
 * multiphase Rachford-Rice function of M.L. Michelsen, Comput. Chem. Eng. 18
 * (1994) 545, whose minimum gives a zero fraction to a phase that vanishes,
 * and then by Newton's method on the Gibbs energy.
 *
 * The phase with the ions, or otherwise the phase with the most water, is
 * aqueous when water makes up more than half of it without the ions. Of two
 * other phases the denser is oleic; a single one is vapour above Li's
 * pseudo-critical temperature or above the pseudo-critical molar volume,
 * the sum of the critical volumes weighted by the mole fractions, and oleic
 * otherwise.
 */
template <class Scalar, int numComponents, class EOS = CubicPlusAssociation<Scalar, numComponents>>
class ThreePhasePTFlash
{
public:
    using ComponentVector = std::array<Scalar, numComponents>;

    static constexpr int numPhases = 3;
    static constexpr int oleicPhaseIdx = 0;
    static constexpr int vapourPhaseIdx = 1;
    static constexpr int aqueousPhaseIdx = 2;

    //! The component data that start the iterations and label the phases.
    struct Component
    {
        //! [kg/mol]
        Scalar molarMass {};
        //! [K]
        Scalar criticalTemperature {};
        //! [Pa]
        Scalar criticalPressure {};
        //! [m^3/mol]
        Scalar criticalVolume {};
        Scalar acentricFactor {};
    };

    struct Result
    {
        std::array<bool, numPhases> present {};
        //! The mole fractions of the phases, which sum to one.
        std::array<Scalar, numPhases> fractions {};
        std::array<ComponentVector, numPhases> compositions {};
        //! [m^3/mol], of the equation of state without volume translation.
        std::array<Scalar, numPhases> molarVolumes {};

        int numPresent() const
        {
            return static_cast<int>(std::count(present.begin(), present.end(), true));
        }
    };

    /*!
     * \param eos The equation of state, which must outlive the flash.
     * \param waterIdx The component that makes a phase aqueous.
     * \param tolerance The largest difference between phases in the logarithm
     *        of the fugacity of a component at convergence.
     */
    ThreePhasePTFlash(const EOS& eos,
                      const std::array<Component, numComponents>& components,
                      const unsigned waterIdx,
                      const Scalar tolerance = 1e-10)
        : eos_(eos)
        , components_(components)
        , waterIdx_(waterIdx)
        , tolerance_(tolerance)
    {
    }

    //! A split with the derivatives of its phase fractions and compositions.
    template <class Evaluation>
    struct Split
    {
        Result result;
        std::array<Evaluation, numPhases> fractions {};
        std::array<std::array<Evaluation, numComponents>, numPhases> compositions {};
    };

    /*!
     * \brief The stable split of a feed at temperature \p T [K] and pressure
     *        \p p [Pa].
     *
     * \param start The split of a nearby feed, such as the previous one of the
     *        same cell. With two or more phases it starts the iterations, and
     *        the stability tests then only look for the phases it lacks.
     *
     * When the split with ions does not converge, which happens when the
     * water of the feed is too little to keep them dissolved, the feed is
     * split without them and the ions join the phase with the most water.
     *
     * \throws NumericalProblem when the first split does not converge, or
     *         when three phases without an aqueous one are found.
     */
    Result solve(const Scalar T,
                 const Scalar p,
                 const ComponentVector& feed,
                 const Result* start = nullptr) const
    {
        return solution_(conditions_(T, p, feed), start).result;
    }

    /*!
     * \brief The stable split of a feed whose temperature, pressure and mole
     *        fractions carry derivatives.
     *
     * The phase fractions and compositions take their derivatives from the
     * conditions of equilibrium, equal fugacities and the material balance,
     * differentiated at the split. When the ions join a phase after the split
     * without them, the derivatives are those of that split with the ions
     * added. A phase that is not present has a zero fraction and composition.
     *
     * \copydetails solve(const Scalar, const Scalar, const ComponentVector&, const Result*)
     */
    template <class Evaluation>
    Split<Evaluation> solve(const Evaluation& T,
                            const Evaluation& p,
                            const std::array<Evaluation, numComponents>& feed,
                            const Result* start = nullptr) const
    {
        ComponentVector z {};
        Scalar total = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            z[i] = getValue(feed[i]);
            total += z[i];
        }
        const Conditions c = conditions_(getValue(T), getValue(p), z);
        const Solution solution = solution_(c, start);
        Split<Evaluation> split;
        split.result = solution.result;
        const auto d = solution.withoutIons
            ? withIonsSensitivities_(c, *solution.withoutIons, split.result)
            : sensitivities_(c, split.result);

        // The derivatives are those in the mole numbers of the feed, whose
        // total scales them.
        const auto chain = [&](const Scalar value, const Parameters& derivatives) {
            Evaluation result = derivatives[0] * p + derivatives[numComponents + 1] * T;
            for (int k = 0; k < numComponents; ++k) {
                result += derivatives[k + 1] / total * feed[k];
            }
            result.setValue(value);
            return result;
        };
        for (int j = 0; j < numPhases; ++j) {
            if (!split.result.present[j]) {
                split.fractions[j] = 0.0;
                split.compositions[j].fill(0.0);
                continue;
            }
            split.fractions[j] = chain(split.result.fractions[j], d.fractions[j]);
            for (int i = 0; i < numComponents; ++i) {
                split.compositions[j][i]
                    = chain(split.result.compositions[j][i], d.compositions[j][i]);
            }
        }
        return split;
    }

    //! The split of a feed whose temperature carries no derivatives.
    template <class Evaluation>
    Split<Evaluation> solve(const Scalar T,
                            const Evaluation& p,
                            const std::array<Evaluation, numComponents>& feed,
                            const Result* start = nullptr) const
    {
        return solve(Evaluation(T), p, feed, start);
    }

private:
    static constexpr int maxSubstitutions = 1000;
    static constexpr int maxNewtonIterations = 30;
    static constexpr int maxStabilityIterations = 200;
    static constexpr int maxFractionIterations = 100;
    //! The fugacity error below which successive substitution hands over to Newton.
    static constexpr Scalar newtonThreshold = 1e-5;
    //! The substitutions without progress after which Newton takes over.
    static constexpr int maxStalled = 5;
    //! The largest change in the logarithm of a mole number in a Newton step.
    static constexpr Scalar maxLogStep = 30.0;
    //! The phase fraction below which Newton drops a phase.
    static constexpr Scalar vanishingFraction = 1e-12;
    static constexpr Scalar stabilityTolerance = 1e-8;

    struct Conditions
    {
        Scalar T;
        Scalar p;
        ComponentVector z;
        //! The components present in the feed that are not ions.
        std::array<bool, numComponents> shared;
        bool hasIons;
    };

    struct Phase
    {
        Scalar fraction {};
        ComponentVector x {};
        ComponentVector lnPhi {};
        Scalar molarVolume {};
        bool holdsIons {false};
    };

    using Phases = std::vector<Phase>;

    //! The logarithms of the fugacities over the pressure, and their
    //! derivatives with respect to the mole numbers of the phase.
    struct Fugacities
    {
        ComponentVector lnf {};
        std::array<ComponentVector, numComponents> derivatives {};
        ComponentVector lnPhi {};
        Scalar molarVolume {};
    };

    //! Derivatives with respect to the pressure, then the mole number of each
    //! component of the feed, then the temperature.
    using Parameters = std::array<Scalar, numComponents + 2>;

    struct Sensitivities
    {
        std::array<Parameters, numPhases> fractions {};
        std::array<std::array<Parameters, numComponents>, numPhases> compositions {};
    };

    Conditions conditions_(const Scalar T, const Scalar p, const ComponentVector& feed) const
    {
        Conditions c {T, p, {}, {}, false};
        Scalar total = 0.0;
        for (const Scalar zi : feed) {
            if (!(zi >= 0.0)) {
                OPM_THROW_NOLOG(NumericalProblem,
                                "Three-phase flash: a negative mole fraction in the feed.");
            }
            total += zi;
        }
        if (!(total > 0.0)) {
            OPM_THROW_NOLOG(NumericalProblem, "Three-phase flash: an empty feed.");
        }
        for (int i = 0; i < numComponents; ++i) {
            c.z[i] = feed[i] / total;
            const bool ion = eos_.isIon(i);
            c.shared[i] = c.z[i] > 0.0 && !ion;
            c.hasIons = c.hasIons || (c.z[i] > 0.0 && ion);
        }
        if (c.hasIons && !(c.z[waterIdx_] > 0.0)) {
            OPM_THROW_NOLOG(NumericalProblem, "Three-phase flash: ions without water.");
        }
        return c;
    }

    Phase phase_(const Conditions& c,
                 const ComponentVector& x,
                 const Scalar fraction,
                 const bool holdsIons) const
    {
        Phase phase {fraction, x, {}, {}, holdsIons};
        updateProperties_(c, phase);
        return phase;
    }

    void updateProperties_(const Conditions& c, Phase& phase) const
    {
        const auto properties = eos_.phaseProperties(c.T, c.p, phase.x);
        phase.lnPhi = properties.lnFugacityCoefficients;
        phase.molarVolume = properties.molarVolume;
    }

    ComponentVector wilsonK_(const Conditions& c) const
    {
        ComponentVector K {};
        for (int i = 0; i < numComponents; ++i) {
            const auto& data = components_[i];
            K[i] = data.criticalPressure / c.p
                * std::exp(5.373 * (1.0 + data.acentricFactor)
                           * (1.0 - data.criticalTemperature / c.T));
        }
        return K;
    }

    static void normalise_(ComponentVector& x)
    {
        Scalar total = 0.0;
        for (const Scalar xi : x) {
            total += xi;
        }
        for (Scalar& xi : x) {
            xi /= total;
        }
    }

    //! An aqueous phase with the water and the ions, and a phase with the rest.
    Phases ionSplitStart_(const Conditions& c) const
    {
        const auto K = wilsonK_(c);
        ComponentVector aqueous {};
        ComponentVector other {};
        bool hasOther = false;
        for (int i = 0; i < numComponents; ++i) {
            if (!(c.z[i] > 0.0)) {
                continue;
            }
            if (eos_.isIon(i)) {
                aqueous[i] = c.z[i];
            } else if (i == static_cast<int>(waterIdx_)) {
                aqueous[i] = c.z[i];
                other[i] = c.z[i] * std::min(K[i], Scalar {1.0});
            } else {
                aqueous[i] = 1e-3 * c.z[i];
                other[i] = c.z[i];
                hasOther = true;
            }
        }
        if (!hasOther) {
            return {phase_(c, c.z, 1.0, true)};
        }
        normalise_(aqueous);
        normalise_(other);
        return {phase_(c, aqueous, 0.5, true), phase_(c, other, 0.5, false)};
    }

    Result solve_(const Conditions& c, const Result* start) const
    {
        Phases phases;
        if (start != nullptr) {
            try {
                phases = warmSplit_(c, *start);
            } catch (const NumericalProblem&) {
                phases.clear();
            }
        }
        if (phases.empty()) {
            if (c.hasIons) {
                phases = split_(c, ionSplitStart_(c));
            } else {
                phases = {phase_(c, c.z, 1.0, false)};
            }
        }
        while (static_cast<int>(phases.size()) < numPhases) {
            const auto trial = unstableTrial_(c, phases);
            if (!trial) {
                break;
            }
            // The search ends when a split does not gain the trial phase,
            // which happens when the fugacities are not the gradient of a
            // Gibbs energy, as with explicit site fractions. A split that
            // does not converge leaves the split before it, unless that is
            // the unstable feed.
            Phases larger = phases;
            larger.push_back(phase_(c, *trial, 0.0, false));
            try {
                larger = split_(c, std::move(larger));
            } catch (const NumericalProblem&) {
                if (phases.size() == 1) {
                    throw;
                }
                break;
            }
            const bool gained = larger.size() > phases.size();
            phases = std::move(larger);
            if (!gained) {
                break;
            }
        }
        return result_(c, phases);
    }

    //! The conditions of a feed with its ions left out.
    Conditions withoutIons_(const Conditions& c) const
    {
        Conditions free = c;
        Scalar total = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            if (eos_.isIon(i)) {
                free.z[i] = 0.0;
            }
            total += free.z[i];
        }
        for (Scalar& zi : free.z) {
            zi /= total;
        }
        free.hasIons = false;
        return free;
    }

    //! The phase that receives ions when the split contains none yet.
    int waterRichestSlot_(const Result& split) const
    {
        int host = -1;
        for (int slot = 0; slot < numPhases; ++slot) {
            if (split.present[slot]
                && (host < 0
                    || split.compositions[slot][waterIdx_] > split.compositions[host][waterIdx_])) {
                host = slot;
            }
        }
        return host;
    }

    //! The split of a feed without its ions, with the ions added to the phase
    //! with the most water.
    Result withIons_(const Conditions& c, Result split) const
    {
        Scalar ions = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            if (eos_.isIon(i)) {
                ions += c.z[i];
            }
        }
        const int host = waterRichestSlot_(split);
        for (int slot = 0; slot < numPhases; ++slot) {
            split.fractions[slot] *= 1.0 - ions;
        }
        ComponentVector moles {};
        for (int i = 0; i < numComponents; ++i) {
            moles[i] = eos_.isIon(i) ? c.z[i] : split.fractions[host] * split.compositions[host][i];
        }
        split.fractions[host] += ions;
        normalise_(moles);
        const Phase phase = phase_(c, moles, split.fractions[host], true);
        split.compositions[host] = phase.x;
        split.molarVolumes[host] = phase.molarVolume;
        return split;
    }

    //! A split, and the split without the ions when the ions joined it afterwards.
    struct Solution
    {
        Result result;
        std::optional<Result> withoutIons;
    };

    Solution solution_(const Conditions& c, const Result* start) const
    {
        if (!c.hasIons) {
            return {solve_(c, start), std::nullopt};
        }
        try {
            return {solve_(c, start), std::nullopt};
        } catch (const NumericalProblem&) {
            Result split = solve_(withoutIons_(c), nullptr);
            return {withIons_(c, split), std::move(split)};
        }
    }

    //! The split from the phases of a start that has two or more, or none when
    //! it has fewer or lacks the aqueous phase that the ions of the feed need.
    Phases warmSplit_(const Conditions& c, const Result& start) const
    {
        if (start.numPresent() < 2) {
            return {};
        }
        int ionSlot = -1;
        if (c.hasIons) {
            ionSlot = ionSlot_(start);
            if (ionSlot < 0 && start.present[aqueousPhaseIdx]) {
                ionSlot = aqueousPhaseIdx;
            }
            if (ionSlot < 0) {
                return {};
            }
        }
        Phases phases;
        for (int slot = 0; slot < numPhases; ++slot) {
            if (!start.present[slot]) {
                continue;
            }
            const bool holdsIons = slot == ionSlot;
            ComponentVector x {};
            for (int i = 0; i < numComponents; ++i) {
                if (c.shared[i]) {
                    // A component new to the feed starts as a trace.
                    x[i] = std::max(start.compositions[slot][i], Scalar {1e-30});
                } else if (holdsIons && c.z[i] > 0.0) {
                    x[i] = start.compositions[slot][i] > 0.0 ? start.compositions[slot][i] : c.z[i];
                }
            }
            normalise_(x);
            phases.push_back(phase_(c, x, start.fractions[slot], holdsIons));
        }
        return split_(c, std::move(phases));
    }

    //! The present slot of a split whose phase holds ions, or -1.
    int ionSlot_(const Result& result) const
    {
        for (int slot = 0; slot < numPhases; ++slot) {
            if (!result.present[slot]) {
                continue;
            }
            for (int i = 0; i < numComponents; ++i) {
                if (eos_.isIon(i) && result.compositions[slot][i] > 0.0) {
                    return slot;
                }
            }
        }
        return -1;
    }

    static int referencePhase_(const Phases& phases)
    {
        int reference = 0;
        for (int j = 0; j < static_cast<int>(phases.size()); ++j) {
            if (phases[j].holdsIons) {
                return j;
            }
            if (phases[j].fraction > phases[reference].fraction) {
                reference = j;
            }
        }
        return reference;
    }

    /*!
     * \brief The reciprocal fugacity coefficients, scaled for each component
     *        by the largest over the phases. A phase that cannot hold a
     *        component has zero.
     */
    std::vector<ComponentVector> reciprocalFugacityCoefficients_(const Conditions& c,
                                                                 const Phases& phases) const
    {
        const int m = static_cast<int>(phases.size());
        std::vector<ComponentVector> e(m, ComponentVector {});
        for (int i = 0; i < numComponents; ++i) {
            if (!(c.z[i] > 0.0)) {
                continue;
            }
            if (!c.shared[i]) {
                for (int j = 0; j < m; ++j) {
                    e[j][i] = phases[j].holdsIons ? 1.0 : 0.0;
                }
                continue;
            }
            Scalar smallest = std::numeric_limits<Scalar>::max();
            for (int j = 0; j < m; ++j) {
                smallest = std::min(smallest, phases[j].lnPhi[i]);
            }
            for (int j = 0; j < m; ++j) {
                e[j][i] = std::exp(smallest - phases[j].lnPhi[i]);
            }
        }
        return e;
    }

    /*!
     * \brief Minimise the function Q of Michelsen over the phase fractions,
     *        which stay non-negative.
     *
     * \f$Q(\beta) = \sum_j \beta_j - \sum_i z_i \ln \sum_j \beta_j e_{ij}\f$,
     * with \f$e_{ij}\f$ the reciprocal fugacity coefficient of component i in
     * phase j. At the minimum the compositions \f$x_{ij} = z_i e_{ij} / E_i\f$
     * sum to one in each phase with a positive fraction, and to at most one in
     * a phase with a zero fraction.
     */
    void updateFractions_(const Conditions& c,
                          const std::vector<ComponentVector>& e,
                          Phases& phases) const
    {
        const int m = static_cast<int>(phases.size());
        std::vector<Scalar> beta(m);
        Scalar total = 0.0;
        for (int j = 0; j < m; ++j) {
            beta[j] = std::max(phases[j].fraction, Scalar {0.0});
            total += beta[j];
        }
        if (!(total > 0.0)) {
            std::fill(beta.begin(), beta.end(), 1.0 / m);
        }

        const auto objective = [&](const std::vector<Scalar>& b) {
            Scalar q = 0.0;
            for (int j = 0; j < m; ++j) {
                q += b[j];
            }
            for (int i = 0; i < numComponents; ++i) {
                if (!(c.z[i] > 0.0)) {
                    continue;
                }
                Scalar E = 0.0;
                for (int j = 0; j < m; ++j) {
                    E += b[j] * e[j][i];
                }
                if (!(E > 0.0)) {
                    return std::numeric_limits<Scalar>::infinity();
                }
                q -= c.z[i] * std::log(E);
            }
            return q;
        };

        for (int iteration = 0; iteration < maxFractionIterations; ++iteration) {
            std::vector<Scalar> g(m, 1.0);
            std::vector<Scalar> H(m * m, 0.0);
            for (int i = 0; i < numComponents; ++i) {
                if (!(c.z[i] > 0.0)) {
                    continue;
                }
                Scalar E = 0.0;
                for (int j = 0; j < m; ++j) {
                    E += beta[j] * e[j][i];
                }
                for (int j = 0; j < m; ++j) {
                    g[j] -= c.z[i] * e[j][i] / E;
                    for (int k = 0; k < m; ++k) {
                        H[j * m + k] += c.z[i] * e[j][i] * e[k][i] / (E * E);
                    }
                }
            }

            std::vector<int> free;
            Scalar error = 0.0;
            for (int j = 0; j < m; ++j) {
                if (beta[j] > 0.0 || g[j] < 0.0) {
                    free.push_back(j);
                    error = std::max(error, std::abs(g[j]));
                }
            }
            if (error < 1e-14) {
                break;
            }

            const int n = static_cast<int>(free.size());
            std::vector<Scalar> A(n * n);
            std::vector<Scalar> step(n);
            for (int a = 0; a < n; ++a) {
                step[a] = -g[free[a]];
                for (int b = 0; b < n; ++b) {
                    A[a * n + b] = H[free[a] * m + free[b]];
                }
            }
            const bool newton = solveLinear_(A, step);
            const Scalar q0 = objective(beta);
            std::vector<Scalar> next(m);
            bool accepted = false;
            // The Newton direction, and the steepest descent when it fails.
            for (int attempt = newton ? 0 : 1; attempt < 2 && !accepted; ++attempt) {
                std::vector<Scalar> direction(m, 0.0);
                Scalar slope = 0.0;
                for (int a = 0; a < n; ++a) {
                    direction[free[a]] = attempt == 0 ? step[a] : -g[free[a]];
                    slope += g[free[a]] * direction[free[a]];
                }
                if (!(slope < 0.0)) {
                    continue;
                }
                // Backtrack along the projection onto non-negative fractions.
                Scalar alpha = 1.0;
                for (int halving = 0; halving < 60 && !accepted; ++halving, alpha *= 0.5) {
                    Scalar decrease = 0.0;
                    for (int j = 0; j < m; ++j) {
                        next[j] = std::max(beta[j] + alpha * direction[j], Scalar {0.0});
                        decrease += g[j] * (next[j] - beta[j]);
                    }
                    accepted = decrease < 0.0 && objective(next) <= q0 + 1e-4 * decrease;
                }
            }
            if (!accepted) {
                break;
            }
            beta = next;
        }

        for (int j = 0; j < m; ++j) {
            phases[j].fraction = beta[j];
        }
    }

    //! The compositions \f$x_{ij} = z_i e_{ij} / E_i\f$, normalised.
    void updateCompositions_(const Conditions& c,
                             const std::vector<ComponentVector>& e,
                             Phases& phases) const
    {
        const int m = static_cast<int>(phases.size());
        ComponentVector E {};
        for (int i = 0; i < numComponents; ++i) {
            for (int j = 0; j < m; ++j) {
                E[i] += phases[j].fraction * e[j][i];
            }
        }
        for (int j = 0; j < m; ++j) {
            for (int i = 0; i < numComponents; ++i) {
                phases[j].x[i] = E[i] > 0.0 ? c.z[i] * e[j][i] / E[i] : 0.0;
            }
            normalise_(phases[j].x);
            updateProperties_(c, phases[j]);
        }
    }

    //! The largest difference in the logarithm of a fugacity between phases
    //! with positive fractions.
    Scalar fugacityError_(const Conditions& c, const Phases& phases) const
    {
        const Phase& reference = phases[referencePhase_(phases)];
        Scalar error = 0.0;
        for (const auto& phase : phases) {
            if (!(phase.fraction > 0.0)) {
                continue;
            }
            for (int i = 0; i < numComponents; ++i) {
                if (!c.shared[i]) {
                    continue;
                }
                error = std::max(error,
                                 std::abs(std::log(phase.x[i]) + phase.lnPhi[i]
                                          - std::log(reference.x[i]) - reference.lnPhi[i]));
            }
        }
        return error;
    }

    Phases split_(const Conditions& c, Phases phases) const
    {
        Scalar newtonFrom = newtonThreshold;
        Scalar previous = std::numeric_limits<Scalar>::max();
        int stalled = 0;
        for (int iteration = 0; iteration < maxSubstitutions; ++iteration) {
            const auto e = reciprocalFugacityCoefficients_(c, phases);
            updateFractions_(c, e, phases);
            updateCompositions_(c, e, phases);
            const Scalar error = fugacityError_(c, phases);
            if (error < tolerance_) {
                std::erase_if(phases, [](const auto& phase) { return !(phase.fraction > 0.0); });
                if (phases.size() > 1) {
                    // Newton makes up the feed exactly.
                    newton_(c, phases);
                }
                return finish_(c, std::move(phases));
            }
            const bool allPresent
                = std::all_of(phases.begin(), phases.end(), [](const auto& phase) {
                      return phase.fraction > 0.0;
                  });
            // Substitution can cycle when a phase swings between holding a
            // component and not, so a stall also hands over to Newton.
            stalled = error < 0.9 * previous ? 0 : stalled + 1;
            previous = error;
            if (allPresent && (error < newtonFrom || (stalled > 0 && stalled % maxStalled == 0))) {
                if (newton_(c, phases)) {
                    return finish_(c, std::move(phases));
                }
                std::erase_if(phases, [](const auto& phase) {
                    return phase.fraction < vanishingFraction && !phase.holdsIons;
                });
                if (phases.size() == 1) {
                    return finish_(c, std::move(phases));
                }
                newtonFrom = std::min(newtonFrom, Scalar {0.1} * error);
            }
        }
        OPM_THROW_NOLOG(NumericalProblem,
                        fmt::format("Three-phase flash: no convergence for {} phases at "
                                    "T = {} K and p = {} Pa.",
                                    phases.size(),
                                    c.T,
                                    c.p));
    }

    //! The phases with positive fractions, with phases that coincide merged.
    Phases finish_(const Conditions& c, Phases phases) const
    {
        std::erase_if(phases, [](const auto& phase) { return !(phase.fraction > 0.0); });
        for (std::size_t a = 0; a < phases.size(); ++a) {
            for (std::size_t b = a + 1; b < phases.size();) {
                Scalar distance = 0.0;
                for (int i = 0; i < numComponents; ++i) {
                    if (c.shared[i]) {
                        const Scalar d = std::log(phases[a].x[i]) - std::log(phases[b].x[i]);
                        distance += d * d;
                    }
                }
                if (distance < 1e-10) {
                    const Scalar fraction = phases[a].fraction + phases[b].fraction;
                    for (int i = 0; i < numComponents; ++i) {
                        phases[a].x[i] = (phases[a].fraction * phases[a].x[i]
                                          + phases[b].fraction * phases[b].x[i])
                            / fraction;
                    }
                    phases[a].fraction = fraction;
                    phases[a].holdsIons = phases[a].holdsIons || phases[b].holdsIons;
                    updateProperties_(c, phases[a]);
                    phases.erase(phases.begin() + b);
                } else {
                    ++b;
                }
            }
        }
        if (phases.size() == 1) {
            return {phase_(c, c.z, 1.0, c.hasIons)};
        }
        Scalar total = 0.0;
        for (const auto& phase : phases) {
            total += phase.fraction;
        }
        for (auto& phase : phases) {
            phase.fraction /= total;
        }
        return phases;
    }

    Fugacities fugacities_(const Conditions& c, const ComponentVector& moles) const
    {
        using Eval = DenseAd::Evaluation<Scalar, numComponents>;
        std::array<Eval, numComponents> x;
        Eval total = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            x[i] = Eval::createVariable(moles[i], i);
            total += x[i];
        }
        for (auto& xi : x) {
            xi /= total;
        }
        const auto properties = eos_.phaseProperties(Eval(c.T), Eval(c.p), x);
        Fugacities result;
        result.molarVolume = properties.molarVolume.value();
        for (int i = 0; i < numComponents; ++i) {
            result.lnPhi[i] = properties.lnFugacityCoefficients[i].value();
            if (moles[i] > 0.0) {
                const Eval lnf = log(x[i]) + properties.lnFugacityCoefficients[i];
                result.lnf[i] = lnf.value();
                for (int k = 0; k < numComponents; ++k) {
                    result.derivatives[i][k] = lnf.derivative(k);
                }
            }
        }
        return result;
    }

    //! Log fugacity coefficients and derivatives of log fugacity with respect
    //! to phase mole numbers, pressure and temperature.
    struct FugacityDerivatives
    {
        ComponentVector lnPhi {};
        std::array<Parameters, numComponents> dlnf {};
    };

    FugacityDerivatives fugacityDerivatives_(const Conditions& c,
                                              const ComponentVector& moles) const
    {
        using Eval = DenseAd::Evaluation<Scalar, numComponents + 2>;
        std::array<Eval, numComponents> x;
        Eval total = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            x[i] = Eval::createVariable(moles[i], i);
            total += x[i];
        }
        for (auto& xi : x) {
            xi /= total;
        }
        const auto properties = eos_.phaseProperties(Eval::createVariable(c.T, numComponents + 1),
                                                     Eval::createVariable(c.p, numComponents),
                                                     x);
        FugacityDerivatives result;
        for (int i = 0; i < numComponents; ++i) {
            result.lnPhi[i] = properties.lnFugacityCoefficients[i].value();
            if (moles[i] > 0.0) {
                const Eval lnf = log(x[i]) + properties.lnFugacityCoefficients[i];
                for (int k = 0; k <= numComponents + 1; ++k) {
                    result.dlnf[i][k] = lnf.derivative(k);
                }
            }
        }
        return result;
    }

    /*!
     * \brief The derivatives of the phase fractions and compositions of a
     *        split with respect to the pressure, the feed and the temperature.
     *
     * The mole numbers \f$n_{ij}\f$ of the components shared between the
     * phases satisfy equal fugacities, \f$\ln f_{ij} = \ln f_{ir}\f$ for every
     * phase j other than a reference r, and \f$\sum_j n_{ij} = z_i\f$; the
     * aqueous phase holds the ions, \f$n_{ij} = z_i\f$. Differentiating these
     * in the logarithms of the mole numbers gives a linear system for each
     * parameter.
     */
    Sensitivities sensitivities_(const Conditions& c, const Result& result) const
    {
        constexpr int numParameters = numComponents + 2;
        constexpr int temperatureParameter = numComponents + 1;
        std::vector<int> slots;
        for (int j = 0; j < numPhases; ++j) {
            if (result.present[j]) {
                slots.push_back(j);
            }
        }
        const int m = static_cast<int>(slots.size());
        std::vector<ComponentVector> moles(m);
        std::vector<std::array<Parameters, numComponents>> dn(m);
        const int ionSlot = c.hasIons ? ionSlot_(result) : waterRichestSlot_(result);
        int ionPhase = -1;
        for (int a = 0; a < m; ++a) {
            for (int i = 0; i < numComponents; ++i) {
                moles[a][i] = result.fractions[slots[a]] * result.compositions[slots[a]][i];
            }
            if (slots[a] == ionSlot) {
                ionPhase = a;
            }
        }
        for (int i = 0; i < numComponents; ++i) {
            if (eos_.isIon(i)) {
                moles[ionPhase][i] = c.z[i];
                dn[ionPhase][i][1 + i] = 1.0;
            } else if (m == 1) {
                dn[0][i][1 + i] = 1.0;
            }
        }

        if (m > 1) {
            std::vector<int> shared;
            for (int i = 0; i < numComponents; ++i) {
                if (c.shared[i]) {
                    shared.push_back(i);
                }
            }
            const int s = static_cast<int>(shared.size());
            const int size = s * m;
            std::vector<FugacityDerivatives> f(m);
            for (int a = 0; a < m; ++a) {
                f[a] = fugacityDerivatives_(c, moles[a]);
            }
            // At zero feed the log mole number is undefined. In the limit
            // of infinite dilution, equal fugacities distribute the first
            // mole in proportion to the phase fraction divided by phi.
            for (int i = 0; i < numComponents; ++i) {
                if (c.shared[i] || eos_.isIon(i)) {
                    continue;
                }
                Scalar smallest = f[0].lnPhi[i];
                for (int a = 1; a < m; ++a) {
                    smallest = std::min(smallest, f[a].lnPhi[i]);
                }
                Scalar sum = 0.0;
                for (int a = 0; a < m; ++a) {
                    dn[a][i][1 + i]
                        = result.fractions[slots[a]] * std::exp(smallest - f[a].lnPhi[i]);
                    sum += dn[a][i][1 + i];
                }
                for (int a = 0; a < m; ++a) {
                    dn[a][i][1 + i] /= sum;
                }
            }
            // The unknown a * s + b is the logarithm of the mole number of
            // component shared[b] in phase a; phase 0 is the reference.
            std::vector<Scalar> J(size * size, 0.0);
            std::vector<Scalar> rhs(size * numParameters, 0.0);
            int row = 0;
            for (int b = 0; b < s; ++b) {
                const int i = shared[b];
                for (int a = 1; a < m; ++a, ++row) {
                    for (int bb = 0; bb < s; ++bb) {
                        const int k = shared[bb];
                        J[row * size + a * s + bb] += f[a].dlnf[i][k] * moles[a][k];
                        J[row * size + bb] -= f[0].dlnf[i][k] * moles[0][k];
                    }
                    rhs[row * numParameters]
                        = f[0].dlnf[i][numComponents] - f[a].dlnf[i][numComponents];
                    rhs[row * numParameters + temperatureParameter]
                        = f[0].dlnf[i][numComponents + 1] - f[a].dlnf[i][numComponents + 1];
                    for (int k = 0; k < numComponents; ++k) {
                        if (!c.shared[k]) {
                            rhs[row * numParameters + 1 + k] = f[0].dlnf[i][k] * dn[0][k][1 + k]
                                - f[a].dlnf[i][k] * dn[a][k][1 + k];
                        }
                    }
                }
            }
            for (int b = 0; b < s; ++b, ++row) {
                const int i = shared[b];
                for (int a = 0; a < m; ++a) {
                    J[row * size + a * s + b] = moles[a][i];
                }
                rhs[row * numParameters + 1 + i] = 1.0;
            }
            if (!solveLinear_(J, rhs, numParameters)) {
                OPM_THROW_NOLOG(NumericalProblem,
                                fmt::format("Three-phase flash: singular conditions of "
                                            "equilibrium at T = {} K and p = {} Pa.",
                                            c.T,
                                            c.p));
            }
            for (int a = 0; a < m; ++a) {
                for (int b = 0; b < s; ++b) {
                    const int i = shared[b];
                    for (int q = 0; q < numParameters; ++q) {
                        dn[a][i][q] = moles[a][i] * rhs[(a * s + b) * numParameters + q];
                    }
                }
            }
        }

        // The fractions of the phases are those of the total moles.
        Scalar total = 0.0;
        for (const Scalar zi : c.z) {
            total += zi;
        }
        Sensitivities d;
        for (int a = 0; a < m; ++a) {
            Scalar phaseMoles = 0.0;
            Parameters dPhaseMoles {};
            for (int i = 0; i < numComponents; ++i) {
                phaseMoles += moles[a][i];
                for (int q = 0; q < numParameters; ++q) {
                    dPhaseMoles[q] += dn[a][i][q];
                }
            }
            const int slot = slots[a];
            for (int q = 0; q < numParameters; ++q) {
                const Scalar dTotal = q > 0 && q < temperatureParameter ? 1.0 : 0.0;
                d.fractions[slot][q] = (dPhaseMoles[q] - phaseMoles / total * dTotal) / total;
                for (int i = 0; i < numComponents; ++i) {
                    d.compositions[slot][i][q]
                        = (dn[a][i][q] - moles[a][i] / phaseMoles * dPhaseMoles[q]) / phaseMoles;
                }
            }
        }
        return d;
    }

    /*!
     * \brief The derivatives of a split whose ions joined the phase with the
     *        most water of the split without them.
     *
     * The phases of the split without the ions keep their compositions, and
     * their amounts follow the mole numbers of the components that are not
     * ions. The ions add to the amount and the composition of their phase.
     */
    Sensitivities withIonsSensitivities_(const Conditions& c,
                                         const Result& withoutIons,
                                         const Result& result) const
    {
        constexpr int numParameters = std::tuple_size_v<Parameters>;
        const Sensitivities free = sensitivities_(withoutIons_(c), withoutIons);
        Scalar total = 0.0;
        Scalar freeTotal = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            total += c.z[i];
            if (!eos_.isIon(i)) {
                freeTotal += c.z[i];
            }
        }
        // Those of the split without the ions are in the mole numbers of its
        // own feed, which totals one.
        const auto scaled = [&](Parameters derivatives) {
            for (int k = 0; k < numComponents; ++k) {
                derivatives[1 + k] = eos_.isIon(k) ? 0.0 : derivatives[1 + k] / freeTotal;
            }
            return derivatives;
        };
        const auto isFeed = [](const int q) { return q > 0 && q <= numComponents; };
        const int host = ionSlot_(result);
        Sensitivities d;
        for (int j = 0; j < numPhases; ++j) {
            if (!result.present[j]) {
                continue;
            }
            // The moles of the phase without the ions, and with them.
            const Scalar freeMoles = withoutIons.fractions[j] * freeTotal;
            const Scalar moles = result.fractions[j] * total;
            const Parameters dFraction = scaled(free.fractions[j]);
            Parameters dFreeMoles {};
            Parameters dMoles {};
            for (int q = 0; q < numParameters; ++q) {
                const bool ion = isFeed(q) && eos_.isIon(q - 1);
                dFreeMoles[q] = dFraction[q] * freeTotal
                    + (isFeed(q) && !ion ? withoutIons.fractions[j] : 0.0);
                dMoles[q] = dFreeMoles[q] + (j == host && ion ? 1.0 : 0.0);
                d.fractions[j][q] = (dMoles[q] - (isFeed(q) ? result.fractions[j] : 0.0)) / total;
            }
            for (int i = 0; i < numComponents; ++i) {
                const Parameters dx = scaled(free.compositions[j][i]);
                if (j != host) {
                    d.compositions[j][i] = dx;
                    continue;
                }
                for (int q = 0; q < numParameters; ++q) {
                    const Scalar dn = eos_.isIon(i)
                        ? (q == 1 + i ? 1.0 : 0.0)
                        : dFreeMoles[q] * withoutIons.compositions[j][i] + freeMoles * dx[q];
                    d.compositions[j][i][q] = (dn - result.compositions[j][i] * dMoles[q]) / moles;
                }
            }
        }
        return d;
    }

    /*!
     * \brief Newton's method on the Gibbs energy, with the logarithms of the
     *        mole numbers as unknowns.
     *
     * The phase that holds most of a component takes the rest of it, so the
     * unknowns are the mole numbers of the component in the other phases. The
     * ions stay in their phase. The gradient of \f$G / RT\f$ in the mole
     * numbers is the difference \f$R\f$ in the logarithm of the fugacity from
     * the reference. The Newton step in the mole numbers, with a shift that
     * makes the Hessian positive definite, is taken as a step in their
     * logarithms, so that they stay positive, and it decreases the Gibbs
     * energy.
     *
     * \return Whether it converged. The phases move to the last state
     *         reached, which drops a phase whose fraction vanishes.
     */
    bool newton_(const Conditions& c, Phases& phases) const
    {
        const int m = static_cast<int>(phases.size());
        std::vector<ComponentVector> moles(m);
        for (int j = 0; j < m; ++j) {
            for (int i = 0; i < numComponents; ++i) {
                if (c.shared[i]) {
                    moles[j][i] = phases[j].fraction * phases[j].x[i];
                } else {
                    moles[j][i] = phases[j].holdsIons ? c.z[i] : 0.0;
                }
            }
        }

        std::array<int, numComponents> reference {};
        std::vector<std::pair<int, int>> unknowns;
        // The reference takes the rest of each component; false when it is not positive.
        const auto close = [&](std::vector<ComponentVector>& n) {
            for (int i = 0; i < numComponents; ++i) {
                if (!c.shared[i]) {
                    continue;
                }
                Scalar rest = c.z[i];
                for (int j = 0; j < m; ++j) {
                    if (j != reference[i]) {
                        rest -= n[j][i];
                    }
                }
                if (!(rest > 0.0)) {
                    return false;
                }
                n[reference[i]][i] = rest;
            }
            return true;
        };
        const auto residuals
            = [&](const std::vector<Fugacities>& f, std::vector<Scalar>& residual) {
                  Scalar norm = 0.0;
                  for (std::size_t a = 0; a < unknowns.size(); ++a) {
                      const auto [j, i] = unknowns[a];
                      residual[a] = f[j].lnf[i] - f[reference[i]].lnf[i];
                      norm += residual[a] * residual[a];
                  }
                  return norm;
              };
        const auto gibbs
            = [&](const std::vector<ComponentVector>& n, const std::vector<Fugacities>& f) {
                  Scalar G = 0.0;
                  for (int j = 0; j < m; ++j) {
                      for (int i = 0; i < numComponents; ++i) {
                          if (n[j][i] > 0.0) {
                              G += n[j][i] * f[j].lnf[i];
                          }
                      }
                  }
                  return G;
              };
        const auto accept = [&](const std::vector<Fugacities>& f) {
            for (int j = 0; j < m; ++j) {
                Scalar total = 0.0;
                for (const Scalar n : moles[j]) {
                    total += n;
                }
                phases[j].fraction = total;
                for (int i = 0; i < numComponents; ++i) {
                    phases[j].x[i] = moles[j][i] / total;
                }
                phases[j].lnPhi = f[j].lnPhi;
                phases[j].molarVolume = f[j].molarVolume;
            }
        };

        const auto chooseReferences = [&]() {
            unknowns.clear();
            for (int i = 0; i < numComponents; ++i) {
                if (!c.shared[i]) {
                    continue;
                }
                for (int j = 0; j < m; ++j) {
                    if (moles[j][i] > moles[reference[i]][i]) {
                        reference[i] = j;
                    }
                }
                for (int j = 0; j < m; ++j) {
                    if (j != reference[i]) {
                        unknowns.emplace_back(j, i);
                    }
                }
            }
        };

        // Make up the feed exactly from the start.
        chooseReferences();
        close(moles);
        std::vector<Fugacities> f(m);
        for (int j = 0; j < m; ++j) {
            f[j] = fugacities_(c, moles[j]);
        }
        for (int iteration = 0; iteration < maxNewtonIterations; ++iteration) {
            chooseReferences();
            const int size = static_cast<int>(unknowns.size());
            std::vector<Scalar> residual(size);
            const Scalar norm = residuals(f, residual);
            Scalar error = 0.0;
            for (const Scalar r : residual) {
                error = std::max(error, std::abs(r));
            }
            if (error < tolerance_) {
                accept(f);
                return true;
            }
            for (int j = 0; j < m; ++j) {
                Scalar total = 0.0;
                for (const Scalar n : moles[j]) {
                    total += n;
                }
                if (total < vanishingFraction && !phases[j].holdsIons) {
                    accept(f);
                    return false;
                }
            }

            // The Hessian in the mole numbers, with n_lc taken from the
            // reference of component c.
            std::vector<Scalar> H(size * size);
            std::vector<Scalar> scale(size);
            for (int a = 0; a < size; ++a) {
                const auto [k, i] = unknowns[a];
                const int ri = reference[i];
                for (int b = 0; b < size; ++b) {
                    const auto [l, cc] = unknowns[b];
                    const int rc = reference[cc];
                    const Scalar dk = (k == l ? 1.0 : 0.0) - (k == rc ? 1.0 : 0.0);
                    const Scalar dr = (ri == l ? 1.0 : 0.0) - (ri == rc ? 1.0 : 0.0);
                    H[a * size + b] = dk * f[k].derivatives[i][cc] - dr * f[ri].derivatives[i][cc];
                }
            }
            for (int a = 0; a < size; ++a) {
                const Scalar diagonal = std::abs(H[a * size + a]);
                scale[a] = 1.0 / std::sqrt(std::max(diagonal, std::numeric_limits<Scalar>::min()));
            }
            std::vector<Scalar> L(size * size);
            bool factored = false;
            for (Scalar shift = 0.0; !factored && shift < 1e3;
                 shift = shift > 0.0 ? 10 * shift : 1e-10) {
                for (int a = 0; a < size; ++a) {
                    for (int b = 0; b < size; ++b) {
                        L[a * size + b]
                            = 0.5 * (H[a * size + b] + H[b * size + a]) * scale[a] * scale[b];
                    }
                    L[a * size + a] += shift;
                }
                factored = cholesky_(L, size);
            }
            if (!factored) {
                accept(f);
                return false;
            }
            // The step in the mole numbers, taken as a step in their logarithms.
            std::vector<Scalar> step(size);
            for (int a = 0; a < size; ++a) {
                step[a] = -scale[a] * residual[a];
            }
            choleskySolve_(L, step);
            Scalar slope = 0.0;
            Scalar alpha = 1.0;
            for (int a = 0; a < size; ++a) {
                const auto [k, i] = unknowns[a];
                step[a] *= scale[a];
                slope += residual[a] * step[a];
                step[a] /= moles[k][i];
                alpha = std::min(alpha, maxLogStep / std::abs(step[a]));
            }

            // A step that decreases G, or else one that decreases the
            // residual: near convergence the change in G is below its
            // rounding error, and with explicit site fractions the
            // fugacities are not exactly the gradient of G.
            const Scalar G = gibbs(moles, f);
            std::vector<ComponentVector> next = moles;
            std::vector<Fugacities> nextF(m);
            std::vector<Scalar> nextResidual(size);
            bool accepted = false;
            for (int criterion = 0; criterion < 2 && !accepted; ++criterion) {
                Scalar length = alpha;
                for (int halving = 0; halving < 40; ++halving, length *= 0.5) {
                    for (int a = 0; a < size; ++a) {
                        const auto [j, i] = unknowns[a];
                        next[j][i] = moles[j][i] * std::exp(length * step[a]);
                    }
                    if (!close(next)) {
                        continue;
                    }
                    for (int j = 0; j < m; ++j) {
                        nextF[j] = fugacities_(c, next[j]);
                    }
                    if (criterion == 0) {
                        const Scalar nextG = gibbs(next, nextF);
                        accepted = nextG <= G + 1e-4 * length * slope;
                        if (!accepted && nextG - G <= 1e-12 * std::abs(G)) {
                            break;
                        }
                    } else {
                        accepted = residuals(nextF, nextResidual) < norm;
                    }
                    if (accepted) {
                        moles = next;
                        f = nextF;
                        break;
                    }
                }
            }
            if (!accepted) {
                accept(f);
                return false;
            }
        }
        accept(f);
        return false;
    }

    //! Factor a symmetric positive definite matrix as L L^T, in place in the
    //! lower triangle.
    static bool cholesky_(std::vector<Scalar>& A, const int n)
    {
        for (int j = 0; j < n; ++j) {
            Scalar d = A[j * n + j];
            for (int k = 0; k < j; ++k) {
                d -= A[j * n + k] * A[j * n + k];
            }
            if (!(d > 0.0)) {
                return false;
            }
            d = std::sqrt(d);
            A[j * n + j] = d;
            for (int i = j + 1; i < n; ++i) {
                Scalar v = A[i * n + j];
                for (int k = 0; k < j; ++k) {
                    v -= A[i * n + k] * A[j * n + k];
                }
                A[i * n + j] = v / d;
            }
        }
        return true;
    }

    static void choleskySolve_(const std::vector<Scalar>& L, std::vector<Scalar>& b)
    {
        const int n = static_cast<int>(b.size());
        for (int i = 0; i < n; ++i) {
            for (int k = 0; k < i; ++k) {
                b[i] -= L[i * n + k] * b[k];
            }
            b[i] /= L[i * n + i];
        }
        for (int i = n - 1; i >= 0; --i) {
            for (int k = i + 1; k < n; ++k) {
                b[i] -= L[k * n + i] * b[k];
            }
            b[i] /= L[i * n + i];
        }
    }

    //! Solve A X = B in place by Gaussian elimination with partial pivoting,
    //! for the \p columns columns of B, stored by rows.
    static bool solveLinear_(std::vector<Scalar>& A, std::vector<Scalar>& B, const int columns = 1)
    {
        const int n = static_cast<int>(B.size()) / columns;
        for (int col = 0; col < n; ++col) {
            int pivot = col;
            for (int row = col + 1; row < n; ++row) {
                if (std::abs(A[row * n + col]) > std::abs(A[pivot * n + col])) {
                    pivot = row;
                }
            }
            if (!(std::abs(A[pivot * n + col]) > 0.0)) {
                return false;
            }
            if (pivot != col) {
                for (int k = 0; k < n; ++k) {
                    std::swap(A[col * n + k], A[pivot * n + k]);
                }
                for (int q = 0; q < columns; ++q) {
                    std::swap(B[col * columns + q], B[pivot * columns + q]);
                }
            }
            for (int row = col + 1; row < n; ++row) {
                const Scalar factor = A[row * n + col] / A[col * n + col];
                for (int k = col; k < n; ++k) {
                    A[row * n + k] -= factor * A[col * n + k];
                }
                for (int q = 0; q < columns; ++q) {
                    B[row * columns + q] -= factor * B[col * columns + q];
                }
            }
        }
        for (int row = n - 1; row >= 0; --row) {
            for (int q = 0; q < columns; ++q) {
                for (int k = row + 1; k < n; ++k) {
                    B[row * columns + q] -= A[row * n + k] * B[k * columns + q];
                }
                B[row * columns + q] /= A[row * n + row];
            }
        }
        return std::all_of(B.begin(), B.end(), [](const Scalar v) { return std::isfinite(v); });
    }

    //! Trial compositions from Wilson's ratios on the feed, and one rich in
    //! each component.
    std::vector<ComponentVector> trialStarts_(const Conditions& c) const
    {
        const auto K = wilsonK_(c);
        std::vector<ComponentVector> starts(2, ComponentVector {});
        for (int i = 0; i < numComponents; ++i) {
            if (c.shared[i]) {
                starts[0][i] = c.z[i] * K[i];
                starts[1][i] = c.z[i] / K[i];
            }
        }
        for (int i = 0; i < numComponents; ++i) {
            if (!c.shared[i]) {
                continue;
            }
            ComponentVector rich {};
            for (int k = 0; k < numComponents; ++k) {
                if (c.shared[k]) {
                    rich[k] = k == i ? 1.0 : 1e-3;
                }
            }
            starts.push_back(rich);
        }
        for (auto& start : starts) {
            normalise_(start);
        }
        return starts;
    }

    /*!
     * \brief A trial phase without ions on which the tangent-plane distance
     *        to the phases is negative, if there is one.
     *
     * Successive substitution decreases the modified tangent-plane distance
     * of M.L. Michelsen, Fluid Phase Equilib. 9 (1982) 1,
     * \f$tm = 1 + \sum_i W_i (\ln W_i + \ln \varphi_i(w) - d_i - 1)\f$, whose
     * negative values mark instability.
     */
    std::optional<ComponentVector> unstableTrial_(const Conditions& c, const Phases& phases) const
    {
        const Phase& reference = phases[referencePhase_(phases)];
        ComponentVector d {};
        for (int i = 0; i < numComponents; ++i) {
            if (c.shared[i]) {
                d[i] = std::log(reference.x[i]) + reference.lnPhi[i];
            }
        }

        std::optional<ComponentVector> best;
        Scalar lowest = -stabilityTolerance;
        for (const auto& start : trialStarts_(c)) {
            ComponentVector W = start;
            Scalar tm = 0.0;
            ComponentVector w {};
            for (int iteration = 0; iteration < maxStabilityIterations; ++iteration) {
                w = W;
                normalise_(w);
                const auto properties = eos_.phaseProperties(c.T, c.p, w);
                tm = 1.0;
                Scalar change = 0.0;
                ComponentVector next {};
                for (int i = 0; i < numComponents; ++i) {
                    if (!c.shared[i]) {
                        continue;
                    }
                    const Scalar lnPhi = properties.lnFugacityCoefficients[i];
                    tm += W[i] * (std::log(W[i]) + lnPhi - d[i] - 1.0);
                    next[i] = std::exp(d[i] - lnPhi);
                    change = std::max(change, std::abs(std::log(next[i]) - std::log(W[i])));
                }
                W = next;
                if (change < 1e-10 || isPhase_(c, W, phases)) {
                    break;
                }
            }
            if (tm < lowest) {
                lowest = tm;
                w = W;
                normalise_(w);
                best = w;
            }
        }
        return best;
    }

    //! Whether a trial has the composition of one of the phases.
    static bool isPhase_(const Conditions& c, const ComponentVector& W, const Phases& phases)
    {
        Scalar total = 0.0;
        for (const Scalar Wi : W) {
            total += Wi;
        }
        return std::any_of(phases.begin(), phases.end(), [&](const auto& phase) {
            for (int i = 0; i < numComponents; ++i) {
                if (c.shared[i] && std::abs(std::log(W[i] / total) - std::log(phase.x[i])) > 1e-6) {
                    return false;
                }
            }
            return true;
        });
    }

    Scalar massDensity_(const Phase& phase) const
    {
        Scalar molarMass = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            molarMass += phase.x[i] * components_[i].molarMass;
        }
        return molarMass / phase.molarVolume;
    }

    bool isVapour_(const Conditions& c, const Phase& phase) const
    {
        Scalar amount = 0.0;
        Scalar volume = 0.0;
        Scalar weightedTemperature = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            if (eos_.isIon(i)) {
                continue;
            }
            const Scalar share = phase.x[i] * components_[i].criticalVolume;
            amount += phase.x[i];
            volume += share;
            weightedTemperature += share * components_[i].criticalTemperature;
        }
        return c.T > weightedTemperature / volume || phase.molarVolume > volume / amount;
    }

    //! The mole fraction of water in a phase without its ions.
    Scalar waterShare_(const Phase& phase) const
    {
        Scalar ions = 0.0;
        for (int i = 0; i < numComponents; ++i) {
            if (eos_.isIon(i)) {
                ions += phase.x[i];
            }
        }
        return phase.x[waterIdx_] / (1.0 - ions);
    }

    Result result_(const Conditions& c, const Phases& phases) const
    {
        int aqueous = -1;
        Scalar water = 0.5;
        for (int j = 0; j < static_cast<int>(phases.size()); ++j) {
            const Scalar share = waterShare_(phases[j]);
            if (phases[j].holdsIons && share > 0.5) {
                aqueous = j;
                break;
            }
            if (share > water) {
                water = share;
                aqueous = j;
            }
        }
        std::vector<int> others;
        for (int j = 0; j < static_cast<int>(phases.size()); ++j) {
            if (j != aqueous) {
                others.push_back(j);
            }
        }

        Result result;
        const auto put = [&](const int slot, const Phase& phase) {
            result.present[slot] = true;
            result.fractions[slot] = phase.fraction;
            result.compositions[slot] = phase.x;
            result.molarVolumes[slot] = phase.molarVolume;
        };
        if (aqueous >= 0) {
            put(aqueousPhaseIdx, phases[aqueous]);
        }
        if (others.size() == 1) {
            put(isVapour_(c, phases[others[0]]) ? vapourPhaseIdx : oleicPhaseIdx,
                phases[others[0]]);
        } else if (others.size() == 2) {
            const bool firstDenser
                = massDensity_(phases[others[0]]) > massDensity_(phases[others[1]]);
            put(oleicPhaseIdx, phases[others[firstDenser ? 0 : 1]]);
            put(vapourPhaseIdx, phases[others[firstDenser ? 1 : 0]]);
        } else if (others.size() > 2) {
            OPM_THROW_NOLOG(NumericalProblem,
                            fmt::format("Three-phase flash: three phases without an aqueous "
                                        "one at T = {} K and p = {} Pa.",
                                        c.T,
                                        c.p));
        }
        return result;
    }

    const EOS& eos_;
    std::array<Component, numComponents> components_;
    unsigned waterIdx_;
    Scalar tolerance_;
};

} // namespace Opm

#endif // OPM_THREE_PHASE_PT_FLASH_HPP
