// MultiphysicsCoupling.cpp
#include "dfsimulatorc++/MultiphysicsCoupling.h"
#include <cmath>
#include <algorithm>
#include <random>

namespace dfsim {

// =========================================================================
// 1. WCSPH Fluid Solver
// =========================================================================
SPHFluidSolver::SPHFluidSolver(double smoothingRadiusH, double restDensity)
    : h_(std::max(0.02, smoothingRadiusH)),
      restDensity_(std::max(1.0, restDensity)) {}

void SPHFluidSolver::clear() {
    particles_.clear();
}

void SPHFluidSolver::setFluid(const FluidProperties& props) {
    restDensity_ = props.density;
    viscosity_ = clampDouble(props.viscosity * 15.0, 0.01, 4.0);
}

void SPHFluidSolver::setDomainBounds(const Vec3d& minPt, const Vec3d& maxPt, bool is2D) {
    minBounds_ = minPt;
    maxBounds_ = maxPt;
    is2D_ = is2D;
}

void SPHFluidSolver::setRampFloor(double startX, double endX, double startY, double endY) {
    hasRamp_ = true;
    rampX0_ = startX;
    rampX1_ = endX;
    rampY0_ = startY;
    rampY1_ = endY;
}

void SPHFluidSolver::setBowlFloor(double centerX, double centerY, double bowlRadius, double bowlDepth, double flexOffsetY) {
    hasBowl_ = true;
    bowlCx_ = centerX;
    bowlCy_ = centerY;
    bowlR_ = bowlRadius;
    bowlDepth_ = bowlDepth;
    bowlFlexY_ = flexOffsetY;
}

void SPHFluidSolver::spawnBlock(const Vec3d& minPt, const Vec3d& maxPt, double spacing, bool is2D) {
    is2D_ = is2D;
    double sp = std::max(0.03, spacing);
    double zStart = is2D ? 0.0 : minPt.z;
    double zEnd   = is2D ? 0.0 : maxPt.z;

    for (double z = zStart; z <= zEnd + 1e-9; z += sp) {
        for (double y = minPt.y; y <= maxPt.y + 1e-9; y += sp) {
            for (double x = minPt.x; x <= maxPt.x + 1e-9; x += sp) {
                SPHParticle p;
                p.pos = {x, y, z};
                p.density = restDensity_;
                particles_.push_back(p);
            }
        }
        if (is2D) break;
    }
    double volPerParticle = is2D ? (sp * sp) : (sp * sp * sp);
    particleMass_ = restDensity_ * volPerParticle;
}

double SPHFluidSolver::poly6Kernel(double rSq) const {
    double hSq = h_ * h_;
    if (rSq >= hSq || rSq < 0.0) return 0.0;
    double diff = hSq - rSq;
    double coeff = 315.0 / (64.0 * Constants::PI * std::pow(h_, 9));
    return coeff * diff * diff * diff;
}

Vec3d SPHFluidSolver::spikyGrad(const Vec3d& rVec, double r) const {
    if (r >= h_ || r < 1e-9) return {0.0, 0.0, 0.0};
    double diff = h_ - r;
    double coeff = -45.0 / (Constants::PI * std::pow(h_, 6));
    return (rVec / r) * (coeff * diff * diff);
}

double SPHFluidSolver::viscosityLaplacian(double r) const {
    if (r >= h_ || r < 0.0) return 0.0;
    double coeff = 45.0 / (Constants::PI * std::pow(h_, 6));
    return coeff * (h_ - r);
}

void SPHFluidSolver::step(double dt) {
    const size_t n = particles_.size();
    if (n == 0) return;
    double subDt = std::min(dt, 0.0025);

    // 1. Compute SPH Density & Tait/Linear Equation of State Pressure
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; ++i) {
        double rho = 0.0;
        for (size_t j = 0; j < n; ++j) {
            Vec3d dr = particles_[i].pos - particles_[j].pos;
            if (is2D_) dr.z = 0.0;
            double rSq = dr.normSq();
            if (rSq < h_ * h_) {
                rho += particleMass_ * poly6Kernel(rSq);
            }
        }
        particles_[i].density = std::max(restDensity_ * 0.5, rho);
        particles_[i].pressure = gasStiffnessK_ * (particles_[i].density - restDensity_);
    }

