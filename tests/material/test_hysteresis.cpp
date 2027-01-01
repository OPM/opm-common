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

#define BOOST_TEST_MODULE HYSTERESIS
#include <boost/test/unit_test.hpp>

#include <opm/material/fluidmatrixinteractions/EclEpsGridProperties.hpp>
#include <opm/material/fluidstates/SimpleModularFluidState.hpp>
#include <opm/material/fluidmatrixinteractions/EclMaterialLawManager.hpp>

#include <opm/common/OpmLog/CounterLog.hpp>
#include <opm/common/OpmLog/LogUtil.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>

#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Grid/EclipseGrid.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

//Test Killogh hysteresis Gas Oil System
static const char* hysterDeckStringKilloughGasOil = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    GAS

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 2 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SGOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

static const char* hysterDeckStringKillough3pBaker = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    GAS
    WATER

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 2 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SWOF
    0.12   0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /

    SGOF
    0      0    1.0   0
    0.88      1.0  0.0   0 /
    0.12   0    1.0   0
    0.88      1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

static const char* hysterDeckStringKilloughGasOilWetting = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    GAS

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 4 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SGOF
    0      0    1.0   0
    1.0    1.0  0.0   0 /
    0.2    0    1.0   0
    1.0    1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

static const char* hysterDeckStringKillough3pBakerWetting = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    GAS
    WATER

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 4 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SWOF
    0.12   0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /

    SGOF
    0      0    1.0   0
    0.88   1.0  0.0   0 /
    0.2     0    1.0   0
    0.88   1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

static const char* hysterDeckStringKillough3pStone1Wetting = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    GAS
    WATER

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 4 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    STONE1

    SWOF
    0.12   0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /

    SGOF
    0      0    1.0   0
    0.88   1.0  0.0   0 /
    0.2     0    1.0   0
    0.88   1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

static const char* hysterDeckStringKillough3pStone2Wetting = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    GAS
    WATER

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 4 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    STONE2

    SWOF
    0.12   0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /

    SGOF
    0      0    1.0   0
    0.88   1.0  0.0   0 /
    0.2     0    1.0   0
    0.88   1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

//Test Carlson hysteresis Gas Oil System
static constexpr const char* hysterDeckStringCarlsonGasOil = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    GAS

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 0 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SGOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

//Test Killogh hysteresis Gas Water System
static constexpr const char* hysterDeckStringKilloughOilWater = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    WATER

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 2 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SWOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /

    IMBNUM
    1*2 / )";

static constexpr const char* hysterDeckStringKilloughOilWaterScanning = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    WATER

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 2 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SWOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0      0    1.0   0
    0.88   1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /

    IMBNUM
    1*2 / )";

static constexpr const char* hysterDeckStringKilloughWettingOilWater = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    WATER

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 4 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

    SWOF
    0.12      0    1.0   0
    1      1.0  0.0   0 /
    0.12     0    1.0   0
    0.8    1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /

    IMBNUM
    1*2 / )";


static constexpr const char* hysterDeckStringKilloughWetting3phaseBaker = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    WATER
    GAS

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
       0.1 4 0.1 1* BOTH 1* 1* 1* 1* 1* 1* 1* 0 /   -- item 13 = 0: the model checked here is the one without the Killough wetting-phase fix

    SATOPTS
      HYSTER /

    PROPS

    SWOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0.12     0    1.0   0
    1.0    1.0  0.0   0 /

    SGOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0.12     0    1.0   0
    0.88    1.0  0.0   0 /



    REGIONS

    SATNUM
    1*1 /

    IMBNUM
    1*2 / )";

static constexpr const char* hysterDeckStringKillough3phaseBaker = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    OIL
    WATER
    GAS

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 2 0.1 1* BOTH /

    SATOPTS
      HYSTER /

    PROPS

   SWOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0      0    1.0   0
    0.88   1.0  0.0   0 /

    SGOF
    0      0    1.0   0
    1      1.0  0.0   0 /
    0.12     0    1.0   0
    1.0    1.0  0.0   0 /

    REGIONS

    SATNUM
    1*1 /

    IMBNUM
    1*2 / )";

//Test Killogh hysteresis Gas Water System
static const char* hysterDeckStringKilloughGasWater = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    WATER
    GAS

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 2 /

    SATOPTS
      HYSTER /

    PROPS

    SGFN
    0	0	0.0
    0.9	0.9	0.0 /
    0.5	0	0.0
    0.9	0.9	0.0 /

    SWFN
    0.1	0	0.0
    0.2	0	0.0
    1	1 	0.0 /
    0.1	0	0.0
    0.2	0	0.0
    1	1 	0.0 /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

//Test Killogh hysteresis Gas Water System Scaling
static const char* hysterDeckStringKilloughGasWaterEndScale = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     2 /

    WATER
    GAS

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    EHYSTR
      0.1 2 /

    SATOPTS
      HYSTER /

    PROPS

    SGFN
    0	0	0.0
    0.9	0.9 	0.0 /
    0.0	0	0.0
    0.9	0.9 	0.0 /

    SWFN
    0.1	0	0.0
    1	1 	0.0 /
    0.1	0	0.0
    1	1 	0.0 /

    SWCR
    1*0.2
    /

    ISWCR
    1*0.2
    /

    ISGCR
    1*0.5
    /

    REGIONS

    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";

// Test that relative permeability (Y-axis) endpoint scaling via KRG/KRW is
// applied for a two-phase gas-water run with ENDSCALE. SWL/SWCR/SGU are set
// to coincide with the tabulated SWFN/SGFN endpoints so that the saturation
// (X-axis) scaling is a no-op and only the vertical KRG/KRW scaling affects
// the result.
static const char* hysterDeckStringGasWaterKrEndScale = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     1 /

    WATER
    GAS

    ENDSCALE
    /

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    PROPS

    SWFN
    0.2    0.0    0.0
    1.0    1.0    0.0 /

    SGFN
    0.0    0.0    0.0
    0.8    1.0    0.0 /

    SWL
    1*0.2 /
    SWCR
    1*0.2 /
    SGU
    1*0.8 /

    KRW
    1*0.6 /
    KRG
    1*0.5 /

    REGIONS

    SATNUM
    1*1 / )";

// Test that three-point relative permeability (Y-axis) endpoint scaling via
// KRWR/KRW and KRGR/KRG is applied for a two-phase gas-water run, exercising
// both intervals (pure vertical scaling and blended interpolation) of the
// piecewise-linear formulas in EclEpsTwoPhaseLaw::unscaledToScaledKrw_() and
// unscaledToScaledKrn_(). No SWL/SWCR/SGCR/SGU keywords are given: the
// tables' own critical points already sit strictly inside the saturation
// range, so scaled == unscaled on the saturation (X) axis and only the
// vertical (Y) scaling is exercised. See the accompanying test case for the
// hand-derived expected values.
static const char* hysterDeckStringGasWaterThreePointKrEndScale = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     1 /

    WATER
    GAS

    ENDSCALE
    /

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    PROPS

    SWFN
    0.2    0.0    0.0
    0.3    0.0    0.0
    1.0    1.0    0.0 /

    SGFN
    0.0    0.0    0.0
    0.2    0.0    0.0
    0.8    1.0    0.0 /

    KRWR
    1*0.2 /
    KRW
    1*0.6 /

    KRGR
    1*0.3 /
    KRG
    1*0.5 /

    REGIONS

    SATNUM
    1*1 / )";

// Same as hysterDeckStringGasWaterThreePointKrEndScale above, but for the
// OilWater system (WATER+OIL, no GAS), using SWFN/SOF2 (the OilWater
// analogue of SWFN/SGFN) and KRWR/KRW + KRORW/KRO instead of KRWR/KRW +
// KRGR/KRG. The tables and keyword values are chosen identically (with "gas"
// relabelled "oil" throughout) so that the hand-derived expected values in
// the accompanying test case are the same numbers as for GasWater.
static const char* hysterDeckStringOilWaterThreePointKrEndScale = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     1 /

    WATER
    OIL

    ENDSCALE
    /

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    PROPS

    SWFN
    0.2    0.0    0.0
    0.3    0.0    0.0
    1.0    1.0    0.0 /

    SOF2
    0.0    0.0
    0.2    0.0
    0.8    1.0 /

    KRWR
    1*0.2 /
    KRW
    1*0.6 /

    KRORW
    1*0.3 /
    KRO
    1*0.5 /

    REGIONS

    SATNUM
    1*1 / )";

// Test that capillary pressure (Y-axis) endpoint scaling via PCG is applied
// for a two-phase gas-water run with ENDSCALE. The two decks below are
// identical except for the PCG value and the (irrelevant, always-ignored)
// SGFN capillary pressure column, which is deliberately given a different,
// non-zero value in each deck while SWFN (the actual source of the Pcgw
// curve and its endpoint-scaling reference, see EclMaterialLawReadEffectiveParams)
// is kept unchanged. This way, a regression that scales relative to SGFN's
// column instead of SWFN's would not reproduce the expected 2x ratio between
// the two decks' Pcgw curves.
static const char* hysterDeckStringGasWaterPcEndScaleLowPcg = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     1 /

    WATER
    GAS

    ENDSCALE
    /

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    PROPS

    SWFN
    0.2    0.0    1.0
    1.0    1.0    0.0 /

    SGFN
    0.0    0.0    2.0
    0.8    1.0    2.0 /

    PCG
    1*0.4 /

    REGIONS

    SATNUM
    1*1 / )";

static const char* hysterDeckStringGasWaterPcEndScaleHighPcg = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     1 /

    WATER
    GAS

    ENDSCALE
    /

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    PROPS

    SWFN
    0.2    0.0    1.0
    1.0    1.0    0.0 /

    SGFN
    0.0    0.0    5.0
    0.8    1.0    5.0 /

    PCG
    1*0.8 /

    REGIONS

    SATNUM
    1*1 / )";

// Same as hysterDeckStringGasWaterPcEndScaleHighPcg, except that the third
// (capillary pressure) column of SGFN follows the documented convention of
// being all zero for a two-phase gas-water run. Parsing this deck must not
// trigger the "SGFN capillary pressure ignored" warning.
static const char* hysterDeckStringGasWaterPcEndScaleCompliantSgfn = R"(

    RUNSPEC

    DIMENS
       1 1 1 /

    TABDIMS
     1 /

    WATER
    GAS

    ENDSCALE
    /

    GRID

    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /

    TOPS
       1*0 /

    PORO
      1*0.15 /

    PROPS

    SWFN
    0.2    0.0    1.0
    1.0    1.0    0.0 /

    SGFN
    0.0    0.0    0.0
    0.8    1.0    0.0 /

    PCG
    1*0.8 /

    REGIONS

    SATNUM
    1*1 / )";

//Test Killogh hysteresis Gas Water System bugfix (item 13)
// Thanks to Edmund Stephens from providing the test and
// the fix
static const char* hysterDeckStringKilloughGasWaterFix = R"(
    TABDIMS
2/

GAS
WATER

DIMENS
1 1 1 /

SATOPTS
 'HYSTER'
/

ENDSCALE
/

GRID

DX
1*0.25 /
DY
1*0.25 /
DZ
1*0.25 /
TOPS
1*0.25 /

PROPS

EHYSTR
 1* 4 10* 1/

TOLCRIT
    1e-12 /

SGWFN
0	0	1	0.001
0.0008	9.87394E-08	0.991631952	0.001002003
0.0016	4.87217E-07	0.983325652	0.001004012
0.004	4.01906E-06	0.958773312	0.001010076
0.008	1.98316E-05	0.919051317	0.001020304
0.016	9.78563E-05	0.843931762	0.001041233
0.04	0.000807219	0.649979034	0.001108033
0.08	0.00398312	0.412743598	0.001234568
0.12	0.010133001	0.255379313	0.001384083
0.16	0.019654198	0.153478492	0.0015625
0.2	0.032856868	0.08925504	0.001777778
0.24	0.05	0.05	0.002040816
0.28	0.071308209	0.026831756	0.002366864
0.32	0.096981131	0.013698729	0.002777778
0.36	0.127199287	0.006596174	0.003305785
0.4	0.162128018	0.002962325	0.004
0.44	0.201920264	0.001222681	0.004938272
0.48	0.246718615	0.000454653	0.00625
0.52	0.29665687	0.000148116	0.008163265
0.56	0.35186125	4.05801E-05	0.011111111
0.6	0.412451367	8.77537E-06	0.016
0.64	0.478541005	1.34683E-06	0.025
0.68	0.550238774	1.20211E-07	0.044444444
0.72	0.627648639	3.98975E-09	0.1
0.76	0.710870386	1.18189E-11	0.4
0.784	0.763633215	5.37351E-15	2.5
0.792	0.781696959	1.59181E-17	10
0.796	0.790818522	4.71546E-20	40
0.7984	0.796320213	2.1439E-23	250
0.7992	0.798158907	6.35092E-26	1000
0.8	0.8	0	1000
/
0.2				0	0.4	-999.9982222
0.2006	2.06487E-10	0.39847519	-324.0352536
0.2012	1.89236E-09	0.396954674	-81.00747382
0.203	3.53873E-08	0.392418813	-12.95968571
0.206	3.24309E-07	0.384944202	-3.238556475
0.212	2.97215E-06	0.370310829	-0.808241507
0.23	5.55793E-05	0.328868351	-0.127644977
0.26	0.000509359	0.267537919	-0.030208916
0.29	0.001861331	0.215091771	-0.011941054
0.32	0.004668055	0.170653698	-0.005323148
0.35	0.009525039	0.133388643	-0.002024099
0.38	0.017058279	0.102503157	2.77064E-05
0.41	0.027919109	0.077245899	0.001562558
0.44	0.042780673	0.056908163	0.00291304
0.47	0.062335354	0.040824466	0.004276768
0.5	0.08729279	0.028373184	0.005814963
0.53	0.118378303	0.018977256	0.007707953
0.56	0.156331621	0.012104972	0.010211008
0.59	0.201905803	0.007270852	0.01374552
0.62	0.255866343	0.004036664	0.019091786
0.65	0.318990382	0.002012594	0.027868379
0.68	0.392066042	0.000858641	0.043938137
0.71	0.475891824	0.000286333	0.078563852
0.74	0.571276087	6.0906E-05	0.177377732
0.77	0.679036576	4.32024E-06	0.710752067
0.788	0.749977008	1.30741E-07	4.444107046
0.794	0.774711107	9.27385E-09	17.77744716
0.797	0.787285785	6.57821E-10	71.11078381
0.7988	0.794897516	1.99073E-11	444.4441191
0.7994	0.797445954	1.41208E-12	999.9993513
0.8	0.8	0	999.999676
/

REGIONS

SATNUM
 1/
IMBNUM
 2/)";

