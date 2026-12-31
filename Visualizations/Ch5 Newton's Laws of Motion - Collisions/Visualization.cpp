#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/RigidBodyWorld.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

enum class MechanicsPreset {
    InclinedPlane         = 0,
    MotorizedCar          = 1,
    ElasticImpact         = 2,
    CratePendulum         = 3,
    AtwoodMachine         = 4,
    PulleyKineticFriction = 5
};

class NewtonCarChapter : public ChapterBase {
public:
    NewtonCarChapter() : world_(true) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | Chapters V-X: Force, Motion, Collisions, Pulleys & Motorized Car";
    }

    std::string getChapterHeading() const override {
        switch (preset_) {
            case MechanicsPreset::InclinedPlane:         return "Force and Motion : Inclined Plane & Rolling Cylinder";
            case MechanicsPreset::MotorizedCar:          return "Rotational Dynamics & Torque : Motorized Physics Car";
            case MechanicsPreset::ElasticImpact:         return "Center of Mass & Linear Momentum : Elastic Collision";
            case MechanicsPreset::CratePendulum:         return "Kinetic Energy and Work : Crate Pendulum";
            case MechanicsPreset::AtwoodMachine:         return "Force and Motion : Atwood Machine";
            case MechanicsPreset::PulleyKineticFriction: return "Force and Motion : Pulley Kinetic Friction";
        }
        return "DFSimulatorC++ Mechanics";
    }

    void reset() override {
        selectedBodyId_ = -1;
        timeHistory_.clear();
        keHistory_.clear();
        pxHistory_.clear();
        vxBody1History_.clear();
        vxBody2History_.clear();

        if (preset_ == MechanicsPreset::InclinedPlane) {
            world_.setupInclinedPlaneDemo(inclineAngleDeg_);
        } else if (preset_ == MechanicsPreset::MotorizedCar) {
            world_.setupPhysicsCarDemo(carMotorOmega_);
        } else if (preset_ == MechanicsPreset::ElasticImpact) {
            world_.setupElasticCollisionDemo();
        } else if (preset_ == MechanicsPreset::CratePendulum) {
            world_.setupCratePendulumDemo(crateMass_, ropeLength_, crateAngleDeg_);
        } else if (preset_ == MechanicsPreset::AtwoodMachine) {
            world_.setupAtwoodMachineDemo(atwoodM1_, atwoodM2_);
        } else if (preset_ == MechanicsPreset::PulleyKineticFriction) {
            world_.setupPulleyKineticFrictionDemo(pulleyLeftM_, pulleyCenterM_, pulleyRightM_, pulleyMuK_);
        }
    }

    void stepPhysics(double dt) override {
        world_.step(dt, 8);

        // Skip the initial 0.02s after reset() so slider re-positioning impulses don't spike the plot
        if (simTime_ >= 0.02 && (timeHistory_.empty() || (simTime_ - timeHistory_.back()) >= 0.01)) {
            if (timeHistory_.size() >= 1500) {
                timeHistory_.erase(timeHistory_.begin());
                keHistory_.erase(keHistory_.begin());
                pxHistory_.erase(pxHistory_.begin());
                vxBody1History_.erase(vxBody1History_.begin());
                vxBody2History_.erase(vxBody2History_.begin());
            }

            timeHistory_.push_back(simTime_);
            keHistory_.push_back(world_.computeTotalKineticEnergy());
            pxHistory_.push_back(world_.computeTotalMomentum().x);

            const auto& bodies = world_.getBodies();
            double v1 = 0.0, v2 = 0.0;
            int dynCount = 0;
            for (const auto& b : bodies) {
                if (b.bodyType == dfsim::BodyType::Dynamic) {
                    if (dynCount == 0) v1 = b.vel.x;
                    else if (dynCount == 1) { v2 = b.vel.x; break; }
                    ++dynCount;
                }
            }
            vxBody1History_.push_back(v1);
            vxBody2History_.push_back(v2);
        }
    }

    void onKeyHeld(int glfwKey, double dt) override {
        auto& bodies = world_.getBodiesMutable();
        if (bodies.empty()) return;

        // Target selected body if valid, otherwise first Dynamic body
        int targetIdx = selectedBodyId_;
        if (targetIdx < 0 || targetIdx >= static_cast<int>(bodies.size()) ||
            bodies[targetIdx].bodyType != dfsim::BodyType::Dynamic) {
            for (size_t i = 0; i < bodies.size(); ++i) {
                if (bodies[i].bodyType == dfsim::BodyType::Dynamic) {
                    targetIdx = static_cast<int>(i);
                    break;
                }
            }
        }
        if (targetIdx < 0) return;

        dfsim::RigidBody& b = bodies[targetIdx];
        dfsim::Vec3d appliedForce{0.0, 0.0, 0.0};
        if (glfwKey == GLFW_KEY_D) appliedForce.x += keyForceMag_;
        if (glfwKey == GLFW_KEY_A) appliedForce.x -= keyForceMag_;
        if (glfwKey == GLFW_KEY_W) appliedForce.y += keyForceMag_;
        if (glfwKey == GLFW_KEY_S) appliedForce.y -= keyForceMag_;

        b.vel += (appliedForce * b.invMass) * dt;
    }

    void onMouseClick(const dfsim::Vec3d& rayOrigin, const dfsim::Vec3d& rayDir, bool is2D) override {
        selectedBodyId_ = world_.pickBody(rayOrigin, rayDir, is2D);
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        renderer.drawGridAndAxes(camera, 1.0, 20);
        renderer.drawRigidBodyWorld(world_, !camera.is2D());

        // Highlight selected object with a bright yellow selection ring & velocity vector arrow
        const auto& bodies = world_.getBodies();
        if (selectedBodyId_ >= 0 && selectedBodyId_ < static_cast<int>(bodies.size())) {
            const auto& b = bodies[selectedBodyId_];
            double r = b.getBoundingRadius() * 1.15;
            renderer.drawCircleOrCylinder(b.pos, r, b.orientationRad.z,
                                          {1.0f, 0.9f, 0.2f, 0.08f},
                                          {1.0f, 0.9f, 0.2f, 1.0f}, false);
            if (b.vel.normSq() > 1e-4) {
                renderer.drawArrow(b.pos, b.pos + b.vel * 0.4, {0.2f, 0.95f, 0.95f, 1.0f}, 0.2);
            }
        }
    }

    void renderTelemetryHUD() override {
        ImGui::Text("Click any object to inspect/edit Mass & Velocity | Hold A/D/W/S to apply %.0f N force", keyForceMag_);
        ImGui::Text("Total Kinetic Energy = %.4f J", world_.computeTotalKineticEnergy());
        dfsim::Vec3d pTot = world_.computeTotalMomentum();
        ImGui::Text("Total Momentum p = (%.3f, %.3f) kg*m/s", pTot.x, pTot.y);

        for (size_t i = 0; i < world_.getDistanceJoints().size(); ++i) {
            const auto& dj = world_.getDistanceJoints()[i];
            ImGui::Text("Rope [%zu] Tension T = %.2f N | Length L = %.2f m",
                        i, dj.currentTension, dj.targetLength);
        }
        for (size_t i = 0; i < world_.getPulleyJoints().size(); ++i) {
            const auto& pj = world_.getPulleyJoints()[i];
            ImGui::Text("Pulley Cord [%zu] Tension T = %.2f N | L1 + %.2f*L2 = %.2f m",
                        i, pj.currentTension, pj.ratio, pj.totalLength);
        }

        const auto& bodies = world_.getBodies();
        for (const auto& b : bodies) {
            if (b.bodyType == dfsim::BodyType::Dynamic) {
                ImGui::Text("[%d] %s: Mass=%.2f kg | Pos=(%.2f, %.2f) | Vel=(%.2f, %.2f) | wz=%.2f rad/s",
                            b.id, b.name.c_str(), b.mass, b.pos.x, b.pos.y, b.vel.x, b.vel.y, b.angularVel.z);
            }
        }
    }

    void renderControlsWindow(Camera& camera) override {
        // --- 1. Scene Preset Selector ---
        int currentPreset = static_cast<int>(preset_);
        if (ImGui::Combo("Halliday Scene", &currentPreset,
                         "Inclined Plane & Rolling\0Motorized Physics Car\0Elastic Collision (1D/2D)\0Crate Pendulum\0Atwood Machine\0Pulley Kinetic Friction\0")) {
            preset_ = static_cast<MechanicsPreset>(currentPreset);
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        if (preset_ == MechanicsPreset::InclinedPlane) {
            float ang = static_cast<float>(inclineAngleDeg_);
            if (ImGui::SliderFloat("Ramp Angle (deg)", &ang, 5.0f, 60.0f, "%.1f deg")) {
                inclineAngleDeg_ = static_cast<double>(ang);
                resetSimTime();
                reset();
            }
        } else if (preset_ == MechanicsPreset::MotorizedCar) {
            float omega = static_cast<float>(carMotorOmega_);
            if (ImGui::SliderFloat("Wheel Motor Speed (rad/s)", &omega, -25.0f, 25.0f, "%.1f rad/s")) {
                carMotorOmega_ = static_cast<double>(omega);
                for (auto& j : world_.getJointsMutable()) {
                    if (j.isMotorWheel) j.motorSpeed = carMotorOmega_;
                }
            }
        } else if (preset_ == MechanicsPreset::CratePendulum) {
            float cm = static_cast<float>(crateMass_);
            float rl = static_cast<float>(ropeLength_);
            float ca = static_cast<float>(crateAngleDeg_);
            bool changed = false;
            changed |= ImGui::SliderFloat("Crate Mass (kg)", &cm, 1.0f, 500.0f, "%.1f kg");
            changed |= ImGui::SliderFloat("Rope Length L (m)", &rl, 1.0f, 6.0f, "%.2f m");
            changed |= ImGui::SliderFloat("Initial Angle (deg)", &ca, 0.0f, 75.0f, "%.2f deg");
            if (changed) {
                crateMass_ = static_cast<double>(cm);
                ropeLength_ = static_cast<double>(rl);
                crateAngleDeg_ = static_cast<double>(ca);
                resetSimTime();
                reset();
            }
        } else if (preset_ == MechanicsPreset::AtwoodMachine) {
            float m1 = static_cast<float>(atwoodM1_);
            float m2 = static_cast<float>(atwoodM2_);
            bool changed = false;
            changed |= ImGui::SliderFloat("Left Mass m1 (kg)", &m1, 0.5f, 20.0f, "%.2f kg");
            changed |= ImGui::SliderFloat("Right Mass m2 (kg)", &m2, 0.5f, 20.0f, "%.2f kg");
            if (changed) {
                atwoodM1_ = static_cast<double>(m1);
                atwoodM2_ = static_cast<double>(m2);
                resetSimTime();
                reset();
            }
        } else if (preset_ == MechanicsPreset::PulleyKineticFriction) {
            float ml = static_cast<float>(pulleyLeftM_);
            float mc = static_cast<float>(pulleyCenterM_);
            float mr = static_cast<float>(pulleyRightM_);
            float mk = static_cast<float>(pulleyMuK_);
            bool changed = false;
            changed |= ImGui::SliderFloat("Left Mass (kg)", &ml, 0.5f, 20.0f, "%.2f kg");
            changed |= ImGui::SliderFloat("Center Mass (kg)", &mc, 0.5f, 20.0f, "%.2f kg");
            changed |= ImGui::SliderFloat("Right Mass (kg)", &mr, 0.5f, 20.0f, "%.2f kg");
            changed |= ImGui::SliderFloat("Kinetic Friction mu_k", &mk, 0.0f, 1.0f, "%.3f");
            if (changed) {
                pulleyLeftM_ = static_cast<double>(ml);
                pulleyCenterM_ = static_cast<double>(mc);
                pulleyRightM_ = static_cast<double>(mr);
                pulleyMuK_ = static_cast<double>(mk);
                resetSimTime();
                reset();
            }
        }

        // --- 2. Global Gravity & Force Controls ---
        dfsim::Vec3d g = world_.getGravity();
        float gy = static_cast<float>(g.y);
        if (ImGui::SliderFloat("Gravity g_y (m/s^2)", &gy, -25.0f, 0.0f, "%.2f")) {
            world_.setGravity({g.x, static_cast<double>(gy), g.z});
        }
        float kf = static_cast<float>(keyForceMag_);
        if (ImGui::SliderFloat("Keyboard Force (N)", &kf, 10.0f, 5000.0f, "%.0f N")) {
            keyForceMag_ = static_cast<double>(kf);
        }

        // --- 3. Interactive Object Spawner (Create 2D/3D Static/Kinematic/Dynamic Objects) ---
        if (ImGui::CollapsingHeader("Spawn New Physics Object")) {
            ImGui::Combo("Shape", &spawnShapeIdx_, "Circle 2D\0Box 2D\0Regular Polygon 2D\0Sphere 3D\0Box 3D\0");
            ImGui::Combo("Type", &spawnTypeIdx_, "Static\0Kinematic\0Dynamic\0");
            ImGui::SliderFloat("Spawn Mass (kg)", &spawnMass_, 0.1f, 50.0f, "%.2f kg");
            ImGui::SliderFloat("Spawn Radius/Size (m)", &spawnSize_, 0.15f, 2.0f, "%.2f m");
            ImGui::SliderFloat2("Spawn Pos (x, y)", spawnPos_, -8.0f, 8.0f, "%.2f");
            if (spawnShapeIdx_ == 2) {
                ImGui::SliderInt("Polygon Sides", &spawnPolySides_, 3, 8);
            }

            if (ImGui::Button("Add Object to World")) {
                dfsim::BodyType bType = static_cast<dfsim::BodyType>(spawnTypeIdx_);
                dfsim::Vec3d p{spawnPos_[0], spawnPos_[1], 0.0};
                double m = (bType == dfsim::BodyType::Dynamic) ? static_cast<double>(spawnMass_) : 0.0;
                int newId = -1;

                if (spawnShapeIdx_ == 0) {
                    newId = world_.createCircle2D("Circle2D", bType, p, spawnSize_, m);
                } else if (spawnShapeIdx_ == 1) {
                    newId = world_.createBox2D("Box2D", bType, p, spawnSize_ * 2.0, spawnSize_, 0.0, m);
                } else if (spawnShapeIdx_ == 2) {
                    newId = world_.createRegularPolygon2D("Polygon2D", bType, p, spawnPolySides_, spawnSize_, 0.0, m);
                } else if (spawnShapeIdx_ == 3) {
                    newId = world_.createSphere3D("Sphere3D", bType, p, spawnSize_, m);
                } else if (spawnShapeIdx_ == 4) {
                    newId = world_.createBox3D("Box3D", bType, p, spawnSize_, spawnSize_, spawnSize_, m);
                }
                selectedBodyId_ = newId;
            }
        }

        // --- 4. Live Object Inspector for Clicked Body ---
        drawRigidBodyInspector(world_, selectedBodyId_);
    }

    void renderPlotsWindow() override {
        if (timeHistory_.empty()) {
            ImGui::Text("Press Play (Space) to collect live physics telemetry...");
            return;
        }

        ImGui::Checkbox("Auto-Fit Y-Axis", &autoFitYAxis_);
        ImGui::SameLine();
        ImGui::TextDisabled("(Uncheck to manually zoom/pan Y-axis)");

        ImPlotCond yLimitCond = autoFitYAxis_ ? ImPlotCond_Always : ImPlotCond_Once;

        // Automatically detect tight Y-axis bounds from the visible buffer with 12% headroom
        auto [minKeIt, maxKeIt] = std::minmax_element(keHistory_.begin(), keHistory_.end());
        double keMin = std::min(0.0, *minKeIt);
        double keMax = std::max(1.0, *maxKeIt * 1.12);

        if (ImPlot::BeginPlot("Total Mechanical Kinetic Energy K(t)", ImVec2(-1, 175))) {
            ImPlot::SetupAxes("Time t (s)", "Kinetic Energy K (J)", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, keMin, keMax, yLimitCond);
            ImPlot::PlotLine("K_total (J)", timeHistory_.data(), keHistory_.data(), static_cast<int>(timeHistory_.size()));
            ImPlot::EndPlot();
        }

        // Automatically detect tight Y-axis bounds across momentum and velocity curves
        auto [minPxIt, maxPxIt] = std::minmax_element(pxHistory_.begin(), pxHistory_.end());
        auto [minV1It, maxV1It] = std::minmax_element(vxBody1History_.begin(), vxBody1History_.end());
        auto [minV2It, maxV2It] = std::minmax_element(vxBody2History_.begin(), vxBody2History_.end());
        double pMin = std::min({-0.5, *minPxIt, *minV1It, *minV2It}) * 1.12;
        double pMax = std::max({ 0.5, *maxPxIt, *maxV1It, *maxV2It}) * 1.12;

        if (ImPlot::BeginPlot("Horizontal Momentum px(t) & Velocities vx(t)", ImVec2(-1, 185))) {
            ImPlot::SetupAxes("Time t (s)", "Momentum / Velocity", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, pMin, pMax, yLimitCond);
            ImPlot::PlotLine("p_x Total (kg*m/s)", timeHistory_.data(), pxHistory_.data(), static_cast<int>(timeHistory_.size()));
            ImPlot::PlotLine("Body 1 v_x (m/s)", timeHistory_.data(), vxBody1History_.data(), static_cast<int>(timeHistory_.size()));
            ImPlot::PlotLine("Body 2 v_x (m/s)", timeHistory_.data(), vxBody2History_.data(), static_cast<int>(timeHistory_.size()));
            ImPlot::EndPlot();
        }
    }


protected:
    void configureCamera(Camera& camera) override {
        if (preset_ == MechanicsPreset::MotorizedCar) {
            camera.reset2D(2.0, 0.5, 6.5);
        } else {
            camera.reset2D(0.0, 0.0, 5.5);
        }
    }

private:
    dfsim::RigidBodyWorld world_;
    MechanicsPreset preset_ = MechanicsPreset::InclinedPlane;
    int selectedBodyId_ = -1;

    double inclineAngleDeg_ = 25.0;
    double carMotorOmega_   = -10.0;
    double crateMass_       = 230.0;
    double ropeLength_      = 4.0;
    double crateAngleDeg_   = 19.47;
    double atwoodM1_        = 2.0;
    double atwoodM2_        = 3.0;
    double pulleyLeftM_     = 2.0;
    double pulleyCenterM_   = 4.0;
    double pulleyRightM_    = 4.0;
    double pulleyMuK_       = 0.372;
    double keyForceMag_     = 150.0;

    // Object spawner UI state
    int spawnShapeIdx_  = 0;
    int spawnTypeIdx_   = 2;
    float spawnMass_    = 4.0f;
    float spawnSize_    = 0.45f;
    float spawnPos_[2]  = {0.0f, 2.5f};
    int spawnPolySides_ = 3;

    // Live ImPlot buffers
    bool autoFitYAxis_ = true;
    std::vector<double> timeHistory_;
    std::vector<double> keHistory_;
    std::vector<double> pxHistory_;
    std::vector<double> vxBody1History_;
    std::vector<double> vxBody2History_;

};

} // namespace dfsim_ui

int main() {
    dfsim_ui::NewtonCarChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 860);
}

