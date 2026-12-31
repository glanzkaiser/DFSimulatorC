#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <random>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/FluidNavierStokes.h>
#include <dfsimulatorc++/FiniteVolumeGrid.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class MixingTankChapter : public ChapterBase {
public:
    MixingTankChapter()
        : nsSolver_(56, 36, 2.0, 1.5),
          fvmSurfaceGrid_(56, 1, 24, 7.0, 1.0, 2.2) {
        fvmSurfaceGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter VIII (Halliday Ch. 14): 2D/3D Navier-Stokes, FVM & RK4 Mixing Tank";
    }

    std::string getChapterHeading() const override {
        return "Fluid Mechanics & Differential Equations : Coupled RK4 + Navier-Stokes + FVM Mixing Tank";
    }

    void reset() override {
        tHist_.clear();
        qSoluteRk4Hist_.clear();
        qSoluteExactHist_.clear();
        qInHist_.clear();
        qOutHist_.clear();
        heightHist_.clear();
        volLitersHist_.clear();
        cumVolInM3_  = 0.0;
        cumVolOutM3_ = 0.0;


        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        // 1. Initialize Coupled ODE Tank Solver (V(t) and Solute Mass Q(t))
        tankSolver_.setAutoMatchOutflow(matchInflowToOutflow_);
        tankSolver_.setInflowVelocity(inletVelMs_, inletConcKgM3_);
        tankSolver_.initTank(tankAreaM2_, initHeightM_, initSoluteKg_,
                             inletAreaM2_, outletAreaM2_, props);

        // 2. Initialize 2D/3D Incompressible Navier-Stokes Field
        nsSolver_.reset();
        nsSolver_.setFluid(props);
        nsSolver_.setInflowLeft(inletVelMs_, std::clamp(inletConcKgM3_ / 60.0, 0.0, 1.0));

        // 3. Initialize Lightweight 2D Shallow-Water FVM Surface Solver (56 x 1 x 24 = 1,344 cells)
        fvmSurfaceGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        fvmSurfaceGrid_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});
        fvmSurfaceGrid_.reset(1.0, 101325.0, 293.15);

        // Seed 3D tracer particles inside tank [0, W] x [0, H] x [-0.7, +0.7]
        std::mt19937 rng(2026);
        std::uniform_real_distribution<double> dx(0.08, 1.92);
        std::uniform_real_distribution<double> dy(0.08, 1.42);
        std::uniform_real_distribution<double> dz(-0.7, 0.7);
        tracers_.resize(180);
        for (auto& p : tracers_) {
            p = {dx(rng), dy(rng), dz(rng)};
        }
    }

    void stepPhysics(double dt) override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        // 1. Step RK4 Mixing & Draining Tank ODEs
        tankSolver_.setFluid(props);
        tankSolver_.setAutoMatchOutflow(matchInflowToOutflow_);
        tankSolver_.setPipeAreas(inletAreaM2_, outletAreaM2_);
        tankSolver_.setInflowVelocity(inletVelMs_, inletConcKgM3_);
        tankSolver_.stepTankRK4(dt);

        const auto& stStep = tankSolver_.getTankState();
        cumVolInM3_  += stStep.qInRateM3s * dt;
        cumVolOutM3_ += stStep.qOutRateM3s * dt;

        // 2. Step Navier-Stokes Velocity & Dye Diffusion Field (4x sub-stepping for CFL stability)
        double normDye = dfsim::clampDouble(inletConcKgM3_ / 60.0, 0.0, 1.0);
        nsSolver_.setFluid(props);
        nsSolver_.setInflowLeft(inletVelMs_, normDye);
        for (int sub = 0; sub < 4; ++sub) {
            nsSolver_.step(dt * 0.25);
        }

        // 3. Couple Inlet Jet & Outflow into the 2D Shallow-Water FVM Surface Solver at Exact Entry Point
        const auto& st = tankSolver_.getTankState();
        double viscNorm = dfsim::clampDouble(std::log10(1.0 + props.viscosity * 1000.0) / 4.0, 0.0, 1.0);
        if (st.qInRateM3s > 1e-7 && inletVelMs_ > 0.05) {
            double reachScale  = 1.0 - 0.52 * viscNorm; // Thick fluids (Honey/Syrup) droop closer to wall
            double jetReach    = dfsim::clampDouble((0.32 + 0.24 * inletVelMs_) * reachScale, 0.16, 1.50);
            double impactNormX = dfsim::clampDouble(jetReach / 7.0, 0.03, 0.35);
            double velNorm     = inletVelMs_ / 2.0;
            double kinDrive    = dfsim::clampDouble(velNorm * velNorm, 0.10, 6.5);

            // Multi-frequency turbulent plunger excitation + quadratic kinetic impulse
            double waveDrive = std::sin(simTime_ * 11.5) + 0.45 * std::cos(simTime_ * 19.0);
            double splashAmp = 0.024 * kinDrive * waveDrive * dt * 60.0;
            fvmSurfaceGrid_.addWaterSplash(impactNormX, 0.50, splashAmp, 0.52);
            fvmSurfaceGrid_.addMomentumImpulse(impactNormX, 0.50, 0.50,
                                               {0.085 * kinDrive * dt, 0.0, 0.0}, 0.50);
        }
        if (st.qOutRateM3s > 1e-7) {
            fvmSurfaceGrid_.addMomentumImpulse(0.92, 0.50, 0.50, {st.vOutSpeedMs * 0.022 * dt, 0.0, 0.0}, 0.45);
        }

        fvmSurfaceGrid_.step(dt, 0.45);

        // Gentler viscous wave damping so low-viscosity fluids (Water) sustain crisp propagating ripples
        double viscDamp = dfsim::clampDouble(1.0 - 0.006 * std::log10(1.0 + props.viscosity * 1000.0) * dt * 60.0, 0.94, 0.999);
        int fvmNx = fvmSurfaceGrid_.getNx();
        int fvmNz = fvmSurfaceGrid_.getNz();
        for (int k = 0; k < fvmNz; ++k) {
            for (int i = 0; i < fvmNx; ++i) {
                auto& cell = fvmSurfaceGrid_.atMutable(i, 0, k);
                cell.rho = 1.0 + (cell.rho - 1.0) * viscDamp;
                cell.u *= viscDamp;
                cell.w *= viscDamp;
            }
        }

        // 4. Advect 3D tracer particles through Navier-Stokes velocity field
        for (auto& p : tracers_) {
            int ci = std::clamp(static_cast<int>((p.x / 2.0) * nsSolver_.getNx()), 0, nsSolver_.getNx() - 1);
            int cj = std::clamp(static_cast<int>((p.y / 1.5) * nsSolver_.getNy()), 0, nsSolver_.getNy() - 1);
            p.x += nsSolver_.getU(ci, cj) * dt;
            p.y += nsSolver_.getV(ci, cj) * dt;

            if (p.x >= 1.95 || p.x <= 0.03 || p.y <= 0.03 || p.y >= 1.47) {
                p.x = 0.06;
                p.y = 0.75 + 0.22 * std::sin(simTime_ * 6.5 + p.z * 4.0);
            }
        }

        // 5. Record ImPlot Telemetry at ~50 Hz
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.02) {
            if (tHist_.size() >= 1500) {
                tHist_.erase(tHist_.begin());
                qSoluteRk4Hist_.erase(qSoluteRk4Hist_.begin());
                qSoluteExactHist_.erase(qSoluteExactHist_.begin());
                qInHist_.erase(qInHist_.begin());
                qOutHist_.erase(qOutHist_.begin());
                heightHist_.erase(heightHist_.begin());
                volLitersHist_.erase(volLitersHist_.begin());
            }
            tHist_.push_back(st.timeSec);
            qSoluteRk4Hist_.push_back(st.soluteMassKg);
            qSoluteExactHist_.push_back(tankSolver_.getAnalyticalSoluteAtTime(st.timeSec, initSoluteKg_));
            qInHist_.push_back(st.qInRateM3s * 1e3);         // Liters/sec (L/s)
            qOutHist_.push_back(st.qOutRateM3s * 1e3);       // Liters/sec (L/s)
            heightHist_.push_back(st.fluidHeightM);
            volLitersHist_.push_back(st.fluidVolumeM3 * 1e3); // Liters (L)
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        const auto& st = tankSolver_.getTankState();
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        Color4 baseCol = getFluidColor(props.type);

        // Map tank width [-3.5, +3.5] and max height [-2.2, +2.2]
        double tankLeft   = -3.5;
        double tankRight  =  3.5;
        double tankBottom = -2.2;
        double tankTop    =  2.2;
        double tankW      = tankRight - tankLeft;
        double tankMaxH   = tankTop - tankBottom;

        double fillFraction = dfsim::clampDouble(st.fluidHeightM / maxTankHeightM_, 0.02, 1.0);
        double activeTopY   = tankBottom + fillFraction * tankMaxH;
        double activeH      = activeTopY - tankBottom;

        int nx = nsSolver_.getNx();
        int ny = nsSolver_.getNy();
        double cw = tankW / nx;
        double ch = activeH / ny;

        // Extract smooth scalar fields from the Navier-Stokes PDE grid
        std::vector<double> dyeField(nx * ny);
        std::vector<double> speedField(nx * ny);
        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                int idx = j * nx + i;
                dyeField[idx] = dfsim::clampDouble(nsSolver_.getDye(i, j), 0.0, 1.0);
                speedField[idx] = nsSolver_.getSpeed(i, j);
            }
        }

        // Blend base fluid color with solute concentration c(t) while preserving medium alpha (Mercury 0.95, Honey 0.92)
        double concMix = dfsim::clampDouble(st.concentration / 60.0, 0.0, 1.0);
        Color4 mixedFluidCol{
            static_cast<float>(baseCol.r * (1.0 - 0.45 * concMix) + 0.92 * (0.45 * concMix)),
            static_cast<float>(baseCol.g * (1.0 - 0.35 * concMix) + 0.45 * (0.35 * concMix)),
            static_cast<float>(baseCol.b * (1.0 - 0.50 * concMix) + 0.18 * (0.50 * concMix)),
            baseCol.a
        };

        // 1. Render Cylindrical Glass Nozzles & Smooth Refractive Pouring Streams
        double inletY  = tankBottom + 0.78 * tankMaxH;
        double outletY = tankBottom + 0.12 * tankMaxH;

        double inNozzleRad  = dfsim::clampDouble(0.15 * std::sqrt(inletAreaM2_ / 0.0025), 0.08, 0.28);
        double outNozzleRad = dfsim::clampDouble(0.14 * std::sqrt(outletAreaM2_ / 0.0020), 0.08, 0.28);

        // Viscosity factor: 0.0 for Water -> ~0.85 for Syrup -> 1.0 for Honey
        double viscNorm   = dfsim::clampDouble(std::log10(1.0 + props.viscosity * 1000.0) / 4.0, 0.0, 1.0);
        double reachScale = 1.0 - 0.52 * viscNorm;   // High viscosity reduces horizontal throw
        double swellScale = 1.0 + 0.38 * viscNorm;   // High viscosity produces thicker, wider column (die swell)
        double taperRate  = 0.30 * (1.0 - 0.60 * viscNorm); // Viscous columns resist necking/thinning

        if (st.qInRateM3s > 1e-7 && inletVelMs_ > 0.02) {
            double rawInRad  = (0.065 + 0.015 * inletVelMs_) * swellScale;
            double streamRad = std::min(inNozzleRad * 0.94, dfsim::clampDouble(rawInRad, 0.065, 0.22));
            double dropH     = std::max(0.05, inletY - activeTopY);
            double jetReach  = dfsim::clampDouble((0.32 + 0.24 * inletVelMs_) * reachScale, 0.16, 1.50);

            constexpr int kJetPts = 36;
            std::vector<dfsim::Vec3d> inPts;
            std::vector<double> inRadii;
            inPts.reserve(kJetPts + 4);
            inRadii.reserve(kJetPts + 4);

            inPts.push_back({tankLeft - 1.08, inletY, 0.0});
            inRadii.push_back(streamRad * 0.92);
            inPts.push_back({tankLeft - 0.50, inletY, 0.0});
            inRadii.push_back(streamRad * 0.96);

            for (int s = 0; s <= kJetPts; ++s) {
                double f = static_cast<double>(s) / kJetPts;
                // Smooth viscous catenary-like bend: gentler horizontal exit, steeper downward curve
                double horizCurve = (1.0 - 0.25 * viscNorm) * f + (0.25 * viscNorm) * std::sqrt(f);
                double vertCurve  = std::pow(f, 2.0 - 0.45 * viscNorm);
                double px = tankLeft + horizCurve * jetReach;
                double py = inletY - dropH * vertCurve;
                double rTap = streamRad * (1.0 - taperRate * std::sqrt(f));
                inPts.push_back({px, py, 0.0});
                inRadii.push_back(rTap);
            }
            renderer.drawWaterStream(inPts, inRadii, baseCol, simTime_, is3D);
        }

        if (st.qOutRateM3s > 1e-7 && st.vOutSpeedMs > 0.02) {
            double rawOutRad = (0.060 + 0.012 * st.vOutSpeedMs) * swellScale;
            double outRad    = std::min(outNozzleRad * 0.94, dfsim::clampDouble(rawOutRad, 0.060, 0.20));
            double outReach  = dfsim::clampDouble((0.35 + 0.20 * st.vOutSpeedMs) * reachScale, 0.18, 1.55);

            constexpr int kOutPts = 32;
            std::vector<dfsim::Vec3d> outPts;
            std::vector<double> outRadii;
            outPts.reserve(kOutPts + 4);
            outRadii.reserve(kOutPts + 4);

            outPts.push_back({tankRight + 0.02, outletY, 0.0});
            outRadii.push_back(outRad * 0.92);
            outPts.push_back({tankRight + 0.55, outletY, 0.0});
            outRadii.push_back(outRad * 0.96);

            for (int s = 0; s <= kOutPts; ++s) {
                double f = static_cast<double>(s) / kOutPts;
                double horizCurve = (1.0 - 0.25 * viscNorm) * f + (0.25 * viscNorm) * std::sqrt(f);
                double vertCurve  = std::pow(f, 2.0 - 0.45 * viscNorm);
                double px = (tankRight + 1.10) + horizCurve * outReach;
                double py = outletY - 0.65 * vertCurve;
                double rTap = outRad * (1.0 - taperRate * std::sqrt(f));
                outPts.push_back({px, py, 0.0});
                outRadii.push_back(rTap);
            }
            renderer.drawWaterStream(outPts, outRadii, mixedFluidCol, simTime_, is3D);
        }

        renderer.drawGlassPipeX(tankLeft - 1.10, tankLeft, inletY, 0.0, inNozzleRad, is3D);
        renderer.drawGlassPipeX(tankRight, tankRight + 1.10, outletY, 0.0, outNozzleRad, is3D);

        if (!is3D) {
            // 2D Mode: Smooth continuous Navier-Stokes dye sheet clipped to active fluid height activeTopY
            renderer.drawNavierStokesField(dyeField, speedField, nx, ny,
                                           tankLeft, tankRight, tankBottom, activeTopY,
                                           mixedFluidCol, simTime_, false);

            // 2D Orthographic splash crown arc, expanding wave ripples & entry bubbles scaled by kinetic impact energy
            if (st.qInRateM3s > 1e-7 && inletVelMs_ > 0.05) {
                double jetReach    = dfsim::clampDouble(0.32 + 0.24 * inletVelMs_, 0.32, 1.50);
                double impactX     = tankLeft + jetReach;
                double velNorm     = inletVelMs_ / 2.0; // Normalized to 2.0 m/s baseline
                double kinEnergy   = dfsim::clampDouble(velNorm * velNorm, 0.15, 6.5); // Scales with v_in^2
                double viscAtten   = dfsim::clampDouble(1.0 / (1.0 + 0.35 * std::log10(1.0 + props.viscosity * 1000.0)), 0.35, 1.0);
                double maxHeadroom = std::max(0.05, (tankTop - activeTopY) * 0.85);

                // 1. Expanding left & right 2D surface ripple arcs along y = activeTopY
                constexpr int kRipples = 4;
                for (int rIdx = 0; rIdx < kRipples; ++rIdx) {
                    double phase     = std::fmod(simTime_ * (1.10 + 0.32 * velNorm) + rIdx * (1.0 / kRipples), 1.0);
                    double spreadX   = dfsim::clampDouble((0.10 + 0.85 * phase) * std::pow(velNorm, 0.75) * viscAtten, 0.08, 2.40);
                    double rawCrest  = (0.048 * (1.0 - phase) + 0.010) * std::pow(kinEnergy, 0.65) * viscAtten;
                    double crestH    = std::min(maxHeadroom, rawCrest);
                    float fadeAlpha  = static_cast<float>(0.90 * (1.0 - phase) * (1.0 - phase));

                    Color4 crestCol{
                        std::min(1.0f, mixedFluidCol.r * 0.20f + 0.80f),
                        std::min(1.0f, mixedFluidCol.g * 0.20f + 0.80f),
                        std::min(1.0f, mixedFluidCol.b * 0.20f + 0.80f),
                        fadeAlpha
                    };

                    constexpr int kArcSegs = 24;
                    std::vector<dfsim::Vec3d> splashArc;
                    splashArc.reserve(kArcSegs + 1);
                    for (int s = 0; s <= kArcSegs; ++s) {
                        double u  = -1.0 + 2.0 * (static_cast<double>(s) / kArcSegs); // [-1, +1]
                        double px = dfsim::clampDouble(impactX + u * spreadX, tankLeft + 0.02, tankRight - 0.02);
                        // Asymmetric forward-biased splash crown (stronger downstream along +x jet momentum)
                        double forwardBias = 1.0 + 0.28 * u * std::min(1.5, velNorm);
                        double crown = std::sin(std::abs(u) * dfsim::Constants::PI) * (0.35 + 0.65 * std::abs(u)) * forwardBias;
                        double py = std::min(tankTop - 0.03, activeTopY + crestH * crown);
                        splashArc.push_back({px, py, 0.20});
                    }
                    renderer.drawPolyline(splashArc, crestCol, false);
                }

                // 2. High-velocity spray droplets (above) & deep entrainment bubble plume (below)
                constexpr int kBubbles = 10;
                for (int b = 0; b < kBubbles; ++b) {
                    double bPhase = std::fmod(simTime_ * (1.5 + 0.25 * b + 0.30 * velNorm) + b * 0.13, 1.0);
                    bool isSpray  = (b < 4);
                    double dirX   = (b % 3 == 0) ? -0.65 : 1.0; // Biased downstream (+x) with inflow momentum

                    double horizReach = isSpray
                        ? (0.06 + 0.42 * bPhase * std::pow(velNorm, 0.85) * viscAtten)
                        : (0.04 + 0.55 * bPhase * std::pow(velNorm, 0.90));
                    double bx = dfsim::clampDouble(impactX + dirX * horizReach, tankLeft + 0.04, tankRight - 0.04);

                    double by = isSpray
                        ? std::min(tankTop - 0.04, activeTopY + std::min(maxHeadroom, 0.14 * kinEnergy * viscAtten) * (4.0 * bPhase * (1.0 - bPhase)))
                        : std::max(tankBottom + 0.06, activeTopY - std::min(activeH * 0.75, 0.24 * std::pow(velNorm, 1.15)) * bPhase);

                    double bRad  = isSpray ? 0.020 : (0.026 * (1.0 - 0.4 * bPhase));
                    float bAlpha = static_cast<float>(0.88 * (1.0 - bPhase));
                    renderer.drawCircleOrCylinder({bx, by, 0.20}, bRad, 0.0,
                                                  {0.92f, 0.98f, 1.0f, bAlpha},
                                                  {1.0f, 1.0f, 1.0f, bAlpha}, false);
                }
            }

            std::vector<dfsim::Vec3d> tankFrame = {
                {tankLeft, tankBottom, 0.0}, {tankRight, tankBottom, 0.0},
                {tankRight, tankTop,   0.0}, {tankLeft, tankTop,     0.0}
            };
            renderer.drawPolyline(tankFrame, {0.55f, 0.90f, 0.60f, 1.0f}, true);

            if (showVelocityArrows_) {
                for (int j = 2; j < ny - 1; j += 4) {
                    for (int i = 2; i < nx - 1; i += 4) {
                        double cx = tankLeft + (i + 0.5) * cw;
                        double cy = tankBottom + (j + 0.5) * ch;
                        dfsim::Vec3d uVec{nsSolver_.getU(i, j), nsSolver_.getV(i, j), 0.0};
                        if (uVec.norm() > 0.02) {
                            renderer.drawArrow({cx, cy, 0.1},
                                               {cx + uVec.x * 0.22, cy + uVec.y * 0.22, 0.1},
                                               {1.0f, 0.92f, 0.30f, 0.9f}, 0.07);
                        }
                    }
                }
            }

            if (showTracers_) {
                for (const auto& p : tracers_) {
                    double wx = tankLeft + (p.x / 2.0) * tankW;
                    double wy = tankBottom + (p.y / 1.5) * activeH;
                    renderer.drawCircleOrCylinder({wx, wy, 0.0}, 0.045, 0.0,
                                                  {0.35f, 0.92f, 1.0f, 0.9f},
                                                  {0.8f, 1.0f, 1.0f, 1.0f}, false);
                }
            }
        } else {
            // 3D Mode: Full X-Y-Z Glass Mixing Tank with RK4 Y-Axis Water Level & 2D FVM Surface Waves
            renderer.setWaterLevel(activeTopY, simTime_);

            // Draw submerged tracers & velocity arrows FIRST so Snell screen-space refraction bends them
            if (showTracers_) {
                for (const auto& p : tracers_) {
                    double wx = tankLeft + (p.x / 2.0) * tankW;
                    double wy = tankBottom + (p.y / 1.5) * (activeH * 0.94);
                    double wz = p.z * 1.45;
                    renderer.drawSphere3D({wx, wy, wz}, 0.055, {0.35f, 0.92f, 1.0f, 0.95f});
                }
            }

            if (showVelocityArrows_) {
                for (int j = 2; j < ny - 1; j += 5) {
                    for (int i = 2; i < nx - 1; i += 4) {
                        double cx = tankLeft + (i + 0.5) * cw;
                        double cy = tankBottom + (j + 0.5) * (ch * 0.94);
                        dfsim::Vec3d uVec{nsSolver_.getU(i, j), nsSolver_.getV(i, j), 0.0};
                        if (uVec.norm() > 0.02) {
                            renderer.drawArrow({cx, cy, 0.0},
                                               {cx + uVec.x * 0.22, cy + uVec.y * 0.22, 0.0},
                                               {1.0f, 0.92f, 0.30f, 0.9f}, 0.07);
                        }
                    }
                }
            }

            // Extract 2D FVM Shallow-Water heightfield and anchor at RK4 fluid height activeTopY
            std::vector<double> fvmH = fvmSurfaceGrid_.extractWaterHeightfield();
            int fvmNx = fvmSurfaceGrid_.getNx();
            int fvmNz = fvmSurfaceGrid_.getNz();
            std::vector<double> surfaceHeights(fvmH.size(), activeTopY);
            int topBandJ = (3 * ny) / 4;

            double waveGain = 2.35; // Amplifies physical 2D FVM wave height for crisp 3D surface ripples
            for (int iz = 0; iz < fvmNz; ++iz) {
                for (int ix = 0; ix < fvmNx; ++ix) {
                    int fIdx = iz * fvmNx + ix;
                    double fvmWaveOffset = (fvmH[fIdx] - 1.0) * waveGain;
                    double vVert = nsSolver_.getV(std::min(ix, nx - 1), topBandJ);
                    double waveY = activeTopY + fvmWaveOffset + 0.11 * vVert;
                    surfaceHeights[fIdx] = std::max(tankBottom + 0.05,
                                                    dfsim::clampDouble(waveY, activeTopY - 0.38, activeTopY + 0.45));
                }
            }

            // Render translucent 3D water volume (Snell refraction, caustics, SSS, TIR, Jacobian foam)
            renderer.drawWaterSurface(surfaceHeights, fvmNx, fvmNz,
                                      tankLeft, tankRight, -1.1, 1.1, tankBottom,
                                      mixedFluidCol, simTime_, true);

            // Render 3D surface splash rings, crown lift & submerged bubble plume scaled by kinetic impact energy
            if (st.qInRateM3s > 1e-7 && inletVelMs_ > 0.05) {
                double jetReach  = dfsim::clampDouble(0.32 + 0.24 * inletVelMs_, 0.32, 1.50);
                double impactX   = tankLeft + jetReach;
                double impactY   = activeTopY + 0.008;
                double velNorm   = inletVelMs_ / 2.0;
                double kinEnergy = dfsim::clampDouble(velNorm * velNorm, 0.15, 6.5);
                double viscAtten = dfsim::clampDouble(1.0 / (1.0 + 0.35 * std::log10(1.0 + props.viscosity * 1000.0)), 0.35, 1.0);

                constexpr int kRings = 4;
                constexpr int kRingSegs = 40;
                for (int rIdx = 0; rIdx < kRings; ++rIdx) {
                    double phase     = std::fmod(simTime_ * (1.00 + 0.32 * velNorm) + rIdx * (1.0 / kRings), 1.0);
                    double ringRad   = (0.09 + 0.78 * phase) * std::pow(velNorm, 0.72) * viscAtten;
                    double crownLift = 0.022 * std::pow(kinEnergy, 0.55) * viscAtten * (1.0 - phase);
                    float fadeAlpha  = static_cast<float>(0.88 * (1.0 - phase) * (1.0 - phase));

                    Color4 foamRingCol{
                        std::min(1.0f, mixedFluidCol.r * 0.22f + 0.78f),
                        std::min(1.0f, mixedFluidCol.g * 0.22f + 0.78f),
                        std::min(1.0f, mixedFluidCol.b * 0.22f + 0.78f),
                        fadeAlpha
                    };

                    std::vector<dfsim::Vec3d> ringPts;
                    ringPts.reserve(kRingSegs);
                    for (int s = 0; s < kRingSegs; ++s) {
                        double th = (2.0 * dfsim::Constants::PI * s) / kRingSegs;
                        // Elliptical stretch along +x at high inflow velocity
                        double stretchX = 1.0 + 0.25 * std::max(0.0, velNorm - 0.8);
                        double rx = dfsim::clampDouble(impactX + ringRad * stretchX * std::cos(th), tankLeft + 0.03, tankRight - 0.03);
                        double rz = dfsim::clampDouble(ringRad * std::sin(th), -1.06, 1.06);
                        ringPts.push_back({rx, impactY + crownLift, rz});
                    }
                    renderer.drawPolyline(ringPts, foamRingCol, true);
                }

                // Aerated white plunge collar right around the stream impact core
                double collarRad = 0.075 * std::pow(velNorm, 0.65);
                renderer.drawCircleOrCylinder({impactX, impactY - 0.008, 0.0}, collarRad, 0.0,
                                              {0.94f, 0.98f, 1.0f, 0.60f}, {1.0f, 1.0f, 1.0f, 0.88f}, false);

                // 3D Aerated entrained micro-bubbles plunging into the water column at high velocity
                if (velNorm > 0.75) {
                    constexpr int kPlungeBubbles = 12;
                    for (int b = 0; b < kPlungeBubbles; ++b) {
                        double bPhase = std::fmod(simTime_ * (1.8 + 0.22 * b + 0.35 * velNorm) + b * 0.19, 1.0);
                        double angle  = (2.0 * dfsim::Constants::PI * b) / kPlungeBubbles + simTime_ * 1.5;
                        double coneR  = (0.04 + 0.32 * bPhase) * std::pow(velNorm, 0.75);
                        double bx     = dfsim::clampDouble(impactX + coneR * std::cos(angle) + 0.28 * bPhase * velNorm,
                                                           tankLeft + 0.05, tankRight - 0.05);
                        double bz     = dfsim::clampDouble(coneR * std::sin(angle), -1.02, 1.02);
                        double by     = std::max(tankBottom + 0.08,
                                                 activeTopY - std::min(activeH * 0.72, 0.26 * std::pow(velNorm, 1.15)) * bPhase);
                        float bAlpha  = static_cast<float>(0.78 * (1.0 - bPhase));
                        renderer.drawSphere3D({bx, by, bz}, 0.022 * (1.0 - 0.35 * bPhase),
                                              {0.94f, 0.98f, 1.0f, bAlpha});
                    }
                }
            }

            // Render upper glass tank walls above the water level up to tankTop
            Color4 glassTopCol{0.65f, 0.92f, 0.72f, 0.65f};

            std::vector<dfsim::Vec3d> frontRim = {
                {tankLeft, tankBottom,  1.1}, {tankRight, tankBottom,  1.1},
                {tankRight, tankTop,    1.1}, {tankLeft, tankTop,      1.1}
            };
            std::vector<dfsim::Vec3d> backRim = {
                {tankLeft, tankBottom, -1.1}, {tankRight, tankBottom, -1.1},
                {tankRight, tankTop,   -1.1}, {tankLeft, tankTop,     -1.1}
            };
            renderer.drawPolyline(frontRim, glassTopCol, true);
            renderer.drawPolyline(backRim, glassTopCol, true);
            for (size_t k = 0; k < 4; ++k) {
                renderer.drawLine(frontRim[k], backRim[k], glassTopCol);
            }
        }
    }

    void renderTelemetryHUD() override {
        const auto& st = tankSolver_.getTankState();
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        ImGui::Text("Press Tab to toggle 2D / 3D Tank View | Space to Pause | T to Reset");
        ImGui::Text("Fluid: %s (rho = %.1f kg/m^3, mu = %.4e Pa*s)",
                    props.name.c_str(), props.density, props.viscosity);
        ImGui::Text("Tank Volume V(t) = %.4f m^3 (%.2f L) | Height h(t) = %.3f m | Net dV = %+.2f L",
                    st.fluidVolumeM3, st.fluidVolumeM3 * 1000.0, st.fluidHeightM,
                    (cumVolInM3_ - cumVolOutM3_) * 1000.0);
        ImGui::Text("Inflow: Q_in = %.3f L/s (Total In = %.2f L) | Outflow: Q_out = %.3f L/s (Total Out = %.2f L) | v_out = %.2f m/s",
                    st.qInRateM3s * 1000.0, cumVolInM3_ * 1000.0,
                    st.qOutRateM3s * 1000.0, cumVolOutM3_ * 1000.0, st.vOutSpeedMs);
        ImGui::Text("Dissolved Solute Q(t) = %.3f kg | Concentration c(t) = %.3f kg/m^3 | FVM Wave Speed = %.2f m/s",
                    st.soluteMassKg, st.concentration, fvmSurfaceGrid_.computeMaxWaveSpeed());
    }

    void renderControlsWindow(Camera&) override {
        if (ImGui::Combo("Fluid Medium", &fluidTypeIdx_,
                         "Water (20 C)\0Maple / Corn Syrup\0SAE 30 Motor Oil\0Honey\0Mercury (Hg)\0")) {
            resetSimTime();
            reset();
        }

        float vIn = static_cast<float>(inletVelMs_);
        if (ImGui::SliderFloat("Inlet Flow Velocity v_in (m/s)", &vIn, 0.0f, 6.0f, "%.2f m/s")) {
            inletVelMs_ = static_cast<double>(vIn);
        }

        float cIn = static_cast<float>(inletConcKgM3_);
        if (ImGui::SliderFloat("Inlet Solute Conc c_in (kg/m^3)", &cIn, 0.0f, 60.0f, "%.1f kg/m^3")) {
            inletConcKgM3_ = static_cast<double>(cIn);
        }

        float aInCm2 = static_cast<float>(inletAreaM2_ * 1e4);
        if (ImGui::SliderFloat("Inlet Pipe Area A_in (cm^2)", &aInCm2, 5.0f, 80.0f, "%.1f cm^2")) {
            inletAreaM2_ = static_cast<double>(aInCm2) * 1e-4;
        }

        float aOutCm2 = static_cast<float>(outletAreaM2_ * 1e4);
        if (ImGui::SliderFloat("Outlet Orifice Area A_out (cm^2)", &aOutCm2, 5.0f, 80.0f, "%.1f cm^2")) {
            outletAreaM2_ = static_cast<double>(aOutCm2) * 1e-4;
        }

        ImGui::Checkbox("Constant Volume Mode (Q_out = Q_in)", &matchInflowToOutflow_);
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Checked: Q_out matches Q_in (classic constant-volume mixing ODE).\nUnchecked: Q_out is governed by viscous Torricelli gravity drainage.");
        }

        float h0 = static_cast<float>(initHeightM_);
        float q0 = static_cast<float>(initSoluteKg_);
        if (ImGui::SliderFloat("Initial Fluid Height h_0 (m)", &h0, 0.2f, 2.0f, "%.2f m")) {
            initHeightM_ = static_cast<double>(h0);
            resetSimTime();
            reset();
        }
        if (ImGui::SliderFloat("Initial Solute Mass Q_0 (kg)", &q0, 0.0f, 50.0f, "%.1f kg")) {
            initSoluteKg_ = static_cast<double>(q0);
            resetSimTime();
            reset();
        }

        ImGui::Checkbox("Show Navier-Stokes Velocity Arrows", &showVelocityArrows_);
        ImGui::Checkbox("Show Flowing Tracer Particles", &showTracers_);
        if (ImGui::Button("Drop FVM Surface Splash")) {
            // Negative deltaH depresses the impact center and pushes an annular wave crest outward
            fvmSurfaceGrid_.addWaterSplash(0.50, 0.50, -0.20, 0.60);
        }
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream live mixing & flow telemetry...");
            return;
        }

        ImGui::Checkbox("Auto-Fit Y-Axis", &autoFitYAxis_);
        ImGui::SameLine();
        ImGui::TextDisabled("(Uncheck to manually zoom/pan Y-axis)");
        ImPlotCond yLimitCond = autoFitYAxis_ ? ImPlotCond_Always : ImPlotCond_Once;

        auto [minQIt, maxQIt]     = std::minmax_element(qSoluteRk4Hist_.begin(), qSoluteRk4Hist_.end());
        auto [minQexIt, maxQexIt] = std::minmax_element(qSoluteExactHist_.begin(), qSoluteExactHist_.end());
        double solMin = std::max(0.0, std::min(*minQIt, *minQexIt) * 0.96);
        double solMax = std::max(1.0, std::max(*maxQIt, *maxQexIt) * 1.04);

        if (ImPlot::BeginPlot("Dissolved Solute Mass Q(t): RK4 Numerical vs Analytical Solution", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Time t (s)", "Solute Mass Q (kg)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, solMin, solMax, yLimitCond);
            ImPlot::PlotLine("RK4 Numerical Q(t)", tHist_.data(), qSoluteRk4Hist_.data(),
                             static_cast<int>(tHist_.size()));
            if (matchInflowToOutflow_) {
                ImPlot::PlotLine("Analytical Q(t) = Q_L + (Q_0 - Q_L)e^{-(r/V)t}",
                                 tHist_.data(), qSoluteExactHist_.data(),
                                 static_cast<int>(tHist_.size()));
            }
            ImPlot::EndPlot();
        }

        auto [minQinIt, maxQinIt]   = std::minmax_element(qInHist_.begin(), qInHist_.end());
        auto [minQoutIt, maxQoutIt] = std::minmax_element(qOutHist_.begin(), qOutHist_.end());
        double flowMin = std::min({0.0, *minQinIt, *minQoutIt});
        double flowMax = std::max({0.5, *maxQinIt, *maxQoutIt}) * 1.15;

        if (ImPlot::BeginPlot("Volumetric Flow Rates Q_in(t) vs Q_out(t) [L/s]", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Time t (s)", "Flow Rate (L/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, flowMin, flowMax, yLimitCond);
            ImPlot::PlotLine("Inflow Q_in (L/s)", tHist_.data(), qInHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Outflow Q_out (L/s)", tHist_.data(), qOutHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        auto [minVolIt, maxVolIt] = std::minmax_element(volLitersHist_.begin(), volLitersHist_.end());
        double volMin = std::max(0.0, *minVolIt * 0.92 - 5.0);
        double volMax = std::max(50.0, *maxVolIt * 1.08 + 5.0);

        if (ImPlot::BeginPlot("Tank Fluid Volume V(t) [Liters]", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Time t (s)", "Volume V (L)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, volMin, volMax, yLimitCond);
            ImPlot::PlotLine("Tank Volume V(t) (L)", tHist_.data(), volLitersHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset3D({0.0, -0.2, 0.0}, 6.8, 28.0, 22.0);
    }

private:
    static Color4 getFluidColor(dfsim::FluidType type) {
        switch (type) {
            case dfsim::FluidType::Water:    return {0.20f, 0.65f, 0.95f, 0.85f};
            case dfsim::FluidType::Syrup:    return {0.72f, 0.35f, 0.10f, 0.90f};
            case dfsim::FluidType::MotorOil: return {0.65f, 0.52f, 0.15f, 0.88f};
            case dfsim::FluidType::Honey:    return {0.92f, 0.68f, 0.12f, 0.92f};
            case dfsim::FluidType::Mercury:  return {0.75f, 0.78f, 0.82f, 0.95f};
            case dfsim::FluidType::Custom:   return {0.30f, 0.85f, 0.70f, 0.85f};
        }
        return {0.20f, 0.65f, 0.95f, 0.85f};
    }

    dfsim::FluidSystemSolver tankSolver_;
    dfsim::NavierStokes2D nsSolver_;
    dfsim::FiniteVolumeGrid fvmSurfaceGrid_;
    int fluidTypeIdx_  = 0;
    bool autoFitYAxis_ = true;

    // Tank physical dimensions & initial state
    double tankAreaM2_           = 0.50;
    double maxTankHeightM_       = 2.00;
    double initHeightM_          = 1.20;
    double initSoluteKg_         = 25.0;
    double inletAreaM2_          = 0.0025;
    double outletAreaM2_         = 0.0020;
    double inletVelMs_           = 1.60;
    double inletConcKgM3_        = 10.0;
    bool matchInflowToOutflow_   = true;
    double cumVolInM3_           = 0.0;
    double cumVolOutM3_          = 0.0;

    bool showVelocityArrows_     = true;
    bool showTracers_            = true;

    std::vector<dfsim::Vec3d> tracers_;
    std::vector<double> tHist_;
    std::vector<double> qSoluteRk4Hist_;
    std::vector<double> qSoluteExactHist_;
    std::vector<double> qInHist_;
    std::vector<double> qOutHist_;
    std::vector<double> heightHist_;
    std::vector<double> volLitersHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::MixingTankChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
