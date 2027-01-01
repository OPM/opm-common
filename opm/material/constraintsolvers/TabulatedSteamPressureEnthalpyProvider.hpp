// -*- mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
// vi: set et ts=4 sw=4 sts=4:
/*
  Copyright 2026 NORCE Research AS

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
*/
/*!
 * \file
 *
 * \brief Tabulated pressure-enthalpy provider for pure water and steam. The tables are
 *        generated from the raw IAPWS-IF97 flash (Opm::WaterPHFlash) the first time the
 *        provider is used, and the flash is then not evaluated in the simulation any more.
 *        Same contract and phase slots as Opm::SteamPressureEnthalpyProvider.
 *
 * The enthalpy range of the tables (minEnthalpy, maxEnthalpy) is 1e-4 of the span inside
 * the range of the raw flash.
 *
 * Layout (the point of the design: T(p,h) and the saturations are only continuous
 * across the saturation enthalpies, so the phase boundaries must lie on grid lines):
 *  - Tables in p only, on a grid uniform in ln(p): Tsat, hl, hg, hmin, hmax and the
 *    saturated phase properties. The two-phase region needs nothing else: T = Tsat, the
 *    quality is (h-hl)/(hg-hl) and the saturation follows from the saturated densities.
 *  - Liquid: tables of T, ln(rho) and ln(mu) on (ln p, xi) with xi = (h-hmin(p))/(hl(p)-hmin(p)).
 *  - Steam:  the same on (ln p, xi) with xi = (h-hg(p))/(hmax(p)-hg(p)).
 * Interpolation is cubic Hermite (bicubic for the 2D tables) with finite difference node
 * derivatives, so the interpolants are C1 inside a region and the derivatives that
 * the AD evaluations carry are those of the interpolant: the residual and its Jacobian
 * are consistent.
 *
 * Why Hermite: the Newton iteration of the simulator needs the derivatives of T and the
 * densities with respect to p and h. Linear interpolation has a jump in the slope at every
 * node, so the Jacobian would be kinked there, and Newton can cycle across a node. A cubic
 * Hermite interpolant takes the value and the slope at both ends of a cell, and a node is
 * shared by its two cells, so the value and the slope are continuous across it. It is also
 * local (one cell, four nodes for the 2D tables) and cheap, unlike a global spline, which
 * needs a solve for the coefficients.
 *
 * There is no range check: outside the pressure and enthalpy range of the flash the
 * interpolants extrapolate, where the raw provider throws. The caller must keep (p, h)
 * between minPressure()/maxPressure() and minEnthalpy(p)/maxEnthalpy(p), as the Newton step
 * limiter does.
 *
 * Initial and injection enthalpies are not tabulated (they are not hot paths); they use
 * the raw provider.
 */
#ifndef OPM_TABULATED_STEAM_PRESSURE_ENTHALPY_PROVIDER_HPP
#define OPM_TABULATED_STEAM_PRESSURE_ENTHALPY_PROVIDER_HPP

#include <opm/material/common/MathToolbox.hpp>
#include <opm/material/components/H2O.hpp>
#include <opm/material/constraintsolvers/PressureEnthalpyProvider.hpp>
#include <opm/material/constraintsolvers/SteamPressureEnthalpyProvider.hpp>
#include <opm/material/constraintsolvers/SteamProviderState.hpp>
#include <opm/material/constraintsolvers/WaterPHFlash.hpp>
#include <opm/material/densead/Math.hpp>
#include <opm/material/fluidsystems/SteamFluidSystem.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Opm {

