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

#define BOOST_TEST_MODULE Compositional

#include <boost/test/unit_test.hpp>

#include <opm/common/OpmLog/LogUtil.hpp>
#include <opm/common/OpmLog/OpmLog.hpp>
#include <opm/common/OpmLog/StreamLog.hpp>
#include <opm/common/utility/OpmInputError.hpp>
#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/Compositional/CompositionalConfig.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/EclipseState/Runspec.hpp>
#include <opm/input/eclipse/EclipseState/Tables/Tabdims.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace Opm;

namespace {

Deck createCompositionalDeck()
{
    return Parser{}.parseString(R"(
------------------------------------------------------------------------
RUNSPEC
------------------------------------------------------------------------
TITLE
   SIMPLE CO2 CASE FOR PARSING TEST

METRIC

TABDIMS
8* 2 3/

OIL
GAS
DIMENS
4 1 1
/

COMPS
3 /

------------------------------------------------------------------------
GRID
------------------------------------------------------------------------
DX
4*10
/
DY
4*1
/
DZ
4*1
/

TOPS
4*0
/


PERMX
4*100
/

PERMY
4*100
/

PERMZ
4*100
/

PORO
1. 2*0.1  1.
/

------------------------------------------------------------------------
PROPS
------------------------------------------------------------------------

CNAMES
DECANE
CO2
METHANE
/

ROCK
68 0 /

EOS
PR /
SRK /

EOSS
PRCORR /
RK /
ZJ /

BIC
0
1 2 /
1
2 3 /

ACF
0.4 0.2 0.01 /
0.5 0.3 0.03 /

PCRIT
20. 70. 40. /
21. 71. 41. /

TCRIT
600. 300. 190. /
601. 301. 191. /

TBOIL
350. 450. 550. /
351. 451. 551. /

MW
142.  44.  16. /
142.1 44.1 16.1 /

VCRIT
0.6  0.1  0.1 /
0.61 0.11 0.11 /

SSHIFT
0.1 0.2 0.3 /
0.11 0.21 0.31 /


ZCRIT
0.28 0.25 0.26 /
0.29 0.26 0.27 /

PARACHOR
77. 78. 108. /
79. 80. 110. /


OMEGAA
0.5 1* 0.45 /
1* /

OMEGAB
1* 0.08 -1 /
0.09 1* 0.10 /


BICS
0
0.1 0.2 /
0.05
0.15 0.25 /
0.06
0.16 0.26 /

ACFS
0.41 0.21 0.011 /
0.51 0.31 0.031 /
0.52 0.32 0.032 /

PCRITS
22. 72. 42. /
23. 73. 43. /
24. 74. 44. /

TCRITS
602. 302. 192. /
603. 303. 193. /
604. 304. 194. /

TBOILS
352. 452. 552. /
353. 453. 553. /
354. 454. 554. /

MWS
143.  45.  17. /
143.1 45.1 17.1 /
143.2 45.2 17.2 /

VCRITS
0.62 0.12 0.12 /
0.63 0.13 0.13 /
0.64 0.14 0.14 /

ZCRITS
0.30 0.27 0.28 /
0.31 0.28 0.29 /
0.32 0.29 0.30 /


SSHIFTS
0.12 0.22 0.32 /
0.13 0.23 0.33 /
0.14 0.24 0.34 /


OMEGAAS
1* 0.5 1* /
0.6 1* 0.7 /
1* /

OMEGABS
0.09 1* -1 /
1* /
0.085 0.086 1* /


LBCCOEF
1* 0.025 1* 0.01 /


STCOND
15.0 /

SGOF
-- Sg    Krg    Kro    Pcgo
   0.0   0.0    1.0    0.0
   0.1   0.1    0.9    0.0
   0.2   0.2    0.8    0.0
   0.3   0.3    0.7    0.0
   0.4   0.4    0.6    0.0
   0.5   0.5    0.5    0.0
   0.6   0.6    0.4    0.0
   0.7   0.7    0.3    0.0
   0.8   0.8    0.2    0.0
   0.9   0.9    0.1    0.0
   1.0   1.0    0.0    0.0
/


------------------------------------------------------------------------
SOLUTION
------------------------------------------------------------------------

PRESSURE
1*150 2*75. 1*37.5
/

SGAS
4*1.
/

TEMPI
4*150
/

XMF
1*0.99 3*0.5
1*0.009 3*0.3
1*0.001 3*0.2
/

YMF
1*0.009 3*0.3
1*0.001 3*0.2
1*0.99  3*0.5
/

END
)");
}

// Collects the warnings of OpmLog while it lives, and removes its backend on any exit, also when
// the code under test throws: a backend that stays would write to a destroyed stream in the
// following tests.
class WarningCapture
{
public:
    WarningCapture()
    {
        OpmLog::addBackend("STREAM",
                           std::make_shared<StreamLog>(stream_, Log::MessageType::Warning));
    }
    ~WarningCapture() { OpmLog::removeBackend("STREAM"); }
    WarningCapture(const WarningCapture&) = delete;
    WarningCapture& operator=(const WarningCapture&) = delete;

    std::string str() const { return stream_.str(); }

private:
    std::ostringstream stream_;
};

// A black-oil storage run with H2STORE or CO2STORE, which nevertheless carries COMPS and CNAMES
Deck
createStorageDeck(const std::string& storage_keyword, const std::string& extra_props = "")
{
    const std::string deck_string = std::string {R"(
------------------------------------------------------------------------
RUNSPEC
------------------------------------------------------------------------
METRIC

)"} + storage_keyword
        + R"(

COMPS
2 /

DIMENS
 4 1 1 /

TABDIMS
/

GAS
WATER

------------------------------------------------------------------------
PROPS
------------------------------------------------------------------------
NCOMPS
 2 /

CNAMES
 'H2' 'H2O' /

)" + extra_props + R"(
END
)";

    return Parser {}.parseString(deck_string);
}

Deck createCompositionalDeckWithoutDefaultedKeywords()
{
    return Parser{}.parseString(R"(
------------------------------------------------------------------------
RUNSPEC
------------------------------------------------------------------------
METRIC

TABDIMS
8* 2 3/

OIL
GAS

DIMENS
1 1 1 /

COMPS
3 /

------------------------------------------------------------------------
GRID
------------------------------------------------------------------------
DX
1 /
DY
1 /
DZ
1 /
TOPS
0 /
PERMX
100 /
PERMY
100 /
PERMZ
100 /
PORO
0.1 /

------------------------------------------------------------------------
PROPS
------------------------------------------------------------------------
CNAMES
DECANE
CO2
METHANE
/

EOS
PR /
SRK /

ACF
0.4 0.2 0.01 /
0.5 0.3 0.03 /

PCRIT
20. 70. 40. /
21. 71. 41. /

TCRIT
600. 300. 190. /
601. 301. 191. /

MW
142.  44.  16. /
142.1 44.1 16.1 /

VCRIT
0.6  0.1  0.1 /
0.61 0.11 0.11 /

END
)");
}

void check_vectors_close(const std::vector<double>& v1, const std::vector<double>& v2, double tolerance) {
    BOOST_CHECK_EQUAL(v1.size(), v2.size());
    for(std::size_t i = 0; i < v1.size(); ++i) {
        BOOST_CHECK_CLOSE(v1[i], v2[i], tolerance);
    }
}

BOOST_AUTO_TEST_CASE(DefaultedCompositionalKeywordsArePopulatedWhenAbsent) {
    const Deck deck = createCompositionalDeckWithoutDefaultedKeywords();
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    constexpr std::size_t num_comps = 3;
    constexpr std::size_t num_eos_res = 2;
    constexpr std::size_t bic_size = num_comps * (num_comps - 1) / 2;
    constexpr double tolerance = 1.e-5;

    for (std::size_t eos_region = 0; eos_region < num_eos_res; ++eos_region) {
        const auto& bic = comp_config.binaryInteractionCoefficient(eos_region);
        BOOST_CHECK_EQUAL(bic_size, bic.size());
        check_vectors_close(std::vector<double>(bic_size, 0.0), bic, tolerance);

        const auto& volume_shift = comp_config.volumeShifts(eos_region);
        BOOST_CHECK_EQUAL(num_comps, volume_shift.size());
        check_vectors_close(std::vector<double>(num_comps, 0.0), volume_shift, tolerance);
    }

    // Without PARACHOR there are no parachors; nothing is defaulted in.
    for (std::size_t eos_region = 0; eos_region < num_eos_res; ++eos_region) {
        BOOST_CHECK(comp_config.parachors(eos_region).empty());
    }

    // Without LBCCOEF, the standard LBC coefficients apply.
    const auto& lbc = comp_config.lbcCoefficients();
    check_vectors_close(std::vector<double>{0.1023, 0.023364, 0.058533, -0.040758, 0.0093324},
                        std::vector<double>(lbc.begin(), lbc.end()), tolerance);
}

