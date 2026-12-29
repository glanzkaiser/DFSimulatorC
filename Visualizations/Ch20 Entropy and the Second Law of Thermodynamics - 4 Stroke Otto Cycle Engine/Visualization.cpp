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

enum class ThermoCycleType {
    Otto   = 0, // Constant-volume spark ignition (eta = 1 - 1 / r^(gamma - 1))
    Diesel = 1, // Constant-pressure compression ignition (cutoff ratio r_c = V_3 / V_2)
    Carnot = 2  // Ideal reversible isothermal + adiabatic cycle (eta = 1 - T_C / T_H)
};

enum class EngineStroke {
    Intake      = 0, // 0 - 180 deg
    Compression = 1, // 180 - 360 deg
    Power       = 2, // 360 - 540 deg
    Exhaust     = 3  // 540 - 720 deg
};

class FourStrokeEngineChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter XIV (Halliday Ch. 19 & 20): Otto, Diesel & Carnot Heat Engines";
    }

    std::string getChapterHeading() const override {
        return "Thermodynamics & Heat Engines : Otto vs Diesel vs Carnot Cycle Comparison";
    }

    void reset() override {
        tHist_.clear();
        pHist_.clear();
        tempHist_.clear();
        pvTraceV_.clear();
        pvTraceP_.clear();

        crankAngleDeg_ = 0.0;
        netWorkCycleJ_ = 0.0;
        updateThermodynamicState();
        rebuildIdealComparisonLoops();
    }

    void stepPhysics(double dt) override {
        double degPerSec = rpm_ * 6.0;
        crankAngleDeg_ = std::fmod(crankAngleDeg_ + degPerSec * dt, 720.0);
        if (crankAngleDeg_ < 0.0) crankAngleDeg_ += 720.0;

        updateThermodynamicState();

        // Record live P-V operating trace
        double volCm3 = currentVolumeM3_ * 1e6;
        double presKPa = currentPressurePa_ / 1000.0;
        if (pvTraceV_.empty() ||
            std::abs(volCm3 - pvTraceV_.back()) > 1.5 ||
            std::abs(presKPa - pvTraceP_.back()) > 8.0) {
            if (pvTraceV_.size() >= 360) {
                pvTraceV_.pop_front();
                pvTraceP_.pop_front();
            }
            pvTraceV_.push_back(volCm3);
            pvTraceP_.push_back(presKPa);
        }

        // Record time-series telemetry at ~100 Hz
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.01) {
            if (tHist_.size() >= 1200) {
                tHist_.erase(tHist_.begin());
                pHist_.erase(pHist_.begin());
                tempHist_.erase(tempHist_.begin());
            }
            tHist_.push_back(simTime_);
            pHist_.push_back(presKPa);
            tempHist_.push_back(currentTempK_);
        }
    }

    void onKeyPressed(int glfwKey) override {
        if (glfwKey == GLFW_KEY_D) rpm_ = std::min(3600.0, rpm_ + 150.0);
        if (glfwKey == GLFW_KEY_A) rpm_ = std::max(30.0, rpm_ - 150.0);
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        const dfsim::Vec3d crankCenter{0.0, -1.35, 0.0};
        const double crankR = 0.65;
        const double rodL   = 1.85;
        const double boreHalfW = 0.72;
        const double pistonHalfH = 0.26;

        double theta = dfsim::degToRad(crankAngleDeg_);
        dfsim::Vec3d crankPin{
            crankCenter.x + crankR * std::sin(theta),
            crankCenter.y + crankR * std::cos(theta),
            0.0
        };

        double sinPhi = (crankR * std::sin(theta)) / rodL;
        double cosPhi = std::sqrt(std::max(0.0, 1.0 - sinPhi * sinPhi));
        double wristPinY = crankPin.y + rodL * cosPhi;
        dfsim::Vec3d wristPin{0.0, wristPinY, 0.0};

        double pistonTopY = wristPinY + pistonHalfH;
        double tdcPistonTopY = (crankCenter.y + crankR + rodL) + pistonHalfH;
        double clearanceH = 0.34;
        double cylHeadY = tdcPistonTopY + clearanceH;
        double cylBottomY = (crankCenter.y - crankR + rodL) - pistonHalfH - 0.15;

        // 1. Render Temperature-Colored Chamber Gas
        double tempNorm = dfsim::clampDouble((currentTempK_ - intakeTempK_) / 2200.0, 0.0, 1.0);
        Color4 gasCol = getGasColor(currentStroke_, tempNorm, is3D ? 0.55f : 0.82f);
        double chamberMidY = 0.5 * (pistonTopY + cylHeadY);
        double chamberHalfH = std::max(0.02, 0.5 * (cylHeadY - pistonTopY));
        renderer.drawBox({0.0, chamberMidY, 0.0}, {boreHalfW - 0.02, chamberHalfH, 0.42}, 0.0,
                         gasCol, gasCol, is3D);

        // 2. Render Cylinder Walls & Head
        Color4 wallEdge{0.62f, 0.68f, 0.74f, 1.0f};
        Color4 wallFill{0.28f, 0.31f, 0.35f, 0.55f};
        double wallH = cylHeadY - cylBottomY;
        double wallMidY = 0.5 * (cylHeadY + cylBottomY);
        renderer.drawBox({-boreHalfW - 0.08, wallMidY, 0.0}, {0.08, 0.5 * wallH, 0.48}, 0.0, wallFill, wallEdge, is3D);
        renderer.drawBox({ boreHalfW + 0.08, wallMidY, 0.0}, {0.08, 0.5 * wallH, 0.48}, 0.0, wallFill, wallEdge, is3D);
        renderer.drawBox({-0.56, cylHeadY + 0.08, 0.0}, {0.24, 0.08, 0.48}, 0.0, wallFill, wallEdge, is3D);
        renderer.drawBox({ 0.00, cylHeadY + 0.08, 0.0}, {0.14, 0.08, 0.48}, 0.0, wallFill, wallEdge, is3D);
        renderer.drawBox({ 0.56, cylHeadY + 0.08, 0.0}, {0.24, 0.08, 0.48}, 0.0, wallFill, wallEdge, is3D);

        // 3. Render Intake & Exhaust Valves (closed throughout Carnot closed-gas cycle)
        bool hasGasExchange = (cycleType_ != ThermoCycleType::Carnot);
        double intakeLift = (hasGasExchange && currentStroke_ == EngineStroke::Intake)
            ? (0.16 * std::sin(dfsim::degToRad(crankAngleDeg_))) : 0.0;
        double exhaustLift = (hasGasExchange && currentStroke_ == EngineStroke::Exhaust)
            ? (0.16 * std::sin(dfsim::degToRad(crankAngleDeg_ - 540.0))) : 0.0;

        double inValveY = cylHeadY - intakeLift;
        renderer.drawLine({-0.25, inValveY, 0.0}, {-0.25, inValveY + 0.48, 0.0}, {0.35f, 0.85f, 1.0f, 1.0f});
        renderer.drawBox({-0.25, inValveY, 0.0}, {0.13, 0.03, 0.13}, 0.0,
                         {0.25f, 0.78f, 0.98f, 0.95f}, {0.75f, 0.95f, 1.0f, 1.0f}, is3D);
        if (intakeLift > 0.02) {
            renderer.drawArrow({-0.25, cylHeadY + 0.42, 0.0}, {-0.25, cylHeadY - 0.18, 0.0},
                               {0.30f, 0.88f, 1.0f, 0.95f}, 0.11);
        }

        double exValveY = cylHeadY - exhaustLift;
        renderer.drawLine({0.25, exValveY, 0.0}, {0.25, exValveY + 0.48, 0.0}, {1.0f, 0.55f, 0.30f, 1.0f});
        renderer.drawBox({0.25, exValveY, 0.0}, {0.13, 0.03, 0.13}, 0.0,
                         {0.98f, 0.45f, 0.25f, 0.95f}, {1.0f, 0.80f, 0.65f, 1.0f}, is3D);
        if (exhaustLift > 0.02) {
            renderer.drawArrow({0.25, cylHeadY - 0.15, 0.0}, {0.25, cylHeadY + 0.45, 0.0},
                               {1.0f, 0.52f, 0.22f, 0.95f}, 0.11);
        }

        // 4. Center Ignition / Fuel Injector / Thermal Reservoir Indicator
        renderer.drawBox({0.0, cylHeadY + 0.22, 0.0}, {0.05, 0.16, 0.05}, 0.0,
                         {0.85f, 0.85f, 0.88f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, is3D);
        if (cycleType_ == ThermoCycleType::Otto && crankAngleDeg_ >= 355.0 && crankAngleDeg_ <= 382.0) {
            // Instantaneous spark flash at TDC (constant volume)
            double sparkR = 0.18 + 0.08 * std::sin((crankAngleDeg_ - 355.0) * 0.25);
            renderer.drawCircleOrCylinder({0.0, cylHeadY - 0.06, 0.0}, sparkR, 0.0,
                                          {1.0f, 0.96f, 0.45f, 0.95f}, {1.0f, 1.0f, 1.0f, 1.0f}, is3D);
        } else if (cycleType_ == ThermoCycleType::Diesel &&
                   crankAngleDeg_ >= 360.0 && crankAngleDeg_ <= (360.0 + dieselBurnAngleDeg_)) {
            // Sustained fuel spray flame during constant-pressure Diesel cutoff burn
            renderer.drawArrow({0.0, cylHeadY + 0.10, 0.0}, {0.0, cylHeadY - 0.26, 0.0},
                               {1.0f, 0.65f, 0.15f, 1.0f}, 0.13);
        } else if (cycleType_ == ThermoCycleType::Carnot && crankAngleDeg_ >= 360.0 && crankAngleDeg_ < 450.0) {
            // Hot reservoir T_H isothermal heat transfer glow
            renderer.drawBox({0.0, cylHeadY + 0.18, 0.0}, {0.55, 0.05, 0.35}, 0.0,
                             {0.98f, 0.30f, 0.25f, 0.90f}, {1.0f, 0.60f, 0.50f, 1.0f}, is3D);
        }

        // 5. Piston, Connecting Rod & Crankshaft
        renderer.drawBox(wristPin, {boreHalfW - 0.03, pistonHalfH, 0.43}, 0.0,
                         {0.52f, 0.56f, 0.62f, 0.85f}, {0.85f, 0.90f, 0.95f, 1.0f}, is3D);

        renderer.drawCircleOrCylinder(crankCenter, crankR * 1.12, -theta,
                                      {0.25f, 0.28f, 0.32f, 0.45f}, {0.50f, 0.55f, 0.62f, 0.85f}, is3D);
        double zMech = is3D ? 0.32 : 0.0;
        renderer.drawLine({crankCenter.x, crankCenter.y, zMech}, {crankPin.x, crankPin.y, zMech},
                          {0.95f, 0.78f, 0.30f, 1.0f});
        renderer.drawLine({crankPin.x, crankPin.y, zMech}, {wristPin.x, wristPin.y, zMech},
                          {0.85f, 0.88f, 0.92f, 1.0f});
        renderer.drawCircleOrCylinder({crankPin.x, crankPin.y, zMech}, 0.08, 0.0,
                                      {0.95f, 0.75f, 0.25f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, is3D);
        renderer.drawCircleOrCylinder({wristPin.x, wristPin.y, zMech}, 0.07, 0.0,
                                      {0.85f, 0.88f, 0.92f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, is3D);
    }

    void renderTelemetryHUD() override {
        double cyclesPerSec = rpm_ / 120.0;
        double powerWatts = netWorkCycleJ_ * cyclesPerSec;

        ImGui::Text("Press Tab for 2D/3D | Space to Pause | T to Reset | A/D to adjust Engine RPM");
        ImGui::Text("Cycle: %s | Phase: %s (Crank = %.1f deg | %.0f RPM)",
                    getCycleName(cycleType_), getPhaseLabel(), crankAngleDeg_, rpm_);
        ImGui::Text("Chamber State: P = %.1f kPa (%.2f atm) | T = %.0f K (Peak T_max = %.0f K) | V = %.1f cm^3",
                    currentPressurePa_ / 1000.0, currentPressurePa_ / 101325.0,
                    currentTempK_, peakTempK_, currentVolumeM3_ * 1e6);
        ImGui::Text("Thermal Efficiency: Active eta = %.1f%% | [Otto = %.1f%% | Diesel = %.1f%% | Carnot Limit = %.1f%%] | Power = %.2f kW",
                    activeEfficiency_ * 100.0, ottoEfficiency_ * 100.0,
                    dieselEfficiency_ * 100.0, carnotEfficiency_ * 100.0, powerWatts / 1000.0);
    }

    void renderControlsWindow(Camera&) override {
        int cIdx = static_cast<int>(cycleType_);
        if (ImGui::Combo("Thermodynamic Cycle Mode", &cIdx,
                         "Otto Cycle (Constant-Volume Spark Ignition)\0"
                         "Diesel Cycle (Constant-Pressure Compression Ignition)\0"
                         "Carnot Cycle (Ideal Reversible Isothermal + Adiabatic)\0")) {
            cycleType_ = static_cast<ThermoCycleType>(cIdx);
            if (cycleType_ == ThermoCycleType::Diesel && compressionRatio_ < 14.0) {
                compressionRatio_ = 16.5;
            } else if (cycleType_ == ThermoCycleType::Otto && compressionRatio_ > 12.5) {
                compressionRatio_ = 9.5;
            }
            pvTraceV_.clear();
            pvTraceP_.clear();
            updateThermodynamicState();
            rebuildIdealComparisonLoops();
        }

        ImGui::Checkbox("Overlay Ideal Otto / Diesel / Carnot P-V Comparison Loops", &showComparisonLoops_);

        ImGui::Separator();
        float rpmF  = static_cast<float>(rpm_);
        float crF   = static_cast<float>(compressionRatio_);
        float qInF  = static_cast<float>(heatInputJ_);
        float gamF  = static_cast<float>(gamma_);
        float tInF  = static_cast<float>(intakeTempK_);

        bool changed = false;
        if (ImGui::SliderFloat("Engine Speed (RPM)", &rpmF, 30.0f, 3600.0f, "%.0f RPM")) rpm_ = rpmF;
        if (ImGui::SliderFloat("Compression Ratio r = V_max/V_min", &crF, 5.0f, 22.0f, "%.1f : 1")) {
            compressionRatio_ = crF;
            changed = true;
        }
        if (ImGui::SliderFloat("Heat Input Q_in (J/cycle)", &qInF, 200.0f, 2500.0f, "%.0f J")) {
            heatInputJ_ = qInF;
            changed = true;
        }
        if (ImGui::SliderFloat("Adiabatic Index gamma (C_p/C_v)", &gamF, 1.25f, 1.67f, "%.2f")) {
            gamma_ = gamF;
            changed = true;
        }
        if (ImGui::SliderFloat("Cold / Intake Temp T_1 (K)", &tInF, 270.0f, 360.0f, "%.0f K")) {
            intakeTempK_ = tInF;
            changed = true;
        }

        if (changed) {
            pvTraceV_.clear();
            pvTraceP_.clear();
            updateThermodynamicState();
            rebuildIdealComparisonLoops();
        }
    }

    void renderPlotsWindow() override {
        // 1. Live Thermodynamic P-V Indicator Diagram + Ideal Otto/Diesel/Carnot Overlay (ImPlot v1.1)
        if (ImPlot::BeginPlot("P-V Indicator Diagram: Active Cycle vs Ideal Reference Loops", ImVec2(-1, 165))) {
            ImPlot::SetupAxes("Cylinder Volume V (cm^3)", "Pressure P (kPa)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

            if (showComparisonLoops_ && !idealOttoV_.empty()) {
                ImPlotSpec ottoRef;
                ottoRef.LineColor = ImVec4(0.35f, 0.78f, 0.98f, 0.45f);
                ottoRef.LineWeight = 1.4f;
                ImPlot::PlotLine("Ideal Otto Ref", idealOttoV_.data(), idealOttoP_.data(),
                                 static_cast<int>(idealOttoV_.size()), ottoRef);

                ImPlotSpec dieselRef;
                dieselRef.LineColor = ImVec4(0.98f, 0.65f, 0.25f, 0.45f);
                dieselRef.LineWeight = 1.4f;
                ImPlot::PlotLine("Ideal Diesel Ref", idealDieselV_.data(), idealDieselP_.data(),
                                 static_cast<int>(idealDieselV_.size()), dieselRef);

                ImPlotSpec carnotRef;
                carnotRef.LineColor = ImVec4(0.45f, 0.95f, 0.55f, 0.45f);
                carnotRef.LineWeight = 1.4f;
                ImPlot::PlotLine("Ideal Carnot Ref", idealCarnotV_.data(), idealCarnotP_.data(),
                                 static_cast<int>(idealCarnotV_.size()), carnotRef);
            }

            if (!pvTraceV_.empty()) {
                std::vector<double> vVec(pvTraceV_.begin(), pvTraceV_.end());
                std::vector<double> pVec(pvTraceP_.begin(), pvTraceP_.end());
                ImPlotSpec activeSpec;
                activeSpec.LineColor = ImVec4(0.98f, 0.35f, 0.32f, 1.0f);
                activeSpec.LineWeight = 2.4f;
                ImPlot::PlotLine("Active Cycle Trace", vVec.data(), pVec.data(),
                                 static_cast<int>(vVec.size()), activeSpec);
            }

            double curV = currentVolumeM3_ * 1e6;
            double curP = currentPressurePa_ / 1000.0;
            ImPlotSpec dotSpec;
            dotSpec.Marker = ImPlotMarker_Circle;
            dotSpec.MarkerSize = 6.5f;
            dotSpec.MarkerFillColor = ImVec4(1.0f, 0.92f, 0.30f, 1.0f);
            dotSpec.MarkerLineColor = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
            ImPlot::PlotScatter("Current State (V, P)", &curV, &curP, 1, dotSpec);

            ImPlot::EndPlot();
        }

        // 2. Cylinder Pressure P(t) & Gas Temperature T(t) vs Time
        if (!tHist_.empty()) {
            int nPts = static_cast<int>(tHist_.size());
            if (ImPlot::BeginPlot("Cylinder Pressure P(t) [kPa] & Temperature T(t) [K]", ImVec2(-1, 145))) {
                ImPlot::SetupAxes("Time t (s)", "P (kPa) / T (K)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

                ImPlotSpec pSpec;
                pSpec.LineColor = ImVec4(0.30f, 0.82f, 0.98f, 1.0f);
                pSpec.LineWeight = 2.0f;
                ImPlot::PlotLine("Pressure P(t) [kPa]", tHist_.data(), pHist_.data(), nPts, pSpec);

                ImPlotSpec tSpec;
                tSpec.LineColor = ImVec4(0.96f, 0.38f, 0.35f, 1.0f);
                tSpec.LineWeight = 1.8f;
                ImPlot::PlotLine("Temperature T(t) [K]", tHist_.data(), tempHist_.data(), nPts, tSpec);

                ImPlot::EndPlot();
            }
        }

        // 3. Thermal Efficiency eta(r) vs Compression Ratio r (Halliday Ch. 20)
        if (ImPlot::BeginPlot("Thermal Efficiency eta(r) vs Compression Ratio r", ImVec2(-1, 145))) {
            ImPlot::SetupAxes("Compression Ratio r", "Efficiency eta (%)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 100.0, ImGuiCond_Always);

            constexpr int kN = 50;
            double rGrid[kN], etaOttoArr[kN], etaCarnotArr[kN];
            for (int i = 0; i < kN; ++i) {
                double rVal = 4.0 + (18.0 * i) / (kN - 1);
                rGrid[i] = rVal;
                etaOttoArr[i] = (1.0 - 1.0 / std::pow(rVal, gamma_ - 1.0)) * 100.0;
                etaCarnotArr[i] = carnotEfficiency_ * 100.0;
            }

            ImPlotSpec ottoCurve;
            ottoCurve.LineColor = ImVec4(0.35f, 0.78f, 0.98f, 1.0f);
            ottoCurve.LineWeight = 2.0f;
            ImPlot::PlotLine("Otto eta(r)", rGrid, etaOttoArr, kN, ottoCurve);

            ImPlotSpec carnotLine;
            carnotLine.LineColor = ImVec4(0.45f, 0.95f, 0.55f, 0.85f);
            carnotLine.LineWeight = 1.6f;
            ImPlot::PlotLine("Carnot Limit", rGrid, etaCarnotArr, kN, carnotLine);

            double curR = compressionRatio_;
            double curEta = activeEfficiency_ * 100.0;
            ImPlotSpec curDot;
            curDot.Marker = ImPlotMarker_Circle;
            curDot.MarkerSize = 6.0f;
            curDot.MarkerFillColor = ImVec4(1.0f, 0.92f, 0.30f, 1.0f);
            curDot.MarkerLineColor = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
            ImPlot::PlotScatter("Active Engine (r, eta)", &curR, &curEta, 1, curDot);

            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.1, 3.3);
    }

private:
    static const char* getCycleName(ThermoCycleType c) {
        switch (c) {
            case ThermoCycleType::Otto:   return "OTTO (Spark Ignition)";
            case ThermoCycleType::Diesel: return "DIESEL (Compression Ignition)";
            case ThermoCycleType::Carnot: return "CARNOT (Reversible Ideal)";
        }
        return "Heat Engine";
    }

    const char* getPhaseLabel() const {
        if (cycleType_ == ThermoCycleType::Carnot) {
            if (crankAngleDeg_ < 180.0) return "1->2 Isothermal Compression (T_C)";
            if (crankAngleDeg_ < 360.0) return "2->3 Adiabatic Compression (T_C -> T_H)";
            if (crankAngleDeg_ < 540.0) return "3->4 Isothermal Expansion (T_H, Q_in)";
            return "4->1 Adiabatic Expansion (T_H -> T_C)";
        }
        switch (currentStroke_) {
            case EngineStroke::Intake:      return "1. INTAKE (0-180 deg)";
            case EngineStroke::Compression: return "2. COMPRESSION (180-360 deg)";
            case EngineStroke::Power:       return (cycleType_ == ThermoCycleType::Diesel)
                                                ? "3. POWER (Isobaric Burn + Adiabatic)"
                                                : "3. POWER (Isochoric Spark + Adiabatic)";
            case EngineStroke::Exhaust:     return "4. EXHAUST (540-720 deg)";
        }
        return "Stroke";
    }

    static Color4 getGasColor(EngineStroke s, double tempNorm, float alpha) {
        if (s == EngineStroke::Intake)  return {0.22f, 0.68f, 0.98f, alpha};
        if (s == EngineStroke::Exhaust) return {0.55f, 0.52f, 0.50f, alpha};
        float t = static_cast<float>(tempNorm);
        float r = std::min(1.0f, 0.25f + 1.35f * t);
        float g = std::max(0.18f, 0.65f - 0.45f * std::abs(t - 0.45f));
        float b = std::max(0.12f, 0.95f - 1.25f * t);
        return {r, g, b, alpha};
    }

    void updateThermodynamicState() {
        const double vDisp = 0.0005; // 500 cm^3 displacement
        const double vMin = vDisp / std::max(1.5, compressionRatio_ - 1.0);
        const double vMax = vMin + vDisp;
        const double pAtm = 101325.0;
        const double R_air = 287.05;
        const double cv = R_air / std::max(0.1, gamma_ - 1.0);
        const double cp = gamma_ * cv;

        // Exact slider-crank fractional displacement dispFrac in [0 at TDC, 1 at BDC]
        double theta = dfsim::degToRad(crankAngleDeg_);
        double rOverL = 0.65 / 1.85;
        double sinT = std::sin(theta);
        double cosT = std::cos(theta);
        double dispFrac = 0.5 * (1.0 - cosT + (1.0 / rOverL) * (1.0 - std::sqrt(std::max(0.0, 1.0 - rOverL * rOverL * sinT * sinT))));
        dispFrac = dfsim::clampDouble(dispFrac, 0.0, 1.0);

        double mGas = (pAtm * vMax) / (R_air * intakeTempK_);
        double T2 = intakeTempK_ * std::pow(compressionRatio_, gamma_ - 1.0);
        double P2 = pAtm * std::pow(compressionRatio_, gamma_);

        // Otto state 3 (isochoric heat addition)
        double T3_otto = T2 + heatInputJ_ / std::max(1e-6, mGas * cv);
        double P3_otto = P2 * (T3_otto / T2);
        ottoEfficiency_ = 1.0 - 1.0 / std::pow(compressionRatio_, gamma_ - 1.0);

        // Diesel state 3 (isobaric heat addition)
        double T3_diesel = T2 + heatInputJ_ / std::max(1e-6, mGas * cp);
        double cutoffRc = dfsim::clampDouble(T3_diesel / T2, 1.02, compressionRatio_ * 0.85);
        T3_diesel = T2 * cutoffRc;
        double vCutoff = vMin * cutoffRc;
        dieselEfficiency_ = 1.0 - (1.0 / std::pow(compressionRatio_, gamma_ - 1.0)) *
                            ((std::pow(cutoffRc, gamma_) - 1.0) / (gamma_ * (cutoffRc - 1.0)));

        double tHotRef = (cycleType_ == ThermoCycleType::Diesel) ? T3_diesel : T3_otto;
        carnotEfficiency_ = 1.0 - (intakeTempK_ / std::max(intakeTempK_ + 1.0, tHotRef));

        if (cycleType_ == ThermoCycleType::Otto) {
            currentVolumeM3_ = vMin + dispFrac * vDisp;
            peakTempK_ = T3_otto;
            activeEfficiency_ = ottoEfficiency_;
            netWorkCycleJ_ = heatInputJ_ * activeEfficiency_;

            if (crankAngleDeg_ < 180.0) {
                currentStroke_ = EngineStroke::Intake;
                currentPressurePa_ = pAtm * 0.96;
                currentTempK_ = intakeTempK_;
            } else if (crankAngleDeg_ < 360.0) {
                currentStroke_ = EngineStroke::Compression;
                double vRatio = vMax / currentVolumeM3_;
                currentPressurePa_ = pAtm * std::pow(vRatio, gamma_);
                currentTempK_ = intakeTempK_ * std::pow(vRatio, gamma_ - 1.0);
            } else if (crankAngleDeg_ < 540.0) {
                currentStroke_ = EngineStroke::Power;
                double vRatio = vMin / currentVolumeM3_;
                currentPressurePa_ = P3_otto * std::pow(vRatio, gamma_);
                currentTempK_ = T3_otto * std::pow(vRatio, gamma_ - 1.0);
            } else {
                currentStroke_ = EngineStroke::Exhaust;
                currentPressurePa_ = pAtm * 1.04;
                double T4 = T3_otto * std::pow(1.0 / compressionRatio_, gamma_ - 1.0);
                currentTempK_ = 0.5 * (T4 + intakeTempK_);
            }
        } else if (cycleType_ == ThermoCycleType::Diesel) {
            currentVolumeM3_ = vMin + dispFrac * vDisp;
            peakTempK_ = T3_diesel;
            activeEfficiency_ = dieselEfficiency_;
            netWorkCycleJ_ = heatInputJ_ * activeEfficiency_;

            double cutFrac = (vCutoff - vMin) / vDisp;
            dieselBurnAngleDeg_ = dfsim::radToDeg(std::acos(dfsim::clampDouble(1.0 - 2.0 * cutFrac, -1.0, 1.0)));

            if (crankAngleDeg_ < 180.0) {
                currentStroke_ = EngineStroke::Intake;
                currentPressurePa_ = pAtm * 0.96;
                currentTempK_ = intakeTempK_;
            } else if (crankAngleDeg_ < 360.0) {
                currentStroke_ = EngineStroke::Compression;
                double vRatio = vMax / currentVolumeM3_;
                currentPressurePa_ = pAtm * std::pow(vRatio, gamma_);
                currentTempK_ = intakeTempK_ * std::pow(vRatio, gamma_ - 1.0);
            } else if (crankAngleDeg_ < 540.0) {
                currentStroke_ = EngineStroke::Power;
                if (currentVolumeM3_ <= vCutoff) {
                    currentPressurePa_ = P2;
                    currentTempK_ = T2 * (currentVolumeM3_ / vMin);
                } else {
                    double vRatio = vCutoff / currentVolumeM3_;
                    currentPressurePa_ = P2 * std::pow(vRatio, gamma_);
                    currentTempK_ = T3_diesel * std::pow(vRatio, gamma_ - 1.0);
                }
            } else {
                currentStroke_ = EngineStroke::Exhaust;
                currentPressurePa_ = pAtm * 1.04;
                double T4 = T3_diesel * std::pow(vCutoff / vMax, gamma_ - 1.0);
                currentTempK_ = 0.5 * (T4 + intakeTempK_);
            }
        } else {
            // Ideal Reversible Carnot Cycle
            double tH = T3_otto;
            double tC = intakeTempK_;
            peakTempK_ = tH;
            activeEfficiency_ = carnotEfficiency_;
            netWorkCycleJ_ = heatInputJ_ * activeEfficiency_;

            double v3 = vMin;
            double p3 = pAtm * (tH / tC) * compressionRatio_;
            double isoRatio = std::exp(dfsim::clampDouble(heatInputJ_ / std::max(1e-6, mGas * R_air * tH), 0.15, 1.35));
            double v4 = std::min(vMax * 0.85, v3 * isoRatio);
            double v1 = v4 * std::pow(tH / tC, 1.0 / (gamma_ - 1.0));
            double v2 = v3 * std::pow(tH / tC, 1.0 / (gamma_ - 1.0));
            double p1 = (mGas * R_air * tC) / v1;
            double p2 = (mGas * R_air * tC) / v2;
            double p4 = (mGas * R_air * tH) / v4;

            if (crankAngleDeg_ < 180.0) {
                currentStroke_ = EngineStroke::Intake;
                double u = crankAngleDeg_ / 180.0;
                currentVolumeM3_ = v1 * std::pow(v2 / v1, u);
                currentPressurePa_ = p1 * (v1 / currentVolumeM3_);
                currentTempK_ = tC;
            } else if (crankAngleDeg_ < 360.0) {
                currentStroke_ = EngineStroke::Compression;
                double u = (crankAngleDeg_ - 180.0) / 180.0;
                currentVolumeM3_ = v2 * std::pow(v3 / v2, u);
                currentPressurePa_ = p2 * std::pow(v2 / currentVolumeM3_, gamma_);
                currentTempK_ = tC * std::pow(v2 / currentVolumeM3_, gamma_ - 1.0);
            } else if (crankAngleDeg_ < 540.0) {
                currentStroke_ = EngineStroke::Power;
                double u = (crankAngleDeg_ - 360.0) / 180.0;
                currentVolumeM3_ = v3 * std::pow(v4 / v3, u);
                currentPressurePa_ = p3 * (v3 / currentVolumeM3_);
                currentTempK_ = tH;
            } else {
                currentStroke_ = EngineStroke::Exhaust;
                double u = (crankAngleDeg_ - 540.0) / 180.0;
                currentVolumeM3_ = v4 * std::pow(v1 / v4, u);
                currentPressurePa_ = p4 * std::pow(v4 / currentVolumeM3_, gamma_);
                currentTempK_ = tH * std::pow(v4 / currentVolumeM3_, gamma_ - 1.0);
            }
        }
    }

    void rebuildIdealComparisonLoops() {
        idealOttoV_.clear(); idealOttoP_.clear();
        idealDieselV_.clear(); idealDieselP_.clear();
        idealCarnotV_.clear(); idealCarnotP_.clear();

        const double vDisp = 0.0005;
        const double vMin = vDisp / std::max(1.5, compressionRatio_ - 1.0);
        const double vMax = vMin + vDisp;
        const double pAtm = 101325.0;
        const double R_air = 287.05;
        const double cv = R_air / std::max(0.1, gamma_ - 1.0);
        const double cp = gamma_ * cv;

        double mGas = (pAtm * vMax) / (R_air * intakeTempK_);
        double T2 = intakeTempK_ * std::pow(compressionRatio_, gamma_ - 1.0);
        double P2 = pAtm * std::pow(compressionRatio_, gamma_);

        // 1. Ideal Otto Closed Loop
        double T3_otto = T2 + heatInputJ_ / std::max(1e-6, mGas * cv);
        double P3_otto = P2 * (T3_otto / T2);
        constexpr int kSteps = 40;
        for (int i = 0; i <= kSteps; ++i) {
            double v = vMax - (vMax - vMin) * (static_cast<double>(i) / kSteps);
            idealOttoV_.push_back(v * 1e6);
            idealOttoP_.push_back((pAtm * std::pow(vMax / v, gamma_)) / 1000.0);
        }
        for (int i = 0; i <= kSteps; ++i) {
            double v = vMin + (vMax - vMin) * (static_cast<double>(i) / kSteps);
            idealOttoV_.push_back(v * 1e6);
            idealOttoP_.push_back((P3_otto * std::pow(vMin / v, gamma_)) / 1000.0);
        }
        idealOttoV_.push_back(vMax * 1e6);
        idealOttoP_.push_back(pAtm / 1000.0);

        // 2. Ideal Diesel Closed Loop
        double T3_diesel = T2 + heatInputJ_ / std::max(1e-6, mGas * cp);
        double cutoffRc = dfsim::clampDouble(T3_diesel / T2, 1.02, compressionRatio_ * 0.85);
        double vCutoff = vMin * cutoffRc;
        for (int i = 0; i <= kSteps; ++i) {
            double v = vMax - (vMax - vMin) * (static_cast<double>(i) / kSteps);
            idealDieselV_.push_back(v * 1e6);
            idealDieselP_.push_back((pAtm * std::pow(vMax / v, gamma_)) / 1000.0);
        }
        idealDieselV_.push_back(vCutoff * 1e6);
        idealDieselP_.push_back(P2 / 1000.0);
        for (int i = 0; i <= kSteps; ++i) {
            double v = vCutoff + (vMax - vCutoff) * (static_cast<double>(i) / kSteps);
            idealDieselV_.push_back(v * 1e6);
            idealDieselP_.push_back((P2 * std::pow(vCutoff / v, gamma_)) / 1000.0);
        }
        idealDieselV_.push_back(vMax * 1e6);
        idealDieselP_.push_back(pAtm / 1000.0);

        // 3. Ideal Carnot Closed Loop
        double tH = T3_otto;
        double tC = intakeTempK_;
        double v3 = vMin;
        double p3 = pAtm * (tH / tC) * compressionRatio_;
        double isoRatio = std::exp(dfsim::clampDouble(heatInputJ_ / std::max(1e-6, mGas * R_air * tH), 0.15, 1.35));
        double v4 = std::min(vMax * 0.85, v3 * isoRatio);
        double v1 = v4 * std::pow(tH / tC, 1.0 / (gamma_ - 1.0));
        double v2 = v3 * std::pow(tH / tC, 1.0 / (gamma_ - 1.0));
        double p1 = (mGas * R_air * tC) / v1;
        double p2 = (mGas * R_air * tC) / v2;
        double p4 = (mGas * R_air * tH) / v4;

        for (int i = 0; i <= kSteps; ++i) {
            double v = v1 * std::pow(v2 / v1, static_cast<double>(i) / kSteps);
            idealCarnotV_.push_back(v * 1e6);
            idealCarnotP_.push_back((p1 * (v1 / v)) / 1000.0);
        }
        for (int i = 0; i <= kSteps; ++i) {
            double v = v2 * std::pow(v3 / v2, static_cast<double>(i) / kSteps);
            idealCarnotV_.push_back(v * 1e6);
            idealCarnotP_.push_back((p2 * std::pow(v2 / v, gamma_)) / 1000.0);
        }
        for (int i = 0; i <= kSteps; ++i) {
            double v = v3 * std::pow(v4 / v3, static_cast<double>(i) / kSteps);
            idealCarnotV_.push_back(v * 1e6);
            idealCarnotP_.push_back((p3 * (v3 / v)) / 1000.0);
        }
        for (int i = 0; i <= kSteps; ++i) {
            double v = v4 * std::pow(v1 / v4, static_cast<double>(i) / kSteps);
            idealCarnotV_.push_back(v * 1e6);
            idealCarnotP_.push_back((p4 * std::pow(v4 / v, gamma_)) / 1000.0);
        }
    }

    ThermoCycleType cycleType_ = ThermoCycleType::Otto;
    bool showComparisonLoops_  = true;

    double rpm_              = 240.0;
    double compressionRatio_ = 10.0;
    double heatInputJ_       = 950.0;
    double gamma_            = 1.40;
    double intakeTempK_      = 300.0;

    double crankAngleDeg_    = 0.0;
    EngineStroke currentStroke_ = EngineStroke::Intake;
    double currentVolumeM3_  = 0.0005;
    double currentPressurePa_= 101325.0;
    double currentTempK_     = 300.0;
    double peakTempK_        = 1500.0;
    double dieselBurnAngleDeg_ = 35.0;
    double netWorkCycleJ_    = 0.0;

    double activeEfficiency_ = 0.60;
    double ottoEfficiency_   = 0.60;
    double dieselEfficiency_ = 0.54;
    double carnotEfficiency_ = 0.80;

    std::deque<double> pvTraceV_;
    std::deque<double> pvTraceP_;

    std::vector<double> idealOttoV_, idealOttoP_;
    std::vector<double> idealDieselV_, idealDieselP_;
    std::vector<double> idealCarnotV_, idealCarnotP_;

    std::vector<double> tHist_;
    std::vector<double> pHist_;
    std::vector<double> tempHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::FourStrokeEngineChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

    