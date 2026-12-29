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

enum class RigidShapeType {
    HoopAxis = 0,           // I = M R^2
    AnnularCylinder = 1,    // I = 1/2 M (R1^2 + R2^2)
    SolidCylinderAxis = 2,  // I = 1/2 M R^2
    SolidCylinderDiam = 3,  // I = 1/4 M R^2 + 1/12 M L^2
    ThinRodCenter = 4,      // I = 1/12 M L^2
    ThinRodEnd = 5,         // I = 1/3 M L^2
    SolidSphere = 6,        // I = 2/5 M R^2
    SphericalShell = 7,     // I = 2/3 M R^2
    HoopDiameter = 8,       // I = 1/2 M R^2
    RectangularSlab = 9     // I = 1/12 M (a^2 + b^2)
};

enum class MotionMode {
    FixedAxisTorque = 0,    // Tau = I * alpha, L = I * omega
    RollingIncline = 1      // Side-by-side rolling without slipping race on incline
};

class TorqueAngularMomentumChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter IX (Halliday Ch. 10 & 11): Torque, Inertia & Rolling Race";
    }

    std::string getChapterHeading() const override {
        return "Rotational Dynamics : Moment of Inertia Table, Torque & Side-by-Side Rolling Race";
    }

    void reset() override {
        tHist_.clear();
        omegaAHist_.clear();
        omegaBHist_.clear();
        angMomAHist_.clear();
        angMomBHist_.clear();
        sRampAHist_.clear();
        sRampBHist_.clear();

        thetaRadA_ = 0.0;
        omegaA_    = omega0_;
        sRampA_    = 0.0;
        vCmA_      = 0.0;

        thetaRadB_ = 0.0;
        omegaB_    = 0.0;
        sRampB_    = 0.0;
        vCmB_      = 0.0;
    }

    void stepPhysics(double dt) override {
        const int subSteps = 6;
        const double subDt = dt / subSteps;

        double IA = computeMomentOfInertia(shapeA_);
        double IB = computeMomentOfInertia(shapeB_);
        double R  = std::max(0.05, radiusR_);

        for (int s = 0; s < subSteps; ++s) {
            if (motionMode_ == MotionMode::FixedAxisTorque) {
                double netTorque = appliedTorque_ - rotDamping_ * omegaA_;
                double alpha = netTorque / std::max(1e-5, IA);
                omegaA_    += alpha * subDt;
                thetaRadA_ += omegaA_ * subDt;
            } else {
                // Rolling without slipping down incline: a_cm = g sin(theta) / (1 + I / (M R^2))
                double incRad = dfsim::degToRad(inclineDeg_);
                double gSin = gravity_ * std::sin(incRad);

                double betaA = IA / (mass_ * R * R);
                double aCmA  = gSin / (1.0 + betaA) - rotDamping_ * vCmA_;
                vCmA_      += aCmA * subDt;
                sRampA_    += vCmA_ * subDt;
                omegaA_     = vCmA_ / R;
                thetaRadA_ += omegaA_ * subDt;

                double betaB = IB / (mass_ * R * R);
                double aCmB  = gSin / (1.0 + betaB) - rotDamping_ * vCmB_;
                vCmB_      += aCmB * subDt;
                sRampB_    += vCmB_ * subDt;
                omegaB_     = vCmB_ / R;
                thetaRadB_ += omegaB_ * subDt;

                // Restart race together once the faster body reaches the end of the 8.5 m ramp
                if (sRampA_ > 8.5 || sRampB_ > 8.5) {
                    sRampA_ = 0.0; vCmA_ = 0.0; omegaA_ = 0.0;
                    sRampB_ = 0.0; vCmB_ = 0.0; omegaB_ = 0.0;
                }
            }
        }

        // Record ImPlot telemetry at ~100 Hz
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.01) {
            if (tHist_.size() >= 1500) {
                tHist_.erase(tHist_.begin());
                omegaAHist_.erase(omegaAHist_.begin());
                omegaBHist_.erase(omegaBHist_.begin());
                angMomAHist_.erase(angMomAHist_.begin());
                angMomBHist_.erase(angMomBHist_.begin());
                sRampAHist_.erase(sRampAHist_.begin());
                sRampBHist_.erase(sRampBHist_.begin());
            }

            tHist_.push_back(simTime_);
            omegaAHist_.push_back(omegaA_);
            omegaBHist_.push_back(omegaB_);
            angMomAHist_.push_back(IA * omegaA_);
            angMomBHist_.push_back(IB * omegaB_);
            sRampAHist_.push_back(sRampA_);
            sRampBHist_.push_back(sRampB_);
        }
    }

    void onKeyPressed(int glfwKey) override {
        if (motionMode_ == MotionMode::FixedAxisTorque) {
            if (glfwKey == GLFW_KEY_D) omegaA_ += 2.0;
            if (glfwKey == GLFW_KEY_A) omegaA_ -= 2.0;
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        if (motionMode_ == MotionMode::FixedAxisTorque) {
            renderFixedAxisBody(renderer, is3D);
        } else {
            renderRollingRace(renderer, is3D);
        }
    }

    void renderTelemetryHUD() override {
        double IA = computeMomentOfInertia(shapeA_);
        ImGui::Text("Press Tab to toggle 2D/3D | Space to Pause | T to Reset | A/D for Impulse");

        if (motionMode_ == MotionMode::FixedAxisTorque) {
            double LA = IA * omegaA_;
            double netTau = appliedTorque_ - rotDamping_ * omegaA_;
            double alpha = netTau / std::max(1e-5, IA);
            ImGui::Text("Body: %s (%s) | Inertia I = %.4f kg*m^2",
                        getShapeName(shapeA_), getInertiaFormula(shapeA_), IA);
            ImGui::Text("Angular Speed omega = %+.3f rad/s (%.2f rev/s) | alpha = %+.3f rad/s^2",
                        omegaA_, omegaA_ / (2.0 * dfsim::Constants::PI), alpha);
            ImGui::Text("Net Torque tau = %+.3f N*m | Angular Momentum L = %+.4f kg*m^2/s | K_rot = %.3f J",
                        netTau, LA, 0.5 * IA * omegaA_ * omegaA_);
        } else {
            double IB = computeMomentOfInertia(shapeB_);
            ImGui::Text("[Body A - Violet] %s (%s): I_A = %.3f kg*m^2 | v_A = %.2f m/s | omega_A = %.2f rad/s | s_A = %.2f m",
                        getShapeName(shapeA_), getInertiaFormula(shapeA_), IA, vCmA_, omegaA_, sRampA_);
            ImGui::Text("[Body B - Orange] %s (%s): I_B = %.3f kg*m^2 | v_B = %.2f m/s | omega_B = %.2f rad/s | s_B = %.2f m",
                        getShapeName(shapeB_), getInertiaFormula(shapeB_), IB, vCmB_, omegaB_, sRampB_);
        }
    }

    void renderControlsWindow(Camera& camera) override {
        int mIdx = static_cast<int>(motionMode_);
        if (ImGui::Combo("Simulation Mode", &mIdx,
                         "Fixed-Axis Rotation (Torque tau = I*alpha)\0Side-by-Side Rolling Race on Incline\0")) {
            motionMode_ = static_cast<MotionMode>(mIdx);
            if (motionMode_ == MotionMode::RollingIncline) {
                if (!isRollableShape(shapeA_)) shapeA_ = RigidShapeType::SolidSphere;
                if (!isRollableShape(shapeB_)) shapeB_ = RigidShapeType::HoopAxis;
            }
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        if (motionMode_ == MotionMode::FixedAxisTorque) {
            int sIdx = static_cast<int>(shapeA_);
            const char* allShapeItems =
                "1. Hoop about Cylinder Axis (I = MR^2)\0"
                "2. Annular Cylinder / Ring (I = 1/2 M(R1^2 + R2^2))\0"
                "3. Solid Cylinder / Disk Axis (I = 1/2 MR^2)\0"
                "4. Solid Cylinder Central Diameter (I = 1/4 MR^2 + 1/12 ML^2)\0"
                "5. Thin Rod about Center (I = 1/12 ML^2)\0"
                "6. Thin Rod about One End (I = 1/3 ML^2)\0"
                "7. Solid Sphere (I = 2/5 MR^2)\0"
                "8. Thin Spherical Shell (I = 2/3 MR^2)\0"
                "9. Hoop about Any Diameter (I = 1/2 MR^2)\0"
                "10. Rectangular Slab Center Axis (I = 1/12 M(a^2 + b^2))\0";

            if (ImGui::Combo("Rigid Body Geometry", &sIdx, allShapeItems)) {
                shapeA_ = static_cast<RigidShapeType>(sIdx);
                resetSimTime();
                reset();
            }
        } else {
            // Side-by-Side Rolling Race Selectors
            const char* rollItems =
                "Solid Sphere (I = 2/5 MR^2)\0"
                "Solid Cylinder / Disk (I = 1/2 MR^2)\0"
                "Thin Spherical Shell (I = 2/3 MR^2)\0"
                "Annular Cylinder / Ring (I = 1/2 M(R1^2 + R2^2))\0"
                "Hoop / Thin Ring (I = MR^2)\0";

            int idxA = shapeToRollComboIdx(shapeA_);
            int idxB = shapeToRollComboIdx(shapeB_);
            if (ImGui::Combo("Rolling Body A (Violet)", &idxA, rollItems)) {
                shapeA_ = rollComboIdxToShape(idxA);
                resetSimTime();
                reset();
            }
            if (ImGui::Combo("Rolling Body B (Orange)", &idxB, rollItems)) {
                shapeB_ = rollComboIdxToShape(idxB);
                resetSimTime();
                reset();
            }
        }

        ImGui::Separator();
        float m = static_cast<float>(mass_);
        float r = static_cast<float>(radiusR_);
        float rIn = static_cast<float>(innerRadiusR1_);
        float len = static_cast<float>(lengthL_);
        float slabB = static_cast<float>(slabWidthB_);

        if (ImGui::SliderFloat("Mass M (kg)", &m, 0.5f, 25.0f, "%.2f kg")) mass_ = m;

        bool needsAnnular = (shapeA_ == RigidShapeType::AnnularCylinder) ||
                            (motionMode_ == MotionMode::RollingIncline && shapeB_ == RigidShapeType::AnnularCylinder);

        if (motionMode_ == MotionMode::FixedAxisTorque &&
            (shapeA_ == RigidShapeType::ThinRodCenter || shapeA_ == RigidShapeType::ThinRodEnd)) {
            if (ImGui::SliderFloat("Rod Length L (m)", &len, 0.6f, 3.6f, "%.2f m")) lengthL_ = len;
        } else if (motionMode_ == MotionMode::FixedAxisTorque && shapeA_ == RigidShapeType::RectangularSlab) {
            if (ImGui::SliderFloat("Slab Length a (m)", &len, 0.5f, 3.2f, "%.2f m")) lengthL_ = len;
            if (ImGui::SliderFloat("Slab Width b (m)", &slabB, 0.5f, 3.2f, "%.2f m")) slabWidthB_ = slabB;
        } else {
            if (ImGui::SliderFloat("Outer Radius R (m)", &r, 0.25f, 1.50f, "%.2f m")) {
                radiusR_ = std::max<double>(r, innerRadiusR1_ + 0.05);
            }
            if (needsAnnular) {
                if (ImGui::SliderFloat("Inner Radius R_1 (m)", &rIn, 0.10f, 1.20f, "%.2f m")) {
                    innerRadiusR1_ = std::min<double>(rIn, radiusR_ - 0.05);
                }
            }
            if (motionMode_ == MotionMode::FixedAxisTorque &&
                (shapeA_ == RigidShapeType::SolidCylinderAxis || shapeA_ == RigidShapeType::SolidCylinderDiam)) {
                if (ImGui::SliderFloat("Cylinder Length L (m)", &len, 0.4f, 3.2f, "%.2f m")) lengthL_ = len;
            }
        }

        ImGui::Separator();
        if (motionMode_ == MotionMode::FixedAxisTorque) {
            float tau = static_cast<float>(appliedTorque_);
            float dmp = static_cast<float>(rotDamping_);
            float w0  = static_cast<float>(omega0_);
            if (ImGui::SliderFloat("Applied Torque tau (N*m)", &tau, -25.0f, 25.0f, "%.2f N*m")) appliedTorque_ = tau;
            if (ImGui::SliderFloat("Rotational Drag b_rot", &dmp, 0.0f, 3.0f, "%.3f")) rotDamping_ = dmp;
            if (ImGui::SliderFloat("Initial omega_0 (rad/s)", &w0, -12.0f, 12.0f, "%.2f rad/s")) omega0_ = w0;
            if (ImGui::Button("Zero Torque (Conserve L)")) {
                appliedTorque_ = 0.0;
                rotDamping_ = 0.0;
            }
        } else {
            float inc = static_cast<float>(inclineDeg_);
            float g   = static_cast<float>(gravity_);
            if (ImGui::SliderFloat("Incline Angle theta (deg)", &inc, 5.0f, 45.0f, "%.1f deg")) inclineDeg_ = inc;
            if (ImGui::SliderFloat("Gravity g (m/s^2)", &g, 1.0f, 25.0f, "%.2f m/s^2")) gravity_ = g;
            ImGui::TextDisabled("Tip: Switch to 3D View (Tab) to see both lanes side-by-side!");
        }
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream rotational dynamics plots...");
            return;
        }

        int nPts = static_cast<int>(tHist_.size());

        // 1. Angular Speed omega(t) [and Body B comparison in Rolling Race mode]
        if (ImPlot::BeginPlot("Angular Speed omega(t) [rad/s]", ImVec2(-1, 205))) {
            ImPlot::SetupAxes("Time t (s)", "Angular Speed omega (rad/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

            ImPlotSpec wASpec;
            wASpec.LineColor = ImVec4(0.68f, 0.45f, 0.98f, 1.0f);
            wASpec.LineWeight = 2.0f;
            ImPlot::PlotLine(motionMode_ == MotionMode::RollingIncline ? "Body A omega_A(t)" : "Angular Speed omega(t)",
                             tHist_.data(), omegaAHist_.data(), nPts, wASpec);

            if (motionMode_ == MotionMode::RollingIncline) {
                ImPlotSpec wBSpec;
                wBSpec.LineColor = ImVec4(0.98f, 0.55f, 0.25f, 1.0f);
                wBSpec.LineWeight = 2.0f;
                ImPlot::PlotLine("Body B omega_B(t)", tHist_.data(), omegaBHist_.data(), nPts, wBSpec);
            }

            ImPlot::EndPlot();
        }

        // 2. Angular Momentum L(t) or Ramp Distance s(t) Comparison
        if (motionMode_ == MotionMode::FixedAxisTorque) {
            if (ImPlot::BeginPlot("Angular Momentum L(t) = I * omega(t)", ImVec2(-1, 205))) {
                ImPlot::SetupAxes("Time t (s)", "L (kg*m^2/s)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

                ImPlotSpec lSpec;
                lSpec.LineColor = ImVec4(0.30f, 0.88f, 0.98f, 1.0f);
                lSpec.LineWeight = 2.0f;
                ImPlot::PlotLine("Angular Momentum L(t)", tHist_.data(), angMomAHist_.data(), nPts, lSpec);

                ImPlot::EndPlot();
            }
        } else {
            if (ImPlot::BeginPlot("Race Position Along Incline s(t) [m]", ImVec2(-1, 205))) {
                ImPlot::SetupAxes("Time t (s)", "Distance s (m)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

                ImPlotSpec sASpec;
                sASpec.LineColor = ImVec4(0.68f, 0.45f, 0.98f, 1.0f);
                sASpec.LineWeight = 2.0f;
                ImPlot::PlotLine("Body A Distance s_A(t)", tHist_.data(), sRampAHist_.data(), nPts, sASpec);

                ImPlotSpec sBSpec;
                sBSpec.LineColor = ImVec4(0.98f, 0.55f, 0.25f, 1.0f);
                sBSpec.LineWeight = 2.0f;
                ImPlot::PlotLine("Body B Distance s_B(t)", tHist_.data(), sRampBHist_.data(), nPts, sBSpec);

                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        if (motionMode_ == MotionMode::FixedAxisTorque) {
            camera.reset3D({0.0, 0.0, 0.0}, 4.5, 32.0, 22.0);
        } else {
            camera.reset3D({0.0, 0.4, 0.0}, 6.2, 28.0, 20.0);
        }
    }

private:
    static bool isRollableShape(RigidShapeType s) {
        return s == RigidShapeType::HoopAxis ||
               s == RigidShapeType::AnnularCylinder ||
               s == RigidShapeType::SolidCylinderAxis ||
               s == RigidShapeType::SolidSphere ||
               s == RigidShapeType::SphericalShell;
    }

    static int shapeToRollComboIdx(RigidShapeType s) {
        switch (s) {
            case RigidShapeType::SolidSphere:       return 0;
            case RigidShapeType::SolidCylinderAxis: return 1;
            case RigidShapeType::SphericalShell:    return 2;
            case RigidShapeType::AnnularCylinder:   return 3;
            case RigidShapeType::HoopAxis:          return 4;
            default:                                return 0;
        }
    }

    static RigidShapeType rollComboIdxToShape(int idx) {
        switch (idx) {
            case 0: return RigidShapeType::SolidSphere;
            case 1: return RigidShapeType::SolidCylinderAxis;
            case 2: return RigidShapeType::SphericalShell;
            case 3: return RigidShapeType::AnnularCylinder;
            case 4: return RigidShapeType::HoopAxis;
            default: return RigidShapeType::SolidSphere;
        }
    }

    double computeMomentOfInertia(RigidShapeType shape) const {
        double M = mass_;
        double R = radiusR_;
        double R1 = innerRadiusR1_;
        double L = lengthL_;
        double b = slabWidthB_;

        switch (shape) {
            case RigidShapeType::HoopAxis:          return M * R * R;
            case RigidShapeType::AnnularCylinder:   return 0.5 * M * (R1 * R1 + R * R);
            case RigidShapeType::SolidCylinderAxis: return 0.5 * M * R * R;
            case RigidShapeType::SolidCylinderDiam: return 0.25 * M * R * R + (1.0 / 12.0) * M * L * L;
            case RigidShapeType::ThinRodCenter:     return (1.0 / 12.0) * M * L * L;
            case RigidShapeType::ThinRodEnd:        return (1.0 / 3.0) * M * L * L;
            case RigidShapeType::SolidSphere:       return (2.0 / 5.0) * M * R * R;
            case RigidShapeType::SphericalShell:    return (2.0 / 3.0) * M * R * R;
            case RigidShapeType::HoopDiameter:      return 0.5 * M * R * R;
            case RigidShapeType::RectangularSlab:   return (1.0 / 12.0) * M * (L * L + b * b);
        }
        return 0.5 * M * R * R;
    }

    const char* getShapeName(RigidShapeType shape) const {
        switch (shape) {
            case RigidShapeType::HoopAxis:          return "Hoop";
            case RigidShapeType::AnnularCylinder:   return "Annular Cylinder";
            case RigidShapeType::SolidCylinderAxis: return "Solid Cylinder";
            case RigidShapeType::SolidCylinderDiam: return "Cylinder (Diameter)";
            case RigidShapeType::ThinRodCenter:     return "Thin Rod (Center)";
            case RigidShapeType::ThinRodEnd:        return "Thin Rod (End)";
            case RigidShapeType::SolidSphere:       return "Solid Sphere";
            case RigidShapeType::SphericalShell:    return "Spherical Shell";
            case RigidShapeType::HoopDiameter:      return "Hoop (Diameter)";
            case RigidShapeType::RectangularSlab:   return "Rectangular Slab";
        }
        return "Rigid Body";
    }

    const char* getInertiaFormula(RigidShapeType shape) const {
        switch (shape) {
            case RigidShapeType::HoopAxis:          return "I = MR^2";
            case RigidShapeType::AnnularCylinder:   return "I = 1/2 M(R1^2+R2^2)";
            case RigidShapeType::SolidCylinderAxis: return "I = 1/2 MR^2";
            case RigidShapeType::SolidCylinderDiam: return "I = 1/4 MR^2 + 1/12 ML^2";
            case RigidShapeType::ThinRodCenter:     return "I = 1/12 ML^2";
            case RigidShapeType::ThinRodEnd:        return "I = 1/3 ML^2";
            case RigidShapeType::SolidSphere:       return "I = 2/5 MR^2";
            case RigidShapeType::SphericalShell:    return "I = 2/3 MR^2";
            case RigidShapeType::HoopDiameter:      return "I = 1/2 MR^2";
            case RigidShapeType::RectangularSlab:   return "I = 1/12 M(a^2+b^2)";
        }
        return "I = c MR^2";
    }

    void drawRingWireframe(Renderer& renderer, const dfsim::Vec3d& center, double rIn, double rOut,
                           double angleRad, const Color4& col, bool is3D) const {
        constexpr int kSegs = 40;
        double hz = is3D ? 0.22 : 0.0;
        std::vector<dfsim::Vec3d> outF, outB, inF, inB;
        for (int i = 0; i < kSegs; ++i) {
            double a = angleRad + (2.0 * dfsim::Constants::PI * i) / kSegs;
            double ca = std::cos(a), sa = std::sin(a);
            outF.push_back({center.x + rOut * ca, center.y + rOut * sa, center.z + hz});
            if (is3D) outB.push_back({center.x + rOut * ca, center.y + rOut * sa, center.z - hz});
            if (rIn > 0.02) {
                inF.push_back({center.x + rIn * ca, center.y + rIn * sa, center.z + hz});
                if (is3D) inB.push_back({center.x + rIn * ca, center.y + rIn * sa, center.z - hz});
            }
        }
        renderer.drawPolyline(outF, col, true);
        if (is3D) renderer.drawPolyline(outB, col, true);
        if (rIn > 0.02) {
            renderer.drawPolyline(inF, col, true);
            if (is3D) inB.push_back({center.x + rIn * std::cos(angleRad), center.y + rIn * std::sin(angleRad), center.z - hz});
            if (is3D) renderer.drawPolyline(inB, col, true);
        }
        dfsim::Vec3d spokeStart{center.x + rIn * std::cos(angleRad), center.y + rIn * std::sin(angleRad), center.z + hz};
        dfsim::Vec3d spokeEnd{center.x + rOut * std::cos(angleRad), center.y + rOut * std::sin(angleRad), center.z + hz};
        renderer.drawLine(spokeStart, spokeEnd, {1.0f, 0.90f, 0.30f, 1.0f});
    }

    void drawRollingBodySingle(Renderer& renderer, RigidShapeType shape, const dfsim::Vec3d& pos,
                               double R, double rollAngle, const Color4& fillCol,
                               const Color4& edgeCol, bool is3D) const {
        if (shape == RigidShapeType::HoopAxis) {
            drawRingWireframe(renderer, pos, R * 0.85, R, rollAngle, edgeCol, is3D);
        } else if (shape == RigidShapeType::AnnularCylinder) {
            drawRingWireframe(renderer, pos, innerRadiusR1_, R, rollAngle, edgeCol, is3D);
        } else if (shape == RigidShapeType::SphericalShell) {
            drawRingWireframe(renderer, pos, R * 0.92, R, rollAngle, edgeCol, is3D);
        } else if (shape == RigidShapeType::SolidSphere && is3D) {
            renderer.drawSphere3D(pos, R, fillCol);
            drawRingWireframe(renderer, pos, 0.0, R, rollAngle, edgeCol, false);
        } else {
            renderer.drawCircleOrCylinder(pos, R, rollAngle, fillCol, edgeCol, is3D);
        }
    }

    void renderFixedAxisBody(Renderer& renderer, bool is3D) const {
        dfsim::Vec3d center{0.0, 0.4, 0.0};
        Color4 fillCol{0.58f, 0.42f, 0.78f, 0.55f};
        Color4 edgeCol{0.82f, 0.68f, 0.98f, 1.0f};
        Color4 axisCol{0.35f, 0.95f, 0.45f, 1.0f};

        double R = radiusR_;
        double L = lengthL_;

        switch (shapeA_) {
            case RigidShapeType::HoopAxis:
                drawRingWireframe(renderer, center, R * 0.86, R, thetaRadA_, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;
            case RigidShapeType::AnnularCylinder:
                drawRingWireframe(renderer, center, innerRadiusR1_, R, thetaRadA_, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;
            case RigidShapeType::SolidCylinderAxis:
                renderer.drawCircleOrCylinder(center, R, thetaRadA_, fillCol, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;
            case RigidShapeType::SolidCylinderDiam:
                renderer.drawBox(center, {0.5 * L, R, R}, thetaRadA_, fillCol, edgeCol, is3D);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;
            case RigidShapeType::ThinRodCenter:
                renderer.drawBox(center, {0.5 * L, 0.08, 0.08}, thetaRadA_, fillCol, edgeCol, is3D);
                renderer.drawCircleOrCylinder(center, 0.07, 0.0, axisCol, axisCol, is3D);
                renderer.drawLine({0.0, -1.4, 0.0}, {0.0, 2.2, 0.0}, axisCol);
                break;
            case RigidShapeType::ThinRodEnd: {
                dfsim::Vec3d rodMid{
                    center.x + 0.5 * L * std::cos(thetaRadA_),
                    center.y + 0.5 * L * std::sin(thetaRadA_),
                    0.0
                };
                renderer.drawBox(rodMid, {0.5 * L, 0.08, 0.08}, thetaRadA_, fillCol, edgeCol, is3D);
                renderer.drawCircleOrCylinder(center, 0.08, 0.0, axisCol, axisCol, is3D);
                renderer.drawLine({0.0, -1.4, 0.0}, {0.0, 2.2, 0.0}, axisCol);
                break;
            }
            case RigidShapeType::SolidSphere:
                if (is3D) renderer.drawSphere3D(center, R, fillCol);
                drawRingWireframe(renderer, center, 0.0, R, thetaRadA_, edgeCol, false);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;
            case RigidShapeType::SphericalShell:
                drawRingWireframe(renderer, center, R * 0.92, R, thetaRadA_, edgeCol, is3D);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;
            case RigidShapeType::HoopDiameter:
                drawRingWireframe(renderer, center, R * 0.88, R, thetaRadA_, edgeCol, false);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;
            case RigidShapeType::RectangularSlab:
                renderer.drawBox(center, {0.5 * L, 0.5 * slabWidthB_, 0.08}, thetaRadA_, fillCol, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;
        }

        double leverR = (shapeA_ == RigidShapeType::ThinRodCenter) ? (0.5 * L) :
                        (shapeA_ == RigidShapeType::ThinRodEnd)    ? L : R;
        if (std::abs(appliedTorque_) > 0.05) {
            dfsim::Vec3d rimPt{center.x + leverR * std::cos(thetaRadA_), center.y + leverR * std::sin(thetaRadA_), 0.25};
            double sign = (appliedTorque_ >= 0.0) ? 1.0 : -1.0;
            dfsim::Vec3d tangDir{-std::sin(thetaRadA_) * sign, std::cos(thetaRadA_) * sign, 0.0};
            renderer.drawArrow(rimPt, rimPt + tangDir * 0.9, {1.0f, 0.72f, 0.20f, 1.0f}, 0.16);
        }

        double L_ang = computeMomentOfInertia(shapeA_) * omegaA_;
        if (is3D && std::abs(L_ang) > 0.05) {
            double lenL = dfsim::clampDouble(L_ang * 0.12, -1.8, 1.8);
            renderer.drawArrow({0.0, 0.4, 0.0}, {0.0, 0.4, lenL}, {0.30f, 0.88f, 1.0f, 1.0f}, 0.16);
        }
    }

    void renderRollingRace(Renderer& renderer, bool is3D) const {
        double incRad = dfsim::degToRad(inclineDeg_);
        double rampLen = 9.0;
        dfsim::Vec3d topPt{-3.8, 2.2, 0.0};
        dfsim::Vec3d dir{std::cos(incRad), -std::sin(incRad), 0.0};
        dfsim::Vec3d norm{std::sin(incRad), std::cos(incRad), 0.0};
        dfsim::Vec3d botPt = topPt + dir * rampLen;

        // Wide green ramp supporting both side-by-side racing lanes
        dfsim::Vec3d rampMid = (topPt + botPt) * 0.5 - norm * 0.15;
        renderer.drawBox(rampMid, {0.5 * rampLen, 0.15, 1.35}, -incRad,
                         {0.25f, 0.55f, 0.25f, 0.45f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);

        double R = radiusR_;
        double zLaneA = is3D ? -0.58 : 0.0;
        double zLaneB = is3D ?  0.58 : 0.0;

        dfsim::Vec3d posA = topPt + dir * sRampA_ + norm * R + dfsim::Vec3d{0.0, 0.0, zLaneA};
        dfsim::Vec3d posB = topPt + dir * sRampB_ + norm * R + dfsim::Vec3d{0.0, 0.0, zLaneB};

        // Body A (Violet)
        drawRollingBodySingle(renderer, shapeA_, posA, R, -thetaRadA_,
                              {0.58f, 0.42f, 0.78f, 0.55f}, {0.82f, 0.65f, 1.00f, 1.0f}, is3D);

        // Body B (Coral-Orange)
        drawRollingBodySingle(renderer, shapeB_, posB, R, -thetaRadB_,
                              {0.92f, 0.48f, 0.22f, 0.55f}, {1.00f, 0.72f, 0.42f, 1.0f}, is3D);
    }

    MotionMode motionMode_     = MotionMode::RollingIncline;
    RigidShapeType shapeA_     = RigidShapeType::SolidSphere;
    RigidShapeType shapeB_     = RigidShapeType::HoopAxis;

    double mass_          = 4.0;
    double radiusR_       = 0.75;
    double innerRadiusR1_ = 0.40;
    double lengthL_       = 2.20;
    double slabWidthB_    = 1.40;

    double appliedTorque_ = 6.0;
    double rotDamping_    = 0.10;
    double omega0_        = 0.0;
    double inclineDeg_    = 22.0;
    double gravity_       = dfsim::Constants::g_EARTH;

    double thetaRadA_     = 0.0;
    double omegaA_        = 0.0;
    double sRampA_        = 0.0;
    double vCmA_          = 0.0;

    double thetaRadB_     = 0.0;
    double omegaB_        = 0.0;
    double sRampB_        = 0.0;
    double vCmB_          = 0.0;

    std::vector<double> tHist_;
    std::vector<double> omegaAHist_;
    std::vector<double> omegaBHist_;
    std::vector<double> angMomAHist_;
    std::vector<double> angMomBHist_;
    std::vector<double> sRampAHist_;
    std::vector<double> sRampBHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::TorqueAngularMomentumChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

