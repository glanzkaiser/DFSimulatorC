// Integrators.cpp
#include "dfsimulatorc++/Integrators.h"

namespace dfsim {

void Integrators::stepSymplecticEuler(double t, double dt, Vec3d& pos, Vec3d& vel, const Accel3DFn& accelFn) {
    Vec3d a = accelFn(t, pos, vel);
    vel += a * dt;
    pos += vel * dt;
}

void Integrators::stepVelocityVerlet(double t, double dt, Vec3d& pos, Vec3d& vel, const Accel3DFn& accelFn) {
    Vec3d a0 = accelFn(t, pos, vel);
    Vec3d nextPos = pos + vel * dt + a0 * (0.5 * dt * dt);
    Vec3d a1 = accelFn(t + dt, nextPos, vel);
    Vec3d nextVel = vel + (a0 + a1) * (0.5 * dt);
    pos = nextPos;
    vel = nextVel;
}

StateVec Integrators::stepRK4(double t, double dt, const StateVec& y, const DerivativeFn& derivFn) {
    const size_t n = y.size();
    StateVec k1 = derivFn(t, y);

    StateVec yTemp(n);
    for (size_t i = 0; i < n; ++i) yTemp[i] = y[i] + 0.5 * dt * k1[i];
    StateVec k2 = derivFn(t + 0.5 * dt, yTemp);

    for (size_t i = 0; i < n; ++i) yTemp[i] = y[i] + 0.5 * dt * k2[i];
    StateVec k3 = derivFn(t + 0.5 * dt, yTemp);

    for (size_t i = 0; i < n; ++i) yTemp[i] = y[i] + dt * k3[i];
    StateVec k4 = derivFn(t + dt, yTemp);

    StateVec yNext(n);
    const double sixthDt = dt / 6.0;
    for (size_t i = 0; i < n; ++i) {
        yNext[i] = y[i] + sixthDt * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
    }
    return yNext;
}

} // namespace dfsim
