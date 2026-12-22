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
/*!
 * \file
 * \copydoc Opm::EclHysteresisTwoPhaseLaw
 */
#ifndef OPM_ECL_HYSTERESIS_TWO_PHASE_LAW_HPP
#define OPM_ECL_HYSTERESIS_TWO_PHASE_LAW_HPP
#include <opm/common/TimingMacros.hpp>
#include "EclHysteresisTwoPhaseLawParams.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Opm {

/*!
 * \ingroup FluidMatrixInteractions
 *
 * \brief This material law implements the hysteresis model of the ECL file format
 */
template <class EffectiveLawT,
          class ParamsT = EclHysteresisTwoPhaseLawParams<EffectiveLawT> >
class EclHysteresisTwoPhaseLaw : public EffectiveLawT::Traits
{
public:
    using EffectiveLaw = EffectiveLawT;
    using EffectiveLawParams = typename EffectiveLaw::Params;

    using Traits = typename EffectiveLaw::Traits;
    using Params = ParamsT;
    using Scalar = typename EffectiveLaw::Scalar;

    enum { wettingPhaseIdx = Traits::wettingPhaseIdx };
    enum { nonWettingPhaseIdx = Traits::nonWettingPhaseIdx };

    //! The number of fluid phases
    static constexpr int numPhases = EffectiveLaw::numPhases;
    static_assert(numPhases == 2,
                  "The endpoint scaling applies to the nested twophase laws, not to "
                  "the threephase one!");

    //! Specify whether this material law implements the two-phase
    //! convenience API
    static constexpr bool implementsTwoPhaseApi = true;

    static_assert(EffectiveLaw::implementsTwoPhaseApi,
                  "The material laws put into EclEpsTwoPhaseLaw must implement the "
                  "two-phase material law API!");

    //! Specify whether this material law implements the two-phase
    //! convenience API which only depends on the phase saturations
    static constexpr bool implementsTwoPhaseSatApi = true;

    static_assert(EffectiveLaw::implementsTwoPhaseSatApi,
                  "The material laws put into EclEpsTwoPhaseLaw must implement the "
                  "two-phase material law saturation API!");

    //! Specify whether the quantities defined by this material law
    //! are saturation dependent
    static constexpr bool isSaturationDependent = true;

    //! Specify whether the quantities defined by this material law
    //! are dependent on the absolute pressure
    static constexpr bool isPressureDependent = false;

    //! Specify whether the quantities defined by this material law
    //! are temperature dependent
    static constexpr bool isTemperatureDependent = false;

    //! Specify whether the quantities defined by this material law
    //! are dependent on the phase composition
    static constexpr bool isCompositionDependent = false;

    /*!
     * \brief The capillary pressure-saturation curves depending on absolute saturations.
     *
     * \param values A random access container which stores the
     *               relative pressure of each fluid phase.
     * \param params The parameter object expressing the coefficients
     *               required by the van Genuchten law.
     * \param fs The fluid state for which the capillary pressure
     *           ought to be calculated
     */
    template <class Container, class FluidState>
    static void capillaryPressures(Container& /* values */,
                                   const Params& /* params */,
                                   const FluidState& /* fs */)
    {
        throw std::invalid_argument("The capillaryPressures(fs) method is not yet implemented");
    }

    /*!
     * \brief The relative permeability-saturation curves depending on absolute saturations.
     *
     * \param values A random access container which stores the
     *               relative permeability of each fluid phase.
     * \param params The parameter object expressing the coefficients
     *               required by the van Genuchten law.
     * \param fs The fluid state for which the relative permeabilities
     *           ought to be calculated
     */
    template <class Container, class FluidState>
    static void relativePermeabilities(Container& /* values */,
                                       const Params& /* params */,
                                       const FluidState& /* fs */)
    {
        throw std::invalid_argument("The pcnw(fs) method is not yet implemented");
    }

