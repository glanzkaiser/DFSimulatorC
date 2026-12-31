#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/MultiphysicsCoupling.h>
#include <dfsimulatorc++/FiniteVolumeGrid.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class BowlMilkCerealChapter : public ChapterBase {
public:
    BowlMilkCerealChapter()
        : fvmMilkWaves_(32, 1, 32, 4.0, 1.0, 4.0) {
        fvmMilkWaves_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | 3-Way Coupled Multiphysics: Flexible Bowl + Milk SPH/FVM + Cereal DEM";
    }

    std::string getChapterHeading() const override {
        return "Multiphysics Coupling : Deformable Bowl Shell + SPH/FVM Milk + Buoyant DEM Cereal";
    }

    void reset() override {
        lastAutoPourTime_ = 0.0;
        tHist_.clear();
        deflHist_.clear();
        grainCountHist_.clear();
        sim_.reset(false);

        double rMax = sim_.getBowlRadius();
        fvmMilkWaves_ = dfsim::FiniteVolumeGrid(32, 1, 32, 2.0 * rMax, 1.0, 2.0 * rMax);
        fvmMilkWaves_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        fvmMilkWaves_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});
        fvmMilkWaves_.reset(0.50, 101325.0, 293.15);
    }

    void stepPhysics(double dt) override {
        sim_.step(dt, false);

        if (autoPour_ && (simTime_ - lastAutoPourTime_) >= 0.65 && sim_.getGrains().size() < 260) {
            lastAutoPourTime_ = simTime_;
            sim_.spawnCerealBatch(12, false);
        }

        // Estimate current milk surface height & radius inside the parabolic bowl
        double rMax       = sim_.getBowlRadius();
        double depth      = sim_.getBowlDepth();
        double baseY      = sim_.getBowlCenterY();
        double flex       = sim_.getBowlDeflection();
        double rimY       = baseY;
        double totalDepth = depth + flex;

        double meanMilkY = rimY - 0.52 * totalDepth;
        const auto& milkParts = sim_.getMilkSPH().getParticles();
        if (!milkParts.empty()) {
            double sumY = 0.0;
            for (const auto& mp : milkParts) sumY += mp.pos.y;
            meanMilkY = (sumY / milkParts.size()) + 0.14;
        }
        meanMilkY = std::min(rimY - 0.18, meanMilkY + sim_.getGrains().size() * 0.0006);

        double depthFromRim = std::max(0.05, rimY - meanMilkY);
        double milkMaxR = rMax * std::sqrt(std::max(0.0, 1.0 - depthFromRim / std::max(0.1, totalDepth)));

        // Mark cells outside the circular milk meniscus as reflective bowl-wall obstacles
        int nx = fvmMilkWaves_.getNx();
        int nz = fvmMilkWaves_.getNz();
        for (int k = 0; k < nz; ++k) {
            double wz = -rMax + (2.0 * rMax * (k + 0.5)) / nz;
            for (int i = 0; i < nx; ++i) {
                double wx = -rMax + (2.0 * rMax * (i + 0.5)) / nx;
                bool outsideMilk = (std::hypot(wx, wz) > std::max(0.25, milkMaxR));
                fvmMilkWaves_.setSolidObstacle(i, 0, k, outsideMilk);
            }
        }

        // Couple falling & bobbing DEM cereal puffs into the 2D FVM milk wave grid
        for (const auto& g : sim_.getGrains()) {
            if (std::abs(g.pos.y - meanMilkY) < 0.22 && std::abs(g.vel.y) > 0.18) {
                double normX = dfsim::clampDouble((g.pos.x + rMax) / (2.0 * rMax), 0.05, 0.95);
                double normZ = dfsim::clampDouble((g.pos.z + rMax) / (2.0 * rMax), 0.05, 0.95);
                double splashDelta = dfsim::clampDouble(g.vel.y * 0.012 * dt * 60.0, -0.035, 0.035);
                fvmMilkWaves_.addWaterSplash(normX, normZ, splashDelta, 0.28);
            }
        }

        // Step lightweight 2D FVM Shallow-Water solver (32x1x32) + creamy milk viscous damping
        fvmMilkWaves_.step(dt, 0.45);
        for (int k = 0; k < nz; ++k) {
            for (int i = 0; i < nx; ++i) {
                auto& cell = fvmMilkWaves_.atMutable(i, 0, k);
                if (!cell.solid) {
                    cell.rho = 0.50 + (cell.rho - 0.50) * 0.975;
                    cell.u *= 0.975;
                    cell.w *= 0.975;
                }
            }
        }

        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.02) {
            if (tHist_.size() >= 1200) {
                tHist_.erase(tHist_.begin());
                deflHist_.erase(deflHist_.begin());
                grainCountHist_.erase(grainCountHist_.begin());
            }
            tHist_.push_back(simTime_);
            deflHist_.push_back(sim_.getBowlDeflection() * 1000.0); // mm
            grainCountHist_.push_back(static_cast<double>(sim_.getGrains().size()));
        }
    }

    void onKeyPressed(int glfwKey) override {
        if (glfwKey == GLFW_KEY_P) {
            sim_.spawnCerealBatch(20, false);
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 10);

        double rMax  = sim_.getBowlRadius();
        double depth = sim_.getBowlDepth();
        double baseY = sim_.getBowlCenterY();
        double flex  = sim_.getBowlDeflection(); // Live center deflection in meters

        if (!is3D) {
            constexpr int kSegs = 40;
            std::vector<dfsim::Vec3d> bowlCurve;
            bowlCurve.reserve(kSegs + 1);
            for (int i = 0; i <= kSegs; ++i) {
                double x = -rMax + (2.0 * rMax * i) / kSegs;
                double nr = x / rMax;
                double y = baseY - (depth + flex) * (1.0 - nr * nr);
                bowlCurve.push_back({x, y, 0.0});
            }
            renderer.drawPolyline(bowlCurve, {0.82f, 0.82f, 0.85f, 1.0f}, false);

            for (const auto& mp : sim_.getMilkSPH().getParticles()) {
                Color4 milkCol{0.96f, 0.95f, 0.90f, 0.90f};
                renderer.drawCircleOrCylinder(mp.pos, 0.08, 0.0, milkCol, milkCol, false);
            }

            // Overlay live 2D FVM milk free-surface wave profile across centerline z = 0
            double totalDepth = depth + flex;
            double meanMilkY = baseY - 0.52 * totalDepth;
            const auto& milkParts = sim_.getMilkSPH().getParticles();
            if (!milkParts.empty()) {
                double sumY = 0.0;
                for (const auto& mp : milkParts) sumY += mp.pos.y;
                meanMilkY = (sumY / milkParts.size()) + 0.14;
            }
            meanMilkY = std::min(baseY - 0.18, meanMilkY + sim_.getGrains().size() * 0.0006);

            int nx = fvmMilkWaves_.getNx();
            int midZ = fvmMilkWaves_.getNz() / 2;
            std::vector<dfsim::Vec3d> fvmSurfaceLine;
            for (int i = 0; i < nx; ++i) {
                const auto& cell = fvmMilkWaves_.at(i, 0, midZ);
                if (cell.solid) continue;
                double wx = -rMax + (2.0 * rMax * (i + 0.5)) / nx;
                double wy = meanMilkY + (cell.rho - 0.50);
                fvmSurfaceLine.push_back({wx, wy, 0.05});
            }
            if (fvmSurfaceLine.size() >= 2) {
                renderer.drawPolyline(fvmSurfaceLine, {1.0f, 0.98f, 0.92f, 1.0f}, false);
            }
        } else {
            renderer.drawBowlAndMilk3D(baseY + flex, rMax, depth, flex,
                                       sim_.getMilkSPH().getParticles(), sim_.getGrains(), simTime_,
                                       fvmMilkWaves_.extractWaterHeightfield(),
                                       fvmMilkWaves_.getNx(), fvmMilkWaves_.getNz());
        }

        // 3. Render DEM Cereal Puffs (Yellow & Red Buoyant Spheres)
        for (const auto& g : sim_.getGrains()) {
            Color4 col = (g.colorGroup == 0)
                ? Color4{0.96f, 0.80f, 0.22f, 1.0f}
                : Color4{0.88f, 0.24f, 0.24f, 1.0f};
            if (is3D) {
                renderer.drawSphere3D(g.pos, g.radius, col);
            } else {
                renderer.drawCircleOrCylinder(g.pos, g.radius, 0.0, col, {1.0f, 1.0f, 1.0f, 0.5f}, false);
            }
        }
    }

    void renderTelemetryHUD() override {
        ImGui::Text("Press P to pour cereal puffs | Space to Pause | Tab to toggle 2D/3D");
        ImGui::Text("Milk SPH Particles = %zu | Cereal DEM Spheres = %zu | Bowl Center Deflection = %.2f mm | FVM Wave Speed = %.2f m/s",
                    sim_.getMilkSPH().getParticles().size(),
                    sim_.getGrains().size(),
                    sim_.getBowlDeflection() * 1000.0,
                    fvmMilkWaves_.computeMaxWaveSpeed());
    }

    void renderControlsWindow(Camera&) override {
        if (ImGui::Button("Pour +25 Cereal Spheres (P)")) {
            sim_.spawnCerealBatch(25, false);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Continuous Stream", &autoPour_);
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream flexible bowl deflection telemetry...");
            return;
        }

        ImGui::Checkbox("Auto-Fit Y-Axis", &autoFitYAxis_);
        ImGui::SameLine();
        ImGui::TextDisabled("(Uncheck to manually zoom/pan Y-axis)");
        ImPlotCond yLimitCond = autoFitYAxis_ ? ImPlotCond_Always : ImPlotCond_Once;

        // 1. Top Subplot: Bowl Center Deflection (mm)
        auto [minDeflIt, maxDeflIt] = std::minmax_element(deflHist_.begin(), deflHist_.end());
        double deflMin = std::min(0.0, *minDeflIt);
        double deflMax = std::max(5.0, *maxDeflIt * 1.12);

        if (ImPlot::BeginPlot("Flexible Bowl Center Deflection (mm) Under Milk & Cereal Load", ImVec2(-1, 185))) {
            ImPlot::SetupAxes("Time t (s)", "Deflection (mm)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, deflMin, deflMax, yLimitCond);
            ImPlot::PlotLine("Bowl Deflection (mm)", tHist_.data(), deflHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        // 2. Bottom Subplot: Active DEM Cereal Grain Count
        auto [minGrainIt, maxGrainIt] = std::minmax_element(grainCountHist_.begin(), grainCountHist_.end());
        double grainMin = std::min(0.0, *minGrainIt);
        double grainMax = std::max(10.0, *maxGrainIt * 1.12);

        if (ImPlot::BeginPlot("Poured DEM Cereal Sphere Count N_DEM(t)", ImVec2(-1, 185))) {
            ImPlot::SetupAxes("Time t (s)", "Grain Count (spheres)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, grainMin, grainMax, yLimitCond);
            ImPlot::PlotLine("Cereal Spheres N_DEM", tHist_.data(), grainCountHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset3D({0.0, -0.6, 0.0}, 5.2, 35.0, 28.0);
    }

private:
    dfsim::FlexibleBowlMultiphysics sim_;
    dfsim::FiniteVolumeGrid fvmMilkWaves_;
    bool autoPour_           = true;
    bool autoFitYAxis_       = true;
    double lastAutoPourTime_ = 0.0;

    std::vector<double> tHist_;
    std::vector<double> deflHist_;
    std::vector<double> grainCountHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::BowlMilkCerealChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
