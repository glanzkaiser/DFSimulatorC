#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/MechanicsGravity.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

enum class OscillationMode {
    BlockSpring = 0,
    Pendulum    = 1
};

class OscillationsChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter XI: Simple, Damped & Driven Oscillations + Pendulum";
    }

    std::string getChapterHeading() const override {
        if (mode_ == OscillationMode::BlockSpring) {
            return "Oscillations : Damped & Driven Block-Spring System (RK4)";
        }
        return "Oscillations : Nonlinear Physical & Simple Pendulum (RK4)";
    }

    void reset() override {
        tHist_.clear();
        xHist_.clear();
        vHist_.clear();
        keHist_.clear();
        peHist_.clear();
        etotHist_.clear();

        osc_.reset(x0_, v0_);
        pend_.reset(dfsim::degToRad(theta0Deg_), 0.0);
        rebuildResonanceCurve();
    }

    void stepPhysics(double dt) override {
        if (mode_ == OscillationMode::BlockSpring) {
            // Wall right edge is at x = -4.0, block half-width is 0.45 -> min valid center x = -3.55
            constexpr double kWallX = -4.0;
            constexpr double kBlockHalfW = 0.45;
            constexpr double kMinCenterX = kWallX + kBlockHalfW; // -3.55 m
            constexpr double kRestitution = 0.85; // 1.0 = perfectly elastic bounce, < 1.0 = slight energy loss

            // Sub-step so high-speed motion never tunnels through the wall in a single frame
            const int subSteps = 8;
            const double subDt = dt / subSteps;

            for (int s = 0; s < subSteps; ++s) {
                osc_.step(subDt);

                if (osc_.x < kMinCenterX) {
                    osc_.x = kMinCenterX;
                    if (osc_.v < 0.0) {
                        osc_.v = -kRestitution * osc_.v;
                    }
                }
            }
        } else {
            pend_.step(dt);
        }


        // Record history at ~120 Hz for crisp ImPlot waveforms
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.008) {
            if (tHist_.size() >= 1800) {
                tHist_.erase(tHist_.begin());
                xHist_.erase(xHist_.begin());
                vHist_.erase(vHist_.begin());
                keHist_.erase(keHist_.begin());
                peHist_.erase(peHist_.begin());
                etotHist_.erase(etotHist_.begin());
            }

            tHist_.push_back(simTime_);
            if (mode_ == OscillationMode::BlockSpring) {
                xHist_.push_back(osc_.x);
                vHist_.push_back(osc_.v);
                keHist_.push_back(osc_.getKineticEnergy());
                peHist_.push_back(osc_.getPotentialEnergy());
                etotHist_.push_back(osc_.getTotalMechanicalEnergy());
            } else {
                xHist_.push_back(dfsim::radToDeg(pend_.theta));
                vHist_.push_back(pend_.omega);
                double ke = 0.5 * pend_.momentOfInertia * pend_.omega * pend_.omega;
                double pe = pend_.mass * pend_.gravity * pend_.length * (1.0 - std::cos(pend_.theta));
                keHist_.push_back(ke);
                peHist_.push_back(pe);
                etotHist_.push_back(ke + pe);
            }
        }
    }

    void onKeyPressed(int glfwKey) override {
        // Quick impulse kick (Press A for -x / CCW impulse, D for +x / CW impulse)
        if (mode_ == OscillationMode::BlockSpring) {
            if (glfwKey == GLFW_KEY_D) osc_.v += 2.0 / osc_.config.mass;
            if (glfwKey == GLFW_KEY_A) osc_.v -= 2.0 / osc_.config.mass;
        } else {
            if (glfwKey == GLFW_KEY_D) pend_.omega += 1.0;
            if (glfwKey == GLFW_KEY_A) pend_.omega -= 1.0;
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 16);

        if (mode_ == OscillationMode::BlockSpring) {
            // Equilibrium origin at x = 0, fixed wall at x = -4.0
            double wallX = -4.0;
            double blockHalfW = 0.45;
            double blockHalfH = 0.45;
            double blockCenterX = osc_.x;

            // Floor & Fixed Left Wall (Static green)
            renderer.drawBox({0.0, -blockHalfH - 0.15, 0.0}, {5.5, 0.15, 0.5}, 0.0,
                             {0.25f, 0.55f, 0.25f, 0.4f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);
            renderer.drawBox({wallX - 0.15, 0.4, 0.0}, {0.15, 1.0, 0.5}, 0.0,
                             {0.25f, 0.55f, 0.25f, 0.4f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);

            // Equilibrium dashed marker line at x = 0
            renderer.drawLine({0.0, -blockHalfH, 0.0}, {0.0, 1.3, 0.0}, {0.85f, 0.85f, 0.35f, 0.7f});

            // Coiled Spring (upper attach) & Damper line (lower attach)
            dfsim::Vec3d springStart{wallX, 0.22, 0.0};
            dfsim::Vec3d springEnd{blockCenterX - blockHalfW, 0.22, 0.0};
            renderer.drawSpring(springStart, springEnd, 14, 0.28, {0.35f, 0.85f, 0.90f, 1.0f});

            if (osc_.config.dampingB > 0.0) {
                dfsim::Vec3d dampStart{wallX, -0.22, 0.0};
                dfsim::Vec3d dampEnd{blockCenterX - blockHalfW, -0.22, 0.0};
                renderer.drawLine(dampStart, dampEnd, {0.95f, 0.55f, 0.30f, 1.0f});
            }

            // Oscillating Mass Block (Dynamic salmon/rose)
            renderer.drawBox({blockCenterX, 0.0, 0.0}, {blockHalfW, blockHalfH, 0.45}, 0.0,
                             {0.65f, 0.45f, 0.45f, 0.55f}, {0.90f, 0.65f, 0.65f, 1.0f}, is3D);

            // External Driving Force Vector Arrow F(t) = F_m * cos(omega_d * t)
            if (osc_.config.driveFm > 0.0) {
                double fInstant = osc_.config.driveFm * std::cos(osc_.config.driveW * simTime_);
                double arrowLen = (fInstant / std::max(1.0, osc_.config.driveFm)) * 1.5;
                dfsim::Vec3d fStart{blockCenterX, blockHalfH + 0.35, 0.0};
                dfsim::Vec3d fEnd{blockCenterX + arrowLen, blockHalfH + 0.35, 0.0};
                renderer.drawArrow(fStart, fEnd, {1.0f, 0.75f, 0.20f, 1.0f}, 0.18);
            }
        } else {
            // Pendulum pivot at (0, 2.5, 0)
            dfsim::Vec3d pivot{0.0, 2.5, 0.0};
            double L = pend_.length;
            dfsim::Vec3d bobPos{
                pivot.x + L * std::sin(pend_.theta),
                pivot.y - L * std::cos(pend_.theta),
                0.0
            };

            // Ceiling support & Vertical Equilibrium Line
            renderer.drawBox({0.0, 2.65, 0.0}, {2.0, 0.15, 0.4}, 0.0,
                             {0.25f, 0.55f, 0.25f, 0.4f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);
            renderer.drawLine(pivot, {0.0, pivot.y - L - 0.5, 0.0}, {0.85f, 0.85f, 0.35f, 0.6f});

            // Rigid Rod & Bob
            renderer.drawLine(pivot, bobPos, {0.35f, 0.85f, 0.90f, 1.0f});
            renderer.drawCircleOrCylinder(pivot, 0.10, 0.0,
                                          {0.45f, 0.85f, 0.45f, 0.6f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);
            renderer.drawCircleOrCylinder(bobPos, 0.35, pend_.theta,
                                          {0.65f, 0.45f, 0.45f, 0.6f}, {0.90f, 0.65f, 0.65f, 1.0f}, is3D);
        }
    }

    void renderTelemetryHUD() override {
        ImGui::Text("Press A / D for velocity impulse | Space to Pause | Tab to toggle 2D/3D");
        if (mode_ == OscillationMode::BlockSpring) {
            double w0 = osc_.getNaturalAngularFreq();
            double wdamped = osc_.getDampedAngularFreq();
            double bCrit = 2.0 * std::sqrt(osc_.config.kSpring * osc_.config.mass);
            ImGui::Text("Displacement x = %.4f m | Velocity v = %.4f m/s", osc_.x, osc_.v);
            ImGui::Text("Natural omega_0 = %.3f rad/s (f_0 = %.3f Hz, T_0 = %.3f s)",
                        w0, w0 / (2.0 * dfsim::Constants::PI), (2.0 * dfsim::Constants::PI) / w0);
            ImGui::Text("Damped omega' = %.3f rad/s | Critical b_crit = %.3f kg/s", wdamped, bCrit);
            ImGui::Text("Steady-State Amplitude x_m(omega_d) = %.4f m | Peak Resonance x_res = %.4f m",
                        osc_.getSteadyStateAmplitude(), osc_.getResonanceAmplitude());
            ImGui::Text("Energies: K = %.3f J | U = %.3f J | E_total = %.3f J",
                        osc_.getKineticEnergy(), osc_.getPotentialEnergy(), osc_.getTotalMechanicalEnergy());
        } else {
            double tSmall = pend_.getSmallAnglePeriod();
            ImGui::Text("Angle theta = %.2f deg (%.4f rad) | Angular Vel omega = %.4f rad/s",
                        dfsim::radToDeg(pend_.theta), pend_.theta, pend_.omega);
            ImGui::Text("Small-Angle Period T_0 = %.4f s (f_0 = %.4f Hz)", tSmall, 1.0 / tSmall);
            ImGui::Text("Length L = %.2f m | Rotational Inertia I = %.4f kg*m^2",
                        pend_.length, pend_.momentOfInertia);
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int currentMode = static_cast<int>(mode_);
        if (ImGui::Combo("Oscillator Type", &currentMode, "Block-Spring (SHM/Damped/Driven)\0Pendulum (Simple & Physical)\0")) {
            mode_ = static_cast<OscillationMode>(currentMode);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        if (mode_ == OscillationMode::BlockSpring) {
            bool changed = false;
            float m  = static_cast<float>(osc_.config.mass);
            float k  = static_cast<float>(osc_.config.kSpring);
            float b  = static_cast<float>(osc_.config.dampingB);
            float fm = static_cast<float>(osc_.config.driveFm);
            float wd = static_cast<float>(osc_.config.driveW);
            float xInit = static_cast<float>(x0_);

            if (ImGui::SliderFloat("Mass m (kg)", &m, 0.1f, 20.0f, "%.2f kg")) {
                osc_.config.mass = static_cast<double>(m);
                changed = true;
            }
            if (ImGui::SliderFloat("Spring Constant k (N/m)", &k, 1.0f, 300.0f, "%.1f N/m")) {
                osc_.config.kSpring = static_cast<double>(k);
                changed = true;
            }
            if (ImGui::SliderFloat("Damping Constant b (kg/s)", &b, 0.0f, 25.0f, "%.2f kg/s")) {
                osc_.config.dampingB = static_cast<double>(b);
                changed = true;
            }
            if (ImGui::SliderFloat("Driving Force F_m (N)", &fm, 0.0f, 100.0f, "%.1f N")) {
                osc_.config.driveFm = static_cast<double>(fm);
                changed = true;
            }
            if (ImGui::SliderFloat("Driving Freq omega_d (rad/s)", &wd, 0.1f, 25.0f, "%.2f rad/s")) {
                osc_.config.driveW = static_cast<double>(wd);
            }
            if (ImGui::Button("Snap omega_d to Resonance (omega_0)")) {
                osc_.config.driveW = osc_.getNaturalAngularFreq();
            }
            if (ImGui::SliderFloat("Initial x_0 (m)", &xInit, -3.0f, 3.0f, "%.2f m")) {
                x0_ = static_cast<double>(xInit);
            }

            float eWall = static_cast<float>(wallRestitution_);
            if (ImGui::SliderFloat("Wall Restitution e", &eWall, 0.0f, 1.0f, "%.2f")) {
                wallRestitution_ = static_cast<double>(eWall);
            }

            if (changed) {
                rebuildResonanceCurve();
            }

        } else {
            float m   = static_cast<float>(pend_.mass);
            float len = static_cast<float>(pend_.length);
            float dmp = static_cast<float>(pend_.damping);
            float th0 = static_cast<float>(theta0Deg_);

            if (ImGui::SliderFloat("Bob Mass m (kg)", &m, 0.1f, 20.0f, "%.2f kg")) {
                pend_.mass = static_cast<double>(m);
                pend_.momentOfInertia = isUniformRod_
                    ? (1.0 / 3.0) * pend_.mass * (2.0 * pend_.length) * (2.0 * pend_.length)
                    : pend_.mass * pend_.length * pend_.length;
            }
            if (ImGui::SliderFloat("COM Distance L (m)", &len, 0.3f, 4.0f, "%.2f m")) {
                pend_.length = static_cast<double>(len);
                pend_.momentOfInertia = isUniformRod_
                    ? (1.0 / 3.0) * pend_.mass * (2.0 * pend_.length) * (2.0 * pend_.length)
                    : pend_.mass * pend_.length * pend_.length;
            }
            if (ImGui::Checkbox("Uniform Physical Rod (I = 1/3 M L_rod^2)", &isUniformRod_)) {
                pend_.momentOfInertia = isUniformRod_
                    ? (1.0 / 3.0) * pend_.mass * (2.0 * pend_.length) * (2.0 * pend_.length)
                    : pend_.mass * pend_.length * pend_.length;
            }
            if (ImGui::SliderFloat("Angular Damping", &dmp, 0.0f, 5.0f, "%.2f")) {
                pend_.damping = static_cast<double>(dmp);
            }
            if (ImGui::SliderFloat("Initial Angle theta_0 (deg)", &th0, -170.0f, 170.0f, "%.1f deg")) {
                theta0Deg_ = static_cast<double>(th0);
            }
        }
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream live oscillator waveforms...");
            return;
        }

        // 1. Displacement & Velocity Waveform
        const char* dispTitle = (mode_ == OscillationMode::BlockSpring)
            ? "Displacement x(t) & Velocity v(t)"
            : "Angular Displacement theta(t) [deg] & omega(t) [rad/s]";
        if (ImPlot::BeginPlot(dispTitle, ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Time t (s)", "Amplitude", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine((mode_ == OscillationMode::BlockSpring) ? "x(t) (m)" : "theta(t) (deg)",
                             tHist_.data(), xHist_.data(), static_cast<int>(tHist_.size()));
            ImPlot::PlotLine((mode_ == OscillationMode::BlockSpring) ? "v(t) (m/s)" : "omega(t) (rad/s)",
                             tHist_.data(), vHist_.data(), static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        // 2. Energy Transformation & Exponential Damping Decay E(t)
        if (ImPlot::BeginPlot("Mechanical Energy K(t), U(t) & E_total(t)", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Time t (s)", "Energy (J)", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Kinetic K(t)", tHist_.data(), keHist_.data(), static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Potential U(t)", tHist_.data(), peHist_.data(), static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Total E(t)", tHist_.data(), etotHist_.data(), static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        // 3. Steady-State Resonance Curve x_m(omega_d) for Block-Spring Mode
        if (mode_ == OscillationMode::BlockSpring && !resOmegaGrid_.empty()) {
            if (ImPlot::BeginPlot("Resonance Curve x_m(omega_d) vs Driving Frequency", ImVec2(-1, 145))) {
                ImPlot::SetupAxes("Driving Frequency omega_d (rad/s)", "Steady-State Amplitude x_m (m)",
                                 ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("x_m(omega_d)", resOmegaGrid_.data(), resAmpGrid_.data(),
                                 static_cast<int>(resOmegaGrid_.size()));

                double curWd = osc_.config.driveW;
                double curXm = osc_.getSteadyStateAmplitude();
                ImPlot::PlotScatter("Current (omega_d, x_m)", &curWd, &curXm, 1);
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        if (mode_ == OscillationMode::BlockSpring) {
            camera.reset2D(-1.0, 0.3, 4.2);
        } else {
            camera.reset2D(0.0, 0.8, 3.5);
        }
    }

private:
    void rebuildResonanceCurve() {
        resOmegaGrid_.clear();
        resAmpGrid_.clear();
        double w0 = osc_.getNaturalAngularFreq();
        double wMax = std::max(25.0, 2.5 * w0);
        constexpr int kSamples = 200;
        resOmegaGrid_.reserve(kSamples);
        resAmpGrid_.reserve(kSamples);

        dfsim::OscillatorConfig tmpCfg = osc_.config;
        for (int i = 0; i < kSamples; ++i) {
            double wd = (wMax * i) / (kSamples - 1);
            double term1 = tmpCfg.mass * (wd * wd - w0 * w0);
            double term2 = tmpCfg.dampingB * wd;
            double denom = std::sqrt(term1 * term1 + term2 * term2);
            double xm = (denom > 1e-9 && tmpCfg.driveFm > 0.0) ? (tmpCfg.driveFm / denom) : 0.0;
            resOmegaGrid_.push_back(wd);
            resAmpGrid_.push_back(std::min(xm, 25.0)); // Cap display height if b -> 0
        }
    }

    OscillationMode mode_ = OscillationMode::BlockSpring;
    dfsim::OscillatorSimulator osc_;
    dfsim::PendulumSimulator pend_;

    double x0_ = 1.5;
    double v0_ = 0.0;
    double wallRestitution_ = 0.85;
    double theta0Deg_ = 35.0;
    bool isUniformRod_ = false;

    std::vector<double> tHist_;
    std::vector<double> xHist_;
    std::vector<double> vHist_;
    std::vector<double> keHist_;
    std::vector<double> peHist_;
    std::vector<double> etotHist_;

    std::vector<double> resOmegaGrid_;
    std::vector<double> resAmpGrid_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::OscillationsChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

