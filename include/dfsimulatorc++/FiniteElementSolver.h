// FiniteElementSolver.h
#pragma once

#include <vector>
#include <string>
#include <array>
#include <cmath>
#include <algorithm>
#include "MathTypes.h"

namespace dfsim {

enum class FemMaterialModel {
    LinearElastic = 0, // Hookean / Saint Venant-Kirchhoff (steel beams, aluminum plates)
    NeoHookean    = 1  // Hyperelastic compressible Neo-Hookean (rubber tires, silicone shells)
};

struct FemMaterial {
    FemMaterialModel model = FemMaterialModel::LinearElastic;
    std::string name       = "Structural Steel";
    double youngsModulus   = 2.0e7;   // E (Pa) - scaled for real-time explicit integration
    double poissonsRatio   = 0.30;    // nu in [0.0, 0.48]
    double density         = 1200.0;  // rho (kg/m^3)
    double dampingAlpha    = 0.85;    // Mass-proportional Rayleigh damping (1/s)
    double dampingBeta     = 0.002;   // Stiffness-proportional damping (s)

    double lameLambda() const noexcept {
        return (youngsModulus * poissonsRatio) / ((1.0 + poissonsRatio) * (1.0 - 2.0 * poissonsRatio));
    }
    double shearModulusMu() const noexcept {
        return youngsModulus / (2.0 * (1.0 + poissonsRatio));
    }
};

struct FemNode {
    Vec3d restPos{0.0, 0.0, 0.0};    // Reference configuration X
    Vec3d pos{0.0, 0.0, 0.0};        // Current deformed position x(t)
    Vec3d vel{0.0, 0.0, 0.0};        // Nodal velocity v(t)
    Vec3d extForce{0.0, 0.0, 0.0};   // Applied external load (N)
    Vec3d intForce{0.0, 0.0, 0.0};   // Internal elastic restoring force (N)
    double mass            = 1.0;    // Lumped nodal mass (kg)
    double invMass         = 1.0;    // 0.0 if fixed Dirichlet boundary condition
    double vonMisesStress  = 0.0;    // Nodal averaged von Mises stress (Pa)
    double principalStrain = 0.0;    // Maximum principal Green-Lagrange strain
    bool fixed             = false;  // Dirichlet clamp flag
};

// 4-Node Linear Tetrahedron (3D) or 3-Node Triangle extruded along Z (2.5D/3D)
struct FemTetraElement {
    std::array<int, 4> nodeIdx{0, 1, 2, 3};
    double restVolume = 0.0;
    double invDm[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; // Inverse reference shape matrix D_m^{-1} (3x3 row-major)
    double elementVonMises  = 0.0;
    double elementMaxStrain = 0.0;
    bool broken             = false;
    bool justFractured      = false;
};

class FiniteElementSolver {
public:
    FiniteElementSolver() = default;

    void clear();
    void setMaterial(const FemMaterial& mat) { mat_ = mat; }
    const FemMaterial& getMaterial() const noexcept { return mat_; }
    void setGravity(const Vec3d& g) { gravity_ = g; }

    // Manual mesh construction
    int addNode(const Vec3d& restPos, bool fixed = false);
    void addTetrahedron(int n0, int n1, int n2, int n3);
    void finalizeMesh(); // Computes lumped nodal masses & reference shape inverses D_m^{-1}

    // Built-in parametric geometry builders (Beams, Plates, Cylindrical Rubber Shells)
    void buildCantileverBeam(int nx, int ny, int nz, double lengthX, double heightY, double widthZ);
    void buildDeformablePlate(int nx, int nz, double widthX, double depthZ, double thicknessY, bool clampAllEdges = false);
    void buildCylindricalShell(int nCirc, int nLayers, double innerR, double outerR, double widthZ, bool clampInnerRim = true);

    // Interactive forces & ground contact
    void clearExternalForces();
    void applyPointLoad(const Vec3d& worldTarget, const Vec3d& forceN, double radius);

    // Sub-stepped Symplectic Euler explicit FEM integration
    void step(double dt, int subSteps = 12, double floorY = -1e9);

    // Accessors for Rendering (Jet Colormap Stress/Strain) & ImPlot Telemetry
    const std::vector<FemNode>& getNodes() const noexcept { return nodes_; }
    std::vector<FemNode>& getNodesMutable() noexcept { return nodes_; }
    const std::vector<FemTetraElement>& getElements() const noexcept { return elements_; }

    double getMaxDisplacement() const;
    double getMaxVonMisesStress() const;
    double getMaxPrincipalStrain() const;
    double getTotalElasticStrainEnergy() const;

    // Element Fracture / Erosion Controls (for ballistic armor penetration & brittle failure)
    void setFractureCriterion(bool enabled, double ultimateStressPa, double ultimateStrain = 0.35);
    bool isFractureEnabled() const noexcept { return enableFracture_; }
    int getBrokenElementCount() const;
    double getIntactVolumeFraction() const;
    std::vector<Vec3d> consumeNewlyFracturedCenters();

private:
    static void invert3x3(const double m[9], double invOut[9]);
    static void matMul3x3(const double A[9], const double B[9], double C[9]);
    void computeElementForcesAndStress(FemTetraElement& el, double& outStrainEnergy);

    FemMaterial mat_;
    Vec3d gravity_{0.0, -9.81, 0.0};
    std::vector<FemNode> nodes_;
    std::vector<FemTetraElement> elements_;

    bool enableFracture_     = false;
    double fractureStressPa_ = 1.5e7;
    double fractureStrain_   = 0.35;
};


} // namespace dfsim

