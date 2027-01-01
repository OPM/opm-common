/*
  Copyright (C) 2024 SINTEF Digital, Mathematics and Cybernetics.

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

#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>

#include <opm/input/eclipse/EclipseState/Runspec.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Tabdims.hpp>

#include <opm/common/utility/OpmInputError.hpp>
#include <opm/common/utility/SaltArray.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/LogUtil.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckSection.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/A.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/B.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/C.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/D.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/E.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/F.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/H.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/L.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/M.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/N.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/O.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/P.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/S.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/T.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/V.hpp>
#include <opm/input/eclipse/Parser/ParserKeywords/Z.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

    template <typename Keyword>
    const Opm::DeckKeyword* getSinglePropsKeyword(const Opm::PROPSSection& props_section)
    {
        if (!props_section.hasKeyword<Keyword>()) {
            return nullptr;
        }

        const auto& keywords = props_section.get<Keyword>();
        if (keywords.size() > 1) {
            throw Opm::OpmInputError {
                fmt::format("there are multiple {} keyword specifications", keywords.front().name()),
                keywords.begin()->location()
            };
        }

        return &keywords.back();
    }

    void validateKeywordRegionCount(const Opm::DeckKeyword& kw,
                                    const std::size_t       num_regions,
                                    const std::string_view  region_description,
                                    const bool              has_default_value)
    {
        const auto& kw_name = kw.name();
        if (kw.size() > num_regions) {
            throw Opm::OpmInputError {
                fmt::format("there are {} {}, while {} "
                            "regions are specified in {}",
                            num_regions, region_description, kw.size(), kw_name),
                kw.location()
            };
        }

        if (!has_default_value && kw.size() != num_regions) {
            throw Opm::OpmInputError {
                fmt::format("there are {} {}, while only {} "
                            "regions are specified in {}",
                            num_regions, region_description, kw.size(), kw_name),
                kw.location()
            };
        }
    }

    template <typename Keyword, typename Props>
    void parsingKeywordValues(const Opm::DeckKeyword&     kw,
                              std::vector<Props>&         regions,
                              std::vector<double> Props::* prop,
                              const std::size_t           num_values,
                              const std::optional<double> default_value)
    {
        const auto& kw_name = kw.name();

        for (std::size_t i = 0; i < kw.size(); ++i) {
            const auto& item = kw.getRecord(i).template getItem<typename Keyword::DATA>();
            const auto& data = item.getSIDoubleData();

            if (!default_value.has_value()) {
                if (data.size() != num_values) {
                    const auto msg = fmt::format("in keyword {}, {} values are specified, "
                                                 "but {} values are expected",
                                                 kw_name, data.size(), num_values);
                    throw Opm::OpmInputError(msg, kw.location());
                }
            }
            else if (data.size() > num_values) {
                const auto msg = fmt::format("in keyword {}, {} values are specified, "
                                                   "but at most {} values are expected",
                                                   kw_name, data.size(), num_values);
                throw Opm::OpmInputError(msg, kw.location());
            }

            std::ranges::copy(data, (regions[i].*prop).begin());
        }
    }

    // The keywords that are given where they are not used (no THERMAL or ENTHALPY), and the
    // combinations of the specific-heat keywords that are not consistent in a THERMAL run.
    // Warnings only. The pressure-enthalpy formulation (ENTHALPY) takes SPECHG (and SPECHH)
    // alone as the heat capacity of the ideal gas, and the simulator checks what it needs.
    void warningForSpecificHeatKeywords(const Opm::PROPSSection& section,
                                        const bool thermal,
                                        const bool enthalpy)
    {
        using namespace std::string_view_literals;
        using Opm::ParserKeywords::HEATVAP;
        using Opm::ParserKeywords::HEATVAPE;
        using Opm::ParserKeywords::HEATVAPS;
        using Opm::ParserKeywords::SPECHA;
        using Opm::ParserKeywords::SPECHB;
        using Opm::ParserKeywords::SPECHG;
        using Opm::ParserKeywords::SPECHH;

        const bool specha = section.hasKeyword<SPECHA>();
        const bool spechg = section.hasKeyword<SPECHG>();
        const bool heatvap = section.hasKeyword<HEATVAP>();
        const bool heatvaps = section.hasKeyword<HEATVAPS>();

        const std::array given {
            std::pair {"SPECHA"sv, specha},
            std::pair {"SPECHB"sv, section.hasKeyword<SPECHB>()},
            std::pair {"SPECHG"sv, spechg},
            std::pair {"SPECHH"sv, section.hasKeyword<SPECHH>()},
            std::pair {"HEATVAP"sv, heatvap},
            std::pair {"HEATVAPE"sv, section.hasKeyword<HEATVAPE>()},
            std::pair {"HEATVAPS"sv, heatvaps},
        };
        std::string names;
        for (const auto& [name, is_given] : given) {
            if (is_given) {
                fmt::format_to(std::back_inserter(names), " {}", name);
            }
        }
        if (names.empty()) {
            return;
        }

        // the specific heats belong to the runs with an energy equation (THERMAL or ENTHALPY)
        if (!thermal && !enthalpy) {
            Opm::OpmLog::warning(fmt::format("Neither THERMAL nor ENTHALPY is specified, the "
                                             "following keywords for the specific heat of the "
                                             "components in PROPS section will be ignored:\n{}",
                                             names));
            return;
        }

        if (!thermal) {
            return;
        }

        // SPECHA, SPECHG and HEATVAP: two of them determine the third, one of SPECHA and SPECHG
        // is needed with HEATVAP or with a slope (SPECHB, SPECHH), and HEATVAPS goes with both
        // SPECHA and SPECHG
        if (specha && spechg && heatvap) {
            Opm::OpmLog::warning("SPECHA, SPECHG and HEATVAP are all specified, but only two of "
                                 "them may be");
        }
        if (heatvap && !specha && !spechg) {
            Opm::OpmLog::warning("HEATVAP is specified without SPECHA or SPECHG, one of them is "
                                 "needed");
        }
        if ((section.hasKeyword<SPECHB>() || section.hasKeyword<SPECHH>()) && !specha && !spechg) {
            Opm::OpmLog::warning("SPECHB or SPECHH is specified without SPECHA or SPECHG, the "
                                 "slope needs the constant term");
        }
        if (heatvaps && heatvap) {
            Opm::OpmLog::warning("HEATVAPS is specified together with HEATVAP, but it goes only "
                                 "with SPECHA and SPECHG");
        }
        if (heatvaps && !(specha && spechg)) {
            Opm::OpmLog::warning("HEATVAPS is specified without both SPECHA and SPECHG");
        }
    }

    std::string_view reservoirKeywordName(std::string_view surface_keyword_name)
    {
        static const std::unordered_map<std::string_view, std::string_view> mapping {
            {Opm::ParserKeywords::MWS::keywordName,    Opm::ParserKeywords::MW::keywordName},
            {Opm::ParserKeywords::ACFS::keywordName,   Opm::ParserKeywords::ACF::keywordName},
            {Opm::ParserKeywords::PCRITS::keywordName, Opm::ParserKeywords::PCRIT::keywordName},
            {Opm::ParserKeywords::TCRITS::keywordName, Opm::ParserKeywords::TCRIT::keywordName},
            {Opm::ParserKeywords::TBOILS::keywordName, Opm::ParserKeywords::TBOIL::keywordName},
            {Opm::ParserKeywords::VCRITS::keywordName, Opm::ParserKeywords::VCRIT::keywordName},
            {Opm::ParserKeywords::ZCRITS::keywordName, Opm::ParserKeywords::ZCRIT::keywordName},
            {Opm::ParserKeywords::SSHIFTS::keywordName, Opm::ParserKeywords::SSHIFT::keywordName},
            {Opm::ParserKeywords::BICS::keywordName,   Opm::ParserKeywords::BIC::keywordName},
        };

        return mapping.at(surface_keyword_name);
    }

    // The following function is used to parse compositional related keywords:
    // MW, ACF, BIC, PCRIT, TCRIT, VCRIT and SSHIFT, and so on.
    template <typename Keyword, typename Props>
    void processKeyword(const Opm::PROPSSection& props_section,
                        std::vector<Props>& regions,
                        std::vector<double> Props::* prop,
                        const std::size_t num_values,
                        const std::optional<double> default_value = std::nullopt)
    {
        const auto* kw = getSinglePropsKeyword<Keyword>(props_section);
        if (!kw) {
            if (default_value.has_value()) {
                for (auto& region : regions) {
                    (region.*prop).assign(num_values, default_value.value());
                }
            }

            return;
        }

        for (auto& region : regions) {
            (region.*prop).assign(num_values, default_value.value_or(0.0));
        }

        validateKeywordRegionCount(*kw, regions.size(), "EOS regions",
                                   default_value.has_value());

        parsingKeywordValues<Keyword>(*kw, regions, prop, num_values, default_value);
    }

    // Parse one surface keyword. If absent, inherit per-region reservoir values.
    // If present, use only keyword data/defaults (no reservoir fallback).
    template <typename Keyword, typename Props>
    void processSurfaceKeyword(const Opm::PROPSSection& props_section,
                               std::vector<Props>& surface,
                               const std::vector<Props>& reservoir,
                               std::vector<double> Props::* prop,
                               const std::size_t num_values,
                               const std::optional<double> default_value = std::nullopt)
    {
        const auto* kw = getSinglePropsKeyword<Keyword>(props_section);

        // The reservoir property is populated whenever the reservoir keyword
        // is specified or an item default exists for it.
        const bool res_specified = default_value.has_value() ||
            (!reservoir.empty() && !(reservoir.front().*prop).empty());

        if (!kw) {
            // Missing surface keyword: inherit from reservoir regions.
            if (res_specified) {
                for (std::size_t i = 0; i < surface.size(); ++i) {
                    const std::size_t res_idx = std::min(i, reservoir.size() - 1);
                    surface[i].*prop = reservoir[res_idx].*prop;
                }
            }
            return;
        }

        if (!res_specified) {
            throw Opm::OpmInputError(
                fmt::format("surface keyword {} is specified, but reservoir keyword {} is not specified",
                            kw->name(), reservoirKeywordName(kw->name())),
                kw->location());
        }

        // Specified surface keyword: require full region coverage if no item default exists.
        validateKeywordRegionCount(*kw, surface.size(), "surface EOS regions",
                                   default_value.has_value());

        for (auto& region : surface) {
            (region.*prop).assign(num_values, default_value.value_or(0.0));
        }

        parsingKeywordValues<Keyword>(*kw, surface, prop, num_values, default_value);
    }

    // EOS-constant defaults (OMEGAA, OMEGAB) depend on the EOS type of a region.
    // Returns {omega_a_default, omega_b_default}.
    std::pair<double, double>
    omegaDefaultsForEosType(Opm::CompositionalConfig::EOSType eos)
    {
        using EOSType = Opm::CompositionalConfig::EOSType;
        // Omega_a and Omega_b of the two-parameter cubic equations of state.
        constexpr double pengRobinsonOmegaA = 0.457235529;
        constexpr double pengRobinsonOmegaB = 0.077796074;
        constexpr double redlichKwongOmegaA = 0.4274802;
        constexpr double redlichKwongOmegaB = 0.08664035;
        switch (eos) {
            case EOSType::PR:
            case EOSType::PRCORR:
            case EOSType::PRSW:
                return {pengRobinsonOmegaA, pengRobinsonOmegaB};
            case EOSType::RK:
            case EOSType::SRK:
            case EOSType::ZJ:
                return {redlichKwongOmegaA, redlichKwongOmegaB};
        }
        throw std::invalid_argument("Unknown EOSType for OMEGAA/OMEGAB defaults");
    }

    // Build the per-region OMEGAA/OMEGAB defaults for a set of EOS regions.
    template <typename Props>
    void buildOmegaDefaults(const std::vector<Props>& regions,
                            std::vector<double>& omega_a_def,
                            std::vector<double>& omega_b_def)
    {
        omega_a_def.resize(regions.size());
        omega_b_def.resize(regions.size());
        for (std::size_t r = 0; r < regions.size(); ++r) {
            const auto [a, b] = omegaDefaultsForEosType(regions[r].eos_type);
            omega_a_def[r] = a;
            omega_b_def[r] = b;
        }
    }

    // OMEGAA/OMEGAB use the keyword item default (-1) as a sentinel: only strictly
    // positive deck values override the EOS-type-dependent per-region default.
    template <typename Keyword, typename Props>
    void applyPositiveOmegaOverride(const Opm::DeckKeyword& kw,
                                    std::vector<Props>& regions,
                                    std::vector<double> Props::* prop,
                                    const std::size_t num_values)
    {
        for (std::size_t i = 0; i < kw.size(); ++i) {
            const auto& item = kw.getRecord(i).template getItem<typename Keyword::DATA>();
            const auto& data = item.getSIDoubleData();
            if (data.size() > num_values) {
                const auto msg = fmt::format("in keyword {}, {} values are specified, "
                                             "but at most {} values are expected",
                                             kw.name(), data.size(), num_values);
                throw Opm::OpmInputError(msg, kw.location());
            }
            for (std::size_t c = 0; c < data.size(); ++c) {
                if (data[c] > 0.0) {
                    (regions[i].*prop)[c] = data[c];
                }
            }
        }
    }

    // Parse a reservoir EOS-constant keyword (OMEGAA/OMEGAB). The target is
    // pre-populated with the per-region defaults so it always holds valid data,
    // even when the keyword is absent. Only positive deck values override.
    template <typename Keyword, typename Props>
    void processOmegaKeyword(const Opm::PROPSSection& props_section,
                             std::vector<Props>& regions,
                             std::vector<double> Props::* prop,
                             const std::vector<double>& region_defaults,
                             const std::size_t num_values)
    {
        for (std::size_t r = 0; r < regions.size(); ++r) {
            (regions[r].*prop).assign(num_values, region_defaults[r]);
        }

        const auto* kw = getSinglePropsKeyword<Keyword>(props_section);
        if (!kw) {
            return;
        }

        // OMEGAA/OMEGAB always carry an item default, so fewer than num_eos_res
        // regions is allowed; the remaining regions keep their defaults.
        validateKeywordRegionCount(*kw, regions.size(), "EOS regions",
                                   /*has_default_value=*/true);

        applyPositiveOmegaOverride<Keyword>(*kw, regions, prop, num_values);
    }

    // Parse a surface EOS-constant keyword (OMEGAAS/OMEGABS). If absent, inherit
    // from the reservoir omega regions; if present, pre-populate with the surface
    // EOS-type defaults and let only positive deck values override.
    template <typename Keyword, typename Props>
    void processOmegaSurfaceKeyword(const Opm::PROPSSection& props_section,
                                    std::vector<Props>& surface,
                                    const std::vector<Props>& reservoir,
                                    std::vector<double> Props::* prop,
                                    const std::vector<double>& region_defaults_surf,
                                    const std::size_t num_values)
    {
        const auto* kw = getSinglePropsKeyword<Keyword>(props_section);

        if (!kw) {
            // Missing surface keyword: inherit from reservoir omega regions.
            for (std::size_t i = 0; i < surface.size(); ++i) {
                const std::size_t res_idx = std::min(i, reservoir.size() - 1);
                surface[i].*prop = reservoir[res_idx].*prop;
            }
            return;
        }

        for (std::size_t r = 0; r < surface.size(); ++r) {
            (surface[r].*prop).assign(num_values, region_defaults_surf[r]);
        }

        validateKeywordRegionCount(*kw, surface.size(), "surface EOS regions",
                                   /*has_default_value=*/true);

        applyPositiveOmegaOverride<Keyword>(*kw, surface, prop, num_values);
    }

    // Molecular diffusion coefficients of each component in one phase
    // (DIFFCOIL, DIFFCGAS), in SI units, from the keyword's single record.
    // Missing trailing values, and the whole keyword if absent, take the
    // keyword's default value, as written decks drop trailing defaults.
    template <typename Keyword>
    std::vector<double> readDiffusionCoefficients(const Opm::PROPSSection& props_section,
                                                  const std::size_t num_comps)
    {
        auto coefficients = std::vector<double>(num_comps, Keyword::DATA::defaultValue);

        const auto* kw = getSinglePropsKeyword<Keyword>(props_section);
        if (kw == nullptr) {
            return coefficients;
        }

        const auto& data = kw->getRecord(0)
            .template getItem<typename Keyword::DATA>().getSIDoubleData();
        if (data.size() > num_comps) {
            throw Opm::OpmInputError {
                fmt::format("in keyword {}, {} values are specified, but at "
                            "most {} values are expected, one per component",
                            kw->name(), data.size(), num_comps),
                kw->location()
            };
        }

        const auto invalid = [](const double d) { return !std::isfinite(d) || d < 0.0; };
        if (std::ranges::any_of(data, invalid)) {
            throw Opm::OpmInputError {
                fmt::format("in keyword {}, the diffusion coefficients "
                            "must be finite and non-negative", kw->name()),
                kw->location()
            };
        }

        std::ranges::copy(data, coefficients.begin());
        return coefficients;
    }

    // Resolve EOS/EOSS from PROPS or RUNSPEC (exclusive), with at most one instance.
    template <typename Keyword>
    const Opm::DeckKeyword*
    resolveEosKeyword(const Opm::PROPSSection&   props_section,
                      const Opm::RUNSPECSection& runspec_section)
    {
        const bool  has_props   = props_section  .hasKeyword<Keyword>();
        const bool  has_runspec = runspec_section.hasKeyword<Keyword>();

        if (!has_props && !has_runspec) {
            return nullptr;
        }

        if (has_props && has_runspec) {
            throw Opm::OpmInputError(
                fmt::format("{} is specified in both RUNSPEC and PROPS sections",
                            props_section.get<Keyword>().front().name()),
                props_section.get<Keyword>().begin()->location());
        }

        const auto& keywords = has_props
            ? props_section  .get<Keyword>()
            : runspec_section.get<Keyword>();

        if (keywords.size() > 1) {
            throw Opm::OpmInputError(
                fmt::format("there are multiple {} keyword specifications", keywords.front().name()),
                keywords.begin()->location());
        }

        return &keywords.back();
    }

    // Parse EOS/EOSS records into pre-sized output.
    // Defaulted EQUATION items are skipped, keeping the caller-provided default.
    template <typename Keyword, typename Props>
    void parseEosRecords(const Opm::DeckKeyword& kw,
                         std::vector<Props>&     regions,
                         const std::string_view  region_description)
    {
        const auto& kw_name = kw.name();

        if (kw.size() > regions.size()) {
            throw Opm::OpmInputError(
                fmt::format("{} equations of state are specified in keyword {}, "
                            "which is more than the number of {} regions of {}.",
                            kw.size(), kw_name, region_description, regions.size()),
                kw.location());
        }

        for (std::size_t i = 0; i < kw.size(); ++i) {
            const auto& item = kw.getRecord(i).template getItem<typename Keyword::EQUATION>();
            if (item.defaultApplied(0)) {
                continue;
            }
            regions[i].eos_type =
                Opm::CompositionalConfig::eosTypeFromString(item.getTrimmedString(0));
        }
    }

    std::size_t cpaComponentIndex(const std::vector<std::string>& names,
                                  const std::string& name,
                                  const Opm::DeckKeyword& kw)
    {
        const auto it = std::ranges::find(names, name);
        if (it == names.end()) {
            throw Opm::OpmInputError {
                fmt::format("{} refers to the component {}, which is not in CNAMES",
                            kw.name(), name),
                kw.location()
            };
        }
        return static_cast<std::size_t>(std::distance(names.begin(), it));
    }

    // The two components of a CPACROSS or CPABIC record, which must differ and
    // must not repeat a pair of an earlier record.
    std::pair<std::size_t, std::size_t>
    cpaPair(const std::vector<std::string>& names,
            const Opm::DeckRecord& record,
            const Opm::DeckKeyword& kw,
            std::vector<std::pair<std::size_t, std::size_t>>& seen)
    {
        const auto first = cpaComponentIndex(names, record.getItem(0).getTrimmedString(0), kw);
        const auto second = cpaComponentIndex(names, record.getItem(1).getTrimmedString(0), kw);
        if (first == second) {
            throw Opm::OpmInputError {
                fmt::format("{} pairs the component {} with itself", kw.name(), names[first]),
                kw.location()
            };
        }
        const auto key = std::pair {std::min(first, second), std::max(first, second)};
        if (std::ranges::find(seen, key) != seen.end()) {
            throw Opm::OpmInputError {
                fmt::format("{} repeats the pair {} {}", kw.name(), names[first], names[second]),
                kw.location()
            };
        }
        seen.push_back(key);
        return {first, second};
    }

    Opm::CompositionalConfig::CPAProps
    parseCpa(const Opm::PROPSSection& props_section,
             const Opm::DeckKeyword& cpa_kw,
             const std::vector<std::string>& names,
             const std::vector<Opm::CompositionalConfig::EOSProps>& regions)
    {
        using CPAProps = Opm::CompositionalConfig::CPAProps;
        using EOSType = Opm::CompositionalConfig::EOSType;

        for (std::size_t region = 0; region < regions.size(); ++region) {
            const auto type = regions[region].eos_type;
            if (type != EOSType::PR && type != EOSType::PRCORR && type != EOSType::SRK) {
                throw Opm::OpmInputError {
                    fmt::format("CPA needs the PR, PRCORR or SRK equation of state, "
                                "but EOS region {} uses {}",
                                region + 1, Opm::CompositionalConfig::eosTypeToString(type)),
                    cpa_kw.location()
                };
            }
        }

        CPAProps cpa;
        {
            using KW = Opm::ParserKeywords::CPA;
            const auto method
                = cpa_kw.getRecord(0).getItem<KW::SITE_FRACTIONS>().getTrimmedString(0);
            if (method == "EXACT") {
                cpa.site_fractions = CPAProps::SiteFractions::Exact;
            } else if (method == "EXPLICIT") {
                cpa.site_fractions = CPAProps::SiteFractions::Explicit;
            } else {
                throw Opm::OpmInputError {
                    fmt::format("CPA site fractions must be EXACT or EXPLICIT, not {}", method),
                    cpa_kw.location()
                };
            }
        }

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPACOMP>(props_section);
            kw != nullptr)
        {
            using KW = Opm::ParserKeywords::CPACOMP;
            for (const auto& record : *kw) {
                CPAProps::Component component;
                component.index = cpaComponentIndex(
                    names, record.getItem<KW::COMPONENT>().getTrimmedString(0), *kw);
                const auto& name = names[component.index];
                if (std::ranges::any_of(cpa.components, [&component](const auto& c)
                                        { return c.index == component.index; })) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACOMP repeats the component {}", name), kw->location()
                    };
                }

                component.positive_sites = record.getItem<KW::POSITIVE_SITES>().get<int>(0);
                component.negative_sites = record.getItem<KW::NEGATIVE_SITES>().get<int>(0);
                component.bipolar_sites = record.getItem<KW::BIPOLAR_SITES>().get<int>(0);
                const bool has_sites = component.positive_sites > 0
                    || component.negative_sites > 0 || component.bipolar_sites > 0;
                if (component.positive_sites < 0 || component.negative_sites < 0
                    || component.bipolar_sites < 0
                    || (component.bipolar_sites > 0
                        && (component.positive_sites > 0 || component.negative_sites > 0))) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACOMP gives the component {} a negative number of sites, "
                                    "or bipolar sites together with positive or negative ones",
                                    name),
                        kw->location()
                    };
                }

                component.energy = record.getItem<KW::ENERGY>().getSIDouble(0);
                component.volume = record.getItem<KW::VOLUME>().getSIDouble(0);
                if (component.energy < 0.0 || component.volume < 0.0
                    || ((component.energy > 0.0) != (component.volume > 0.0))
                    || (component.energy > 0.0 && !has_sites)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACOMP: the self-association of the component {} needs a "
                                    "positive energy and volume, and association sites",
                                    name),
                        kw->location()
                    };
                }

                const auto optional_value = [&record](const auto& item) -> std::optional<double> {
                    if (item.defaultApplied(0)) {
                        return std::nullopt;
                    }
                    return item.getSIDouble(0);
                };
                component.a0 = optional_value(record.getItem<KW::A0>());
                component.b = optional_value(record.getItem<KW::B>());
                component.c1 = optional_value(record.getItem<KW::C1>());
                if ((component.a0 && *component.a0 <= 0.0)
                    || (component.b && *component.b <= 0.0)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACOMP: A0 and B of the component {} must be positive", name),
                        kw->location()
                    };
                }
                cpa.components.push_back(component);
            }
        }

        const auto self_associates = [&cpa](const std::size_t index) {
            return std::ranges::any_of(cpa.components, [index](const auto& c)
                                       { return c.index == index && c.energy > 0.0; });
        };
        const auto has_sites = [&cpa](const std::size_t index) {
            return std::ranges::any_of(cpa.components, [index](const auto& c) {
                return c.index == index
                    && (c.positive_sites > 0 || c.negative_sites > 0 || c.bipolar_sites > 0);
            });
        };

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPACROSS>(props_section);
            kw != nullptr)
        {
            using KW = Opm::ParserKeywords::CPACROSS;
            std::vector<std::pair<std::size_t, std::size_t>> seen;
            for (const auto& record : *kw) {
                CPAProps::Cross cross;
                std::tie(cross.pair.first, cross.pair.second) = cpaPair(names, record, *kw, seen);
                const auto& first = names[cross.pair.first];
                const auto& second = names[cross.pair.second];

                const auto rule = record.getItem<KW::RULE>().getTrimmedString(0);
                if (rule == "CR1") {
                    cross.rule = CPAProps::CrossRule::CR1;
                } else if (rule == "ELLIOTT") {
                    cross.rule = CPAProps::CrossRule::Elliott;
                } else if (rule == "SOLVATION") {
                    cross.rule = CPAProps::CrossRule::Solvation;
                } else if (rule == "NONE") {
                    cross.rule = CPAProps::CrossRule::None;
                } else {
                    throw Opm::OpmInputError {
                        fmt::format("CPACROSS rule {} for {} {} is not one of CR1, ELLIOTT, "
                                    "SOLVATION and NONE", rule, first, second),
                        kw->location()
                    };
                }

                const auto& coefficients = record.getItem<KW::COEFFICIENTS>();
                if (coefficients.data_size() > 0) {
                    cross.pair.coefficients = coefficients.getSIDoubleData();
                }
                const bool solvation = cross.rule == CPAProps::CrossRule::Solvation;
                if (solvation == cross.pair.coefficients.empty()) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACROSS: the pair {} {} needs coefficients with the "
                                    "SOLVATION rule and none with the others", first, second),
                        kw->location()
                    };
                }
                if (cross.rule != CPAProps::CrossRule::None
                    && !(has_sites(cross.pair.first) && has_sites(cross.pair.second))) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACROSS: both {} and {} need association sites in CPACOMP",
                                    first, second),
                        kw->location()
                    };
                }
                if (solvation
                    && self_associates(cross.pair.first) == self_associates(cross.pair.second)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACROSS: SOLVATION needs exactly one of {} and {} to "
                                    "self-associate", first, second),
                        kw->location()
                    };
                }
                if ((cross.rule == CPAProps::CrossRule::CR1
                     || cross.rule == CPAProps::CrossRule::Elliott)
                    && !(self_associates(cross.pair.first) && self_associates(cross.pair.second))) {
                    throw Opm::OpmInputError {
                        fmt::format("CPACROSS: {} needs both {} and {} to self-associate",
                                    rule, first, second),
                        kw->location()
                    };
                }
                cpa.cross.push_back(std::move(cross));
            }
        }

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPABIC>(props_section);
            kw != nullptr)
        {
            using KW = Opm::ParserKeywords::CPABIC;
            std::vector<std::pair<std::size_t, std::size_t>> seen;
            for (const auto& record : *kw) {
                CPAProps::PairPolynomial bic;
                std::tie(bic.first, bic.second) = cpaPair(names, record, *kw, seen);
                const auto& coefficients = record.getItem<KW::COEFFICIENTS>();
                if (coefficients.data_size() == 0) {
                    throw Opm::OpmInputError {
                        fmt::format("CPABIC gives no coefficients for {} {}",
                                    names[bic.first], names[bic.second]),
                        kw->location()
                    };
                }
                bic.coefficients = coefficients.getSIDoubleData();
                cpa.interaction_coefficients.push_back(std::move(bic));
            }
        }

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPAHV>(props_section);
            kw != nullptr)
        {
            using KW = Opm::ParserKeywords::CPAHV;
            std::vector<std::pair<std::size_t, std::size_t>> seen;
            for (const auto& record : *kw) {
                CPAProps::PairPolynomial energy;
                std::tie(energy.first, energy.second) = cpaPair(names, record, *kw, seen);
                const auto& coefficients = record.getItem<KW::COEFFICIENTS>();
                if (coefficients.data_size() == 0) {
                    throw Opm::OpmInputError {
                        fmt::format("CPAHV gives no coefficients for {} {}",
                                    names[energy.first], names[energy.second]),
                        kw->location()
                    };
                }
                const auto same_pair = [&energy](const auto& bic) {
                    return std::minmax(bic.first, bic.second)
                        == std::minmax(energy.first, energy.second);
                };
                if (std::ranges::any_of(cpa.interaction_coefficients, same_pair)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPAHV and CPABIC both give the pair {} {}",
                                    names[energy.first], names[energy.second]),
                        kw->location()
                    };
                }
                energy.coefficients = coefficients.getSIDoubleData();
                cpa.huron_vidal.push_back(std::move(energy));
            }
        }

        constexpr double angstrom = 1e-10;
        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPAION>(props_section);
            kw != nullptr)
        {
            using KW = Opm::ParserKeywords::CPAION;
            if (getSinglePropsKeyword<Opm::ParserKeywords::CPADIEL>(props_section) == nullptr) {
                throw Opm::OpmInputError {
                    "CPAION needs the static permittivity from CPADIEL", kw->location()
                };
            }
            for (const auto& record : *kw) {
                CPAProps::Ion ion;
                ion.index = cpaComponentIndex(
                    names, record.getItem<KW::COMPONENT>().getTrimmedString(0), *kw);
                const auto& name = names[ion.index];
                if (std::ranges::any_of(cpa.ions, [&ion](const auto& i)
                                        { return i.index == ion.index; })) {
                    throw Opm::OpmInputError {
                        fmt::format("CPAION repeats the component {}", name), kw->location()
                    };
                }
                ion.charge = record.getItem<KW::CHARGE>().get<int>(0);
                ion.diameter = record.getItem<KW::DIAMETER>().get<double>(0) * angstrom;
                ion.born_radius = record.getItem<KW::BORN_RADIUS>().get<double>(0) * angstrom;
                if (ion.charge == 0 || !(ion.diameter > 0.0) || !(ion.born_radius > 0.0)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPAION: the ion {} needs a charge, and a positive "
                                    "diameter and Born radius",
                                    name),
                        kw->location()
                    };
                }
                cpa.ions.push_back(ion);
            }
        }

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPAHV>(props_section);
            kw != nullptr)
        {
            const auto is_ion = [&cpa](const std::size_t c) {
                return std::ranges::any_of(cpa.ions,
                                           [c](const auto& ion) { return ion.index == c; });
            };
            const auto has_energy = [&cpa](const std::size_t c) {
                return std::ranges::any_of(cpa.huron_vidal, [c](const auto& energy)
                                           { return energy.first == c || energy.second == c; });
            };
            for (const auto& energy : cpa.huron_vidal) {
                if (is_ion(energy.first) && !is_ion(energy.second)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPAHV: give the molecule {} before the ion {}",
                                    names[energy.second], names[energy.first]),
                        kw->location()
                    };
                }
            }
            for (std::size_t k = 0; k < cpa.ions.size(); ++k) {
                for (std::size_t l = k + 1; l < cpa.ions.size(); ++l) {
                    const auto i = cpa.ions[k].index;
                    const auto j = cpa.ions[l].index;
                    const auto given = [i, j](const auto& pair)
                    { return std::minmax(pair.first, pair.second) == std::minmax(i, j); };
                    if (has_energy(i) && has_energy(j)
                        && std::ranges::none_of(cpa.huron_vidal, given)
                        && std::ranges::none_of(cpa.interaction_coefficients, given))
                    {
                        throw Opm::OpmInputError {
                            fmt::format("CPAHV gives energies to the ions {} and {}, so their "
                                        "pair needs a record in CPAHV or CPABIC",
                                        names[i], names[j]),
                            kw->location()
                        };
                    }
                }
            }
        }

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPAKIRK>(props_section);
            kw != nullptr)
        {
            using KW = Opm::ParserKeywords::CPAKIRK;
            constexpr double degree = std::numbers::pi / 180.0;
            for (const auto& record : *kw) {
                CPAProps::BondedGFactor bonded;
                bonded.index = cpaComponentIndex(
                    names, record.getItem<KW::COMPONENT>().getTrimmedString(0), *kw);
                const auto& name = names[bonded.index];
                if (std::ranges::any_of(cpa.bonded_g_factors, [&bonded](const auto& g)
                                        { return g.index == bonded.index; })) {
                    throw Opm::OpmInputError {
                        fmt::format("CPAKIRK repeats the component {}", name), kw->location()
                    };
                }
                if (!self_associates(bonded.index)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPAKIRK: the component {} must self-associate", name),
                        kw->location()
                    };
                }
                bonded.neighbours = record.getItem<KW::NEIGHBOURS>().get<double>(0);
                bonded.gamma = record.getItem<KW::GAMMA>().get<double>(0) * degree;
                bonded.theta = record.getItem<KW::THETA>().get<double>(0) * degree;
                cpa.bonded_g_factors.push_back(bonded);
            }
        }

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::CPADIEL>(props_section);
            kw != nullptr)
        {
            using KW = Opm::ParserKeywords::CPADIEL;
            constexpr double debye = 1e-21 / 299792458.0;
            for (const auto& record : *kw) {
                CPAProps::Dielectric dielectric;
                dielectric.index = cpaComponentIndex(
                    names, record.getItem<KW::COMPONENT>().getTrimmedString(0), *kw);
                const auto& name = names[dielectric.index];
                if (std::ranges::any_of(cpa.dielectrics, [&dielectric](const auto& d)
                                        { return d.index == dielectric.index; })) {
                    throw Opm::OpmInputError {
                        fmt::format("CPADIEL repeats the component {}", name), kw->location()
                    };
                }
                const double volume = record.getItem<KW::POLARIZABILITY>().get<double>(0);
                const double dipole = record.getItem<KW::DIPOLE>().get<double>(0);
                const auto& g_factor = record.getItem<KW::G_FACTOR>();
                const bool bonded = std::ranges::any_of(
                    cpa.bonded_g_factors,
                    [&dielectric](const auto& g) { return g.index == dielectric.index; });
                if (volume < 0.0 || dipole < 0.0
                    || (dipole > 0.0 && (g_factor.data_size() > 0) == bonded)) {
                    throw Opm::OpmInputError {
                        fmt::format("CPADIEL: the component {} needs a polarizability and a "
                                    "dipole moment that are not negative, and a g-factor "
                                    "with its dipole moment, from G_FACTOR or from CPAKIRK",
                                    name),
                        kw->location()
                    };
                }
                dielectric.polarizability_volume = volume * angstrom * angstrom * angstrom;
                dielectric.dipole_moment = dipole * debye;
                dielectric.g_factor = g_factor.getSIDoubleData();
                cpa.dielectrics.push_back(std::move(dielectric));
            }
        }

        for (const auto& bonded : cpa.bonded_g_factors) {
            if (std::ranges::none_of(cpa.dielectrics, [&bonded](const auto& d)
                                     { return d.index == bonded.index && d.dipole_moment > 0.0; })) {
                throw Opm::OpmInputError {
                    fmt::format("CPAKIRK: the component {} needs a dipole moment in CPADIEL",
                                names[bonded.index]),
                    getSinglePropsKeyword<Opm::ParserKeywords::CPAKIRK>(props_section)->location()
                };
            }
        }

        return cpa;
    }

    // Co2StoreConfig reads CNAMES for the Ezrokhi tables of a CO2STORE run, so
    // that run must not be told the keyword is ignored.
    void
    warningForExistingCompKeywords(const Opm::PROPSSection& section,
                                   const std::string_view reason,
                                   const bool cnames_is_read = false)
    {
        using namespace std::string_view_literals;

        const auto keywordCheckers = std::array {
            std::pair {"NCOMPS"sv, section.hasKeyword<Opm::ParserKeywords::NCOMPS>() },
            std::pair {"CNAMES"sv, section.hasKeyword<Opm::ParserKeywords::CNAMES>() },
            std::pair {"EOS"sv,    section.hasKeyword<Opm::ParserKeywords::EOS>() },
            std::pair {"EOSS"sv,   section.hasKeyword<Opm::ParserKeywords::EOSS>() },
            std::pair {"STCOND"sv, section.hasKeyword<Opm::ParserKeywords::STCOND>() },
            std::pair {"PCRIT"sv,  section.hasKeyword<Opm::ParserKeywords::PCRIT>() },
            std::pair {"PCRITS"sv, section.hasKeyword<Opm::ParserKeywords::PCRITS>() },
            std::pair {"TCRIT"sv,  section.hasKeyword<Opm::ParserKeywords::TCRIT>() },
            std::pair {"TCRITS"sv, section.hasKeyword<Opm::ParserKeywords::TCRITS>() },
            std::pair {"TBOIL"sv,  section.hasKeyword<Opm::ParserKeywords::TBOIL>() },
            std::pair {"TBOILS"sv, section.hasKeyword<Opm::ParserKeywords::TBOILS>() },
            std::pair {"VCRIT"sv,  section.hasKeyword<Opm::ParserKeywords::VCRIT>() },
            std::pair {"SSHIFT"sv, section.hasKeyword<Opm::ParserKeywords::SSHIFT>() },
            std::pair {"SSHIFTS"sv, section.hasKeyword<Opm::ParserKeywords::SSHIFTS>() },
            std::pair {"VCRITS"sv, section.hasKeyword<Opm::ParserKeywords::VCRITS>() },
            std::pair {"ZCRIT"sv,  section.hasKeyword<Opm::ParserKeywords::ZCRIT>() },
            std::pair {"ZCRITS"sv, section.hasKeyword<Opm::ParserKeywords::ZCRITS>() },
            std::pair {"MW"sv,     section.hasKeyword<Opm::ParserKeywords::MW>() },
            std::pair {"MWS"sv,    section.hasKeyword<Opm::ParserKeywords::MWS>() },
            std::pair {"ACF"sv,    section.hasKeyword<Opm::ParserKeywords::ACF>() },
            std::pair {"ACFS"sv,   section.hasKeyword<Opm::ParserKeywords::ACFS>() },
            std::pair {"BIC"sv,    section.hasKeyword<Opm::ParserKeywords::BIC>() },
            std::pair {"PRCORR"sv, section.hasKeyword<Opm::ParserKeywords::PRCORR>() },
            std::pair {"BICS"sv,   section.hasKeyword<Opm::ParserKeywords::BICS>() },
            std::pair {"OMEGAA"sv,  section.hasKeyword<Opm::ParserKeywords::OMEGAA>() },
            std::pair {"OMEGAAS"sv, section.hasKeyword<Opm::ParserKeywords::OMEGAAS>() },
            std::pair {"OMEGAB"sv,  section.hasKeyword<Opm::ParserKeywords::OMEGAB>() },
            std::pair {"OMEGABS"sv, section.hasKeyword<Opm::ParserKeywords::OMEGABS>() },
            std::pair {"LBCCOEF"sv, section.hasKeyword<Opm::ParserKeywords::LBCCOEF>() },
            std::pair {"FACTLI"sv,  section.hasKeyword<Opm::ParserKeywords::FACTLI>() },
            std::pair {"PARACHOR"sv, section.hasKeyword<Opm::ParserKeywords::PARACHOR>() },
            std::pair {"SPECHA"sv,   section.hasKeyword<Opm::ParserKeywords::SPECHA>() },
            std::pair {"SPECHB"sv,   section.hasKeyword<Opm::ParserKeywords::SPECHB>() },
            std::pair {"SPECHG"sv,   section.hasKeyword<Opm::ParserKeywords::SPECHG>() },
            std::pair {"SPECHH"sv,   section.hasKeyword<Opm::ParserKeywords::SPECHH>() },
            std::pair {"HEATVAP"sv,  section.hasKeyword<Opm::ParserKeywords::HEATVAP>() },
            std::pair {"HEATVAPE"sv, section.hasKeyword<Opm::ParserKeywords::HEATVAPE>() },
            std::pair {"HEATVAPS"sv, section.hasKeyword<Opm::ParserKeywords::HEATVAPS>() },
            std::pair {"AQCOEF"sv,  section.hasKeyword<Opm::ParserKeywords::AQCOEF>() },
            std::pair {"BICAQ1"sv,  section.hasKeyword<Opm::ParserKeywords::BICAQ1>() },
            std::pair {"BICAQ2"sv,  section.hasKeyword<Opm::ParserKeywords::BICAQ2>() },
            std::pair {"BICAQ3"sv,  section.hasKeyword<Opm::ParserKeywords::BICAQ3>() },
            std::pair {"DIFFCOIL"sv, section.hasKeyword<Opm::ParserKeywords::DIFFCOIL>() },
            std::pair {"CPA"sv,      section.hasKeyword<Opm::ParserKeywords::CPA>() },
            std::pair {"CPACOMP"sv,  section.hasKeyword<Opm::ParserKeywords::CPACOMP>() },
            std::pair {"CPACROSS"sv, section.hasKeyword<Opm::ParserKeywords::CPACROSS>() },
            std::pair {"CPABIC"sv,   section.hasKeyword<Opm::ParserKeywords::CPABIC>() },
            std::pair {"CPAION"sv,   section.hasKeyword<Opm::ParserKeywords::CPAION>() },
            std::pair {"CPADIEL"sv,  section.hasKeyword<Opm::ParserKeywords::CPADIEL>() },
            std::pair {"CPAHV"sv,    section.hasKeyword<Opm::ParserKeywords::CPAHV>() },
            std::pair {"CPAKIRK"sv,  section.hasKeyword<Opm::ParserKeywords::CPAKIRK>() },
        };

        bool any_comp_prop_kw = false;
        std::string msg = fmt::format(" {}, the following keywords related to compositional "
                                      "simulation in PROPS section will be ignored:\n",
                                      reason);

        for (const auto& [kwname, hasKw] : keywordCheckers) {
            if (hasKw && !(cnames_is_read && (kwname == "CNAMES"sv))) {
                any_comp_prop_kw = true;
                fmt::format_to(std::back_inserter(msg), " {}", kwname);
            }
        }

        if (any_comp_prop_kw) {
            Opm::OpmLog::warning(msg);
        }
    }

    // The aqueous-phase keywords of GASWAT have no effect in a compositional
    // run without that option.
    void warningForGasWatKeywords(const Opm::PROPSSection& section)
    {
        using namespace std::string_view_literals;

        const auto keywordCheckers = std::array {
            std::pair {"AQCOEF"sv,   section.hasKeyword<Opm::ParserKeywords::AQCOEF>() },
            std::pair {"BICAQ1"sv,   section.hasKeyword<Opm::ParserKeywords::BICAQ1>() },
            std::pair {"BICAQ2"sv,   section.hasKeyword<Opm::ParserKeywords::BICAQ2>() },
            std::pair {"BICAQ3"sv,   section.hasKeyword<Opm::ParserKeywords::BICAQ3>() },
            std::pair {"DENAQA"sv,   section.hasKeyword<Opm::ParserKeywords::DENAQA>() },
            std::pair {"VISCAQA"sv,  section.hasKeyword<Opm::ParserKeywords::VISCAQA>() },
            std::pair {"SALINITY"sv, section.hasKeyword<Opm::ParserKeywords::SALINITY>() },
            std::pair {"SALTMF"sv,   section.hasKeyword<Opm::ParserKeywords::SALTMF>() },
        };

        std::string ignored;
        for (const auto& [kwname, hasKw] : keywordCheckers) {
            if (hasKw) {
                fmt::format_to(std::back_inserter(ignored), " {}", kwname);
            }
        }

        if (!ignored.empty()) {
            Opm::OpmLog::warning(fmt::format(" GASWAT is not active, the following keywords "
                                             "of its aqueous phase in PROPS section will be "
                                             "ignored:\n{}", ignored));
        }
    }

    // BICAQ1, BICAQ2 and BICAQ3 as lower triangles with the defaulted entries
    // empty. An absent keyword gives an empty vector.
    std::array<std::vector<std::optional<double>>, 3>
    readAqueousInteractions(const Opm::PROPSSection& props_section,
                            const std::size_t bic_size)
    {
        using namespace Opm::ParserKeywords;
        const std::array keywords {
            getSinglePropsKeyword<BICAQ1>(props_section),
            getSinglePropsKeyword<BICAQ2>(props_section),
            getSinglePropsKeyword<BICAQ3>(props_section),
        };

        std::array<std::vector<std::optional<double>>, 3> result{};
        for (std::size_t n = 0; n < keywords.size(); ++n) {
            const auto* kw = keywords[n];
            if (kw == nullptr) {
                continue;
            }

            const auto& item = kw->getRecord(0).getItem(0);
            if (item.data_size() > bic_size) {
                throw Opm::OpmInputError {
                    fmt::format("in keyword {}, {} values are specified, "
                                "but at most {} values are expected",
                                kw->name(), item.data_size(), bic_size),
                    kw->location()
                };
            }

            auto& values = result[n];
            values.resize(bic_size);
            for (std::size_t i = 0; i < item.data_size(); ++i) {
                if (!item.defaultApplied(i)) {
                    values[i] = item.getSIDouble(i);
                }
            }
        }

        return result;
    }

    // Throw an input error if the PROPS section has a keyword that is not
    // supported with the compositional GASWAT option.
    template <typename Keyword>
    void rejectWithGasWat(const Opm::PROPSSection& props_section)
    {
        if (const auto* kw = getSinglePropsKeyword<Keyword>(props_section); kw != nullptr) {
            throw Opm::OpmInputError {
                fmt::format("{} is not supported with the compositional GASWAT option",
                            kw->name()),
                kw->location()
            };
        }
    }

    Opm::CompositionalConfig::GasWatProps
    readGasWatProps(const Opm::PROPSSection& props_section,
                    const std::vector<std::string>& comp_names)
    {
        Opm::CompositionalConfig::GasWatProps props;

        // index of the CNAME component
        const auto index_of = [&comp_names](std::string_view name) {
            const auto pos = std::ranges::find(comp_names, name);
            return (pos == comp_names.end())
                ? -1 : static_cast<int>(std::distance(comp_names.begin(), pos));
        };

        // H2O (required!), N2, CO2, and H2S are special components in GASWAT with default
        // properties
        props.water_component = index_of("H2O");
        if (props.water_component < 0) {
            throw Opm::OpmInputError {
                "GASWAT requires a component named H2O in CNAMES",
                props_section.get<Opm::ParserKeywords::CNAMES>().back().location()
            };
        }
        props.nitrogen_component = index_of("N2");
        props.carbon_dioxide_component = index_of("CO2");
        props.hydrogen_sulfide_component = index_of("H2S");

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::SALINITY>(props_section);
            kw != nullptr)
        {
            // Molality is quoted in the same units in every unit system.
            props.salinity = kw->getRecord(0)
                .getItem<Opm::ParserKeywords::SALINITY::MOLALITY>().get<double>(0);
            if (props.salinity < 0.0) {
                throw Opm::OpmInputError {
                    fmt::format("SALINITY must not be negative, but {} is given",
                                props.salinity),
                    kw->location()
                };
            }
        }
        else if (const auto* saltmf = getSinglePropsKeyword<Opm::ParserKeywords::SALTMF>(props_section);
                 saltmf != nullptr)
        {
            // Mole fraction of NaCl in the brine, converted to molality
            const double mole_fraction = saltmf->getRecord(0)
                .getItem<Opm::ParserKeywords::SALTMF::MOLE_FRACTION>().get<double>(0);
            if (mole_fraction < 0.0 || mole_fraction >= 1.0) {
                throw Opm::OpmInputError {
                    fmt::format("SALTMF must be at least 0 and less than 1, but {} is given",
                                mole_fraction),
                    saltmf->location()
                };
            }

            // Mole fraction -> molality (NaCl, Na+ and Cl- have same molality)
            Opm::SaltArray<double, Opm::SaltMoleFraction> ions;
            ions[Opm::SaltIndex::NA] = mole_fraction / (1.0 + mole_fraction);
            ions[Opm::SaltIndex::CL] = ions[Opm::SaltIndex::NA];
            props.salinity = ions.convert_to<Opm::SaltMolality>()[Opm::SaltIndex::NA];
        }

        if (const auto* kw = getSinglePropsKeyword<Opm::ParserKeywords::AQCOEF>(props_section);
            kw != nullptr)
        {
            // A1 and A3 have fixed defaults in the keyword definition. The
            // default of A2 depends on the salinity and is left empty.
            using KW = Opm::ParserKeywords::AQCOEF;
            const auto& record = kw->getRecord(0);
            const auto& a2 = record.getItem<KW::A2>();
            props.alpha_coefficients = {
                record.getItem<KW::A1>().getSIDouble(0),
                a2.defaultApplied(0) ? std::nullopt : std::optional<double>{a2.getSIDouble(0)},
                record.getItem<KW::A3>().getSIDouble(0),
            };
        }

        const std::size_t num_comps = comp_names.size();
        const std::size_t bic_size = num_comps * (num_comps - 1) / 2;
        props.aqueous_interaction = readAqueousInteractions(props_section, bic_size);

        // The Ezrokhi aqueous-phase properties are rejected for now
        rejectWithGasWat<Opm::ParserKeywords::CPA>(props_section);
        rejectWithGasWat<Opm::ParserKeywords::DENAQA>(props_section);
        rejectWithGasWat<Opm::ParserKeywords::VISCAQA>(props_section);

        return props;
    }

    // GASWAT uses the Soreide-Whitson variant of Peng-Robinson, which neither
    // the other equations of state nor the PRCORR variant combine with.  Every
    // region gets the variant.  The regions whose equation of state from EOS or
    // EOSS is not Peng-Robinson are returned for a warning, or an empty string
    // if there are none.
    std::string setGasWatEos(std::vector<Opm::CompositionalConfig::EOSProps>& regions,
                             const std::string_view description)
    {
        using EOSType = Opm::CompositionalConfig::EOSType;

        std::string overridden;
        for (std::size_t r = 0; r < regions.size(); ++r) {
            auto& type = regions[r].eos_type;
            if (type != EOSType::PR) {
                if (!overridden.empty()) {
                    overridden += ", ";
                }
                fmt::format_to(std::back_inserter(overridden), "{} ({})", r + 1,
                               Opm::CompositionalConfig::eosTypeToString(type));
            }
            type = EOSType::PRSW;
        }

        return overridden.empty()
            ? overridden
            : fmt::format("{} EOS region(s) {}", description, overridden);
    }
}