BOOST_AUTO_TEST_CASE(StorageRunsLeaveCompositionalConfigEmpty)
{
    // CO2STORE and H2STORE are black-oil options.  Both must leave the
    // compositional configuration empty even though the deck sets COMPS,
    // otherwise consumers see a component count with no EOS data behind it.
    for (const auto* storage : {"CO2STORE", "H2STORE"}) {
        BOOST_TEST_CONTEXT(storage)
        {
            const Deck deck = createStorageDeck(storage);
            const Runspec runspec {deck};

            const WarningCapture warnings;
            const CompositionalConfig comp_config {deck, runspec};

            // COMPS is read, so the run looks compositional by that measure
            // alone ...
            BOOST_CHECK_EQUAL(2U, runspec.numComps());
            BOOST_CHECK(runspec.compositionalMode());

            // ... but it is a black-oil run, and carries no EOS description.
            BOOST_CHECK(!runspec.compositional());
            BOOST_CHECK_EQUAL(0U, comp_config.numComps());
            BOOST_CHECK(comp_config.compName().empty());

            // The ignored keywords are reported.  CNAMES is only among them for
            // H2STORE: Co2StoreConfig reads it for the Ezrokhi tables of a
            // CO2STORE run, but nothing reads it for H2STORE.
            const auto reported = warnings.str();
            BOOST_CHECK(reported.find("NCOMPS") != std::string::npos);

            if (std::string {storage} == "CO2STORE") {
                BOOST_CHECK(reported.find("CNAMES") == std::string::npos);
            } else {
                BOOST_CHECK(reported.find("CNAMES") != std::string::npos);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(StorageRunsReportTheSpecificHeatKeywordsAsIgnored)
{
    // the specific-heat keywords are compositional properties as the others: a black-oil
    // storage run ignores them and says so
    const std::string keywords = "SPECHG\n 1.9 3.1 /\nHEATVAPS\n 520.0 360.0 /\n";
    for (const auto* storage : {"CO2STORE", "H2STORE"}) {
        BOOST_TEST_CONTEXT(storage)
        {
            const Deck deck = createStorageDeck(storage, keywords);
            const Runspec runspec {deck};

            const WarningCapture warnings;
            const CompositionalConfig comp_config {deck, runspec};

            const auto reported = warnings.str();
            BOOST_CHECK(reported.find("SPECHG") != std::string::npos);
            BOOST_CHECK(reported.find("HEATVAPS") != std::string::npos);
            BOOST_CHECK(reported.find("SPECHA") == std::string::npos);
        }
    }
}

BOOST_AUTO_TEST_CASE(CompositionalParsingTest) {
    const Deck deck = createCompositionalDeck();
    const Runspec runspec{deck};
    const Tabdims tabdims {deck};
    const CompositionalConfig comp_config{deck, runspec};

    constexpr std::size_t num_comps = 3;
    constexpr std::size_t num_eos_res = 2;
    constexpr std::size_t num_eos_sur = 3;

    BOOST_CHECK(runspec.compositionalMode());
    BOOST_CHECK_EQUAL(num_comps, runspec.numComps());

    BOOST_CHECK_EQUAL(num_eos_res, tabdims.getNumEosRes());
    BOOST_CHECK_EQUAL(num_eos_sur, tabdims.getNumEosSur());

    BOOST_CHECK(CompositionalConfig::EOSType::PR == comp_config.eosType(0));
    BOOST_CHECK(CompositionalConfig::EOSType::SRK == comp_config.eosType(1));

    BOOST_CHECK_EQUAL(288.15, comp_config.standardTemperature());
    BOOST_CHECK_EQUAL(101325, comp_config.standardPressure());

    BOOST_CHECK_EQUAL(num_comps, comp_config.compName().size());
    BOOST_CHECK("DECANE" == comp_config.compName()[0]);
    BOOST_CHECK("CO2" == comp_config.compName()[1]);
    BOOST_CHECK("METHANE" == comp_config.compName()[2]);

    constexpr double tolerance = 1.e-5;
    const auto& usys = deck.getActiveUnitSystem();
    using M = UnitSystem::measure;

    {
        const auto& acf0 = comp_config.acentricFactors(0);
        BOOST_CHECK_EQUAL(num_comps, acf0.size());
        check_vectors_close(std::vector<double>{0.4, 0.2, 0.01}, acf0, tolerance);
        const auto& acf1 = comp_config.acentricFactors(1);
        BOOST_CHECK_EQUAL(num_comps, acf1.size());
        check_vectors_close(std::vector<double>{0.5, 0.3, 0.03}, acf1, tolerance);
    }

    {
        const auto& cp0 = comp_config.criticalPressure(0);
        BOOST_CHECK_EQUAL(num_comps, cp0.size());
        const std::vector<double> ref_cp0 = {usys.to_si(M::pressure, 20), usys.to_si(M::pressure, 70), usys.to_si(M::pressure, 40)};
        check_vectors_close(ref_cp0, cp0, tolerance);
        const auto& cp1 = comp_config.criticalPressure(1);
        BOOST_CHECK_EQUAL(num_comps, cp1.size());
        const std::vector<double> ref_cp1 = {usys.to_si(M::pressure, 21), usys.to_si(M::pressure, 71), usys.to_si(M::pressure, 41)};
        check_vectors_close(ref_cp1, cp1, tolerance);
    }

    {
        const auto& ct0 = comp_config.criticalTemperature(0);
        BOOST_CHECK_EQUAL(num_comps, ct0.size());
        const std::vector<double> ref_ct0 = {usys.to_si(M::temperature_absolute, 600), usys.to_si(M::temperature_absolute, 300), usys.to_si(M::temperature_absolute, 190)};
        check_vectors_close(ref_ct0, ct0, tolerance);
        const auto& ct1 = comp_config.criticalTemperature(1);
        const std::vector<double> ref_ct1 = {usys.to_si(M::temperature_absolute, 601), usys.to_si(M::temperature_absolute, 301), usys.to_si(M::temperature_absolute, 191)};
        check_vectors_close(ref_ct1, ct1, tolerance);
    }

    {
        const auto& bt0 = comp_config.boilingTemperature(0);
        BOOST_CHECK_EQUAL(num_comps, bt0.size());
        const std::vector<double> ref_bt0 = {usys.to_si(M::temperature_absolute, 350), usys.to_si(M::temperature_absolute, 450), usys.to_si(M::temperature_absolute, 550)};
        check_vectors_close(ref_bt0, bt0, tolerance);
        const auto& bt1 = comp_config.boilingTemperature(1);
        const std::vector<double> ref_bt1 = {usys.to_si(M::temperature_absolute, 351), usys.to_si(M::temperature_absolute, 451), usys.to_si(M::temperature_absolute, 551)};
        check_vectors_close(ref_bt1, bt1, tolerance);
    }

    {
        const auto& cv0 = comp_config.criticalVolume(0);
        BOOST_CHECK_EQUAL(num_comps, cv0.size());
        const std::vector<double> ref_cv0 { usys.to_si( "GeometricVolume/Moles", 0.6),
                                            usys.to_si( "GeometricVolume/Moles", 0.1),
                                            usys.to_si( "GeometricVolume/Moles", 0.1) };
        check_vectors_close(ref_cv0, cv0, tolerance);
        const auto& cv1 = comp_config.criticalVolume(1);
        BOOST_CHECK_EQUAL(num_comps, cv1.size());
        const std::vector<double> ref_cv1 { usys.to_si( "GeometricVolume/Moles", 0.61),
                                            usys.to_si( "GeometricVolume/Moles", 0.11),
                                            usys.to_si( "GeometricVolume/Moles", 0.11) };
        check_vectors_close(ref_cv1, cv1, tolerance);
    }

    {
        const auto& zc0 = comp_config.criticalZFactor(0);
        BOOST_CHECK_EQUAL(num_comps, zc0.size());
        check_vectors_close(std::vector<double>{0.28, 0.25, 0.26}, zc0, tolerance);
        const auto& zc1 = comp_config.criticalZFactor(1);
        BOOST_CHECK_EQUAL(num_comps, zc1.size());
        check_vectors_close(std::vector<double>{0.29, 0.26, 0.27}, zc1, tolerance);
    }

    {
        const auto& bic0 = comp_config.binaryInteractionCoefficient(0);
        constexpr std::size_t bic_size = num_comps * (num_comps - 1) / 2;
        BOOST_CHECK_EQUAL(bic_size, bic0.size());
        const std::vector<double> ref_bic0 {0, 1, 2};
        check_vectors_close(ref_bic0, bic0, tolerance);
        const auto& bic1 = comp_config.binaryInteractionCoefficient(1);
        BOOST_CHECK_EQUAL(bic_size, bic1.size());
        const std::vector<double> ref_bic1 {1, 2, 3};
        check_vectors_close(ref_bic1, bic1, tolerance);
    }

    {
        const auto& mw0 = comp_config.molecularWeights(0);
        BOOST_CHECK_EQUAL(num_comps, mw0.size());
        const std::vector<double> ref_mw0 { usys.to_si( "Mass/Moles", 142.),
                                            usys.to_si( "Mass/Moles", 44.),
                                            usys.to_si( "Mass/Moles", 16) };
        check_vectors_close(ref_mw0, mw0, tolerance);
        const auto& mw1 = comp_config.molecularWeights(1);
        BOOST_CHECK_EQUAL(num_comps, mw1.size());
        const std::vector<double> ref_mw1 { usys.to_si( "Mass/Moles", 142.1),
                                            usys.to_si( "Mass/Moles", 44.1),
                                            usys.to_si( "Mass/Moles", 16.1) };
        check_vectors_close(ref_mw1, mw1, tolerance);
    }

    {
        const auto& vs0 = comp_config.volumeShifts(0);
        BOOST_CHECK_EQUAL(num_comps, vs0.size());
        check_vectors_close(std::vector<double>{0.1, 0.2, 0.3}, vs0, tolerance);
        const auto& vs1 = comp_config.volumeShifts(1);
        BOOST_CHECK_EQUAL(num_comps, vs1.size());
        check_vectors_close(std::vector<double>{0.11, 0.21, 0.31}, vs1, tolerance);
    }

    {
        // OMEGAA / OMEGAB: region 0 uses PR defaults, region 1 uses SRK defaults.
        // Only positive deck values override the EOS-type-dependent defaults; the
        // keyword item default (-1) and 1* keep the per-region default.
        constexpr double pr_omega_a  = 0.457235529;
        constexpr double pr_omega_b  = 0.077796074;
        constexpr double srk_omega_a = 0.4274802;
        constexpr double srk_omega_b = 0.08664035;

        const auto& oa0 = comp_config.omegaA(0);
        BOOST_CHECK_EQUAL(num_comps, oa0.size());
        // second value defaulted (1*), first/third overridden
        check_vectors_close(std::vector<double>{0.5, pr_omega_a, 0.45}, oa0, tolerance);
        const auto& oa1 = comp_config.omegaA(1);
        BOOST_CHECK_EQUAL(num_comps, oa1.size());
        // entire region defaulted -> SRK defaults
        check_vectors_close(std::vector<double>{srk_omega_a, srk_omega_a, srk_omega_a}, oa1, tolerance);

        const auto& ob0 = comp_config.omegaB(0);
        BOOST_CHECK_EQUAL(num_comps, ob0.size());
        // first value defaulted, second overridden, third explicitly -1 (kept as default)
        check_vectors_close(std::vector<double>{pr_omega_b, 0.08, pr_omega_b}, ob0, tolerance);
        const auto& ob1 = comp_config.omegaB(1);
        BOOST_CHECK_EQUAL(num_comps, ob1.size());
        check_vectors_close(std::vector<double>{0.09, srk_omega_b, 0.10}, ob1, tolerance);
    }

    {
        // PARACHOR: one value per component in each reservoir EOS region.
        const auto& par0 = comp_config.parachors(0);
        BOOST_CHECK_EQUAL(num_comps, par0.size());
        check_vectors_close(std::vector<double>{77., 78., 108.}, par0, tolerance);
        const auto& par1 = comp_config.parachors(1);
        BOOST_CHECK_EQUAL(num_comps, par1.size());
        check_vectors_close(std::vector<double>{79., 80., 110.}, par1, tolerance);
    }

    {
        // LBCCOEF: second and fourth coefficients overridden (1* keeps the
        // standard LBC defaults).
        const auto& lbc = comp_config.lbcCoefficients();
        check_vectors_close(std::vector<double>{0.1023, 0.025, 0.058533, 0.01, 0.0093324},
                            std::vector<double>(lbc.begin(), lbc.end()), tolerance);
    }

    // Surface-condition EOS region properties
    BOOST_CHECK(CompositionalConfig::EOSType::PRCORR == comp_config.eosTypeSurf(0));
    BOOST_CHECK(CompositionalConfig::EOSType::RK     == comp_config.eosTypeSurf(1));
    BOOST_CHECK(CompositionalConfig::EOSType::ZJ     == comp_config.eosTypeSurf(2));

    {
        const auto& acfs0 = comp_config.acentricFactorsSurf(0);
        const auto& acfs1 = comp_config.acentricFactorsSurf(1);
        const auto& acfs2 = comp_config.acentricFactorsSurf(2);
        BOOST_CHECK_EQUAL(num_comps, acfs0.size());
        BOOST_CHECK_EQUAL(num_comps, acfs1.size());
        BOOST_CHECK_EQUAL(num_comps, acfs2.size());
        check_vectors_close(std::vector<double>{0.41, 0.21, 0.011}, acfs0, tolerance);
        check_vectors_close(std::vector<double>{0.51, 0.31, 0.031}, acfs1, tolerance);
        check_vectors_close(std::vector<double>{0.52, 0.32, 0.032}, acfs2, tolerance);
    }

    {
        const std::vector<double> ref_cps0 = {usys.to_si(M::pressure, 22), usys.to_si(M::pressure, 72),
                                              usys.to_si(M::pressure, 42)};
        const std::vector<double> ref_cps1 = {usys.to_si(M::pressure, 23), usys.to_si(M::pressure, 73),
                                              usys.to_si(M::pressure, 43)};
        const std::vector<double> ref_cps2 = {usys.to_si(M::pressure, 24), usys.to_si(M::pressure, 74),
                                              usys.to_si(M::pressure, 44)};
        check_vectors_close(ref_cps0, comp_config.criticalPressureSurf(0), tolerance);
        check_vectors_close(ref_cps1, comp_config.criticalPressureSurf(1), tolerance);
        check_vectors_close(ref_cps2, comp_config.criticalPressureSurf(2), tolerance);
    }

    {
        const std::vector<double> ref_cts0 = {usys.to_si(M::temperature_absolute, 602),
                                              usys.to_si(M::temperature_absolute, 302),
                                              usys.to_si(M::temperature_absolute, 192)};
        const std::vector<double> ref_cts1 = {usys.to_si(M::temperature_absolute, 603),
                                              usys.to_si(M::temperature_absolute, 303),
                                              usys.to_si(M::temperature_absolute, 193)};
        const std::vector<double> ref_cts2 = {usys.to_si(M::temperature_absolute, 604),
                                              usys.to_si(M::temperature_absolute, 304),
                                              usys.to_si(M::temperature_absolute, 194)};
        check_vectors_close(ref_cts0, comp_config.criticalTemperatureSurf(0), tolerance);
        check_vectors_close(ref_cts1, comp_config.criticalTemperatureSurf(1), tolerance);
        check_vectors_close(ref_cts2, comp_config.criticalTemperatureSurf(2), tolerance);
    }

    {
        const std::vector<double> ref_bts0 = {usys.to_si(M::temperature_absolute, 352),
                                              usys.to_si(M::temperature_absolute, 452),
                                              usys.to_si(M::temperature_absolute, 552)};
        const std::vector<double> ref_bts1 = {usys.to_si(M::temperature_absolute, 353),
                                              usys.to_si(M::temperature_absolute, 453),
                                              usys.to_si(M::temperature_absolute, 553)};
        const std::vector<double> ref_bts2 = {usys.to_si(M::temperature_absolute, 354),
                                              usys.to_si(M::temperature_absolute, 454),
                                              usys.to_si(M::temperature_absolute, 554)};
        check_vectors_close(ref_bts0, comp_config.boilingTemperatureSurf(0), tolerance);
        check_vectors_close(ref_bts1, comp_config.boilingTemperatureSurf(1), tolerance);
        check_vectors_close(ref_bts2, comp_config.boilingTemperatureSurf(2), tolerance);
    }

    {
        const std::vector<double> ref_cvs0{usys.to_si("GeometricVolume/Moles", 0.62),
                                           usys.to_si("GeometricVolume/Moles", 0.12),
                                           usys.to_si("GeometricVolume/Moles", 0.12)};
        const std::vector<double> ref_cvs1{usys.to_si("GeometricVolume/Moles", 0.63),
                                           usys.to_si("GeometricVolume/Moles", 0.13),
                                           usys.to_si("GeometricVolume/Moles", 0.13)};
        const std::vector<double> ref_cvs2{usys.to_si("GeometricVolume/Moles", 0.64),
                                           usys.to_si("GeometricVolume/Moles", 0.14),
                                           usys.to_si("GeometricVolume/Moles", 0.14)};
        check_vectors_close(ref_cvs0, comp_config.criticalVolumeSurf(0), tolerance);
        check_vectors_close(ref_cvs1, comp_config.criticalVolumeSurf(1), tolerance);
        check_vectors_close(ref_cvs2, comp_config.criticalVolumeSurf(2), tolerance);
    }

    {
        check_vectors_close(std::vector<double>{0.30, 0.27, 0.28}, comp_config.criticalZFactorSurf(0), tolerance);
        check_vectors_close(std::vector<double>{0.31, 0.28, 0.29}, comp_config.criticalZFactorSurf(1), tolerance);
        check_vectors_close(std::vector<double>{0.32, 0.29, 0.30}, comp_config.criticalZFactorSurf(2), tolerance);
    }

    {
        constexpr std::size_t bic_size = num_comps * (num_comps - 1) / 2;
        const auto& bics0 = comp_config.binaryInteractionCoefficientSurf(0);
        const auto& bics1 = comp_config.binaryInteractionCoefficientSurf(1);
        const auto& bics2 = comp_config.binaryInteractionCoefficientSurf(2);
        BOOST_CHECK_EQUAL(bic_size, bics0.size());
        BOOST_CHECK_EQUAL(bic_size, bics1.size());
        BOOST_CHECK_EQUAL(bic_size, bics2.size());
        check_vectors_close(std::vector<double>{0, 0.1, 0.2}, bics0, tolerance);
        check_vectors_close(std::vector<double>{0.05, 0.15, 0.25}, bics1, tolerance);
        check_vectors_close(std::vector<double>{0.06, 0.16, 0.26}, bics2, tolerance);
    }

    {
        const std::vector<double> ref_mws0{usys.to_si("Mass/Moles", 143.),
                                           usys.to_si("Mass/Moles", 45.),
                                           usys.to_si("Mass/Moles", 17.)};
        const std::vector<double> ref_mws1{usys.to_si("Mass/Moles", 143.1),
                                           usys.to_si("Mass/Moles", 45.1),
                                           usys.to_si("Mass/Moles", 17.1)};
        const std::vector<double> ref_mws2{usys.to_si("Mass/Moles", 143.2),
                                           usys.to_si("Mass/Moles", 45.2),
                                           usys.to_si("Mass/Moles", 17.2)};
        check_vectors_close(ref_mws0, comp_config.molecularWeightsSurf(0), tolerance);
        check_vectors_close(ref_mws1, comp_config.molecularWeightsSurf(1), tolerance);
        check_vectors_close(ref_mws2, comp_config.molecularWeightsSurf(2), tolerance);
    }

    {
        check_vectors_close(std::vector<double>{0.12, 0.22, 0.32}, comp_config.volumeShiftsSurf(0), tolerance);
        check_vectors_close(std::vector<double>{0.13, 0.23, 0.33}, comp_config.volumeShiftsSurf(1), tolerance);
        check_vectors_close(std::vector<double>{0.14, 0.24, 0.34}, comp_config.volumeShiftsSurf(2), tolerance);
    }

    {
        // OMEGAAS / OMEGABS: surface EOS regions are PRCORR, RK, ZJ.
        // Defaults follow the surface EOS type; only positive values override.
        constexpr double prcorr_omega_a = 0.457235529;
        constexpr double prcorr_omega_b = 0.077796074;
        constexpr double rk_omega_a     = 0.4274802;
        constexpr double rk_omega_b     = 0.08664035;
        constexpr double zj_omega_a     = 0.4274802;
        constexpr double zj_omega_b     = 0.08664035;

        // OMEGAAS region 0: defaulted, 0.5, defaulted -> PRCORR defaults except second.
        check_vectors_close(std::vector<double>{prcorr_omega_a, 0.5, prcorr_omega_a},
                            comp_config.omegaASurf(0), tolerance);
        // region 1: 0.6, defaulted, 0.7 -> RK default in the middle.
        check_vectors_close(std::vector<double>{0.6, rk_omega_a, 0.7},
                            comp_config.omegaASurf(1), tolerance);
        // region 2: fully defaulted -> ZJ defaults.
        check_vectors_close(std::vector<double>{zj_omega_a, zj_omega_a, zj_omega_a},
                            comp_config.omegaASurf(2), tolerance);

        // OMEGABS region 0: 0.09, defaulted, explicit -1 (kept default).
        check_vectors_close(std::vector<double>{0.09, prcorr_omega_b, prcorr_omega_b},
                            comp_config.omegaBSurf(0), tolerance);
        // region 1: fully defaulted -> RK defaults.
        check_vectors_close(std::vector<double>{rk_omega_b, rk_omega_b, rk_omega_b},
                            comp_config.omegaBSurf(1), tolerance);
        // region 2: 0.085, 0.086, defaulted -> ZJ default last.
        check_vectors_close(std::vector<double>{0.085, 0.086, zj_omega_b},
                            comp_config.omegaBSurf(2), tolerance);
    }

    EclipseState es(deck);
    const auto& fp = es.fieldProps();
    const std::size_t num_cell = es.getInputGrid().getNumActive();
    {
        const auto& xmf = fp.get_double("XMF");
        BOOST_CHECK_EQUAL(xmf.size(), num_comps * num_cell);
        std::vector<double> ref_xmf{0.99, 0.5, 0.5, 0.5,
                                    0.009, 0.3, 0.3, 0.3,
                                    0.001, 0.2, 0.2, 0.2};
        check_vectors_close(xmf, ref_xmf, tolerance);
    }

    {
        const auto& ymf = fp.get_double("YMF");
        BOOST_CHECK_EQUAL(ymf.size(), num_comps * num_cell);
        std::vector<double> ref_ymf{0.009, 0.3, 0.3, 0.3,
                                    0.001, 0.2, 0.2, 0.2,
                                    0.99, 0.5, 0.5, 0.5};

        check_vectors_close(ymf, ref_ymf, tolerance);
    }

    {
        const auto& tempi = fp.get_double("TEMPI");
        BOOST_CHECK_EQUAL(tempi.size(), num_cell);
        std::vector<double> ref_tempi(4, 150. + 273.15);
        check_vectors_close(tempi, ref_tempi, tolerance);
    }
}

BOOST_AUTO_TEST_CASE(SolutionMethodKeywordsAreRecognized)
{
    const auto defaultedDeck = Parser{}.parseString("RUNSPEC\n");
    BOOST_CHECK(!Runspec {defaultedDeck}.solutionMethodSpecified());

    for (const auto* method : {"AIM", "FULLIMP", "IMPES"}) {
        const auto deck = Parser{}.parseString(std::string{"RUNSPEC\n"} + method + "\n");

        BOOST_CHECK(deck.hasKeyword(method));
        BOOST_CHECK(Runspec {deck}.solutionMethodSpecified());
    }
}

Deck createCompositionalDeckZMF()
{
    return Parser{}.parseString(R"(
------------------------------------------------------------------------
RUNSPEC
------------------------------------------------------------------------
TITLE
   SIMPLE CO2 CASE FOR PARSING TEST

METRIC

TABDIMS
8* 2 3/

OIL
GAS
DIMENS
4 1 1
/

COMPS
3 /

------------------------------------------------------------------------
GRID
------------------------------------------------------------------------
DX
4*10
/
DY
4*1
/
DZ
4*1
/

TOPS
4*0
/


PERMX
4*100
/

PERMY
4*100
/

PERMZ
4*100
/

PORO
1. 2*0.1  1.
/

------------------------------------------------------------------------
PROPS
------------------------------------------------------------------------

CNAMES
DECANE
CO2
METHANE
/

ROCK
68 0 /

EOS
PR /
SRK /

BIC
0
1 2 /
1
2 3 /

ACF
0.4 0.2 0.01 /
0.5 0.3 0.03 /

PCRIT
20. 70. 40. /
21. 71. 41. /

TCRIT
600. 300. 190. /
601. 301. 191. /

MW
142.  44.  16. /
142.1 44.1 16.1 /

VCRIT
0.6  0.1  0.1 /
0.61 0.11 0.11 /

SSHIFT
0.1 0.2 0.3 /
0.11 0.21 0.31 /


ZCRIT
0.28 0.25 0.26 /
0.29 0.26 0.27 /

STCOND
15.0 /

SGOF
-- Sg    Krg    Kro    Pcgo
   0.0   0.0    1.0    0.0
   0.1   0.1    0.9    0.0
   0.2   0.2    0.8    0.0
   0.3   0.3    0.7    0.0
   0.4   0.4    0.6    0.0
   0.5   0.5    0.5    0.0
   0.6   0.6    0.4    0.0
   0.7   0.7    0.3    0.0
   0.8   0.8    0.2    0.0
   0.9   0.9    0.1    0.0
   1.0   1.0    0.0    0.0
/


------------------------------------------------------------------------
SOLUTION
------------------------------------------------------------------------

PRESSURE
1*150 2*75. 1*37.5
/

SGAS
4*1.
/

TEMPI
4*150
/

ZMF
1*0.99 3*0.5
1*0.009 3*0.3
1*0.001 3*0.2
/

END
)");
}
// createCompositionalDeckZMF() is almost same with createCompositionalDeck(), except using ZMF instead of XMF and YMF.
// Later we can decide which deck to keep or modify the two decks to test different sets of compositiona setups.
// For now, we keep both two.
BOOST_AUTO_TEST_CASE(CompositionalParsingTestZMF) {
    const Deck deck = createCompositionalDeckZMF();
    const Runspec runspec{deck};
    const Tabdims tabdims{deck};
    const CompositionalConfig comp_config{deck, runspec};

    constexpr std::size_t num_comps = 3;
    constexpr std::size_t num_eos_res = 2;
    constexpr std::size_t num_eos_sur = 3;

    BOOST_CHECK(runspec.compositionalMode());
    BOOST_CHECK_EQUAL(num_comps, runspec.numComps());

    BOOST_CHECK_EQUAL(num_eos_res, tabdims.getNumEosRes());
    BOOST_CHECK_EQUAL(num_eos_sur, tabdims.getNumEosSur());

    BOOST_CHECK(CompositionalConfig::EOSType::PR == comp_config.eosType(0));
    BOOST_CHECK(CompositionalConfig::EOSType::SRK == comp_config.eosType(1));

    BOOST_CHECK_EQUAL(288.15, comp_config.standardTemperature());
    BOOST_CHECK_EQUAL(101325, comp_config.standardPressure());

    BOOST_CHECK_EQUAL(num_comps, comp_config.compName().size());
    BOOST_CHECK("DECANE" == comp_config.compName()[0]);
    BOOST_CHECK("CO2" == comp_config.compName()[1]);
    BOOST_CHECK("METHANE" == comp_config.compName()[2]);

    constexpr double tolerance = 1.e-5;
    const auto& usys = deck.getActiveUnitSystem();
    using M = UnitSystem::measure;

    {
        const auto& acf0 = comp_config.acentricFactors(0);
        BOOST_CHECK_EQUAL(num_comps, acf0.size());
        check_vectors_close(std::vector<double>{0.4, 0.2, 0.01}, acf0, tolerance);
        const auto& acf1 = comp_config.acentricFactors(1);
        BOOST_CHECK_EQUAL(num_comps, acf1.size());
        check_vectors_close(std::vector<double>{0.5, 0.3, 0.03}, acf1, tolerance);
    }

    {
        const auto& cp0 = comp_config.criticalPressure(0);
        BOOST_CHECK_EQUAL(num_comps, cp0.size());
        const std::vector<double> ref_cp0 = {usys.to_si(M::pressure, 20), usys.to_si(M::pressure, 70),
                                             usys.to_si(M::pressure, 40)};
        check_vectors_close(ref_cp0, cp0, tolerance);
        const auto& cp1 = comp_config.criticalPressure(1);
        BOOST_CHECK_EQUAL(num_comps, cp1.size());
        const std::vector<double> ref_cp1 = {usys.to_si(M::pressure, 21), usys.to_si(M::pressure, 71),
                                             usys.to_si(M::pressure, 41)};
        check_vectors_close(ref_cp1, cp1, tolerance);
    }

    {
        const auto& ct0 = comp_config.criticalTemperature(0);
        BOOST_CHECK_EQUAL(num_comps, ct0.size());
        const std::vector<double> ref_ct0 = {usys.to_si(M::temperature_absolute, 600),
                                             usys.to_si(M::temperature_absolute, 300),
                                             usys.to_si(M::temperature_absolute, 190)};
        check_vectors_close(ref_ct0, ct0, tolerance);
        const auto& ct1 = comp_config.criticalTemperature(1);
        const std::vector<double> ref_ct1 = {usys.to_si(M::temperature_absolute, 601),
                                             usys.to_si(M::temperature_absolute, 301),
                                             usys.to_si(M::temperature_absolute, 191)};
        check_vectors_close(ref_ct1, ct1, tolerance);
    }

    {
        const auto& cv0 = comp_config.criticalVolume(0);
        BOOST_CHECK_EQUAL(num_comps, cv0.size());
        const std::vector<double> ref_cv0{usys.to_si("GeometricVolume/Moles", 0.6),
                                          usys.to_si("GeometricVolume/Moles", 0.1),
                                          usys.to_si("GeometricVolume/Moles", 0.1)};
        check_vectors_close(ref_cv0, cv0, tolerance);
        const auto& cv1 = comp_config.criticalVolume(1);
        BOOST_CHECK_EQUAL(num_comps, cv1.size());
        const std::vector<double> ref_cv1{usys.to_si("GeometricVolume/Moles", 0.61),
                                          usys.to_si("GeometricVolume/Moles", 0.11),
                                          usys.to_si("GeometricVolume/Moles", 0.11)};
        check_vectors_close(ref_cv1, cv1, tolerance);
    }

    {
        const auto& bic0 = comp_config.binaryInteractionCoefficient(0);
        constexpr std::size_t bic_size = num_comps * (num_comps - 1) / 2;
        BOOST_CHECK_EQUAL(bic_size, bic0.size());
        const std::vector<double> ref_bic0{0, 1, 2};
        check_vectors_close(ref_bic0, bic0, tolerance);
        const auto& bic1 = comp_config.binaryInteractionCoefficient(1);
        BOOST_CHECK_EQUAL(bic_size, bic1.size());
        const std::vector<double> ref_bic1{1, 2, 3};
        check_vectors_close(ref_bic1, bic1, tolerance);
    }

    {
        const auto& mw0 = comp_config.molecularWeights(0);
        BOOST_CHECK_EQUAL(num_comps, mw0.size());
        const std::vector<double> ref_mw0{usys.to_si("Mass/Moles", 142.),
                                          usys.to_si("Mass/Moles", 44.),
                                          usys.to_si("Mass/Moles", 16)};
        check_vectors_close(ref_mw0, mw0, tolerance);
        const auto& mw1 = comp_config.molecularWeights(1);
        BOOST_CHECK_EQUAL(num_comps, mw1.size());
        const std::vector<double> ref_mw1{usys.to_si("Mass/Moles", 142.1),
                                          usys.to_si("Mass/Moles", 44.1),
                                          usys.to_si("Mass/Moles", 16.1)};
        check_vectors_close(ref_mw1, mw1, tolerance);
    }

    EclipseState es(deck);
    const auto& fp = es.fieldProps();
    const std::size_t num_cell = es.getInputGrid().getNumActive();
    {
        const auto& zmf = fp.get_double("ZMF");
        BOOST_CHECK_EQUAL(zmf.size(), num_comps * num_cell);
        std::vector<double> ref_zmf{0.99, 0.5, 0.5, 0.5,
                                    0.009, 0.3, 0.3, 0.3,
                                    0.001, 0.2, 0.2, 0.2};
        check_vectors_close(zmf, ref_zmf, tolerance);
    }

    {
        const auto& tempi = fp.get_double("TEMPI");
        BOOST_CHECK_EQUAL(tempi.size(), num_cell);
        std::vector<double> ref_tempi(4, 150. + 273.15);
        check_vectors_close(tempi, ref_tempi, tolerance);
    }
}

BOOST_AUTO_TEST_CASE(PRCORRKeywordTest) {
    // Minimal compositional deck used to verify the handling of the PRCORR
    // keyword. There are two EOS regions: the first uses PR (and must be
    // promoted to PRCORR by PRCORR), the second uses SRK (and must be left
    // unchanged by PRCORR).
    const std::string deck_string = R"(
RUNSPEC

METRIC

TABDIMS
 8* 2 3 /

OIL
GAS

DIMENS
 1 1 1 /

COMPS
 2 /

GRID

DX
 1*10 /
DY
 1*10 /
DZ
 1*10 /
TOPS
 1*0 /
PERMX
 1*100 /
PERMY
 1*100 /
PERMZ
 1*100 /
PORO
 1*0.1 /

PROPS

CNAMES
 C1
 C10
/

EOS
 PR /
 SRK /

PRCORR

END
)";

    const Deck deck = Parser{}.parseString(deck_string);
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    BOOST_CHECK(CompositionalConfig::EOSType::PRCORR == comp_config.eosType(0));
    // PRCORR should have no effect on the second region since it is SRK.
    BOOST_CHECK(CompositionalConfig::EOSType::SRK == comp_config.eosType(1));

    // PRCORR also affects surface EOS regions inherited from reservoir EOS.
    BOOST_CHECK(CompositionalConfig::EOSType::PRCORR == comp_config.eosTypeSurf(0));
    BOOST_CHECK(CompositionalConfig::EOSType::SRK    == comp_config.eosTypeSurf(1));
    BOOST_CHECK(CompositionalConfig::EOSType::SRK    == comp_config.eosTypeSurf(2));
}

Deck createCompositionalDeckSurfaceDefaults()
{
    // NMEOSR=2, NMEOSS=3, no surface keywords: surface values must inherit from reservoir values.
    return Parser{}.parseString(R"(
RUNSPEC
TITLE
   SURFACE DEFAULTS TEST

METRIC

TABDIMS
8* 2 3/

OIL
GAS
DIMENS
4 1 1
/

COMPS
3 /

GRID
DX
4*10 /
DY
4*1 /
DZ
4*1 /
TOPS
4*0 /
PERMX
4*100 /
PERMY
4*100 /
PERMZ
4*100 /
PORO
4*0.1 /

PROPS

CNAMES
DECANE
CO2
METHANE
/

EOS
PR /
SRK /

MW
142.  44.  16. /
142.1 44.1 16.1 /

ACF
0.4 0.2 0.01 /
0.5 0.3 0.03 /

PCRIT
20. 70. 40. /
21. 71. 41. /

TCRIT
600. 300. 190. /
601. 301. 191. /

TBOIL
350. 450. 550. /
351. 451. 551. /

VCRIT
0.6  0.1  0.1 /
0.61 0.11 0.11 /

ZCRIT
0.28 0.25 0.26 /
0.29 0.26 0.27 /

SSHIFT
0.1 0.2 0.3 /
0.11 0.21 0.31 /

BIC
0
1 2 /
1
2 3 /

END
)");
}

BOOST_AUTO_TEST_CASE(SurfaceDefaultsFromReservoirTest) {
    const Deck deck = createCompositionalDeckSurfaceDefaults();
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    constexpr std::size_t num_comps = 3;
    constexpr double tolerance = 1.e-5;
    const auto& usys = deck.getActiveUnitSystem();
    using M = UnitSystem::measure;

    // Without EOSS, surface EOS types inherit from reservoir EOS (last region repeated).
    BOOST_CHECK(CompositionalConfig::EOSType::PR  == comp_config.eosTypeSurf(0));
    BOOST_CHECK(CompositionalConfig::EOSType::SRK == comp_config.eosTypeSurf(1));
    BOOST_CHECK(CompositionalConfig::EOSType::SRK == comp_config.eosTypeSurf(2));

    // Without MWS, molecular weights inherit from MW.
    {
        const auto& mws0 = comp_config.molecularWeightsSurf(0);
        const auto& mws1 = comp_config.molecularWeightsSurf(1);
        const auto& mws2 = comp_config.molecularWeightsSurf(2);
        BOOST_CHECK_EQUAL(num_comps, mws0.size());
        check_vectors_close(comp_config.molecularWeights(0), mws0, tolerance);
        check_vectors_close(comp_config.molecularWeights(1), mws1, tolerance);
        check_vectors_close(comp_config.molecularWeights(1), mws2, tolerance);
    }

    // Without ACFS, acentric factors inherit from ACF.
    check_vectors_close(std::vector<double>{0.4, 0.2, 0.01},
                        comp_config.acentricFactorsSurf(0), tolerance);
    check_vectors_close(std::vector<double>{0.5, 0.3, 0.03},
                        comp_config.acentricFactorsSurf(1), tolerance);
    check_vectors_close(std::vector<double>{0.5, 0.3, 0.03},
                        comp_config.acentricFactorsSurf(2), tolerance);

    // Without PCRITS, critical pressure inherits from PCRIT.
    {
        const std::vector<double> ref_pcs0{usys.to_si(M::pressure, 20),
                                           usys.to_si(M::pressure, 70),
                                           usys.to_si(M::pressure, 40)};
        const std::vector<double> ref_pcs1{usys.to_si(M::pressure, 21),
                                           usys.to_si(M::pressure, 71),
                                           usys.to_si(M::pressure, 41)};
        check_vectors_close(ref_pcs0, comp_config.criticalPressureSurf(0), tolerance);
        check_vectors_close(ref_pcs1, comp_config.criticalPressureSurf(1), tolerance);
        check_vectors_close(ref_pcs1, comp_config.criticalPressureSurf(2), tolerance);
    }

    // Without TCRITS, critical temperature inherits from TCRIT.
    {
        const std::vector<double> ref_tcs0{usys.to_si(M::temperature_absolute, 600),
                                           usys.to_si(M::temperature_absolute, 300),
                                           usys.to_si(M::temperature_absolute, 190)};
        const std::vector<double> ref_tcs1{usys.to_si(M::temperature_absolute, 601),
                                           usys.to_si(M::temperature_absolute, 301),
                                           usys.to_si(M::temperature_absolute, 191)};
        check_vectors_close(ref_tcs0, comp_config.criticalTemperatureSurf(0), tolerance);
        check_vectors_close(ref_tcs1, comp_config.criticalTemperatureSurf(1), tolerance);
        check_vectors_close(ref_tcs1, comp_config.criticalTemperatureSurf(2), tolerance);
    }

    // Without TBOILS, boiling temperature inherits from TBOIL.
    {
        const std::vector<double> ref_tbs0{usys.to_si(M::temperature_absolute, 350),
                                           usys.to_si(M::temperature_absolute, 450),
                                           usys.to_si(M::temperature_absolute, 550)};
        const std::vector<double> ref_tbs1{usys.to_si(M::temperature_absolute, 351),
                                           usys.to_si(M::temperature_absolute, 451),
                                           usys.to_si(M::temperature_absolute, 551)};
        check_vectors_close(ref_tbs0, comp_config.boilingTemperatureSurf(0), tolerance);
        check_vectors_close(ref_tbs1, comp_config.boilingTemperatureSurf(1), tolerance);
        check_vectors_close(ref_tbs1, comp_config.boilingTemperatureSurf(2), tolerance);
    }

    // Without VCRITS, critical volume inherits from VCRIT.
    {
        const std::vector<double> ref_vcs0{usys.to_si("GeometricVolume/Moles", 0.6),
                                           usys.to_si("GeometricVolume/Moles", 0.1),
                                           usys.to_si("GeometricVolume/Moles", 0.1)};
        const std::vector<double> ref_vcs1{usys.to_si("GeometricVolume/Moles", 0.61),
                                           usys.to_si("GeometricVolume/Moles", 0.11),
                                           usys.to_si("GeometricVolume/Moles", 0.11)};
        check_vectors_close(ref_vcs0, comp_config.criticalVolumeSurf(0), tolerance);
        check_vectors_close(ref_vcs1, comp_config.criticalVolumeSurf(1), tolerance);
        check_vectors_close(ref_vcs1, comp_config.criticalVolumeSurf(2), tolerance);
    }

    // Without ZCRITS, critical Z-factor inherits from ZCRIT.
    check_vectors_close(std::vector<double>{0.28, 0.25, 0.26},
                        comp_config.criticalZFactorSurf(0), tolerance);
    check_vectors_close(std::vector<double>{0.29, 0.26, 0.27},
                        comp_config.criticalZFactorSurf(1), tolerance);
    check_vectors_close(std::vector<double>{0.29, 0.26, 0.27},
                        comp_config.criticalZFactorSurf(2), tolerance);

    // Without SSHIFTS, volume shifts inherit from SSHIFT.
    check_vectors_close(std::vector<double>{0.1, 0.2, 0.3},
                        comp_config.volumeShiftsSurf(0), tolerance);
    check_vectors_close(std::vector<double>{0.11, 0.21, 0.31},
                        comp_config.volumeShiftsSurf(1), tolerance);
    check_vectors_close(std::vector<double>{0.11, 0.21, 0.31},
                        comp_config.volumeShiftsSurf(2), tolerance);

    // Without BICS, BIC values inherit from BIC.
    {
        constexpr std::size_t bic_size = num_comps * (num_comps - 1) / 2;
        BOOST_CHECK_EQUAL(bic_size, comp_config.binaryInteractionCoefficientSurf(0).size());
        BOOST_CHECK_EQUAL(bic_size, comp_config.binaryInteractionCoefficientSurf(1).size());
        BOOST_CHECK_EQUAL(bic_size, comp_config.binaryInteractionCoefficientSurf(2).size());
        check_vectors_close(std::vector<double>{0, 1, 2},
                            comp_config.binaryInteractionCoefficientSurf(0), tolerance);
        check_vectors_close(std::vector<double>{1, 2, 3},
                            comp_config.binaryInteractionCoefficientSurf(1), tolerance);
        // Last surface region repeats the last reservoir region.
        check_vectors_close(std::vector<double>{1, 2, 3},
                            comp_config.binaryInteractionCoefficientSurf(2), tolerance);
    }
}

BOOST_AUTO_TEST_CASE(SurfacePartialSpecificationTest) {
    // Partial surface keyword input: specified keywords use keyword defaults, not reservoir fallback.
    const std::string deck_string = R"(
RUNSPEC
TITLE
   SURFACE PARTIAL TEST

METRIC

TABDIMS
8* 2 3/

OIL
GAS
DIMENS
4 1 1
/

COMPS
3 /

GRID
DX
4*10 /
DY
4*1 /
DZ
4*1 /
TOPS
4*0 /
PERMX
4*100 /
PERMY
4*100 /
PERMZ
4*100 /
PORO
4*0.1 /

PROPS

CNAMES
DECANE
CO2
METHANE
/

EOS
PR /
SRK /

MW
142.  44.  16. /
142.1 44.1 16.1 /

ACF
0.4 0.2 0.01 /
0.5 0.3 0.03 /

PCRIT
20. 70. 40. /
21. 71. 41. /

TCRIT
600. 300. 190. /
601. 301. 191. /

TBOIL
350. 450. 550. /
351. 451. 551. /

VCRIT
0.6  0.1  0.1 /
0.61 0.11 0.11 /

ZCRIT
0.28 0.25 0.26 /
0.29 0.26 0.27 /

SSHIFT
0.1 0.2 0.3 /
0.11 0.21 0.31 /

BIC
0
1 2 /
1
2 3 /

-- Partial EOSS: unspecified records use keyword default PR, not reservoir EOS.
EOSS
ZJ /
/
/

-- Partial SSHIFTS: unspecified values use keyword default 0.0.
SSHIFTS
0.5 /
/
/

-- Partial BICS: unspecified values use keyword default 0.0.
BICS
0.7 /
/
/

END
)";

    const Deck deck = Parser{}.parseString(deck_string);
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    constexpr std::size_t num_comps = 3;
    constexpr double tolerance = 1.e-5;
    const auto& usys = deck.getActiveUnitSystem();
    using M = UnitSystem::measure;

    // Partial EOSS: unspecified records use EOSS default (PR), not reservoir EOS.
    BOOST_CHECK(CompositionalConfig::EOSType::ZJ == comp_config.eosTypeSurf(0));
    BOOST_CHECK(CompositionalConfig::EOSType::PR == comp_config.eosTypeSurf(1));
    BOOST_CHECK(CompositionalConfig::EOSType::PR == comp_config.eosTypeSurf(2));

    // Partial SSHIFTS: missing entries default to 0.0.
    {
        const auto& vss0 = comp_config.volumeShiftsSurf(0);
        BOOST_CHECK_EQUAL(num_comps, vss0.size());
        check_vectors_close(std::vector<double>{0.5, 0.0, 0.0}, vss0, tolerance);
        check_vectors_close(std::vector<double>{0.0, 0.0, 0.0},
                            comp_config.volumeShiftsSurf(1), tolerance);
        check_vectors_close(std::vector<double>{0.0, 0.0, 0.0},
                            comp_config.volumeShiftsSurf(2), tolerance);
    }

    // Partial BICS: same defaulting behavior.
    {
        constexpr std::size_t bic_size = num_comps * (num_comps - 1) / 2;
        const auto& bics0 = comp_config.binaryInteractionCoefficientSurf(0);
        BOOST_CHECK_EQUAL(bic_size, bics0.size());
        check_vectors_close(std::vector<double>{0.7, 0.0, 0.0}, bics0, tolerance);
        check_vectors_close(std::vector<double>{0.0, 0.0, 0.0},
                            comp_config.binaryInteractionCoefficientSurf(1), tolerance);
        check_vectors_close(std::vector<double>{0.0, 0.0, 0.0},
                            comp_config.binaryInteractionCoefficientSurf(2), tolerance);
    }

    // Keywords not provided at all still inherit from reservoir values.
    check_vectors_close(std::vector<double>{0.4, 0.2, 0.01},
                        comp_config.acentricFactorsSurf(0), tolerance);
    check_vectors_close(std::vector<double>{0.5, 0.3, 0.03},
                        comp_config.acentricFactorsSurf(1), tolerance);
    check_vectors_close(std::vector<double>{0.5, 0.3, 0.03},
                        comp_config.acentricFactorsSurf(2), tolerance);

    check_vectors_close(std::vector<double>{usys.to_si(M::pressure, 20),
                                            usys.to_si(M::pressure, 70),
                                            usys.to_si(M::pressure, 40)},
                        comp_config.criticalPressureSurf(0), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si(M::pressure, 21),
                                            usys.to_si(M::pressure, 71),
                                            usys.to_si(M::pressure, 41)},
                        comp_config.criticalPressureSurf(1), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si(M::pressure, 21),
                                            usys.to_si(M::pressure, 71),
                                            usys.to_si(M::pressure, 41)},
                        comp_config.criticalPressureSurf(2), tolerance);

    check_vectors_close(std::vector<double>{usys.to_si(M::temperature_absolute, 600),
                                            usys.to_si(M::temperature_absolute, 300),
                                            usys.to_si(M::temperature_absolute, 190)},
                        comp_config.criticalTemperatureSurf(0), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si(M::temperature_absolute, 601),
                                            usys.to_si(M::temperature_absolute, 301),
                                            usys.to_si(M::temperature_absolute, 191)},
                        comp_config.criticalTemperatureSurf(1), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si(M::temperature_absolute, 601),
                                            usys.to_si(M::temperature_absolute, 301),
                                            usys.to_si(M::temperature_absolute, 191)},
                        comp_config.criticalTemperatureSurf(2), tolerance);

    check_vectors_close(std::vector<double>{usys.to_si(M::temperature_absolute, 350),
                                            usys.to_si(M::temperature_absolute, 450),
                                            usys.to_si(M::temperature_absolute, 550)},
                        comp_config.boilingTemperatureSurf(0), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si(M::temperature_absolute, 351),
                                            usys.to_si(M::temperature_absolute, 451),
                                            usys.to_si(M::temperature_absolute, 551)},
                        comp_config.boilingTemperatureSurf(1), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si(M::temperature_absolute, 351),
                                            usys.to_si(M::temperature_absolute, 451),
                                            usys.to_si(M::temperature_absolute, 551)},
                        comp_config.boilingTemperatureSurf(2), tolerance);

    check_vectors_close(std::vector<double>{usys.to_si("GeometricVolume/Moles", 0.6),
                                            usys.to_si("GeometricVolume/Moles", 0.1),
                                            usys.to_si("GeometricVolume/Moles", 0.1)},
                        comp_config.criticalVolumeSurf(0), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si("GeometricVolume/Moles", 0.61),
                                            usys.to_si("GeometricVolume/Moles", 0.11),
                                            usys.to_si("GeometricVolume/Moles", 0.11)},
                        comp_config.criticalVolumeSurf(1), tolerance);
    check_vectors_close(std::vector<double>{usys.to_si("GeometricVolume/Moles", 0.61),
                                            usys.to_si("GeometricVolume/Moles", 0.11),
                                            usys.to_si("GeometricVolume/Moles", 0.11)},
                        comp_config.criticalVolumeSurf(2), tolerance);

    check_vectors_close(std::vector<double>{0.28, 0.25, 0.26},
                        comp_config.criticalZFactorSurf(0), tolerance);
    check_vectors_close(std::vector<double>{0.29, 0.26, 0.27},
                        comp_config.criticalZFactorSurf(1), tolerance);
    check_vectors_close(std::vector<double>{0.29, 0.26, 0.27},
                        comp_config.criticalZFactorSurf(2), tolerance);

    check_vectors_close(comp_config.molecularWeights(0),
                        comp_config.molecularWeightsSurf(0), tolerance);
    check_vectors_close(comp_config.molecularWeights(1),
                        comp_config.molecularWeightsSurf(1), tolerance);
    check_vectors_close(comp_config.molecularWeights(1),
                        comp_config.molecularWeightsSurf(2), tolerance);
}