    /*!
     * \brief The capillary pressure-saturation curve.
     *
     *
     * \param params A object that stores the appropriate coefficients
     *                for the respective law.
     *
     * \return Capillary pressure [Pa] calculated by specific
     *         constitutive relation (e.g. Brooks & Corey, van
     *         Genuchten, linear...)
     */
    template <class FluidState, class Evaluation = typename FluidState::ValueType>
    static Evaluation pcnw(const Params& /* params */,
                           const FluidState& /* fs */)
    {
        throw std::invalid_argument("The pcnw(fs) method is not yet implemented");
    }

    //! \copydoc EclHysteresisDetail::krwSwMax
    template <class EffLawParams>
    static Scalar krwSwMax_(const EffLawParams& effParams, const Scalar defaultValue)
    {
        return EclHysteresisDetail::krwSwMax(effParams, defaultValue);
    }

    //! \copydoc EclHysteresisDetail::krwImbibitionExtended
    template <class Evaluation, class ...Args>
    static Evaluation krwImbibitionExtended_(const Params& params, const Evaluation& Sw)
    {
        return EclHysteresisDetail::krwImbibitionExtended<EffectiveLaw, Evaluation, Args...>(params.drainageParams(),
                                                                                             params.imbibitionParams(),
                                                                                             Sw);
    }

    /*!
     * \brief Capillary pressure with hysteresis (Killough).
     *
     * A cell follows the drainage curve until its wetting saturation rises again.
     * From there it goes on a scanning curve to the imbibition curve, which it
     * reaches at the trapped non-wetting saturation. Without such a scanning curve,
     * see EclHysteresisTwoPhaseLawParams::hasPcScanningCurve(), it stays on the
     * drainage curve.
     *
     * \param params Parameters and saturation history of the cell
     * \param Sw Saturation of the wetting phase
     * \return Pressure of the non-wetting phase minus that of the wetting phase
     */
    template <class Evaluation, class ...Args>
    static Evaluation twoPhaseSatPcnw(const Params& params, const Evaluation& Sw)
    {
        OPM_TIMEFUNCTION_LOCAL(Subsystem::SatProps);
        // if no pc hysteresis is enabled, use the drainage curve
        if (!params.config().enableHysteresis() || params.config().pcHysteresisModel() < 0)
            return EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.drainageParams(), Sw);