template<class Scalar>
struct Fixture {
    enum { numPhases = 3 };
    enum { waterPhaseIdx = 0 };
    enum { oilPhaseIdx = 1 };
    enum { gasPhaseIdx = 2 };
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

template<class Scalar>
Scalar linearScaledRelperm(Scalar s, Scalar smin, Scalar smax, Scalar kmax) {
    if (s < smin)
        return 0;

    if (s > smax)
        return kmax;

    Scalar seff = (s - smin)/(smax - smin);
    return kmax * seff;
}

using Types = boost::mpl::list<float,double>;


BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughGasOil, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughGasOil);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 100; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    for (int i = 100; i >= 0; -- i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Khyst = linearScaledRelperm(Sg, Scalar(0.12), Scalar(1.0), Scalar(1.0));
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughGasOilScanning, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughGasOil);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    Scalar trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
    Scalar sgmax_out = 0.0;
    Scalar shmax_out = 0.0;
    Scalar somin_out = 0.0;
    MaterialLaw::gasOilHysteresisParams(sgmax_out,
                                        shmax_out,
                                        somin_out,
                                        param);

    Scalar maxKrg = sgmax_out;
    Scalar maxSg = sgmax_out;
    BOOST_CHECK_CLOSE(0.5, maxKrg, tol);
    BOOST_CHECK_CLOSE(0.5, maxSg, tol);
    Scalar Sncri = 0.12;
    Scalar killoughScalingParam = 0.1;
    Scalar C = 1 / Sncri - 1.0;
    Scalar Snr = 1 / ( (C + killoughScalingParam) + 1.0/maxSg);
    BOOST_CHECK_CLOSE(Snr, trappedSg, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, maxSg, maxKrg);
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKillough3pBakerConnateWaterScanning, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKillough3pBaker);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.12;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So/0.88, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg/0.88, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    Scalar trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
    Scalar sgmax_out = 0.0;
    Scalar shmax_out = 0.0;
    Scalar somin_out = 0.0;
    MaterialLaw::gasOilHysteresisParams(sgmax_out,
                                        shmax_out,
                                        somin_out,
                                        param);

    Scalar maxKrg = sgmax_out/0.88;
    Scalar maxSg = sgmax_out;
    BOOST_CHECK_CLOSE(0.5, maxSg, tol);
    Scalar Sncri = 0.12;
    Scalar killoughScalingParam = 0.1;
    Scalar C = 1 / Sncri - 1.0/0.88;
    Scalar Snr = maxSg / (1 + killoughScalingParam * (0.88 - maxSg) + C*maxSg );
    BOOST_CHECK_CLOSE(Snr, trappedSg, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, maxSg, maxKrg);

        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So/0.88, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughGasOilScanningWetting, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughGasOilWetting);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.0;
    Scalar tol = 1e-3;
    Scalar sgmax_out = 0.0;
    Scalar shmax_out = 0.0;
    Scalar somin_out = 0.0;
    Scalar trappedSo = 0.0;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        Scalar Khyst = linearScaledRelperm(Sg, Scalar(0.2), Scalar(1.0), Scalar(1.0));
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
        Scalar KhystO = linearScaledRelperm(So, trappedSo, Scalar(0.8), Scalar(1.0));
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    MaterialLaw::gasOilHysteresisParams(sgmax_out,
                                        shmax_out,
                                        somin_out,
                                        param);
    Scalar maxKrg = sgmax_out;
    Scalar maxSg = sgmax_out;
    BOOST_CHECK_CLOSE(1.0, maxKrg, tol);
    BOOST_CHECK_CLOSE(1.0, maxSg, tol);
    //Scalar Sncri = 0.12;
    //Scalar killoughScalingParam = 0.1;
    //Scalar C = 1 / Sncri - 1.0;
    //Scalar maxSo = 0.5;
    //Scalar maxKro = 0.5;
    //Scalar Snr = 1 / ( (C + killoughScalingParam) + 1.0/maxSo);
    Scalar trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
    BOOST_CHECK_CLOSE(trappedSg, 0.2, tol);
    trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
    BOOST_CHECK_SMALL(trappedSo, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        Scalar Khyst = linearScaledRelperm(Sg, Scalar(0.2), Scalar(1.0), Scalar(1.0));
        Scalar KhystO = linearScaledRelperm(So, trappedSo, Scalar(0.8), Scalar(1.0));
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar sgmax_out2= 0.0;
        Scalar shmax_out2= 0.0;
        Scalar somin_out2= 0.0;
        hysteresis.gasOilHysteresisParams(sgmax_out2,
                                          shmax_out2,
                                          somin_out2,
                                          0);


        // the maximum number shouldn't change during imbibition
        BOOST_CHECK_CLOSE(sgmax_out, sgmax_out2, tol);
        BOOST_CHECK_CLOSE(shmax_out, shmax_out2, tol);
        hysteresis_restart.setGasOilHysteresisParams(sgmax_out2, shmax_out2, somin_out2, 0);

        Scalar Sg = 0.5;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKillough3pBakerConnateWaterScanningWetting, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKillough3pBakerWetting);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.12;
    Scalar tol = 1e-3;
    Scalar trappedSo = 0.0;
    Scalar trappedSg = 0.0;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};

    //SWOF
    //0.12   0    1.0   0
    //1      1.0  0.0   0 /
    //0.12   0    1.0   0
    //1      1.0  0.0   0 /
    //SGOF
    //0      0    1.0   0
    //.88   1.0  0.0   0 /
    //0.2      0    1.0   0
    //.88   1.0  0.0   0 /

    for (int i = 0; i <= 50; ++ i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, Scalar(0.88), Scalar(1.0));
        Scalar Khyst0 = linearScaledRelperm(So, trappedSo, Scalar(0.88-0.2), Scalar(1.0));
        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst0, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
    Scalar sgmax_out = 0.0;
    Scalar shmax_out = 0.0;
    Scalar somin_out = 0.0;
    MaterialLaw::gasOilHysteresisParams(sgmax_out,
                                        shmax_out,
                                        somin_out,
                                        param);

    Scalar maxKrg = sgmax_out;
    Scalar maxSg = sgmax_out;
    BOOST_CHECK_CLOSE(1.0 - Sw, maxKrg, tol);
    BOOST_CHECK_CLOSE(1.0 - Sw, maxSg, tol);
    //Scalar Sncri = 0.12;
    //Scalar killoughScalingParam = 0.1;
    //Scalar maxSo = 0.5;
    //Scalar maxKro = 0.5/0.88;
    //Scalar C = 1 / Sncri - 1.0/0.88;
    //Scalar Snr = maxSg / (1 + killoughScalingParam * (0.88 - maxSg) + C*maxSg );
    BOOST_CHECK_CLOSE(trappedSg, 0.2, tol);
    trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
    BOOST_CHECK_SMALL(trappedSo, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);

        trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, Scalar(0.88), Scalar(1.0));
        Scalar KhystO = linearScaledRelperm(So, trappedSo, Scalar(0.88-0.2), Scalar(1.0));

        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        if (KhystO < tol) {
            BOOST_CHECK_SMALL(kr[Fixture<Scalar>::oilPhaseIdx], tol);
        } else {
            BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        }
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar sgmax_out2= 0.0;
        Scalar shmax_out2= 0.0;
        Scalar somin_out2= 0.0;
        hysteresis.gasOilHysteresisParams(sgmax_out2,
                                          shmax_out2,
                                          somin_out2,
                                          0);


        // the maximum number shouldn't change during imbibition
        BOOST_CHECK_CLOSE(sgmax_out, sgmax_out2, tol);
        BOOST_CHECK_CLOSE(shmax_out, shmax_out2, tol);
        hysteresis_restart.setGasOilHysteresisParams(sgmax_out2, shmax_out2, somin_out2, 0);

        Scalar Sg = 0.5;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKillough3pStone1ConnateWaterScanningWetting, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKillough3pStone1Wetting);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.12;
    Scalar tol = 1e-3;
    Scalar trappedSo = 0.0;
    Scalar trappedSg = 0.0;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);

        trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, Scalar(0.88), Scalar(1.0));
        Scalar KhystO = linearScaledRelperm(So, trappedSo, Scalar(0.88-0.2), Scalar(1.0));

        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        if (So < tol) {
           BOOST_CHECK_SMALL(kr[Fixture<Scalar>::oilPhaseIdx], tol);
        } else {
        BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        }
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
    Scalar sgmax_out = 0.0;
    Scalar shmax_out = 0.0;
    Scalar somin_out = 0.0;
    MaterialLaw::gasOilHysteresisParams(sgmax_out,
                                        shmax_out,
                                        somin_out,
                                        param);

    Scalar maxKrg = sgmax_out;
    Scalar maxSg = sgmax_out;
    BOOST_CHECK_CLOSE(1.0 - Sw, maxKrg, tol);
    BOOST_CHECK_CLOSE(1.0 - Sw, maxSg, tol);
    BOOST_CHECK_CLOSE(trappedSg, 0.2, tol);
    trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
    BOOST_CHECK_SMALL(trappedSo, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, Scalar(0.88), Scalar(1.0));
        Scalar KhystO = linearScaledRelperm(So, trappedSo, Scalar(0.88-0.2), Scalar(1.0));
        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        if (KhystO < tol) {
            BOOST_CHECK_SMALL(kr[Fixture<Scalar>::oilPhaseIdx], tol);
        } else {
            BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        }
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar sgmax_out2= 0.0;
        Scalar shmax_out2= 0.0;
        Scalar somin_out2= 0.0;
        hysteresis.gasOilHysteresisParams(sgmax_out2,
                                          shmax_out2,
                                          somin_out2,
                                          0);


        // the maximum number shouldn't change during imbibition
        BOOST_CHECK_CLOSE(sgmax_out, sgmax_out2, tol);
        BOOST_CHECK_CLOSE(shmax_out, shmax_out2, tol);
        hysteresis_restart.setGasOilHysteresisParams(sgmax_out2, shmax_out2, somin_out2, 0);

        Scalar Sg = 0.5;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
           BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKillough3pStone2ConnateWaterScanningWetting, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKillough3pStone2Wetting);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.12;
    Scalar tol = 1e-3;
    Scalar trappedSo = 0.0;
    Scalar trappedSg = 0.0;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, Scalar(0.88), Scalar(1.0));
        Scalar KhystO = linearScaledRelperm(So, trappedSo, Scalar(0.88-0.2), Scalar(1.0));

        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        if (So < tol) {
           BOOST_CHECK_SMALL(kr[Fixture<Scalar>::oilPhaseIdx], tol);
        } else {
        BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        }
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
    Scalar sgmax_out = 0.0;
    Scalar shmax_out = 0.0;
    Scalar somin_out = 0.0;
    MaterialLaw::gasOilHysteresisParams(sgmax_out,
                                        shmax_out,
                                        somin_out,
                                        param);

    Scalar maxKrg = sgmax_out;
    Scalar maxSg = sgmax_out;
    BOOST_CHECK_CLOSE(1.0 - Sw, maxKrg, tol);
    BOOST_CHECK_CLOSE(1.0 - Sw, maxSg, tol);
    BOOST_CHECK_CLOSE(trappedSg, 0.2, tol);
    trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
    BOOST_CHECK_SMALL(trappedSo, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sg = 1 - So - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/true);
        Scalar Khyst = linearScaledRelperm(Sg, trappedSg, Scalar(0.88), Scalar(1.0));
        Scalar KhystO = linearScaledRelperm(So, trappedSo, Scalar(0.88-0.2), Scalar(1.0));

        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        if (So < tol) {
           BOOST_CHECK_SMALL(kr[Fixture<Scalar>::oilPhaseIdx], tol);
        } else {
        BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        }
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar sgmax_out2= 0.0;
        Scalar shmax_out2= 0.0;
        Scalar somin_out2= 0.0;
        hysteresis.gasOilHysteresisParams(sgmax_out2,
                                          shmax_out2,
                                          somin_out2,
                                          0);


        // the maximum number shouldn't change during imbibition
        BOOST_CHECK_CLOSE(sgmax_out, sgmax_out2, tol);
        BOOST_CHECK_CLOSE(shmax_out, shmax_out2, tol);
        hysteresis_restart.setGasOilHysteresisParams(sgmax_out2, shmax_out2, somin_out2, 0);

        Scalar Sg = 0.5;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisCarlsonGasOilScanning, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringCarlsonGasOil);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sw = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    Scalar trappedSg = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/true);
    // if false the trapped saturation will be 0 during primary drainage
    Scalar trappedSg_active = MaterialLaw::trappedGasSaturation(param, /*maximumTrapping*/false);
    BOOST_CHECK_CLOSE(0.0, trappedSg_active, tol);
    Scalar sgmax_out = 0.0;
    Scalar shmax_out = 0.0;
    Scalar somin_out = 0.0;
    MaterialLaw::gasOilHysteresisParams(sgmax_out,
                                        shmax_out,
                                        somin_out,
                                        param);

    Scalar maxKrg = sgmax_out;
    Scalar maxSg = sgmax_out;
    BOOST_CHECK_CLOSE(0.5, maxKrg, tol);
    BOOST_CHECK_CLOSE(0.5, maxSg, tol);
    Scalar Si = 0.5 / ( 1.0/ (1.0 - 0.12)) + 0.12; //inverting the imb curve to find sg at krg(sg)=0.5
    Scalar delta = 0.5 - Si;
    BOOST_CHECK_CLOSE(0.12+delta, trappedSg, tol);

    // Check that drainage equals imbibition at turning point.
    using MaterialLawGasOil = typename Fixture<Scalar>::MaterialLaw::GasOilMaterialLaw::EffectiveLaw;
    const auto& realParams = param.template getRealParams<Opm::EclMultiplexerApproach::TwoPhase>();
    const auto& drainageParams = realParams.gasOilParams().drainageParams();
    const auto& imbibitionParams = realParams.gasOilParams().imbibitionParams();
    Scalar deltaSwImbKrn = realParams.gasOilParams().deltaSwImbKrn();
    BOOST_CHECK_CLOSE(MaterialLawGasOil::twoPhaseSatKrn(drainageParams, 0.5),
                      MaterialLawGasOil::twoPhaseSatKrn(imbibitionParams, 0.5 + deltaSwImbKrn),
                      tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar So = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);

        // get stranded gas saturation
        // that is the distance between the drainage and imbibition at sg
        // i.e. sg_i - sg_d + sg_r where sg_d is the solution of kr_d(s) = kr_i(sg)
        // for linear relperm the solution is just s = kr_i
        Scalar strandedSg = MaterialLaw::strandedGasSaturation(param, Sg, kr[Fixture<Scalar>::gasPhaseIdx]);
        BOOST_CHECK_CLOSE(strandedSg, Sg - kr[Fixture<Scalar>::gasPhaseIdx], tol);

        MaterialLaw::updateHysteresis(param, fs);
        Scalar Khyst = (Sg < trappedSg)? 0.0 : (Sg - trappedSg) * ( maxKrg/ (maxSg - trappedSg));

        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        // need to use SMALL to avoid failure between zero and epsilon
        BOOST_CHECK_SMALL(Khyst - kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar sgmax_out2= 0.0;
        Scalar shmax_out2= 0.0;
        Scalar somin_out2= 0.0;
        hysteresis.gasOilHysteresisParams(sgmax_out2,
                                          shmax_out2,
                                          somin_out2,
                                          0);


        // the maximum number shouldn't change during imbibition
        BOOST_CHECK_CLOSE(sgmax_out, sgmax_out2, tol);
        BOOST_CHECK_CLOSE(shmax_out, shmax_out2, tol);
        hysteresis_restart.setGasOilHysteresisParams(sgmax_out2, shmax_out2, somin_out2, 0);

        Scalar Sg = 0.5;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}

// The gas-oil curves of a three-phase run count the connate water with the gas.
// It must not enter the gas that is trapped or stranded, whatever the hysteresis
// model. Nothing is trapped on the drainage curve. The stranded gas is what is
// left without the mobile gas, which has the same relative permeability on the
// drainage curve.
BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisGasLeftBehindWithConnateWater, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr auto gasPhaseIdx = Fixture<Scalar>::gasPhaseIdx;
    constexpr Scalar connate = 0.12;
    constexpr Scalar mobileRange = 0.84; // from the critical to the maximum gas saturation
    constexpr Scalar tol = 1e-5;

    const auto deck = [](const std::string& threePhase, const std::string& ehystr)
    {
        return R"(
    RUNSPEC
    DIMENS
       1 1 1 /
    TABDIMS
     2 /
    OIL
    GAS
    WATER
    GRID
    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /
    TOPS
       1*0 /
    PORO
      1*0.15 /
    EHYSTR
      )" + ehystr + R"(
    SATOPTS
      HYSTER /
    PROPS
    )" + threePhase + R"(
    SWOF
    0.12   0    1.0   0
    1      1.0  0.0   0 /
    0.12   0    1.0   0
    1      1.0  0.0   0 /
    SGOF
    0      0    1.0   0
    0.04   0    0.9   0
    0.88   1.0  0.0   0 /
    0      0    1.0   0
    0.2    0    0.7   0
    0.88   1.0  0.0   0 /
    REGIONS
    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";
    };

    for (const auto* threePhase : {"", "STONE1", "STONE2"}) {
        for (const auto* ehystr : {"0.1 0 0.1 1* KR /", "0.1 1 0.1 1* KR /", "0.1 0 0.1 1* BOTH /",
                                   "0.1 2 0.1 1* KR /", "0.1 3 0.1 1* KR /", "0.1 4 0.1 1* KR /"})
        {
            BOOST_TEST_CONTEXT(threePhase << " EHYSTR " << ehystr) {
                const Opm::EclipseState eclState(Opm::Parser{}.parseString(deck(threePhase, ehystr)));
                MaterialLawManager hysteresis;
                hysteresis.initFromState(eclState);
                hysteresis.initParamsForElements(eclState, 1, doOldLookup, doNothing);
                auto& param = hysteresis.materialLawParams(0);

                const auto krgAt = [&](const Scalar Sg) {
                    typename Fixture<Scalar>::FluidState fs;
                    fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, connate);
                    fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, 1 - connate - Sg);
                    fs.setSaturation(gasPhaseIdx, Sg);
                    std::array<Scalar, Fixture<Scalar>::numPhases> kr{};
                    MaterialLaw::updateHysteresis(param, fs);
                    MaterialLaw::relativePermeabilities(kr, param, fs);
                    return kr[gasPhaseIdx];
                };

                // Without mobile gas the gas present is the limit.
                const auto strandedAt = [&param](const Scalar Sg, const Scalar krg) {
                    return std::min(Sg, MaterialLaw::strandedGasSaturation(param, Sg, krg));
                };

                for (int i = 0; i <= 50; ++i) {
                    const Scalar Sg = Scalar(i) / 100;
                    const Scalar krg = krgAt(Sg);
                    BOOST_CHECK_SMALL(MaterialLaw::trappedGasSaturation(param, false), tol);
                    BOOST_CHECK_SMALL(strandedAt(Sg, krg) - (Sg - krg * mobileRange), tol);
                }
                for (int i = 49; i >= 0; --i) {
                    const Scalar Sg = Scalar(i) / 100;
                    const Scalar krg = krgAt(Sg);
                    const Scalar trapped = MaterialLaw::trappedGasSaturation(param, false);
                    BOOST_CHECK_GT(trapped, Scalar(0.04));
                    BOOST_CHECK_LT(trapped, Scalar(0.2) + tol);
                    BOOST_CHECK_EQUAL(krg > tol, Sg > trapped + tol);
                    BOOST_CHECK_SMALL(strandedAt(Sg, krg) - (Sg - krg * mobileRange), tol);
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughOilWater, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughOilWater);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sg = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 100; ++ i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sw = 1 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    for (int i = 100; i >= 0; -- i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sw = 1 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);

        Scalar Khyst = (Sw < 0.12)? 1.0 : So * (1 / (1 - 0.12));

        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughOilWaterScanning, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughOilWaterScanning);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sg = 0.0;
    Scalar tol = 1e-3;

    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar Sw = Scalar(i) / 100;
        Scalar So = 1 - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);

        Scalar Khyst = (So < 0.12)? 0.0 : (So - 0.12) * ( 1.0/ (1.0 - 0.12));

        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    Scalar trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/false);
    Scalar somax_out = 0.0;
    Scalar swmax_out = 0.0;
    Scalar swmin_out = 0.0;
    MaterialLaw::oilWaterHysteresisParams(somax_out,
                                          swmax_out,
                                          swmin_out,
                                          param);

    Scalar maxKro = somax_out;
    Scalar maxSo = somax_out;
    BOOST_CHECK_CLOSE(1.0, maxKro, tol);
    BOOST_CHECK_CLOSE(1.0, maxSo, tol);
    BOOST_CHECK_CLOSE(0.12, trappedSo, tol);
    BOOST_CHECK_CLOSE(swmin_out, 1 - somax_out, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar Sw = Scalar(i) / 100;
        Scalar So = 1 - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);

        Scalar Khyst = (So < trappedSo)? 0.0 : (So - trappedSo) * ( maxKro/ (maxSo - trappedSo));

        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar somax_out2 = 0.0;
        Scalar swmax_out2 = 0.0;
        Scalar swmin_out2 = 0.0;
        hysteresis.oilWaterHysteresisParams(somax_out2,
                                            swmax_out2,
                                            swmin_out2,
                                            0);
        // the maximum oil saturation shouldn't change during imbibition
        BOOST_CHECK_CLOSE(somax_out, somax_out2, tol);
        hysteresis_restart.setOilWaterHysteresisParams(somax_out2, swmax_out2, swmin_out2, 0);

        Scalar So = 0.5;
        Scalar Sw = 1.0 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}


BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughWettingOilWater, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughWettingOilWater);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sg = 0.0;
    Scalar tol = 1e-3;
    Scalar Swl = 0.12;
    Scalar somax_out = 0.0;
    Scalar swmax_out = 0.0;
    Scalar swmin_out = 0.0;
    Scalar trappedSo = Swl;
    Scalar trappedSw = 0.0;
    //SWOF
    //0.12      0    1.0   0
    //1      1.0  0.0   0 /
    //0.12     0    1.0   0
    //0.8    1.0  0.0   0 /

    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar Sw = Swl + (Scalar(i) / 100);
        Scalar So = 1 - Sw;

        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);


        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);

        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/false);
        trappedSw = MaterialLaw::trappedWaterSaturation(param);
        MaterialLaw::oilWaterHysteresisParams(somax_out,
                                            swmax_out,
                                            swmin_out,
                                            param);
        Scalar Khyst = linearScaledRelperm(So, trappedSo, somax_out, Scalar(1.0));
        Scalar Kw = linearScaledRelperm(Sw, trappedSw, Scalar(0.8), Scalar(1.0));
        BOOST_CHECK_CLOSE(Kw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/false);
    MaterialLaw::oilWaterHysteresisParams(somax_out,
                                        swmax_out,
                                        swmin_out,
                                        param);

    Scalar maxKro = somax_out;
    Scalar maxSo = somax_out;
    BOOST_CHECK_CLOSE(1.0-Swl, maxKro, tol);
    BOOST_CHECK_CLOSE(1.0-Swl, maxSo, tol);
    BOOST_CHECK_CLOSE(1.0-0.8, trappedSo, tol);
    BOOST_CHECK_CLOSE(swmin_out, 1 - somax_out, tol);


    trappedSw = MaterialLaw::trappedWaterSaturation(param);
    Scalar Swcri = 0.12;
    //Scalar Swmaxd = 1.0;
    //Scalar maxSw = 0.5+Swl;
    //Scalar maxKrw = (0.5+Swl)/(1-Swl);
    //Scalar killoughScalingParam = 0.1;
    //Scalar Cw = 1 / (Swcri - Swcrd + 1.0e-12) - 1.0/(Swmaxd - Swcrd);
    //Scalar Swr = 1 / ( (Cw + killoughScalingParam) + 1.0/maxSw);
    BOOST_CHECK_CLOSE(Swcri, trappedSw, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar Sw = Scalar(i) / 100 + Swl;
        Scalar So = 1 - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/false);
        MaterialLaw::oilWaterHysteresisParams(somax_out,
                                            swmax_out,
                                            swmin_out,
                                            param);
        Scalar Khyst = linearScaledRelperm(So, trappedSo, somax_out, Scalar(1.0));
        Scalar Kw = linearScaledRelperm(Sw, trappedSw, Scalar(0.8), Scalar(1.0));
        BOOST_CHECK_CLOSE(Kw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar somax_out2 = 0.0;
        Scalar swmax_out2 = 0.0;
        Scalar swmin_out2 = 0.0;
        hysteresis.oilWaterHysteresisParams(somax_out2,
                                            swmax_out2,
                                            swmin_out2,
                                            0);
        // the maximum oil saturation shouldn't change during imbibition
        BOOST_CHECK_CLOSE(somax_out, somax_out2, tol);
        hysteresis_restart.setOilWaterHysteresisParams(somax_out2, swmax_out2, swmin_out2, 0);

        Scalar So = 0.5;
        Scalar Sw = 1.0 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKillough3pBakerScanning, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKillough3phaseBaker);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sg = 0.0;
    Scalar tol = 1e-3;

    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar Sw = Scalar(i) / 100;
        Scalar So = 1 - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);

        Scalar Khyst = linearScaledRelperm(So, Scalar(0.12), Scalar(1.0), Scalar(1.0));
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    Scalar trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/false);
    Scalar somax_out = 0.0;
    Scalar swmax_out = 0.0;
    Scalar swmin_out = 0.0;
    MaterialLaw::oilWaterHysteresisParams(somax_out,
                                          swmax_out,
                                          swmin_out,
                                          param);

    Scalar maxKro = somax_out;
    Scalar maxSo = somax_out;
    BOOST_CHECK_CLOSE(1.0, maxKro, tol);
    BOOST_CHECK_CLOSE(1.0, maxSo, tol);
    BOOST_CHECK_CLOSE(0.12, trappedSo, tol);
    BOOST_CHECK_CLOSE(swmin_out, 1 - somax_out, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar Sw = Scalar(i) / 100;
        Scalar So = 1 - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);

        Scalar Khyst = linearScaledRelperm(So, trappedSo, maxSo, maxKro);
        BOOST_CHECK_CLOSE(Sw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar somax_out2 = 0.0;
        Scalar swmax_out2 = 0.0;
        Scalar swmin_out2 = 0.0;
        hysteresis.oilWaterHysteresisParams(somax_out2,
                                            swmax_out2,
                                            swmin_out2,
                                            0);
        // the maximum oil saturation shouldn't change during imbibition
        BOOST_CHECK_CLOSE(somax_out, somax_out2, tol);
        hysteresis_restart.setOilWaterHysteresisParams(somax_out2, swmax_out2, swmin_out2, 0);

        Scalar So = 0.5;
        Scalar Sw = 1.0 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}


BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughWetting3phaseBaker, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughWetting3phaseBaker);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar Sg = 0.0;
    Scalar tol = 1e-3;

    //SWOF
    //0      0    1.0   0
    //1      1.0  0.0   0 /
    //0.12     0    1.0   0
    //1.0    1.0  0.0   0 /

    //SGOF
    //0      0    1.0   0
    //1      1.0  0.0   0 /
    //0.12     0    1.0   0
    //0.88    1.0  0.0   0 /
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++ i) {
        Scalar Sw = Scalar(i) / 100;
        Scalar So = 1 - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);


        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        Scalar Khyst = linearScaledRelperm(Sw, Scalar(0.12), Scalar(1.0), Scalar(1.0));
        Scalar KhystO = linearScaledRelperm(So, Scalar(0.0), Scalar(1.0 - 0.12), Scalar(1.0));

        if (Khyst < tol) {
           BOOST_CHECK_SMALL(kr[Fixture<Scalar>::waterPhaseIdx], tol);
        } else {
            BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        }
        BOOST_CHECK_CLOSE(KhystO, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    Scalar trappedSo = MaterialLaw::trappedOilSaturation(param, /*maximumTrapping*/false);
    Scalar somax_out = 0.0;
    Scalar swmax_out = 0.0;
    Scalar swmin_out = 0.0;
    MaterialLaw::oilWaterHysteresisParams(somax_out,
                                        swmax_out,
                                        swmin_out,
                                        param);

    Scalar maxKro = somax_out;
    Scalar maxSo = somax_out;
    BOOST_CHECK_CLOSE(1.0, maxKro, tol);
    BOOST_CHECK_CLOSE(1.0, maxSo, tol);
    BOOST_CHECK_SMALL(trappedSo, tol);

    //Scalar maxSw = 0.5;
    Scalar trappedSw = MaterialLaw::trappedWaterSaturation(param);
    //Scalar Swcri = 0.12;
    //Scalar killoughScalingParam = 0.1;
    //Scalar Cw = 1 / Swcri - 1.0;
    //Scalar Swr = 1 / ( (Cw + killoughScalingParam) + 1.0/maxSw);
    //BOOST_CHECK_CLOSE(Swr, trappedSw, tol);
    BOOST_CHECK_SMALL(trappedSw, tol);

    for (int i = 50; i >= 0; -- i) {
        Scalar Sw = Scalar(i) / 100;
        Scalar So = 1 - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        Scalar Khyst = linearScaledRelperm(Sw, Scalar(0.12), Scalar(1.0), Scalar(1.0));
        Scalar KhystOil = linearScaledRelperm(So, Scalar(0.0), Scalar(1.0 - 0.12), Scalar(1.0));
        if (Khyst < tol) {
           BOOST_CHECK_SMALL(kr[Fixture<Scalar>::waterPhaseIdx], tol);
        } else {
            BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        }
        BOOST_CHECK_CLOSE(KhystOil, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // test restart
    {
        MaterialLawManager hysteresis_restart;
        hysteresis_restart.initFromState(eclState);
        hysteresis_restart.initParamsForElements(eclState, n, doOldLookup, doNothing);
        Scalar somax_out2 = 0.0;
        Scalar swmax_out2 = 0.0;
        Scalar swmin_out2 = 0.0;
        hysteresis.oilWaterHysteresisParams(somax_out2,
                                            swmax_out2,
                                            swmin_out2,
                                            0);
        // the maximum oil saturation shouldn't change during imbibition
        BOOST_CHECK_CLOSE(somax_out, somax_out2, tol);
        hysteresis_restart.setOilWaterHysteresisParams(somax_out2, swmax_out2, swmin_out2, 0);

        Scalar So = 0.5;
        Scalar Sw = 1.0 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        const auto& param_restart = hysteresis_restart.materialLawParams(0);
        std::array<Scalar,numPhases> kr_restart = {0.0, 0.0, 0.0};
        MaterialLaw::relativePermeabilities(kr_restart,
                                            param_restart,
                                            fs);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        for (int phaseIdx = 0; phaseIdx < numPhases; ++phaseIdx) {
            BOOST_CHECK_CLOSE(kr_restart[phaseIdx], kr[phaseIdx], tol);
        }
    }
}
BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughGasWater, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughGasWater);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar So = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 90; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Krw = linearScaledRelperm(Sw, Scalar(0.2), Scalar(1.0), Scalar(1.0));
        BOOST_CHECK_CLOSE(Krw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    for (int i = 90; i >= 0; -- i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Krw = linearScaledRelperm(Sw, Scalar(0.2), Scalar(1.0), Scalar(1.0));
        Scalar Khyst = linearScaledRelperm(Sg, Scalar(0.5), Scalar(0.9), Scalar(0.9));
        BOOST_CHECK_CLOSE(Krw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughGasWaterEndScale, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringKilloughGasWaterEndScale);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    Scalar So = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 90; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Krw = linearScaledRelperm(Sw, Scalar(0.2), Scalar(1.0), Scalar(1.0));
        BOOST_CHECK_CLOSE(Krw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
    for (int i = 90; i >= 0; -- i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Krw = linearScaledRelperm(Sw, Scalar(0.2), Scalar(1.0), Scalar(1.0));
        Scalar Khyst = linearScaledRelperm(Sg, Scalar(0.5), Scalar(0.9), Scalar(0.9));
        BOOST_CHECK_CLOSE(Krw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Khyst, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKrEndpointScaling, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringGasWaterKrEndScale);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = manager.materialLawParams(0);
    Scalar So = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 80; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr, param, fs);

        // KRW = 0.6 scales the tabulated (unscaled) water relperm, which is
        // linear from (Swcr=0.2, 0) to (Swu=1.0, 1.0).
        Scalar Krw = linearScaledRelperm(Sw, Scalar(0.2), Scalar(1.0), Scalar(0.6));
        // KRG = 0.5 scales the tabulated (unscaled) gas relperm, which is
        // linear from (Sgcr=0.0, 0) to (Sgu=0.8, 1.0).
        Scalar Krg = linearScaledRelperm(Sg, Scalar(0.0), Scalar(0.8), Scalar(0.5));
        BOOST_CHECK_CLOSE(Krw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Krg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

// Gas-water hysteresis deck (relperm hysteresis model 1, i.e. the water
// relperm always follows the imbibition curve) with ENDSCALE. The vertical
// end-point scaling keywords are injected through 'scaling' so that the same
// deck can be used with and without them. Saturation scaling is a no-op as the
// tables' end points are used as they are. The critical gas saturation of 0.2
// puts the three-point (KRWR) water relperm point at Sw = 0.8.
static std::string gasWaterImbibitionKrEndScaleDeck(const std::string& scaling)
{
    return R"(
    RUNSPEC
    DIMENS
       1 1 1 /
    TABDIMS
     2 /
    WATER
    GAS
    ENDSCALE
    /
    GRID
    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /
    TOPS
       1*0 /
    PORO
      1*0.15 /
    EHYSTR
      0.1 1 0.1 1* BOTH /
    SATOPTS
      HYSTER /
    PROPS
    SGFN
    0.0 0.0 0.0
    0.2 0.0 0.0
    0.8 1.0 0.0 /
    0.0 0.0 0.0
    0.2 0.0 0.0
    0.8 1.0 0.0 /
    SWFN
    0.2 0.0 0.0
    1.0 1.0 0.0 /
    0.2 0.0 0.0
    1.0 1.0 0.0 /
)" + scaling + R"(
    REGIONS
    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";
}

// The imbibition-only end-point keywords (IKRW, IKRWR) must be honoured even
// if the corresponding drainage keywords (KRW, KRWR) are absent. Previously
// EclEpsConfig only looked for the drainage keywords, so the imbibition
// scaling was silently ignored.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterImbibitionOnlyKrEndpointScaling, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    // krwMax is the expected water relperm at Sw = 1, krwr the expected one at
    // the three-point scaling point Sw = 0.8 (negative if not scaled).
    const auto check = [](const std::string& scaling, const Scalar krwMax, const Scalar krwr)
    {
        Opm::Parser parser;
        const auto deck = parser.parseString(gasWaterImbibitionKrEndScaleDeck(scaling));
        const Opm::EclipseState eclState(deck);

        const std::size_t n = eclState.getInputGrid().getCartesianSize();

        MaterialLawManager manager;
        manager.initFromState(eclState);
        manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
        auto& param = manager.materialLawParams(0);

        std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
        // Drain to Sg = 0.5 and imbibe back to Sg = 0.
        std::vector<int> sgPercent;
        for (int i = 0; i <= 50; ++i) {
            sgPercent.push_back(i);
        }
        for (int i = 49; i >= 0; --i) {
            sgPercent.push_back(i);
        }
        for (const int i : sgPercent) {
            const Scalar Sg = Scalar(i) / 100;
            const Scalar Sw = 1 - Sg;
            typename Fixture<Scalar>::FluidState fs;
            fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
            fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, 0.0);
            fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

            MaterialLaw::relativePermeabilities(kr, param, fs);
            MaterialLaw::updateHysteresis(param, fs);

            Scalar Krw = linearScaledRelperm(Sw, Scalar(0.2), Scalar(1.0), krwMax);
            if (krwr >= 0) {
                // Piecewise linear: (0.2, 0) - (0.8, krwr) - (1.0, krwMax)
                Krw = (Sw <= Scalar(0.8))
                    ? linearScaledRelperm(Sw, Scalar(0.2), Scalar(0.8), krwr)
                    : krwr + (krwMax - krwr) * (Sw - Scalar(0.8)) / Scalar(0.2);
            }
            // Compare absolutely as the expected value is zero for Sw <= 0.2.
            BOOST_CHECK_SMALL(Krw - kr[Fixture<Scalar>::waterPhaseIdx], Scalar(1e-5));
        }

        // Just beyond the end of the tables, where the drainage and imbibition
        // end saturations coincide, the water relperm must stay continuous
        // (flat at the imbibition value), not jump to the drainage end value.
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Scalar(1.00001));
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, 0.0);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, 0.0);
        MaterialLaw::relativePermeabilities(kr, param, fs);
        BOOST_CHECK_SMALL(kr[Fixture<Scalar>::waterPhaseIdx] - krwMax, Scalar(1e-4));
    };

    // No end-point scaling keywords: tabulated values.
    check("", Scalar(1.0), Scalar(-1));
    // Imbibition-only maximum (IKRW).
    check("IKRW\n 1*0.5 /\n", Scalar(0.5), Scalar(-1));
    // Imbibition-only three-point scaling (IKRWR below IKRW).
    check("IKRWR\n 1*0.25 /\nIKRW\n 1*0.5 /\n", Scalar(0.5), Scalar(0.25));
}

// Gas-water hysteresis deck with separate drainage (region 1) and imbibition
// (region 2) tables given as strings, the EHYSTR record and extra keywords.
static std::string gasWaterHysteresisDeck(const std::string& ehystr,
                                          const std::string& sgfnDrain,
                                          const std::string& sgfnImb,
                                          const std::string& swfnDrain,
                                          const std::string& swfnImb,
                                          const std::string& extra = "")
{
    return R"(
    RUNSPEC
    DIMENS
       1 1 1 /
    TABDIMS
     2 /
    WATER
    GAS
    ENDSCALE
    /
    GRID
    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /
    TOPS
       1*0 /
    PORO
      1*0.15 /
    EHYSTR
      )" + ehystr + R"(
    SATOPTS
      HYSTER /
    PROPS
    SGFN
    )" + sgfnDrain + "\n    " + sgfnImb + R"(
    SWFN
    )" + swfnDrain + "\n    " + swfnImb + "\n" + extra + R"(
    REGIONS
    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";
}

// Evaluate the relperms of a one-cell gas-water deck along a saturation path
// (given as gas saturations). Returns {krw, krg} for each point.
template <class Scalar>
static std::vector<std::array<Scalar,2>> gasWaterRelpermPath(const std::string& deckString,
                                                             const std::vector<Scalar>& sgPath)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;

    Opm::Parser parser;
    const auto deck = parser.parseString(deckString);
    const Opm::EclipseState eclState(deck);
    const std::size_t n = eclState.getInputGrid().getCartesianSize();

    MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = manager.materialLawParams(0);

    std::vector<std::array<Scalar,2>> result;
    std::array<Scalar,Fixture<Scalar>::numPhases> kr = {0.0, 0.0, 0.0};
    for (const Scalar Sg : sgPath) {
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, 1 - Sg);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, 0.0);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::relativePermeabilities(kr, param, fs);
        MaterialLaw::updateHysteresis(param, fs);
        result.push_back({kr[Fixture<Scalar>::waterPhaseIdx], kr[Fixture<Scalar>::gasPhaseIdx]});
    }
    return result;
}

// EHYSTR with item 15 (extend the imbibition water relperm beyond the imbibition
// table) set to \c extend; items 6-14 take their defaults.
static std::string ehystrExtension(const std::string& model, const bool extend)
{
    return "0.1 " + model + " 0.1 1* BOTH 1* 1* 1* 1* 1* 1* 1* 1* 1* " + (extend ? "1" : "0") + " /";
}

