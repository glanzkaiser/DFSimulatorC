#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <random>
#include <cstdio>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/FiniteVolumeGrid.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

enum class TsunamiTriggerType {
    MegathrustEarthquake = 0,
    SubmarineLandslide   = 1,
    VolcanicCalderaBlast = 2
};

enum class SeawallType {
    CurvedConcrete        = 0,
    SteppedCurvedConcrete = 1,
    GabionSeawall         = 2,
    RubbleMoundSeawall    = 3
};

struct CoastalBuilding {
    double xNorm;
    double zWorld;
    double halfW;
    double halfH;
    double halfD;
    double yieldForceN;
    double peakForceN;
    bool destroyed;
};

struct DebrisFragment {
    dfsim::Vec3d pos;
    dfsim::Vec3d vel;
    double halfSize;
    double angle;
    double angVel;
    Color4 color;
};

class TsunamiSimulationChapter : public ChapterBase {
public:
    TsunamiSimulationChapter()
        : fvmOceanGrid_(80, 1, 24, 12.0, 1.0, 4.0) {
        fvmOceanGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Tsunami Hydrodynamics: Seawall Attenuation, Run-Up & Structural Impact";
    }

    std::string getChapterHeading() const override {
        return "Geophysical Fluid Dynamics : Tsunami Wave Power, Seawall Attenuation & Coastal Inundation";
    }

