/*
  Copyright 2020 Statoil ASA.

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

#include "KeywordHandlers.hpp"

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/LogUtil.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/Python/Python.hpp>

#include <opm/input/eclipse/EclipseState/Aquifer/AquiferFlux.hpp>

#include <opm/input/eclipse/Schedule/Action/Actions.hpp>
#include <opm/input/eclipse/Schedule/Action/PyAction.hpp>
#include <opm/input/eclipse/Schedule/Events.hpp>
#include <opm/input/eclipse/Schedule/ScheduleState.hpp>
#include <opm/input/eclipse/Schedule/ScheduleStatic.hpp>
#include <opm/input/eclipse/Schedule/SummaryState.hpp>
#include <opm/input/eclipse/Schedule/Tuning.hpp>
#include <opm/input/eclipse/Schedule/VFPProdTable.hpp>

#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Phase.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/C.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/E.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/F.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/N.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/P.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/S.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/T.hpp>

#include "GasLiftOptKeywordHandlers.hpp"
#include "Group/GroupKeywordHandlers.hpp"
#include "Group/GuideRateKeywordHandlers.hpp"
#include <opm/input/eclipse/Schedule/ScheduleGrid.hpp>

#include "HandlerContext.hpp"
#include "MixingRateControlKeywordHandlers.hpp"
#include "MSW/MSWKeywordHandlers.hpp"
#include "Network/NetworkKeywordHandlers.hpp"
#include "ResCoup/ReservoirCouplingKeywordHandlers.hpp"
#include "RXXKeywordHandlers.hpp"
#include "UDQ/UDQKeywordHandlers.hpp"
#include "Well/GridIndependentWellKeywordHandlers.hpp"
#include "Well/WellCompletionKeywordHandlers.hpp"
#include "Well/WellKeywordHandlers.hpp"
#include "Well/WellPropertiesKeywordHandlers.hpp"

#include <fmt/format.h>

#include <array>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace Opm {

namespace {

void handleAQUCT(const HandlerContext& handlerContext)
{
    throw OpmInputError("AQUCT is not supported as SCHEDULE keyword", handlerContext.keyword.location());
}

void handleAQUFETP(const HandlerContext& handlerContext)
{
    throw OpmInputError("AQUFETP is not supported as SCHEDULE keyword", handlerContext.keyword.location());
}

void handleAQUFLUX(HandlerContext& handlerContext)
{
    auto& aqufluxs = handlerContext.state().aqufluxs;
    for (const auto& record : handlerContext.keyword) {
        const auto aquifer = SingleAquiferFlux { record };
        aqufluxs.insert_or_assign(aquifer.id, aquifer);
    }
}

void handleBCProp(HandlerContext& handlerContext)
{
    auto& bcstate = handlerContext.state().bcstate;
    for (const auto& record : handlerContext.keyword) {
        bcstate.updateBCProp(record);
    }
}

void handleBCMech(HandlerContext& handlerContext)
{
    auto& bcstate = handlerContext.state().bcstate;
    for (const auto& record : handlerContext.keyword) {
        bcstate.updateBCMech(record);
    }
}

void handleBCTracer(HandlerContext& handlerContext)
{
    auto& bcstate = handlerContext.state().bcstate;
    for (const auto& record : handlerContext.keyword) {
        bcstate.updateBCTracer(record);
    }
}

void handleSource(HandlerContext& handlerContext)
{
    using SourceKey = ParserKeywords::SOURCE;
    // The component names are checked by the simulator, which knows which ones the run has. The cells are checked here: a
    // source in a cell that is not in the grid is an input error, and one in an inactive cell is never applied.
    const auto* grid = handlerContext.grid.get_grid();
    auto new_source = handlerContext.state().source.get();
    for (const auto& record : handlerContext.keyword) {
        if (grid != nullptr) {
            const std::array<int, 3> ijk {record.getItem<SourceKey::I>().get<int>(0),
                                          record.getItem<SourceKey::J>().get<int>(0),
                                          record.getItem<SourceKey::K>().get<int>(0)};
            const auto dims = grid->getNXYZ();
            for (std::size_t d = 0; d < 3; ++d) {
                if (ijk[d] < 1 || ijk[d] > dims[d]) {
                    throw OpmInputError(fmt::format("SOURCE: the cell ({}, {}, {}) is outside the grid of {} x {} x {} cells",
                                                    ijk[0], ijk[1], ijk[2], dims[0], dims[1], dims[2]),
                                        handlerContext.keyword.location());
                }
            }
            if (!grid->cellActive(ijk[0] - 1, ijk[1] - 1, ijk[2] - 1)) {
                const auto msg_fmt = fmt::format("SOURCE: the cell ({}, {}, {}) is inactive, the source is not used\n"
                                                 "In {{file}} line {{line}}",
                                                 ijk[0], ijk[1], ijk[2]);
                OpmLog::warning(OpmInputError::format(msg_fmt, handlerContext.keyword.location()));
            }
        }
        new_source.updateSource(record);
    }
    handlerContext.state().source.update(std::move(new_source));
}

void handleEXIT(HandlerContext& handlerContext)
{
    using ES = ParserKeywords::EXIT;
    int status = handlerContext.keyword.getRecord(0).getItem<ES::STATUS_CODE>().get<int>(0);
    OpmLog::info("Simulation exit with status: " +
                 std::to_string(status) +
                 " requested by an action keyword at report_step: " +
                 std::to_string(handlerContext.currentStep));
    handlerContext.setExitCode(status);
}

void handleFBHPDEF(HandlerContext& handlerContext)
{
    using FBHP = ParserKeywords::FBHPDEF;
    const auto& record = handlerContext.keyword.getRecord(0);
    ScheduleState::BHPDefaults bhp_defaults;
    const auto& prod_limit = record.getItem<FBHP::TARGET_BHP>();
    const auto& inj_limit = record.getItem<FBHP::LIMIT_BHP>();
    if (!(prod_limit.defaultApplied(0) && inj_limit.defaultApplied(0))) {
        bhp_defaults.prod_target = prod_limit.getSIDouble(0);
        bhp_defaults.inj_limit = inj_limit.getSIDouble(0);
    }
    handlerContext.state().bhp_defaults.update(std::move(bhp_defaults));
}

void handleMESSAGES(HandlerContext& handlerContext)
{
    handlerContext.state().message_limits().update( handlerContext.keyword );
}

void handleGEOKeyword(HandlerContext& handlerContext)
{
    handlerContext.state().geo_keywords().push_back(handlerContext.keyword);
    handlerContext.state().events().addEvent( ScheduleEvents::GEO_MODIFIER );
    handlerContext.record_tran_change();
}

void handleMXUNSUPP(HandlerContext& handlerContext)
{
    std::string msg_fmt = fmt::format("Problem with keyword {{keyword}} at report step {}\n"
                                      "In {{file}} line {{line}}\n"
                                      "OPM does not support grid property modifier {} in the Schedule section", handlerContext.currentStep, handlerContext.keyword.name());
    OpmLog::warning(OpmInputError::format(msg_fmt, handlerContext.keyword.location()));
}

void handleNEXTSTEP(HandlerContext& handlerContext)
{
    const auto& record = handlerContext.keyword[0];
    auto next_tstep = record.getItem<ParserKeywords::NEXTSTEP::MAX_STEP>().getSIDouble(0);
    auto apply_to_all = DeckItem::to_bool( record.getItem<ParserKeywords::NEXTSTEP::APPLY_TO_ALL>().get<std::string>(0) );

    handlerContext.state().next_tstep = NextStep{next_tstep, apply_to_all};
    handlerContext.state().events().addEvent(ScheduleEvents::TUNING_CHANGE);
}

void handleLGROnOff(HandlerContext& handlerContext, const bool active)
{
    const auto& record = handlerContext.keyword.getRecord(0);

    const auto& nameItem = record.getItem("LOCAL_GRID_REFINEMENT");
    if (! nameItem.hasValue(0)) {
        throw OpmInputError(fmt::format("{} requires the name of a local grid refinement",
                                        handlerContext.keyword.name()),
                            handlerContext.keyword.location());
    }
    const auto lgr_name = nameItem.getTrimmedString(0);

    // Validate the name whenever the grid is available; an empty label table
    // then means the run has no LGRs at all.
    if ((handlerContext.grid.get_grid() != nullptr) &&
        ! handlerContext.grid.has_lgr(lgr_name))
    {
        throw OpmInputError(fmt::format("Unknown local grid refinement '{}'",
                                        lgr_name),
                            handlerContext.keyword.location());
    }

    const auto& wellsItem = record.getItem("ACTIVE_WELLS");
    if (wellsItem.hasValue(0) && ! wellsItem.defaultApplied(0) &&
        (wellsItem.get<int>(0) != 0))
    {
        OpmLog::warning(OpmInputError::format(
            "Problem with keyword {keyword}\n"
            "In {file} line {line}\n"
            "The well-activation item is not supported and is ignored",
            handlerContext.keyword.location()));
    }

    handlerContext.state().update_lgr_active(lgr_name, active);
}

void handleLGRON(HandlerContext& handlerContext)
{
    handleLGROnOff(handlerContext, true);
}

void handleLGROFF(HandlerContext& handlerContext)
{
    handleLGROnOff(handlerContext, false);
}

void handleNUPCOL(HandlerContext& handlerContext)
{
    const int nupcol = handlerContext.keyword.getRecord(0).getItem<ParserKeywords::NUPCOL::NUM_ITER>().get<int>(0);

    if (handlerContext.keyword.getRecord(0).getItem<ParserKeywords::NUPCOL::NUM_ITER>().defaultApplied(0)) {
        std::string msg = "OPM Flow uses 12 as default NUPCOL value";
        OpmLog::note(msg);
    }

    handlerContext.state().update_nupcol(nupcol);
}

void handlePYACTION(HandlerContext& handlerContext)
{
    if (!handlerContext.static_schedule().m_python_handle->enabled()) {
        //Must have a real Python instance here - to ensure that IMPORT works
        const auto& loc = handlerContext.keyword.location();
        throw OpmInputError("This version of flow is built without support for Python. The Keyword PYACTION is ignored.", loc);
    }

    const auto& keyword = handlerContext.keyword;
    const auto& name = keyword.getRecord(0).getItem<ParserKeywords::PYACTION::NAME>().get<std::string>(0);
    const auto& run_count = Action::PyAction::from_string( keyword.getRecord(0).getItem<ParserKeywords::PYACTION::RUN_COUNT>().get<std::string>(0) );
    const auto& module_arg = keyword.getRecord(1).getItem<ParserKeywords::PYACTION::FILENAME>().get<std::string>(0);
    std::string module;
    if (handlerContext.static_schedule().m_input_path.empty()) {
        module = module_arg;
    } else {
        module = handlerContext.static_schedule().m_input_path + "/" + module_arg;
    }

    Action::PyAction pyaction(handlerContext.static_schedule().m_python_handle, name, run_count, module);
    auto new_actions = handlerContext.state().actions.get();
    new_actions.add(pyaction);
    handlerContext.state().actions.update( std::move(new_actions) );
}

void handleSUMTHIN(HandlerContext& handlerContext)
{
    auto value = handlerContext.keyword.getRecord(0).getItem(0).getSIDouble(0);
    handlerContext.state().update_sumthin( value );
}

void handleTUNING(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::TUNING;

    const auto numrecords = handlerContext.keyword.size();
    auto tuning = handlerContext.state().tuning();

    // local helpers
    auto nondefault_or_previous_double = [](const Opm::DeckRecord& rec, const std::string& item_name, double previous_value) {
        const auto& deck_item = rec.getItem(item_name);
        return deck_item.defaultApplied(0) ? previous_value : rec.getItem(item_name).get< double >(0);
    };

    auto nondefault_or_previous_int = [](const Opm::DeckRecord& rec, const std::string& item_name, int previous_value) {
        const auto& deck_item = rec.getItem(item_name);
        return deck_item.defaultApplied(0) ? previous_value : rec.getItem(item_name).get< int >(0);
    };

    auto nondefault_or_previous_sidouble = [](const Opm::DeckRecord& rec, const std::string& item_name, double previous_value) {
        const auto& deck_item = rec.getItem(item_name);
        return deck_item.defaultApplied(0) ? previous_value : rec.getItem(item_name).getSIDouble(0);
    };

    // \Note No TSTINIT value should not be used unless explicitly non-defaulted, hence removing value by default
    // \Note (exception is the first time step, which is handled by the Tuning constructor)
    tuning.TSINIT = std::nullopt;

    if (numrecords > 0) {
        const auto& record1 = handlerContext.keyword.getRecord(0);

        // \Note A value indicates TSINIT was set in this record
        if (const auto& deck_item = record1.getItem<Kw::TSINIT>(); !deck_item.defaultApplied(0))
            tuning.TSINIT = std::optional<double>{ record1.getItem<Kw::TSINIT>().getSIDouble(0) };

        tuning.TSMAXZ = nondefault_or_previous_sidouble(record1, "TSMAXZ", tuning.TSMAXZ);
        tuning.TSMINZ = nondefault_or_previous_sidouble(record1, "TSMINZ", tuning.TSMINZ);
        tuning.TSMCHP = nondefault_or_previous_sidouble(record1, "TSMCHP", tuning.TSMCHP);
        tuning.TSFMAX = nondefault_or_previous_double(record1, "TSFMAX", tuning.TSFMAX);
        tuning.TSFMIN = nondefault_or_previous_double(record1, "TSFMIN", tuning.TSFMIN);
        tuning.TSFCNV = nondefault_or_previous_double(record1, "TSFCNV", tuning.TSFCNV);
        tuning.TFDIFF = nondefault_or_previous_double(record1, "TFDIFF", tuning.TFDIFF);
        tuning.THRUPT = nondefault_or_previous_double(record1, "THRUPT", tuning.THRUPT);

        const auto& TMAXWCdeckItem = record1.getItem<Kw::TMAXWC>();
        if (TMAXWCdeckItem.hasValue(0)) {
            tuning.TMAXWC_has_value = true;
            tuning.TMAXWC = nondefault_or_previous_sidouble(record1, "TMAXWC", tuning.TMAXWC);
        }
    }

    if (numrecords > 1) {
        const auto& record2 = handlerContext.keyword.getRecord(1);

        tuning.TRGTTE = nondefault_or_previous_double(record2, "TRGTTE", tuning.TRGTTE);
        tuning.TRGCNV = nondefault_or_previous_double(record2, "TRGCNV", tuning.TRGCNV);
        tuning.TRGMBE = nondefault_or_previous_double(record2, "TRGMBE", tuning.TRGMBE);
        tuning.TRGLCV = nondefault_or_previous_double(record2, "TRGLCV", tuning.TRGLCV);
        tuning.XXXTTE = nondefault_or_previous_double(record2, "XXXTTE", tuning.XXXTTE);
        tuning.XXXCNV = nondefault_or_previous_double(record2, "XXXCNV", tuning.XXXCNV);
        tuning.XXXMBE = nondefault_or_previous_double(record2, "XXXMBE", tuning.XXXMBE);
        tuning.XXXLCV = nondefault_or_previous_double(record2, "XXXLCV", tuning.XXXLCV);
        tuning.XXXWFL = nondefault_or_previous_double(record2, "XXXWFL", tuning.XXXWFL);
        tuning.TRGFIP = nondefault_or_previous_double(record2, "TRGFIP", tuning.TRGFIP);

        const auto& TRGSFTdeckItem = record2.getItem<Kw::TRGSFT>();
        if (TRGSFTdeckItem.hasValue(0)) {
            tuning.TRGSFT_has_value = true;
            tuning.TRGSFT = nondefault_or_previous_double(record2, "TRGSFT", tuning.TRGSFT);
        }
        else {
            tuning.TRGSFT_has_value = false;
        }

        tuning.THIONX = nondefault_or_previous_double(record2, "THIONX", tuning.THIONX);
        tuning.TRWGHT = nondefault_or_previous_int(record2, "TRWGHT", tuning.TRWGHT);

        // Check for no supported records from the deck to write as a warning.
        // We check if the deck values are different from the default ones, since the method
        // record.getItem("").hasValue(0) does not differentiate between deck and default values.
        // An alternative is to remove the default values for the not supported items in TUNING
        // and use record.getItem("").hasValue(0).
        tuning.TRGTTE_has_value = !record2.getItem<Kw::TRGTTE>().defaultApplied(0);
        tuning.TRGLCV_has_value = !record2.getItem<Kw::TRGLCV>().defaultApplied(0);
        tuning.XXXTTE_has_value = !record2.getItem<Kw::XXXTTE>().defaultApplied(0);
        tuning.XXXLCV_has_value = !record2.getItem<Kw::XXXLCV>().defaultApplied(0);
        tuning.XXXWFL_has_value = !record2.getItem<Kw::XXXWFL>().defaultApplied(0);
        tuning.TRGFIP_has_value = !record2.getItem<Kw::TRGFIP>().defaultApplied(0);
        tuning.THIONX_has_value = !record2.getItem<Kw::THIONX>().defaultApplied(0);
        tuning.TRWGHT_has_value = !record2.getItem<Kw::TRWGHT>().defaultApplied(0);
    }

    if (numrecords > 2) {
        const auto& record3 = handlerContext.keyword.getRecord(2);

        tuning.NEWTMX = nondefault_or_previous_int(record3, "NEWTMX", tuning.NEWTMX);
        tuning.NEWTMN = nondefault_or_previous_int(record3, "NEWTMN", tuning.NEWTMN);
        tuning.LITMAX = nondefault_or_previous_int(record3, "LITMAX", tuning.LITMAX);
        tuning.LITMIN = nondefault_or_previous_int(record3, "LITMIN", tuning.LITMIN);
        tuning.MXWSIT = nondefault_or_previous_int(record3, "MXWSIT", tuning.MXWSIT);
        tuning.MXWPIT = nondefault_or_previous_int(record3, "MXWPIT", tuning.MXWPIT);
        tuning.DDPLIM = nondefault_or_previous_sidouble(record3, "DDPLIM", tuning.DDPLIM);
        tuning.DDSLIM = nondefault_or_previous_double(record3, "DDSLIM", tuning.DDSLIM);
        tuning.TRGDPR = nondefault_or_previous_sidouble(record3, "TRGDPR", tuning.TRGDPR);

        const auto& XXXDPRdeckItem = record3.getItem<Kw::XXXDPR>();
        if (XXXDPRdeckItem.hasValue(0)) {
            tuning.XXXDPR_has_value = true;
            tuning.XXXDPR = nondefault_or_previous_sidouble(record3, "XXXDPR", tuning.XXXDPR);
        }
        else {
            tuning.XXXDPR_has_value = false;
        }

        tuning.MNWRFP = nondefault_or_previous_int(record3, "MNWRFP", tuning.MNWRFP);

        // Check for no supported records from the deck to write as a warning.
        tuning.LITMAX_has_value = !record3.getItem<Kw::LITMAX>().defaultApplied(0);
        tuning.LITMIN_has_value = !record3.getItem<Kw::LITMIN>().defaultApplied(0);
        tuning.MXWSIT_has_value = !record3.getItem<Kw::MXWSIT>().defaultApplied(0);
        tuning.MXWPIT_has_value = !record3.getItem<Kw::MXWPIT>().defaultApplied(0);
        tuning.DDPLIM_has_value = !record3.getItem<Kw::DDPLIM>().defaultApplied(0);
        tuning.DDSLIM_has_value = !record3.getItem<Kw::DDSLIM>().defaultApplied(0);
        tuning.TRGDPR_has_value = !record3.getItem<Kw::TRGDPR>().defaultApplied(0);
        tuning.MNWRFP_has_value = !record3.getItem<Kw::MNWRFP>().defaultApplied(0);
    }

    handlerContext.state().update_tuning( std::move( tuning ));
    handlerContext.state().events().addEvent(ScheduleEvents::TUNING_CHANGE);
}

void handleTUNINGDP(HandlerContext& handlerContext)
{
    // Get TUNINGDP state and records
    auto tuning_dp = handlerContext.state().tuning_dp();
    const auto& record = handlerContext.keyword.getRecord(0);

    // Update defaults if first time handling TUNINGDP
    if (!tuning_dp.defaults_updated) {
        tuning_dp.set_defaults();
    }

    // Local helpers
    auto nondefault_or_previous_double = [](const Opm::DeckRecord& rec, const std::string& item_name, double previous_value) {
        const auto& deck_item = rec.getItem(item_name);
        return deck_item.defaultApplied(0) ? previous_value : rec.getItem(item_name).get< double >(0);
    };

    auto nondefault_or_previous_sidouble = [](const Opm::DeckRecord& rec, const std::string& item_name, double previous_value) {
        const auto& deck_item = rec.getItem(item_name);
        return deck_item.defaultApplied(0) ? previous_value : rec.getItem(item_name).getSIDouble(0);
    };

    // Parse records
    // NOTE: TRGLCV and XXXLCV are the same as in TUNING and must be parsed the same way
    tuning_dp.TRGLCV = nondefault_or_previous_double(record, "TRGLCV", tuning_dp.TRGLCV);
    tuning_dp.XXXLCV = nondefault_or_previous_double(record, "XXXLCV", tuning_dp.XXXLCV);
    tuning_dp.TRGDDP = nondefault_or_previous_sidouble(record, "TRGDDP", tuning_dp.TRGDDP);
    tuning_dp.TRGDDS = nondefault_or_previous_double(record, "TRGDDS", tuning_dp.TRGDDS);
    tuning_dp.TRGDDRS = nondefault_or_previous_sidouble(record, "TRGDDRS", tuning_dp.TRGDDRS);
    tuning_dp.TRGDDRV = nondefault_or_previous_sidouble(record, "TRGDDRV", tuning_dp.TRGDDRV);

    // See handleTUNING for TRGLCV_has_value and XXXLCV_has_value
    tuning_dp.TRGLCV_has_value = !record.getItem<ParserKeywords::TUNINGDP::TRGLCV>().defaultApplied(0);
    tuning_dp.XXXLCV_has_value = !record.getItem<ParserKeywords::TUNINGDP::XXXLCV>().defaultApplied(0);

    // Update state and events
    handlerContext.state().update_tuning_dp( std::move(tuning_dp) );
    handlerContext.state().events().addEvent(ScheduleEvents::TUNINGDP_CHANGE);
}

void handleCVCRIT(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::CVCRIT;

    // Every item has a default, so the keyword starts from the defaults
    // rather than from an earlier CVCRIT
    auto cvcrit = Cvcrit{};
    const auto& record = handlerContext.keyword.getRecord(0);

    const auto set = [](const DeckItem& item, auto& value, auto get) {
        if (!item.defaultApplied(0)) {
            value = get(item);
        }
    };
    const auto siDouble = [](const DeckItem& item) { return item.getSIDouble(0); };
    const auto asDouble = [](const DeckItem& item) { return item.get<double>(0); };
    const auto asInt = [](const DeckItem& item) { return item.get<int>(0); };

    set(record.getItem<Kw::PRESSURE_CHANGE_TOLERANCE>(),
        cvcrit.pressure_change_tolerance, siDouble);
    set(record.getItem<Kw::MAX_NONLINEAR_ITERATIONS>(), cvcrit.max_nonlinear_iterations, asInt);
    set(record.getItem<Kw::LINEAR_RESIDUAL_REDUCTION>(),
        cvcrit.linear_residual_reduction, asDouble);
    set(record.getItem<Kw::MAX_LINEAR_ITERATIONS>(), cvcrit.max_linear_iterations, asInt);
    set(record.getItem<Kw::FUGACITY_ERROR_TOLERANCE>(), cvcrit.fugacity_error_tolerance, asDouble);
    set(record.getItem<Kw::MIN_LINEAR_ITERATIONS>(), cvcrit.min_linear_iterations, asInt);
    set(record.getItem<Kw::SPECIFIC_VOLUME_CHANGE_TOLERANCE>(),
        cvcrit.specific_volume_change_tolerance, asDouble);
    set(record.getItem<Kw::TEMPERATURE_CHANGE_TOLERANCE>(),
        cvcrit.temperature_change_tolerance, siDouble);
    set(record.getItem<Kw::MIN_NONLINEAR_ITERATIONS>(), cvcrit.min_nonlinear_iterations, asInt);
    set(record.getItem<Kw::RESIDUAL_MAX_NORM_TOLERANCE>(),
        cvcrit.residual_max_norm_tolerance, asDouble);
    set(record.getItem<Kw::RESIDUAL_SUM_TOLERANCE>(), cvcrit.residual_sum_tolerance, asDouble);
    set(record.getItem<Kw::MAX_MOLAR_DENSITY_CHANGE>(), cvcrit.max_molar_density_change, asDouble);
    set(record.getItem<Kw::MAX_TEMPERATURE_CHANGE>(), cvcrit.max_temperature_change, siDouble);
    set(record.getItem<Kw::MAX_PRESSURE_CHANGE>(), cvcrit.max_pressure_change, siDouble);
    set(record.getItem<Kw::MSW_MAX_ITERATIONS>(), cvcrit.msw_max_iterations, asInt);
    set(record.getItem<Kw::MSW_MOLAR_DENSITY_TOLERANCE>(),
        cvcrit.msw_molar_density_tolerance, siDouble);
    set(record.getItem<Kw::MSW_MOLAR_RATE_TOLERANCE>(), cvcrit.msw_molar_rate_tolerance, siDouble);
    set(record.getItem<Kw::MSW_ENERGY_DENSITY_TOLERANCE>(),
        cvcrit.msw_energy_density_tolerance, siDouble);
    set(record.getItem<Kw::MSW_VELOCITY_TOLERANCE>(), cvcrit.msw_velocity_tolerance, siDouble);
    set(record.getItem<Kw::MSW_MOLAR_RESIDUAL_TOLERANCE>(),
        cvcrit.msw_molar_residual_tolerance, siDouble);
    set(record.getItem<Kw::MSW_ENERGY_RESIDUAL_TOLERANCE>(),
        cvcrit.msw_energy_residual_tolerance, siDouble);
    set(record.getItem<Kw::MSW_MAX_PRESSURE_CHANGE>(), cvcrit.msw_max_pressure_change, siDouble);
    set(record.getItem<Kw::MSW_MAX_SPECIFIC_VOLUME_CHANGE>(),
        cvcrit.msw_max_specific_volume_change, asDouble);
    set(record.getItem<Kw::MSW_MAX_TEMPERATURE_CHANGE>(),
        cvcrit.msw_max_temperature_change, siDouble);
    set(record.getItem<Kw::ADDITIONAL_RESIDUAL_MAX_NORM_TOLERANCE>(),
        cvcrit.additional_residual_max_norm_tolerance, asDouble);
    set(record.getItem<Kw::ADDITIONAL_RESIDUAL_SUM_TOLERANCE>(),
        cvcrit.additional_residual_sum_tolerance, asDouble);

    handlerContext.state().update_cvcrit(std::move(cvcrit));
    handlerContext.state().events().addEvent(ScheduleEvents::CVCRIT_CHANGE);
}

void handleVFPINJ(HandlerContext& handlerContext)
{
    auto table = VFPInjTable(handlerContext.keyword,
                             handlerContext.static_schedule().m_unit_system);
    handlerContext.state().events().addEvent( ScheduleEvents::VFPINJ_UPDATE );
    handlerContext.state().vfpinj.update( std::move(table) );
}

/// Handle the VFPPROD keyword: create the production VFP table and register it
/// in the schedule state.
///
/// In a run without an oil phase the oil rate is zero, so a table given in
/// terms of oil cannot be evaluated. Such a table would give a meaningless
/// BHP and any well using it would silently produce nothing, so it is
/// rejected when the keyword is read. A table is rejected if
///  - its flow type is FLO=OIL, or
///  - its water fraction type is WFR=WOR and the WFR axis has more than one
///    value, or
///  - its gas fraction type is GFR=GOR and the GFR axis has more than one
///    value.
///
/// A ratio axis with a single value is accepted, because the lookup does not
/// interpolate in that axis and the ratio therefore has no effect on the BHP.
///
/// @param[in,out] handlerContext  Keyword, schedule state and static schedule
///                                data. The new table is stored in the state.
///
/// @throws OpmInputError if the run has no oil phase and the table depends on
///         oil.
void handleVFPPROD(HandlerContext& handlerContext)
{
    auto table = VFPProdTable(handlerContext.keyword,
                              handlerContext.static_schedule().gaslift_opt_active,
                              handlerContext.static_schedule().m_unit_system);

    if (!handlerContext.static_schedule().m_runspec.phases().active(Phase::OIL)) {
        std::string oil_terms;
        if (table.getFloType() == VFPProdTable::FLO_TYPE::FLO_OIL) {
            oil_terms += " FLO=OIL";
        }
        if (table.getWFRType() == VFPProdTable::WFR_TYPE::WFR_WOR
            && table.getWFRAxis().size() > 1) {
            oil_terms += " WFR=WOR";
        }
        if (table.getGFRType() == VFPProdTable::GFR_TYPE::GFR_GOR
            && table.getGFRAxis().size() > 1) {
            oil_terms += " GFR=GOR";
        }
        if (!oil_terms.empty()) {
            throw OpmInputError(fmt::format("VFPPROD table {} depends on oil ({}), but the oil phase "
                                            "is not active in this run. Define the table in terms that "
                                            "do not depend on oil, e.g. FLO=GAS, WFR=WGR and GFR=OGR.",
                                            table.getTableNum(), oil_terms.substr(1)),
                                handlerContext.keyword.location());
        }
    }

    handlerContext.state().events().addEvent( ScheduleEvents::VFPPROD_UPDATE );
    handlerContext.state().vfpprod.update( std::move(table) );
}

void handleGPTABLE(HandlerContext& handlerContext)
{
    const auto& runspec = handlerContext.static_schedule().m_runspec;

    // The compositional-run requirement (COMPS) is enforced declaratively by the
    // GPTABLE keyword's "requires" clause.
    const auto numComponents = runspec.numComps();

    // One gas plant table per keyword. A SOLUTION-section occurrence is seeded into
    // report step 0 separately (see Schedule::create_first). A table number may be
    // redefined by a later GPTABLE keyword (a time update).
    GasPlantTable table { handlerContext.keyword.getRecord(0), numComponents,
                          handlerContext.keyword.location() };
    GasPlantTable::warnOnTableNumber(table.name(), runspec.maxGasPlantTables(),
                                     handlerContext.keyword.location());
    handlerContext.state().gptable.update( std::move(table) );
}

}

const KeywordHandlers& KeywordHandlers::getInstance()
{
    static KeywordHandlers instance{};
    return instance;
}

KeywordHandlers::KeywordHandlers()
    : handler_functions{
        { "AQUCT",    &handleAQUCT      },
        { "AQUFETP",  &handleAQUFETP    },
        { "AQUFLUX",  &handleAQUFLUX    },
        { "BCMECH",   &handleBCMech     },
        { "BCPROP",   &handleBCProp     },
        { "BCTRACER", &handleBCTracer   },
        { "BOX",      &handleGEOKeyword },
        { "CVCRIT",   &handleCVCRIT     },
        { "ENDBOX"  , &handleGEOKeyword },
        { "EXIT",     &handleEXIT       },
        { "FBHPDEF",  &handleFBHPDEF    },
        { "GPTABLE",  &handleGPTABLE    },
        { "LGROFF"  , &handleLGROFF     },
        { "LGRON"   , &handleLGRON      },
        { "MESSAGES", &handleMESSAGES   },
        { "MULTFLT" , &handleGEOKeyword },
        { "MULTPV"  , &handleMXUNSUPP   },
        { "MULTR"   , &handleMXUNSUPP   },
        { "MULTR-"  , &handleMXUNSUPP   },
        { "MULTREGT", &handleMXUNSUPP   },
        { "MULTSIG" , &handleMXUNSUPP   },
        { "MULTSIGV", &handleMXUNSUPP   },
        { "MULTTHT" , &handleMXUNSUPP   },
        { "MULTTHT-", &handleMXUNSUPP   },
        { "MULTX"   , &handleGEOKeyword },
        { "MULTX-"  , &handleGEOKeyword },
        { "MULTY"   , &handleGEOKeyword },
        { "MULTY-"  , &handleGEOKeyword },
        { "MULTZ"   , &handleGEOKeyword },
        { "MULTZ-"  , &handleGEOKeyword },
        { "NEXT",     &handleNEXTSTEP   },
        { "NEXTSTEP", &handleNEXTSTEP   },
        { "NUPCOL"  , &handleNUPCOL     },
        { "PYACTION", &handlePYACTION   },
        { "SOURCE",   &handleSource },
        { "SUMTHIN" , &handleSUMTHIN    },
        { "TUNING"  , &handleTUNING     },
        { "TUNINGDP", &handleTUNINGDP   },
        { "VFPINJ"  , &handleVFPINJ     },
        { "VFPPROD" , &handleVFPPROD    },
    }
{
    for (const auto& handlerFactory : {getGasLiftOptHandlers,
                                       getGridIndependentWellKeywordHandlers,
                                       getGroupHandlers,
                                       getGuideRateHandlers,
                                       getMixingRateControlHandlers,
                                       getMSWHandlers,
                                       getNetworkHandlers,
                                       getUDQHandlers,
                                       getReservoirCouplingHandlers,
                                       getRXXHandlers,
                                       getWellCompletionHandlers,
                                       getWellHandlers,
                                       getWellPropertiesHandlers}) {
        for (const auto& [keyword, handler] : std::invoke(handlerFactory)) {
            handler_functions.emplace(keyword, handler);
        }
    }
}

bool KeywordHandlers::handleKeyword(HandlerContext& handlerContext) const
{
    auto function_iterator = handler_functions.find(handlerContext.keyword.name());
    if (function_iterator == handler_functions.end()) {
        return false;
    }

    try {
        std::invoke(function_iterator->second, handlerContext);
    } catch (const OpmInputError&) {
        throw;
    } catch (const std::logic_error& e) {
        // Rethrow as OpmInputError to provide more context,
        // but add "Internal error: " to the string, as that
        // is what logic_error signifies.
        const OpmInputError opm_error {
            std::string("Internal error: ") + e.what(),
            handlerContext.keyword.location()
        };
        OpmLog::error(opm_error.what());
        std::throw_with_nested(opm_error);
    } catch (const std::exception& e) {
        // Rethrow as OpmInputError to provide more context.
        const OpmInputError opm_error { e, handlerContext.keyword.location() } ;
        OpmLog::error(opm_error.what());
        std::throw_with_nested(opm_error);
    }

    return true;
}

}