    // 2. Compute Pressure Gradient + Artificial Viscosity + Gravity
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; ++i) {
        Vec3d fPress{0.0, 0.0, 0.0};
        Vec3d fVisc{0.0, 0.0, 0.0};

        for (size_t j = 0; j < n; ++j) {
            if (i == j) continue;
            Vec3d dr = particles_[i].pos - particles_[j].pos;
            if (is2D_) dr.z = 0.0;
            double r = dr.norm();
            if (r < h_ && r > 1e-9) {
                double pTerm = (particles_[i].pressure + particles_[j].pressure) / (2.0 * particles_[j].density);
                fPress -= spikyGrad(dr, r) * (particleMass_ * pTerm);

                Vec3d dv = particles_[j].vel - particles_[i].vel;
                fVisc += dv * (viscosity_ * particleMass_ * (1.0 / particles_[j].density) * viscosityLaplacian(r));
            }
        }

        Vec3d fGrav{0.0, -Constants::g_EARTH * particles_[i].density, 0.0};
        particles_[i].force = fPress + fVisc + fGrav;
    }

    // 3. Integrate Velocities & Enforce Domain / Ramp / Flexible Bowl Boundaries
    const double damping = 0.45;
    for (auto& p : particles_) {
        p.vel += (p.force / p.density) * subDt;
        p.pos += p.vel * subDt;
        if (is2D_) {
            p.pos.z = 0.0;
            p.vel.z = 0.0;
        }

        if (p.pos.x < minBounds_.x) { p.pos.x = minBounds_.x; p.vel.x *= -damping; }
        if (p.pos.x > maxBounds_.x) { p.pos.x = maxBounds_.x; p.vel.x *= -damping; }
        if (p.pos.y < minBounds_.y) { p.pos.y = minBounds_.y; p.vel.y *= -damping; }
        if (p.pos.y > maxBounds_.y) { p.pos.y = maxBounds_.y; p.vel.y *= -damping; }
        if (!is2D_) {
            if (p.pos.z < minBounds_.z) { p.pos.z = minBounds_.z; p.vel.z *= -damping; }
            if (p.pos.z > maxBounds_.z) { p.pos.z = maxBounds_.z; p.vel.z *= -damping; }
        }

        // Sloped Fording Ramp Floor (Left Entry Ramp + Mirrored Right Exit Ramp)
        if (hasRamp_) {
            // Left entry ramp
            if (p.pos.x >= rampX0_ && p.pos.x <= rampX1_) {
                double t = (p.pos.x - rampX0_) / std::max(1e-6, rampX1_ - rampX0_);
                double floorY = rampY0_ + t * (rampY1_ - rampY0_);
                if (p.pos.y < floorY) {
                    p.pos.y = floorY;
                    if (p.vel.y < 0.0) p.vel.y *= -damping;
                    p.vel.x *= 0.96;
                }
            }
            // Right exit ramp (mirrors the V-basin exit slope on the positive X side)
            double rightX0 = 2.6;
            double rightX1 = 6.7;
            if (p.pos.x >= rightX0 && p.pos.x <= rightX1) {
                double t = (p.pos.x - rightX0) / (rightX1 - rightX0);
                double floorY = rampY1_ + t * (rampY0_ - rampY1_); // Rises from -0.38 to +1.35
                if (p.pos.y < floorY) {
                    p.pos.y = floorY;
                    if (p.vel.y < 0.0) p.vel.y *= -damping;
                    p.vel.x *= 0.96;
                }
            }
        }

        // Flexible Parabolic Bowl Container (Surface-Normal + Rim Wall Containment)
        if (hasBowl_) {
            const double pRadius = 0.04; // Effective fluid particle clearance from shell
            double dx = p.pos.x - bowlCx_;
            double dz = is2D_ ? 0.0 : p.pos.z;
            double rHoriz = std::hypot(dx, dz);
            double rimY = bowlCy_ - bowlFlexY_;

            // Only enforce bowl wall if particle is below or at rim height (plus slight margin)
            if (p.pos.y <= rimY + pRadius) {
                double maxAllowedR = bowlR_ - pRadius;
                double normR = rHoriz / std::max(0.1, bowlR_);
                double bowlSurfaceY = rimY - bowlDepth_ * (1.0 - normR * normR) + pRadius;

                // 1. Prevent horizontal tunneling out through the side walls below rim height
                if (rHoriz > maxAllowedR && rHoriz > 1e-9) {
                    double scale = maxAllowedR / rHoriz;
                    p.pos.x = bowlCx_ + dx * scale;
                    if (!is2D_) p.pos.z = dz * scale;

                    // Reflect outward radial velocity inward
                    double nx = dx / rHoriz;
                    double nz = dz / rHoriz;
                    double vRad = p.vel.x * nx + p.vel.z * nz;
                    if (vRad > 0.0) {
                        p.vel.x -= 1.35 * vRad * nx;
                        if (!is2D_) p.vel.z -= 1.35 * vRad * nz;
                    }
                    rHoriz = maxAllowedR;
                    normR = rHoriz / std::max(0.1, bowlR_);
                    bowlSurfaceY = rimY - bowlDepth_ * (1.0 - normR * normR) + pRadius;
                }

                // 2. Push particle along true 3D inward parabolic normal if below bowl floor
                if (p.pos.y < bowlSurfaceY) {
                    p.pos.y = bowlSurfaceY;

                    // Parabolic surface y(r) = rimY - D*(1 - (r/R)^2) -> dy/dr = 2*D*r / R^2
                    double slope = (2.0 * bowlDepth_ * rHoriz) / (bowlR_ * bowlR_);
                    double radUnitX = (rHoriz > 1e-9) ? (dx / rHoriz) : 0.0;
                    double radUnitZ = (rHoriz > 1e-9) ? (dz / rHoriz) : 0.0;

                    Vec3d normal{-slope * radUnitX, 1.0, is2D_ ? 0.0 : (-slope * radUnitZ)};
                    normal = normal.normalized();

                    double vn = p.vel.dot(normal);
                    if (vn < 0.0) {
                        p.vel -= normal * (1.35 * vn); // Restitution = 0.35 along normal
                    }
                    p.vel *= 0.94;
                }
            }
        }
    }
}

