// MechanicsGravity.cpp
#include "dfsimulatorc++/MechanicsGravity.h"
#include "dfsimulatorc++/Integrators.h"
#include <cmath>

namespace dfsim {

// =========================================================================
// GravitySimulator
// =========================================================================
void GravitySimulator::clear() {
    bodies_.clear();
}

void GravitySimulator::addBody(const CelestialBody& body) {
    bodies_.push_back(body);
}

void GravitySimulator::setupEarthSunSystem() {
    clear();
    // Sun fixed at origin
    addBody({Constants::M_SUN, 6.9634e8, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, true});
    // Earth at perihelion
    addBody({Constants::M_EARTH, Constants::R_EARTH, {1.471e11, 0.0, 0.0}, {0.0, 30290.0, 0.0}, false});
}

void GravitySimulator::setupThreeBodyFigureEight() {
    clear();
    // Normalized G = 1, m = 1 choreography scaled to SI-like values for visualization
    double m = 1.0e24;
    double scalePos = 1.0e9;
    double scaleVel = std::sqrt(Constants::G * m / scalePos);
    addBody({m, 2.0e7, {-0.97000436 * scalePos,  0.24308753 * scalePos, 0.0}, { 0.466203685 * scaleVel,  0.43236573 * scaleVel, 0.0}, false});
    addBody({m, 2.0e7, { 0.97000436 * scalePos, -0.24308753 * scalePos, 0.0}, { 0.466203685 * scaleVel,  0.43236573 * scaleVel, 0.0}, false});
    addBody({m, 2.0e7, { 0.0,                    0.0,                   0.0}, {-0.93240737  * scaleVel, -0.86473146 * scaleVel, 0.0}, false});
}

Vec3d GravitySimulator::computeGravitationalFieldAt(const Vec3d& point) const {
    Vec3d gNet{0.0, 0.0, 0.0};
    for (const auto& b : bodies_) {
        Vec3d diff = b.pos - point;
        double r = diff.norm();
        if (r < 1e-12) continue;

        double factor = (r < b.radius && b.radius > 0.0)
            ? (Constants::G * b.mass) / (b.radius * b.radius * b.radius) // Interior shell theorem
            : (Constants::G * b.mass) / (r * r * r);                      // Exterior inverse-square

        gNet += diff * factor;
    }
    return gNet;
}

double GravitySimulator::computeTotalMechanicalEnergy() const {
    double kinetic = 0.0;
    double potential = 0.0;
    const size_t n = bodies_.size();
    for (size_t i = 0; i < n; ++i) {
        kinetic += 0.5 * bodies_[i].mass * bodies_[i].vel.normSq();
        for (size_t j = i + 1; j < n; ++j) {
            double r = (bodies_[j].pos - bodies_[i].pos).norm();
            if (r > 1e-12) {
                potential -= (Constants::G * bodies_[i].mass * bodies_[j].mass) / r;
            }
        }
    }
    return kinetic + potential;
}

double GravitySimulator::computeEscapeSpeed(double mass, double radius) {
    return std::sqrt(2.0 * Constants::G * mass / std::max(1e-9, radius));
}

void GravitySimulator::step(double dt) {
    const size_t n = bodies_.size();
    std::vector<Vec3d> acc0(n, {0.0, 0.0, 0.0});

    auto computeAccels = [&](const std::vector<CelestialBody>& state, std::vector<Vec3d>& accOut) {
        #pragma omp parallel for schedule(static)
        for (size_t i = 0; i < n; ++i) {
            if (state[i].fixed) continue;
            Vec3d a{0.0, 0.0, 0.0};
            for (size_t j = 0; j < n; ++j) {
                if (i == j) continue;
                Vec3d diff = state[j].pos - state[i].pos;
                double r = diff.norm();
                if (r < 1e-12) continue;
                double factor = (r < state[j].radius && state[j].radius > 0.0)
                    ? (Constants::G * state[j].mass) / (state[j].radius * state[j].radius * state[j].radius)
                    : (Constants::G * state[j].mass) / (r * r * r);
                a += diff * factor;
            }
            accOut[i] = a;
        }
    };

    computeAccels(bodies_, acc0);

    // Velocity Verlet position update
    for (size_t i = 0; i < n; ++i) {
        if (!bodies_[i].fixed) {
            bodies_[i].pos += bodies_[i].vel * dt + acc0[i] * (0.5 * dt * dt);
        }
    }

    std::vector<Vec3d> acc1(n, {0.0, 0.0, 0.0});
    computeAccels(bodies_, acc1);

    // Velocity Verlet velocity update
    for (size_t i = 0; i < n; ++i) {
        if (!bodies_[i].fixed) {
            bodies_[i].vel += (acc0[i] + acc1[i]) * (0.5 * dt);
        }
    }
}

// =========================================================================
// OscillatorSimulator
// =========================================================================
void OscillatorSimulator::reset(double x0, double v0) {
    time = 0.0;
    x = x0;
    v = v0;
}

void OscillatorSimulator::step(double dt) {
    StateVec state = {x, v};
    auto deriv = [&](double t, const StateVec& s) -> StateVec {
        double driving = config.driveFm * std::cos(config.driveW * t);
        double a = (driving - config.dampingB * s[1] - config.kSpring * s[0]) / config.mass;
        return {s[1], a};
    };
    StateVec next = Integrators::stepRK4(time, dt, state, deriv);
    x = next[0];
    v = next[1];
    time += dt;
}

double OscillatorSimulator::getNaturalAngularFreq() const {
    return std::sqrt(config.kSpring / config.mass);
}

double OscillatorSimulator::getDampedAngularFreq() const {
    double disc = (config.kSpring / config.mass) - (config.dampingB * config.dampingB) / (4.0 * config.mass * config.mass);
    return (disc > 0.0) ? std::sqrt(disc) : 0.0;
}

double OscillatorSimulator::getSteadyStateAmplitude() const {
    double w0 = getNaturalAngularFreq();
    double wd = config.driveW;
    double term1 = config.mass * (wd * wd - w0 * w0);
    double term2 = config.dampingB * wd;
    double denom = std::sqrt(term1 * term1 + term2 * term2);
    return (denom > 1e-12) ? (config.driveFm / denom) : 0.0;
}

double OscillatorSimulator::getResonanceAmplitude() const {
    double w0 = getNaturalAngularFreq();
    double denom = config.dampingB * w0;
    return (denom > 1e-12) ? (config.driveFm / denom) : 0.0;
}

double OscillatorSimulator::getKineticEnergy() const {
    return 0.5 * config.mass * v * v;
}

double OscillatorSimulator::getPotentialEnergy() const {
    return 0.5 * config.kSpring * x * x;
}

double OscillatorSimulator::getTotalMechanicalEnergy() const {
    return getKineticEnergy() + getPotentialEnergy();
}

// =========================================================================
// PendulumSimulator
// =========================================================================
void PendulumSimulator::reset(double theta0Rad, double omega0) {
    time = 0.0;
    theta = theta0Rad;
    omega = omega0;
}

void PendulumSimulator::step(double dt) {
    StateVec state = {theta, omega};
    auto deriv = [&](double, const StateVec& s) -> StateVec {
        double alpha = (-mass * gravity * length * std::sin(s[0]) - damping * s[1]) / momentOfInertia;
        return {s[1], alpha};
    };
    StateVec next = Integrators::stepRK4(time, dt, state, deriv);
    theta = next[0];
    omega = next[1];
    time += dt;
}

double PendulumSimulator::getSmallAnglePeriod() const {
    return 2.0 * Constants::PI * std::sqrt(momentOfInertia / (mass * gravity * length));
}

} // namespace dfsim
