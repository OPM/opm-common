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

#include "GroupKeywordHandlers.hpp"

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>
#include <opm/common/utility/String.hpp>

#include <opm/input/eclipse/EclipseState/Phase.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>

#include <opm/input/eclipse/Schedule/GasLiftOpt.hpp>
#include <opm/input/eclipse/Schedule/Group/GConSale.hpp>
#include <opm/input/eclipse/Schedule/Group/GConSump.hpp>
#include <opm/input/eclipse/Schedule/Group/Group.hpp>
#include <opm/input/eclipse/Schedule/Group/GroupEconProductionLimits.hpp>
#include <opm/input/eclipse/Schedule/Group/GroupSatelliteInjection.hpp>
#include <opm/input/eclipse/Schedule/Group/GSatProd.hpp>
#include <opm/input/eclipse/Schedule/Group/GuideRateConfig.hpp>
#include <opm/input/eclipse/Schedule/Network/ExtNetwork.hpp>
#include <opm/input/eclipse/Schedule/Network/Node.hpp>
#include <opm/input/eclipse/Schedule/ScheduleState.hpp>
#include <opm/input/eclipse/Schedule/ScheduleStatic.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQActive.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQConfig.hpp>

#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <opm/input/eclipse/Deck/UDAValue.hpp>

#include "../HandlerContext.hpp"

#include <opm/input/eclipse/Deck/DeckKeyword.hpp>

#include <opm/input/eclipse/Parser/ParseContext.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/G.hpp>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

    Opm::GSatProd::Values<Opm::UDAValue>
    parseGSatProd(const Opm::DeckRecord& record)
    {
        auto input = Opm::GSatProd::Values<Opm::UDAValue>{};

        using Kw = Opm::ParserKeywords::GSATPROD;
        using Rate = Opm::GSatProd::Rate;

        input[Rate::Oil] = record
            .getItem<Kw::OIL_PRODUCTION_RATE>()
            .get<Opm::UDAValue>(0);

        input[Rate::Gas] = record
            .getItem<Kw::GAS_PRODUCTION_RATE>()
            .get<Opm::UDAValue>(0);

        input[Rate::Water] = record
            .getItem<Kw::WATER_PRODUCTION_RATE>()
            .get<Opm::UDAValue>(0);

        input[Rate::Resv] = record
            .getItem<Kw::RES_FLUID_VOL_PRODUCTION_RATE>()
            .get<Opm::UDAValue>(0);

        input[Rate::GLift] = record
            .getItem<Kw::LIFT_GAS_SUPPLY_RATE>()
            .get<Opm::UDAValue>(0);

        return input;
    }

    Opm::GroupSatelliteInjection::Rate
    parseGSatInje(const Opm::Phase       phase,
                  const Opm::UnitSystem& usys,
                  const Opm::DeckRecord& record)
    {
        using Kw = Opm::ParserKeywords::GSATINJE;

        auto rate = Opm::GroupSatelliteInjection::Rate{};

        if (const auto& rateItem = record.getItem<Kw::SURF_INJ_RATE>();
            ! rateItem.defaultApplied(0))
        {
            const auto rateUnit = (phase == Opm::Phase::GAS)
                ? Opm::UnitSystem::measure::gas_surface_rate
                : Opm::UnitSystem::measure::liquid_surface_rate;

            rate.surface(usys.to_si(rateUnit, rateItem.get<double>(0)));
        }

        if (const auto& resvItem = record.getItem<Kw::RES_INJ_RATE>();
            ! resvItem.defaultApplied(0))
        {
            rate.reservoir(resvItem.getSIDouble(0));
        }

        if (const auto& calorificItem = record.getItem<Kw::MEAN_CALORIFIC>();
            ! calorificItem.defaultApplied(0))
        {
            rate.calorific(calorificItem.getSIDouble(0));
        }

        return rate;
    }

    void rejectGroupIfField(const std::string&   group_name,
                            Opm::HandlerContext& handlerContext)
    {
        if (group_name == "FIELD") {
            const auto msg_fmt = std::string {
                "Problem with {keyword}\n"
                "In {file} line {line}\n"
                "{keyword} cannot be applied to FIELD"
            };

            handlerContext.parseContext
                .handleError(Opm::ParseContext::SCHEDULE_GROUP_ERROR,
                             msg_fmt, handlerContext.keyword.location(),
                             handlerContext.errors);
        }
    }

    // Satellite groups must be leaf groups.  Group::addGroup() and
    // Group::addWell() reject children of an existing satellite group, so
    // this check covers the reverse order of input.
    void rejectGroupIfNotLeaf(const Opm::Group&    group,
                              Opm::HandlerContext& handlerContext)
    {
        const auto& keyword = handlerContext.keyword;
        if (! group.groups().empty()) {
            throw Opm::OpmInputError {
                fmt::format("{} cannot be applied to group {} "
                            "since it has child groups.  "
                            "A satellite group must be a leaf group.",
                            keyword.name(), group.name()),
                keyword.location()
            };
        }

        if (! group.wells().empty()) {
            throw Opm::OpmInputError {
                fmt::format("{} cannot be applied to group {} "
                            "since it has wells.  "
                            "A satellite group must not have any wells.",
                            keyword.name(), group.name()),
                keyword.location()
            };
        }
    }

    std::vector<std::string>
    getGroupNamesAndCreateIfNeeded(const std::string&   groupNamePattern,
                                   Opm::HandlerContext& handlerContext)
    {
        auto group_names = handlerContext.groupNames(groupNamePattern);

        if (group_names.empty()) {
            if (groupNamePattern.find('*') != std::string::npos) {
                // Pattern is a root of the form 'S*'.  There must be at
                // least one group matching that pattern for GSATINJE to
                // apply.
                handlerContext.invalidNamePattern(groupNamePattern);
            }
            else {
                // Pattern is fully specified group name like 'SAT', but the
                // group does not yet exist.  Create it, and parent the new
                // group directly to FIELD.
                handlerContext.addGroup(groupNamePattern);
                group_names.push_back(groupNamePattern);
            }
        }

        return group_names;
    }

} // Anonymous namespace

