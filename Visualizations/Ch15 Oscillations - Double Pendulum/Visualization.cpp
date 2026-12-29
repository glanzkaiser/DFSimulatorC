#include <vector>
#include <deque>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class DoublePendulumChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chaotic Mechanics: Double Pendulum (RK4)";
    }

    std::string getChapterHeading() const override {
        return "Nonlinear Dynamics : Chaotic Double Pendulum & Phase Trajectory (RK4)";
    }

    void reset() override {
        tHist_.clear();
        th1Hist_.clear();
        th2Hist_.clear();
        w1Hist_.clear();
        w2Hist_.clear();
        trailPts_.clear();


        theta1_ = dfsim::degToRad(theta1InitDeg_);
        theta2_ = dfsim::degToRad(theta2InitDeg_);
        omega1_ = omega1Init_;
        omega2_ = omega2Init_;
    }

    void stepPhysics(double dt) override {
        // Sub-step RK4 8x per frame to preserve energy & chaotic trajectory accuracy
        const int subSteps = 8;
        const double subDt = dt / subSteps;
        for (int s = 0; s < subSteps; ++s) {
            stepRK4(subDt);
        }

        // Compute second bob position for chaotic trail
        dfsim::Vec3d pivot{0.0, 2.2, 0.0};
        dfsim::Vec3d bob1{
            pivot.x + L1_ * std::sin(theta1_),
            pivot.y - L1_ * std::cos(theta1_),
            0.0
        };
        dfsim::Vec3d bob2{
            bob1.x + L2_ * std::sin(theta2_),
            bob1.y - L2_ * std::cos(theta2_),
            0.0
        };

        if (trailPts_.empty() || (bob2 - trailPts_.back()).normSq() > 0.0004) {
            if (trailPts_.size() >= 600) {
                trailPts_.pop_front();
            }
            trailPts_.push_back(bob2);
        }

        // Record theta(t) and omega(t) at ~100 Hz
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.01) {
            if (tHist_.size() >= 1500) {
                tHist_.erase(tHist_.begin());
                th1Hist_.erase(th1Hist_.begin());
                th2Hist_.erase(th2Hist_.begin());
                w1Hist_.erase(w1Hist_.begin());
                w2Hist_.erase(w2Hist_.begin());
            }
            tHist_.push_back(simTime_);
            th1Hist_.push_back(wrapAnglePi(theta1_));
            th2Hist_.push_back(wrapAnglePi(theta2_));
            w1Hist_.push_back(omega1_);
            w2Hist_.push_back(omega2_);
        }

    }

    void onKeyPressed(int glfwKey) override {
        if (glfwKey == GLFW_KEY_D) omega2_ += 1.5;
        if (glfwKey == GLFW_KEY_A) omega2_ -= 1.5;
        if (glfwKey == GLFW_KEY_C) trailPts_.clear();
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        dfsim::Vec3d pivot{0.0, 2.2, 0.0};
        dfsim::Vec3d bob1{
            pivot.x + L1_ * std::sin(theta1_),
            pivot.y - L1_ * std::cos(theta1_),
            0.0
        };
        dfsim::Vec3d bob2{
            bob1.x + L2_ * std::sin(theta2_),
            bob1.y - L2_ * std::cos(theta2_),
            0.0
        };

        // 1. Vertical reference line (theta = 0)
        renderer.drawLine(pivot, {pivot.x, pivot.y - (L1_ + L2_ + 0.5), 0.0},
                          {0.55f, 0.55f, 0.60f, 0.55f});

        // 2. Chaotic path trail behind bob 2
        if (showTrail_ && trailPts_.size() >= 2) {
            std::vector<dfsim::Vec3d> pts(trailPts_.begin(), trailPts_.end());
            renderer.drawPolyline(pts, {0.85f, 0.85f, 0.88f, 0.55f}, false);
        }

        // 3. Ceiling support & white pivot point
        renderer.drawBox({0.0, pivot.y + 0.15, 0.0}, {1.6, 0.12, 0.4}, 0.0,
                         {0.25f, 0.55f, 0.25f, 0.4f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);
        renderer.drawCircleOrCylinder(pivot, 0.09, 0.0,
                                      {0.95f, 0.95f, 0.95f, 1.0f},
                                      {1.0f, 1.0f, 1.0f, 1.0f}, is3D);

        // 4. Rigid rods L1 and L2
        Color4 rodCol{0.82f, 0.84f, 0.88f, 1.0f};
        renderer.drawLine(pivot, bob1, rodCol);
        renderer.drawLine(bob1, bob2, rodCol);

        // 5. Mass 1 (Coral Red) & Mass 2 (Yellow)
        double r1 = 0.18 + 0.02 * std::min(m1_, 10.0);
        double r2 = 0.18 + 0.02 * std::min(m2_, 10.0);
        renderer.drawCircleOrCylinder(bob1, r1, theta1_,
                                      {0.90f, 0.32f, 0.30f, 0.95f},
                                      {1.0f, 0.65f, 0.65f, 1.0f}, is3D);
        renderer.drawCircleOrCylinder(bob2, r2, theta2_,
                                      {0.95f, 0.88f, 0.30f, 0.95f},
                                      {1.0f, 1.0f, 0.70f, 1.0f}, is3D);

        // 6. Instantaneous Velocity Vector Arrows v_1 and v_2
        if (showVelocityArrows_) {
            dfsim::Vec3d v1Vec{
                L1_ * omega1_ * std::cos(theta1_),
                L1_ * omega1_ * std::sin(theta1_),
                0.0
            };
            dfsim::Vec3d v2Vec{
                v1Vec.x + L2_ * omega2_ * std::cos(theta2_),
                v1Vec.y + L2_ * omega2_ * std::sin(theta2_),
                0.0
            };

            const double velScale = 0.18;
            double zOff = is3D ? 0.25 : 0.0;

            if (v1Vec.norm() > 0.05) {
                dfsim::Vec3d start1{bob1.x, bob1.y, bob1.z + zOff};
                renderer.drawArrow(start1, start1 + v1Vec * velScale,
                                   {0.35f, 0.95f, 1.0f, 1.0f}, 0.14);
            }
            if (v2Vec.norm() > 0.05) {
                dfsim::Vec3d start2{bob2.x, bob2.y, bob2.z + zOff};
                renderer.drawArrow(start2, start2 + v2Vec * velScale,
                                   {0.40f, 1.0f, 0.55f, 1.0f}, 0.14);
            }
        }
    }


    void renderTelemetryHUD() override {
        double v1 = std::abs(L1_ * omega1_);
        double vx2 = L1_ * omega1_ * std::cos(theta1_) + L2_ * omega2_ * std::cos(theta2_);
        double vy2 = L1_ * omega1_ * std::sin(theta1_) + L2_ * omega2_ * std::sin(theta2_);
        double v2 = std::hypot(vx2, vy2);

        ImGui::Text("Press A / D for impulse | C to clear trail | Space to Pause | Tab for 2D/3D");
        ImGui::Text("theta_1 = %.3f rad (%.1f deg) | omega_1 = %.3f rad/s | |v_1| = %.2f m/s",
                    wrapAnglePi(theta1_), dfsim::radToDeg(wrapAnglePi(theta1_)), omega1_, v1);
        ImGui::Text("theta_2 = %.3f rad (%.1f deg) | omega_2 = %.3f rad/s | |v_2| = %.2f m/s",
                    wrapAnglePi(theta2_), dfsim::radToDeg(wrapAnglePi(theta2_)), omega2_, v2);
        ImGui::Text("Gravity g = %.2f m/s^2 | Total Mechanical Energy E = %.3f J",
                    gravity_, computeTotalEnergy());
    }

    void renderControlsWindow(Camera&) override {
        float m1   = static_cast<float>(m1_);
        float m2   = static_cast<float>(m2_);
        float l1   = static_cast<float>(L1_);
        float l2   = static_cast<float>(L2_);
        float grav = static_cast<float>(gravity_);
        float dmp  = static_cast<float>(damping_);

        if (ImGui::SliderFloat("Mass m_1 (kg)", &m1, 0.2f, 10.0f, "%.2f kg")) m1_ = m1;
        if (ImGui::SliderFloat("Mass m_2 (kg)", &m2, 0.2f, 10.0f, "%.2f kg")) m2_ = m2;
        if (ImGui::SliderFloat("Length L_1 (m)", &l1, 0.5f, 3.0f, "%.2f m")) L1_ = l1;
        if (ImGui::SliderFloat("Length L_2 (m)", &l2, 0.5f, 3.0f, "%.2f m")) L2_ = l2;
        if (ImGui::SliderFloat("Gravity g (m/s^2)", &grav, 0.0f, 30.0f, "%.2f m/s^2")) gravity_ = grav;
        if (ImGui::SliderFloat("Damping", &dmp, 0.0f, 1.5f, "%.3f")) damping_ = dmp;

        ImGui::Separator();
        ImGui::Text("Live Angular Velocity (rad/s):");
        float w1Live = static_cast<float>(omega1_);
        float w2Live = static_cast<float>(omega2_);
        if (ImGui::SliderFloat("Mass 1 Speed omega_1", &w1Live, -15.0f, 15.0f, "%.2f rad/s")) {
            omega1_ = static_cast<double>(w1Live);
        }
        if (ImGui::SliderFloat("Mass 2 Speed omega_2", &w2Live, -15.0f, 15.0f, "%.2f rad/s")) {
            omega2_ = static_cast<double>(w2Live);
        }

        ImGui::Separator();
        ImGui::Text("Initial Conditions (on Reset T):");
        float th1 = static_cast<float>(theta1InitDeg_);
        float th2 = static_cast<float>(theta2InitDeg_);
        float w10 = static_cast<float>(omega1Init_);
        float w20 = static_cast<float>(omega2Init_);
        if (ImGui::SliderFloat("Initial theta_1 (deg)", &th1, -175.0f, 175.0f, "%.1f deg")) theta1InitDeg_ = th1;
        if (ImGui::SliderFloat("Initial theta_2 (deg)", &th2, -175.0f, 175.0f, "%.1f deg")) theta2InitDeg_ = th2;
        if (ImGui::SliderFloat("Initial omega_10 (rad/s)", &w10, -10.0f, 10.0f, "%.2f rad/s")) omega1Init_ = w10;
        if (ImGui::SliderFloat("Initial omega_20 (rad/s)", &w20, -10.0f, 10.0f, "%.2f rad/s")) omega2Init_ = w20;

        ImGui::Separator();
        ImGui::Checkbox("Show Velocity Arrows", &showVelocityArrows_);
        ImGui::Checkbox("Show Chaotic Path Trail", &showTrail_);
        ImGui::SameLine();
        if (ImGui::Button("Clear Trail (C)")) {
            trailPts_.clear();
        }

    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream theta(t) and phase-space plots...");
            return;
        }

        // 1. Time-Series Plot: theta_1(t) & theta_2(t) vs Time t
        if (ImPlot::BeginPlot("Angular Displacement theta_1(t) & theta_2(t) vs Time t", ImVec2(-1, 210))) {
            ImPlot::SetupAxes("Time t (s)", "Angle theta (rad)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, -dfsim::Constants::PI, dfsim::Constants::PI, ImGuiCond_Always);

            double tZero[2] = {tHist_.front(), tHist_.back()};
            double yZero[2] = {0.0, 0.0};
            ImPlotSpec zeroSpec;
            zeroSpec.LineColor = ImVec4(0.6f, 0.6f, 0.6f, 0.4f);
            zeroSpec.LineWeight = 1.0f;
            ImPlot::PlotLine("##zero", tZero, yZero, 2, zeroSpec);

            ImPlotSpec th1Spec;
            th1Spec.LineColor = ImVec4(0.90f, 0.35f, 0.32f, 1.0f);
            th1Spec.LineWeight = 2.0f;
            ImPlot::PlotLine("theta_1(t) [rad]", tHist_.data(), th1Hist_.data(),
                             static_cast<int>(tHist_.size()), th1Spec);

            ImPlotSpec th2Spec;
            th2Spec.LineColor = ImVec4(0.95f, 0.88f, 0.32f, 1.0f);
            th2Spec.LineWeight = 2.0f;
            ImPlot::PlotLine("theta_2(t) [rad]", tHist_.data(), th2Hist_.data(),
                             static_cast<int>(tHist_.size()), th2Spec);

            ImPlot::EndPlot();
        }

        // 2. Phase-Space Portrait: omega_1 vs theta_1 and omega_2 vs theta_2
        if (ImPlot::BeginPlot("Phase Space: Angular Velocity omega vs Angle theta", ImVec2(-1, 220))) {
            ImPlot::SetupAxes("Angle theta (rad)", "Angular Velocity omega (rad/s)",
                              ImPlotAxisFlags_None, ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxisLimits(ImAxis_X1, -dfsim::Constants::PI, dfsim::Constants::PI, ImGuiCond_Always);

            int nPts = static_cast<int>(th1Hist_.size());

            // Mass 1 Phase Trajectory (Coral Red) + Current State Dot
            ImPlotSpec phase1Line;
            phase1Line.LineColor = ImVec4(0.90f, 0.35f, 0.32f, 0.75f);
            phase1Line.LineWeight = 1.5f;
            ImPlot::PlotLine("(theta_1, omega_1)", th1Hist_.data(), w1Hist_.data(), nPts, phase1Line);

            ImPlotSpec phase1Dot;
            phase1Dot.Marker = ImPlotMarker_Circle;
            phase1Dot.MarkerSize = 5.0f;
            phase1Dot.MarkerFillColor = ImVec4(0.90f, 0.35f, 0.32f, 1.0f);
            phase1Dot.MarkerLineColor = ImVec4(0.90f, 0.35f, 0.32f, 1.0f);
            ImPlot::PlotScatter("##cur1", &th1Hist_.back(), &w1Hist_.back(), 1, phase1Dot);

            // Mass 2 Phase Trajectory (Yellow) + Current State Dot
            ImPlotSpec phase2Line;
            phase2Line.LineColor = ImVec4(0.95f, 0.88f, 0.32f, 0.75f);
            phase2Line.LineWeight = 1.5f;
            ImPlot::PlotLine("(theta_2, omega_2)", th2Hist_.data(), w2Hist_.data(), nPts, phase2Line);

            ImPlotSpec phase2Dot;
            phase2Dot.Marker = ImPlotMarker_Circle;
            phase2Dot.MarkerSize = 5.0f;
            phase2Dot.MarkerFillColor = ImVec4(0.95f, 0.88f, 0.32f, 1.0f);
            phase2Dot.MarkerLineColor = ImVec4(0.95f, 0.88f, 0.32f, 1.0f);
            ImPlot::PlotScatter("##cur2", &th2Hist_.back(), &w2Hist_.back(), 1, phase2Dot);

            ImPlot::EndPlot();
        }
    }


protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.3, 3.8);
    }

