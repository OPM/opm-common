// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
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
/*!
 * \file
 *
 * \brief This is the unit test for the class which manages the parameters for the ECL
 *        saturation functions.
 *
 * This test requires the presence of opm-parser.
 */
#include "config.h"

#include <boost/mpl/list.hpp>

#define BOOST_TEST_MODULE EclMaterialLawManager
#include <boost/test/unit_test.hpp>

#include <opm/material/fluidmatrixinteractions/EclEpsGridProperties.hpp>
#include <opm/material/fluidmatrixinteractions/EclMaterialLawManager.hpp>
#include <opm/material/fluidstates/SimpleModularFluidState.hpp>

#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>
#include <opm/input/eclipse/EclipseState/Grid/FaceDir.hpp>

#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// values of strings taken from the SPE1 test case1 of opm-data
static constexpr const char* fam1DeckString =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "OIL\n"
    "GAS\n"
    "WATER\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "\n"
    "\n"
    "PORO\n"
    "  300*0.15 /\n"
    "PROPS\n"
    "\n"
    "SWOF\n"
    "0.12   0               1   0\n"
    "0.18   4.64876033057851E-008   1   0\n"
    "0.24   0.000000186     0.997   0\n"
    "0.3    4.18388429752066E-007   0.98    0\n"
    "0.36   7.43801652892562E-007   0.7 0\n"
    "0.42   1.16219008264463E-006   0.35    0\n"
    "0.48   1.67355371900826E-006   0.2 0\n"
    "0.54   2.27789256198347E-006   0.09    0\n"
    "0.6    2.97520661157025E-006   0.021   0\n"
    "0.66   3.7654958677686E-006    0.01    0\n"
    "0.72   4.64876033057851E-006   0.001   0\n"
    "0.78   0.000005625     0.0001  0\n"
    "0.84   6.69421487603306E-006   0   0\n"
    "0.91   8.05914256198347E-006   0   0\n"
    "1      0.984           0   0 /\n"
    "\n"
    "\n"
    "SGOF\n"
    "0  0   1   0\n"
    "0.001  0   1   0\n"
    "0.02   0   0.997   0\n"
    "0.05   0.005   0.980   0\n"
    "0.12   0.025   0.700   0\n"
    "0.2    0.075   0.350   0\n"
    "0.25   0.125   0.200   0\n"
    "0.3    0.190   0.090   0\n"
    "0.4    0.410   0.021   0\n"
    "0.45   0.60    0.010   0\n"
    "0.5    0.72    0.001   0\n"
    "0.6    0.87    0.0001  0\n"
    "0.7    0.94    0.000   0\n"
    "0.85   0.98    0.000   0\n"
    "0.88   0.984   0.000   0 /\n";

static constexpr const char* fam2DeckString =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "OIL\n"
    "GAS\n"
    "WATER\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "\n"
    "\n"
    "PORO\n"
    "  300*0.15 /\n"
    "PROPS\n"
    "\n"
    "PVTW\n"
    "       4017.55 1.038 3.22E-6 0.318 0.0 /\n"
    "\n"
    "\n"
    "SWFN\n"
    "0.12   0               0\n"
    "0.18   4.64876033057851E-008   0\n"
    "0.24   0.000000186     0\n"
    "0.3    4.18388429752066E-007   0\n"
    "0.36   7.43801652892562E-007   0\n"
    "0.42   1.16219008264463E-006   0\n"
    "0.48   1.67355371900826E-006   0\n"
    "0.54   2.27789256198347E-006   0\n"
    "0.6    2.97520661157025E-006   0\n"
    "0.66   3.7654958677686E-006    0\n"
    "0.72   4.64876033057851E-006   0\n"
    "0.78   0.000005625     0\n"
    "0.84   6.69421487603306E-006   0\n"
    "0.91   8.05914256198347E-006   0\n"
    "1  0.984           0 /\n"
    "\n"
    "\n"
    "SGFN\n"
    "0  0   0\n"
    "0.001  0   0\n"
    "0.02   0   0\n"
    "0.05   0.005   0\n"
    "0.12   0.025   0\n"
    "0.2    0.075   0\n"
    "0.25   0.125   0\n"
    "0.3    0.190   0\n"
    "0.4    0.410   0\n"
    "0.45   0.60    0\n"
    "0.5    0.72    0\n"
    "0.6    0.87    0\n"
    "0.7    0.94    0\n"
    "0.85   0.98    0\n"
    "0.88   0.984   0 /\n"
    "\n"
    "SOF3\n"
    "    0        0        0 \n"
    "    0.03     0        0 \n"
    "    0.09     0        0 \n"
    "    0.16     0       0 \n"
    "    0.18     1*       0 \n"
    "    0.22     0.0001   1* \n"
    "    0.28     0.001    0.0001 \n"
    "    0.34     0.01     1* \n"
    "    0.38     1*       0.001 \n"
    "    0.40     0.021    1* \n"
    "    0.43     1*       0.01 \n"
    "    0.46     0.09     1* \n"
    "    0.48     1*       0.021 \n"
    "    0.52     0.2      1* \n"
    "    0.58     0.35     0.09 \n"
    "    0.63     1*       0.2 \n"
    "    0.64     0.7      1* \n"
    "    0.68     1*       0.35 \n"
    "    0.70     0.98     1* \n"
    "    0.76     0.997    0.7 \n"
    "    0.83     1        0.98 \n"
    "    0.86     1        0.997  \n"
    "    0.879    1        1 \n"
    "    0.88     1        1    /  \n"
    "\n";

//Taken as a mix of the SPE1 cases above, and Norne to enable hysteresis
static constexpr const char* hysterDeckString =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "OIL\n"
    "GAS\n"
    "WATER\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "PORO\n"
    "  300*0.15 /\n"
    "\n"
    "\n"
    "EHYSTR\n"
    "0.1   0  0.1 1* BOTH /\n"
    "\n"
    "SATOPTS\n"
    "HYSTER /\n"
    "\n"
    "PROPS\n"
    "\n"
    "SWOF\n"
    "0.12   0               1   0\n"
    "0.18   4.64876033057851E-008   1   0\n"
    "0.24   0.000000186     0.997   0\n"
    "0.3    4.18388429752066E-007   0.98    0\n"
    "0.36   7.43801652892562E-007   0.7 0\n"
    "0.42   1.16219008264463E-006   0.35    0\n"
    "0.48   1.67355371900826E-006   0.2 0\n"
    "0.54   2.27789256198347E-006   0.09    0\n"
    "0.6    2.97520661157025E-006   0.021   0\n"
    "0.66   3.7654958677686E-006    0.01    0\n"
    "0.72   4.64876033057851E-006   0.001   0\n"
    "0.78   0.000005625     0.0001  0\n"
    "0.84   6.69421487603306E-006   0   0\n"
    "0.91   8.05914256198347E-006   0   0\n"
    "1      0.984           0   0 /\n"
    "\n"
    "\n"
    "SGOF\n"
    "0  0   1   0\n"
    "0.001  0   1   0\n"
    "0.02   0   0.997   0\n"
    "0.05   0.005   0.980   0\n"
    "0.12   0.025   0.700   0\n"
    "0.2    0.075   0.350   0\n"
    "0.25   0.125   0.200   0\n"
    "0.3    0.190   0.090   0\n"
    "0.4    0.410   0.021   0\n"
    "0.45   0.60    0.010   0\n"
    "0.5    0.72    0.001   0\n"
    "0.6    0.87    0.0001  0\n"
    "0.7    0.94    0.000   0\n"
    "0.85   0.98    0.000   0\n"
    "0.88   0.984   0.000   0 /\n";

static constexpr const char* fam1DeckStringGasOil =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "OIL\n"
    "GAS\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "\n"
    "\n"
    "PORO\n"
    "  300*0.15 /\n"
    "PROPS\n"
    "\n"
    "\n"
    "SGOF\n"
    "0  0   1   0\n"
    "0.001  0   1   0\n"
    "0.02   0   0.997   0\n"
    "0.05   0.005   0.980   0\n"
    "0.12   0.025   0.700   0\n"
    "0.2    0.075   0.350   0\n"
    "0.25   0.125   0.200   0\n"
    "0.3    0.190   0.090   0\n"
    "0.4    0.410   0.021   0\n"
    "0.45   0.60    0.010   0\n"
    "0.5    0.72    0.001   0\n"
    "0.6    0.87    0.0001  0\n"
    "0.7    0.94    0.000   0\n"
    "0.85   0.98    0.000   0\n"
    "0.88   0.984   0.000   0 /\n";

