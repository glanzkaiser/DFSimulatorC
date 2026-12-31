// MultiphysicsCoupling.h
#pragma once

#include <vector>
#include <string>
#include "MathTypes.h"
#include "RigidBodyWorld.h"
#include "FluidNavierStokes.h"

namespace dfsim {

// =========================================================================
// 1. Weakly Compressible Smoothed Particle Hydrodynamics (WCSPH) Solver
//    Used for free-surface water fording & milk splashing (FSI + DEM)
// =========================================================================
struct SPHParticle {
    Vec3d pos{0.0, 0.0, 0.0};
    Vec3d vel{0.0, 0.0, 0.0};
    Vec3d force{0.0, 0.0, 0.0};
    double density  = 1000.0;
    double pressure = 0.0;
};

class SPHFluidSolver {
public:
    SPHFluidSolver(double smoothingRadiusH = 0.18, double restDensity = 1000.0);

    void clear();
    void setFluid(const FluidProperties& props);
    void setDomainBounds(const Vec3d& minPt, const Vec3d& maxPt, bool is2D = true);
    void setRampFloor(double startX, double endX, double startY, double endY);
    void setBowlFloor(double centerX, double centerY, double bowlRadius, double bowlDepth, double flexOffsetY = 0.0);

    void spawnBlock(const Vec3d& minPt, const Vec3d& maxPt, double spacing, bool is2D = true);
    void step(double dt);

    // Two-way Fluid-Structure Interaction (FSI) with RigidBodyWorld
    void coupleWithRigidBodies(RigidBodyWorld& world, double particleRadius = 0.06);

    const std::vector<SPHParticle>& getParticles() const noexcept { return particles_; }
    std::vector<SPHParticle>& getParticlesMutable() noexcept { return particles_; }
    double getSmoothingRadius() const noexcept { return h_; }

private:
    double poly6Kernel(double rSq) const;
    Vec3d spikyGrad(const Vec3d& rVec, double r) const;
    double viscosityLaplacian(double r) const;

    double h_ = 0.18;
    double restDensity_ = 1000.0;
    double viscosity_ = 0.015;
    double gasStiffnessK_ = 35.0;
    double particleMass_ = 1.0;
    bool is2D_ = true;

    Vec3d minBounds_{-6.0, -3.0, -1.0};
    Vec3d maxBounds_{ 6.0,  5.0,  1.0};

    bool hasRamp_ = false;
    double rampX0_ = -5.0, rampX1_ = -1.0, rampY0_ = 1.5, rampY1_ = -1.5;

    bool hasBowl_ = false;
    double bowlCx_ = 0.0, bowlCy_ = 0.0, bowlR_ = 2.0, bowlDepth_ = 1.4, bowlFlexY_ = 0.0;

    std::vector<SPHParticle> particles_;
};

// =========================================================================
// 2. Deformable Tire Mesh (ANCF-Inspired Structural Ring + Radial Strain)
// =========================================================================
struct TireNode {
    Vec3d restLocalPos{0.0, 0.0, 0.0};
    Vec3d worldPos{0.0, 0.0, 0.0};
    Vec3d vel{0.0, 0.0, 0.0};
    double radialStrain = 0.0; // eps_r = (r_current - r_rest) / r_rest
};

class DeformableTireMesh {
public:
    DeformableTireMesh(int numCircumferential = 48, int numRadialLayers = 4,
                       double innerRadius = 0.32, double outerRadius = 0.58);

    void reset(const Vec3d& hubCenter);
    void setAxleLoad(double loadNewtons) { axleLoadN_ = loadNewtons; }
    void setInflationPressure(double pressureKPa) { inflationKPa_ = pressureKPa; }
    void setAngularSpeed(double omegaRadSec) { wheelOmega_ = omegaRadSec; }

    void step(double dt, double groundY = -1.0);

    int getNumCircumferential() const noexcept { return nCirc_; }
    int getNumRadialLayers() const noexcept { return nRad_; }
    Vec3d getHubCenter() const noexcept { return hubCenter_; }
    double getMaxTensileStrain() const;
    double getMaxCompressiveStrain() const;
    const std::vector<TireNode>& getNodes() const noexcept { return nodes_; }

private:
    int idx(int c, int r) const noexcept { return r * nCirc_ + (c % nCirc_); }

    int nCirc_ = 48;
    int nRad_  = 4;
    double rInner_ = 0.32;
    double rOuter_ = 0.58;

    Vec3d hubCenter_{0.0, 0.0, 0.0};
    Vec3d hubVel_{0.0, 0.0, 0.0};
    double spinAngle_ = 0.0;
    double wheelOmega_ = -2.5;
    double axleLoadN_ = 4500.0;
    double inflationKPa_ = 240.0;

    std::vector<TireNode> nodes_;
};

// =========================================================================
// 3. Discrete Element Method (DEM) Granular Spheres + Flexible Bowl Coupling
// =========================================================================
struct GranularGrain {
    Vec3d pos{0.0, 0.0, 0.0};
    Vec3d vel{0.0, 0.0, 0.0};
    double radius  = 0.08;
    double density = 550.0; // Cereal < 1000 kg/m^3 floats on milk!
    int colorGroup = 0;     // 0 = Yellow corn puff, 1 = Red berry puff
};

class FlexibleBowlMultiphysics {
public:
    FlexibleBowlMultiphysics();

    void reset(bool is2D = false);
    void spawnCerealBatch(int count, bool is2D = false);
    void step(double dt, bool is2D = false);

    double getBowlCenterY() const noexcept { return bowlBaseY_ - bowlDeflection_; }
    double getBowlDeflection() const noexcept { return bowlDeflection_; }
    double getBowlRadius() const noexcept { return bowlRadius_; }
    double getBowlDepth() const noexcept { return bowlDepth_; }

    SPHFluidSolver& getMilkSPH() noexcept { return milkSph_; }
    const SPHFluidSolver& getMilkSPH() const noexcept { return milkSph_; }
    const std::vector<GranularGrain>& getGrains() const noexcept { return grains_; }

private:
    double bowlBaseY_      = -0.6;
    double bowlRadius_     = 2.1;
    double bowlDepth_      = 1.45;
    double bowlStiffness_  = 1800.0;
    double bowlDeflection_ = 0.0;
    double bowlVelY_       = 0.0;

    SPHFluidSolver milkSph_;
    std::vector<GranularGrain> grains_;
};

} // namespace dfsim

