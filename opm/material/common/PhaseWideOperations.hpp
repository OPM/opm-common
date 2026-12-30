// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 SINTEF Digital

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 2 of the License, or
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
#ifndef OPM_MATERIAL_PHASE_WIDE_OPERATIONS_HPP
#define OPM_MATERIAL_PHASE_WIDE_OPERATIONS_HPP

namespace Opm {

// A phase-wide operation handles all components of one phase in a single call.
// Specialize for an exact type only when it preserves the per-component behavior.
// A derived type may customize individual components.
template <class FluidSystem>
inline constexpr bool enablePhaseWideFugacity = false;

template <class FluidState>
inline constexpr bool enablePhaseWideComposition = false;

} // namespace Opm

#endif