namespace Opm {

CompositionalConfig::CompositionalConfig(const Deck& deck, const Runspec& runspec) {
    if (!DeckSection::hasPROPS(deck)) return;

    const PROPSSection props_section {deck};

    // CO2STORE and H2STORE are black-oil options.  They never carry a
    // compositional description, not even when COMPS is present, so leave the
    // configuration empty rather than reading the compositional keywords.
    // Runspec::compositional() excludes both for the same reason.
    if (runspec.co2Storage() || runspec.h2Storage()) {
        warningForExistingCompKeywords(props_section,
                                       runspec.co2Storage() ? "CO2STORE is active"
                                                            : "H2STORE is active",
                                       /* cnames_is_read = */ runspec.co2Storage());
        return;
    }

    const bool comp_mode_runspec = runspec.compositionalMode(); // TODO: the way to use comp_mode_runspec should be refactored
    if (!comp_mode_runspec) {
        warningForExistingCompKeywords(props_section, "COMPS is not specified");
        return; // not processing compositional props keywords
    }

    // we are under compositional mode now
    this->num_comps = runspec.numComps();

    if (props_section.hasKeyword<ParserKeywords::NCOMPS>()) {
        // NCOMPS might be present within multiple included files
        // We check all the input NCOMPS until testing proves that we can not have multiple of them
        const auto& keywords = props_section.get<ParserKeywords::NCOMPS>();
        for (const auto& kw : keywords) {
            const auto& item = kw.getRecord(0).getItem<ParserKeywords::NCOMPS::NUM_COMPS>();
            const auto ncomps = item.get<int>(0);
            if (std::size_t(ncomps) != this->num_comps) {
                const std::string msg = fmt::format("NCOMPS is specified with {}, which is different from the number specified in COMPS {}",
                                                    ncomps, this->num_comps);
                throw OpmInputError(msg, kw.location());
            }
        }
    }

    if ( !props_section.hasKeyword<ParserKeywords::CNAMES>() ) {
        throw std::logic_error("CNAMES is not specified for compositional simulation");
    } else {
        comp_names.resize(num_comps);
        const auto& keywords = props_section.get<ParserKeywords::CNAMES>();
        if (keywords.size() > 1) {
            throw OpmInputError("there are multiple CNAMES keyword specification", keywords.begin()->location());
        }
        const auto& kw = keywords.back();
        const auto& item = kw.getRecord(0).getItem<ParserKeywords::CNAMES::data>();
        const auto names_size = item.getData<std::string>().size();
        if (names_size != num_comps) {
            const auto msg = fmt::format("in keyword CNAMES, {} values are specified, which is different from the number of components {}",
                                         names_size, num_comps);
            throw OpmInputError(msg, kw.location());
        }
        for (std::size_t c = 0; c < num_comps; ++c) {
            comp_names[c] = item.getTrimmedString(c);
        }
    }


    if (props_section.hasKeyword<ParserKeywords::STCOND>()) {
        const auto& keywords = props_section.get<ParserKeywords::STCOND>();
        if (keywords.size() > 1) {
            throw OpmInputError("there are multiple STCOND keyword specification", keywords.begin()->location());
        }
        const auto& kw = keywords.back();
        const auto& temp_item = kw.getRecord(0).getItem<ParserKeywords::STCOND::TEMPERATURE>();
        this->standard_temperature = temp_item.getSIDouble(0);
        const auto& pres_item = kw.getRecord(0).getItem<ParserKeywords::STCOND::PRESSURE>();
        this->standard_pressure = pres_item.getSIDouble(0);
    }

    const Tabdims tabdims{deck};
    const std::size_t num_eos_res = tabdims.getNumEosRes();
    const std::size_t num_eos_sur = tabdims.getNumEosSur();

    // The EOS type of each region defaults to PR.
    this->reservoir_props.resize(num_eos_res);
    this->surface_props.resize(num_eos_sur);

    // EOS may live in RUNSPEC or PROPS; parse it here.
    {
        const RUNSPECSection runspec_section{deck};
        if (const auto* kw = resolveEosKeyword<ParserKeywords::EOS>(
                props_section, runspec_section);
            kw != nullptr)
        {
            parseEosRecords<ParserKeywords::EOS>(
                *kw, this->reservoir_props,
                "reservoir-condition equation of state");
        }
    }

    // EOSS may be in RUNSPEC or PROPS.
    // If absent, surface EOS follows reservoir EOS per region (clipped by last reservoir region).
    {
        const RUNSPECSection runspec_section{deck};
        if (const auto* kw = resolveEosKeyword<ParserKeywords::EOSS>(
                props_section, runspec_section);
            kw != nullptr)
        {
            parseEosRecords<ParserKeywords::EOSS>(
                *kw, this->surface_props,
                "surface-condition equation of state");
        }
        else {
            // No EOSS: inherit surface EOS from reservoir EOS.
            for (std::size_t i = 0; i < num_eos_sur; ++i) {
                this->surface_props[i].eos_type =
                    this->reservoir_props[std::min(i, num_eos_res - 1)].eos_type;
            }
        }
    }

    // PRCORR promotes PR -> PRCORR in reservoir and surface EOS regions.
    if (props_section.hasKeyword<ParserKeywords::PRCORR>()) {
        const auto& keywords = props_section.get<ParserKeywords::PRCORR>();
        if (keywords.size() > 1) {
            throw OpmInputError("there are multiple PRCORR keyword specifications",
                                keywords.begin()->location());
        }

        auto promote = [](std::vector<EOSProps>& regions) {
            std::string unaffected;
            for (std::size_t i = 0; i < regions.size(); ++i) {
                auto& type = regions[i].eos_type;
                if (type == EOSType::PR) {
                    type = EOSType::PRCORR;
                } else if (type != EOSType::PRCORR) {
                    if (!unaffected.empty()) {
                        unaffected += ", ";
                    }
                    fmt::format_to(std::back_inserter(unaffected),
                                   "{} ({})", i + 1, eosTypeToString(type));
                }
            }
            return unaffected;
        };

        const std::string unaffected_res = promote(this->reservoir_props);
        const std::string unaffected_surf = promote(this->surface_props);

        const auto& location = keywords.back().location();
        if (!unaffected_res.empty()) {
            const auto msg = fmt::format(
                "PRCORR is ignored for reservoir EOS region(s) {} because their EOS is not PR.",
                unaffected_res);
            OpmLog::info(Opm::Log::fileMessage(location, msg));
        }
        if (!unaffected_surf.empty()) {
            const auto msg = fmt::format(
                "PRCORR is ignored for surface EOS region(s) {} because their EOS is not PR.",
                unaffected_surf);
            OpmLog::info(Opm::Log::fileMessage(location, msg));
        }
    }

    // GASWAT replaces Peng-Robinson by its Soreide-Whitson variant (PRSW), in both
    // the reservoir and the surface regions.
    if (runspec.gasWat()) {
        const auto reservoir = setGasWatEos(this->reservoir_props, "reservoir");
        const auto surface = setGasWatEos(this->surface_props, "surface");
        if (!reservoir.empty() || !surface.empty()) {
            const auto separator = (!reservoir.empty() && !surface.empty()) ? " and " : "";
            OpmLog::warning(fmt::format("GASWAT uses the Soreide-Whitson variant of the "
                                        "Peng-Robinson equation of state. It replaces the "
                                        "equation of state of {}{}{}.",
                                        reservoir, separator, surface));
        }
    }

    processKeyword<ParserKeywords::MW>(props_section, this->reservoir_props,
                                       &EOSProps::molecular_weights, this->num_comps);
    processKeyword<ParserKeywords::ACF>(props_section, this->reservoir_props,
                                        &EOSProps::acentric_factors, this->num_comps);
    processKeyword<ParserKeywords::PCRIT>(props_section, this->reservoir_props,
                                          &EOSProps::critical_pressure, this->num_comps);
    processKeyword<ParserKeywords::TCRIT>(props_section, this->reservoir_props,
                                          &EOSProps::critical_temperature, this->num_comps);
    processKeyword<ParserKeywords::TBOIL>(props_section, this->reservoir_props,
                                          &EOSProps::boiling_temperature, this->num_comps);
    processKeyword<ParserKeywords::VCRIT>(props_section, this->reservoir_props,
                                          &EOSProps::critical_volume, this->num_comps);
    processKeyword<ParserKeywords::SSHIFT>(props_section, this->reservoir_props,
                                           &EOSProps::volume_shifts, this->num_comps, 0.);
    processKeyword<ParserKeywords::ZCRIT>(props_section, this->reservoir_props,
                                          &EOSProps::critical_z_factor, this->num_comps);
    processKeyword<ParserKeywords::PARACHOR>(props_section, this->reservoir_props,
                                             &EOSProps::parachors, this->num_comps);
    processKeyword<ParserKeywords::SPECHA>(props_section, this->reservoir_props,
                                           &EOSProps::specific_heat_oil_a, this->num_comps);
    processKeyword<ParserKeywords::SPECHB>(props_section, this->reservoir_props,
                                           &EOSProps::specific_heat_oil_b, this->num_comps);
    processKeyword<ParserKeywords::SPECHG>(props_section, this->reservoir_props,
                                           &EOSProps::specific_heat_gas_a, this->num_comps);
    processKeyword<ParserKeywords::SPECHH>(props_section, this->reservoir_props,
                                           &EOSProps::specific_heat_gas_b, this->num_comps);
    processKeyword<ParserKeywords::HEATVAP>(props_section, this->reservoir_props,
                                            &EOSProps::heat_of_vaporization, this->num_comps);
    processKeyword<ParserKeywords::HEATVAPE>(props_section, this->reservoir_props,
                                             &EOSProps::heat_of_vaporization_exponent,
                                             this->num_comps,
                                             ParserKeywords::HEATVAPE::DATA::defaultValue);
    processKeyword<ParserKeywords::HEATVAPS>(props_section, this->reservoir_props,
                                             &EOSProps::heat_of_vaporization_standard,
                                             this->num_comps);
    warningForSpecificHeatKeywords(props_section,
                                   deck.hasKeyword<ParserKeywords::THERMAL>(),
                                   deck.hasKeyword<ParserKeywords::ENTHALPY>());

    const std::size_t bic_size = this->num_comps * (this->num_comps - 1) / 2;
    processKeyword<ParserKeywords::BIC>(props_section, this->reservoir_props,
                                        &EOSProps::binary_interaction_coefficient,
                                        bic_size, 0.);

    // The fluid system takes the critical volumes from ZCRIT when it is given.
    if (props_section.hasKeyword<ParserKeywords::VCRIT>()
        && props_section.hasKeyword<ParserKeywords::ZCRIT>()) {
        const auto& location = props_section.get<ParserKeywords::VCRIT>().back().location();
        OpmLog::info(Log::fileMessage(location,
                                      "VCRIT is not used, as the critical "
                                      "volumes follow from ZCRIT."));
    }

    // Surface keywords are sized by NMEOSS and handled independently per keyword.
    processSurfaceKeyword<ParserKeywords::MWS>(props_section, this->surface_props,
                                               this->reservoir_props,
                                               &EOSProps::molecular_weights, this->num_comps);
    processSurfaceKeyword<ParserKeywords::ACFS>(props_section, this->surface_props,
                                                this->reservoir_props,
                                                &EOSProps::acentric_factors, this->num_comps);
    processSurfaceKeyword<ParserKeywords::PCRITS>(props_section, this->surface_props,
                                                  this->reservoir_props,
                                                  &EOSProps::critical_pressure, this->num_comps);
    processSurfaceKeyword<ParserKeywords::TCRITS>(props_section, this->surface_props,
                                                  this->reservoir_props,
                                                  &EOSProps::critical_temperature, this->num_comps);
    processSurfaceKeyword<ParserKeywords::TBOILS>(props_section, this->surface_props,
                                                  this->reservoir_props,
                                                  &EOSProps::boiling_temperature, this->num_comps);
    processSurfaceKeyword<ParserKeywords::VCRITS>(props_section, this->surface_props,
                                                  this->reservoir_props,
                                                  &EOSProps::critical_volume, this->num_comps);
    processSurfaceKeyword<ParserKeywords::ZCRITS>(props_section, this->surface_props,
                                                  this->reservoir_props,
                                                  &EOSProps::critical_z_factor, this->num_comps);
    processSurfaceKeyword<ParserKeywords::SSHIFTS>(props_section, this->surface_props,
                                                   this->reservoir_props,
                                                   &EOSProps::volume_shifts, this->num_comps, 0.);
    processSurfaceKeyword<ParserKeywords::BICS>(props_section, this->surface_props,
                                                this->reservoir_props,
                                                &EOSProps::binary_interaction_coefficient, bic_size, 0.);

    // OMEGAA/OMEGAB hold EOS-constant multipliers whose defaults depend on the
    // EOS type of each region; only positive deck values override those defaults.
    std::vector<double> omega_a_defaults, omega_b_defaults;
    buildOmegaDefaults(this->reservoir_props, omega_a_defaults, omega_b_defaults);
    processOmegaKeyword<ParserKeywords::OMEGAA>(props_section, this->reservoir_props,
                                                &EOSProps::omega_a, omega_a_defaults,
                                                this->num_comps);
    processOmegaKeyword<ParserKeywords::OMEGAB>(props_section, this->reservoir_props,
                                                &EOSProps::omega_b, omega_b_defaults,
                                                this->num_comps);

    std::vector<double> omega_a_defaults_surf, omega_b_defaults_surf;
    buildOmegaDefaults(this->surface_props, omega_a_defaults_surf, omega_b_defaults_surf);
    processOmegaSurfaceKeyword<ParserKeywords::OMEGAAS>(props_section, this->surface_props,
                                                        this->reservoir_props, &EOSProps::omega_a,
                                                        omega_a_defaults_surf, this->num_comps);
    processOmegaSurfaceKeyword<ParserKeywords::OMEGABS>(props_section, this->surface_props,
                                                        this->reservoir_props, &EOSProps::omega_b,
                                                        omega_b_defaults_surf, this->num_comps);

    // LBCCOEF holds a single set of dimensionless coefficients for the
    // Lorentz-Bray-Clark viscosity correlation; defaulted items keep the
    // standard values.
    if (const auto* kw = getSinglePropsKeyword<ParserKeywords::LBCCOEF>(props_section);
        kw != nullptr)
    {
        using KW = ParserKeywords::LBCCOEF;
        const auto& record = kw->getRecord(0);
        this->lbc_coefficients = {
            record.getItem<KW::COEF1>().getSIDouble(0),
            record.getItem<KW::COEF2>().getSIDouble(0),
            record.getItem<KW::COEF3>().getSIDouble(0),
            record.getItem<KW::COEF4>().getSIDouble(0),
            record.getItem<KW::COEF5>().getSIDouble(0),
        };
    }

    // FACTLI scales the Li correlation for the critical temperature of a
    // mixture, one value per equilibration region.  Regions the keyword does
    // not reach keep the neutral multiplier of one.
    {
        using KW = ParserKeywords::FACTLI;

        const auto num_equil_regions = runspec.eqldims().getNumEquilRegions();
        this->li_correlation_factors.assign(num_equil_regions, KW::DATA::defaultValue);

        if (const auto* kw = getSinglePropsKeyword<KW>(props_section); kw != nullptr) {
            const auto& data = kw->getRecord(0).getItem<KW::DATA>().getSIDoubleData();

            if (data.size() > num_equil_regions) {
                throw OpmInputError {
                    fmt::format("in keyword FACTLI, {} values are specified, "
                                "but at most {} values are expected",
                                data.size(), num_equil_regions),
                    kw->location()
                };
            }

            std::ranges::copy(data, this->li_correlation_factors.begin());
        }
    }

    if (runspec.gasWat()) {
        this->gaswat_props = readGasWatProps(props_section, this->comp_names);
    }
    else {
        warningForGasWatKeywords(props_section);
    }

    // Molecular diffusion: one coefficient per component in each of the oil
    // and gas phases.  DIFFUSE in RUNSPEC switches diffusion on.
    this->diffusion_coefficients_oil.assign(this->num_comps,
                                            ParserKeywords::DIFFCOIL::DATA::defaultValue);
    this->diffusion_coefficients_gas.assign(this->num_comps,
                                            ParserKeywords::DIFFCGAS::DATA::defaultValue);
    const bool has_coefficients = props_section.hasKeyword<ParserKeywords::DIFFCOIL>()
                               || props_section.hasKeyword<ParserKeywords::DIFFCGAS>();

    if (deck.hasKeyword<ParserKeywords::DIFFUSE>()) {
        if (!has_coefficients) {
            OpmLog::warning(Log::fileMessage(deck.get<ParserKeywords::DIFFUSE>().back().location(),
                "DIFFUSE is specified without DIFFCOIL or DIFFCGAS, so all "
                "diffusion coefficients are zero."));
        } else {
            this->diffusion_coefficients_oil =
                readDiffusionCoefficients<ParserKeywords::DIFFCOIL>(props_section, this->num_comps);
            this->diffusion_coefficients_gas =
                readDiffusionCoefficients<ParserKeywords::DIFFCGAS>(props_section, this->num_comps);
        }
    }
    else if (has_coefficients) {
        OpmLog::warning("DIFFCOIL and DIFFCGAS are ignored, as DIFFUSE is not "
                        "specified in RUNSPEC.");
    }

    if (const auto* kw = getSinglePropsKeyword<ParserKeywords::CPA>(props_section); kw != nullptr) {
        this->cpa_props = parseCpa(props_section, *kw, this->comp_names, this->reservoir_props);
    }
    else {
        for (const std::string name :
             {"CPACOMP", "CPACROSS", "CPABIC", "CPAHV", "CPAION", "CPADIEL", "CPAKIRK"}) {
            if (props_section.hasKeyword(name)) {
                throw OpmInputError {
                    fmt::format("{} needs the CPA keyword", name),
                    props_section[name].back().location()
                };
            }
        }
    }
}

bool CompositionalConfig::EOSProps::operator==(const EOSProps& other) const {
    return this->eos_type == other.eos_type &&
           this->molecular_weights == other.molecular_weights &&
           this->acentric_factors == other.acentric_factors &&
           this->critical_pressure == other.critical_pressure &&
           this->critical_temperature == other.critical_temperature &&
           this->boiling_temperature == other.boiling_temperature &&
           this->critical_volume == other.critical_volume &&
           this->volume_shifts == other.volume_shifts &&
           this->critical_z_factor == other.critical_z_factor &&
           this->binary_interaction_coefficient == other.binary_interaction_coefficient &&
           this->omega_a == other.omega_a &&
           this->omega_b == other.omega_b &&
           this->parachors == other.parachors &&
           this->specific_heat_oil_a == other.specific_heat_oil_a &&
           this->specific_heat_oil_b == other.specific_heat_oil_b &&
           this->specific_heat_gas_a == other.specific_heat_gas_a &&
           this->specific_heat_gas_b == other.specific_heat_gas_b &&
           this->heat_of_vaporization == other.heat_of_vaporization &&
           this->heat_of_vaporization_exponent == other.heat_of_vaporization_exponent &&
           this->heat_of_vaporization_standard == other.heat_of_vaporization_standard;
}

bool CompositionalConfig::operator==(const CompositionalConfig& other) const {
    return this->num_comps == other.num_comps &&
           this->standard_temperature == other.standard_temperature &&
           this->standard_pressure == other.standard_pressure &&
           this->comp_names == other.comp_names &&
           this->reservoir_props == other.reservoir_props &&
           this->surface_props == other.surface_props &&
           this->lbc_coefficients == other.lbc_coefficients &&
           this->li_correlation_factors == other.li_correlation_factors &&
           this->gaswat_props == other.gaswat_props &&
           this->diffusion_coefficients_oil == other.diffusion_coefficients_oil &&
           this->diffusion_coefficients_gas == other.diffusion_coefficients_gas &&
           this->cpa_props == other.cpa_props;
}


CompositionalConfig CompositionalConfig::serializationTestObject() {
    CompositionalConfig result;

    result.num_comps = 3;
    result.standard_temperature = 5.;
    result.standard_pressure = 1e5;
    result.comp_names = {"C1", "C10"};
    result.lbc_coefficients = {1.234, -17.29, 3.1415, -2.718, 16.18};
    result.li_correlation_factors = {0.8, 1.0, 1.3};
    result.diffusion_coefficients_oil = {1.0e-9, 2.0e-9, 3.0e-9};
    result.diffusion_coefficients_gas = {1.0e-7, 2.0e-7, 3.0e-7};

    const std::size_t bic_size = result.num_comps * (result.num_comps - 1) / 2;

    EOSProps res_props;
    res_props.eos_type = EOSType::SRK;
    res_props.molecular_weights = std::vector<double>(result.num_comps, 16.);
    res_props.acentric_factors = std::vector<double>(result.num_comps, 1.);
    res_props.critical_pressure = std::vector<double>(result.num_comps, 2.);
    res_props.critical_temperature = std::vector<double>(result.num_comps, 3.);
    res_props.boiling_temperature = std::vector<double>(result.num_comps, 3.5);
    res_props.critical_volume = std::vector<double>(result.num_comps, 5.);
    res_props.volume_shifts = std::vector<double>(result.num_comps, 0.1);
    res_props.critical_z_factor = std::vector<double>(result.num_comps, 0.29);
    res_props.binary_interaction_coefficient = std::vector<double>(bic_size, 6.);
    res_props.omega_a = std::vector<double>(result.num_comps, 0.457235529);
    res_props.omega_b = std::vector<double>(result.num_comps, 0.077796074);
    res_props.parachors = std::vector<double>(result.num_comps, 77.);
    res_props.specific_heat_oil_a = std::vector<double>(result.num_comps, 2.0e3);
    res_props.specific_heat_oil_b = std::vector<double>(result.num_comps, 1.0);
    res_props.specific_heat_gas_a = std::vector<double>(result.num_comps, 1.5e3);
    res_props.specific_heat_gas_b = std::vector<double>(result.num_comps, 0.5);
    res_props.heat_of_vaporization = std::vector<double>(result.num_comps, 4.e5);
    res_props.heat_of_vaporization_exponent = std::vector<double>(result.num_comps, 0.38);
    res_props.heat_of_vaporization_standard = std::vector<double>(result.num_comps, 4.5e5);
    result.reservoir_props.assign(2, res_props);

    EOSProps surf_props;
    surf_props.eos_type = EOSType::PR;
    surf_props.molecular_weights = std::vector<double>(result.num_comps, 17.);
    surf_props.acentric_factors = std::vector<double>(result.num_comps, 1.1);
    surf_props.critical_pressure = std::vector<double>(result.num_comps, 2.1);
    surf_props.critical_temperature = std::vector<double>(result.num_comps, 3.1);
    surf_props.boiling_temperature = std::vector<double>(result.num_comps, 3.6);
    surf_props.critical_volume = std::vector<double>(result.num_comps, 5.1);
    surf_props.volume_shifts = std::vector<double>(result.num_comps, 0.11);
    surf_props.critical_z_factor = std::vector<double>(result.num_comps, 0.3);
    surf_props.binary_interaction_coefficient = std::vector<double>(bic_size, 6.1);
    surf_props.omega_a = std::vector<double>(result.num_comps, 0.4274802);
    surf_props.omega_b = std::vector<double>(result.num_comps, 0.08664035);
    result.surface_props.assign(3, surf_props);

    GasWatProps gaswat;
    gaswat.water_component = 2;
    gaswat.carbon_dioxide_component = 1;
    gaswat.salinity = 1.5;
    gaswat.alpha_coefficients = {0.45, std::nullopt, 0.0034};
    gaswat.aqueous_interaction[0] = {std::nullopt, 0.1, -0.2};
    result.gaswat_props = gaswat;

    CPAProps cpa;
    cpa.site_fractions = CPAProps::SiteFractions::Explicit;
    CPAProps::Component water;
    water.positive_sites = 2;
    water.negative_sites = 2;
    water.energy = 2007.0;
    water.volume = 0.067;
    water.a0 = 0.145;
    water.b = 1.45e-5;
    water.c1 = 0.599;
    cpa.components.push_back(water);
    CPAProps::Component co2;
    co2.index = 1;
    co2.negative_sites = 1;
    cpa.components.push_back(co2);
    cpa.cross.push_back({.rule = CPAProps::CrossRule::Solvation,
                         .pair = {.first = 1, .second = 0, .coefficients = {-0.4683, 0.592}}});
    cpa.interaction_coefficients.push_back({.first = 1, .second = 0,
                                            .coefficients = {-0.78, 1.29, -0.41}});
    cpa.ions.push_back({.index = 2, .charge = 1, .diameter = 3.09e-10, .born_radius = 2.395e-10});
    cpa.dielectrics.push_back({.index = 0, .polarizability_volume = 1.4497e-30,
                               .dipole_moment = 6.1876e-30, .g_factor = {3.185, -0.92}});
    cpa.huron_vidal.push_back({.first = 0, .second = 2, .coefficients = {91.46, 1.2}});
    cpa.bonded_g_factors.push_back({.index = 0, .neighbours = 4.0, .gamma = 1.1, .theta = 1.65});
    result.cpa_props = cpa;

    return result;
}

CompositionalConfig::EOSType CompositionalConfig::eosTypeFromString(const std::string& str) {
    if (str == "PR") return EOSType::PR;
    if (str == "PRCORR") return EOSType::PRCORR;
    if (str == "RK") return EOSType::RK;
    if (str == "SRK") return EOSType::SRK;
    if (str == "ZJ") return EOSType::ZJ;
    throw std::invalid_argument("Unknown string for EOSType");
}

std::array<double, 5> CompositionalConfig::defaultLBCCoefficients() {
    using KW = ParserKeywords::LBCCOEF;
    return {KW::COEF1::defaultValue,
            KW::COEF2::defaultValue,
            KW::COEF3::defaultValue,
            KW::COEF4::defaultValue,
            KW::COEF5::defaultValue};
}

std::string CompositionalConfig::eosTypeToString(Opm::CompositionalConfig::EOSType eos) {
    switch (eos) {
        case EOSType::PR: return "PR";
        case EOSType::PRCORR: return "PRCORR";
        case EOSType::RK: return "RK";
        case EOSType::SRK: return "SRK";
        case EOSType::ZJ: return "ZJ";
        case EOSType::PRSW: return "PRSW";
        default: throw std::invalid_argument("Unknown EOSType");
    }
}

double CompositionalConfig::standardTemperature() const {
    return this->standard_temperature;
}

double CompositionalConfig::standardPressure() const {
    return this->standard_pressure;
}

const std::vector<std::string>& CompositionalConfig::compName() const {
    return this->comp_names;
}

const CompositionalConfig::EOSProps& CompositionalConfig::eosProps(std::size_t eos_region) const {
    return this->reservoir_props[eos_region];
}

const CompositionalConfig::EOSProps&
CompositionalConfig::eosPropsSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region];
}

