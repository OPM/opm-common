/*
  Copyright 2016 Statoil ASA.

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

#include <opm/input/eclipse/EclipseState/SummaryConfig/SummaryConfig.hpp>

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>
#include <opm/common/utility/String.hpp>
#include <opm/common/utility/TimeService.hpp>
#include <opm/common/utility/shmatch.hpp>

#include <opm/input/eclipse/EclipseState/Aquifer/AquiferConfig.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FieldPropsManager.hpp>
#include <opm/input/eclipse/EclipseState/Grid/GridDims.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>

#include <opm/input/eclipse/Schedule/Action/ActionX.hpp>
#include <opm/input/eclipse/Schedule/Action/Actions.hpp>
#include <opm/input/eclipse/Schedule/Group/Group.hpp>
#include <opm/input/eclipse/Schedule/MSW/WellSegments.hpp>
#include <opm/input/eclipse/Schedule/Network/ExtNetwork.hpp>
#include <opm/input/eclipse/Schedule/RequisiteSummaryVector.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/ScheduleState.hpp>
#include <opm/input/eclipse/Schedule/UDQ/UDQConfig.hpp>
#include <opm/input/eclipse/Schedule/Well/Connection.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Well/WListManager.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>

#include <opm/input/eclipse/Parser/ErrorGuard.hpp>
#include <opm/input/eclipse/Parser/InputErrorAction.hpp>
#include <opm/input/eclipse/Parser/ParseContext.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckItem.hpp>
#include <opm/input/eclipse/Deck/DeckKeyword.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>
#include <opm/input/eclipse/Deck/DeckSection.hpp>

#include <opm/io/eclipse/EclUtil.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/ranges.h>

namespace Opm {

namespace {

    /// Tracks the set of connection cell global indices that have been
    /// registered for a particular (keyword, well) pair.
    ///
    /// Used to deduplicate connection-level summary vectors: when the same
    /// cell is encountered more than once while expanding a well-connection
    /// keyword (e.g., through both current and possible-future connections),
    /// only the first occurrence results in a new summary vector entry.
    class ConnectionSet
    {
    public:
        /// Record a connection cell global index.
        ///
        /// \param[in] connCell Global index of the reservoir cell that
        ///   hosts the connection.
        ///
        /// \return Result of the underlying \c unordered_set insertion: a
        ///   pair whose \c second element is \c true if \p connCell was not
        ///   previously known and was newly inserted, or \c false if it was
        ///   already present.  The \c first element is an iterator to the
        ///   element in the set.
        decltype(auto) insert(const std::size_t connCell)
        {
            return this->conns_.insert(connCell);
        }

    private:
        /// Set of connection cell global indices seen so far.
        std::unordered_set<std::size_t> conns_{};
    };

    /// Maps well names to their respective connection cell sets for a
    /// single connection-level summary keyword.
    ///
    /// One instance of this class is kept per distinct connection summary
    /// keyword name (e.g., "COPR").  It aggregates, for every well that
    /// appears under that keyword, the global cell indices of all
    /// connections that have already produced a summary vector entry.  This
    /// prevents the same (keyword, well, cell) triple from generating
    /// duplicate entries when connections are encountered via both the
    /// current scheduled connection list and the possible-future-connections
    /// set.
    class KnownWellConnections
    {
    public:
        /// Retrieve the connection set for a named well, creating it on
        /// first access.
        ///
        /// \param[in] wellName Name of the well whose connection set is
        ///   requested.
        ///
        /// \return Reference to the \c ConnectionSet that records which
        ///   cell global indices have already been registered for
        ///   \p wellName under the owning keyword.
        ConnectionSet& connections(const std::string& wellName)
        {
            const auto& [wellPos, inserted] =
                this->wellConns_.try_emplace(wellName);

            if (inserted) {
                wellPos->second = std::make_unique<ConnectionSet>();
            }

            return *wellPos->second;
        }

    private:
        /// Per-well connection cell sets, keyed by well name.
        std::unordered_map<std::string, std::unique_ptr<ConnectionSet>> wellConns_;
    };

    /// Callback type: given a grid identifier, returns the grid's dimensions.
    ///
    /// \param gridID  Empty string for the global grid; LGR name for a local grid.
    /// Returns a default-constructed GridDims (NX=NY=NZ=0) for unknown grids.
    using CellIndexMapper =
        std::function<GridDims(const std::string&)>;

    /// Build a CellIndexMapper that serves the global grid only.
    /// Any non-empty gridID (i.e., an LGR request) returns GridDims{} (NX=NY=NZ=0).
    CellIndexMapper makeGlobalCellIndexMapper(const GridDims& dims)
    {
        return [dims](const std::string& gridID) -> GridDims
        {
            if (gridID.empty()) {
                return dims;
            }
            return GridDims{};
        };
    }

    /// Basic information about run's region sets
    ///
    /// Simplifies creating region-level and inter-region summary vectors.
    class SummaryConfigContext
    {
    public:
        /// Constructor
        ///
        /// \param[in] declaredMaxRegID Run's declared maximum number of
        /// distinct regions in each region set.  Forms a "minimum maximum"
        /// number of distinct regions.  Derived from REGDIMS(1) and possiby
        /// other sources.
        explicit SummaryConfigContext(const std::size_t declaredMaxRegID)
            : declaredMaxRegID_ { static_cast<int>(declaredMaxRegID) }
        {}

        /// Internalise characteristics about a single region set
        ///
        /// \param[in] regset Region set name.  Could for instance be the
        /// built-in region set "FIPNUM" or a user defined region set like
        /// FIPABC.  If the \p regset has been entered before, this function
        /// does nothing.
        ///
        /// \param[in] regIDs Region IDs for region set \p regset.  One
        /// integer value for each active cell in the run.
        void analyseRegionSet(const std::string&      regset,
                              const std::vector<int>& regIDs)
        {
            if (regIDs.empty()) { return; }

            const auto& status = this->regSetIx_
                .try_emplace(regset, this->regSets_.size());

            if (! status.second) {
                // We've seen this region set before.  Nothing to do.
                return;
            }

            this->regSets_
                .emplace_back(this->declaredMaxRegID_)
                .summariseContents(regIDs);
        }

        /// Retrieve the well-connection tracker for a named connection
        /// summary keyword, creating it on first access.
        ///
        /// Each distinct connection-level keyword (e.g., "COPR") maintains
        /// its own \c KnownWellConnections instance so that deduplication of
        /// connection cell global indices is scoped to that keyword.
        ///
        /// \param[in] connVector Name of the connection summary keyword
        ///   (e.g., the result of \code DeckKeyword::name() \endcode).
        ///
        /// \return Reference to the \c KnownWellConnections object
        ///   associated with \p connVector.  A new, empty object is
        ///   inserted and returned if \p connVector has not been seen
        ///   before.
        KnownWellConnections& wellConnsForConnVector(const std::string& connVector)
        {
            return this->uniqueConnVectors_.try_emplace(connVector).first->second;
        }

        /// Retrieve maximum supported region ID in named region set.
        ///
        /// \param[in] regset Region set name.
        ///
        /// \return Maximum supported region ID in region set \p regset.
        /// Will be at least as large as the declaredMaxRegID parameter to
        /// the type's constructor.  Will be larger than this value if the
        /// actual maximum region ID of the region set was determined to be
        /// larger than that "minimum maximum" value.
        int maxID(const std::string& regset) const
        {
            const auto regPos = this->regSetIx_.find(regset);
            if (regPos == this->regSetIx_.end()) {
                return this->declaredMaxRegID_;
            }

            return this->regSets_[regPos->second].maxID;
        }

        /// Distinct region IDs in named region set
        ///
        /// \param[in] regset Named region set.  If this name has not
        /// previously been analysed in analyseRegionSet(), then function
        /// activeRegions() will throw an exception of type \code
        /// std::logic_error \endif.
        ///
        /// \return Distinct numeric region IDs in region set \p regset.
        /// Sorted ascendingly.
        const std::vector<int>& activeRegions(const std::string& regset) const
        {
            const auto regPos = this->regSetIx_.find(regset);
            if (regPos == this->regSetIx_.end()) {
                throw std::logic_error {
                    fmt::format("Region set {} is unknown", regset)
                };
            }

            return this->regSets_[regPos->second].activeIDs;
        }

    private:
        /// Basic characteristics of a single region set.
        struct RegSet
        {
            /// Constructor.
            ///
            /// \param [in] maxID_ Run's declared maximum region ID.
            explicit RegSet(const int maxID_)
                : maxID { maxID_ }
            {}

            /// Compute basic characteristics of region set.
            ///
            /// \param[in] regIDs Region IDs for region set \p regset.  One
            /// integer value for each active cell in the run.
            void summariseContents(const std::vector<int>& regIDs);

            /// Maximum region ID in region set.  No less than the run's
            /// declared maximum region ID.
            int maxID{};

            /// Distinct region IDs in region set.  Sorted ascendingly.
            std::vector<int> activeIDs{};
        };

        /// Run's declared maximum region ID.
        int declaredMaxRegID_{};

        /// Index map.
        ///
        /// Translates region set names to indices into the currently known
        /// region sets.
        std::unordered_map<std::string, std::vector<RegSet>::size_type> regSetIx_{};

        /// Currently known region sets.
        std::vector<RegSet> regSets_{};

        /// Currently known connection vectors and their associated
        /// well/connection IDs.
        std::unordered_map<std::string, KnownWellConnections> uniqueConnVectors_{};
    };

    void SummaryConfigContext::RegSet::summariseContents(const std::vector<int>& regIDs)
    {
        const auto maxPos = std::ranges::max_element(regIDs);

        this->maxID = std::max(this->maxID, *maxPos);

        auto active = std::vector<bool>(this->maxID + 1, false);

        std::ranges::for_each(regIDs,
                              [&active](const int regID)
                              { active[regID] = true; });

        this->activeIDs.clear();
        for (auto activeID = 0*active.size(); activeID < active.size(); ++activeID) {
            if (active[activeID]) {
                this->activeIDs.push_back(activeID);
            }
        }
    }

    // -----------------------------------------------------------------------

    std::vector<std::string> ALL_keywords()
    {
        return {
            "FAQR",  "FAQRG", "FAQT", "FAQTG", "FGIP", "FGIPG", "FGIPL",
            "FGIR",  "FGIT",  "FGOR", "FGPR",  "FGPT", "FOIP",  "FOIPG",
            "FOIPL", "FOIR",  "FOIT", "FOPR",  "FOPT", "FPR",   "FVIR",
            "FVIT",  "FVPR",  "FVPT", "FWCT",  "FWGR", "FWIP",  "FWIR",
            "FWIT",  "FWPR",  "FWPT",

            "GGIR",  "GGIT",  "GGOR", "GGPR",  "GGPT", "GOIR",  "GOIT",
            "GOPR",  "GOPT",  "GVIR", "GVIT",  "GVPR", "GVPT",  "GWCT",
            "GWGR",  "GWIR",  "GWIT", "GWPR",  "GWPT",

            "WBHP",  "WGIR",  "WGIT", "WGOR",  "WGPR", "WGPT",  "WOIR",
            "WOIT",  "WOPR",  "WOPT", "WPI",   "WTHP", "WVIR",  "WVIT",
            "WVPR",  "WVPT",  "WWCT", "WWGR",  "WWIR", "WWIT",  "WWPR",
            "WWPT",  "WGLIR",

            // ALL will not expand to these keywords yet
            // Analytical aquifer keywords
            "AAQR", "AAQRG", "AAQT", "AAQTG",
        };
    }

    std::vector<std::string> GMWSET_keywords()
    {
        return {
            "GMWPT", "GMWPR", "GMWPA", "GMWPU", "GMWPG", "GMWPO", "GMWPS",
            "GMWPV", "GMWPP", "GMWPL", "GMWIT", "GMWIN", "GMWIA", "GMWIU", "GMWIG",
            "GMWIS", "GMWIV", "GMWIP", "GMWDR", "GMWDT", "GMWWO", "GMWWT",
        };
    }

    std::vector<std::string> FMWSET_keywords()
    {
        return {
            "FMCTF", "FMWPT", "FMWPR", "FMWPA", "FMWPU", "FMWPF", "FMWPO", "FMWPS",
            "FMWPV", "FMWPP", "FMWPL", "FMWIT", "FMWIN", "FMWIA", "FMWIU", "FMWIF",
            "FMWIS", "FMWIV", "FMWIP", "FMWDR", "FMWDT", "FMWWO", "FMWWT",
        };
    }

    std::vector<std::string> PERFORMA_keywords()
    {
        return {
            "ELAPSED",
            "MLINEARS", "MSUMLINS", "MSUMNEWT",
            "NEWTON", "NLINEARS", "NLINSMIN", "NLINSMAX",
            "STEPTYPE",
            "TCPU", "TCPUTS", "TCPUDAY",
            "TELAPLIN",
            "TIMESTEP",
        };
    }

    std::vector<std::string> NMESSAGE_keywords()
    {
        return {
            "MSUMBUG", "MSUMCOMM", "MSUMERR", "MSUMMESS", "MSUMPROB", "MSUMWARN",
        };
    }

    std::vector<std::string> DATE_keywords()
    {
        return {
            "DAY", "MONTH", "YEAR",
        };
    }

    //! \brief The summary vectors a reduced, FLUX boundary driven run needs.
    //!
    //! \details A sector run cut out of a full field model still evaluates the
    //!   deck's UDQ expressions and ACTIONX conditions, but it no longer
    //!   computes the quantities they refer to: the wells and regions those
    //!   expressions name may lie outside the sector entirely. The values have
    //!   to be carried over from the parent run instead, which means the parent
    //!   has to have reported them. FLUXALL is how a deck says "report whatever
    //!   my own expressions will ask for", so that the question of which
    //!   vectors those are does not have to be answered by hand.
    //!
    //!   The list is therefore the deck's own requirements rather than a fixed
    //!   set, plus the well rates and cumulatives a reduced run needs to
    //!   account for the wells it does not contain.
    //!
    //!   User defined quantities are in the list too, whenever an ACTIONX
    //!   condition or another UDQ refers to one. A reduced run recomputes
    //!   those from their own definitions, so at first sight the parent need
    //!   not report them -- but it can only recompute one whose inputs it
    //!   still has, and an ASSIGN has no inputs at all. Reporting them costs
    //!   one vector each and removes the question.
    //!
    //!   Note that these are bare keywords. Expanding them over the objects
    //!   they apply to is left to the caller, which has the region sets and
    //!   the aquifer IDs that this function does not.
    std::vector<std::string> FLUXALL_keywords(const Schedule& schedule)
    {
        auto keywords = std::unordered_set<std::string> {
            // Surface rates and cumulatives, produced and injected.
            "WOPR", "WOPT", "WOIR", "WOIT",
            "WWPR", "WWPT", "WWIR", "WWIT",
            "WGPR", "WGPT", "WGIR", "WGIT",

            // The same at reservoir conditions.
            "WVPR", "WVPT", "WVIR", "WVIT",
        };

        for (const auto& udq : schedule.unique<UDQConfig>()) {
            udq.second.required_summary(keywords);

            // A UDQ definition's requirements stop at the summary vectors it
            // reads; the UDQs it reads are filtered out, on the grounds that
            // the run computes those. Ask for the other half as well.
            udq.second.requiredUDQs(keywords);
        }

        // Every version of every action: a redefinition under the same name
        // replaces the earlier one in later snapshots.
        for (const auto& actions : schedule.unique<Action::Actions>()) {
            for (const auto& action : actions.second) {
                // ACTIONX makes no such distinction: a condition comparing
                // against a UDQ reports the UDQ's name here.
                action.required_summary(keywords);
            }
        }

        auto sorted = std::vector<std::string> {
            keywords.begin(), keywords.end()
        };

        // An expression that refers to nothing summary-like contributes an
        // empty requirement; drop those rather than asking for a vector with
        // no name.
        //
        // The calendar is not a parent quantity either. An ACTIONX condition
        // such as
        //
        //   MNTH > DEC AND /
        //
        // reports both MNTH and DEC as requirements, but every run tells the
        // date for itself. Reporting them would also do harm: a month name is
        // no summary vector at all, and a MNTH node put in place here keeps
        // the summary writer from setting up the evaluator the ACTIONX needs,
        // so the run aborts with "Summary vector MNTH is unknown".
        const auto isCalendar = [](const std::string& keyword)
        {
            return (keyword == "DAY") || (keyword == "MNTH")
                || (keyword == "MONTH") || (keyword == "YEAR")
                || (keyword == "YEARS") || (keyword == "TIME")
                || TimeService::valid_month(keyword);
        };

        sorted.erase(std::remove_if(sorted.begin(), sorted.end(),
                                    [&isCalendar](const std::string& keyword)
                                    { return keyword.empty() || isCalendar(keyword); }),
                     sorted.end());

        std::ranges::sort(sorted);

        return sorted;
    }

    //! \brief The summary vectors the deck's expressions name in full.
    //!
    //! \details Most requirements arrive as bare keywords, but block,
    //!   connection, segment and node quantities have to name their object to
    //!   mean anything, and that naming is the only record of which vector is
    //!   wanted.  The same goes for group level quantities naming a well list,
    //!   e.g., GGPR '*GP_T1', since expanding the bare keyword over the run's
    //!   groups never produces the well list.  Note that a UDQ ASSIGN
    //!   contributes nothing here: it gives a numeric value to a selection of
    //!   objects and never reads a summary vector.
    RequisiteSummaryVectors deckNamedSummaryVectors(const Schedule& schedule)
    {
        auto vectors = RequisiteSummaryVectors{};

        for (const auto& udq : schedule.unique<UDQConfig>()) {
            udq.second.requisiteSummaryVectors(vectors);
        }

        for (const auto& actions : schedule.unique<Action::Actions>()) {
            for (const auto& action : actions.second) {
                action.requisiteSummaryVectors(vectors);
            }
        }

        return vectors;
    }

    auto meta_keywords()
    {
        using namespace std::string_literals;

        return std::array {
            std::pair {"PERFORMA"s, &PERFORMA_keywords},
            std::pair {"NMESSAGE"s, &NMESSAGE_keywords},
            std::pair {"DATE"s,     &DATE_keywords},
            std::pair {"ALL"s,      &ALL_keywords},
            std::pair {"FMWSET"s,   &FMWSET_keywords},
            std::pair {"GMWSET"s,   &GMWSET_keywords},
        };
    }

    using keyword_set = std::unordered_set<std::string>;

    bool is_in_set(const keyword_set& set, const std::string& keyword) {
        return set.find(keyword) != set.end();
    }

    bool is_special(const std::string& keyword) {
        static const keyword_set specialkw {
            "ELAPSED",
            "MAXDPR",
            "MAXDSG",
            "MAXDSO",
            "MAXDSW",
            "NAIMFRAC",
            "NEWTON",
            "NLINEARS",
            "NLINSMAX",
            "NLINSMIN",
            "STEPTYPE",
            "WNEWTON",
        };

        return is_in_set(specialkw, keyword);
    }

    bool is_udq_blacklist(const std::string& keyword) {
        static const keyword_set udq_blacklistkw {
            "SUMTHIN",
        };

        return is_in_set(udq_blacklistkw, keyword);
    }

    bool is_processing_instruction(const std::string& keyword) {
        static const keyword_set processing_instructionkw {
            "NARROW",
            "NOSUMLGR",
            "RPTONLY",
            "RUNSUM",
            "SEPARATE",
            "SUMMARY",
        };

        return is_in_set(processing_instructionkw, keyword);
    }

    bool is_udq(const std::string& keyword) {
        // Does 'keyword' match one of the patterns
        //   AU*, BU*, CU*, FU*, GU*, RU*, SU*, or WU*?
        using sz_t = std::string::size_type;
        return (keyword.size() > sz_t{1})
            && (keyword[1] == 'U')
            && !is_udq_blacklist(keyword)
            && (keyword.find_first_of("WGFCRBSA") == sz_t{0});
    }

    bool is_pressure(const std::string& keyword) {
        static const keyword_set presskw {
            "BHP", "BHPH", "THP", "THPH", "PR",
            "PRD", "PRDH", "PRDF", "PRDA",
            "AQP", "NQP",
        };

        return is_in_set(presskw, keyword.substr(1));
    }

    bool is_rate(const std::string& keyword) {
        static const keyword_set ratekw {
            "OPR", "GPR", "WPR", "GLIR", "LPR", "NPR", "CPR", "VPR", "TPR", "TPC",
            "GMPR", "AMPR",

            "OFR", "OFRF", "OFRS", "OFR+", "OFR-", "TFR",
            "GFR", "GFRF", "GFRS", "GFR+", "GFR-",
            "WFR", "WFR+", "WFR-",

            "OPGR", "GPGR", "WPGR", "VPGR",
            "OPRH", "GPRH", "WPRH", "LPRH",
            "OVPR", "GVPR", "WVPR",
            "OPRS", "GPRS", "OPRF", "GPRF",

            "OIR", "GIR", "WIR", "LIR", "NIR", "CIR", "VIR", "TIR", "TIC",
            "OIGR", "GIGR", "WIGR",
            "OIRH", "GIRH", "WIRH",
            "OVIR", "GVIR", "WVIR",
            "GMIR", "AMIR",

            "OPI", "OPP", "GPI", "GPP", "WPI", "WPP",

            "AQR", "AQRG", "NQR",

            "MMIR", "MOIR", "MUIR", "MMPR", "MOPR", "MUPR",

            // Filtrate injection rates
            "FCFFVIR", "FCWFVIR", "FCFVIR",

            // Water, gas and oil injection rates in fracture
            "WIRFRAC", "GIRFRAC", "OIRFRAC",
        };

        return is_in_set(ratekw, keyword.substr(1))
            || ((keyword.length() > 4) &&
                is_in_set({ "TPR", "TPC", "TIR", "TIC", "TFR" },
                          keyword.substr(1, 3)));
    }

    bool is_ratio(const std::string& keyword) {
        static const keyword_set ratiokw {
            "GLR" , "GOR" , "OGR", "WCT" , "WGR",
            "GLRH", "GORH",        "WCTH",
        };

        return is_in_set(ratiokw, keyword.substr(1));
    }

    bool is_total(const std::string& keyword) {
        static const keyword_set totalkw {
            "OPT", "GPT", "WPT", "GLIT", "LPT", "NPT", "CPT",
            "VPT", "TPT", "OVPT", "GVPT", "WVPT",
            "WPTH", "OPTH", "GPTH", "LPTH",
            "GPTS", "OPTS", "GPTF", "OPTF", "GMPT", "AMPT",

            "OFT", "OFT+", "OFT-", "OFTL", "OFTG",
            "GFT", "GFT+", "GFT-", "GFTL", "GFTG",
            "WFT", "WFT+", "WFT-",

            "WIT", "OIT", "GIT", "LIT", "NIT", "CIT", "VIT", "TIT",
            "WITH", "OITH", "GITH", "WVIT", "OVIT", "GVIT", "GMIT",
            "AMIT", "MWT",

            "WGPT", "WGIT", "SGT", "GST", "FGT", "GCT", "GIMT", "GMT",
            "EGT", "EXGT", "SPT", "SIT", "EPT", "EIT",

            // TODO: Add AQT and NQT when the aquifer code is modified
            // to produce incremental rather than cumulative aquifer quantities.
            // Currently the aquifer code does the cumulation internally and reports
            // those cumulative values to the summary. Also in is_total() from SummaryState.cpp.
            "AQTG",

            "MMIT", "MOIT", "MUIT", "MMPT", "MOPT", "MUPT",

            // Filtrate injection volumes
            "FCFFVIT", "FCWFVIT", "FCFVIT",

            // Water, gas and oil injection volumes in fracture
            "WITFRAC", "GITFRAC", "OITFRAC",
        };

        return is_in_set(totalkw, keyword.substr(1))
            || ((keyword.length() > 4) &&
                is_in_set({ "TPT", "TIT" },
                          keyword.substr(1, 3)));
    }

    bool is_count(const std::string& keyword) {
        static const keyword_set countkw {
            "MWIN", "MWIT", "MWPR", "MWPT"
        };

        return is_in_set(countkw, keyword);
    }

    bool is_control_mode(const std::string& keyword) {
        static const keyword_set countkw {
            "MCTP", "MCTW", "MCTG"
        };

        return (keyword == "WMCTL")
            || is_in_set(countkw, keyword.substr(1));
    }

    bool is_prod_index(const std::string& keyword) {
        static const keyword_set countkw {
            "PI", "PI1", "PI4", "PI5", "PI9",
            "PIO", "PIG", "PIW", "PIL",
        };

        return !keyword.empty()
            && ((keyword[0] == 'W') || (keyword[0] == 'C'))
            && is_in_set(countkw, keyword.substr(1));
    }

    bool is_supported_region_to_region(const std::string& keyword)
    {
        static const auto supported_kw = std::regex {
            R"~~(R[OGW]F[RT][-+GL_]?([A-Z0-9_]{3})?)~~"
        };

        // R[OGW]F[RT][-+GL]? (e.g., "ROFTG", "RGFR+", or "RWFT")
        return std::regex_match(keyword, supported_kw);
    }

    bool is_unsupported_region_to_region(const std::string& keyword)
    {
        static const auto unsupported_kw = std::regex {
            R"~~(R([EK]|NL)F[RT][-+_]?([A-Z0-9_]{3})?)~~"
        };

        // R[EK]F[RT][-+]? (e.g., "REFT" or "RKFR+")
        // RNLF[RT][-+]? (e.g., "RNLFR-" or "RNLFT")
        return std::regex_match(keyword, unsupported_kw);
    }

    bool is_region_to_region(const std::string& keyword)
    {
        return is_supported_region_to_region  (keyword)
            || is_unsupported_region_to_region(keyword);
    }

    bool is_aquifer(const std::string& keyword)
    {
        static const auto aqukw = keyword_set {
            "AQP", "AQR", "AQRG", "AQT", "AQTG",
            "LQR", "LQT", "LQRG", "LQTG",
            "NQP", "NQR", "NQT",
            "AQTD", "AQPD",
        };

        return (keyword.size() >= std::string::size_type{4})
            && (keyword[0] == 'A')
            && is_in_set(aqukw, keyword.substr(1));
    }

    bool is_numeric_aquifer(const std::string& keyword)
    {
        // ANQP, ANQR, ANQT
        return is_aquifer(keyword) && (keyword[1] == 'N');
    }

    bool is_connection_completion(const std::string& keyword)
    {
        static const auto conn_compl_kw = std::regex {
            R"(C(?:GM|MM|MO|MU|AM|O|G|W)[IP][RT]L)"
        };

        return std::regex_match(keyword, conn_compl_kw);
    }

    bool is_well_completion(const std::string& keyword)
    {
        static const auto well_compl_kw = std::regex {
            R"(W[OGWLV][PIGOLCF][RT]L([0-9_]{2}[0-9])?)"
        };

        // True, e.g., for WOPRL, WOPRL__8, WOPRL123, but not WOPRL___ or
        // WKITL.
        return std::regex_match(keyword, well_compl_kw);
    }

    bool is_unsupported_compositional(const std::string& keyword)
    {
        static const auto comp_kw = keyword_set {
            "BXMF", "BYMF", "BZMF",
            "CKFR", "CKFT", "CZMF",
            "FODN", "FGDN",
            "FXMF", "FYMF", "FZMF", "FCHMR", "FCHMT", "FCMIR", "FCMIT",
            "GCHMR", "GCHMT",
            "WAMF", "WXMF", "WYMF", "WZMF", "WCGMR", "WCOMR",
            "WCGMT", "WCHMR", "WCHMT", "WCMIR", "WCMIT", "WCMPR", "WCMPT", "WCOMT",
            "WHMIR", "WHMIT", "WHMPR", "WHMPT",
        };

        return is_in_set(comp_kw, keyword);
    }

    bool is_node_keyword(const std::string& keyword)
    {
        static const auto nodekw = keyword_set {
            "GPR", "GPR2", "GPRG", "GPRW", "NPR", "GNETPR",
            "GPRB", "GOPRNB", "GWPRNB", "GLPRNB", "GGPRNB",
            "GPRB2", "GOPRNB2", "GWPRNB2", "GLPRNB2", "GGPRNB2"
        };

        return is_in_set(nodekw, keyword);
    }

    bool is_node_keyword_with_wells(const std::string& keyword)
    {
        static const auto nodekw = keyword_set {
            "GPR", "GPR2", "NPR", "GNETPR",
        };

        return is_in_set(nodekw, keyword);
    }

    //! \brief Group level keywords that have no meaning for a well list.
    //!
    //! \details A group level summary vector may name a well list instead of
    //!   a group, e.g., GOPR '*WL_PR', in which case the vector accumulates
    //!   the quantity over the wells currently on the list.  That works for
    //!   anything derived from well level results.  The keywords here
    //!   instead report a property of the group object itself--its control
    //!   mode, guide rate, targets, efficiency factor, or GCONSUMP
    //!   consumption and import--and a well list has none of those.
    //!
    //!   Network node keywords such as GPR are handled as node vectors, and a
    //!   well list is never a network node, so those are not listed here.
    bool is_wlist_unsupported_group_keyword(const std::string& keyword)
    {
        static const auto unsupported = keyword_set {
            // Efficiency factor
            "GEFF",

            // Control modes
            "GMCTP", "GMCTW", "GMCTG",

            // Guide rates
            "GOPGR", "GGPGR", "GWPGR", "GVPGR",
            "GOIGR", "GGIGR", "GWIGR", "GVIGR",

            // Production and injection targets
            "GOPRT", "GWPRT", "GGPRT", "GLPRT", "GVPRT",
            "GWIRT", "GGIRT", "GVIRT",

            // GCONSUMP gas consumption and import
            "GGCR", "GGCT", "GGIMR", "GGIMT",
        };

        return is_in_set(unsupported, keyword);
    }

    bool need_node_names(const SUMMARYSection& sect)
    {
        // We need the the node names if there is any node-related summary
        // keywords in the input deck's SUMMARY section.  The reason is that
        // we need to be able to fill out all node names in the case of a
        // keyword that does not specify any nodes (e.g., "GPR /"), and to
        // check for missing nodes if a keyword is erroneously specified.
        //
        // FLUXALL may ask for a node vector on the strength of a UDQ or an
        // ACTIONX naming one, so it needs the names too.

        return std::any_of(sect.begin(), sect.end(),
            [](const DeckKeyword& keyword)
        {
            return is_node_keyword(keyword.name())
                || (keyword.name() == "FLUXALL");
        });
    }

    std::vector<std::string> collect_node_names(const Schedule& sched, const bool add_wells = false)
    {
        auto node_names = std::vector<std::string>{};
        auto names = std::unordered_set<std::string>{};

        const auto nstep = sched.size() - 1;
        for (auto step = 0*nstep; step < nstep; ++step) {
            const auto& nodes = sched[step].network.get().node_names();
            names.insert(nodes.begin(), nodes.end());
            if (!add_wells) continue;

            // Possibly insert wells belonging to groups in the network to be able to report network-computed THPs
            for (const auto& node : nodes) {
                if (!sched.hasGroup(node, step)) continue;
                const auto& group = sched.getGroup(node, step);
                for (const std::string& wellname : group.wells()) {
                    names.insert(wellname);
                }
            }
        }

        node_names.assign(names.begin(), names.end());
        std::ranges::sort(node_names);

        return node_names;
    }

    SummaryConfigNode::Category
    distinguish_group_from_node(const std::string& keyword)
    {
        return is_node_keyword(keyword)
            ? SummaryConfigNode::Category::Node
            : SummaryConfigNode::Category::Group;
    }

    SummaryConfigNode::Category
    distinguish_connection_from_completion(const std::string& keyword)
    {
        return is_connection_completion(keyword)
            ? SummaryConfigNode::Category::Completion
            : SummaryConfigNode::Category::Connection;
    }

    SummaryConfigNode::Category
    distinguish_well_from_completion(const std::string& keyword)
    {
        return is_well_completion(keyword)
            ? SummaryConfigNode::Category::Completion
            : SummaryConfigNode::Category::Well;
    }

    void handleMissingWell(const ParseContext& parseContext,
                           ErrorGuard& errors,
                           const KeywordLocation& location,
                           const std::string& well)
    {
        const auto msg_fmt = fmt::format("Request for missing well {} in {{keyword}}\n"
                                         "In {{file}} line {{line}}", well);

        parseContext.handleError(ParseContext::SUMMARY_UNKNOWN_WELL,
                                 msg_fmt, location, errors);
    }

    void handleMissingGroup(const ParseContext& parseContext,
                            ErrorGuard& errors,
                            const KeywordLocation& location,
                            const std::string& group)
    {
        const auto msg_fmt = fmt::format("Request for missing group {} in {{keyword}}\n"
                                         "In {{file}} line {{line}}", group);

        parseContext.handleError(ParseContext::SUMMARY_UNKNOWN_GROUP,
                                 msg_fmt, location, errors);
    }

    void handleMissingNode(const ParseContext& parseContext,
                           ErrorGuard& errors,
                           const KeywordLocation& location,
                           const std::string& node_name)
    {
        const auto msg_fmt = fmt::format("Request for missing network node {} in {{keyword}}\n"
                                         "In {{file}} line {{line}}", node_name);

        parseContext.handleError(ParseContext::SUMMARY_UNKNOWN_NODE,
                                 msg_fmt, location, errors);
    }

    void handleMissingAquifer(const ParseContext& parseContext,
                              ErrorGuard& errors,
                              const KeywordLocation& location,
                              const int id,
                              const bool is_numeric)
    {
        const auto msg_fmt = fmt::format("Request for missing {} aquifer {} in {{keyword}}\n"
                                         "In {{file}} line {{line}}",
                                         is_numeric ? "numeric" : "anlytic", id);

        parseContext.handleError(ParseContext::SUMMARY_UNKNOWN_AQUIFER,
                                 msg_fmt, location, errors);
    }

void keywordW(SummaryConfig::keyword_list& list,
              const std::vector<std::string>& well_names,
              SummaryConfigNode baseWellParam)
{
    std::ranges::transform(well_names, std::back_inserter(list),
                           [&baseWellParam](const auto& wname)
                           { return baseWellParam.namedEntity(wname); });
}

void keywordAquifer(SummaryConfig::keyword_list& list,
                    const std::vector<int>& aquiferIDs,
                    SummaryConfigNode baseAquiferParam)
{
    std::ranges::transform(aquiferIDs, std::back_inserter(list),
                           [&baseAquiferParam](const auto& id)
                           { return baseAquiferParam.number(id); });
}

// Later check whether parseContext and errors are required maybe loc will
// be needed
void keywordAquifer(SummaryConfig::keyword_list& list,
                    const std::vector<int>& analyticAquiferIDs,
                    const std::vector<int>& numericAquiferIDs,
                    const ParseContext& parseContext,
                    ErrorGuard& errors,
                    const DeckKeyword& keyword)
{
    // The keywords starting with AL take as arguments a list of Aquiferlists -
    // this is not supported at all.
    if (keyword.name().find("AL") == std::string::size_type{0}) {
        OpmLog::warning(OpmInputError::format("Unhandled summary keyword {keyword}\n"
                                              "In {file} line {line}", keyword.location()));
        return;
    }

    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Aquifer, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    const auto is_numeric = is_numeric_aquifer(keyword.name());
    const auto& pertinentIDs = is_numeric
        ? numericAquiferIDs : analyticAquiferIDs;

    if (keyword.empty() ||
        ! keyword.getDataRecord().getDataItem().hasValue(0))
    {
        keywordAquifer(list, pertinentIDs, param);
    }
    else {
        auto ids = std::vector<int>{};

        for (const int id : keyword.getIntData()) {
            // Note: std::find() could be std::lower_bound() here, but we
            // typically expect the number of pertinent aquifer IDs to be
            // small (< 10) so there's no big gain from a log(N) algorithm
            // in the common case.
            if (std::ranges::find(pertinentIDs, id) == pertinentIDs.end()) {
                handleMissingAquifer(parseContext, errors,
                                     keyword.location(),
                                     id, is_numeric);
                continue;
            }

            ids.push_back(id);
        }

        keywordAquifer(list, ids, param);
    }
}

std::array<int, 3> getijk(const DeckRecord& record)
{
    return {
        record.getItem("I").get<int>(0) - 1,
        record.getItem("J").get<int>(0) - 1,
        record.getItem("K").get<int>(0) - 1,
    };
}

void keywordCL(SummaryConfig::keyword_list& list,
               const ParseContext&          parseContext,
               ErrorGuard&                  errors,
               const DeckKeyword&           keyword,
               const Schedule&              schedule,
               const CellIndexMapper&       gridDims)
{
    auto node = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Completion, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    for (const auto& record : keyword) {
        const auto& pattern = record.getItem(0).get<std::string>(0);
        auto well_names = schedule.wellNames(pattern, schedule.size() - 1);

        if (well_names.empty()) {
            handleMissingWell(parseContext, errors, keyword.location(), pattern);
        }

        const auto ijk_defaulted = record.getItem(1).defaultApplied(0);
        for (const auto& wname : well_names) {
            const auto& well = schedule.getWellatEnd(wname);
            const auto& all_connections = well.getConnections();

            node.namedEntity(wname);
            if (ijk_defaulted) {
                std::ranges::transform(all_connections, std::back_inserter(list),
                                       [&node](const auto& conn)
                                       { return node.number(1 + conn.global_index()); });
            }
            else {
                const auto ijk = getijk(record);
                const auto globalDims = gridDims("");
                const auto ci = static_cast<std::size_t>(ijk[0]);
                const auto cj = static_cast<std::size_t>(ijk[1]);
                const auto ck = static_cast<std::size_t>(ijk[2]);

                if (globalDims.getNX() == 0 ||
                    ci >= globalDims.getNX() ||
                    cj >= globalDims.getNY() ||
                    ck >= globalDims.getNZ()) {
                    std::string msg = fmt::format("Problem with keyword {{keyword}}\n"
                                                  "In {{file}} line {{line}}\n"
                                                  "Connection ({},{},{}) not defined for well {}",
                                                  ijk[0] + 1, ijk[1] + 1, ijk[2] + 1, wname);

                    parseContext.handleError(ParseContext::SUMMARY_UNHANDLED_KEYWORD,
                                             msg, keyword.location(), errors);
                    continue;
                }

                const auto global_index =
                    globalDims.getGlobalIndex(ci, cj, ck);

                if (all_connections.hasGlobalIndex(global_index)) {
                    const auto& conn = all_connections.getFromGlobalIndex(global_index);
                    list.push_back(node.number(1 + conn.global_index()));
                }
                else {
                    std::string msg = fmt::format("Problem with keyword {{keyword}}\n"
                                                  "In {{file}} line {{line}}\n"
                                                  "Connection ({},{},{}) not defined for well {}",
                                                  ijk[0] + 1, ijk[1] + 1, ijk[2] + 1, wname);

                    parseContext.handleError(ParseContext::SUMMARY_UNHANDLED_KEYWORD,
                                             msg, keyword.location(), errors);
                }
            }
        }
    }
}

void keywordWL(SummaryConfig::keyword_list& list,
               const ParseContext&          parseContext,
               ErrorGuard&                  errors,
               const DeckKeyword&           keyword,
               const Schedule&              schedule)
{
    for (const auto& record : keyword) {
        const auto& pattern = record.getItem(0).get<std::string>(0);
        const auto well_names = schedule.wellNames(pattern, schedule.size() - 1);

        if (well_names.empty()) {
            handleMissingWell(parseContext, errors, keyword.location(), pattern);
            continue;
        }

        const auto completion = record.getItem(1).get<int>(0);

        // Use an amended KEYWORDS entry incorporating the completion ID,
        // e.g. "WOPRL_12", for the W*L summary vectors.  This is special
        // case treatment for compatibility reasons as the more common entry
        // here would be to just use "keyword.name()".
        auto node = SummaryConfigNode {
            fmt::format("{}{:_>3}", keyword.name(), completion),
            SummaryConfigNode::Category::Completion, keyword.location()
        }
        .parameterType(parseKeywordType(keyword.name()))
        .isUserDefined(is_udq(keyword.name()))
        .number(completion);

        for (const auto& wname : well_names) {
            if (schedule.getWellatEnd(wname).hasCompletion(completion)) {
                list.push_back(node.namedEntity(wname));
            }
            else {
                const auto msg = fmt::format("Problem with keyword {{keyword}}\n"
                                             "In {{file}} line {{line}}\n"
                                             "Completion number {} not defined for well {}",
                                             completion, wname);
                parseContext.handleError(ParseContext::SUMMARY_UNHANDLED_KEYWORD,
                                         msg, keyword.location(), errors);
            }
        }
    }
}

void keywordLW(SummaryConfig::keyword_list& list,
               const ParseContext&          parseContext,
               ErrorGuard&                  errors,
               const DeckKeyword&           keyword,
               const Schedule&              schedule)
{
    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Well, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    for (const auto& record : keyword) {
        const auto lgr_name = record.getItem(0).getTrimmedString(0);

        const auto well_pattern = record.getItem(1).defaultApplied(0)
            ? std::string { "*" }
            : record.getItem(1).getTrimmedString(0);

        const auto candidates = schedule.wellNames(well_pattern, schedule.size() - 1);

        if (candidates.empty()) {
            handleMissingWell(parseContext, errors, keyword.location(), well_pattern);
        }

        for (const auto& wname : candidates) {
            const auto& well = schedule.getWellatEnd(wname);
            if (well.get_lgr_well_tag() != lgr_name) {
                continue;
            }
            list.push_back(param.namedEntity(wname).lgr_name(lgr_name));
        }
    }
}

void keywordW(SummaryConfig::keyword_list& list,
              const std::string& keyword,
              KeywordLocation loc,
              const Schedule& schedule)
{
    auto param = SummaryConfigNode {
        keyword, SummaryConfigNode::Category::Well , std::move(loc)
    }
    .parameterType(parseKeywordType(keyword))
    .isUserDefined(is_udq(keyword));

    keywordW(list, schedule.wellNames(), param);
}

void keywordW(SummaryConfig::keyword_list& list,
              const ParseContext&          parseContext,
              ErrorGuard&                  errors,
              const DeckKeyword&           keyword,
              const Schedule&              schedule)
{
    if (is_well_completion(keyword.name())) {
        keywordWL(list, parseContext, errors, keyword, schedule);
        return;
    }

    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Well, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    if (!keyword.empty() && keyword.getDataRecord().getDataItem().hasValue(0)) {
        for (const auto& pattern : keyword.getStringData()) {
            const auto well_names = schedule.wellNames(pattern);

            if (well_names.empty()) {
                handleMissingWell(parseContext, errors, keyword.location(), pattern);
            }

            keywordW(list, well_names, param);
        }
    }
    else {
        keywordW(list, schedule.wellNames(), param);
    }
}

//! \brief Group level summary vector for a named well list.
//!
//! \details Handles requests such as GOPR '*WL_PR', which accumulate a group
//!   level quantity over the wells currently on the well list.  Keywords
//!   that report properties of the group object itself are rejected.  A well
//!   list that no WLIST keyword outside of ACTIONX ever creates is accepted,
//!   with a warning, since an ACTIONX block may create it while the run is
//!   in progress.  The vector is zero until the list exists.
//!
//! \param[in,out] list Summary vectors.  New vector appended if accepted.
//! \param[in] param Prototype summary vector for the keyword.
//! \param[in] wlist Well list name, including the leading asterisk.
//! \param[in] location Input location of the request.
//! \param[in] parseContext Error handling policy.
//! \param[in,out] errors Error collection.
//! \param[in] schedule Run's dynamic objects.  Used to check whether or not
//!   the well list exists.
//! \param[in] warnUnknownList Whether or not to issue a warning if the well
//!   list is not created outside of ACTIONX blocks.
void keywordGWellList(SummaryConfig::keyword_list& list,
                      SummaryConfigNode            param,
                      const std::string&           wlist,
                      const KeywordLocation&       location,
                      const ParseContext&          parseContext,
                      ErrorGuard&                  errors,
                      const Schedule&              schedule,
                      const bool                   warnUnknownList = true)
{
    if (is_wlist_unsupported_group_keyword(param.keyword())) {
        const auto msg = fmt::format("Summary keyword {{keyword}} is not "
                                     "supported for well list {}\n"
                                     "In {{file}} line {{line}}", wlist);

        parseContext.handleError(ParseContext::SUMMARY_UNHANDLED_KEYWORD,
                                 msg, location, errors);
        return;
    }

    if (warnUnknownList && ! schedule.back().wlist_manager().hasList(wlist)) {
        OpmLog::warning(OpmInputError::format
                        (fmt::format("Well list {} in {{keyword}} is not "
                                     "created outside of ACTIONX blocks.\n"
                                     "The summary vector will be zero until "
                                     "the list exists.\n"
                                     "In {{file}} line {{line}}", wlist),
                         location));
    }

    list.push_back(param.namedEntity(wlist));
}

//! \brief Group level vectors for well lists named by UDQ or ACTIONX
//!   expressions.
//!
//! \details Expressions such as
//!
//!     DEFINE FUGPR_T1 GGPR '*GP_T1' /
//!     GGPR '*GP_T1' > 400000 /
//!
//!   need the summary vector GGPR:*GP_T1, which no expansion of the bare
//!   keyword GGPR over the run's groups will produce.
//!
//! \param[in,out] list Summary vectors.  New vectors appended.
//! \param[in] named Summary vectors named in full by deck expressions.
//! \param[in] keyword Restrict to this summary keyword.  Empty to include
//!   all keywords.
//! \param[in] location Input location to associate with the new vectors.
//! \param[in] parseContext Error handling policy.
//! \param[in,out] errors Error collection.
//! \param[in] schedule Run's dynamic objects.
//! \param[in] warnUnknownList Whether or not to issue a warning if a well
//!   list is not created outside of ACTIONX blocks.
void requisiteWellListGroupVectors(SummaryConfig::keyword_list&   list,
                                   const RequisiteSummaryVectors& named,
                                   const std::string&             keyword,
                                   const KeywordLocation&         location,
                                   const ParseContext&            parseContext,
                                   ErrorGuard&                    errors,
                                   const Schedule&                schedule,
                                   const bool                     warnUnknownList)
{
    for (const auto& vector : named) {
        if (! keyword.empty() && (vector.keyword != keyword)) {
            continue;
        }

        if ((vector.arguments.size() != 1) ||
            ! isWellListName(vector.arguments.front()) ||
            is_udq(vector.keyword) ||
            (parseKeywordCategory(vector.keyword) != SummaryConfigNode::Category::Group))
        {
            continue;
        }

        auto param = SummaryConfigNode {
            vector.keyword, SummaryConfigNode::Category::Group, location
        }
        .parameterType(parseKeywordType(vector.keyword))
        .isUserDefined(false);

        keywordGWellList(list, std::move(param), vector.arguments.front(),
                         location, parseContext, errors, schedule,
                         warnUnknownList);
    }
}

void keywordG(SummaryConfig::keyword_list& list,
              const std::string&           keyword,
              const KeywordLocation&       loc,
              const Schedule&              schedule,
              const bool excludeFieldFromGroupKw = true)
{
    auto param = SummaryConfigNode {
        keyword, SummaryConfigNode::Category::Group, loc
    }
    .parameterType(parseKeywordType(keyword))
    .isUserDefined(is_udq(keyword));

    for (const auto& group : schedule.groupNames() ) {
        if (excludeFieldFromGroupKw && (group == "FIELD")) { continue; }

        list.push_back(param.namedEntity(group));
    }
}

void keywordG(SummaryConfig::keyword_list& list,
              const ParseContext&          parseContext,
              ErrorGuard&                  errors,
              const DeckKeyword&           keyword,
              const Schedule&              schedule,
              const bool excludeFieldFromGroupKw = true)
{
    if (keyword.name() == "GMWSET") {
        return;
    }

    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Group, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    if (keyword.empty() ||
        ! keyword.getDataRecord().getDataItem().hasValue(0))
    {
        for (const auto& group : schedule.groupNames()) {
            if (excludeFieldFromGroupKw && (group == "FIELD")) {
                continue;
            }

            list.push_back(param.namedEntity(group));
        }

        return;
    }

    const auto& item = keyword.getDataRecord().getDataItem();

    for (const auto& group : item.getData<std::string>()) {
        if (schedule.back().groups.has(group)) {
            list.push_back(param.namedEntity(group));
        }
        else if (isWellListName(group)) {
            keywordGWellList(list, param, group, keyword.location(),
                             parseContext, errors, schedule);
        }
        else {
            handleMissingGroup(parseContext, errors, keyword.location(), group);
        }
    }
}

void keyword_node(SummaryConfig::keyword_list& list,
                  const std::vector<std::string>& node_names,
                  const ParseContext& parseContext,
                  ErrorGuard& errors,
                  const DeckKeyword& keyword)
{
    if (node_names.empty()) {
        const auto msg = std::string {
            "The network node keyword {keyword} is not "
            "supported in runs without networks\n"
            "In {file} line {line}"
        };

        parseContext.handleError(ParseContext::SUMMARY_UNHANDLED_KEYWORD,
                                 msg, keyword.location(), errors);
        return;
    }

    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Node, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    if (keyword.empty() ||
        !keyword.getDataRecord().getDataItem().hasValue(0))
    {
        std::ranges::transform(node_names, std::back_inserter(list),
                               [&param](const auto& node_name)
                               { return param.namedEntity(node_name); });
        return;
    }

    const auto& item = keyword.getDataRecord().getDataItem();

    for (const auto& node_name : item.getData<std::string>()) {
        const auto pos = std::ranges::find(node_names, node_name);

        if (pos != node_names.end()) {
            list.push_back(param.namedEntity(node_name));
        }
        else {
            handleMissingNode(parseContext, errors, keyword.location(), node_name );
        }
    }
}

void keywordAquifer(SummaryConfig::keyword_list& list,
                    const std::string&           keyword,
                    const std::vector<int>&      analyticAquiferIDs,
                    const std::vector<int>&      numericAquiferIDs,
                    KeywordLocation              loc)
{
    auto param = SummaryConfigNode {
        keyword, SummaryConfigNode::Category::Aquifer, std::move(loc)
    }
    .parameterType(parseKeywordType(keyword))
    .isUserDefined(is_udq(keyword));

    const auto& pertinentIDs = is_numeric_aquifer(keyword)
        ? numericAquiferIDs
        : analyticAquiferIDs;

    keywordAquifer(list, pertinentIDs, param);
}

void keywordF(SummaryConfig::keyword_list& list,
              const std::string&           keyword,
              KeywordLocation              loc)
{
    list.emplace_back(keyword, SummaryConfigNode::Category::Field, std::move(loc))
    .parameterType(parseKeywordType(keyword))
    .isUserDefined(is_udq(keyword));
}

void keywordF(SummaryConfig::keyword_list& list,
              const DeckKeyword&           keyword)
{
    if (keyword.name() == "FMWSET") {
        return;
    }

    keywordF(list, keyword.name(), keyword.location());
}

void keywordLB(SummaryConfig::keyword_list& list,
               const DeckKeyword&           keyword,
               const CellIndexMapper&       gridDims)
{
    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Block, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    for (const auto& record : keyword) {
        const auto lgr_name = record.getItem(0).getTrimmedString(0);

        const auto ijk_1based = std::array<int,3>{
            record.getItem("I").get<int>(0),
            record.getItem("J").get<int>(0),
            record.getItem("K").get<int>(0)
        };

        auto node = param.lgr_name(lgr_name);

        {
            // Resolve 1-based (I,J,K) in the named LGR to a 1-based
            // linearised Cartesian index (i + Nx*(j + Ny*k)) within the LGR.
            // Stored in number_ — this becomes NUMS in SMSPEC.
            const auto i = static_cast<std::size_t>(ijk_1based[0] - 1);
            const auto j = static_cast<std::size_t>(ijk_1based[1] - 1);
            const auto k = static_cast<std::size_t>(ijk_1based[2] - 1);
            const auto dims = gridDims(lgr_name);
            if (dims.getNX() > 0) {
                node.number(1 + static_cast<int>(dims.getGlobalIndex(i, j, k)));
            }
            // else: NX==0 means LGR geometry unavailable (stub deck) —
            // number_ stays INT_MIN.
        }

        list.push_back(node);
    }
}

void keywordB(SummaryConfig::keyword_list& list,
              const DeckKeyword&           keyword,
              const CellIndexMapper&       gridDims)
{
    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Block, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    for (const auto& record : keyword) {
        const auto ijk = getijk(record);
        const auto dims = gridDims("");
        const auto i = static_cast<std::size_t>(ijk[0]);
        const auto j = static_cast<std::size_t>(ijk[1]);
        const auto k = static_cast<std::size_t>(ijk[2]);

        if (dims.getNX() == 0 ||
            i >= dims.getNX() ||
            j >= dims.getNY() ||
            k >= dims.getNZ()) {
            const auto msg_fmt =
                fmt::format("Block level summary keyword "
                            "{{keyword}}\n"
                            "In {{file}} line {{line}}\n"
                            "References invalid cell "
                            "{},{},{} in grid of dimensions "
                            "{},{},{}.\nThis block summary "
                            "vector request is ignored.",
                            ijk[0] + 1  , ijk[1] + 1  , ijk[2] + 1,
                            dims.getNX(), dims.getNY(), dims.getNZ());

            OpmLog::warning(OpmInputError::format(msg_fmt, keyword.location()));

            continue;
        }

        list.push_back(param.number(1 + static_cast<int>(dims.getGlobalIndex(i, j, k))));
    }
}

// The keyword is taken apart by name and reported by location, so this serves
// a keyword that came from the deck as well as one that a meta keyword such as
// FLUXALL asked for on the deck's behalf.
std::optional<std::string>
establishRegionContext(const std::string&       keyword_name,
                       const KeywordLocation&   location,
                       const FieldPropsManager& field_props,
                       const ParseContext&      parseContext,
                       ErrorGuard&              errors,
                       SummaryConfigContext&    context)
{
    auto region_name = std::string { "FIPNUM" };

    if (keyword_name.size() > 5) {
        region_name = "FIP" + keyword_name.substr(5, 3);

        if (! field_props.has_int(region_name)) {
            const auto msg_fmt =
                fmt::format("Problem with summary keyword {{keyword}}\n"
                            "In {{file}} line {{line}}\n"
                            "FIP region set {} not defined in "
                            "REGIONS section - {{keyword}} ignored", region_name);

            parseContext.handleError(ParseContext::SUMMARY_INVALID_FIPNUM,
                                     msg_fmt, location, errors);
            return std::nullopt;
        }
    }

    context.analyseRegionSet(region_name, field_props.get_global_int(region_name));

    return { region_name };
}

void keywordR2R_unsupported(const DeckKeyword&  keyword,
                            const ParseContext& parseContext,
                            ErrorGuard&         errors)
{
    const auto msg_fmt = std::string {
        "Region to region summary keyword {keyword} is ignored\n"
        "In {file} line {line}"
    };

    parseContext.handleError(ParseContext::SUMMARY_UNHANDLED_KEYWORD,
                             msg_fmt, keyword.location(), errors);
}

void keywordR2R(const DeckKeyword&           keyword,
                const FieldPropsManager&     field_props,
                const ParseContext&          parseContext,
                ErrorGuard&                  errors,
                SummaryConfigContext&        context,
                SummaryConfig::keyword_list& list)
{
    if (is_unsupported_region_to_region(keyword.name())) {
        keywordR2R_unsupported(keyword, parseContext, errors);
    }

    if (is_udq(keyword.name())) {
        throw std::invalid_argument {
            "Inter-Region quantity '"
           + keyword.name() + "' "
           + "cannot be a user-defined quantity"
        };
    }

    const auto region_name = establishRegionContext(keyword.name(), keyword.location(),
                                                    field_props,
                                                    parseContext, errors,
                                                    context);

    if (! region_name.has_value()) {
        return;
    }

    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Region, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .fip_region(region_name.value())
    .isUserDefined(false);

    const auto maxID = context.maxID(*region_name);

    auto oobRecords = std::vector<std::string>{};

    // Expected format:
    //
    //   ROFT
    //     1 2 /
    //     1 4 /
    //   /
    auto recordID = 0;
    for (const auto& record : keyword) {
        ++recordID;

        // We *intentionally* record/use one-based region IDs here.
        const auto r1 = record.getItem("REGION1").get<int>(0);
        const auto r2 = record.getItem("REGION2").get<int>(0);

        if ((r1 > maxID) || (r2 > maxID)) {
            oobRecords.push_back
                (fmt::format("   {} {} / (record {})", r1, r2, recordID));

            continue;
        }

        list.push_back(param.number(EclIO::combineSummaryNumbers(r1, r2)));
    }

    if (oobRecords.empty()) {
        return;
    }

    const auto* pl = (oobRecords.size() == 1)
        ? " is" : "s are";

    // Region_id is out of range.  Ignore it.
    const auto msg_fmt =
        fmt::format("Problem with SUMMARY keyword {{keyword}}.\n"
                    "In {{file}} line {{line}}.\n"
                    "At least one region index exceeds maximum "
                    "supported value {} in region set {}.\n"
                    "The following record{} ignored\n{}",
                    maxID, *region_name, pl, fmt::join(oobRecords, "\n"));

    parseContext.handleError(ParseContext::SUMMARY_REGION_TOO_LARGE,
                             msg_fmt, keyword.location(), errors);
}

void keywordR(SummaryConfig::keyword_list& list,
              SummaryConfigContext&        context,
              const DeckKeyword&           deck_keyword,
              const FieldPropsManager&     field_props,
              const ParseContext&          parseContext,
              ErrorGuard&                  errors)
{
    const auto keyword = deck_keyword.name();
    if (is_region_to_region(keyword)) {
        keywordR2R(deck_keyword, field_props, parseContext, errors, context, list);
        return;
    }

    const auto region_name =
        establishRegionContext(keyword, deck_keyword.location(), field_props,
                               parseContext, errors,
                               context);

    if (! region_name.has_value()) {
        return;
    }

    const auto maxID = context.maxID(*region_name);

    auto regions = std::vector<int>{};

    // Region IDs exceeding the maximum possible ID (maximum of the declared
    // maximum region ID from keyword REGDIMS and the actual maximum region
    // ID in the region set) are ignored.  Missing region IDs get a summary
    // vector value of zero.

    if (! deck_keyword.empty() &&
        (deck_keyword.getDataRecord().getDataItem().data_size() > 0))
    {
        const auto& item = deck_keyword.getDataRecord().getDataItem();

        for (const auto& region_id : item.getData<int>()) {
            if (region_id <= maxID) {
                // Region_id is in range.  Include it.
                regions.push_back(region_id);
            }
            else {
                // Region_id is out of range.  Ignore it.
                const auto msg_fmt =
                    fmt::format("Problem with summary keyword {{keyword}}\n"
                                "In {{file}} line {{line}}\n"
                                "FIP region {} not present in "
                                "region set {} - ignored.",
                                region_id, *region_name);

                parseContext.handleError(ParseContext::SUMMARY_REGION_TOO_LARGE,
                                         msg_fmt, deck_keyword.location(), errors);
            }
        }
    }
    else {
        regions = context.activeRegions(*region_name);
    }

    auto param = SummaryConfigNode {
        keyword, SummaryConfigNode::Category::Region, deck_keyword.location()
    }
    .parameterType(parseKeywordType(EclIO::SummaryNode::normalise_region_keyword(keyword)))
    .fip_region   (region_name.value())
    .isUserDefined(is_udq(keyword));

    std::ranges::transform(regions, std::back_inserter(list),
                           [&param](const auto& region)
                           { return param.number(region); });
}

//! \brief Configure a region level vector for every region that exists.
//!
//! \details This is the bare-keyword form, for a request that did not come
//!   with a record of region IDs -- a meta keyword such as FLUXALL. It covers
//!   the whole of the region set, which is the only reading available when
//!   nobody named a region. A summary keyword without a region set suffix
//!   covers every region set, as a UDQ reads it that way.
void keywordR(SummaryConfig::keyword_list& list,
              SummaryConfigContext&        context,
              const std::string&           keyword,
              const KeywordLocation&       location,
              const FieldPropsManager&     field_props,
              const ParseContext&          parseContext,
              ErrorGuard&                  errors)
{
    auto keywords = std::vector { keyword };

    if ((keyword.size() <= 5) && ! is_udq(keyword)) {
        for (const auto& regSet : field_props.fip_regions()) {
            if ((regSet != "FIPNUM") && field_props.has_int(regSet)) {
                keywords.push_back(fmt::format("{:_<5}{}", keyword, regSet.substr(3, 3)));
            }
        }
    }

    for (const auto& kw : keywords) {
        const auto region_name =
            establishRegionContext(kw, location, field_props,
                                   parseContext, errors, context);

        if (! region_name.has_value()) {
            continue;
        }

        auto param = SummaryConfigNode {
            kw, SummaryConfigNode::Category::Region, location
        }
        .parameterType(parseKeywordType(EclIO::SummaryNode::normalise_region_keyword(kw)))
        .fip_region   (region_name.value())
        .isUserDefined(is_udq(kw));

        std::ranges::transform(context.activeRegions(*region_name),
                               std::back_inserter(list),
                               [&param](const auto& region)
                               { return param.number(region); });
    }
}

void keywordMISC(SummaryConfig::keyword_list& list,
                 const std::string& keyword,
                 KeywordLocation loc)
{
    const auto metaKw = meta_keywords();

    const auto pos = std::ranges::find_if(metaKw,
                                          [&keyword](const auto& meta)
                                          { return meta.first == keyword; });

    if (pos == metaKw.end()) {
        list.emplace_back(keyword, SummaryConfigNode::Category::Miscellaneous, std::move(loc));
    }
}

void keywordMISC(SummaryConfig::keyword_list& list,
                 const DeckKeyword& keyword)
{
    keywordMISC(list, keyword.name(), keyword.location());
}

void handleConnectionCell(const bool                   isGeomechWithFracturingRun,
                          const std::size_t            connCell,
                          SummaryConfigNode&           param,
                          ConnectionSet&               knownConns,
                          SummaryConfig::keyword_list& list,
                          SummaryConfig::keyword_list& extraFracturingVectors)
{
    const auto& [global_index_position, inserted] = knownConns.insert(connCell);

    if (! inserted) {
        return;
    }

    // New vector identified.
    list.push_back(param.number(static_cast<int>(*global_index_position) + 1));

    if (isGeomechWithFracturingRun) {
        constexpr auto NumExtraAllocatedGeomechConns = std::size_t{20};

        extraFracturingVectors.insert(extraFracturingVectors.end(),
                                      NumExtraAllocatedGeomechConns,
                                      param.number(-1));
    }
}

void connKeywordDefaultedConns(const bool                      isGeomechWithFracturingRun,
                               const SummaryConfigNode&        param0,
                               const Schedule&                 schedule,
                               const std::vector<std::string>& wellNames,
                               KnownWellConnections&           keywordWellConns,
                               SummaryConfig::keyword_list&    list,
                               SummaryConfig::keyword_list&    extraFracturingVectors)
{
    auto param = param0;

    const auto& possibleFutureConns = schedule.getPossibleFutureConnections();

    for (const auto& wellName : wellNames) {
        param.namedEntity(wellName);

        auto& knownConns = keywordWellConns.connections(wellName);

        if (auto wellPos = possibleFutureConns.find(wellName);
            wellPos != possibleFutureConns.end())
        {
            std::ranges::for_each(wellPos->second,
                                  [isGeomechWithFracturingRun, &knownConns, &param, &list, &extraFracturingVectors]
                                  (const int global_index)
                                  { handleConnectionCell(isGeomechWithFracturingRun, global_index, param,
                                                         knownConns, list, extraFracturingVectors); });
        }

        std::ranges::for_each(schedule.getWellatEnd(wellName).getConnections(),
                              [isGeomechWithFracturingRun, &knownConns, &param, &list, &extraFracturingVectors]
                              (const Connection& conn)
                              { handleConnectionCell(isGeomechWithFracturingRun, conn.global_index(), param,
                                                     knownConns, list, extraFracturingVectors); });
    }
}

void connKeywordSpecifiedConn(const SummaryConfigNode&        param0,
                              const int                       global_index,
                              const Schedule&                 schedule,
                              const std::vector<std::string>& wellNames,
                              KnownWellConnections&           keywordWellConns,
                              SummaryConfig::keyword_list&    list)
{
    auto param = param0;

    // We're processing a vector pertaining to a specific connection cell.
    // No need to allocate space for extra connections that might result
    // from fracturing processes.
    const auto isGeomechWithFracturingRun = false;
    auto extraFracturingVectors = SummaryConfig::keyword_list{};

    const auto& possibleFutureConns = schedule.getPossibleFutureConnections();

    for (const auto& wellName : wellNames) {
        const auto wellPos = possibleFutureConns.find(wellName);

        if (((wellPos != possibleFutureConns.end()) &&
             (wellPos->second.find(global_index) != wellPos->second.end())) ||
            schedule.back().wells(wellName).getConnections().hasGlobalIndex(global_index))
        {
            param.namedEntity(wellName);

            handleConnectionCell(isGeomechWithFracturingRun, global_index, param,
                                 keywordWellConns.connections(wellName),
                                 list, extraFracturingVectors);
        }
    }
}

void keywordLC(SummaryConfig::keyword_list& list,
               const ParseContext&          parseContext,
               ErrorGuard&                  errors,
               const DeckKeyword&           keyword,
               const Schedule&              schedule,
               const CellIndexMapper&       gridDims)
{
    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Connection, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    for (const auto& record : keyword) {
        const auto lgr_name = record.getItem(0).getTrimmedString(0);

        const auto well_pattern = record.getItem(1).defaultApplied(0)
            ? std::string { "*" }
            : record.getItem(1).getTrimmedString(0);

        const auto candidates = schedule.wellNames(well_pattern, schedule.size() - 1);

        if (candidates.empty()) {
            handleMissingWell(parseContext, errors, keyword.location(), well_pattern);
        }

        // I/J/K items (items 2,3,4): optional per-record connection coords.
        // When defaulted (wildcard — all connections), leave number_=INT_MIN.
        const bool has_ijk = !record.getItem(2).defaultApplied(0);

        int cell_index = std::numeric_limits<int>::min();
        if (has_ijk) {
            const auto i = static_cast<std::size_t>(record.getItem(2).get<int>(0) - 1);
            const auto j = static_cast<std::size_t>(record.getItem(3).get<int>(0) - 1);
            const auto k = static_cast<std::size_t>(record.getItem(4).get<int>(0) - 1);
            const auto dims = gridDims(lgr_name);
            if (dims.getNX() > 0) {
                cell_index = 1 + static_cast<int>(dims.getGlobalIndex(i, j, k));
            }
        }

        for (const auto& wname : candidates) {
            const auto& well = schedule.getWellatEnd(wname);
            if (well.get_lgr_well_tag() != lgr_name) {
                continue;
            }
            auto node = param.namedEntity(wname).lgr_name(lgr_name);
            if (has_ijk) {
                node.number(cell_index);
            }
            list.push_back(node);
        }
    }
}

void connectionKeyword(const bool                   isGeomechWithFracturingRun,
                       const DeckKeyword&           keyword,
                       const Schedule&              schedule,
                       const CellIndexMapper&       gridDims,
                       const ParseContext&          parseContext,
                       ErrorGuard&                  errors,
                       SummaryConfigContext&        context,
                       SummaryConfig::keyword_list& list,
                       SummaryConfig::keyword_list& extraFracturingVectors)
{
    if (is_connection_completion(keyword.name())) {
        keywordCL(list, parseContext, errors,
                  keyword, schedule, gridDims);

        return;
    }

    auto& uniqueVectors = context.wellConnsForConnVector(keyword.name());

    auto param = SummaryConfigNode {
        keyword.name(), SummaryConfigNode::Category::Connection, keyword.location()
    }
    .parameterType(parseKeywordType(keyword.name()))
    .isUserDefined(is_udq(keyword.name()));

    for (const auto& record : keyword) {
        const auto& wellitem = record.getItem(0);

        const auto well_names = wellitem.defaultApplied(0)
            ? schedule.wellNames()
            : schedule.wellNames(wellitem.getTrimmedString(0));

        if (well_names.empty()) {
            handleMissingWell(parseContext, errors, keyword.location(),
                              wellitem.getTrimmedString(0));
        }

        if (record.getItem(1).defaultApplied(0)) {
            // (I,J,K) coordinate tuple defaulted.  Match all connections.
            connKeywordDefaultedConns(isGeomechWithFracturingRun, param, schedule, well_names,
                                      uniqueVectors, list, extraFracturingVectors);
        }
        else {
            // (I,J,K) coordinate specified.  Match that connection for all
            // matching wells.
            const auto ijk = getijk(record);
            const auto ci  = static_cast<std::size_t>(ijk[0]);
            const auto cj  = static_cast<std::size_t>(ijk[1]);
            const auto ck  = static_cast<std::size_t>(ijk[2]);

            const auto globalDims = gridDims("");

            if ((globalDims.getNX() > 0)  &&
                (ci < globalDims.getNX()) &&
                (cj < globalDims.getNY()) &&
                (ck < globalDims.getNZ()))
            {
                connKeywordSpecifiedConn(param,
                                         globalDims.getGlobalIndex(ci, cj, ck),
                                         schedule, well_names, uniqueVectors, list);
            }
        }
    }
}

    bool isKnownSegmentKeyword(const DeckKeyword& keyword)
    {
        const auto& kw = keyword.name();

        if ((kw == "SUMMARY") || (kw == "SUMTHIN")) {
            return false;
        }

        if (kw[1] == 'U') {
            // User-defined quantity at segment level.  Unbounded set, so
            // assume this is well defined.
            return true;
        }

        const auto kw_whitelist = std::vector<const char*> {
            "SOFR" , "SOFRF", "SOFRS", "SOFT", "SOFV", "SOHF", "SOVIS",
            "SGFR" , "SGFRF", "SGFRS", "SGFT", "SGFV", "SGHF", "SGVIS",
            "SWFR" ,                   "SWFT", "SWFV", "SWHF", "SWVIS",
            "SGOR" , "SOGR" , "SWCT" , "SWGR" ,
            "SODEN", "SGDEN", "SWDEN", "SMDEN", "SDENM",
            "SPR"  , "SPRD" , "SPRDH", "SPRDF", "SPRDA",
        };

        return std::ranges::any_of(kw_whitelist,
                                   [&kw](const char* known)
                                   { return kw == known; })
            || is_in_set({ "STFR", "STFC" }, kw.substr(0, 4));
    }

    int maxNumWellSegments(const Well& well)
    {
        return well.isMultiSegment()
            ? well.getSegments().size() : 0;
    }

    void makeSegmentNodes(const int                    segID,
                          const DeckKeyword&           keyword,
                          const Well&                  well,
                          SummaryConfig::keyword_list& list)
    {
        if (!well.isMultiSegment()) {
            // Not an MSW.  Don't create summary vectors for segments.
            return;
        }

        auto param = SummaryConfigNode {
            keyword.name(), SummaryConfigNode::Category::Segment, keyword.location()
        }
        .namedEntity(well.name())
        .parameterType(parseKeywordType(keyword.name()))
        .isUserDefined(is_udq(keyword.name()));

        if (segID < 1) {
            // Segment number defaulted.  Allocate a summary vector for each
            // segment.
            const auto nSeg = maxNumWellSegments(well);

            for (auto segNumber = 0*nSeg; segNumber < nSeg; ++segNumber) {
                list.push_back(param.number(segNumber + 1));
            }
        }
        else {
            // Segment number specified.  Allocate single summary vector for
            // that segment number.
            list.push_back(param.number(segID));
        }
    }

    void keywordSNoRecords(const DeckKeyword&           keyword,
                           const Schedule&              schedule,
                           SummaryConfig::keyword_list& list)
    {
        // No keyword records.  Allocate summary vectors for all
        // segments in all wells at all times.
        //
        // Expected format:
        //
        //   SGFR
        //   / -- All segments in all MS wells at all times.

        const auto segID = -1;

        for (const auto& wellPtrPair : schedule.back().wells) {
            makeSegmentNodes(segID, keyword, *wellPtrPair.second, list);
        }
    }

    void keywordSWithRecords(const ParseContext&          parseContext,
                             ErrorGuard&                  errors,
                             const DeckKeyword&           keyword,
                             const Schedule&              schedule,
                             SummaryConfig::keyword_list& list)
    {
        // Keyword has explicit records.  Process those and create
        // segment-related summary vectors for those wells/segments
        // that match the description.
        //
        // Expected formats:
        //
        //   SOFR
        //     'W1'   1 /
        //     'W1'  10 /
        //     'W3'     / -- All segments
        //   /
        //
        //   SPR
        //     1*   2 / -- Segment 2 in all multi-segmented wells
        //   /

        for (const auto& record : keyword) {
            const auto& wellitem = record.getItem(0);
            const auto& well_names = wellitem.defaultApplied(0)
                ? schedule.wellNames()
                : schedule.wellNames(wellitem.getTrimmedString(0));

            if (well_names.empty()) {
                handleMissingWell(parseContext, errors, keyword.location(),
                                  wellitem.getTrimmedString(0));
            }

            // Negative 1 (< 0) if segment ID defaulted.  Defaulted
            // segment number in record implies all segments.
            const auto segID = record.getItem(1).defaultApplied(0)
                ? -1 : record.getItem(1).get<int>(0);

            for (const auto& well_name : well_names) {
                makeSegmentNodes(segID, keyword, schedule.back().wells(well_name), list);
            }
        }
    }

    void keywordS(SummaryConfig::keyword_list& list,
                  const ParseContext&          parseContext,
                  ErrorGuard&                  errors,
                  const DeckKeyword&           keyword,
                  const Schedule&              schedule)
    {
        // Generate SMSPEC nodes for SUMMARY keywords of the form
        //
        //   SOFR
        //     'W1'   1 /
        //     'W1'  10 /
        //     'W3'     / -- All segments
        //   /
        //
        //   SPR
        //     1*   2 / -- Segment 2 in all multi-segmented wells
        //   /
        //
        //   SGFR
        //   / -- All segments in all MS wells at all times.

        if (! isKnownSegmentKeyword(keyword)) {
            // Ignore keywords that have not been explicitly white-listed
            // for treatment as segment summary vectors.
            return;
        }

        if (! keyword.empty()) {
            // Keyword with explicit records.  Handle as alternatives SOFR
            // and SPR above
            keywordSWithRecords(parseContext, errors,
                                keyword, schedule, list);
        }
        else {
            // Keyword with no explicit records.  Handle as alternative SGFR
            // above.
            keywordSNoRecords(keyword, schedule, list);
        }
    }

    std::string to_string(const SummaryConfigNode::Category cat)
    {
        switch (cat) {
        case SummaryConfigNode::Category::Aquifer:       return "Aquifer";
        case SummaryConfigNode::Category::Well:          return "Well";
        case SummaryConfigNode::Category::Group:         return "Group";
        case SummaryConfigNode::Category::Field:         return "Field";
        case SummaryConfigNode::Category::Region:        return "Region";
        case SummaryConfigNode::Category::Block:         return "Block";
        case SummaryConfigNode::Category::Connection:    return "Connection";
        case SummaryConfigNode::Category::Completion:    return "Completion";
        case SummaryConfigNode::Category::Segment:       return "Segment";
        case SummaryConfigNode::Category::Node:          return "Node";
        case SummaryConfigNode::Category::Miscellaneous: return "Miscellaneous";
        }

        throw std::invalid_argument {
            "Unhandled Summary Parameter Category '"
            + std::to_string(static_cast<int>(cat)) + '\''
        };
    }

    void check_udq(const KeywordLocation& location,
                   const Schedule&        schedule,
                   const ParseContext&    parseContext,
                   ErrorGuard&            errors)
    {
        if (! is_udq(location.keyword)) {
            // Nothing to do
            return;
        }

        const auto& udq = schedule.getUDQConfig(schedule.size() - 1);

        if (!udq.has_keyword(location.keyword)) {
            std::string msg = "Summary output requested for UDQ {keyword}\n"
                              "In {file} line {line}\n"
                              "No definition for this UDQ found in the SCHEDULE section";
            parseContext.handleError(ParseContext::SUMMARY_UNDEFINED_UDQ, msg, location, errors);
            return;
        }

        if (!udq.has_unit(location.keyword)) {
            std::string msg = "Summary output requested for UDQ {keyword}\n"
                              "In {file} line {line}\n"
                              "No unit defined in the SCHEDULE section for {keyword}";
            parseContext.handleError(ParseContext::SUMMARY_UDQ_MISSING_UNIT, msg, location, errors);
        }
    }

void handleKW(const std::vector<std::string>& node_names,
              const std::vector<std::string>& node_names_with_wells,
              const std::vector<int>&         analyticAquiferIDs,
              const std::vector<int>&         numericAquiferIDs,
              const bool                      isGeomechWithFracturingRun,
              const DeckKeyword&              keyword,
              const Schedule&                 schedule,
              const FieldPropsManager&        field_props,
              const CellIndexMapper&          gridDims,
              const ParseContext&             parseContext,
              ErrorGuard&                     errors,
              SummaryConfigContext&           context,
              SummaryConfig::keyword_list&    list,
              SummaryConfig::keyword_list&    extraFracturingVectors,
              const bool                      excludeFieldFromGroupKw = true)
{
    using Cat = SummaryConfigNode::Category;

    check_udq(keyword.location(), schedule, parseContext, errors);

    if (is_unsupported_compositional(keyword.name())) {
        OpmLog::warning(OpmInputError::format("Unhandled summary keyword {keyword}\n"
                                              "In {file} line {line}", keyword.location()));
        return;
    }

    const auto cat = parseKeywordCategory(keyword.name());
    switch (cat) {
    case Cat::Well:
        if (keyword.name().front() == 'L') {
            keywordLW(list, parseContext, errors, keyword, schedule);
        }
        else {
            keywordW(list, parseContext, errors, keyword, schedule);
        }
        break;

    case Cat::Group:
        keywordG(list, parseContext, errors, keyword, schedule,
                 excludeFieldFromGroupKw);
        break;

    case Cat::Field:
        keywordF(list, keyword);
        break;

    case Cat::Block:
        if (keyword.name()[0] == 'L') {
            keywordLB(list, keyword, gridDims);
        }
        else {
            keywordB(list, keyword, gridDims);
        }
        break;

    case Cat::Region:
        keywordR(list, context, keyword, field_props, parseContext, errors);
        break;

    case Cat::Connection:
        if (keyword.name().front() == 'L') {
            keywordLC(list, parseContext, errors, keyword, schedule, gridDims);
        }
        else {
            connectionKeyword(isGeomechWithFracturingRun, keyword, schedule, gridDims,
                              parseContext, errors, context,
                              list, extraFracturingVectors);
        }
        break;

    case Cat::Completion:
        if (is_well_completion(keyword.name())) {
            keywordWL(list, parseContext, errors, keyword, schedule);
        }
        else {
            keywordCL(list, parseContext, errors, keyword, schedule, gridDims);
        }
        break;

    case Cat::Segment:
        keywordS(list, parseContext, errors, keyword, schedule);
        break;

    case Cat::Node:
        if (is_node_keyword_with_wells(keyword.name())) {
            keyword_node(list, node_names_with_wells, parseContext, errors, keyword);
        } else {
            keyword_node(list, node_names, parseContext, errors, keyword);
        }
        break;

    case Cat::Aquifer:
        keywordAquifer(list, analyticAquiferIDs, numericAquiferIDs, parseContext, errors, keyword);
        break;

    case Cat::Miscellaneous:
        keywordMISC(list, keyword);
        break;

    default: {
        const auto msg_fmt = fmt::format("Summary output keyword {{keyword}} of "
                                         "type {} is not supported\n"
                                         "In {{file}} line {{line}}",
                                         to_string(cat));

        parseContext.handleError(ParseContext::SUMMARY_UNHANDLED_KEYWORD,
                                 msg_fmt, keyword.location(), errors);
    }
        break;
    }
}

void handleKW(SummaryConfig::keyword_list& list,
              const std::string&           keyword,
              const std::vector<int>&      analyticAquiferIDs,
              const std::vector<int>&      numericAquiferIDs,
              const KeywordLocation&       location,
              const Schedule&              schedule,
              const ParseContext&          /* parseContext */,
              ErrorGuard&                  /* errors */)
{
    if (is_udq(keyword)) {
        throw std::logic_error {
            "UDQ keywords not handleded when expanding alias list"
        };
    }

    using Cat = SummaryConfigNode::Category;
    const auto cat = parseKeywordCategory(keyword);

    switch (cat) {
    case Cat::Well:
        keywordW(list, keyword, location, schedule);
        break;

    case Cat::Group:
        keywordG(list, keyword, location, schedule);
        break;

    case Cat::Field:
        keywordF(list, keyword, location);
        break;

    case Cat::Aquifer:
        keywordAquifer(list, keyword, analyticAquiferIDs,
                       numericAquiferIDs, location);
        break;

    case Cat::Miscellaneous:
        keywordMISC(list, keyword, location);
        break;

    default:
        throw std::logic_error {
            fmt::format("Keyword type {} is not supported in alias "
                        "lists.  Internal error handling keyword {}",
                        to_string(cat), keyword)
        };
    }
}

