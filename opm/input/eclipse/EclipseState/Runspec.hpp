/*
  Copyright 2016  Statoil ASA.

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify it under the terms
  of the GNU General Public License as published by the Free Software
  Foundation, either version 3 of the License, or (at your option) any later
  version.

  OPM is distributed in the hope that it will be useful, but WITHOUT ANY
  WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR
  A PARTICULAR PURPOSE.  See the GNU General Public License for more details.

  You should have received a copy of the GNU General Public License along with
  OPM.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef OPM_RUNSPEC_HPP
#define OPM_RUNSPEC_HPP

#include <opm/common/OpmLog/KeywordLocation.hpp>
#include <opm/common/utility/TimeService.hpp>

#include <opm/input/eclipse/EclipseState/EndpointScaling.hpp>
#include <opm/input/eclipse/EclipseState/Phase.hpp>
#include <opm/input/eclipse/EclipseState/PorosityModel.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Regdims.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Eqldims.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Tabdims.hpp>

#include <opm/input/eclipse/Schedule/Action/Actdims.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQParams.hpp>

#include <bitset>
#include <cstddef>
#include <optional>

namespace Opm {

    class Deck;

} // namespace Opm

namespace Opm {

class Phases
{
public:
    Phases() noexcept = default;
    Phases(bool oil, bool gas, bool wat,
           bool solvent = false,
           bool polymer = false,
           bool energy = false,
           bool polymw = false,
           bool foam = false,
           bool brine = false,
           bool zfraction = false) noexcept;

    static Phases serializationTestObject();

    bool active( Phase ) const noexcept;
    std::size_t size() const noexcept;

    bool operator==(const Phases& data) const;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(bits);
    }

private:
    std::bitset<NUM_PHASES_IN_ENUM> bits;
};

class Welldims {
public:
    Welldims() = default;
    explicit Welldims(const Deck& deck);

    static Welldims serializationTestObject();

    int maxConnPerWell() const
    {
        return this->nCWMax;
    }

    int maxWellsPerGroup() const
    {
        return this->nWGMax;
    }

    int maxGroupsInField() const
    {
        return this->nGMax;
    }

    int maxWellsInField() const
    {
        return this->nWMax;
    }

    int maxWellListsPrWell() const
    {
        return this->nWlistPrWellMax;
    }

    int maxDynamicWellLists() const
    {
        return this->nDynWlistMax;
    }

    const std::optional<KeywordLocation>& location() const
    {
        return this->m_location;
    }

    static bool rst_cmp(const Welldims& full_dims, const Welldims& rst_dims) {
        return full_dims.maxConnPerWell() == rst_dims.maxConnPerWell() &&
            full_dims.maxWellsPerGroup() == rst_dims.maxWellsPerGroup() &&
            full_dims.maxGroupsInField() == rst_dims.maxGroupsInField() &&
            full_dims.maxWellsInField() == rst_dims.maxWellsInField() &&
            full_dims.maxWellListsPrWell() == rst_dims.maxWellListsPrWell() &&
            full_dims.maxDynamicWellLists() == rst_dims.maxDynamicWellLists();
    }

    bool operator==(const Welldims& data) const {
        return this->location() == data.location() &&
            rst_cmp(*this, data);
    }

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(nWMax);
        serializer(nCWMax);
        serializer(nWGMax);
        serializer(nGMax);
        serializer(nWlistPrWellMax);
        serializer(nDynWlistMax);
        serializer(m_location);
    }

private:
    int nWMax  { 0 };
    int nCWMax { 0 };
    int nWGMax { 0 };
    int nGMax  { 0 };
    int nWlistPrWellMax  { 1 };
    int nDynWlistMax  { 1 };
    std::optional<KeywordLocation> m_location;
};

class WellSegmentDims {
public:
    WellSegmentDims();
    explicit WellSegmentDims(const Deck& deck);

    static WellSegmentDims serializationTestObject();

    int maxSegmentedWells() const
    {
        return this->nSegWellMax;
    }

    int maxSegmentsPerWell() const
    {
        return this->nSegmentMax;
    }

    int maxLateralBranchesPerWell() const
    {
        return this->nLatBranchMax;
    }

    const std::optional<KeywordLocation>& location() const
    {
        return this->location_;
    }

    bool operator==(const WellSegmentDims& data) const;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(nSegWellMax);
        serializer(nSegmentMax);
        serializer(nLatBranchMax);
        serializer(location_);
    }

private:
    int nSegWellMax;
    int nSegmentMax;
    int nLatBranchMax;
    std::optional<KeywordLocation> location_;
};

class NetworkDims {
public:
    NetworkDims();
    explicit NetworkDims(const Deck& deck);

    static NetworkDims serializationTestObject();

    int maxNONodes() const
    {
        return this->nMaxNoNodes;
    }

    int maxNoBranches() const
    {
        return this->nMaxNoBranches;
    }

    int maxNoBranchesConToNode() const
    {
        return this->nMaxNoBranchesConToNode;
    }

    bool extendedNetwork() const
    {
        return this->type_ == Type::Extended;
    }

    bool standardNetwork() const
    {
        return this->type_ == Type::Standard;
    }

    bool active() const
    {
        return this->extendedNetwork()
            || this->standardNetwork();
    }

    bool operator==(const NetworkDims& data) const;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(nMaxNoNodes);
        serializer(nMaxNoBranches);
        serializer(nMaxNoBranchesConToNode);
    }

private:
    enum class Type { None, Extended, Standard, };

    int nMaxNoNodes;
    int nMaxNoBranches;
    int nMaxNoBranchesConToNode;
    Type type_{ Type::None };
};

class AquiferDimensions {
public:
    AquiferDimensions();
    explicit AquiferDimensions(const Deck& deck);

    static AquiferDimensions serializationTestObject();

    int maxAnalyticAquifers() const
    {
        return this->maxNumAnalyticAquifers;
    }

    int maxAnalyticAquiferConnections() const
    {
        return this->maxNumAnalyticAquiferConn;
    }

    template <class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(this->maxNumAnalyticAquifers);
        serializer(this->maxNumAnalyticAquiferConn);
    }

private:
    int maxNumAnalyticAquifers;
    int maxNumAnalyticAquiferConn;
};

bool operator==(const AquiferDimensions& lhs, const AquiferDimensions& rhs);

class EclHysterConfig
{
public:
    EclHysterConfig() = default;
    explicit EclHysterConfig(const Deck& deck);

    /*!
     * \brief Return whether hysteresis is enabled in a deck, without
     * emitting configuration diagnostics.
     */
    static bool activeInDeck(const Deck& deck);

    static EclHysterConfig serializationTestObject();

    /*!
     * \brief Specify whether hysteresis is enabled or not.
     */
    //void setActive(bool yesno);

    /*!
     * \brief Returns whether hysteresis is enabled (active).
     */
    bool active() const;

    /*!
     * \brief Return the type of the hysteresis model which is used for capillary pressure.
     *
     * -1: capillary pressure hysteresis is disabled
     * 0: use the Killough model for capillary pressure hysteresis
     */
    int pcHysteresisModel() const;

    /*!
     * \brief Return the type of the hysteresis model which is used for relative permeability.
     *
     * -1: relperm hysteresis is disabled
     * 0: use the Carlson model for relative permeability hysteresis
     */
    int krHysteresisModel() const;

    /*!
     * \brief Regularisation parameter used for Killough model.
     *
     * default: 0.1
     */
    double modParamTrapped() const;

    /*!
     * \brief Curvature parameter used for capillary pressure hysteresis.
     *
     * default: 0.1
     */
    double curvatureCapPrs() const;

    /*!
     * \brief Wag hysteresis.
     */
    bool activeWag() const;

    /*!
     * \brief Do Pc scaling for scanning curves.
     */
    bool doPcScaling() const;

    /*!
     * \brief Activate fix for wetting phase killough
     */
    bool fixWettingPhaseKillough() const;

    /*!
     * \brief Extend the imbibition water relperm beyond the end of the imbibition
     *        table linearly to the drainage end point (OPM only).
     */
    bool extendImbibitionKrw() const;

    /*!
     * \brief Narrowest saturation interval on which a capillary pressure scanning
     *        curve is followed (OPM only).
     *
     * A cell with a narrower one stays on the drainage curve. With zero or a
     * negative value the scanning curve is always followed.
     *
     * default: 1e-4
     */
    double minPcScanningWidth() const;

    bool operator==(const EclHysterConfig& data) const;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(activeHyst);
        serializer(pcHystMod);
        serializer(krHystMod);
        serializer(modParamTrappedValue);
        serializer(curvatureCapPrsValue);
        serializer(activeWagHyst);
        serializer(enablePcScaling);
        serializer(enableKilloughWettingFix);
        serializer(enableImbibitionKrwExtension);
        serializer(minPcScanningWidthValue);
    }