BOOST_AUTO_TEST_CASE(SurfaceKeywordRequiresReservoirKeywordTest) {
    const std::string deck_string = R"(
RUNSPEC
TITLE
   SURFACE REQUIRES RESERVOIR TEST

METRIC

TABDIMS
8* 2 3/

OIL
GAS
DIMENS
4 1 1
/

COMPS
3 /

GRID
DX
4*10 /
DY
4*1 /
DZ
4*1 /
TOPS
4*0 /
PERMX
4*100 /
PERMY
4*100 /
PERMZ
4*100 /
PORO
4*0.1 /

PROPS

CNAMES
DECANE
CO2
METHANE
/

EOS
PR /
SRK /

MWS
143. 45. 17. /
143.1 45.1 17.1 /
143.2 45.2 17.2 /

END
)";

    const Deck deck = Parser{}.parseString(deck_string);
    const Runspec runspec{deck};

    const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
    BOOST_CHECK_THROW(construct(), OpmInputError);
}

// A minimal compositional deck.  The EQLDIMS and FACTLI bodies are supplied by
// the caller so that the region count and the multipliers can be varied.
Deck createFactliDeck(const std::string& eqldims, const std::string& factli)
{
    return Parser{}.parseString(R"(
RUNSPEC

METRIC

DIMENS
 4 1 1 /

OIL
GAS

COMPS
2 /

)" + eqldims + R"(
PROPS

CNAMES
 'C1' 'C10' /

)" + factli + R"(
END
)");
}

