// ThermoKineticEntropy.cpp
#include "dfsimulatorc++/ThermoKineticEntropy.h"
#include <cmath>
#include <algorithm>

namespace dfsim {

// =========================================================================
// HeatTransferSimulator (1D FVM)
// =========================================================================
HeatTransferSimulator::HeatTransferSimulator(int numCells, double wallThickness)
    : thickness_(wallThickness), heatSolver_(numCells, wallThickness) {}

void HeatTransferSimulator::setupCompositeWall(double ratioLayer1, double k1, double rho1, double c1,
                                               double k2, double rho2, double c2,
                                               double tempHotK, double tempColdK) {
    tHot_ = tempHotK;
    tCold_ = tempColdK;
    int n = heatSolver_.getNumCells();
    int splitIdx = static_cast<int>(clampDouble(ratioLayer1, 0.05, 0.95) * n);

    std::vector<double> initT(n, 0.5 * (tempHotK + tempColdK));
    for (int i = 0; i < n; ++i) {
        if (i < splitIdx) {
            heatSolver_.setCellThermalProperties(i, k1, rho1, c1);
        } else {
            heatSolver_.setCellThermalProperties(i, k2, rho2, c2);
        }
    }
    heatSolver_.setLeftBoundary(BoundaryType::Dirichlet, tempHotK);
    heatSolver_.setRightBoundary(BoundaryType::Dirichlet, tempColdK);
    heatSolver_.setInitialField(initT);

    double L1 = ratioLayer1 * thickness_;
    double L2 = (1.0 - ratioLayer1) * thickness_;
    rTotal_ = (L1 / k1) + (L2 / k2);
}

void HeatTransferSimulator::stepConductionFVM(double dt) {
    double maxDt = heatSolver_.computeMaxStableHeatDt();
    int subSteps = std::max(1, static_cast<int>(std::ceil(dt / maxDt)));
    double subDt = dt / subSteps;
    for (int s = 0; s < subSteps; ++s) {
        heatSolver_.stepHeatConduction(subDt);
    }
}

double HeatTransferSimulator::getAnalyticalSteadyStateFlux() const {
    return (tHot_ - tCold_) / std::max(1e-12, rTotal_);
}

double HeatTransferSimulator::computeNetRadiationWatts(double emissivity, double area, double tempObjK, double tempEnvK) {
    double tEnv4 = std::pow(tempEnvK, 4);
    double tObj4 = std::pow(tempObjK, 4);
    return Constants::SIGMA_SB * emissivity * area * (tEnv4 - tObj4);
}

// =========================================================================
// KineticGasSimulator
// =========================================================================
KineticGasSimulator::KineticGasSimulator() : rng_(42) {}

void KineticGasSimulator::initializeBox(int numParticles, double boxSize, double temperatureK, double molarMassKgMol) {
    boxSize_ = std::max(0.1, boxSize);
    molarMass_ = std::max(1e-4, molarMassKgMol);
    molecules_.resize(std::max(1, numParticles));

    double singleMass = molarMass_ / Constants::N_A;
    double sigmaV = std::sqrt(Constants::k_B * temperatureK / singleMass);
    double radius = 0.012 * boxSize_;

    std::uniform_real_distribution<double> posDist(radius, boxSize_ - radius);
    std::normal_distribution<double> velDist(0.0, sigmaV);

    for (auto& m : molecules_) {
        m.mass = singleMass;
        m.radius = radius;
        m.pos = {posDist(rng_), posDist(rng_), posDist(rng_)};
        m.vel = {velDist(rng_), velDist(rng_), velDist(rng_)};
    }
}

void KineticGasSimulator::stepCollisions(double dt) {
    const size_t n = molecules_.size();

    // 1. Advance positions and reflect elastically off container walls
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; ++i) {
        auto& m = molecules_[i];
        m.pos += m.vel * dt;

        if (m.pos.x < m.radius)            { m.pos.x = m.radius;            m.vel.x = std::abs(m.vel.x); }
        if (m.pos.x > boxSize_ - m.radius) { m.pos.x = boxSize_ - m.radius; m.vel.x = -std::abs(m.vel.x); }
        if (m.pos.y < m.radius)            { m.pos.y = m.radius;            m.vel.y = std::abs(m.vel.y); }
        if (m.pos.y > boxSize_ - m.radius) { m.pos.y = boxSize_ - m.radius; m.vel.y = -std::abs(m.vel.y); }
        if (m.pos.z < m.radius)            { m.pos.z = m.radius;            m.vel.z = std::abs(m.vel.z); }
        if (m.pos.z > boxSize_ - m.radius) { m.pos.z = boxSize_ - m.radius; m.vel.z = -std::abs(m.vel.z); }
    }