//! \brief Interpret a deck expression's argument as a positive integer.
std::optional<std::size_t> parsePositiveInt(const std::string& arg)
{
    const auto text = trim_copy(arg);

    auto value = 0UL;
    const auto* end = text.data() + text.size();
    const auto res = std::from_chars(text.data(), end, value);

    if ((res.ec != std::errc{}) || (res.ptr != end) || (value == 0)) {
        return std::nullopt;
    }

    return { static_cast<std::size_t>(value) };
}

//! \brief The global cell index, one based, of a cell named by I, J and K.
//!
//! \return Nothing if the triplet does not parse or falls outside the grid.
std::optional<int> fluxallCellIndex(const CellIndexMapper& gridDims,
                                    const std::string&     iArg,
                                    const std::string&     jArg,
                                    const std::string&     kArg)
{
    const auto i = parsePositiveInt(iArg);
    const auto j = parsePositiveInt(jArg);
    const auto k = parsePositiveInt(kArg);

    if (!i.has_value() || !j.has_value() || !k.has_value()) {
        return std::nullopt;
    }

    const auto dims = gridDims("");

    if ((dims.getNX() == 0) ||
        (*i > dims.getNX()) || (*j > dims.getNY()) || (*k > dims.getNZ()))
    {
        return std::nullopt;
    }

    return { 1 + static_cast<int>(dims.getGlobalIndex(*i - 1, *j - 1, *k - 1)) };
}

