#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class VerticalSpringMassChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter XI (Halliday Ch. 15): Vertical Spring-Mass Oscillator (RK4)";
    }

    std::string getChapterHeading() const override {
        return "Oscillations : Vertical Spring-Mass System, Static Equilibrium & Energy (RK4)";
    }

    void reset() override {
        tHist_.clear();
        yHist_.clear();
        vHist_.clear();
        envPosHist_.clear();
        envNegHist_.clear();
        keHist_.clear();
        peHist_.clear();
        etotHist_.clear();

        // y is measured relative to the loaded static equilibrium position (y = 0 in diagram)
        y_ = y0_;
        v_ = v0_;
    }


    void stepPhysics(double dt) override {
        // Sub-step RK4 8x per frame for accurate harmonic motion and energy conservation
        const int subSteps = 8;
        const double subDt = dt / subSteps;

        // Ceiling is at Y = +3.0 m; unstretched spring length L0 = 1.6 m.
        // Static equilibrium stretch: deltaY_eq = (m * g) / k
        // Highest allowed center Y before hitting ceiling box bottom (Y = 2.85 - radius)
        const double ceilingBottomY = 2.85;
        const double bobRadius = getBobRadius();
        const double yEqWorld = getEquilibriumWorldY();
        const double maxAllowedY = (ceilingBottomY - bobRadius) - yEqWorld;

        for (int s = 0; s < subSteps; ++s) {
            stepRK4(subDt);

            // Prevent bob from tunneling upward through the top green ceiling support
            if (y_ > maxAllowedY) {
                y_ = maxAllowedY;
                if (v_ > 0.0) {
                    v_ = -0.80 * v_;
                }
            }
        }

        // Record telemetry at ~100 Hz for ImPlot
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.01) {
            if (tHist_.size() >= 1500) {
                tHist_.erase(tHist_.begin());
                yHist_.erase(yHist_.begin());
                vHist_.erase(vHist_.begin());
                envPosHist_.erase(envPosHist_.begin());
                envNegHist_.erase(envNegHist_.begin());
                keHist_.erase(keHist_.begin());
                peHist_.erase(peHist_.begin());
                etotHist_.erase(etotHist_.begin());
            }

            double ke = 0.5 * mass_ * v_ * v_;
            double pe = 0.5 * kSpring_ * y_ * y_;

            // Exact underdamped amplitude envelope: A_0 * exp(-b * t / (2 * m))
            double w0 = std::sqrt(kSpring_ / std::max(0.05, mass_));
            double gamma = dampingB_ / (2.0 * std::max(0.05, mass_));
            double amp0 = std::abs(y0_);
            if (gamma < w0 && w0 > gamma + 1e-6) {
                double wd = std::sqrt(w0 * w0 - gamma * gamma);
                double num = v0_ + gamma * y0_;
                amp0 = std::hypot(y0_, num / wd);
            }
            double env = amp0 * std::exp(-gamma * simTime_);

            tHist_.push_back(simTime_);
            yHist_.push_back(y_);
            vHist_.push_back(v_);
            envPosHist_.push_back(env);
            envNegHist_.push_back(-env);
            keHist_.push_back(ke);
            peHist_.push_back(pe);
            etotHist_.push_back(ke + pe);
        }
    }

    void onKeyPressed(int glfwKey) override {
        // Quick vertical impulse (W = upward kick, S = downward pull/kick)
        if (glfwKey == GLFW_KEY_W) v_ += 2.0 / std::max(0.1, mass_);
        if (glfwKey == GLFW_KEY_S) v_ -= 2.0 / std::max(0.1, mass_);
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        const double ceilingY = 3.0;
        const double ceilingHalfH = 0.15;
        const double springTopY = ceilingY - ceilingHalfH; // 2.85 m
        const double yEqWorld = getEquilibriumWorldY();
        const double bobCenterY = yEqWorld + y_;
        const double bobRadius = getBobRadius();

        // 1. Horizontal Green Ceiling Support Wall (Static green box)
        renderer.drawBox({0.0, ceilingY, 0.0}, {1.6, ceilingHalfH, 0.45}, 0.0,
                         {0.25f, 0.55f, 0.25f, 0.45f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);

        // 2. Unstretched Natural Length Reference Line (y_0, faint gray)
        double yUnstretched = springTopY - naturalLength_;
        renderer.drawLine({-1.3, yUnstretched, 0.0}, {1.3, yUnstretched, 0.0},
                          {0.55f, 0.55f, 0.60f, 0.45f});

        // 3. Loaded Equilibrium Reference Line (y = 0, dashed-style amber marker as in textbook diagram)
        renderer.drawLine({-1.6, yEqWorld, 0.0}, {1.6, yEqWorld, 0.0},
                          {0.95f, 0.85f, 0.30f, 0.85f});

        // 4. Displacement Indicator Arrow from Equilibrium (y = 0) to Current Bob Center (y)
        if (std::abs(y_) > 0.04) {
            renderer.drawArrow({1.15, yEqWorld, 0.0}, {1.15, bobCenterY, 0.0},
                               {0.95f, 0.85f, 0.30f, 0.95f}, 0.12);
        }

        // 5. Vertical Coiled Spring (from ceiling bottom to top of attached mass)
        dfsim::Vec3d springStart{0.0, springTopY, 0.0};
        dfsim::Vec3d springEnd{0.0, bobCenterY + bobRadius, 0.0};
        renderer.drawSpring(springStart, springEnd, 14, 0.32, {0.82f, 0.86f, 0.92f, 1.0f});

        // Optional vertical damper line alongside spring when damping b > 0
        if (dampingB_ > 0.0) {
            renderer.drawLine({-0.45, springTopY, 0.0}, {-0.45, bobCenterY + bobRadius, 0.0},
                              {0.95f, 0.55f, 0.30f, 0.85f});
        }

        // 6. Attached Mass Bob (Cyan/Sky-Blue Sphere matching textbook diagram)
        renderer.drawCircleOrCylinder({0.0, bobCenterY, 0.0}, bobRadius, 0.0,
                                      {0.25f, 0.72f, 0.95f, 0.92f},
                                      {0.75f, 0.95f, 1.00f, 1.0f}, is3D);

        // 7. Velocity Vector Arrow v(t) on the mass
        if (showVelocityArrow_ && std::abs(v_) > 0.05) {
            double zOff = is3D ? (bobRadius + 0.1) : 0.0;
            dfsim::Vec3d vStart{0.0, bobCenterY, zOff};
            dfsim::Vec3d vEnd{0.0, bobCenterY + v_ * 0.22, zOff};
            renderer.drawArrow(vStart, vEnd, {0.35f, 1.0f, 0.55f, 1.0f}, 0.14);
        }
    }

    void renderTelemetryHUD() override {
        double w0 = std::sqrt(kSpring_ / std::max(0.05, mass_));
        double periodT = (2.0 * dfsim::Constants::PI) / w0;
        double staticStretch = (mass_ * gravity_) / std::max(1.0, kSpring_);
        double ke = 0.5 * mass_ * v_ * v_;
        double pe = 0.5 * kSpring_ * y_ * y_;

        ImGui::Text("Press W / S for vertical impulse | Space to Pause | T to Reset | Tab for 2D/3D");
        ImGui::Text("Displacement from Equilibrium y = %+.4f m | Velocity v = %+.4f m/s", y_, v_);
        double bCrit = 2.0 * std::sqrt(kSpring_ * std::max(0.05, mass_));
        double zeta = dampingB_ / std::max(1e-6, bCrit);
        const char* regimeName = "Undamped (SHM)";
        if (zeta > 1.005)      regimeName = "Overdamped (zeta > 1)";
        else if (zeta >= 0.995) regimeName = "Critically Damped (zeta = 1)";
        else if (zeta > 1e-4)  regimeName = "Underdamped (0 < zeta < 1)";

        ImGui::Text("Static Stretch delta_y = %.4f m | omega_0 = %.3f rad/s | T_0 = %.3f s",
                    staticStretch, w0, periodT);
        ImGui::Text("Damping Regime: %s | b = %.2f kg/s (b_crit = %.2f kg/s, zeta = %.3f)",
                    regimeName, dampingB_, bCrit, zeta);
        ImGui::Text("Energies: Kinetic K = %.3f J | Elastic Potential U = %.3f J | Total E = %.3f J",
                    ke, pe, ke + pe);
    }


    void renderControlsWindow(Camera&) override {
        float m    = static_cast<float>(mass_);
        float k    = static_cast<float>(kSpring_);
        float b    = static_cast<float>(dampingB_);
        float g    = static_cast<float>(gravity_);
        float fm   = static_cast<float>(driveFm_);
        float wd   = static_cast<float>(driveW_);

        if (ImGui::SliderFloat("Mass m (kg)", &m, 0.2f, 15.0f, "%.2f kg")) mass_ = m;
        if (ImGui::SliderFloat("Spring Constant k (N/m)", &k, 5.0f, 200.0f, "%.1f N/m")) kSpring_ = k;
        if (ImGui::SliderFloat("Damping b (kg/s)", &b, 0.0f, 60.0f, "%.2f kg/s")) dampingB_ = b;

        // 1-Click Damping Regime Presets (automatically scaled to b_crit = 2 * sqrt(k * m))
        double bCrit = 2.0 * std::sqrt(kSpring_ * std::max(0.05, mass_));
        if (ImGui::Button("Undamped")) {
            dampingB_ = 0.0;
            resetSimTime();
            reset();
        }
        ImGui::SameLine();
        if (ImGui::Button("Underdamped")) {
            dampingB_ = 0.20 * bCrit; // zeta = 0.20
            resetSimTime();
            reset();
        }
        ImGui::SameLine();
        if (ImGui::Button("Critical")) {
            dampingB_ = bCrit;        // zeta = 1.00
            resetSimTime();
            reset();
        }
        ImGui::SameLine();
        if (ImGui::Button("Overdamped")) {
            dampingB_ = 1.80 * bCrit; // zeta = 1.80
            resetSimTime();
            reset();
        }

        if (ImGui::SliderFloat("Gravity g (m/s^2)", &g, 0.0f, 25.0f, "%.2f m/s^2")) gravity_ = g;

        ImGui::Separator();
        ImGui::Text("External Driving Force F(t) = F_m cos(omega_d t):");
        if (ImGui::SliderFloat("Drive Amplitude F_m (N)", &fm, 0.0f, 50.0f, "%.1f N")) driveFm_ = fm;
        if (ImGui::SliderFloat("Drive Freq omega_d (rad/s)", &wd, 0.2f, 20.0f, "%.2f rad/s")) driveW_ = wd;
        if (ImGui::Button("Match Resonance (omega_d = omega_0)")) {
            driveW_ = std::sqrt(kSpring_ / std::max(0.05, mass_));
        }

        ImGui::Separator();
        ImGui::Text("Initial Conditions (on Reset T):");
        float yInit = static_cast<float>(y0_);
        float vInit = static_cast<float>(v0_);
        if (ImGui::SliderFloat("Initial Displacement y_0 (m)", &yInit, -1.8f, 1.8f, "%.2f m")) y0_ = yInit;
        if (ImGui::SliderFloat("Initial Velocity v_0 (m/s)", &vInit, -5.0f, 5.0f, "%.2f m/s")) v0_ = vInit;

        ImGui::Checkbox("Show Velocity Vector Arrow", &showVelocityArrow_);
    }
    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream vertical oscillator plots...");
            return;
        }

        int nPts = static_cast<int>(tHist_.size());

        // 1. Displacement y(t), Velocity v(t) & Exponential Decay Envelope vs Time t
        if (ImPlot::BeginPlot("Vertical Displacement y(t) & Decay Envelope", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Time t (s)", "y (m) / v (m/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

            ImPlotSpec ySpec;
            ySpec.LineColor = ImVec4(0.25f, 0.78f, 0.98f, 1.0f);
            ySpec.LineWeight = 2.0f;
            ImPlot::PlotLine("Displacement y(t) [m]", tHist_.data(), yHist_.data(), nPts, ySpec);

            ImPlotSpec vSpec;
            vSpec.LineColor = ImVec4(0.35f, 0.95f, 0.55f, 1.0f);
            vSpec.LineWeight = 1.6f;
            ImPlot::PlotLine("Velocity v(t) [m/s]", tHist_.data(), vHist_.data(), nPts, vSpec);

            // Show +- A_0 * exp(-b*t / 2m) envelope during free underdamped motion
            double bCrit = 2.0 * std::sqrt(kSpring_ * std::max(0.05, mass_));
            if (dampingB_ > 1e-4 && dampingB_ < bCrit && driveFm_ <= 1e-4) {
                ImPlotSpec envSpec;
                envSpec.LineColor = ImVec4(0.98f, 0.62f, 0.25f, 0.85f);
                envSpec.LineWeight = 1.5f;
                ImPlot::PlotLine("Envelope +/- A_0 e^{-bt/2m}", tHist_.data(), envPosHist_.data(), nPts, envSpec);
                ImPlot::PlotLine("##envNeg", tHist_.data(), envNegHist_.data(), nPts, envSpec);
            }

            ImPlot::EndPlot();
        }

        // 2. Mechanical Energy Exchange: Kinetic K(t), Potential U(t) & Total E(t)
        if (ImPlot::BeginPlot("Mechanical Energy K(t), U(t) & Total E(t)", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Time t (s)", "Energy (J)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

            ImPlotSpec keSpec;
            keSpec.LineColor = ImVec4(0.95f, 0.42f, 0.35f, 1.0f);
            keSpec.LineWeight = 1.8f;
            ImPlot::PlotLine("Kinetic K(t)", tHist_.data(), keHist_.data(), nPts, keSpec);

            ImPlotSpec peSpec;
            peSpec.LineColor = ImVec4(0.35f, 0.75f, 0.98f, 1.0f);
            peSpec.LineWeight = 1.8f;
            ImPlot::PlotLine("Potential U(t)", tHist_.data(), peHist_.data(), nPts, peSpec);

            ImPlotSpec etSpec;
            etSpec.LineColor = ImVec4(0.95f, 0.88f, 0.30f, 1.0f);
            etSpec.LineWeight = 2.0f;
            ImPlot::PlotLine("Total E(t)", tHist_.data(), etotHist_.data(), nPts, etSpec);

            ImPlot::EndPlot();
        }

        // 3. Phase-Space Portrait: Velocity v vs Displacement y
        if (ImPlot::BeginPlot("Phase Space: Velocity v vs Displacement y", ImVec2(-1, 160))) {
            ImPlot::SetupAxes("Displacement y (m)", "Velocity v (m/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

            // Phase trajectory loop (closed ellipse when b = 0, inward spiral when b > 0)
            ImPlotSpec phaseLine;
            phaseLine.LineColor = ImVec4(0.75f, 0.55f, 0.98f, 0.85f);
            phaseLine.LineWeight = 1.8f;
            ImPlot::PlotLine("(y, v) Trajectory", yHist_.data(), vHist_.data(), nPts, phaseLine);

            // Live current state marker dot
            ImPlotSpec phaseDot;
            phaseDot.Marker = ImPlotMarker_Circle;
            phaseDot.MarkerSize = 5.5f;
            phaseDot.MarkerFillColor = ImVec4(0.95f, 0.88f, 0.30f, 1.0f);
            phaseDot.MarkerLineColor = ImVec4(0.95f, 0.88f, 0.30f, 1.0f);
            ImPlot::PlotScatter("Current State", &yHist_.back(), &vHist_.back(), 1, phaseDot);

            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.6, 3.6);
    }

private:
    double getBobRadius() const {
        return 0.24 + 0.015 * std::min(mass_, 12.0);
    }

    double getEquilibriumWorldY() const {
        const double springTopY = 2.85;
        double staticStretch = (mass_ * gravity_) / std::max(1.0, kSpring_);
        // Clamp visual rest equilibrium so extreme mass/weak spring stays cleanly on screen
        staticStretch = std::min(staticStretch, 2.2);
        return springTopY - naturalLength_ - staticStretch;
    }

    void computeAcceleration(double y, double v, double t, double& a) const {
        // About loaded static equilibrium (y = 0), gravity cancels static spring tension (-k * deltaY_eq + m*g = 0),
        // leaving: m * d^2y/dt^2 = -k * y - b * dy/dt + F_m * cos(omega_d * t)
        double fDrive = driveFm_ * std::cos(driveW_ * t);
        a = (-kSpring_ * y - dampingB_ * v + fDrive) / std::max(0.05, mass_);
    }

    void stepRK4(double dt) {
        double t0 = simTime_;
        double a1, a2, a3, a4;

        computeAcceleration(y_, v_, t0, a1);
        double y2 = y_ + 0.5 * dt * v_;
        double v2 = v_ + 0.5 * dt * a1;

        computeAcceleration(y2, v2, t0 + 0.5 * dt, a2);
        double y3 = y_ + 0.5 * dt * v2;
        double v3 = v_ + 0.5 * dt * a2;

        computeAcceleration(y3, v3, t0 + 0.5 * dt, a3);
        double y4 = y_ + dt * v3;
        double v4 = v_ + dt * a3;

        computeAcceleration(y4, v4, t0 + dt, a4);

        y_ += (dt / 6.0) * (v_ + 2.0 * v2 + 2.0 * v3 + v4);
        v_ += (dt / 6.0) * (a1 + 2.0 * a2 + 2.0 * a3 + a4);
    }

    double mass_          = 2.0;
    double kSpring_       = 35.0;
    double dampingB_      = 0.0;
    double gravity_       = dfsim::Constants::g_EARTH;
    double naturalLength_ = 1.45;

    double driveFm_       = 0.0;
    double driveW_        = 4.18;

    double y0_            = -0.85; // Start pulled downward by 0.85 m below equilibrium
    double v0_            = 0.0;
    double y_             = -0.85;
    double v_             = 0.0;

    bool showVelocityArrow_ = true;

    std::vector<double> tHist_;
    std::vector<double> yHist_;
    std::vector<double> vHist_;
    std::vector<double> envPosHist_;
    std::vector<double> envNegHist_;
    std::vector<double> keHist_;
    std::vector<double> peHist_;
    std::vector<double> etotHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::VerticalSpringMassChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

