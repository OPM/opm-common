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

#ifndef OPM_COMPOSITIONALCONFIG_HPP
#define OPM_COMPOSITIONALCONFIG_HPP

#include <opm/input/eclipse/Units/Units.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Opm {

class Deck;
class Runspec;

class CompositionalConfig {
public:
    enum class EOSType {
        PR,         // Peng-Robinson
        PRCORR,     // Peng-Robinson modified
        RK,         // Redlich-Kwong
        SRK,        // Soave-Redlich-Kwong
        ZJ,         // Zudkevitch-Joffe-Redlich-Kwong
        PRSW        // Peng-Robinson with the Soreide-Whitson modifications
    };

    static EOSType eosTypeFromString(const std::string& str);

    static std::string eosTypeToString(EOSType eos);

    // The item defaults of the LBCCOEF keyword.
    static std::array<double, 5> defaultLBCCoefficients();

    // Properties of one EOS region. The same set of properties exists for
    // reservoir-condition regions (EOS, MW, ACF, ...) and surface-condition
    // regions (EOSS, MWS, ACFS, ...).
    struct EOSProps {
        EOSType eos_type = EOSType::PR;
        std::vector<double> molecular_weights;
        std::vector<double> acentric_factors;
        std::vector<double> critical_pressure;
        std::vector<double> critical_temperature;
        std::vector<double> boiling_temperature;
        std::vector<double> critical_volume;
        std::vector<double> volume_shifts;
        std::vector<double> critical_z_factor;
        std::vector<double> binary_interaction_coefficient;
        std::vector<double> omega_a;
        std::vector<double> omega_b;
        std::vector<double> parachors;
        std::vector<double> specific_heat_oil_a;     // SPECHA
        std::vector<double> specific_heat_oil_b;     // SPECHB
        std::vector<double> specific_heat_gas_a;     // SPECHG
        std::vector<double> specific_heat_gas_b;     // SPECHH
        std::vector<double> heat_of_vaporization;           // HEATVAP
        std::vector<double> heat_of_vaporization_exponent;  // HEATVAPE
        std::vector<double> heat_of_vaporization_standard;  // HEATVAPS