// Models 1 and 3: the imbibition SWFN table ends at Sw = 0.7 with Krw = 0.3,
// while the drainage table runs to Sw = 1 with Krw = 1. Within the imbibition
// table its values are used; beyond it, with EHYSTR item 15 = 1, Krw is
// interpolated linearly in saturation to the drainage value at Sw = 1 (Sg = 0),
// and with item 15 = 0 it is held flat at 0.3. Item 15 defaults to 1.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterTruncatedImbibitionTableModels13, Scalar, Types)
{
    const std::string sgfn = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    0.7 0.3 0.0 /";

    for (const char* model : {"1", "3"}) {
        const std::vector<Scalar> sgPath = {0.0, 0.15, 0.30, 0.4, 0.5};
        const Scalar tol = 1e-4;

        // item 15 = 0: flat extrapolation
        {
            const auto krFlat = gasWaterRelpermPath<Scalar>(
                gasWaterHysteresisDeck(ehystrExtension(model, false), sgfn, sgfn, swfnDrain, swfnImb), sgPath);
            BOOST_CHECK_SMALL(krFlat[0][0] - Scalar(0.3), tol);
            BOOST_CHECK_SMALL(krFlat[1][0] - Scalar(0.3), tol);
            BOOST_CHECK_SMALL(krFlat[2][0] - Scalar(0.3), tol);
        }

        // the default is item 15 = 1
        const auto krDefault = gasWaterRelpermPath<Scalar>(
            gasWaterHysteresisDeck(std::string("0.1 ") + model + " 0.1 1* BOTH /", sgfn, sgfn, swfnDrain, swfnImb), sgPath);
        const auto krExplicit = gasWaterRelpermPath<Scalar>(
            gasWaterHysteresisDeck(ehystrExtension(model, true), sgfn, sgfn, swfnDrain, swfnImb), sgPath);
        for (std::size_t i = 0; i < sgPath.size(); ++i) {
            BOOST_CHECK_EQUAL(krDefault[i][0], krExplicit[i][0]);
        }

        const auto deckString = gasWaterHysteresisDeck(ehystrExtension(model, true),
                                                       sgfn, sgfn, swfnDrain, swfnImb);
        const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
        // Sg = 0 (Sw = 1): drainage end point
        BOOST_CHECK_SMALL(kr[0][0] - Scalar(1.0), tol);
        // Sg = 0.15 (Sw = 0.85): halfway between (0.7, 0.3) and (1.0, 1.0)
        BOOST_CHECK_SMALL(kr[1][0] - Scalar(0.65), tol);
        // Sg = 0.30 (Sw = 0.7): end of the imbibition table
        BOOST_CHECK_SMALL(kr[2][0] - Scalar(0.3), tol);
        // Sg = 0.4 (Sw = 0.6): inside the imbibition table
        BOOST_CHECK_SMALL(kr[3][0] - Scalar(0.3 * 0.4 / 0.5), tol);
        BOOST_CHECK_SMALL(kr[4][0] - Scalar(0.3 * 0.3 / 0.5), tol);
    }
}

// Model 4 (Killough) with the same truncated imbibition table: after drainage
// to Sg = 0.6 and imbibition back to Sg = 0 the water relperm must be finite and
// free of jumps across the table end (Sg = 0.3) and the trapped gas saturation,
// rise monotonically towards the drainage end point below the trapped gas
// saturation, and reach the drainage value (1.0) at Sg = 0. Above the table end
// the Killough model itself is not monotone for these tables, so only the
// interval affected by the interpolation is checked for monotonicity.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterTruncatedImbibitionTableKillough, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    0.7 0.3 0.0 /";
    const auto deckString = gasWaterHysteresisDeck("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 1 /",
                                                   sgfnDrain, sgfnImb, swfnDrain, swfnImb);

    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 60; ++i) {
        sgPath.push_back(Scalar(i) / 100);
    }
    for (int i = 59; i >= 0; --i) {
        sgPath.push_back(Scalar(i) / 100);
    }
    const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);

    // imbibition branch: from index 61 (Sg = 0.59) down to Sg = 0
    for (std::size_t i = 61; i < kr.size(); ++i) {
        BOOST_CHECK(std::isfinite(kr[i][0]));
        const Scalar jump = kr[i][0] - kr[i - 1][0];
        BOOST_CHECK_LT(std::abs(jump), Scalar(0.15));
        if (sgPath[i] <= Scalar(0.3)) {
            // around and below the table end and the trapped gas saturation: no
            // jump at the anchor ...
            BOOST_CHECK_LT(std::abs(jump), Scalar(0.05));
        }
        if (sgPath[i] <= Scalar(0.25)) {
            // ... and Krw rises towards the drainage end point
            BOOST_CHECK_GT(jump, Scalar(0.0));
        }
    }
    BOOST_CHECK_SMALL(kr.back()[0] - Scalar(1.0), Scalar(1e-4));
}

// The same Killough case without the extension (EHYSTR item 15 = 0):
// Krw is held flat beyond the end of the imbibition table. It must
// still be continuous at the trapped gas saturation, where the table (0.3) would
// differ from the Killough value, and must not reach the drainage end point.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterTruncatedImbibitionTableKilloughNoExtension, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    0.7 0.3 0.0 /";
    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 60; ++i) {
        sgPath.push_back(Scalar(i) / 100);
    }
    for (int i = 59; i >= 0; --i) {
        sgPath.push_back(Scalar(i) / 100);
    }

    std::vector<std::vector<std::array<Scalar, 2>>> krs;
    for (const char* ehystr : {"0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 0 /"}) {
        const auto deckString = gasWaterHysteresisDeck(ehystr, sgfnDrain, sgfnImb, swfnDrain, swfnImb);
        krs.push_back(gasWaterRelpermPath<Scalar>(deckString, sgPath));
    }

    const auto& kr = krs[0];
    for (std::size_t i = 61; i < kr.size(); ++i) {
        BOOST_CHECK(std::isfinite(kr[i][0]));
        // no jump across the table end (Sg = 0.3) and the trapped gas saturation
        BOOST_CHECK_LT(std::abs(kr[i][0] - kr[i - 1][0]), Scalar(0.05));
    }
    // flat beyond the table end: constant below Sg = 0.2, well below the drainage
    // end point
    BOOST_CHECK_SMALL(kr.back()[0] - kr[kr.size() - 15][0], Scalar(1e-4));
    BOOST_CHECK_LT(kr.back()[0], Scalar(0.5));
}

// Model 4 with a zero imbibition water relperm (IKRW = 0): Krwi_snrmax and
// Krwi_snmax are both zero, which must not turn the value below the trapped gas
// saturation into NaN.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughZeroImbibitionKrw, Scalar, Types)
{
    const std::string sgfn = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    0.7 0.3 0.0 /";
    const auto deckString = gasWaterHysteresisDeck("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 /",
                                                   sgfn, sgfn, swfnDrain, swfnImb,
                                                   "IKRW\n 1*0.0 /\n");
    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 60; ++i) {
        sgPath.push_back(Scalar(i) / 100);
    }
    sgPath.push_back(Scalar(0.0)); // back to zero gas saturation
    const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
    BOOST_CHECK(std::isfinite(kr.back()[0]));
    BOOST_CHECK_GE(kr.back()[0], Scalar(0.0));

    // gradual return through the Killough scanning curve (above the trapped
    // saturation): Krwi_snrmax - Krwi_snmax = 0 must not give NaN either
    std::vector<Scalar> sgPath2;
    for (int i = 0; i <= 60; ++i) {
        sgPath2.push_back(Scalar(i) / 100);
    }
    for (int i = 59; i >= 0; --i) {
        sgPath2.push_back(Scalar(i) / 100);
    }
    const auto kr2 = gasWaterRelpermPath<Scalar>(deckString, sgPath2);
    for (std::size_t i = 61; i < kr2.size(); ++i) {
        BOOST_CHECK(std::isfinite(kr2[i][0]));
        BOOST_CHECK_GE(kr2[i][0], Scalar(-1e-6));
        // never above the drainage value (Sw - 0.2) / 0.8
        BOOST_CHECK_LE(kr2[i][0], (Scalar(0.8) - sgPath2[i]) / Scalar(0.8) + Scalar(1e-5));
    }
}

// Model 4 with a drainage critical gas saturation Sgcr = 0.1: if the maximum gas
// saturation stays below Sgcr nothing is trapped, so after a reversal Krw must
// stay on the drainage curve instead of switching to the (lower) imbibition table.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughReversalBelowCriticalGas, Scalar, Types)
{
    const std::string sgfn = "0.0 0.0 0.0\n    0.1 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    1.0 0.5 0.0 /";
    const auto deckString = gasWaterHysteresisDeck("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 /",
                                                   sgfn, sgfn, swfnDrain, swfnImb);
    for (const Scalar sgMax : {0.05, 0.08}) {
        std::vector<Scalar> sgPath;
        const int n = static_cast<int>(std::round(sgMax * 100));
        for (int i = 0; i <= n; ++i) {
            sgPath.push_back(Scalar(i) / 100);
        }
        for (int i = n - 1; i >= 0; --i) {
            sgPath.push_back(Scalar(i) / 100);
        }
        const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
        for (int i = 0; i < n; ++i) {
            // the point on the way back equals the one on the way up
            BOOST_CHECK_SMALL(kr[n + 1 + (n - 1 - i)][0] - kr[i][0], Scalar(1e-5));
            // and equals the drainage curve (Sw - 0.2) / 0.8
            BOOST_CHECK_SMALL(kr[i][0] - (Scalar(0.8) - sgPath[i]) / Scalar(0.8), Scalar(1e-4));
        }
    }
}

// Model 4 with full-range imbibition tables whose Krw is half the drainage Krw:
// the scanning curve ends at Krwi_snr at the trapped gas saturation, which
// differs from the imbibition table value there. Krw must not jump when the gas
// saturation passes the trapped value, and must end at the imbibition table's
// end point (0.5 at Sg = 0).
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughNoJumpAtTrappedSaturation, Scalar, Types)
{
    const std::string sgfn = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    1.0 0.5 0.0 /";
    const auto deckString = gasWaterHysteresisDeck("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 /",
                                                   sgfn, sgfnImb, swfnDrain, swfnImb);
    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 400; ++i) {
        sgPath.push_back(Scalar(i) / 1000);
    }
    for (int i = 399; i >= 0; --i) {
        sgPath.push_back(Scalar(i) / 1000);
    }
    const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
    // the steps are 0.001 in Sg, so the slope of Krw is at most ~0.002 per step
    for (std::size_t i = 402; i < kr.size(); ++i) {
        BOOST_CHECK_LT(std::abs(kr[i][0] - kr[i - 1][0]), Scalar(0.01));
    }
    BOOST_CHECK_SMALL(kr.back()[0] - Scalar(0.5), Scalar(1e-4));
}

// Model 4 with Sgcr = 0.1 and a reversal at a gas saturation just above it
// (Sg = 0.11): the trapped saturation is then only just below the maximum, so
// the end value of the scanning curve must approach the drainage value there
// instead of keeping a finite offset (Sncrt/Sncri with Sncrd > 0). Krw must not
// jump right after the reversal.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughReversalJustAboveCriticalGas, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.1 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    0.7 0.1 0.0 /";
    const auto deckString = gasWaterHysteresisDeck("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 /",
                                                   sgfnDrain, sgfnImb, swfnDrain, swfnImb);
    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 110; ++i) {
        sgPath.push_back(Scalar(i) / 1000);
    }
    for (int i = 109; i >= 0; --i) {
        sgPath.push_back(Scalar(i) / 1000);
    }
    const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
    // The offset at the trapped saturation scales with the excursion above Sgcr
    // (0.01 here); with the former Sncrt/Sncri factor the first step after the
    // reversal jumped by ~0.19, now by ~0.02.
    for (std::size_t i = 111; i < kr.size(); ++i) {
        BOOST_CHECK_LT(std::abs(kr[i][0] - kr[i - 1][0]), Scalar(0.05));
    }
}

// Model 4 (item 13 = 1): above the trapped gas saturation the wetting-phase
// scanning curve lies between the bounding drainage and imbibition curves at the
// same water saturation, e.g. it stays on the drainage curve if the imbibition
// Krw equals the drainage Krw (the end value Krwi_snr would otherwise pull it
// above drainage).
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughScanningCurveBounded, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    0.6 0.25 0.0\n    1.0 1.0 0.0 /";
    for (const Scalar factor : {1.0, 0.5, 1.2}) {
        const std::string swfnImb = "0.2 0.0 0.0\n    0.6 " + std::to_string(0.25 * factor) +
                                    " 0.0\n    1.0 " + std::to_string(factor) + " 0.0 /";
        const auto deckString = gasWaterHysteresisDeck("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 /",
                                                       sgfnDrain, sgfnImb, swfnDrain, swfnImb);
        std::vector<Scalar> sgPath;
        for (int i = 0; i <= 600; ++i) {
            sgPath.push_back(Scalar(i) / 1000);
        }
        for (int i = 599; i >= 0; --i) {
            sgPath.push_back(Scalar(i) / 1000);
        }
        const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
        for (std::size_t i = 601; i < kr.size(); ++i) {
            const Scalar sg = sgPath[i];
            if (sg < Scalar(0.3)) {
                continue; // (Sncrt is about 0.26 here)
            }
            const Scalar sw = 1 - sg;
            const Scalar d = sw <= Scalar(0.6) ? (sw - 0.2) / 0.4 * 0.25
                                               : 0.25 + (sw - 0.6) / 0.4 * 0.75;
            const Scalar im = factor * d;
            const Scalar tol = Scalar(2e-4); // tabulated curves are interpolated linearly
            BOOST_CHECK_LE(kr[i][0], std::max(d, im) + tol);
            BOOST_CHECK_GE(kr[i][0], std::min(d, im) - tol);
        }
    }
}

// Model 4 with the imbibition Krw table ending at Sw = 0.7 (Krw = 0.5), above the
// drainage Krw at the reversal (Sg = 0.1, Sw = 0.9). The imbibition curve
// beyond its table end goes to the drainage end point; the flat extrapolation of
// the table must not be used to bound the scanning curve (it would clip Krw at
// 0.5 and give a jump at the trapped gas saturation).
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughScanningBoundBeyondTableEnd, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    0.9 0.3 0.0\n    1.0 1.0 0.0 /";
    const std::string swfnImb = "0.2 0.0 0.0\n    0.7 0.5 0.0 /";
    // The bound does not depend on EHYSTR item 15, which only selects the curve
    // below the trapped saturation.
    for (const char* extend : {"0", "1"}) {
    const auto deckString = gasWaterHysteresisDeck(std::string("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 ") + extend + " /",
                                                   sgfnDrain, sgfnImb, swfnDrain, swfnImb);
    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 100; ++i) {
        sgPath.push_back(Scalar(i) / 1000);
    }
    for (int i = 99; i >= 0; --i) {
        sgPath.push_back(Scalar(i) / 1000);
    }
    const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
    for (std::size_t i = 101; i < kr.size(); ++i) {
        // the steepest slope is the drainage slope near Sg = 0, 7 per unit
        BOOST_CHECK_MESSAGE(std::abs(kr[i][0] - kr[i - 1][0]) < Scalar(0.02), "item 15 = " << extend << " i " << i);
    }
    if (std::string(extend) == "1") {
        // the extension reaches the drainage end point; otherwise it is flat
        BOOST_CHECK_SMALL(kr.back()[0] - Scalar(1.0), Scalar(1e-4));
    }
    }
}

// EHYSTR item 15 only selects the imbibition Krw below the trapped saturation.
// The Killough scanning curve above it, including its bound (the extended
// imbibition curve) for Sw beyond the end of the imbibition table, must be the
// same with and without the extension.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughScanningAboveTrappedIndependentOfExtension, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    0.9 0.3 0.0\n    1.0 1.0 0.0 /";
    // table end at Sw = 0.7 (Sg = 0.3), Krw(table end) well below Krwd(Sw > 0.9)
    const std::string swfnImb = "0.2 0.0 0.0\n    0.7 0.2 0.0 /";
    std::vector<std::vector<std::array<Scalar, 2>>> kr;
    for (const char* extend : {"0", "1"}) {
        const auto deckString = gasWaterHysteresisDeck(std::string("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 ") + extend + " /",
                                                       sgfnDrain, sgfnImb, swfnDrain, swfnImb);
        std::vector<Scalar> sgPath;
        for (int i = 0; i <= 200; ++i) {
            sgPath.push_back(Scalar(i) / 1000);
        }
        for (int i = 199; i >= 0; --i) {
            sgPath.push_back(Scalar(i) / 1000);
        }
        const auto k = gasWaterRelpermPath<Scalar>(deckString, sgPath);
        std::vector<std::array<Scalar, 2>> krw;
        for (std::size_t i = 201; i < k.size(); ++i) {
            krw.push_back({sgPath[i], k[i][0]});
        }
        kr.push_back(krw);
    }
    BOOST_REQUIRE_EQUAL(kr[0].size(), kr[1].size());
    std::size_t nCompared = 0;
    for (std::size_t i = 0; i < kr[0].size(); ++i) {
        if (kr[0][i][0] >= Scalar(0.15)) { // above the trapped saturation (about 0.14)
            BOOST_CHECK_SMALL(kr[0][i][1] - kr[1][i][1], Scalar(1e-5));
            ++nCompared;
        }
    }
    BOOST_CHECK_GT(nCompared, std::size_t(30));
}

// The scanning curve is bounded between the drainage and the imbibition curves.
// The continuations below the trapped saturation must start from the same bounded
// value, otherwise Krw jumps at the trapped saturation when the tables are not
// proportional (Krwi_snr outside the band).
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterKilloughTrappedAnchorConsistentWithBound, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfnDrain = "0.2 0.0 0.0\n    0.9 0.3 0.0\n    1.0 1.0 0.0 /";
    const std::vector<std::string> swfnImbs = {
        "0.2 0.0 0.0\n    0.7 0.9 0.0 /",
        "0.2 0.0 0.0\n    0.7 0.05 0.0 /",
        "0.2 0.0 0.0\n    0.5 0.8 0.0\n    0.7 0.9 0.0 /",
        "0.2 0.0 0.0\n    0.5 0.01 0.0\n    0.7 0.02 0.0 /",
        "0.2 0.0 0.0\n    0.9 0.9 0.0\n    1.0 1.0 0.0 /"};
    // with and without the extension of the imbibition table (EHYSTR item 15)
    for (const char* extend : {"0", "1"})
    for (const auto& swfnImb : swfnImbs) {
        const auto deckString = gasWaterHysteresisDeck(std::string("0.1 4 1* 1* BOTH RETR DRAIN 1* 4* 1 1 ") + extend + " /",
                                                       sgfnDrain, sgfnImb, swfnDrain, swfnImb);
        for (const int sgMax : {50, 100, 200}) {
            std::vector<Scalar> sgPath;
            for (int i = 0; i <= sgMax; ++i) {
                sgPath.push_back(Scalar(i) / 1000);
            }
            for (int i = sgMax - 1; i >= 0; --i) {
                sgPath.push_back(Scalar(i) / 1000);
            }
            const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
            // No jump: the step changes smoothly. The first steps after the
            // reversal are excluded (they follow the steep imbibition table).
            for (std::size_t i = sgMax + 12; i < kr.size(); ++i) {
                const Scalar step = kr[i][0] - kr[i - 1][0];
                const Scalar prev = kr[i - 1][0] - kr[i - 2][0];
                BOOST_CHECK_MESSAGE(std::abs(step - prev) < Scalar(0.02),
                                    "Krw step change, item 15 = " << extend << ", imbibition table size " << swfnImb.size() << ", max Sg (x1000) " << sgMax << " sg " << sgPath[i] << " steps " << prev << " -> " << step);
            }
        }
    }
}

