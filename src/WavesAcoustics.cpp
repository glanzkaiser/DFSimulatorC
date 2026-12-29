// WavesAcoustics.cpp
#include "dfsimulatorc++/WavesAcoustics.h"
#include <cmath>
#include <algorithm>

namespace dfsim {

WaveAcousticsSimulator::WaveAcousticsSimulator(int numCells, double length)
    : length_(length), stringSolver_(numCells, length) {
    configureString(100.0, 0.001, PipeBoundaryMode::OpenOpen);
}

void WaveAcousticsSimulator::configureString(double tension, double linearDensity, PipeBoundaryMode boundaryMode) {
    tension_ = std::max(1e-6, tension);
    linearDensity_ = std::max(1e-9, linearDensity);
    mode_ = boundaryMode;

    double v = getStringWaveSpeed();
    stringSolver_.setUniformWaveSpeed(v);
    stringSolver_.setLeftBoundary(BoundaryType::Dirichlet, 0.0);
    if (mode_ == PipeBoundaryMode::OpenOpen) {
        stringSolver_.setRightBoundary(BoundaryType::Dirichlet, 0.0);
    } else {
        stringSolver_.setRightBoundary(BoundaryType::Neumann, 0.0);
    }
}

void WaveAcousticsSimulator::excitePluck(double centerRatio, double widthRatio, double amplitude) {
    int n = stringSolver_.getNumCells();
    std::vector<double> u0(n, 0.0);
    std::vector<double> v0(n, 0.0);
    double x0 = centerRatio * length_;
    double sigma = std::max(1e-4, widthRatio * length_);

    for (int i = 0; i < n; ++i) {
        double x = stringSolver_.getCellCenter(i);
        double dx = x - x0;
        u0[i] = amplitude * std::exp(-(dx * dx) / (2.0 * sigma * sigma));
    }
    stringSolver_.setInitialField(u0);
    stringSolver_.setInitialVelocity(v0);
}

void WaveAcousticsSimulator::exciteHarmonic(int harmonicN, double amplitude) {
    int n = stringSolver_.getNumCells();
    std::vector<double> u0(n, 0.0);
    std::vector<double> v0(n, 0.0);

    for (int i = 0; i < n; ++i) {
        double x = stringSolver_.getCellCenter(i);
        if (mode_ == PipeBoundaryMode::OpenOpen) {
            u0[i] = amplitude * std::sin(harmonicN * Constants::PI * x / length_);
        } else {
            u0[i] = amplitude * std::sin((2 * harmonicN - 1) * 0.5 * Constants::PI * x / length_);
        }
    }
    stringSolver_.setInitialField(u0);
    stringSolver_.setInitialVelocity(v0);
}

void WaveAcousticsSimulator::stepStringFVM(double dt) {
    double maxDt = stringSolver_.computeMaxStableWaveDt();
    int subSteps = std::max(1, static_cast<int>(std::ceil(dt / maxDt)));
    double subDt = dt / subSteps;
    for (int s = 0; s < subSteps; ++s) {
        stringSolver_.stepWaveEquation(subDt);
    }
}

double WaveAcousticsSimulator::getStringWaveSpeed() const {
    return std::sqrt(tension_ / linearDensity_);
}

double WaveAcousticsSimulator::getHarmonicFrequency(int n) const {
    double v = getStringWaveSpeed();
    if (mode_ == PipeBoundaryMode::OpenOpen) {
        return (n * v) / (2.0 * length_);
    }
    return ((2 * n - 1) * v) / (4.0 * length_);
}

double WaveAcousticsSimulator::computeSoundSpeedFluid(double bulkModulus, double density) {
    return std::sqrt(bulkModulus / std::max(1e-9, density));
}

double WaveAcousticsSimulator::computeDecibelLevel(double intensity) {
    return 10.0 * std::log10(std::max(1e-30, intensity) / Constants::I_0_SOUND);
}

double WaveAcousticsSimulator::computeIntensityFromDecibel(double betaDb) {
    return Constants::I_0_SOUND * std::pow(10.0, betaDb / 10.0);
}

double WaveAcousticsSimulator::computeBeatFrequency(double f1, double f2) {
    return std::abs(f1 - f2);
}

double WaveAcousticsSimulator::computeDopplerFrequency(double fSource, double vSound,
                                                       double vDetector, bool detectorToward,
                                                       double vSource, bool sourceToward) {
    double num = detectorToward ? (vSound + vDetector) : (vSound - vDetector);
    double den = sourceToward   ? (vSound - vSource)   : (vSound + vSource);
    return fSource * (num / std::max(1e-6, den));
}

double WaveAcousticsSimulator::computeMachConeHalfAngleRad(double vSound, double vSource) {
    if (vSource <= vSound) return 0.5 * Constants::PI;
    return std::asin(vSound / vSource);
}

} // namespace dfsim
