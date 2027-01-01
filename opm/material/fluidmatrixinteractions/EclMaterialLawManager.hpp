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
 * \copydoc Opm::EclMaterialLawManager
 */

#ifndef OPM_ECL_MATERIAL_LAW_MANAGER_HPP
#define OPM_ECL_MATERIAL_LAW_MANAGER_HPP

#include <opm/input/eclipse/EclipseState/Grid/FaceDir.hpp>
#include <opm/input/eclipse/EclipseState/WagHysteresisConfig.hpp>

#include <opm/material/fluidmatrixinteractions/EclEpsConfig.hpp>
#include <opm/material/fluidmatrixinteractions/EclMaterialLawTwoPhaseTypes.hpp>
#include <opm/material/fluidmatrixinteractions/EclEpsTwoPhaseLaw.hpp>
#include <opm/material/fluidmatrixinteractions/SatCurveMultiplexer.hpp>
#include <opm/material/fluidmatrixinteractions/EclHysteresisTwoPhaseLaw.hpp>
#include <opm/material/fluidmatrixinteractions/EclMultiplexerMaterial.hpp>
#include <opm/material/fluidmatrixinteractions/MaterialTraits.hpp>
#include <opm/material/fluidmatrixinteractions/DirectionalMaterialLawParams.hpp>

#include <cassert>
#include <cstddef>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace Opm {

class EclipseState;
class EclEpsGridProperties;
template<class Scalar> class EclEpsScalingPoints;
template<class Scalar> struct EclEpsScalingPointsInfo;
class EclHysteresisConfig;
enum class EclTwoPhaseSystemType;
class FieldPropsManager;
class Runspec;
class SgfnTable;
class SgofTable;
class SlgofTable;
class TableColumn;

}

namespace Opm::EclMaterialLaw {

template<class Traits> class InitParams;

/*!
 * \ingroup fluidmatrixinteractions
 *
 * \brief Provides an simple way to create and manage the material law objects
 *        for a complete ECL deck.
 */
template <class TraitsT>
class Manager
{
    using Traits = TraitsT;
    using Scalar = typename Traits::Scalar;
    static constexpr int gasPhaseIdx = Traits::gasPhaseIdx;
    static constexpr int oilPhaseIdx = Traits::nonWettingPhaseIdx;
    static constexpr int waterPhaseIdx = Traits::wettingPhaseIdx;
    static constexpr int numPhases = Traits::numPhases;
    using GasOilEffectiveParamVector = typename EclMaterialLaw::TwoPhaseTypes<Traits>::GasOilEffectiveParamVector;
    using GasWaterEffectiveParamVector = typename EclMaterialLaw::TwoPhaseTypes<Traits>::GasWaterEffectiveParamVector;
    using OilWaterEffectiveParamVector = typename EclMaterialLaw::TwoPhaseTypes<Traits>::OilWaterEffectiveParamVector;

public:
    // the three-phase material law used by the simulation
    using MaterialLaw = EclMultiplexerMaterial<Traits,
                                               typename EclMaterialLaw::TwoPhaseTypes<Traits>::GasOilLaw,
                                               typename EclMaterialLaw::TwoPhaseTypes<Traits>::OilWaterLaw,
                                               typename EclMaterialLaw::TwoPhaseTypes<Traits>::GasWaterLaw>;
    using MaterialLawParams = typename MaterialLaw::Params;
    using DirectionalMaterialLawParamsPtr = std::unique_ptr<DirectionalMaterialLawParams<MaterialLawParams>>;

private:
    using GasOilScalingPointsVector = std::vector<std::shared_ptr<EclEpsScalingPoints<Scalar>>>;
    using OilWaterScalingPointsVector = std::vector<std::shared_ptr<EclEpsScalingPoints<Scalar>>>;
    using GasWaterScalingPointsVector = std::vector<std::shared_ptr<EclEpsScalingPoints<Scalar>>>;
    using OilWaterScalingInfoVector = std::vector<EclEpsScalingPointsInfo<Scalar>>;
    using MaterialLawParamsVector = std::vector<std::shared_ptr<MaterialLawParams>>;

public:
    struct Params
    {
        OilWaterScalingInfoVector oilWaterScaledEpsInfoDrainage{};
        GasOilEffectiveParamVector gasOilEffectiveParamVector{};
        OilWaterEffectiveParamVector oilWaterEffectiveParamVector{};
        GasWaterEffectiveParamVector gasWaterEffectiveParamVector{};
        GasOilScalingPointsVector gasOilUnscaledPointsVector{};
        OilWaterScalingPointsVector oilWaterUnscaledPointsVector{};
        GasWaterScalingPointsVector gasWaterUnscaledPointsVector{};
        std::vector<int> krnumXArray{};
        std::vector<int> krnumYArray{};
        std::vector<int> krnumZArray{};
        std::vector<int> imbnumXArray{};
        std::vector<int> imbnumYArray{};
        std::vector<int> imbnumZArray{};
        std::vector<int> satnumRegionArray{};
        std::vector<int> imbnumRegionArray{};
        std::vector<MaterialLawParams> materialLawParams{};
        DirectionalMaterialLawParamsPtr dirMaterialLawParams{};
        bool onlyPiecewiseLinear = true;