// The drainage and the imbibition curves have separate end-point scaling
// configurations: an imbibition-only keyword (IKRWR) must not switch the
// drainage curve from two-point (KRW) to three-point vertical scaling. Model 2
// uses the drainage curve for the water relperm throughout, so Krw must be the
// same with and without IKRWR, and follow the KRW scaled drainage table.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterImbibitionKeywordsDoNotScaleDrainage, Scalar, Types)
{
    const std::string sgfnDrain = "0.0 0.0 0.0\n    0.1 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string sgfnImb = "0.0 0.0 0.0\n    0.3 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfn = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string krw = "KRW\n 1*0.8 /\n";
    const std::string ikrwr = "IKRWR\n 1*0.4 /\n";

    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 80; ++i) {
        sgPath.push_back(Scalar(i) / 100);
    }
    for (int i = 79; i >= 0; --i) {
        sgPath.push_back(Scalar(i) / 100);
    }

    const std::string ehystr2 = "0.1 2 0.1 1* BOTH /";
    const auto krDrain = gasWaterRelpermPath<Scalar>(gasWaterHysteresisDeck(ehystr2, sgfnDrain, sgfnImb, swfn, swfn, krw),
                                                     sgPath);
    const auto krDrainImb = gasWaterRelpermPath<Scalar>(gasWaterHysteresisDeck(ehystr2, sgfnDrain, sgfnImb, swfn, swfn, krw + ikrwr),
                                                        sgPath);
    for (std::size_t i = 0; i < sgPath.size(); ++i) {
        const Scalar Sw = 1 - sgPath[i];
        BOOST_CHECK_SMALL(krDrain[i][0] - linearScaledRelperm(Sw, Scalar(0.2), Scalar(1.0), Scalar(0.8)), Scalar(1e-5));
        BOOST_CHECK_SMALL(krDrainImb[i][0] - krDrain[i][0], Scalar(1e-6));
    }

    // Model 1 uses the imbibition curve for the water relperm, which is still
    // scaled by IKRWR: at the reference point Sw = 1 - Sgcr,i = 0.7 the value is
    // IKRWR instead of the tabulated 0.625.
    const std::string ehystr1 = "0.1 1 0.1 1* BOTH /";
    const std::vector<Scalar> sgRef = {Scalar(0.3)};
    const auto krImb = gasWaterRelpermPath<Scalar>(gasWaterHysteresisDeck(ehystr1, sgfnDrain, sgfnImb, swfn, swfn, krw + ikrwr),
                                                   sgRef);
    BOOST_CHECK_SMALL(krImb[0][0] - Scalar(0.4), Scalar(1e-5));

    // With only the drainage keyword KRW the imbibition curve is not scaled
    // (its end points are the tabulated ones), also with the imbibition keywords
    // read separately.
    const auto krImbKrw = gasWaterRelpermPath<Scalar>(gasWaterHysteresisDeck(ehystr1, sgfnDrain, sgfnImb, swfn, swfn, krw),
                                                      sgRef);
    BOOST_CHECK_SMALL(krImbKrw[0][0] - Scalar(0.625), Scalar(1e-5));
}

// The imbibition Pc scaling keyword (IPCG) enables Pc scaling of the imbibition
// curve only. With the Leverett J-function it is ignored (with a warning)
// instead of failing as mutually exclusive with JFUNC.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterImbibitionPcScalingConfig, Scalar, Types)
{
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;

    const auto deckString = [](const std::string& grid, const std::string& props)
    {
        return R"(
    RUNSPEC
    DIMENS
       1 1 1 /
    TABDIMS
     2 /
    WATER
    GAS
    ENDSCALE
    /
    GRID
    DX
       1*1000 /
    DY
       1*1000 /
    DZ
       1*50 /
    TOPS
       1*0 /
    PORO
      1*0.15 /
    PERMX
      1*100 /
    PERMY
      1*100 /
    PERMZ
      1*10 /
    )" + grid + R"(
    EHYSTR
      0.1 2 0.1 1* BOTH /
    SATOPTS
      HYSTER /
    PROPS
    SGFN
    0.0 0.0 0.0
    0.8 1.0 0.0 /
    0.0 0.0 0.0
    0.8 1.0 0.0 /
    SWFN
    0.2 0.0 2.0
    1.0 1.0 0.0 /
    0.2 0.0 1.0
    1.0 1.0 0.0 /
    )" + props + R"(
    REGIONS
    SATNUM
    1*1 /
    IMBNUM
    1*2 / )";
    };

    const auto init = [](const std::string& deckStr)
    {
        Opm::Parser parser;
        const Opm::EclipseState eclState(parser.parseString(deckStr));
        auto manager = std::make_unique<MaterialLawManager>();
        manager->initFromState(eclState);
        return manager;
    };

    {
        const auto manager = init(deckString("", "IPCG\n 1*0.5 /\n"));
        BOOST_CHECK(!manager->gasWaterConfig().enablePcScaling());
        BOOST_CHECK(manager->gasWaterImbibitionConfig().enablePcScaling());
    }
    {
        std::unique_ptr<MaterialLawManager> manager;
        BOOST_CHECK_NO_THROW(manager = init(deckString("JFUNC\n GAS 1* 22.0 /\n", "IPCG\n 1*0.5 /\n")));
        BOOST_REQUIRE(manager);
        BOOST_CHECK(manager->gasWaterImbibitionConfig().enableLeverettScaling());
        BOOST_CHECK(!manager->gasWaterImbibitionConfig().enablePcScaling());
    }
}

// Carlson (model 0): the scanning curve is shifted using the inverse of the
// imbibition end-point scaling. With IKRGR given only for the imbibition curve,
// the three-point scaling must be inverted consistently, otherwise the gas
// relperm jumps at the reversal point.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterCarlsonImbibitionThreePointKrg, Scalar, Types)
{
    // Swcr = 0.3 puts the gas reference point (KRGR) at Sg = 0.7, strictly below
    // Sgu = 0.8, so that Krg(Sr) < Krg(Smax) and the scaling is a true three-point one.
    const std::string sgfn = "0.0 0.0 0.0\n    0.2 0.0 0.0\n    0.8 1.0 0.0 /";
    const std::string swfn = "0.3 0.0 0.0\n    1.0 1.0 0.0 /";
    const auto deckString = gasWaterHysteresisDeck("0.1 0 0.1 1* BOTH /",
                                                   sgfn, sgfn, swfn, swfn,
                                                   "IKRGR\n 1*0.3 /\n");
    // drain to Sg = 0.5, reverse
    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 50; ++i) {
        sgPath.push_back(Scalar(i) / 100);
    }
    sgPath.push_back(Scalar(0.49));
    sgPath.push_back(Scalar(0.48));
    const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);

    const Scalar krgReversal = kr[50][1];
    BOOST_CHECK_CLOSE(krgReversal, Scalar(0.5), Scalar(1e-2));
    // continuity: right after the reversal Krg is close to the reversal value
    BOOST_CHECK_GT(kr[51][1], Scalar(0.4));
    BOOST_CHECK_LE(kr[51][1], krgReversal + Scalar(1e-5));
    BOOST_CHECK_GT(kr[52][1], Scalar(0.3));
    BOOST_CHECK_LE(kr[52][1], kr[51][1] + Scalar(1e-5));
}

// Carlson with the gas reference point at the maximum (Swcr = 0.2, so
// Krg(Sr) == Krg(Smax) of the unscaled curve). The scaled curve is then linear
// in saturation between the reference point and the maximum, so the inverse
// must be taken in saturation; otherwise the scanning-curve shift is wrong and
// Krg jumps at the reversal.
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterCarlsonImbibitionDegenerateReferenceKrg, Scalar, Types)
{
    // Krg is flat (0.9) between Sg = 0.7 and 0.8, and Swcr = 0.3 puts the
    // reference point at Sg = 0.7: Krg(Sr) == Krg(Smax) in the unscaled curve.
    const std::string sgfn = "0.0 0.0 0.0\n    0.2 0.0 0.0\n    0.7 0.9 0.0\n    0.8 0.9 0.0 /";
    const std::string swfn = "0.3 0.0 0.0\n    1.0 1.0 0.0 /";
    const auto deckString = gasWaterHysteresisDeck("0.1 0 0.1 1* BOTH /", sgfn, sgfn, swfn, swfn,
                                                   "IKRGR\n 1*0.6 /\n");
    // drain to Sg = 0.6 (Krg = 0.72, above the scaled reference value 0.6), reverse
    std::vector<Scalar> sgPath;
    for (int i = 0; i <= 60; ++i) {
        sgPath.push_back(Scalar(i) / 100);
    }
    sgPath.push_back(Scalar(0.59));
    sgPath.push_back(Scalar(0.58));
    const auto kr = gasWaterRelpermPath<Scalar>(deckString, sgPath);
    const Scalar krgReversal = kr[60][1];
    BOOST_CHECK_CLOSE(krgReversal, Scalar(0.72), Scalar(1e-2));
    BOOST_CHECK(std::isfinite(kr[61][1]));
    BOOST_CHECK(std::isfinite(kr[62][1]));
    // no jump right after the reversal (the slope is at most ~0.02 per step)
    BOOST_CHECK_GT(kr[61][1], krgReversal - Scalar(0.1));
    BOOST_CHECK_LE(kr[61][1], krgReversal + Scalar(1e-5));
    BOOST_CHECK_GT(kr[62][1], kr[61][1] - Scalar(0.1));
}