namespace SteamTableDetail {

// The four cubic Hermite basis functions on s in [0, 1]: the interpolant on a cell is
// h00 f0 + h10 d0 + h01 f1 + h11 d1, with the values f and the slopes d (scaled by the cell
// width) at the two ends, so it reproduces both exactly and the slope is continuous across
// the nodes.
template <class Evaluation>
inline void hermiteBasis(const Evaluation& s, Evaluation& h00, Evaluation& h10, Evaluation& h01, Evaluation& h11)
{
    const Evaluation s2 = s * s;
    const Evaluation s3 = s2 * s;
    h00 = 2.0 * s3 - 3.0 * s2 + 1.0;
    h10 = s3 - 2.0 * s2 + s;
    h01 = -2.0 * s3 + 3.0 * s2;
    h11 = s3 - s2;
}

//! cubic Hermite interpolation on a uniform grid
class Table1D
{
public:
    void init(double x0, double dx, std::vector<double> f)
    {
        x0_ = x0;
        dx_ = dx;
        f_ = std::move(f);
        const std::size_t n = f_.size();
        d_.resize(n);
        d_[0] = 0.5 * (-3.0 * f_[0] + 4.0 * f_[1] - f_[2]);
        d_[n - 1] = 0.5 * (3.0 * f_[n - 1] - 4.0 * f_[n - 2] + f_[n - 3]);
        for (std::size_t i = 1; i + 1 < n; ++i) {
            d_[i] = 0.5 * (f_[i + 1] - f_[i - 1]);
        }
    }

    template <class Evaluation>
    Evaluation eval(const Evaluation& x) const
    {
        const double xv = MathToolbox<Evaluation>::scalarValue(x);
        const auto n = static_cast<long>(f_.size());
        const long i = std::clamp(static_cast<long>(std::floor((xv - x0_) / dx_)), 0L, n - 2);
        const Evaluation s = (x - (x0_ + static_cast<double>(i) * dx_)) / dx_;
        Evaluation h00, h10, h01, h11;
        hermiteBasis(s, h00, h10, h01, h11);
        return h00 * f_[i] + h10 * d_[i] + h01 * f_[i + 1] + h11 * d_[i + 1];
    }

private:
    double x0_{0.0};
    double dx_{1.0};
    std::vector<double> f_;
    std::vector<double> d_;   // scaled by dx
};

//! bicubic Hermite interpolation on a uniform grid (x: ln p, z: normalised enthalpy)
class Table2D
{
public:
    void init(double x0, double dx, double z0, double dz, std::size_t nx, std::size_t nz, std::vector<double> f)
    {
        x0_ = x0; dx_ = dx; z0_ = z0; dz_ = dz; nx_ = nx; nz_ = nz;
        f_ = std::move(f);
        fx_.assign(f_.size(), 0.0);
        fz_.assign(f_.size(), 0.0);
        fxz_.assign(f_.size(), 0.0);
        // derivatives scaled by the grid steps
        for (std::size_t i = 0; i < nx_; ++i) {
            for (std::size_t j = 0; j < nz_; ++j) {
                fx_[i * nz_ + j] = derivative_(f_, i, j, /*alongX=*/true);
                fz_[i * nz_ + j] = derivative_(f_, i, j, /*alongX=*/false);
            }
        }
        for (std::size_t i = 0; i < nx_; ++i) {
            for (std::size_t j = 0; j < nz_; ++j) {
                fxz_[i * nz_ + j] = derivative_(fx_, i, j, /*alongX=*/false);
            }
        }
    }