namespace Opm {

namespace {

// The function trim_wgname() is used to trim the leading and trailing
// spaces away from the group and well arguments given in the GRUPTREE
// keyword. If the deck argument contains a leading or trailing space that
// is treated as an input error, and the action taken is regulated by the
// setting ParseContext::PARSE_WGNAME_SPACE.
//
// Observe that the spaces are trimmed *unconditionally* - i.e. if the
// ParseContext::PARSE_WGNAME_SPACE setting is set to InputError::IGNORE
// that means that we do not inform the user about "our fix", but it is
// *not* possible to configure the parser to leave the spaces intact.
std::string trim_wgname(const DeckKeyword& keyword,
                        const std::string& wgname_arg,
                        const ParseContext& parseContext,
                        ErrorGuard& errors)
{
    std::string wgname = trim_copy(wgname_arg);
    if (wgname != wgname_arg)  {
        const auto& location = keyword.location();
        std::string msg_fmt = fmt::format("Problem with keyword {{keyword}}\n"
                                          "In {{file}} line {{line}}\n"
                                          "Illegal space in {} when defining WELL/GROUP.", wgname_arg);
        parseContext.handleError(ParseContext::PARSE_WGNAME_SPACE, msg_fmt, location, errors);
    }
    return wgname;
}

// The reason a surface rate control or limit of a production group has no
// meaning with the active phases (e.g. an oil rate in a gas-water run), or
// nullopt if it has.
std::optional<std::string_view>
inactiveProductionPhase(const Group::ProductionCMode cmode, const Phases& phases)
{
    switch (cmode) {
    case Group::ProductionCMode::ORAT:
        if (!phases.active(Phase::OIL)) {
            return "the oil phase is inactive";
        }
        break;
    case Group::ProductionCMode::WRAT:
        if (!phases.active(Phase::WATER)) {
            return "the water phase is inactive";
        }
        break;
    case Group::ProductionCMode::GRAT:
        if (!phases.active(Phase::GAS)) {
            return "the gas phase is inactive";
        }
        break;
    case Group::ProductionCMode::LRAT:
        if (!phases.active(Phase::OIL) && !phases.active(Phase::WATER)) {
            return "neither oil nor water phase is active";
        }
        break;
    default:
        break;
    }
    return std::nullopt;
}

void handleGCONINJE(HandlerContext& handlerContext)
{
    using GI = ParserKeywords::GCONINJE;
    const auto& keyword = handlerContext.keyword;
    for (const auto& record : keyword) {
        const std::string& groupNamePattern = record.getItem<GI::GROUP>().getTrimmedString(0);
        const auto group_names = handlerContext.groupNames(groupNamePattern);
        if (group_names.empty()) {
            handlerContext.invalidNamePattern(groupNamePattern);
        }

        const Group::InjectionCMode controlMode = Group::InjectionCModeFromString(record.getItem<GI::CONTROL_MODE>().getTrimmedString(0));
        const Phase phase = get_phase( record.getItem<GI::PHASE>().getTrimmedString(0));

        if (! (group_names.empty() || handlerContext.static_schedule().m_runspec.phases().active(phase))) {
            // Record matches at least one known group and the 'phase' is
            // not active in the run.  This is an unconditional input error.
            throw OpmInputError {
                fmt::format("{} is not active in the run and cannot be "
                            "used for injection controls in group{} {}",
                            record.getItem<GI::PHASE>().getTrimmedString(0),
                            (group_names.size() > 1) ? "s" : "",
                            fmt::join(group_names, ", ")),
                keyword.location()
            };
        }

        const auto surfaceInjectionRate = record.getItem<GI::SURFACE_TARGET>().get<UDAValue>(0);
        const auto reservoirInjectionRate = record.getItem<GI::RESV_TARGET>().get<UDAValue>(0);
        const auto reinj_target = record.getItem<GI::REINJ_TARGET>().get<UDAValue>(0);
        const auto voidage_target = record.getItem<GI::VOIDAGE_TARGET>().get<UDAValue>(0);
        const bool is_free = DeckItem::to_bool(record.getItem<GI::RESPOND_TO_PARENT>().getTrimmedString(0));

        std::optional<std::string> guide_rate_str;
        {
            const auto& item = record.getItem<GI::GUIDE_RATE_DEF>();
            if (item.hasValue(0)) {
                const auto& string_value = record.getItem<GI::GUIDE_RATE_DEF>().getTrimmedString(0);
                if (string_value.size() > 0)
                    guide_rate_str = string_value;
            }

        }

        for (const auto& group_name : group_names) {
            const bool is_field { group_name == "FIELD" } ;

            auto guide_rate_def = Group::GuideRateInjTarget::NO_GUIDE_RATE;
            double guide_rate = 0;
            if (!is_field) {
                if (guide_rate_str) {
                    guide_rate_def = Group::GuideRateInjTargetFromString(guide_rate_str.value());
                    guide_rate = record.getItem<GI::GUIDE_RATE>().get<double>(0);
                }
            }

            {
                // FLD overrides item 8 (is_free i.e if FLD the group is available for higher up groups)
                const bool availableForGroupControl = (is_free || controlMode == Group::InjectionCMode::FLD)&& !is_field;
                auto new_group = handlerContext.state().groups.get(group_name);
                Group::GroupInjectionProperties injection{group_name};
                injection.phase = phase;
                injection.cmode = controlMode;
                injection.surface_max_rate = surfaceInjectionRate;
                injection.resv_max_rate = reservoirInjectionRate;
                injection.target_reinj_fraction = reinj_target;
                injection.target_void_fraction = voidage_target;
                injection.injection_controls = 0;
                injection.guide_rate = guide_rate;
                injection.guide_rate_def = guide_rate_def;
                injection.available_group_control = availableForGroupControl;

                if (!record.getItem<GI::SURFACE_TARGET>().defaultApplied(0))
                    injection.injection_controls += static_cast<int>(Group::InjectionCMode::RATE);

                if (!record.getItem<GI::RESV_TARGET>().defaultApplied(0))
                    injection.injection_controls += static_cast<int>(Group::InjectionCMode::RESV);

                if (!record.getItem<GI::REINJ_TARGET>().defaultApplied(0))
                    injection.injection_controls += static_cast<int>(Group::InjectionCMode::REIN);

                if (!record.getItem<GI::VOIDAGE_TARGET>().defaultApplied(0))
                    injection.injection_controls += static_cast<int>(Group::InjectionCMode::VREP);

                if (record.getItem<GI::REINJECT_GROUP>().hasValue(0))
                    injection.reinj_group = record.getItem<GI::REINJECT_GROUP>().getTrimmedString(0);

                if (record.getItem<GI::VOIDAGE_GROUP>().hasValue(0))
                    injection.voidage_group = record.getItem<GI::VOIDAGE_GROUP>().getTrimmedString(0);

                if (new_group.updateInjection(injection)) {
                    auto new_config = handlerContext.state().guide_rate();
                    new_config.update_injection_group(group_name, injection);
                    handlerContext.state().guide_rate.update( std::move(new_config));

                    handlerContext.state().groups.update( std::move(new_group));
                    handlerContext.state().events().addEvent( ScheduleEvents::GROUP_INJECTION_UPDATE );
                    handlerContext.state().wellgroup_events().addEvent( group_name, ScheduleEvents::GROUP_INJECTION_UPDATE);

                    auto udq_active = handlerContext.state().udq_active.get();
                    if (injection.updateUDQActive(handlerContext.state().udq.get(), udq_active))
                        handlerContext.state().udq_active.update( std::move(udq_active));
                }
            }
        }
    }
}

void handleGCONPROD(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GCONPROD;
    const auto& keyword = handlerContext.keyword;
    for (const auto& record : keyword) {
        const std::string& groupNamePattern = record.getItem<Kw::GROUP>().getTrimmedString(0);
        const auto group_names = handlerContext.groupNames(groupNamePattern);
        if (group_names.empty()) {
            handlerContext.invalidNamePattern(groupNamePattern);
        }

        const Group::ProductionCMode controlMode = Group::ProductionCModeFromString(record.getItem<Kw::CONTROL_MODE>().getTrimmedString(0));

        const auto& phases = handlerContext.static_schedule().m_runspec.phases();
        if (const auto reason = inactiveProductionPhase(controlMode, phases);
            reason.has_value() && !group_names.empty())
        {
            // As in WCONPROD, a control mode of an inactive phase is an
            // input error.
            throw OpmInputError {
                fmt::format("Control mode {} is not possible for group{} {}, "
                            "because {} in the run",
                            Group::ProductionCMode2String(controlMode),
                            (group_names.size() > 1) ? "s" : "",
                            fmt::join(group_names, ", "), *reason),
                keyword.location()
            };
        }

        // Set the group limit actions. Item 7 (EXCEED_PROC) gives the general action, items 11-13 (WATER_EXCEED_PROCEDURE etc.)
        // can override this for water, gas or liquid rate limits.
        Group::GroupLimitAction groupLimitAction;
        groupLimitAction.allRates = Group::ExceedActionFromString(record.getItem<Kw::EXCEED_PROC>().getTrimmedString(0));
        // \Note: we do not use the allRates anymore. Instead, we have explicit definition of actions for all the possible rate limits
        // \Note: the allRates is here for backward compatibility for the RESTART file output
        const auto& allRates = groupLimitAction.allRates;
        groupLimitAction.oil = allRates;
        groupLimitAction.water = record.getItem<Kw::WATER_EXCEED_PROCEDURE>().defaultApplied(0)
            ? allRates
            : Group::ExceedActionFromString(record.getItem<Kw::WATER_EXCEED_PROCEDURE>().getTrimmedString(0));
        groupLimitAction.gas = record.getItem<Kw::GAS_EXCEED_PROCEDURE>().defaultApplied(0)
            ? allRates
            : Group::ExceedActionFromString(record.getItem<Kw::GAS_EXCEED_PROCEDURE>().getTrimmedString(0));
        groupLimitAction.liquid = record.getItem<Kw::LIQUID_EXCEED_PROCEDURE>().defaultApplied(0)
            ? allRates
            : Group::ExceedActionFromString(record.getItem<Kw::LIQUID_EXCEED_PROCEDURE>().getTrimmedString(0));

        const bool respond_to_parent = DeckItem::to_bool(record.getItem<Kw::RESPOND_TO_PARENT>().getTrimmedString(0));

        auto oil_target = record.getItem<Kw::OIL_TARGET>().get<UDAValue>(0);
        auto gas_target = record.getItem<Kw::GAS_TARGET>().get<UDAValue>(0);
        auto water_target = record.getItem<Kw::WATER_TARGET>().get<UDAValue>(0);
        auto liquid_target = record.getItem<Kw::LIQUID_TARGET>().get<UDAValue>(0);
        const auto resv_target = record.getItem<Kw::RESERVOIR_FLUID_TARGET>().get<UDAValue>(0);

        bool apply_default_oil_target = record.getItem<Kw::OIL_TARGET>().defaultApplied(0);
        bool apply_default_gas_target = record.getItem<Kw::GAS_TARGET>().defaultApplied(0);
        bool apply_default_water_target = record.getItem<Kw::WATER_TARGET>().defaultApplied(0);
        bool apply_default_liquid_target = record.getItem<Kw::LIQUID_TARGET>().defaultApplied(0);
        const bool apply_default_resv_target = record.getItem<Kw::RESERVOIR_FLUID_TARGET>().defaultApplied(0);

        // As in WCONPROD, a rate limit of an inactive phase (e.g. an oil rate
        // in a gas-water run, from control files shared with a three-phase
        // model) is ignored with a warning.  It is replaced by what a
        // defaulted item gives: no value, in the dimension of a default, so
        // that it is neither a limit (e.g. in the restart file) nor different
        // from a defaulted item when the group properties are compared.
        auto ignoreInactivePhaseLimit = [&](const Group::ProductionCMode cmode,
                                            std::string_view limit_name,
                                            const DeckItem& item,
                                            UDAValue& target,
                                            bool& apply_default_target)
        {
            const auto reason = inactiveProductionPhase(cmode, phases);
            if (!reason.has_value() || apply_default_target || group_names.empty()) {
                return;
            }
            const auto msg_format = fmt::format("Problem with keyword {{keyword}}\n"
                                                "In {{file}} line {{line}}\n"
                                                "Group {} specifies {} limit, but {}. "
                                                "The limit will be ignored.",
                                                groupNamePattern, limit_name, *reason);
            OpmLog::warning(OpmInputError::format(msg_format, keyword.location()));
            const auto& default_dims = item.getDefaultDimensions();
            target = default_dims.empty() ? UDAValue{} : UDAValue{default_dims.front()};
            apply_default_target = true;
        };
        ignoreInactivePhaseLimit(Group::ProductionCMode::ORAT, "an oil rate",
                                 record.getItem<Kw::OIL_TARGET>(),
                                 oil_target, apply_default_oil_target);
        ignoreInactivePhaseLimit(Group::ProductionCMode::WRAT, "a water rate",
                                 record.getItem<Kw::WATER_TARGET>(),
                                 water_target, apply_default_water_target);
        ignoreInactivePhaseLimit(Group::ProductionCMode::GRAT, "a gas rate",
                                 record.getItem<Kw::GAS_TARGET>(),
                                 gas_target, apply_default_gas_target);
        ignoreInactivePhaseLimit(Group::ProductionCMode::LRAT, "a liquid rate",
                                 record.getItem<Kw::LIQUID_TARGET>(),
                                 liquid_target, apply_default_liquid_target);

        std::optional<std::string> guide_rate_str;
        {
            const auto& item = record.getItem<Kw::GUIDE_RATE_DEF>();
            if (item.hasValue(0)) {
                const auto& string_value = record.getItem<Kw::GUIDE_RATE_DEF>().getTrimmedString(0);
                if (string_value.size() > 0)
                    guide_rate_str = string_value;
            }

        }

        for (const auto& group_name : group_names) {
            const bool is_field { group_name == "FIELD" } ;

            // Find guide rates.
            auto guide_rate_def = Group::GuideRateProdTarget::NO_GUIDE_RATE;
            double guide_rate = 0;
            if (!is_field) {
                if (guide_rate_str) {
                    guide_rate_def = Group::GuideRateProdTargetFromString(guide_rate_str.value());

                    if ((guide_rate_def == Group::GuideRateProdTarget::INJV ||
                         guide_rate_def == Group::GuideRateProdTarget::POTN ||
                         guide_rate_def == Group::GuideRateProdTarget::FORM)) {
                        std::string msg_fmt = "Problem with {keyword}\n"
                            "In {file} line {line}\n"
                            "The supplied guide rate will be ignored";
                        const auto& parseContext = handlerContext.parseContext;
                        auto& errors = handlerContext.errors;
                        parseContext.handleError(ParseContext::SCHEDULE_IGNORED_GUIDE_RATE, msg_fmt, keyword.location(), errors);
                    } else {
                        guide_rate = record.getItem<Kw::GUIDE_RATE>().get<double>(0);
                        if (guide_rate == 0)
                            guide_rate_def = Group::GuideRateProdTarget::POTN;
                    }
                }
            }

            // FLD overrides item 8 (respond_to_parent i.e if FLD the group is available for higher up groups)
            const bool availableForGroupControl { (respond_to_parent || controlMode == Group::ProductionCMode::FLD) && !is_field } ;

            auto new_group = handlerContext.state().groups.get(group_name);
            Group::GroupProductionProperties production(handlerContext.static_schedule().m_unit_system, group_name);

            production.cmode = controlMode;

            production.oil_target = oil_target;
            production.gas_target = gas_target;
            production.water_target = water_target;
            production.liquid_target = liquid_target;
            production.guide_rate = guide_rate;
            production.guide_rate_def = guide_rate_def;
            production.resv_target = resv_target;
            production.available_group_control = availableForGroupControl;
            production.group_limit_action = groupLimitAction;

            // We must overwrite the actions based on the control mode.
            // First we find the mode to use. It will usually be the group's mode...
            Group::ProductionCMode modeForActionOverride = controlMode;
            // ...however, if the mode is FLD we must find it at a higher level:
            if (controlMode == Group::ProductionCMode::FLD) {
                // FLD is invalid for the FIELD group
                if (is_field) {
                    const auto& parseContext = handlerContext.parseContext;
                    auto& errors = handlerContext.errors;
                    parseContext.handleError(ParseContext::SCHEDULE_GROUP_ERROR,
                                             "The FIELD group cannot have FLD control mode.",
                                             keyword.location(),
                                             errors);
                }
                // Set this group's mode for action override to be the
                // one of the closest parent group with a mode
                // different from FLD or NONE. If there is no parent
                // with a definite control mode, set it to NONE.
                modeForActionOverride = Group::ProductionCMode::NONE; // May be overwritten below
                std::string parent_name = new_group.parent();
                while (true) {
                    const auto& parent_group = handlerContext.state().groups.get(parent_name);
                    const auto parent_mode = parent_group.productionProperties().cmode;
                    if (parent_mode != Group::ProductionCMode::FLD && parent_mode != Group::ProductionCMode::NONE) {
                        // Found a definite control mode.
                        modeForActionOverride = parent_mode;
                        break;
                    }
                    if (parent_name == "FIELD" || parent_name.empty()) {
                        // Reached the top of the tree.
                        break;
                    } else {
                        // Go one level up in the tree.
                        parent_name = parent_group.parent();
                    }
                }
            }

            // Override the action corresponding to the found mode.
            switch (modeForActionOverride) {
            case Group::ProductionCMode::ORAT:
                production.group_limit_action.oil = Group::ExceedAction::RATE;
                break;
            case Group::ProductionCMode::WRAT:
                production.group_limit_action.water = Group::ExceedAction::RATE;
                break;
            case Group::ProductionCMode::GRAT:
                production.group_limit_action.gas = Group::ExceedAction::RATE;
                break;
            case Group::ProductionCMode::LRAT:
                production.group_limit_action.liquid = Group::ExceedAction::RATE;
                break;
            default:
                break; // do nothing
            }

            production.production_controls = 0;
            // GCONPROD
            // 'G1' 'ORAT' 1000 100 200 300 NONE =>  constraints 100,200,300 should be ignored
            //
            // GCONPROD
            // 'G1' 'ORAT' 1000 100 200 300 RATE =>  constraints 100,200,300 should be honored
            if (production.cmode == Group::ProductionCMode::ORAT ||
                (groupLimitAction.oil != Group::ExceedAction::NONE &&
                 !apply_default_oil_target)) {
                production.production_controls |= static_cast<int>(Group::ProductionCMode::ORAT);
            }
            if (production.cmode == Group::ProductionCMode::WRAT ||
                ((groupLimitAction.water != Group::ExceedAction::NONE) &&
                 !apply_default_water_target)) {
                production.production_controls |= static_cast<int>(Group::ProductionCMode::WRAT);
            }
            if (production.cmode == Group::ProductionCMode::GRAT ||
                ((groupLimitAction.gas  != Group::ExceedAction::NONE) &&
                 !apply_default_gas_target)) {
                production.production_controls |= static_cast<int>(Group::ProductionCMode::GRAT);
            }
            if (production.cmode == Group::ProductionCMode::LRAT ||
                ((groupLimitAction.liquid != Group::ExceedAction::NONE) &&
                 !apply_default_liquid_target)) {
                production.production_controls |= static_cast<int>(Group::ProductionCMode::LRAT);
            }

            if (!apply_default_resv_target)
                production.production_controls |= static_cast<int>(Group::ProductionCMode::RESV);

            if (new_group.updateProduction(production)) {
                auto new_config = handlerContext.state().guide_rate();
                new_config.update_production_group(new_group);
                handlerContext.state().guide_rate.update( std::move(new_config));

                handlerContext.state().groups.update( std::move(new_group));
                handlerContext.state().events().addEvent(ScheduleEvents::GROUP_PRODUCTION_UPDATE);
                handlerContext.state().wellgroup_events().addEvent( group_name, ScheduleEvents::GROUP_PRODUCTION_UPDATE);

                auto udq_active = handlerContext.state().udq_active.get();
                if (production.updateUDQActive(handlerContext.state().udq.get(), udq_active))
                    handlerContext.state().udq_active.update( std::move(udq_active));
            }
        }
    }
}

void handleGCONSALE(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GCONSALE;
    auto new_gconsale = handlerContext.state().gconsale.get();
    for (const auto& record : handlerContext.keyword) {
        const std::string& groupName = record.getItem<Kw::GROUP>().getTrimmedString(0);
        auto sales_target = record.getItem<Kw::SALES_TARGET>().get<UDAValue>(0);
        auto max_rate = record.getItem<Kw::MAX_SALES_RATE>().get<UDAValue>(0);
        auto min_rate = record.getItem<Kw::MIN_SALES_RATE>().get<UDAValue>(0);
        std::string procedure = record.getItem<Kw::MAX_PROC>().getTrimmedString(0);

        new_gconsale.add(groupName, sales_target, max_rate, min_rate, procedure,
                         handlerContext.static_schedule().m_unit_system);

        auto new_group = handlerContext.state().groups.get( groupName );
        // GCONSALE needs the group to carry a GAS injection control so the sales /
        // reinjection machinery engages, but it must not clobber a deck-specified
        // GCONINJE GAS control (e.g. REIN with its surface-rate cap and reinjection
        // fraction): GCONINJE GAS REIN + GCONSALE on the same group is a valid
        // combination where GCONINJE provides the reinjection control/cap and GCONSALE
        // the sales target. Preserve an existing GAS injection control; only create a
        // default one when none exists.
        const bool had_gas_injection = new_group.hasInjectionControl(Phase::GAS);
        Group::GroupInjectionProperties injection =
            had_gas_injection
                ? new_group.injectionProperties(Phase::GAS)
                : Group::GroupInjectionProperties{groupName};

        // Safeguard: when sales-gas control is active on this group, the only valid
        // GCONINJE GAS control on the same group is REIN or NONE. Sales control
        // reinjects the surplus gas, so a RATE/RESV/VREP/FLD gas injection control on the
        // group is incompatible; NONE is allowed (it imposes no competing control, and
        // GCONSALE itself leaves the group with a default NONE control). This applies only
        // to the group carrying the sales target -- a non-REIN GAS control on a subordinate
        // group (used to distribute the reinjected gas) is fine. A negative sales target
        // switches sales control off, so skip then.
        const bool sales_active =
            !(sales_target.is<double>() && sales_target.get<double>() < 0.0);
        if (had_gas_injection && sales_active &&
            injection.cmode != Group::InjectionCMode::REIN &&
            injection.cmode != Group::InjectionCMode::NONE)
        {
            const auto msg_fmt = fmt::format(
                "Problem with {{keyword}}\n"
                "In {{file}} line {{line}}\n"
                "GCONSALE on group {0} requires its GCONINJE GAS control to be REIN or NONE, "
                "but it is {1}. Sales-gas control reinjects the surplus gas, which is "
                "incompatible with a {1} gas injection control on the same group.",
                groupName, Group::InjectionCMode2String(injection.cmode));
            handlerContext.parseContext
                .handleError(ParseContext::SCHEDULE_GCONSALE_INVALID_INJECTION,
                             msg_fmt, handlerContext.keyword.location(),
                             handlerContext.errors);
        }

        injection.phase = Phase::GAS;
        if (new_group.updateInjection(injection))
            handlerContext.state().groups.update(new_group);
    }
    handlerContext.state().gconsale.update( std::move(new_gconsale) );
}

void handleGCONSUMP(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GCONSUMP;
    auto new_gconsump = handlerContext.state().gconsump.get();
    for (const auto& record : handlerContext.keyword) {
        const std::string& groupName = record.getItem<Kw::GROUP>().getTrimmedString(0);
        auto consumption_rate = record.getItem<Kw::GAS_CONSUMP_RATE>().get<UDAValue>(0);
        auto import_rate = record.getItem<Kw::GAS_IMPORT_RATE>().get<UDAValue>(0);

        std::string network_node_name;
        auto network_node = record.getItem<Kw::NETWORK_NODE>();
        if (!network_node.defaultApplied(0))
            network_node_name = network_node.getTrimmedString(0);

        new_gconsump.add(groupName, consumption_rate, import_rate, network_node_name,
                         handlerContext.static_schedule().m_unit_system);
    }
    handlerContext.state().gconsump.update( std::move(new_gconsump) );
}

void handleGECON(HandlerContext& handlerContext)
{
    auto gecon = handlerContext.state().gecon();
    const auto& keyword = handlerContext.keyword;
    auto report_step = handlerContext.currentStep;
    for (const auto& record : keyword) {
        const std::string& groupNamePattern
            = record.getItem<ParserKeywords::GECON::GROUP>().getTrimmedString(0);
        const auto group_names = handlerContext.groupNames(groupNamePattern);
        if (group_names.empty()) {
            handlerContext.invalidNamePattern(groupNamePattern);
        }
        for (const auto& gname : group_names) {
            gecon.add_group(report_step, gname, record);
        }
    }
    handlerContext.state().gecon.update(std::move(gecon));
}

void handleGEFAC(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GEFAC;
    for (const auto& record : handlerContext.keyword) {
        const std::string& groupNamePattern = record.getItem<Kw::GROUP>().getTrimmedString(0);
        const auto group_names = handlerContext.groupNames(groupNamePattern);
        if (group_names.empty()) {
            handlerContext.invalidNamePattern(groupNamePattern);
        }

        const bool use_efficiency_in_network = DeckItem::to_bool(record.getItem<Kw::USE_GEFAC_IN_NETWORK>().getTrimmedString(0));
        const auto gefac = record.getItem<Kw::EFFICIENCY_FACTOR>().get<double>(0);

        for (const auto& group_name : group_names) {
            auto new_group = handlerContext.state().groups.get(group_name);
            if (new_group.update_gefac(gefac, use_efficiency_in_network)) {
                handlerContext.state().wellgroup_events().addEvent( group_name, ScheduleEvents::WELLGROUP_EFFICIENCY_UPDATE);
                handlerContext.state().events().addEvent( ScheduleEvents::WELLGROUP_EFFICIENCY_UPDATE );
                // Ensure network node efficiences are also updated
                auto ext_network = handlerContext.state().network.get();
                if (ext_network.active() && ext_network.has_node(group_name)) {
                    const auto network_efficiency = new_group.getGroupEfficiencyFactor(/*network*/ true);
                    auto node = ext_network.node(group_name);
                    if (node.efficiency() != network_efficiency) {
                        node.set_efficiency(network_efficiency);
                        ext_network.update_node(node);
                        handlerContext.state().network.update( std::move(ext_network) );
                    }
                }
                handlerContext.state().groups.update(std::move(new_group));
            }
        }
    }
}

void handleGINJGAS(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GINJGAS;
    const auto& location = handlerContext.keyword.location();

    // MAKEUPGAS and STAGE only apply to gas taken from production (GV, WV),
    // which is rejected below.
    for (const auto& record : handlerContext.keyword) {
        const std::string& groupNamePattern = record.getItem<Kw::GROUP>().getTrimmedString(0);
        const auto group_names = handlerContext.groupNames(groupNamePattern);
        if (group_names.empty()) {
            handlerContext.invalidNamePattern(groupNamePattern);
        }

        // Only the first two characters of the fluid nature are significant.
        // GRUP leaves the group without a stream of its own, so that it
        // injects the gas of a superior group.
        const std::string fluid_nature = record.getItem<Kw::FLUID>().getTrimmedString(0);
        auto stream = std::optional<std::vector<double>>{};
        if (fluid_nature.starts_with("ST")) {
            const auto& stream_item = record.getItem<Kw::STREAM>();
            if (!stream_item.hasValue(0) || stream_item.defaultApplied(0)) {
                throw OpmInputError(fmt::format("Item 3 of GINJGAS is defaulted for {}. The item "
                                                "has no default and must name a WELLSTRE stream.",
                                                groupNamePattern),
                                    location);
            }

            const std::string stream_name = stream_item.getTrimmedString(0);
            const auto& inj_streams = handlerContext.state().inj_streams;
            if (!inj_streams.has(stream_name)) {
                throw OpmInputError(fmt::format("The stream '{}' is not defined in "
                                                "WELLSTRE keyword.", stream_name),
                                    location);
            }
            stream = inj_streams.get(stream_name);
        }
        else if (!fluid_nature.starts_with("GR")) {
            throw OpmInputError(fmt::format("The fluid nature '{}' is not supported "
                                            "in GINJGAS keyword.", fluid_nature),
                                location);
        }

        auto& group_streams = handlerContext.state().group_gas_inj_streams;
        for (const auto& group_name : group_names) {
            // A copy per group, so that no two groups share a stream object.
            if (stream.has_value()) {
                group_streams.update(group_name, std::make_shared<std::vector<double>>(*stream));
            }
            else {
                group_streams.erase(group_name);
            }
        }
    }
}

void handleGPMAINT(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GPMAINT;
    for (const auto& record : handlerContext.keyword) {
        const std::string& groupNamePattern = record.getItem<Kw::GROUP>().getTrimmedString(0);
        const auto group_names = handlerContext.groupNames(groupNamePattern);
        if (group_names.empty()) {
            handlerContext.invalidNamePattern(groupNamePattern);
        }

        const auto& target_string = record.getItem<Kw::FLOW_TARGET>().get<std::string>(0);

        for (const auto& group_name : group_names) {
            auto new_group = handlerContext.state().groups.get(group_name);
            if (target_string == "NONE") {
                new_group.set_gpmaint();
            } else {
                GPMaint gpmaint(handlerContext.currentStep, record);
                new_group.set_gpmaint(std::move(gpmaint));
            }
            handlerContext.state().groups.update( std::move(new_group) );
        }
    }
}

void handleGRUPTREE(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GRUPTREE;
    for (const auto& record : handlerContext.keyword) {
        const std::string& childName = trim_wgname(handlerContext.keyword,
                                                   record.getItem<Kw::CHILD_GROUP>().get<std::string>(0),
                                                   handlerContext.parseContext,
                                                   handlerContext.errors);
        const std::string& parentName = trim_wgname(handlerContext.keyword,
                                                    record.getItem<Kw::PARENT_GROUP>().get<std::string>(0),
                                                    handlerContext.parseContext,
                                                    handlerContext.errors);

        if (!handlerContext.state().groups.has(childName)) {
            handlerContext.addGroup(childName);
        }

        if (!handlerContext.state().groups.has(parentName)) {
            handlerContext.addGroup(parentName);
        }

        handlerContext.addGroupToGroup(parentName, childName);
    }
}

void handleGSATINJE(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GSATINJE;

    for (const auto& record : handlerContext.keyword) {
        const auto group_names = getGroupNamesAndCreateIfNeeded
            (record.getItem<Kw::GROUP>().getTrimmedString(0), handlerContext);

        const auto phase = get_phase(record.getItem<Kw::PHASE>().getTrimmedString(0));
        const auto rate =
            parseGSatInje(phase, handlerContext.static_schedule().m_unit_system, record);

        for (const auto& group_name : group_names) {
            rejectGroupIfField(group_name, handlerContext);
            rejectGroupIfNotLeaf(handlerContext.state().groups(group_name), handlerContext);

            auto i = handlerContext.state().satelliteInjection.has(group_name)
                ? handlerContext.state().satelliteInjection(group_name)
                : GroupSatelliteInjection { group_name };

            i.rate(phase) = rate;
            handlerContext.state().satelliteInjection.update(std::move(i));

            auto grp = handlerContext.state().groups(group_name);
            grp.recordSatelliteInjection();

            handlerContext.state().groups.update(std::move(grp));
        }
    }
}

void handleGSATPROD(HandlerContext& handlerContext)
{
    using Kw = ParserKeywords::GSATPROD;

    for (const auto& record : handlerContext.keyword) {
        const auto group_names = getGroupNamesAndCreateIfNeeded
            (record
             .getItem<Kw::SATELLITE_GROUP_NAME_OR_GROUP_NAME_ROOT>()
             .getTrimmedString(0), handlerContext);

        const auto input = parseGSatProd(record);

        for (const auto& group_name : group_names) {
            rejectGroupIfField(group_name, handlerContext);
            rejectGroupIfNotLeaf(handlerContext.state().groups(group_name), handlerContext);

            auto p = handlerContext.state().satelliteProduction.has(group_name)
                ? handlerContext.state().satelliteProduction(group_name)
                : GSatProd { group_name };

            p.assign(input);
            handlerContext.state().satelliteProduction.update(std::move(p));

            auto grp = handlerContext.state().groups(group_name);
            grp.recordSatelliteProduction();

            handlerContext.state().groups.update(std::move(grp));
        }
    }
}

}

std::vector<std::pair<std::string,KeywordHandlers::handler_function>>
getGroupHandlers()
{
    return {
        { "GCONINJE", &handleGCONINJE },
        { "GCONPROD", &handleGCONPROD },
        { "GCONSALE", &handleGCONSALE },
        { "GCONSUMP", &handleGCONSUMP },
        { "GECON"   , &handleGECON    },
        { "GEFAC"   , &handleGEFAC    },
        { "GINJGAS" , &handleGINJGAS  },
        { "GPMAINT" , &handleGPMAINT  },
        { "GRUPTREE", &handleGRUPTREE },
        { "GSATINJE", &handleGSATINJE },
        { "GSATPROD", &handleGSATPROD },
    };
}

}
