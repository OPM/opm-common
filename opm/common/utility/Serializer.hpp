/*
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

  Consult the COPYING file in the top-level source directory of this
  module for the precise wording of the license and the list of
  copyright holders.
*/
#ifndef SERIALIZER_HPP
#define SERIALIZER_HPP

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#if HAVE_DUNE_COMMON
namespace Dune { template<typename,int> class FieldVector; }
#endif

#if HAVE_DUNE_ISTL
namespace Dune { template<typename,typename> class BlockVector; }
#endif

namespace Opm {
namespace detail {

template<typename ...Ts>
struct MakeVariantImpl
{

template<std::size_t Index, typename, typename ...Rest>
static decltype(auto) make_variant(std::size_t index)
{
  if(Index == index)
    return std::variant<Ts...>{std::in_place_index_t<Index>{}};

  if constexpr(sizeof...(Rest) != 0)
    return make_variant<Index + 1, Rest...>(index);
  else
    throw std::runtime_error("Invalid variant index");
}

};

template<typename ...Ts>
decltype(auto) make_variant(std::size_t index)
{
  return detail::MakeVariantImpl<Ts...>::template make_variant<0, Ts...>(index);
}

template<class T>
using remove_cvr_t = std::remove_cv_t<std::remove_reference_t<T>>;

template <typename T>
struct is_unique_ptr : std::false_type {};

template <typename T>
struct is_unique_ptr<std::unique_ptr<T>> : std::true_type {};

template <typename T>
constexpr bool is_pod_v = std::is_standard_layout_v<T> && std::is_trivial_v<T>;

} // namespace detail

/*! \brief Class for (de-)serializing.
 *!  \details If the class has a serializeOp member this is used,
 *            if not it is passed on to the underlying packer.
*/

template<class Packer>
class Serializer {
public:
    //! \brief Constructor.
    //! \param packer Packer to use
    explicit Serializer(const Packer& packer) :
        m_packer(packer)
    {}

    //! \brief Applies current serialization op to the passed data.
    template<class T>
    void operator()(const T& data)
    {
        if constexpr (is_ptr<T>::value) {
            if constexpr (detail::is_unique_ptr<T>::value) {
                unique_ptr(data);
            } else {
                shared_ptr(data);
            }
        } else if constexpr (is_pair_or_tuple<T>::value) {
            tuple(data);
        } else if constexpr (is_variant<T>::value) {
            variant(data);
        } else if constexpr (is_optional<T>::value) {
            optional(data);
        } else if constexpr (is_vector<T>::value) {
            vector(data);
        } else if constexpr (is_map<T>::value) {
            map(data);
        } else if constexpr (is_array<T>::value) {
            array(data);
        } else if constexpr (is_set<T>::value) {
            set(data);
        } else if constexpr (has_serializeOp<detail::remove_cvr_t<T>>::value) {
            const_cast<T&>(data).serializeOp(*this);
        } else {
            if (m_op == Operation::PACKSIZE)
                m_packSize += m_packer.packSize(data);
            else if (m_op == Operation::PACK)
                m_packer.pack(data, m_buffer, m_position);
            else if (m_op == Operation::UNPACK)
                m_packer.unpack(const_cast<T&>(data), m_buffer, m_position);
        }
    }

    //! \brief Call this to serialize data.
    //! \tparam T Type of class to serialize
    //! \param data Class to serialize
    template<class T>
    void pack(const T& data)
    {
        m_ptrmap.clear();
        m_decided.clear();
        m_seen.clear();
        m_depth = 0;
        m_op = Operation::PACKSIZE;
        m_packSize = 0;
        (*this)(data);
        m_position = 0;
        m_buffer.resize(m_packSize);
        m_ptrmap.clear();
        m_seen.clear();
        m_op = Operation::PACK;
        (*this)(data);
        commitSentPointers();
    }