        bool hasDirectionalRelperms() const
        {
            return !krnumXArray.empty() ||
                   !krnumYArray.empty() ||
                   !krnumZArray.empty();
        }

        bool hasDirectionalImbnum() const
        {
            return !imbnumXArray.empty() ||
                   !imbnumYArray.empty() ||
                   !imbnumZArray.empty();
        }
    };

    void initFromState(const EclipseState& eclState);

    // \brief Function argument 'fieldPropIntOnLeadAssigner' needed to lookup
    //        field properties of cells on the leaf grid view for CpGrid with local grid refinement.
    //        Function argument 'lookupIdxOnLevelZeroAssigner' is added to lookup, for each
    //        leaf gridview cell with index 'elemIdx', its 'lookupIdx' (index of the parent/equivalent cell on level zero).
    void initParamsForElements(const EclipseState& eclState, std::size_t numCompressedElems,
                               const std::function<std::vector<int>(const FieldPropsManager&, const std::string&, bool)>&
                               fieldPropIntOnLeafAssigner,
                               const std::function<unsigned(unsigned)>& lookupIdxOnLevelZeroAssigner);

    /// Outcome of applySwatinit() in one cell.
    struct SwatinitResult
    {
        /// Water saturation, raised to the connate saturation if at or
        /// below it (within roundoff).
        Scalar sw{};

        /// Whether the initial water saturation must be recalculated from
        /// the capillary pressure curve.
        bool newSwatInit{false};

        /// Whether PPCWMAX item 2 = YES applied, i.e., the end points were
        /// moved.
        bool modifiedSwl{false};
    };

    /*!
     * \brief Modify the initial condition according to the SWATINIT keyword.
     *
     * The method returns the water saturation which yields a givenn capillary
     * pressure. The reason this method is not folded directly into initFromState() is
     * that the capillary pressure given depends on the particuars of how the simulator
     * calculates its initial condition.
     *
     * In runs with an active oil phase the oil/water capillary pressure curve is
     * scaled and \p pcow is Po - Pw.  In two-phase gas/water runs the gas/water
     * capillary pressure curve is scaled instead and \p pcow must be Pg - Pw.
     *
     * Where PPCWMAX item 2 = YES applies, the connate water saturation is
     * set to \p Sw.  The critical water saturation is set to \p Sw if
     * defaulted, and raised to it if input.  The maximum gas saturation is
     * capped at 1 - \p Sw, unless that is at or below the critical gas
     * saturation.  The maximum capillary pressure is kept, or lowered to
     * \p pcow in compositional runs, see ppcwmaxModifySwlKeepsSwatinit().
     * With hysteresis, the imbibition end points and the
     * hysteresis parameters derived from the drainage end points keep their
     * initial values.
     */
    SwatinitResult
    applySwatinit(unsigned elemIdx,
                  Scalar pcow,
                  Scalar Sw);

