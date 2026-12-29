// GasMedium.h
#pragma once

#include <string>
#include "MathTypes.h"
#include "RigidBodyWorld.h"

namespace dfsim {

enum class GasType {
    AirWind = 0,       // M = 28.97 g/mol, gamma = 1.40, mu = 1.81e-5 Pa*s
    CarbonDioxide = 1, // M = 44.01 g/mol, gamma = 1.29, mu = 1.47e-5 Pa*s
    Helium = 2,        // M = 4.003 g/mol, gamma = 1.67, mu = 1.96e-5 Pa*s
    Nitrogen = 3,      // M = 28.01 g/mol, gamma = 1.40, mu = 1.76e-5 Pa*s
    Steam = 4,         // M = 18.02 g/mol, gamma = 1.33, mu = 1.25e-5 Pa*s
    Custom = 5
};

struct GasProperties {
    GasType type         = GasType::AirWind;
    std::string name     = "Air / Wind";
    double molarMass     = 0.02897;  // M (kg/mol)
    double gamma         = 1.40;     // Adiabatic index C_p / C_V
    double viscosity     = 1.81e-5;  // Dynamic viscosity mu (Pa*s)
    double pressurePa    = Constants::P_ATM;
    double temperatureK  = 293.15;

    // Ideal gas density rho = P * M / (R * T)
    double getDensity() const noexcept {
        return (pressurePa * molarMass) / (Constants::R_GAS * std::max(1.0, temperatureK));
    }

    // Speed of sound v_sound = sqrt(gamma * R * T / M)
    double getSoundSpeed() const noexcept {
        return std::sqrt((gamma * Constants::R_GAS * temperatureK) / std::max(1e-6, molarMass));
    }
};

GasProperties getGasPreset(GasType type);

class GasAerodynamics {
public:
    void setGas(const GasProperties& gas) { gas_ = gas; }
    GasProperties& getGasMutable() noexcept { return gas_; }
    const GasProperties& getGas() const noexcept { return gas_; }

    void setWindVelocity(const Vec3d& wind) { windVel_ = wind; }
    Vec3d getWindVelocity() const noexcept { return windVel_; }

    // Quadratic aerodynamic drag: F_d = -0.5 * rho * C_d * A * |v_rel| * v_rel
    Vec3d computeDragForce(const Vec3d& bodyVel, double dragCoeffCd, double crossSectionArea) const;

    // Buoyant lift in gas (e.g., Helium balloon in Air): F_b = (rho_ambient - rho_gas) * V * g
    static double computeGasBuoyancyForce(const GasProperties& ambientGas, const GasProperties& insideGas,
                                          double volumeM3);

    // Apply aerodynamic drag + wind gusts directly to all Dynamic bodies in RigidBodyWorld
    void applyAerodynamicForcesToWorld(RigidBodyWorld& world, double dragCoeffCd = 0.47) const;

private:
    GasProperties gas_ = getGasPreset(GasType::AirWind);
    Vec3d windVel_{0.0, 0.0, 0.0};
};

} // namespace dfsim
