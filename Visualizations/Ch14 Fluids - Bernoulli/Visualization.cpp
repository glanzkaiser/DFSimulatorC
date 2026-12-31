#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/FluidNavierStokes.h>
#include <dfsimulatorc++/FiniteVolumeGrid.h>
#include <dfsimulatorc++/GasMedium.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"
#include <stb_image.h>

namespace dfsim_ui {

enum class FluidDemoMode {
    NavierStokesChannel = 0,
    VenturiBernoulli    = 1,
    ArchimedesBuoyancy  = 2
};

class FluidsBernoulliChapter : public ChapterBase {
public:
    FluidsBernoulliChapter()
        : nsGrid_(56, 40, 2.0, 1.4),
          fvmWaterGrid_(64, 1, 32, 6.4, 1.0, 2.8) {
        fvmWaterGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter VIII (Halliday Ch. 14): Navier-Stokes Fluids, Venturi & FVM Buoyancy";
    }

    std::string getChapterHeading() const override {
        switch (demoMode_) {
            case FluidDemoMode::NavierStokesChannel:
                return "Fluids : 2D/3D Incompressible Navier-Stokes Solver (Water / Syrup / Oil / Honey / Mercury)";
            case FluidDemoMode::VenturiBernoulli:
                return "Fluids : Continuity Equation & Bernoulli Venturi Meter";
            case FluidDemoMode::ArchimedesBuoyancy:
                return "Fluids : Hydrostatic Pressure & 2D FVM Shallow-Water Buoyancy Tank";
        }
        return "DFSimulatorC++ Fluids";
    }

    void reset() override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        nsGrid_.reset();
        nsGrid_.setFluid(props);
        nsGrid_.setInflowLeft(inflowSpeed_, 1.0);

        blockY_      = 1.6;
        blockVy_     = 0.0;
        waterLevelY_ = 0.0;