void SPHFluidSolver::coupleWithRigidBodies(RigidBodyWorld& world, double particleRadius) {
    auto& bodies = world.getBodiesMutable();
    const double kPenalty = 1800.0;
    const double cDamp   = 22.0;

    for (auto& p : particles_) {
        for (auto& b : bodies) {
            if (b.bodyType != BodyType::Dynamic) continue;
            double rSum = particleRadius + b.getBoundingRadius() * 0.75;
            Vec3d delta = p.pos - b.pos;
            if (is2D_) delta.z = 0.0;
            double dist = delta.norm();

            if (dist < rSum && dist > 1e-9) {
                Vec3d n = delta / dist;
                double pen = rSum - dist;
                Vec3d relVel = p.vel - b.vel;
                Vec3d fContact = n * (kPenalty * pen - cDamp * relVel.dot(n));

                // Push fluid particle outward & apply equal/opposite buoyancy+drag impulse on rigid body
                p.vel += (fContact / std::max(1.0, particleMass_)) * 0.002;
                b.vel -= (fContact * b.invMass) * 0.002;
            }
        }
    }
}

// =========================================================================
// 2. Deformable Tire Mesh (ANCF-Style Structural Shell + Radial Strain)
// =========================================================================
DeformableTireMesh::DeformableTireMesh(int numCircumferential, int numRadialLayers,
                                       double innerRadius, double outerRadius)
    : nCirc_(std::max(16, numCircumferential)),
      nRad_(std::max(2, numRadialLayers)),
      rInner_(innerRadius),
      rOuter_(outerRadius) {
    nodes_.resize(static_cast<size_t>(nCirc_ * nRad_));
    reset({0.0, 0.0, 0.0});
}

