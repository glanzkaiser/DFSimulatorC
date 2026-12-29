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
    RollingIncline = 1      // Rolling without slipping down an inclined ramp
};

class TorqueAngularMomentumChapter : public ChapterBase {
public:
    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapter IX (Halliday Ch. 10 & 11): Torque, Inertia & Angular Momentum";
    }

    std::string getChapterHeading() const override {
        return "Rotational Dynamics : Moment of Inertia Table, Torque tau = I*alpha & Angular Momentum L = I*omega";
    }

    void reset() override {
        tHist_.clear();
        omegaHist_.clear();
        angMomHist_.clear();
        kRotHist_.clear();
        kTransHist_.clear();

        thetaRad_ = 0.0;
        omega_    = omega0_;
        sRamp_    = 0.0;
        vCm_      = 0.0;
    }

    void stepPhysics(double dt) override {
        const int subSteps = 6;
        const double subDt = dt / subSteps;

        double I = computeMomentOfInertia();
        double R = std::max(0.05, radiusR_);

        for (int s = 0; s < subSteps; ++s) {
            if (motionMode_ == MotionMode::FixedAxisTorque) {
                // Net torque: applied external torque minus viscous rotational drag
                double netTorque = appliedTorque_ - rotDamping_ * omega_;
                double alpha = netTorque / std::max(1e-5, I);
                omega_    += alpha * subDt;
                thetaRad_ += omega_ * subDt;
            } else {
                // Rolling without slipping down an incline of angle inclineDeg_
                // a_cm = (g * sin(theta) - rollingDrag) / (1 + I / (M * R^2))
                double incRad = dfsim::degToRad(inclineDeg_);
                double beta = I / (mass_ * R * R); // Shape factor c = I / (M R^2)
                double aCm = (gravity_ * std::sin(incRad)) / (1.0 + beta) - rotDamping_ * vCm_;

                vCm_      += aCm * subDt;
                sRamp_    += vCm_ * subDt;
                omega_     = vCm_ / R;
                thetaRad_ += omega_ * subDt;

                // Loop smoothly back to top of ramp when reaching the bottom (ramp length = 9.0 m)
                if (sRamp_ > 8.5) {
                    sRamp_ = 0.0;
                    vCm_   = 0.0;
                    omega_ = 0.0;
                }
            }
        }

        // Record ImPlot telemetry at ~100 Hz
        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.01) {
            if (tHist_.size() >= 1500) {
                tHist_.erase(tHist_.begin());
                omegaHist_.erase(omegaHist_.begin());
                angMomHist_.erase(angMomHist_.begin());
                kRotHist_.erase(kRotHist_.begin());
                kTransHist_.erase(kTransHist_.begin());
            }

            double L = I * omega_;
            double kRot = 0.5 * I * omega_ * omega_;
            double kTrans = (motionMode_ == MotionMode::RollingIncline) ? (0.5 * mass_ * vCm_ * vCm_) : 0.0;

            tHist_.push_back(simTime_);
            omegaHist_.push_back(omega_);
            angMomHist_.push_back(L);
            kRotHist_.push_back(kRot);
            kTransHist_.push_back(kTrans);
        }
    }

    void onKeyPressed(int glfwKey) override {
        if (motionMode_ == MotionMode::FixedAxisTorque) {
            if (glfwKey == GLFW_KEY_D) omega_ += 2.0;
            if (glfwKey == GLFW_KEY_A) omega_ -= 2.0;
        }
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 12);

        if (motionMode_ == MotionMode::FixedAxisTorque) {
            renderFixedAxisBody(renderer, is3D);
        } else {
            renderRollingIncline(renderer, is3D);
        }
    }

    void renderTelemetryHUD() override {
        double I = computeMomentOfInertia();
        double L = I * omega_;
        double netTorque = getNetTorque();
        double alpha = netTorque / std::max(1e-5, I);
        double kRot = 0.5 * I * omega_ * omega_;

        ImGui::Text("Press Tab to toggle 2D/3D | Space to Pause | T to Reset | A/D for Angular Impulse");
        ImGui::Text("Selected Shape: %s | Formula: %s", getShapeName(), getInertiaFormula());
        ImGui::Text("Moment of Inertia I = %.4f kg*m^2 | Mass M = %.2f kg", I, mass_);
        ImGui::Text("Angular Speed omega = %+.3f rad/s (%.2f rev/s) | Angular Accel alpha = %+.3f rad/s^2",
                    omega_, omega_ / (2.0 * dfsim::Constants::PI), alpha);
        ImGui::Text("Net Torque tau = %+.3f N*m | Angular Momentum L = %+.4f kg*m^2/s | K_rot = %.3f J",
                    netTorque, L, kRot);
    }

    void renderControlsWindow(Camera& camera) override {
        int mIdx = static_cast<int>(motionMode_);
        if (ImGui::Combo("Simulation Mode", &mIdx,
                         "Fixed-Axis Rotation (Torque tau = I*alpha)\0Rolling Without Slipping on Incline\0")) {
            motionMode_ = static_cast<MotionMode>(mIdx);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        int sIdx = static_cast<int>(shapeType_);
        const char* shapeItems =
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

        if (ImGui::Combo("Rigid Body Geometry", &sIdx, shapeItems)) {
            shapeType_ = static_cast<RigidShapeType>(sIdx);
            // Force rolling-compatible circular shape if user switches to Rolling mode
            if (motionMode_ == MotionMode::RollingIncline && !isRollableShape(shapeType_)) {
                shapeType_ = RigidShapeType::SolidCylinderAxis;
            }
            resetSimTime();
            reset();
        }

        ImGui::Separator();
        float m = static_cast<float>(mass_);
        float r = static_cast<float>(radiusR_);
        float rIn = static_cast<float>(innerRadiusR1_);
        float len = static_cast<float>(lengthL_);
        float slabB = static_cast<float>(slabWidthB_);

        if (ImGui::SliderFloat("Mass M (kg)", &m, 0.5f, 25.0f, "%.2f kg")) mass_ = m;

        if (shapeType_ == RigidShapeType::AnnularCylinder) {
            if (ImGui::SliderFloat("Inner Radius R_1 (m)", &rIn, 0.10f, 1.40f, "%.2f m")) {
                innerRadiusR1_ = std::min<double>(rIn, radiusR_ - 0.05);
            }
            if (ImGui::SliderFloat("Outer Radius R_2 (m)", &r, 0.25f, 1.80f, "%.2f m")) {
                radiusR_ = std::max<double>(r, innerRadiusR1_ + 0.05);
            }
        } else if (shapeType_ == RigidShapeType::ThinRodCenter || shapeType_ == RigidShapeType::ThinRodEnd) {
            if (ImGui::SliderFloat("Rod Length L (m)", &len, 0.6f, 3.6f, "%.2f m")) lengthL_ = len;
        } else if (shapeType_ == RigidShapeType::RectangularSlab) {
            if (ImGui::SliderFloat("Slab Length a (m)", &len, 0.5f, 3.2f, "%.2f m")) lengthL_ = len;
            if (ImGui::SliderFloat("Slab Width b (m)", &slabB, 0.5f, 3.2f, "%.2f m")) slabWidthB_ = slabB;
        } else {
            if (ImGui::SliderFloat("Radius R (m)", &r, 0.25f, 1.80f, "%.2f m")) radiusR_ = r;
            if (shapeType_ == RigidShapeType::SolidCylinderAxis || shapeType_ == RigidShapeType::SolidCylinderDiam) {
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
            ImGui::TextDisabled("Tip: Compare Hoop (I=MR^2), Cylinder (1/2 MR^2), and Sphere (2/5 MR^2)!");
        }
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream rotational dynamics plots...");
            return;
        }

        int nPts = static_cast<int>(tHist_.size());

        // 1. Angular Speed omega(t) & Angular Momentum L(t) (ImPlot v1.1 ImPlotSpec API)
        if (ImPlot::BeginPlot("Angular Speed omega(t) & Angular Momentum L(t)", ImVec2(-1, 205))) {
            ImPlot::SetupAxes("Time t (s)", "omega (rad/s) / L (kg*m^2/s)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

            ImPlotSpec wSpec;
            wSpec.LineColor = ImVec4(0.30f, 0.85f, 0.98f, 1.0f);
            wSpec.LineWeight = 2.0f;
            ImPlot::PlotLine("Angular Speed omega(t) [rad/s]", tHist_.data(), omegaHist_.data(), nPts, wSpec);

            ImPlotSpec lSpec;
            lSpec.LineColor = ImVec4(0.96f, 0.65f, 0.25f, 1.0f);
            lSpec.LineWeight = 2.0f;
            ImPlot::PlotLine("Angular Momentum L(t) [kg*m^2/s]", tHist_.data(), angMomHist_.data(), nPts, lSpec);

            ImPlot::EndPlot();
        }

        // 2. Rotational & Translational Kinetic Energy
        if (ImPlot::BeginPlot("Kinetic Energy: Rotational K_rot(t) & Translational K_cm(t)", ImVec2(-1, 205))) {
            ImPlot::SetupAxes("Time t (s)", "Energy (J)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);

            ImPlotSpec krSpec;
            krSpec.LineColor = ImVec4(0.85f, 0.40f, 0.95f, 1.0f);
            krSpec.LineWeight = 2.0f;
            ImPlot::PlotLine("Rotational K_rot = 1/2 I w^2", tHist_.data(), kRotHist_.data(), nPts, krSpec);

            if (motionMode_ == MotionMode::RollingIncline) {
                ImPlotSpec ktSpec;
                ktSpec.LineColor = ImVec4(0.35f, 0.95f, 0.55f, 1.0f);
                ktSpec.LineWeight = 2.0f;
                ImPlot::PlotLine("Translational K_cm = 1/2 M v^2", tHist_.data(), kTransHist_.data(), nPts, ktSpec);
            }

            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        if (motionMode_ == MotionMode::FixedAxisTorque) {
            camera.reset3D({0.0, 0.0, 0.0}, 4.5, 32.0, 22.0);
        } else {
            camera.reset2D(0.0, 0.4, 4.4);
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

    double computeMomentOfInertia() const {
        double M = mass_;
        double R = radiusR_;
        double R1 = innerRadiusR1_;
        double L = lengthL_;
        double b = slabWidthB_;

        switch (shapeType_) {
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

    const char* getShapeName() const {
        switch (shapeType_) {
            case RigidShapeType::HoopAxis:          return "Hoop (Cylinder Axis)";
            case RigidShapeType::AnnularCylinder:   return "Annular Cylinder (Ring)";
            case RigidShapeType::SolidCylinderAxis: return "Solid Cylinder / Disk (Axis)";
            case RigidShapeType::SolidCylinderDiam: return "Solid Cylinder (Central Diameter)";
            case RigidShapeType::ThinRodCenter:     return "Thin Rod (Center Axis)";
            case RigidShapeType::ThinRodEnd:        return "Thin Rod (End Axis)";
            case RigidShapeType::SolidSphere:       return "Solid Sphere";
            case RigidShapeType::SphericalShell:    return "Thin Spherical Shell";
            case RigidShapeType::HoopDiameter:      return "Hoop (Diameter Axis)";
            case RigidShapeType::RectangularSlab:   return "Rectangular Slab";
        }
        return "Rigid Body";
    }

    const char* getInertiaFormula() const {
        switch (shapeType_) {
            case RigidShapeType::HoopAxis:          return "I = M R^2";
            case RigidShapeType::AnnularCylinder:   return "I = 1/2 M (R1^2 + R2^2)";
            case RigidShapeType::SolidCylinderAxis: return "I = 1/2 M R^2";
            case RigidShapeType::SolidCylinderDiam: return "I = 1/4 M R^2 + 1/12 M L^2";
            case RigidShapeType::ThinRodCenter:     return "I = 1/12 M L^2";
            case RigidShapeType::ThinRodEnd:        return "I = 1/3 M L^2";
            case RigidShapeType::SolidSphere:       return "I = 2/5 M R^2";
            case RigidShapeType::SphericalShell:    return "I = 2/3 M R^2";
            case RigidShapeType::HoopDiameter:      return "I = 1/2 M R^2";
            case RigidShapeType::RectangularSlab:   return "I = 1/12 M (a^2 + b^2)";
        }
        return "I = c M R^2";
    }

    double getNetTorque() const {
        if (motionMode_ == MotionMode::FixedAxisTorque) {
            return appliedTorque_ - rotDamping_ * omega_;
        }
        // Rolling down incline: static friction torque tau_f = I * alpha = I * (a_cm / R)
        double I = computeMomentOfInertia();
        double R = std::max(0.05, radiusR_);
        double incRad = dfsim::degToRad(inclineDeg_);
        double beta = I / (mass_ * R * R);
        double aCm = (gravity_ * std::sin(incRad)) / (1.0 + beta);
        return I * (aCm / R);
    }

    void drawRingWireframe(Renderer& renderer, const dfsim::Vec3d& center, double rIn, double rOut,
                           double angleRad, const Color4& col, bool is3D) const {
        constexpr int kSegs = 40;
        double hz = is3D ? 0.25 : 0.0;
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
            if (is3D) renderer.drawPolyline(inB, col, true);
        }
        // Rotating radial reference spoke so spin is clearly visible
        dfsim::Vec3d spokeStart{center.x + rIn * std::cos(angleRad), center.y + rIn * std::sin(angleRad), center.z + hz};
        dfsim::Vec3d spokeEnd{center.x + rOut * std::cos(angleRad), center.y + rOut * std::sin(angleRad), center.z + hz};
        renderer.drawLine(spokeStart, spokeEnd, {1.0f, 0.90f, 0.30f, 1.0f});
    }

    void renderFixedAxisBody(Renderer& renderer, bool is3D) const {
        dfsim::Vec3d center{0.0, 0.4, 0.0};
        Color4 fillCol{0.58f, 0.42f, 0.78f, 0.55f};
        Color4 edgeCol{0.82f, 0.68f, 0.98f, 1.0f};
        Color4 axisCol{0.35f, 0.95f, 0.45f, 1.0f};

        double R = radiusR_;
        double L = lengthL_;

        switch (shapeType_) {
            case RigidShapeType::HoopAxis:
                drawRingWireframe(renderer, center, R * 0.86, R, thetaRad_, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;

            case RigidShapeType::AnnularCylinder:
                drawRingWireframe(renderer, center, innerRadiusR1_, R, thetaRad_, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;

            case RigidShapeType::SolidCylinderAxis:
                renderer.drawCircleOrCylinder(center, R, thetaRad_, fillCol, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;

            case RigidShapeType::SolidCylinderDiam:
                // Cylinder rotating perpendicular to its symmetry axis
                renderer.drawBox(center, {0.5 * L, R, R}, thetaRad_, fillCol, edgeCol, is3D);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;

            case RigidShapeType::ThinRodCenter:
                renderer.drawBox(center, {0.5 * L, 0.08, 0.08}, thetaRad_, fillCol, edgeCol, is3D);
                renderer.drawCircleOrCylinder(center, 0.07, 0.0, axisCol, axisCol, is3D);
                renderer.drawLine({0.0, -1.4, 0.0}, {0.0, 2.2, 0.0}, axisCol);
                break;

            case RigidShapeType::ThinRodEnd: {
                // Pivot at center (0, 0.4), rod extends length L from pivot
                dfsim::Vec3d rodMid{
                    center.x + 0.5 * L * std::cos(thetaRad_),
                    center.y + 0.5 * L * std::sin(thetaRad_),
                    0.0
                };
                renderer.drawBox(rodMid, {0.5 * L, 0.08, 0.08}, thetaRad_, fillCol, edgeCol, is3D);
                renderer.drawCircleOrCylinder(center, 0.08, 0.0, axisCol, axisCol, is3D);
                renderer.drawLine({0.0, -1.4, 0.0}, {0.0, 2.2, 0.0}, axisCol);
                break;
            }

            case RigidShapeType::SolidSphere:
                if (is3D) {
                    renderer.drawSphere3D(center, R, fillCol);
                }
                drawRingWireframe(renderer, center, 0.0, R, thetaRad_, edgeCol, false);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;

            case RigidShapeType::SphericalShell:
                drawRingWireframe(renderer, center, R * 0.92, R, thetaRad_, edgeCol, is3D);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;

            case RigidShapeType::HoopDiameter:
                // Hoop spinning around vertical diameter axis
                drawRingWireframe(renderer, center, R * 0.88, R, thetaRad_, edgeCol, false);
                renderer.drawLine({0.0, -1.5, 0.0}, {0.0, 2.3, 0.0}, axisCol);
                break;

            case RigidShapeType::RectangularSlab:
                renderer.drawBox(center, {0.5 * L, 0.5 * slabWidthB_, 0.08}, thetaRad_, fillCol, edgeCol, is3D);
                renderer.drawLine({0.0, 0.4, -1.6}, {0.0, 0.4, 1.6}, axisCol);
                break;
        }

        // Draw Tangential Applied Force / Torque Vector Arrow at rim
        double leverR = (shapeType_ == RigidShapeType::ThinRodCenter) ? (0.5 * L) :
                        (shapeType_ == RigidShapeType::ThinRodEnd)    ? L : R;
        if (std::abs(appliedTorque_) > 0.05) {
            dfsim::Vec3d rimPt{center.x + leverR * std::cos(thetaRad_), center.y + leverR * std::sin(thetaRad_), 0.25};
            double sign = (appliedTorque_ >= 0.0) ? 1.0 : -1.0;
            dfsim::Vec3d tangDir{-std::sin(thetaRad_) * sign, std::cos(thetaRad_) * sign, 0.0};
            renderer.drawArrow(rimPt, rimPt + tangDir * 0.9, {1.0f, 0.72f, 0.20f, 1.0f}, 0.16);
        }

        // Draw Angular Momentum Vector L along rotation axis (Z-axis in 3D)
        double angMom = computeMomentOfInertia() * omega_;
        if (is3D && std::abs(angMom) > 0.05) {
            double lenL = dfsim::clampDouble(angMom * 0.12, -1.8, 1.8);
            renderer.drawArrow({0.0, 0.4, 0.0}, {0.0, 0.4, lenL}, {0.30f, 0.88f, 1.0f, 1.0f}, 0.16);
        }
    }

    void renderRollingIncline(Renderer& renderer, bool is3D) const {
        double incRad = dfsim::degToRad(inclineDeg_);
        double rampLen = 9.0;
        dfsim::Vec3d topPt{-3.8, 2.2, 0.0};
        dfsim::Vec3d dir{std::cos(incRad), -std::sin(incRad), 0.0};
        dfsim::Vec3d norm{std::sin(incRad), std::cos(incRad), 0.0};
        dfsim::Vec3d botPt = topPt + dir * rampLen;

        // Draw green inclined ramp surface
        dfsim::Vec3d rampMid = (topPt + botPt) * 0.5 - norm * 0.15;
        renderer.drawBox(rampMid, {0.5 * rampLen, 0.15, 0.65}, -incRad,
                         {0.25f, 0.55f, 0.25f, 0.45f}, {0.45f, 0.85f, 0.45f, 1.0f}, is3D);

        // Rolling body center position at distance sRamp_ down the slope
        double R = radiusR_;
        dfsim::Vec3d bodyCenter = topPt + dir * sRamp_ + norm * R;
        // Rolling down-right rotates clockwise (negative angle in standard XY)
        double rollAngle = -thetaRad_;

        Color4 fillCol{0.58f, 0.42f, 0.78f, 0.60f};
        Color4 edgeCol{0.85f, 0.70f, 1.00f, 1.0f};

        if (shapeType_ == RigidShapeType::HoopAxis) {
            drawRingWireframe(renderer, bodyCenter, R * 0.85, R, rollAngle, edgeCol, is3D);
        } else if (shapeType_ == RigidShapeType::AnnularCylinder) {
            drawRingWireframe(renderer, bodyCenter, innerRadiusR1_, R, rollAngle, edgeCol, is3D);
        } else if (shapeType_ == RigidShapeType::SphericalShell) {
            drawRingWireframe(renderer, bodyCenter, R * 0.92, R, rollAngle, edgeCol, is3D);
        } else if (shapeType_ == RigidShapeType::SolidSphere && is3D) {
            renderer.drawSphere3D(bodyCenter, R, fillCol);
            drawRingWireframe(renderer, bodyCenter, 0.0, R, rollAngle, edgeCol, false);
        } else {
            renderer.drawCircleOrCylinder(bodyCenter, R, rollAngle, fillCol, edgeCol, is3D);
        }

        // Center-of-mass velocity arrow v_cm along ramp
        if (vCm_ > 0.05) {
            renderer.drawArrow(bodyCenter, bodyCenter + dir * std::min(1.8, vCm_ * 0.35),
                               {0.35f, 0.95f, 0.55f, 1.0f}, 0.15);
        }
    }

    MotionMode motionMode_     = MotionMode::FixedAxisTorque;
    RigidShapeType shapeType_  = RigidShapeType::SolidCylinderAxis;

    double mass_          = 4.0;
    double radiusR_       = 0.95;
    double innerRadiusR1_ = 0.45;
    double lengthL_       = 2.20;
    double slabWidthB_    = 1.40;

    double appliedTorque_ = 6.0;
    double rotDamping_    = 0.15;
    double omega0_        = 0.0;
    double inclineDeg_    = 22.0;
    double gravity_       = dfsim::Constants::g_EARTH;

    double thetaRad_      = 0.0;
    double omega_         = 0.0;
    double sRamp_         = 0.0;
    double vCm_           = 0.0;

    std::vector<double> tHist_;
    std::vector<double> omegaHist_;
    std::vector<double> angMomHist_;
    std::vector<double> kRotHist_;
    std::vector<double> kTransHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::TorqueAngularMomentumChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
