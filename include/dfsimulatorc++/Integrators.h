// Integrators.h
#pragma once

#include <functional>
#include <vector>
#include "MathTypes.h"

namespace dfsim {

// Coupled first-order state vector for ODEs (e.g., y = [x, v] or [theta, omega])
using StateVec = std::vector<double>;
using DerivativeFn = std::function<StateVec(double t, const StateVec& y)>;
using Accel3DFn = std::function<Vec3d(double t, const Vec3d& pos, const Vec3d& vel)>;

class Integrators {
public:
    // Symplectic Euler (1st-order energy-preserving for mechanics)
    static void stepSymplecticEuler(double t, double dt, Vec3d& pos, Vec3d& vel, const Accel3DFn& accelFn);

    // Velocity Verlet (2nd-order symplectic for conservative orbits & springs)
    static void stepVelocityVerlet(double t, double dt, Vec3d& pos, Vec3d& vel, const Accel3DFn& accelFn);

    // Classic 4th-Order Runge-Kutta (RK4) for arbitrary time/velocity-dependent ODEs
    static StateVec stepRK4(double t, double dt, const StateVec& y, const DerivativeFn& derivFn);
};

} // namespace dfsim

