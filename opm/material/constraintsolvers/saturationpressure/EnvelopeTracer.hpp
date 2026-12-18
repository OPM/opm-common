// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 SINTEF Digital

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
 * \copydoc Opm::SaturationPressureDetail::EnvelopeTracer
 */
#ifndef OPM_SATURATION_PRESSURE_ENVELOPE_TRACER_HPP
#define OPM_SATURATION_PRESSURE_ENVELOPE_TRACER_HPP

#include <opm/material/constraintsolvers/saturationpressure/Common.hpp>
#include <opm/material/constraintsolvers/saturationpressure/StationaryTrial.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace Opm::SaturationPressureDetail {

/*!
 * \brief Continuation along a two-phase interval of a fixed composition z,
 *        from one saturation boundary to the other.
 */
template <class Scalar, class FluidSystem>
class EnvelopeTracer : private Common<Scalar, FluidSystem>
{
    using Base = Common<Scalar, FluidSystem>;
    using typename Base::FluidState;
    using typename Base::ParameterCache;
    using typename Base::CompVec;
    using typename Base::SaturationPoint;
    using typename Base::Stability;
    using Base::numComponents;
    using Base::oilPhaseIdx;
    using Base::gasPhaseIdx;
    using Base::boundaryPressureTolerance;
    using Base::boundaryResidualTolerance;
    using Base::distinctCompositionDistance;
    using Base::stabilityTolerance;
    using Base::positiveFinite;
    using Base::normalized;
    using Base::feedState;
    using Base::setPressure;
    using Base::trialAmounts;
    using Base::compositionDistance;
    using Base::isVapourLike;
    using Base::physicalRoots;
    using Base::wilsonKp;
    using Base::wilsonK;
    using Trial = StationaryTrial<Scalar, FluidSystem>;

public:
    EnvelopeTracer(const CompVec& z, const Scalar temp, const unsigned eosRegionIdx)
        : feed_(feedState(z, temp, eosRegionIdx))
        , z_(z)
        , Kp_(wilsonKp(temp, FluidSystem::eosRegion(eosRegionIdx)))
    {}

    /*!
     * \brief Follow a connected two-phase interval from one known boundary to
     *        the other.
     *
     * Starting a small distance inside the seed boundary, the trace walks in
     * \f$q=\ln p\f$, carries the trial amounts between pressures, and grows
     * the step until residual_() brackets the other boundary with
     * \f$F\leq0\f$. refineBracket_() then solves \f$F=0\f$. If the walk
     * stalls, probePastGap_() looks for the next evaluable point while
     * keeping the last inside point.
     *
     * A nontrivial branch need not change sign before it ends. Where the
     * interval closes at a critical point the incipient phase merges with the
     * known one and the trial ceases to exist, so no step ever lands outside.
     * The walk then contracts onto the boundary instead of bracketing it, and
     * a residual already within tolerance is certified where it stands.
     *
     * From a lower dew seed the trace walks upward: an upper dew point is
     * returned, whereas a bubble boundary confirms that the seed was the only
     * dew point. From a bubble seed it walks downward and accepts only a dew
     * boundary.
     *
     * \param[in] seed The known boundary and its equilibrium composition.
     * \param[in] fromBubble Whether the seed is a bubble rather than dew point.
     * \return the dew point with its incipient liquid, if continuation found
     *         and certified one.
     */
    std::optional<SaturationPoint> dewPoint(const SaturationPoint& seed,
                                            const bool fromBubble) const
    {
        const Scalar dir = fromBubble ? Scalar{-1} : Scalar{1};
        Scalar step = initialWalkStep_;
        const auto entry = enterEnvelope_(seed, dir, step);
        if (!entry) {
            return std::nullopt;
        }

        // With the 0.1 maximum step, 400 steps can span 40 units in ln(p),
        // including a high-pressure seed and a sub-bar dew point.
        int budget = 400;
        TracePoint inside = *entry;
        auto outside = walk_(dir, budget, inside, step);
        while (!outside && step < boundaryPressureTolerance) {
            if (std::abs(inside.f) < boundaryResidualTolerance) {
                if (auto point = dewPointAt_(inside, seed, fromBubble)) {
                    return point;
                }
            }
            const auto next = probePastGap_(inside, dir);
            if (!next) {
                return std::nullopt;
            }
            if (next->f <= 0.0) {
                outside = next;
            }
            else {
                inside = *next;
                step = initialWalkStep_;
                outside = walk_(dir, budget, inside, step);
            }
        }
        if (!outside) {
            return std::nullopt;
        }
        const auto end = refineBracket_(inside, *outside);
        return end ? dewPointAt_(*end, seed, fromBubble) : std::nullopt;
    }

private:
    // A converged point of the trace: q = ln p, the residual F there, and
    // the trial amounts Y of the largest residual, with sum_i Y_i = exp(F).
    struct TracePoint
    {
        Scalar lnp;
        Scalar f;
        CompVec Y;
    };