CompositionalConfig::EOSType CompositionalConfig::eosType(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].eos_type;
}

const std::vector<double>& CompositionalConfig::molecularWeights(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].molecular_weights;
}

const std::vector<double>& CompositionalConfig::acentricFactors(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].acentric_factors;
}

const std::vector<double>& CompositionalConfig::criticalPressure(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].critical_pressure;
}

const std::vector<double>& CompositionalConfig::criticalTemperature(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].critical_temperature;
}

const std::vector<double>& CompositionalConfig::boilingTemperature(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].boiling_temperature;
}

const std::vector<double>& CompositionalConfig::criticalVolume(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].critical_volume;
}

const std::vector<double>& CompositionalConfig::volumeShifts(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].volume_shifts;
}

const std::vector<double>& CompositionalConfig::criticalZFactor(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].critical_z_factor;
}

const std::vector<double>& CompositionalConfig::binaryInteractionCoefficient(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].binary_interaction_coefficient;
}

const std::vector<double>& CompositionalConfig::omegaA(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].omega_a;
}

const std::vector<double>& CompositionalConfig::omegaB(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].omega_b;
}

const std::vector<double>& CompositionalConfig::parachors(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].parachors;
}

const std::vector<double>& CompositionalConfig::specificHeatOilA(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].specific_heat_oil_a;
}

