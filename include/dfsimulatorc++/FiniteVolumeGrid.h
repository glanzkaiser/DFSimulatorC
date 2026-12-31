// FiniteVolumeGrid.h
#pragma once

#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include "MathTypes.h"

namespace dfsim {

enum class FvmPhysicsMode {
    FreeSurfaceWater   = 0, // 2D Shallow-Water FVM: conservative [h, h*u, h*w] with Rusanov/HLL flux
    CompressibleGas    = 1, // 2D/3D Euler FVM: conservative [rho, rho*u, rho*v, rho*w, E] + Ideal Gas EOS
    ThermalConvection  = 2  // 2D/3D Boussinesq FVM: mass + momentum + thermal energy [T] + buoyancy
};

struct FvmCell {
    // Primary conservative & primitive variables
    double rho  = 1.225;  // Density (kg/m^3) or water depth h (m) in FreeSurfaceWater mode
    double u    = 0.0;    // X-velocity (m/s)
    double v    = 0.0;    // Y-velocity (m/s)
    double w    = 0.0;    // Z-velocity (m/s)
    double E    = 0.0;    // Total energy density (J/m^3)
    double p    = 101325.0; // Pressure (Pa)
    double T    = 293.15; // Temperature (K)
    double phi  = 0.0;    // Passive scalar / dye / smoke concentration [0, 1]
    bool   solid = false; // Immersed solid obstacle flag (no-flux wall)
};

class FiniteVolumeGrid {
public:
    // Set nz = 1 for fast 2D planar/heightfield FVM, or nz > 1 for full 3D volumetric FVM
    FiniteVolumeGrid(int nx, int ny, int nz, double sizeX, double sizeY, double sizeZ);

    void setMode(FvmPhysicsMode mode) { mode_ = mode; }
    FvmPhysicsMode getMode() const noexcept { return mode_; }

    void setGasProperties(double gamma = 1.4, double specificGasConstR = 287.05,
                          double thermalConductivity = 0.026, double specificHeatCp = 1005.0);
    void setGravity(const Vec3d& g) { gravity_ = g; }

    void reset(double initRhoOrDepth = 1.0, double initPressure = 101325.0, double initTempK = 293.15);

    // Interactive perturbations (splashes, heat sources, shock diaphragms, obstacles)
    void addWaterSplash(double normX, double normZ, double deltaH, double radius);
    void addThermalSource(double normX, double normY, double normZ, double heatWatts, double dt);
    void addMomentumImpulse(double normX, double normY, double normZ, const Vec3d& impulse, double radius);
    void setSolidObstacle(int i, int j, int k, bool isSolid);

    // CFL-adaptive explicit Finite Volume time step (sub-steps automatically if dt > dt_CFL)
    void step(double dt, double cflNumber = 0.45);

    // Grid & field accessors
    int getNx() const noexcept { return nx_; }
    int getNy() const noexcept { return ny_; }
    int getNz() const noexcept { return nz_; }
    bool is3D() const noexcept { return nz_ > 1; }

    const FvmCell& at(int i, int j, int k = 0) const;
    FvmCell& atMutable(int i, int j, int k = 0);

    // Extracts 2D surface heightfield for Renderer::drawWaterSurface(...)
    std::vector<double> extractWaterHeightfield() const;

    // Global conservation diagnostics (for ImPlot & HUD verification)
    double computeTotalMass() const;
    double computeTotalEnergy() const;
    double computeMaxWaveSpeed() const;

private:
    int idx(int i, int j, int k) const noexcept { return (k * ny_ + j) * nx_ + i; }

    void stepShallowWater2D(double dt);
    void stepCompressibleEuler(double dt);
    void stepThermalConvection(double dt);
    void applyWallBoundaries();

    int nx_, ny_, nz_;
    double lx_, ly_, lz_;
    double dx_, dy_, dz_;

    FvmPhysicsMode mode_ = FvmPhysicsMode::FreeSurfaceWater;
    Vec3d gravity_{0.0, -9.81, 0.0};

    // Thermodynamic & gas constants
    double gamma_  = 1.4;
    double rGas_   = 287.05;
    double kTherm_ = 0.026;
    double cp_     = 1005.0;

    std::vector<FvmCell> cells_;
    std::vector<FvmCell> nextCells_;
};

} // namespace dfsim