    template <class Evaluation>
    Evaluation eval(const Evaluation& x, const Evaluation& z) const
    {
        const double xv = MathToolbox<Evaluation>::scalarValue(x);
        const double zv = MathToolbox<Evaluation>::scalarValue(z);
        const long i = std::clamp(static_cast<long>(std::floor((xv - x0_) / dx_)), 0L, static_cast<long>(nx_) - 2);
        const long j = std::clamp(static_cast<long>(std::floor((zv - z0_) / dz_)), 0L, static_cast<long>(nz_) - 2);
        const Evaluation sx = (x - (x0_ + static_cast<double>(i) * dx_)) / dx_;
        const Evaluation sz = (z - (z0_ + static_cast<double>(j) * dz_)) / dz_;
        Evaluation x00, x10, x01, x11, z00, z10, z01, z11;
        hermiteBasis(sx, x00, x10, x01, x11);
        hermiteBasis(sz, z00, z10, z01, z11);

        Evaluation result = 0.0;
        for (int a = 0; a < 2; ++a) {
            const Evaluation& Hx0 = a == 0 ? x00 : x01;   // value basis
            const Evaluation& Hx1 = a == 0 ? x10 : x11;   // slope basis
            for (int b = 0; b < 2; ++b) {
                const Evaluation& Hz0 = b == 0 ? z00 : z01;
                const Evaluation& Hz1 = b == 0 ? z10 : z11;
                const std::size_t k = static_cast<std::size_t>(i + a) * nz_ + static_cast<std::size_t>(j + b);
                result += f_[k] * Hx0 * Hz0 + fx_[k] * Hx1 * Hz0 + fz_[k] * Hx0 * Hz1 + fxz_[k] * Hx1 * Hz1;
            }
        }
        return result;
    }

private:
    // derivative per grid step along x (i) or z (j), second order, one-sided at the edges
    double derivative_(const std::vector<double>& a, std::size_t i, std::size_t j, bool alongX) const
    {
        const std::size_t n = alongX ? nx_ : nz_;
        const std::size_t k = alongX ? i : j;
        const auto v = [&](std::size_t m) { return alongX ? a[m * nz_ + j] : a[i * nz_ + m]; };
        if (k == 0) {
            return 0.5 * (-3.0 * v(0) + 4.0 * v(1) - v(2));
        }
        if (k == n - 1) {
            return 0.5 * (3.0 * v(n - 1) - 4.0 * v(n - 2) + v(n - 3));
        }
        return 0.5 * (v(k + 1) - v(k - 1));
    }

    double x0_{0.0}, dx_{1.0}, z0_{0.0}, dz_{1.0};
    std::size_t nx_{0}, nz_{0};
    std::vector<double> f_, fx_, fz_, fxz_;
};

} // namespace SteamTableDetail

template <class Scalar>
class TabulatedSteamPressureEnthalpyProvider
{
    using Flash = WaterPHFlash<Scalar>;
    using Water = H2O<Scalar>;
    using FluidSystem = SteamFluidSystem<Scalar>;
    using Raw = SteamPressureEnthalpyProvider<Scalar>;

    static constexpr unsigned gasPhaseIdx = FluidSystem::gasPhaseIdx;
    static constexpr unsigned waterPhaseIdx = FluidSystem::waterPhaseIdx;
    static constexpr unsigned oilPhaseIdx = FluidSystem::oilPhaseIdx;

public:
    //! number of grid points in ln(p) and in the normalised enthalpy
    static constexpr std::size_t numPressurePoints = 240;
    static constexpr std::size_t numEnthalpyPoints = 120;

    template <class Evaluation>
    using State = SteamProviderState<Scalar, Evaluation>;

    // --- validity range and phase regions, used by the Newton step limiter ---

    static Scalar minPressure() { return Flash::minPressure(); }
    static Scalar maxPressure() { return Flash::maxPressure(); }
    static Scalar minEnthalpy(Scalar p) { return tables().hmin.eval(lnp_(p)); }
    static Scalar maxEnthalpy(Scalar p) { return tables().hmax.eval(lnp_(p)); }

    static Scalar maxEnthalpyStep(Scalar p)
    {
        constexpr Scalar maxLatentFraction = 0.25;
        const Scalar x = lnp_(p);
        return maxLatentFraction * (tables().hg.eval(x) - tables().hl.eval(x));
    }

    //! 0: liquid, 1: two-phase, 2: vapour
    static int region(Scalar p, Scalar h)
    {
        const Scalar x = lnp_(p);
        if (h <= tables().hl.eval(x)) {
            return 0;
        }
        return h >= tables().hg.eval(x) ? 2 : 1;
    }

    // --- the tabulated flash ---

