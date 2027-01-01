// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 Ibrahim Alobaidan, Imperial College London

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
#pragma once

namespace Opm {

// SPHYST keyword values (krHysteresisModel = 10). Set in readDeck.cpp on the
// I/O rank, broadcast to all MPI ranks, and read by EclHysteresisTwoPhaseLawParams.
struct EclSphystGlobal {
    inline static bool   enabled  = false;
    inline static double alphaSP  = 0.0;
    inline static double betaSP   = 0.0;
    inline static double gammaSP  = 0.0;
    inline static double shiftSP  = 0.0;
    inline static double remobFac = 1.0;   // REMOB_FAC
};

} // namespace Opm
