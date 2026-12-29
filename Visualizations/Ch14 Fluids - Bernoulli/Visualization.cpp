#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/FluidNavierStokes.h>
#include <dfsimulatorc++/GasMedium.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

enum class FluidDemoMode {
    NavierStokesChannel = 0,
    VenturiBernoulli    = 1,
    ArchimedesBuoyancy  = 2
};

class FluidsBernoulliChapter : public ChapterBase {
public:
    FluidsBernoulliChapter() : nsGrid_(56, 40, 2.0, 1.4) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter VIII (Halliday Ch. 14): Navier-Stokes Fluids, Venturi & Buoyancy";
    }

    std::string getChapterHeading() const override {
        switch (demoMode_) {
            case FluidDemoMode::NavierStokesChannel:
                return "Fluids : 2D/3D Incompressible Navier-Stokes Solver (Water / Syrup / Oil / Honey / Mercury)";
            case FluidDemoMode::VenturiBernoulli:
                return "Fluids : Continuity Equation & Bernoulli Venturi Meter";
            case FluidDemoMode::ArchimedesBuoyancy:
                return "Fluids : Hydrostatic Pressure & Archimedes Buoyant Equilibrium";
        }
        return "DFSimulatorC++ Fluids";
    }

    void reset() override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        nsGrid_.reset();
        nsGrid_.setFluid(props);
        nsGrid_.setInflowLeft(inflowSpeed_, 1.0);

        blockY_  = 1.6;
        blockVy_ = 0.0;
        tHist_.clear();
        yHist_.clear();
        fbHist_.clear();
    }

    void stepPhysics(double dt) override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        if (demoMode_ == FluidDemoMode::NavierStokesChannel) {
            nsGrid_.setFluid(props);
            nsGrid_.setInflowLeft(inflowSpeed_, 1.0);
            nsGrid_.step(dt);
        } else if (demoMode_ == FluidDemoMode::ArchimedesBuoyancy) {
            double side = 0.8;
            double volTotal = side * side * side;
            double massObj = objectDensity_ * volTotal;
            double bottomY = blockY_ - 0.5 * side;
            double submergedDepth = dfsim::clampDouble(-bottomY, 0.0, side);
            double volSub = side * side * submergedDepth;

            double fGravity = -massObj * dfsim::Constants::g_EARTH;
            double fBuoyant = dfsim::FluidSystemSolver::computeBuoyantForce(props, volSub);
            double dragCoeff = 6.0 * dfsim::Constants::PI * props.viscosity * (0.5 * side) +
                               0.5 * props.density * (side * side) * std::abs(blockVy_);
            double fDrag = (submergedDepth > 0.0) ? (-dragCoeff * blockVy_) : 0.0;

            double ay = (fGravity + fBuoyant + fDrag) / massObj;
            blockVy_ += ay * dt;
            blockY_ += blockVy_ * dt;

            if (blockY_ - 0.5 * side < -2.2) {
                blockY_ = -2.2 + 0.5 * side;
                if (blockVy_ < 0.0) blockVy_ = 0.0;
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

            for (int j = 0; j < ny; ++j) {
                for (int i = 0; i < nx; ++i) {
                    double dye = nsGrid_.getDye(i, j);
                    double spd = nsGrid_.getSpeed(i, j);
                    float intensity = static_cast<float>(dfsim::clampDouble(0.15 + 0.85 * dye, 0.08, 1.0));
                    Color4 cellCol{
                        fluidCol.r * intensity,
                        fluidCol.g * intensity,
                        fluidCol.b * intensity,
                        is3D ? 0.65f : 0.85f
                    };
                    double cx = -4.0 + (i + 0.5) * cw;
                    double cy = -2.8 + (j + 0.5) * ch;
                    renderer.drawBox({cx, cy, 0.0}, {0.48 * cw, 0.48 * ch, 0.15 + 0.25 * spd}, 0.0,
                                     cellCol, cellCol, is3D);
                }
            }

            for (int j = 1; j < ny; j += 4) {
                for (int i = 1; i < nx; i += 4) {
                    double cx = -4.0 + (i + 0.5) * cw;
                    double cy = -2.8 + (j + 0.5) * ch;
                    dfsim::Vec3d velVec{nsGrid_.getU(i, j), nsGrid_.getV(i, j), 0.0};
                    if (velVec.norm() > 0.02) {
                        renderer.drawArrow({cx, cy, 0.25}, {cx + velVec.x * 0.22, cy + velVec.y * 0.22, 0.25},
                                           {1.0f, 0.92f, 0.30f, 0.95f}, 0.08);
                    }
                }
            }

        } else if (demoMode_ == FluidDemoMode::VenturiBernoulli) {
            double r1 = 1.2;
            double r2 = r1 * std::sqrt(throatAreaRatio_);

            renderer.drawBox({-2.85, 0.0, 0.0}, {1.65, r1, 0.6}, 0.0, fluidCol, {0.8f, 0.9f, 1.0f, 1.0f}, is3D);
            renderer.drawBox({ 0.00, 0.0, 0.0}, {1.20, r2, 0.6}, 0.0, fluidCol, {0.8f, 0.9f, 1.0f, 1.0f}, is3D);
            renderer.drawBox({ 2.85, 0.0, 0.0}, {1.65, r1, 0.6}, 0.0, fluidCol, {0.8f, 0.9f, 1.0f, 1.0f}, is3D);

            double area1 = dfsim::Constants::PI * r1 * r1;
            double area2 = area1 * throatAreaRatio_;
            double deltaP = dfsim::FluidSystemSolver::computeVenturiPressureDrop(props, area1, area2, pipeV1_);
            double headDrop = dfsim::clampDouble(deltaP / (props.density * dfsim::Constants::g_EARTH), 0.0, 2.2);

            double h1 = 2.4;
            double h2 = std::max(0.15, h1 - headDrop);
            renderer.drawBox({-2.5, r1 + 0.5 * h1, 0.0}, {0.18, 0.5 * h1, 0.2}, 0.0, fluidCol, {1, 1, 1, 0.9f}, is3D);
            renderer.drawBox({ 0.0, r2 + 0.5 * h2, 0.0}, {0.18, 0.5 * h2, 0.2}, 0.0, fluidCol, {1, 1, 1, 0.9f}, is3D);

            double v2 = pipeV1_ / throatAreaRatio_;
            double phase = std::fmod(simTime_ * pipeV1_, 1.0);
            for (int k = -3; k <= 3; ++k) {
                double xDot = -4.2 + phase + k * 1.1;
                if (xDot > -4.4 && xDot < 4.4) {
                    double spd = (std::abs(xDot) < 1.2) ? v2 : pipeV1_;
                    renderer.drawArrow({xDot, 0.0, 0.4}, {xDot + std::min(0.9, 0.25 * spd), 0.0, 0.4},
                                       {1.0f, 0.9f, 0.25f, 1.0f}, 0.14);
                }
            }

        } else if (demoMode_ == FluidDemoMode::ArchimedesBuoyancy) {
            renderer.drawBox({0.0, -1.1, 0.0}, {3.5, 1.1, 1.2}, 0.0, fluidCol, {0.6f, 0.85f, 1.0f, 0.9f}, is3D);
            renderer.drawBox({0.0, blockY_, 0.0}, {0.4, 0.4, 0.4}, 0.0,
                             {0.85f, 0.55f, 0.30f, 0.85f}, {1.0f, 0.75f, 0.45f, 1.0f}, is3D);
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
            double submergedDepth = dfsim::clampDouble(-(blockY_ - 0.5 * side), 0.0, side);
            double fBuoyant = dfsim::FluidSystemSolver::computeBuoyantForce(props, side * side * submergedDepth);
            double fWeight = massObj * dfsim::Constants::g_EARTH;
            double submergedPct = (submergedDepth / side) * 100.0;

            ImGui::Text("Object Density rho_obj = %.0f kg/m^3 | Submerged Volume = %.1f%%",
                        objectDensity_, submergedPct);
            ImGui::Text("Buoyant Force F_b = %.2f N | Weight F_g = %.2f N | Net Force = %.2f N",
                        fBuoyant, fWeight, fBuoyant - fWeight);
            ImGui::Text("Vertical Position y = %.3f m | Velocity v_y = %.3f m/s", blockY_, blockVy_);
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int curMode = static_cast<int>(demoMode_);
        if (ImGui::Combo("Fluids Topic", &curMode,
                         "2D/3D Navier-Stokes Channel Flow\0Venturi Meter Pressure Drop\0Archimedes Buoyancy & Viscous Drag\0")) {
            demoMode_ = static_cast<FluidDemoMode>(curMode);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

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
        }
    }

    void renderPlotsWindow() override {
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        if (demoMode_ == FluidDemoMode::NavierStokesChannel) {
            int nx = nsGrid_.getNx();
            int midY = nsGrid_.getNy() / 2;
            std::vector<double> xGrid(nx), speedProfile(nx);
            for (int i = 0; i < nx; ++i) {
                xGrid[i] = (i + 0.5) * nsGrid_.getDx();
                speedProfile[i] = nsGrid_.getSpeed(i, midY);
            }
            if (ImPlot::BeginPlot("Centerline Flow Speed Profile u(x) [m/s]", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Channel Axial Position x (m)", "Flow Speed |u| (m/s)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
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
            if (ImPlot::BeginPlot("Venturi Pressure Drop (P1 - P2) vs Throat Area Ratio (A2/A1)", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Area Ratio A_2 / A_1", "Pressure Drop dP (kPa)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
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
            if (ImPlot::BeginPlot("Buoyant Oscillation Height y(t) & Buoyant Force F_b(t)", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Time t (s)", "Height (m) / Force (kN)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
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

    // Navier-Stokes Channel state
    dfsim::NavierStokes2D nsGrid_;
    double inflowSpeed_ = 1.4;

    // Venturi Meter state
    double pipeV1_          = 2.0;
    double throatAreaRatio_ = 0.35;

    // Archimedes Buoyancy state
    double objectDensity_ = 600.0;
    double blockY_        = 1.6;
    double blockVy_       = 0.0;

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

