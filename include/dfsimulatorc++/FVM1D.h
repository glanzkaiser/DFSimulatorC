// FVM1D.h
#pragma once

#include <vector>

namespace dfsim {

enum class BoundaryType {
    Dirichlet, // Fixed value at boundary (e.g., fixed temperature T_H / T_C or fixed wave node y=0)
    Neumann    // Zero-flux / insulated boundary (dT/dx = 0 or free wave antinode dy/dx = 0)
};

// Conservative 1D Finite Volume Method (FVM) solver supporting:
// 1. Parabolic Heat Conduction PDE: rho*c * dT/dt = d/dx(k * dT/dx) (Composite slabs, Ch. 18)
// 2. Hyperbolic Acoustic/String Wave PDE: d^2u/dt^2 = d/dx(c^2 * du/dx) (Ch. 16-17)
class FVM1D {
public:
    FVM1D(int numCells, double domainLength);

    void reset();

    // Configure composite thermal slab properties per cell
    void setCellThermalProperties(int cellIdx, double conductivity_k, double density_rho, double specificHeat_c);
    void setUniformWaveSpeed(double waveSpeed);

    // Boundary conditions
    void setLeftBoundary(BoundaryType type, double value);
    void setRightBoundary(BoundaryType type, double value);

    // Initial field conditions
    void setInitialField(const std::vector<double>& values);
    void setInitialVelocity(const std::vector<double>& velocities);

    // Conservative FVM explicit time steps (CFL-checked)
    double computeMaxStableHeatDt() const;
    double computeMaxStableWaveDt() const;
    void stepHeatConduction(double dt);
    void stepWaveEquation(double dt);

    // Diagnostics & Getters
    int getNumCells() const noexcept { return nCells_; }
    double getDx() const noexcept { return dx_; }
    double getCellCenter(int i) const noexcept { return (i + 0.5) * dx_; }
    const std::vector<double>& getField() const noexcept { return u_; }
    const std::vector<double>& getFieldVelocity() const noexcept { return v_; }
    double computeBoundaryFluxLeft() const;
    double computeBoundaryFluxRight() const;

private:
    int nCells_;
    double length_;
    double dx_;

    std::vector<double> u_;     // Cell-averaged scalar field (Temperature T or Wave displacement y)
    std::vector<double> v_;     // Cell-averaged time derivative du/dt (for wave equation)
    std::vector<double> k_;     // Cell thermal conductivity (W / m K)
    std::vector<double> rhoC_;  // Volumetric heat capacity rho * c (J / m^3 K)
    std::vector<double> cSq_;   // Wave speed squared v_wave^2 (m^2 / s^2)

    BoundaryType leftType_  = BoundaryType::Dirichlet;
    BoundaryType rightType_ = BoundaryType::Dirichlet;
    double leftVal_         = 0.0;
    double rightVal_        = 0.0;
};

} // namespace dfsim