    //! \brief Call this to serialize data.
    //! \tparam T Type of class to serialize
    //! \param data Class to serialize
    template<class... Args>
    void pack(const Args&... data)
    {
        m_ptrmap.clear();
        m_decided.clear();
        m_seen.clear();
        m_depth = 0;
        m_op = Operation::PACKSIZE;
        m_packSize = 0;
        variadic_call(data...);
        m_position = 0;
        m_buffer.resize(m_packSize);
        m_ptrmap.clear();
        m_seen.clear();
        m_op = Operation::PACK;
        variadic_call(data...);
        commitSentPointers();
    }

    //! \brief Call this to de-serialize data.
    //! \tparam T Type of class to de-serialize
    //! \param data Class to de-serialize
    template<class T>
    void unpack(T& data)
    {
        m_position = 0;
        m_unresolved = 0;
        m_depth = 0;
        m_ptrmap.clear();
        m_op = Operation::UNPACK;
        (*this)(data);
        m_ptrmap.clear();
    }

    //! \brief Call this to de-serialize data.
    //! \tparam T Type of class to de-serialize
    //! \param data Class to de-serialize
    template<class... Args>
    void unpack(Args&... data)
    {
        m_position = 0;
        m_unresolved = 0;
        m_depth = 0;
        m_ptrmap.clear();
        m_op = Operation::UNPACK;
        variadic_call(data...);
        m_ptrmap.clear();
    }

    //! \brief Returns current position in buffer.
    std::size_t position() const
    {
        return m_position;
    }

    //! \brief Returns true if we are currently doing a serialization operation.
    bool isSerializing() const
    {
        return m_op != Operation::UNPACK;
    }

    //! \brief Remember shared objects across pack() or unpack() calls.
    //! \details The outermost shared objects of a message, i.e. those not
    //! inside another shared object, are then sent once, and later messages
    //! only refer to them while they exist and do not change. Shared objects
    //! inside them are sent with them. The packing side keeps a weak
    //! reference and a hash of the contents of each object it sent: an object
    //! changed in place is sent again, and the unpacking side then updates its
    //! copy in place too. The unpacking side keeps weak references, and counts
    //! references to objects it no longer has (see unresolvedPointers()),
    //! which the sender must then send again in full. Changes the message
    //! format, which both sides must agree on.
    //! Identity is kept across messages for the outermost shared objects
    //! only. A shared object inside them is sent with every outermost object
    //! that refers to it, so on the unpacking side outermost objects that
    //! share it get separate copies, and it must not also be an outermost
    //! object itself. This suits data that the unpacking side only reads, and
    //! that is changed by sending it again, such as a schedule.
    void setPersistentPointers(const bool persistent)
    {
        m_persistent = persistent;
        clearPersistentPointers();
    }

    //! \brief Forget the shared objects sent or received so far.
    void clearPersistentPointers()
    {
        m_sent.clear();
        m_received.clear();
    }

    //! \brief Drops the records of objects that no longer exist.
    void prunePersistentPointers()
    {
        std::erase_if(m_sent, [](const auto& entry) { return entry.second.object.expired(); });
        std::erase_if(m_received, [](const auto& entry) { return entry.second.expired(); });
    }

    //! \brief Number of shared objects the last unpack() could not resolve.
    //! \details Their pointers are left empty, so the unpacked data must not be used.
    std::size_t unresolvedPointers() const
    {
        return m_unresolved;
    }

protected:
    //! \brief Handler for vectors.
    //! \tparam T Type for vector elements
    //! \param data The vector to (de-)serialize
    template <typename Vector>
    void vector(const Vector& data)
    {
        if constexpr (detail::is_pod_v<typename Vector::value_type>) {
          if (m_op == Operation::PACKSIZE) {
              (*this)(data.size());
              if (data.size() > 0) {
                  m_packSize += m_packer.packSize(data.data(), data.size());
              }
          } else if (m_op == Operation::PACK) {
              (*this)(data.size());
              if (data.size() > 0) {
                  m_packer.pack(data.data(), data.size(), m_buffer, m_position);
              }
          } else if (m_op == Operation::UNPACK) {
              std::size_t size = 0;
              (*this)(size);
              auto& data_mut = const_cast<Vector&>(data);
              data_mut.resize(size);
              if (size > 0) {
                  m_packer.unpack(data_mut.data(), size, m_buffer, m_position);
              }
          }
        } else {
            if (m_op == Operation::UNPACK) {
                std::size_t size = 0;
                (*this)(size);
                auto& data_mut = const_cast<Vector&>(data);
                data_mut.resize(size);
                std::ranges::for_each(data_mut, std::ref(*this));
            } else {
                (*this)(data.size());
                std::ranges::for_each(data, std::ref(*this));
            }
        }
    }