//! \brief Configure a single summary vector that a deck expression named in
//!   full.
//!
//! \details Block, connection, segment and node quantities cannot be expanded
//!   from a keyword, because the keyword says nothing about which cell, well
//!   or node is meant. When an expression does name one outright, though --
//!
//!     BPR 10 10 3 > 250 /
//!     SPR 'P1' 12 < 100 /
//!
//!   -- that is a complete request, and one FLUXALL can honour.
//!
//! \return Whether the named object was recognised and the vector configured.
bool fluxallNamedObject(SummaryConfig::keyword_list&    list,
                        const RequisiteSummaryVector&   vector,
                        const KeywordLocation&          location,
                        const std::vector<std::string>& node_names,
                        const std::vector<std::string>& node_names_with_wells,
                        const Schedule&                 schedule,
                        const CellIndexMapper&          gridDims)
{
    using Cat = SummaryConfigNode::Category;

    const auto cat = parseKeywordCategory(vector.keyword);
    const auto& args = vector.arguments;

    auto param = SummaryConfigNode { vector.keyword, cat, location }
        .parameterType(parseKeywordType(vector.keyword))
        .isUserDefined(is_udq(vector.keyword));

    switch (cat) {
    case Cat::Block: {
        // BPR 10 10 3
        if (args.size() != 3) { return false; }

        const auto cell = fluxallCellIndex(gridDims, args[0], args[1], args[2]);
        if (! cell.has_value()) { return false; }

        list.push_back(param.number(*cell));
        return true;
    }

    case Cat::Connection: {
        // COPR 'P1' 10 10 3
        if (args.size() != 4) { return false; }

        const auto& well = args.front();
        if (! schedule.back().wells.has(well)) { return false; }

        const auto cell = fluxallCellIndex(gridDims, args[1], args[2], args[3]);
        if (! cell.has_value()) { return false; }

        // A connection vector for a cell the well does not perforate would
        // never hold anything. One an ACTIONX may open counts, though.
        const auto global_index = *cell - 1;
        const auto& futureConns = schedule.getPossibleFutureConnections();
        const auto futurePos = futureConns.find(well);

        if (((futurePos == futureConns.end()) ||
             ! futurePos->second.contains(global_index)) &&
            ! schedule.back().wells(well).getConnections()
            .hasGlobalIndex(static_cast<std::size_t>(global_index)))
        {
            return false;
        }

        list.push_back(param.namedEntity(well).number(*cell));
        return true;
    }

    case Cat::Segment: {
        // SPR 'P1' 12
        if (args.size() != 2) { return false; }

        const auto& well = args.front();
        if (! schedule.back().wells.has(well)) { return false; }

        const auto& w = schedule.getWellatEnd(well);
        if (! w.isMultiSegment()) { return false; }

        // Segment numbers are identifiers, not positions.
        const auto segment = parsePositiveInt(args.back());
        if (! segment.has_value() ||
            (*segment > static_cast<std::size_t>(std::numeric_limits<int>::max())) ||
            (w.getSegments().segmentNumberToIndex(static_cast<int>(*segment)) < 0))
        {
            return false;
        }

        list.push_back(param.namedEntity(well).number(static_cast<int>(*segment)));
        return true;
    }

    case Cat::Node: {
        // GPR 'MANI-B'
        if (args.size() != 1) { return false; }

        const auto& names = is_node_keyword_with_wells(vector.keyword)
            ? node_names_with_wells : node_names;

        if (std::ranges::find(names, args.front()) == names.end()) {
            return false;
        }

        list.push_back(param.namedEntity(args.front()));
        return true;
    }

    default:
        return false;
    }
}