        // Initial imbibition process
        if (params.initialImb()) {
            if (Sw >= params.pcSwMic()) {
                return EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.imbibitionParams(), Sw);
            }
            else { // Reversal
                const Evaluation& F = (1.0/(params.pcSwMic()-Sw+params.curvatureCapPrs())-1.0/params.curvatureCapPrs())
                     / (1.0/(params.pcSwMic()-params.Swcrd()+params.curvatureCapPrs())-1.0/params.curvatureCapPrs());

                const Evaluation& Pcd = EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.drainageParams(), Sw);
                const Evaluation& Pci = EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.imbibitionParams(), Sw);
                const Evaluation& pc_Killough = Pci+F*(Pcd-Pci);

                return pc_Killough;
            }
        }

        // Initial drainage process, or no scanning curve to return on
        if (Sw <= params.pcSwMdc() || !params.hasPcScanningCurve())
            return EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.drainageParams(), Sw);

        // Reversal
        Scalar Swma = 1.0-params.Sncrt();
        if (Sw >= Swma) {
            const Evaluation& Pci = EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.imbibitionParams(), Sw);
            return Pci;
        }
        else {
            Scalar pciwght = params.pcWght(); // Align pci and pcd at Swir
            Evaluation SwScaled = Sw; // Use without scaling. This is Killough 1976
            if (params.config().enablePcScalingHyst()) {
                const Evaluation SwScan = (Sw-params.pcSwMdc())/(Swma-params.pcSwMdc());
                SwScaled = params.Swcri() + (1 - params.Sncri() - params.Swcri()) * SwScan;
            }
            const Evaluation dPc = pciwght*EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.imbibitionParams(), SwScaled) - EffectiveLaw::twoPhaseSatPcnw(params.drainageParams(), SwScaled);
            const Evaluation Pcd = EffectiveLaw::template twoPhaseSatPcnw<Evaluation, Args...>(params.drainageParams(), Sw);
            if (dPc == 0.0)
                return Pcd;

            const Evaluation F = (1.0/(Sw-params.pcSwMdc()+params.curvatureCapPrs())-1.0/params.curvatureCapPrs())
                                / (1.0/(Swma-params.pcSwMdc()+params.curvatureCapPrs())-1.0/params.curvatureCapPrs());

            return Pcd+F*dPc;
        }

        return 0.0;
    }

    /*!
     * \brief The saturation-capillary pressure curves.
     */
    template <class Container, class FluidState>
    static void saturations(Container& /* values */,
                            const Params& /* params */,
                            const FluidState& /* fs */)
    {
        throw std::invalid_argument("The saturations(fs) method is not yet implemented");
    }

    /*!
     * \brief Calculate wetting liquid phase saturation given that
     *        the rest of the fluid state has been initialized
     */
    template <class FluidState, class Evaluation = typename FluidState::ValueType>
    static Evaluation Sw(const Params& /* params */,
                         const FluidState& /* fs */)
    {
        throw std::invalid_argument("The Sw(fs) method is not yet implemented");
    }

    template <class Evaluation>
    static Evaluation twoPhaseSatSw(const Params& /* params */,
                                    const Evaluation& /* pc */)
    {
        throw std::invalid_argument("The twoPhaseSatSw(pc) method is not yet implemented");
    }

    /*!
     * \brief Calculate non-wetting liquid phase saturation given that
     *        the rest of the fluid state has been initialized
     */
    template <class FluidState, class Evaluation = typename FluidState::ValueType>
    static Evaluation Sn(const Params& /* params */,
                         const FluidState& /* fs */)
    {
        throw std::invalid_argument("The Sn(pc) method is not yet implemented");
    }

    template <class Evaluation>
    static Evaluation twoPhaseSatSn(const Params& /* params */,
                                    const Evaluation& /* pc */)
    {
        throw std::invalid_argument("The twoPhaseSatSn(pc) method is not yet implemented");
    }

    /*!
     * \brief The relative permeability for the wetting phase.
     *
     * \param params    A container object that is populated with the appropriate coefficients for the respective law.
     *                  Therefore, in the (problem specific) spatialParameters  first, the material law is chosen, and then the params container
     *                  is constructed accordingly. Afterwards the values are set there, too.
     * \return          Relative permeability of the wetting phase calculated as implied by EffectiveLaw e.g. Brooks & Corey, van Genuchten, linear... .
     *
     */
    template <class FluidState, class Evaluation = typename FluidState::ValueType>
    static Evaluation krw(const Params& /* params */,
                          const FluidState& /* fs */)
    {
        throw std::invalid_argument("The krw(fs) method is not yet implemented");
    }

    template <class Evaluation, class ...Args>
    static Evaluation twoPhaseSatKrw(const Params& params, const Evaluation& Sw)
    {

        OPM_TIMEFUNCTION_LOCAL(Subsystem::SatProps);
        // if no relperm hysteresis is enabled, use the drainage curve
        if (!params.config().enableHysteresis() || params.config().krHysteresisModel() < 0)
            return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Sw);

        if (params.config().krHysteresisModel() == 0 || params.config().krHysteresisModel() == 2
            || params.config().krHysteresisModel() == 10)
            // use drainage curve for wetting phase
            return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Sw);

        // use imbibition curve for wetting phase
        if (params.config().krHysteresisModel() == 1 || params.config().krHysteresisModel() == 3) {
            // Within the imbibition table, use it as is.
            // Without end-point information on the imbibition table, use it as is.
            const Scalar SwTab = krwSwMax_(params.imbibitionParams(), std::numeric_limits<Scalar>::max());
            if (Sw <= SwTab || !params.config().enableImbibitionKrwExtension())
                return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), Sw);

            // The imbibition table generally ends at Sg = Sncri, so reading it
            // beyond that would give a flat extrapolation (the behaviour
            // without EHYSTR item 15). Instead interpolate
            // linearly in saturation between the imbibition value at the table end
            // and the drainage end point, i.e. the value at the largest wetting
            // saturation (zero non-wetting saturation).
            const Scalar SwEnd = krwSwMax_(params.drainageParams(), Scalar(1));
            const Evaluation Krwd_end = EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Evaluation(SwEnd));
            if (!(SwEnd > SwTab)) {
                // No interval to interpolate over: keep the imbibition table's
                // (flat) extrapolation, which is continuous at the table end.
                return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), Sw);
            }

            const Evaluation Krwi_a = EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), Evaluation(SwTab));
            // 1 at the table end, 0 at SwEnd (clamped to guard against Sw > SwEnd)
            const Evaluation t = max(Evaluation(0.0), (SwEnd - Sw) / (SwEnd - SwTab));
            return Krwd_end + t * (Krwi_a - Krwd_end);
        }

        if (Sw <= params.krnSwMdc()) {
            return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Sw);
        }
        // Killough hysteresis for the wetting phase
        assert(params.config().krHysteresisModel() == 4);

        if (params.Snhy() <= params.Sncrd()) {
            // The maximum non-wetting saturation has not exceeded the drainage
            // critical saturation, so nothing is trapped (Sncrt == Sncrd) and
            // there is no scanning curve to follow: stay on the drainage curve.
            // Otherwise the branch below would switch to the imbibition table
            // right at the reversal and give a jump in Krw.
            return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Sw);
        }

        if ( (1.0-Sw-params.Sncrt()) < 0.0) {
            // The gas saturation is below the trapped gas saturation (e.g. due to
            // pressurisation or dissolution of trapped gas). Within the imbibition
            // table, use it as is.
            // Without end-point information on the imbibition table, use it as is.
            const Scalar SwTab = krwSwMax_(params.imbibitionParams(), std::numeric_limits<Scalar>::max());
            if (Sw <= SwTab) {
                Evaluation Krwi = EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), Sw);
                const Scalar SwT = 1.0 - params.Sncrt();
                if (SwT < SwTab && SwTab < std::numeric_limits<Scalar>::max()) {
                    // The scanning curve ends at Krwi_snr at Sg = Sncrt, which in
                    // general differs from the imbibition table value there. Add
                    // the difference, fading linearly to zero at the table end,
                    // to avoid a jump in Krw at the trapped gas saturation.
                    const Scalar delta = params.krwTrappedAnchor() - params.Krwi_sncrt();
                    const Evaluation t = max(Evaluation(0.0), (SwTab - Sw) / (SwTab - SwT));
                    Krwi += t * delta;
                }
                return Krwi;
            }

            if (!params.config().enableImbibitionKrwExtension()) {
                // Flat extrapolation beyond the end of the imbibition table. If
                // the table ends below the trapped saturation, hold
                // the Killough value at Sg = Sncrt instead of switching to the
                // table value, to keep Krw continuous there.
                if (!(SwTab > 1.0 - params.Sncrt())) {
                    return Evaluation(params.krwTrappedAnchor());
                }
                return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), Sw);
            }

            // Beyond the end of the imbibition table (generally at Sg = Sncri) the
            // table would give a flat extrapolation. Instead interpolate linearly
            // in saturation to the drainage end point (the value at the largest
            // wetting saturation, i.e. zero non-wetting saturation), from the
            // Killough value at Sg = Sncrt (continuity) if the table ends above
            // Sncrt, otherwise from the table end.
            const Scalar SwEnd = krwSwMax_(params.drainageParams(), Scalar(1));
            const Evaluation Krwd_end = EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Evaluation(SwEnd));
            const bool anchorAtTrapped = !(SwTab > 1.0 - params.Sncrt());
            const Scalar Sw_a = anchorAtTrapped ? 1.0 - params.Sncrt() : SwTab;
            if (!(SwEnd > Sw_a)) {
                // No interval to interpolate over: keep the imbibition table's
                // (flat) extrapolation, which is continuous at the table end.
                return EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), Sw);
            }

            // The Killough value at Sg = Sncrt does not depend on the drainage
            // value (it cancels), and this form stays finite if the imbibition
            // water relperm is zero (Krwi_snrmax == Krwi_snmax).
            const Evaluation Krw_a = anchorAtTrapped
                ? Evaluation(params.krwTrappedAnchor())
                : EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), Evaluation(SwTab));
            // 1 at Sw_a, 0 at SwEnd (clamped to guard against Sw > SwEnd)
            const Evaluation t = max(Evaluation(0.0), (SwEnd - Sw) / (SwEnd - Sw_a));
            return Krwd_end + t * (Krw_a - Krwd_end);
        }
        Evaluation Snorm = params.Sncri()+(1.0-Sw-params.Sncrt())*(params.Snmaxd()-params.Sncri())/(params.Snhy()-params.Sncrt());
        Evaluation Krwi_snorm = EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.imbibitionParams(), 1 - Snorm);
        const Evaluation Krwd = params.config().enableWettingPhaseKilloughFix()
            ? EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Sw)
            : Evaluation(params.KrwdHy());

        // Fraction c of the way from the reversal (0) to the trapped saturation (1).
        // It is the normalised increase of the imbibition water relperm, which
        // is undefined if that is flat (e.g. IKRW = 0 gives Krwi_snrmax ==
        // Krwi_snmax == 0); then use the saturation instead.
        const Scalar dKrwi = params.Krwi_snrmax() - params.Krwi_snmax();
        const Scalar dKrwiRef = std::max(std::abs(params.Krwi_snrmax()), std::abs(params.Krwi_snmax()));
        Evaluation c;
        if (std::abs(dKrwi) > krEqualityTolerance<Scalar> * dKrwiRef) {
            c = (Krwi_snorm - params.Krwi_snmax()) / dKrwi;
        }
        else {
            const Scalar dSn = params.Snmaxd() - params.Sncri();
            c = (dSn > Scalar(0)) ? (params.Snmaxd() - Snorm) / dSn : Evaluation(1.0);
        }
        const Evaluation Krw = Krwd + (params.krwiAtTrapped() - Krwd) * c;

        // The scanning curve lies between the bounding drainage and imbibition
        // curves at the same water saturation.
        const Evaluation KrwdSw = EffectiveLaw::template twoPhaseSatKrw<Evaluation, Args...>(params.drainageParams(), Sw);
        const Evaluation KrwiSw = krwImbibitionExtended_<Evaluation, Args...>(params, Sw);
        return min(max(Krw, min(KrwdSw, KrwiSw)), max(KrwdSw, KrwiSw));
    }

    /*!
     * \brief The relative permeability of the non-wetting phase.
     */
    template <class FluidState, class Evaluation = typename FluidState::ValueType>
    static Evaluation krn(const Params& /* params */,
                          const FluidState& /* fs */)
    {
        throw std::invalid_argument("The krn(fs) method is not yet implemented");
    }

    template <class Evaluation, class ...Args>
    static Evaluation twoPhaseSatKrn(const Params& params, const Evaluation& Sw)
    {
        OPM_TIMEFUNCTION_LOCAL(Subsystem::SatProps);
        // If WAG hysteresis is enabled, the convential hysteresis model is ignored.
        // (Two-phase model, non-wetting: only gas in oil.)
        if (params.gasOilHysteresisWAG()) {
            // The curves are selected without the tolerance used when updating the
            // hysteresis state, since each scanning curve starts at its reversal
            // point. Otherwise, krg would jump at the tolerance from the scanning
            // curve to the drainage curve, by up to the full drainage value if the
            // scanning curve is narrower than the tolerance.

            // Primary drainage
            if (Sw <= params.krnSwMdc() && params.nState() == 1) {
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
            }

            // Imbibition or reversion to two-phase drainage retracing imb curve
            // (Shift along primary drainage curve.)
            if (params.nState() == 1) {
                Evaluation Swf = params.computeSwf(Sw);
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Swf);
            }

            // Three-phase drainage along current secondary drainage curve
            if (Sw <= params.krnSwDrainRevert() /*&& params.nState()>=1 */) {
                Evaluation Krg = EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
                Evaluation KrgDrain2 = (Krg-params.krnDrainStart())*params.reductionDrain() + params.krnImbStart();
                return max(KrgDrain2, Evaluation(0.0));
            }

            // Subsequent imbibition: Scanning curve derived from previous secondary drainage
            if (Sw >= params.krnSwWAG() /*&& Sw > params.krnSwDrainRevert() && params.nState()>=1 */) {
                Evaluation KrgImb2 = params.computeKrImbWAG(Sw);
                return KrgImb2;
            }
            else {/* Sw < params.krnSwWAG() */  // Reversion along "next" drainage curve
                Evaluation Krg = EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
                Evaluation KrgDrainNxt = (Krg-params.krnDrainStartNxt())*params.reductionDrainNxt() + params.krnImbStartNxt();
                return max(KrgDrainNxt, Evaluation(0.0));
            }
        }
        // if no relperm hysteresis is enabled, use the drainage curve
        if (!params.config().enableHysteresis() || params.config().krHysteresisModel() < 0)
            return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);

        // if it is enabled, use either the drainage or the imbibition curve. if the
        // imbibition curve is used, the saturation must be shifted.
        if (Sw <= params.krnSwMdc()) {
            return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
        }

        if (params.config().krHysteresisModel() <= 1) { //Carlson
            return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.imbibitionParams(),
                                                                              Sw + params.deltaSwImbKrn());
        }
        // Spiteri (krHysteresisModel = 10, ShiftSP = 0)
        if (params.config().krHysteresisModel() == 10 && params.spiteriShift() == 0) {
            // For primary drainage
            if (params.Snhy() < 0.0 || (1.0 - Sw) >= params.Snhy() - 1e-10) {
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
            }

            // Spiteri hysteresis model - parameters from SPHYST
            const Scalar epsilon = 1e-12;
            const Evaluation SnFree = max(1.0 - Sw - params.Sncrt(), epsilon);
            const Evaluation SnHist = 1.0 - Sw - params.Snhy();
            const Evaluation X = SnFree + params.spiteriGamma() * SnFree * SnHist;

            // Early exit for near-zero X or if Sn below trapped saturation
            if (abs(X) < epsilon || (1.0 - Sw) < params.Sncrt()) {
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), 1.0);
            }

            const Evaluation a = params.spiteriAlpha() - 1.0;
            const Evaluation disc = max(a * a + 4.0 * params.spiteriBeta() * X, epsilon);
            const Evaluation denom = sqrt(disc) - a;

            // Calculate Snf
            Evaluation Snf = (abs(denom) < epsilon) ? Evaluation(0.0) : (2.0 * X) / denom;

            if (Snf >= params.Snhy()) {
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
            }

            Snf = max(0.0, min(1.0 - Sw, Snf));
            return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), 1.0 - Snf);
        } else if (params.config().krHysteresisModel() == 10 && params.spiteriShift() != 0) {
            // Carlson, flowing saturation formulation (krHysteresisModel = 10, ShiftSP = Land C > 0)
            // For primary drainage
            if (params.Snhy() < 0.0 || (1.0 - Sw) >= params.Snhy() - 1e-10) {
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
            }
            const Scalar epsilon = 1e-12;
            const Evaluation SnFree = max(1.0 - Sw - params.Sncrt(), epsilon);

            // Calculate Snf
            Evaluation Snf = 0.5 * (SnFree + sqrt(SnFree * SnFree + 4.0 * SnFree / params.spiteriShift()));
            // Alternative used in CMG IMEX:
            // Snf = SnFree * params.Snhy() / (params.Snhy() - params.Sncrt());
            Snf = max(0.0, min(1.0 - Sw, Snf));

            if (Snf >= params.Snhy()) {
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), Sw);
            } else {
                return EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.drainageParams(), 1.0 - Snf);
            }
        }

        // Killough
        assert(params.config().krHysteresisModel() == 2 || params.config().krHysteresisModel() == 3 || params.config().krHysteresisModel() == 4);
        Evaluation Snorm = params.Sncri()+(1.0-Sw-params.Sncrt())*(params.Snmaxd()-params.Sncri())/(params.Snhy()-params.Sncrt());
        return params.krnWght()*EffectiveLaw::template twoPhaseSatKrn<Evaluation, Args...>(params.imbibitionParams(),1.0-Snorm);
    }
};

} // namespace Opm

#endif