    //! \brief Handler for bool vectors.
    //! \param data The vector to (de-)serialize
    void vector(const std::vector<bool>& data)
    {
        if (m_op == Operation::UNPACK) {
            std::size_t size = 0;
            (*this)(size);
            auto& data_mut = const_cast<std::vector<bool>&>(data);
            data_mut.clear();
            data_mut.reserve(size);
            for (std::size_t i = 0; i < size; ++i) {
                bool entry = false;
                (*this)(entry);
                data_mut.push_back(entry);
            }
        } else {
            (*this)(data.size());
            for (const auto entry : data) { // Not a reference: vector<bool> range
                bool b = entry;
                (*this)(b);
            }
        }
    }

    //! \brief Handler for arrays.
    //! \param data The array to (de-)serialize
    template <class Array>
    void array(const Array& data)
    {
        using T = typename Array::value_type;

        if constexpr (detail::is_pod_v<T>) {
            if (m_op == Operation::PACKSIZE)
                m_packSize += m_packer.packSize(data.data(), data.size());
            else if (m_op == Operation::PACK)
                m_packer.pack(data.data(), data.size(), m_buffer, m_position);
            else if (m_op == Operation::UNPACK) {
                auto& data_mut = const_cast<Array&>(data);
                m_packer.unpack(data_mut.data(), data_mut.size(), m_buffer, m_position);
            }
        } else {
            std::ranges::for_each(data, std::ref(*this));
        }
    }

    //! \brief Handler for std::variant.
    //! \param data The variant to (de-)serialize
    template<class... Args>
    void variant(const std::variant<Args...>& data)
    {
        if (m_op == Operation::UNPACK) {
            std::size_t index = 0;
            (*this)(index);
            auto& data_mut = const_cast<std::variant<Args...>&>(data);
            data_mut = detail::make_variant<Args...>(index);
            std::visit(std::ref(*this), data_mut);
        } else {
            (*this)(data.index());
            std::visit(std::ref(*this), data);
        }
    }

    //! \brief Handler for std::optional.
    //! \tparam T Type for data
    //! \param data The optional to (de-)serialize
    template<class T>
    void optional(const std::optional<T>& data)
    {
        if (m_op == Operation::UNPACK) {
            bool has = false;
            (*this)(has);
            if (has) {
                T res{};
                (*this)(res);
                const_cast<std::optional<T>&>(data) = res;
            } else {
                const_cast<std::optional<T>&>(data) = std::nullopt;
            }
        } else {
            (*this)(data.has_value());
            if (data.has_value()) {
                (*this)(*data);
            }
        }
    }

    //! \brief Handler for std::tuple.
    //! \param data The tuple to (de-)serialize
    template<class Tuple>
    void tuple(const Tuple& data)
    {
        tuple_call(data);
    }

    //! \brief Handler for maps.
    //! \tparam Map map type
    //! \param data The map to (de-)serialize
    template<class Map>
    void map(const Map& data)
    {
        if (m_op == Operation::UNPACK) {
            std::size_t size = 0;
            (*this)(size);
            auto& data_mut = const_cast<Map&>(data);
            data_mut.clear();
            for (std::size_t i = 0; i < size; ++i) {
                typename Map::value_type entry;
                (*this)(entry);
                data_mut.insert(std::move(entry));
            }
        } else {
            (*this)(data.size());
            for (const auto& entry : data) {
                (*this)(entry);
            }
        }
    }

