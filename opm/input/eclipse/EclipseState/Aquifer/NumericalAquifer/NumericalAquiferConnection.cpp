/*
  Copyright (C) 2020 SINTEF Digital
  This file is part of the Open Porous Media project (OPM).
  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.
  OPM is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.
  ?You should have received a copy of the GNU General Public License
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <opm/input/eclipse/EclipseState/Aquifer/NumericalAquifer/NumericalAquiferConnection.hpp>

#include "../AquiferHelpers.hpp"

#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>

#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/Deck/DeckRecord.hpp>

#include <opm/input/eclipse/Parser/ParserKeywords/A.hpp>

#include <cstddef>
#include <string>
#include <utility>

#include <fmt/format.h>

namespace Opm {

    namespace {

        // Zero-based range of one direction of an AQUCON box.  Throws unless
        // the deck's one-based lower..upper lies within the n grid cells.
        std::pair<std::size_t, std::size_t>
        boxRange(const DeckItem& lowerItem, const DeckItem& upperItem,
                 const std::size_t n, const char direction,
                 const std::size_t recordIndex, const KeywordLocation& location)
        {
            const int lower = lowerItem.get<int>(0);
            const int upper = upperItem.get<int>(0);

            for (const auto& [item, value] : { std::pair{&lowerItem, lower}, std::pair{&upperItem, upper} }) {
                if ((value < 1) || (static_cast<std::size_t>(value) > n)) {
                    throw OpmInputError {
                        fmt::format("Record {}: {} = {} is outside the grid, which has {} cells "
                                    "in the {} direction", recordIndex + 1, item->name(), value, n, direction),
                        location
                    };
                }
            }

            if (lower > upper) {
                throw OpmInputError {
                    fmt::format("Record {}: {} = {} exceeds {} = {}", recordIndex + 1,
                                lowerItem.name(), lower, upperItem.name(), upper),
                    location
                };
            }

            return { static_cast<std::size_t>(lower - 1), static_cast<std::size_t>(upper - 1) };
        }

    } // Anonymous namespace

    std::map<std::size_t, std::map<std::size_t, NumericalAquiferConnection>>
    NumericalAquiferConnection::generateConnections(const Deck &deck, const EclipseGrid &grid)
    {
        using AQUCON=ParserKeywords::AQUCON;
        if ( !deck.hasKeyword<AQUCON>() ) return {};

        std::map<std::size_t, std::map<std::size_t, NumericalAquiferConnection>> connections;

        const auto& aqucon_keywords = deck.getKeywordList<AQUCON>();
        for (const auto& keyword : aqucon_keywords) {
            OpmLog::info(OpmInputError::format("Initializing numerical aquifer connections from {keyword} in {file} line {line}", keyword->location()));
            for (std::size_t r = 0; r < keyword->size(); ++r) {
                const auto cons_from_record = NumericalAquiferConnection::connectionsFromSingleRecord(grid, keyword->getRecord(r),
                                                                                                      r, keyword->location());
                for (auto con : cons_from_record) {
                    const std::size_t aqu_id = con.aquifer_id;
                    const std::size_t global_index = con.global_index;
                    auto& aqu_cons = connections[aqu_id];
                    if (aqu_cons.find(global_index) == aqu_cons.end()) {
                        aqu_cons.insert({global_index, con});
                    } else {
                        auto error = fmt::format("Numerical aquifer cell at ({}, {}, {}) is declared more than once"
                                                 " as a connection for numerical aquifer {}",
                                                 con.I + 1, con.J + 1, con.K + 1, con.aquifer_id);
                        throw OpmInputError(error, keyword->location());
                    }
                }
            }
        }
        return connections;
    }

    // TODO: we should not need all following the information here
    using AQUCON = ParserKeywords::AQUCON;
    NumericalAquiferConnection::NumericalAquiferConnection(const std::size_t i, const std::size_t j, const std::size_t k,
                                                           const std::size_t global_index_in, const bool allow_connection_active, const DeckRecord& record)
    : aquifer_id(record.getItem<AQUCON::ID>().get<int>(0))
    , I(i)
    , J(j)
    , K(k)
    , global_index(global_index_in)
    , face_dir(FaceDir::FromString(record.getItem<AQUCON::CONNECT_FACE>().getTrimmedString(0)))
    , trans_multipler(record.getItem<AQUCON::TRANS_MULT>().get<double>(0))
    , trans_option(record.getItem<AQUCON::TRANS_OPTION>().get<int>(0))
    , connect_active_cell(allow_connection_active)
    , ve_frac_relperm(record.getItem<AQUCON::VEFRAC>().get<double>(0))
    , ve_frac_cappress(record.getItem<AQUCON::VEFRACP>().get<double>(0))
    {
    }

    std::vector<NumericalAquiferConnection>
    NumericalAquiferConnection::
    connectionsFromSingleRecord(const EclipseGrid& grid, const DeckRecord& record,
                                const std::size_t recordIndex, const KeywordLocation& location) {
        std::vector<NumericalAquiferConnection> cons;

        const auto [i1, i2] = boxRange(record.getItem<AQUCON::I1>(), record.getItem<AQUCON::I2>(),
                                       grid.getNX(), 'I', recordIndex, location);
        const auto [j1, j2] = boxRange(record.getItem<AQUCON::J1>(), record.getItem<AQUCON::J2>(),
                                       grid.getNY(), 'J', recordIndex, location);
        const auto [k1, k2] = boxRange(record.getItem<AQUCON::K1>(), record.getItem<AQUCON::K2>(),
                                       grid.getNZ(), 'K', recordIndex, location);

        const bool allow_internal_cells = DeckItem::to_bool( record.getItem<AQUCON::ALLOW_INTERNAL_CELLS>().getTrimmedString(0) );

        for (std::size_t k = k1; k <= k2; ++k) {
            for (std::size_t j = j1; j <=j2; ++j) {
                for (std::size_t i = i1; i <= i2; ++i) {
                    const std::size_t global_index = grid.getGlobalIndex(i, j, k);
                    cons.emplace_back(i, j, k, global_index, allow_internal_cells, record);
                }
            }
        }
        return cons;
    }

    bool NumericalAquiferConnection::operator==(const NumericalAquiferConnection& other) const {
        return this->aquifer_id == other.aquifer_id &&
               this->I == other.I &&
               this->J == other.J &&
               this->K == other.K &&
               this->global_index == other.global_index &&
               this->face_dir == other.face_dir &&
               this->trans_multipler == other.trans_multipler &&
               this->trans_option == other.trans_option &&
               this->connect_active_cell == other.connect_active_cell &&
               this->ve_frac_relperm == other.ve_frac_relperm &&
               this->ve_frac_cappress == other.ve_frac_cappress;
    }
}
