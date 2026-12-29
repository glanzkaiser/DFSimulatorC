// Camera.h
#pragma once

#include <dfsimulatorc++/MathTypes.h>

namespace dfsim_ui {

enum class ViewMode {
    Mode2D,
    Mode3D
};

// Column-major 4x4 float matrix for OpenGL 3.3 uniforms (zero extra dependencies)
struct Mat4f {
    float m[16] = {
        1,0,0,0,
        0,1,0,0,
        0,0,1,0,
        0,0,0,1
    };
    const float* data() const noexcept { return m; }
};

class Camera {
public:
    Camera() = default;

    void setMode(ViewMode mode) noexcept { mode_ = mode; }
    ViewMode getMode() const noexcept { return mode_; }
    bool is2D() const noexcept { return mode_ == ViewMode::Mode2D; }
    void toggleMode() noexcept {
        mode_ = (mode_ == ViewMode::Mode2D) ? ViewMode::Mode3D : ViewMode::Mode2D;
    }

    void reset2D(double centerX = 0.0, double centerY = 0.0, double halfHeight = 6.0);
    void reset3D(const dfsim::Vec3d& target = {0.0, 0.0, 0.0}, double distance = 12.0,
                 double yawDeg = 45.0, double pitchDeg = 25.0);

    void setViewport(int width, int height);
    void onMouseDrag(double deltaX, double deltaY, bool isPan);
    void onMouseScroll(double yOffset);

    Mat4f getViewMatrix() const;
    Mat4f getProjectionMatrix() const;
    dfsim::Vec3d getEyePosition() const;
    double getOrthoHalfHeight() const noexcept { return orthoHalfHeight_; }
    void screenToWorldRay(double screenX, double screenY, dfsim::Vec3d& rayOrigin, dfsim::Vec3d& rayDir) const;

private:
    static Mat4f makeLookAt(const dfsim::Vec3d& eye, const dfsim::Vec3d& center, const dfsim::Vec3d& up);
    static Mat4f makeOrtho(double left, double right, double bottom, double top, double nearVal, double farVal);
    static Mat4f makePerspective(double fovYRad, double aspect, double nearVal, double farVal);

    ViewMode mode_ = ViewMode::Mode2D;
    int viewportWidth_ = 1280;
    int viewportHeight_ = 720;

    // 2D Orthographic parameters (double precision)
    dfsim::Vec3d pan2D_{0.0, 0.0, 0.0};
    double orthoHalfHeight_ = 6.0;

    // 3D Perspective Orbit parameters (double precision)
    dfsim::Vec3d target3D_{0.0, 0.0, 0.0};
    double distance3D_ = 12.0;
    double yawDeg_ = 45.0;
    double pitchDeg_ = 25.0;
};

} // namespace dfsim_ui

