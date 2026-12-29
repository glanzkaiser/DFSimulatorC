// WavesAcoustics.h
#pragma once

#include <vector>
#include "FVM1D.h"
#include "MathTypes.h"

namespace dfsim {

enum class PipeBoundaryMode {
    OpenOpen,   // All harmonics n = 1, 2, 3, ... (f_n = n * v / 2L)
    ClosedOpen  // Odd harmonics n = 1, 3, 5, ... (f_n = n * v / 4L)
};

class WaveAcousticsSimulator {
public:
    WaveAcousticsSimulator(int numCells = 200, double length = 1.0);

    // Chapter XII (Halliday Ch. 16): Stretched String & Standing Waves
    void configureString(double tension, double linearDensity, PipeBoundaryMode boundaryMode);
    void excitePluck(double centerRatio, double widthRatio, double amplitude);
    void exciteHarmonic(int harmonicN, double amplitude);
    void stepStringFVM(double dt);

    double getStringWaveSpeed() const;
    double getHarmonicFrequency(int n) const;
    const std::vector<double>& getStringDisplacement() const { return stringSolver_.getField(); }
    double getCellX(int i) const { return stringSolver_.getCellCenter(i); }
    int getNumCells() const { return stringSolver_.getNumCells(); }

    // Chapter XIII (Halliday Ch. 17): Sound Intensity, Decibels, Beats, Doppler & Shock Waves
    static double computeSoundSpeedFluid(double bulkModulus, double density);
    static double computeDecibelLevel(double intensity);
    static double computeIntensityFromDecibel(double betaDb);
    static double computeBeatFrequency(double f1, double f2);
    static double computeDopplerFrequency(double fSource, double vSound, double vDetector, bool detectorToward,
                                          double vSource, bool sourceToward);
    static double computeMachConeHalfAngleRad(double vSound, double vSource);

private:
    double length_ = 1.0;
    double tension_ = 100.0;
    double linearDensity_ = 0.001;
    PipeBoundaryMode mode_ = PipeBoundaryMode::OpenOpen;
    FVM1D stringSolver_;
};

} // namespace dfsim

