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
 * \copydoc Opm::SaturationPressureDetail::PressureSearch
 */
#ifndef OPM_SATURATION_PRESSURE_SEARCH_HPP
#define OPM_SATURATION_PRESSURE_SEARCH_HPP

#include <opm/material/constraintsolvers/saturationpressure/Common.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace Opm::SaturationPressureDetail {

/*!
 * \brief The pressure iteration of a branch search, in \f$q=\ln p\f$.
 *
 * It keeps the latest trials on either side of the boundary, where
 * \f$F=\ln S\f$ is positive inside the two-phase region. A trivial or
 * rejected trial is outside without a usable \f$F\f$. Within a bracket
 * whose ends both carry \f$F\f$ the next pressure follows the Illinois
 * regula-falsi formula
 * \f[
 *     q_{n+1}=q_{out}-F_{out}
 *       \frac{q_{in}-q_{out}}{F_{in}-F_{out}}.
 * \f]
 * Before that it uses a secant through the previous trial while the slope
 * has the sign the branch implies, and otherwise the fixed-point step
 * \f$q_{n+1}=q_n\mathbin{\pm}F_n\f$. The proposed step is capped at a factor
 * of two in pressure before enforcing the bracket. Once bracketed, each
 * step returns a strictly interior pressure whenever one is representable.
 */
template <class Scalar>
class PressureSearch
{
    using Numerics = SaturationPressureDetail::Numerics<Scalar>;

public:
    explicit PressureSearch(const ScanDirection direction)
        : fromAbove_(direction == ScanDirection::FromAbove)
    {}

    // A converged, nontrivial trial updates the bracket and the secant history.
    Scalar advance(const Scalar p, const Scalar f)
    {
        if (f > 0.0) {
            markInside_(p, f);
        }
        else {
            markOutside_(p, f);
        }

        const Scalar lnp = std::log(p);
        auto lnpNext = regulaFalsi_();
        if (!lnpNext) {
            lnpNext = secant_(lnp, f);
        }
        previous_ = SecantPoint{lnp, f};
        return limited_(p, lnp, lnpNext.value_or(fixedPointLogPressure_(lnp, f)));
    }

    // A trivial or rejected root moves the outside end without a residual.
    // Break the run of Illinois updates but keep the last trial with a
    // residual for the secant step.
    Scalar reject(const Scalar p)
    {
        outside_ = OutsidePoint{p, std::nullopt};
        lastSide_ = Side::None;
        if (inside_) {
            return bisectBracket_(p, inside_->pressure);
        }
        return p * (fromAbove_ ? scanStep_ : Scalar{1} / scanStep_);
    }

    // An unconverged trial steers the pressure without changing the bracket or history.
    Scalar fixedPointStep(const Scalar p, const Scalar f) const
    {
        const Scalar lnp = std::log(p);
        return limited_(p, lnp, fixedPointLogPressure_(lnp, f));
    }

private:
    struct InsidePoint
    {
        Scalar pressure;
        Scalar weightedResidual;
    };

    struct OutsidePoint
    {
        Scalar pressure;
        std::optional<Scalar> weightedResidual;
    };

    struct SecantPoint
    {
        Scalar lnp;
        Scalar residual;
    };

    enum class Side { None, Inside, Outside };

    // This scan step can skip a narrow envelope; the dew-point search tries
    // continuation from another boundary if the scan fails.
    static constexpr Scalar scanStep_ = 0.9;

    // Illinois interpolation halves the weight at the retained endpoint
    // each time the same side is updated twice in a row.
    void markInside_(const Scalar p, const Scalar f)
    {
        if (lastSide_ == Side::Inside && outside_ && outside_->weightedResidual) {
            *outside_->weightedResidual *= 0.5;
        }
        inside_ = InsidePoint{p, f};
        lastSide_ = Side::Inside;
    }

    void markOutside_(const Scalar p, const Scalar f)
    {
        if (lastSide_ == Side::Outside && inside_) {
            inside_->weightedResidual *= 0.5;
        }
        outside_ = OutsidePoint{p, f};
        lastSide_ = Side::Outside;
    }

    std::optional<Scalar> regulaFalsi_() const
    {
        if (!inside_ || !outside_ || !outside_->weightedResidual) {
            return std::nullopt;
        }
        const Scalar fIn = inside_->weightedResidual;
        const Scalar fOut = *outside_->weightedResidual;
        if (fIn == fOut) {
            return std::nullopt;
        }
        const Scalar lnpIn = std::log(inside_->pressure);
        const Scalar lnpOut = std::log(outside_->pressure);
        return lnpOut - fOut * (lnpIn - lnpOut) / (fIn - fOut);
    }

    // S grows towards the root: as pressure falls from above, or rises
    // from below. Only a slope of that sign gives a secant step.
    std::optional<Scalar> secant_(const Scalar lnp, const Scalar f) const
    {
        if (!previous_ || lnp == previous_->lnp) {
            return std::nullopt;
        }
        const Scalar slope = (f - previous_->residual) / (lnp - previous_->lnp);
        const bool slopeOk = fromAbove_ ? (slope < -Numerics::nonlinearTolerance)
                                        : (slope > Numerics::nonlinearTolerance);
        if (!slopeOk) {
            return std::nullopt;
        }
        return lnp - f / slope;
    }

    Scalar fixedPointLogPressure_(const Scalar lnp, const Scalar f) const
    {
        return lnp + (fromAbove_ ? f : -f);
    }

    // Bisect in log pressure. Keep the usual rounding of sqrt(a*b) where
    // the product is safe, and take the roots first at extreme pressures.
    static Scalar geometricMean_(const Scalar a, const Scalar b)
    {
        using Limits = std::numeric_limits<Scalar>;
        if (std::min(a, b) < std::sqrt(Limits::min()) ||
            std::max(a, b) > std::sqrt(Limits::max())) {
            return std::sqrt(a) * std::sqrt(b);
        }
        return std::sqrt(a * b);
    }

    // If rounding puts the midpoint on an endpoint, use the next pressure
    // above lo when it is still inside the bracket.
    static Scalar bisectBracket_(const Scalar a, const Scalar b)
    {
        const auto [lo, hi] = std::minmax(a, b);
        const Scalar mid = geometricMean_(lo, hi);
        if (lo < mid && mid < hi) {
            return mid;
        }
        const Scalar next = std::nextafter(lo, hi);
        if (next < hi) {
            return next;
        }
        // Adjacent or equal endpoints leave no interior pressure. Keep the
        // rounded endpoint so a new trial composition can still converge.
        return std::clamp(mid, lo, hi);
    }

    // Limit the step without changing either end of the bracket.
    Scalar limited_(const Scalar p, const Scalar lnp, const Scalar lnpNext) const
    {
        const Scalar pNext = std::exp(lnp + Numerics::limitLogStep(lnpNext - lnp));
        if (inside_ && outside_) {
            const auto [lo, hi] = std::minmax(inside_->pressure, outside_->pressure);
            if (!(pNext > lo && pNext < hi)) {
                return bisectBracket_(lo, hi);
            }
        }
        else if (outside_ && ((fromAbove_ && pNext >= outside_->pressure) ||
                               (!fromAbove_ && pNext <= outside_->pressure)))
        {
            return geometricMean_(p, outside_->pressure);
        }
        return pNext;
    }

    bool fromAbove_;
    std::optional<InsidePoint> inside_;
    std::optional<OutsidePoint> outside_;
    Side lastSide_ = Side::None;
    std::optional<SecantPoint> previous_;
};

} // namespace Opm::SaturationPressureDetail

#endif // OPM_SATURATION_PRESSURE_SEARCH_HPP
