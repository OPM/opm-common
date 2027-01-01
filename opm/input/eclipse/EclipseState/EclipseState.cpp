/*
  Copyright 2013 Statoil ASA.

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  OPM is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/common/ErrorMacros.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/InfoLogger.hpp>
#include <opm/common/OpmLog/LogUtil.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/io/eclipse/rst/aquifer.hpp>
#include <opm/io/eclipse/rst/network.hpp>
#include <opm/io/eclipse/ERst.hpp>

#include <opm/input/eclipse/EclipseState/Grid/Box.hpp>
#include <opm/input/eclipse/EclipseState/Grid/BoxManager.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/Fault.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FaultCollection.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FIPRegionStatistics.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldProps.hpp>
#include <opm/input/eclipse/EclipseState/Grid/MULTREGTScanner.hpp>
#include <opm/input/eclipse/EclipseState/Grid/NNC.hpp>
#include <opm/input/eclipse/EclipseState/Grid/SatfuncPropertyInitializers.hpp>
#include <opm/input/eclipse/EclipseState/Grid/TransMult.hpp>
#include <opm/input/eclipse/EclipseState/IOConfig/IOConfig.hpp>
#include <opm/input/eclipse/EclipseState/InitConfig/InitConfig.hpp>
#include <opm/input/eclipse/EclipseState/SimulationConfig/SimulationConfig.hpp>
#include <opm/input/eclipse/EclipseState/Tables/TableManager.hpp>

#include <opm/input/eclipse/Units/Dimension.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Deck/DeckSection.hpp>
#include <opm/input/eclipse/Deck/Deck.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/D.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/M.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/N.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/R.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/T.hpp>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
    void verify_consistent_restart_information(const Opm::DeckKeyword& restart_keyword,
                                               const Opm::IOConfig&    io_config,
                                               const Opm::InitConfig&  init_config)
    {
        const auto  report_step = init_config.getRestartStep();
        const auto& restart_file = io_config
            .getRestartFileName(init_config.getRestartRootName(), report_step, false);

        if (!std::filesystem::exists(restart_file)) {
            throw Opm::OpmInputError {
                fmt::format("The restart file {} does not exist", restart_file),
                restart_keyword.location()
            };
        }

        if (io_config.getUNIFIN()) {
            const Opm::EclIO::ERst rst{restart_file};

            if (!rst.hasReportStepNumber(report_step)) {
                throw Opm::OpmInputError {
                    fmt::format("Report step {} not found in restart file {}",
                                report_step, restart_file),
                    restart_keyword.location()
                };
            }
        }
    }

    // A keyword inside a CARFIN ... ENDFIN block whose values the refined
    // cells do not take stops the input, as in every other local grid block.
    [[noreturn]] void refuseLgrBlockKeyword(const std::string& name,
                                            const std::string& lgrName,
                                            const Opm::KeywordLocation& location)
    {
        throw Opm::OpmInputError {
            fmt::format("{} is given for the cells of local grid {}: values "
                        "for local grid cells are not supported.", name, lgrName),
            location
        };
    }

    // The keyword of the block that sets the array, or the block's first
    // keyword when an operation such as EQUALS set it.
    Opm::KeywordLocation blockLocation(const Opm::DeckView& block,
                                       const std::string& name)
    {
        for (const auto& keyword : block) {
            if (keyword.name() == name) {
                return keyword.location();
            }
        }

        return block.empty() ? Opm::KeywordLocation{} : block.begin()->location();
    }

    // DUALPORO and DUALPERM choose the run mode and belong in RUNSPEC. The
    // porosity model reads them from the whole deck, so one placed in a later
    // section would still switch the run mode: reject it at that keyword.
    void checkDualContinuumInRunspec(const Opm::Deck& deck)
    {
        const auto later_sections = std::unordered_set<std::string> {
            "GRID", "EDIT", "PROPS", "REGIONS", "SOLUTION", "SUMMARY", "SCHEDULE",
        };

        bool in_runspec = true;
        for (std::size_t index = 0; index < deck.size(); ++index) {
            const auto& keyword = deck[index];
            if (later_sections.count(keyword.name()) > 0) {
                in_runspec = false;
            }
            else if (!in_runspec &&
                     ((keyword.name() == Opm::ParserKeywords::DUALPORO::keywordName) ||
                      (keyword.name() == Opm::ParserKeywords::DUALPERM::keywordName)))
            {
                throw Opm::OpmInputError {
                    fmt::format("{} must be specified in the RUNSPEC section.", keyword.name()),
                    keyword.location()
                };
            }
        }
    }
}

namespace Opm {

// The field_props and grid both have a relationship to the number of active
// cells, and update eachother through an inelegant dance through the
// EclispeState construction:
//
// 1. The grid is created is with the explicit ACTNUM information found in
//    the deck, including the actual ACTNUM keyword and direct ACTNUM data
//    entered in EQUALS or COPY.
//
// 2. A FieldPropsManager is created based on this initial grid.  In this
//    manager the grid plays an essential role in mapping active/inactive
//    cells.  The FieldPropsManager::actnum() function will create a new
//    ACTNUM vector based on:
//
//      1. The ACTNUM mapping from the original grid.
//      2. Direct ACTNUM manipulations.
//      3. Cells with PORV == 0
//
//    The new actnum vector will be returned by value and not used
//    internally in the fieldprops.
//
// 3. We update the grid with the new ACTNUM provided by the field props
//    manager.
//
// 4. We update the fieldprops with the ACTNUM.  Once we reach this point no
//    deactivated cell must be reactivated as a result of other processing.
//    We do support active cells becoming deactivated though--e.g., through
//    MINPV.
//
// During the EclipseState construction the grid <-> field_props update
// process is done twice, first after the initial field_props processing and
// subsequently after the processing of numerical aquifers.

    EclipseState::EclipseState(const Deck& deck)
    try
        : m_tables(            deck )
        , m_runspec(           deck )
        , m_eclipseConfig(     deck, m_runspec )
        , m_deckUnitSystem(    deck.getActiveUnitSystem() )
        , m_inputGrid(         deck, nullptr )
        , m_inputNnc(          m_inputGrid, deck)
        , m_gridDims(          deck )
        , field_props(         deck, m_runspec.phases(), m_inputGrid, m_tables, m_runspec.numComps())
        , m_simulationConfig(  m_eclipseConfig.init().restartRequested(), deck, field_props)
        , aquifer_config(      m_tables, m_inputGrid, deck, field_props)
        , compositional_config(deck, m_runspec)
        , m_transMult(         GridDims(deck), deck, field_props)
        , species_config(      deck)
        , mineral_config(      deck)
        , ionex_config(        deck)
        , tracer_config(       m_deckUnitSystem, deck, field_props)
        , wag_hyst_config(     deck)
        , co2_store_config(    deck)
    {
        this->assignRunTitle(deck);
        this->reportNumberOfActivePhases();

        if (field_props.has_double("MINPVV")) {
            this->m_inputGrid.setMINPVV(field_props.get_global_double("MINPVV"));
        }
        if (field_props.depth_edited()) {
            this->m_inputGrid.setDEPTH(field_props.get_double("DEPTH"));
        }
        checkDualContinuumInRunspec(deck);

        // The matrix-fracture coupling of a dual-continuum run is built as
        // non-neighbour connections, so NONNC would remove it in silence: the
        // run completes with the matrix continuum isolated.
        if (this->m_runspec.porosityModel().dualContinuum() &&
            this->m_simulationConfig.useNONNC())
        {
            throw OpmInputError("NONNC cannot be combined with a dual-continuum run mode: the "
                                "matrix-fracture coupling is built as non-neighbour connections "
                                "and would be removed, leaving the matrix continuum isolated.",
                                deck.get<ParserKeywords::NONNC>().back().location());
        }
        this->conveyNumericalAquiferEffects();
        this->applyDualPorosityNNC();
        if (field_props.has_double("MINPVV")) {
            field_props.deleteMINPVV();
        }
        this->initLgrs(deck);
        this->aquifer_config.load_connections(deck, m_inputGrid);
        this->checkNumericalAquifersOutsideLgrs();

        this->applyMULTXYZ();
        this->initFaults(deck);
        m_simulationConfig.m_ThresholdPressure.readFaults(deck,m_faults);

        if (this->getInitConfig().restartRequested()) {
            verify_consistent_restart_information(deck.get<ParserKeywords::RESTART>().back(),
                                                  this->getIOConfig(), this->getInitConfig());
        }
    }
    catch (const OpmInputError& opm_error) {
        OpmLog::error(opm_error.what());
        throw;
    }
    catch (const std::exception& std_error) {
        OpmLog::error(fmt::format("\nAn error occurred while creating the reservoir properties\n"
                                  "Internal error: {}\n", std_error.what()));
        throw;
    }



    const UnitSystem& EclipseState::getDeckUnitSystem() const {
        return m_deckUnitSystem;
    }

    const UnitSystem& EclipseState::getUnits() const {
        return m_deckUnitSystem;
    }

    const EclipseGrid& EclipseState::getInputGrid() const {
        return m_inputGrid;
    }

    void EclipseState::set_lgr_refinement(const std::string& lgr_label, const std::vector<double>& coord, const std::vector<double>& zcorn) {
        // Set LGR refinement in EclipseGrid. coords and zcorns must be in SI units.
        m_inputGrid.set_lgr_refinement(lgr_label, coord, zcorn);
    }

    const SimulationConfig& EclipseState::getSimulationConfig() const {
        return m_simulationConfig;
    }


    const FieldPropsManager& EclipseState::fieldProps() const {
        return this->field_props;
    }

    const FieldPropsManager& EclipseState::globalFieldProps() const {
        return this->field_props;
    }

    void EclipseState::computeFipRegionStatistics()
    {
        if (! this->fipRegionStatistics_.has_value()) {
            this->fipRegionStatistics_
                .emplace(declaredMaxRegionID(this->runspec()),
                         this->fieldProps(),
                         [](std::vector<int>&) { /* do nothing*/ });
        }
    }

    const FIPRegionStatistics& EclipseState::fipRegionStatistics() const
    {
        if (! this->fipRegionStatistics_.has_value()) {
            throw std::logic_error {
                "FIP Region Statistics have not been prepared"
            };
        }

        return *this->fipRegionStatistics_;
    }

    const TableManager& EclipseState::getTableManager() const {
        return m_tables;
    }


    /// [[deprecated]] --- use cfg().io()
    const IOConfig& EclipseState::getIOConfig() const {
        return m_eclipseConfig.io();
    }

    /// [[deprecated]] --- use cfg().io()
    IOConfig& EclipseState::getIOConfig() {
        return m_eclipseConfig.io();
    }

    /// [[deprecated]] --- use cfg().init()
    const InitConfig& EclipseState::getInitConfig() const {
        return m_eclipseConfig.init();
    }

    /// [[deprecated]] --- use cfg().init()
    InitConfig& EclipseState::getInitConfig() {
        return m_eclipseConfig.init();
    }
    /// [[deprecated]] --- use cfg()
    const EclipseConfig& EclipseState::getEclipseConfig() const {
        return cfg();
    }

    const EclipseConfig& EclipseState::cfg() const {
        return m_eclipseConfig;
    }

    const GridDims& EclipseState::gridDims() const {
        return m_gridDims;
    }

    const Runspec& EclipseState::runspec() const {
        return this->m_runspec;
    }

    const FaultCollection& EclipseState::getFaults() const {
        return m_faults;
    }

    const LgrCollection& EclipseState::getLgrs() const {
        return m_lgrs;
    }

    const WagHysteresisConfig& EclipseState::getWagHysteresis() const {
        return wag_hyst_config;
    }

    const Co2StoreConfig& EclipseState::getCo2StoreConfig() const {
        return co2_store_config;
    }

    const TransMult& EclipseState::getTransMult() const {
        return m_transMult;
    }

    TransMult& EclipseState::getTransMult() {
        return m_transMult;
    }

    const NNC& EclipseState::getInputNNC() const {
        return m_inputNnc;
    }

    const std::vector<NNCdata>& EclipseState::getPinchNNC() const {
        return m_pinchNnc;
    }

    void EclipseState::setInputNNC(const NNC& nnc) {
        m_inputNnc = nnc;
    }

    void EclipseState::setPinchNNC(std::vector<NNCdata>&& nnc) {
        m_pinchNnc = nnc;
        std::sort(m_pinchNnc.begin(), m_pinchNnc.end());
    }

    void EclipseState::appendInputNNC(const std::vector<NNCdata>& nnc) {
        for (const auto& nnc_data : nnc ) {
            this->m_inputNnc.addNNC(nnc_data.cell1, nnc_data.cell2, nnc_data.trans);
        }
    }

    bool EclipseState::hasInputNNC() const {
        return !m_inputNnc.input().empty();
    }

    bool EclipseState::hasPinchNNC() const {
        return !m_pinchNnc.empty();
    }

    bool EclipseState::hasInputLGR() const {
        return m_lgrs.size() != 0;
    }

    /*
      A numerical aquifer takes over a grid cell.  A refinement box covering
      that cell replaces it with refined cells, and nothing carries the aquifer
      across: the cell is gone from the leaf grid, its AQUCON connection has no
      face to sit on, and the INIT writer assumes an aquifer cell is never
      refined (it asserts level == 0, which a release build compiles out and
      then writes the wrong thing).  Refuse the combination instead.
    */
    void EclipseState::checkNumericalAquifersOutsideLgrs() const
    {
        if ((this->m_lgrs.size() == 0) ||
            !this->aquifer_config.hasNumericalAquifer())
        {
            return;
        }

        const auto dims = this->m_inputGrid.getNXYZ();
        for (const auto& cellId : this->aquifer_config.numericalAquifers().allAquiferCellIds()) {
            const auto i = static_cast<int>(cellId % dims[0]);
            const auto j = static_cast<int>((cellId / dims[0]) % dims[1]);
            const auto k = static_cast<int>(cellId / (static_cast<std::size_t>(dims[0]) * dims[1]));

            for (std::size_t n = 0; n < this->m_lgrs.size(); ++n) {
                const auto& lgr = this->m_lgrs.getLgr(n);
                if ((i >= lgr.I1()) && (i <= lgr.I2()) &&
                    (j >= lgr.J1()) && (j <= lgr.J2()) &&
                    (k >= lgr.K1()) && (k <= lgr.K2()))
                {
                    throw OpmInputError(fmt::format(
                        "Numerical aquifer cell ({}, {}, {}) lies inside the refinement box "
                        "'{}' ({}-{}, {}-{}, {}-{}). A refined cell cannot also be an aquifer "
                        "cell: the coarse cell is not on the leaf grid, so the aquifer has "
                        "nothing to occupy and its AQUCON connections have no face to sit on. "
                        "Move the AQUNUM cell outside the box, or shrink the box so it does "
                        "not cover it.",
                        i + 1, j + 1, k + 1, lgr.NAME(),
                        lgr.I1() + 1, lgr.I2() + 1, lgr.J1() + 1,
                        lgr.J2() + 1, lgr.K1() + 1, lgr.K2() + 1),
                        KeywordLocation{});
                }
            }
        }
    }

    void EclipseState::initLgrs(const Deck& deck) {
        if (!DeckSection::hasGRID(deck))
            return;

        const GRIDSection gridSection ( deck );

        m_lgrs = LgrCollection(gridSection, m_inputGrid, deck);
        refuseUnappliedLgrBlockKeywords(deck);

        // A refined region inside a dual-continuum grid is not supported. The well
        // connection factors of refined cells are populated from their father cell
        // without the fracture-permeability scaling the main-grid path applies, so
        // allowing the combination would produce inconsistent factors silently.
        // Refuse instead; the scaling rule and the refinement can be reconciled later.
        if (this->m_runspec.porosityModel().dualContinuum() && (m_lgrs.size() > 0)) {
            const auto& location = deck.hasKeyword<ParserKeywords::DUALPORO>()
                ? deck.get<ParserKeywords::DUALPORO>().back().location()
                : deck.get<ParserKeywords::DUALPERM>().back().location();

            throw OpmInputError("Local grid refinement is not supported in a dual-continuum run: "
                                "connection factors in refined cells would not carry the "
                                "fracture-permeability scaling applied on the main grid.",
                                location);
        }
        m_inputGrid.init_lgr_cells(m_lgrs);
        applyLgrBlockMinpv(deck);
        applyLgrBlockValues(deck);
    }

    /*
      A block's MINPV replaces the field's for its refined cells, and a graded
      block normally sets one: its finest cells are orders of magnitude below the
      field threshold, which would otherwise delete exactly the cells the
      refinement exists to create.

      Decided here, once, rather than in the grid builder, because the refined
      geometry and the father's pore volume are both to hand -- and because the
      answer has to be the same on both sides: the simulation grid's refined
      levels and the LGR grids the EGRID/INIT are written from must agree on
      which refined cells exist. It is recorded on the LGR grid, and a later
      ACTNUM change (the output grid is the input grid with the field's MINPV
      applied) only switches refined cells off, so the cells stay removed.
    */
    void EclipseState::applyLgrBlockMinpv(const Deck& deck)
    {
        if (this->m_lgrs.size() == 0) {
            return;
        }

        std::optional<std::vector<double>> porv{};

        for (std::size_t index = 0; index < this->m_lgrs.size(); ++index) {
            auto& lgr = this->m_lgrs.getLgr(index);
            if (! lgr.MINPV().has_value()) {
                continue;
            }

            if (lgr.PARENT_NAME() != "GLOBAL") {
                // Applied only to a block refining the global grid.
                const auto block = deck.lgrBlock(lgr.NAME());
                const auto minpv = std::find_if(block.begin(), block.end(), [](const auto& keyword)
                    { return (keyword.name() == "MINPV") || (keyword.name() == "MINPORV"); });
                refuseLgrBlockKeyword((minpv != block.end()) ? minpv->name() : std::string{"MINPV"},
                                      lgr.NAME(),
                                      (minpv != block.end()) ? minpv->location() : KeywordLocation{});
            }

            if (! porv.has_value()) {
                porv = this->field_props.porv(/* global = */ true);
            }

            auto& lgrGrid = this->m_inputGrid.getLGRCell(lgr.NAME());
            lgrGrid.applyBlockMinpv(this->m_inputGrid, porv.value(), lgr.MINPV().value());
            lgr.setMinpvRemoved(lgrGrid.minpvRemoved());

            const auto removed = std::count(lgrGrid.minpvRemoved().begin(),
                                            lgrGrid.minpvRemoved().end(), 1);
            if (removed > 0) {
                // A refined cell holds its father's pore volume divided by the
                // refinement, so a threshold meant for coarse cells deletes the
                // fine ones wholesale. The cell count alone does not say whether
                // that matters -- a third of the cells can be a thousandth of
                // the volume, or most of it -- so report both.
                const auto pvTotal = lgrGrid.minpvTotalPorv();
                const auto pvGone  = lgrGrid.minpvRemovedPorv();
                const auto pvFrac  = (pvTotal > 0.0) ? (100.0 * pvGone / pvTotal) : 0.0;

                const auto msg = fmt::format(
                    "CARFIN '{}': MINPV {} removed {} of {} refined cells, {:.3g}% of the "
                    "block's pore volume.", lgr.NAME(), lgr.MINPV().value(),
                    removed, lgrGrid.getCartesianSize(), pvFrac);

                if (pvFrac > 1.0) {
                    OpmLog::warning(msg + fmt::format(
                        " A refined cell holds its father's pore volume divided by the "
                        "refinement, so a threshold meant for coarse cells deletes fine "
                        "cells the refinement exists to create. Lower the block's MINPV "
                        "if that was not intended."));
                }
                else {
                    OpmLog::info(msg);
                }
            }
        }
    }

    /*
      Property values for the refined cells: each starts from its father's and
      the block's own keywords apply in local indices. Only those the simulator
      reads per refined cell are taken, the others stop the input; a block
      ACTNUM removes cells, as MINPV.
    */
    void EclipseState::applyLgrBlockValues(const Deck& deck)
    {
        static const auto honoured = std::set<std::string> {
            "PERMX", "PERMY", "PERMZ", "PORO", "NTG", "MULTPV",
        };

        for (std::size_t index = 0; index < this->m_lgrs.size(); ++index) {
            auto& lgr = this->m_lgrs.getLgr(index);
            const auto block = deck.lgrBlock(lgr.NAME());
            if (block.empty()) {
                continue;
            }

            if (lgr.PARENT_NAME() != "GLOBAL") {
                // Only a block refining the global grid gives its refined
                // cells values of their own.
                for (const auto& keyword : block) {
                    if (FieldProps::isGridPropertyKeyword(keyword.name())) {
                        refuseLgrBlockKeyword(keyword.name(), lgr.NAME(), keyword.location());
                    }
                }
                continue;
            }

            auto& lgrGrid = this->m_inputGrid.getLGRCell(lgr.NAME());
            auto values = this->field_props.lgrBlockValues(lgrGrid, block);

            // Arrays the simulator does not take for the refined cells stop
            // the input; the block's ACTNUM removes cells.
            auto refuseUnhonoured = [&block, &lgr](const auto& arrays) {
                for (const auto& array : arrays) {
                    if ((honoured.count(array.first) == 0) && (array.first != "ACTNUM")) {
                        refuseLgrBlockKeyword(array.first, lgr.NAME(),
                                              blockLocation(block, array.first));
                    }
                }
            };
            refuseUnhonoured(values.doubles);
            refuseUnhonoured(values.ints);

            if (auto actnum = values.ints.find("ACTNUM"); actnum != values.ints.end()) {
                const auto before = lgrGrid.getNumActive();
                lgrGrid.removeBlockCells(this->m_inputGrid, actnum->second);
                lgr.setMinpvRemoved(lgrGrid.minpvRemoved());
                values.ints.erase(actnum);
                OpmLog::info(fmt::format("CARFIN '{}': ACTNUM removes {} of its refined cells.",
                                         lgr.NAME(), before - lgrGrid.getNumActive()));
            }

            if (!values.empty()) {
                auto names = std::vector<std::string>{};
                for (const auto& [name, data] : values.doubles) {
                    names.push_back(name);
                }
                OpmLog::info(fmt::format("CARFIN '{}' gives its refined cells their own {}.",
                                         lgr.NAME(), fmt::join(names, ", ")));
            }

            lgr.setBlockValues(std::move(values));
        }

        this->field_props.set_lgr_block_values(this->m_lgrs);
    }

    /*
      The keywords inside a CARFIN...ENDFIN block describe the refined cells and
      are kept out of the global grid (Deck::scopeLgrBlockKeywords). N*FIN/H*FIN
      subdivide the box, MINPV thresholds the refined cells' pore volume, and the
      property keywords are applied by applyLgrBlockValues(). Stop on the rest.
    */
    void EclipseState::refuseUnappliedLgrBlockKeywords(const Deck& deck) const
    {
        for (std::size_t index = 0; index < this->m_lgrs.size(); ++index) {
            const auto& lgrName = this->m_lgrs.getLgr(index).NAME();
            const auto block = deck.lgrBlock(lgrName);

            if (block.empty()) {
                continue;
            }

            static const auto applied = std::set<std::string> {
                "NXFIN", "NYFIN", "NZFIN", "HXFIN", "HYFIN", "HZFIN",
                "MINPV", "MINPORV",
            };

            for (const auto& keyword : block) {
                if ((applied.count(keyword.name()) == 0) &&
                    !FieldProps::isGridPropertyKeyword(keyword.name()))
                {
                    refuseLgrBlockKeyword(keyword.name(), lgrName, keyword.location());
                }
            }
        }
    }


    const std::string& EclipseState::getTitle() const
    {
        return m_title;
    }

    const AquiferConfig& EclipseState::aquifer() const {
        return this->aquifer_config;
    }

    const CompositionalConfig& EclipseState::compositionalConfig() const {
        return this->compositional_config;
    }

    const SpeciesConfig& EclipseState::species() const {
        return this->species_config;
    }

    const MineralConfig& EclipseState::mineral() const {
        return this->mineral_config;
    }

    const IonExchangeConfig& EclipseState::ionExchange() const {
        return this->ionex_config;
    }

    const TracerConfig& EclipseState::tracer() const {
        return this->tracer_config;
    }

    void EclipseState::prune_global_for_schedule_run()
    {
        this->field_props.prune_global_for_schedule_run();
    }

    void EclipseState::reset_actnum(const std::vector<int>& new_actnum) {
        // Keep grid and field-property activity masks aligned.
        this->m_inputGrid.resetACTNUM(new_actnum);
        // The grid keeps numerical aquifer cells active; follow its mask.
        this->field_props.reset_actnum(this->m_inputGrid.getACTNUM());

        // Edited depths are indexed by active cell, so they move with it.
        if (this->field_props.depth_edited()) {
            this->m_inputGrid.setDEPTH(this->field_props.get_double("DEPTH"));
        }
    }

    void EclipseState::set_active_indices(const std::vector<int>& indices)
    {
        this->field_props.set_active_indices(indices);
    }

    void EclipseState::pruneDeactivatedAquiferConnections(const std::vector<std::size_t>& deactivated_cells) {
        if (this->aquifer_config.hasAnalyticalAquifer())
            this->aquifer_config.pruneDeactivatedAquiferConnections(deactivated_cells);
    }

    void EclipseState::loadRestartAquifers(const RestartIO::RstAquifer& aquifers) {
        if (aquifers.hasAnalyticAquifers())
            this->aquifer_config.loadFromRestart(aquifers, this->m_tables);
    }

    void EclipseState::appendAqufluxSchedule(const std::unordered_set<int>& ids) {
        this->aquifer_config.appendAqufluxSchedule(ids);
    }

    void EclipseState::loadRestartNetworkPressures(const RestartIO::RstNetwork& network) {
        if (!network.isActive()) return;

        this->m_restart_network_pressures = std::map<std::string, double>{};
        auto& node_pressures = this->m_restart_network_pressures.value();
        for (const auto& node : network.nodes()) {
            node_pressures[node.name] = node.pressure;
        }
    }

    void EclipseState::assignRunTitle(const Deck& deck)
    {
        if (! deck.hasKeyword<ParserKeywords::TITLE>()) {
            return;
        }

        const auto& title = deck[ParserKeywords::TITLE::keywordName]
            .back().getRecord(0).getItem(0);

        this->m_title = fmt::format("{}", fmt::join(title.getData<std::string>(), " "));
    }

    void EclipseState::reportNumberOfActivePhases() const
    {
        const auto nph = this->runspec().phases().size();
        const auto is_single_phase = nph == 1;
        const auto plural1 = is_single_phase ? std::string{""}   : std::string{"s"};
        const auto plural2 = is_single_phase ? std::string{"is"} : std::string{"are"};

        OpmLog::info(fmt::format("{} fluid phase{} {} active", nph, plural1, plural2));
    }

    void EclipseState::conveyNumericalAquiferEffects()
    {
        if (! this->aquifer_config.hasNumericalAquifer()) {
            return;
        }

        auto& numerical_aquifer = this->aquifer_config.mutableNumericalAquifers();

        numerical_aquifer.applyMinPV(this->m_inputGrid);

        // Update field_props for numerical aquifer cells.  Their input
        // permeability is kept, so the simulator must disconnect them from
        // their grid neighbours.
        this->field_props.apply_numerical_aquifers(numerical_aquifer);

        // Add NNCs between aquifer cells and first aquifer cell and aquifer
        // connections.
        this->appendInputNNC(numerical_aquifer.aquiferCellNNCs());

        this->m_transMult.applyNumericalAquifer(numerical_aquifer.allAquiferCellIds());
    }

    // Dual porosity: couple every active matrix cell to its active fracture
    // twin with one NNC carrying TR = PERMX_matrix * PORV_matrix / PORO_matrix
    // * sigma (all SI). sigma comes cell-by-cell from the SIGMAV property; a scalar
    // SIGMA arrives through the same carrier (FieldProps broadcasts it, with
    // the per-cell form taking precedence). The fracture-half entries carry
    // no meaning. A zero sigma means "no coupling" and produces no connection.
    void EclipseState::applyDualPorosityNNC()
    {
        if (! this->m_runspec.porosityModel().dualContinuum()) {
            return;
        }

        const auto& grid = this->m_inputGrid;

        if (!this->field_props.has_double("SIGMAV")) {
            OpmLog::warning("DUALPORO: neither SIGMA nor SIGMAV is present — "
                            "no matrix-fracture coupling will be created.");
            return;
        }
        const std::vector<double> sigmav = this->field_props.get_global_double("SIGMAV");

        if (!this->field_props.has_double("PERMX")) {
            OpmLog::warning("DUALPORO: PERMX is not present — "
                            "no matrix-fracture coupling will be created.");
            return;
        }
        const auto& permx = this->field_props.get_global_double("PERMX");
        const auto& poro = this->field_props.get_global_double("PORO");
        const auto porv = this->field_props.porv(/* global = */ true);

        std::vector<NNCdata> dp_nnc;
        for (std::size_t g = 0; g < grid.getCartesianSize(); ++g) {
            if (grid.isFractureCell(g)) {
                break;  // matrix cells occupy the first half of the index range
            }
            const std::size_t twin = grid.fractureTwin(g);
            if (!grid.cellActive(g) || !grid.cellActive(twin)) {
                continue;
            }

            // SIGMA and SIGMAV are checked for negative values as the GRID
            // section is read.
            const double sigma = sigmav[g];
            // The coupling takes the matrix permeability in x, as the dual-porosity
            // formulation of Warren and Root (1963) and Kazemi et al. (1976) does:
            // the shape factor SIGMA (or SIGMAV) carries the size and shape of the
            // matrix blocks, so PERMY and PERMZ do not enter it.
            //
            // The volume is the matrix bulk volume that the pore volume stands
            // for, PORV / PORO: the cell volume times NTG, scaled by every edit
            // of the pore volume (MULTPV, MULTREGP, PORV), so the exchange with
            // the fracture scales with the matrix fluid it drains. The porosity
            // itself does not enter. Without porosity that volume is undefined,
            // and the cell is not coupled.
            if (!(poro[g] > 0.0)) {
                continue;
            }
            const double trans = permx[g] * (porv[g] / poro[g]) * sigma;
            if (trans > 0.0) {
                dp_nnc.emplace_back(g, twin, trans);
            }
        }

        this->appendInputNNC(dp_nnc);

        // A deck edit that names a matrix-fracture pair would rescale the coupling the
        // run computes from SIGMA and the matrix permeability. The two mechanisms
        // disagree about who owns that transmissibility, and the edit wins silently
        // because it is applied later. Refuse rather than let a deck quietly redefine
        // the coupling: change SIGMA/SIGMAV, which is what the value is built from.
        for (const auto* edits : { &this->m_inputNnc.edit(), &this->m_inputNnc.editr() }) {
            for (const auto& e : *edits) {
                if (! grid.isTwinPair(e.cell1, e.cell2)) {
                    continue;
                }

                throw OpmInputError(fmt::format("Cells {} and {} are a matrix-fracture pair; "
                                                "their coupling transmissibility is computed "
                                                "from the shape factor and cannot be edited "
                                                "directly. Adjust SIGMA or SIGMAV instead.",
                                                e.cell1 + 1, e.cell2 + 1),
                                    this->m_inputNnc.edit_location(e));
            }
        }
    }

    void EclipseState::applyMULTXYZ()
    {
        using namespace std::string_literals;
        const auto multipliers = std::array{
           std::pair{"MULTX"s , FaceDir::XPlus},
           std::pair{"MULTX-"s, FaceDir::XMinus},
           std::pair{"MULTY"s , FaceDir::YPlus},
           std::pair{"MULTY-"s, FaceDir::YMinus},
           std::pair{"MULTZ"s , FaceDir::ZPlus},
           std::pair{"MULTZ-"s, FaceDir::ZMinus},
        };

        const auto& fp = this->field_props;
        for (const auto& [field, face] : multipliers) {
            if (fp.has_double(field))
            {
                this->m_transMult.applyMULT(fp.get_global_double(field), face);
            }
        }
    }

    void EclipseState::initFaults(const Deck& deck) {
        if (!DeckSection::hasGRID(deck))
            return;

        const GRIDSection gridSection ( deck );

        m_faults = FaultCollection(gridSection, m_inputGrid);
        setMULTFLT(gridSection);

        if (DeckSection::hasEDIT(deck)) {
            setMULTFLT(EDITSection(deck), true);
        }

        m_transMult.applyMULTFLT( m_faults );
    }


    void EclipseState::setMULTFLT(const DeckSection& section, bool edit) {
        // Set error to false
        bool error = false;
        std::map<std::string,double> prev;
        for (std::size_t index = 0; index < section.count("MULTFLT"); index++) {
            const auto& faultsKeyword = section.getKeyword("MULTFLT" , index);
            OpmLog::info(OpmInputError::format("\nApplying {keyword} in {file} line {line}", faultsKeyword.location()));
            InfoLogger logger("MULTFLT",3);
            for (auto iter = faultsKeyword.begin(); iter != faultsKeyword.end(); ++iter) {
                const auto& faultRecord = *iter;
                const std::string& faultPattern = faultRecord.getItem(0).get< std::string >(0);
                const double multFlt = faultRecord.getItem(1).get< double >(0);
                try
                {
                    for (const auto& faultName : m_faults.getFaults(faultPattern)) {
                        double multFltEdit = multFlt;
                        if (edit) {
                            const auto it = prev.find(faultName);
                            const auto& fault = m_faults.getFault(faultName);
                            if (it == prev.end()) {
                                prev[faultName] = fault.getTransMult();
                                multFltEdit *= m_faults.getFault(faultName).getTransMult();
                            } else
                                multFltEdit *= it->second;
                        }
                        m_faults.setTransMult(faultName, multFltEdit);
                        logger(fmt::format("Setting fault transmissibility multiplier {} for fault {}", multFlt, faultName));
                    }
                }
                catch (const std::exception& std_error)
                {
                    OpmLog::error(fmt::format("\nMULTFLT: Cannot set fault transmissibility multiplier\n"
                       "MULTFLT(FLTNAME) equals {} and MULT(FLT-TRS) equals {}\n"
                       "Error creating reservoir properties: {}" , faultPattern, multFlt, std_error.what()));
                    error = true;

                }
            }
        }
        // Throw if errors
        if (error) {
            throw std::invalid_argument("Error Processing MULTFLT");
        }
    }


    void EclipseState::complainAboutAmbiguousKeyword(const Deck& deck, const std::string& keywordName) {
        OpmLog::error("The " + keywordName + " keyword must be unique in the deck. Ignoring all!");
        const auto keywords = deck.getKeywordList(keywordName);
        for (const auto* kw : keywords) {
            const std::string msg = "Ambiguous keyword " + keywordName + " defined here";
            OpmLog::error(Log::fileMessage(kw->location(), msg));
        }
    }


    /*
      The apply_schedule_keywords can apply a small set of keywords from the
      Schdule section for transmissibility scaling; the currently supported
      keywords are: {MULTFLT, MULTX, MULTX-, MULTY, MULTY-, MULTZ, MULTZ-}.

      Observe that the multiplier scalars which are in the schedule section are
      applied by multiplying with the transmissibility which has already been
      calculated, i.e. to increase the permeability you must use a multiplier
      greater than one.
    */
    void EclipseState::apply_schedule_keywords(const std::vector<DeckKeyword>& keywords) {
        using namespace ParserKeywords;
        static const std::unordered_set<std::string> multipliers = {"MULTFLT", "MULTX", "MULTX-", "MULTY", "MULTY-", "MULTZ", "MULTZ-"};
        for (const auto& keyword : keywords) {
            if (keyword.is<MULTFLT>()) {
                for (const auto& record : keyword) {
                    const std::string& faultName = record.getItem<MULTFLT::fault>().get< std::string >(0);
                    auto& fault = m_faults.getFault( faultName );
                    auto multflt = record.getItem<MULTFLT::factor>().get< double >(0);

                    fault.setTransMult( multflt );
                    m_transMult.applyMULTFLT( fault );
                }
            }

            if (multipliers.count(keyword.name()) == 1)
                OpmLog::info(fmt::format("Apply transmissibility multiplier: {}", keyword.name()));
        }

        // After loadbalancing field_props is a nullptr on all processes except
        // the one with rank zero. Currently, the simulator should to take care
        // about communicating the field properties. I does not seem to do that,
        // though. Only the transmissibility multipliers will get broadcasted.
        if (this->field_props.is_usable())
        {
            this->field_props.apply_schedule_keywords(keywords);
            this->applyMULTXYZ();
        }
    }


