// FVM1D.cpp
#include "dfsimulatorc++/FVM1D.h"
#include <algorithm>
#include <cmath>

namespace dfsim {

FVM1D::FVM1D(int numCells, double domainLength)
    : nCells_(std::max(3, numCells)),
      length_(std::max(1e-6, domainLength)),
      dx_(length_ / nCells_),
      u_(nCells_, 0.0),
      v_(nCells_, 0.0),
      k_(nCells_, 1.0),
      rhoC_(nCells_, 1.0),
      cSq_(nCells_, 1.0) {}

void FVM1D::reset() {
    std::fill(u_.begin(), u_.end(), 0.0);
    std::fill(v_.begin(), v_.end(), 0.0);
}

void FVM1D::setCellThermalProperties(int cellIdx, double conductivity_k, double density_rho, double specificHeat_c) {
    if (cellIdx >= 0 && cellIdx < nCells_) {
        k_[cellIdx] = std::max(1e-9, conductivity_k);
        rhoC_[cellIdx] = std::max(1e-9, density_rho * specificHeat_c);
    }
}

void FVM1D::setUniformWaveSpeed(double waveSpeed) {
    std::fill(cSq_.begin(), cSq_.end(), waveSpeed * waveSpeed);
}

void FVM1D::setLeftBoundary(BoundaryType type, double value) {
    leftType_ = type;
    leftVal_ = value;
}

void FVM1D::setRightBoundary(BoundaryType type, double value) {
    rightType_ = type;
    rightVal_ = value;
}

void FVM1D::setInitialField(const std::vector<double>& values) {
    size_t count = std::min(u_.size(), values.size());
    for (size_t i = 0; i < count; ++i) u_[i] = values[i];
}

void FVM1D::setInitialVelocity(const std::vector<double>& velocities) {
    size_t count = std::min(v_.size(), velocities.size());
    for (size_t i = 0; i < count; ++i) v_[i] = velocities[i];
}

double FVM1D::computeMaxStableHeatDt() const {
    double maxAlpha = 1e-12;
    for (int i = 0; i < nCells_; ++i) {
        double alpha = k_[i] / rhoC_[i];
        if (alpha > maxAlpha) maxAlpha = alpha;
    }
    return 0.45 * (dx_ * dx_) / maxAlpha;
}

double FVM1D::computeMaxStableWaveDt() const {
    double maxC = 1e-9;
    for (int i = 0; i < nCells_; ++i) {
        double c = std::sqrt(cSq_[i]);
        if (c > maxC) maxC = c;
    }
    return 0.85 * dx_ / maxC;
}

void FVM1D::stepHeatConduction(double dt) {
    // Harmonic mean conductivity across cell faces ensures exact flux continuity across composite interfaces
    std::vector<double> faceFlux(nCells_ + 1, 0.0);

    // Left boundary face (x = 0, distance dx/2 to cell 0 center)
    if (leftType_ == BoundaryType::Dirichlet) {
        faceFlux[0] = -k_[0] * (u_[0] - leftVal_) / (0.5 * dx_);
    } else {
        faceFlux[0] = 0.0; // Insulated Neumann
    }

    // Interior faces i = 1 .. nCells_ - 1
    #pragma omp parallel for schedule(static)
    for (int i = 1; i < nCells_; ++i) {
        double kHarmonic = (2.0 * k_[i - 1] * k_[i]) / (k_[i - 1] + k_[i]);
        faceFlux[i] = -kHarmonic * (u_[i] - u_[i - 1]) / dx_;
    }

    // Right boundary face (x = L, distance dx/2 from cell nCells_-1 center)
    if (rightType_ == BoundaryType::Dirichlet) {
        faceFlux[nCells_] = -k_[nCells_ - 1] * (rightVal_ - u_[nCells_ - 1]) / (0.5 * dx_);
    } else {
        faceFlux[nCells_] = 0.0;
    }

    // Conservative finite-volume cell update: rho*c * du_i/dt = (Flux_left - Flux_right) / dx
    #pragma omp parallel for schedule(static)
    for (int i = 0; i < nCells_; ++i) {
        double netHeatRate = (faceFlux[i] - faceFlux[i + 1]) / dx_;
        u_[i] += (dt / rhoC_[i]) * netHeatRate;
    }
}

void FVM1D::stepWaveEquation(double dt) {
    // Leapfrog FVM update for d^2u/dt^2 = d/dx(c^2 * du/dx)
    std::vector<double> faceFlux(nCells_ + 1, 0.0);

    if (leftType_ == BoundaryType::Dirichlet) {
        faceFlux[0] = cSq_[0] * (u_[0] - leftVal_) / (0.5 * dx_);
    } else {
        faceFlux[0] = 0.0;
    }

    #pragma omp parallel for schedule(static)
    for (int i = 1; i < nCells_; ++i) {
        double cSqFace = 0.5 * (cSq_[i - 1] + cSq_[i]);
        faceFlux[i] = cSqFace * (u_[i] - u_[i - 1]) / dx_;
    }

    if (rightType_ == BoundaryType::Dirichlet) {
        faceFlux[nCells_] = cSq_[nCells_ - 1] * (rightVal_ - u_[nCells_ - 1]) / (0.5 * dx_);
    } else {
        faceFlux[nCells_] = 0.0;
    }

    #pragma omp parallel for schedule(static)
    for (int i = 0; i < nCells_; ++i) {
        double accel = (faceFlux[i + 1] - faceFlux[i]) / dx_;
        v_[i] += accel * dt;
    }

    #pragma omp parallel for schedule(static)
    for (int i = 0; i < nCells_; ++i) {
        u_[i] += v_[i] * dt;
    }
}

double FVM1D::computeBoundaryFluxLeft() const {
    if (leftType_ == BoundaryType::Neumann) return 0.0;
    return -k_[0] * (u_[0] - leftVal_) / (0.5 * dx_);
}

double FVM1D::computeBoundaryFluxRight() const {
    if (rightType_ == BoundaryType::Neumann) return 0.0;
    return -k_[nCells_ - 1] * (rightVal_ - u_[nCells_ - 1]) / (0.5 * dx_);
}

} // namespace dfsim
