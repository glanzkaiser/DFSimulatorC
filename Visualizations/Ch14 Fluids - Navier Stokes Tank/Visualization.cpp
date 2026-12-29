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

class NavierStokesTankChapter : public ChapterBase {
public:
    NavierStokesTankChapter()
        : nsSolver_(64, 36, 4.0, 2.25) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter VIII (Halliday Ch. 14): 2D/3D Navier-Stokes Flow Tank";
    }

    std::string getChapterHeading() const override {
        return "Fluid Dynamics : Incompressible Navier-Stokes Tank (Inlet/Outlet Flow & Viscosity)";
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
        }

        // Advance Navier-Stokes PDE solver
        nsSolver_.step(dt);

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
        double dyCell = nsSolver_.getDy();
        int jStart = ny / 3;
        int jEnd   = (2 * ny) / 3;
        double qIn = inletVelX_ * ((jEnd - jStart + 1) * dyCell);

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

        // 1. Render Fluid Cells (Color-mapped by Dye Concentration + Base Fluid Tint)
        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                double wx = -4.0 + (i + 0.5) * dxWorld;
                double wy = -2.25 + (j + 0.5) * dyWorld;

                double dye = dfsim::clampDouble(nsSolver_.getDye(i, j), 0.0, 1.0);
                if (dye > 0.02 || !is3D) {
                    float r = static_cast<float>(baseFluidCol.r * (1.0 - dye) + 0.95 * dye);
                    float g = static_cast<float>(baseFluidCol.g * (1.0 - dye) + 0.45 * dye);
                    float b = static_cast<float>(baseFluidCol.b * (1.0 - dye) + 0.15 * dye);
                    float a = static_cast<float>(0.22 + 0.68 * dye);

                    double zDepth = is3D ? (0.15 + 0.65 * dye) : 0.05;
                    if (!is3D || dye > 0.08) {
                        renderer.drawBox({wx, wy, 0.0}, {0.5 * dxWorld * 0.98, 0.5 * dyWorld * 0.98, zDepth}, 0.0,
                                         {r, g, b, a}, {r, g, b, a}, is3D);
                    }
                }
            }
        }

        // 2. Render Tank Outer Frame (2D Box or 3D Wireframe Prism)
        std::vector<dfsim::Vec3d> frontWall = {
            {-4.0, -2.25,  0.8}, { 4.0, -2.25,  0.8},
            { 4.0,  2.25,  0.8}, {-4.0,  2.25,  0.8}
        };
        renderer.drawPolyline(frontWall, {0.55f, 0.90f, 0.60f, 1.0f}, true);
        if (is3D) {
            std::vector<dfsim::Vec3d> backWall = {
                {-4.0, -2.25, -0.8}, { 4.0, -2.25, -0.8},
                { 4.0,  2.25, -0.8}, {-4.0,  2.25, -0.8}
            };
            renderer.drawPolyline(backWall, {0.55f, 0.90f, 0.60f, 1.0f}, true);
            for (size_t k = 0; k < 4; ++k) {
                renderer.drawLine(frontWall[k], backWall[k], {0.55f, 0.90f, 0.60f, 0.8f});
            }
        }

        // 3. Render Velocity Field Vector Arrows (Subsampled Grid)
        if (showVelocityField_) {
            for (int j = 2; j < ny - 2; j += 4) {
                for (int i = 2; i < nx - 2; i += 4) {
                    double wx = -4.0 + (i + 0.5) * dxWorld;
                    double wy = -2.25 + (j + 0.5) * dyWorld;
                    dfsim::Vec3d uVec{nsSolver_.getU(i, j), nsSolver_.getV(i, j), 0.0};
                    if (uVec.normSq() > 1e-4) {
                        renderer.drawArrow({wx, wy, is3D ? 0.85 : 0.0},
                                           {wx + uVec.x * 0.28, wy + uVec.y * 0.28, is3D ? 0.85 : 0.0},
                                           {0.95f, 0.95f, 0.45f, 0.85f}, 0.08);
                    }
                }
            }
        }

        // 4. Render Flowing Tracer Particles
        if (showTracers_) {
            for (const auto& p : tracers_) {
                dfsim::Vec3d wp{
                    -4.0 + p.x * scaleX,
                    -2.25 + p.y * scaleY,
                    is3D ? p.z : 0.0
                };
                if (is3D) {
                    renderer.drawSphere3D(wp, 0.065, {0.35f, 0.92f, 1.0f, 0.95f});
                } else {
                    renderer.drawCircleOrCylinder(wp, 0.05, 0.0,
                                                  {0.35f, 0.92f, 1.0f, 0.9f},
                                                  {0.8f, 1.0f, 1.0f, 1.0f}, false);
                }
            }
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
        ImGui::Text("Measured Outlet Flow Q_out = %.4f m^3/s | Mean Outlet Speed v_out = %.3f m/s | Dye C_out = %.2f",
                    lastQOut_, lastVOut_, lastCOut_);
    }

    void renderControlsWindow(Camera& camera) override {
        if (ImGui::Combo("Fluid Medium", &fluidTypeIdx_,
                         "Water (20 C)\0Maple / Corn Syrup\0SAE 30 Motor Oil\0Honey\0Mercury (Hg)\0")) {
            resetSimTime();
            reset();
            configureCamera(camera);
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
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream live inlet/outlet flow rates...");
            return;
        }

        if (ImPlot::BeginPlot("Continuity Conservation: Inlet Flow Q_in(t) vs Measured Outlet Flow Q_out(t)", ImVec2(-1, 195))) {
            ImPlot::SetupAxes("Time t (s)", "Volumetric Flow Rate Q (m^3/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Inlet Q_in (m^3/s)", tHist_.data(), qInHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Outlet Q_out (m^3/s)", tHist_.data(), qOutHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        if (ImPlot::BeginPlot("Breakthrough Curve: Outlet Dye Concentration C_out(t)", ImVec2(-1, 195))) {
            ImPlot::SetupAxes("Time t (s)", "Normalized Concentration C_out",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("C_out(t)", tHist_.data(), cOutHist_.data(),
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

    dfsim::NavierStokes2D nsSolver_;
    int fluidTypeIdx_ = 0;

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