private:
    static double wrapAnglePi(double a) {
        return std::remainder(a, 2.0 * dfsim::Constants::PI);
    }

    void computeDerivatives(double th1, double th2, double w1, double w2,
                            double& dth1, double& dth2, double& dw1, double& dw2) const {
        const double g = gravity_;
        const double delta = th1 - th2;
        const double sinD = std::sin(delta);
        const double cosD = std::cos(delta);
        const double denomBase = 2.0 * m1_ + m2_ - m2_ * std::cos(2.0 * delta);

        dth1 = w1;
        dth2 = w2;

        double num1 = -g * (2.0 * m1_ + m2_) * std::sin(th1)
                      - m2_ * g * std::sin(th1 - 2.0 * th2)
                      - 2.0 * sinD * m2_ * (w2 * w2 * L2_ + w1 * w1 * L1_ * cosD);
        dw1 = num1 / (L1_ * denomBase) - damping_ * w1;

        double num2 = 2.0 * sinD * (w1 * w1 * L1_ * (m1_ + m2_)
                      + g * (m1_ + m2_) * std::cos(th1)
                      + w2 * w2 * L2_ * m2_ * cosD);
        dw2 = num2 / (L2_ * denomBase) - damping_ * w2;
    }

    void stepRK4(double dt) {
        double k1_t1, k1_t2, k1_w1, k1_w2;
        double k2_t1, k2_t2, k2_w1, k2_w2;
        double k3_t1, k3_t2, k3_w1, k3_w2;
        double k4_t1, k4_t2, k4_w1, k4_w2;

        computeDerivatives(theta1_, theta2_, omega1_, omega2_, k1_t1, k1_t2, k1_w1, k1_w2);
        computeDerivatives(theta1_ + 0.5 * dt * k1_t1, theta2_ + 0.5 * dt * k1_t2,
                           omega1_ + 0.5 * dt * k1_w1, omega2_ + 0.5 * dt * k1_w2,
                           k2_t1, k2_t2, k2_w1, k2_w2);
        computeDerivatives(theta1_ + 0.5 * dt * k2_t1, theta2_ + 0.5 * dt * k2_t2,
                           omega1_ + 0.5 * dt * k2_w1, omega2_ + 0.5 * dt * k2_w2,
                           k3_t1, k3_t2, k3_w1, k3_w2);
        computeDerivatives(theta1_ + dt * k3_t1, theta2_ + dt * k3_t2,
                           omega1_ + dt * k3_w1, omega2_ + dt * k3_w2,
                           k4_t1, k4_t2, k4_w1, k4_w2);

        theta1_ += (dt / 6.0) * (k1_t1 + 2.0 * k2_t1 + 2.0 * k3_t1 + k4_t1);
        theta2_ += (dt / 6.0) * (k1_t2 + 2.0 * k2_t2 + 2.0 * k3_t2 + k4_t2);
        omega1_ += (dt / 6.0) * (k1_w1 + 2.0 * k2_w1 + 2.0 * k3_w1 + k4_w1);
        omega2_ += (dt / 6.0) * (k1_w2 + 2.0 * k2_w2 + 2.0 * k3_w2 + k4_w2);
    }

    double computeTotalEnergy() const {
        const double g = gravity_;
        double y1 = -L1_ * std::cos(theta1_);
        double y2 = y1 - L2_ * std::cos(theta2_);
        double v1Sq = (L1_ * omega1_) * (L1_ * omega1_);
        double v2Sq = v1Sq + (L2_ * omega2_) * (L2_ * omega2_)
                      + 2.0 * L1_ * L2_ * omega1_ * omega2_ * std::cos(theta1_ - theta2_);
        double ke = 0.5 * m1_ * v1Sq + 0.5 * m2_ * v2Sq;
        double pe = m1_ * g * (y1 + L1_) + m2_ * g * (y2 + L1_ + L2_);
        return ke + pe;
    }

    double m1_      = 1.5;
    double m2_      = 1.5;
    double L1_      = 1.5;
    double L2_      = 1.5;
    double gravity_ = dfsim::Constants::g_EARTH;
    double damping_ = 0.0;

    double theta1InitDeg_ = 115.0;
    double theta2InitDeg_ = -25.0;
    double omega1Init_    = 0.0;
    double omega2Init_    = 0.0;

    double theta1_ = 0.0;
    double theta2_ = 0.0;
    double omega1_ = 0.0;
    double omega2_ = 0.0;

    bool showVelocityArrows_ = true;
    bool showTrail_ = true;
    std::deque<dfsim::Vec3d> trailPts_;

    std::vector<double> tHist_;
    std::vector<double> th1Hist_;
    std::vector<double> th2Hist_;
    std::vector<double> w1Hist_;
    std::vector<double> w2Hist_;

};

} // namespace dfsim_ui

int main() {
    dfsim_ui::DoublePendulumChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

