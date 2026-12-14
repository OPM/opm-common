/*
  Copyright 2018 Statoil ASA.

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

#include <opm/input/eclipse/Schedule/Action/ActionX.hpp>

#include <opm/common/utility/OpmInputError.hpp>

#include <opm/io/eclipse/rst/action.hpp>

#include <opm/input/eclipse/Schedule/Action/Actdims.hpp>
#include <opm/input/eclipse/Schedule/Action/ActionParser.hpp>
#include <opm/input/eclipse/Schedule/Action/ActionValue.hpp>
#include <opm/input/eclipse/Schedule/Action/State.hpp>
#include <opm/input/eclipse/Schedule/Well/WellMatcher.hpp>

#include <opm/input/eclipse/Utility/Typetools.hpp>

#include <opm/input/eclipse/Deck/DeckKeyword.hpp>

#include <opm/input/eclipse/Parser/ParseContext.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/A.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/W.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iterator>
#include <optional>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace {

std::string dequote(const std::string&                         token,
                    const std::optional<Opm::KeywordLocation>& location)
{
    if (token.front() != '\'') {
        return token;
    }

    if (token.back() == '\'') {
        return token.substr(1, token.size() - 2);
    }

    const auto msg = fmt::format("Unbalanced quote for token: {}", token);
    if (location.has_value()) {
        throw Opm::OpmInputError(msg, location.value());
    }

    throw std::logic_error(msg);
}

std::vector<std::string>
normaliseRestartConditionTokens(const Opm::RestartIO::RstAction& rst_action)
{
    auto tokens = std::vector<std::string>{};

    for (const auto& rst_condition : rst_action.conditions) {
        const auto rst_tokens = rst_condition.tokens();

        std::ranges::transform(rst_tokens, std::back_inserter(tokens),
                               [](const auto& token) { return dequote(token, {}); });
    }

    return tokens;
}

} // Anonymous namespace

namespace Opm::Action {

bool ActionX::valid_keyword(const std::string& keyword)
{
    static const auto actionx_allowed_list = std::unordered_set<std::string> {
        "BOX", "BRANPROP",

        "COMPLUMP", "COMPDAT", "COMPSEGS",

        "ECHO",
        "ENDBOX", "EXIT",

        //INCLUDE is allowed as well, but is handled differently by the Parser and thus does not need to be in this list

        "GCONINJE", "GCONPROD", "GCONSUMP",
        "GEFAC",
        "GLIFTOPT",
        "GRUPTREE",

        "MULTX", "MULTX-", "MULTY", "MULTY-", "MULTZ", "MULTZ-",
        "NEXT", "NEXTSTEP",
        "NODEPROP", "NOECHO",

        "UDQ",

        "WCONHIST", "WCONINJH",
        "WCONINJE", "WCONPROD",
        "WDFAC",
        "WECON", "WEFAC",
        "WELOPEN", "WELPI", "WELSEGS", "WELSPECS", "WELTARG",
        "WGRUPCON",
        "WINJMULT",
        "WLIST",
        "WPIMULT",
        "WSEGVALV",
        "WTEST", "WTMULT",
    };

    return actionx_allowed_list.find(keyword) != actionx_allowed_list.end();
}

ActionX::ActionX() = default;

ActionX::ActionX(const std::string& name,
                 const std::size_t  max_run,
                 const double       min_wait,
                 const time_point   start_time)
    : m_name       { name }
    , m_max_run    { max_run }
    , m_min_wait   { min_wait }
    , m_start_time { start_time }
{}

ActionX::ActionX(const DeckRecord& record, const time_point start_time)
    : ActionX(record.getItem<ParserKeywords::ACTIONX::NAME>().getTrimmedString(0),
              record.getItem<ParserKeywords::ACTIONX::NUM>().get<int>(0),
              record.getItem<ParserKeywords::ACTIONX::MIN_WAIT>().getSIDouble(0),
              start_time)
{}

ActionX::ActionX(const RestartIO::RstAction& rst_action)
    : m_name       { rst_action.name }
    , m_max_run    { static_cast<std::size_t>(rst_action.max_run) }
    , m_min_wait   { rst_action.min_wait }
    , m_start_time { rst_action.start_time }
    , condition    { normaliseRestartConditionTokens(rst_action) }
{
    this->m_conditions.reserve(rst_action.conditions.size());
    for (const auto& rst_condition : rst_action.conditions) {
        this->m_conditions.emplace_back(rst_condition);
    }

    for (const auto& keyword : rst_action.keywords) {
        this->addKeyword(keyword);
    }
}

ActionX::ActionX(const std::string&              name,
                 const std::size_t               max_run,
                 const double                    min_wait,
                 const time_point                start_time,
                 std::vector<Condition>&&        conditions,
                 const std::vector<std::string>& tokens)
    : m_name       { name }
    , m_max_run    { max_run }
    , m_min_wait   { min_wait }
    , m_start_time { start_time }
    , condition    { tokens }
    , m_conditions { std::move(conditions) }
{}

ActionX ActionX::serializationTestObject()
{
    ActionX result;
    result.m_name = "test";
    result.m_max_run = 1;
    result.m_min_wait = 2;
    result.m_start_time = TimeService::from_time_t(3);
    result.keywords = {DeckKeyword::serializationTestObject()};
    result.condition = Action::AST::serializationTestObject();
    Condition cond;
    cond.lhs = Quantity::serializationTestObject();
    cond.rhs = Quantity::serializationTestObject();
    cond.logic = Logical::AND;
    cond.cmp = Comparator::GREATER_EQUAL;
    cond.cmp_string = "test3";
    result.m_conditions = {cond};

    return result;
}

void ActionX::addKeyword(const DeckKeyword& kw)
{
    this->keywords.push_back(kw);
}

bool ActionX::ready(const State& state, const time_point sim_time) const
{
    const auto run_count = state.run_count(*this);

    if ((run_count >= this->max_run()) ||
        (sim_time  <  this->start_time()))
    {
        return false;
    }

    if ((run_count == 0) || (this->min_wait() <= 0.0)) {
        return true;
    }

    return std::chrono::duration<double> { sim_time - state.run_time(*this) }.count()
        >= this->min_wait();
}

Result ActionX::eval(const Action::Context& context) const
{
    return this->condition.eval(context);
}

std::vector<std::string>
ActionX::wellpi_wells(const WellMatcher&              well_matcher,
                      const Result::MatchingEntities& matches) const
{
    auto wells = std::vector<std::string>{};

    for (const auto& kw : this->keywords) {
        if (kw.name() != ParserKeywords::WELPI::keywordName) {
            continue;
        }

        for (const auto& record : kw) {
            const auto wname_arg = record
                .getItem<ParserKeywords::WELPI::WELL_NAME>()
                .getTrimmedString(0);

            if (wname_arg == "?") {
                const auto& well_range = matches.wells();
                wells.insert(wells.end(), well_range.begin(), well_range.end());
            }
            else {
                const auto& well_range = well_matcher.wells(wname_arg);
                wells.insert(wells.end(), well_range.begin(), well_range.end());
            }
        }
    }

    if (! wells.empty()) {
        wells = well_matcher.sort(wells);

        // Note: std::unique() is sufficient here.  We don't need to care
        // about the particular sort order to identify duplicate strings,
        // only that any duplicates appear consecutively in the sequence.
        wells.erase(std::unique(wells.begin(), wells.end()), wells.end());
    }

    return wells;
}

void ActionX::required_summary(std::unordered_set<std::string>& required_summary) const
{
    this->condition.required_summary(required_summary);
}

void ActionX::requisiteSummaryVectors(RequisiteSummaryVectors& vectors) const
{
    this->condition.requisiteSummaryVectors(vectors);
}

void ActionX::update_id(const std::size_t id)
{
    this->m_id = id;
}

std::vector<std::string> ActionX::keyword_strings() const
{
    auto kw_strings = std::vector<std::string>{};

    std::stringstream ss;

    for (auto line = std::string{}; const auto& kw : this->keywords) {
        ss.str({});
        ss.clear();
        ss << kw;

        auto kw_lines = std::ranges::subrange
            (std::istreambuf_iterator<char>(ss), std::default_sentinel);

        // Note: We need lazy_split() in C++20 instead of split() because the
        // underlying stream buffer iterator is just an input iterator, not a
        // forward iterator.  C++23 relaxes that requirement and allows split()
        // to work with input iterators.
        for (auto&& line_range : kw_lines | std::views::lazy_split('\n')) {
            line.clear();

            // C++20 limitation: Std::string cannot be constructed
            // directly from lazy_view's subrange.  We need to copy
            // the subrange into a string before putting it into the
            // vector.  C++23 relaxes that requirement and allows
            // constructing a string directly in the vector from a
            // lazy_view's subrange.  See
            // https://en.cppreference.com/w/cpp/ranges/lazy_split
            std::ranges::copy(line_range, std::back_inserter(line));

            if (! line.empty()) {
                kw_strings.push_back(std::move(line));
            }
        }
    }

    kw_strings.emplace_back("ENDACTIO");

    return kw_strings;
}

bool ActionX::operator==(const ActionX& data) const
{
    return (this->name() == data.name())
        && (this->max_run() == data.max_run())
        && (this->min_wait() == data.min_wait())
        && (this->start_time() == data.start_time())
        && (this->id() == data.id())
        && (this->keywords == data.keywords)
        && (this->condition == data.condition)
        && (this->conditions() == data.conditions())
        ;
}

std::pair<ActionX, std::vector<std::pair<std::string, std::string>>>
parseActionX(const DeckKeyword& kw,
             const Actdims&     actdims,
             const time_point   start_time)
{
    const auto record = kw.getRecord(0);
    const auto name = record.getItem<ParserKeywords::ACTIONX::NAME>().getTrimmedString(0);

    auto tokens = std::vector<std::string>{};
    auto conditions = std::vector<Condition>{};
    for (std::size_t record_index = 1; record_index < kw.size(); ++record_index) {
        const auto cond_tokens = RawString::strings
            (kw.getRecord(record_index)
             .getItem<ParserKeywords::ACTIONX::CONDITION>()
             .getData<RawString>());

        std::ranges::transform(cond_tokens, std::back_inserter(tokens),
                               [&loc = kw.location()](const auto& token)
                               { return dequote(token, loc); });

        conditions.emplace_back(cond_tokens, kw.location());
    }

    auto condition_errors = std::vector<std::pair<std::string, std::string>>{};
    if (conditions.empty()) {
        condition_errors.emplace_back
            (ParseContext::ACTIONX_NO_CONDITION,
             fmt::format("Action {} does not have a condition.", name));
    }

    if (conditions.size() > actdims.max_conditions()) {
        condition_errors.emplace_back
            (ParseContext::ACTIONX_CONDITION_ERROR,
             fmt::format("Action {} has too many conditions "
                         "- adjust item 4 of ACTDIMS to at "
                         "least {}.", name, conditions.size()));
    }

    try {
        return {
            ActionX {
                name,
                static_cast<std::size_t>(record.getItem<ParserKeywords::ACTIONX::NUM>().get<int>(0)),
                record.getItem<ParserKeywords::ACTIONX::MIN_WAIT>().getSIDouble(0),
                start_time,
                std::move(conditions),
                tokens
            },
            condition_errors
        };
    }
    catch (const std::invalid_argument& e) {
        condition_errors.emplace_back
            (ParseContext::ACTIONX_CONDITION_ERROR,
             fmt::format("Failed to parse triggering condition "
                         "for action '{}':\n\n{}\n\n",
                         name, e.what()));

        return { ActionX(record, start_time), std::move(condition_errors) };
    }
}

} // namespace Opm::Action
