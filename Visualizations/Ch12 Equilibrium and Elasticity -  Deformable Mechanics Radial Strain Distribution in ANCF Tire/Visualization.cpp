#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/MultiphysicsCoupling.h>
#include <dfsimulatorc++/FiniteElementSolver.h>
#include <dfsimulatorc++/FiniteVolumeGrid.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class AncfTireStrainChapter : public ChapterBase {
public:
    AncfTireStrainChapter()
        : tire_(56, 5, 0.65, 1.25),
          fvmRoadFilm_(64, 1, 16, 9.0, 1.0, 2.4) {
        fvmRoadFilm_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        reset();
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Deformable Mechanics: ANCF Strain & 3D Neo-Hookean FEA Tire + Wet-Road FVM";
    }

    std::string getChapterHeading() const override {
        return "Continuum Elasticity : Rolling Deformable Tire (Radial Strain, 3D FEA Stress & Wet-Road FVM)";
    }

    void reset() override {
        hubAngleRad_ = 0.0;
        tHist_.clear();
        stressHist_.clear();
        deflHist_.clear();

        // 1. Reset ANCF Radial Strain Tire Mesh
        tire_.setAxleLoad(axleLoadN_);
        tire_.setInflationPressure(inflationKPa_);
        tire_.setAngularSpeed(wheelOmega_);
        tire_.reset({0.0, 0.25, 0.0});

        // 2. Build 3D Neo-Hookean Hyperelastic FEA Tire Carcass (36 x 3 layers = 540 tetrahedra)
        dfsim::FemMaterial rubberMat{
            dfsim::FemMaterialModel::NeoHookean,
            "Radial Ply Tire Rubber (Neo-Hookean)",
            rubberModulusMPa_ * 1e6,
            0.45,
            1150.0,
            2.4,
            0.0025
        };
        femTire_.setMaterial(rubberMat);
        femTire_.setGravity({0.0, -9.81, 0.0});
        femTire_.buildCylindricalShell(36, 3, 0.65, 1.25, 0.90, true);
        dfsim::Vec3d hub = tire_.getHubCenter();
        for (auto& n : femTire_.getNodesMutable()) {
            n.pos += hub;
        }

        // 3. Initialize lightweight 2D Shallow-Water FVM Wet-Road Film (64 x 1 x 16 = 1,024 cells)
        fvmRoadFilm_ = dfsim::FiniteVolumeGrid(64, 1, 16, 9.0, 1.0, 2.4);
        fvmRoadFilm_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        fvmRoadFilm_.setGravity({0.0, -9.81, 0.0});
        fvmRoadFilm_.reset(0.055, 101325.0, 293.15);
    }

    void stepPhysics(double dt) override {
        if (dt <= 0.0) return;
        hubAngleRad_ += wheelOmega_ * dt;

        // Reduce effective contact load slightly at high speed on wet road due to hydrodynamic lift
        double treadSpeed = std::abs(wheelOmega_) * 1.25;
        double hydroLiftN = enableWetRoad_ ? std::min(0.45 * axleLoadN_, 18.0 * treadSpeed * treadSpeed) : 0.0;
        double effectiveLoadN = std::max(250.0, axleLoadN_ - hydroLiftN);

        // 1. Step ANCF Radial Strain Tire Solver
        tire_.setAxleLoad(effectiveLoadN);
        tire_.setInflationPressure(inflationKPa_);
        tire_.setAngularSpeed(wheelOmega_);
        tire_.step(dt, -1.0);

        // 2. Sync & Step 3D Neo-Hookean FEA Tire Carcass with Hub Rotation, Inflation & Road Contact
        dfsim::Vec3d hub = tire_.getHubCenter();
        double cosA = std::cos(hubAngleRad_);
        double sinA = std::sin(hubAngleRad_);
        double pForceScale = inflationKPa_ * 1.35;

        femTire_.clearExternalForces();
        for (auto& n : femTire_.getNodesMutable()) {
            if (n.fixed) {
                double rx = n.restPos.x * cosA - n.restPos.y * sinA;
                double ry = n.restPos.x * sinA + n.restPos.y * cosA;
                n.pos = {hub.x + rx, hub.y + ry, hub.z + n.restPos.z};
                n.vel = {-wheelOmega_ * ry, wheelOmega_ * rx, 0.0};
            } else {
                dfsim::Vec3d rel = n.pos - hub;
                double r = std::hypot(rel.x, rel.y);
                if (r > 1e-4) {
                    dfsim::Vec3d radDir{rel.x / r, rel.y / r, 0.0};
                    double zSign = (n.restPos.z > 0.01) ? 1.0 : ((n.restPos.z < -0.01) ? -1.0 : 0.0);
                    n.extForce += radDir * pForceScale + dfsim::Vec3d{0.0, 0.0, zSign * pForceScale * 0.25};
                }
            }
        }

        femTire_.step(dt, 16, -1.0);

        // Tangential road grip & wet-road FVM splash coupling at y = -1.0
        const double roadY = -1.0;
        double tanVelX = -wheelOmega_ * 1.25;
        for (auto& n : femTire_.getNodesMutable()) {
            if (n.fixed) continue;
            if (n.pos.y <= roadY + 0.015) {
                if (n.pos.y < roadY) {
                    n.pos.y = roadY;
                    if (n.vel.y < 0.0) n.vel.y = 0.0;
                }
                double grip = enableWetRoad_
                    ? dfsim::clampDouble(1.0 - 0.07 * std::abs(wheelOmega_), 0.25, 0.95)
                    : 0.96;
                n.vel.x = n.vel.x * (1.0 - grip) + tanVelX * grip;

                if (enableWetRoad_ && std::abs(wheelOmega_) > 0.1) {
                    double normX = dfsim::clampDouble((n.pos.x + 4.5) / 9.0, 0.05, 0.95);
                    double normZ = dfsim::clampDouble((n.pos.z + 1.2) / 2.4, 0.10, 0.90);
                    fvmRoadFilm_.addWaterSplash(normX, normZ, 0.0045 * std::abs(wheelOmega_) * dt * 60.0, 0.35);
                    fvmRoadFilm_.addMomentumImpulse(normX, 0.50, normZ, {tanVelX * 0.05 * dt, 0.0, 0.0}, 0.40);
                }
            }
        }

        // 3. Step 2D Shallow-Water FVM Wet-Road Film
        if (enableWetRoad_) {
            fvmRoadFilm_.step(dt, 0.45);
            int nx = fvmRoadFilm_.getNx();
            int nz = fvmRoadFilm_.getNz();
            for (int k = 0; k < nz; ++k) {
                for (int i = 0; i < nx; ++i) {
                    auto& c = fvmRoadFilm_.atMutable(i, 0, k);
                    c.rho = 0.055 + (c.rho - 0.055) * 0.96;
                    c.u *= 0.96;
                    c.w *= 0.96;
                }
            }
        }

        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.015) {
            if (tHist_.size() >= 1200) {
                tHist_.erase(tHist_.begin());
                stressHist_.erase(stressHist_.begin());
                deflHist_.erase(deflHist_.begin());
            }
            tHist_.push_back(simTime_);
            stressHist_.push_back(femTire_.getMaxVonMisesStress() * 1e-3); // kPa
            deflHist_.push_back(std::max(0.0, (1.25 - (hub.y - roadY)) * 1000.0)); // mm
        }
    }

    void onKeyPressed(int glfwKey) override {
        if (glfwKey == GLFW_KEY_D) wheelOmega_ -= 0.8;
        if (glfwKey == GLFW_KEY_A) wheelOmega_ += 0.8;
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 0.5, 12);

        // 1. Asphalt Road Surface at y = -1.0
        renderer.drawBox({0.0, -1.12, 0.0}, {4.5, 0.12, 1.2}, 0.0,
                         {0.26f, 0.28f, 0.31f, 0.95f}, {0.6f, 0.65f, 0.7f, 1.0f}, is3D);

        // 2. Optional 2D FVM Wet-Road Water Film & Wake Ripples
        if (enableWetRoad_) {
            std::vector<double> fvmH = fvmRoadFilm_.extractWaterHeightfield();
            int nx = fvmRoadFilm_.getNx();
            int nz = fvmRoadFilm_.getNz();
            std::vector<double> waterHeights(fvmH.size());
            for (size_t i = 0; i < fvmH.size(); ++i) {
                waterHeights[i] = -1.0 + fvmH[i];
            }

            if (is3D) {
                renderer.setWaterLevel(-0.945, simTime_);
                renderer.drawWaterSurface(waterHeights, nx, nz,
                                          -4.5, 4.5, -1.2, 1.2, -1.0,
                                          {0.18f, 0.62f, 0.95f, 0.85f}, simTime_, true);
            } else {
                int midZ = nz / 2;
                double dx = 9.0 / (nx - 1);
                std::vector<dfsim::Vec3d> filmLine;
                filmLine.reserve(nx);
                for (int i = 0; i < nx; ++i) {
                    filmLine.push_back({-4.5 + i * dx, waterHeights[midZ * nx + i], 0.05});
                }
                renderer.drawPolyline(filmLine, {0.25f, 0.85f, 1.0f, 1.0f}, false);
            }
        }

        // 3. Rigid Steel Inner Wheel Hub + 5 Rotating Spokes
        dfsim::Vec3d hub = tire_.getHubCenter();
        const double hubRadius = 0.64;
        renderer.drawCircleOrCylinder(hub, hubRadius, hubAngleRad_,
                                      {0.25f, 0.28f, 0.32f, 0.80f},
                                      {0.65f, 0.70f, 0.75f, 1.0f}, is3D);

        constexpr int kNumSpokes = 5;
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

        // 4. Render Tire Carcass: either 3D Neo-Hookean FEA Mesh (von Mises) OR ANCF Radial Strain Mesh
        if (renderModeIdx_ == 1) {
            renderer.drawFiniteElementMesh(femTire_, is3D, false);
        } else {
            const auto& nodes = tire_.getNodes();
            int nC = tire_.getNumCircumferential();
            int nR = tire_.getNumRadialLayers();
            double minStrain = std::min(-1e-5, tire_.getMaxCompressiveStrain());
            double maxStrain = std::max( 1e-5, tire_.getMaxTensileStrain());

            for (int r = 0; r < nR; ++r) {
                for (int c = 0; c < nC; ++c) {
                    const auto& cur = nodes[r * nC + c];
                    const auto& nextC = nodes[r * nC + ((c + 1) % nC)];
                    Color4 col = strainToJetColor(cur.radialStrain, minStrain, maxStrain);

                    if (!is3D) {
                        renderer.drawLine(cur.worldPos, nextC.worldPos, col);
                        if (r + 1 < nR) {
                            const auto& nextR = nodes[(r + 1) * nC + c];
                            renderer.drawLine(cur.worldPos, nextR.worldPos, col);
                        }
                    } else {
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
    }

    void renderTelemetryHUD() override {
        ImGui::Text("Press A / D to adjust Rolling Speed | Space to Pause | Tab to toggle 2D/3D");
        ImGui::Text("ANCF Radial Strain: Peak Tension = +%.6f | Contact Compression = %.6f | 3D FEA von Mises = %.2f kPa",
                    tire_.getMaxTensileStrain(), tire_.getMaxCompressiveStrain(),
                    femTire_.getMaxVonMisesStress() * 1e-3);
        ImGui::Text("Axle Load = %.0f N | Inflation Pressure = %.0f kPa | Angular Speed = %.2f rad/s | FVM Wave = %.2f m/s",
                    axleLoadN_, inflationKPa_, wheelOmega_, fvmRoadFilm_.computeMaxWaveSpeed());
    }

    void renderControlsWindow(Camera&) override {
        ImGui::Combo("Carcass Visualization", &renderModeIdx_,
                     "ANCF Radial Strain Mesh (eps_r)\0"
                     "3D Neo-Hookean FEA Mesh (von Mises)\0");

        float load = static_cast<float>(axleLoadN_);
        float pres = static_cast<float>(inflationKPa_);
        float omg  = static_cast<float>(wheelOmega_);
        float eMPa = static_cast<float>(rubberModulusMPa_);

        if (ImGui::SliderFloat("Vertical Axle Load (N)", &load, 1000.0f, 12000.0f, "%.0f N")) {
            axleLoadN_ = static_cast<double>(load);
        }
        if (ImGui::SliderFloat("Inflation Pressure (kPa)", &pres, 120.0f, 400.0f, "%.0f kPa")) {
            inflationKPa_ = static_cast<double>(pres);
        }
        if (ImGui::SliderFloat("Rolling Speed (rad/s)", &omg, -8.0f, 8.0f, "%.2f rad/s")) {
            wheelOmega_ = static_cast<double>(omg);
        }
        if (ImGui::SliderFloat("Rubber Modulus E (MPa)", &eMPa, 1.2f, 8.0f, "%.2f MPa")) {
            rubberModulusMPa_ = static_cast<double>(eMPa);
            auto mat = femTire_.getMaterial();
            mat.youngsModulus = rubberModulusMPa_ * 1e6;
            femTire_.setMaterial(mat);
        }

        ImGui::Checkbox("Enable Wet-Road FVM Water Film", &enableWetRoad_);

        // Dynamic Jet Colormap Legend
        ImGui::Separator();
        if (renderModeIdx_ == 0) {
            double sMin = std::min(-1e-5, tire_.getMaxCompressiveStrain());
            double sMax = std::max( 1e-5, tire_.getMaxTensileStrain());
            double sUpperMid = sMin + 0.667 * (sMax - sMin);
            double sLowerMid = sMin + 0.333 * (sMax - sMin);

            ImGui::Text("Radial Strain Colormap (Dynamic):");
            ImGui::TextColored(ImVec4(0.95f, 0.20f, 0.20f, 1.0f), "  %+.5f  (Max Sidewall Tension)", sMax);
            ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.20f, 1.0f), "  %+.5f  (Crown Expansion)", sUpperMid);
            ImGui::TextColored(ImVec4(0.20f, 0.90f, 0.45f, 1.0f), "  %+.5f  (Neutral Transition)", sLowerMid);
            ImGui::TextColored(ImVec4(0.20f, 0.45f, 0.98f, 1.0f), "  %+.5f  (Road Contact Compression)", sMin);
        } else {
            double vmMax = std::max(0.1, femTire_.getMaxVonMisesStress() * 1e-3);
            ImGui::Text("3D FEA von Mises Stress (kPa):");
            ImGui::TextColored(ImVec4(0.95f, 0.20f, 0.20f, 1.0f), "  %.1f kPa  (Contact Patch & Bead)", vmMax);
            ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.20f, 1.0f), "  %.1f kPa  (Lower Sidewall)", vmMax * 0.67);
            ImGui::TextColored(ImVec4(0.20f, 0.90f, 0.45f, 1.0f), "  %.1f kPa  (Shoulder Zone)", vmMax * 0.33);
            ImGui::TextColored(ImVec4(0.20f, 0.45f, 0.98f, 1.0f), "  0.0 kPa   (Upper Crown)");
        }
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

        ImGui::Checkbox("Auto-Fit Y-Axis", &autoFitYAxis_);
        ImGui::SameLine();
        ImGui::TextDisabled("(Uncheck to manually zoom/pan Y-axis)");

        ImPlotCond yLimitCond = autoFitYAxis_ ? ImPlotCond_Always : ImPlotCond_Once;
        auto [minEpsIt, maxEpsIt] = std::minmax_element(strainGrid.begin(), strainGrid.end());
        double epsMin = std::min(-0.0005, *minEpsIt * 1.15);
        double epsMax = std::max( 0.0005, *maxEpsIt * 1.15);

        if (ImPlot::BeginPlot("Circumferential Radial Strain Distribution eps_r(theta)", ImVec2(-1, 185))) {
            ImPlot::SetupAxes("Circumferential Angle (deg)", "Radial Strain eps_r",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, epsMin, epsMax, yLimitCond);
            ImPlot::PlotLine("Outer Tread Strain", degGrid.data(), strainGrid.data(), nC);
            ImPlot::EndPlot();
        }

        if (!tHist_.empty()) {
            auto [minSIt, maxSIt] = std::minmax_element(stressHist_.begin(), stressHist_.end());
            auto [minDIt, maxDIt] = std::minmax_element(deflHist_.begin(), deflHist_.end());
            double yMin = std::min({0.0, *minSIt, *minDIt});
            double yMax = std::max({10.0, *maxSIt, *maxDIt}) * 1.15;

            if (ImPlot::BeginPlot("3D FEA Peak von Mises Stress (kPa) & Contact Deflection (mm)", ImVec2(-1, 185))) {
                ImPlot::SetupAxes("Time t (s)", "Stress (kPa) / Deflection (mm)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
                ImPlot::SetupAxisLimits(ImAxis_Y1, yMin, yMax, yLimitCond);
                ImPlot::PlotLine("Peak von Mises (kPa)", tHist_.data(), stressHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::PlotLine("Contact Deflection (mm)", tHist_.data(), deflHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset3D({0.0, 0.1, 0.0}, 4.2, 32.0, 18.0);
    }

private:
    static Color4 strainToJetColor(double strain, double minStrain, double maxStrain) {
        double span = std::max(1e-8, maxStrain - minStrain);
        double t = dfsim::clampDouble((strain - minStrain) / span, 0.0, 1.0);
        float r = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 3.0), 0.0, 1.0));
        float g = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 2.0), 0.0, 1.0));
        float b = static_cast<float>(dfsim::clampDouble(1.5 - std::abs(4.0 * t - 1.0), 0.0, 1.0));
        return {r, g, b, 1.0f};
    }

    dfsim::DeformableTireMesh tire_;
    dfsim::FiniteElementSolver femTire_;
    dfsim::FiniteVolumeGrid fvmRoadFilm_;

    int renderModeIdx_       = 0;
    bool enableWetRoad_      = true;
    bool autoFitYAxis_       = true;
    double axleLoadN_        = 4500.0;
    double inflationKPa_     = 240.0;
    double wheelOmega_       = -2.2;
    double rubberModulusMPa_ = 3.2;
    double hubAngleRad_      = 0.0;

    std::vector<double> tHist_;
    std::vector<double> stressHist_;
    std::vector<double> deflHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::AncfTireStrainChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
