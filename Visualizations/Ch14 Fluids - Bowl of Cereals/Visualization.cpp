#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/MultiphysicsCoupling.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class BowlMilkCerealChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | 3-Way Coupled Multiphysics: Flexible Bowl + Milk SPH + Cereal DEM";
    }

    std::string getChapterHeading() const override {
        return "Multiphysics Coupling : Deformable Bowl Shell + SPH Milk + Buoyant DEM Cereal";
    }

    void reset() override {
        tHist_.clear();
        deflHist_.clear();
        grainCountHist_.clear();
        sim_.reset();
    }

    void stepPhysics(double dt) override {
        sim_.step(dt, true);

        if (autoPour_ && (simTime_ - lastAutoPourTime_) >= 0.65 && sim_.getGrains().size() < 260) {
            lastAutoPourTime_ = simTime_;
            sim_.spawnCerealBatch(12, true);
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
            sim_.spawnCerealBatch(20, true);
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 10);

        double rMax  = sim_.getBowlRadius();
        double depth = sim_.getBowlDepth();
        double baseY = sim_.getBowlCenterY();
        double flex  = sim_.getBowlDeflection(); // Live center deflection in meters

        // 1. Render Flexible Parabolic Bowl Shell (2D curve or 3D revolved wireframe mesh)
        constexpr int kSegs = 40;
        if (!is3D) {
            std::vector<dfsim::Vec3d> bowlCurve;
            bowlCurve.reserve(kSegs + 1);
            for (int i = 0; i <= kSegs; ++i) {
                double x = -rMax + (2.0 * rMax * i) / kSegs;
                double nr = x / rMax;
                double y = baseY - (depth + flex) * (1.0 - nr * nr);
                bowlCurve.push_back({x, y, 0.0});
            }
            renderer.drawPolyline(bowlCurve, {0.82f, 0.82f, 0.85f, 1.0f}, false);
        } else {
            constexpr int kRings = 10;
            constexpr int kSlices = 32;
            Color4 meshCol{0.82f, 0.82f, 0.85f, 0.85f};
            for (int r = 1; r <= kRings; ++r) {
                double rad = (rMax * r) / kRings;
                double nr = rad / rMax;
                double y = baseY - (depth + flex) * (1.0 - nr * nr);

                std::vector<dfsim::Vec3d> ringPts;
                ringPts.reserve(kSlices);
                for (int s = 0; s < kSlices; ++s) {
                    double th = (2.0 * dfsim::Constants::PI * s) / kSlices;
                    ringPts.push_back({rad * std::cos(th), y, rad * std::sin(th)});
                }
                renderer.drawPolyline(ringPts, meshCol, true);
            }
            for (int s = 0; s < kSlices; s += 2) {
                double th = (2.0 * dfsim::Constants::PI * s) / kSlices;
                std::vector<dfsim::Vec3d> meridian;
                meridian.reserve(kRings + 1);
                for (int r = 0; r <= kRings; ++r) {
                    double rad = (rMax * r) / kRings;
                    double nr = rad / rMax;
                    double y = baseY - (depth + flex) * (1.0 - nr * nr);
                    meridian.push_back({rad * std::cos(th), y, rad * std::sin(th)});
                }
                renderer.drawPolyline(meridian, meshCol, false);
            }
        }

        // 2. Render SPH Milk Particles (Creamy White)
        for (const auto& mp : sim_.getMilkSPH().getParticles()) {
            Color4 milkCol{0.96f, 0.95f, 0.90f, 0.90f};
            if (is3D) {
                renderer.drawSphere3D(mp.pos, 0.085, milkCol);
            } else {
                renderer.drawCircleOrCylinder(mp.pos, 0.08, 0.0, milkCol, milkCol, false);
            }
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
        ImGui::Text("Milk SPH Particles = %zu | Cereal DEM Spheres = %zu | Bowl Center Deflection = %.2f mm",
                    sim_.getMilkSPH().getParticles().size(),
                    sim_.getGrains().size(),
                    sim_.getBowlDeflection() * 1000.0);
    }

    void renderControlsWindow(Camera&) override {
        if (ImGui::Button("Pour +25 Cereal Spheres (P)")) {
            sim_.spawnCerealBatch(25, true);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Continuous Stream", &autoPour_);
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream flexible bowl deflection telemetry...");
            return;
        }
        if (ImPlot::BeginPlot("Flexible Bowl Center Deflection (mm) Under Milk & Cereal Load", ImVec2(-1, 360))) {
            ImPlot::SetupAxes("Time t (s)", "Deflection (mm) / Grain Count",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Bowl Deflection (mm)", tHist_.data(), deflHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, -0.3, 3.2);
    }

private:
    dfsim::FlexibleBowlMultiphysics sim_;
    bool autoPour_ = true;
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