const std::vector<double>& CompositionalConfig::specificHeatOilB(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].specific_heat_oil_b;
}

const std::vector<double>& CompositionalConfig::specificHeatGasA(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].specific_heat_gas_a;
}

const std::vector<double>& CompositionalConfig::specificHeatGasB(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].specific_heat_gas_b;
}

const std::vector<double>& CompositionalConfig::heatOfVaporization(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].heat_of_vaporization;
}

const std::vector<double>&
CompositionalConfig::heatOfVaporizationExponent(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].heat_of_vaporization_exponent;
}

const std::vector<double>&
CompositionalConfig::heatOfVaporizationStandard(std::size_t eos_region) const {
    return this->reservoir_props[eos_region].heat_of_vaporization_standard;
}

const std::array<double, 5>& CompositionalConfig::lbcCoefficients() const {
    return this->lbc_coefficients;
}

const std::vector<double>& CompositionalConfig::liCorrelationFactors() const {
    return this->li_correlation_factors;
}

double CompositionalConfig::liCorrelationFactor(std::size_t equil_region) const {
    return this->li_correlation_factors[equil_region];
}

const std::vector<double>& CompositionalConfig::diffusionCoefficientsOil() const {
    return this->diffusion_coefficients_oil;
}

const std::vector<double>& CompositionalConfig::diffusionCoefficientsGas() const {
    return this->diffusion_coefficients_gas;
}

