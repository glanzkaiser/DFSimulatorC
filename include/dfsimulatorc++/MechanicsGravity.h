// MechanicsGravity.h
#pragma once

#include <vector>
#include "MathTypes.h"

namespace dfsim {

// --- Chapter IX (Halliday Ch. 13): Gravitation & N-Body Orbital Simulator ---
struct CelestialBody {
    double mass = 1.0;
    double radius = 0.1;
    Vec3d pos{0.0, 0.0, 0.0};
    Vec3d vel{0.0, 0.0, 0.0};
    bool fixed = false;
};

class GravitySimulator {
public:
    void clear();
    void addBody(const CelestialBody& body);
    void setupEarthSunSystem();
    void setupThreeBodyFigureEight();

    // Newton's Shell Theorem: interior (r < R) linear vs exterior (r >= R) inverse-square field
    Vec3d computeGravitationalFieldAt(const Vec3d& point) const;
    double computeTotalMechanicalEnergy() const;
    static double computeEscapeSpeed(double mass, double radius);

    // Symplectic Velocity Verlet step
    void step(double dt);

    const std::vector<CelestialBody>& getBodies() const noexcept { return bodies_; }
    std::vector<CelestialBody>& getBodiesMutable() noexcept { return bodies_; }

private:
    std::vector<CelestialBody> bodies_;
};

// --- Chapter XI (Halliday Ch. 15): Simple, Damped & Driven Oscillations (RK4) ---
struct OscillatorConfig {
    double mass     = 1.0;   // m (kg)
    double kSpring  = 50.0;  // k (N/m)
    double dampingB = 0.5;   // b (kg/s)
    double driveFm  = 10.0;  // F_m (N)
    double driveW   = 7.071; // omega_d (rad/s)
};

class OscillatorSimulator {
public:
    void reset(double x0 = 1.0, double v0 = 0.0);
    void step(double dt);

    // Analytical Halliday Ch. 15 formulas for real-time ImPlot comparison
    double getNaturalAngularFreq() const;
    double getDampedAngularFreq() const;
    double getSteadyStateAmplitude() const;
    double getResonanceAmplitude() const;
    double getKineticEnergy() const;
    double getPotentialEnergy() const;
    double getTotalMechanicalEnergy() const;

    OscillatorConfig config;
    double time = 0.0;
    double x    = 1.0;
    double v    = 0.0;
};

// --- Nonlinear & Small-Angle Physical Pendulum (Halliday Ch. 15-5) ---
class PendulumSimulator {
public:
    void reset(double theta0Rad = 0.35, double omega0 = 0.0);
    void step(double dt);
    double getSmallAnglePeriod() const;

    double mass = 1.0;
    double length = 1.0;          // Distance h from pivot to COM (m)
    double momentOfInertia = 1.0; // I about pivot (kg m^2); m*L^2 for simple pendulum
    double gravity = Constants::g_EARTH;
    double damping = 0.0;

    double time  = 0.0;
    double theta = 0.35;
    double omega = 0.0;
};

} // namespace dfsim