// A minimal compositional deck with three components.  The unit system and the PROPS keywords
// (the PARACHOR example of the manual, the specific heats) are supplied by the caller.
Deck createPropsKeywordDeck(const std::string& unit_system, const std::string& props_keywords,
                            const std::string& runspec_keywords = "")
{
    return Parser{}.parseString(R"(
RUNSPEC

)" + unit_system + R"(

DIMENS
 4 1 1 /

TABDIMS
/

OIL
GAS

COMPS
3 /

)" + runspec_keywords + R"(
PROPS

CNAMES
 'C1' 'C3' 'C10' /

)" + props_keywords + R"(
END
)");
}

BOOST_AUTO_TEST_CASE(ParachorTest)
{
    constexpr double tolerance = 1.e-10;
    const std::string example = "PARACHOR\n 74.92 192.74 390.4 /\n";

    // Parachors are quoted in (dynes/cm)^(1/4) cc/gm-M in every unit system,
    // so the same numbers must come back unconverted.
    for (const auto* units : {"METRIC", "FIELD", "LAB", "PVT-M"}) {
        BOOST_TEST_CONTEXT(units)
        {
            const Deck deck = createPropsKeywordDeck(units, example);
            const Runspec runspec{deck};
            const CompositionalConfig comp_config{deck, runspec};

            check_vectors_close(comp_config.parachors(0),
                                {74.92, 192.74, 390.4}, tolerance);
        }
    }

    // The keyword must carry one value per component.
    {
        const Deck deck = createPropsKeywordDeck("METRIC", "PARACHOR\n 74.92 192.74 /\n");
        const Runspec runspec{deck};

        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    }

    // Absent keyword: no parachors, and nothing defaulted in.
    {
        const Deck deck = createPropsKeywordDeck("METRIC", "");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        BOOST_CHECK(comp_config.parachors(0).empty());
    }
}

