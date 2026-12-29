#include "dfsimulatorc++/GasMedium.h"
#include <cmath>
#include <algorithm>

namespace dfsim {

GasProperties getGasPreset(GasType type) {
    GasProperties gp;
    gp.type         = type;
    gp.pressurePa   = Constants::P_ATM;
    gp.temperatureK = 293.15;

    switch (type) {
        case GasType::AirWind:
            gp.name      = "Air / Wind";
            gp.molarMass = 0.02897;
            gp.gamma     = 1.40;
            gp.viscosity = 1.81e-5;
            break;
        case GasType::CarbonDioxide:
            gp.name      = "Carbon Dioxide (CO2)";
            gp.molarMass = 0.04401;
            gp.gamma     = 1.29;
            gp.viscosity = 1.47e-5;
            break;
        case GasType::Helium:
            gp.name      = "Helium (He)";
            gp.molarMass = 0.0040026;
            gp.gamma     = 1.67;
            gp.viscosity = 1.96e-5;
            break;
        case GasType::Nitrogen:
            gp.name      = "Nitrogen (N2)";
            gp.molarMass = 0.028013;
            gp.gamma     = 1.40;
            gp.viscosity = 1.76e-5;
            break;
        case GasType::Steam:
            gp.name      = "Water Vapor / Steam (H2O)";
            gp.molarMass = 0.018015;
            gp.gamma     = 1.33;
            gp.viscosity = 1.25e-5;
            break;
        case GasType::Custom:
        default:
            gp.name      = "Custom Gas";
            gp.molarMass = 0.02900;
            gp.gamma     = 1.40;
            gp.viscosity = 1.80e-5;
            break;
    }
    return gp;
}

Vec3d GasAerodynamics::computeDragForce(const Vec3d& bodyVel, double dragCoeffCd,
                                        double crossSectionArea) const {
    Vec3d vRel = bodyVel - windVel_;
    double speed = vRel.norm();
    if (speed < 1e-12) return {0.0, 0.0, 0.0};

    double rho = gas_.getDensity();
    double dragMag = 0.5 * rho * std::max(0.0, dragCoeffCd) * std::max(0.0, crossSectionArea) * speed * speed;
    return -vRel.normalized() * dragMag;
}

double GasAerodynamics::computeGasBuoyancyForce(const GasProperties& ambientGas,
                                                const GasProperties& insideGas,
                                                double volumeM3) {
    double deltaRho = ambientGas.getDensity() - insideGas.getDensity();
    return deltaRho * std::max(0.0, volumeM3) * Constants::g_EARTH;
}

void GasAerodynamics::applyAerodynamicForcesToWorld(RigidBodyWorld& world, double dragCoeffCd) const {
    auto& bodies = world.getBodiesMutable();
    for (auto& b : bodies) {
        if (b.bodyType != BodyType::Dynamic) continue;

        double crossArea = 0.0;
        if (b.shapeType == ShapeType::Circle2D || b.shapeType == ShapeType::Sphere3D) {
            crossArea = Constants::PI * b.radius * b.radius;
        } else if (b.shapeType == ShapeType::Box2D) {
            crossArea = (2.0 * b.halfExtents.x) * (2.0 * b.halfExtents.y);
        } else if (b.shapeType == ShapeType::Box3D) {
            crossArea = (2.0 * b.halfExtents.x) * (2.0 * b.halfExtents.y);
        } else {
            double r = b.getBoundingRadius();
            crossArea = Constants::PI * r * r;
        }

        b.forceAccum += computeDragForce(b.vel, dragCoeffCd, crossArea);
    }
}

} // namespace dfsim