    /// Apply SWATINIT-like scaling of the water capillary pressure curve
    /// at simulation restart.
    ///
    /// Scales the oil/water capillary pressure curve, or the gas/water
    /// curve in two-phase gas/water runs, like applySwatinit().
    ///
    /// \param[in] elemIdx Active cell index
    ///
    /// \param[in] maxPc Scaled maximum capillary pressure.  Typically the
    ///   PPCW restart file array's entry for the corresponding cell.
    void applyRestartSwatInit(const unsigned elemIdx, const Scalar maxPc);

    /// Restore end points moved by PPCWMAX item 2 = YES at simulation
    /// restart, and update the cell's curves like applySwatinit().
    ///
    /// \param[in] elemIdx Active cell index
    ///
    /// \param[in] swl Connate water saturation.
    ///
    /// \param[in] swcr Critical water saturation.
    ///
    /// \param[in] sgu Maximum gas saturation.
    void applyRestartMovedEndPoints(const unsigned elemIdx,
                                    const Scalar swl,
                                    const Scalar swcr,
                                    const Scalar sgu);

    /// Whether PPCWMAX item 2 = YES moved the end points of a cell, in
    /// applySwatinit() or applyRestartMovedEndPoints().
    ///
    /// \param[in] elemIdx Active cell index
    bool swatinitMovedEndPoints(const std::size_t elemIdx) const
    { return this->movedEndPoints_[elemIdx]; }

    /// Whether PPCWMAX item 2 = YES moved the end points of a cell but kept
    /// its maximum gas saturation, as 1 - SWATINIT is at or below the
    /// critical gas saturation.
    ///
    /// \param[in] elemIdx Active cell index
    bool swatinitKeptSgu(const std::size_t elemIdx) const
    { return this->keptSgu_[elemIdx]; }

    /// Maximum capillary pressure of the curve scaled by SWATINIT, i.e.,
    /// the value reported as PPCW.  This is the gas/water curve in
    /// two-phase gas/water runs and the oil/water curve otherwise.
    ///
    /// \param[in] elemIdx Active cell index
    Scalar swatinitMaxPc(const std::size_t elemIdx) const
    {
        const auto& info = params_.oilWaterScaledEpsInfoDrainage[elemIdx];
        return this->isTwoPhaseGasWater_() ? info.maxPcgo : info.maxPcow;
    }

    /// Whether SWATINIT may scale the maximum capillary pressure up in
    /// cells where the SWATINIT value is at or below the connate water
    /// saturation.  If disabled, the capillary pressure curve of such a
    /// cell is only scaled down, and left unscaled if honouring SWATINIT
    /// would require a larger maximum capillary pressure.  Disabled by
    /// default.
    void setSwatinitScaleUpAtConnate(const bool enable)
    { swatinitScaleUpAtConnate_ = enable; }

    bool swatinitScaleUpAtConnate() const
    { return swatinitScaleUpAtConnate_; }

    /// Whether cells where PPCWMAX item 2 = YES applies keep their SWATINIT
    /// water, as in compositional runs (COMPS without CO2STORE or
    /// H2STORE).  If so, the maximum
    /// capillary pressure of such a cell is lowered to \p pcow of
    /// applySwatinit() where that is below the maximum, and the initial
    /// water saturation needs no recalculation.  Otherwise the maximum is
    /// kept and the initial water saturation is recalculated from the curve.
    bool ppcwmaxModifySwlKeepsSwatinit() const
    { return ppcwmaxModifySwlKeepsSwatinit_; }

    bool enableEndPointScaling() const
    { return enableEndPointScaling_; }

    bool enablePpcwmax() const
    { return enablePpcwmax_; }

    const EclHysteresisConfig& hysteresisConfig() const
    { return hysteresisConfig_; }

    bool enableHysteresis() const
    { return hysteresisConfig_.enableHysteresis(); }

    bool enablePCHysteresis() const
    { return hysteresisConfig_.enablePCHysteresis(); }

    bool enableWettingHysteresis() const
    { return hysteresisConfig_.enableWettingHysteresis(); }

    bool enableNonWettingHysteresis() const
    { return hysteresisConfig_.enableNonWettingHysteresis(); }

