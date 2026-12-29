// ThermoKineticEntropy.h
#pragma once

#include <vector>
#include <random>
#include "FVM1D.h"
#include "MathTypes.h"

namespace dfsim {

// --- Chapter XIV (Halliday Ch. 18): Composite Wall FVM Heat Conduction & Radiation ---
class HeatTransferSimulator {
public:
    HeatTransferSimulator(int numCells = 100, double wallThickness = 0.20);

    // Setup two-layer composite slab (e.g., Wood + Brick) with FVM
    void setupCompositeWall(double ratioLayer1, double k1, double rho1, double c1,
                            double k2, double rho2, double c2,
                            double tempHotK, double tempColdK);
    void stepConductionFVM(double dt);

    double getAnalyticalSteadyStateFlux() const;
    static double computeNetRadiationWatts(double emissivity, double area, double tempObjK, double tempEnvK);

    const std::vector<double>& getTemperatureProfile() const { return heatSolver_.getField(); }
    double getCellX(int i) const { return heatSolver_.getCellCenter(i); }
    int getNumCells() const { return heatSolver_.getNumCells(); }

private:
    double thickness_;
    double rTotal_ = 1.0;
    double tHot_ = 300.0;
    double tCold_ = 273.15;
    FVM1D heatSolver_;
};

// --- Chapter XV (Halliday Ch. 19): Kinetic Theory & Hard-Sphere Gas Box ---
struct GasMolecule {
    Vec3d pos;
    Vec3d vel;
    double mass = 4.65e-26; // N2 molecule default (kg)
    double radius = 0.015;
};

class KineticGasSimulator {
public:
    KineticGasSimulator();

    void initializeBox(int numParticles, double boxSize, double temperatureK, double molarMassKgMol);
    void stepCollisions(double dt);

    // Analytical Maxwell-Boltzmann distribution & characteristic speeds
    static double maxwellPDF(double speed, double temperatureK, double molarMassKgMol);
    static double computeMostProbableSpeed(double temperatureK, double molarMassKgMol);
    static double computeAverageSpeed(double temperatureK, double molarMassKgMol);
    static double computeRmsSpeed(double temperatureK, double molarMassKgMol);
    static double computeMeanFreePath(double diameterM, double pressurePa, double temperatureK);

    // Measured quantities from live simulated particles
    double measureInstantaneousTemperatureK() const;
    std::vector<double> getParticleSpeeds() const;
    const std::vector<GasMolecule>& getMolecules() const noexcept { return molecules_; }
    double getBoxSize() const noexcept { return boxSize_; }

private:
    double boxSize_ = 1.0;
    double molarMass_ = 0.028;
    std::vector<GasMolecule> molecules_;
    std::mt19937_64 rng_;
};

// --- Chapter XVI (Halliday Ch. 20): Carnot Cycle & Statistical Microstate Entropy ---
struct CarnotMetrics {
    double efficiencyCarnot = 0.0;
    double workNet = 0.0;
    double qLowRejected = 0.0;
    double copRefrigerator = 0.0;
    double deltaSTotalCycle = 0.0;
};

class EntropyCarnotSimulator {
public:
    static CarnotMetrics evaluateCarnotEngine(double tempHotK, double tempColdK, double qHighAbsorbed);
    static double computeIdealGasEntropyChange(double moles, double cV, double tInitK, double tFinalK,
                                               double vInit, double vFinal);

    // Statistical multiplicity W = N! / (n1! * n2!) and Boltzmann entropy S = k_B * ln(W)
    static double computeLogMultiplicity(int totalN, int nLeft);
    static double computeBoltzmannEntropy(int totalN, int nLeft);
};

} // namespace dfsim