static constexpr const char* fam2DeckStringGasOil =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "OIL\n"
    "GAS\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "PORO\n"
    "  300*0.15 /\n"
    "\n"
    "\n"
    "PROPS\n"
    "\n"
    "PVTW\n"
    "       4017.55 1.038 3.22E-6 0.318 0.0 /\n"
    "\n"
    "\n"
    "SGFN\n"
    "0      0   0\n"
    "0.001  0   0\n"
    "0.02   0   0\n"
    "0.05   0.005   0\n"
    "0.12   0.025   0\n"
    "0.2    0.075   0\n"
    "0.25   0.125   0\n"
    "0.3    0.190   0\n"
    "0.4    0.410   0\n"
    "0.45   0.60    0\n"
    "0.5    0.72    0\n"
    "0.6    0.87    0\n"
    "0.7    0.94    0\n"
    "0.85   0.98    0\n"
    "0.88   0.984   0 /\n"
    "\n"
    "SOF2\n"
    "0.12   0.000   \n"
    "0.15   0.000   \n"
    "0.3    0.000   \n"
    "0.4    0.0001  \n"
    "0.5    0.001   \n"
    "0.55   0.010   \n"
    "0.6    0.021   \n"
    "0.7    0.090   \n"
    "0.8    0.350   \n"
    "0.88   0.700   \n"
    "0.95   0.980   \n"
    "0.98   0.997   \n"
    "0.999  1       \n"
    "1.0    1       \n /\n";

static constexpr const char* letDeckString =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "OIL\n"
    "GAS\n"
    "WATER\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "\n"
    "\n"
    "PORO\n"
    "  300*0.15 /\n"
    "PROPS\n"
    "\n"
    "SWOFLET\n"
    " 0.1  0.2 1.5 7.0 1.5 0.5    0.05 0.15 3.5 3.0 1.3 1.0    0.7 17.0 0.95 3.8 0.04 /\n"
    "\n"
    "SGOFLET\n"
    " 0.0  0.03 1.8 1.9 1.0 0.95   0.0  0.01 3.5 4.0 1.1 1.0   1.0 1.0 1.0 0.2 0.01 /\n"
    "\n";

static constexpr const char* fam3DeckStringGasWater =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "WATER\n"
    "GAS\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "\n"
    "\n"
    "PORO\n"
    "  300*0.15 /\n"
    "PROPS\n"
    "\n"
    "\n"
    "GSF\n"
    "0      0   0\n"
    "0.001  0   0\n"
    "0.02   0   0\n"
    "0.05   0.005   0\n"
    "0.12   0.025   0\n"
    "0.2    0.075   0\n"
    "0.25   0.125   0\n"
    "0.3    0.190   0\n"
    "0.4    0.410   0\n"
    "0.45   0.60    0\n"
    "0.5    0.72    0\n"
    "0.6    0.87    0\n"
    "0.7    0.94    0\n"
    "0.85   0.98    0\n"
    "0.88   0.984   0 /\n"
    "\n"
    "WSF\n"
    "0.12  0   \n"
    "0.22   0   \n"
    "0.55   0.005   \n"
    "0.88   0.984   /\n";

static constexpr const char* fam2DeckStringGasWater =
    "RUNSPEC\n"
    "\n"
    "DIMENS\n"
    "   10 10 3 /\n"
    "\n"
    "TABDIMS\n"
    "/\n"
    "\n"
    "WATER\n"
    "GAS\n"
    "\n"
    "DISGAS\n"
    "\n"
    "FIELD\n"
    "\n"
    "GRID\n"
    "\n"
    "DX\n"
    "       300*1000 /\n"
    "DY\n"
    "   300*1000 /\n"
    "DZ\n"
    "   100*20 100*30 100*50 /\n"
    "\n"
    "BOX\n"
    "   1 10 1 10 1 1 /\n"
    "TOPS\n"
    "   100*8325 /\n"
    "ENDBOX\n"
    "\n"
    "\n"
    "PORO\n"
    "  300*0.15 /\n"
    "PROPS\n"
    "\n"
    "\n"
    "SGFN\n"
    "0      0   0\n"
    "0.001  0   0\n"
    "0.02   0   0\n"
    "0.05   0.005   0\n"
    "0.12   0.025   0\n"
    "0.2    0.075   0\n"
    "0.25   0.125   0\n"
    "0.3    0.190   0\n"
    "0.4    0.410   0\n"
    "0.45   0.60    0\n"
    "0.5    0.72    0\n"
    "0.6    0.87    0\n"
    "0.7    0.94    0\n"
    "0.85   0.98    0\n"
    "0.88   0.984   0 /\n"
    "\n"
    "SWFN\n"
    "0.12  0   0\n"
    "0.22   0   0\n"
    "0.55   0.005  0\n"
    "0.88   0.984  0 /\n";

template <class Scalar>
inline Scalar computeLetCurve(const Scalar S, const Scalar L, const Scalar E, const Scalar T)
{
    if (S <= 0.0) {
        return 0.0;
    } else if (S >= 1.0) {
        return 1.0;
    }

    const Scalar powS = Opm::pow(S,L);
    const Scalar pow1mS = Opm::pow(1.0-S,T);

    return powS/(powS+pow1mS*E);
}

template<class Scalar>
struct Fixture {
    static constexpr int numPhases = 3;
    static constexpr int waterPhaseIdx = 0;
    static constexpr int oilPhaseIdx = 1;
    static constexpr int gasPhaseIdx = 2;
    static constexpr bool enableHysteresis = true;
    static constexpr bool enableEndpointScaling = true;
    using MaterialTraits = Opm::ThreePhaseMaterialTraits<Scalar,
                                                         waterPhaseIdx,
                                                         oilPhaseIdx,
                                                         gasPhaseIdx,
                                                         enableHysteresis,
                                                         enableEndpointScaling>;

    using FluidState = Opm::SimpleModularFluidState<Scalar,
                                                    /*numPhases=*/3,
                                                    /*numComponents=*/3,
                                                    void,
                                                    /*storePressure=*/false,
                                                    /*storeTemperature=*/false,
                                                    /*storeComposition=*/false,
                                                    /*storeFugacity=*/false,
                                                    /*storeSaturation=*/true,
                                                    /*storeDensity=*/false,
                                                    /*storeViscosity=*/false,
                                                    /*storeEnthalpy=*/false>;
    using MaterialLawManager = Opm::EclMaterialLaw::Manager<MaterialTraits>;
    using MaterialLaw = typename MaterialLawManager::MaterialLaw;
};

namespace Opm
{
class FieldPropsManager;
}

// To support Local Grid Refinement for CpGrid, additional arguments have been added
// in some EclMaterialLawManager(InitParams) member functions. Therefore, we define
// some lambda expressions that does not affect this test file.
std::function<std::vector<int>(const Opm::FieldPropsManager&, const std::string&, bool)> doOldLookup =
    [](const Opm::FieldPropsManager& fieldPropManager, const std::string& propString, bool needsTranslation)
    {
        std::vector<int> dest;
        const auto& intRawData = fieldPropManager.get_int(propString);
        unsigned int numElems =  intRawData.size();
        dest.resize(numElems);
        for (unsigned elemIdx = 0; elemIdx < numElems; ++elemIdx) {
            dest[elemIdx] = intRawData[elemIdx] - needsTranslation;
        }
        return dest;
    };

std::function<unsigned(unsigned)> doNothing = [](unsigned elemIdx){ return elemIdx;};

