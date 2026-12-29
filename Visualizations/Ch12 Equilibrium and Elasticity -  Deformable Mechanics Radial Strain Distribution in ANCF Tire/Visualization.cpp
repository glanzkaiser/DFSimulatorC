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

class AncfTireStrainChapter : public ChapterBase {
public:
    AncfTireStrainChapter() : tire_(56, 5, 0.65, 1.25) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Deformable Mechanics: Radial Strain Distribution in ANCF Tire";
    }

    std::string getChapterHeading() const override {
        return "Continuum Elasticity : Radial Strain Distribution in Rolling Deformable Tire";
    }

    void reset() override {
        hubAngleRad_ = 0.0;
        tire_.setAxleLoad(axleLoadN_);
        tire_.setInflationPressure(inflationKPa_);
        tire_.setAngularSpeed(wheelOmega_);
        tire_.reset({0.0, 0.25, 0.0});
    }

    void stepPhysics(double dt) override {
        hubAngleRad_ += wheelOmega_ * dt;
        tire_.setAxleLoad(axleLoadN_);
        tire_.setInflationPressure(inflationKPa_);
        tire_.setAngularSpeed(wheelOmega_);
        tire_.step(dt, -1.0);
    }


    void onKeyPressed(int glfwKey) override {
        if (glfwKey == GLFW_KEY_D) wheelOmega_ -= 0.8;
        if (glfwKey == GLFW_KEY_A) wheelOmega_ += 0.8;
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 0.5, 12);

        // Road surface at y = -1.0
        renderer.drawBox({0.0, -1.12, 0.0}, {4.5, 0.12, 1.2}, 0.0,
                         {0.32f, 0.34f, 0.36f, 0.9f}, {0.6f, 0.65f, 0.7f, 1.0f}, is3D);

        // Rigid steel inner wheel hub + rotating spokes
        dfsim::Vec3d hub = tire_.getHubCenter();
        const double hubRadius = 0.64;
        renderer.drawCircleOrCylinder(hub, hubRadius, hubAngleRad_,
                                      {0.25f, 0.28f, 0.32f, 0.75f},
                                      {0.65f, 0.70f, 0.75f, 1.0f}, is3D);

        // Draw 5 rotating spokes on both caps in 3D view (and 4 extra spokes in 2D view)
        constexpr int kNumSpokes = 5;
        // Note: Renderer::drawCircleOrCylinder uses half-length hz = max(0.15, 0.4 * radius)
        double zCap = is3D ? (std::max(0.15, 0.4 * hubRadius) + 0.005) : 0.01;
        Color4 spokeCol{0.85f, 0.88f, 0.92f, 1.0f};

        for (int s = 0; s < kNumSpokes; ++s) {
            double a = hubAngleRad_ + (2.0 * dfsim::Constants::PI * s) / kNumSpokes;
            double dx = hubRadius * std::cos(a);
            double dy = hubRadius * std::sin(a);

            renderer.drawLine({hub.x, hub.y, hub.z + zCap},
                              {hub.x + dx, hub.y + dy, hub.z + zCap}, spokeCol);
            if (is3D) {
                renderer.drawLine({hub.x, hub.y, hub.z - zCap},
                                  {hub.x + dx, hub.y + dy, hub.z - zCap}, spokeCol);
            }
        }

        // Render Tire Structural Mesh Nodes & Quad Wireframe colored by Radial Strain [-0.00464, +0.00683]
        const auto& nodes = tire_.getNodes();
        int nC = tire_.getNumCircumferential();
        int nR = tire_.getNumRadialLayers();

        for (int r = 0; r < nR; ++r) {
            for (int c = 0; c < nC; ++c) {
                const auto& cur = nodes[r * nC + c];
                const auto& nextC = nodes[r * nC + ((c + 1) % nC)];
                Color4 col = strainToJetColor(cur.radialStrain);

                if (!is3D) {
                    renderer.drawLine(cur.worldPos, nextC.worldPos, col);
                    if (r + 1 < nR) {
                        const auto& nextR = nodes[(r + 1) * nC + c];
                        renderer.drawLine(cur.worldPos, nextR.worldPos, col);
                    }
                } else {
                    // Extrude across tire width Z in [-0.45, +0.45]
                    dfsim::Vec3d zOff{0.0, 0.0, 0.45};
                    renderer.drawLine(cur.worldPos - zOff, cur.worldPos + zOff, col);
                    renderer.drawLine(cur.worldPos + zOff, nextC.worldPos + zOff, col);
                    renderer.drawLine(cur.worldPos - zOff, nextC.worldPos - zOff, col);
                    if (r + 1 < nR) {
                        const auto& nextR = nodes[(r + 1) * nC + c];
                        renderer.drawLine(cur.worldPos + zOff, nextR.worldPos + zOff, col);
                        renderer.drawLine(cur.worldPos - zOff, nextR.worldPos - zOff, col);
                    }
                }
            }
        }
    }

    void renderTelemetryHUD() override {
        ImGui::Text("Press A / D to adjust Rolling Speed | Space to Pause | Tab to toggle 2D/3D");
        ImGui::Text("Peak Tensile Radial Strain = +%.6f | Peak Compressive Strain (Contact Patch) = %.6f",
                    tire_.getMaxTensileStrain(), tire_.getMaxCompressiveStrain());
        ImGui::Text("Axle Load = %.0f N | Inflation Pressure = %.0f kPa | Angular Speed = %.2f rad/s",
                    axleLoadN_, inflationKPa_, wheelOmega_);
    }

    void renderControlsWindow(Camera&) override {
        float load = static_cast<float>(axleLoadN_);
        float pres = static_cast<float>(inflationKPa_);
        float omg  = static_cast<float>(wheelOmega_);

        if (ImGui::SliderFloat("Vertical Axle Load (N)", &load, 1000.0f, 12000.0f, "%.0f N")) {
            axleLoadN_ = static_cast<double>(load);
        }
        if (ImGui::SliderFloat("Inflation Pressure (kPa)", &pres, 120.0f, 400.0f, "%.0f kPa")) {
            inflationKPa_ = static_cast<double>(pres);
        }
        if (ImGui::SliderFloat("Rolling Speed (rad/s)", &omg, -8.0f, 8.0f, "%.2f rad/s")) {
            wheelOmega_ = static_cast<double>(omg);
        }

        // Jet Colormap Legend matching the Chrono Radial Strain scale
        ImGui::Separator();
        ImGui::Text("Radial Strain Colormap Legend:");
        ImGui::TextColored(ImVec4(0.95f, 0.20f, 0.20f, 1.0f), "  +0.00683  (Max Sidewall Tension)");
        ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.20f, 1.0f), "  +0.00300  (Crown Expansion)");
        ImGui::TextColored(ImVec4(0.20f, 0.90f, 0.45f, 1.0f), "  -0.00082  (Neutral Transition)");
        ImGui::TextColored(ImVec4(0.20f, 0.45f, 0.98f, 1.0f), "  -0.00464  (Road Contact Compression)");
    }

    void renderPlotsWindow() override {
        const auto& nodes = tire_.getNodes();
        int nC = tire_.getNumCircumferential();
        int outerLayer = tire_.getNumRadialLayers() - 1;
        std::vector<double> degGrid(nC), strainGrid(nC);
        for (int c = 0; c < nC; ++c) {
            degGrid[c] = (360.0 * c) / nC;
            strainGrid[c] = nodes[outerLayer * nC + c].radialStrain;
        }
        if (ImPlot::BeginPlot("Circumferential Radial Strain Distribution eps_r(theta)", ImVec2(-1, 360))) {
            ImPlot::SetupAxes("Circumferential Angle (deg)", "Radial Strain eps_r",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Outer Tread Strain", degGrid.data(), strainGrid.data(), nC);
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset3D({0.0, 0.1, 0.0}, 4.2, 32.0, 18.0);
    }

private:
    static Color4 strainToJetColor(double strain) {
        double t = dfsim::clampDouble((strain - (-0.00464)) / (0.00683 - (-0.00464)), 0.0, 1.0);
        float r = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 3.0), 0.0, 1.0));
        float g = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 2.0), 0.0, 1.0));
        float b = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 1.0), 0.0, 1.0));
        return {r, g, b, 1.0f};
    }

    dfsim::DeformableTireMesh tire_;
    double axleLoadN_    = 4500.0;
    double inflationKPa_ = 240.0;
    double wheelOmega_   = -2.2;
    double hubAngleRad_  = 0.0;

};

} // namespace dfsim_ui

int main() {
    dfsim_ui::AncfTireStrainChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}