private:
    // enable hysteresis at all
    bool activeHyst  { false };

    // the capillary pressure and the relperm hysteresis models to be used
    int pcHystMod { -1 };
    int krHystMod { -1 };
    // regularisation parameter used for Killough model
    double modParamTrappedValue { 0.1 };
    // curvature parameter for capillary pressure
    double curvatureCapPrsValue { 0.1 };

    // enable WAG hysteresis
    bool activeWagHyst  { false };

    // flag to enable Pc scaling
    bool enablePcScaling { true };

    // flag to enable Fix for wetting phase Killough
    bool enableKilloughWettingFix { true };

    // flag to extend the imbibition water relperm beyond the imbibition table
    bool enableImbibitionKrwExtension { true };

    // narrowest saturation interval of a Pc scanning curve
    double minPcScanningWidthValue { 1.0e-4 };
};

class SatFuncControls {
public:
    enum class ThreePhaseOilKrModel {
        Default,
        Stone1,
        Stone2
    };

    enum class KeywordFamily {
        Family_I,               // SGOF, SWOF, SLGOF
        Family_II,              // SGFN, SOF{2,3}, SWFN, SGWFN
        Family_III,             // GSF, WSF

        Undefined,
    };

    SatFuncControls();
    explicit SatFuncControls(const Deck& deck);
    explicit SatFuncControls(const double tolcritArg,
                             const ThreePhaseOilKrModel model,
                             const KeywordFamily family);