CompositionalConfig::EOSType CompositionalConfig::eosTypeSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].eos_type;
}

const std::vector<double>& CompositionalConfig::molecularWeightsSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].molecular_weights;
}

const std::vector<double>& CompositionalConfig::acentricFactorsSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].acentric_factors;
}

const std::vector<double>& CompositionalConfig::criticalPressureSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].critical_pressure;
}

const std::vector<double>& CompositionalConfig::criticalTemperatureSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].critical_temperature;
}

const std::vector<double>& CompositionalConfig::boilingTemperatureSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].boiling_temperature;
}

const std::vector<double>& CompositionalConfig::criticalVolumeSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].critical_volume;
}

const std::vector<double>& CompositionalConfig::criticalZFactorSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].critical_z_factor;
}

const std::vector<double>& CompositionalConfig::volumeShiftsSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].volume_shifts;
}

const std::vector<double>& CompositionalConfig::binaryInteractionCoefficientSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].binary_interaction_coefficient;
}

const std::vector<double>& CompositionalConfig::omegaASurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].omega_a;
}

const std::vector<double>& CompositionalConfig::omegaBSurf(std::size_t eos_region) const {
    return this->surface_props[eos_region].omega_b;
}

const std::optional<CompositionalConfig::CPAProps>& CompositionalConfig::cpaProps() const {
    return this->cpa_props;
}

std::size_t CompositionalConfig::numComps() const {
    return this->num_comps;
}

const CompositionalConfig::GasWatProps& CompositionalConfig::gasWatProps() const {
    if (!this->gaswat_props.has_value()) {
        throw std::logic_error("The GASWAT properties are requested, but GASWAT is not active");
    }
    return *this->gaswat_props;
}

}