    // A certified boundary of the traced envelope, and its kind.
    struct EnvelopeBoundary
    {
        SaturationPoint point;
        bool bubble;
    };

    // The phase whose EOS root has the lower molar Gibbs energy for z, from
    // the sign of sum_i z_i ln(phi_i^L / phi_i^V).
    static std::optional<unsigned> lowerGibbsPhase_(const FluidState& fs, const CompVec& z)
    {
        ParameterCache cache(fs.eosRegionIndex());
        cache.updatePhase(fs, oilPhaseIdx);
        cache.updatePhase(fs, gasPhaseIdx);
        if (!resolvableRoot(fs, cache, oilPhaseIdx) || !resolvableRoot(fs, cache, gasPhaseIdx)) {
            return std::nullopt;
        }
        Scalar gibbsDifference = 0.0;
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] > 0.0) {
                gibbsDifference += z[c] * std::log(
                    FluidSystem::fugacityCoefficient(fs, cache, oilPhaseIdx, c)
                    / FluidSystem::fugacityCoefficient(fs, cache, gasPhaseIdx, c));
            }
        }
        if (!std::isfinite(gibbsDifference)) {
            return std::nullopt;
        }
        return gibbsDifference < 0.0 ? oilPhaseIdx : gasPhaseIdx;
    }

    /*!
     * \brief Evaluate the residual of the envelope trace at \f$q=\ln p\f$.
     *
     * The feed takes the EOS root of lower Gibbs energy. Both liquid-like and
     * vapour-like stationary trials are solved from the continued amounts
     * \p Y and from fresh Wilson estimates. Among nontrivial trials, the
     * residual is the largest converged value
     * \f[
     *     F(q)=\max_k\ln\!\left(\sum_iY_i^{(k)}(q)\right).
     * \f]
     * A positive value proves that the pressure lies inside the two-phase
     * interval. A residual \f$F\leq0\f$ is only returned when both trial
     * phases converged from at least one start.
     */
    std::optional<TracePoint> residual_(const Scalar lnp, const CompVec& Y) const
    {
        const auto& z = z_;
        const Scalar p = std::exp(lnp);
        if (!positiveFinite(p)) {
            return std::nullopt;
        }
        auto fs = feed_;
        setPressure(fs, p);
        const auto knownPhase = lowerGibbsPhase_(fs, z);
        if (!knownPhase) {
            return std::nullopt;
        }
        // Neighbouring pressures supply close starting amounts, so Newton
        // steps take over early.
        constexpr int traceSubstitutions = 8;
        Scalar best = -std::numeric_limits<Scalar>::infinity();
        CompVec bestY{};
        bool complete = true;
        for (const unsigned trialPhase : {oilPhaseIdx, gasPhaseIdx}) {
            bool converged = false;
            for (const bool wilsonStart : {false, true}) {
                CompVec candidate = Y;
                if (wilsonStart) {
                    candidate = trialAmounts(wilsonK(Kp_, p), z, trialPhase == gasPhaseIdx);
                }
                const auto trial = Trial::solve(fs, z, *knownPhase, trialPhase, candidate,
                                                traceSubstitutions);
                if (trial.status != Trial::Status::Converged) {
                    continue;
                }
                converged = true;
                // The trivial zero is not a sign for root bracketing.
                if (compositionDistance(normalized(trial.Y), z) > distinctCompositionDistance
                    && std::log(trial.sum) > best) {
                    best = std::log(trial.sum);
                    bestY = trial.Y;
                }
            }
            complete = complete && converged;
        }
        if (!std::isfinite(best) || (best <= 0.0 && !complete)) {
            return std::nullopt;
        }
        return TracePoint{lnp, best, bestY};
    }

    /*!
     * \brief Certify the end of an envelope trace as a boundary of z.
     *
     * A vapour-like incipient phase (isVapourLike()) makes the end a bubble
     * point, a liquid-like one a dew point. Fugacity equality on the liquid
     * and vapour roots this implies, physical EOS roots, and known-phase
     * stability are checked before returning the boundary. The roots are not
     * required to be distinct: they coincide at a critical endpoint, which is
     * one of the boundaries the trace exists to reach.
     */
    std::optional<EnvelopeBoundary> certifyBoundary_(const TracePoint& end) const
    {
        const auto& z = z_;
        const Scalar p = std::exp(end.lnp);
        const CompVec K = wilsonK(Kp_, p);
        CompVec w = end.Y;
        for (int c = 0; c < numComponents; ++c) {
            w[c] /= std::exp(end.f);
        }
        const auto vapourLike = isVapourLike(w, z, K);
        if (!vapourLike) {
            return std::nullopt;
        }
        const bool bubble = *vapourLike;
        const unsigned knownPhase = bubble ? oilPhaseIdx : gasPhaseIdx;
        const unsigned trialPhase = bubble ? gasPhaseIdx : oilPhaseIdx;
        auto fs = feed_;
        setPressure(fs, p);
        for (int c = 0; c < numComponents; ++c) {
            fs.setMoleFraction(knownPhase, c, z[c]);
            fs.setMoleFraction(trialPhase, c, w[c]);
        }
        ParameterCache cache(fs.eosRegionIndex());
        cache.updatePhase(fs, oilPhaseIdx);
        cache.updatePhase(fs, gasPhaseIdx);
        if (!physicalRoots(cache.molarVolume(oilPhaseIdx), cache.molarVolume(gasPhaseIdx))) {
            return std::nullopt;
        }
        if (!resolvableRoot(fs, cache, oilPhaseIdx) || !resolvableRoot(fs, cache, gasPhaseIdx)) {
            return std::nullopt;
        }
        for (int c = 0; c < numComponents; ++c) {
            if (z[c] > 0.0) {
                const Scalar a = z[c] * FluidSystem::fugacityCoefficient(fs, cache, knownPhase, c);
                const Scalar b = w[c] * FluidSystem::fugacityCoefficient(fs, cache, trialPhase, c);
                if (!positiveFinite(a) || !positiveFinite(b)
                    || std::abs(std::log(a / b)) > stabilityTolerance) {
                    return std::nullopt;
                }
            }
        }
        if (Trial::knownPhaseStability(fs, z, knownPhase, K, bubble) != Stability::Stable) {
            return std::nullopt;
        }
        return EnvelopeBoundary{SaturationPoint{p, w}, bubble};
    }

    // A fixed-pressure trial can fail over a finite interval even though the
    // stationary branch converges on both sides. Probe up to 2 in ln(p) past
    // the last inside point and return the first converged residual.
    std::optional<TracePoint> probePastGap_(const TracePoint& inside,
                                            const Scalar dir) const
    {
        constexpr Scalar gapProbeSpacing = 0.1;
        constexpr int maxGapProbes = 20;
        for (int probe = 1; probe <= maxGapProbes; ++probe) {
            if (auto point = residual_(inside.lnp + dir * gapProbeSpacing * probe, inside.Y)) {
                return point;
            }
        }
        return std::nullopt;
    }

    // The residual at the given fraction of a bracket, started from trial
    // amounts interpolated in log space, which keeps them positive.
    std::optional<TracePoint> bracketResidual_(const TracePoint& inside,
                                               const TracePoint& outside,
                                               const Scalar fraction) const
    {
        CompVec Y{};
        for (int c = 0; c < numComponents; ++c) {
            if (z_[c] > 0.0) {
                Y[c] = std::exp((1.0 - fraction) * std::log(inside.Y[c])
                               + fraction * std::log(outside.Y[c]));
            }
        }
        return residual_(inside.lnp + fraction * (outside.lnp - inside.lnp), Y);
    }

    /*!
     * \brief Contract a bracket of the trace residual onto \f$F=0\f$.
     *
     * A safeguarded secant step keeps every trial between 10 and 90 % of the
     * bracket, so even a flat residual contracts it. If the trial there
     * fails, dyadic points down to 1/16 of the bracket are tried before
     * giving up.
     *
     * \return the first point within the pressure and residual tolerances.
     */
    std::optional<TracePoint> refineBracket_(TracePoint inside,
                                             TracePoint outside) const
    {
        constexpr Scalar minSecantFraction = 0.1;
        constexpr Scalar maxSecantFraction = 0.9;
        constexpr int maxAlternateLevels = 4;
        constexpr int maxBoundarySteps = 80;
        for (int iter = 0; iter < maxBoundarySteps; ++iter) {
            const Scalar secant = std::clamp(inside.f / (inside.f - outside.f),
                                             minSecantFraction, maxSecantFraction);
            auto mid = bracketResidual_(inside, outside, secant);
            for (int level = 1; !mid && level <= maxAlternateLevels; ++level) {
                for (int numerator = 1; !mid && numerator < (1 << level); numerator += 2) {
                    mid = bracketResidual_(inside, outside,
                                           std::ldexp(static_cast<Scalar>(numerator), -level));
                }
            }
            if (!mid) {
                return std::nullopt;
            }
            if (std::abs(outside.lnp - inside.lnp) < boundaryPressureTolerance
                && std::abs(mid->f) < boundaryResidualTolerance) {
                return mid;
            }
            if (mid->f > 0.0) {
                inside = *mid;
            }
            else {
                outside = *mid;
            }
        }
        return std::nullopt;
    }

    // All trace steps are in ln(p). A small initial offset helps the first
    // trial remain inside the envelope, and limiting the stride reduces the
    // chance of skipping a narrow boundary as the step doubles.
    static constexpr Scalar initialWalkStep_ = 0.01;
    static constexpr Scalar maxWalkStride_ = 0.1;

    // The first point inside the envelope, step away from the seed in
    // direction dir. The step is halved until a trial lands inside.
    std::optional<TracePoint> enterEnvelope_(const SaturationPoint& seed,
                                             const Scalar dir,
                                             Scalar& step) const
    {
        constexpr int maxSeedRefinements = 20;
        const Scalar lnpSeed = std::log(seed.pressure);
        for (int refine = 0; refine < maxSeedRefinements; ++refine) {
            auto entry = residual_(lnpSeed + dir * step, seed.incipient);
            if (entry && entry->f > boundaryResidualTolerance) {
                return entry;
            }
            step *= 0.5;
        }
        return std::nullopt;
    }

    // Walk from inside in direction dir, doubling the step up to
    // maxWalkStride_ after each inside point and halving it after a failed
    // trial, and return the first point outside. Returns nothing when the
    // step falls below boundaryPressureTolerance, with the walk stalled at
    // inside, or when budget runs out.
    std::optional<TracePoint> walk_(const Scalar dir,
                                    int& budget,
                                    TracePoint& inside,
                                    Scalar& step) const
    {
        while (budget > 0) {
            --budget;
            const auto next = residual_(inside.lnp + dir * step, inside.Y);
            if (!next) {
                step *= 0.5;
                if (step < boundaryPressureTolerance) {
                    return std::nullopt;
                }
                continue;
            }
            if (next->f <= 0.0) {
                return next;
            }
            inside = *next;
            step = std::min(maxWalkStride_, Scalar{2} * step);
        }
        return std::nullopt;
    }

    // The dew point to report when the trace from seed ends at end, if end
    // is a certified boundary.
    std::optional<SaturationPoint> dewPointAt_(const TracePoint& end,
                                               const SaturationPoint& seed,
                                               const bool fromBubble) const
    {
        const auto boundary = certifyBoundary_(end);
        if (!boundary || (boundary->bubble && fromBubble)) {
            return std::nullopt;
        }
        return boundary->bubble ? seed : boundary->point;
    }

    // The feed state with both phases at z, z itself, and the Wilson
    // numerators Kp_i(T).
    FluidState feed_;
    CompVec z_;
    CompVec Kp_;
};

} // namespace Opm::SaturationPressureDetail

#endif // OPM_SATURATION_PRESSURE_ENVELOPE_TRACER_HPP