BOOST_AUTO_TEST_CASE(SpecificHeatTest)
{
    constexpr double tolerance = 1.e-10;
    // the raw values in the unit system of the deck: per unit mass, kJ/kg/K and kJ/kg/K/K in METRIC
    const std::vector<double> specha = {2.2, 1.9, 2.1};
    const std::vector<double> spechb = {0.0020, 0.0010, 0.0015};
    const std::vector<double> spechg = {1.9, 3.1, 1.6};
    const std::vector<double> spechh = {0.0010, 0.0030, 0.0020};
    const std::vector<double> heatvap = {510.0, 350.0, 360.0};
    const std::vector<double> heatvape = {0.38, 0.40, 0.35};
    const std::vector<double> heatvaps = {520.0, 360.0, 370.0};
    const std::string example =
        "SPECHA\n 2.2 1.9 2.1 /\n"
        "SPECHB\n 0.0020 0.0010 0.0015 /\n"
        "SPECHG\n 1.9 3.1 1.6 /\n"
        "SPECHH\n 0.0010 0.0030 0.0020 /\n"
        "HEATVAP\n 510.0 350.0 360.0 /\n"
        "HEATVAPE\n 0.38 0.40 0.35 /\n"
        "HEATVAPS\n 520.0 360.0 370.0 /\n";

    // one value per component, converted to SI: J/(kg K), J/(kg K^2) and J/kg
    for (const auto* units : {"METRIC", "FIELD", "LAB", "PVT-M"}) {
        BOOST_TEST_CONTEXT(units)
        {
            const Deck deck = createPropsKeywordDeck(units, example);
            const Runspec runspec{deck};
            const CompositionalConfig comp_config{deck, runspec};
            const auto& us = deck.getActiveUnitSystem();

            const auto converted = [&us](const std::vector<double>& raw,
                                         const std::string& dimension) {
                std::vector<double> si;
                for (const double v : raw) {
                    si.push_back(us.getDimension(dimension).convertRawToSi(v));
                }
                return si;
            };
            const std::string first = "Energy/Mass*AbsoluteTemperature";
            const std::string second = "Energy/Mass*AbsoluteTemperature*AbsoluteTemperature";
            const std::string perMass = "Energy/Mass";
            check_vectors_close(comp_config.specificHeatOilA(0),
                                converted(specha, first), tolerance);
            check_vectors_close(comp_config.specificHeatOilB(0),
                                converted(spechb, second), tolerance);
            check_vectors_close(comp_config.specificHeatGasA(0),
                                converted(spechg, first), tolerance);
            check_vectors_close(comp_config.specificHeatGasB(0),
                                converted(spechh, second), tolerance);
            check_vectors_close(comp_config.heatOfVaporization(0),
                                converted(heatvap, perMass), tolerance);
            // the exponent has no dimension: the values are those of the deck
            check_vectors_close(comp_config.heatOfVaporizationExponent(0), heatvape, tolerance);
            check_vectors_close(comp_config.heatOfVaporizationStandard(0),
                                converted(heatvaps, perMass), tolerance);
        }
    }

    // kJ/kg/K is 1000 J/(kg K), and Btu/lb/R is 4184 J/(kg K) in the unit system of OPM (and
    // 4184 * 1.8 J/(kg K^2) per R). The tolerance of the FIELD checks (percent) is looser than the
    // others because the Btu and the lb are defined by constants that are not exact in OPM.
    {
        const Deck deck = createPropsKeywordDeck("METRIC", example);
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};
        BOOST_CHECK_CLOSE(comp_config.specificHeatGasA(0)[0], 1900.0, 1e-8);
        BOOST_CHECK_CLOSE(comp_config.specificHeatGasB(0)[1], 3.0, 1e-8);
        BOOST_CHECK_CLOSE(comp_config.heatOfVaporization(0)[0], 510.0e3, 1e-8);
    }
    {
        const Deck deck = createPropsKeywordDeck("FIELD", example);
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};
        BOOST_CHECK_CLOSE(comp_config.specificHeatGasA(0)[0], 1.9 * 4184.0, 1e-3);
        BOOST_CHECK_CLOSE(comp_config.specificHeatGasB(0)[0], 0.0010 * 4184.0 * 1.8, 1e-3);
    }

    // a defaulted value (1*) is 0, and 0.38 for the exponent of the heat of vaporization
    {
        const Deck deck = createPropsKeywordDeck("METRIC",
                                                 "SPECHA\n 2.2 1.9 1* /\n"
                                                 "HEATVAP\n 510.0 1* 360.0 /\n"
                                                 "HEATVAPE\n 0.5 0.4 1* /\n"
                                                 "HEATVAPS\n 1* 360.0 370.0 /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};
        check_vectors_close(comp_config.specificHeatOilA(0), {2200.0, 1900.0, 0.0}, tolerance);
        check_vectors_close(comp_config.heatOfVaporization(0), {510.0e3, 0.0, 360.0e3}, tolerance);
        check_vectors_close(comp_config.heatOfVaporizationExponent(0), {0.5, 0.4, 0.38}, tolerance);
        check_vectors_close(comp_config.heatOfVaporizationStandard(0),
                            {0.0, 360.0e3, 370.0e3}, tolerance);
    }

    // the exponent has a default for each value: a short record and an empty record (the parser
    // needs a record for each EOS region) are accepted, and the gaps are 0.38 (the other
    // keywords need all the values)
    {
        const Deck deck = Parser{}.parseString(R"(
RUNSPEC
METRIC
DIMENS
 4 1 1 /
TABDIMS
 8* 2 /
OIL
GAS
COMPS
3 /
PROPS
CNAMES
 'C1' 'C3' 'C10' /
HEATVAPE
 0.5 0.4 /
/
END
)");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};
        check_vectors_close(comp_config.heatOfVaporizationExponent(0), {0.5, 0.4, 0.38}, tolerance);
        check_vectors_close(comp_config.heatOfVaporizationExponent(1),
                            {0.38, 0.38, 0.38}, tolerance);
    }

    // one value for each component is needed (the exponent has a default for the missing ones)
    for (const std::string keyword :
         {"SPECHA", "SPECHB", "SPECHG", "SPECHH", "HEATVAP", "HEATVAPS"}) {
        const Deck deck = createPropsKeywordDeck("METRIC", keyword + "\n 40.0 80.0 /\n");
        const Runspec runspec{deck};

        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    }

    // absent keywords: nothing defaulted in, but the exponent of the heat of vaporization
    {
        const Deck deck = createPropsKeywordDeck("METRIC", "");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        BOOST_CHECK(comp_config.specificHeatOilA(0).empty());
        BOOST_CHECK(comp_config.specificHeatOilB(0).empty());
        BOOST_CHECK(comp_config.specificHeatGasA(0).empty());
        BOOST_CHECK(comp_config.specificHeatGasB(0).empty());
        BOOST_CHECK(comp_config.heatOfVaporization(0).empty());
        BOOST_CHECK(comp_config.heatOfVaporizationStandard(0).empty());
        // the exponent has the default of the keyword
        check_vectors_close(comp_config.heatOfVaporizationExponent(0), {0.38, 0.38, 0.38},
                            tolerance);
    }
}