    static SatFuncControls serializationTestObject();

    double minimumRelpermMobilityThreshold() const
    {
        return this->tolcrit;
    }

    ThreePhaseOilKrModel krModel() const
    {
        return this->krmodel;
    }

    KeywordFamily family() const
    {
        return this->satfunc_family;
    }

    bool operator==(const SatFuncControls& rhs) const;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(tolcrit);
        serializer(krmodel);
        serializer(satfunc_family);
    }

private:
    double tolcrit;
    ThreePhaseOilKrModel krmodel = ThreePhaseOilKrModel::Default;
    KeywordFamily satfunc_family = KeywordFamily::Undefined;
};


class Nupcol {
public:
    Nupcol();
    explicit Nupcol(int min_value);
    void update(int value);
    int value() const;

    static Nupcol serializationTestObject();
    bool operator==(const Nupcol& data) const;

    template<class Serializer>
    void serializeOp(Serializer& serializer) {
        serializer(this->nupcol_value);
        serializer(this->min_nupcol);
    }

private:
    int min_nupcol;
    int nupcol_value;
};


class MechSolver
{
public:
    enum class Solver
    {
        TPSA,
        None
    };

    enum class CouplingScheme
    {
        Lagged,
        FixedStress
    };

    MechSolver() = default;

    explicit MechSolver(const Deck&);

    bool operator==(const MechSolver& data) const;