//! \brief Expand the FLUXALL meta keyword.
//!
//! \details Unlike ALL and its relatives, FLUXALL does not stand for a fixed
//!   list: what it asks for is read off the deck's own UDQ and ACTIONX
//!   expressions. The requirements come back as bare keywords, so each one is
//!   expanded over every object it can apply to. That is deliberately
//!   generous -- an expression that mentions WBHP will be evaluated against
//!   whichever well the ACTIONX matches, and which well that is cannot be
//!   known until the run gets there.
//!
//!   Block, connection, segment and node quantities cannot be expanded that
//!   way: covering every cell or every segment in the model is not a service
//!   anybody wants. For those, FLUXALL falls back on the expressions that
//!   name their object outright, which is the only place the information
//!   exists. Whatever is left over is reported rather than dropped quietly.
void handleFLUXALL(SummaryConfig::keyword_list&    list,
                   const KeywordLocation&          fluxall_location,
                   const std::vector<int>&         analyticAquiferIDs,
                   const std::vector<int>&         numericAquiferIDs,
                   const std::vector<std::string>& node_names,
                   const std::vector<std::string>& node_names_with_wells,
                   const Schedule&                 schedule,
                   const FieldPropsManager&        field_props,
                   const CellIndexMapper&          gridDims,
                   SummaryConfigContext&           context,
                   const ParseContext&             parseContext,
                   ErrorGuard&                     errors)
{
    using Cat = SummaryConfigNode::Category;

    const auto named = deckNamedSummaryVectors(schedule);
    const auto& udqConfig = schedule.getUDQConfig(schedule.size() - 1);

    auto unexpanded = std::vector<std::string>{};
    auto unrecognised = std::vector<std::string>{};
    auto regionPairs = std::vector<std::string>{};
    auto undefined = std::vector<std::string>{};
    auto unitless = std::vector<std::string>{};

    for (const auto& keyword : FLUXALL_keywords(schedule)) {
        if (is_udq(keyword)) {
            if (! udqConfig.has_keyword(keyword)) {
                // A user defined quantity the SCHEDULE section never defines
                // cannot be reported. Something refers to it, though, so this
                // is worth saying out loud.
                undefined.push_back(keyword);
                continue;
            }

            if (! udqConfig.has_unit(keyword)) {
                // A missing UNITS entry is no reason to withhold the vector.
                // The summary writer has always emitted an empty unit string
                // for a UDQ that has none, and a deck naming this quantity in
                // its SUMMARY section outright would get the vector too.
                unitless.push_back(keyword);
            }
        }

        auto location = fluxall_location;
        location.keyword = fmt::format("FLUXALL/{}", keyword);

        switch (parseKeywordCategory(keyword)) {
        case Cat::Well:
            keywordW(list, keyword, location, schedule);
            break;

        case Cat::Group:
            // UDQs and ACTIONX conditions may name FIELD as a group.
            keywordG(list, keyword, location, schedule,
                     /* excludeFieldFromGroupKw = */ false);

            // They may also name a well list, e.g., GGPR '*GP_T1'.
            requisiteWellListGroupVectors(list, named, keyword, location,
                                          parseContext, errors, schedule,
                                          /* warnUnknownList = */ true);
            break;

        case Cat::Field:
            keywordF(list, keyword, location);
            break;

        case Cat::Region:
            if (is_region_to_region(keyword)) {
                // Neither UDQs nor ACTIONX read a region pair, and the full
                // cross product of the region set is not wanted either.
                regionPairs.push_back(keyword);
                break;
            }

            keywordR(list, context, keyword, location,
                     field_props, parseContext, errors);
            break;

        case Cat::Aquifer:
            keywordAquifer(list, keyword, analyticAquiferIDs,
                           numericAquiferIDs, location);
            break;

        case Cat::Miscellaneous:
            keywordMISC(list, keyword, location);
            break;

        default: {
            // Block, connection, completion, segment and node vectors name an
            // object that the keyword alone does not identify. Take those the
            // deck's expressions spelled out in full, and say so if that left
            // the keyword with nothing, or a named object does not exist.
            auto vec = named.lower_bound({keyword, {}});

            if ((vec == named.end()) || (vec->keyword != keyword)) {
                unexpanded.push_back(keyword);
                break;
            }

            for (; (vec != named.end()) && (vec->keyword == keyword); ++vec) {
                if (! fluxallNamedObject(list, *vec, location, node_names,
                                         node_names_with_wells, schedule, gridDims))
                {
                    unrecognised.push_back(fmt::format("{} {}", keyword,
                                                       fmt::join(vec->arguments, " ")));
                }
            }
        }
            break;
        }
    }

    if (! undefined.empty()) {
        OpmLog::warning(OpmInputError::format
                        (fmt::format("FLUXALL cannot report {} user defined "
                                     "quantit(y/ies) in {{file}} line {{line}}, "
                                     "because the SCHEDULE section gives them "
                                     "no definition:\n  {}",
                                     undefined.size(),
                                     fmt::join(undefined, ", ")),
                         fluxall_location));
    }

    if (! unitless.empty()) {
        OpmLog::info(OpmInputError::format
                     (fmt::format("FLUXALL is reporting {} user defined "
                                  "quantit(y/ies) with no unit, from {{file}} "
                                  "line {{line}}, the SCHEDULE section giving "
                                  "them no UNITS entry:\n  {}",
                                  unitless.size(),
                                  fmt::join(unitless, ", ")),
                      fluxall_location));
    }

    if (! unrecognised.empty()) {
        OpmLog::warning(OpmInputError::format
                        (fmt::format("FLUXALL cannot report {} summary "
                                     "vector(s) in {{file}} line {{line}}, "
                                     "because the object they name does not "
                                     "exist or is not recognised:\n  {}",
                                     unrecognised.size(),
                                     fmt::join(unrecognised, "\n  ")),
                         fluxall_location));
    }

    if (! regionPairs.empty()) {
        OpmLog::warning(OpmInputError::format
                        (fmt::format("FLUXALL does not report the region to "
                                     "region keyword(s) {} in {{file}} line "
                                     "{{line}}. Request the region pairs "
                                     "explicitly, if a reduced run needs them.",
                                     fmt::join(regionPairs, ", ")),
                         fluxall_location));
    }

    if (unexpanded.empty()) {
        return;
    }

    OpmLog::warning(OpmInputError::format
                    (fmt::format("FLUXALL cannot expand {} keyword(s) in "
                                 "{{file}} line {{line}}, because nothing says "
                                 "which object they apply to:\n  {}\n"
                                 "Name the object in the expression, or request "
                                 "these vectors explicitly, if a reduced run "
                                 "needs them.",
                                 unexpanded.size(),
                                 fmt::join(unexpanded, ", ")),
                     fluxall_location));
}