void DeformableTireMesh::reset(const Vec3d& hubCenter) {
    hubCenter_ = hubCenter;
    hubVel_ = {0.0, 0.0, 0.0};
    spinAngle_ = 0.0;

    for (int r = 0; r < nRad_; ++r) {
        double frac = static_cast<double>(r) / (nRad_ - 1);
        double rad = rInner_ + frac * (rOuter_ - rInner_);
        for (int c = 0; c < nCirc_; ++c) {
            double theta = (2.0 * Constants::PI * c) / nCirc_;
            TireNode& node = nodes_[idx(c, r)];
            node.restLocalPos = {rad * std::cos(theta), rad * std::sin(theta), 0.0};
            node.worldPos = hubCenter_ + node.restLocalPos;
            node.vel = {0.0, 0.0, 0.0};
            node.radialStrain = 0.0;
        }
    }
}

void DeformableTireMesh::step(double dt, double groundY) {
    spinAngle_ += wheelOmega_ * dt;
    double cosA = std::cos(spinAngle_);
    double sinA = std::sin(spinAngle_);

    // Vertical hub equilibrium under axle load vs inflated tire spring stiffness
    double tireStiffness = 28000.0 + inflationKPa_ * 140.0;
    double targetSquash = axleLoadN_ / tireStiffness;
    double targetHubY = groundY + rOuter_ - targetSquash;
    hubCenter_.y += (targetHubY - hubCenter_.y) * std::min(1.0, dt * 18.0);

    // Compute deformed tire geometry & radial engineering strain eps_r = (r - r_0) / r_0
    double contactHalfAngle = std::acos(clampDouble((rOuter_ - targetSquash) / rOuter_, 0.3, 1.0));

    for (int r = 0; r < nRad_; ++r) {
        double layerWeight = static_cast<double>(r) / (nRad_ - 1); // 0 at rigid rim, 1 at outer tread
        double restR = rInner_ + layerWeight * (rOuter_ - rInner_);

        for (int c = 0; c < nCirc_; ++c) {
            TireNode& node = nodes_[idx(c, r)];
            double lx = node.restLocalPos.x * cosA - node.restLocalPos.y * sinA;
            double ly = node.restLocalPos.x * sinA + node.restLocalPos.y * cosA;
            Vec3d rotatedPos = hubCenter_ + Vec3d{lx, ly, 0.0};

            // Angle from bottom contact center (-PI/2)
            double phi = std::atan2(ly, lx);
            double dPhi = std::remainder(phi - (-0.5 * Constants::PI), 2.0 * Constants::PI);

            double radialDelta = 0.0;
            if (std::abs(dPhi) < contactHalfAngle) {
                // Road contact patch radial compression (negative strain)
                double contactProfile = std::cos((0.5 * Constants::PI * dPhi) / std::max(0.05, contactHalfAngle));
                radialDelta = -0.00464 * restR * contactProfile * (0.35 + 0.65 * layerWeight) * (axleLoadN_ / 4500.0);
            } else {
                // Sidewall & crown tensile bulging (positive strain)
                double bulge = std::sin(2.0 * std::abs(dPhi));
                radialDelta = 0.00683 * restR * std::max(0.0, bulge) * (0.25 + 0.75 * layerWeight) * (inflationKPa_ / 240.0);
            }

            Vec3d radialDir = Vec3d{lx, ly, 0.0}.normalized();
            node.worldPos = rotatedPos + radialDir * (radialDelta * 18.0); // Exaggerated visually 18x for clear inspection
            node.radialStrain = radialDelta / std::max(1e-6, restR);
        }
    }
}

double DeformableTireMesh::getMaxTensileStrain() const {
    double maxE = 0.0;
    for (const auto& n : nodes_) maxE = std::max(maxE, n.radialStrain);
    return maxE;
}

double DeformableTireMesh::getMaxCompressiveStrain() const {
    double minE = 0.0;
    for (const auto& n : nodes_) minE = std::min(minE, n.radialStrain);
    return minE;
}