using Types = boost::mpl::list<float,double>;
BOOST_AUTO_TEST_CASE_TEMPLATE(Fam1Fam2Hysteresis, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(fam1DeckString);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager fam1materialLawManager;
    fam1materialLawManager.initFromState(eclState);
    fam1materialLawManager.initParamsForElements(eclState, n, doOldLookup, doNothing);

    BOOST_CHECK(!fam1materialLawManager.enableEndPointScaling());
    BOOST_CHECK(!fam1materialLawManager.enableHysteresis());

    const auto fam2Deck = parser.parseString(fam2DeckString);
    const Opm::EclipseState fam2EclState(fam2Deck);

    MaterialLawManager fam2MaterialLawManager;
    fam2MaterialLawManager.initFromState(fam2EclState);
    fam2MaterialLawManager.initParamsForElements(fam2EclState, n, doOldLookup, doNothing);

    BOOST_CHECK(!fam2MaterialLawManager.enableEndPointScaling());
    BOOST_CHECK(!fam2MaterialLawManager.enableHysteresis());

    const auto hysterDeck = parser.parseString(hysterDeckString);
    const Opm::EclipseState hysterEclState(hysterDeck);

    MaterialLawManager hysterMaterialLawManager;
    hysterMaterialLawManager.initFromState(hysterEclState);
    hysterMaterialLawManager.initParamsForElements(hysterEclState, n, doOldLookup, doNothing);

    BOOST_CHECK(!hysterMaterialLawManager.enableEndPointScaling());
    BOOST_CHECK(hysterMaterialLawManager.enableHysteresis());

    // make sure that the saturation functions for both keyword families are
    // identical, and that setting and getting the hysteresis parameters works
    for (unsigned elemIdx = 0; elemIdx < n; ++elemIdx) {
        for (int i = -10; i < 120; ++i) {
            Scalar Sw = Scalar(i) / 100;
            for (int j = i; j < 120; ++j) {
                Scalar So = Scalar(j) / 100;
                Scalar Sg = 1 - Sw - So;
                typename Fixture<Scalar>::FluidState fs;
                fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
                fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
                fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

                std::array<Scalar,numPhases> pcFam1  = {0.0, 0.0};
                std::array<Scalar,numPhases> pcFam2  = {0.0, 0.0};
                MaterialLaw::capillaryPressures(pcFam1,
                                                fam1materialLawManager.materialLawParams(elemIdx),
                                                fs);
                MaterialLaw::capillaryPressures(pcFam2,
                                                fam2MaterialLawManager.materialLawParams(elemIdx),
                                                fs);

                std::array<Scalar,numPhases> krFam1 = {0.0, 0.0};
                std::array<Scalar,numPhases> krFam2 = {0.0, 0.0};
                MaterialLaw::relativePermeabilities(krFam1,
                                                    fam1materialLawManager.materialLawParams(elemIdx),
                                                    fs);
                MaterialLaw::relativePermeabilities(krFam2,
                                                    fam2MaterialLawManager.materialLawParams(elemIdx),
                                                    fs);

                for (unsigned phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
                    BOOST_CHECK_MESSAGE(std::abs(pcFam1[phaseIdx] - pcFam2[phaseIdx]) <= 1e-5,
                                        "Discrepancy between capillary pressure of family 1 and family 2 keywords");
                    BOOST_CHECK_MESSAGE(std::abs(krFam1[phaseIdx] - krFam2[phaseIdx]) <= 1e-1,
                                        "Discrepancy between relative permeabilities of family 1 and family 2 keywords");
                }

                // This should ideally test each of the materials (stone1, stone2, default, two-phase),
                // but currently only tests default
                const std::array<Scalar,3> sowmax_in =  {1.0 / 2.0, 1.0 / 3.0, 1.0 / 4.0};
                const std::array<Scalar,3> sgomax_in = {1.0 / 5.0, 1.0 / 7.0,  1.0 / 9.0};
                hysterMaterialLawManager.setOilWaterHysteresisParams(sowmax_in[0],
                                                                     sowmax_in[1],
                                                                     sowmax_in[2],
                                                                     elemIdx);
                hysterMaterialLawManager.setGasOilHysteresisParams(sgomax_in[0],
                                                                   sgomax_in[1],
                                                                   sgomax_in[2],
                                                                   elemIdx);

                std::array<Scalar,3> sowmax_out = {0.0, 0.0, 0.0};
                std::array<Scalar,3> sgomax_out = {0.0, 0.0, 0.0};
                hysterMaterialLawManager.oilWaterHysteresisParams(sowmax_out[0],
                                                                  sowmax_out[1],
                                                                  sowmax_out[2],
                                                                  elemIdx);
                hysterMaterialLawManager.gasOilHysteresisParams(sgomax_out[0],
                                                                sgomax_out[1],
                                                                sgomax_out[2],
                                                                elemIdx);

                for (unsigned phasePairIdx = 0; phasePairIdx < 3; ++phasePairIdx) {
                    BOOST_CHECK_CLOSE(sowmax_in[phasePairIdx], sowmax_out[phasePairIdx], 1e-5);
                    BOOST_CHECK_CLOSE(sgomax_in[phasePairIdx], sgomax_out[phasePairIdx], 1e-5);
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(GasOil, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;
    const auto fam1Deck = parser.parseString(fam1DeckStringGasOil);
    const Opm::EclipseState fam1EclState(fam1Deck);

    const auto& eclGrid = fam1EclState.getInputGrid();
    const std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager fam1materialLawManager;
    fam1materialLawManager.initFromState(fam1EclState);
    fam1materialLawManager.initParamsForElements(fam1EclState, n, doOldLookup, doNothing);

    const auto fam2Deck = parser.parseString(fam2DeckStringGasOil);
    const Opm::EclipseState fam2EclState(fam2Deck);

    MaterialLawManager fam2MaterialLawManager;
    fam2MaterialLawManager.initFromState(fam2EclState);
    fam2MaterialLawManager.initParamsForElements(fam2EclState, n, doOldLookup, doNothing);

    for (unsigned elemIdx = 0; elemIdx < n; ++elemIdx) {
        for (int i = 0; i < 100; ++ i) {
            Scalar Sw = 0;
            Scalar So = Scalar(i) / 100;
            Scalar Sg = 1 - Sw - So;
            typename Fixture<Scalar>::FluidState fs;
            fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
            fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
            fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

            std::array<Scalar,numPhases> pcFam1  = {0.0, 0.0};
            std::array<Scalar,numPhases> pcFam2  = {0.0, 0.0};
            MaterialLaw::capillaryPressures(pcFam1,
                                            fam1materialLawManager.materialLawParams(elemIdx),
                                            fs);
            MaterialLaw::capillaryPressures(pcFam2,
                                            fam2MaterialLawManager.materialLawParams(elemIdx),
                                            fs);

            std::array<Scalar,numPhases> krFam1 = {0.0, 0.0};
            std::array<Scalar,numPhases> krFam2 = {0.0, 0.0};
            MaterialLaw::relativePermeabilities(krFam1,
                                                fam1materialLawManager.materialLawParams(elemIdx),
                                                fs);
            MaterialLaw::relativePermeabilities(krFam2,
                                                fam2MaterialLawManager.materialLawParams(elemIdx),
                                                fs);

            for (unsigned phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
                BOOST_CHECK_MESSAGE(std::abs(pcFam1[phaseIdx] - pcFam2[phaseIdx]) <= 1e-5,
                                    "Discrepancy between capillary pressure of family 1 and family 2 keywords");
                BOOST_CHECK_MESSAGE(krFam1[phaseIdx] - krFam2[phaseIdx] <= 1e-1,
                                    "Discrepancy between relative permeabilities of family 1 and family 2 keywords");
            }
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(GasWater, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;
    const auto fam2Deck = parser.parseString(fam2DeckStringGasWater);
    const Opm::EclipseState fam2EclState(fam2Deck);

    const auto& eclGrid = fam2EclState.getInputGrid();
    const std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager fam2materialLawManager;
    fam2materialLawManager.initFromState(fam2EclState);
    fam2materialLawManager.initParamsForElements(fam2EclState, n, doOldLookup, doNothing);

    const auto fam3Deck = parser.parseString(fam3DeckStringGasWater);
    const Opm::EclipseState fam3EclState(fam3Deck);

    MaterialLawManager fam3materialLawManager;
    fam3materialLawManager.initFromState(fam3EclState);
    fam3materialLawManager.initParamsForElements(fam3EclState, n, doOldLookup, doNothing);

    for (unsigned elemIdx = 0; elemIdx < n; ++elemIdx) {
        for (int i = 0; i < 100; ++ i) {
            Scalar Sw = 0;
            Scalar So = Scalar(i) / 100;
            Scalar Sg = 1 - Sw - So;
            typename Fixture<Scalar>::FluidState fs;
            fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
            fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
            fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

            std::array<Scalar,numPhases> pcFam2  = {0.0, 0.0};
            std::array<Scalar,numPhases> pcFam3  = {0.0, 0.0};
            MaterialLaw::capillaryPressures(pcFam2,
                                            fam2materialLawManager.materialLawParams(elemIdx),
                                            fs);
            MaterialLaw::capillaryPressures(pcFam3,
                                            fam3materialLawManager.materialLawParams(elemIdx),
                                            fs);

            std::array<Scalar,numPhases> krFam2 = {0.0, 0.0};
            std::array<Scalar,numPhases> krFam3 = {0.0, 0.0};
            MaterialLaw::relativePermeabilities(krFam2,
                                                fam2materialLawManager.materialLawParams(elemIdx),
                                                fs);
            MaterialLaw::relativePermeabilities(krFam3,
                                                fam3materialLawManager.materialLawParams(elemIdx),
                                                fs);

            for (unsigned phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
                BOOST_CHECK_MESSAGE(std::abs(pcFam2[phaseIdx] - pcFam3[phaseIdx]) <= 1e-5,
                                    "Discrepancy between capillary pressure of family 2 and family 3 keywords");
                BOOST_CHECK_MESSAGE(std::abs(krFam2[phaseIdx] - krFam3[phaseIdx]) <= 1e-1,
                                    "Discrepancy between relative permeabilities of family 2 and family 3 keywords");
            }
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(Let, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;
    constexpr int gasPhaseIdx = Fixture<Scalar>::gasPhaseIdx;
    constexpr int oilPhaseIdx = Fixture<Scalar>::oilPhaseIdx;
    constexpr int waterPhaseIdx = Fixture<Scalar>::waterPhaseIdx;

    Opm::Parser parser;
    const auto letDeck = parser.parseString(letDeckString);
    const Opm::EclipseState letEclState(letDeck);

    const auto& eclGrid = letEclState.getInputGrid();
    const std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager letmaterialLawManager;
    letmaterialLawManager.initFromState(letEclState);
    letmaterialLawManager.initParamsForElements(letEclState, n, doOldLookup, doNothing);

    Scalar Swco = 0.1;
    Scalar psi2Pa = 6894.7573;

    for (unsigned elemIdx = 0; elemIdx < 1; ++elemIdx) {

        for (int i = -10; i < 120; ++i) {
            Scalar So = Scalar(i) / 100;

            // Oil in gas and conate water

            Scalar Sw = Swco;
            Scalar Sg = 1 - Sw - So;
            typename Fixture<Scalar>::FluidState fs;
            fs.setSaturation(waterPhaseIdx, Sw);
            fs.setSaturation(oilPhaseIdx, So);
            fs.setSaturation(gasPhaseIdx, Sg);

            std::array<Scalar,numPhases> pcLET  = {0.0, 0.0, 0.0};
            MaterialLaw::capillaryPressures(pcLET,
                                            letmaterialLawManager.materialLawParams(elemIdx),
                                            fs);

            std::array<Scalar,numPhases> krLET = {0.0, 0.0, 0.0};
            MaterialLaw::relativePermeabilities(krLET,
                                                letmaterialLawManager.materialLawParams(elemIdx),
                                                fs);

            //SGOFLET
            //0.0  0.03 1.8 1.9 1.0 0.95   0.0  0.01 3.5 4.0 1.1 1.0   1.0 1.0 1.0 0.2 0.01
            Scalar krg_let = 0.95 * computeLetCurve((1.0 - So - 0.03 - Swco) / (1.0 - 0.03 - 0.01 - Swco), 1.8, 1.9, 1.0);
            Scalar krog_let = 1.0 * computeLetCurve((So - 0.01) / (1.0 - 0.03 - 0.01 - Swco), 3.5, 4.0, 1.1);
            //S=(So-Sorg)/(1-Sorg-Sgl-Swco), Pc = Pct + (pcir_pc-Pct)*(1-S)^L/[(1-S)^L+E*S^T]
            Scalar pcog_let = psi2Pa*(0.01 + (0.2 - 0.01) * computeLetCurve((1.0 - So - Swco) / (1.0 - Swco), 1.0, 1.0, 1.0));

            BOOST_CHECK_MESSAGE(std::abs(krLET[gasPhaseIdx] - krg_let) <= 1e-5 &&
                                std::abs(krLET[oilPhaseIdx] - krog_let) <= 1e-5,
                                "Inconsistent LET relative permeabilities family 1 gas/oil");
            BOOST_CHECK_MESSAGE(pcLET[gasPhaseIdx] - pcog_let <= 1e-2,
                                "Inconsistent LET capillary pressure family 1 gas/oil");

            // Oil in water

            Sg = 0.0;
            Sw = 1.0 - So - Sg;
            fs.setSaturation(waterPhaseIdx, Sw);
            fs.setSaturation(oilPhaseIdx, So);
            fs.setSaturation(gasPhaseIdx, Sg);

            MaterialLaw::capillaryPressures(pcLET,
                                            letmaterialLawManager.materialLawParams(elemIdx),
                                            fs);

            MaterialLaw::relativePermeabilities(krLET,
                                                letmaterialLawManager.materialLawParams(elemIdx),
                                                fs);

            //SWOFLET
            //0.1  0.2 1.5 7.0 1.5 0.5    0.05 0.15 3.5 3.0 1.3 1.0    0.7 17.0 0.95 3.8 0.04
            Scalar krw_let = 0.5 * computeLetCurve((Sw - 0.2) / (1.0 - 0.2 - 0.15), 1.5, 7.0, 1.5);
            Scalar krow_let = 1.0 * computeLetCurve((1.0 - Sw - 0.15) /(1.0 - 0.2 - 0.15), 3.5, 3.0, 1.3);
            // S=(Sw-Swco)/(1-Swco-Sorw), Pc = Pct + (Pcir-Pct)*(1-S)^L/[(1-S)^L+E*S^T]
            Scalar pcow_let = -psi2Pa*(0.04 + (3.8 - 0.04) * computeLetCurve(1.0 - (Sw - Swco) / (1.0 - 0.05 - Swco), 0.7, 17.0, 0.95));

            BOOST_CHECK_MESSAGE(std::abs(krLET[waterPhaseIdx] - krw_let) <= 1e-5 &&
                                std::abs(krLET[oilPhaseIdx] - krow_let) <= 1e-5,
                                "Inconsistent LET relative permeabilities family 1 wat/oil");
            BOOST_CHECK_MESSAGE(std::abs(pcLET[waterPhaseIdx] - pcow_let) <= 1e-2,
                                "Inconsistent LET capillary pressure family 1 wat/oil");
        }
    }
}

namespace {

// One-cell decks with SWATINIT.  In two-phase gas/water runs SWATINIT scales
// the gas/water capillary pressure curve, otherwise the oil/water curve.
std::string swatinitDeckString(const bool gasWater)
{
    const std::string satfunc = gasWater
        ? "SWFN\n"
          "0.1 0.0 4.0\n"
          "0.5 0.2 1.0\n"
          "1.0 1.0 0.1 /\n"
          "SGFN\n"
          "0.0 0.0 0.0\n"
          "0.9 1.0 0.0 /\n"
        : "SWOF\n"
          "0.1 0.0 1.0 4.0\n"
          "0.5 0.2 0.3 1.0\n"
          "1.0 1.0 0.0 0.1 /\n";

    return std::string {
        "RUNSPEC\n"
        "DIMENS\n"
        " 1 1 1 /\n"
        "TABDIMS\n"
        "/\n"
    }
    + (gasWater ? "GAS\nWATER\n" : "OIL\nWATER\n")
    + "METRIC\n"
      "GRID\n"
      "DX\n 100 /\n"
      "DY\n 100 /\n"
      "DZ\n 10 /\n"
      "TOPS\n 1000 /\n"
      "PORO\n 0.25 /\n"
      "PROPS\n"
    + satfunc
    + "SWATINIT\n 0.5 /\n";
}

template <class Scalar>
Scalar waterPc(const typename Fixture<Scalar>::MaterialLawManager& mgr,
               const unsigned elemIdx,
               const Scalar sw,
               const bool gasWater)
{
    using F = Fixture<Scalar>;
    typename F::FluidState fs;
    fs.setSaturation(F::waterPhaseIdx, sw);
    fs.setSaturation(F::oilPhaseIdx, gasWater ? Scalar{0} : 1 - sw);
    fs.setSaturation(F::gasPhaseIdx, gasWater ? 1 - sw : Scalar{0});

    std::array<Scalar, F::numPhases> pc{};
    F::MaterialLaw::capillaryPressures(pc, mgr.materialLawParams(elemIdx), fs);

    const auto nonWetting = gasWater ? F::gasPhaseIdx : F::oilPhaseIdx;
    return pc[nonWetting] - pc[F::waterPhaseIdx];
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitMaxPcAndRestart, Scalar, Types)
{
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;

    for (const bool gasWater : {true, false}) {
        BOOST_TEST_CONTEXT("gasWater = " << gasWater) {
            const auto deck = Opm::Parser{}.parseString(swatinitDeckString(gasWater));
            const Opm::EclipseState eclState(deck);
            const std::size_t n = eclState.getInputGrid().getCartesianSize();

            auto makeManager = [&eclState, n]()
            {
                MaterialLawManager mgr;
                mgr.initFromState(eclState);
                mgr.initParamsForElements(eclState, n, doOldLookup, doNothing);
                return mgr;
            };

            constexpr unsigned elemIdx = 0;
            const Scalar bar = 1.0e5;
            const Scalar swatinit = 0.5;
            const Scalar pcTarget = 3 * bar; // Unscaled Pc(Sw = 0.5) = 1 bar

            auto scaled = makeManager();
            const Scalar maxPcUnscaled = scaled.swatinitMaxPc(elemIdx);
            BOOST_CHECK_CLOSE(maxPcUnscaled, 4 * bar, 1.0e-3);

            const auto [sw, newSwatInit, modifiedSwl] =
                scaled.applySwatinit(elemIdx, pcTarget, swatinit);
            BOOST_CHECK(!newSwatInit);
            BOOST_CHECK_CLOSE(sw, swatinit, 1.0e-3);

            // SWATINIT is honoured by tripling the maximum capillary pressure,
            // and swatinitMaxPc() (PPCW) reports the scaled value.
            const Scalar maxPcScaled = scaled.swatinitMaxPc(elemIdx);
            BOOST_CHECK_CLOSE(maxPcScaled, 3 * maxPcUnscaled, 1.0e-3);
            BOOST_CHECK_CLOSE(waterPc<Scalar>(scaled, elemIdx, swatinit, gasWater),
                              pcTarget, 1.0e-3);

            // Restoring the scaled maximum, as at restart from PPCW, must
            // reproduce the scaled capillary pressure curve.
            auto restarted = makeManager();
            restarted.applyRestartSwatInit(elemIdx, maxPcScaled);
            BOOST_CHECK_CLOSE(restarted.swatinitMaxPc(elemIdx), maxPcScaled, 1.0e-5);

            for (const Scalar s : {0.1, 0.3, 0.5, 0.7, 0.9, 1.0}) {
                BOOST_TEST_CONTEXT("Sw = " << s) {
                    BOOST_CHECK_CLOSE(waterPc<Scalar>(restarted, elemIdx, s, gasWater),
                                      waterPc<Scalar>(scaled, elemIdx, s, gasWater),
                                      1.0e-3);
                }
            }
        }
    }
}

static constexpr const char* swatinitAtConnateDeckString =
    "RUNSPEC\n"
    "DIMENS\n"
    "   1 1 3 /\n"
    "TABDIMS\n"
    "/\n"
    "OIL\n"
    "GAS\n"
    "WATER\n"
    "METRIC\n"
    "ENDSCALE\n"
    "/\n"
    "GRID\n"
    "DX\n"
    "   3*100 /\n"
    "DY\n"
    "   3*100 /\n"
    "DZ\n"
    "   3*10 /\n"
    "TOPS\n"
    "   2000 /\n"
    "PORO\n"
    "   3*0.2 /\n"
    "PROPS\n"
    "SWOF\n"
    "0.2  0.0  1.0  2.0\n"
    "0.5  0.2  0.3  0.5\n"
    "1.0  1.0  0.0  0.0 /\n"
    "SGOF\n"
    "0.0  0.0  1.0  0.0\n"
    "0.8  1.0  0.0  0.0 /\n"
    "SWATINIT\n"
    "   0.1 0.1 0.3 /\n";

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitScaleUpAtConnate, Scalar, Types)
{
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;

    Opm::Parser parser;
    const Opm::EclipseState eclState(parser.parseString(swatinitAtConnateDeckString));
    const std::size_t n = eclState.getInputGrid().getCartesianSize();

    // Pcow at the connate water saturation (Sw = 0.2) of the SWOF table, and
    // at Sw = 0.3 (linear interpolation), in Pascal.
    const Scalar maxPc = 2.0e5;
    const Scalar pcAtSw03 = 1.5e5;
    const Scalar tol = 1.0e-3; // percent

    MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    BOOST_CHECK(!manager.swatinitScaleUpAtConnate());

    // Default: SWATINIT at or below connate does not scale the curve up.
    {
        const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(0, 2*maxPc, 0.1);
        BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(0).maxPcow, maxPc, tol);
    }

    // Scaling down at connate saturation is still applied.
    {
        const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(1, 0.5*maxPc, 0.1);
        BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(1).maxPcow, 0.5*maxPc, tol);
    }

    // Above connate saturation the curve is still scaled up.
    {
        const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(2, 2*pcAtSw03, 0.3);
        BOOST_CHECK_CLOSE(sw, Scalar{0.3}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(2).maxPcow, 2*maxPc, tol);
    }

    MaterialLawManager scaleUpManager;
    scaleUpManager.initFromState(eclState);
    scaleUpManager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    scaleUpManager.setSwatinitScaleUpAtConnate(true);
    BOOST_CHECK(scaleUpManager.swatinitScaleUpAtConnate());

    // Scale-up enabled: SWATINIT at or below connate scales the curve up to
    // honour the requested capillary pressure.
    {
        const auto [sw, newSwatInit, modifiedSwl] = scaleUpManager.applySwatinit(0, 2*maxPc, 0.1);
        BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(scaleUpManager.oilWaterScaledEpsInfoDrainage(0).maxPcow, 2*maxPc, tol);
    }
}

static constexpr const char* swatinitGasWaterDeckString =
    "RUNSPEC\n"
    "DIMENS\n"
    "   1 1 4 /\n"
    "TABDIMS\n"
    "/\n"
    "GAS\n"
    "WATER\n"
    "METRIC\n"
    "ENDSCALE\n"
    "/\n"
    "GRID\n"
    "DX\n"
    "   4*100 /\n"
    "DY\n"
    "   4*100 /\n"
    "DZ\n"
    "   4*10 /\n"
    "TOPS\n"
    "   2000 /\n"
    "PORO\n"
    "   4*0.2 /\n"
    "PROPS\n"
    "SGWFN\n"
    "0.0  0.0  1.0  0.0\n"
    "0.4  0.3  0.2  0.5\n"
    "0.8  1.0  0.0  2.0 /\n"
    "SWATINIT\n"
    "   0.1 0.1 0.3 0.2 /\n";

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitScaleUpAtConnateGasWater, Scalar, Types)
{
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;

    Opm::Parser parser;
    const Opm::EclipseState eclState(parser.parseString(swatinitGasWaterDeckString));
    const std::size_t n = eclState.getInputGrid().getCartesianSize();

    // Two-phase gas/water: the gas/water capillary pressure curve is scaled,
    // with its maximum at the connate water saturation (Sw = 0.2, i.e.,
    // Sg = 0.8).  Pcgw at Sw = 0.3 (Sg = 0.7) by linear interpolation.  In
    // Pascal.
    const Scalar maxPc = 2.0e5;
    const Scalar pcAtSw03 = 1.625e5;
    const Scalar tol = 1.0e-3; // percent

    MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    BOOST_CHECK(!manager.swatinitScaleUpAtConnate());

    for (unsigned elemIdx = 0; elemIdx < n; ++elemIdx) {
        BOOST_REQUIRE_CLOSE(manager.oilWaterScaledEpsInfoDrainage(elemIdx).Swl, Scalar{0.2}, tol);
        BOOST_REQUIRE_CLOSE(manager.oilWaterScaledEpsInfoDrainage(elemIdx).maxPcgo, maxPc, tol);
    }

    // Default: SWATINIT at or below connate does not scale the curve up.
    {
        const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(0, 2*maxPc, 0.1);
        BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(0).maxPcgo, maxPc, tol);
    }

    // Scaling down at connate saturation is still applied.
    {
        const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(1, 0.5*maxPc, 0.1);
        BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(1).maxPcgo, 0.5*maxPc, tol);
    }

    // Above connate saturation the curve is still scaled up.
    {
        const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(2, 2*pcAtSw03, 0.3);
        BOOST_CHECK_CLOSE(sw, Scalar{0.3}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(2).maxPcgo, 2*maxPc, tol);
    }

    // SWATINIT equal to the connate saturation, which is derived as one minus
    // the maximum gas saturation of SGWFN, is treated as connate despite
    // roundoff, so the curve is not scaled up.
    {
        const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(3, 2*maxPc, 0.2);
        BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(3).maxPcgo, maxPc, tol);
    }

    MaterialLawManager scaleUpManager;
    scaleUpManager.initFromState(eclState);
    scaleUpManager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    scaleUpManager.setSwatinitScaleUpAtConnate(true);

    // Scale-up enabled: SWATINIT at or below connate scales the curve up to
    // honour the requested capillary pressure.
    {
        const auto [sw, newSwatInit, modifiedSwl] = scaleUpManager.applySwatinit(0, 2*maxPc, 0.1);
        BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
        BOOST_CHECK(!newSwatInit);
        BOOST_CHECK_CLOSE(scaleUpManager.oilWaterScaledEpsInfoDrainage(0).maxPcgo, 2*maxPc, tol);
    }
}

static constexpr const char* swatinitPpcwmaxDeckString =
    "RUNSPEC\n"
    "DIMENS\n"
    "   1 1 2 /\n"
    "TABDIMS\n"
    "   2 /\n"
    "OIL\n"
    "GAS\n"
    "WATER\n"
    "METRIC\n"
    "ENDSCALE\n"
    "/\n"
    "GRID\n"
    "DX\n"
    "   2*100 /\n"
    "DY\n"
    "   2*100 /\n"
    "DZ\n"
    "   2*10 /\n"
    "TOPS\n"
    "   2000 /\n"
    "PORO\n"
    "   2*0.2 /\n"
    "PROPS\n"
    "SWOF\n"
    "0.2  0.0  1.0  2.0\n"
    "0.5  0.2  0.3  0.5\n"
    "1.0  1.0  0.0  0.0 /\n"
    "0.2  0.0  1.0  2.0\n"
    "0.5  0.2  0.3  0.5\n"
    "1.0  1.0  0.0  0.0 /\n"
    "SGOF\n"
    "0.0  0.0  1.0  0.0\n"
    "0.8  1.0  0.0  0.0 /\n"
    "0.0  0.0  1.0  0.0\n"
    "0.8  1.0  0.0  0.0 /\n"
    "PPCWMAX\n"
    "   1.0 NO /\n"
    "   1.0 YES /\n"
    "SWATINIT\n"
    "   0.1 0.1 /\n"
    "REGIONS\n"
    "SATNUM\n"
    "   1 2 /\n";

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitAtConnatePpcwmax, Scalar, Types)
{
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;

    Opm::Parser parser;
    const Opm::EclipseState eclState(parser.parseString(swatinitPpcwmaxDeckString));
    const std::size_t n = eclState.getInputGrid().getCartesianSize();

    // Maximum capillary pressure of the tables (at the connate water
    // saturation 0.2), and the PPCWMAX limit.  In Pascal.
    const Scalar maxPc = 2.0e5;
    const Scalar ppcwmax = 1.0e5;
    const Scalar tol = 1.0e-3; // percent

    // PPCWMAX limits the maximum capillary pressure also in cells at connate
    // saturation, whether or not SWATINIT may scale the curve up there.
    for (const bool scaleUp : {false, true}) {
        BOOST_TEST_CONTEXT("Scale up at connate: " << scaleUp) {
            MaterialLawManager manager;
            manager.initFromState(eclState);
            manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
            manager.setSwatinitScaleUpAtConnate(scaleUp);
            BOOST_REQUIRE(manager.enablePpcwmax());

            // PPCWMAX without modifying the connate saturation: maximum
            // capillary pressure limited, saturation to be recalculated.
            {
                const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(0, 2*maxPc, 0.1);
                BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
                BOOST_CHECK(newSwatInit);
                BOOST_CHECK(!modifiedSwl);
                BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(0).maxPcow, ppcwmax, tol);
            }

            // PPCWMAX modifying the connate saturation: maximum capillary
            // pressure unscaled, saturation to be recalculated.
            {
                const auto [sw, newSwatInit, modifiedSwl] = manager.applySwatinit(1, 2*maxPc, 0.1);
                BOOST_CHECK_CLOSE(sw, Scalar{0.2}, tol);
                BOOST_CHECK(newSwatInit);
                BOOST_CHECK(modifiedSwl); // Reported though Swl is unchanged
                BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(1).maxPcow, maxPc, tol);
                BOOST_CHECK_CLOSE(manager.oilWaterScaledEpsInfoDrainage(1).Swl, Scalar{0.2}, tol);
            }
        }
    }
}

namespace {

// PPCWMAX item 2 = YES in a three-phase run.  The tables have SWL 0.01, SWCR
// 0.20 and SGU 0.99.  Cells 1-6 exceed the limit with SWATINIT 0.15 or 0.24,
// an input SWCR of 0.18 in cells 3-4 and an input SGU of 0.80 and 0.95 in
// cells 5-6.  Cell 7 uses item 2 = NO and cell 8 stays below the limit.
// Cell 9 exceeds it with SWATINIT 0.92, which leaves less gas than SGCR.
// The directional variant selects the cell's own tables in KRNUMX/Y/Z, and
// the compositional one adds a single component, optionally with CO2STORE.
std::string swatinitPpcwmaxEndPointsDeck(const std::string& krModel,
                                         const bool directional = false,
                                         const bool compositional = false,
                                         const bool co2store = false)
{
    const std::string swfn =
        "0.01  0.00  4.00\n"
        "0.20  0.00  2.00\n"
        "0.40  0.01  1.00\n"
        "0.60  0.20  0.40\n"
        "0.80  0.80  0.10\n"
        "1.00  1.00  0.00 /\n";
    const std::string sgfn =
        "0.00  0.00  0.00\n"
        "0.10  0.00  0.00\n"
        "0.20  0.05  0.00\n"
        "0.40  0.10  0.00\n"
        "0.60  0.40  0.00\n"
        "0.80  0.60  0.00\n"
        "0.99  0.70  0.00 /\n";
    const std::string sof3 =
        "0.00  0.00  0.00\n"
        "0.10  0.00  0.00\n"
        "0.20  0.05  0.05\n"
        "0.40  0.10  0.10\n"
        "0.60  0.40  0.40\n"
        "0.80  0.60  0.60\n"
        "0.99  0.70  0.70 /\n";
    const std::string satnum = "   6*1 2 2*1 /\n";

    return std::string {
        "RUNSPEC\n"
        "DIMENS\n"
        "   1 1 9 /\n"
        "TABDIMS\n"
        "   2 /\n"
        "OIL\n"
        "GAS\n"
        "WATER\n"
        "METRIC\n"
        "ENDSCALE\n"
        "/\n"
    }
    + (directional ? "SATOPTS\n   DIRECT /\n" : "")
    + (compositional ? "COMPS\n   1 /\n" : "")
    + (co2store ? "CO2STORE\n" : "")
    + "GRID\n"
      "DX\n"
      "   9*100 /\n"
      "DY\n"
      "   9*100 /\n"
      "DZ\n"
      "   9*10 /\n"
      "BOX\n"
      "   1 1 1 1 1 1 /\n"
      "TOPS\n"
      "   2000 /\n"
      "ENDBOX\n"
      "PORO\n"
      "   9*0.2 /\n"
      "PROPS\n"
    + (compositional ? "CNAMES\n   C1 /\n" : "")
    + krModel
    + "SWFN\n" + swfn + swfn
    + "SGFN\n" + sgfn + sgfn
    + "SOF3\n" + sof3 + sof3
    + "PPCWMAX\n"
      "   4.9 YES /\n"
      "   4.9 NO /\n"
      "EQUALS\n"
      "   SWCR  0.18  1 1  1 1  3 4 /\n"
      "   SGU   0.80  1 1  1 1  5 5 /\n"
      "   SGU   0.95  1 1  1 1  6 6 /\n"
      "/\n"
      "SWATINIT\n"
      "   0.15 0.24 0.15 0.24 0.15 0.15 0.15 0.24 0.92 /\n"
      "REGIONS\n"
      "SATNUM\n" + satnum
    + (directional ? "KRNUMX\n" + satnum + "KRNUMY\n" + satnum + "KRNUMZ\n" + satnum : "");
}

} // Anonymous namespace

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitPpcwmaxModifiedEndPoints, Scalar, Types)
{
    using F = Fixture<Scalar>;
    using Approach = Opm::EclMultiplexerApproach;

    const Scalar bar = 1.0e5;
    const Scalar tol = 1.0e-3; // percent

    // Per cell: SWATINIT and Po - Pw (bar), then the expected outcome:
    // whether item 2 = YES applied, SWL, SWCR, SGU, the maximum capillary
    // pressure (bar) and krg at Sg = 0.5.  The latter is the table's krg at
    // Sg = 0.10 + 0.40 * (0.99 - 0.10) / (SGU - 0.10).
    struct Cell
    {
        Scalar swatinit, pc;
        bool modified;
        Scalar swl, swcr, sgu, maxPc, krg;
    };
    const std::array<Cell, 8> cells {{
        { 0.15, 5.0, true,  0.15, 0.15, 0.85, 4.0,       0.362     },
        { 0.24, 5.0, true,  0.24, 0.24, 0.76, 4.0,       0.4393939 },
        { 0.15, 5.0, true,  0.15, 0.18, 0.85, 4.0,       0.362     },
        { 0.24, 5.0, true,  0.24, 0.24, 0.76, 4.0,       0.4393939 },
        { 0.15, 5.0, true,  0.15, 0.15, 0.80, 4.0,       0.4085714 },
        { 0.15, 5.0, true,  0.15, 0.15, 0.85, 4.0,       0.362     },
        { 0.15, 5.0, false, 0.01, 0.20, 0.99, 4.9,       0.25      },
        { 0.24, 2.0, false, 0.01, 0.20, 0.99, 4.0/0.9,   0.25      },
    }};

    for (const std::string krModel : {"", "STONE1\n", "STONE2\n"}) {
        BOOST_TEST_CONTEXT("Three-phase model keyword: " << krModel) {
            const Opm::EclipseState eclState(
                Opm::Parser{}.parseString(swatinitPpcwmaxEndPointsDeck(krModel)));
            const std::size_t n = eclState.getInputGrid().getCartesianSize();

            typename F::MaterialLawManager manager;
            manager.initFromState(eclState);
            manager.initParamsForElements(eclState, n, doOldLookup, doNothing);

            const auto kr = [&manager](const unsigned elemIdx, const Scalar sw, const Scalar sg)
            {
                typename F::FluidState fs;
                fs.setSaturation(F::waterPhaseIdx, sw);
                fs.setSaturation(F::oilPhaseIdx, 1 - sw - sg);
                fs.setSaturation(F::gasPhaseIdx, sg);

                std::array<Scalar, F::numPhases> values{};
                const auto& params = manager.materialLawParams(elemIdx);
                F::MaterialLaw::relativePermeabilities(values, params, fs);
                return values;
            };

            const auto threePhaseSwl = [&manager](const unsigned elemIdx) -> Scalar
            {
                auto& params = manager.materialLawParams(elemIdx);
                switch (params.approach()) {
                case Approach::Stone1:
                    return params.template getRealParams<Approach::Stone1>().Swl();
                case Approach::Stone2:
                    return params.template getRealParams<Approach::Stone2>().Swl();
                case Approach::Default:
                    return params.template getRealParams<Approach::Default>().Swl();
                default:
                    throw std::logic_error("Not a three-phase law");
                }
            };

            for (unsigned elemIdx = 0; elemIdx < cells.size(); ++elemIdx) {
                BOOST_TEST_CONTEXT("Cell " << elemIdx + 1) {
                    const auto& cell = cells[elemIdx];
                    const auto [sw, newSwatInit, modifiedSwl] =
                        manager.applySwatinit(elemIdx, cell.pc*bar, cell.swatinit);
                    BOOST_CHECK_CLOSE(sw, cell.swatinit, tol);
                    BOOST_CHECK_EQUAL(modifiedSwl, cell.modified);
                    BOOST_CHECK(!manager.swatinitKeptSgu(elemIdx));

                    const auto& info = manager.oilWaterScaledEpsInfoDrainage(elemIdx);
                    BOOST_CHECK_CLOSE(info.Swl, cell.swl, tol);
                    BOOST_CHECK_CLOSE(info.Swcr, cell.swcr, tol);
                    BOOST_CHECK_CLOSE(info.Sgu, cell.sgu, tol);
                    BOOST_CHECK_CLOSE(info.maxPcow, cell.maxPc*bar, tol);
                    BOOST_CHECK_CLOSE(threePhaseSwl(elemIdx), cell.swl, tol);

                    // Water is mobile above SWCR only, and gas is scaled
                    // between SGCR and SGU at the cell's connate water.
                    BOOST_CHECK_SMALL(kr(elemIdx, cell.swcr, 0)[F::waterPhaseIdx], Scalar{1.0e-6});
                    BOOST_CHECK_GT(kr(elemIdx, cell.swcr + Scalar{0.02}, 0)[F::waterPhaseIdx], 0);
                    BOOST_CHECK_CLOSE(kr(elemIdx, cell.swl, 0.5)[F::gasPhaseIdx], cell.krg, tol);
                }
            }

            BOOST_TEST_CONTEXT("Cell 9") {
                // Pc(0.92) = 0.04 bar, so honouring 0.1 bar would need a
                // maximum of 10 bar.  SGU stays at 0.99, as 1 - SWATINIT is
                // below SGCR, and the gas stays immobile up to 1 - SWATINIT.
                constexpr unsigned elemIdx = 8;
                const Scalar swatinit = 0.92;
                const auto [sw, newSwatInit, modifiedSwl] =
                    manager.applySwatinit(elemIdx, Scalar{0.1}*bar, swatinit);
                BOOST_CHECK_CLOSE(sw, swatinit, tol);
                BOOST_CHECK(newSwatInit);
                BOOST_CHECK(modifiedSwl);
                BOOST_CHECK(manager.swatinitKeptSgu(elemIdx));

                const auto& info = manager.oilWaterScaledEpsInfoDrainage(elemIdx);
                BOOST_CHECK_CLOSE(info.Swl, swatinit, tol);
                BOOST_CHECK_CLOSE(info.Swcr, swatinit, tol);
                BOOST_CHECK_CLOSE(info.Sgu, Scalar{0.99}, tol);
                BOOST_CHECK_CLOSE(threePhaseSwl(elemIdx), swatinit, tol);
                for (const Scalar sg : {Scalar{0}, Scalar{0.04}, 1 - swatinit}) {
                    BOOST_CHECK_SMALL(kr(elemIdx, swatinit, sg)[F::gasPhaseIdx], Scalar{1.0e-6});
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitPpcwmaxKeepsSwatinitInCompositionalRuns, Scalar, Types)
{
    using F = Fixture<Scalar>;

    const Scalar bar = 1.0e5;
    const Scalar tol = 1.0e-3; // percent

    // Black-oil runs recalculate the water instead, and so do CO2STORE runs,
    // which give COMPS too.
    for (const auto& deck : {swatinitPpcwmaxEndPointsDeck(""),
                             swatinitPpcwmaxEndPointsDeck("", false, true, true)}) {
        const Opm::EclipseState blackOil(Opm::Parser{}.parseString(deck));
        typename F::MaterialLawManager manager;
        manager.initFromState(blackOil);
        BOOST_CHECK(!manager.ppcwmaxModifySwlKeepsSwatinit());
    }

    const Opm::EclipseState eclState(
        Opm::Parser{}.parseString(swatinitPpcwmaxEndPointsDeck("", false, true)));
    const std::size_t n = eclState.getInputGrid().getCartesianSize();

    typename F::MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    BOOST_CHECK(manager.ppcwmaxModifySwlKeepsSwatinit());

    const auto pcow = [&manager](const unsigned elemIdx, const Scalar sw)
    {
        typename F::FluidState fs;
        fs.setSaturation(F::waterPhaseIdx, sw);
        fs.setSaturation(F::oilPhaseIdx, 1 - sw);
        fs.setSaturation(F::gasPhaseIdx, 0);

        std::array<Scalar, F::numPhases> values{};
        F::MaterialLaw::capillaryPressures(values, manager.materialLawParams(elemIdx), fs);
        return values[F::oilPhaseIdx] - values[F::waterPhaseIdx];
    };

    // Per cell: Po - Pw (bar), whether item 2 = YES applies, and the
    // expected maximum capillary pressure (bar).  Pc(0.15) = 2.53 bar, so
    // the limit of 4.9 bar applies above 3.09 bar.  YES lowers the 4 bar
    // maximum to Po - Pw below it, and keeps it above.  Cell 7 uses
    // item 2 = NO and still caps the curve at the limit.
    struct Cell
    {
        unsigned elemIdx;
        Scalar pc;
        bool modified;
        Scalar maxPc;
    };
    const std::array<Cell, 4> cells {{
        { 0, 3.5, true,  3.5 },
        { 2, 5.0, true,  4.0 },
        { 5, 3.2, true,  3.2 },
        { 6, 5.0, false, 4.9 },
    }};

    for (const auto& cell : cells) {
        BOOST_TEST_CONTEXT("Cell " << cell.elemIdx + 1) {
            const Scalar swatinit = 0.15;
            const auto [sw, newSwatInit, modifiedSwl] =
                manager.applySwatinit(cell.elemIdx, cell.pc*bar, swatinit);
            BOOST_CHECK_CLOSE(sw, swatinit, tol);
            BOOST_CHECK_EQUAL(modifiedSwl, cell.modified);
            BOOST_CHECK_EQUAL(newSwatInit, !cell.modified);

            const auto& info = manager.oilWaterScaledEpsInfoDrainage(cell.elemIdx);
            BOOST_CHECK_CLOSE(info.maxPcow, cell.maxPc*bar, tol);
            if (cell.modified) {
                // The curve holds the SWATINIT water at Po - Pw, or at its
                // maximum where Po - Pw is larger.
                BOOST_CHECK_CLOSE(info.Swl, swatinit, tol);
                BOOST_CHECK_CLOSE(pcow(cell.elemIdx, swatinit), cell.maxPc*bar, tol);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitPpcwmaxDirectionalEndPoints, Scalar, Types)
{
    using F = Fixture<Scalar>;
    using Dir = Opm::FaceDir::DirEnum;

    const Scalar bar = 1.0e5;
    const Scalar tol = 1.0e-3; // percent

    // Water saturations around the moved critical saturations, and gas
    // saturations across the range scaled by the moved SGU.
    std::vector<std::pair<Scalar, Scalar>> saturations;
    for (const Scalar sw : {0.17, 0.22, 0.26, 0.5, 0.95}) {
        for (const Scalar sg : {0.0, 0.04, 0.3, 0.6}) {
            if (sw + sg <= 1) {
                saturations.emplace_back(sw, sg);
            }
        }
    }

    for (const std::string krModel : {"", "STONE1\n", "STONE2\n"}) {
        BOOST_TEST_CONTEXT("Three-phase model keyword: " << krModel) {
            const Opm::EclipseState eclState(Opm::Parser{}.parseString(
                swatinitPpcwmaxEndPointsDeck(krModel, /*directional=*/true)));
            const std::size_t n = eclState.getInputGrid().getCartesianSize();
            const auto& swatinit = eclState.fieldProps().get_double("SWATINIT");

            typename F::MaterialLawManager manager;
            manager.initFromState(eclState);
            manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
            BOOST_REQUIRE(manager.hasDirectionalRelperms());

            const auto kr = [](const auto& params, const Scalar sw, const Scalar sg)
            {
                typename F::FluidState fs;
                fs.setSaturation(F::waterPhaseIdx, sw);
                fs.setSaturation(F::oilPhaseIdx, 1 - sw - sg);
                fs.setSaturation(F::gasPhaseIdx, sg);

                std::array<Scalar, F::numPhases> values{};
                F::MaterialLaw::relativePermeabilities(values, params, fs);
                return values;
            };

            for (unsigned elemIdx = 0; elemIdx < n; ++elemIdx) {
                BOOST_TEST_CONTEXT("Cell " << elemIdx + 1) {
                    // Item 2 = YES applies in all cells but cell 7.
                    const auto swat = static_cast<Scalar>(swatinit[elemIdx]);
                    const auto result = manager.applySwatinit(elemIdx, Scalar{5.0}*bar, swat);
                    BOOST_CHECK_EQUAL(result.modifiedSwl, elemIdx != 6);

                    // Each direction uses the cell's tables, so it must see the
                    // moved end points too.
                    const auto& params = manager.materialLawParams(elemIdx);
                    for (const Dir dir : {Dir::XPlus, Dir::YPlus, Dir::ZPlus}) {
                        const auto& dirParams = manager.materialLawParams(elemIdx, dir);
                        for (const auto& [sw, sg] : saturations) {
                            BOOST_TEST_CONTEXT(Opm::FaceDir::toString(dir)
                                               << ", Sw " << sw << ", Sg " << sg) {
                                const auto expected = kr(params, sw, sg);
                                const auto actual = kr(dirParams, sw, sg);
                                for (std::size_t p = 0; p < actual.size(); ++p) {
                                    BOOST_CHECK_CLOSE(actual[p], expected[p], tol);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(SwatinitPpcwmaxRestartEndPoints, Scalar, Types)
{
    using F = Fixture<Scalar>;
    using Dir = Opm::FaceDir::DirEnum;

    const Scalar bar = 1.0e5;
    const Scalar tol = 1.0e-3; // percent

    // Po - Pw per cell (bar).  Item 2 = YES applies in cells 1-6 and 9, and
    // keeps SGU in cell 9 only.
    const std::array<Scalar, 9> pcow {5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 2.0, 0.1};

    std::vector<std::pair<Scalar, Scalar>> saturations;
    for (const Scalar sw : {0.17, 0.22, 0.26, 0.5, 0.95}) {
        for (const Scalar sg : {0.0, 0.04, 0.3, 0.6}) {
            if (sw + sg <= 1) {
                saturations.emplace_back(sw, sg);
            }
        }
    }

    const auto checkSame = [&saturations, tol](const auto& actual, const auto& expected)
    {
        for (const auto& [sw, sg] : saturations) {
            BOOST_TEST_CONTEXT("Sw " << sw << ", Sg " << sg) {
                typename F::FluidState fs;
                fs.setSaturation(F::waterPhaseIdx, sw);
                fs.setSaturation(F::oilPhaseIdx, 1 - sw - sg);
                fs.setSaturation(F::gasPhaseIdx, sg);

                std::array<Scalar, F::numPhases> kr{}, krExpected{}, pc{}, pcExpected{};
                F::MaterialLaw::relativePermeabilities(kr, actual, fs);
                F::MaterialLaw::relativePermeabilities(krExpected, expected, fs);
                F::MaterialLaw::capillaryPressures(pc, actual, fs);
                F::MaterialLaw::capillaryPressures(pcExpected, expected, fs);
                for (std::size_t p = 0; p < kr.size(); ++p) {
                    BOOST_CHECK_CLOSE(kr[p], krExpected[p], tol);
                    BOOST_CHECK_CLOSE(pc[p], pcExpected[p], tol);
                }
            }
        }
    };

    for (const std::string krModel : {"", "STONE1\n", "STONE2\n"}) {
        BOOST_TEST_CONTEXT("Three-phase model keyword: " << krModel) {
            const Opm::EclipseState eclState(Opm::Parser{}.parseString(
                swatinitPpcwmaxEndPointsDeck(krModel, /*directional=*/true)));
            const std::size_t n = eclState.getInputGrid().getCartesianSize();
            const auto& swatinit = eclState.fieldProps().get_double("SWATINIT");

            // An initial run, and a run restarted from its PPCW, SWL, SWCR
            // and SGU.
            typename F::MaterialLawManager initial;
            typename F::MaterialLawManager restarted;
            for (auto* manager : {&initial, &restarted}) {
                manager->initFromState(eclState);
                manager->initParamsForElements(eclState, n, doOldLookup, doNothing);
            }

            for (unsigned elemIdx = 0; elemIdx < n; ++elemIdx) {
                initial.applySwatinit(elemIdx, pcow[elemIdx]*bar,
                                      static_cast<Scalar>(swatinit[elemIdx]));

                restarted.applyRestartSwatInit(elemIdx, initial.swatinitMaxPc(elemIdx));
                if (initial.swatinitMovedEndPoints(elemIdx)) {
                    const auto& info = initial.oilWaterScaledEpsInfoDrainage(elemIdx);
                    restarted.applyRestartMovedEndPoints(elemIdx, info.Swl, info.Swcr, info.Sgu);
                }
            }

            for (unsigned elemIdx = 0; elemIdx < n; ++elemIdx) {
                BOOST_TEST_CONTEXT("Cell " << elemIdx + 1) {
                    const bool moved = (elemIdx < 6) || (elemIdx == 8);
                    BOOST_CHECK_EQUAL(initial.swatinitMovedEndPoints(elemIdx), moved);
                    BOOST_CHECK_EQUAL(restarted.swatinitMovedEndPoints(elemIdx), moved);
                    BOOST_CHECK_EQUAL(initial.swatinitKeptSgu(elemIdx), elemIdx == 8);

                    checkSame(restarted.materialLawParams(elemIdx),
                              initial.materialLawParams(elemIdx));
                    for (const Dir dir : {Dir::XPlus, Dir::YPlus, Dir::ZPlus}) {
                        BOOST_TEST_CONTEXT(Opm::FaceDir::toString(dir)) {
                            checkSame(restarted.materialLawParams(elemIdx, dir),
                                      initial.materialLawParams(elemIdx, dir));
                        }
                    }
                }
            }
        }
    }
}
