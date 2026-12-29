#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/Integrators.h>
#include <dfsimulatorc++/GasMedium.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

enum class GasChapterMode {
    AerodynamicTerminalFall = 0,
    AdiabaticPistonCycle    = 1
};

class GasAerodynamicsChapter : public ChapterBase {
public:
    GasAerodynamicsChapter() {
        aero_.setGas(dfsim::getGasPreset(gasType_));
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapters VI & XIX: Gas Drag, Terminal Speed & Adiabatic Compression";
    }

    std::string getChapterHeading() const override {
        if (mode_ == GasChapterMode::AerodynamicTerminalFall) {
            return "Drag Force & Terminal Speed : Aerodynamics in Air/Wind, CO2, Helium, N2 & Steam";
        }
        return "Kinetic Theory of Gases : Adiabatic Piston Compression (p V^gamma = const)";
    }

    void reset() override {
        tHist_.clear();
        speedHist_.clear();
        vTermHist_.clear();
        dragForceHist_.clear();
        trail_.clear();

        // Start object near top of 80 m vertical drop chamber
        objPos_ = {0.0, 40.0, 0.0};
        objVel_ = {initLaunchVx_, 0.0, 0.0};
        pistonPhase_ = 0.0;
    }

    void stepPhysics(double dt) override {
        aero_.setWindVelocity({windSpeedX_, 0.0, 0.0});
        const auto& gas = aero_.getGas();

        if (mode_ == GasChapterMode::AerodynamicTerminalFall) {
            double area = dfsim::Constants::PI * sphereRadius_ * sphereRadius_;
            double volume = (4.0 / 3.0) * dfsim::Constants::PI * std::pow(sphereRadius_, 3);
            double rhoGas = gas.getDensity();

            // 6-state RK4 integration: [x, y, z, vx, vy, vz]
            dfsim::StateVec state = {objPos_.x, objPos_.y, objPos_.z, objVel_.x, objVel_.y, objVel_.z};
            auto deriv = [&](double, const dfsim::StateVec& s) -> dfsim::StateVec {
                dfsim::Vec3d vObj{s[3], s[4], s[5]};

                dfsim::Vec3d fGravity{0.0, -sphereMass_ * dfsim::Constants::g_EARTH, 0.0};
                dfsim::Vec3d fBuoyant{0.0, rhoGas * volume * dfsim::Constants::g_EARTH, 0.0};
                dfsim::Vec3d fDrag = aero_.computeDragForce(vObj, dragCoeff_, area);

                dfsim::Vec3d acc = (fGravity + fBuoyant + fDrag) / sphereMass_;
                return {s[3], s[4], s[5], acc.x, acc.y, acc.z};
            };

            dfsim::StateVec next = dfsim::Integrators::stepRK4(simTime_, dt, state, deriv);
            objPos_ = {next[0], next[1], next[2]};
            objVel_ = {next[3], next[4], next[5]};

            // Wrap seamlessly if sphere reaches floor (y <= -40 m)
            if (objPos_.y <= -40.0) {
                objPos_.y = 40.0;
                trail_.clear();
            }
            if (objPos_.x > 40.0) objPos_.x -= 80.0;
            if (objPos_.x < -40.0) objPos_.x += 80.0;

            if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.02) {
                if (tHist_.size() >= 1500) {
                    tHist_.erase(tHist_.begin());
                    speedHist_.erase(speedHist_.begin());
                    vTermHist_.erase(vTermHist_.begin());
                    dragForceHist_.erase(dragForceHist_.begin());
                }
                if (trail_.size() >= 250) trail_.erase(trail_.begin());
                trail_.push_back(objPos_ * 0.1);

                dfsim::Vec3d fDrag = aero_.computeDragForce(objVel_, dragCoeff_, area);

                tHist_.push_back(simTime_);
                speedHist_.push_back(std::abs(objVel_.y));
                vTermHist_.push_back(computeAnalyticalTerminalSpeed(gas));
                dragForceHist_.push_back(fDrag.norm());
            }
        } else {
            pistonPhase_ += dt * 1.4;
        }
    }

    void onKeyPressed(int glfwKey) override {
        if (mode_ == GasChapterMode::AerodynamicTerminalFall) {
            if (glfwKey == GLFW_KEY_D) windSpeedX_ += 5.0;
            if (glfwKey == GLFW_KEY_A) windSpeedX_ -= 5.0;
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        const auto& gas = aero_.getGas();
        Color4 gasTint = getGasColor(gas.type);

        if (mode_ == GasChapterMode::AerodynamicTerminalFall) {
            // Render gas chamber boundary [-4, +4] x [-4, +4] (scaled 1:10 from [-40 m, +40 m])
            std::vector<dfsim::Vec3d> frontBox = {
                {-4.0, -4.0,  2.0}, { 4.0, -4.0,  2.0},
                { 4.0,  4.0,  2.0}, {-4.0,  4.0,  2.0}
            };
            renderer.drawPolyline(frontBox, gasTint, true);
            if (is3D) {
                std::vector<dfsim::Vec3d> backBox = {
                    {-4.0, -4.0, -2.0}, { 4.0, -4.0, -2.0},
                    { 4.0,  4.0, -2.0}, {-4.0,  4.0, -2.0}
                };
                renderer.drawPolyline(backBox, gasTint, true);
                for (size_t i = 0; i < 4; ++i) {
                    renderer.drawLine(frontBox[i], backBox[i], gasTint);
                }
            }

            // Animated horizontal crosswind streamlines
            if (std::abs(windSpeedX_) > 0.2) {
                for (int row = -3; row <= 3; ++row) {
                    double y = row * 1.1;
                    double shift = std::fmod(simTime_ * windSpeedX_ * 0.15, 2.0);
                    for (double xBase = -4.0 + shift; xBase < 3.4; xBase += 2.0) {
                        if (xBase > -3.8 && xBase < 3.5) {
                            double len = (windSpeedX_ > 0.0) ? 0.55 : -0.55;
                            renderer.drawArrow({xBase, y, 0.0}, {xBase + len, y, 0.0},
                                               {gasTint.r, gasTint.g, gasTint.b, 0.55f}, 0.10);
                        }
                    }
                }
            }

            // Trajectory trail
            if (trail_.size() >= 2) {
                renderer.drawPolyline(trail_, {0.95f, 0.85f, 0.35f, 0.8f}, false);
            }

            // Falling sphere
            dfsim::Vec3d rPos = objPos_ * 0.1;
            double rVis = std::clamp(sphereRadius_ * 2.5, 0.18, 0.65);
            if (is3D) {
                renderer.drawSphere3D(rPos, rVis, {0.92f, 0.55f, 0.45f, 1.0f});
            } else {
                renderer.drawCircleOrCylinder(rPos, rVis, 0.0,
                                              {0.75f, 0.45f, 0.40f, 0.75f},
                                              {0.95f, 0.65f, 0.55f, 1.0f}, false);
            }

            // Force Vector Arrows: Gravity (Red down) & Aerodynamic Drag (Cyan opposite v_rel)
            double weight = sphereMass_ * dfsim::Constants::g_EARTH;
            double forceScale = 1.2 / std::max(1.0, weight);
            renderer.drawArrow(rPos, rPos + dfsim::Vec3d(0.0, -weight * forceScale, 0.0),
                               {0.95f, 0.30f, 0.30f, 1.0f}, 0.15);

            double area = dfsim::Constants::PI * sphereRadius_ * sphereRadius_;
            dfsim::Vec3d fDrag = aero_.computeDragForce(objVel_, dragCoeff_, area);
            if (fDrag.norm() > 1e-4) {
                dfsim::Vec3d dVec = fDrag * forceScale;
                if (dVec.norm() > 2.5) dVec = dVec.normalized() * 2.5;
                renderer.drawArrow(rPos, rPos + dVec, {0.35f, 0.90f, 0.98f, 1.0f}, 0.15);
            }

        } else {
            // Adiabatic Insulated Piston Cylinder: Volume oscillates between V_min and V_max
            double compFactor = 1.0 + (compressionRatio_ - 1.0) * 0.5 * (1.0 - std::cos(pistonPhase_));
            double vNorm = 1.0 / compFactor;
            double cylBottom = -2.5;
            double cylMaxH   = 5.0;
            double pistonY   = cylBottom + cylMaxH * vNorm;

            // Temperature ratio T / T_0 = (V_0 / V)^(gamma - 1)
            double tRatio = std::pow(compFactor, gas.gamma - 1.0);
            float heatRed = static_cast<float>(dfsim::clampDouble((tRatio - 1.0) / 1.5, 0.0, 1.0));

            renderer.drawBox({0.0, 0.5 * (cylBottom + pistonY), 0.0},
                             {1.5, 0.5 * (pistonY - cylBottom), 1.5}, 0.0,
                             {0.25f + 0.70f * heatRed, 0.45f * (1.0f - 0.5f * heatRed), 0.85f * (1.0f - heatRed), 0.55f},
                             gasTint, is3D);

            // Insulated Cylinder Walls & Moving Piston Head
            renderer.drawBox({-1.65, 0.0, 0.0}, {0.15, 2.7, 1.65}, 0.0,
                             {0.3f, 0.6f, 0.35f, 0.5f}, {0.5f, 0.9f, 0.55f, 1.0f}, is3D);
            renderer.drawBox({ 1.65, 0.0, 0.0}, {0.15, 2.7, 1.65}, 0.0,
                             {0.3f, 0.6f, 0.35f, 0.5f}, {0.5f, 0.9f, 0.55f, 1.0f}, is3D);
            renderer.drawBox({0.0, cylBottom - 0.15, 0.0}, {1.8, 0.15, 1.65}, 0.0,
                             {0.3f, 0.6f, 0.35f, 0.5f}, {0.5f, 0.9f, 0.55f, 1.0f}, is3D);

            renderer.drawBox({0.0, pistonY + 0.15, 0.0}, {1.48, 0.15, 1.48}, 0.0,
                             {0.7f, 0.7f, 0.75f, 0.9f}, {0.95f, 0.95f, 1.0f, 1.0f}, is3D);
            renderer.drawBox({0.0, pistonY + 1.4, 0.0}, {0.14, 1.1, 0.14}, 0.0,
                             {0.6f, 0.6f, 0.65f, 0.9f}, {0.9f, 0.9f, 0.95f, 1.0f}, is3D);
        }
    }

    void renderTelemetryHUD() override {
        const auto& gas = aero_.getGas();
        ImGui::Text("Gas Medium: %s | Density rho = %.4f kg/m^3 | Sound Speed v_s = %.1f m/s | gamma = %.3f",
                    gas.name.c_str(), gas.getDensity(), gas.getSoundSpeed(), gas.gamma);
        if (mode_ == GasChapterMode::AerodynamicTerminalFall) {
            double vTerm = computeAnalyticalTerminalSpeed(gas);
            double volume = (4.0 / 3.0) * dfsim::Constants::PI * std::pow(sphereRadius_, 3);
            double fBuoyant = gas.getDensity() * volume * dfsim::Constants::g_EARTH;

            ImGui::Text("Press A / D to adjust Crosswind | Space to Pause | Tab for 2D/3D");
            ImGui::Text("Altitude y = %.2f m | Velocity v = (%.2f, %.2f) m/s | Wind v_wind = %.1f m/s",
                        objPos_.y, objVel_.x, objVel_.y, windSpeedX_);
            ImGui::Text("Terminal Speed v_t = %.2f m/s (|v_y| / v_t = %.1f%%) | Gas Buoyancy F_b = %.4f N",
                        vTerm, (vTerm > 1e-6) ? (std::abs(objVel_.y) / vTerm * 100.0) : 0.0, fBuoyant);
        } else {
            double compFactor = 1.0 + (compressionRatio_ - 1.0) * 0.5 * (1.0 - std::cos(pistonPhase_));
            double pInstant = gas.pressurePa * std::pow(compFactor, gas.gamma);
            double tInstant = gas.temperatureK * std::pow(compFactor, gas.gamma - 1.0);
            ImGui::Text("Compression Ratio V_0 / V = %.2f | Instantaneous Pressure p = %.2f kPa | Temp T = %.1f K",
                        compFactor, pInstant * 1e-3, tInstant);
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int curMode = static_cast<int>(mode_);
        if (ImGui::Combo("Gas Physics Scenario", &curMode,
                         "Aerodynamic Drag, Crosswind & Terminal Speed\0Adiabatic Piston Compression (p V^gamma = const)\0")) {
            mode_ = static_cast<GasChapterMode>(curMode);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        if (ImGui::Combo("Gas Medium", &gasTypeIdx_,
                         "Air / Wind (M = 28.97 g/mol)\0Carbon Dioxide CO2 (M = 44.01 g/mol)\0Helium He (M = 4.00 g/mol)\0Nitrogen N2 (M = 28.01 g/mol)\0Steam H2O (M = 18.02 g/mol)\0Custom Gas\0")) {
            gasType_ = static_cast<dfsim::GasType>(gasTypeIdx_);
            double savedT = aero_.getGas().temperatureK;
            double savedP = aero_.getGas().pressurePa;
            auto preset = dfsim::getGasPreset(gasType_);
            preset.temperatureK = savedT;
            preset.pressurePa   = savedP;
            aero_.setGas(preset);
        }

        auto& gasMut = aero_.getGasMutable();
        float temp = static_cast<float>(gasMut.temperatureK);
        float presKPa = static_cast<float>(gasMut.pressurePa * 1e-3);
        if (ImGui::SliderFloat("Ambient Temperature T (K)", &temp, 150.0f, 800.0f, "%.1f K")) {
            gasMut.temperatureK = static_cast<double>(temp);
        }
        if (ImGui::SliderFloat("Ambient Pressure p (kPa)", &presKPa, 20.0f, 500.0f, "%.1f kPa")) {
            gasMut.pressurePa = static_cast<double>(presKPa) * 1e3;
        }
        ImGui::Separator();

        if (mode_ == GasChapterMode::AerodynamicTerminalFall) {
            float m   = static_cast<float>(sphereMass_);
            float r   = static_cast<float>(sphereRadius_);
            float cd  = static_cast<float>(dragCoeff_);
            float wx  = static_cast<float>(windSpeedX_);
            float vx0 = static_cast<float>(initLaunchVx_);

            if (ImGui::SliderFloat("Object Mass m (kg)", &m, 0.05f, 50.0f, "%.2f kg")) {
                sphereMass_ = static_cast<double>(m);
            }
            if (ImGui::SliderFloat("Sphere Radius R (m)", &r, 0.02f, 0.50f, "%.3f m")) {
                sphereRadius_ = static_cast<double>(r);
            }
            if (ImGui::SliderFloat("Drag Coefficient C_D", &cd, 0.05f, 1.50f, "%.2f")) {
                dragCoeff_ = static_cast<double>(cd);
            }
            if (ImGui::SliderFloat("Crosswind Velocity v_wind (m/s)", &wx, -40.0f, 40.0f, "%.1f m/s")) {
                windSpeedX_ = static_cast<double>(wx);
            }
            if (ImGui::SliderFloat("Initial Horizontal Launch vx0 (m/s)", &vx0, -30.0f, 30.0f, "%.1f m/s")) {
                initLaunchVx_ = static_cast<double>(vx0);
            }
        } else {
            float cr = static_cast<float>(compressionRatio_);
            if (ImGui::SliderFloat("Max Compression Ratio (V_max / V_min)", &cr, 1.5f, 12.0f, "%.1f : 1")) {
                compressionRatio_ = static_cast<double>(cr);
            }
        }
    }

    void renderPlotsWindow() override {
        const auto& gas = aero_.getGas();

        if (mode_ == GasChapterMode::AerodynamicTerminalFall) {
            if (tHist_.empty()) {
                ImGui::Text("Press Play (Space) to stream terminal velocity & drag telemetry...");
                return;
            }

            if (ImPlot::BeginPlot("Vertical Speed |v_y(t)| Approaching Terminal Speed v_t", ImVec2(-1, 195))) {
                ImPlot::SetupAxes("Time t (s)", "Speed (m/s)", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("Speed |v_y(t)| (m/s)", tHist_.data(), speedHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::PlotLine("Terminal Speed v_t (m/s)", tHist_.data(), vTermHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }

            if (ImPlot::BeginPlot("Aerodynamic Drag Force Magnitude |F_D(t)| (N)", ImVec2(-1, 195))) {
                ImPlot::SetupAxes("Time t (s)", "Drag Force |F_D| (N)", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("|F_D(t)| (N)", tHist_.data(), dragForceHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }
        } else {
            constexpr int kPts = 120;
            std::vector<double> vGrid(kPts), pAdiabGrid(kPts), pIsothGrid(kPts);
            double vMin = 1.0 / compressionRatio_;
            for (int i = 0; i < kPts; ++i) {
                double v = vMin + (1.0 - vMin) * (static_cast<double>(i) / (kPts - 1));
                vGrid[i] = v;
                pAdiabGrid[i] = (gas.pressurePa * std::pow(1.0 / v, gas.gamma)) * 1e-3;
                pIsothGrid[i] = (gas.pressurePa * (1.0 / v)) * 1e-3;
            }

            if (ImPlot::BeginPlot("Adiabatic (p V^gamma = const) vs Isothermal (p V = const)", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Normalized Volume V / V_max", "Pressure p (kPa)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("Adiabatic Curve", vGrid.data(), pAdiabGrid.data(), kPts);
                ImPlot::PlotLine("Isothermal Reference", vGrid.data(), pIsothGrid.data(), kPts);

                double compFactor = 1.0 + (compressionRatio_ - 1.0) * 0.5 * (1.0 - std::cos(pistonPhase_));
                double curV = 1.0 / compFactor;
                double curP = (gas.pressurePa * std::pow(compFactor, gas.gamma)) * 1e-3;
                ImPlot::PlotScatter("Current Gas State", &curV, &curP, 1);
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.0, 4.6);
    }

private:
    double computeAnalyticalTerminalSpeed(const dfsim::GasProperties& gas) const {
        double area = dfsim::Constants::PI * sphereRadius_ * sphereRadius_;
        double volume = (4.0 / 3.0) * dfsim::Constants::PI * std::pow(sphereRadius_, 3);
        double netDownForce = std::max(0.0, (sphereMass_ - gas.getDensity() * volume) * dfsim::Constants::g_EARTH);
        double denom = 0.5 * dragCoeff_ * gas.getDensity() * area;
        return (denom > 1e-12) ? std::sqrt(netDownForce / denom) : 0.0;
    }

    static Color4 getGasColor(dfsim::GasType type) {
        switch (type) {
            case dfsim::GasType::AirWind:       return {0.55f, 0.85f, 0.98f, 0.90f};
            case dfsim::GasType::CarbonDioxide: return {0.75f, 0.78f, 0.82f, 0.90f};
            case dfsim::GasType::Helium:        return {0.98f, 0.75f, 0.85f, 0.90f};
            case dfsim::GasType::Nitrogen:      return {0.45f, 0.75f, 0.95f, 0.90f};
            case dfsim::GasType::Steam:         return {0.90f, 0.92f, 0.96f, 0.90f};
            case dfsim::GasType::Custom:        return {0.65f, 0.90f, 0.75f, 0.90f};
        }
        return {0.6f, 0.85f, 0.95f, 0.9f};
    }

    GasChapterMode mode_ = GasChapterMode::AerodynamicTerminalFall;
    dfsim::GasType gasType_ = dfsim::GasType::AirWind;
    dfsim::GasAerodynamics aero_;
    int gasTypeIdx_ = 0;

    // Aerodynamic Drag parameters
    double sphereMass_   = 1.20;
    double sphereRadius_ = 0.12;
    double dragCoeff_    = 0.47;
    double windSpeedX_   = 8.0;
    double initLaunchVx_ = 0.0;
    dfsim::Vec3d objPos_{0.0, 40.0, 0.0};
    dfsim::Vec3d objVel_{0.0, 0.0, 0.0};
    std::vector<dfsim::Vec3d> trail_;

    // Adiabatic Compression parameters
    double compressionRatio_ = 5.0;
    double pistonPhase_      = 0.0;

    // ImPlot buffers
    std::vector<double> tHist_;
    std::vector<double> speedHist_;
    std::vector<double> vTermHist_;
    std::vector<double> dragForceHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::GasAerodynamicsChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