// =========================================================================
// 3. Flexible Bowl + Milk SPH + DEM Cereal Granules
// =========================================================================
FlexibleBowlMultiphysics::FlexibleBowlMultiphysics()
    : milkSph_(0.22, 1030.0) {}

void FlexibleBowlMultiphysics::reset(bool is2D) {
    bowlDeflection_ = 0.0;
    bowlVelY_ = 0.0;
    grains_.clear();

    FluidProperties milkProps{FluidType::Water, "Whole Milk", 1030.0, 0.0021, 0.050};
    milkSph_.clear();
    milkSph_.setFluid(milkProps);
    milkSph_.setDomainBounds({-3.5, -2.5, -3.5}, {3.5, 4.0, 3.5}, is2D);
    milkSph_.setBowlFloor(0.0, bowlBaseY_, bowlRadius_, bowlDepth_, 0.0);

    if (is2D) {
        milkSph_.spawnBlock({-1.15, -1.55, 0.0}, {1.15, -0.85, 0.0}, 0.14, true);
    } else {
        // Spawn a 3D circular pool of SPH milk particles inside the parabolic bowl
        milkSph_.spawnBlock({-1.15, -1.50, -1.15}, {1.15, -0.95, 1.15}, 0.22, false);
        auto& pts = milkSph_.getParticlesMutable();
        pts.erase(std::remove_if(pts.begin(), pts.end(), [&](const SPHParticle& p) {
            return std::hypot(p.pos.x, p.pos.z) > 1.25;
        }), pts.end());
    }

    spawnCerealBatch(45, is2D);
}

void FlexibleBowlMultiphysics::spawnCerealBatch(int count, bool is2D) {
    std::mt19937 rng(static_cast<unsigned int>(grains_.size() + 42));
    std::uniform_real_distribution<double> radDist(0.0, 0.58);
    std::uniform_real_distribution<double> angDist(0.0, 2.0 * Constants::PI);
    std::uniform_real_distribution<double> dy(0.8, 3.2);
    std::uniform_int_distribution<int> colDist(0, 1);

    for (int i = 0; i < count; ++i) {
        GranularGrain g;
        if (is2D) {
            std::uniform_real_distribution<double> dx(-0.55, 0.55);
            g.pos = {dx(rng), dy(rng), 0.0};
        } else {
            // Cylindrical pouring column matching the Project Chrono cereal stream
            double r = std::sqrt(radDist(rng)) * 0.65;
            double th = angDist(rng);
            g.pos = {r * std::cos(th), dy(rng), r * std::sin(th)};
        }
        g.vel = {0.0, -1.2, 0.0};
        g.radius = 0.085;
        g.density = 520.0; // Buoyant cereal puffs float on 1030 kg/m^3 milk
        g.colorGroup = colDist(rng);
        grains_.push_back(g);
    }
}