    template <class Evaluation>
    static State<Evaluation> solve(const Evaluation& p, const Evaluation& h)
    {
        const auto& t = tables();
        using std::log;
        using std::exp;
        const Evaluation x = log(p);

        const Evaluation hl = t.hl.eval(x);
        const Evaluation hg = t.hg.eval(x);
        const Scalar hv = MathToolbox<Evaluation>::scalarValue(h);

        // saturated properties (used as they are in the two-phase region, and for the absent phase)
        const Evaluation rhoLs = exp(t.lnRhoLsat.eval(x));
        const Evaluation rhoGs = exp(t.lnRhoGsat.eval(x));
        const Evaluation muLs = exp(t.lnMuLsat.eval(x));
        const Evaluation muGs = exp(t.lnMuGsat.eval(x));

        State<Evaluation> s;
        Evaluation T, Sg, quality, rhoL = rhoLs, rhoG = rhoGs, muL = muLs, muG = muGs, hL = hl, hG = hg;

        if (hv <= MathToolbox<Evaluation>::scalarValue(hl)) {
            s.setRegionId(0);
            const Evaluation hmin = t.hmin.eval(x);
            const Evaluation xi = (h - hmin) / (hl - hmin);
            T = t.liqT.eval(x, xi);
            rhoL = exp(t.liqLnRho.eval(x, xi));
            muL = exp(t.liqLnMu.eval(x, xi));
            hL = h;
            Sg = Evaluation(0.0);
            quality = Evaluation(0.0);
        }
        else if (hv >= MathToolbox<Evaluation>::scalarValue(hg)) {
            s.setRegionId(2);
            const Evaluation hmax = t.hmax.eval(x);
            const Evaluation xi = (h - hg) / (hmax - hg);
            T = t.vapT.eval(x, xi);
            rhoG = exp(t.vapLnRho.eval(x, xi));
            muG = exp(t.vapLnMu.eval(x, xi));
            hG = h;
            Sg = Evaluation(1.0);
            quality = Evaluation(1.0);
        }
        else {
            s.setRegionId(1);
            T = t.Tsat.eval(x);
            quality = (h - hl) / (hg - hl);
            const Evaluation vg = quality / rhoG;
            const Evaluation vl = (1.0 - quality) / rhoL;
            Sg = vg / (vg + vl);
        }

        s.setTemperature(T);
        s.setSteamQuality(quality);
        s.setSaturation(gasPhaseIdx, Sg);
        s.setSaturation(waterPhaseIdx, 1.0 - Sg);
        s.setSaturation(oilPhaseIdx, Evaluation(0.0));
        s.setDensity(gasPhaseIdx, rhoG);
        s.setDensity(waterPhaseIdx, rhoL);
        s.setDensity(oilPhaseIdx, rhoL);
        s.setEnthalpy(gasPhaseIdx, hG);
        s.setEnthalpy(waterPhaseIdx, hL);
        s.setEnthalpy(oilPhaseIdx, hL);
        s.setViscosity(gasPhaseIdx, muG);
        s.setViscosity(waterPhaseIdx, muL);
        s.setViscosity(oilPhaseIdx, muL);
        return s;
    }

    // --- initialisation and sources: not tabulated ---

    static Scalar initialEnthalpy(Scalar p, Scalar T, Scalar Sg)
    { return Raw::initialEnthalpy(p, T, Sg); }

    template <class Evaluation>
    static Evaluation injectionEnthalpy(unsigned phaseIdx, const Evaluation& p, const Evaluation& T)
    { return Raw::injectionEnthalpy(phaseIdx, p, T); }

private:
    struct Tables
    {
        SteamTableDetail::Table1D Tsat, hl, hg, hmin, hmax, lnRhoLsat, lnRhoGsat, lnMuLsat, lnMuGsat;
        SteamTableDetail::Table2D liqT, liqLnRho, liqLnMu, vapT, vapLnRho, vapLnMu;