    bool hasGas() const
    { return hasGas_; }

    bool hasOil() const
    { return hasOil_; }

    bool hasWater() const
    { return hasWater_; }

    const EclEpsScalingPointsInfo<Scalar>& unscaledEpsInfo(unsigned satRegionIdx) const
    { return unscaledEpsInfo_[satRegionIdx]; }

    std::shared_ptr<WagHysteresisConfig::WagHysteresisConfigRecord>
    wagHystersisConfig(unsigned satRegionIdx) const
    { return wagHystersisConfig_[satRegionIdx]; }

    const EclEpsConfig& gasOilConfig() const
    { return gasOilConfig_; }

    const EclEpsConfig& gasWaterConfig() const
    { return gasWaterConfig_; }

    const EclEpsConfig& oilWaterConfig() const
    { return oilWaterConfig_; }

    //! End-point scaling configuration of the imbibition curves (hysteresis).
    const EclEpsConfig& gasOilImbibitionConfig() const
    { return gasOilImbConfig_; }

    const EclEpsConfig& gasWaterImbibitionConfig() const
    { return gasWaterImbConfig_; }

    const EclEpsConfig& oilWaterImbibitionConfig() const
    { return oilWaterImbConfig_; }

    MaterialLawParams& materialLawParams(unsigned elemIdx)
    {
        assert(elemIdx <  params_.materialLawParams.size());
        return params_.materialLawParams[elemIdx];
    }

    const MaterialLawParams& materialLawParams(unsigned elemIdx) const
    {
        assert(elemIdx <  params_.materialLawParams.size());
        return params_.materialLawParams[elemIdx];
    }

    const MaterialLawParams& materialLawParams(unsigned elemIdx, FaceDir::DirEnum facedir) const
    { return materialLawParamsFunc_(elemIdx, facedir); }

    MaterialLawParams& materialLawParams(unsigned elemIdx, FaceDir::DirEnum facedir)
    { return const_cast<MaterialLawParams&>(materialLawParamsFunc_(elemIdx, facedir)); }

    /*!
     * \brief Returns a material parameter object for a given element and saturation region.
     *
     * This method changes the saturation table idx in the original material law parameter object.
     * In the context of ECL reservoir simulators, this is required to properly handle
     * wells with its own saturation table idx. In order to reset the saturation table idx
     * in the materialLawparams_ call the method with the cells satRegionIdx
     */
    const MaterialLawParams& connectionMaterialLawParams(unsigned satRegionIdx, unsigned elemIdx) const;

    int satnumRegionIdx(unsigned elemIdx) const
    { return params_.satnumRegionArray[elemIdx]; }

    int getKrnumSatIdx(unsigned elemIdx, FaceDir::DirEnum facedir) const;

    bool hasDirectionalRelperms() const
    { return params_.hasDirectionalRelperms(); }

    bool hasDirectionalImbnum() const
    { return params_.hasDirectionalImbnum(); }

    int imbnumRegionIdx(unsigned elemIdx) const
    { return params_.imbnumRegionArray[elemIdx]; }

    EclMultiplexerApproach threePhaseApproach() const
    { return threePhaseApproach_; }

    EclTwoPhaseApproach twoPhaseApproach() const
    { return twoPhaseApproach_; }

    const std::vector<Scalar>& stoneEtas() const
    { return stoneEtas_; }

    struct HysteresisStateSnapshot
    {
        struct PhaseStates
        {
            using FullState = EclHysteresisDynamicState<Scalar>;
            std::vector<EclHysteresisCompactState<Scalar>> common{};
            // Only WAG-active laws need their full cycle history. Entries are
            // ordered by cell index, so restore can walk them in one pass.
            std::vector<std::pair<std::size_t, FullState>> wag{};

            bool empty() const { return common.empty(); }
            void clear() { common.clear(); wag.clear(); }
            void resize(std::size_t n) { common.resize(n); wag.clear(); }

            void capture(std::size_t index, const FullState& state)
            {
                common[index] = state.compactState();
                if (state.wagActive)
                    wag.emplace_back(index, state);
            }