        bool operator==(const EOSProps& other) const;

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(eos_type);
            serializer(molecular_weights);
            serializer(acentric_factors);
            serializer(critical_pressure);
            serializer(critical_temperature);
            serializer(boiling_temperature);
            serializer(critical_volume);
            serializer(volume_shifts);
            serializer(critical_z_factor);
            serializer(binary_interaction_coefficient);
            serializer(omega_a);
            serializer(omega_b);
            serializer(parachors);
            serializer(specific_heat_oil_a);
            serializer(specific_heat_oil_b);
            serializer(specific_heat_gas_a);
            serializer(specific_heat_gas_b);
            serializer(heat_of_vaporization);
            serializer(heat_of_vaporization_exponent);
            serializer(heat_of_vaporization_standard);
        }
    };

    // Input of the GASWAT option: gas and aqueous phases described by the
    // Peng-Robinson equation of state with the modifications of Soreide and
    // Whitson, and H2O as a component.
    //
    // A defaulted A2 in AQCOEF and defaulted BICAQ1-3 entries are left empty,
    // since their defaults depend on the salinity, the acentric factors and
    // the temperature; the fluid system evaluates them.
    struct GasWatProps {
        int water_component = -1;
        int nitrogen_component = -1;
        int carbon_dioxide_component = -1;
        int hydrogen_sulfide_component = -1;

        double salinity = 0.0;

        std::array<std::optional<double>, 3> alpha_coefficients{0.4530, std::nullopt, 0.0034};

        std::array<std::vector<std::optional<double>>, 3> aqueous_interaction{};

        bool operator==(const GasWatProps& other) const = default;

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(water_component);
            serializer(nitrogen_component);
            serializer(carbon_dioxide_component);
            serializer(hydrogen_sulfide_component);
            serializer(salinity);
            serializer(alpha_coefficients);
            serializer(aqueous_interaction);
        }
    };

    // The association term of the cubic-plus-association equation of state
    // (CPA, CPACOMP, CPACROSS, CPABIC, CPAHV) and its ions (CPAION, CPADIEL, CPAKIRK). It applies
    // to every reservoir EOS region; component indices follow CNAMES and values are in SI units.
    struct CPAProps {
        enum class SiteFractions { Exact, Explicit };
        enum class CrossRule { CR1, Elliott, Solvation, None };

        struct Component {
            std::size_t index = 0;
            int positive_sites = 0;
            int negative_sites = 0;
            int bipolar_sites = 0;
            // Self-association energy over the gas constant [K] and volume [-].
            double energy = 0.0;
            double volume = 0.0;
            // Replacements for the cubic parameters from the critical properties.
            std::optional<double> a0;
            std::optional<double> b;
            std::optional<double> c1;

            bool operator==(const Component& other) const = default;

            template<class Serializer>
            void serializeOp(Serializer& serializer)
            {
                serializer(index);
                serializer(positive_sites);
                serializer(negative_sites);
                serializer(bipolar_sites);
                serializer(energy);
                serializer(volume);
                serializer(a0);
                serializer(b);
                serializer(c1);
            }
        };

        // A polynomial in T / Tc of the first component of a pair.
        struct PairPolynomial {
            std::size_t first = 0;
            std::size_t second = 0;
            std::vector<double> coefficients;

            bool operator==(const PairPolynomial& other) const = default;

            template<class Serializer>
            void serializeOp(Serializer& serializer)
            {
                serializer(first);
                serializer(second);
                serializer(coefficients);
            }
        };

        struct Cross {
            CrossRule rule = CrossRule::CR1;
            // The solvation factor for CrossRule::Solvation.
            PairPolynomial pair;

            bool operator==(const Cross& other) const = default;

            template<class Serializer>
            void serializeOp(Serializer& serializer)
            {
                serializer(rule);
                serializer(pair);
            }
        };

        struct Ion {
            std::size_t index = 0;
            int charge = 0;
            // The Debye-Hückel diameter and the Born radius [m].
            double diameter = 0.0;
            double born_radius = 0.0;

            bool operator==(const Ion& other) const = default;

            template<class Serializer>
            void serializeOp(Serializer& serializer)
            {
                serializer(index);
                serializer(charge);
                serializer(diameter);
                serializer(born_radius);
            }
        };

        // The contribution of a component to the static permittivity.
        struct Dielectric {
            std::size_t index = 0;
            // Polarizability volume alpha / (4 pi eps0) [m^3] and dipole moment
            // in vacuum [C m].
            double polarizability_volume = 0.0;
            double dipole_moment = 0.0;
            // The Kirkwood g-factor, a polynomial in T / Tc of the component.
            std::vector<double> g_factor;

            bool operator==(const Dielectric& other) const = default;

            template<class Serializer>
            void serializeOp(Serializer& serializer)
            {
                serializer(index);
                serializer(polarizability_volume);
                serializer(dipole_moment);
                serializer(g_factor);
            }
        };

        // The Kirkwood g-factor of a self-associating component from its bonds.
        struct BondedGFactor {
            std::size_t index = 0;
            double neighbours = 0.0;
            // The angles gamma and theta [rad].
            double gamma = 0.0;
            double theta = 0.0;

            bool operator==(const BondedGFactor& other) const = default;

            template<class Serializer>
            void serializeOp(Serializer& serializer)
            {
                serializer(index);
                serializer(neighbours);
                serializer(gamma);
                serializer(theta);
            }
        };

        SiteFractions site_fractions = SiteFractions::Exact;
        std::vector<Component> components;
        std::vector<Cross> cross;
        std::vector<PairPolynomial> interaction_coefficients;
        // Huron-Vidal energies over the gas constant [K].
        std::vector<PairPolynomial> huron_vidal;
        std::vector<Ion> ions;
        std::vector<Dielectric> dielectrics;
        std::vector<BondedGFactor> bonded_g_factors;

        bool operator==(const CPAProps& other) const = default;

        template<class Serializer>
        void serializeOp(Serializer& serializer)
        {
            serializer(site_fractions);
            serializer(components);
            serializer(cross);
            serializer(interaction_coefficients);
            serializer(huron_vidal);
            serializer(ions);
            serializer(dielectrics);
            serializer(bonded_g_factors);
        }
    };

    CompositionalConfig() = default;

    CompositionalConfig(const Deck& deck, const Runspec& runspec);

    static CompositionalConfig serializationTestObject();

    bool operator==(const CompositionalConfig& other) const;

    // accessing functions
    double standardTemperature() const;
    double standardPressure() const;
    const std::vector<std::string>& compName() const;

    // All properties of one reservoir or surface condition EOS region.
    const EOSProps& eosProps(std::size_t eos_region) const;
    const EOSProps& eosPropsSurf(std::size_t eos_region) const;

    EOSType eosType(std::size_t eos_region) const;
    const std::vector<double>& molecularWeights(std::size_t eos_region) const;
    const std::vector<double>& acentricFactors(std::size_t eos_region) const;
    const std::vector<double>& criticalPressure(std::size_t eos_region) const;
    const std::vector<double>& criticalTemperature(std::size_t eos_region) const;
    const std::vector<double>& boilingTemperature(std::size_t eos_region) const;
    const std::vector<double>& criticalVolume(std::size_t eos_region) const;
    const std::vector<double>& volumeShifts(std::size_t eos_region) const;
    const std::vector<double>& binaryInteractionCoefficient(std::size_t eos_region) const;
    const std::vector<double>& criticalZFactor(std::size_t eos_region) const;
    const std::vector<double>& omegaA(std::size_t eos_region) const;
    const std::vector<double>& omegaB(std::size_t eos_region) const;

    // Component parachors (PARACHOR) of one reservoir EOS region.  Empty when
    // the keyword is absent.
    const std::vector<double>& parachors(std::size_t eos_region) const;

    // Specific heats of the components (SPECHA, SPECHB, SPECHG, SPECHH) of one reservoir EOS
    // region, one value per component, per unit mass and in SI: the heat capacity is
    // cp = A + B (T - Tref) [J/(kg K)], A in J/(kg K) and B in J/(kg K^2), with Tref the
    // standard temperature of STCOND (standardTemperature()). A is SPECHA (oil) or SPECHG (gas),
    // B is SPECHB or SPECHH. The enthalpy of the oil is h = A (T - Tref) + 0.5 B (T - Tref)^2,
    // and that of the gas carries the heat of vaporization at the standard temperature,
    // h = HEATVAPS + A (T - Tref) + 0.5 B (T - Tref)^2 (HEATVAPS where it is given).  Empty when
    // the keyword is absent.
    const std::vector<double>& specificHeatOilA(std::size_t eos_region) const;
    const std::vector<double>& specificHeatOilB(std::size_t eos_region) const;
    const std::vector<double>& specificHeatGasA(std::size_t eos_region) const;
    const std::vector<double>& specificHeatGasB(std::size_t eos_region) const;

    // Heat of vaporization of the components of one reservoir EOS region, one value per
    // component, empty when the keyword is absent (except for the exponent, which is 0.38 for
    // all components when HEATVAPE is absent, as in the keyword): dH = A (1 - T/Tcrit)^B, with the
    // coefficient A (HEATVAP) [J/kg] and the exponent B (HEATVAPE, dimensionless); and dH at the
    // standard temperature of STCOND (HEATVAPS) [J/kg].
    const std::vector<double>& heatOfVaporization(std::size_t eos_region) const;
    const std::vector<double>& heatOfVaporizationExponent(std::size_t eos_region) const;
    const std::vector<double>& heatOfVaporizationStandard(std::size_t eos_region) const;

    const std::array<double, 5>& lbcCoefficients() const;

    // FACTLI multipliers on the Li correlation for the critical temperature
    // of a mixture, indexed by equilibration region.
    const std::vector<double>& liCorrelationFactors() const;
    double liCorrelationFactor(std::size_t equil_region) const;

    // Molecular diffusion coefficients of each component in the oil
    // (DIFFCOIL) and gas (DIFFCGAS) phases, in m^2/s.  One value per
    // component, the same in every region; zero when the keyword is absent.
    const std::vector<double>& diffusionCoefficientsOil() const;
    const std::vector<double>& diffusionCoefficientsGas() const;

    // Accessors for surface EOS regions.
    EOSType eosTypeSurf(std::size_t eos_region) const;
    const std::vector<double>& molecularWeightsSurf(std::size_t eos_region) const;
    const std::vector<double>& acentricFactorsSurf(std::size_t eos_region) const;
    const std::vector<double>& criticalPressureSurf(std::size_t eos_region) const;
    const std::vector<double>& criticalTemperatureSurf(std::size_t eos_region) const;
    const std::vector<double>& boilingTemperatureSurf(std::size_t eos_region) const;
    const std::vector<double>& criticalVolumeSurf(std::size_t eos_region) const;
    const std::vector<double>& criticalZFactorSurf(std::size_t eos_region) const;
    const std::vector<double>& volumeShiftsSurf(std::size_t eos_region) const;
    const std::vector<double>& binaryInteractionCoefficientSurf(std::size_t eos_region) const;
    const std::vector<double>& omegaASurf(std::size_t eos_region) const;
    const std::vector<double>& omegaBSurf(std::size_t eos_region) const;

    std::size_t numComps() const;

    // GASWAT specific properties
    const GasWatProps& gasWatProps() const;

    // The association term, when the deck has the CPA keyword.
    const std::optional<CPAProps>& cpaProps() const;

    template<class Serializer>
    void serializeOp(Serializer& serializer)
    {
        serializer(num_comps);
        serializer(standard_temperature);
        serializer(standard_pressure);
        serializer(comp_names);
        serializer(reservoir_props);
        serializer(surface_props);
        serializer(lbc_coefficients);
        serializer(li_correlation_factors);
        serializer(gaswat_props);
        serializer(diffusion_coefficients_oil);
        serializer(diffusion_coefficients_gas);
        serializer(cpa_props);
    }

