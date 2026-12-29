#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/WavesAcoustics.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

enum class WaveChapterMode {
    FVMStringAndPipes = 0,
    SoundBeats        = 1,
    DopplerShockWave  = 2
};

struct WavefrontRing {
    dfsim::Vec3d emitPos;
    double emitTime = 0.0;
};

class WavesSoundChapter : public ChapterBase {
public:
    WavesSoundChapter() : waveSim_(240, 1.0) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapters XII-XIII: Waves, Standing Harmonics, Beats & Doppler";
    }

    std::string getChapterHeading() const override {
        switch (mode_) {
            case WaveChapterMode::FVMStringAndPipes:
                return "Waves I & II : 1D FVM Vibrating String & Organ Pipe Harmonics";
            case WaveChapterMode::SoundBeats:
                return "Waves II : Acoustic Superposition & Beat Frequency Envelope";
            case WaveChapterMode::DopplerShockWave:
                return "Waves II : Subsonic Doppler Effect & Supersonic Mach Cone";
        }
        return "DFSimulatorC++ Waves";
    }

    void reset() override {
        tHist_.clear();
        midpointYHist_.clear();
        beatWaveHist_.clear();
        beatEnvPosHist_.clear();
        beatEnvNegHist_.clear();
        dopplerFreqHist_.clear();

        if (mode_ == WaveChapterMode::FVMStringAndPipes) {
            dfsim::PipeBoundaryMode bMode = (pipeModeIdx_ == 0)
                ? dfsim::PipeBoundaryMode::OpenOpen
                : dfsim::PipeBoundaryMode::ClosedOpen;
            waveSim_.configureString(tension_, linearDensity_, bMode);
            if (excitePluckMode_) {
                waveSim_.excitePluck(pluckCenter_, 0.05, 0.35);
            } else {
                waveSim_.exciteHarmonic(harmonicN_, 0.35);
            }
        } else if (mode_ == WaveChapterMode::DopplerShockWave) {
            sourcePos_ = {-4.5, 0.0, 0.0};
            detectorPos_ = {2.5, -1.5, 0.0};
            wavefronts_.clear();
            lastEmitTime_ = -1.0;
        }
    }

    void stepPhysics(double dt) override {
        if (mode_ == WaveChapterMode::FVMStringAndPipes) {
            // Scale time slightly so high-speed string vibrations are visually clear
            double scaledDt = dt * timeScale_;
            waveSim_.stepStringFVM(scaledDt);

            if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.005) {
                if (tHist_.size() >= 1500) {
                    tHist_.erase(tHist_.begin());
                    midpointYHist_.erase(midpointYHist_.begin());
                }
                const auto& u = waveSim_.getStringDisplacement();
                int probeIdx = static_cast<int>(probeRatio_ * (u.size() - 1));
                probeIdx = std::clamp(probeIdx, 0, static_cast<int>(u.size()) - 1);
                tHist_.push_back(simTime_);
                midpointYHist_.push_back(u[probeIdx]);
            }
        } else if (mode_ == WaveChapterMode::SoundBeats) {
            if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.002) {
                if (tHist_.size() >= 1500) {
                    tHist_.erase(tHist_.begin());
                    beatWaveHist_.erase(beatWaveHist_.begin());
                    beatEnvPosHist_.erase(beatEnvPosHist_.begin());
                    beatEnvNegHist_.erase(beatEnvNegHist_.begin());
                }
                double w1 = 2.0 * dfsim::Constants::PI * freq1_;
                double w2 = 2.0 * dfsim::Constants::PI * freq2_;
                double y1 = std::cos(w1 * simTime_);
                double y2 = std::cos(w2 * simTime_);
                double env = 2.0 * std::cos(0.5 * std::abs(w1 - w2) * simTime_);

                tHist_.push_back(simTime_);
                beatWaveHist_.push_back(y1 + y2);
                beatEnvPosHist_.push_back(std::abs(env));
                beatEnvNegHist_.push_back(-std::abs(env));
            }
        } else if (mode_ == WaveChapterMode::DopplerShockWave) {
            // Normalized acoustic speed v_sound = 2.0 render units/s
            double vSoundRender = 2.0;
            double vSrcRender   = machSource_ * vSoundRender;
            double vDetRender   = machDetector_ * vSoundRender;

            sourcePos_.x += vSrcRender * dt;
            detectorPos_.x += vDetRender * dt;

            // Wrap source cleanly across viewport when it exits far right
            if (sourcePos_.x > 6.5) {
                sourcePos_.x = -6.5;
                wavefronts_.clear();
                lastEmitTime_ = simTime_;
            }

            if (simTime_ - lastEmitTime_ >= 0.14) {
                lastEmitTime_ = simTime_;
                wavefronts_.push_back({sourcePos_, simTime_});
                if (wavefronts_.size() > 45) {
                    wavefronts_.erase(wavefronts_.begin());
                }
            }

            if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.01) {
                if (tHist_.size() >= 1200) {
                    tHist_.erase(tHist_.begin());
                    dopplerFreqHist_.erase(dopplerFreqHist_.begin());
                }
                bool srcToward = (sourcePos_.x < detectorPos_.x && vSrcRender >= 0.0) ||
                                 (sourcePos_.x > detectorPos_.x && vSrcRender <= 0.0);
                bool detToward = (detectorPos_.x < sourcePos_.x && vDetRender >= 0.0) ||
                                 (detectorPos_.x > sourcePos_.x && vDetRender <= 0.0);

                double fObs = dfsim::WaveAcousticsSimulator::computeDopplerFrequency(
                    emittedFreqHz_, vSoundSI_, std::abs(machDetector_) * vSoundSI_, detToward,
                    std::abs(machSource_) * vSoundSI_, srcToward);

                tHist_.push_back(simTime_);
                dopplerFreqHist_.push_back(std::min(fObs, emittedFreqHz_ * 4.0));
            }
        }
    }

    void onKeyPressed(int glfwKey) override {
        if (mode_ == WaveChapterMode::FVMStringAndPipes && glfwKey == GLFW_KEY_P) {
            waveSim_.excitePluck(pluckCenter_, 0.05, 0.35);
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 14);

        if (mode_ == WaveChapterMode::FVMStringAndPipes) {
            // Map x in [0, 1] to [-4.5, +4.5] in world units, y amplified by 4.0
            const auto& u = waveSim_.getStringDisplacement();
            int n = waveSim_.getNumCells();
            std::vector<dfsim::Vec3d> curvePts;
            curvePts.reserve(n + 2);

            curvePts.push_back({-4.5, 0.0, 0.0});
            for (int i = 0; i < n; ++i) {
                double wx = -4.5 + 9.0 * waveSim_.getCellX(i);
                double wy = 4.0 * u[i];
                curvePts.push_back({wx, wy, 0.0});
            }
            if (pipeModeIdx_ == 0) {
                curvePts.push_back({4.5, 0.0, 0.0}); // Fixed node at right end
            }

            // Left rigid clamp wall
            renderer.drawBox({-4.65, 0.0, 0.0}, {0.15, 1.6, 0.4}, 0.0,
                             {0.25f, 0.55f, 0.25f, 0.45f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);

            // Right boundary: Fixed clamp for Open-Open (Node-Node) vs Open ring for Closed-Open
            if (pipeModeIdx_ == 0) {
                renderer.drawBox({4.65, 0.0, 0.0}, {0.15, 1.6, 0.4}, 0.0,
                                 {0.25f, 0.55f, 0.25f, 0.45f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);
            } else {
                // Vertical guide rod showing free antinode oscillation at x = +4.5
                renderer.drawLine({4.5, -1.6, 0.0}, {4.5, 1.6, 0.0}, {0.85f, 0.85f, 0.35f, 0.8f});
                renderer.drawCircleOrCylinder(curvePts.back(), 0.12, 0.0,
                                              {0.95f, 0.65f, 0.30f, 0.8f}, {1.0f, 0.85f, 0.4f, 1.0f}, is3D);
            }

            // Equilibrium axis & Live FVM wave profile
            renderer.drawLine({-4.5, 0.0, 0.0}, {4.5, 0.0, 0.0}, {0.5f, 0.5f, 0.55f, 0.6f});
            renderer.drawPolyline(curvePts, {0.35f, 0.88f, 0.98f, 1.0f}, false);

            // Sensor probe dot along the string
            int probeIdx = std::clamp(static_cast<int>(probeRatio_ * (n - 1)), 0, n - 1);
            dfsim::Vec3d probePt{-4.5 + 9.0 * waveSim_.getCellX(probeIdx), 4.0 * u[probeIdx], 0.0};
            renderer.drawCircleOrCylinder(probePt, 0.10, 0.0,
                                          {1.0f, 0.35f, 0.35f, 0.9f}, {1.0f, 0.6f, 0.6f, 1.0f}, is3D);

        } else if (mode_ == WaveChapterMode::SoundBeats) {
            // Render spatial snapshot of Wave 1 (top), Wave 2 (middle), and Beat Sum (bottom)
            constexpr int kPts = 260;
            std::vector<dfsim::Vec3d> w1Pts, w2Pts, sumPts, envTop, envBot;
            w1Pts.reserve(kPts); w2Pts.reserve(kPts); sumPts.reserve(kPts);

            double k1 = 0.5 * freq1_;
            double k2 = 0.5 * freq2_;
            double w1 = 2.0 * dfsim::Constants::PI * freq1_;
            double w2 = 2.0 * dfsim::Constants::PI * freq2_;

            for (int i = 0; i < kPts; ++i) {
                double x = -5.0 + (10.0 * i) / (kPts - 1);
                double y1 = 0.55 * std::cos(k1 * x - w1 * simTime_);
                double y2 = 0.55 * std::cos(k2 * x - w2 * simTime_);
                double env = 1.10 * std::cos(0.5 * (k1 - k2) * x - 0.5 * (w1 - w2) * simTime_);

                w1Pts.push_back({x,  2.2 + y1, 0.0});
                w2Pts.push_back({x,  0.7 + y2, 0.0});
                sumPts.push_back({x, -1.4 + (y1 + y2), 0.0});
                envTop.push_back({x, -1.4 + std::abs(env), 0.0});
                envBot.push_back({x, -1.4 - std::abs(env), 0.0});
            }

            renderer.drawPolyline(w1Pts, {0.40f, 0.75f, 1.00f, 0.9f}, false);
            renderer.drawPolyline(w2Pts, {0.40f, 0.95f, 0.65f, 0.9f}, false);
            renderer.drawPolyline(sumPts, {0.95f, 0.85f, 0.35f, 1.0f}, false);
            renderer.drawPolyline(envTop, {0.95f, 0.35f, 0.35f, 0.85f}, false);
            renderer.drawPolyline(envBot, {0.95f, 0.35f, 0.35f, 0.85f}, false);

        } else if (mode_ == WaveChapterMode::DopplerShockWave) {
            double vSoundRender = 2.0;

            // 1. Expanding Spherical Wavefront Rings
            for (const auto& wf : wavefronts_) {
                double r = vSoundRender * (simTime_ - wf.emitTime);
                if (r > 0.02 && r < 14.0) {
                    float alpha = static_cast<float>(std::max(0.12, 1.0 - r / 12.0));
                    renderer.drawCircleOrCylinder(wf.emitPos, r, 0.0,
                                                  {0.35f, 0.75f, 0.95f, 0.02f},
                                                  {0.35f, 0.80f, 0.98f, alpha}, false);
                }
            }

            // 2. Supersonic Mach Cone Shock Wave Lines when Mach > 1.0
            if (machSource_ > 1.0) {
                double theta = dfsim::WaveAcousticsSimulator::computeMachConeHalfAngleRad(1.0, machSource_);
                double coneLen = 9.0;
                dfsim::Vec3d upperEdge{
                    sourcePos_.x - coneLen * std::cos(theta),
                    sourcePos_.y + coneLen * std::sin(theta),
                    0.0
                };
                dfsim::Vec3d lowerEdge{
                    sourcePos_.x - coneLen * std::cos(theta),
                    sourcePos_.y - coneLen * std::sin(theta),
                    0.0
                };
                renderer.drawLine(sourcePos_, upperEdge, {1.0f, 0.30f, 0.30f, 1.0f});
                renderer.drawLine(sourcePos_, lowerEdge, {1.0f, 0.30f, 0.30f, 1.0f});
            }

            // 3. Moving Source (Red/Orange) & Moving Detector (Green)
            renderer.drawCircleOrCylinder(sourcePos_, 0.22, 0.0,
                                          {0.95f, 0.35f, 0.30f, 0.85f}, {1.0f, 0.6f, 0.5f, 1.0f}, is3D);
            renderer.drawArrow(sourcePos_, sourcePos_ + dfsim::Vec3d(machSource_ * 1.2, 0.0, 0.0),
                               {1.0f, 0.55f, 0.25f, 1.0f}, 0.18);

            renderer.drawCircleOrCylinder(detectorPos_, 0.22, 0.0,
                                          {0.30f, 0.85f, 0.45f, 0.85f}, {0.6f, 1.0f, 0.7f, 1.0f}, is3D);
            renderer.drawArrow(detectorPos_, detectorPos_ + dfsim::Vec3d(machDetector_ * 1.2, 0.0, 0.0),
                               {0.45f, 0.95f, 0.55f, 1.0f}, 0.18);
        }
    }

    void renderTelemetryHUD() override {
        if (mode_ == WaveChapterMode::FVMStringAndPipes) {
            double v = waveSim_.getStringWaveSpeed();
            double f1 = waveSim_.getHarmonicFrequency(1);
            double fn = waveSim_.getHarmonicFrequency(harmonicN_);
            ImGui::Text("Press P to pluck string | Space to Pause | Tab for 2D/3D");
            ImGui::Text("Wave Speed v = sqrt(tau / mu) = %.2f m/s", v);
            ImGui::Text("Fundamental f_1 = %.2f Hz | Selected Mode (%d) f = %.2f Hz", f1, harmonicN_, fn);
        } else if (mode_ == WaveChapterMode::SoundBeats) {
            double fBeat = dfsim::WaveAcousticsSimulator::computeBeatFrequency(freq1_, freq2_);
            double fAvg = 0.5 * (freq1_ + freq2_);
            ImGui::Text("Frequency f_1 = %.2f Hz | Frequency f_2 = %.2f Hz", freq1_, freq2_);
            ImGui::Text("Carrier f_avg = %.2f Hz | Beat Frequency f_beat = |f_1 - f_2| = %.2f Hz", fAvg, fBeat);
            double betaDb = dfsim::WaveAcousticsSimulator::computeDecibelLevel(soundIntensity_);
            ImGui::Text("Reference Sound Intensity I = %.2e W/m^2 -> Sound Level beta = %.1f dB",
                        soundIntensity_, betaDb);
        } else {
            double vSrcSI = machSource_ * vSoundSI_;
            double vDetSI = machDetector_ * vSoundSI_;
            bool srcToward = (sourcePos_.x < detectorPos_.x && machSource_ >= 0.0) ||
                             (sourcePos_.x > detectorPos_.x && machSource_ <= 0.0);
            bool detToward = (detectorPos_.x < sourcePos_.x && machDetector_ >= 0.0) ||
                             (detectorPos_.x > sourcePos_.x && machDetector_ <= 0.0);
            double fObs = dfsim::WaveAcousticsSimulator::computeDopplerFrequency(
                emittedFreqHz_, vSoundSI_, std::abs(vDetSI), detToward, std::abs(vSrcSI), srcToward);

            ImGui::Text("Source Speed v_S = %.1f m/s (Mach %.2f) | Detector Speed v_D = %.1f m/s",
                        vSrcSI, machSource_, vDetSI);
            ImGui::Text("Emitted f = %.1f Hz -> Detected f' = %.1f Hz (%s)",
                        emittedFreqHz_, fObs, srcToward ? "Approaching" : "Receding");
            if (machSource_ > 1.0) {
                double thetaDeg = dfsim::radToDeg(
                    dfsim::WaveAcousticsSimulator::computeMachConeHalfAngleRad(vSoundSI_, vSrcSI));
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f),
                                   "SUPERSONIC SHOCK WAVE: Mach Cone Half-Angle theta = %.2f deg", thetaDeg);
            }
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int curMode = static_cast<int>(mode_);
        if (ImGui::Combo("Wave & Sound Topic", &curMode,
                         "FVM String & Organ Pipe Harmonics\0Sound Beats & Decibel Level\0Doppler Effect & Supersonic Mach Cone\0")) {
            mode_ = static_cast<WaveChapterMode>(curMode);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        if (mode_ == WaveChapterMode::FVMStringAndPipes) {
            bool reconfig = false;
            float tau = static_cast<float>(tension_);
            float muG = static_cast<float>(linearDensity_ * 1000.0); // g/m
            float tSc = static_cast<float>(timeScale_);
            float prb = static_cast<float>(probeRatio_);

            if (ImGui::Combo("Boundary Condition", &pipeModeIdx_,
                             "Fixed-Fixed / Open-Open (All Harmonics n=1,2,3...)\0Fixed-Free / Closed-Open (Odd Harmonics n=1,3,5...)\0")) {
                reconfig = true;
            }
            if (ImGui::SliderFloat("String Tension tau (N)", &tau, 10.0f, 500.0f, "%.1f N")) {
                tension_ = static_cast<double>(tau);
                reconfig = true;
            }
            if (ImGui::SliderFloat("Linear Density mu (g/m)", &muG, 0.2f, 20.0f, "%.2f g/m")) {
                linearDensity_ = static_cast<double>(muG) * 1e-3;
                reconfig = true;
            }
            if (ImGui::SliderInt("Harmonic Mode Index", &harmonicN_, 1, 6)) {
                excitePluckMode_ = false;
                reconfig = true;
            }
            if (ImGui::Button("Excite Standing Harmonic")) {
                excitePluckMode_ = false;
                resetSimTime();
                reset();
            }
            ImGui::SameLine();
            if (ImGui::Button("Excite Gaussian Pluck (P)")) {
                excitePluckMode_ = true;
                resetSimTime();
                reset();
            }
            ImGui::SliderFloat("Sensor Probe Position x/L", &prb, 0.05f, 0.95f, "%.2f");
            probeRatio_ = static_cast<double>(prb);

            ImGui::SliderFloat("Slow-Motion Time Scale", &tSc, 0.002f, 0.05f, "%.4f x");
            timeScale_ = static_cast<double>(tSc);

            if (reconfig) {
                resetSimTime();
                reset();
            }
        } else if (mode_ == WaveChapterMode::SoundBeats) {
            float f1 = static_cast<float>(freq1_);
            float f2 = static_cast<float>(freq2_);
            float logI = static_cast<float>(std::log10(soundIntensity_));

            if (ImGui::SliderFloat("Wave 1 Frequency f_1 (Hz)", &f1, 2.0f, 25.0f, "%.2f Hz")) {
                freq1_ = static_cast<double>(f1);
            }
            if (ImGui::SliderFloat("Wave 2 Frequency f_2 (Hz)", &f2, 2.0f, 25.0f, "%.2f Hz")) {
                freq2_ = static_cast<double>(f2);
            }
            if (ImGui::SliderFloat("Sound Intensity log10(I)", &logI, -12.0f, 0.0f, "10^%.1f W/m^2")) {
                soundIntensity_ = std::pow(10.0, static_cast<double>(logI));
            }
        } else if (mode_ == WaveChapterMode::DopplerShockWave) {
            float mSrc = static_cast<float>(machSource_);
            float mDet = static_cast<float>(machDetector_);
            float fEm  = static_cast<float>(emittedFreqHz_);

            if (ImGui::SliderFloat("Source Mach Number (v_S / v)", &mSrc, -1.5f, 2.5f, "Mach %.2f")) {
                machSource_ = static_cast<double>(mSrc);
            }
            if (ImGui::SliderFloat("Detector Mach Number (v_D / v)", &mDet, -0.8f, 0.8f, "Mach %.2f")) {
                machDetector_ = static_cast<double>(mDet);
            }
            if (ImGui::SliderFloat("Emitted Frequency f (Hz)", &fEm, 200.0f, 2000.0f, "%.0f Hz")) {
                emittedFreqHz_ = static_cast<double>(fEm);
            }
            if (ImGui::Button("Subsonic Ambulance (Mach 0.15)")) {
                machSource_ = 0.15;
                resetSimTime();
                reset();
            }
            ImGui::SameLine();
            if (ImGui::Button("Supersonic Jet (Mach 1.80)")) {
                machSource_ = 1.80;
                resetSimTime();
                reset();
            }
        }
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream live wave & acoustic plots...");
            return;
        }

        if (mode_ == WaveChapterMode::FVMStringAndPipes) {
            if (ImPlot::BeginPlot("Sensor Displacement y(x_probe, t) vs Time", ImVec2(-1, 195))) {
                ImPlot::SetupAxes("Simulation Time (s)", "Transverse Displacement y (m)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("y(x_probe, t)", tHist_.data(), midpointYHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }

            // Spatial FFT / Harmonic Frequency Spectrum Bar Chart
            std::vector<double> harmIndices = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0};
            std::vector<double> harmFreqs(6);
            for (int n = 1; n <= 6; ++n) {
                harmFreqs[n - 1] = waveSim_.getHarmonicFrequency(n);
            }
            if (ImPlot::BeginPlot("Allowed Resonant Harmonics f_n (Hz)", ImVec2(-1, 195))) {
                ImPlot::SetupAxes("Harmonic Index n", "Frequency f_n (Hz)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotBars("f_n (Hz)", harmIndices.data(), harmFreqs.data(), 6, 0.5);
                ImPlot::EndPlot();
            }

        } else if (mode_ == WaveChapterMode::SoundBeats) {
            if (ImPlot::BeginPlot("Superposition Beats s(t) & Amplitude Envelope", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Time t (s)", "Displacement s(t)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("Resultant s1 + s2", tHist_.data(), beatWaveHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::PlotLine("+Envelope", tHist_.data(), beatEnvPosHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::PlotLine("-Envelope", tHist_.data(), beatEnvNegHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }
        } else if (mode_ == WaveChapterMode::DopplerShockWave) {
            if (ImPlot::BeginPlot("Detected Doppler Frequency f'(t) as Source Passes Detector", ImVec2(-1, 380))) {
                ImPlot::SetupAxes("Time t (s)", "Observed Frequency f' (Hz)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
                ImPlot::PlotLine("f'(t) (Hz)", tHist_.data(), dopplerFreqHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.0, 4.2);
    }

private:
    WaveChapterMode mode_ = WaveChapterMode::FVMStringAndPipes;
    dfsim::WaveAcousticsSimulator waveSim_;

    // String & Pipe parameters
    double tension_       = 100.0;
    double linearDensity_ = 0.002;
    int pipeModeIdx_      = 0;
    int harmonicN_        = 2;
    bool excitePluckMode_ = false;
    double pluckCenter_   = 0.25;
    double probeRatio_    = 0.25;
    double timeScale_     = 0.008;

    // Beats & Decibel parameters
    double freq1_          = 10.0;
    double freq2_          = 11.5;
    double soundIntensity_ = 1.0e-6; // 60 dB normal conversation

    // Doppler & Shock Wave parameters
    double vSoundSI_      = 343.0;
    double emittedFreqHz_ = 800.0;
    double machSource_    = 0.40;
    double machDetector_  = 0.0;
    dfsim::Vec3d sourcePos_{-4.5, 0.0, 0.0};
    dfsim::Vec3d detectorPos_{2.5, -1.5, 0.0};
    double lastEmitTime_ = -1.0;
    std::vector<WavefrontRing> wavefronts_;

    // ImPlot buffers
    std::vector<double> tHist_;
    std::vector<double> midpointYHist_;
    std::vector<double> beatWaveHist_;
    std::vector<double> beatEnvPosHist_;
    std::vector<double> beatEnvNegHist_;
    std::vector<double> dopplerFreqHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::WavesSoundChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
