// ChapterBase.h
#pragma once

#include <string>
#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/RigidBodyWorld.h>
#include <dfsimulatorc++/imgui/imgui.h>
#include "Camera.h"
#include "Renderer.h"

namespace dfsim_ui {

class ChapterBase {
public:
    virtual ~ChapterBase() = default;

    virtual std::string getWindowTitle() const = 0;
    virtual std::string getChapterHeading() const = 0;

    // Lifecycle & double-precision physics step
    virtual void onInit(Camera& camera) {
        reset();
        configureCamera(camera);
    }
    virtual void reset() = 0;
    virtual void stepPhysics(double dt) = 0;

    // Keyboard & Mouse input
    virtual void onKeyPressed(int /*glfwKey*/) {}
    virtual void onKeyHeld(int /*glfwKey*/, double /*dt*/) {}
    virtual void onMouseClick(const dfsim::Vec3d& /*rayOrigin*/, const dfsim::Vec3d& /*rayDir*/, bool /*is2D*/) {}

    // Rendering hooks
    virtual void renderWorld(Renderer& renderer, const Camera& camera) = 0;
    virtual void renderTelemetryHUD() = 0;
    virtual void renderControlsWindow(Camera& camera) = 0;
    virtual void renderPlotsWindow() = 0;

    bool isPaused() const noexcept { return paused_; }
    void togglePause() noexcept { paused_ = !paused_; }
    void setPaused(bool p) noexcept { paused_ = p; }
    double getSimTime() const noexcept { return simTime_; }
    void resetSimTime() noexcept { simTime_ = 0.0; }
    void advanceSimTime(double dt) noexcept { simTime_ += dt; }

protected:
    virtual void configureCamera(Camera& camera) {
        camera.reset2D(0.0, 0.0, 6.0);
    }

    inline void drawRigidBodyInspector(dfsim::RigidBodyWorld& world, int& selectedBodyId) {
        auto& bodies = world.getBodiesMutable();
        if (selectedBodyId < 0 || selectedBodyId >= static_cast<int>(bodies.size())) {
            ImGui::TextDisabled("Click an object in the viewport to inspect.");
            return;
        }

        if (ImGui::CollapsingHeader("Selected Object Inspector", ImGuiTreeNodeFlags_DefaultOpen)) {
            dfsim::RigidBody& b = bodies[selectedBodyId];
            ImGui::Text("ID: %d | Name: %s", b.id, b.name.c_str());

            if (b.bodyType == dfsim::BodyType::Dynamic) {
                float m = static_cast<float>(b.mass);
                if (ImGui::SliderFloat("Mass (kg)", &m, 0.1f, 500.0f, "%.2f kg")) {
                    b.mass = static_cast<double>(m);
                    b.invMass = (b.mass > 0.0) ? (1.0 / b.mass) : 0.0;
                }
            }

            float pos[3] = { static_cast<float>(b.pos.x), static_cast<float>(b.pos.y), static_cast<float>(b.pos.z) };
            if (ImGui::DragFloat3("Position (m)", pos, 0.05f)) {
                b.pos = { pos[0], pos[1], pos[2] };
            }

            float vel[3] = { static_cast<float>(b.vel.x), static_cast<float>(b.vel.y), static_cast<float>(b.vel.z) };
            if (ImGui::DragFloat3("Velocity (m/s)", vel, 0.05f)) {
                b.vel = { vel[0], vel[1], vel[2] };
            }

            if (ImGui::Button("Deselect")) {
                selectedBodyId = -1;
            }
        }
    }

    bool paused_ = false;
    double simTime_ = 0.0;
};

} // namespace dfsim_ui