    static MechSolver serializationTestObject();

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(this->m_solver);
        serializer(this->m_coupling);
        serializer(this->m_fixed_stress_min_iter);
        serializer(this->m_fixed_stress_max_iter);
    }

    bool laggedScheme() const
    {
        return this->m_coupling == CouplingScheme::Lagged;
    }

    bool fixedStressScheme() const
    {
        return this->m_coupling == CouplingScheme::FixedStress;
    }

    int fixedStressMinIter() const
    {
        return this->m_fixed_stress_min_iter;
    }

    int fixedStressMaxIter() const
    {
        return this->m_fixed_stress_max_iter;
    }

    bool tpsa() const
    {
        return this->m_solver == Solver::TPSA;
    }

private:
    // No mechanics solver is selected unless the deck contains MECHSOLV;
    // MECH alone may be handled by an external mechanics module.
    Solver m_solver{Solver::None};
    CouplingScheme m_coupling = CouplingScheme::Lagged;
    int m_fixed_stress_min_iter{};
    int m_fixed_stress_max_iter{};
};


class Tracers {
public:
    Tracers() = default;

    explicit Tracers(const Deck& );
    int water_tracers() const;
    int gas_tracers() const;
    int oil_tracers() const;

    template<class Serializer>
    void serializeOp(Serializer& serializer) {
        serializer(this->m_oil_tracers);
        serializer(this->m_water_tracers);
        serializer(this->m_gas_tracers);
        serializer(this->m_env_tracers);
        serializer(this->diffusion_control);
        serializer(this->max_iter);
        serializer(this->min_iter);
    }

    static Tracers serializationTestObject();
    bool operator==(const Tracers& data) const;

private:
    int m_oil_tracers{};
    int m_water_tracers{};
    int m_gas_tracers{};
    int m_env_tracers{};
    bool diffusion_control{false};
    int max_iter{};
    int min_iter{};
    // The TRACERS keyword has some additional options which seem quite arcane,
    // for now not included here.
};


class Geochem {
public:
    Geochem() = default;
    Geochem(std::string file_name, double mbal_tol, double ph_tol, bool charge_balance,
            bool activated, int splay_tree)
        : m_file_name(file_name)
        , m_mbal_tol(mbal_tol)
        , m_ph_tol(ph_tol)
        , m_charge_balance(charge_balance)
        , m_activated(activated)
        , m_splay_tree(splay_tree)
    { };
    explicit Geochem(const Deck&);

    const std::string& geochem_file_name() const;
    double mbal_tol() const;
    double ph_tol() const;
    int splay_tree_resolution() const;
    bool charge_balance() const;
    bool enabled() const;

    template<class Serializer>
    void serializeOp(Serializer& serializer) {
        serializer(this->m_file_name);
        serializer(this->m_mbal_tol);
        serializer(this->m_ph_tol);
        serializer(this->m_charge_balance);
        serializer(this->m_activated);
        serializer(this->m_splay_tree);
    }
    static Geochem serializationTestObject();

    bool operator==(const Geochem& data) const;

private:
    std::string m_file_name;
    double m_mbal_tol{};
    double m_ph_tol{};
    bool m_charge_balance{false};
    bool m_activated{false};
    int m_splay_tree{0};
};

class Saltmc
{
public:
    Saltmc() = default;
    explicit Saltmc(const Deck&);

    bool operator==(const Saltmc&) const;

    bool enabled() const
    {
        return this->m_activated;
    }

    bool LaliberteCooperDensity() const
    {
        return m_laliberte_cooper_density;
    }

    static Saltmc serializationTestObject();

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(m_activated);
        serializer(m_laliberte_cooper_density);
    }

private:
    bool m_activated{false};
    bool m_laliberte_cooper_density{false};
};


class Runspec {
public:
    Runspec() = default;
    explicit Runspec( const Deck& );

    static Runspec serializationTestObject();