// The specific-heat keywords that are inconsistent or not used are reported, not refused
BOOST_AUTO_TEST_CASE(SpecificHeatWarningsTest)
{
    const auto reported = [](const std::string& props, const std::string& runspec_keywords) {
        const Deck deck = createPropsKeywordDeck("METRIC", props, runspec_keywords);
        const Runspec runspec{deck};
        const WarningCapture warnings;
        const CompositionalConfig comp_config{deck, runspec};
        return warnings.str();
    };
    const auto mentions = [](const std::string& text, const std::string& what) {
        return text.find(what) != std::string::npos;
    };
    const std::string a = "SPECHA\n 2.2 1.9 2.1 /\n";
    const std::string g = "SPECHG\n 1.9 3.1 1.6 /\n";
    const std::string v = "HEATVAP\n 510.0 350.0 360.0 /\n";
    const std::string s = "HEATVAPS\n 520.0 360.0 370.0 /\n";

    // without THERMAL or ENTHALPY the keywords are ignored, and the run says so
    {
        const auto text = reported(a + g, "");
        BOOST_CHECK(mentions(text, "will be ignored"));
        BOOST_CHECK(mentions(text, "SPECHA"));
        BOOST_CHECK(mentions(text, "SPECHG"));
        BOOST_CHECK(!mentions(text, "SPECHB"));
    }
    // TEMP does not make the run read them either
    BOOST_CHECK(mentions(reported(a + g, "TEMP\n"), "will be ignored"));
    // consistent decks of the runs with an energy equation: no warning
    for (const auto* energy : {"THERMAL\n", "ENTHALPY\n"}) {
        BOOST_TEST_CONTEXT(energy)
        {
            BOOST_CHECK(reported(a + g, energy).empty());
            BOOST_CHECK(reported(a + v, energy).empty());
            BOOST_CHECK(reported(g + v, energy).empty());
            BOOST_CHECK(reported(a + g + s, energy).empty());
            // SPECHG alone is the ideal-gas heat capacity of the pressure-enthalpy formulation
            BOOST_CHECK(reported(g, energy).empty());
            BOOST_CHECK(reported("", energy).empty());
        }
    }
    // inconsistent decks of THERMAL runs
    BOOST_CHECK(mentions(reported(a + g + v, "THERMAL\n"), "only two of them"));
    BOOST_CHECK(mentions(reported(v, "THERMAL\n"), "without SPECHA or SPECHG"));
    BOOST_CHECK(mentions(reported("SPECHB\n 0.1 0.1 0.1 /\n", "THERMAL\n"), "slope needs"));
    BOOST_CHECK(mentions(reported("SPECHH\n 0.1 0.1 0.1 /\n", "THERMAL\n"), "slope needs"));
    BOOST_CHECK(reported(a + "SPECHB\n 0.1 0.1 0.1 /\n", "THERMAL\n").empty());
    BOOST_CHECK(reported(g + "SPECHH\n 0.1 0.1 0.1 /\n", "THERMAL\n").empty());
    BOOST_CHECK(mentions(reported(a + v + s, "THERMAL\n"), "together with HEATVAP"));
    BOOST_CHECK(mentions(reported(g + s, "THERMAL\n"), "without both SPECHA and SPECHG"));
    // the pressure-enthalpy run leaves these to the simulator, which knows which it uses
    BOOST_CHECK(reported(a + g + v, "ENTHALPY\n").empty());
    BOOST_CHECK(reported(v, "ENTHALPY\n").empty());
    BOOST_CHECK(reported(g + s, "ENTHALPY\n").empty());
}

BOOST_AUTO_TEST_CASE(FactliTest)
{
    constexpr double tolerance = 1.e-10;

    // Without FACTLI, and without EQLDIMS, the single equilibration region
    // keeps the neutral multiplier.
    {
        const Deck deck = createFactliDeck("", "");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.liCorrelationFactors(), {1.0}, tolerance);
    }

    // The repeat count form used by decks that only spell out the default.
    {
        const Deck deck = createFactliDeck("", "FACTLI\n 1*1.0 /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.liCorrelationFactors(), {1.0}, tolerance);
        BOOST_CHECK_CLOSE(comp_config.liCorrelationFactor(0), 1.0, tolerance);
    }

    // One value per equilibration region.
    {
        const Deck deck = createFactliDeck("EQLDIMS\n 3 /\n",
                                           "FACTLI\n 0.98 0.87 1.3 /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.liCorrelationFactors(),
                            {0.98, 0.87, 1.3}, tolerance);
        BOOST_CHECK_CLOSE(comp_config.liCorrelationFactor(2), 1.3, tolerance);
    }

    // Trailing regions the keyword does not reach, and defaulted items, both
    // fall back to one.
    {
        const Deck deck = createFactliDeck("EQLDIMS\n 3 /\n",
                                           "FACTLI\n 1* 0.87 /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.liCorrelationFactors(),
                            {1.0, 0.87, 1.0}, tolerance);
    }

    // More values than there are equilibration regions is an input error.
    {
        const Deck deck = createFactliDeck("EQLDIMS\n 2 /\n",
                                           "FACTLI\n 0.98 0.87 1.3 /\n");
        const Runspec runspec{deck};

        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    }

    // A repeated FACTLI specification is an input error.
    {
        const Deck deck = createFactliDeck("", "FACTLI\n 0.9 /\nFACTLI\n 0.8 /\n");
        const Runspec runspec{deck};

        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    }
}


Deck createGasWatDeck(const std::string& runspec_extra,
                      const std::string& cnames,
                      const std::string& props_extra)
{
    return Parser{}.parseString(R"(
RUNSPEC

METRIC

DIMENS
 4 1 1 /

GASWAT

COMPS
3 /

TABDIMS
8* 2 /

)" + runspec_extra + R"(
PROPS

CNAMES
)" + cnames + R"(

EOS
PR /
PR /

)" + props_extra + R"(
END
)");
}

std::optional<double> getAqueous(const CompositionalConfig::GasWatProps& props,
                                 const std::size_t coefficient,
                                 const std::size_t pair)
{
    return props.aqueous_interaction[coefficient][pair];
}

BOOST_AUTO_TEST_CASE(GasWatDefaults)
{
    const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'H2O' /", "");
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    BOOST_CHECK(runspec.gasWat());
    BOOST_CHECK(runspec.compositional());
    BOOST_CHECK(runspec.phases().active(Phase::GAS));
    BOOST_CHECK(runspec.phases().active(Phase::WATER));
    BOOST_CHECK(!runspec.phases().active(Phase::OIL));

    // Peng-Robinson becomes its Soreide-Whitson variant in every region.
    using EOSType = CompositionalConfig::EOSType;
    BOOST_CHECK(!comp_config.cpaProps());
    BOOST_CHECK(comp_config.eosType(0) == EOSType::PRSW);
    BOOST_CHECK(comp_config.eosType(1) == EOSType::PRSW);
    BOOST_CHECK(comp_config.eosTypeSurf(0) == EOSType::PRSW);
    BOOST_CHECK_EQUAL(CompositionalConfig::eosTypeToString(EOSType::PRSW), "PRSW");
    BOOST_CHECK_CLOSE(comp_config.omegaA(0)[2], 0.457235529, 1.e-10);

    const auto& props = comp_config.gasWatProps();

    BOOST_CHECK_EQUAL(props.water_component, 2);
    BOOST_CHECK_EQUAL(props.carbon_dioxide_component, 1);
    BOOST_CHECK_EQUAL(props.nitrogen_component, -1);
    BOOST_CHECK_EQUAL(props.hydrogen_sulfide_component, -1);

    // A1 and A3 have fixed defaults; everything else is left to the defaults
    // of the fluid system.
    BOOST_CHECK_EQUAL(props.salinity, 0.0);
    BOOST_REQUIRE(props.alpha_coefficients[0].has_value());
    BOOST_CHECK_EQUAL(*props.alpha_coefficients[0], 0.4530);
    BOOST_CHECK(!props.alpha_coefficients[1].has_value());
    BOOST_REQUIRE(props.alpha_coefficients[2].has_value());
    BOOST_CHECK_EQUAL(*props.alpha_coefficients[2], 0.0034);
    for (const auto& coefficients : props.aqueous_interaction) {
        BOOST_CHECK(coefficients.empty());
    }
}

BOOST_AUTO_TEST_CASE(GasWatKeywords)
{
    constexpr double tolerance = 1.e-10;

    const Deck deck = createGasWatDeck("OIL\nWATER\nGAS\n",
                                       "'N2' 'H2O' 'H2S' /",
                                       R"(
SALINITY
 1.5 /

AQCOEF
 1* 0.98 /

BICAQ1
 0.1
 1* 0.2 /

BICAQ3
 1* 1* 0.3 /
)");
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    // GASWAT ignores the phase keywords.
    BOOST_CHECK(runspec.gasWat());
    BOOST_CHECK(!runspec.phases().active(Phase::OIL));

    const auto& props = comp_config.gasWatProps();
    BOOST_CHECK_EQUAL(props.water_component, 1);
    BOOST_CHECK_EQUAL(props.nitrogen_component, 0);
    BOOST_CHECK_EQUAL(props.hydrogen_sulfide_component, 2);
    BOOST_CHECK_EQUAL(props.carbon_dioxide_component, -1);

    BOOST_CHECK_CLOSE(props.salinity, 1.5, tolerance);

    // A defaulted A1 or A3 takes the value of the keyword definition, while
    // A2, whose default depends on the salinity, is left empty.
    BOOST_REQUIRE(props.alpha_coefficients[0].has_value());
    BOOST_CHECK_CLOSE(*props.alpha_coefficients[0], 0.4530, tolerance);
    BOOST_REQUIRE(props.alpha_coefficients[1].has_value());
    BOOST_CHECK_CLOSE(*props.alpha_coefficients[1], 0.98, tolerance);
    BOOST_REQUIRE(props.alpha_coefficients[2].has_value());
    BOOST_CHECK_CLOSE(*props.alpha_coefficients[2], 0.0034, tolerance);

    // Lower triangle in the layout of BIC: (2,1), (3,1), (3,2).  Defaulted
    // entries, and those the keyword does not reach, stay empty.
    BOOST_REQUIRE_EQUAL(props.aqueous_interaction[0].size(), 3U);
    BOOST_CHECK_CLOSE(*getAqueous(props, 0, 0), 0.1, tolerance);
    BOOST_CHECK(!getAqueous(props, 0, 1).has_value());
    BOOST_CHECK_CLOSE(*getAqueous(props, 0, 2), 0.2, tolerance);
    BOOST_CHECK(props.aqueous_interaction[1].empty());
    BOOST_REQUIRE_EQUAL(props.aqueous_interaction[2].size(), 3U);
    BOOST_CHECK(!getAqueous(props, 2, 0).has_value());
    BOOST_CHECK(!getAqueous(props, 2, 1).has_value());
    BOOST_CHECK_CLOSE(*getAqueous(props, 2, 2), 0.3, tolerance);
}