    // 2. Pairwise elastic hard-sphere collisions
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            Vec3d delta = molecules_[j].pos - molecules_[i].pos;
            double dist = delta.norm();
            double minDist = molecules_[i].radius + molecules_[j].radius;

            if (dist < minDist && dist > 1e-12) {
                Vec3d normal = delta / dist;
                double overlap = 0.5 * (minDist - dist);
                molecules_[i].pos -= normal * overlap;
                molecules_[j].pos += normal * overlap;

                Vec3d relVel = molecules_[j].vel - molecules_[i].vel;
                double velAlongNormal = relVel.dot(normal);
                if (velAlongNormal < 0.0) {
                    // Equal-mass elastic momentum exchange along collision normal
                    Vec3d impulse = normal * velAlongNormal;
                    molecules_[i].vel += impulse;
                    molecules_[j].vel -= impulse;
                }
            }
        }
    }
}

double KineticGasSimulator::maxwellPDF(double speed, double temperatureK, double molarMassKgMol) {
    if (speed <= 0.0 || temperatureK <= 0.0) return 0.0;
    double coeff = molarMassKgMol / (2.0 * Constants::PI * Constants::R_GAS * temperatureK);
    return 4.0 * Constants::PI * std::pow(coeff, 1.5) * (speed * speed) *
           std::exp(-(molarMassKgMol * speed * speed) / (2.0 * Constants::R_GAS * temperatureK));
}

double KineticGasSimulator::computeMostProbableSpeed(double temperatureK, double molarMassKgMol) {
    return std::sqrt(2.0 * Constants::R_GAS * temperatureK / molarMassKgMol);
}

double KineticGasSimulator::computeAverageSpeed(double temperatureK, double molarMassKgMol) {
    return std::sqrt(8.0 * Constants::R_GAS * temperatureK / (Constants::PI * molarMassKgMol));
}

double KineticGasSimulator::computeRmsSpeed(double temperatureK, double molarMassKgMol) {
    return std::sqrt(3.0 * Constants::R_GAS * temperatureK / molarMassKgMol);
}

double KineticGasSimulator::computeMeanFreePath(double diameterM, double pressurePa, double temperatureK) {
    return (Constants::k_B * temperatureK) /
           (std::sqrt(2.0) * Constants::PI * diameterM * diameterM * std::max(1e-12, pressurePa));
}

double KineticGasSimulator::measureInstantaneousTemperatureK() const {
    if (molecules_.empty()) return 0.0;
    double totalKE = 0.0;
    for (const auto& m : molecules_) {
        totalKE += 0.5 * m.mass * m.vel.normSq();
    }
    double avgKE = totalKE / static_cast<double>(molecules_.size());
    return (2.0 * avgKE) / (3.0 * Constants::k_B);
}

std::vector<double> KineticGasSimulator::getParticleSpeeds() const {
    std::vector<double> speeds(molecules_.size());
    for (size_t i = 0; i < molecules_.size(); ++i) {
        speeds[i] = molecules_[i].vel.norm();
    }
    return speeds;
}

// =========================================================================
// EntropyCarnotSimulator
// =========================================================================
CarnotMetrics EntropyCarnotSimulator::evaluateCarnotEngine(double tempHotK, double tempColdK, double qHighAbsorbed) {
    CarnotMetrics m;
    double tH = std::max(1e-3, tempHotK);
    double tL = clampDouble(tempColdK, 1e-4, tH);
    m.efficiencyCarnot = 1.0 - (tL / tH);
    m.workNet = m.efficiencyCarnot * qHighAbsorbed;
    m.qLowRejected = qHighAbsorbed - m.workNet;
    m.copRefrigerator = (tH > tL) ? (tL / (tH - tL)) : 1e9;
    m.deltaSTotalCycle = -(qHighAbsorbed / tH) + (m.qLowRejected / tL);
    return m;
}

double EntropyCarnotSimulator::computeIdealGasEntropyChange(double moles, double cV,
                                                           double tInitK, double tFinalK,
                                                           double vInit, double vFinal) {
    return moles * cV * std::log(tFinalK / tInitK) +
           moles * Constants::R_GAS * std::log(vFinal / vInit);
}

double EntropyCarnotSimulator::computeLogMultiplicity(int totalN, int nLeft) {
    int nRight = totalN - nLeft;
    if (nLeft < 0 || nRight < 0) return 0.0;
    return factorialLog(totalN) - factorialLog(nLeft) - factorialLog(nRight);
}

double EntropyCarnotSimulator::computeBoltzmannEntropy(int totalN, int nLeft) {
    return Constants::k_B * computeLogMultiplicity(totalN, nLeft);
}

} // namespace dfsim
