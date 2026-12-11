// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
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
/*!
 * \file
 * \brief Helper for function templates whose result type defaults to the
 *        value type of a deduced argument.
 */
#ifndef OPM_EVAL_OR_VALUE_TYPE_HPP
#define OPM_EVAL_OR_VALUE_TYPE_HPP

#include <type_traits>

namespace Opm {

namespace detail {

template <class T>
struct ValueTypeOf
{
    using type = typename T::ValueType;
};

} // namespace detail

/*!
 * \brief Resolve an optionally specified evaluation type.
 *
 * Yields \p Evaluation unless it is \c void, in which case it yields
 * \c T::ValueType.  The latter is only looked up when needed, so an
 * explicitly specified \p Evaluation does not require \p T to have a
 * \c ValueType.
 *
 * Intended for function templates of the form
 * \code
 * template <class EvaluationArg = void, class FluidState,
 *           class Evaluation = EvalOrValueType<EvaluationArg, FluidState>>
 * static Evaluation f(const Params& params, const FluidState& fs);
 * \endcode
 * where the evaluation type comes first so that callers may write
 * \c f<Scalar>(params, fs) and still have \c FluidState deduced, while a
 * plain \c f(params, fs) returns \c FluidState::ValueType.  The trailing
 * \c Evaluation parameter is an implementation detail which keeps the
 * function body unchanged and must not be specified explicitly.
 */
template <class Evaluation, class T>
using EvalOrValueType = typename std::conditional_t<
    std::is_void_v<Evaluation>,
    detail::ValueTypeOf<T>,
    std::type_identity<Evaluation>
>::type;

} // namespace Opm

#endif // OPM_EVAL_OR_VALUE_TYPE_HPP