void uniq(SummaryConfig::keyword_list& vec)
{
    if (vec.empty()) {
        return;
    }

    std::ranges::sort(vec);
    vec.erase(std::unique(vec.begin(), vec.end()), vec.end());

    // This is a desperate hack to ensure that the ROEW keywords come after
    // WOPT keywords, to ensure that the WOPT keywords have been fully
    // evaluated in the SummaryState when we evaluate the ROEW keywords.
    std::size_t tail_index = vec.size() - 1;
    std::size_t item_index = 0;
    while (true) {
        if (item_index >= tail_index) {
            break;
        }

        auto& node = vec[item_index];
        if (node.keyword().rfind("ROEW", 0) == 0) {
            std::swap(node, vec[tail_index]);
            --tail_index;
        }

        ++item_index;
    }
}

} // Anonymous namespace

// =====================================================================

SummaryConfigNode::Type parseKeywordType(std::string keyword)
{
    if (parseKeywordCategory(keyword) == SummaryConfigNode::Category::Region) {
        keyword = EclIO::SummaryNode::normalise_region_keyword(keyword);
    }

    if (is_well_completion(keyword)) {
        keyword.pop_back();
    }

    if (is_connection_completion(keyword)) {
        keyword.pop_back();
    }

    if (is_rate(keyword)) { return SummaryConfigNode::Type::Rate; }
    if (is_total(keyword)) { return SummaryConfigNode::Type::Total; }
    if (is_ratio(keyword)) { return SummaryConfigNode::Type::Ratio; }
    if (is_pressure(keyword)) { return SummaryConfigNode::Type::Pressure; }
    if (is_count(keyword)) { return SummaryConfigNode::Type::Count; }
    if (is_control_mode(keyword)) { return SummaryConfigNode::Type::Mode; }
    if (is_prod_index(keyword)) { return SummaryConfigNode::Type::ProdIndex; }

    return SummaryConfigNode::Type::Undefined;
}