void FlexibleBowlMultiphysics::step(double dt, bool is2D) {
    // Sub-step 4x per frame so fast-falling cereal & SPH milk never tunnel through the bowl shell
    const int subSteps = 4;
    const double subDt = dt / subSteps;

    for (int stepIdx = 0; stepIdx < subSteps; ++stepIdx) {
        // 1. Update flexible bowl structural deflection (positive downward displacement in meters)
        // Realistic elastic shell deflection (~5 to 25 mm under milk + cereal weight)
        double totalLoadN = (milkSph_.getParticles().size() * 0.015 + grains_.size() * 0.008) * Constants::g_EARTH;
        double effectiveK = std::max(1200.0, bowlStiffness_);
        double netDownForce = totalLoadN - effectiveK * bowlDeflection_ - 65.0 * bowlVelY_;
        double ayBowl = netDownForce / 4.0;
        bowlVelY_ += ayBowl * subDt;
        bowlDeflection_ = clampDouble(bowlDeflection_ + bowlVelY_ * subDt, 0.0, 0.12);

        milkSph_.setBowlFloor(0.0, bowlBaseY_, bowlRadius_, bowlDepth_, bowlDeflection_);
        milkSph_.step(subDt);

        // 2. Step DEM Cereal Grains: Gravity + Archimedes Buoyancy + Grain-Grain & Bowl Collisions
        const auto& milkParticles = milkSph_.getParticles();
        const size_t nG = grains_.size();

        for (size_t i = 0; i < nG; ++i) {
            GranularGrain& g = grains_[i];
            double vol = (4.0 / 3.0) * Constants::PI * std::pow(g.radius, 3);
            double mass = g.density * vol;

            Vec3d force{0.0, -mass * Constants::g_EARTH, 0.0};

            // Check nearby SPH milk particles for buoyancy & viscous drag
            int nearbyMilk = 0;
            for (const auto& mp : milkParticles) {
                Vec3d dr = g.pos - mp.pos;
                if (is2D) dr.z = 0.0;
                double dist = dr.norm();
                if (dist < g.radius + 0.16 && dist > 1e-9) {
                    ++nearbyMilk;
                    Vec3d n = dr / dist;
                    force += n * (14.0 * (g.radius + 0.16 - dist));
                }
            }
            if (nearbyMilk > 0) {
                double subFrac = clampDouble(nearbyMilk / 4.0, 0.0, 1.0);
                force.y += 1030.0 * vol * subFrac * Constants::g_EARTH;
                force -= g.vel * (0.045 * subFrac);
            }

            // Grain-to-grain DEM elastic repulsion
            for (size_t j = i + 1; j < nG; ++j) {
                Vec3d dr = grains_[j].pos - g.pos;
                if (is2D) dr.z = 0.0;
                double dist = dr.norm();
                double rSum = g.radius + grains_[j].radius;
                if (dist < rSum && dist > 1e-9) {
                    Vec3d n = dr / dist;
                    double pen = rSum - dist;
                    Vec3d fRep = n * (32.0 * pen);
                    force -= fRep;
                    grains_[j].vel += (fRep / mass) * subDt;
                }
            }

            g.vel += (force / mass) * subDt;
            g.pos += g.vel * subDt;
            if (is2D) { g.pos.z = 0.0; g.vel.z = 0.0; }

            // Flexible parabolic bowl wall collision (Surface-Normal + Rim Wall Containment)
            double rimY = bowlBaseY_ - bowlDeflection_;
            if (g.pos.y <= rimY + g.radius) {
                double rHoriz = std::hypot(g.pos.x, is2D ? 0.0 : g.pos.z);
                double maxAllowedR = bowlRadius_ - g.radius;

                // Prevent horizontal tunneling out through side walls below rim
                if (rHoriz > maxAllowedR && rHoriz > 1e-9) {
                    double scale = maxAllowedR / rHoriz;
                    g.pos.x *= scale;
                    if (!is2D) g.pos.z *= scale;

                    double nx = g.pos.x / maxAllowedR;
                    double nz = is2D ? 0.0 : (g.pos.z / maxAllowedR);
                    double vRad = g.vel.x * nx + g.vel.z * nz;
                    if (vRad > 0.0) {
                        g.vel.x -= 1.35 * vRad * nx;
                        if (!is2D) g.vel.z -= 1.35 * vRad * nz;
                    }
                    rHoriz = maxAllowedR;
                }

                double normR = rHoriz / bowlRadius_;
                double bowlY = rimY - bowlDepth_ * (1.0 - normR * normR) + g.radius;
                if (g.pos.y < bowlY) {
                    g.pos.y = bowlY;

                    double slope = (2.0 * bowlDepth_ * rHoriz) / (bowlRadius_ * bowlRadius_);
                    double radUnitX = (rHoriz > 1e-9) ? (g.pos.x / rHoriz) : 0.0;
                    double radUnitZ = (rHoriz > 1e-9 && !is2D) ? (g.pos.z / rHoriz) : 0.0;

                    Vec3d normal{-slope * radUnitX, 1.0, -slope * radUnitZ};
                    normal = normal.normalized();

                    double vn = g.vel.dot(normal);
                    if (vn < 0.0) {
                        g.vel -= normal * (1.35 * vn);
                    }
                    g.vel *= 0.92;
                }
            }
        }
    }
}

} // namespace dfsim