    //! \brief Handler for sets.
    //! \tparam Set set type
    //! \param data The set to (de-)serialize
    template<class Set>
    void set(const Set& data)
    {
        if (m_op == Operation::UNPACK) {
            std::size_t size = 0;
            (*this)(size);
            auto& data_mut = const_cast<Set&>(data);
            data_mut.clear();
            for (std::size_t i = 0; i < size; ++i) {
                typename Set::value_type entry{};
                (*this)(entry);
                data_mut.insert(entry);
            }
        } else {
            (*this)(data.size());
            std::ranges::for_each(data, std::ref(*this));
        }
    }

    template<typename T, typename... Args>
    void variadic_call(T& first,
                       Args&&... args)
    {
      (*this)(first);
      if constexpr (sizeof...(args) > 0)
          variadic_call(std::forward<Args>(args)...);
    }

    template<std::size_t I = 0, typename Tuple>
    typename std::enable_if<I == std::tuple_size<Tuple>::value, void>::type
    tuple_call(const Tuple&)
    {
    }

    template<std::size_t I = 0, typename Tuple>
    typename std::enable_if<I != std::tuple_size<Tuple>::value, void>::type
    tuple_call(const Tuple& tuple)
    {
        (*this)(std::get<I>(tuple));
        tuple_call<I+1>(tuple);
    }

    //! \brief Enumeration of operations.
    enum class Operation {
        PACKSIZE, //!< Calculating serialization buffer size
        PACK,     //!< Performing serialization
        UNPACK    //!< Performing de-serialization
    };

    //! \brief Predicate for detecting vectors.
    template<class T>
    struct is_vector {
        constexpr static bool value = false;
    };

    template<class T1, class Allocator>
    struct is_vector<std::vector<T1,Allocator>> {
        constexpr static bool value = true;
    };

#if HAVE_DUNE_ISTL
    template<class T1, class Allocator>
    struct is_vector<Dune::BlockVector<T1,Allocator>> {
        constexpr static bool value = true;
    };
#endif

    //! \brief Predicate for detecting variants.
    template<class T>
    struct is_variant {
        constexpr static bool value = false;
    };

    template<class... Ts>
    struct is_variant<std::variant<Ts...>> {
        constexpr static bool value = true;
    };

    //! \brief Predicate for detecting pairs and tuples.
    template<class T>
    struct is_pair_or_tuple {
        constexpr static bool value = false;
    };

    template<class... Ts>
    struct is_pair_or_tuple<std::tuple<Ts...>> {
        constexpr static bool value = true;
    };

    template<class T1, class T2>
    struct is_pair_or_tuple<std::pair<T1,T2>> {
        constexpr static bool value = true;
    };

    //! \brief Predicate for smart pointers.
    template<class T>
    struct is_ptr {
        constexpr static bool value = false;
    };

    template<class T1>
    struct is_ptr<std::shared_ptr<T1>> {
        constexpr static bool value = true;
    };

    template<class T1, class Deleter>
    struct is_ptr<std::unique_ptr<T1, Deleter>> {
        constexpr static bool value = true;
    };

    //! \brief Predicate for std::optional.
    template<class T>
    struct is_optional {
        constexpr static bool value = false;
    };

    template<class T1>
    struct is_optional<std::optional<T1>> {
        constexpr static bool value = true;
    };

    //! \brief Predicate for maps
    template<class T>
    struct is_map {
        constexpr static bool value = false;
    };

    template<class Key, class T, class Compare, class Allocator>
    struct is_map<std::map<Key,T,Compare,Allocator>> {
        constexpr static bool value = true;
    };

    template<class Key, class T, class Hash, class KeyEqual, class Allocator>
    struct is_map<std::unordered_map<Key,T,Hash,KeyEqual,Allocator>> {
        constexpr static bool value = true;
    };