SummaryConfigNode::Category parseKeywordCategory(const std::string& keyword)
{
    using Cat = SummaryConfigNode::Category;

    if (is_special(keyword)) { return Cat::Miscellaneous; }

    switch (keyword[0]) {
    case 'A': if (is_aquifer(keyword)) return Cat::Aquifer; break;
    case 'W': return distinguish_well_from_completion(keyword);
    case 'G': return distinguish_group_from_node(keyword);
    case 'F': return Cat::Field;
    case 'C': return distinguish_connection_from_completion(keyword);
    case 'R': return Cat::Region;
    case 'B': return Cat::Block;
    case 'S': return Cat::Segment;
    case 'N': return Cat::Node;
    case 'L':
        if (keyword.size() >= 2) {
            switch (keyword[1]) {
            case 'W': return distinguish_well_from_completion(keyword);
            case 'C': return distinguish_connection_from_completion(keyword);
            case 'B': return Cat::Block;
            default:  break;
            }
        }
        return Cat::Miscellaneous;
    }

    // TCPU, MLINEARS, NEWTON, &c
    return Cat::Miscellaneous;
}

SummaryConfigNode::SummaryConfigNode(std::string     keyword,
                                     const Category  cat,
                                     KeywordLocation loc_arg)
    : keyword_ (std::move(keyword))
    , category_(cat)
    , loc      (std::move(loc_arg))
{}

