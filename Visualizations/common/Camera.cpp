// Camera.cpp
#include "dfsimulatorc++/Camera.h"
#include <algorithm>
#include <cmath>

namespace dfsim_ui {

void Camera::reset2D(double centerX, double centerY, double halfHeight) {
    mode_ = ViewMode::Mode2D;
    pan2D_ = {centerX, centerY, 0.0};
    orthoHalfHeight_ = std::max(1e-6, halfHeight);
}

void Camera::reset3D(const dfsim::Vec3d& target, double distance, double yawDeg, double pitchDeg) {
    mode_ = ViewMode::Mode3D;
    target3D_ = target;
    distance3D_ = std::max(1e-4, distance);
    yawDeg_ = yawDeg;
    pitchDeg_ = dfsim::clampDouble(pitchDeg, -89.0, 89.0);
}

void Camera::setViewport(int width, int height) {
    viewportWidth_ = std::max(1, width);
    viewportHeight_ = std::max(1, height);
}

void Camera::onMouseDrag(double deltaX, double deltaY, bool isPan) {
    if (mode_ == ViewMode::Mode2D) {
        double scale = (2.0 * orthoHalfHeight_) / static_cast<double>(viewportHeight_);
        pan2D_.x -= deltaX * scale;
        pan2D_.y += deltaY * scale;
    } else {
        if (isPan) {
            dfsim::Vec3d eye = getEyePosition();
            dfsim::Vec3d forward = (target3D_ - eye).normalized();
            dfsim::Vec3d right = forward.cross({0.0, 1.0, 0.0}).normalized();
            dfsim::Vec3d up = right.cross(forward);
            double panSpeed = distance3D_ * 0.0015;
            target3D_ -= right * (deltaX * panSpeed);
            target3D_ += up * (deltaY * panSpeed);
        } else {
            yawDeg_ -= deltaX * 0.35;
            pitchDeg_ = dfsim::clampDouble(pitchDeg_ + deltaY * 0.35, -89.0, 89.0);
        }
    }
}

void Camera::onMouseScroll(double yOffset) {
    double factor = std::pow(0.88, yOffset);
    if (mode_ == ViewMode::Mode2D) {
        orthoHalfHeight_ = dfsim::clampDouble(orthoHalfHeight_ * factor, 1e-6, 1e14);
    } else {
        distance3D_ = dfsim::clampDouble(distance3D_ * factor, 1e-4, 1e14);
    }
}

dfsim::Vec3d Camera::getEyePosition() const {
    if (mode_ == ViewMode::Mode2D) {
        return {pan2D_.x, pan2D_.y, 20.0};
    }
    double yaw = dfsim::degToRad(yawDeg_);
    double pitch = dfsim::degToRad(pitchDeg_);
    dfsim::Vec3d offset{
        distance3D_ * std::cos(pitch) * std::cos(yaw),
        distance3D_ * std::sin(pitch),
        distance3D_ * std::cos(pitch) * std::sin(yaw)
    };
    return target3D_ + offset;
}

Mat4f Camera::getViewMatrix() const {
    if (mode_ == ViewMode::Mode2D) {
        return makeLookAt({pan2D_.x, pan2D_.y, 20.0}, {pan2D_.x, pan2D_.y, 0.0}, {0.0, 1.0, 0.0});
    }
    return makeLookAt(getEyePosition(), target3D_, {0.0, 1.0, 0.0});
}

Mat4f Camera::getProjectionMatrix() const {
    double aspect = static_cast<double>(viewportWidth_) / static_cast<double>(viewportHeight_);
    if (mode_ == ViewMode::Mode2D) {
        double halfW = orthoHalfHeight_ * aspect;
        return makeOrtho(-halfW, halfW, -orthoHalfHeight_, orthoHalfHeight_, -200.0, 200.0);
    }
    double nearVal = std::max(1e-4, distance3D_ * 0.001);
    double farVal  = std::max(2000.0, distance3D_ * 100.0);
    return makePerspective(dfsim::degToRad(45.0), aspect, nearVal, farVal);
}

Mat4f Camera::makeLookAt(const dfsim::Vec3d& eye, const dfsim::Vec3d& center, const dfsim::Vec3d& up) {
    dfsim::Vec3d f = (center - eye).normalized();
    dfsim::Vec3d s = f.cross(up).normalized();
    dfsim::Vec3d u = s.cross(f);

    Mat4f res;
    res.m[0] = static_cast<float>(s.x);
    res.m[4] = static_cast<float>(s.y);
    res.m[8] = static_cast<float>(s.z);

    res.m[1] = static_cast<float>(u.x);
    res.m[5] = static_cast<float>(u.y);
    res.m[9] = static_cast<float>(u.z);

    res.m[2]  = static_cast<float>(-f.x);
    res.m[6]  = static_cast<float>(-f.y);
    res.m[10] = static_cast<float>(-f.z);

    res.m[12] = static_cast<float>(-s.dot(eye));
    res.m[13] = static_cast<float>(-u.dot(eye));
    res.m[14] = static_cast<float>(f.dot(eye));
    res.m[15] = 1.0f;
    return res;
}

Mat4f Camera::makeOrtho(double left, double right, double bottom, double top, double nearVal, double farVal) {
    Mat4f res;
    res.m[0]  = static_cast<float>(2.0 / (right - left));
    res.m[5]  = static_cast<float>(2.0 / (top - bottom));
    res.m[10] = static_cast<float>(-2.0 / (farVal - nearVal));
    res.m[12] = static_cast<float>(-(right + left) / (right - left));
    res.m[13] = static_cast<float>(-(top + bottom) / (top - bottom));
    res.m[14] = static_cast<float>(-(farVal + nearVal) / (farVal - nearVal));
    res.m[15] = 1.0f;
    return res;
}

Mat4f Camera::makePerspective(double fovYRad, double aspect, double nearVal, double farVal) {
    double tanHalfFov = std::tan(fovYRad * 0.5);
    Mat4f res;
    for (int i = 0; i < 16; ++i) res.m[i] = 0.0f;
    res.m[0]  = static_cast<float>(1.0 / (aspect * tanHalfFov));
    res.m[5]  = static_cast<float>(1.0 / tanHalfFov);
    res.m[10] = static_cast<float>(-(farVal + nearVal) / (farVal - nearVal));
    res.m[11] = -1.0f;
    res.m[14] = static_cast<float>(-(2.0 * farVal * nearVal) / (farVal - nearVal));
    return res;
}

void Camera::screenToWorldRay(double screenX, double screenY, dfsim::Vec3d& rayOrigin, dfsim::Vec3d& rayDir) const {
    double w = (viewportWidth_ > 0) ? static_cast<double>(viewportWidth_) : 1.0;
    double h = (viewportHeight_ > 0) ? static_cast<double>(viewportHeight_) : 1.0;
    double aspect = w / h;

    // Normalized Device Coordinates [-1, 1] (OpenGL Y points up, screen Y points down)
    double ndcX = (2.0 * screenX) / w - 1.0;
    double ndcY = 1.0 - (2.0 * screenY) / h;

    if (mode_ == ViewMode::Mode2D) {
        double worldX = pan2D_.x + ndcX * orthoHalfHeight_ * aspect;
        double worldY = pan2D_.y + ndcY * orthoHalfHeight_;
        rayOrigin = {worldX, worldY, 10.0};
        rayDir    = {0.0, 0.0, -1.0};
    } else {
        dfsim::Vec3d eye = getEyePosition();
        dfsim::Vec3d forward = (target3D_ - eye).normalized();
        dfsim::Vec3d worldUp{0.0, 1.0, 0.0};
        dfsim::Vec3d right = forward.cross(worldUp).normalized();
        dfsim::Vec3d up = right.cross(forward).normalized();

        // Standard 45-degree vertical FOV (adjust fovYDeg if Camera.cpp uses a different value)
        constexpr double kPi = 3.14159265358979323846;
        double tanHalfFov = std::tan((45.0 * kPi / 180.0) * 0.5);

        dfsim::Vec3d dir = forward + right * (ndcX * aspect * tanHalfFov) + up * (ndcY * tanHalfFov);
        rayOrigin = eye;
        rayDir    = dir.normalized();
    }
}

} // namespace dfsim_ui