BOOST_AUTO_TEST_CASE(GasWatSaltMoleFraction)
{
    // SALTMF gives the mole fraction x of NaCl in the brine, which is the
    // molality x / ((1 - x) M_H2O).
    const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'H2O' /", "SALTMF\n 0.02 /\n");
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    BOOST_CHECK_CLOSE(comp_config.gasWatProps().salinity,
                      0.02 / (0.98 * 18.01518e-3), 1.e-10);
}

BOOST_AUTO_TEST_CASE(GasWatInputErrors)
{
    // H2O must be a component.
    {
        const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'N2' /", "");
        const Runspec runspec{deck};
        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    }

    // At most one coefficient per component pair.
    {
        const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'H2O' /", "BICAQ2\n 1 2 3 4 /\n");
        const Runspec runspec{deck};
        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    }

    // The salt mole fraction must be less than one.
    {
        const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'H2O' /", "SALTMF\n 1 /\n");
        const Runspec runspec{deck};
        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    }

    // The Ezrokhi aqueous-phase properties are not supported.
    for (const auto* keyword : {"DENAQA\n 9*0 /\n/\n", "VISCAQA\n 9*0 /\n/\n"}) {
        BOOST_TEST_CONTEXT(keyword)
        {
            const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'H2O' /", keyword);
            const Runspec runspec{deck};
            const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
            BOOST_CHECK_THROW(construct(), OpmInputError);
        }
    }
}

BOOST_AUTO_TEST_CASE(GasWatRejectsCpa)
{
    const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'H2O' /", "CPA\n EXACT /\n");
    const Runspec runspec{deck};
    const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
    BOOST_CHECK_EXCEPTION(construct(), OpmInputError, [](const OpmInputError& error) {
        const std::string message = error.what();
        return message.find("CPA") != std::string::npos
            && message.find("GASWAT") != std::string::npos;
    });
}