SummaryConfigNode SummaryConfigNode::serializationTestObject()
{
    SummaryConfigNode result;
    result.keyword_ = "test1";
    result.category_ = Category::Region;
    result.loc = KeywordLocation::serializationTestObject();
    result.type_ = Type::Pressure;
    result.name_ = "test2";
    result.number_ = 2;
    result.userDefined_ = true;
    result.lgr_name_ = std::string{ "LGR1" };

    return result;
}

SummaryConfigNode& SummaryConfigNode::fip_region(const std::string& fip_region)
{
    this->fip_region_ = fip_region;
    return *this;
}

SummaryConfigNode& SummaryConfigNode::parameterType(const Type type)
{
    this->type_ = type;
    return *this;
}

SummaryConfigNode& SummaryConfigNode::namedEntity(std::string name)
{
    this->name_ = std::move(name);
    return *this;
}

SummaryConfigNode& SummaryConfigNode::number(const int num)
{
    this->number_ = num;
    return *this;
}

SummaryConfigNode& SummaryConfigNode::isUserDefined(const bool userDefined)
{
    this->userDefined_ = userDefined;
    return *this;
}

std::string SummaryConfigNode::uniqueNodeKey() const
{
    switch (this->category()) {
    case SummaryConfigNode::Category::Well: [[fallthrough]];
    case SummaryConfigNode::Category::Node: [[fallthrough]];
    case SummaryConfigNode::Category::Group:
        return this->keyword() + ':' + this->namedEntity();

    case SummaryConfigNode::Category::Field: [[fallthrough]];
    case SummaryConfigNode::Category::Miscellaneous:
        return this->keyword();

    case SummaryConfigNode::Category::Aquifer: [[fallthrough]];
    case SummaryConfigNode::Category::Region: [[fallthrough]];
    case SummaryConfigNode::Category::Block:
        return this->keyword() + ':' + std::to_string(this->number());

    case SummaryConfigNode::Category::Connection: [[fallthrough]];
    case SummaryConfigNode::Category::Completion: [[fallthrough]];
    case SummaryConfigNode::Category::Segment:
        return this->keyword() + ':' + this->namedEntity() + ':' + std::to_string(this->number());
    }

    throw std::invalid_argument {
        "Unhandled Summary Parameter Category '"
        + to_string(this->category()) + '\''
    };
}

bool operator==(const SummaryConfigNode& lhs, const SummaryConfigNode& rhs)
{
    if (lhs.keyword() != rhs.keyword()) {
        return false;
    }

    assert (lhs.category() == rhs.category());

    switch (lhs.category()) {
    case SummaryConfigNode::Category::Field:
    case SummaryConfigNode::Category::Miscellaneous:
        // Fully identified by keyword.
        return true;

    case SummaryConfigNode::Category::Well:
    case SummaryConfigNode::Category::Node:
    case SummaryConfigNode::Category::Group:
        // Equal if associated to same named entity and same LGR (if any).
        return (lhs.namedEntity() == rhs.namedEntity())
            && (lhs.lgr_name()    == rhs.lgr_name());

    case SummaryConfigNode::Category::Aquifer:
    case SummaryConfigNode::Category::Region:
    case SummaryConfigNode::Category::Block:
        // Equal if associated to same numeric entity and same LGR (if any).
        return (lhs.number()   == rhs.number())
            && (lhs.lgr_name() == rhs.lgr_name());

    case SummaryConfigNode::Category::Connection:
    case SummaryConfigNode::Category::Completion:
    case SummaryConfigNode::Category::Segment:
        // Equal if associated to same numeric sub-entity of
        // same named entity and same LGR (if any).
        return (lhs.namedEntity() == rhs.namedEntity())
            && (lhs.number()      == rhs.number())
            && (lhs.lgr_name()    == rhs.lgr_name());
    }

    return false;
}

bool operator<(const SummaryConfigNode& lhs, const SummaryConfigNode& rhs)
{
    if (lhs.keyword() < rhs.keyword()) { return true; }
    if (rhs.keyword() < lhs.keyword()) { return false; }

    // If we get here, the keywords in 'lhs' and 'rhs' are equal.

    switch (lhs.category()) {
    case SummaryConfigNode::Category::Field:
    case SummaryConfigNode::Category::Miscellaneous:
        // Fully identified by keyword.  Return false for equal keywords.
        return false;

    case SummaryConfigNode::Category::Well:
    case SummaryConfigNode::Category::Node:
    case SummaryConfigNode::Category::Group:
        // Sort by LGR identity first (nullopt < any value groups global vectors
        // ahead of per-LGR vectors), then by named entity.
        return std::make_tuple(lhs.lgr_name(), lhs.namedEntity())
            <  std::make_tuple(rhs.lgr_name(), rhs.namedEntity());

    case SummaryConfigNode::Category::Aquifer:
    case SummaryConfigNode::Category::Region:
    case SummaryConfigNode::Category::Block:
        // Sort by LGR identity first (nullopt < any value groups global vectors
        // ahead of per-LGR vectors), then by numeric entity.
        return std::make_tuple(lhs.lgr_name(), lhs.number())
            <  std::make_tuple(rhs.lgr_name(), rhs.number());

    case SummaryConfigNode::Category::Connection:
    case SummaryConfigNode::Category::Completion:
    case SummaryConfigNode::Category::Segment:
        // Sort by LGR identity first, then named entity, then numeric ID.
        return std::make_tuple(lhs.lgr_name(), lhs.namedEntity(), lhs.number())
            <  std::make_tuple(rhs.lgr_name(), rhs.namedEntity(), rhs.number());
    }

    throw std::invalid_argument {
        fmt::format("Unhandled summary parameter category '{}'",
                    to_string(lhs.category()))
    };
}

// =====================================================================

SummaryConfig::SummaryConfig(const Deck&              deck,
                             const Schedule&          schedule,
                             const FieldPropsManager& field_props,
                             const AquiferConfig&     aquiferConfig,
                             const ParseContext&      parseContext,
                             ErrorGuard&              errors,
                             CellIndexMapper          gridDims)
{
    try {
        const auto section = SUMMARYSection { deck };

        auto context = SummaryConfigContext {
            declaredMaxRegionID(Runspec { deck })
        };

        const bool node_names_needed = need_node_names(section);
        const auto node_names = node_names_needed
            ? collect_node_names(schedule)
            : std::vector<std::string> {};

        const auto node_names_with_wells = node_names_needed
            ? collect_node_names(schedule, /*with_wells=*/true)
            : std::vector<std::string> {};

        const auto analyticAquifers = analyticAquiferIDs(aquiferConfig);
        const auto numericAquifers = numericAquiferIDs(aquiferConfig);
        const auto isGeomechWithFracturingRun = [rspec = Runspec { deck }]()
        {
            return rspec.mech() && rspec.frac();
        }();

        for (const auto& kw : section) {
            if (is_processing_instruction(kw.name())) {
                handleProcessingInstruction(kw.name());
            }
            else if (kw.name() == "FLUXALL") {
                // A meta keyword, expanded below once every explicit request
                // has been seen. Left to itself it would read as a field level
                // vector by its leading F.
                continue;
            }
            else {
                handleKW(node_names, node_names_with_wells,
                         analyticAquifers, numericAquifers,
                         isGeomechWithFracturingRun,
                         kw, schedule, field_props, gridDims,
                         parseContext, errors, context,
                         this->m_keywords, this->extraFracturingVectors_);
            }
        }

        for (const auto& [meta_keyword, kw_list] : meta_keywords()) {
            if (! section.hasKeyword(meta_keyword)) {
                // 'Meta_keyword'--e.g., PERFORMA or ALL--is not present in
                // the SUMMARY section.  Nothing to do.
                continue;
            }

            auto location = section.getKeyword(meta_keyword).location();

            for (const auto& kw : kw_list()) {
                if (this->hasKeyword(kw)) {
                    // 'Kw' is already configured through an explicit
                    // request.  Ignore the implicit request in
                    // 'meta_keyword'.
                    continue;
                }

                location.keyword = fmt::format("{}/{}", meta_keyword, kw);

                handleKW(this->m_keywords, kw,
                         analyticAquifers, numericAquifers,
                         location, schedule, parseContext, errors);
            }
        }

        if (section.hasKeyword("FLUXALL")) {
            handleFLUXALL(this->m_keywords,
                          section.getKeyword("FLUXALL").location(),
                          analyticAquifers, numericAquifers,
                          node_names, node_names_with_wells,
                          schedule, field_props, gridDims, context,
                          parseContext, errors);
        }

        uniq(this->m_keywords);

        for (const auto& kw : this->m_keywords) {
            this->short_keywords.insert(kw.keyword());
            this->summary_keywords.insert(kw.uniqueNodeKey());
        }
    }
    catch (const OpmInputError& opm_error) {
        throw;
    }
    catch (const std::exception& std_error) {
        OpmLog::error(fmt::format("An error occurred while configuring "
                                  "the summary properties\n"
                                  "Internal error: {}", std_error.what()));
        throw;
    }
}