        Tables()
        {
            constexpr std::size_t nx = numPressurePoints;
            constexpr std::size_t nz = numEnthalpyPoints;
            const double x0 = std::log(Flash::minPressure());
            const double x1 = std::log(Flash::maxPressure());
            const double dx = (x1 - x0) / static_cast<double>(nx - 1);
            const double dz = 1.0 / static_cast<double>(nz - 1);

            std::vector<double> fTsat(nx), fhl(nx), fhg(nx), fhmin(nx), fhmax(nx);
            std::vector<double> fLnRhoL(nx), fLnRhoG(nx), fLnMuL(nx), fLnMuG(nx);
            std::vector<double> lT(nx * nz), lRho(nx * nz), lMu(nx * nz), vT(nx * nz), vRho(nx * nz), vMu(nx * nz);

            for (std::size_t i = 0; i < nx; ++i) {
                const double p = std::clamp(std::exp(x0 + static_cast<double>(i) * dx),
                                            Flash::minPressure(), Flash::maxPressure());
                const double tSat = Flash::saturationTemperature(p);
                const double hSatLiq = Flash::saturatedLiquidEnthalpy(p);
                const double hSatGas = Flash::saturatedVaporEnthalpy(p);
                // the tables end a little inside the validity range of the flash, whose
                // limits themselves are not evaluable for every property
                constexpr double inset = 1.0e-4;
                const double hminRaw = Flash::minEnthalpy(p);
                const double hmaxRaw = Flash::maxEnthalpy(p);
                const double hMin = hminRaw + inset * (hSatLiq - hminRaw);
                const double hMax = hmaxRaw - inset * (hmaxRaw - hSatGas);
                fTsat[i] = tSat;
                fhl[i] = hSatLiq;
                fhg[i] = hSatGas;
                fhmin[i] = hMin;
                fhmax[i] = hMax;
                fLnRhoL[i] = std::log(Water::liquidDensity(tSat, p));
                fLnRhoG[i] = std::log(Water::gasDensity(tSat, p));
                fLnMuL[i] = std::log(Water::liquidViscosity(tSat, p));
                fLnMuG[i] = std::log(Water::gasViscosity(tSat, p));

                for (std::size_t j = 0; j < nz; ++j) {
                    const double xi = static_cast<double>(j) * dz;
                    // liquid: hMin .. hSatLiq, steam: hSatGas .. hMax (the end points exactly)
                    const double hLiq = j == nz - 1 ? hSatLiq : hMin + xi * (hSatLiq - hMin);
                    const double hVap = j == 0 ? hSatGas : (j == nz - 1 ? hMax : hSatGas + xi * (hMax - hSatGas));
                    const auto sl = Flash::solve(p, hLiq);
                    const auto sv = Flash::solve(p, hVap);
                    lT[i * nz + j] = sl.temperature;
                    lRho[i * nz + j] = std::log(sl.liquidDensity);
                    lMu[i * nz + j] = std::log(Water::liquidViscosity(sl.temperature, p));
                    vT[i * nz + j] = sv.temperature;
                    vRho[i * nz + j] = std::log(sv.vaporDensity);
                    vMu[i * nz + j] = std::log(Water::gasViscosity(sv.temperature, p));
                }
            }

            Tsat.init(x0, dx, fTsat);
            hl.init(x0, dx, fhl);
            hg.init(x0, dx, fhg);
            hmin.init(x0, dx, fhmin);
            hmax.init(x0, dx, fhmax);
            lnRhoLsat.init(x0, dx, fLnRhoL);
            lnRhoGsat.init(x0, dx, fLnRhoG);
            lnMuLsat.init(x0, dx, fLnMuL);
            lnMuGsat.init(x0, dx, fLnMuG);
            liqT.init(x0, dx, 0.0, dz, nx, nz, lT);
            liqLnRho.init(x0, dx, 0.0, dz, nx, nz, lRho);
            liqLnMu.init(x0, dx, 0.0, dz, nx, nz, lMu);
            vapT.init(x0, dx, 0.0, dz, nx, nz, vT);
            vapLnRho.init(x0, dx, 0.0, dz, nx, nz, vRho);
            vapLnMu.init(x0, dx, 0.0, dz, nx, nz, vMu);
        }
    };

    static const Tables& tables()
    {
        static const Tables tables;
        return tables;
    }

    static Scalar lnp_(Scalar p) { return std::log(p); }
};

} // namespace Opm

#endif
