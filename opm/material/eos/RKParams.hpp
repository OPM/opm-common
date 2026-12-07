// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2022 NORCE.
  Copyright 2022 SINTEF Digital, Mathematics and Cybernetics.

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
#ifndef RK_PARAMS_HPP
#define RK_PARAMS_HPP

#include <opm/material/Constants.hpp>

#include <cmath>

namespace Opm {

template <class Scalar, class FluidSystem>
class RKParams
{
    static constexpr Scalar R = Constants<Scalar>::R;

public:
    //! The equation's own \f$\Omega_a\f$, which OMEGAA replaces per component.
    static constexpr double omegaA()
    {
        return 0.4274802;
    }

    static Scalar calcOmegaA(Scalar temperature, const typename FluidSystem::EosRegion& eosRegion,
                             unsigned compIdx)
    {
        Scalar Tr = temperature / eosRegion.criticalTemperature(compIdx);
        return omegaA() / sqrt(Tr);
    }

    //! \f$T \, d \ln \Omega_a / dT\f$ of calcOmegaA(): \f$\Omega_a \propto T^{-1/2}\f$.
    template <class Eval>
    static Eval calcOmegaALogSlope(const Eval& /*temperature*/, const typename FluidSystem::EosRegion& /*eosRegion*/,
                                   unsigned /*compIdx*/)
    {
        return Eval(-0.5);
    }

    static Scalar calcOmegaB()
    {
        return Scalar(0.08664035);
    }

    static Scalar calcm1()
    {
        return Scalar(0.0);
    }

    static Scalar calcm2()
    {
        return Scalar(1.0);
    }

};  // class RKParams

}  // namespace Opm

#endif
