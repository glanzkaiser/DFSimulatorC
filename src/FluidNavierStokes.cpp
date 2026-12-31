// FluidNavierStokes.cpp
#include "dfsimulatorc++/FluidNavierStokes.h"
#include "dfsimulatorc++/Integrators.h"
#include <cmath>
#include <algorithm>

namespace dfsim {

FluidProperties getFluidPreset(FluidType type) {
    switch (type) {
        case FluidType::Water:
            return {FluidType::Water, "Water (20 C)", 998.0, 1.002e-3, 0.0728};
        case FluidType::Syrup:
            return {FluidType::Syrup, "Maple/Corn Syrup", 1370.0, 2.50, 0.075};
        case FluidType::MotorOil:
            return {FluidType::MotorOil, "SAE 30 Motor Oil", 880.0, 0.29, 0.032};
        case FluidType::Honey:
            return {FluidType::Honey, "Honey (20 C)", 1420.0, 10.0, 0.055};
        case FluidType::Mercury:
            return {FluidType::Mercury, "Liquid Mercury", 13534.0, 1.526e-3, 0.486};
        case FluidType::Custom:
        default:
            return {FluidType::Custom, "Custom Fluid", 1000.0, 0.01, 0.07};
    }
}

// =========================================================================
// NavierStokes2D Implementation
// =========================================================================
NavierStokes2D::NavierStokes2D(int nx, int ny, double domainW, double domainH)
    : nx_(std::max(8, nx)),
      ny_(std::max(8, ny)),
      domainW_(std::max(0.05, domainW)),
      domainH_(std::max(0.05, domainH)),
      dx_(domainW_ / nx_),
      dy_(domainH_ / ny_),
      fluid_(getFluidPreset(FluidType::Water)) {
    size_t total = static_cast<size_t>((nx_ + 2) * (ny_ + 2));
    u_.assign(total, 0.0);
    v_.assign(total, 0.0);
    uPrev_.assign(total, 0.0);
    vPrev_.assign(total, 0.0);
    p_.assign(total, 0.0);
    div_.assign(total, 0.0);
    dye_.assign(total, 0.0);
    dyePrev_.assign(total, 0.0);
}

void NavierStokes2D::reset() {
    std::fill(u_.begin(), u_.end(), 0.0);
    std::fill(v_.begin(), v_.end(), 0.0);
    std::fill(uPrev_.begin(), uPrev_.end(), 0.0);
    std::fill(vPrev_.begin(), vPrev_.end(), 0.0);
    std::fill(p_.begin(), p_.end(), 0.0);
    std::fill(div_.begin(), div_.end(), 0.0);
    std::fill(dye_.begin(), dye_.end(), 0.0);
    std::fill(dyePrev_.begin(), dyePrev_.end(), 0.0);
}

void NavierStokes2D::setInflowLeft(double velocityX, double dyeConc) {
    hasInflowLeft_ = (std::abs(velocityX) > 1e-9);
    inflowVx_ = velocityX;
    inflowDye_ = dyeConc;
}

void NavierStokes2D::addForceAndDye(double normX, double normY, double fx, double fy,
                                    double dyeAmount, double radius) {
    double cx = normX * domainW_;
    double cy = normY * domainH_;
    double rSq = radius * radius;

    for (int j = 1; j <= ny_; ++j) {
        double y = (j - 0.5) * dy_;
        for (int i = 1; i <= nx_; ++i) {
            double x = (i - 0.5) * dx_;
            double dSq = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (dSq <= rSq) {
                double w = std::exp(-dSq / std::max(1e-8, 0.5 * rSq));
                int k = idx(i, j);
                u_[k] += fx * w;
                v_[k] += fy * w;
                dye_[k] = clampDouble(dye_[k] + dyeAmount * w, 0.0, 1.0);
            }
        }
    }
}

void NavierStokes2D::setBoundary(int b, std::vector<double>& x) {
    // Top & Bottom no-slip walls (u = 0, v = 0; zero-gradient for pressure/scalars)
    for (int i = 1; i <= nx_; ++i) {
        x[idx(i, 0)]       = (b == 1 || b == 2) ? -x[idx(i, 1)]   : x[idx(i, 1)];
        x[idx(i, ny_ + 1)] = (b == 1 || b == 2) ? -x[idx(i, ny_)] : x[idx(i, ny_)];
    }

    // Left & Right walls (or open channel inflow/outflow if hasInflowLeft_ is active)
    for (int j = 1; j <= ny_; ++j) {
        if (hasInflowLeft_) {
            if (b == 1) {
                // Parabolic Poiseuille profile: mean speed = inflowVx_, centerline = 1.5 * inflowVx_
                double yNorm = (2.0 * (j - 0.5) / ny_) - 1.0;
                double profile = std::max(0.0, 1.0 - yNorm * yNorm);
                x[idx(0, j)]       = 1.5 * inflowVx_ * profile;
                x[idx(nx_ + 1, j)] = x[idx(nx_, j)]; // Zero-gradient velocity outflow
            } else if (b == 2) {
                x[idx(0, j)]       = 0.0;
                x[idx(nx_ + 1, j)] = x[idx(nx_, j)];
            } else {
                // b == 0 (Pressure p_, Divergence div_, or Dye): zero-gradient inlet, zero-pressure outlet
                x[idx(0, j)]       = x[idx(1, j)];
                x[idx(nx_ + 1, j)] = 0.0;
            }
        } else {
            x[idx(0, j)]       = (b == 1) ? -x[idx(1, j)]   : x[idx(1, j)];
            x[idx(nx_ + 1, j)] = (b == 1) ? -x[idx(nx_, j)] : x[idx(nx_, j)];
        }
    }

    // Corners
    x[idx(0, 0)]             = 0.5 * (x[idx(1, 0)] + x[idx(0, 1)]);
    x[idx(0, ny_ + 1)]       = 0.5 * (x[idx(1, ny_ + 1)] + x[idx(0, ny_)]);
    x[idx(nx_ + 1, 0)]       = 0.5 * (x[idx(nx_, 0)] + x[idx(nx_ + 1, 1)]);
    x[idx(nx_ + 1, ny_ + 1)] = 0.5 * (x[idx(nx_, ny_ + 1)] + x[idx(nx_ + 1, ny_)]);
}

void NavierStokes2D::linearSolve(int b, std::vector<double>& x, const std::vector<double>& x0,
                                 double a, double c, int iters) {
    double invC = 1.0 / c;
    for (int k = 0; k < iters; ++k) {
        for (int j = 1; j <= ny_; ++j) {
            for (int i = 1; i <= nx_; ++i) {
                int id = idx(i, j);
                x[id] = (x0[id] + a * (x[idx(i - 1, j)] + x[idx(i + 1, j)] +
                                       x[idx(i, j - 1)] + x[idx(i, j + 1)])) * invC;
            }
        }
        setBoundary(b, x);
    }
}

void NavierStokes2D::diffuse(int b, std::vector<double>& x, const std::vector<double>& x0,
                             double diffRate, double dt) {
    double a = dt * diffRate / (dx_ * dy_);
    linearSolve(b, x, x0, a, 1.0 + 4.0 * a, 18);
}

void NavierStokes2D::advect(int b, std::vector<double>& d, const std::vector<double>& d0,
                            const std::vector<double>& u, const std::vector<double>& v, double dt) {
    double dt0x = dt / dx_;
    double dt0y = dt / dy_;

    #pragma omp parallel for schedule(static)
    for (int j = 1; j <= ny_; ++j) {
        for (int i = 1; i <= nx_; ++i) {
            int id = idx(i, j);
            double x = clampDouble(i - dt0x * u[id], 0.5, nx_ + 0.5);
            double y = clampDouble(j - dt0y * v[id], 0.5, ny_ + 0.5);

            int i0 = static_cast<int>(x);
            int i1 = i0 + 1;
            int j0 = static_cast<int>(y);
            int j1 = j0 + 1;

            double s1 = x - i0;
            double s0 = 1.0 - s1;
            double t1 = y - j0;
            double t0 = 1.0 - t1;

            d[id] = s0 * (t0 * d0[idx(i0, j0)] + t1 * d0[idx(i0, j1)]) +
                    s1 * (t0 * d0[idx(i1, j0)] + t1 * d0[idx(i1, j1)]);
        }
    }
    setBoundary(b, d);
}

void NavierStokes2D::project(std::vector<double>& u, std::vector<double>& v,
                             std::vector<double>& p, std::vector<double>& div) {
    double invDx2 = 1.0 / (dx_ * dx_);
    double invDy2 = 1.0 / (dy_ * dy_);
    double invC   = 1.0 / (2.0 * (invDx2 + invDy2));

    #pragma omp parallel for schedule(static)
    for (int j = 1; j <= ny_; ++j) {
        for (int i = 1; i <= nx_; ++i) {
            int id = idx(i, j);
            div[id] = -0.5 * ((u[idx(i + 1, j)] - u[idx(i - 1, j)]) / dx_ +
                              (v[idx(i, j + 1)] - v[idx(i, j - 1)]) / dy_);
            p[id] = 0.0;
        }
    }
    setBoundary(0, div);
    setBoundary(0, p);

    for (int k = 0; k < 80; ++k) {
        for (int j = 1; j <= ny_; ++j) {
            for (int i = 1; i <= nx_; ++i) {
                int id = idx(i, j);
                p[id] = (div[id] +
                         invDx2 * (p[idx(i - 1, j)] + p[idx(i + 1, j)]) +
                         invDy2 * (p[idx(i, j - 1)] + p[idx(i, j + 1)])) * invC;
            }
        }
        setBoundary(0, p);
    }

    #pragma omp parallel for schedule(static)
    for (int j = 1; j <= ny_; ++j) {
        for (int i = 1; i <= nx_; ++i) {
            int id = idx(i, j);
            u[id] -= 0.5 * (p[idx(i + 1, j)] - p[idx(i - 1, j)]) / dx_;
            v[id] -= 0.5 * (p[idx(i, j + 1)] - p[idx(i, j - 1)]) / dy_;
        }
    }
    setBoundary(1, u);
    setBoundary(2, v);
}

void NavierStokes2D::step(double dt) {
    double nu = fluid_.kinematicViscosity();

    // 1. Apply body forces (gravity/buoyancy)
    for (int j = 1; j <= ny_; ++j) {
        for (int i = 1; i <= nx_; ++i) {
            int id = idx(i, j);
            u_[id] += gravity_.x * dt;
            v_[id] += gravity_.y * dt;
        }
    }

    // 2. Viscous diffusion step (nu * Laplacian(u))
    std::swap(uPrev_, u_);
    diffuse(1, u_, uPrev_, nu, dt);
    std::swap(vPrev_, v_);
    diffuse(2, v_, vPrev_, nu, dt);

    // 3. Enforce incompressibility (div u = 0)
    project(u_, v_, p_, div_);

    // 4. Self-advection step ((u . grad) u)
    std::swap(uPrev_, u_);
    std::swap(vPrev_, v_);
    advect(1, u_, uPrev_, uPrev_, vPrev_, dt);
    advect(2, v_, vPrev_, uPrev_, vPrev_, dt);

    // 5. Second Helmholtz-Hodge projection
    project(u_, v_, p_, div_);

    // 6. Advect & diffuse passive solute/dye concentration
    if (hasInflowLeft_) {
        for (int j = 1; j <= ny_; ++j) {
            dye_[idx(0, j)] = (j > ny_ / 3 && j < 2 * ny_ / 3) ? inflowDye_ : 0.0;
        }
    }
    std::swap(dyePrev_, dye_);
    diffuse(0, dye_, dyePrev_, 1e-5, dt);
    std::swap(dyePrev_, dye_);
    advect(0, dye_, dyePrev_, u_, v_, dt);
}


double NavierStokes2D::getU(int i, int j) const {
    return u_[idx(std::clamp(i + 1, 1, nx_), std::clamp(j + 1, 1, ny_))];
}

double NavierStokes2D::getV(int i, int j) const {
    return v_[idx(std::clamp(i + 1, 1, nx_), std::clamp(j + 1, 1, ny_))];
}

double NavierStokes2D::getPressure(int i, int j) const {
    return p_[idx(std::clamp(i + 1, 1, nx_), std::clamp(j + 1, 1, ny_))] * fluid_.density;
}

double NavierStokes2D::getDye(int i, int j) const {
    return dye_[idx(std::clamp(i + 1, 1, nx_), std::clamp(j + 1, 1, ny_))];
}

double NavierStokes2D::getSpeed(int i, int j) const {
    double ux = getU(i, j);
    double vy = getV(i, j);
    return std::hypot(ux, vy);
}

double NavierStokes2D::computeReynoldsNumber(double charVelocity, double charLength) const {
    return (fluid_.density * std::abs(charVelocity) * charLength) / std::max(1e-9, fluid_.viscosity);
}
// =========================================================================
// FluidSystemSolver Implementation (Bernoulli, Buoyancy & Mixing Tank ODEs)
// =========================================================================
double FluidSystemSolver::computeHydrostaticPressure(double pSurface, const FluidProperties& fluid, double depthH) {
    return pSurface + fluid.density * Constants::g_EARTH * std::max(0.0, depthH);
}

double FluidSystemSolver::computeBuoyantForce(const FluidProperties& fluid, double submergedVolume) {
    return fluid.density * std::max(0.0, submergedVolume) * Constants::g_EARTH;
}

double FluidSystemSolver::computeVenturiPressureDrop(const FluidProperties& fluid,
                                                   double area1, double area2, double v1) {
    double ratio = area1 / std::max(1e-12, area2);
    return 0.5 * fluid.density * v1 * v1 * (ratio * ratio - 1.0);
}

double FluidSystemSolver::computeVenturiFlowSpeed(const FluidProperties& fluid,
                                                  double area1, double area2, double deltaP) {
    double ratio = area1 / std::max(1e-12, area2);
    double denom = fluid.density * std::max(1e-12, ratio * ratio - 1.0);
    return std::sqrt(std::max(0.0, 2.0 * deltaP / denom));
}

double FluidSystemSolver::computeEffluxSpeed(const FluidProperties& fluid, double depthH, double orificeDiameter) {
    if (depthH <= 1e-9) return 0.0;
    double vIdeal = std::sqrt(2.0 * Constants::g_EARTH * depthH);
    double d = std::max(1e-4, orificeDiameter);
    double re = (fluid.density * vIdeal * d) / std::max(1e-9, fluid.viscosity);
    double dischargeCoeff = 0.98 * (re / (re + 30.0));
    return dischargeCoeff * vIdeal;
}

void FluidSystemSolver::initTank(double tankAreaM2, double initHeightM, double initSoluteKg,
                                 double inletAreaM2, double outletAreaM2, const FluidProperties& fluid) {
    fluid_ = fluid;
    tankArea_   = std::max(1e-4, tankAreaM2);
    inletArea_  = std::max(1e-6, inletAreaM2);
    outletArea_ = std::max(1e-6, outletAreaM2);

    tank_.timeSec       = 0.0;
    tank_.fluidHeightM  = std::max(0.0, initHeightM);
    tank_.fluidVolumeM3 = tankArea_ * tank_.fluidHeightM;
    tank_.soluteMassKg  = std::max(0.0, initSoluteKg);
    tank_.concentration = (tank_.fluidVolumeM3 > 1e-9) ? (tank_.soluteMassKg / tank_.fluidVolumeM3) : 0.0;

    double dOrifice = 2.0 * std::sqrt(outletArea_ / Constants::PI);
    tank_.qInRateM3s      = inletArea_ * vIn_;
    tank_.vOutSpeedMs     = computeEffluxSpeed(fluid_, tank_.fluidHeightM, dOrifice);
    tank_.qOutRateM3s     = matchInflowToOutflow_ ? tank_.qInRateM3s : (outletArea_ * tank_.vOutSpeedMs);
    tank_.reynoldsOrifice = (fluid_.density * tank_.vOutSpeedMs * dOrifice) / std::max(1e-9, fluid_.viscosity);
}

void FluidSystemSolver::setPipeAreas(double inletAreaM2, double outletAreaM2) {
    inletArea_  = std::max(1e-6, inletAreaM2);
    outletArea_ = std::max(1e-6, outletAreaM2);
    tank_.qInRateM3s = inletArea_ * vIn_;
}

void FluidSystemSolver::setInflowVelocity(double vInMs, double inletSoluteConcKgM3) {
    vIn_ = std::max(0.0, vInMs);
    cIn_ = std::max(0.0, inletSoluteConcKgM3);
    tank_.qInRateM3s = inletArea_ * vIn_;
}

void FluidSystemSolver::stepTankRK4(double dt) {
    double dOrifice = 2.0 * std::sqrt(outletArea_ / Constants::PI);
    double qIn = inletArea_ * vIn_;

    StateVec state = {tank_.fluidVolumeM3, tank_.soluteMassKg};
    auto deriv = [&](double, const StateVec& s) -> StateVec {
        double vol    = std::max(1e-6, s[0]);
        double solute = std::max(0.0, s[1]);
        double h      = vol / tankArea_;

        double qOut      = matchInflowToOutflow_ ? qIn : (outletArea_ * computeEffluxSpeed(fluid_, h, dOrifice));
        double dVolDt    = qIn - qOut;
        double dSoluteDt = qIn * cIn_ - qOut * (solute / vol);
        return {dVolDt, dSoluteDt};
    };

    StateVec next = Integrators::stepRK4(tank_.timeSec, dt, state, deriv);
    tank_.timeSec       += dt;
    tank_.fluidVolumeM3  = std::max(1e-6, next[0]);
    tank_.fluidHeightM   = tank_.fluidVolumeM3 / tankArea_;
    tank_.soluteMassKg   = std::max(0.0, next[1]);
    tank_.concentration  = tank_.soluteMassKg / tank_.fluidVolumeM3;

    tank_.qInRateM3s      = qIn;
    tank_.vOutSpeedMs     = computeEffluxSpeed(fluid_, tank_.fluidHeightM, dOrifice);
    tank_.qOutRateM3s     = matchInflowToOutflow_ ? qIn : (outletArea_ * tank_.vOutSpeedMs);
    tank_.reynoldsOrifice = (fluid_.density * tank_.vOutSpeedMs * dOrifice) / std::max(1e-9, fluid_.viscosity);
}

double FluidSystemSolver::getAnalyticalLimitingSolute() const {
    return tank_.fluidVolumeM3 * cIn_;
}

double FluidSystemSolver::getAnalyticalSoluteAtTime(double tSec, double q0) const {
    double vol    = std::max(1e-6, tank_.fluidVolumeM3);
    double qIn    = inletArea_ * vIn_;
    double qLimit = vol * cIn_;
    return qLimit + (q0 - qLimit) * std::exp(-(qIn / vol) * tSec);
}

} // namespace dfsim