SummaryConfig::SummaryConfig(const Deck&              deck,
                             const Schedule&          schedule,
                             const FieldPropsManager& field_props,
                             const AquiferConfig&     aquiferConfig,
                             const ParseContext&      parseContext,
                             ErrorGuard&              errors)
    : SummaryConfig { deck, schedule, field_props,
                      aquiferConfig, parseContext,
                      errors, makeGlobalCellIndexMapper(GridDims(deck)) }
{}

template <typename T>
SummaryConfig::SummaryConfig(const Deck&              deck,
                             const Schedule&          schedule,
                             const FieldPropsManager& field_props,
                             const AquiferConfig&     aquiferConfig,
                             const ParseContext&      parseContext,
                             T&&                      errors)
    : SummaryConfig { deck, schedule, field_props, aquiferConfig, parseContext, errors }
{}

SummaryConfig::SummaryConfig(const Deck&              deck,
                             const Schedule&          schedule,
                             const FieldPropsManager& field_props,
                             const AquiferConfig&     aquiferConfig)
    : SummaryConfig { deck, schedule, field_props, aquiferConfig,
                      ParseContext{}, ErrorGuard{} }
{}

SummaryConfig::SummaryConfig(const keyword_list&          keywords,
                             const std::set<std::string>& shortKwds,
                             const std::set<std::string>& smryKwds)
    : m_keywords       { keywords }
    , short_keywords   { shortKwds }
    , summary_keywords { smryKwds }
{}

SummaryConfig SummaryConfig::serializationTestObject()
{
    SummaryConfig result{};

    result.m_keywords = { SummaryConfigNode::serializationTestObject() };
    result.extraFracturingVectors_ = { SummaryConfigNode::serializationTestObject() };
    result.short_keywords = {"test1"};
    result.summary_keywords = {"test2"};
    result.noSumLgr_ = true;

    return result;
}

SummaryConfig& SummaryConfig::merge(const SummaryConfig& other)
{
    this->m_keywords.insert(this->m_keywords.end(),
                            other.m_keywords.begin(),
                            other.m_keywords.end());

    this->extraFracturingVectors_.insert(this->extraFracturingVectors_.end(),
                                         other.extraFracturingVectors_.begin(),
                                         other.extraFracturingVectors_.end());

    uniq(this->m_keywords);

    // Note: We *intentionally* don't call uniq(extraFracturingVectors_)
    // here.  All extra fracturing vectors have .number == -1 and would
    // collapse down to a single node for each distinct vector in uniq().
    // That defeats the purpose of preallocating a set of partially complete
    // nodes for subsequent dynamic use.  Instead we disgruntlingly accept
    // that merge() will (typically) expand the set of preallocated nodes
    // for this purpose.

    return *this;
}

SummaryConfig& SummaryConfig::merge(SummaryConfig&& other)
{
    {
        auto fst = std::make_move_iterator(other.m_keywords.begin());
        auto lst = std::make_move_iterator(other.m_keywords.end());

        this->m_keywords.insert(this->m_keywords.end(), fst, lst);

        other.m_keywords.clear();
    }

    {
        auto fst = std::make_move_iterator(other.extraFracturingVectors_.begin());
        auto lst = std::make_move_iterator(other.extraFracturingVectors_.end());

        this->extraFracturingVectors_.insert(this->extraFracturingVectors_.end(), fst, lst);

        other.extraFracturingVectors_.clear();
    }

    uniq(this->m_keywords);

    // Note: We *intentionally* don't call uniq(extraFracturingVectors_)
    // here.  All extra fracturing vectors have .number == -1 and would
    // collapse down to a single node for each distinct vector in uniq().
    // That defeats the purpose of preallocating a set of partially complete
    // nodes for subsequent dynamic use.  Instead we disgruntlingly accept
    // that merge() will (typically) expand the set of preallocated nodes
    // for this purpose.

    return *this;
}

SummaryConfig::keyword_list
SummaryConfig::registerRequisiteUDQorActionSummaryKeys(const std::vector<std::string>& extraKeys,
                                                       const EclipseState&             es,
                                                       const Schedule&                 sched)
{
    auto summaryNodes = keyword_list{};

    if (extraKeys.empty()) {
        return summaryNodes;
    }

    auto candidateSummaryNodes = keyword_list{};

    // Note: When handling UDQs or, especially, ACTIONX condition blocks, it
    // is permissible to treat 'FIELD' as a regular group.  In particular,
    // an ACTIONX condition block might use conditions such as
    //
    //    GGOR 'FIELD' > 123.4 AND /
    //    GOPR 'FIELD' < 654.3 /
    //
    // and we need to be prepared to handle those.  We therefore bypass the
    // check for group == "FIELD" in keywordG() in this particular context.
    {
        const auto excludeFieldFromGroupKw = false;

        const bool node_names_needed = std::ranges::any_of(extraKeys, &is_node_keyword);
        const auto node_names =
            node_names_needed
                ? collect_node_names(sched)
                : std::vector<std::string>{};

        const auto node_names_with_wells =
            node_names_needed
                ? collect_node_names(sched, /*with_wells=*/true)
                : std::vector<std::string>{};

        const auto analyticAquifers = analyticAquiferIDs(es.aquifer());
        const auto numericAquifers = numericAquiferIDs(es.aquifer());

        // For all we know, we're in a geomechanical run.  However, for
        // this particular aspect of configuring summary vectors we can
        // ignore that additional complexity.
        const auto isGeomechWithFracturingRun = false;

        auto extraFracturing = keyword_list{};

        const auto parseCtx = ParseContext { InputErrorAction::IGNORE };
        auto errors = ErrorGuard {};

        auto ctxt   = SummaryConfigContext {
            declaredMaxRegionID(es.runspec())
        };

        for (const auto& vector_name : extraKeys) {
            handleKW(node_names, node_names_with_wells,
                     analyticAquifers, numericAquifers,
                     isGeomechWithFracturingRun,
                     DeckKeyword { KeywordLocation{}, vector_name },
                     sched, es.globalFieldProps(),
                     makeGlobalCellIndexMapper(es.gridDims()),
                     parseCtx, errors,
                     ctxt, candidateSummaryNodes,
                     extraFracturing,
                     excludeFieldFromGroupKw);
        }

        // Group level quantities for well lists, e.g., GGPR '*GP_T1', are
        // only identifiable from the expressions that name them.  Only
        // consider those whose keyword is among the requested ones.
        const auto requested = std::unordered_set<std::string> {
            extraKeys.begin(), extraKeys.end()
        };

        auto wlistNodes = keyword_list{};
        requisiteWellListGroupVectors(wlistNodes, deckNamedSummaryVectors(sched),
                                      /* keyword = */ "", KeywordLocation{},
                                      parseCtx, errors, sched,
                                      /* warnUnknownList = */ false);

        std::ranges::copy_if(wlistNodes, std::back_inserter(candidateSummaryNodes),
                             [&requested](const auto& node)
                             { return requested.contains(node.keyword()); });
    }

    std::ranges::sort(candidateSummaryNodes);

    summaryNodes.reserve(candidateSummaryNodes.size());
    std::ranges::set_difference(candidateSummaryNodes, this->m_keywords,
                                std::back_inserter(summaryNodes));

    if (summaryNodes.empty()) {
        // No new summary keywords encountered.
        return summaryNodes;
    }

    for (const auto& newKw : summaryNodes) {
        this->short_keywords.insert(newKw.keyword());
        this->summary_keywords.insert(newKw.uniqueNodeKey());
    }

    const auto numOrig = this->m_keywords.size();
    this->m_keywords.insert(this->m_keywords.end(),
                            summaryNodes.begin(),
                            summaryNodes.end());

    std::inplace_merge(this->m_keywords.begin(),
                       this->m_keywords.begin() + numOrig,
                       this->m_keywords.end());

    return summaryNodes;
}

bool SummaryConfig::hasKeyword(const std::string& keyword) const
{
    return short_keywords.find(keyword) != short_keywords.end();
}

SummaryConfig& SummaryConfig::addFieldKeyword(const std::string& keyword,
                                              KeywordLocation    loc)
{
    if (this->hasKeyword(keyword)) {
        return *this;
    }

    keywordF(this->m_keywords, keyword, std::move(loc));
    uniq(this->m_keywords);

    this->short_keywords.insert(keyword);
    for (const auto& node : this->m_keywords) {
        if (node.keyword() == keyword) {
            this->summary_keywords.insert(node.uniqueNodeKey());
        }
    }

    return *this;
}

bool SummaryConfig::hasSummaryKey(const std::string& keyword) const
{
    return summary_keywords.find(keyword) != summary_keywords.end();
}

const SummaryConfigNode& SummaryConfig::operator[](std::size_t index) const
{
    return this->m_keywords[index];
}

bool SummaryConfig::match(const std::string& keywordPattern) const
{
    return std::ranges::any_of(this->short_keywords,
                               [&keywordPattern](const auto& keyword)
                               { return shmatch(keywordPattern, keyword); });
}

SummaryConfig::keyword_list
SummaryConfig::keywords(const std::string& keywordPattern) const
{
    auto kw_list = keyword_list{};

    std::ranges::copy_if(this->m_keywords, std::back_inserter(kw_list),
                         [&keywordPattern](const auto& kw)
                         { return shmatch(keywordPattern, kw.keyword()); });

    return kw_list;
}

// Can be used to query if a certain 3D field, e.g. PRESSURE, is required to
// calculate a summary variable.
bool SummaryConfig::require3DField(const std::string& keyword) const
{
    // This is a hardcoded mapping between 3D field keywords,
    // e.g. 'PRESSURE' and 'SWAT' and summary keywords like 'RPR' and
    // 'BPR'. The purpose of this mapping is to maintain an overview of
    // which 3D field keywords are needed by the Summary calculation
    // machinery, based on which summary keywords are requested.
    const auto required_fields = std::unordered_map<std::string, std::vector<std::string>> {
         {"PRESSURE", {"FPR", "RPR*", "BPR"}},
         {"RPV",      {"FRPV", "RRPV*"}},
         {"OIP",      {"ROIP*", "FOIP", "FOE", "ROE", "ROE_*", "ROEW", "ROEW_*"}},
         {"OIPR",     {"FOIPR"}},
         {"OIPL",     {"ROIPL*", "FOIPL"}},
         {"OIPG",     {"ROIPG*", "FOIPG"}},
         {"GIP",      {"RGIP*", "FGIP", "FGE", "RGE*"}},
         {"GIPR",     {"FGIPR"}},
         {"GIPL",     {"RGIPL*", "FGIPL"}},
         {"GIPG",     {"RGIPG*", "FGIPG"}},
         {"WIP",      {"RWIP*", "FWIP" }},
         {"WIPR",     {"FWIPR"}},
         {"WIPL",     {"RWIPL*", "FWIPL"}},
         {"WIPG",     {"RWIPG*", "FWIPG"}},
         {"WCD",      {"RWCD", "FWCD" }},
         {"GCDI",     {"RGCDI", "FGCDI"}},
         {"GCDM",     {"RGCDM", "FGCDM"}},
         {"GKDI",     {"RGKDI", "FGKDI"}},
         {"GKDM",     {"RGKDM", "FGKDM"}},
         {"SWAT",     {"BSWAT"}},
         {"SGAS",     {"BSGAS"}},
         {"SALT",     {"FSIP"}},
         {"TEMP",     {"BTCNFHEA"}},
         {"GMIP",     {"RGMIP", "FGMIP"}},
         {"GMGP",     {"RGMGP", "FGMGP"}},
         {"GMDS",     {"RGMDS", "FGMDS"}},
         {"GMTR",     {"RGMTR", "FGMTR"}},
         {"GMST",     {"RGMST", "FGMST"}},
         {"GMMO",     {"RGMMO", "FGMMO"}},
         {"GMUS",     {"RGMUS", "FGMUS"}},
         {"GKTR",     {"RGKTR", "FGKTR"}},
         {"GKMO",     {"RGKMO", "FGKMO"}},
         {"MMIP",     {"RMMIP", "FMMIP"}},
         {"MOIP",     {"RMOIP", "FMOIP"}},
         {"MUIP",     {"RMUIP", "FMUIP"}},
         {"MBIP",     {"RMBIP", "FMBIP"}},
         {"MCIP",     {"RMCIP", "FMCIP"}},
         {"AMIP",     {"RAMIP", "FAMIP"}},
    };

    auto iter = required_fields.find(keyword);
    if (iter == required_fields.end()) {
        return false;
    }

    return std::ranges::any_of(iter->second,
                               [this](const std::string& smryKw)
                               { return this->match(smryKw); });
}

std::set<std::string> SummaryConfig::fip_regions() const
{
    std::set<std::string> reg_set;

    for (const auto& node : this->m_keywords) {
        if (node.category() == EclIO::SummaryNode::Category::Region) {
            reg_set.insert(node.fip_region());
        }
    }

    return reg_set;
}

std::set<std::string> SummaryConfig::fip_regions_interreg_flow() const
{
    using Category = EclIO::SummaryNode::Category;

    auto reg_set = std::set<std::string>{};

    for (const auto& node : this->m_keywords) {
        if ((node.category() == Category::Region) &&
            is_region_to_region(node.keyword()))
        {
            reg_set.insert(node.fip_region());
        }
    }

    return reg_set;
}

bool SummaryConfig::operator==(const Opm::SummaryConfig& data) const
{
    return (this->m_keywords              == data.m_keywords)
        && (this->extraFracturingVectors_ == data.extraFracturingVectors_)
        && (this->short_keywords          == data.short_keywords)
        && (this->summary_keywords        == data.summary_keywords)
        && (this->noSumLgr_               == data.noSumLgr_)
        ;
}

void SummaryConfig::handleProcessingInstruction(const std::string& keyword)
{
    if (keyword == "RUNSUM") {
        runSummaryConfig.create = true;
    }
    else if (keyword == "NARROW") {
        runSummaryConfig.narrow = true;
    }
    else if (keyword == "SEPARATE") {
        runSummaryConfig.separate = true;
    }
    else if (keyword == "NOSUMLGR") {
        this->noSumLgr_ = true;
    }
}

} // namespace Opm
