#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <random>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/FluidNavierStokes.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class MixingTankChapter : public ChapterBase {
public:
    MixingTankChapter()
        : nsSolver_(56, 36, 2.0, 1.5) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter VIII (Halliday Ch. 14): 2D/3D Navier-Stokes & RK4 Mixing Tank";
    }

    std::string getChapterHeading() const override {
        return "Fluid Mechanics & Differential Equations : Coupled RK4 + Navier-Stokes Mixing Tank";
    }

    void reset() override {
        tHist_.clear();
        qSoluteRk4Hist_.clear();
        qSoluteExactHist_.clear();
        qInHist_.clear();
        qOutHist_.clear();
        heightHist_.clear();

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
        tankSolver_.setInflowVelocity(inletVelMs_, inletConcKgM3_);
        tankSolver_.stepTankRK4(dt);

        // 2. Step Navier-Stokes Velocity & Dye Diffusion Field
        double normDye = dfsim::clampDouble(inletConcKgM3_ / 60.0, 0.0, 1.0);
        nsSolver_.setFluid(props);
        nsSolver_.setInflowLeft(inletVelMs_, normDye);
        nsSolver_.step(dt);

        // 3. Advect 3D tracer particles through Navier-Stokes velocity field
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

        // 4. Record ImPlot Telemetry at ~50 Hz
        const auto& st = tankSolver_.getTankState();
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.02) {
            if (tHist_.size() >= 1500) {
                tHist_.erase(tHist_.begin());
                qSoluteRk4Hist_.erase(qSoluteRk4Hist_.begin());
                qSoluteExactHist_.erase(qSoluteExactHist_.begin());
                qInHist_.erase(qInHist_.begin());
                qOutHist_.erase(qOutHist_.begin());
                heightHist_.erase(heightHist_.begin());
            }
            tHist_.push_back(st.timeSec);
            qSoluteRk4Hist_.push_back(st.soluteMassKg);
            qSoluteExactHist_.push_back(tankSolver_.getAnalyticalSoluteAtTime(st.timeSec, initSoluteKg_));
            qInHist_.push_back(st.qInRateM3s * 1e3);   // Liters/sec (L/s)
            qOutHist_.push_back(st.qOutRateM3s * 1e3); // Liters/sec (L/s)
            heightHist_.push_back(st.fluidHeightM);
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

        // 1. Render Navier-Stokes Fluid Cells clipped to the active fluid height
        int nx = nsSolver_.getNx();
        int ny = nsSolver_.getNy();
        double cw = tankW / nx;
        double ch = activeH / ny;

        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                double dye = nsSolver_.getDye(i, j);
                double spd = nsSolver_.getSpeed(i, j);
                float r = static_cast<float>(baseCol.r * (1.0 - 0.6 * dye) + 0.95 * (0.6 * dye));
                float g = static_cast<float>(baseCol.g * (1.0 - 0.4 * dye) + 0.45 * (0.4 * dye));
                float b = static_cast<float>(baseCol.b * (1.0 - 0.7 * dye) + 0.15 * (0.7 * dye));
                float a = is3D ? 0.55f : 0.85f;

                double cx = tankLeft + (i + 0.5) * cw;
                double cy = tankBottom + (j + 0.5) * ch;
                renderer.drawBox({cx, cy, 0.0}, {0.49 * cw, 0.49 * ch, 0.25 + 0.25 * spd}, 0.0,
                                 {r, g, b, a}, {r, g, b, a}, is3D);
            }
        }

        // 2. Render Tank Walls (2D Box or 3D Wireframe Container)
        std::vector<dfsim::Vec3d> frontWall = {
            {tankLeft, tankBottom,  0.8}, {tankRight, tankBottom,  0.8},
            {tankRight, tankTop,    0.8}, {tankLeft, tankTop,      0.8}
        };
        renderer.drawPolyline(frontWall, {0.55f, 0.90f, 0.60f, 1.0f}, true);
        if (is3D) {
            std::vector<dfsim::Vec3d> backWall = {
                {tankLeft, tankBottom, -0.8}, {tankRight, tankBottom, -0.8},
                {tankRight, tankTop,   -0.8}, {tankLeft, tankTop,     -0.8}
            };
            renderer.drawPolyline(backWall, {0.55f, 0.90f, 0.60f, 1.0f}, true);
            for (size_t k = 0; k < 4; ++k) {
                renderer.drawLine(frontWall[k], backWall[k], {0.55f, 0.90f, 0.60f, 0.8f});
            }
        }

        // 3. Render Inlet Pipe (Upper Left) & Outlet Pipe (Lower Right) + Flow Arrows
        double inletY  = tankBottom + 0.72 * tankMaxH;
        double outletY = tankBottom + 0.12 * tankMaxH;
        renderer.drawBox({tankLeft - 0.6, inletY, 0.0}, {0.6, 0.18, 0.25}, 0.0,
                         baseCol, {0.8f, 0.95f, 1.0f, 1.0f}, is3D);
        renderer.drawBox({tankRight + 0.6, outletY, 0.0}, {0.6, 0.18, 0.25}, 0.0,
                         baseCol, {0.8f, 0.95f, 1.0f, 1.0f}, is3D);

        if (st.qInRateM3s > 1e-7) {
            renderer.drawArrow({tankLeft - 1.1, inletY, 0.3}, {tankLeft + 0.2, inletY, 0.3},
                               {0.35f, 0.95f, 0.55f, 1.0f}, 0.16);
        }
        if (st.qOutRateM3s > 1e-7) {
            renderer.drawArrow({tankRight - 0.2, outletY, 0.3}, {tankRight + 1.1, outletY, 0.3},
                               {1.0f, 0.65f, 0.25f, 1.0f}, 0.16);
        }

        // 4. Render Velocity Vector Arrows & 3D Tracer Particles
        if (showVelocityArrows_) {
            for (int j = 2; j < ny - 1; j += 4) {
                for (int i = 2; i < nx - 1; i += 4) {
                    double cx = tankLeft + (i + 0.5) * cw;
                    double cy = tankBottom + (j + 0.5) * ch;
                    dfsim::Vec3d uVec{nsSolver_.getU(i, j), nsSolver_.getV(i, j), 0.0};
                    if (uVec.norm() > 0.02) {
                        renderer.drawArrow({cx, cy, is3D ? 0.85 : 0.1},
                                           {cx + uVec.x * 0.22, cy + uVec.y * 0.22, is3D ? 0.85 : 0.1},
                                           {1.0f, 0.92f, 0.30f, 0.9f}, 0.07);
                    }
                }
            }
        }

        if (showTracers_) {
            for (const auto& p : tracers_) {
                double wx = tankLeft + (p.x / 2.0) * tankW;
                double wy = tankBottom + (p.y / 1.5) * activeH;
                double wz = is3D ? p.z : 0.0;
                if (is3D) {
                    renderer.drawSphere3D({wx, wy, wz}, 0.055, {0.35f, 0.92f, 1.0f, 0.95f});
                } else {
                    renderer.drawCircleOrCylinder({wx, wy, wz}, 0.045, 0.0,
                                                  {0.35f, 0.92f, 1.0f, 0.9f},
                                                  {0.8f, 1.0f, 1.0f, 1.0f}, false);
                }
            }
        }
    }

    void renderTelemetryHUD() override {
        const auto& st = tankSolver_.getTankState();
        dfsim::FluidProperties props = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));

        ImGui::Text("Press Tab to toggle 2D / 3D Tank View | Space to Pause | T to Reset");
        ImGui::Text("Fluid: %s (rho = %.1f kg/m^3, mu = %.4e Pa*s)",
                    props.name.c_str(), props.density, props.viscosity);
        ImGui::Text("Fluid Height h(t) = %.3f m | Volume V(t) = %.4f m^3 (%.1f L)",
                    st.fluidHeightM, st.fluidVolumeM3, st.fluidVolumeM3 * 1000.0);
        ImGui::Text("Inflow Rate Q_in = %.3f L/s | Outflow Rate Q_out = %.3f L/s | Exit Jet Speed v_out = %.2f m/s",
                    st.qInRateM3s * 1000.0, st.qOutRateM3s * 1000.0, st.vOutSpeedMs);
        ImGui::Text("Dissolved Solute Q(t) = %.3f kg | Concentration c(t) = %.3f kg/m^3 | Orifice Re = %.0f",
                    st.soluteMassKg, st.concentration, st.reynoldsOrifice);
    }

    void renderControlsWindow(Camera& camera) override {
        if (ImGui::Combo("Fluid Medium", &fluidTypeIdx_,
                         "Water (20 C)\0Maple / Corn Syrup\0SAE 30 Motor Oil\0Honey\0Mercury (Hg)\0")) {
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        float vIn = static_cast<float>(inletVelMs_);
        if (ImGui::SliderFloat("Inlet Flow Velocity v_in (m/s)", &vIn, 0.0f, 6.0f, "%.2f m/s")) {
            inletVelMs_ = static_cast<double>(vIn);
        }

        float cIn = static_cast<float>(inletConcKgM3_);
        if (ImGui::SliderFloat("Inlet Solute Conc c_in (kg/m^3)", &cIn, 0.0f, 60.0f, "%.1f kg/m^3")) {
            inletConcKgM3_ = static_cast<double>(cIn);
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
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream live mixing & flow telemetry...");
            return;
        }

        if (ImPlot::BeginPlot("Dissolved Solute Mass Q(t): RK4 Numerical vs Analytical Solution", ImVec2(-1, 195))) {
            ImPlot::SetupAxes("Time t (s)", "Solute Mass Q (kg)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("RK4 Numerical Q(t)", tHist_.data(), qSoluteRk4Hist_.data(),
                             static_cast<int>(tHist_.size()));
            if (matchInflowToOutflow_) {
                ImPlot::PlotLine("Analytical Q(t) = Q_L + (Q_0 - Q_L)e^{-(r/V)t}",
                                 tHist_.data(), qSoluteExactHist_.data(),
                                 static_cast<int>(tHist_.size()));
            }
            ImPlot::EndPlot();
        }

        if (ImPlot::BeginPlot("Volumetric Flow Rates Q_in(t) vs Q_out(t) [L/s]", ImVec2(-1, 195))) {
            ImPlot::SetupAxes("Time t (s)", "Flow Rate (L/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Inflow Q_in (L/s)", tHist_.data(), qInHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Outflow Q_out (L/s)", tHist_.data(), qOutHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.0, 3.2);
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
    int fluidTypeIdx_ = 0;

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

    bool showVelocityArrows_     = true;
    bool showTracers_            = true;

    std::vector<dfsim::Vec3d> tracers_;
    std::vector<double> tHist_;
    std::vector<double> qSoluteRk4Hist_;
    std::vector<double> qSoluteExactHist_;
    std::vector<double> qInHist_;
    std::vector<double> qOutHist_;
    std::vector<double> heightHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::MixingTankChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