BOOST_AUTO_TEST_CASE(GasWatOverridesEquationOfState)
{
    // Any equation of state is replaced by the Soreide-Whitson variant of
    // Peng-Robinson, with one warning that names the regions whose equation of
    // state is not Peng-Robinson.
    const std::vector<std::pair<std::string, std::string>> cases {
        {"", ""},
        {"EOSS\nSRK /\n", "equation of state of surface EOS region(s) 1 (SRK)."},
        {"PRCORR\n", "equation of state of reservoir EOS region(s) 1 (PRCORR), 2 (PRCORR) "
                      "and surface EOS region(s) 1 (PRCORR)"},
    };
    for (const auto& [props_extra, warning] : cases) {
        BOOST_TEST_CONTEXT(props_extra)
        {
            const Deck deck = createGasWatDeck("", "'C1' 'CO2' 'H2O' /", props_extra);
            const Runspec runspec{deck};

            std::ostringstream warnings;
            OpmLog::addBackend("STREAM",
                               std::make_shared<StreamLog>(warnings, Log::MessageType::Warning));
            const CompositionalConfig comp_config{deck, runspec};
            OpmLog::removeBackend("STREAM");

            using EOSType = CompositionalConfig::EOSType;
            BOOST_CHECK(comp_config.eosType(0) == EOSType::PRSW);
            BOOST_CHECK(comp_config.eosType(1) == EOSType::PRSW);
            BOOST_CHECK(comp_config.eosTypeSurf(0) == EOSType::PRSW);
            if (warning.empty()) {
                BOOST_CHECK(warnings.str().find("Soreide-Whitson") == std::string::npos);
            } else {
                const auto reported = warnings.str();
                BOOST_CHECK_MESSAGE(reported.find(warning) != std::string::npos, reported);
                BOOST_CHECK_EQUAL(reported.find("Soreide-Whitson"),
                                  reported.rfind("Soreide-Whitson"));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(GasWatInStorageRunIsBlackOil)
{
    // CO2STORE with GASWAT is the black-oil gas-water storage model.
    const Deck deck = createGasWatDeck("CO2STORE\n", "'CO2' 'H2O' 'NACL' /", "");
    const Runspec runspec{deck};
    const CompositionalConfig comp_config{deck, runspec};

    BOOST_CHECK(!runspec.gasWat());
    BOOST_CHECK_THROW(comp_config.gasWatProps(), std::logic_error);
    BOOST_CHECK(runspec.phases().active(Phase::GAS));
    BOOST_CHECK(runspec.phases().active(Phase::WATER));
}

BOOST_AUTO_TEST_CASE(GasWatKeywordsWithoutGasWat)
{
    // A compositional run without GASWAT reports the aqueous keywords as
    // ignored.
    const Deck deck = createFactliDeck("", "AQCOEF\n 0.45 /\nSALINITY\n 1 /\n");
    const Runspec runspec{deck};

    std::ostringstream warnings;
    OpmLog::addBackend("STREAM",
                       std::make_shared<StreamLog>(warnings, Log::MessageType::Warning));
    const CompositionalConfig comp_config{deck, runspec};
    OpmLog::removeBackend("STREAM");

    BOOST_CHECK(!runspec.gasWat());
    BOOST_CHECK_THROW(comp_config.gasWatProps(), std::logic_error);

    const auto reported = warnings.str();
    BOOST_CHECK(reported.find("AQCOEF") != std::string::npos);
    BOOST_CHECK(reported.find("SALINITY") != std::string::npos);
}

// No TABDIMS: DIFFCOIL and DIFFCGAS have a single record in compositional
// runs.
Deck createDiffusionDeck(const std::string& runspec_extra, const std::string& props)
{
    return Parser{}.parseString(R"(
RUNSPEC

DIMENS
 4 1 1 /

OIL
GAS

COMPS
3 /

)" + runspec_extra + R"(

PROPS

CNAMES
 'C1' 'C3' 'C10' /

)" + props + R"(
END
)");
}

// Warnings the construction of a compositional configuration reports.
std::string diffusionWarnings(const Deck& deck)
{
    const Runspec runspec{deck};

    std::ostringstream warnings;
    OpmLog::addBackend("STREAM",
                       std::make_shared<StreamLog>(warnings, Log::MessageType::Warning));
    const CompositionalConfig comp_config{deck, runspec};
    OpmLog::removeBackend("STREAM");

    return warnings.str();
}

BOOST_AUTO_TEST_CASE(DiffusionCoefficientsTest)
{
    constexpr double tolerance = 1.e-10;
    constexpr double day = 86400.0;
    const std::string diffuse = "DIFFUSE\n";

    // One value per component in each phase, in m^2/day; defaulted values
    // are zero.
    {
        const Deck deck = createDiffusionDeck("METRIC\n" + diffuse,
                                              "DIFFCOIL\n 0.1 0.2 0.3 /\n"
                                              "DIFFCGAS\n 1.0 2* /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.diffusionCoefficientsOil(),
                            {0.1 / day, 0.2 / day, 0.3 / day}, tolerance);
        BOOST_CHECK_EQUAL(comp_config.diffusionCoefficientsGas().size(), std::size_t{3});
        BOOST_CHECK_CLOSE(comp_config.diffusionCoefficientsGas()[0], 1.0 / day, tolerance);
        BOOST_CHECK_EQUAL(comp_config.diffusionCoefficientsGas()[1], 0.0);
        BOOST_CHECK_EQUAL(comp_config.diffusionCoefficientsGas()[2], 0.0);
    }

    // Field units: ft^2/day.
    {
        const Deck deck = createDiffusionDeck("FIELD\n" + diffuse,
                                              "DIFFCGAS\n 1.0 1.0 1.0 /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        const double ft2_per_day = 0.3048 * 0.3048 / day;
        check_vectors_close(comp_config.diffusionCoefficientsGas(),
                            {ft2_per_day, ft2_per_day, ft2_per_day}, tolerance);
    }

    // A short record, as a written deck has for trailing defaults: the
    // missing values are zero.
    {
        const Deck deck = createDiffusionDeck("METRIC\n" + diffuse,
                                              "DIFFCGAS\n 1.0 /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.diffusionCoefficientsGas(),
                            {1.0 / day, 0.0, 0.0}, tolerance);
    }

    // Absent keywords: zero coefficients, one per component.
    {
        const Deck deck = createDiffusionDeck(diffuse, "");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.diffusionCoefficientsOil(), {0.0, 0.0, 0.0}, tolerance);
        check_vectors_close(comp_config.diffusionCoefficientsGas(), {0.0, 0.0, 0.0}, tolerance);
    }

    // Input errors: too many values, negative or non-finite value, repeated
    // keyword.
    for (const auto* props : {"DIFFCOIL\n 0.1 0.2 0.3 0.4 /\n",
                              "DIFFCGAS\n 0.1 -0.2 0.3 /\n",
                              "DIFFCGAS\n 0.1 nan 0.3 /\n",
                              "DIFFCOIL\n 0.1 0.2 inf /\n",
                              "DIFFCGAS\n 0.1 0.2 0.3 /\nDIFFCGAS\n 0.1 0.2 0.3 /\n"})
    {
        BOOST_TEST_CONTEXT(props)
        {
            const Deck deck = createDiffusionDeck(diffuse, props);
            const Runspec runspec{deck};

            const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
            BOOST_CHECK_THROW(construct(), OpmInputError);
        }
    }

    // Without DIFFUSE the coefficients are ignored, not read.
    {
        const Deck deck = createDiffusionDeck("", "DIFFCOIL\n 0.1 0.2 /\n");
        const Runspec runspec{deck};
        const CompositionalConfig comp_config{deck, runspec};

        check_vectors_close(comp_config.diffusionCoefficientsOil(), {0.0, 0.0, 0.0}, tolerance);
    }

    // DIFFUSE without coefficients, and coefficients without DIFFUSE, are
    // reported.
    BOOST_CHECK(diffusionWarnings(createDiffusionDeck(diffuse, ""))
                .find("without DIFFCOIL or DIFFCGAS") != std::string::npos);
    BOOST_CHECK(diffusionWarnings(createDiffusionDeck("", "DIFFCGAS\n 0.1 0.2 0.3 /\n"))
                .find("DIFFUSE is not specified") != std::string::npos);
    BOOST_CHECK(diffusionWarnings(createDiffusionDeck(diffuse, "DIFFCGAS\n 0.1 0.2 0.3 /\n"))
                .empty());
}

Deck createCpaDeck(const std::string& unit_system, const std::string& eos, const std::string& cpa,
                   const std::string& names = "'H2O' 'CO2' 'CH4'")
{
    return Parser{}.parseString(R"(
RUNSPEC

)" + unit_system + R"(

DIMENS
 4 1 1 /

TABDIMS
/

OIL
GAS

COMPS
3 /

PROPS

CNAMES
 )" + names + R"( /

EOS
)" + eos + R"( /

)" + cpa + R"(
END
)");
}

// Water and CO2 parameters of the ePR-CPA equation of state, W. Xiong et al.,
// Int. J. Hydrogen Energy 179 (2025) 151656, Tables 2 and 6.
const std::string cpaMetric = R"(
CPA
 EXPLICIT /

CPACOMP
 'H2O' 2 2 1* 2007.0 0.0670 1.45 0.0145 0.5990 /
 'CO2' 1* 1 /
/

CPACROSS
 'CO2' 'H2O' SOLVATION -0.4683 0.592 /
/

CPABIC
 'CO2' 'H2O' -0.7765267 1.2879732 -0.4054684 /
 'CH4' 'H2O' -1.7968327 1.785988 -0.374871 /
/
)";

void checkCpaProps(const CompositionalConfig& config)
{
    using CPAProps = CompositionalConfig::CPAProps;
    constexpr double tolerance = 1.e-10;

    BOOST_CHECK_THROW(config.gasWatProps(), std::logic_error);
    BOOST_REQUIRE(config.cpaProps().has_value());
    const auto& cpa = *config.cpaProps();
    BOOST_CHECK(cpa.site_fractions == CPAProps::SiteFractions::Explicit);

    BOOST_REQUIRE_EQUAL(cpa.components.size(), 2U);
    const auto& water = cpa.components[0];
    BOOST_CHECK_EQUAL(water.index, 0U);
    BOOST_CHECK_EQUAL(water.positive_sites, 2);
    BOOST_CHECK_EQUAL(water.negative_sites, 2);
    BOOST_CHECK_EQUAL(water.bipolar_sites, 0);
    BOOST_CHECK_CLOSE(water.energy, 2007.0, tolerance);
    BOOST_CHECK_CLOSE(water.volume, 0.0670, tolerance);
    BOOST_REQUIRE(water.a0 && water.b && water.c1);
    BOOST_CHECK_CLOSE(*water.a0, 0.145, tolerance);
    BOOST_CHECK_CLOSE(*water.b, 1.45e-5, tolerance);
    BOOST_CHECK_CLOSE(*water.c1, 0.5990, tolerance);

    const auto& co2 = cpa.components[1];
    BOOST_CHECK_EQUAL(co2.index, 1U);
    BOOST_CHECK_EQUAL(co2.positive_sites, 0);
    BOOST_CHECK_EQUAL(co2.negative_sites, 1);
    BOOST_CHECK_EQUAL(co2.energy, 0.0);
    BOOST_CHECK(!co2.a0 && !co2.b && !co2.c1);

    BOOST_REQUIRE_EQUAL(cpa.cross.size(), 1U);
    BOOST_CHECK(cpa.cross[0].rule == CPAProps::CrossRule::Solvation);
    BOOST_CHECK_EQUAL(cpa.cross[0].pair.first, 1U);
    BOOST_CHECK_EQUAL(cpa.cross[0].pair.second, 0U);
    check_vectors_close(cpa.cross[0].pair.coefficients, {-0.4683, 0.592}, tolerance);

    BOOST_REQUIRE_EQUAL(cpa.interaction_coefficients.size(), 2U);
    BOOST_CHECK_EQUAL(cpa.interaction_coefficients[1].first, 2U);
    BOOST_CHECK_EQUAL(cpa.interaction_coefficients[1].second, 0U);
    check_vectors_close(cpa.interaction_coefficients[1].coefficients,
                        {-1.7968327, 1.785988, -0.374871}, tolerance);
}

BOOST_AUTO_TEST_CASE(CpaTest)
{
    {
        const Deck deck = createCpaDeck("METRIC", "PR", cpaMetric);
        const Runspec runspec{deck};
        checkCpaProps(CompositionalConfig{deck, runspec});
    }

    // ENERGY in degrees Rankine, A0 in psia ft^6 / lb-M^2, B in ft^3 / lb-M.
    {
        auto cpa = cpaMetric;
        const std::string metric = "2007.0 0.0670 1.45 0.0145";
        cpa.replace(cpa.find(metric), metric.size(),
                    "3612.6 0.0670 5396.2333847466925 0.232267718922422");
        const Deck deck = createCpaDeck("FIELD", "PR", cpa);
        const Runspec runspec{deck};
        checkCpaProps(CompositionalConfig{deck, runspec});
    }

    {
        const Deck deck = createCpaDeck("METRIC", "PR", "");
        const Runspec runspec{deck};
        BOOST_CHECK(!CompositionalConfig(deck, runspec).cpaProps().has_value());
    }

    {
        const Deck deck = createCpaDeck("METRIC", "SRK", "CPA\n/\n");
        const Runspec runspec{deck};
        const CompositionalConfig config{deck, runspec};
        BOOST_REQUIRE(config.cpaProps().has_value());
        BOOST_CHECK(config.cpaProps()->site_fractions
                    == CompositionalConfig::CPAProps::SiteFractions::Exact);
        BOOST_CHECK(config.cpaProps()->components.empty());
    }

    const auto rejected = [](const std::string& eos, const std::string& cpa) {
        const Deck deck = createCpaDeck("METRIC", eos, cpa);
        const Runspec runspec{deck};
        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    };

    // An equation of state without the Soave alpha function.
    rejected("RK", "CPA\n/\n");
    rejected("PR", "CPA\n EXPLICITLY /\n");
    // The association keywords need CPA.
    rejected("PR", "CPACOMP\n 'H2O' 2 2 1* 2007.0 0.0670 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'WATER' 2 2 1* 2007.0 0.0670 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1* 2007.0 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1 2007.0 0.0670 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 /\n 'H2O' 2 2 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1* 2007.0 0.0670 /\n 'CO2' 1* 1 /\n/\n"
                   "CPACROSS\n 'CO2' 'H2O' SOLVATION /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1* 2007.0 0.0670 /\n 'CO2' 1* 1 /\n/\n"
                   "CPACROSS\n 'CO2' 'H2O' MIXED 0.1 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1* 2007.0 0.0670 /\n 'CO2' 2 2 1* 900.0 0.05 /\n/\n"
                   "CPACROSS\n 'CO2' 'H2O' SOLVATION 0.1 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1* 2007.0 0.0670 /\n/\n"
                   "CPACROSS\n 'CH4' 'H2O' CR1 /\n/\n");
    // CR1 and ELLIOTT combine the self-association of both components.
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1* 2007.0 0.0670 /\n 'CO2' 1* 1 /\n/\n"
                   "CPACROSS\n 'CO2' 'H2O' CR1 /\n/\n");
    rejected("PR", "CPA\n/\nCPACOMP\n 'H2O' 2 2 1* 2007.0 0.0670 /\n 'CO2' 1* 1 /\n/\n"
                   "CPACROSS\n 'CO2' 'H2O' ELLIOTT /\n/\n");
    rejected("PR", "CPA\n/\nCPABIC\n 'CO2' 'H2O' 0.1 /\n 'H2O' 'CO2' 0.2 /\n/\n");
    rejected("PR", "CPA\n/\nCPABIC\n 'CO2' 'CO2' 0.1 /\n/\n");
}

// Ions and the static permittivity, with the Na+ and Cl- diameters of W. Xiong
// et al., Int. J. Hydrogen Energy 179 (2025) 151656, Table 2.
BOOST_AUTO_TEST_CASE(CpaIonTest)
{
    const std::string names = "'H2O' 'NA' 'CL'";
    const std::string ions = R"(
CPA
/

CPAION
 'NA' 1 3.09 2.395 /
 'CL' -1 2.65 1.425 /
/

CPADIEL
 'H2O' 1.4497 1.855 3.185 -0.92 /
/
)";
    {
        constexpr double tolerance = 1.e-10;
        const Deck deck = createCpaDeck("METRIC", "PR", ions, names);
        const Runspec runspec{deck};
        const CompositionalConfig config{deck, runspec};
        BOOST_REQUIRE(config.cpaProps().has_value());
        const auto& cpa = *config.cpaProps();

        BOOST_REQUIRE_EQUAL(cpa.ions.size(), 2U);
        BOOST_CHECK_EQUAL(cpa.ions[0].index, 1U);
        BOOST_CHECK_EQUAL(cpa.ions[0].charge, 1);
        BOOST_CHECK_CLOSE(cpa.ions[0].diameter, 3.09e-10, tolerance);
        BOOST_CHECK_CLOSE(cpa.ions[0].born_radius, 2.395e-10, tolerance);
        BOOST_CHECK_EQUAL(cpa.ions[1].index, 2U);
        BOOST_CHECK_EQUAL(cpa.ions[1].charge, -1);
        BOOST_CHECK_CLOSE(cpa.ions[1].diameter, 2.65e-10, tolerance);
        BOOST_CHECK_CLOSE(cpa.ions[1].born_radius, 1.425e-10, tolerance);

        // A^3 and 1e-21 / c C m.
        BOOST_REQUIRE_EQUAL(cpa.dielectrics.size(), 1U);
        const auto& water = cpa.dielectrics[0];
        BOOST_CHECK_EQUAL(water.index, 0U);
        BOOST_CHECK_CLOSE(water.polarizability_volume, 1.4497e-30, 1e-8);
        BOOST_CHECK_CLOSE(water.dipole_moment, 1.855 * 3.33564095198152e-30, 1e-8);
        check_vectors_close(water.g_factor, {3.185, -0.92}, tolerance);
    }

    const auto rejected = [&names](const std::string& cpa) {
        const Deck deck = createCpaDeck("METRIC", "PR", cpa, names);
        const Runspec runspec{deck};
        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    };

    // The electrostatic keywords need CPA, and ions need CPADIEL.
    const std::string water = "CPADIEL\n 'H2O' 1.4497 1.855 3.185 -0.92 /\n/\n";
    rejected("CPAION\n 'NA' 1 3.09 2.395 /\n/\n" + water);
    rejected(water);
    rejected("CPA\n/\nCPAION\n 'NA' 1 3.09 2.395 /\n 'CL' -1 2.65 1.425 /\n/\n");
    rejected("CPA\n/\nCPAION\n 'NA' 0 3.09 2.395 /\n/\n" + water);
    rejected("CPA\n/\nCPAION\n 'NA' 1 -3.09 2.395 /\n/\n" + water);
    rejected("CPA\n/\nCPAION\n 'NA' 1 3.09 0.0 /\n/\n" + water);
    rejected("CPA\n/\nCPAION\n 'NA' 1 3.09 2.395 /\n 'NA' 1 3.09 2.395 /\n/\n" + water);
    rejected("CPA\n/\nCPAION\n 'K' 1 2.74 2.22 /\n/\n" + water);
    rejected("CPA\n/\nCPADIEL\n 'H2O' 1.4497 1.855 /\n/\n");
    rejected("CPA\n/\nCPADIEL\n 'H2O' -1.4497 /\n/\n");
    rejected("CPA\n/\nCPADIEL\n 'H2O' 1.4497 /\n 'H2O' 1.4497 /\n/\n");
}

// Huron-Vidal energies and the g-factor of water from its bonds, with the
// water-Na+ energy, the angles and the association of water of the multisalt
// eCPA in eCPA Flash v1.1.0 (J. Moortgat, F.M. Coelho and A. Firoozabadi,
// doi:10.5281/zenodo.22212018).
BOOST_AUTO_TEST_CASE(CpaHuronVidalTest)
{
    const std::string names = "'H2O' 'NA' 'CL'";
    const std::string water = R"(
CPA
/

CPACOMP
 'H2O' 2 2 1* 2003.25 0.0692 /
/

CPAION
 'NA' 1 2.63 1.54 /
 'CL' -1 3.571 1.99 /
/
)";
    const std::string energies = R"(
CPAHV
 'H2O' 'NA' 1510.66 -7194.09 8929.36 /
 'NA' 'CL' 0 /
/

CPADIEL
 'H2O' 1.45 1.8542 /
/

CPAKIRK
 'H2O' 4 63.4715 94.7939 /
/
)";
    constexpr double tolerance = 1.e-10;
    for (const std::string units : {"METRIC", "FIELD"}) {
        const Deck deck = createCpaDeck(units, "SRK", water + energies, names);
        const Runspec runspec{deck};
        const CompositionalConfig config{deck, runspec};
        BOOST_REQUIRE(config.cpaProps().has_value());
        const auto& cpa = *config.cpaProps();

        // The energies over the gas constant are temperatures, in R in FIELD.
        const double scale = units == "FIELD" ? 5.0 / 9.0 : 1.0;
        BOOST_REQUIRE_EQUAL(cpa.huron_vidal.size(), 2U);
        BOOST_CHECK_EQUAL(cpa.huron_vidal[0].first, 0U);
        BOOST_CHECK_EQUAL(cpa.huron_vidal[0].second, 1U);
        check_vectors_close(cpa.huron_vidal[0].coefficients,
                            {1510.66 * scale, -7194.09 * scale, 8929.36 * scale},
                            tolerance);
        BOOST_CHECK_EQUAL(cpa.huron_vidal[1].first, 1U);
        BOOST_CHECK_EQUAL(cpa.huron_vidal[1].second, 2U);
        check_vectors_close(cpa.huron_vidal[1].coefficients, {0.0}, tolerance);

        BOOST_REQUIRE_EQUAL(cpa.bonded_g_factors.size(), 1U);
        const auto& bonded = cpa.bonded_g_factors[0];
        BOOST_CHECK_EQUAL(bonded.index, 0U);
        BOOST_CHECK_CLOSE(bonded.neighbours, 4.0, tolerance);
        BOOST_CHECK_CLOSE(std::cos(bonded.gamma), 0.4466429151002713, 1e-8);
        BOOST_CHECK_CLOSE(std::cos(bonded.theta), -0.08357175116194362, 1e-8);
        BOOST_REQUIRE_EQUAL(cpa.dielectrics.size(), 1U);
        BOOST_CHECK(cpa.dielectrics[0].g_factor.empty());
    }

    const auto rejected = [&names](const std::string& cpa) {
        const Deck deck = createCpaDeck("METRIC", "SRK", cpa, names);
        const Runspec runspec{deck};
        const auto construct = [&]() { CompositionalConfig config{deck, runspec}; };
        BOOST_CHECK_THROW(construct(), OpmInputError);
    };

    const std::string dipole = "CPADIEL\n 'H2O' 1.45 1.8542 /\n/\n";
    const std::string bonded = "CPAKIRK\n 'H2O' 4 63.4715 94.7939 /\n/\n";
    rejected("CPAHV\n 'H2O' 'NA' 1 /\n/\n");
    rejected(bonded + dipole);
    rejected(water + "CPAHV\n 'H2O' 'NA' /\n/\n" + dipole + bonded);
    rejected(water + "CPAHV\n 'H2O' 'NA' 1 /\n 'NA' 'H2O' 2 /\n/\n" + dipole + bonded);
    rejected(water + "CPABIC\n 'H2O' 'NA' 0.1 /\n/\nCPAHV\n 'NA' 'H2O' 1 /\n/\n" + dipole + bonded);
    rejected(water + dipole + "CPAKIRK\n 'NA' 4 63.4715 94.7939 /\n/\n");
    rejected(water + "CPADIEL\n 'H2O' 1.45 /\n/\n" + bonded);
    rejected(water + "CPADIEL\n 'H2O' 1.45 1.8542 3.185 -0.92 /\n/\n" + bonded);
    rejected(water + dipole + "CPAKIRK\n 'H2O' 4 63.4715 94.7939 /\n 'H2O' 4 63 94 /\n/\n");
    rejected(water + "CPAHV\n 'NA' 'H2O' 1 /\n/\n" + dipole + bonded);
    const std::string twoIons = "CPAHV\n 'H2O' 'NA' 1 /\n 'H2O' 'CL' 2 /\n/\n" + dipole + bonded;
    rejected(water + twoIons);

    // The pair of two ions may take a binary interaction coefficient instead.
    const std::string ionPair = "CPABIC\n 'NA' 'CL' 0 /\n/\n";
    const Deck deck = createCpaDeck("METRIC", "SRK", water + ionPair + twoIons, names);
    const Runspec runspec{deck};
    const auto construct = [&deck, &runspec]() { CompositionalConfig config{deck, runspec}; };
    BOOST_CHECK_NO_THROW(construct());
}

}
