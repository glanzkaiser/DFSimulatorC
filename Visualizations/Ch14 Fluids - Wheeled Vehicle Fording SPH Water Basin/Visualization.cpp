#include <vector>
#include <string>
#include <cmath>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/RigidBodyWorld.h>
#include <dfsimulatorc++/FluidNavierStokes.h>
#include <dfsimulatorc++/MultiphysicsCoupling.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"
namespace dfsim_ui {

class HmmwvFordingChapter : public ChapterBase {
public:
    HmmwvFordingChapter() : world_(true), sph_(0.22, 998.0) {}

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | FSI Multiphysics: Wheeled Vehicle Fording SPH Water Basin";
    }

    std::string getChapterHeading() const override {
        return "Fluid-Structure Interaction (FSI) : Motorized Vehicle Fording Deep Water";
    }

    void reset() override {
        selectedBodyId_ = -1;
        tHist_.clear();
        chassisYHist_.clear();
        speedHist_.clear();

        world_.clear();
        world_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});

        // V-shaped river basin (Left entry ramp, flat riverbed, right exit ramp)
        dfsim::PhysicsMaterial groundMat{2500.0, 0.1, 0.95, 0.90};
        world_.createBox2D("Entry Ramp", dfsim::BodyType::Static, {-4.2, 0.35, 0.0}, 4.5, 0.35, dfsim::degToRad(-24.0), 0.0, groundMat);
        world_.createBox2D("Riverbed",   dfsim::BodyType::Static, { 0.4, -0.58, 0.0}, 5.2, 0.35, 0.0, 0.0, groundMat);
        world_.createBox2D("Exit Ramp",  dfsim::BodyType::Static, { 4.8, 0.35, 0.0}, 4.5, 0.35, dfsim::degToRad(24.0), 0.0, groundMat);

        // HMMWV-style Chassis + Front/Rear Lugged Tires
        dfsim::PhysicsMaterial carMat{1200.0, 0.15, 0.98, 0.95};
        chassisId_ = world_.createBox2D("Vehicle Chassis", dfsim::BodyType::Dynamic, {-4.4, 1.35, 0.0}, 2.3, 0.65, dfsim::degToRad(-24.0), 45.0, carMat);
        int rearWheel  = world_.createCircle2D("Rear Wheel",  dfsim::BodyType::Dynamic, {-5.15, 1.15, 0.0}, 0.44, 6.0, carMat);
        int frontWheel = world_.createCircle2D("Front Wheel", dfsim::BodyType::Dynamic, {-3.55, 0.45, 0.0}, 0.44, 6.0, carMat);

        world_.addWheelMotorJoint(chassisId_, rearWheel,  {-0.82, -0.45, 0.0}, 950.0, 45.0, driveOmega_, 85.0);
        world_.addWheelMotorJoint(chassisId_, frontWheel, { 0.82, -0.45, 0.0}, 950.0, 45.0, driveOmega_, 85.0);

        // Fill river basin with SPH fluid particles
        dfsim::FluidProperties fluidProps = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        sph_.clear();
        sph_.setFluid(fluidProps);
        sph_.setDomainBounds({-6.5, -0.38, -1.0}, {6.8, 4.0, 1.0}, true);
        sph_.setRampFloor(-6.5, -2.3, 1.48, -0.38);
        sph_.spawnBlock({-2.4, -0.32, 0.0}, {3.1, waterDepth_, 0.0}, 0.16, true);
    }

    void stepPhysics(double dt) override {
        for (auto& j : world_.getJointsMutable()) {
            if (j.isMotorWheel) j.motorSpeed = driveOmega_;
        }
        world_.step(dt, 6);
        sph_.step(dt);
        sph_.coupleWithRigidBodies(world_, 0.08);

        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.02) {
            if (tHist_.size() >= 1200) {
                tHist_.erase(tHist_.begin());
                chassisYHist_.erase(chassisYHist_.begin());
                speedHist_.erase(speedHist_.begin());
            }
            const auto& chassis = world_.getBodies()[chassisId_];
            tHist_.push_back(simTime_);
            chassisYHist_.push_back(chassis.pos.y);
            speedHist_.push_back(chassis.vel.norm());
        }
    }

    void onKeyHeld(int glfwKey, double dt) override {
        auto& bodies = world_.getBodiesMutable();
        if (chassisId_ < 0 || chassisId_ >= static_cast<int>(bodies.size())) return;
        dfsim::RigidBody& chassis = bodies[chassisId_];
        if (glfwKey == GLFW_KEY_D) chassis.vel.x += 12.0 * dt;
        if (glfwKey == GLFW_KEY_A) chassis.vel.x -= 12.0 * dt;
    }

    void onMouseClick(const dfsim::Vec3d& rayOrigin, const dfsim::Vec3d& rayDir, bool is2D) override {
        selectedBodyId_ = world_.pickBody(rayOrigin, rayDir, is2D);
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 14);
        renderer.drawRigidBodyWorld(world_, is3D);

        // Render SPH free-surface fluid particles
        dfsim::FluidProperties fluidProps = dfsim::getFluidPreset(static_cast<dfsim::FluidType>(fluidTypeIdx_));
        for (const auto& p : sph_.getParticles()) {
            double speed = p.vel.norm();
            float foam = static_cast<float>(dfsim::clampDouble(speed * 0.25, 0.0, 0.65));
            Color4 waterCol;
            if (fluidProps.type == dfsim::FluidType::Syrup || fluidProps.type == dfsim::FluidType::Honey) {
                waterCol = {0.78f + 0.2f * foam, 0.45f + 0.3f * foam, 0.12f, 0.88f};
            } else if (fluidProps.type == dfsim::FluidType::MotorOil) {
                waterCol = {0.60f + 0.2f * foam, 0.48f + 0.2f * foam, 0.15f, 0.88f};
            } else {
                waterCol = {0.15f + foam, 0.52f + 0.4f * foam, 0.95f, 0.85f};
            }

            if (is3D) {
                // Render across the 3D extruded channel width [-0.26, 0.0, +0.26]
                for (double zLayer : {-0.26, 0.0, 0.26}) {
                    renderer.drawSphere3D({p.pos.x, p.pos.y, zLayer}, 0.085, waterCol);
                }
            } else {
                renderer.drawCircleOrCylinder(p.pos, 0.085, 0.0, waterCol, waterCol, false);
            }
        }

        // Highlight selected body if clicked
        const auto& bodies = world_.getBodies();
        if (selectedBodyId_ >= 0 && selectedBodyId_ < static_cast<int>(bodies.size())) {
            const auto& b = bodies[selectedBodyId_];
            renderer.drawCircleOrCylinder(b.pos, b.getBoundingRadius() * 1.15, b.orientationRad.z,
                                          {1.0f, 0.9f, 0.2f, 0.08f},
                                          {1.0f, 0.9f, 0.2f, 1.0f}, false);
        }
    }

    void renderTelemetryHUD() override {
        const auto& chassis = world_.getBodies()[chassisId_];
        ImGui::Text("Click chassis/wheel to edit Mass | Hold A/D for throttle boost | Tab for 2D/3D");
        ImGui::Text("SPH Particles = %zu | Vehicle Speed = %.2f m/s | Chassis Altitude y = %.2f m",
                    sph_.getParticles().size(), chassis.vel.norm(), chassis.pos.y);
    }

    void renderControlsWindow(Camera& camera) override {
        if (ImGui::Combo("Basin Fluid Medium", &fluidTypeIdx_,
                         "Water (20 C)\0Maple / Corn Syrup\0SAE 30 Motor Oil\0Honey\0Mercury (Hg)\0")) {
            resetSimTime();
            reset();
            configureCamera(camera);
        }

        float omega = static_cast<float>(driveOmega_);
        if (ImGui::SliderFloat("Wheel Drive Speed (rad/s)", &omega, -18.0f, 8.0f, "%.1f rad/s")) {
            driveOmega_ = static_cast<double>(omega);
        }

        float depth = static_cast<float>(waterDepth_);
        if (ImGui::SliderFloat("Basin Water Level y_top (m)", &depth, 0.10f, 1.35f, "%.2f m")) {
            waterDepth_ = static_cast<double>(depth);
            resetSimTime();
            reset();
        }

        drawRigidBodyInspector(world_, selectedBodyId_);
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream vehicle fording telemetry...");
            return;
        }
        if (ImPlot::BeginPlot("Vehicle Speed & Chassis Height During Water Fording", ImVec2(-1, 360))) {
            ImPlot::SetupAxes("Time t (s)", "Speed (m/s) / Height (m)", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            ImPlot::PlotLine("Vehicle Speed |v| (m/s)", tHist_.data(), speedHist_.data(), static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Chassis Height y (m)", tHist_.data(), chassisYHist_.data(), static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.8, 4.2);
    }

private:
    dfsim::RigidBodyWorld world_;
    dfsim::SPHFluidSolver sph_;
    int chassisId_ = 0;
    int selectedBodyId_ = -1;
    int fluidTypeIdx_ = 0;
    double driveOmega_ = -7.5;
    double waterDepth_ = 0.85;

    std::vector<double> tHist_;
    std::vector<double> chassisYHist_;
    std::vector<double> speedHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::HmmwvFordingChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}