    //! \brief Predicate for sets
    template<class T>
    struct is_set {
        constexpr static bool value = false;
    };

    template<class Key, class Compare, class Allocator>
    struct is_set<std::set<Key,Compare,Allocator>> {
        constexpr static bool value = true;
    };

    template<class Key, class Hash, class KeyEqual, class Allocator>
    struct is_set<std::unordered_set<Key,Hash,KeyEqual,Allocator>> {
        constexpr static bool value = true;
    };

    //! \brief Predicate for arrays
    template<class T>
    struct is_array {
        constexpr static bool value = false;
    };

    template<class T, std::size_t N>
    struct is_array<std::array<T,N>> {
        constexpr static bool value = true;
    };

#if HAVE_DUNE_COMMON
    template<class T, int N>
    struct is_array<Dune::FieldVector<T,N>> {
        constexpr static bool value = true;
    };
#endif

    //! Detect existence of \c serializeOp member function
    //!
    //! Base case (no \c serializeOp member function)
    template <typename, class = void>
    struct has_serializeOp : public std::false_type {};

    //! Detect existence of \c serializeOp member function
    //!
    //! Non-default, albeit common, case (type has \c serializeOp member
    //! function)
    template <typename T>
    struct has_serializeOp<
        T, std::void_t<decltype(std::declval<T>().serializeOp(std::declval<Serializer<Packer>&>()))>
    > : public std::true_type {};

    //! \brief Handler for shared pointers.
    template<class PtrType>
    void shared_ptr(const PtrType& data)
    {
        using T1 = typename PtrType::element_type;
        std::uintptr_t data_ptr = reinterpret_cast<std::uintptr_t>(data.get());
        (*this)(data_ptr);
        if (!data_ptr)
            return;
        if (m_persistent && (m_depth == 0)) {
            persistent_shared_ptr(data, data_ptr);
            return;
        }
        if (m_op == Operation::PACK || m_op == Operation::PACKSIZE) {
            if (m_ptrmap.count(data_ptr) == 0) {
                ++m_depth;
                (*this)(*data);
                --m_depth;
                m_ptrmap[data_ptr].reset();
            }
        } else {  // m_op == Operation::UNPACK
            if (m_ptrmap.count(data_ptr) == 0) {
                const_cast<PtrType&>(data) = std::make_shared<T1>();
                m_ptrmap[data_ptr] = std::static_pointer_cast<void>(data);
                ++m_depth;
                (*this)(*data);
                --m_depth;
            } else {
                const_cast<PtrType&>(data) = std::static_pointer_cast<T1>(m_ptrmap[data_ptr]);
            }
        }
    }

    //! \brief Handler for the outermost shared pointers in persistent mode:
    //! a flag tells whether a new object follows (1), new contents of an
    //! object sent before (2), or nothing, for an object sent before (0).
    template<class PtrType>
    void persistent_shared_ptr(const PtrType& data, const std::uintptr_t data_ptr)
    {
        using T0 = std::remove_const_t<typename PtrType::element_type>;
        if (m_op == Operation::PACK || m_op == Operation::PACKSIZE) {
            std::uint8_t kind = 0;
            if (m_seen.insert(data_ptr).second) {
                // First time in this pass.  Decided in the PACKSIZE pass: an
                // object sent before still exists only if it is the one now
                // at its address.
                auto decided = m_decided.find(data_ptr);
                if (decided == m_decided.end()) {
                    const auto hash = contentHash(*data);
                    const auto sent = m_sent.find(data_ptr);
                    const bool alive = (sent != m_sent.end()) && !sent->second.object.expired();
                    const std::uint8_t new_kind = !alive ? 1 : ((sent->second.hash != hash) ? 2 : 0);
                    decided = m_decided.emplace(data_ptr, Decision{
                            std::static_pointer_cast<void>(std::const_pointer_cast<T0>(data)),
                            hash, new_kind }).first;
                }
                kind = decided->second.kind;
            }
            (*this)(kind);
            if (kind != 0) {
                ++m_depth;
                (*this)(*data);
                --m_depth;
            }
        } else {  // m_op == Operation::UNPACK
            std::uint8_t kind = 0;
            (*this)(kind);
            if (kind != 0) {
                auto object = std::make_shared<T0>();
                ++m_depth;
                (*this)(*object);
                --m_depth;
                if (kind == 2) {
                    // Changed in place on the sending side: change our copy.
                    const auto it = m_received.find(data_ptr);
                    if (auto existing = (it != m_received.end()) ? it->second.lock() : nullptr) {
                        auto target = std::static_pointer_cast<T0>(existing);
                        *target = std::move(*object);
                        const_cast<PtrType&>(data) = target;
                        return;
                    }
                }
                m_received[data_ptr] = std::static_pointer_cast<void>(object);
                const_cast<PtrType&>(data) = object;
                return;
            }
            const auto it = m_received.find(data_ptr);
            auto object = (it != m_received.end()) ? it->second.lock() : std::shared_ptr<void>{};
            if (!object) {
                ++m_unresolved;
            }
            const_cast<PtrType&>(data) = std::static_pointer_cast<T0>(object);
        }
    }