    time_point start_time() const noexcept;
    const UDQParams& udqParams() const noexcept;
    const Phases& phases() const noexcept;
    const Tabdims&  tabdims() const noexcept;
    const Regdims&  regdims() const noexcept;
    const Eqldims&  eqldims() const noexcept;
    const EndpointScaling& endpointScaling() const noexcept;
    const Welldims& wellDimensions() const noexcept;
    const WellSegmentDims& wellSegmentDimensions() const noexcept;
    const NetworkDims& networkDimensions() const noexcept;
    const AquiferDimensions& aquiferDimensions() const noexcept;
    int eclPhaseMask( ) const noexcept;
    const EclHysterConfig& hysterPar() const noexcept;
    const Actdims& actdims() const noexcept;
    const SatFuncControls& saturationFunctionControls() const noexcept;
    const Nupcol& nupcol() const noexcept;

    const MechSolver& mechSolver() const;

    const Tracers& tracers() const;
    const Geochem& geochem() const;
    const Saltmc& multiCompSalt() const;
    const PorosityModel& porosityModel() const noexcept;
    bool compositionalMode() const;
    std::size_t numComps() const;
    std::size_t maxGasPlantTables() const;
    bool co2Storage() const noexcept;
    bool co2Sol() const noexcept;
    bool h2Sol() const noexcept;
    bool h2Storage() const noexcept;
    bool gasWat() const noexcept;
    bool micp() const noexcept;
    bool mech() const noexcept;
    bool frac() const noexcept;
    bool temp() const noexcept;
    bool compositional() const noexcept;
    bool solutionMethodSpecified() const noexcept;
    bool biof() const noexcept;
    bool cprTrueImpesAnalytic() const noexcept;

    bool operator==(const Runspec& data) const;
    static bool rst_cmp(const Runspec& full_state, const Runspec& rst_state);

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(this->m_start_time);
        serializer(active_phases);
        serializer(m_tabdims);
        serializer(m_regdims);
        serializer(m_eqldims);
        serializer(endscale);
        serializer(welldims);
        serializer(wsegdims);
        serializer(netwrkdims);
        serializer(aquiferdims);
        serializer(udq_params);
        serializer(hystpar);
        serializer(m_actdims);
        serializer(m_sfuncctrl);
        serializer(m_nupcol);
        serializer(m_tracers);
        serializer(m_comps);
        serializer(m_max_gas_plant_tables);
        serializer(m_solution_method_specified);
        serializer(m_co2storage);
        serializer(m_co2sol);
        serializer(m_h2sol);
        serializer(m_h2storage);
        serializer(m_gaswat);
        serializer(m_micp);
        serializer(m_mech);
        serializer(m_frac);
        serializer(m_temp);
        serializer(m_mechsolver);
        serializer(m_biof);
        serializer(m_geochem);
        serializer(m_saltmc);
        serializer(m_porosity_model);
        serializer(m_cpr_true_impes_analytic);
    }

private:
    time_point m_start_time{};
    Phases active_phases{};
    Tabdims m_tabdims{};
    Regdims m_regdims{};
    Eqldims m_eqldims{};
    EndpointScaling endscale{};
    Welldims welldims{};
    WellSegmentDims wsegdims{};
    NetworkDims netwrkdims{};
    AquiferDimensions aquiferdims{};
    UDQParams udq_params{};
    EclHysterConfig hystpar{};
    Actdims m_actdims{};
    SatFuncControls m_sfuncctrl{};
    Nupcol m_nupcol{};
    MechSolver m_mechsolver{};
    Tracers m_tracers{};
    Geochem m_geochem{};
    Saltmc m_saltmc{};
    PorosityModel m_porosity_model{};
    std::size_t m_comps = 0;
    std::size_t m_max_gas_plant_tables = 0;
    bool m_solution_method_specified{false};
    bool m_co2storage{false};
    bool m_co2sol{false};
    bool m_h2sol{false};
    bool m_h2storage{false};
    bool m_gaswat{false};
    bool m_micp{false};
    bool m_mech{false};
    bool m_frac{false};
    bool m_temp{false};
    bool m_biof{false};
    bool m_cpr_true_impes_analytic{false};
};

std::size_t declaredMaxRegionID(const Runspec& rspec);

} // namespace Opm

#endif // OPM_RUNSPEC_HPP
