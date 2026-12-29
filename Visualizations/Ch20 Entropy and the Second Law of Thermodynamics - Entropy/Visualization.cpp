#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/ThermoKineticEntropy.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

enum class ThermoChapterMode {
    FVMHeatConduction = 0,
    KineticTheoryGas  = 1,
    CarnotAndEntropy  = 2
};

class ThermoEntropyChapter : public ChapterBase {
public:
    ThermoEntropyChapter() : heatSim_(80, 0.25) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapters XIV-XVI: Heat Conduction (FVM), Kinetic Theory & Entropy";
    }

    std::string getChapterHeading() const override {
        switch (mode_) {
            case ThermoChapterMode::FVMHeatConduction:
                return "Thermodynamics : 1D FVM Composite Wall Heat Conduction & Radiation";
            case ThermoChapterMode::KineticTheoryGas:
                return "Kinetic Theory : 3D Hard-Sphere Gas & Maxwell-Boltzmann Speed Distribution";
            case ThermoChapterMode::CarnotAndEntropy:
                return "Second Law & Entropy : Carnot Cycle (p-V) & Boltzmann Microstates S = k ln(W)";
        }
        return "DFSimulatorC++ Thermodynamics";
    }

    void reset() override {
        if (mode_ == ThermoChapterMode::FVMHeatConduction) {
            heatSim_.setupCompositeWall(layer1Ratio_, kLayer1_, rhoLayer1_, cLayer1_,
                                        kLayer2_, rhoLayer2_, cLayer2_, tHotK_, tColdK_);
        } else if (mode_ == ThermoChapterMode::KineticTheoryGas) {
            gasSim_.initializeBox(numMolecules_, 1.0, gasTempK_, molarMassKgMol_);
        } else if (mode_ == ThermoChapterMode::CarnotAndEntropy) {
            carnotPhase_ = 0.0;
            rebuildStatisticalEntropyCurve();
        }
    }

    void stepPhysics(double dt) override {
        if (mode_ == ThermoChapterMode::FVMHeatConduction) {
            // Accelerate thermal diffusion time by 250x so wall reaches steady state interactively
            heatSim_.stepConductionFVM(dt * 250.0);
        } else if (mode_ == ThermoChapterMode::KineticTheoryGas) {
            // Scale collision time step inversely with thermal speed so fast gases don't tunnel
            double vRms = dfsim::KineticGasSimulator::computeRmsSpeed(gasTempK_, molarMassKgMol_);
            double simDt = dt * (0.45 / std::max(100.0, vRms));
            gasSim_.stepCollisions(simDt);
        } else if (mode_ == ThermoChapterMode::CarnotAndEntropy) {
            carnotPhase_ += dt * 0.45;
            if (carnotPhase_ >= 4.0) carnotPhase_ -= 4.0;
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        if (mode_ == ThermoChapterMode::FVMHeatConduction) {
            // Render composite wall cells across x in [-4.0, +4.0], colored from cold blue to hot red
            const auto& temps = heatSim_.getTemperatureProfile();
            int n = heatSim_.getNumCells();
            double totalW = 8.0;
            double cellW = totalW / n;
            double denomT = std::max(1.0, tHotK_ - tColdK_);

            for (int i = 0; i < n; ++i) {
                double frac = dfsim::clampDouble((temps[i] - tColdK_) / denomT, 0.0, 1.0);
                float r = static_cast<float>(frac);
                float g = static_cast<float>(0.25 * (1.0 - std::abs(2.0 * frac - 1.0)));
                float b = static_cast<float>(1.0 - frac);

                double cx = -4.0 + (i + 0.5) * cellW;
                renderer.drawBox({cx, 0.0, 0.0}, {0.5 * cellW * 0.96, 1.8, 0.6}, 0.0,
                                 {r, g, b, 0.85f}, {r, g, b, 1.0f}, is3D);
            }

            // Interface divider line between Layer 1 and Layer 2
            double splitX = -4.0 + layer1Ratio_ * totalW;
            renderer.drawLine({splitX, -2.2, 0.0}, {splitX, 2.2, 0.0}, {1.0f, 0.95f, 0.35f, 1.0f});

        } else if (mode_ == ThermoChapterMode::KineticTheoryGas) {
            // Map 3D gas box [0, 1]^3 onto [-2.5, +2.5]^3 centered at origin
            double halfBox = 2.5;
            double scale = 5.0 / gasSim_.getBoxSize();

            // Draw wireframe container cube
            Color4 boxCol{0.45f, 0.85f, 0.55f, 0.85f};
            std::vector<dfsim::Vec3d> frontFace = {
                {-halfBox, -halfBox,  halfBox}, { halfBox, -halfBox,  halfBox},
                { halfBox,  halfBox,  halfBox}, {-halfBox,  halfBox,  halfBox}
            };
            renderer.drawPolyline(frontFace, boxCol, true);

            if (is3D) {
                std::vector<dfsim::Vec3d> backFace = {
                    {-halfBox, -halfBox, -halfBox}, { halfBox, -halfBox, -halfBox},
                    { halfBox,  halfBox, -halfBox}, {-halfBox,  halfBox, -halfBox}
                };
                renderer.drawPolyline(backFace, boxCol, true);
                for (size_t c = 0; c < 4; ++c) {
                    renderer.drawLine(frontFace[c], backFace[c], boxCol);
                }
            }

            // Render gas molecules colored by speed (blue = slow, yellow = average, red = fast)
            double vRms = dfsim::KineticGasSimulator::computeRmsSpeed(gasTempK_, molarMassKgMol_);
            for (const auto& mol : gasSim_.getMolecules()) {
                dfsim::Vec3d wPos{
                    (mol.pos.x - 0.5 * gasSim_.getBoxSize()) * scale,
                    (mol.pos.y - 0.5 * gasSim_.getBoxSize()) * scale,
                    is3D ? ((mol.pos.z - 0.5 * gasSim_.getBoxSize()) * scale) : 0.0
                };
                double speedRatio = dfsim::clampDouble(mol.vel.norm() / (1.6 * vRms), 0.0, 1.0);
                Color4 molCol{
                    static_cast<float>(speedRatio),
                    static_cast<float>(0.65 * (1.0 - std::abs(2.0 * speedRatio - 1.0))),
                    static_cast<float>(1.0 - speedRatio),
                    0.92f
                };
                double rVis = mol.radius * scale;
                if (is3D) {
                    renderer.drawSphere3D(wPos, rVis, molCol);
                } else {
                    renderer.drawCircleOrCylinder(wPos, rVis, 0.0, molCol, molCol, false);
                }
            }

        } else if (mode_ == ThermoChapterMode::CarnotAndEntropy) {
            // Render two-compartment statistical entropy box with N molecules split (nLeft, N - nLeft)
            double boxW = 4.4;
            double boxH = 2.2;
            renderer.drawBox({0.0, 0.0, 0.0}, {boxW, boxH, 0.6}, 0.0,
                             {0.20f, 0.35f, 0.50f, 0.20f}, {0.45f, 0.85f, 0.95f, 0.9f}, is3D);
            // Dashed center partition line
            renderer.drawLine({0.0, -boxH, 0.0}, {0.0, boxH, 0.0}, {0.95f, 0.85f, 0.35f, 0.85f});

            // Deterministic pseudo-random placement of nLeft molecules on left and (N - nLeft) on right
            int nRight = statTotalN_ - statLeftN_;
            for (int i = 0; i < statLeftN_; ++i) {
                double rx = -0.35 - 3.7 * std::fmod(i * 0.6180339, 1.0);
                double ry = -1.85 + 3.7 * std::fmod(i * 0.3819660 + 0.17, 1.0);
                renderer.drawCircleOrCylinder({rx, ry, 0.0}, 0.11, 0.0,
                                              {0.35f, 0.78f, 0.98f, 0.9f}, {0.7f, 0.95f, 1.0f, 1.0f}, is3D);
            }
            for (int j = 0; j < nRight; ++j) {
                double rx = 0.35 + 3.7 * std::fmod(j * 0.7548776 + 0.31, 1.0);
                double ry = -1.85 + 3.7 * std::fmod(j * 0.5698402 + 0.43, 1.0);
                renderer.drawCircleOrCylinder({rx, ry, 0.0}, 0.11, 0.0,
                                              {0.35f, 0.92f, 0.62f, 0.9f}, {0.7f, 1.0f, 0.85f, 1.0f}, is3D);
            }
        }
    }

    void renderTelemetryHUD() override {
        if (mode_ == ThermoChapterMode::FVMHeatConduction) {
            double qSteady = heatSim_.getAnalyticalSteadyStateFlux();
            double pRad = dfsim::HeatTransferSimulator::computeNetRadiationWatts(0.85, 1.0, tHotK_, tColdK_);
            ImGui::Text("Hot Face T_H = %.1f K (%.1f C) | Cold Face T_C = %.1f K (%.1f C)",
                        tHotK_, tHotK_ - 273.15, tColdK_, tColdK_ - 273.15);
            ImGui::Text("Analytical Steady-State Conduction Flux P/A = %.2f W/m^2", qSteady);
            ImGui::Text("Stefan-Boltzmann Net Radiation Flux (eps=0.85, A=1 m^2) = %.2f W", pRad);
        } else if (mode_ == ThermoChapterMode::KineticTheoryGas) {
            double vP   = dfsim::KineticGasSimulator::computeMostProbableSpeed(gasTempK_, molarMassKgMol_);
            double vAvg = dfsim::KineticGasSimulator::computeAverageSpeed(gasTempK_, molarMassKgMol_);
            double vRms = dfsim::KineticGasSimulator::computeRmsSpeed(gasTempK_, molarMassKgMol_);
            double mfp  = dfsim::KineticGasSimulator::computeMeanFreePath(3.15e-10, dfsim::Constants::P_ATM, gasTempK_);
            double kAvg = 1.5 * dfsim::Constants::k_B * gasTempK_;

            ImGui::Text("Temperature T = %.1f K | Measured Box T = %.1f K | Avg Translational KE = %.3e J",
                        gasTempK_, gasSim_.measureInstantaneousTemperatureK(), kAvg);
            ImGui::Text("v_P = %.1f m/s | v_avg = %.1f m/s | v_rms = %.1f m/s", vP, vAvg, vRms);
            ImGui::Text("Mean Free Path at 1 atm (d = 0.315 nm): lambda = %.2e m", mfp);
        } else {
            auto cm = dfsim::EntropyCarnotSimulator::evaluateCarnotEngine(carnotTH_, carnotTL_, qHighInput_);
            ImGui::Text("Carnot Engine: T_H = %.1f K, T_L = %.1f K -> Efficiency eps_C = %.2f%%",
                        carnotTH_, carnotTL_, cm.efficiencyCarnot * 100.0);
            ImGui::Text("Heat Input |Q_H| = %.0f J -> Net Work W = %.1f J | Waste Heat |Q_L| = %.1f J",
                        qHighInput_, cm.workNet, cm.qLowRejected);
            ImGui::Text("Carnot Refrigerator COP K_C = %.2f | Cyclic Total Entropy Change = %.4f J/K",
                        cm.copRefrigerator, cm.deltaSTotalCycle);

            double logW = dfsim::EntropyCarnotSimulator::computeLogMultiplicity(statTotalN_, statLeftN_);
            double sBoltz = dfsim::EntropyCarnotSimulator::computeBoltzmannEntropy(statTotalN_, statLeftN_);
            ImGui::Text("Statistical Box (N = %d, n_left = %d, n_right = %d): ln(W) = %.2f | S = k ln(W) = %.3e J/K",
                        statTotalN_, statLeftN_, statTotalN_ - statLeftN_, logW, sBoltz);
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int curMode = static_cast<int>(mode_);
        if (ImGui::Combo("Thermodynamics Topic", &curMode,
                         "1D FVM Composite Wall Heat Conduction\0Kinetic Theory & Maxwell Speed Distribution\0Carnot Cycle & Boltzmann Statistical Entropy\0")) {
            mode_ = static_cast<ThermoChapterMode>(curMode);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        if (mode_ == ThermoChapterMode::FVMHeatConduction) {
            bool reinit = false;
            float th = static_cast<float>(tHotK_);
            float tc = static_cast<float>(tColdK_);
            float k1 = static_cast<float>(kLayer1_);
            float k2 = static_cast<float>(kLayer2_);
            float r1 = static_cast<float>(layer1Ratio_);

            if (ImGui::SliderFloat("Hot Temperature T_H (K)", &th, 300.0f, 1000.0f, "%.1f K")) {
                tHotK_ = static_cast<double>(th);
                reinit = true;
            }
            if (ImGui::SliderFloat("Cold Temperature T_C (K)", &tc, 100.0f, 350.0f, "%.1f K")) {
                tColdK_ = static_cast<double>(tc);
                reinit = true;
            }
            if (ImGui::SliderFloat("Layer 1 Conductivity k_1", &k1, 0.05f, 5.0f, "%.2f W/m K")) {
                kLayer1_ = static_cast<double>(k1);
                reinit = true;
            }
            if (ImGui::SliderFloat("Layer 2 Conductivity k_2", &k2, 0.05f, 5.0f, "%.2f W/m K")) {
                kLayer2_ = static_cast<double>(k2);
                reinit = true;
            }
            if (ImGui::SliderFloat("Layer 1 Thickness Ratio", &r1, 0.15f, 0.85f, "%.2f")) {
                layer1Ratio_ = static_cast<double>(r1);
                reinit = true;
            }
            if (reinit) {
                resetSimTime();
                reset();
            }
        } else if (mode_ == ThermoChapterMode::KineticTheoryGas) {
            bool reinit = false;
            float temp = static_cast<float>(gasTempK_);
            if (ImGui::SliderFloat("Gas Temperature T (K)", &temp, 50.0f, 1500.0f, "%.1f K")) {
                gasTempK_ = static_cast<double>(temp);
                reinit = true;
            }
            if (ImGui::Combo("Gas Species", &gasSpeciesIdx_,
                             "Hydrogen H2 (2.02 g/mol)\0Helium He (4.00 g/mol)\0Nitrogen N2 (28.0 g/mol)\0Oxygen O2 (32.0 g/mol)\0Carbon Dioxide CO2 (44.0 g/mol)\0")) {
                const double masses[] = {0.00202, 0.00400, 0.0280, 0.0320, 0.0440};
                molarMassKgMol_ = masses[gasSpeciesIdx_];
                reinit = true;
            }
            if (ImGui::SliderInt("Simulated Molecules N", &numMolecules_, 40, 350)) {
                reinit = true;
            }
            if (reinit) {
                resetSimTime();
                reset();
            }
        } else if (mode_ == ThermoChapterMode::CarnotAndEntropy) {
            float th = static_cast<float>(carnotTH_);
            float tl = static_cast<float>(carnotTL_);
            float qh = static_cast<float>(qHighInput_);

            if (ImGui::SliderFloat("Hot Reservoir T_H (K)", &th, 320.0f, 1200.0f, "%.1f K")) {
                carnotTH_ = std::max(static_cast<double>(th), carnotTL_ + 10.0);
            }
            if (ImGui::SliderFloat("Cold Reservoir T_L (K)", &tl, 50.0f, 600.0f, "%.1f K")) {
                carnotTL_ = std::min(static_cast<double>(tl), carnotTH_ - 10.0);
            }
            if (ImGui::SliderFloat("Heat Absorbed |Q_H| (J)", &qh, 500.0f, 10000.0f, "%.0f J")) {
                qHighInput_ = static_cast<double>(qh);
            }

            ImGui::Separator();
            if (ImGui::SliderInt("Statistical Molecules N", &statTotalN_, 6, 100)) {
                statLeftN_ = std::clamp(statLeftN_, 0, statTotalN_);
                rebuildStatisticalEntropyCurve();
            }
            ImGui::SliderInt("Left Compartment Count n_1", &statLeftN_, 0, statTotalN_);
            if (ImGui::Button("Equilibrium 50/50 Split")) {
                statLeftN_ = statTotalN_ / 2;
            }
        }
    }

    void renderPlotsWindow() override {
        if (mode_ == ThermoChapterMode::FVMHeatConduction) {
            const auto& temps = heatSim_.getTemperatureProfile();
            int n = heatSim_.getNumCells();
            std::vector<double> xGrid(n);
            for (int i = 0; i < n; ++i) xGrid[i] = heatSim_.getCellX(i);

            if (ImPlot::BeginPlot("Composite Wall Temperature Profile T(x, t) [FVM]", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Position x (m)", "Temperature T (K)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("T(x, t) (K)", xGrid.data(), temps.data(), n);
                ImPlot::EndPlot();
            }

        } else if (mode_ == ThermoChapterMode::KineticTheoryGas) {
            auto speeds = gasSim_.getParticleSpeeds();
            double vMax = 2.8 * dfsim::KineticGasSimulator::computeRmsSpeed(gasTempK_, molarMassKgMol_);
            constexpr int kCurvePts = 160;
            std::vector<double> vGrid(kCurvePts), pdfGrid(kCurvePts);
            for (int i = 0; i < kCurvePts; ++i) {
                vGrid[i] = (vMax * i) / (kCurvePts - 1);
                pdfGrid[i] = dfsim::KineticGasSimulator::maxwellPDF(vGrid[i], gasTempK_, molarMassKgMol_);
            }

            if (ImPlot::BeginPlot("Maxwell-Boltzmann Speed Distribution P(v) & Live Particle Histogram", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Molecular Speed v (m/s)", "Probability Density P(v) (s/m)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotHistogram("Simulated Box Speeds", speeds.data(), static_cast<int>(speeds.size()),
                                      24, 1.0, ImPlotRange(0.0, vMax),
                                      ImPlotSpec(ImPlotProp_Flags, ImPlotHistogramFlags_Density));

                ImPlot::PlotLine("Analytical Maxwell PDF", vGrid.data(), pdfGrid.data(), kCurvePts);
                ImPlot::EndPlot();
            }

        } else if (mode_ == ThermoChapterMode::CarnotAndEntropy) {
            // 1. Live Carnot Cycle p-V Diagram (2 Isotherms + 2 Adiabats, gamma = 1.4)
            double gamma = 1.4;
            double nR = 8.314; // 1 mol ideal gas
            double vA = 1.0;
            double vB = 2.2;
            double vC = vB * std::pow(carnotTH_ / carnotTL_, 1.0 / (gamma - 1.0));
            double vD = vA * std::pow(carnotTH_ / carnotTL_, 1.0 / (gamma - 1.0));

            constexpr int kSeg = 40;
            std::vector<double> vLoop, pLoop;
            vLoop.reserve(4 * kSeg + 1);
            pLoop.reserve(4 * kSeg + 1);

            // a -> b: Isothermal expansion at T_H
            for (int i = 0; i < kSeg; ++i) {
                double v = vA + (vB - vA) * (static_cast<double>(i) / kSeg);
                vLoop.push_back(v);
                pLoop.push_back((nR * carnotTH_ / v) * 1e-3); // kPa
            }
            // b -> c: Adiabatic expansion
            double pB = nR * carnotTH_ / vB;
            for (int i = 0; i < kSeg; ++i) {
                double v = vB + (vC - vB) * (static_cast<double>(i) / kSeg);
                vLoop.push_back(v);
                pLoop.push_back((pB * std::pow(vB / v, gamma)) * 1e-3);
            }
            // c -> d: Isothermal compression at T_L
            for (int i = 0; i < kSeg; ++i) {
                double v = vC + (vD - vC) * (static_cast<double>(i) / kSeg);
                vLoop.push_back(v);
                pLoop.push_back((nR * carnotTL_ / v) * 1e-3);
            }
            // d -> a: Adiabatic compression
            double pD = nR * carnotTL_ / vD;
            for (int i = 0; i <= kSeg; ++i) {
                double v = vD + (vA - vD) * (static_cast<double>(i) / kSeg);
                vLoop.push_back(v);
                pLoop.push_back((pD * std::pow(vD / v, gamma)) * 1e-3);
            }

            if (ImPlot::BeginPlot("Carnot Heat Engine Cycle on p-V Diagram", ImVec2(-1, 195))) {
                ImPlot::SetupAxes("Volume V (m^3)", "Pressure p (kPa)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("Carnot Loop (a->b->c->d->a)", vLoop.data(), pLoop.data(),
                                 static_cast<int>(vLoop.size()));

                int idx = std::clamp(static_cast<int>((carnotPhase_ / 4.0) * (vLoop.size() - 1)),
                                     0, static_cast<int>(vLoop.size()) - 1);
                ImPlot::PlotScatter("Working Gas State", &vLoop[idx], &pLoop[idx], 1);
                ImPlot::EndPlot();
            }

            // 2. Statistical Entropy S(n_1) = k_B * ln(W) vs Left Compartment Count n_1
            if (ImPlot::BeginPlot("Statistical Entropy S(n_1) = k_B ln(N! / n_1! n_2!)", ImVec2(-1, 195))) {
                ImPlot::SetupAxes("Left Compartment Molecules n_1", "Entropy S (10^-23 J/K)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("S(n_1)", statNGrid_.data(), statSGrid_.data(),
                                 static_cast<int>(statNGrid_.size()));

                double curN = static_cast<double>(statLeftN_);
                double curS = dfsim::EntropyCarnotSimulator::computeBoltzmannEntropy(statTotalN_, statLeftN_) * 1e23;
                ImPlot::PlotScatter("Current Macrostate", &curN, &curS, 1);
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        if (mode_ == ThermoChapterMode::KineticTheoryGas) {
            camera.reset3D({0.0, 0.0, 0.0}, 10.5, 42.0, 22.0);
        } else {
            camera.reset2D(0.0, 0.0, 3.8);
        }
    }

private:
    void rebuildStatisticalEntropyCurve() {
        statNGrid_.clear();
        statSGrid_.clear();
        for (int n1 = 0; n1 <= statTotalN_; ++n1) {
            statNGrid_.push_back(static_cast<double>(n1));
            double sScaled = dfsim::EntropyCarnotSimulator::computeBoltzmannEntropy(statTotalN_, n1) * 1e23;
            statSGrid_.push_back(sScaled);
        }
    }

    ThermoChapterMode mode_ = ThermoChapterMode::FVMHeatConduction;

    // 1. Heat Conduction parameters
    dfsim::HeatTransferSimulator heatSim_;
    double tHotK_       = 600.0;
    double tColdK_      = 280.0;
    double kLayer1_     = 0.15; // Wood-like insulator
    double rhoLayer1_   = 600.0;
    double cLayer1_     = 1700.0;
    double kLayer2_     = 0.85; // Brick-like conductor
    double rhoLayer2_   = 1900.0;
    double cLayer2_     = 840.0;
    double layer1Ratio_ = 0.40;

    // 2. Kinetic Gas parameters
    dfsim::KineticGasSimulator gasSim_;
    double gasTempK_       = 300.0;
    double molarMassKgMol_ = 0.0280; // Nitrogen N2
    int gasSpeciesIdx_     = 2;
    int numMolecules_      = 160;

    // 3. Carnot & Statistical Entropy parameters
    double carnotTH_    = 600.0;
    double carnotTL_    = 300.0;
    double qHighInput_  = 4000.0;
    double carnotPhase_ = 0.0;

    int statTotalN_ = 30;
    int statLeftN_  = 6;
    std::vector<double> statNGrid_;
    std::vector<double> statSGrid_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::ThermoEntropyChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

