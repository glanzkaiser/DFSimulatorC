#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <limits>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/MechanicsGravity.h>

#include "ChapterBase.h"
#include "AppHost.h"

namespace dfsim_ui {

enum class GravityPreset {
    EarthSunElliptical = 0,
    ThreeBodyFigure8   = 1,
    ShellTheoremProbe  = 2
};

class GravityOrbitsChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter IX: Gravitation, Orbits & Shell Theorem";
    }

    std::string getChapterHeading() const override {
        switch (preset_) {
            case GravityPreset::EarthSunElliptical: return "Gravitation : Kepler Orbits & Escape Speed (Velocity Verlet)";
            case GravityPreset::ThreeBodyFigure8:   return "Gravitation : Three-Body Figure-Eight Choreography";
            case GravityPreset::ShellTheoremProbe:  return "Gravitation : Newton's Shell Theorem (Interior vs Exterior g(r))";
        }
        return "DFSimulatorC++ Gravitation";
    }

    void reset() override {
        selectedIdx_ = -1;
        trails_.clear();
        tDaysHist_.clear();
        keHist_.clear();
        peHist_.clear();
        etotHist_.clear();
        rHist_.clear();

        if (preset_ == GravityPreset::EarthSunElliptical) {
            worldScale_ = 5.0e10;        // 1 render unit = 5e10 m (~1/3 AU)
            timeWarp_   = 86400.0 * 3.0; // 3 Earth days per sim second
            grav_.setupEarthSunSystem();
            auto& bodies = grav_.getBodiesMutable();
            if (bodies.size() >= 2) {
                bodies[1].vel *= initVelScale_;
            }
        } else if (preset_ == GravityPreset::ThreeBodyFigure8) {
            worldScale_ = 3.5e8;         // 1 render unit = 3.5e8 m
            timeWarp_   = 45000.0;
            grav_.setupThreeBodyFigureEight();
        } else {
            // Shell Theorem: massive planet at origin + test probe oscillating straight through a tunnel!
            worldScale_ = 2.5e6;         // 1 render unit = 2500 km
            timeWarp_   = 600.0;
            grav_.clear();
            double planetMass = 5.972e24;
            double planetRad  = 6.371e6; // 6371 km
            grav_.addBody({planetMass, planetRad, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, true});
            // Test probe released from rest at r = 1.6 * R_planet (falls into SHM tunnel through center!)
            grav_.addBody({1000.0, 2.0e5, {1.6 * planetRad, 0.0, 0.0}, {0.0, 0.0, 0.0}, false});
        }

        trails_.resize(grav_.getBodies().size());
        rebuildShellCurve();
    }

    void stepPhysics(double dt) override {
        // Sub-step warped orbital time with symplectic Velocity Verlet
        double warpedDt = dt * timeWarp_;
        int subSteps = 20;
        double subDt = warpedDt / subSteps;
        for (int s = 0; s < subSteps; ++s) {
            grav_.step(subDt);
        }

        const auto& bodies = grav_.getBodies();
        if (trails_.size() != bodies.size()) trails_.resize(bodies.size());

        // Record orbital trails & ImPlot telemetry
        if (tDaysHist_.empty() || (simTime_ - lastRecordSimTime_) >= 0.015) {
            lastRecordSimTime_ = simTime_;

            for (size_t i = 0; i < bodies.size(); ++i) {
                if (!bodies[i].fixed) {
                    if (trails_[i].size() >= 600) trails_[i].erase(trails_[i].begin());
                    trails_[i].push_back(bodies[i].pos / worldScale_);
                }
            }

            if (tDaysHist_.size() >= 1500) {
                tDaysHist_.erase(tDaysHist_.begin());
                keHist_.erase(keHist_.begin());
                peHist_.erase(peHist_.begin());
                etotHist_.erase(etotHist_.begin());
                rHist_.erase(rHist_.begin());
            }

            double days = (simTime_ * timeWarp_) / 86400.0;
            tDaysHist_.push_back(days);

            double ke = 0.0;
            for (const auto& b : bodies) ke += 0.5 * b.mass * b.vel.normSq();
            double etot = grav_.computeTotalMechanicalEnergy();
            double pe = etot - ke;

            // Scale energies to GJ (1e9 J) for readable plot axes
            keHist_.push_back(ke * 1e-9);
            peHist_.push_back(pe * 1e-9);
            etotHist_.push_back(etot * 1e-9);

            double rNorm = (bodies.size() >= 2) ? ((bodies[1].pos - bodies[0].pos).norm() / worldScale_) : 0.0;
            rHist_.push_back(rNorm);
        }
    }

    void onKeyPressed(int glfwKey) override {
        auto& bodies = grav_.getBodiesMutable();
        if (bodies.size() < 2) return;
        // Prograde (+5%) or Retrograde (-5%) orbital burn with D / A keys
        if (glfwKey == GLFW_KEY_D) bodies[1].vel *= 1.05;
        if (glfwKey == GLFW_KEY_A) bodies[1].vel *= 0.95;
    }

    void onMouseClick(const dfsim::Vec3d& rayOrigin, const dfsim::Vec3d& rayDir, bool is2D) override {
        const auto& bodies = grav_.getBodies();
        int bestIdx = -1;
        double bestDist = std::numeric_limits<double>::max();

        for (size_t i = 0; i < bodies.size(); ++i) {
            dfsim::Vec3d renderPos = bodies[i].pos / worldScale_;
            double pickRadius = getBodyRenderRadius(i);

            if (is2D) {
                dfsim::Vec3d clickPt{rayOrigin.x, rayOrigin.y, 0.0};
                double d = (clickPt - renderPos).norm();
                if (d <= pickRadius * 1.4 && d < bestDist) {
                    bestDist = d;
                    bestIdx = static_cast<int>(i);
                }
            } else {
                dfsim::Vec3d oc = rayOrigin - renderPos;
                double bProj = oc.dot(rayDir);
                double disc = bProj * bProj - (oc.dot(oc) - pickRadius * pickRadius * 1.8);
                if (disc >= 0.0) {
                    double tHit = -bProj - std::sqrt(disc);
                    if (tHit > 0.0 && tHit < bestDist) {
                        bestDist = tHit;
                        bestIdx = static_cast<int>(i);
                    }
                }
            }
        }
        selectedIdx_ = bestIdx;
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 16);

        const auto& bodies = grav_.getBodies();

        // 1. Render Orbital Trails
        for (size_t i = 0; i < trails_.size(); ++i) {
            if (trails_[i].size() >= 2) {
                Color4 trailCol = (i == 1) ? Color4{0.35f, 0.85f, 0.95f, 0.85f}
                                           : Color4{0.95f, 0.65f, 0.35f, 0.85f};
                renderer.drawPolyline(trails_[i], trailCol, false);
            }
        }

        // 2. Render Celestial Bodies
        for (size_t i = 0; i < bodies.size(); ++i) {
            dfsim::Vec3d rPos = bodies[i].pos / worldScale_;
            double rVis = getBodyRenderRadius(i);

            Color4 fillCol, outCol;
            if (bodies[i].fixed) {
                if (preset_ == GravityPreset::ShellTheoremProbe) {
                    // Semi-transparent planet shell so you can watch the probe oscillate inside!
                    fillCol = {0.25f, 0.55f, 0.85f, 0.25f};
                    outCol  = {0.45f, 0.80f, 1.00f, 1.00f};
                } else {
                    fillCol = {1.00f, 0.78f, 0.20f, 0.85f};
                    outCol  = {1.00f, 0.90f, 0.40f, 1.00f};
                }
            } else {
                fillCol = {0.35f, 0.75f, 0.95f, 0.75f};
                outCol  = {0.65f, 0.90f, 1.00f, 1.00f};
            }

            if (is3D && preset_ != GravityPreset::ShellTheoremProbe) {
                renderer.drawSphere3D(rPos, rVis, outCol);
            } else {
                renderer.drawCircleOrCylinder(rPos, rVis, 0.0, fillCol, outCol, is3D);
            }

            // Velocity & Gravitational Acceleration vectors for orbiting bodies
            if (!bodies[i].fixed && showVectors_) {
                dfsim::Vec3d vDir = bodies[i].vel.normalized();
                renderer.drawArrow(rPos, rPos + vDir * 0.9, {0.30f, 0.95f, 0.45f, 1.0f}, 0.16);

                dfsim::Vec3d gField = grav_.computeGravitationalFieldAt(bodies[i].pos);
                renderer.drawArrow(rPos, rPos + gField.normalized() * 0.75, {0.95f, 0.40f, 0.40f, 1.0f}, 0.15);
            }
        }

        // 3. Highlight Selected Body
        if (selectedIdx_ >= 0 && selectedIdx_ < static_cast<int>(bodies.size())) {
            dfsim::Vec3d rPos = bodies[selectedIdx_].pos / worldScale_;
            double rVis = getBodyRenderRadius(selectedIdx_) * 1.25;
            renderer.drawCircleOrCylinder(rPos, rVis, 0.0,
                                          {1.0f, 0.9f, 0.2f, 0.08f},
                                          {1.0f, 0.9f, 0.2f, 1.0f}, false);
        }
    }

    void renderTelemetryHUD() override {
        ImGui::Text("Click any body to inspect Mass & Escape Speed | D: Prograde Burn (+5%%) | A: Retrograde (-5%%)");
        const auto& bodies = grav_.getBodies();
        if (bodies.size() >= 2) {
            double r = (bodies[1].pos - bodies[0].pos).norm();
            double v = bodies[1].vel.norm();
            double vEsc = dfsim::GravitySimulator::computeEscapeSpeed(bodies[0].mass, r);
            dfsim::Vec3d gLocal = grav_.computeGravitationalFieldAt(bodies[1].pos);

            ImGui::Text("Orbital Distance r = %.4e m | Speed |v| = %.2f m/s", r, v);
            ImGui::Text("Local Escape Speed v_esc = %.2f m/s (v / v_esc = %.3f)", vEsc, v / vEsc);
            ImGui::Text("Gravitational Field |g(r)| = %.4e m/s^2", gLocal.norm());
            ImGui::Text("Total Mechanical Energy E = %.4e J", grav_.computeTotalMechanicalEnergy());
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int curPreset = static_cast<int>(preset_);
        if (ImGui::Combo("Gravitation Scenario", &curPreset,
                         "Earth-Sun Elliptical Orbit\0Three-Body Figure-8\0Shell Theorem Tunnel Probe\0")) {
            preset_ = static_cast<GravityPreset>(curPreset);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        if (preset_ == GravityPreset::EarthSunElliptical) {
            float vScale = static_cast<float>(initVelScale_);
            if (ImGui::SliderFloat("Initial Speed Multiplier", &vScale, 0.50f, 1.45f, "%.2f x v_perihelion")) {
                initVelScale_ = static_cast<double>(vScale);
                resetSimTime();
                reset();
            }
            if (ImGui::Button("Circular Orbit")) {
                initVelScale_ = 0.983;
                resetSimTime();
                reset();
            }
            ImGui::SameLine();
            if (ImGui::Button("Escape Trajectory (v >= v_esc)")) {
                initVelScale_ = 1.40;
                resetSimTime();
                reset();
            }
        }

        float warpDays = static_cast<float>(timeWarp_ / 86400.0);
        if (ImGui::SliderFloat("Time Warp (days/s)", &warpDays, 0.005f, 15.0f, "%.3f days/s")) {
            timeWarp_ = static_cast<double>(warpDays) * 86400.0;
        }
        ImGui::Checkbox("Show Velocity (Green) & Gravity (Red) Vectors", &showVectors_);

        // Click-to-Inspect Selected Celestial Body
        auto& bodies = grav_.getBodiesMutable();
        if (selectedIdx_ >= 0 && selectedIdx_ < static_cast<int>(bodies.size())) {
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.3f, 1.0f), "Selected Celestial Body [%d]", selectedIdx_);
            ImGui::SameLine();
            if (ImGui::SmallButton("Deselect")) {
                selectedIdx_ = -1;
            } else {
                dfsim::CelestialBody& b = bodies[selectedIdx_];
                double massExp = std::log10(std::max(1.0, b.mass));
                float expSlider = static_cast<float>(massExp);
                if (ImGui::SliderFloat("Mass log10(M kg)", &expSlider, 20.0f, 31.0f, "10^%.2f kg")) {
                    b.mass = std::pow(10.0, static_cast<double>(expSlider));
                    if (selectedIdx_ == 0) rebuildShellCurve();
                }
                ImGui::Text("Exact Mass M = %.4e kg", b.mass);
                ImGui::Text("Speed |v| = %.2f m/s", b.vel.norm());
                double vEscSelf = dfsim::GravitySimulator::computeEscapeSpeed(b.mass, b.radius);
                ImGui::Text("Surface Escape Speed = %.2f m/s", vEscSelf);
            }
        }
    }

    void renderPlotsWindow() override {
        if (tDaysHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream live orbital telemetry...");
            return;
        }

        if (ImPlot::BeginPlot("Orbital Mechanical Energy K(t), U(t) & E_total(t)", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Elapsed Time (days)", "Energy (GJ)", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Kinetic K", tDaysHist_.data(), keHist_.data(), static_cast<int>(tDaysHist_.size()));
            ImPlot::PlotLine("Potential U", tDaysHist_.data(), peHist_.data(), static_cast<int>(tDaysHist_.size()));
            ImPlot::PlotLine("Total E = K + U", tDaysHist_.data(), etotHist_.data(), static_cast<int>(tDaysHist_.size()));
            ImPlot::EndPlot();
        }

        if (ImPlot::BeginPlot("Radial Distance r(t) from Central Body", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Elapsed Time (days)", "Normalized Radius r / Scale", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("r(t)", tDaysHist_.data(), rHist_.data(), static_cast<int>(tDaysHist_.size()));
            ImPlot::EndPlot();
        }

        if (!shellRGrid_.empty()) {
            if (ImPlot::BeginPlot("Newton's Shell Theorem: Field Strength g(r) vs Radius r/R", ImVec2(-1, 145))) {
                ImPlot::SetupAxes("Normalized Radius r / R_planet", "Field g(r) / g_surface",
                                 ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("g(r) Profile", shellRGrid_.data(), shellGGrid_.data(),
                                 static_cast<int>(shellRGrid_.size()));

                const auto& bodies = grav_.getBodies();
                if (bodies.size() >= 2 && bodies[0].radius > 0.0) {
                    double curRatio = (bodies[1].pos - bodies[0].pos).norm() / bodies[0].radius;
                    double curG = grav_.computeGravitationalFieldAt(bodies[1].pos).norm() /
                                  ((dfsim::Constants::G * bodies[0].mass) / (bodies[0].radius * bodies[0].radius));
                    ImPlot::PlotScatter("Probe Position", &curRatio, &curG, 1);
                }
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        if (preset_ == GravityPreset::EarthSunElliptical) {
            camera.reset2D(0.0, 0.0, 4.2);
        } else if (preset_ == GravityPreset::ThreeBodyFigure8) {
            camera.reset2D(0.0, 0.0, 3.6);
        } else {
            camera.reset2D(0.0, 0.0, 4.8);
        }
    }

private:
    double getBodyRenderRadius(size_t idx) const {
        const auto& bodies = grav_.getBodies();
        if (idx >= bodies.size()) return 0.2;
        if (preset_ == GravityPreset::ShellTheoremProbe && idx == 0) {
            return bodies[0].radius / worldScale_; // Exact scaled radius (2.55 units)
        }
        return bodies[idx].fixed ? 0.35 : 0.18;
    }

    void rebuildShellCurve() {
        shellRGrid_.clear();
        shellGGrid_.clear();
        constexpr int kSamples = 160;
        for (int i = 0; i < kSamples; ++i) {
            double rRatio = (3.0 * i) / (kSamples - 1);
            double gRatio = (rRatio < 1.0) ? rRatio : (1.0 / (rRatio * rRatio));
            shellRGrid_.push_back(rRatio);
            shellGGrid_.push_back(gRatio);
        }
    }

    GravityPreset preset_ = GravityPreset::EarthSunElliptical;
    dfsim::GravitySimulator grav_;
    int selectedIdx_ = -1;

    double worldScale_        = 5.0e10;
    double timeWarp_          = 86400.0 * 3.0;
    double initVelScale_      = 1.0;
    double lastRecordSimTime_ = 0.0;
    bool showVectors_         = true;

    std::vector<std::vector<dfsim::Vec3d>> trails_;
    std::vector<double> tDaysHist_;
    std::vector<double> keHist_;
    std::vector<double> peHist_;
    std::vector<double> etotHist_;
    std::vector<double> rHist_;

    std::vector<double> shellRGrid_;
    std::vector<double> shellGGrid_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::GravityOrbitsChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

