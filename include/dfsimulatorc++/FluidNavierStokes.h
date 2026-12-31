// FluidNavierStokes.h
#pragma once

#include <vector>
#include <string>
#include "MathTypes.h"

namespace dfsim {

enum class FluidType {
    Water = 0,     // rho = 998 kg/m^3,   mu = 1.002e-3 Pa*s
    Syrup = 1,     // rho = 1370 kg/m^3,  mu = 2.50 Pa*s (Maple/corn syrup)
    MotorOil = 2,  // rho = 880 kg/m^3,   mu = 0.29 Pa*s (SAE 30 oil)
    Honey = 3,     // rho = 1420 kg/m^3,  mu = 10.0 Pa*s
    Mercury = 4,   // rho = 13534 kg/m^3, mu = 1.526e-3 Pa*s
    Custom = 5
};

struct FluidProperties {
    FluidType type       = FluidType::Water;
    std::string name     = "Water (20 C)";
    double density       = 998.0;     // rho (kg/m^3)
    double viscosity     = 1.002e-3;  // Dynamic viscosity mu (Pa*s)
    double surfaceTension = 0.0728;   // gamma_st (N/m)

    double kinematicViscosity() const noexcept {
        return viscosity / std::max(1e-9, density); // nu = mu / rho (m^2/s)
    }
};

// Factory preset lookup for FluidType
FluidProperties getFluidPreset(FluidType type);

// =========================================================================
// 1. 2D Incompressible Navier-Stokes Eulerian Grid Solver
//    du/dt + (u . grad)u = -(1/rho) grad(p) + nu * laplacian(u) + g
//    div(u) = 0
// =========================================================================
class NavierStokes2D {
public:
    NavierStokes2D(int nx = 64, int ny = 48, double domainW = 2.0, double domainH = 1.5);

    void reset();
    void setFluid(const FluidProperties& props) { fluid_ = props; }
    const FluidProperties& getFluid() const noexcept { return fluid_; }
    void setGravity(const Vec3d& g) { gravity_ = g; }

    // Inject inflow velocity or dye/solute concentration at a region
    void setInflowLeft(double velocityX, double dyeConc = 1.0);
    void addForceAndDye(double normX, double normY, double fx, double fy, double dyeAmount, double radius = 0.06);

    // Full Navier-Stokes step: Diffuse -> Project -> Advect -> Project
    void step(double dt);

    int getNx() const noexcept { return nx_; }
    int getNy() const noexcept { return ny_; }
    double getDx() const noexcept { return dx_; }
    double getDy() const noexcept { return dy_; }

    double getU(int i, int j) const;
    double getV(int i, int j) const;
    double getPressure(int i, int j) const;
    double getDye(int i, int j) const;
    double getSpeed(int i, int j) const;
    double computeReynoldsNumber(double charVelocity, double charLength) const;

private:
    int idx(int i, int j) const noexcept { return j * (nx_ + 2) + i; }
    void setBoundary(int b, std::vector<double>& field);
    void linearSolve(int b, std::vector<double>& x, const std::vector<double>& x0, double a, double c, int iters);
    void diffuse(int b, std::vector<double>& x, const std::vector<double>& x0, double diffRate, double dt);
    void advect(int b, std::vector<double>& d, const std::vector<double>& d0,
                const std::vector<double>& u, const std::vector<double>& v, double dt);
    void project(std::vector<double>& u, std::vector<double>& v,
                 std::vector<double>& p, std::vector<double>& div);

    int nx_, ny_;
    double domainW_, domainH_;
    double dx_, dy_;
    FluidProperties fluid_;
    Vec3d gravity_{0.0, 0.0, 0.0};

    bool hasInflowLeft_ = false;
    double inflowVx_ = 0.0;
    double inflowDye_ = 0.0;

    std::vector<double> u_, v_, uPrev_, vPrev_;
    std::vector<double> p_, div_;
    std::vector<double> dye_, dyePrev_;
};

// =========================================================================
// 2. Halliday Ch. 14 Bernoulli, Venturi, Buoyancy & Mixing Tank ODE Solver
// =========================================================================
struct TankMixingState {
    double timeSec          = 0.0;
    double fluidVolumeM3    = 0.378541; // Default 100 gal = 0.378541 m^3
    double fluidHeightM     = 1.0;
    double soluteMassKg     = 0.0;      // Q(t) in kg (or lb)
    double concentration    = 0.0;      // c(t) = Q(t) / V(t)
    double qInRateM3s       = 0.0;      // Volumetric inflow rate r_in (m^3/s)
    double qOutRateM3s      = 0.0;      // Volumetric outflow rate r_out (m^3/s)
    double vOutSpeedMs      = 0.0;      // Exit jet velocity v_out (m/s)
    double reynoldsOrifice  = 0.0;
};

class FluidSystemSolver {
public:
    // Hydrostatic pressure P = P0 + rho * g * h
    static double computeHydrostaticPressure(double pSurface, const FluidProperties& fluid, double depthH);

    // Archimedes buoyant force F_b = rho_fluid * V_submerged * g
    static double computeBuoyantForce(const FluidProperties& fluid, double submergedVolume);

    // Venturi Meter (Continuity + Bernoulli):
    // Given wide area A1, throat area A2, and flow speed v1, returns pressure drop (P1 - P2) in Pa
    static double computeVenturiPressureDrop(const FluidProperties& fluid, double area1, double area2, double v1);
    static double computeVenturiFlowSpeed(const FluidProperties& fluid, double area1, double area2, double deltaP);

    // Viscous-corrected Torricelli efflux speed through an orifice of diameter d at depth h
    static double computeEffluxSpeed(const FluidProperties& fluid, double depthH, double orificeDiameter);

    // Dynamic Mixing & Draining Tank ODEs (RK4):
    // dV/dt = Q_in - Q_out(h),  dQ_solute/dt = Q_in * c_in - Q_out(h) * (Q_solute / V)
    void initTank(double tankAreaM2, double initHeightM, double initSoluteKg,
                  double inletAreaM2, double outletAreaM2, const FluidProperties& fluid);
    void setPipeAreas(double inletAreaM2, double outletAreaM2);
    void setInflowVelocity(double vInMs, double inletSoluteConcKgM3);
    void setAutoMatchOutflow(bool match) { matchInflowToOutflow_ = match; }
    void stepTankRK4(double dt);

    const TankMixingState& getTankState() const noexcept { return tank_; }
    const FluidProperties& getFluid() const noexcept { return fluid_; }
    void setFluid(const FluidProperties& f) { fluid_ = f; }

    // Exact analytical limiting solute Q_L = V * c_in when Q_in == Q_out
    double getAnalyticalLimitingSolute() const;
    double getAnalyticalSoluteAtTime(double tSec, double q0) const;

private:
    FluidProperties fluid_ = getFluidPreset(FluidType::Water);
    TankMixingState tank_;
    double tankArea_      = 0.5;
    double inletArea_     = 0.002;
    double outletArea_    = 0.002;
    double vIn_           = 1.0;
    double cIn_           = 30.0; // kg/m^3 (~0.25 lb/gal)
    bool matchInflowToOutflow_ = true;
};

} // namespace dfsim