    //! \brief Hash of the serialized contents of an object.
    template<class T>
    std::size_t contentHash(const T& object) const
    {
        Serializer<Packer> scratch(m_packer);
        scratch.pack(object);
        return std::hash<std::string_view>{}
            (std::string_view(scratch.m_buffer.data(), scratch.m_buffer.size()));
    }

    //! \brief Ends a pack(): in persistent mode the objects sent are remembered.
    void commitSentPointers()
    {
        if (m_persistent) {
            for (const auto& [address, decision] : m_decided) {
                if (decision.kind != 0) {
                    m_sent.insert_or_assign(address, SentObject{ decision.object, decision.hash });
                }
            }
        }
        m_decided.clear();
        m_seen.clear();
        m_ptrmap.clear();
    }

    template<class PtrType>
    void unique_ptr(const PtrType& data)
    {
        using T1 = typename PtrType::element_type;

        if (m_op != Operation::UNPACK) {
            (*this)(data ? 1 : 0);
            if (data) {
                (*this)(*data);
            }
        } else {
            int ptr = 0;
            (*this)(ptr);
            if (ptr == 1) {
                const_cast<PtrType&>(data) = std::make_unique<T1>();
                (*this)(*data);
            }
        }
    }

    const Packer& m_packer; //!< Packer to use
    Operation m_op = Operation::PACKSIZE; //!< Current operation
    std::size_t m_packSize = 0; //!< Required buffer size after PACKSIZE has been done
    std::size_t m_position = 0; //!< Current position in buffer
    std::vector<char> m_buffer; //!< Buffer for serialized data
    std::map<std::uintptr_t, std::shared_ptr<void>> m_ptrmap; //!< Map to keep track of which pointer data has been serialized and actual pointers during unpacking
    bool m_persistent = false; //!< Whether shared objects are remembered across messages
    //! An object sent before, and the hash of what was sent.
    struct SentObject
    {
        std::weak_ptr<void> object{};
        std::size_t hash = 0;
    };
    //! What a pack() sends of an outermost shared object.
    struct Decision
    {
        std::shared_ptr<void> object{};
        std::size_t hash = 0;
        std::uint8_t kind = 0;
    };
    std::map<std::uintptr_t, SentObject> m_sent; //!< Objects sent in earlier messages
    std::map<std::uintptr_t, Decision> m_decided; //!< Decisions of the current pack()
    std::unordered_set<std::uintptr_t> m_seen; //!< Objects met in the current pass
    int m_depth = 0; //!< Number of shared objects being serialized around the current one
    std::unordered_map<std::uintptr_t, std::weak_ptr<void>> m_received; //!< Objects received in earlier messages
    std::size_t m_unresolved = 0; //!< References the last unpack() could not resolve
};

}

#endif
