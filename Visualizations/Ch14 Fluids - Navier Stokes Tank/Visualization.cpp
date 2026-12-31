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

class NavierStokesTankChapter : public ChapterBase {
public:
    NavierStokesTankChapter()
        : nsSolver_(64, 36, 4.0, 2.25),
          fvmSurfaceGrid_(64, 1, 24, 8.0, 1.0, 2.4) {
        fvmSurfaceGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter VIII (Halliday Ch. 14): 2D/3D Navier-Stokes & 2D FVM Flow Tank";
    }

    std::string getChapterHeading() const override {
        return "Fluid Dynamics : Incompressible Navier-Stokes & 2D FVM Free-Surface Flow Tank";
    }

    void reset() override {
        tHist_.clear();
        qInHist_.clear();
        qOutHist_.clear();
        cOutHist_.clear();

        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        nsSolver_.reset();
        nsSolver_.setFluid(props);
        nsSolver_.setInflowLeft(inletVelX_, inletDyeConc_);

        // Reset lightweight 2D Shallow-Water FVM surface solver (64 x 1 x 24 = 1,536 cells)
        fvmSurfaceGrid_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        fvmSurfaceGrid_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});
        fvmSurfaceGrid_.reset(1.0, 101325.0, 293.15);

        // Seed 3D tracer particles inside tank [0, Lx] x [0, Ly] x [-0.7, +0.7]
        std::mt19937 rng(101);
        std::uniform_real_distribution<double> dx(0.1, 3.9);
        std::uniform_real_distribution<double> dy(0.1, 2.15);
        std::uniform_real_distribution<double> dz(-0.7, 0.7);
        tracers_.resize(220);
        for (auto& p : tracers_) {
            p = {dx(rng), dy(rng), dz(rng)};
        }
    }

    void stepPhysics(double dt) override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        nsSolver_.setFluid(props);
        nsSolver_.setInflowLeft(inletVelX_, inletDyeConc_);

        // Optional pulsed vertical stirring jet in center of tank
        if (enableStirrerJet_) {
            double stirFy = 3.5 * std::sin(simTime_ * 3.0);
            nsSolver_.addForceAndDye(0.5, 0.5, 0.0, stirFy * dt, 0.0, 0.25);

            // Couple stirrer oscillation into the 2D FVM free surface
            fvmSurfaceGrid_.addWaterSplash(0.50, 0.50, 0.018 * std::sin(simTime_ * 3.0) * dt * 60.0, 0.55);
        }

        // Couple left inlet jet momentum into the 2D FVM free surface
        if (inletVelX_ > 0.05) {
            fvmSurfaceGrid_.addMomentumImpulse(0.06, 0.50, 0.50, {inletVelX_ * 0.04 * dt, 0.0, 0.0}, 0.50);
        }

        // Advance Navier-Stokes PDE solver with 4x CFL sub-stepping for mass conservation
        for (int sub = 0; sub < 4; ++sub) {
            nsSolver_.step(dt * 0.25);
        }

        // Advance 2D Shallow-Water FVM surface solver (CFL < 0.45) + viscous surface damping
        fvmSurfaceGrid_.step(dt, 0.45);
        double viscDamp = dfsim::clampDouble(1.0 - 0.014 * std::log10(1.0 + props.viscosity * 1000.0) * dt * 60.0, 0.92, 0.998);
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

        // Advect 3D tracer particles through the velocity field
        double lx = 4.0;
        double ly = 2.25;
        int nx = nsSolver_.getNx();
        int ny = nsSolver_.getNy();

        for (auto& p : tracers_) {
            int ci = std::clamp(static_cast<int>((p.x / lx) * nx), 0, nx - 1);
            int cj = std::clamp(static_cast<int>((p.y / ly) * ny), 0, ny - 1);
            p.x += nsSolver_.getU(ci, cj) * dt;
            p.y += nsSolver_.getV(ci, cj) * dt;

            // Respawn at left inlet jet when particle exits right outlet
            if (p.x >= lx - 0.08 || p.x <= 0.04 || p.y <= 0.04 || p.y >= ly - 0.04) {
                p.x = 0.08;
                p.y = ly * (0.50 + 0.14 * std::sin(simTime_ * 7.3 + p.z * 5.0));
            }
        }

        // Measure volumetric inlet & outlet flow rates (per unit tank depth = 1.0 m)
        // Note: Parabolic Poiseuille inflow spans full height ly = 2.25 m with mean speed inletVelX_
        double dyCell = nsSolver_.getDy();
        double qIn = inletVelX_ * ly;

        double qOut = 0.0;
        double dyeFluxOut = 0.0;
        int outX = nx - 1;
        for (int j = 0; j < ny; ++j) {
            double uOut = std::max(0.0, nsSolver_.getU(outX, j));
            double dQ = uOut * dyCell;
            qOut += dQ;
            dyeFluxOut += dQ * nsSolver_.getDye(outX, j);
        }
        lastQIn_  = qIn;
        lastQOut_ = qOut;
        lastVOut_ = (qOut > 1e-9) ? (qOut / ly) : 0.0;
        lastCOut_ = (qOut > 1e-9) ? (dyeFluxOut / qOut) : 0.0;

        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.02) {
            if (tHist_.size() >= 1200) {
                tHist_.erase(tHist_.begin());
                qInHist_.erase(qInHist_.begin());
                qOutHist_.erase(qOutHist_.begin());
                cOutHist_.erase(cOutHist_.begin());
            }
            tHist_.push_back(simTime_);
            qInHist_.push_back(lastQIn_);
            qOutHist_.push_back(lastQOut_);
            cOutHist_.push_back(lastCOut_);
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        int nx = nsSolver_.getNx();
        int ny = nsSolver_.getNy();
        double lx = 4.0;
        double ly = 2.25;

        double scaleX = 8.0 / lx;
        double scaleY = 4.5 / ly;
        double dxWorld = (lx / nx) * scaleX;
        double dyWorld = (ly / ny) * scaleY;

        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        Color4 baseFluidCol = getFluidColor(props.type);

        // Extract smooth scalar fields from the Navier-Stokes PDE grid
        std::vector<double> dyeField(nx * ny);
        std::vector<double> speedField(nx * ny);
        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                int idx = j * nx + i;
                dyeField[idx] = dfsim::clampDouble(nsSolver_.getDye(i, j), 0.0, 1.0);
                speedField[idx] = std::hypot(nsSolver_.getU(i, j), nsSolver_.getV(i, j));
            }
        }

        if (!is3D) {
            // 2D Mode: Smooth continuous Navier-Stokes dye & speed sheet
            renderer.drawNavierStokesField(dyeField, speedField, nx, ny,
                                           -4.0, 4.0, -2.25, 2.25,
                                           baseFluidCol, simTime_, false);

            if (showVelocityField_) {
                for (int j = 2; j < ny - 2; j += 4) {
                    for (int i = 2; i < nx - 2; i += 4) {
                        double wx = -4.0 + (i + 0.5) * dxWorld;
                        double wy = -2.25 + (j + 0.5) * dyWorld;
                        dfsim::Vec3d uVec{nsSolver_.getU(i, j), nsSolver_.getV(i, j), 0.0};
                        if (uVec.normSq() > 1e-4) {
                            renderer.drawArrow({wx, wy, 0.05},
                                               {wx + uVec.x * 0.28, wy + uVec.y * 0.28, 0.05},
                                               {0.95f, 0.95f, 0.45f, 0.85f}, 0.08);
                        }
                    }
                }
            }

            if (showTracers_) {
                for (const auto& p : tracers_) {
                    dfsim::Vec3d wp{-4.0 + p.x * scaleX, -2.25 + p.y * scaleY, 0.0};
                    renderer.drawCircleOrCylinder(wp, 0.05, 0.0,
                                                  {0.35f, 0.92f, 1.0f, 0.9f},
                                                  {0.8f, 1.0f, 1.0f, 1.0f}, false);
                }
            }
        } else {
            // 3D Mode: Full X-Y-Z Glass Flow Tank with 2D FVM Free-Surface Waves, Caustics & Refraction
            double meanSurfaceY = 0.65;
            renderer.setWaterLevel(meanSurfaceY, simTime_);

            // 1. Render submerged 3D tracer spheres & velocity arrows FIRST so Snell refraction bends them
            if (showTracers_) {
                for (const auto& p : tracers_) {
                    double subY = -2.10 + (p.y / ly) * (meanSurfaceY + 1.95);
                    dfsim::Vec3d wp{-4.0 + p.x * scaleX, subY, p.z * 1.65};
                    renderer.drawSphere3D(wp, 0.065, {0.35f, 0.92f, 1.0f, 0.95f});
                }
            }

            if (showVelocityField_) {
                for (int j = 2; j < ny - 2; j += 5) {
                    for (int i = 2; i < nx - 2; i += 4) {
                        double wx = -4.0 + (i + 0.5) * dxWorld;
                        double subY = -2.10 + ((j + 0.5) / ny) * (meanSurfaceY + 1.95);
                        dfsim::Vec3d uVec{nsSolver_.getU(i, j), nsSolver_.getV(i, j), 0.0};
                        if (uVec.normSq() > 1e-4) {
                            renderer.drawArrow({wx, subY, 0.0},
                                               {wx + uVec.x * 0.28, subY + uVec.y * 0.28, 0.0},
                                               {0.95f, 0.95f, 0.45f, 0.85f}, 0.08);
                        }
                    }
                }
            }

            // 2. Extract 2D FVM Shallow-Water heightfield and combine with Navier-Stokes vertical surge
            std::vector<double> fvmH = fvmSurfaceGrid_.extractWaterHeightfield();
            int fvmNx = fvmSurfaceGrid_.getNx();
            int fvmNz = fvmSurfaceGrid_.getNz();
            std::vector<double> surfaceHeights(fvmH.size(), meanSurfaceY);
            int topBandJ = (3 * ny) / 4;

            for (int iz = 0; iz < fvmNz; ++iz) {
                for (int ix = 0; ix < fvmNx; ++ix) {
                    int fIdx = iz * fvmNx + ix;
                    double fvmWaveOffset = fvmH[fIdx] - 1.0;
                    double vVert = nsSolver_.getV(std::min(ix, nx - 1), topBandJ);
                    double totalY = meanSurfaceY + fvmWaveOffset + 0.08 * vVert;
                    surfaceHeights[fIdx] = dfsim::clampDouble(totalY, meanSurfaceY - 0.35, meanSurfaceY + 0.45);
                }
            }

            // Tint water slightly toward warm dye color while preserving medium alpha
            double centerDye = dyeField[(ny / 2) * nx + (nx / 2)];
            double dyeMix = 0.35 * centerDye * inletDyeConc_;
            Color4 liveFluidCol{
                static_cast<float>(baseFluidCol.r * (1.0 - dyeMix) + 0.85 * dyeMix),
                static_cast<float>(baseFluidCol.g * (1.0 - dyeMix) + 0.45 * dyeMix),
                static_cast<float>(baseFluidCol.b * (1.0 - dyeMix) + 0.20 * dyeMix),
                baseFluidCol.a
            };

            // 3. Draw Realistic 3D Water Tank (Snell Refraction + Caustics + Beer-Lambert + Jacobian Foam)
            renderer.drawWaterSurface(surfaceHeights, fvmNx, fvmNz,
                                      -4.0, 4.0, -1.2, 1.2, -2.25,
                                      liveFluidCol, simTime_, true);
        }
    }

    void renderTelemetryHUD() override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        double reNum = nsSolver_.computeReynoldsNumber(inletVelX_, 2.25);

        ImGui::Text("Press Tab to toggle 2D / 3D Tank View | Space to Pause | T to Reset");
        ImGui::Text("Fluid: %s | Density rho = %.1f kg/m^3 | Viscosity mu = %.4e Pa*s",
                    props.name.c_str(), props.density, props.viscosity);
        ImGui::Text("Inlet Speed v_in = %.2f m/s | Volumetric Flow Q_in = %.4f m^3/s | Reynolds Re = %.1f",
                    inletVelX_, lastQIn_, reNum);
        ImGui::Text("Measured Outlet Flow Q_out = %.4f m^3/s | Mean Outlet Speed v_out = %.3f m/s | FVM Wave Speed = %.2f m/s",
                    lastQOut_, lastVOut_, fvmSurfaceGrid_.computeMaxWaveSpeed());
    }

    void renderControlsWindow(Camera&) override {
        if (ImGui::Combo("Fluid Medium", &fluidTypeIdx_,
                         "Water (20 C)\0Maple / Corn Syrup\0SAE 30 Motor Oil\0Honey\0Mercury (Hg)\0")) {
            resetSimTime();
            reset();
        }

        float vIn = static_cast<float>(inletVelX_);
        if (ImGui::SliderFloat("Inlet Flow Velocity v_in (m/s)", &vIn, 0.1f, 6.0f, "%.2f m/s")) {
            inletVelX_ = static_cast<double>(vIn);
        }

        float dyeIn = static_cast<float>(inletDyeConc_);
        if (ImGui::SliderFloat("Inlet Dye Concentration", &dyeIn, 0.0f, 1.0f, "%.2f")) {
            inletDyeConc_ = static_cast<double>(dyeIn);
        }

        ImGui::Checkbox("Enable Oscillating Center Stirrer Jet", &enableStirrerJet_);
        ImGui::Checkbox("Show Velocity Vector Field", &showVelocityField_);
        ImGui::Checkbox("Show Flowing Tracer Particles", &showTracers_);
        if (ImGui::Button("Drop FVM Surface Splash")) {
            // Negative deltaH depresses the impact center and pushes an annular wave crest outward
            fvmSurfaceGrid_.addWaterSplash(0.50, 0.50, -0.22, 0.65);
        }
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream live inlet/outlet flow rates...");
            return;
        }

        ImGui::Checkbox("Auto-Fit Y-Axis", &autoFitYAxis_);
        ImGui::SameLine();
        ImGui::TextDisabled("(Uncheck to manually zoom/pan Y-axis)");
        ImPlotCond yLimitCond = autoFitYAxis_ ? ImPlotCond_Always : ImPlotCond_Once;

        auto [minQinIt, maxQinIt]   = std::minmax_element(qInHist_.begin(), qInHist_.end());
        auto [minQoutIt, maxQoutIt] = std::minmax_element(qOutHist_.begin(), qOutHist_.end());
        double qMin = std::min({0.0, *minQinIt, *minQoutIt});
        double qMax = std::max({0.5, *maxQinIt, *maxQoutIt}) * 1.15;

        if (ImPlot::BeginPlot("Continuity Conservation: Inlet Flow Q_in(t) vs Measured Outlet Flow Q_out(t)", ImVec2(-1, 185))) {
            ImPlot::SetupAxes("Time t (s)", "Volumetric Flow Rate Q (m^3/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, qMin, qMax, yLimitCond);
            ImPlot::PlotLine("Inlet Q_in (m^3/s)", tHist_.data(), qInHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Outlet Q_out (m^3/s)", tHist_.data(), qOutHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        auto [minCIt, maxCIt] = std::minmax_element(cOutHist_.begin(), cOutHist_.end());
        double cMin = std::min(0.0, *minCIt);
        double cMax = std::max(0.05, *maxCIt * 1.15);

        if (ImPlot::BeginPlot("Breakthrough Curve: Outlet Dye Concentration C_out(t)", ImVec2(-1, 185))) {
            ImPlot::SetupAxes("Time t (s)", "Normalized Concentration C_out",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, cMin, cMax, yLimitCond);
            ImPlot::PlotLine("C_out(t)", tHist_.data(), cOutHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset3D({0.0, -0.5, 0.0}, 7.2, 28.0, 24.0);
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

    dfsim::NavierStokes2D nsSolver_;
    dfsim::FiniteVolumeGrid fvmSurfaceGrid_;
    int fluidTypeIdx_  = 0;
    bool autoFitYAxis_ = true;

    double inletVelX_        = 2.2;
    double inletDyeConc_     = 1.0;
    bool enableStirrerJet_   = true;
    bool showVelocityField_  = true;
    bool showTracers_        = true;

    double lastQIn_  = 0.0;
    double lastQOut_ = 0.0;
    double lastVOut_ = 0.0;
    double lastCOut_ = 0.0;

    std::vector<dfsim::Vec3d> tracers_;
    std::vector<double> tHist_;
    std::vector<double> qInHist_;
    std::vector<double> qOutHist_;
    std::vector<double> cOutHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::NavierStokesTankChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