private:
    // TODO: num_comps might not be totally necessary, while might be convenient.
    //  We can check the number of components without accessing Runspec
    std::size_t num_comps = 0;
    double standard_temperature = 288.71; // Kelvin
    double standard_pressure = 1.0 * unit::atm; // 1 atm
    std::vector<std::string> comp_names;

    // Coefficients for the Lorentz-Bray-Clark viscosity correlation (LBCCOEF).
    // A single set is used for all EOS regions.
    std::array<double, 5> lbc_coefficients = defaultLBCCoefficients();

    // Multiplier on the Li correlation for the critical temperature of a
    // mixture (FACTLI), one value per equilibration region.  A value below one
    // makes single phase cells more likely to be labelled gas, above one oil.
    std::vector<double> li_correlation_factors;

    // Molecular diffusion coefficients of each component in the oil and gas
    // phases (DIFFCOIL, DIFFCGAS).
    std::vector<double> diffusion_coefficients_oil;
    std::vector<double> diffusion_coefficients_gas;

    // One set of properties for each reservoir condition EOS region
    std::vector<EOSProps> reservoir_props;

    // One set of properties for each surface condition EOS region
    std::vector<EOSProps> surface_props;

    // GASWAT properties set once and used for all EOS regions
    std::optional<GasWatProps> gaswat_props;

    std::optional<CPAProps> cpa_props;
};

}
#endif // OPM_COMPOSITIONALCONFIG_HPP
