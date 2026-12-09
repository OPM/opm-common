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
 * \f$q_{n+1}=q_n\mathbin{\pm}F_n\f$. Steps are capped at a factor of two in
 * pressure and kept inside the bracket.
 */
template <class Scalar>
class PressureSearch : private Numerics<Scalar>
{
    using Numerics<Scalar>::limitLogStep;
    using Numerics<Scalar>::nonlinearTolerance;

public:
    explicit PressureSearch(const bool fromAbove)
        : fromAbove_(fromAbove)
    {}

    void markInside(const Scalar p, const Scalar f)
    {
        // Illinois: replacing the same end twice in a row halves the
        // value kept at the other end, so regula falsi cannot stall
        // against it.
        if (haveIn_ && lastSide_ > 0 && haveFOut_) {
            fOut_ *= 0.5;
        }
        pIn_ = p;
        fIn_ = f;
        haveIn_ = true;
        lastSide_ = 1;
    }

    void markOutside(const Scalar p, const Scalar f)
    {
        if (haveOut_ && haveFOut_ && lastSide_ < 0 && haveIn_) {
            fIn_ *= 0.5;
        }
        pOut_ = p;
        fOut_ = f;
        haveOut_ = true;
        haveFOut_ = true;
        lastSide_ = -1;
    }

    // A trivial or rejected trial moves the outside end without a residual.
    void markOutside(const Scalar p)
    {
        pOut_ = p;
        haveOut_ = true;
        haveFOut_ = false;
        lastSide_ = 0;
    }

    // After a trial that marked p outside without a residual: bisect the
    // bracket if there is one, otherwise continue the scan.
    Scalar bisectOrScan(const Scalar p) const
    {
        return haveIn_ ? std::sqrt(pOut_ * pIn_)
                       : p * (fromAbove_ ? scanStep_ : Scalar{1} / scanStep_);
    }

    // The fixed-point step p S towards the root that K ~ 1/p implies.
    Scalar fixedPointStep(const Scalar p, const Scalar f) const
    {
        const Scalar lnp = std::log(p);
        return limited_(p, lnp, lnp + (fromAbove_ ? f : -f));
    }

    // The next pressure after a classified trial (p, f).
    Scalar next(const Scalar p, const Scalar f)
    {
        const Scalar lnp = std::log(p);
        Scalar lnpNext{};
        if (!regulaFalsi_(lnpNext) && !secant_(lnp, f, lnpNext)) {
            lnpNext = lnp + (fromAbove_ ? f : -f);
        }
        lnpPrev_ = lnp;
        fPrev_ = f;
        havePrev_ = true;
        return limited_(p, lnp, lnpNext);
    }

private:
    // This scan step can skip a narrow envelope; the dew-point search tries
    // continuation from another boundary if the scan fails.
    static constexpr Scalar scanStep_ = 0.9;

    bool regulaFalsi_(Scalar& lnpNext) const
    {
        if (!haveIn_ || !haveOut_ || !haveFOut_ || fIn_ == fOut_) {
            return false;
        }
        const Scalar lnpIn = std::log(pIn_);
        const Scalar lnpOut = std::log(pOut_);
        lnpNext = lnpOut - fOut_ * (lnpIn - lnpOut) / (fIn_ - fOut_);
        return true;
    }

    // S grows towards the root: as pressure falls from above, or rises
    // from below. Only a slope of that sign gives a secant step.
    bool secant_(const Scalar lnp, const Scalar f, Scalar& lnpNext) const
    {
        if (!havePrev_ || lnp == lnpPrev_) {
            return false;
        }
        const Scalar slope = (f - fPrev_) / (lnp - lnpPrev_);
        const bool slopeOk = fromAbove_ ? (slope < -nonlinearTolerance)
                                        : (slope > nonlinearTolerance);
        if (slopeOk) {
            lnpNext = lnp - f / slope;
        }
        return slopeOk;
    }

    // Limit the step from lnp to a factor of two, then move a proposal
    // outside the bracket back inside it without changing either end.
    Scalar limited_(const Scalar p, const Scalar lnp, const Scalar lnpNext) const
    {
        Scalar pNext = std::exp(lnp + limitLogStep(lnpNext - lnp));
        if (haveIn_ && haveOut_) {
            const Scalar lo = std::min(pIn_, pOut_);
            const Scalar hi = std::max(pIn_, pOut_);
            if (!(pNext > lo && pNext < hi)) {
                pNext = std::sqrt(lo * hi);
            }
        }
        else if (haveOut_ && ((fromAbove_ && pNext >= pOut_) ||
                              (!fromAbove_ && pNext <= pOut_)))
        {
            pNext = std::sqrt(p * pOut_);
        }
        return pNext;
    }

    bool fromAbove_;
    // The latest inside trial, where F > 0.
    bool haveIn_ = false;
    Scalar pIn_{};
    Scalar fIn_{};
    // The latest outside trial. It carries F only after a nontrivial
    // converged trial.
    bool haveOut_ = false;
    bool haveFOut_ = false;
    Scalar pOut_{};
    Scalar fOut_{};
    // The end the latest valued trial replaced: 1 inside, -1 outside.
    int lastSide_ = 0;
    // The previous classified trial, for the secant step.
    bool havePrev_ = false;
    Scalar lnpPrev_{};
    Scalar fPrev_{};
};

} // namespace Opm::SaturationPressureDetail

#endif // OPM_SATURATION_PRESSURE_SEARCH_HPP