        // Initialize 2D Shallow-Water FVM grid (64 x 1 x 32 = 2,048 cells, lightweight for older CPUs)
        fvmWaterGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        fvmWaterGrid_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});
        fvmWaterGrid_.reset(1.0, 101325.0, 293.15);

        tHist_.clear();
        yHist_.clear();
        fbHist_.clear();
    }

    void stepPhysics(double dt) override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        if (demoMode_ == FluidDemoMode::NavierStokesChannel) {
            nsGrid_.setFluid(props);
            nsGrid_.setInflowLeft(inflowSpeed_, 1.0);
            for (int sub = 0; sub < 4; ++sub) {
                nsGrid_.step(dt * 0.25);
            }
        } else if (demoMode_ == FluidDemoMode::ArchimedesBuoyancy) {
            double side = 0.8;
            double volTotal = side * side * side;
            double massObj = objectDensity_ * volTotal;

            const double tankArea = 6.4 * 2.8;
            double bottomY = blockY_ - 0.5 * side;
            double submergedDepth = dfsim::clampDouble(waterLevelY_ - bottomY, 0.0, side);
            double volSub = side * side * submergedDepth;

            waterLevelY_ = volSub / tankArea;

            double fGravity = -massObj * dfsim::Constants::g_EARTH;
            double fBuoyant = dfsim::FluidSystemSolver::computeBuoyantForce(props, volSub);
            double dragCoeff = 6.0 * dfsim::Constants::PI * props.viscosity * (0.5 * side) +
                               0.5 * props.density * (side * side) * std::abs(blockVy_);
            double fDrag = (submergedDepth > 0.0) ? (-dragCoeff * blockVy_) : 0.0;

            // Net external force with tank-floor normal support when resting on the bottom
            double netForce = fGravity + fBuoyant + fDrag;
            const double floorY = -2.2 + 0.5 * side;
            if (blockY_ <= floorY && netForce < 0.0) {
                netForce = 0.0;
            }

            // Virtual (added) mass of entrained fluid (C_m ~ 0.6 for a cube)
            constexpr double kAddedMassCoeff = 0.6;
            double addedMass = kAddedMassCoeff * props.density * volSub;
            double effectiveMass = massObj + addedMass;

            double ay = netForce / effectiveMass;
            blockVy_ += ay * dt;
            blockY_ += blockVy_ * dt;

            if (blockY_ < floorY) {
                blockY_ = floorY;
                if (blockVy_ < 0.0) blockVy_ = 0.0;
            }

            // Couple block motion into the 2D Shallow-Water FVM solver with depth attenuation
            double depthBelowSurface = waterLevelY_ - blockY_;
            double surfaceProximity = std::exp(-std::max(0.0, depthBelowSurface) * 1.5);
            if (submergedDepth > 0.0 && std::abs(blockVy_) > 0.02 && surfaceProximity > 0.05) {
                // Positive blockVy_ lifts the center; negative blockVy_ depresses the center & pushes an annular crest outward
                double splashMag = dfsim::clampDouble(blockVy_ * 0.045 * surfaceProximity * dt * 60.0, -0.06, 0.06);
                fvmWaterGrid_.addWaterSplash(0.50, 0.50, splashMag, 0.55);
                fvmWaterGrid_.addMomentumImpulse(0.42, 0.50, 0.50, {-std::abs(blockVy_) * 0.12 * surfaceProximity * dt, 0.0, 0.0}, 0.45);
                fvmWaterGrid_.addMomentumImpulse(0.58, 0.50, 0.50, { std::abs(blockVy_) * 0.12 * surfaceProximity * dt, 0.0, 0.0}, 0.45);
            }

            // Step FVM Shallow-Water PDE solver with CFL < 0.45
            fvmWaterGrid_.step(dt, 0.45);

            // Apply viscous surface damping proportional to fluid viscosity (Honey/Syrup damp waves faster than Water)
            double viscDamp = dfsim::clampDouble(1.0 - 0.015 * std::log10(1.0 + props.viscosity * 1000.0) * dt * 60.0, 0.92, 0.999);
            int nx = fvmWaterGrid_.getNx();
            int nz = fvmWaterGrid_.getNz();
            for (int k = 0; k < nz; ++k) {
                for (int i = 0; i < nx; ++i) {
                    auto& cell = fvmWaterGrid_.atMutable(i, 0, k);
                    cell.rho = 1.0 + (cell.rho - 1.0) * viscDamp;
                    cell.u *= viscDamp;
                    cell.w *= viscDamp;
                }
            }

            if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.015) {
                if (tHist_.size() >= 1200) {
                    tHist_.erase(tHist_.begin());
                    yHist_.erase(yHist_.begin());
                    fbHist_.erase(fbHist_.begin());
                }
                tHist_.push_back(simTime_);
                yHist_.push_back(blockY_);
                fbHist_.push_back(fBuoyant * 1e-3); // kN
            }
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        Color4 fluidCol = getFluidColor(props.type);

        if (demoMode_ == FluidDemoMode::NavierStokesChannel) {
            int nx = nsGrid_.getNx();
            int ny = nsGrid_.getNy();
            double totalW = 8.0;
            double totalH = 5.6;
            double cw = totalW / nx;
            double ch = totalH / ny;

            std::vector<double> dyeField(nx * ny);
            std::vector<double> speedField(nx * ny);
            for (int j = 0; j < ny; ++j) {
                for (int i = 0; i < nx; ++i) {
                    int idx = j * nx + i;
                    dyeField[idx] = nsGrid_.getDye(i, j);
                    speedField[idx] = nsGrid_.getSpeed(i, j);
                }
            }

            if (!is3D) {
                renderer.drawNavierStokesField(dyeField, speedField, nx, ny,
                                               -4.0, 4.0, -2.8, 2.8,
                                               fluidCol, simTime_, false);

                for (int j = 2; j < ny - 1; j += 4) {
                    for (int i = 2; i < nx - 1; i += 4) {
                        double cx = -4.0 + (i + 0.5) * cw;
                        double cy = -2.8 + (j + 0.5) * ch;
                        dfsim::Vec3d velVec{nsGrid_.getU(i, j), nsGrid_.getV(i, j), 0.0};
                        if (velVec.norm() > 0.02) {
                            renderer.drawArrow({cx, cy, 0.05}, {cx + velVec.x * 0.22, cy + velVec.y * 0.22, 0.05},
                                               {1.0f, 0.92f, 0.30f, 0.95f}, 0.08);
                        }
                    }
                }
            } else {
                renderer.setWaterLevel(2.8, simTime_);
                constexpr int kSurfNz = 24;
                std::vector<double> channelSurface(nx * kSurfNz);
                for (int iz = 0; iz < kSurfNz; ++iz) {
                    double z = -1.4 + (2.8 * iz) / (kSurfNz - 1);
                    double wallProfile = 1.0 - 0.35 * (z / 1.4) * (z / 1.4);
                    for (int ix = 0; ix < nx; ++ix) {
                        double topSpd = nsGrid_.getSpeed(ix, ny - 2);
                        double ripple = 0.06 * wallProfile * std::sin(ix * 0.35 - simTime_ * 4.5) * std::min(2.0, topSpd)
                                      + 0.025 * std::cos(z * 4.0 + simTime_ * 2.5);
                        channelSurface[iz * nx + ix] = 2.8 + ripple;
                    }
                }

                // 1. Draw the 3D interior velocity arrows first
                const double zSlices[3] = {-0.95, 0.0, 0.95};
                for (double zPos : zSlices) {
                    double zDragFactor = 1.0 - 0.55 * (zPos / 1.4) * (zPos / 1.4);
                    for (int j = 3; j < ny - 2; j += 6) {
                        for (int i = 3; i < nx - 2; i += 6) {
                            double cx = -4.0 + (i + 0.5) * cw;
                            double cy = -2.8 + (j + 0.5) * ch;
                            dfsim::Vec3d velVec{nsGrid_.getU(i, j) * zDragFactor,
                                                nsGrid_.getV(i, j) * zDragFactor,
                                                0.0};
                            if (velVec.norm() > 0.02) {
                                renderer.drawArrow({cx, cy, zPos},
                                                   {cx + velVec.x * 0.25, cy + velVec.y * 0.25, zPos},
                                                   {1.0f, 0.92f, 0.30f, 0.90f}, 0.08);
                            }
                        }
                    }
                }

                // 2. Draw the 3D volumetric water body & wavy free surface last (no center plate)
                renderer.drawWaterSurface(channelSurface, nx, kSurfNz,
                                          -4.0, 4.0, -1.4, 1.4, -2.8,
                                          fluidCol, simTime_, true);
            }

        } else if (demoMode_ == FluidDemoMode::VenturiBernoulli) {
            double r1 = 1.2;
            double r2 = r1 * std::sqrt(throatAreaRatio_);

            double area1 = dfsim::Constants::PI * r1 * r1;
            double area2 = area1 * throatAreaRatio_;
            double deltaP = dfsim::FluidSystemSolver::computeVenturiPressureDrop(props, area1, area2, pipeV1_);
            double headDrop = dfsim::clampDouble(deltaP / (props.density * dfsim::Constants::g_EARTH), 0.0, 2.2);

            double h1 = 2.4;
            double h2 = std::max(0.15, h1 - headDrop);

            float pipeAlpha = is3D ? 0.48f : 0.85f;
            Color4 highPressCol = pressureToJetColor(1.0, pipeAlpha);
            Color4 lowPressCol  = pressureToJetColor(h2 / h1, pipeAlpha);

            if (!is3D) {
                renderer.drawBox({-2.85, 0.0, 0.0}, {1.65, r1, 0.6}, 0.0, highPressCol, {0.85f, 0.9f, 0.95f, 1.0f}, false);
                renderer.drawBox({ 0.00, 0.0, 0.0}, {1.20, r2, 0.6}, 0.0, lowPressCol,  {0.85f, 0.9f, 0.95f, 1.0f}, false);
                renderer.drawBox({ 2.85, 0.0, 0.0}, {1.65, r1, 0.6}, 0.0, highPressCol, {0.85f, 0.9f, 0.95f, 1.0f}, false);

                Color4 manomHigh = pressureToJetColor(1.0, 0.92f);
                Color4 manomLow  = pressureToJetColor(h2 / h1, 0.92f);
                renderer.drawBox({-2.5, r1 + 0.5 * h1, 0.0}, {0.18, 0.5 * h1, 0.2}, 0.0, manomHigh, {1, 1, 1, 0.95f}, false);
                renderer.drawBox({ 0.0, r2 + 0.5 * h2, 0.0}, {0.18, 0.5 * h2, 0.2}, 0.0, manomLow,  {1, 1, 1, 0.95f}, false);
            } else {
                auto drawPipeWaterSegment = [&](double xMin, double xMax, double halfH, double halfZ,
                                                double speed, const Color4& col) {
                    constexpr int kSegNx = 24;
                    constexpr int kSegNz = 12;
                    std::vector<double> surfH(kSegNx * kSegNz);
                    double dx = (xMax - xMin) / (kSegNx - 1);
                    for (int iz = 0; iz < kSegNz; ++iz) {
                        for (int ix = 0; ix < kSegNx; ++ix) {
                            double x = xMin + ix * dx;
                            double wave = 0.035 * std::sin(x * 3.2 - simTime_ * speed * 3.0)
                                        + 0.020 * std::cos(iz * 0.9 + simTime_ * 2.5);
                            surfH[iz * kSegNx + ix] = halfH + wave;
                        }
                    }
                    renderer.setWaterLevel(halfH, simTime_);
                    renderer.drawWaterSurface(surfH, kSegNx, kSegNz,
                                              xMin, xMax, -halfZ, halfZ, -halfH,
                                              col, simTime_, true);
                };

                double v2 = pipeV1_ / throatAreaRatio_;
                drawPipeWaterSegment(-4.50, -1.20, r1, 0.60, pipeV1_, highPressCol);
                drawPipeWaterSegment(-1.20,  1.20, r2, 0.60, v2,      lowPressCol);
                drawPipeWaterSegment( 1.20,  4.50, r1, 0.60, pipeV1_, highPressCol);

                Color4 manomHigh = pressureToJetColor(1.0, 0.85f);
                Color4 manomLow  = pressureToJetColor(h2 / h1, 0.85f);
                std::vector<double> flatCap(16, 0.0);

                std::fill(flatCap.begin(), flatCap.end(), r1 + h1);
                renderer.setWaterLevel(r1 + h1, simTime_);
                renderer.drawWaterSurface(flatCap, 4, 4, -2.68, -2.32, -0.2, 0.2, r1, manomHigh, simTime_, true);

                std::fill(flatCap.begin(), flatCap.end(), r2 + h2);
                renderer.setWaterLevel(r2 + h2, simTime_);
                renderer.drawWaterSurface(flatCap, 4, 4, -0.18,  0.18, -0.2, 0.2, r2, manomLow,  simTime_, true);
            }

            double v2 = pipeV1_ / throatAreaRatio_;
            double phase = std::fmod(simTime_ * pipeV1_, 1.1);
            double arrowZ = is3D ? 0.68 : 0.15;
            const double yOffsets[3] = {-0.45, 0.0, 0.45};

            for (double yFrac : yOffsets) {
                for (int k = -4; k <= 4; ++k) {
                    double xDot = -4.3 + phase + k * 1.1;
                    if (xDot > -4.4 && xDot < 4.3) {
                        bool inThroat = (std::abs(xDot) < 1.2);
                        double spd = inThroat ? v2 : pipeV1_;
                        double yStream = yFrac * (inThroat ? r2 : r1);
                        double arrowLen = std::min(0.85, 0.22 * spd);
                        renderer.drawArrow({xDot, yStream, arrowZ}, {xDot + arrowLen, yStream, arrowZ},
                                           {1.0f, 0.96f, 0.40f, 1.0f}, 0.12);
                    }
                }
            }

        } else if (demoMode_ == FluidDemoMode::ArchimedesBuoyancy) {
            renderer.setWaterLevel(waterLevelY_, simTime_);
            Color4 blockFill = (objectDensity_ < 1200.0)
                ? Color4{0.76f, 0.52f, 0.28f, 1.0f}
                : Color4{0.72f, 0.75f, 0.80f, 1.0f};
            Color4 blockEdge = (objectDensity_ < 1200.0)
                ? Color4{0.95f, 0.74f, 0.45f, 1.0f}
                : Color4{0.90f, 0.93f, 0.98f, 1.0f};
            renderer.drawBox({0.0, blockY_, 0.0}, {0.4, 0.4, 0.4}, 0.0, blockFill, blockEdge, is3D);

            // Extract 2D FVM Shallow-Water heightfield and offset to world waterLevelY_
            std::vector<double> fvmH = fvmWaterGrid_.extractWaterHeightfield();
            int fvmNx = fvmWaterGrid_.getNx();
            int fvmNz = fvmWaterGrid_.getNz();
            std::vector<double> worldHeights(fvmH.size());
            for (size_t i = 0; i < fvmH.size(); ++i) {
                worldHeights[i] = waterLevelY_ + (fvmH[i] - 1.0);
            }

            if (is3D) {
                renderer.drawWaterSurface(worldHeights, fvmNx, fvmNz,
                                          -3.2, 3.2, -1.4, 1.4, -2.2,
                                          fluidCol, simTime_, true);
            } else {
                // 2D Orthographic cross-section of the FVM wave tank
                int midZ = fvmNz / 2;
                double dx = 6.4 / (fvmNx - 1);
                std::vector<dfsim::Vec3d> waveLine;
                waveLine.reserve(fvmNx);
                for (int i = 0; i < fvmNx; ++i) {
                    waveLine.push_back({-3.2 + i * dx, worldHeights[midZ * fvmNx + i], 0.0});
                }
                renderer.drawPolyline(waveLine, fluidCol, false);

                std::vector<dfsim::Vec3d> tankWalls = {
                    {-3.2, 0.8, 0.0}, {-3.2, -2.2, 0.0}, {3.2, -2.2, 0.0}, {3.2, 0.8, 0.0}
                };
                renderer.drawPolyline(tankWalls, {0.75f, 0.85f, 0.95f, 0.85f}, false);
            }
        }
    }

    void renderTelemetryHUD() override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        ImGui::Text("Active Fluid: %s | Density rho = %.1f kg/m^3 | Viscosity mu = %.4e Pa*s",
                    props.name.c_str(), props.density, props.viscosity);

        if (demoMode_ == FluidDemoMode::NavierStokesChannel) {
            double re = nsGrid_.computeReynoldsNumber(inflowSpeed_, 1.4);
            ImGui::Text("Inlet Flow Speed = %.2f m/s | Reynolds Number Re = %.1f (%s)",
                        inflowSpeed_, re, (re < 2000.0) ? "Laminar Regime" : "Turbulent Regime");
        } else if (demoMode_ == FluidDemoMode::VenturiBernoulli) {
            double area1 = 1.0;
            double area2 = throatAreaRatio_;
            double v2 = pipeV1_ / throatAreaRatio_;
            double deltaP = dfsim::FluidSystemSolver::computeVenturiPressureDrop(props, area1, area2, pipeV1_);
            ImGui::Text("Wide Speed v1 = %.2f m/s -> Throat Speed v2 = %.2f m/s", pipeV1_, v2);
            ImGui::Text("Bernoulli Venturi Pressure Drop (P1 - P2) = %.2f Pa (%.3f kPa)",
                        deltaP, deltaP * 1e-3);
        } else {
            double side = 0.8;
            double volTotal = side * side * side;
            double massObj = objectDensity_ * volTotal;
            double submergedDepth = dfsim::clampDouble(waterLevelY_ - (blockY_ - 0.5 * side), 0.0, side);
            double volSub = side * side * submergedDepth;
            double fBuoyant = dfsim::FluidSystemSolver::computeBuoyantForce(props, volSub);
            double fWeight = massObj * dfsim::Constants::g_EARTH;
            double submergedPct = (submergedDepth / side) * 100.0;

            constexpr double kAddedMassCoeff = 0.6;
            double addedMass = kAddedMassCoeff * props.density * volSub;
            double effectiveMass = massObj + addedMass;

            ImGui::Text("Object Density rho_obj = %.0f kg/m^3 | Submerged Volume = %.1f%% | Water Level y_w = %+.4f m",
                        objectDensity_, submergedPct, waterLevelY_);
            ImGui::Text("Mass m_obj = %.2f kg | Virtual Added Mass m_added = %.2f kg | Effective Mass m_eff = %.2f kg",
                        massObj, addedMass, effectiveMass);
            ImGui::Text("Buoyant Force F_b = %.2f N | Weight F_g = %.2f N | Net Force = %.2f N",
                        fBuoyant, fWeight, fBuoyant - fWeight);
            ImGui::Text("Vertical Position y = %.3f m | Velocity v_y = %.3f m/s | FVM Wave Speed = %.2f m/s",
                        blockY_, blockVy_, fvmWaterGrid_.computeMaxWaveSpeed());
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int curMode = static_cast<int>(demoMode_);
        if (ImGui::Combo("Fluids Topic", &curMode,
                         "2D/3D Navier-Stokes Channel Flow\0Venturi Meter Pressure Drop\0Archimedes Buoyancy & 2D FVM Waves\0")) {
            demoMode_ = static_cast<FluidDemoMode>(curMode);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        // Preserve current 2D/3D view mode when switching fluid medium
        if (ImGui::Combo("Fluid Medium", &fluidTypeIdx_,
                         "Water (20 C)\0Maple / Corn Syrup\0SAE 30 Motor Oil\0Honey\0Mercury (Hg)\0")) {
            resetSimTime();
            reset();
        }

        const auto props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        ImGui::Text("rho = %.1f kg/m^3 | mu = %.4e Pa*s", props.density, props.viscosity);
        ImGui::Separator();

        if (demoMode_ == FluidDemoMode::NavierStokesChannel) {
            float vIn = static_cast<float>(inflowSpeed_);
            if (ImGui::SliderFloat("Inlet Flow Speed v_in (m/s)", &vIn, 0.1f, 5.0f, "%.2f m/s")) {
                inflowSpeed_ = static_cast<double>(vIn);
            }
        } else if (demoMode_ == FluidDemoMode::VenturiBernoulli) {
            float v1 = static_cast<float>(pipeV1_);
            float ar = static_cast<float>(throatAreaRatio_);
            if (ImGui::SliderFloat("Wide Pipe Speed v_1 (m/s)", &v1, 0.2f, 8.0f, "%.2f m/s")) {
                pipeV1_ = static_cast<double>(v1);
            }
            if (ImGui::SliderFloat("Throat Area Ratio (A_2 / A_1)", &ar, 0.10f, 0.85f, "%.2f")) {
                throatAreaRatio_ = static_cast<double>(ar);
            }

            double dpKPa = dfsim::FluidSystemSolver::computeVenturiPressureDrop(props, 1.0, throatAreaRatio_, pipeV1_) * 1e-3;
            ImGui::Separator();
            ImGui::Text("Static Pressure Jet Colormap:");
            ImGui::TextColored(ImVec4(0.95f, 0.20f, 0.20f, 1.0f), "  High Pressure P1  (Wide Pipe, Slow v1)");
            ImGui::TextColored(ImVec4(0.20f, 0.90f, 0.45f, 1.0f), "  -%.2f kPa         (Transition Zone)", dpKPa * 0.5);
            ImGui::TextColored(ImVec4(0.20f, 0.45f, 0.98f, 1.0f), "  -%.2f kPa         (Throat P2, Fast v2)", dpKPa);
        } else if (demoMode_ == FluidDemoMode::ArchimedesBuoyancy) {
            float rhoObj = static_cast<float>(objectDensity_);
            if (ImGui::SliderFloat("Block Density rho_obj (kg/m^3)", &rhoObj, 100.0f, 3000.0f, "%.0f kg/m^3")) {
                objectDensity_ = static_cast<double>(rhoObj);
            }
            if (ImGui::Button("Wood Block (600 kg/m^3)")) {
                objectDensity_ = 600.0;
                resetSimTime();
                reset();
            }
            ImGui::SameLine();
            if (ImGui::Button("Aluminum Block (2700 kg/m^3)")) {
                objectDensity_ = 2700.0;
                resetSimTime();
                reset();
            }
            if (ImGui::Button("Trigger FVM Surface Ripple")) {
                fvmWaterGrid_.addWaterSplash(0.50, 0.50, -0.18, 0.65);
            }
        }
    }

    void renderPlotsWindow() override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        ImGui::Checkbox("Auto-Fit Y-Axis", &autoFitYAxis_);
        ImGui::SameLine();
        ImGui::TextDisabled("(Uncheck to manually zoom/pan Y-axis)");
        ImPlotCond yLimitCond = autoFitYAxis_ ? ImPlotCond_Always : ImPlotCond_Once;

        if (demoMode_ == FluidDemoMode::NavierStokesChannel) {
            int nx = nsGrid_.getNx();
            int midY = nsGrid_.getNy() / 2;
            std::vector<double> xGrid(nx), speedProfile(nx);
            for (int i = 0; i < nx; ++i) {
                xGrid[i] = (i + 0.5) * nsGrid_.getDx();
                speedProfile[i] = nsGrid_.getSpeed(i, midY);
            }
            auto [minUIt, maxUIt] = std::minmax_element(speedProfile.begin(), speedProfile.end());
            double uMin = std::min(0.0, *minUIt);
            double uMax = std::max(0.5, *maxUIt * 1.15);

            if (ImPlot::BeginPlot("Centerline Flow Speed Profile u(x) [m/s]", ImVec2(-1, 355))) {
                ImPlot::SetupAxes("Channel Axial Position x (m)", "Flow Speed |u| (m/s)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
                ImPlot::SetupAxisLimits(ImAxis_Y1, uMin, uMax, yLimitCond);
                ImPlot::PlotLine("|u(x)| (m/s)", xGrid.data(), speedProfile.data(), nx);
                ImPlot::EndPlot();
            }
        } else if (demoMode_ == FluidDemoMode::VenturiBernoulli) {
            constexpr int kPts = 100;
            std::vector<double> ratioGrid(kPts), dpGrid(kPts);
            for (int i = 0; i < kPts; ++i) {
                double ar = 0.15 + 0.75 * (static_cast<double>(i) / (kPts - 1));
                ratioGrid[i] = ar;
                dpGrid[i] = dfsim::FluidSystemSolver::computeVenturiPressureDrop(props, 1.0, ar, pipeV1_) * 1e-3;
            }
            auto [minDpIt, maxDpIt] = std::minmax_element(dpGrid.begin(), dpGrid.end());
            double dpMin = std::min(0.0, *minDpIt);
            double dpMax = std::max(0.5, *maxDpIt * 1.12);

            if (ImPlot::BeginPlot("Venturi Pressure Drop (P1 - P2) vs Throat Area Ratio (A2/A1)", ImVec2(-1, 355))) {
                ImPlot::SetupAxes("Area Ratio A_2 / A_1", "Pressure Drop dP (kPa)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
                ImPlot::SetupAxisLimits(ImAxis_Y1, dpMin, dpMax, yLimitCond);
                ImPlot::PlotLine("dP(A2/A1) (kPa)", ratioGrid.data(), dpGrid.data(), kPts);

                double curDp = dfsim::FluidSystemSolver::computeVenturiPressureDrop(props, 1.0, throatAreaRatio_, pipeV1_) * 1e-3;
                ImPlot::PlotScatter("Current Operating Point", &throatAreaRatio_, &curDp, 1);
                ImPlot::EndPlot();
            }
        } else if (demoMode_ == FluidDemoMode::ArchimedesBuoyancy) {
            if (tHist_.empty()) {
                ImGui::Text("Press Play (Space) to stream live buoyancy telemetry...");
                return;
            }
            auto [minYIt, maxYIt]   = std::minmax_element(yHist_.begin(), yHist_.end());
            auto [minFbIt, maxFbIt] = std::minmax_element(fbHist_.begin(), fbHist_.end());
            double yMin = std::min({-1.0, *minYIt, *minFbIt}) * 1.12;
            double yMax = std::max({ 1.0, *maxYIt, *maxFbIt}) * 1.12;

            if (ImPlot::BeginPlot("Buoyant Oscillation Height y(t) & Buoyant Force F_b(t)", ImVec2(-1, 355))) {
                ImPlot::SetupAxes("Time t (s)", "Height (m) / Force (kN)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
                ImPlot::SetupAxisLimits(ImAxis_Y1, yMin, yMax, yLimitCond);
                ImPlot::PlotLine("Block Height y(t) (m)", tHist_.data(), yHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::PlotLine("Buoyant Force F_b (kN)", tHist_.data(), fbHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.0, 3.6);
    }

private:
    static Color4 pressureToJetColor(double normPressure, float alpha = 0.85f) {
        double t = dfsim::clampDouble(normPressure, 0.0, 1.0);
        float r = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 3.0), 0.0, 1.0));
        float g = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 2.0), 0.0, 1.0));
        float b = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 1.0), 0.0, 1.0));
        return {r, g, b, alpha};
    }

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

    FluidDemoMode demoMode_ = FluidDemoMode::NavierStokesChannel;
    int fluidTypeIdx_       = 0;
    bool autoFitYAxis_      = true;

    // Navier-Stokes Channel state
    dfsim::NavierStokes2D nsGrid_;
    double inflowSpeed_ = 1.4;

    // Venturi Meter state
    double pipeV1_          = 2.0;
    double throatAreaRatio_ = 0.35;

    // Archimedes Buoyancy & 2D Shallow-Water FVM state
    dfsim::FiniteVolumeGrid fvmWaterGrid_;
    double objectDensity_ = 600.0;
    double blockY_        = 1.6;
    double blockVy_       = 0.0;
    double waterLevelY_   = 0.0;

    std::vector<double> tHist_;
    std::vector<double> yHist_;
    std::vector<double> fbHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::FluidsBernoulliChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