namespace {

template <typename T>
bool rst_cmp_obj(const T& full_arg, const T& rst_arg, const std::string& object_name) {
    if (full_arg == rst_arg)
        return true;

    fmt::print("Difference in {}\n", object_name);
    return false;
}

}
    bool EclipseState::rst_cmp(const EclipseState& full_state, const EclipseState& rst_state) {
        return Runspec::rst_cmp(full_state.m_runspec, rst_state.m_runspec) &&
            EclipseConfig::rst_cmp(full_state.m_eclipseConfig, rst_state.m_eclipseConfig) &&
            UnitSystem::rst_cmp(full_state.m_deckUnitSystem, rst_state.m_deckUnitSystem) &&
            FieldPropsManager::rst_cmp(full_state.field_props, rst_state.field_props) &&
            SimulationConfig::rst_cmp(full_state.m_simulationConfig, rst_state.m_simulationConfig) &&
            rst_cmp_obj(full_state.m_tables, rst_state.m_tables, "Tables") &&
            rst_cmp_obj(full_state.m_inputGrid, rst_state.m_inputGrid, "Inputgrid") &&
            rst_cmp_obj(full_state.m_inputNnc, rst_state.m_inputNnc, "NNC") &&
            rst_cmp_obj(full_state.m_gridDims, rst_state.m_gridDims, "Grid dims") &&
            rst_cmp_obj(full_state.aquifer_config, rst_state.aquifer_config, "AquiferConfig") &&
            rst_cmp_obj(full_state.compositional_config, rst_state.compositional_config, "CompositionalConfig") &&
            rst_cmp_obj(full_state.m_transMult, rst_state.m_transMult, "TransMult") &&
            rst_cmp_obj(full_state.m_faults, rst_state.m_faults, "Faults") &&
            rst_cmp_obj(full_state.m_title, rst_state.m_title, "Title") &&
            rst_cmp_obj(full_state.species_config, rst_state.species_config, "SpeciesConfig") &&
            rst_cmp_obj(full_state.mineral_config, rst_state.mineral_config, "MineralConfig") &&
            rst_cmp_obj(full_state.ionex_config, rst_state.ionex_config, "IonExchangeConfig") &&
            rst_cmp_obj(full_state.tracer_config, rst_state.tracer_config, "Tracer");
    }

}