    void reset() override {
        tHist_.clear();
        offshorePowerHist_.clear();
        villagePowerHist_.clear();
        coastalRunupHist_.clear();
        debris_.clear();

        // Initialize 2D Shallow-Water FVM ocean basin (80 x 1 x 24 = 1,920 cells, lightweight for older CPUs)
        fvmOceanGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        fvmOceanGrid_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});
        fvmOceanGrid_.reset(1.0, 101325.0, 288.15);

        initialMass_ = fvmOceanGrid_.computeTotalMass();

        int nx = fvmOceanGrid_.getNx();
        int nz = fvmOceanGrid_.getNz();
        bathymetry_.resize(static_cast<size_t>(nx * nz));
        for (int k = 0; k < nz; ++k) {
            for (int i = 0; i < nx; ++i) {
                double xNorm = static_cast<double>(i) / (nx - 1);
                bathymetry_[k * nx + i] = computeSeabedElevation(xNorm);
            }
        }

        // Seed 140 underwater water-column tracer particles
        std::mt19937 rng(2026);
        std::uniform_real_distribution<double> dx(0.2, 10.2);
        std::uniform_real_distribution<double> dz(-1.6, 1.6);
        std::uniform_real_distribution<double> dFrac(0.15, 0.90);
        tracers_.resize(140);
        for (auto& p : tracers_) {
            double x = dx(rng);
            double bed = computeSeabedElevation(x / 12.0);
            double y = bed + dFrac(rng) * (0.20 - bed);
            p = {x, y, dz(rng)};
        }

        seawallBreached_ = false;
        seawallPeakForceN_ = 0.0;
        buildCoastalVillage();
        triggerTsunamiSource();
    }

    void buildCoastalVillage() {
        const double baseYield[3] = {1800.0, 4200.0, 8500.0};
        double yForce = baseYield[std::clamp(buildingMaterialIdx_, 0, 2)];

        buildings_.clear();
        // Front-row beachfront houses (xNorm = 0.885) & second-row inland buildings (xNorm = 0.950)
        buildings_.push_back({0.885, -1.15, 0.16, 0.16, 0.22, yForce * 0.90, 0.0, false});
        buildings_.push_back({0.885,  0.00, 0.18, 0.20, 0.24, yForce * 1.00, 0.0, false});
        buildings_.push_back({0.885,  1.15, 0.16, 0.16, 0.22, yForce * 0.90, 0.0, false});

        buildings_.push_back({0.950, -0.75, 0.20, 0.26, 0.26, yForce * 1.25, 0.0, false});
        buildings_.push_back({0.950,  0.75, 0.20, 0.28, 0.26, yForce * 1.30, 0.0, false});
    }

    void triggerTsunamiSource() {
        double amp = dfsim::clampDouble(0.15 * (quakeMagnitude_ - 6.5), 0.10, 0.48);

        if (triggerType_ == TsunamiTriggerType::MegathrustEarthquake) {
            fvmOceanGrid_.addWaterSplash(0.16, 0.50, amp, 0.85);
            fvmOceanGrid_.addMomentumImpulse(0.20, 0.50, 0.50, {amp * 1.8, 0.0, 0.0}, 0.80);
        } else if (triggerType_ == TsunamiTriggerType::SubmarineLandslide) {
            fvmOceanGrid_.addWaterSplash(0.44, 0.50, -amp * 0.85, 0.65);
            fvmOceanGrid_.addWaterSplash(0.54, 0.50,  amp * 0.95, 0.65);
            fvmOceanGrid_.addMomentumImpulse(0.50, 0.50, 0.50, {amp * 2.2, 0.0, 0.0}, 0.70);
        } else {
            fvmOceanGrid_.addWaterSplash(0.30, 0.50, amp * 1.15, 0.50);
        }
    }

    void shatterStructure(double wx, double groundY, double zCenter, double hw, double hh, double hd,
                          double surgeVelX, double surgeVelZ, Color4 fragCol, int count = 14) {
        std::mt19937 rng(static_cast<unsigned int>(simTime_ * 1000.0 + zCenter * 100.0));
        std::uniform_real_distribution<double> jx(-hw, hw);
        std::uniform_real_distribution<double> jy(0.02, 2.0 * hh);
        std::uniform_real_distribution<double> jz(-hd, hd);
        std::uniform_real_distribution<double> vUp(1.2, 3.6);
        std::uniform_real_distribution<double> spin(-6.0, 6.0);

        for (int n = 0; n < count; ++n) {
            DebrisFragment frag;
            frag.pos = {wx + jx(rng), groundY + jy(rng), zCenter + jz(rng)};
            frag.vel = {std::max(0.8, surgeVelX * 1.4) + 0.6 * jx(rng), vUp(rng), surgeVelZ + 0.8 * jz(rng)};
            frag.halfSize = 0.045 + 0.02 * (n % 3);
            frag.angle = spin(rng);
            frag.angVel = spin(rng);
            frag.color = fragCol;
            debris_.push_back(frag);
        }
    }

    void stepPhysics(double dt) override {
        // 1. Advance 2D Rusanov Shallow-Water FVM PDE solver (CFL < 0.45)
        fvmOceanGrid_.step(dt, 0.45);

        int nx = fvmOceanGrid_.getNx();
        int nz = fvmOceanGrid_.getNz();
        int midZ = nz / 2;

        const double rhoSea = 1025.0;
        const double g = dfsim::Constants::g_EARTH;

        // Seawall parameters at xNorm = 0.835 (just seaward of the village)
        constexpr double kWallXNorm = 0.835;
        int wallIdxI = static_cast<int>(kWallXNorm * (nx - 1));
        double wallHeight = getSeawallHeight();
        double wallReflect = getSeawallReflectionCoeff();
        double wallDissipate = getSeawallDissipationCoeff();
        double wallYieldN = getSeawallYieldForceN();

        // 2. Apply Seawall Wave Reflection, Porous Dissipation & Overtopping at xNorm = 0.835
        if (enableSeawall_ && !seawallBreached_) {
            double wallBaseY = computeSeabedElevation(kWallXNorm);
            double wallCrestY = wallBaseY + wallHeight;
            double maxWallImpactN = 0.0;

            for (int k = 0; k < nz; ++k) {
                auto& cWall = fvmOceanGrid_.atMutable(wallIdxI, 0, k);
                auto& cSea  = fvmOceanGrid_.atMutable(std::max(0, wallIdxI - 1), 0, k);

                double depth = std::max(0.22, 0.20 - wallBaseY);
                double etaShoaled = (cWall.rho - 1.0) * 1.8 * std::pow(2.2 / depth, 0.32);
                double surfY = 0.20 + etaShoaled;

                if (cWall.u > 0.0 && surfY > wallBaseY) {
                    double hOnWall = std::min(wallHeight, surfY - wallBaseY);
                    double overtopRatio = dfsim::clampDouble((surfY - wallCrestY) / std::max(0.05, wallHeight), 0.0, 1.0);

                    // Dynamic force per unit width integrated across tank width (4.0 m)
                    double uImpact = std::abs(cWall.u) * 2.2 + std::sqrt(g * hOnWall);
                    double fWall = (0.5 * 2.0 * rhoSea * uImpact * uImpact * hOnWall
                                  + 0.5 * rhoSea * g * hOnWall * hOnWall) * (4.0 / nz);
                    maxWallImpactN += fWall;

                    // Attenuate transmitted velocity; reflect portion back seaward
                    double transmitFactor = overtopRatio + (1.0 - overtopRatio) * (1.0 - wallReflect - wallDissipate);
                    transmitFactor = dfsim::clampDouble(transmitFactor, 0.05, 0.95);

                    cSea.u -= cWall.u * wallReflect * 0.65;
                    cWall.u *= transmitFactor;
                    cWall.w *= (1.0 - wallDissipate * 0.5);
                }
            }

            seawallPeakForceN_ = std::max(seawallPeakForceN_, maxWallImpactN);
            if (maxWallImpactN >= wallYieldN) {
                seawallBreached_ = true;
                double wx = -6.0 + kWallXNorm * 12.0;
                double groundY = computeSeabedElevation(kWallXNorm);
                for (double zSeg : {-1.2, 0.0, 1.2}) {
                    shatterStructure(wx, groundY, zSeg, 0.14, 0.5 * wallHeight, 0.55,
                                     1.8, 0.0, {0.62f, 0.64f, 0.68f, 1.0f}, 8);
                }
            }
        }

        // 3. Measure Pre-Seawall (Offshore/Shelf) vs Post-Seawall (Village) Wave Power & Run-Up
        double maxSeawardPowerKW = 0.0;
        double maxVillagePowerKW = 0.0;
        double maxCoastalRunup   = 0.0;

        for (int k = 0; k < nz; ++k) {
            for (int i = 0; i < nx; ++i) {
                double xNorm = static_cast<double>(i) / (nx - 1);
                double bedY = bathymetry_[k * nx + i];
                double depth = std::max(0.22, 0.20 - bedY);
                auto& cell = fvmOceanGrid_.atMutable(i, 0, k);

                if (xNorm > 0.78) {
                    double shoreDrag = dfsim::clampDouble(1.0 - 0.28 * (xNorm - 0.78) * dt * 60.0, 0.92, 0.998);
                    cell.u *= shoreDrag;
                    cell.w *= shoreDrag;
                }

                double etaFvm = (cell.rho - 1.0) * 1.8;
                double shoalingGain = std::pow(2.2 / depth, 0.32);
                double etaShoaled = etaFvm * shoalingGain;
                double cWave = std::sqrt(g * std::max(0.05, depth + etaShoaled));
                double speed = std::hypot(cell.u, cell.w);

                // Hydrodynamic Wave Power Flux per meter crest width (kW/m)
                double powerKW = (0.5 * rhoSea * g * (etaShoaled * etaShoaled) * cWave
                                + 0.5 * rhoSea * std::max(0.05, depth + etaShoaled) * (speed * speed * speed)) * 1e-3;

                if (xNorm >= 0.65 && xNorm < kWallXNorm) {
                    maxSeawardPowerKW = std::max(maxSeawardPowerKW, powerKW);
                } else if (xNorm > kWallXNorm) {
                    maxVillagePowerKW = std::max(maxVillagePowerKW, powerKW);
                }

                if (k == midZ && xNorm > kWallXNorm) {
                    maxCoastalRunup = std::max(maxCoastalRunup, etaShoaled);
                }
            }
        }

        // 4. Evaluate Hydrodynamic Impact Force on Coastal Buildings & Shatter on Structural Failure
        for (auto& b : buildings_) {
            if (b.destroyed) continue;

            int bi = std::clamp(static_cast<int>(b.xNorm * (nx - 1)), 0, nx - 1);
            int bk = std::clamp(static_cast<int>(((b.zWorld + 2.0) / 4.0) * (nz - 1)), 0, nz - 1);
            const auto& cell = fvmOceanGrid_.at(bi, 0, bk);

            double groundY = computeSeabedElevation(b.xNorm);
            double depth = std::max(0.22, 0.20 - groundY);
            double etaShoaled = (cell.rho - 1.0) * 1.8 * std::pow(2.2 / depth, 0.32);
            double waterSurfY = 0.20 + etaShoaled;

            double inundDepth = dfsim::clampDouble(waterSurfY - groundY, 0.0, 2.0 * b.halfH);
            if (inundDepth > 0.01) {
                double uImpact = std::max(0.25, std::abs(cell.u) * 2.4 + std::sqrt(g * inundDepth));
                double widthZ = 2.0 * b.halfD;

                constexpr double kDragCoeff = 2.0; // FEMA P-646 rectangular structure drag
                double fDrag = 0.5 * kDragCoeff * rhoSea * (uImpact * uImpact) * (inundDepth * widthZ);
                double fHydrostatic = 0.5 * rhoSea * g * (inundDepth * inundDepth) * widthZ;
                double totalImpactN = fDrag + fHydrostatic;

                b.peakForceN = std::max(b.peakForceN, totalImpactN);
                if (totalImpactN >= b.yieldForceN) {
                    b.destroyed = true;
                    double wx = -6.0 + b.xNorm * 12.0;
                    Color4 fragCol = (buildingMaterialIdx_ == 0)
                        ? Color4{0.78f, 0.54f, 0.30f, 1.0f}
                        : Color4{0.76f, 0.78f, 0.82f, 1.0f};
                    shatterStructure(wx, groundY, b.zWorld, b.halfW, b.halfH, b.halfD,
                                     uImpact * 0.65, cell.w, fragCol, 14);
                }
            }
        }

        // 5. Advance Shattered Debris Fragments
        for (auto& frag : debris_) {
            frag.vel.y -= g * dt;
            frag.pos.x += frag.vel.x * dt;
            frag.pos.y += frag.vel.y * dt;
            frag.pos.z += frag.vel.z * dt;
            frag.angle += frag.angVel * dt;

            double xNorm = dfsim::clampDouble((frag.pos.x + 6.0) / 12.0, 0.0, 0.999);
            double groundY = computeSeabedElevation(xNorm);
            if (frag.pos.y - frag.halfSize < groundY) {
                frag.pos.y = groundY + frag.halfSize;
                frag.vel.y = std::abs(frag.vel.y) * 0.25;
                frag.vel.x *= 0.88;
                frag.vel.z *= 0.88;
                frag.angVel *= 0.85;
            }
            frag.pos.x = dfsim::clampDouble(frag.pos.x, -5.8, 5.9);
            frag.pos.z = dfsim::clampDouble(frag.pos.z, -1.9, 1.9);
        }

        // 6. Advect Underwater Water-Column Tracers
        for (auto& p : tracers_) {
            double xNorm = dfsim::clampDouble(p.x / 12.0, 0.0, 0.999);
            double zNorm = dfsim::clampDouble((p.z + 2.0) / 4.0, 0.0, 0.999);
            int ci = std::clamp(static_cast<int>(xNorm * nx), 0, nx - 1);
            int ck = std::clamp(static_cast<int>(zNorm * nz), 0, nz - 1);

            const auto& cell = fvmOceanGrid_.at(ci, 0, ck);
            p.x = dfsim::clampDouble(p.x + cell.u * dt * 1.8, 0.1, 11.8);
            p.z = dfsim::clampDouble(p.z + cell.w * dt * 1.8, -1.85, 1.85);

            double bedY = computeSeabedElevation(p.x / 12.0);
            double localSurfY = 0.20 + (cell.rho - 1.0) * 1.8 * std::pow(2.2 / std::max(0.22, 0.20 - bedY), 0.32);
            double relDepth = dfsim::clampDouble((p.y - bedY) / std::max(0.12, 0.20 - bedY), 0.15, 0.85);
            p.y = bedY + relDepth * std::max(0.06, localSurfY - bedY);
        }

        lastSeawardPowerKW_ = maxSeawardPowerKW;
        lastVillagePowerKW_ = maxVillagePowerKW;
        lastCoastalRunup_   = maxCoastalRunup;
        lastWaveSpeed_      = fvmOceanGrid_.computeMaxWaveSpeed();
        currentMass_        = fvmOceanGrid_.computeTotalMass();

        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.025) {
            if (tHist_.size() >= 1000) {
                tHist_.erase(tHist_.begin());
                offshorePowerHist_.erase(offshorePowerHist_.begin());
                villagePowerHist_.erase(villagePowerHist_.begin());
                coastalRunupHist_.erase(coastalRunupHist_.begin());
            }
            tHist_.push_back(simTime_);
            offshorePowerHist_.push_back(lastSeawardPowerKW_);
            villagePowerHist_.push_back(lastVillagePowerKW_);
            coastalRunupHist_.push_back(lastCoastalRunup_);
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 14);

        int fvmNx = fvmOceanGrid_.getNx();
        int fvmNz = fvmOceanGrid_.getNz();
        std::vector<double> fvmH = fvmOceanGrid_.extractWaterHeightfield();
        std::vector<double> worldSurface(fvmH.size());

        for (int k = 0; k < fvmNz; ++k) {
            for (int i = 0; i < fvmNx; ++i) {
                int idx = k * fvmNx + i;
                double bedY = bathymetry_[idx];
                double depth = std::max(0.22, 0.20 - bedY);
                double etaFvm = (fvmH[idx] - 1.0) * 1.8;
                double shoalingGain = std::pow(2.2 / depth, 0.32);
                double ySurf = 0.20 + etaFvm * shoalingGain;
                worldSurface[idx] = std::max(bedY + 0.015, ySurf);
            }
        }

        Color4 oceanCol{0.08f, 0.48f, 0.78f, 0.85f};
        Color4 seabedCol{0.58f, 0.49f, 0.34f, 1.0f};
        Color4 seabedEdge{0.76f, 0.66f, 0.48f, 1.0f};

        auto getBuildingColor = [&]() -> Color4 {
            if (buildingMaterialIdx_ == 0) return {0.82f, 0.56f, 0.30f, 1.0f};
            if (buildingMaterialIdx_ == 1) return {0.78f, 0.36f, 0.28f, 1.0f};
            return {0.75f, 0.78f, 0.84f, 1.0f};
        };

        auto renderSeawall = [&](bool draw3D) {
            if (!enableSeawall_ || seawallBreached_) return;
            constexpr double kWallXNorm = 0.835;
            double wx = -6.0 + kWallXNorm * 12.0;
            double groundY = computeSeabedElevation(kWallXNorm);
            double hWall = getSeawallHeight();
            double halfZ = 1.98;

            if (seawallType_ == SeawallType::CurvedConcrete) {
                // Vertical concrete wall + recurved seaward wave-return lip
                renderer.drawBox({wx, groundY + 0.5 * hWall, 0.0}, {0.10, 0.5 * hWall, halfZ},
                                 0.0, {0.74f, 0.77f, 0.82f, 1.0f}, {0.95f, 0.97f, 1.0f, 1.0f}, draw3D);
                renderer.drawBox({wx - 0.08, groundY + hWall - 0.04, 0.0}, {0.12, 0.04, halfZ},
                                 0.0, {0.82f, 0.85f, 0.90f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, draw3D);
            } else if (seawallType_ == SeawallType::SteppedCurvedConcrete) {
                // 3-tier stepped energy-dissipating concrete revetment + recurved top parapet
                for (int step = 0; step < 3; ++step) {
                    double frac = (step + 1) / 3.0;
                    double stepX = wx - 0.16 + step * 0.11;
                    double stepH = hWall * frac;
                    renderer.drawBox({stepX, groundY + 0.5 * stepH, 0.0}, {0.06, 0.5 * stepH, halfZ},
                                     0.0, {0.70f, 0.75f, 0.82f, 1.0f}, {0.92f, 0.96f, 1.0f, 1.0f}, draw3D);
                }
                renderer.drawBox({wx + 0.02, groundY + hWall - 0.03, 0.0}, {0.10, 0.035, halfZ},
                                 0.0, {0.85f, 0.88f, 0.94f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, draw3D);
            } else if (seawallType_ == SeawallType::GabionSeawall) {
                // Pyramid-stacked wire-mesh stone gabion baskets (3-2-1 tiers)
                Color4 gabionCol{0.56f, 0.55f, 0.50f, 1.0f};
                Color4 wireEdge{0.85f, 0.85f, 0.80f, 1.0f};
                double tierH = hWall / 3.0;
                renderer.drawBox({wx, groundY + 0.5 * tierH, 0.0}, {0.22, 0.5 * tierH, halfZ},
                                 0.0, gabionCol, wireEdge, draw3D);
                renderer.drawBox({wx + 0.03, groundY + 1.5 * tierH, 0.0}, {0.15, 0.5 * tierH, halfZ},
                                 0.0, gabionCol, wireEdge, draw3D);
                renderer.drawBox({wx + 0.06, groundY + 2.5 * tierH, 0.0}, {0.08, 0.5 * tierH, halfZ},
                                 0.0, gabionCol, wireEdge, draw3D);
            } else {
                // Sloping trapezoidal rubble-mound armor-stone breakwater
                Color4 rockCol{0.48f, 0.45f, 0.42f, 1.0f};
                Color4 rockEdge{0.72f, 0.68f, 0.62f, 1.0f};
                renderer.drawBox({wx, groundY + 0.25 * hWall, 0.0}, {0.28, 0.25 * hWall, halfZ},
                                 0.0, rockCol, rockEdge, draw3D);
                renderer.drawBox({wx + 0.05, groundY + 0.65 * hWall, 0.0}, {0.16, 0.20 * hWall, halfZ},
                                 0.0, rockCol, rockEdge, draw3D);
            }
        };

        if (!is3D) {
            double dx = 12.0 / (fvmNx - 1);
            int midZ = fvmNz / 2;
            std::vector<dfsim::Vec3d> waveCurve, bedCurve;
            waveCurve.reserve(fvmNx);
            bedCurve.reserve(fvmNx);

            for (int i = 0; i < fvmNx; ++i) {
                double wx = -6.0 + i * dx;
                waveCurve.push_back({wx, worldSurface[midZ * fvmNx + i], 0.0});
                bedCurve.push_back({wx, bathymetry_[midZ * fvmNx + i], 0.0});
            }
            renderer.drawPolyline(waveCurve, {0.20f, 0.78f, 1.0f, 1.0f}, false);
            renderer.drawPolyline(bedCurve, seabedEdge, false);

            renderSeawall(false);

            for (const auto& b : buildings_) {
                if (b.destroyed) continue;
                double wx = -6.0 + b.xNorm * 12.0;
                double groundY = computeSeabedElevation(b.xNorm);
                renderer.drawBox({wx, groundY + b.halfH, 0.0}, {b.halfW, b.halfH, b.halfD},
                                 0.0, getBuildingColor(), {1.0f, 1.0f, 1.0f, 0.9f}, false);
            }

            for (const auto& frag : debris_) {
                renderer.drawBox({frag.pos.x, frag.pos.y, 0.0},
                                 {frag.halfSize, frag.halfSize, frag.halfSize},
                                 frag.angle, frag.color, {1.0f, 0.9f, 0.8f, 0.9f}, false);
            }

            if (showVelocityVectors_) {
                for (int i = 2; i < fvmNx - 2; i += 3) {
                    double wx = -6.0 + i * dx;
                    double bedY = bathymetry_[midZ * fvmNx + i];
                    double surfY = worldSurface[midZ * fvmNx + i];
                    double uSurge = fvmOceanGrid_.at(i, 0, midZ).u;

                    if (std::abs(uSurge) > 0.015 && (surfY - bedY) > 0.12) {
                        for (double f : {0.30, 0.70}) {
                            double wy = bedY + f * (surfY - bedY);
                            renderer.drawArrow({wx, wy, 0.05},
                                               {wx + uSurge * 0.55, wy, 0.05},
                                               {1.0f, 0.92f, 0.35f, 0.90f}, 0.08);
                        }
                    }
                }
            }

            if (showTracers_) {
                for (const auto& p : tracers_) {
                    renderer.drawCircleOrCylinder({-6.0 + p.x, p.y, 0.0}, 0.05, 0.0,
                                                  {0.40f, 0.95f, 1.0f, 0.9f}, {1, 1, 1, 1}, false);
                }
            }
        } else {
            renderer.setWaterLevel(0.20, simTime_);

            constexpr int kBedSlices = 20;
            double segW = 12.0 / kBedSlices;
            for (int s = 0; s < kBedSlices; ++s) {
                double xMidNorm = (s + 0.5) / kBedSlices;
                double bedTop = computeSeabedElevation(xMidNorm);
                double boxH = std::max(0.08, bedTop - (-2.4));
                renderer.drawBox({-6.0 + (s + 0.5) * segW, -2.4 + 0.5 * boxH, 0.0},
                                 {0.5 * segW, 0.5 * boxH, 2.0}, 0.0, seabedCol, seabedEdge, true);
            }

            renderSeawall(true);

            for (const auto& b : buildings_) {
                if (b.destroyed) continue;
                double wx = -6.0 + b.xNorm * 12.0;
                double groundY = computeSeabedElevation(b.xNorm);
                renderer.drawBox({wx, groundY + b.halfH, b.zWorld},
                                 {b.halfW, b.halfH, b.halfD},
                                 0.0, getBuildingColor(), {1.0f, 1.0f, 1.0f, 0.95f}, true);
                renderer.drawBox({wx, groundY + 2.0 * b.halfH + 0.03, b.zWorld},
                                 {b.halfW * 1.08, 0.03, b.halfD * 1.08},
                                 0.0, {0.45f, 0.18f, 0.15f, 1.0f}, {0.9f, 0.7f, 0.6f, 0.9f}, true);
            }

            for (const auto& frag : debris_) {
                renderer.drawBox(frag.pos,
                                 {frag.halfSize, frag.halfSize, frag.halfSize},
                                 frag.angle, frag.color, {1.0f, 0.9f, 0.8f, 0.9f}, true);
            }

            if (showTracers_) {
                for (const auto& p : tracers_) {
                    renderer.drawSphere3D({-6.0 + p.x, p.y, p.z}, 0.06, {0.40f, 0.95f, 1.0f, 0.92f});
                }
            }

            renderer.drawWaterSurface(worldSurface, fvmNx, fvmNz,
                                      -6.0, 6.0, -2.0, 2.0, -2.2,
                                      oceanCol, simTime_, true);
        }
    }

    void renderTelemetryHUD() override {
        int destroyedCount = 0;
        for (const auto& b : buildings_) {
            if (b.destroyed) ++destroyedCount;
        }

        double attenPct = (lastSeawardPowerKW_ > 1e-4)
            ? dfsim::clampDouble((1.0 - lastVillagePowerKW_ / lastSeawardPowerKW_) * 100.0, 0.0, 100.0)
            : 0.0;

        ImGui::Text("Trigger: %s (Mw %.1f) | Seawall: %s (%s)",
                    getTriggerName(), quakeMagnitude_,
                    enableSeawall_ ? getSeawallName() : "None (Unprotected)",
                    !enableSeawall_ ? "OFF" : (seawallBreached_ ? "BREACHED!" : "INTACT"));
        ImGui::Text("Incoming Shelf Power = %.2f kW/m -> Village Power = %.2f kW/m | Energy Attenuation = %.1f%%",
                    lastSeawardPowerKW_, lastVillagePowerKW_, attenPct);
        ImGui::Text("Village Run-Up = %+.3f m | Structures Destroyed = %d / %zu | Seawall Peak Load = %.1f N",
                    lastCoastalRunup_, destroyedCount, buildings_.size(), seawallPeakForceN_);
    }

    void renderControlsWindow(Camera&) override {
        int trigIdx = static_cast<int>(triggerType_);
        if (ImGui::Combo("Tsunami Cause", &trigIdx,
                         "Subduction Megathrust Earthquake\0Submarine Continental Landslide\0Volcanic Caldera Eruption\0")) {
            triggerType_ = static_cast<TsunamiTriggerType>(trigIdx);
            resetSimTime();
            reset();
        }

        float mag = static_cast<float>(quakeMagnitude_);
        if (ImGui::SliderFloat("Event Magnitude (Mw)", &mag, 7.0f, 9.5f, "Mw %.1f")) {
            quakeMagnitude_ = static_cast<double>(mag);
        }

        ImGui::Separator();
        if (ImGui::Checkbox("Deploy Coastal Seawall / Breakwater", &enableSeawall_)) {
            seawallBreached_ = false;
            seawallPeakForceN_ = 0.0;
        }

        if (enableSeawall_) {
            int wallIdx = static_cast<int>(seawallType_);
            if (ImGui::Combo("Seawall Design", &wallIdx,
                             "Curved Concrete Seawall (High Reflection)\0Stepped & Curved Concrete (Reflect + Dissipate)\0Gabion Seawall (Porous Wire-Mesh Stones)\0Rubble-Mound Seawall (Sloping Armor Breakwater)\0")) {
                seawallType_ = static_cast<SeawallType>(wallIdx);
                seawallBreached_ = false;
                seawallPeakForceN_ = 0.0;
            }
            ImGui::TextDisabled("Reflect: %.0f%% | Dissipate: %.0f%% | Yield: %.0f N",
                                getSeawallReflectionCoeff() * 100.0,
                                getSeawallDissipationCoeff() * 100.0,
                                getSeawallYieldForceN());
        }

        if (ImGui::Combo("Village Building Type", &buildingMaterialIdx_,
                         "Timber Beach Houses (Low Yield)\0Brick Masonry (Medium Yield)\0Reinforced Concrete (High Yield)\0")) {
            buildCoastalVillage();
            debris_.clear();
        }

        // Visual Wave Power Attenuation Progress Bar
        double attenPct = (lastSeawardPowerKW_ > 1e-4)
            ? dfsim::clampDouble((1.0 - lastVillagePowerKW_ / lastSeawardPowerKW_) * 100.0, 0.0, 100.0)
            : 0.0;
        float attenFrac = static_cast<float>(attenPct / 100.0);
        char overlay[64];
        std::snprintf(overlay, sizeof(overlay), "Wave Energy Blocked: %.1f%% (%.2f kW/m)", attenPct, lastVillagePowerKW_);
        ImGui::ProgressBar(attenFrac, ImVec2(-1, 0), overlay);

        if (ImGui::Button("Trigger Tsunami Event")) {
            triggerTsunamiSource();
        }
        ImGui::SameLine();
        if (ImGui::Button("Rebuild & Reset")) {
            resetSimTime();
            reset();
        }

        ImGui::Checkbox("Show Depth-Averaged Velocity Vectors (2D)", &showVelocityVectors_);
        ImGui::Checkbox("Show Water-Column Tracer Particles", &showTracers_);
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to compare incoming vs post-seawall wave power...");
            return;
        }

        if (ImPlot::BeginPlot("Seawall Wave-Power Attenuation: Incoming vs Village [kW/m]", ImVec2(-1, 175))) {
            ImPlot::SetupAxes("Time t (s)", "Wave Power Flux P (kW/m)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Incoming Shelf Power (kW/m)", tHist_.data(), offshorePowerHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Post-Seawall Village Power (kW/m)", tHist_.data(), villagePowerHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        if (ImPlot::BeginPlot("Coastal Village Run-Up Elevation eta(t) [m]", ImVec2(-1, 175))) {
            ImPlot::SetupAxes("Time t (s)", "Run-Up Elevation (m)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Village Surge Height (m)", tHist_.data(), coastalRunupHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset3D({1.2, -0.3, 0.0}, 9.5, 32.0, 22.0);
    }

private:
    static double computeSeabedElevation(double xNorm) {
        if (xNorm < 0.45) {
            return -2.0;
        } else if (xNorm < 0.85) {
            double s = (xNorm - 0.45) / 0.40;
            return -2.0 + 2.05 * (s * s * (3.0 - 2.0 * s));
        } else {
            double s = (xNorm - 0.85) / 0.15;
            return 0.05 + 0.22 * s;
        }
    }

    double getSeawallHeight() const {
        switch (seawallType_) {
            case SeawallType::CurvedConcrete:        return 0.34;
            case SeawallType::SteppedCurvedConcrete: return 0.38;
            case SeawallType::GabionSeawall:         return 0.30;
            case SeawallType::RubbleMoundSeawall:    return 0.28;
        }
        return 0.34;
    }

    double getSeawallReflectionCoeff() const {
        switch (seawallType_) {
            case SeawallType::CurvedConcrete:        return 0.72;
            case SeawallType::SteppedCurvedConcrete: return 0.58;
            case SeawallType::GabionSeawall:         return 0.30;
            case SeawallType::RubbleMoundSeawall:    return 0.38;
        }
        return 0.60;
    }

    double getSeawallDissipationCoeff() const {
        switch (seawallType_) {
            case SeawallType::CurvedConcrete:        return 0.18;
            case SeawallType::SteppedCurvedConcrete: return 0.34;
            case SeawallType::GabionSeawall:         return 0.45;
            case SeawallType::RubbleMoundSeawall:    return 0.52;
        }
        return 0.25;
    }

    double getSeawallYieldForceN() const {
        switch (seawallType_) {
            case SeawallType::CurvedConcrete:        return 14000.0;
            case SeawallType::SteppedCurvedConcrete: return 18000.0;
            case SeawallType::GabionSeawall:         return 4800.0;
            case SeawallType::RubbleMoundSeawall:    return 9500.0;
        }
        return 12000.0;
    }

    const char* getSeawallName() const {
        switch (seawallType_) {
            case SeawallType::CurvedConcrete:        return "Curved Concrete";
            case SeawallType::SteppedCurvedConcrete: return "Stepped & Curved Concrete";
            case SeawallType::GabionSeawall:         return "Gabion Seawall";
            case SeawallType::RubbleMoundSeawall:    return "Rubble-Mound Seawall";
        }
        return "Curved Concrete";
    }

    const char* getTriggerName() const {
        switch (triggerType_) {
            case TsunamiTriggerType::MegathrustEarthquake: return "Megathrust Earthquake";
            case TsunamiTriggerType::SubmarineLandslide:   return "Submarine Landslide";
            case TsunamiTriggerType::VolcanicCalderaBlast: return "Volcanic Caldera Blast";
        }
        return "Megathrust Earthquake";
    }

    dfsim::FiniteVolumeGrid fvmOceanGrid_;
    TsunamiTriggerType triggerType_ = TsunamiTriggerType::MegathrustEarthquake;
    SeawallType seawallType_        = SeawallType::SteppedCurvedConcrete;
    bool enableSeawall_             = true;
    bool seawallBreached_           = false;
    double seawallPeakForceN_       = 0.0;
    int buildingMaterialIdx_        = 0;

    double quakeMagnitude_          = 9.0;
    bool showVelocityVectors_       = true;
    bool showTracers_               = true;

    double initialMass_             = 48.0;
    double currentMass_             = 48.0;
    double lastSeawardPowerKW_      = 0.0;
    double lastVillagePowerKW_      = 0.0;
    double lastCoastalRunup_        = 0.0;
    double lastWaveSpeed_           = 0.0;

    std::vector<double> bathymetry_;
    std::vector<CoastalBuilding> buildings_;
    std::vector<DebrisFragment> debris_;
    std::vector<dfsim::Vec3d> tracers_;

    std::vector<double> tHist_;
    std::vector<double> offshorePowerHist_;
    std::vector<double> villagePowerHist_;
    std::vector<double> coastalRunupHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::TsunamiSimulationChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