// Three-point scaling where the tabulated water relperm is zero at the
// reference point (Krw = 0 up to Sw = 0.8 = 1 - Sgcr). The ratio of the
// scaled and unscaled reference values is then 0/0 for the unchanged drainage
// curve (and x/0 for the imbibition curve), which must not produce NaN or
// infinity. Left of the reference point the water relperm stays zero, right of
// it it is linear between (0.8, IKRWR) and (1.0, IKRW).
BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterZeroReferenceKrEndpointScaling, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    std::string deckString = gasWaterImbibitionKrEndScaleDeck("IKRWR\n 1*0.1 /\nIKRW\n 1*0.5 /\n");
    const std::string oldTable = "0.2 0.0 0.0\n    1.0 1.0 0.0 /";
    const std::string newTable = "0.2 0.0 0.0\n    0.8 0.0 0.0\n    1.0 1.0 0.0 /";
    for (auto pos = deckString.find(oldTable); pos != std::string::npos;
         pos = deckString.find(oldTable, pos + newTable.size())) {
        deckString.replace(pos, oldTable.size(), newTable);
    }

    Opm::Parser parser;
    const auto deck = parser.parseString(deckString);
    const Opm::EclipseState eclState(deck);
    const std::size_t n = eclState.getInputGrid().getCartesianSize();

    MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = manager.materialLawParams(0);

    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 50; ++i) {
        const Scalar Sg = Scalar(i) / 100;
        const Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, 0.0);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr, param, fs);
        MaterialLaw::updateHysteresis(param, fs);

        const Scalar krw = kr[Fixture<Scalar>::waterPhaseIdx];
        BOOST_CHECK(std::isfinite(krw));
        BOOST_CHECK(std::isfinite(kr[Fixture<Scalar>::gasPhaseIdx]));
        if (std::abs(Sw - Scalar(0.8)) < Scalar(1e-4)) {
            continue; // the reference point itself
        }
        const Scalar expected = Sw < Scalar(0.8)
            ? Scalar(0.0)
            : Scalar(0.1) + Scalar(0.4) * (Sw - Scalar(0.8)) / Scalar(0.2);
        BOOST_CHECK_SMALL(krw - expected, Scalar(1e-5));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterThreePointKrEndpointScaling, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringGasWaterThreePointKrEndScale);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = manager.materialLawParams(0);
    Scalar So = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};

    // Unscaled (natural) endpoints, derived from the SWFN/SGFN tables above
    // via the same rules used by findKrwr()/findKrgr() in
    // SatfuncPropertyInitializers.cpp:
    //   Krwr (unscaled) = Krw(Sw = 1 - Sgcr = 0.8) = (0.8-0.3)/0.7 = 5/7
    //   maxKrw (unscaled) = 1.0
    //   Krgr (unscaled) = Krg(Sg = 1 - Swcr = 0.7) = (0.7-0.2)/0.6 = 5/6
    //   maxKrg (unscaled) = 1.0
    const Scalar krwrUnscaled = Scalar(5.0) / Scalar(7.0);
    const Scalar maxKrwUnscaled = Scalar(1.0);
    const Scalar krgrUnscaled = Scalar(5.0) / Scalar(6.0);
    const Scalar maxKrgUnscaled = Scalar(1.0);

    // Scaled (deck) endpoints.
    const Scalar krwrScaled = Scalar(0.2);
    const Scalar maxKrwScaled = Scalar(0.6);
    const Scalar krgrScaled = Scalar(0.3);
    const Scalar maxKrgScaled = Scalar(0.5);

    // Threshold saturations, in terms of Sw, at which each phase's
    // piecewise-linear vertical scaling switches interval: krw switches at
    // Sw = 1 - Sgcr = 0.8, krn switches at Sw = Swcr = 0.3. Sweeping Sw over
    // [0.2, 1.0] crosses both.
    const Scalar krwThreshold = Scalar(0.8);
    const Scalar krnThreshold = Scalar(0.3);

    for (int i = 0; i <= 80; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr, param, fs);

        // Unscaled (natural) relative permeabilities from the tables above.
        const Scalar krwUnscaled = (Sw <= Scalar(0.3)) ? Scalar(0.0) : (Sw - Scalar(0.3)) / Scalar(0.7);
        const Scalar krnUnscaled = (Sg <= Scalar(0.2)) ? Scalar(0.0) : (Sg - Scalar(0.2)) / Scalar(0.6);

        Scalar krwExpected;
        if (Sw <= krwThreshold) {
            // Pure vertical scaling in the left interval.
            krwExpected = krwUnscaled * (krwrScaled / krwrUnscaled);
        } else {
            // Blended interpolation in the right interval.
            const Scalar t = (krwUnscaled - krwrUnscaled) / (maxKrwUnscaled - krwrUnscaled);
            krwExpected = krwrScaled + t * (maxKrwScaled - krwrScaled);
        }

        Scalar krnExpected;
        if (Sw < krnThreshold) {
            // Blended interpolation in the left interval.
            const Scalar t = (krnUnscaled - krgrUnscaled) / (maxKrgUnscaled - krgrUnscaled);
            krnExpected = krgrScaled + t * (maxKrgScaled - krgrScaled);
        } else {
            // Pure vertical scaling in the right interval.
            krnExpected = krnUnscaled * (krgrScaled / krgrUnscaled);
        }

        BOOST_CHECK_CLOSE(krwExpected, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(So, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(krnExpected, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

// Same as GasWaterThreePointKrEndpointScaling above, but for the OilWater
// system: KRWR/KRW scales water (the wetting phase, same as for GasWater)
// and KRORW/KRO scales oil (the non-wetting phase, taking over the role gas
// played for GasWater). The tables and keyword values in
// hysterDeckStringOilWaterThreePointKrEndScale are chosen identically (with
// "gas"/"Sg" relabelled "oil"/"So"), so the same hand-derived expected
// values apply.
BOOST_AUTO_TEST_CASE_TEMPLATE(OilWaterThreePointKrEndpointScaling, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto deck = parser.parseString(hysterDeckStringOilWaterThreePointKrEndScale);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager manager;
    manager.initFromState(eclState);
    manager.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = manager.materialLawParams(0);
    Scalar Sg = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};

    // Unscaled (natural) endpoints, derived from the SWFN/SOF2 tables above
    // via the same rules used by findKrwr()/findKrorw() in
    // SatfuncPropertyInitializers.cpp:
    //   Krwr (unscaled) = Krw(Sw = 1 - Sowcr = 0.8) = (0.8-0.3)/0.7 = 5/7
    //   maxKrw (unscaled) = 1.0
    //   Krorw (unscaled) = Kro(So = 1 - Swcr = 0.7) = (0.7-0.2)/0.6 = 5/6
    //   maxKro (unscaled) = 1.0
    const Scalar krwrUnscaled = Scalar(5.0) / Scalar(7.0);
    const Scalar maxKrwUnscaled = Scalar(1.0);
    const Scalar krorwUnscaled = Scalar(5.0) / Scalar(6.0);
    const Scalar maxKroUnscaled = Scalar(1.0);

    // Scaled (deck) endpoints.
    const Scalar krwrScaled = Scalar(0.2);
    const Scalar maxKrwScaled = Scalar(0.6);
    const Scalar krorwScaled = Scalar(0.3);
    const Scalar maxKroScaled = Scalar(0.5);

    // Threshold saturations, in terms of Sw, at which each phase's
    // piecewise-linear vertical scaling switches interval: krw switches at
    // Sw = 1 - Sowcr = 0.8, kro (krn) switches at Sw = Swcr = 0.3. Sweeping
    // Sw over [0.2, 1.0] crosses both.
    const Scalar krwThreshold = Scalar(0.8);
    const Scalar kroThreshold = Scalar(0.3);

    for (int i = 0; i <= 80; ++ i) {
        Scalar So = Scalar(i) / 100;
        Scalar Sw = 1 - So;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr, param, fs);

        // Unscaled (natural) relative permeabilities from the tables above.
        const Scalar krwUnscaled = (Sw <= Scalar(0.3)) ? Scalar(0.0) : (Sw - Scalar(0.3)) / Scalar(0.7);
        const Scalar kroUnscaled = (So <= Scalar(0.2)) ? Scalar(0.0) : (So - Scalar(0.2)) / Scalar(0.6);

        Scalar krwExpected;
        if (Sw <= krwThreshold) {
            // Pure vertical scaling in the left interval.
            krwExpected = krwUnscaled * (krwrScaled / krwrUnscaled);
        } else {
            // Blended interpolation in the right interval.
            const Scalar t = (krwUnscaled - krwrUnscaled) / (maxKrwUnscaled - krwrUnscaled);
            krwExpected = krwrScaled + t * (maxKrwScaled - krwrScaled);
        }

        Scalar kroExpected;
        if (Sw < kroThreshold) {
            // Blended interpolation in the left interval.
            const Scalar t = (kroUnscaled - krorwUnscaled) / (maxKroUnscaled - krorwUnscaled);
            kroExpected = krorwScaled + t * (maxKroScaled - krorwScaled);
        } else {
            // Pure vertical scaling in the right interval.
            kroExpected = kroUnscaled * (krorwScaled / krorwUnscaled);
        }

        BOOST_CHECK_CLOSE(krwExpected, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(kroExpected, kr[Fixture<Scalar>::oilPhaseIdx], tol);
        BOOST_CHECK_CLOSE(Sg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(GasWaterPcEndpointScaling, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;

    const auto lowDeck = parser.parseString(hysterDeckStringGasWaterPcEndScaleLowPcg);
    const Opm::EclipseState lowEclState(lowDeck);
    const auto& eclGrid = lowEclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager lowManager;
    lowManager.initFromState(lowEclState);
    lowManager.initParamsForElements(lowEclState, n, doOldLookup, doNothing);
    auto& lowParam = lowManager.materialLawParams(0);

    const auto highDeck = parser.parseString(hysterDeckStringGasWaterPcEndScaleHighPcg);
    const Opm::EclipseState highEclState(highDeck);

    MaterialLawManager highManager;
    highManager.initFromState(highEclState);
    highManager.initParamsForElements(highEclState, n, doOldLookup, doNothing);
    auto& highParam = highManager.materialLawParams(0);

    Scalar So = 0.0;
    Scalar tol = 1e-3;
    Scalar maxPcLow = 0.0;
    std::array<Scalar,numPhases> pcLow  = {0.0, 0.0, 0.0};
    std::array<Scalar,numPhases> pcHigh = {0.0, 0.0, 0.0};
    for (int i = 0; i <= 79; ++ i) {
        Scalar Sg = Scalar(i) / 100;
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::capillaryPressures(pcLow, lowParam, fs);
        MaterialLaw::capillaryPressures(pcHigh, highParam, fs);

        BOOST_CHECK_SMALL(pcLow[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_SMALL(pcHigh[Fixture<Scalar>::waterPhaseIdx], tol);

        // PCG for the "high" deck is exactly twice that of the "low" deck, so
        // the resulting (non-zero) Pcgw values must scale by the same factor.
        BOOST_CHECK_CLOSE(2 * pcLow[Fixture<Scalar>::gasPhaseIdx],
                          pcHigh[Fixture<Scalar>::gasPhaseIdx], tol);

        maxPcLow = std::max(maxPcLow, pcLow[Fixture<Scalar>::gasPhaseIdx]);
    }

    // Sanity check that the Pcgw curve is actually non-trivial, i.e., that
    // this test does not vacuously pass because everything is zero.
    BOOST_CHECK_GT(maxPcLow, Scalar(0.0));
}

BOOST_AUTO_TEST_CASE(GasWaterSgfnPcogIgnoredWarning)
{
    using MaterialLawManager = typename Fixture<double>::MaterialLawManager;

    Opm::Parser parser;

    auto counter = std::make_shared<Opm::CounterLog>();
    Opm::OpmLog::addBackend("COUNTER", counter);

    // A compliant deck, whose SGFN capillary pressure column is all zero,
    // must not trigger the warning.
    {
        const auto deck = parser.parseString(hysterDeckStringGasWaterPcEndScaleCompliantSgfn);
        const Opm::EclipseState eclState(deck);
        const std::size_t n = eclState.getInputGrid().getCartesianSize();

        MaterialLawManager manager;
        manager.initFromState(eclState);
        manager.initParamsForElements(eclState, n, doOldLookup, doNothing);

        BOOST_CHECK_EQUAL(std::size_t(0), counter->numMessages(Opm::Log::MessageType::Warning));
    }

    counter->clear();

    // A non-compliant deck, whose SGFN capillary pressure column is
    // non-zero, must trigger the warning (those values are ignored; the
    // curve and its endpoint-scaling reference are taken from SWFN).
    {
        const auto deck = parser.parseString(hysterDeckStringGasWaterPcEndScaleHighPcg);
        const Opm::EclipseState eclState(deck);
        const std::size_t n = eclState.getInputGrid().getCartesianSize();

        MaterialLawManager manager;
        manager.initFromState(eclState);
        manager.initParamsForElements(eclState, n, doOldLookup, doNothing);

        BOOST_CHECK_GT(counter->numMessages(Opm::Log::MessageType::Warning), std::size_t(0));
    }

    Opm::OpmLog::removeBackend("COUNTER");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisKilloughGasWaterFix, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;
    const auto deck = parser.parseString(hysterDeckStringKilloughGasWaterFix);
    const Opm::EclipseState eclState(deck);
    std::size_t n = eclState.getInputGrid().getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);
    const Scalar So = 0.0;
    Scalar tol = 1e-3;
    std::array<Scalar,numPhases> kr = {0.0, 0.0, 0.0};

    // data from Edmund Stephens
    const std::vector<std::vector<double>> dataDeplRef = {
        {0,        0,             1},
        {0.0008,   9.87394e-08,   0.991631952},
        {0.0016,   4.87217e-07,   0.983325652},
        {0.004,    4.01906e-06,   0.958773312},
        {0.008,    1.98316e-05,   0.919051317},
        {0.016,    9.78563e-05,   0.843931762},
        {0.04,     0.000807219,   0.649979034},
        {0.08,     0.00398312,    0.412743598},
        {0.12,     0.010133001,   0.255379313},
        {0.16,     0.019654198,   0.153478492},
        {0.2,      0.032856868,   0.08925504},
        {0.24,     0.05,          0.05},
        {0.28,     0.071308209,   0.026831756},
        {0.32,     0.096981131,   0.013698729},
        {0.36,     0.127199287,   0.006596174},
        {0.4,      0.162128018,   0.002962325}
    };
    for (const auto& data : dataDeplRef) {
        Scalar Sg = data[0];
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);

        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Krw = data[2];
        Scalar Krg = data[1];
        BOOST_CHECK_CLOSE(Krw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(0.0, kr[Fixture<Scalar>::oilPhaseIdx], tol); // no oil
        BOOST_CHECK_CLOSE(Krg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // These values are computed using OPM Flow and serve as
    // a regression test
    const std::vector<std::vector<double>> dataScanningRegression = {
        {0.4,     0.162128018,    0.002962325},
        {0.304,   0.032449875,    0.0302345492},
        {0.208,   0.00110965618,  0.214276373},
        {0.1648,  4.2207390598348471e-06,   0.37626860515345789},
    };
    for (const auto& data : dataScanningRegression) {
        Scalar Sg = data[0];
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Krw = data[2];
        Scalar Krg = data[1];
        BOOST_CHECK_CLOSE(Krw, kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_CLOSE(0, kr[Fixture<Scalar>::oilPhaseIdx], tol); // no oil
        BOOST_CHECK_CLOSE(Krg, kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }

    // These are data generated using the spreadsheet provided by
    // Edmund. There are some deviations most likely due to
    // differences in interpolation. The relative difference
    // is largest for small values i.e. we compare using
    // BOOST_CHECK_SMALL and tolerance 0.01
    // We are happy if the difference is less than 0.01
    const std::vector<std::vector<double>> dataScanningRef = {
        {0.4,     0.162128018,   0.002962325},
        {0.39976, 0.161610415,   0.002984128},
        {0.39952, 0.161093948,   0.003005931},
        {0.3988,  0.159551355,   0.003071341},
        {0.3976,  0.15700297,    0.003180365},
        {0.3952,  0.151990357,   0.003398517},
        {0.3928,  0.147198094,   0.003617939},
        {0.3904,  0.142405831,   0.003837359},
        {0.3856,  0.133245819,   0.004286062},
        {0.3808,  0.124510322,   0.004744592},
        {0.376,   0.115774825,   0.005203073},
        {0.364,   0.096444248,   0.006516145},
        {0.352,   0.079456113,   0.008862571},
        {0.34,    0.064646598,   0.012119426},
        {0.328,   0.051853879,   0.01621191},
        {0.316,   0.040918235,   0.022047716},
        {0.304,   0.03168217,    0.030546158},
        {0.292,   0.02399055,    0.040881462},
        {0.28,    0.017690759,   0.053448832},
        {0.268,   0.012632884,   0.071370563},
        {0.256,   0.008669932,   0.092140941},
        {0.244,   0.005658087,   0.116121359},
        {0.232,   0.003457031,   0.146060985},
        {0.22,    0.001930345,   0.180489135},
        {0.208,   0.000946028,   0.218213018},
        {0.196,   0.000377217,   0.260436109},
        {0.184,   1.03227e-04,   0.306989854},
        {0.1792,  6.64416e-05,   0.326679153},
        {0.1744,  2.96563e-05,   0.345423127},
        {0.1696,  7.70991e-06,   0.364243542},
        {0.1672,  4.15612e-06,   0.373780309},
        {0.1648,  6.02336e-07,   0.383050918},
        {0.1624,  6.57244e-08,   0.392572394},
        {0.1612,  7.17159e-09,   0.397326312},
        {0.16048, 3.83507e-10,   0.400175953},
        {0.16024, 4.18467e-11,   0.401125337},
        {0.16,    0.0,           0.40207446}
    };

    // Need to relax a bit
    tol = 0.01;
    for (const auto& data : dataScanningRef) {
        Scalar Sg = data[0];
        Scalar Sw = 1 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::relativePermeabilities(kr,
                                            param,
                                            fs);
        MaterialLaw::updateHysteresis(param, fs);
        Scalar Krw = data[2];
        Scalar Krg = data[1];
        BOOST_CHECK_SMALL(Krw-kr[Fixture<Scalar>::waterPhaseIdx], tol);
        BOOST_CHECK_SMALL(kr[Fixture<Scalar>::oilPhaseIdx], tol); // no oil
        BOOST_CHECK_SMALL(Krg-kr[Fixture<Scalar>::gasPhaseIdx], tol);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisRollbackRoundtrip3pStone1, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;
    const auto deck = parser.parseString(hysterDeckStringKillough3pStone1Wetting);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);

    // 1. Establish initial drainage history up to Sg = 0.35, then reverse to Sg = 0.20
    Scalar Sw = 0.12;
    for (int i = 0; i <= 35; ++i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }
    for (int i = 35; i >= 20; --i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }

    // 2. Capture baseline state at timestep start
    hysteresis.captureBeginTimeStepState();
    Opm::EclHysteresisDynamicState<Scalar> goBefore, owBefore;
    MaterialLaw::captureHysteresisStateThreePhase(param, goBefore, owBefore);
    BOOST_CHECK(!goBefore.wagActive);

    typename Fixture<Scalar>::FluidState fsTest;
    fsTest.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
    fsTest.setSaturation(Fixture<Scalar>::oilPhaseIdx, 1.0 - Scalar(0.20) - Sw);
    fsTest.setSaturation(Fixture<Scalar>::gasPhaseIdx, Scalar(0.20));

    std::array<Scalar, numPhases> krBefore = {0.0, 0.0, 0.0};
    MaterialLaw::relativePermeabilities(krBefore, param, fsTest);

    // 3. Mutate hysteresis state by driving further drainage to Sg = 0.75, then reversing
    for (int i = 20; i <= 75; ++i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }
    for (int i = 75; i >= 20; --i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg - Sw;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }

    std::array<Scalar, numPhases> krMutated = {0.0, 0.0, 0.0};
    MaterialLaw::relativePermeabilities(krMutated, param, fsTest);

    // Verify relperm actually mutated due to modified historical maximum and scanning curve
    BOOST_CHECK_NE(krBefore[Fixture<Scalar>::gasPhaseIdx], krMutated[Fixture<Scalar>::gasPhaseIdx]);

    // 4. Restore snapshot
    hysteresis.restoreBeginTimeStepState();
    Opm::EclHysteresisDynamicState<Scalar> goRestored, owRestored;
    MaterialLaw::captureHysteresisStateThreePhase(param, goRestored, owRestored);
    BOOST_CHECK_EQUAL(goBefore.Sncrt, goRestored.Sncrt);
    BOOST_CHECK_EQUAL(goBefore.KrndHy, goRestored.KrndHy);
    BOOST_CHECK_EQUAL(owBefore.Swcrt, owRestored.Swcrt);
    BOOST_CHECK_EQUAL(owBefore.Krwd_sncrt, owRestored.Krwd_sncrt);

    // 5. Assert relperms return to pre-mutation values
    std::array<Scalar, numPhases> krRestored = {0.0, 0.0, 0.0};
    MaterialLaw::relativePermeabilities(krRestored, param, fsTest);

    Scalar tol = 1e-5;
    BOOST_CHECK_CLOSE(krBefore[Fixture<Scalar>::waterPhaseIdx], krRestored[Fixture<Scalar>::waterPhaseIdx], tol);
    BOOST_CHECK_CLOSE(krBefore[Fixture<Scalar>::oilPhaseIdx], krRestored[Fixture<Scalar>::oilPhaseIdx], tol);
    BOOST_CHECK_CLOSE(krBefore[Fixture<Scalar>::gasPhaseIdx], krRestored[Fixture<Scalar>::gasPhaseIdx], tol);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisCompactSnapshotAndWagRollback, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    using DynamicState = Opm::EclHysteresisDynamicState<Scalar>;

    BOOST_CHECK_LT(sizeof(Opm::EclHysteresisCompactState<Scalar>), sizeof(DynamicState));

    // Keep the ordinary Killough configuration, but enable WAG for both
    // saturation regions (the second is used as IMBNUM by this deck).
    std::string deckString = hysterDeckStringKillough3pStone1Wetting;
    deckString.insert(deckString.find("    REGIONS"),
                      "    WAGHYSTR\n    3.0 1* YES NO NO /\n"
                      "    3.0 1* YES NO NO /\n\n");
    Opm::Parser parser;
    const Opm::EclipseState eclState(parser.parseString(deckString));

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, 1, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);

    auto update = [&](Scalar sg, Scalar sw) {
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, 1 - sg - sw);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, sg);
        MaterialLaw::updateHysteresis(param, fs);
        return fs;
    };

    update(0.30, 0.20);
    update(0.20, 0.25);
    update(0.35, 0.25);
    hysteresis.captureBeginTimeStepState();

    DynamicState goBefore, owBefore;
    MaterialLaw::captureHysteresisStateThreePhase(param, goBefore, owBefore);
    BOOST_REQUIRE(goBefore.wagActive);
    BOOST_CHECK(!owBefore.wagActive);
    BOOST_CHECK_GT(goBefore.nState, 0);

    typename MaterialLawManager::HysteresisStateSnapshot::PhaseStates mixed;
    mixed.resize(2);
    mixed.capture(0, owBefore);
    mixed.capture(1, goBefore);
    BOOST_CHECK_EQUAL(mixed.common.size(), 2U);
    BOOST_CHECK_EQUAL(mixed.wag.size(), 1U);
    BOOST_CHECK_EQUAL(mixed.wag.front().first, 1U);

    typename Fixture<Scalar>::FluidState fsTest;
    fsTest.setSaturation(Fixture<Scalar>::waterPhaseIdx, 0.25);
    fsTest.setSaturation(Fixture<Scalar>::oilPhaseIdx, 0.50);
    fsTest.setSaturation(Fixture<Scalar>::gasPhaseIdx, 0.25);

    std::array<Scalar, 3> krBefore{};
    MaterialLaw::relativePermeabilities(krBefore, param, fsTest);

    update(0.55, 0.20);
    update(0.15, 0.30);
    update(0.40, 0.25);
    hysteresis.restoreBeginTimeStepState();

    DynamicState goAfter, owAfter;
    MaterialLaw::captureHysteresisStateThreePhase(param, goAfter, owAfter);
    BOOST_CHECK_EQUAL(goBefore.nState, goAfter.nState);
    BOOST_CHECK_EQUAL(goBefore.isDrain, goAfter.isDrain);
    BOOST_CHECK_EQUAL(goBefore.krnSwWAG, goAfter.krnSwWAG);
    BOOST_CHECK_EQUAL(goBefore.krnSwDrainRevert, goAfter.krnSwDrainRevert);
    BOOST_CHECK_EQUAL(goBefore.swatImbStartNxt, goAfter.swatImbStartNxt);
    BOOST_CHECK_EQUAL(owBefore.Sncrt, owAfter.Sncrt);

    std::array<Scalar, 3> krAfter{};
    MaterialLaw::relativePermeabilities(krAfter, param, fsTest);
    for (int phase = 0; phase < 3; ++phase)
        BOOST_CHECK_EQUAL(krBefore[phase], krAfter[phase]);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(HysteresisRollbackRoundtrip2pGasOil, Scalar, Types)
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    constexpr int numPhases = Fixture<Scalar>::numPhases;

    Opm::Parser parser;
    const auto deck = parser.parseString(hysterDeckStringKilloughGasOil);
    const Opm::EclipseState eclState(deck);

    const auto& eclGrid = eclState.getInputGrid();
    std::size_t n = eclGrid.getCartesianSize();

    MaterialLawManager hysteresis;
    hysteresis.initFromState(eclState);
    hysteresis.initParamsForElements(eclState, n, doOldLookup, doNothing);
    auto& param = hysteresis.materialLawParams(0);

    // 1. Establish initial drainage history up to Sg = 0.35, then reverse to Sg = 0.20
    Scalar Sw = 0.0;
    for (int i = 0; i <= 35; ++i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }
    for (int i = 35; i >= 20; --i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }

    // 2. Capture baseline state
    hysteresis.captureBeginTimeStepState();

    typename Fixture<Scalar>::FluidState fsTest;
    fsTest.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
    fsTest.setSaturation(Fixture<Scalar>::oilPhaseIdx, Scalar(0.80));
    fsTest.setSaturation(Fixture<Scalar>::gasPhaseIdx, Scalar(0.20));

    std::array<Scalar, numPhases> krBefore = {0.0, 0.0, 0.0};
    MaterialLaw::relativePermeabilities(krBefore, param, fsTest);

    // 3. Mutate by driving drainage to Sg = 0.75, then reversing to Sg = 0.20
    for (int i = 20; i <= 75; ++i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }
    for (int i = 75; i >= 20; --i) {
        Scalar Sg = Scalar(i) / 100.0;
        Scalar So = 1.0 - Sg;
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, Sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, So);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, Sg);
        MaterialLaw::updateHysteresis(param, fs);
    }

    std::array<Scalar, numPhases> krMutated = {0.0, 0.0, 0.0};
    MaterialLaw::relativePermeabilities(krMutated, param, fsTest);

    // Verify relperm actually mutated
    BOOST_CHECK_NE(krBefore[Fixture<Scalar>::gasPhaseIdx], krMutated[Fixture<Scalar>::gasPhaseIdx]);

    // 4. Restore snapshot
    hysteresis.restoreBeginTimeStepState();

    // 5. Assert relperms return to pre-mutation values
    std::array<Scalar, numPhases> krRestored = {0.0, 0.0, 0.0};
    MaterialLaw::relativePermeabilities(krRestored, param, fsTest);

    Scalar tol = 1e-5;
    BOOST_CHECK_CLOSE(krBefore[Fixture<Scalar>::oilPhaseIdx], krRestored[Fixture<Scalar>::oilPhaseIdx], tol);
    BOOST_CHECK_CLOSE(krBefore[Fixture<Scalar>::gasPhaseIdx], krRestored[Fixture<Scalar>::gasPhaseIdx], tol);
}

// ---------------------------------------------------------------------------
// WAG hysteresis (WAGHYSTR) gas relative permeability.
//
// Three-phase cell with connate water Swco = 0.2 and linear primary drainage
// krg = Sg/0.8 (Sgcr = 0, Sgu = 0.8). Expected values are computed from the
// closed-form scanning curve definitions:
//   Trapped gas:   Sgt = Sghy / (A + C*Sghy),  A = 1 + a*(Sgu - Sghy)
//   Imbibition:    krg = KD(base + y), Sg - Sgt = y - y/(A' + C'*y)
//   Sec. drainage: KD(Sg) = R*(K(Sg) - K(Sgs)) + krImb(Sgs),  R = (Swco/Sw_s)^alpha
// ---------------------------------------------------------------------------
namespace {

std::string wagHysterDeck(double C, double alpha, double fraction,
                          double threshold, double modParam,
                          double sgcr = 0.0)
{
    // Optional critical gas saturation, with krg linear from Sgcr to Sgu = 0.8.
    const std::string sgcrRow = (sgcr > 0.0)
        ? "  " + std::to_string(sgcr) + "  0.0  " + std::to_string(1.0 - sgcr/0.8) + "  0.0\n"
        : std::string{};
    return std::string { R"(
RUNSPEC
DIMENS
   1 1 1 /
TABDIMS
/
OIL
WATER
GAS
SATOPTS
  HYSTER /
GRID
DX
   1*1000 /
DY
   1*1000 /
DZ
   1*50 /
TOPS
   1*0 /
PORO
  1*0.15 /
PROPS
SWOF
  0.2  0.0  1.0  0.0
  1.0  1.0  0.0  0.0 /
SGOF
  0.0  0.0  1.0  0.0
)" + sgcrRow + R"(  0.8  1.0  0.0  0.0 /
EHYSTR
  1* 0 1* )" } + std::to_string(modParam) + R"( KR /
WAGHYSTR
  )" + std::to_string(C) + " " + std::to_string(alpha) + " YES NO NO "
       + std::to_string(fraction) + " " + std::to_string(threshold) + R"( /
REGIONS
SATNUM
  1 /
IMBNUM
  1 /
)";
}

template <class Scalar>
struct WagCell
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;
    static constexpr Scalar swco = 0.2;

    explicit WagCell(const std::string& deckString)
        : eclState(Opm::Parser{}.parseString(deckString))
    {
        manager.initFromState(eclState);
        manager.initParamsForElements(eclState, 1, doOldLookup, doNothing);
    }

    typename Fixture<Scalar>::FluidState fluidState(Scalar sw, Scalar sg) const
    {
        typename Fixture<Scalar>::FluidState fs;
        fs.setSaturation(Fixture<Scalar>::waterPhaseIdx, sw);
        fs.setSaturation(Fixture<Scalar>::oilPhaseIdx, 1.0 - sw - sg);
        fs.setSaturation(Fixture<Scalar>::gasPhaseIdx, sg);
        return fs;
    }

    // Gas relperm at (sw, sg) with the current hysteresis state.
    Scalar krg(Scalar sw, Scalar sg)
    {
        std::array<Scalar, Fixture<Scalar>::numPhases> kr{};
        MaterialLaw::relativePermeabilities(kr, manager.materialLawParams(0), fluidState(sw, sg));
        return kr[Fixture<Scalar>::gasPhaseIdx];
    }

    // Update the hysteresis state with (sw, sg) and return the gas relperm there.
    Scalar step(Scalar sw, Scalar sg)
    {
        MaterialLaw::updateHysteresis(manager.materialLawParams(0), fluidState(sw, sg));
        return krg(sw, sg);
    }

    const auto& gasOil() const
    {
        return manager.materialLawParams(0)
            .template getRealParams<Opm::EclMultiplexerApproach::Default>().gasOilParams();
    }

    Scalar trappedGas() const { return gasOil().SncrtWAG() - swco; }

    Opm::EclipseState eclState;
    MaterialLawManager manager;
};

double wagK(double sg) { return std::clamp(sg / 0.8, 0.0, 1.0); }
double wagKinv(double kr) { return 0.8 * kr; }

// Free gas y above the base: d = y - y/(A + C*y), d = Sg - Sgt.
double wagFree(double d, double C, double A = 1.0)
{
    if (d <= 0.0)
        return 0.0;
    const double q = C*d - (A - 1.0);
    return (q + std::sqrt(q*q + 4.0*C*A*d)) / (2.0*C);
}

double wagTrapped(double sghy, double C, double a, double sgu = 0.8)
{
    return sghy / (1.0 + a*(sgu - sghy) + C*sghy);
}

template <class Scalar>
constexpr double wagTol() { return std::is_same_v<Scalar, float> ? 2.0e-5 : 1.0e-5; }

} // Anonymous namespace

// Primary (two-phase) imbibition: Land's trapping (a = 0) and Killough's
// modification frozen at the reversal point (a = 0.1).
BOOST_AUTO_TEST_CASE_TEMPLATE(WagPrimaryImbibition, Scalar, Types)
{
    const double C = 2.0;
    const double tol = wagTol<Scalar>();
    for (const double a : { 0.0, 0.1 }) {
        WagCell<Scalar> cell(wagHysterDeck(C, 0.5, 1.0e-6, 0.001, a));
        const Scalar sw = cell.swco;

        for (int i = 0; i <= 40; i += 2) {
            const double sg = i / 100.0;
            BOOST_CHECK_SMALL(cell.step(sw, sg) - wagK(sg), tol);
        }
        BOOST_CHECK_EQUAL(cell.gasOil().nState(), 1);

        const double sghy = 0.4;
        const double A = 1.0 + a*(0.8 - sghy);
        const double sgt = wagTrapped(sghy, C, a);
        BOOST_CHECK_SMALL(cell.trappedGas() - sgt, tol);

        for (int i = 39; i >= 15; --i) {
            const double sg = i / 100.0;
            const double expected = wagK(wagFree(sg - sgt, C, A));
            BOOST_CHECK_SMALL(cell.step(sw, sg) - expected, tol);
            if (sg <= sgt) {
                BOOST_CHECK_SMALL(double(cell.krg(sw, sg)), tol);
            }
            // Continuity: the imbibition curve passes through the reversal point.
            const Scalar swRev = 1.0 - cell.swco - sghy;
            BOOST_CHECK_SMALL(cell.gasOil().computeSwf(swRev) - swRev, Scalar(tol));
        }
        // Trapped saturation is unchanged during imbibition.
        BOOST_CHECK_SMALL(cell.trappedGas() - sgt, tol);
    }
}

// The primary imbibition curve is used right below the reversal point, also
// within the tolerance used to update the hysteresis state. For a small
// historical maximum gas saturation, the whole imbibition curve is narrower
// than that tolerance, and krg would otherwise jump from zero to the drainage
// value.
BOOST_AUTO_TEST_CASE_TEMPLATE(WagKrgContinuousBelowReversal, Scalar, Types)
{
    const double C = 3.0;
    const double tol = wagTol<Scalar>();
    for (const double sghy : { 0.011, 0.4 }) {
        BOOST_TEST_CONTEXT("sghy = " << sghy) {
            WagCell<Scalar> cell(wagHysterDeck(C, 0.5, 1.0e-6, 0.001, 0.0));
            const Scalar sw = cell.swco;
            for (int i = 0; i <= 20; ++i) {
                cell.step(sw, sghy * i / 20.0);
            }
            const double sgt = wagTrapped(sghy, C, 0.0);
            for (int i = 0; i <= 30; ++i) {
                const double sg = sghy - 0.0015 + i * 0.0001;
                const double expected = (sg >= sghy) ? wagK(sg) : wagK(wagFree(sg - sgt, C));
                BOOST_CHECK_SMALL(cell.krg(sw, sg) - expected, tol);
            }
        }
    }
}

// Gas saturation below which gas is immobile on the WAG imbibition curve, as
// used to limit Newton updates of the gas saturation.
BOOST_AUTO_TEST_CASE_TEMPLATE(WagTrappedGasSaturation, Scalar, Types)
{
    using MaterialLaw = typename WagCell<Scalar>::MaterialLaw;
    const double C = 3.0;
    const double tol = wagTol<Scalar>();
    WagCell<Scalar> cell(wagHysterDeck(C, 0.5, 0.1, 0.001, 0.0));
    const Scalar sw = cell.swco;
    const auto trappedWAG = [&cell]() {
        return MaterialLaw::trappedGasSaturationWAG(cell.manager.materialLawParams(0));
    };

    // Nothing trapped before the gas arrives.
    cell.step(sw, 0.0);
    BOOST_CHECK_LT(trappedWAG(), 0.0);

    // Small historical maximum gas saturation: steep imbibition curve.
    for (const double sg : { 0.005, 0.01, 0.011 }) {
        cell.step(sw, sg);
    }
    const double sgt = wagTrapped(0.011, C, 0.0);
    BOOST_CHECK_SMALL(trappedWAG() - sgt, tol);
    BOOST_CHECK_SMALL(double(trappedWAG() - cell.trappedGas()), tol);

    // The threshold is unchanged on the imbibition curve, gas is immobile below
    // it and mobile above it.
    cell.step(sw, 0.0108);
    BOOST_CHECK_SMALL(trappedWAG() - sgt, tol);
    BOOST_CHECK_SMALL(double(cell.krg(sw, sgt - 1.0e-4)), 1.0e-10);
    BOOST_CHECK_GT(double(cell.krg(sw, sgt + 1.0e-4)), 1.0e-3);

    // Three-phase cycle: the threshold follows the trapped saturation.
    WagCell<Scalar> cell3(wagHysterDeck(C, 0.5, 0.1, 0.001, 0.0));
    for (int i = 0; i <= 30; i += 2) {
        cell3.step(0.3, i / 100.0);
    }
    cell3.step(0.3, 0.25);
    BOOST_CHECK_EQUAL(cell3.gasOil().nState(), 2);
    BOOST_CHECK_GT(double(MaterialLaw::trappedGasSaturationWAG(cell3.manager.materialLawParams(0))), 0.0);
    BOOST_CHECK_SMALL(MaterialLaw::trappedGasSaturationWAG(cell3.manager.materialLawParams(0))
                      - cell3.trappedGas(), Scalar(tol));

    // Not applicable without WAG hysteresis.
    std::string deck = wagHysterDeck(C, 0.5, 0.1, 0.001, 0.0);
    const auto pos = deck.find("WAGHYSTR");
    deck.erase(pos, deck.find("/\n", pos) + 2 - pos);
    WagCell<Scalar> noWag(deck);
    for (int i = 0; i <= 40; i += 2) {
        noWag.step(sw, i / 100.0);
    }
    noWag.step(sw, 0.3);
    BOOST_CHECK_LT(MaterialLaw::trappedGasSaturationWAG(noWag.manager.materialLawParams(0)), 0.0);
}

// Three-phase cycles beyond nState = 2: secondary drainage with reduction,
// imbibition curves based on the trapped saturation of the previous cycle,
// fallback below the start of the drainage curve, and zero relperm at the
// trapped saturation.
BOOST_AUTO_TEST_CASE_TEMPLATE(WagThreePhaseCycles, Scalar, Types)
{
    const double C = 2.0;
    const double alpha = 0.5;
    const double tol = wagTol<Scalar>();
    WagCell<Scalar> cell(wagHysterDeck(C, alpha, 1.0e-6, 0.001, 0.0));
    const Scalar sw = 0.3;
    const double R = std::pow(0.2 / 0.3, alpha);
    const auto swGo = [&cell](double sg) { return Scalar(1.0 - cell.swco - sg); };

    // Waiting for gas, then first (secondary) drainage from the critical saturation.
    cell.step(sw, 0.0);
    cell.step(sw, 0.0);
    for (int i = 2; i <= 40; i += 2) {
        const double sg = i / 100.0;
        BOOST_CHECK_SMALL(cell.step(sw, sg) - R*wagK(sg), tol);
    }
    BOOST_CHECK_EQUAL(cell.gasOil().nState(), 2);
    const double sgt1 = wagTrapped(0.4, C, 0.0);
    BOOST_CHECK_SMALL(cell.trappedGas() - sgt1, tol);

    const auto imb1 = [&](double sg) { return R*wagK(wagFree(sg - sgt1, C)); };
    for (int i = 39; i >= 30; --i) {
        const double sg = i / 100.0;
        BOOST_CHECK_SMALL(cell.step(sw, sg) - imb1(sg), tol);
    }
    BOOST_CHECK_SMALL(cell.gasOil().computeKrImbWAG(swGo(0.4)) - R*wagK(0.4), tol);

    // Second drainage from Sg = 0.30.
    const double ki2 = imb1(0.30);
    const auto drain2 = [&](double sg) { return R*(wagK(sg) - wagK(0.30)) + ki2; };
    for (int i = 32; i <= 50; i += 2) {
        const double sg = i / 100.0;
        BOOST_CHECK_SMALL(cell.step(sw, sg) - drain2(sg), tol);
        if (i == 32) { // continuity at the start of the drainage curve
            BOOST_CHECK_SMALL(cell.krg(sw, 0.30) - ki2, tol);
        }
    }
    BOOST_CHECK_EQUAL(cell.gasOil().nState(), 3);
    const double sgt2 = wagTrapped(0.5, C, 0.0);
    BOOST_CHECK_SMALL(cell.trappedGas() - sgt2, tol);

    // Second imbibition: base = trapped saturation of the first cycle.
    const double C2 = 1.0/(sgt2 - sgt1) - 1.0/(0.5 - sgt1);
    const auto imb2 = [&](double sg) { return drain2(sgt1 + wagFree(sg - sgt2, C2)); };
    for (int i = 49; i >= 35; --i) {
        const double sg = i / 100.0;
        BOOST_CHECK_SMALL(cell.step(sw, sg) - imb2(sg), tol);
    }
    BOOST_CHECK_SMALL(cell.gasOil().computeKrImbWAG(swGo(0.5)) - drain2(0.5), tol);
    // The previous-cycle free gas transform is still applied (not a retrace of drainage).
    BOOST_CHECK_GT(drain2(0.40) - imb2(0.40), 1.0e-3);

    // Third drainage from Sg = 0.35.
    const double ki3 = imb2(0.35);
    const auto drain3 = [&](double sg) { return R*(wagK(sg) - wagK(0.35)) + ki3; };
    for (int i = 37; i <= 60; i += 1) {
        const double sg = i / 100.0;
        BOOST_CHECK_SMALL(cell.step(sw, sg) - drain3(sg), tol);
    }
    BOOST_CHECK_EQUAL(cell.gasOil().nState(), 4);
    const double sgt3 = wagTrapped(0.6, C, 0.0);
    BOOST_CHECK_SMALL(cell.trappedGas() - sgt3, tol);

    // Third imbibition (nState = 4), including the fallback below Sg = 0.35 on
    // the drainage curve and zero relperm below the trapped saturation.
    const double C3 = 1.0/(sgt3 - sgt2) - 1.0/(0.6 - sgt2);
    const double sgImb = wagKinv(ki3);
    const auto imb3 = [&](double sg) {
        const double x = sgt2 + wagFree(sg - sgt3, C3);
        if (x >= 0.35)
            return drain3(x);
        return wagK((x - sgt2)/(0.35 - sgt2) * sgImb);
    };
    bool fallbackTested = false;
    for (int i = 59; i >= 25; --i) {
        const double sg = i / 100.0;
        BOOST_CHECK_SMALL(cell.step(sw, sg) - imb3(sg), tol);
        fallbackTested = fallbackTested || (sgt2 + wagFree(sg - sgt3, C3) < 0.35 && sg > sgt3);
        if (sg <= sgt3) {
            BOOST_CHECK_SMALL(double(cell.krg(sw, sg)), tol);
        }
    }
    BOOST_CHECK(fallbackTested);
    BOOST_CHECK_SMALL(cell.gasOil().computeKrImbWAG(swGo(0.6)) - drain3(0.6), tol);
    BOOST_CHECK_SMALL(cell.trappedGas() - sgt3, tol);

    // Fourth drainage starting below the trapped saturation: starts at Sgt with krg = 0.
    const Scalar sgLow = 0.25;
    BOOST_CHECK_SMALL(double(cell.krg(sw, sgLow)), tol);
    for (int i = 26; i <= 40; i += 1) {
        const double sg = i / 100.0;
        const double expected = std::max(0.0, R*(wagK(sg) - wagK(sgt3)));
        BOOST_CHECK_SMALL(cell.step(sw, sg) - expected, tol);
    }
    BOOST_CHECK_EQUAL(cell.gasOil().nState(), 5);
}

// A reversal from drainage to imbibition, followed by a gas saturation increase
// smaller than the state update tolerance. The next drainage curve must then
// start at the current point of the imbibition curve, also right after the
// first imbibition update.
BOOST_AUTO_TEST_CASE_TEMPLATE(WagNextDrainageAfterFirstImbibitionUpdate, Scalar, Types)
{
    const double C = 2.0;
    const double alpha = 0.5;
    const double tol = wagTol<Scalar>();
    WagCell<Scalar> cell(wagHysterDeck(C, alpha, 1.0e-6, 0.001, 0.0));
    const Scalar sw = 0.3;

    cell.step(sw, 0.0);
    cell.step(sw, 0.0);
    for (int i = 2; i <= 40; i += 2) {
        cell.step(sw, i / 100.0);
    }
    BOOST_CHECK_EQUAL(cell.gasOil().nState(), 2);

    // First imbibition update, then krg must be continuous at the reversal.
    const double sgRev = 0.39;
    const Scalar krgRev = cell.step(sw, sgRev);
    for (const double dsg : { 1.0e-6, 1.0e-5, 1.0e-4, 5.0e-4 }) {
        BOOST_TEST_CONTEXT("dsg = " << dsg) {
            BOOST_CHECK_SMALL(double(cell.krg(sw, sgRev + dsg) - krgRev), 2.0 * dsg + tol);
            BOOST_CHECK_SMALL(double(cell.krg(sw, sgRev - dsg) - krgRev), 2.0 * dsg + tol);
        }
    }
    // A sub-tolerance increase continues the imbibition state.
    const Scalar krgUp = cell.step(sw, sgRev + 5.0e-4);
    BOOST_CHECK_SMALL(double(krgUp - krgRev), 2.0 * 5.0e-4 + tol);
}

// Gas arriving after a period without mobile gas: the drainage starts at the
// critical saturation and uses the water saturation at gas arrival.
BOOST_AUTO_TEST_CASE_TEMPLATE(WagGasArrival, Scalar, Types)
{
    const double alpha = 1.0;
    const double tol = wagTol<Scalar>();

    // Water above the threshold at gas arrival: secondary drainage, R = 0.2/0.4.
    {
        WagCell<Scalar> cell(wagHysterDeck(2.0, alpha, 1.0e-6, 0.001, 0.0));
        for (int k = 0; k < 3; ++k) {
            BOOST_CHECK_SMALL(double(cell.step(0.4, 0.0)), tol);
        }
        for (int i = 5; i <= 30; i += 5) {
            const double sg = i / 100.0;
            BOOST_CHECK_SMALL(cell.step(0.4, sg) - 0.5*wagK(sg), tol);
        }
        BOOST_CHECK_EQUAL(cell.gasOil().nState(), 2);
    }

    // Water dropping to connate as the gas arrives: primary (two-phase) drainage.
    {
        WagCell<Scalar> cell(wagHysterDeck(2.0, alpha, 1.0e-6, 0.001, 0.0));
        for (int k = 0; k < 3; ++k) {
            BOOST_CHECK_SMALL(double(cell.step(0.4, 0.0)), tol);
        }
        for (int i = 10; i <= 30; i += 5) {
            const double sg = i / 100.0;
            BOOST_CHECK_SMALL(cell.step(0.2, sg) - wagK(sg), tol);
        }
        BOOST_CHECK_EQUAL(cell.gasOil().nState(), 1);
    }

    // Water arriving during a two-phase drainage: switch to secondary drainage
    // from the current point, with R evaluated at the current water saturation.
    {
        WagCell<Scalar> cell(wagHysterDeck(2.0, alpha, 1.0e-6, 0.001, 0.0));
        for (int i = 0; i <= 20; i += 5) {
            const double sg = i / 100.0;
            BOOST_CHECK_SMALL(cell.step(0.2, sg) - wagK(sg), tol);
        }
        BOOST_CHECK_SMALL(cell.step(0.25, 0.25) - wagK(0.25), tol);
        BOOST_CHECK_EQUAL(cell.gasOil().nState(), 2);
        for (int i = 30; i <= 40; i += 5) {
            const double sg = i / 100.0;
            BOOST_CHECK_SMALL(cell.step(0.25, sg) - (0.8*(wagK(sg) - wagK(0.25)) + wagK(0.25)), tol);
        }
    }
}

// Gas barely exceeding the critical saturation before imbibition. The Land
// constant of the imbibition curve through the reversal point then suffers from
// cancellation, which must not give a NaN gas relperm or hysteresis state. Such
// a NaN state is hidden on drainage curves, but resurfaces on later imbibition.
BOOST_AUTO_TEST_CASE_TEMPLATE(WagTinyFreeGasAtReversal, Scalar, Types)
{
    const double sgcr = 0.05;
    const double tol = wagTol<Scalar>();
    const auto checkFiniteState = [](const auto& gasOil) {
        const auto state = gasOil.captureState();
        for (const double v : { state.cTransf, state.SncrtWAG, state.krnImbStart,
                                state.krnImbStartNxt, state.krnSwImbStart,
                                state.krnDrainStart, state.krnDrainStartNxt }) {
            BOOST_CHECK(std::isfinite(v));
        }
        BOOST_CHECK_GT(state.cTransf, 0.0);
    };

    for (const double excess : { 1.0e-9, 1.0e-8, 3.0e-8, 1.0e-7, 1.0e-6 }) {
        BOOST_TEST_CONTEXT("excess = " << excess) {
            WagCell<Scalar> cell(wagHysterDeck(3.0, 1.0, 0.1, 0.001, 0.1, sgcr));

            // Two-phase drainage to just above the critical saturation, and imbibition.
            for (int i = 0; i <= 5; ++i) {
                BOOST_CHECK_SMALL(double(cell.step(cell.swco, i / 100.0)), tol);
            }
            const double sgRev = sgcr + excess;
            BOOST_CHECK_SMALL(double(cell.step(cell.swco, sgRev)), tol);
            for (int i = 1; i <= 10; ++i) {
                const double sg = sgRev - i * 0.005;
                const Scalar krg = cell.step(cell.swco, sg);
                BOOST_CHECK(std::isfinite(krg));
                BOOST_CHECK_SMALL(double(krg), tol);
            }
            BOOST_CHECK_EQUAL(cell.gasOil().nState(), 1);
            checkFiniteState(cell.gasOil());

            // Water arrives and a three-phase drainage-imbibition cycle follows.
            const Scalar sw = 0.4;
            for (int i = 0; i <= 30; i += 2) {
                const Scalar krg = cell.step(sw, i / 100.0);
                BOOST_CHECK(std::isfinite(krg));
                BOOST_CHECK_GE(krg, 0.0);
            }
            BOOST_CHECK_EQUAL(cell.gasOil().nState(), 2);
            BOOST_CHECK_GT(double(cell.krg(sw, 0.30)), 0.0);
            for (int i = 29; i >= 0; --i) {
                const Scalar krg = cell.step(sw, i / 100.0);
                BOOST_CHECK(std::isfinite(krg));
                BOOST_CHECK_GE(krg, 0.0);
            }
            checkFiniteState(cell.gasOil());
        }
    }
}

// ---------------------------------------------------------------------------
// Capillary pressure hysteresis (Killough).
//
// Two-phase cell with the same linear curves for each pair of phases, as
// functions of the non-wetting saturation Sn:
//   Drainage:    0.1 bar at Sn = 0 (Sncrd = 0), 2 bar at Sn = Snmax = 0.8
//   Imbibition: -1 bar at Sn = Sncri = 0.3,     1 bar at Sn = Snmax = 0.8
// ---------------------------------------------------------------------------
namespace {

struct PcHysteresisSystem
{
    std::string name;
    std::string phases;
    std::string tables;
    int wettingPhaseIdx;
    int nonWettingPhaseIdx;
};

const std::vector<PcHysteresisSystem>& pcHysteresisSystems()
{
    static const std::vector<PcHysteresisSystem> systems {
        {"gas-water", "WATER\nGAS", R"(
SGFN
  0.0  0.0  0.0
  0.8  1.0  0.0 /
  0.3  0.0  0.0
  0.8  1.0  0.0 /
SWFN
  0.2  0.0  2.0
  1.0  1.0  0.1 /
  0.2  0.0  1.0
  0.7  0.4 -1.0 /
)", Fixture<double>::waterPhaseIdx, Fixture<double>::gasPhaseIdx},
        {"oil-water", "OIL\nWATER", R"(
SWOF
  0.2  0.0  1.0  2.0
  1.0  1.0  0.0  0.1 /
  0.2  0.0  1.0  1.0
  0.7  0.4  0.0 -1.0 /
)", Fixture<double>::waterPhaseIdx, Fixture<double>::oilPhaseIdx},
        {"gas-oil", "OIL\nGAS", R"(
SGOF
  0.0  0.0  1.0  0.1
  0.8  1.0  0.0  2.0 /
  0.3  0.0  0.4 -1.0
  0.8  1.0  0.0  1.0 /
)", Fixture<double>::oilPhaseIdx, Fixture<double>::gasPhaseIdx},
    };
    return systems;
}

// Deck with the drainage table as region 1 and the imbibition table as region 2.
// minWidth is item 16 of EHYSTR, the narrowest interval of a scanning curve.
std::string pcHysteresisDeck(const std::string& phases, const std::string& tables, const bool pcScaling,
                             const std::string& minWidth = "1*")
{
    return R"(
RUNSPEC
DIMENS
   1 1 1 /
TABDIMS
   2 /
)" + phases + R"(
SATOPTS
  HYSTER /
GRID
DX
   1*1000 /
DY
   1*1000 /
DZ
   1*50 /
TOPS
   1*0 /
PORO
  1*0.15 /
PROPS
)" + tables + R"(
EHYSTR
  0.1 2 1* 0.1 BOTH 8* )" + (pcScaling ? "1" : "0") + " 1* " + minWidth + R"( /
REGIONS
SATNUM
  1 /
IMBNUM
  2 /
)";
}

template <class Scalar>
struct PcHysteresisCell
{
    using MaterialLaw = typename Fixture<Scalar>::MaterialLaw;
    using MaterialLawManager = typename Fixture<Scalar>::MaterialLawManager;

    PcHysteresisCell(const PcHysteresisSystem& system, const std::string& deckString)
        : wettingPhaseIdx(system.wettingPhaseIdx)
        , nonWettingPhaseIdx(system.nonWettingPhaseIdx)
        , eclState(Opm::Parser{}.parseString(deckString))
    {
        manager.initFromState(eclState);
        manager.initParamsForElements(eclState, 1, doOldLookup, doNothing);
    }

    typename Fixture<Scalar>::FluidState fluidState(const double sn) const
    {
        typename Fixture<Scalar>::FluidState fs;
        for (int phaseIdx = 0; phaseIdx < Fixture<Scalar>::numPhases; ++phaseIdx) {
            fs.setSaturation(phaseIdx, 0.0);
        }
        fs.setSaturation(wettingPhaseIdx, 1.0 - sn);
        fs.setSaturation(nonWettingPhaseIdx, sn);
        return fs;
    }

    // Capillary pressure [bar] at Sn with the current hysteresis state.
    double pc(const double sn) const
    {
        std::array<Scalar, Fixture<Scalar>::numPhases> values{};
        MaterialLaw::capillaryPressures(values, manager.materialLawParams(0), fluidState(sn));
        return (values[nonWettingPhaseIdx] - values[wettingPhaseIdx]) / 1.0e5;
    }

    // A time step that ends at Sn.
    void step(const double sn)
    {
        MaterialLaw::updateHysteresis(manager.materialLawParams(0), fluidState(sn));
    }

    int wettingPhaseIdx;
    int nonWettingPhaseIdx;
    Opm::EclipseState eclState;
    MaterialLawManager manager;
};

double pcDrainage(const double sn) { return 0.1 + sn * 1.9/0.8; }
double pcImbibition(const double sn) { return std::max(-1.0, -1.0 + (sn - 0.3) * 2.0/0.5); }

// Trapped saturation for the largest non-wetting saturation snhy (EHYSTR item 4 = 0.1).
double pcTrapped(const double snhy)
{
    return snhy / (1.0 + 0.1*(0.8 - snhy) + (1.0/0.3 - 1.0/0.8)*snhy);
}

// Scanning curve between the trapped saturation and snhy (EHYSTR item 1 = 0.1). The
// imbibition curve is scaled to meet the drainage curve at Snmax.
double pcScanning(const double sn, const double snhy, const bool pcScaling)
{
    const double snr = pcTrapped(snhy);
    const double F = (1.0/(snhy - sn + 0.1) - 1.0/0.1) / (1.0/(snhy - snr + 0.1) - 1.0/0.1);
    const double s = pcScaling ? 0.3 + (0.8 - 0.3)*(sn - snr)/(snhy - snr) : sn;
    return pcDrainage(sn) + F*(2.0*pcImbibition(s) - pcDrainage(s));
}

template <class Scalar>
constexpr double pcTol() { return std::is_same_v<Scalar, float> ? 5.0e-3 : 1.0e-9; }

} // Anonymous namespace

BOOST_AUTO_TEST_CASE_TEMPLATE(PcHysteresisScanningCurve, Scalar, Types)
{
    for (const auto& system : pcHysteresisSystems()) {
        for (const bool pcScaling : { false, true }) {
            for (const double snhy : { 0.02, 0.1, 0.4, 0.8 }) {
                BOOST_TEST_CONTEXT(system.name << ", pcScaling = " << pcScaling << ", snhy = " << snhy) {
                    PcHysteresisCell<Scalar> cell(system, pcHysteresisDeck(system.phases, system.tables, pcScaling));
                    cell.step(0.0);
                    cell.step(snhy);

                    const double snr = pcTrapped(snhy);
                    for (const double part : { 0.1, 0.5, 0.9 }) {
                        const double sn = snhy - part*(snhy - snr);
                        BOOST_CHECK_SMALL(cell.pc(sn) - pcScanning(sn, snhy, pcScaling), pcTol<Scalar>());
                        BOOST_CHECK_SMALL(cell.pc((1.0 - part)*snr) - pcImbibition((1.0 - part)*snr), pcTol<Scalar>());
                    }
                }
            }
        }
    }
}

// After a trace of the non-wetting phase the scanning curve would be so narrow
// that the capillary pressure in practice jumps from the drainage to the
// imbibition curve (here by 1.1 bar). The cell stays on the drainage curve instead.
BOOST_AUTO_TEST_CASE_TEMPLATE(PcHysteresisTraceStaysOnDrainageCurve, Scalar, Types)
{
    for (const auto& system : pcHysteresisSystems()) {
        for (const bool pcScaling : { false, true }) {
            BOOST_TEST_CONTEXT(system.name << ", pcScaling = " << pcScaling) {
                PcHysteresisCell<Scalar> cell(system, pcHysteresisDeck(system.phases, system.tables, pcScaling));
                cell.step(0.0);

                // Scanning curves with a width of 7e-8, 7e-6 and 9e-5 in saturation.
                for (const double snhy : { 1.0e-6, 1.0e-4, 1.2e-3 }) {
                    cell.step(snhy);
                    for (const double part : { 0.0, 0.05, 0.5, 1.0 }) {
                        const double sn = (1.0 - part)*snhy;
                        BOOST_CHECK_SMALL(cell.pc(sn) - pcDrainage(sn), pcTol<Scalar>());
                    }
                }

                // With a width of 1.2e-4 the scanning curve is back. It starts at
                // the current state, so the capillary pressure does not jump when
                // the saturation history is updated.
                const double snhy = 1.5e-3;
                const double pcBefore = cell.pc(snhy);
                cell.step(snhy);
                BOOST_CHECK_EQUAL(cell.pc(snhy), pcBefore);

                // Also not just after the reversal, where the scanning curve is used.
                const double snReversed = snhy - 4*std::numeric_limits<Scalar>::epsilon();
                BOOST_CHECK_SMALL(cell.pc(snReversed) - pcBefore, 10*pcTol<Scalar>());

                const double snr = pcTrapped(snhy);
                const double sn = 0.5*(snhy + snr);
                BOOST_CHECK_SMALL(cell.pc(sn) - pcScanning(sn, snhy, pcScaling), 10*pcTol<Scalar>());
                BOOST_CHECK_SMALL(cell.pc(0.5*snr) - pcImbibition(0.5*snr), pcTol<Scalar>());
            }
        }
    }
}

// Item 16 of EHYSTR is the narrowest scanning curve that is followed.
BOOST_AUTO_TEST_CASE_TEMPLATE(PcHysteresisMinScanningWidth, Scalar, Types)
{
    for (const auto& system : pcHysteresisSystems()) {
        for (const bool pcScaling : { false, true }) {
            BOOST_TEST_CONTEXT(system.name << ", pcScaling = " << pcScaling) {
                // Zero: the capillary pressure goes to the imbibition curve also after a trace.
                PcHysteresisCell<Scalar> always(system, pcHysteresisDeck(system.phases, system.tables, pcScaling, "0"));
                always.step(0.0);
                for (const double snhy : { 1.0e-4, 1.2e-3 }) {
                    always.step(snhy);
                    const double sn = 0.5*pcTrapped(snhy);
                    BOOST_CHECK_SMALL(always.pc(sn) - pcImbibition(sn), pcTol<Scalar>());
                }

                // 1e-3: a width of 1.2e-4 and 9.1e-4 is too narrow, 1.1e-3 is not.
                PcHysteresisCell<Scalar> wide(system, pcHysteresisDeck(system.phases, system.tables, pcScaling, "1e-3"));
                wide.step(0.0);
                for (const double snhy : { 1.5e-3, 0.01 }) {
                    wide.step(snhy);
                    for (const double part : { 0.05, 0.5, 1.0 }) {
                        const double sn = (1.0 - part)*snhy;
                        BOOST_CHECK_SMALL(wide.pc(sn) - pcDrainage(sn), pcTol<Scalar>());
                    }
                }
                wide.step(0.012);
                const double sn = 0.5*(0.012 + pcTrapped(0.012));
                BOOST_CHECK_SMALL(wide.pc(sn) - pcScanning(sn, 0.012, pcScaling), 10*pcTol<Scalar>());
            }
        }
    }
}

// Nothing is trapped if the non-wetting saturation has not exceeded the critical
// saturation of the drainage curve (here Sncrd = 0.1): there is no scanning curve,
// and the capillary pressure must not jump to the imbibition curve at the reversal.
BOOST_AUTO_TEST_CASE_TEMPLATE(PcHysteresisNothingTrapped, Scalar, Types)
{
    const PcHysteresisSystem system {
        "gas-water, Sgcr = 0.1", "WATER\nGAS", R"(
SGFN
  0.0  0.0  0.0
  0.1  0.0  0.0
  0.8  1.0  0.0 /
  0.3  0.0  0.0
  0.8  1.0  0.0 /
SWFN
  0.2  0.0  2.0
  1.0  1.0  0.1 /
  0.2  0.0  1.0
  0.7  0.4 -1.0 /
)", Fixture<double>::waterPhaseIdx, Fixture<double>::gasPhaseIdx};

    for (const bool pcScaling : { false, true }) {
        PcHysteresisCell<Scalar> cell(system, pcHysteresisDeck(system.phases, system.tables, pcScaling));
        cell.step(0.0);
        for (const double snhy : { 0.05, 0.1 }) {
            cell.step(snhy);
            for (const double part : { 0.0, 0.05, 0.5, 1.0 }) {
                const double sn = (1.0 - part)*snhy;
                BOOST_CHECK_SMALL(cell.pc(sn) - pcDrainage(sn), pcTol<Scalar>());
            }
        }

        // With item 16 of EHYSTR = 0 the capillary pressure jumps at the reversal.
        PcHysteresisCell<Scalar> always(system, pcHysteresisDeck(system.phases, system.tables, pcScaling, "0"));
        always.step(0.0);
        always.step(0.05);
        BOOST_CHECK_SMALL(always.pc(0.04) - pcImbibition(0.04), pcTol<Scalar>());
    }
}