            FullState restored(std::size_t index, std::size_t& wagIndex) const
            {
                if (wagIndex < wag.size() && wag[wagIndex].first == index)
                    return wag[wagIndex++].second;
                return FullState::fromCompact(common[index]);
            }
        };

        PhaseStates gasOilStates{};
        PhaseStates oilWaterStates{};
        PhaseStates gasWaterStates{};

        PhaseStates dirGasOilStatesX{};
        PhaseStates dirOilWaterStatesX{};
        PhaseStates dirGasWaterStatesX{};

        PhaseStates dirGasOilStatesY{};
        PhaseStates dirOilWaterStatesY{};
        PhaseStates dirGasWaterStatesY{};

        PhaseStates dirGasOilStatesZ{};
        PhaseStates dirOilWaterStatesZ{};
        PhaseStates dirGasWaterStatesZ{};

        bool empty() const
        {
            return gasOilStates.empty() && oilWaterStates.empty() && gasWaterStates.empty();
        }
    };

    void captureBeginTimeStepState()
    {
        if (!enableHysteresis())
            return;

        const bool is3p = (threePhaseApproach_ != EclMultiplexerApproach::TwoPhase &&
                           threePhaseApproach_ != EclMultiplexerApproach::OnePhase);

        captureHysteresisState_(
            params_.materialLawParams,
            prevHysteresisState_.gasOilStates,
            prevHysteresisState_.oilWaterStates,
            prevHysteresisState_.gasWaterStates,
            is3p);

        if (params_.dirMaterialLawParams) {
            captureHysteresisState_(
                params_.dirMaterialLawParams->materialLawParamsX_,
                prevHysteresisState_.dirGasOilStatesX,
                prevHysteresisState_.dirOilWaterStatesX,
                prevHysteresisState_.dirGasWaterStatesX,
                is3p);
            captureHysteresisState_(
                params_.dirMaterialLawParams->materialLawParamsY_,
                prevHysteresisState_.dirGasOilStatesY,
                prevHysteresisState_.dirOilWaterStatesY,
                prevHysteresisState_.dirGasWaterStatesY,
                is3p);
            captureHysteresisState_(
                params_.dirMaterialLawParams->materialLawParamsZ_,
                prevHysteresisState_.dirGasOilStatesZ,
                prevHysteresisState_.dirOilWaterStatesZ,
                prevHysteresisState_.dirGasWaterStatesZ,
                is3p);
        }
    }

    void restoreBeginTimeStepState()
    {
        if (!enableHysteresis() || prevHysteresisState_.empty())
            return;

        const bool is3p = (threePhaseApproach_ != EclMultiplexerApproach::TwoPhase &&
                           threePhaseApproach_ != EclMultiplexerApproach::OnePhase);

        restoreHysteresisState_(
            params_.materialLawParams,
            prevHysteresisState_.gasOilStates,
            prevHysteresisState_.oilWaterStates,
            prevHysteresisState_.gasWaterStates,
            is3p);

        if (params_.dirMaterialLawParams) {
            restoreHysteresisState_(
                params_.dirMaterialLawParams->materialLawParamsX_,
                prevHysteresisState_.dirGasOilStatesX,
                prevHysteresisState_.dirOilWaterStatesX,
                prevHysteresisState_.dirGasWaterStatesX,
                is3p);
            restoreHysteresisState_(
                params_.dirMaterialLawParams->materialLawParamsY_,
                prevHysteresisState_.dirGasOilStatesY,
                prevHysteresisState_.dirOilWaterStatesY,
                prevHysteresisState_.dirGasWaterStatesY,
                is3p);
            restoreHysteresisState_(
                params_.dirMaterialLawParams->materialLawParamsZ_,
                prevHysteresisState_.dirGasOilStatesZ,
                prevHysteresisState_.dirOilWaterStatesZ,
                prevHysteresisState_.dirGasWaterStatesZ,
                is3p);
        }
    }

    template <class FluidState>
    bool updateHysteresis(const FluidState& fluidState, unsigned elemIdx)
    {
        OPM_TIMEFUNCTION_LOCAL(Subsystem::SatProps);
        if (!enableHysteresis())
            return false;
        bool changed = MaterialLaw::updateHysteresis(materialLawParams(elemIdx), fluidState);
        if (hasDirectionalRelperms() || hasDirectionalImbnum()) {
            using Dir = FaceDir::DirEnum;
            constexpr int ndim = 3;
            const Dir facedirs[] = {Dir::XPlus, Dir::YPlus, Dir::ZPlus};
            for (int i = 0; i<ndim; i++) {
                const bool ischanged =
                    MaterialLaw::updateHysteresis(materialLawParams(elemIdx, facedirs[i]), fluidState);
                changed = changed || ischanged;
            }
        }
        return changed;
    }

    void oilWaterHysteresisParams(Scalar& soMax,
                                  Scalar& swMax,
                                  Scalar& swMin,
                                  unsigned elemIdx) const;

    void setOilWaterHysteresisParams(const Scalar& soMax,
                                     const Scalar& swMax,
                                     const Scalar& swMin,
                                     unsigned elemIdx);

    void gasOilHysteresisParams(Scalar& sgmax,
                                Scalar& shmax,
                                Scalar& somin,
                                unsigned elemIdx) const;

    void setGasOilHysteresisParams(const Scalar& sgmax,
                                   const Scalar& shmax,
                                   const Scalar& somin,
                                   unsigned elemIdx);

    EclEpsScalingPoints<Scalar>& oilWaterScaledEpsPointsDrainage(unsigned elemIdx);
    EclEpsScalingPoints<Scalar>& gasWaterScaledEpsPointsDrainage(unsigned elemIdx);

    const EclEpsScalingPointsInfo<Scalar>& oilWaterScaledEpsInfoDrainage(std::size_t elemIdx) const
    { return params_.oilWaterScaledEpsInfoDrainage[elemIdx]; }

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        // This is for restart serialization.
        // Only dynamic state in the parameters need to be stored.
        // For that reason we do not serialize the vector
        // as that would recreate the objects inside.
        for (auto& mat : params_.materialLawParams) {
            serializer(mat);
        }
    }

    bool satCurveIsAllPiecewiseLinear() const
    {
        return this->params_.onlyPiecewiseLinear;
    }

private:
    const MaterialLawParams& materialLawParamsFunc_(unsigned elemIdx, FaceDir::DirEnum facedir) const;

    /// Whether this is a two-phase gas/water run, in which SWATINIT scales
    /// the gas/water capillary pressure curve (stored as maxPcgo).
    bool isTwoPhaseGasWater_() const
    {
        return (threePhaseApproach_ == EclMultiplexerApproach::TwoPhase)
            && (twoPhaseApproach_ == EclTwoPhaseApproach::GasWater);
    }

    void readGlobalEpsOptions_(const EclipseState& eclState);

    void readGlobalHysteresisOptions_(const EclipseState& state);

    void readGlobalThreePhaseOptions_(const Runspec& runspec);

    void readSwcrFromDeck_(const EclipseState& eclState,
                           std::size_t numCompressedElems,
                           const std::function<unsigned(unsigned)>& lookupIdxOnLevelZeroAssigner);

    void updateConnateWater_(MaterialLawParams& materialParams,
                             const EclEpsScalingPointsInfo<Scalar>& info);

    void applyMovedEndPoints_(unsigned elemIdx);

    // Snapshot of one set of material law parameters: the cell parameters,
    // or one direction of the directional ones.
    void captureHysteresisState_(
        const std::vector<MaterialLawParams>& paramsVec,
        typename HysteresisStateSnapshot::PhaseStates& goVec,
        typename HysteresisStateSnapshot::PhaseStates& owVec,
        typename HysteresisStateSnapshot::PhaseStates& gwVec,
        bool is3p)
    {
        const std::size_t n = paramsVec.size();
        if (is3p) {
            goVec.resize(n);
            owVec.resize(n);
            gwVec.clear();

            for (std::size_t i = 0; i < n; ++i) {
                EclHysteresisDynamicState<Scalar> goState, owState;
                MaterialLaw::captureHysteresisStateThreePhase(
                    paramsVec[i], goState, owState);
                goVec.capture(i, goState);
                owVec.capture(i, owState);
            }
        } else if (threePhaseApproach_ == EclMultiplexerApproach::TwoPhase) {
            auto& targetVec = (twoPhaseApproach_ == EclTwoPhaseApproach::GasOil)   ? goVec :
                              (twoPhaseApproach_ == EclTwoPhaseApproach::OilWater) ? owVec :
                                                                                     gwVec;
            goVec.clear();
            owVec.clear();
            gwVec.clear();
            targetVec.resize(n);

            for (std::size_t i = 0; i < n; ++i) {
                EclHysteresisDynamicState<Scalar> state;
                MaterialLaw::captureHysteresisStateTwoPhase(
                    paramsVec[i], state);
                targetVec.capture(i, state);
            }
        }
    }

    // The inverse of captureHysteresisState_().
    void restoreHysteresisState_(
        std::vector<MaterialLawParams>& paramsVec,
        const typename HysteresisStateSnapshot::PhaseStates& goVec,
        const typename HysteresisStateSnapshot::PhaseStates& owVec,
        const typename HysteresisStateSnapshot::PhaseStates& gwVec,
        bool is3p)
    {
        const std::size_t n = paramsVec.size();
        if (is3p) {
            std::size_t goWagIndex = 0, owWagIndex = 0;
            for (std::size_t i = 0; i < n; ++i) {
                MaterialLaw::restoreHysteresisStateThreePhase(
                    paramsVec[i],
                    goVec.restored(i, goWagIndex),
                    owVec.restored(i, owWagIndex));
            }
        } else if (threePhaseApproach_ == EclMultiplexerApproach::TwoPhase) {
            const auto& sourceVec = (twoPhaseApproach_ == EclTwoPhaseApproach::GasOil)   ? goVec :
                                    (twoPhaseApproach_ == EclTwoPhaseApproach::OilWater) ? owVec :
                                                                                           gwVec;
            std::size_t wagIndex = 0;
            for (std::size_t i = 0; i < n; ++i) {
                MaterialLaw::restoreHysteresisStateTwoPhase(
                    paramsVec[i],
                    sourceVec.restored(i, wagIndex));
            }
        }
    }

    bool enableEndPointScaling_{false};
    EclHysteresisConfig hysteresisConfig_;
    std::vector<std::shared_ptr<WagHysteresisConfig::WagHysteresisConfigRecord>> wagHystersisConfig_;

    std::vector<EclEpsScalingPointsInfo<Scalar>> unscaledEpsInfo_;

    Params params_;

    EclMultiplexerApproach threePhaseApproach_ = EclMultiplexerApproach::Default;
    // this attribute only makes sense for twophase simulations!
    EclTwoPhaseApproach twoPhaseApproach_ = EclTwoPhaseApproach::GasOil;

    std::vector<Scalar> stoneEtas_;

    bool enablePpcwmax_{false};
    std::vector<Scalar> maxAllowPc_;
    std::vector<bool> modifySwl_;
    // Per cell: SWCR given in the deck.  Empty unless PPCWMAX item 2 = YES
    // is used with SWCR.
    std::vector<bool> swcrFromDeck_;
    // Per cell: SGU kept by PPCWMAX item 2 = YES.
    std::vector<bool> keptSgu_;
    // Per cell: end points moved by PPCWMAX item 2 = YES.
    std::vector<bool> movedEndPoints_;

    bool swatinitScaleUpAtConnate_{false};
    bool ppcwmaxModifySwlKeepsSwatinit_{false};

    bool hasGas_{true};
    bool hasOil_{true};
    bool hasWater_{true};

    EclEpsConfig gasOilConfig_;
    EclEpsConfig oilWaterConfig_;
    EclEpsConfig gasWaterConfig_;

    EclEpsConfig gasOilImbConfig_;
    EclEpsConfig oilWaterImbConfig_;
    EclEpsConfig gasWaterImbConfig_;

    HysteresisStateSnapshot prevHysteresisState_{};
};

} // namespace Opm::EclMaterialLaw

#endif
