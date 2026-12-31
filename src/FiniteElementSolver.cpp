// FiniteElementSolver.cpp
#include "dfsimulatorc++/FiniteElementSolver.h"

namespace dfsim {

void FiniteElementSolver::clear() {
    nodes_.clear();
    elements_.clear();
}

int FiniteElementSolver::addNode(const Vec3d& restPos, bool fixed) {
    FemNode n;
    n.restPos = restPos;
    n.pos     = restPos;
    n.fixed   = fixed;
    n.invMass = fixed ? 0.0 : 1.0;
    nodes_.push_back(n);
    return static_cast<int>(nodes_.size() - 1);
}

void FiniteElementSolver::addTetrahedron(int n0, int n1, int n2, int n3) {
    FemTetraElement el;
    el.nodeIdx = {n0, n1, n2, n3};
    elements_.push_back(el);
}

void FiniteElementSolver::invert3x3(const double m[9], double invOut[9]) {
    double c00 =  (m[4] * m[8] - m[5] * m[7]);
    double c01 = -(m[3] * m[8] - m[5] * m[6]);
    double c02 =  (m[3] * m[7] - m[4] * m[6]);

    double c10 = -(m[1] * m[8] - m[2] * m[7]);
    double c11 =  (m[0] * m[8] - m[2] * m[6]);
    double c12 = -(m[0] * m[7] - m[1] * m[6]);

    double c20 =  (m[1] * m[5] - m[2] * m[4]);
    double c21 = -(m[0] * m[5] - m[2] * m[3]);
    double c22 =  (m[0] * m[4] - m[1] * m[3]);

    double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (std::abs(det) < 1e-14) {
        for (int i = 0; i < 9; ++i) invOut[i] = (i % 4 == 0) ? 1.0 : 0.0;
        return;
    }
    double invDet = 1.0 / det;
    invOut[0] = c00 * invDet; invOut[1] = c10 * invDet; invOut[2] = c20 * invDet;
    invOut[3] = c01 * invDet; invOut[4] = c11 * invDet; invOut[5] = c21 * invDet;
    invOut[6] = c02 * invDet; invOut[7] = c12 * invDet; invOut[8] = c22 * invDet;
}

void FiniteElementSolver::matMul3x3(const double A[9], const double B[9], double C[9]) {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            C[r * 3 + c] = A[r * 3 + 0] * B[0 * 3 + c]
                         + A[r * 3 + 1] * B[1 * 3 + c]
                         + A[r * 3 + 2] * B[2 * 3 + c];
        }
    }
}

void FiniteElementSolver::finalizeMesh() {
    for (auto& n : nodes_) n.mass = 0.0;

    for (auto& el : elements_) {
        Vec3d x0 = nodes_[el.nodeIdx[0]].restPos;
        Vec3d x1 = nodes_[el.nodeIdx[1]].restPos;
        Vec3d x2 = nodes_[el.nodeIdx[2]].restPos;
        Vec3d x3 = nodes_[el.nodeIdx[3]].restPos;

        Vec3d e1 = x1 - x0;
        Vec3d e2 = x2 - x0;
        Vec3d e3 = x3 - x0;

        double Dm[9] = {
            e1.x, e2.x, e3.x,
            e1.y, e2.y, e3.y,
            e1.z, e2.z, e3.z
        };
        double det = e1.dot(e2.cross(e3));
        el.restVolume = std::abs(det) / 6.0;
        invert3x3(Dm, el.invDm);

        double quarterMass = 0.25 * mat_.density * el.restVolume;
        for (int k = 0; k < 4; ++k) {
            nodes_[el.nodeIdx[k]].mass += quarterMass;
        }
    }

    for (auto& n : nodes_) {
        if (n.fixed || n.mass <= 1e-12) {
            n.invMass = 0.0;
        } else {
            n.invMass = 1.0 / n.mass;
        }
    }
}

void FiniteElementSolver::buildCantileverBeam(int nx, int ny, int nz,
                                              double lengthX, double heightY, double widthZ) {
    clear();
    nx = std::max(2, nx);
    ny = std::max(1, ny);
    nz = std::max(1, nz);

    auto nid = [&](int i, int j, int k) { return (k * (ny + 1) + j) * (nx + 1) + i; };

    for (int k = 0; k <= nz; ++k) {
        double z = -0.5 * widthZ + (widthZ * k) / nz;
        for (int j = 0; j <= ny; ++j) {
            double y = -0.5 * heightY + (heightY * j) / ny;
            for (int i = 0; i <= nx; ++i) {
                double x = (lengthX * i) / nx;
                bool clamped = (i == 0); // Clamp left root wall x = 0
                addNode({x, y, z}, clamped);
            }
        }
    }

    // Subdivide each hexahedral cell into 5 orientation-consistent tetrahedra
    for (int k = 0; k < nz; ++k) {
        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                int v000 = nid(i, j, k),         v100 = nid(i + 1, j, k);
                int v010 = nid(i, j + 1, k),     v110 = nid(i + 1, j + 1, k);
                int v001 = nid(i, j, k + 1),     v101 = nid(i + 1, j, k + 1);
                int v011 = nid(i, j + 1, k + 1), v111 = nid(i + 1, j + 1, k + 1);

                addTetrahedron(v000, v100, v010, v001);
                addTetrahedron(v100, v110, v010, v111);
                addTetrahedron(v100, v001, v101, v111);
                addTetrahedron(v010, v001, v011, v111);
                addTetrahedron(v100, v010, v001, v111);
            }
        }
    }
    finalizeMesh();
}

void FiniteElementSolver::buildDeformablePlate(int nx, int nz,
                                               double widthX, double depthZ, double thicknessY,
                                               bool clampAllEdges) {
    clear();
    nx = std::max(2, nx);
    nz = std::max(2, nz);

    auto nid = [&](int i, int j, int k) { return (k * 2 + j) * (nx + 1) + i; };

    for (int k = 0; k <= nz; ++k) {
        double z = -0.5 * depthZ + (depthZ * k) / nz;
        for (int j = 0; j <= 1; ++j) {
            double y = -0.5 * thicknessY + thicknessY * j;
            for (int i = 0; i <= nx; ++i) {
                double x = -0.5 * widthX + (widthX * i) / nx;
                bool clamped = clampAllEdges
                    ? (i == 0 || i == nx || k == 0 || k == nz)
                    : (i == 0 || i == nx); // Simply clamped on left/right edges
                addNode({x, y, z}, clamped);
            }
        }
    }

    for (int k = 0; k < nz; ++k) {
        for (int i = 0; i < nx; ++i) {
            int v000 = nid(i, 0, k),     v100 = nid(i + 1, 0, k);
            int v010 = nid(i, 1, k),     v110 = nid(i + 1, 1, k);
            int v001 = nid(i, 0, k + 1), v101 = nid(i + 1, 0, k + 1);
            int v011 = nid(i, 1, k + 1), v111 = nid(i + 1, 1, k + 1);

            addTetrahedron(v000, v100, v010, v001);
            addTetrahedron(v100, v110, v010, v111);
            addTetrahedron(v100, v001, v101, v111);
            addTetrahedron(v010, v001, v011, v111);
            addTetrahedron(v100, v010, v001, v111);
        }
    }
    finalizeMesh();
}

void FiniteElementSolver::buildCylindricalShell(int nCirc, int nLayers,
                                                double innerR, double outerR, double widthZ,
                                                bool clampInnerRim) {
    clear();
    nCirc   = std::max(12, nCirc);
    nLayers = std::max(1, nLayers);

    auto nid = [&](int c, int r, int zIdx) {
        return (zIdx * (nLayers + 1) + r) * nCirc + (c % nCirc);
    };

    for (int zIdx = 0; zIdx <= 1; ++zIdx) {
        double z = -0.5 * widthZ + widthZ * zIdx;
        for (int r = 0; r <= nLayers; ++r) {
            double rad = innerR + ((outerR - innerR) * r) / nLayers;
            for (int c = 0; c < nCirc; ++c) {
                double th = (2.0 * Constants::PI * c) / nCirc;
                bool clamped = clampInnerRim && (r == 0);
                addNode({rad * std::cos(th), rad * std::sin(th), z}, clamped);
            }
        }
    }

    for (int r = 0; r < nLayers; ++r) {
        for (int c = 0; c < nCirc; ++c) {
            int v000 = nid(c, r, 0),     v100 = nid(c + 1, r, 0);
            int v010 = nid(c, r + 1, 0), v110 = nid(c + 1, r + 1, 0);
            int v001 = nid(c, r, 1),     v101 = nid(c + 1, r, 1);
            int v011 = nid(c, r + 1, 1), v111 = nid(c + 1, r + 1, 1);

            addTetrahedron(v000, v100, v010, v001);
            addTetrahedron(v100, v110, v010, v111);
            addTetrahedron(v100, v001, v101, v111);
            addTetrahedron(v010, v001, v011, v111);
            addTetrahedron(v100, v010, v001, v111);
        }
    }
    finalizeMesh();
}

void FiniteElementSolver::clearExternalForces() {
    for (auto& n : nodes_) n.extForce = {0.0, 0.0, 0.0};
}

void FiniteElementSolver::applyPointLoad(const Vec3d& worldTarget, const Vec3d& forceN, double radius) {
    double rSq = std::max(1e-6, radius * radius);
    double wSum = 0.0;
    std::vector<double> weights(nodes_.size(), 0.0);

    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (nodes_[i].fixed) continue;
        double dSq = (nodes_[i].pos - worldTarget).normSq();
        if (dSq <= rSq) {
            weights[i] = std::exp(-dSq / (0.5 * rSq));
            wSum += weights[i];
        }
    }
    if (wSum > 1e-12) {
        for (size_t i = 0; i < nodes_.size(); ++i) {
            if (weights[i] > 0.0) {
                nodes_[i].extForce += forceN * (weights[i] / wSum);
            }
        }
    }
}

void FiniteElementSolver::computeElementForcesAndStress(FemTetraElement& el, double& outStrainEnergy) {
    if (el.broken || el.restVolume <= 1e-14) return;

    const Vec3d& x0 = nodes_[el.nodeIdx[0]].pos;
    const Vec3d& x1 = nodes_[el.nodeIdx[1]].pos;
    const Vec3d& x2 = nodes_[el.nodeIdx[2]].pos;
    const Vec3d& x3 = nodes_[el.nodeIdx[3]].pos;

    Vec3d e1 = x1 - x0;
    Vec3d e2 = x2 - x0;
    Vec3d e3 = x3 - x0;

    // Deformed edge matrix Ds (3x3) and Deformation Gradient F = Ds * Dm^{-1}
    double Ds[9] = {
        e1.x, e2.x, e3.x,
        e1.y, e2.y, e3.y,
        e1.z, e2.z, e3.z
    };
    double F[9];
    matMul3x3(Ds, el.invDm, F);

    double mu     = mat_.shearModulusMu();
    double lambda = mat_.lameLambda();

    // Right Cauchy-Green Tensor C = F^T * F and Green-Lagrange Strain E = 0.5 * (C - I)
    double FT[9] = {F[0], F[3], F[6], F[1], F[4], F[7], F[2], F[5], F[8]};
    double C[9];
    matMul3x3(FT, F, C);

    double E[9] = {
        0.5 * (C[0] - 1.0), 0.5 * C[1],         0.5 * C[2],
        0.5 * C[3],         0.5 * (C[4] - 1.0), 0.5 * C[5],
        0.5 * C[6],         0.5 * C[7],         0.5 * (C[8] - 1.0)
    };
    double traceE = E[0] + E[4] + E[8];

    // First Piola-Kirchhoff Stress Tensor P (3x3)
    double P[9];
    if (mat_.model == FemMaterialModel::LinearElastic) {
        // Saint Venant-Kirchhoff: S = 2*mu*E + lambda*tr(E)*I, P = F * S
        double S[9];
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                int idx = r * 3 + c;
                S[idx] = 2.0 * mu * E[idx] + ((r == c) ? (lambda * traceE) : 0.0);
            }
        }
        matMul3x3(F, S, P);
        double eInner = 0.0;
        for (int i = 0; i < 9; ++i) eInner += E[i] * E[i];
        outStrainEnergy += el.restVolume * (mu * eInner + 0.5 * lambda * traceE * traceE);
    } else {
        // Compressible Neo-Hookean Hyperelasticity: P = mu * (F - F^{-T}) + lambda * ln(J) * F^{-T}
        double J = F[0] * (F[4] * F[8] - F[5] * F[7])
                 - F[1] * (F[3] * F[8] - F[5] * F[6])
                 + F[2] * (F[3] * F[7] - F[4] * F[6]);
        J = std::max(0.15, J);
        double invF[9];
        invert3x3(F, invF);
        double invFT[9] = {
            invF[0], invF[3], invF[6],
            invF[1], invF[4], invF[7],
            invF[2], invF[5], invF[8]
        };
        double logJ = std::log(J);
        for (int i = 0; i < 9; ++i) {
            P[i] = mu * (F[i] - invFT[i]) + lambda * logJ * invFT[i];
        }
        double ic = C[0] + C[4] + C[8];
        outStrainEnergy += el.restVolume * (0.5 * mu * (ic - 3.0 - 2.0 * logJ) + 0.5 * lambda * logJ * logJ);
    }

    // Nodal elastic forces: H = -V0 * P * Dm^{-T}
    double invDmT[9] = {
        el.invDm[0], el.invDm[3], el.invDm[6],
        el.invDm[1], el.invDm[4], el.invDm[7],
        el.invDm[2], el.invDm[5], el.invDm[8]
    };
    double H[9];
    matMul3x3(P, invDmT, H);
    for (int i = 0; i < 9; ++i) H[i] *= -el.restVolume;

    Vec3d f1{H[0], H[3], H[6]};
    Vec3d f2{H[1], H[4], H[7]};
    Vec3d f3{H[2], H[5], H[8]};
    Vec3d f0 = -(f1 + f2 + f3);

    nodes_[el.nodeIdx[0]].intForce += f0;
    nodes_[el.nodeIdx[1]].intForce += f1;
    nodes_[el.nodeIdx[2]].intForce += f2;
    nodes_[el.nodeIdx[3]].intForce += f3;

    // Compute element von Mises stress & max strain magnitude for Jet colormap visualization
    double sxx = P[0], syy = P[4], szz = P[8];
    double sxy = 0.5 * (P[1] + P[3]);
    double syz = 0.5 * (P[5] + P[7]);
    double sxz = 0.5 * (P[2] + P[6]);
    double vmSq = 0.5 * ((sxx - syy) * (sxx - syy) + (syy - szz) * (syy - szz) + (szz - sxx) * (szz - sxx)
                + 6.0 * (sxy * sxy + syz * syz + sxz * sxz));
    el.elementVonMises  = std::sqrt(std::max(0.0, vmSq));
    el.elementMaxStrain = std::max({std::abs(E[0]), std::abs(E[4]), std::abs(E[8])});

    if (enableFracture_ && (el.elementVonMises >= fractureStressPa_ || el.elementMaxStrain >= fractureStrain_)) {
        el.broken = true;
        el.justFractured = true;
        el.elementVonMises = fractureStressPa_;
    }
}


void FiniteElementSolver::step(double dt, int subSteps, double floorY) {
    if (dt <= 0.0 || nodes_.empty()) return;

    // Enforce explicit CFL wave-speed stability floor based on material stiffness & smallest element scale
    double minVol = 1e9;
    for (const auto& el : elements_) {
        if (!el.broken && el.restVolume > 1e-14) {
            minVol = std::min(minVol, el.restVolume);
        }
    }
    if (minVol < 1e8) {
        double charLen = std::cbrt(6.0 * minVol);
        double waveSpd = std::sqrt(std::max(1.0, (mat_.lameLambda() + 2.0 * mat_.shearModulusMu()) / std::max(1.0, mat_.density)));
        double cflDt   = 0.35 * (charLen / waveSpd);
        int minCflSteps = std::clamp(static_cast<int>(std::ceil(dt / std::max(1e-6, cflDt))), 1, 200);
        subSteps = std::max(subSteps, minCflSteps);
    }

    subSteps = std::max(1, subSteps);
    double h = dt / subSteps;

    for (int s = 0; s < subSteps; ++s) {
        for (auto& n : nodes_) {
            n.intForce = {0.0, 0.0, 0.0};
        }

        double dummyEnergy = 0.0;
        for (auto& el : elements_) {
            computeElementForcesAndStress(el, dummyEnergy);
        }

        // Symplectic Euler integration with Rayleigh mass damping + floor contact
        double dampFactor = std::max(0.0, 1.0 - mat_.dampingAlpha * h);
        for (auto& n : nodes_) {
            if (n.fixed || n.invMass <= 0.0) continue;

            Vec3d totalForce = n.intForce + n.extForce + gravity_ * n.mass;
            n.vel = (n.vel + totalForce * (n.invMass * h)) * dampFactor;
            n.pos += n.vel * h;

            if (n.pos.y < floorY) {
                n.pos.y = floorY;
                if (n.vel.y < 0.0) n.vel.y = 0.0;
                n.vel.x *= 0.90;
                n.vel.z *= 0.90;
            }
        }
    }

    // Average element von Mises stress & strain onto nodes for smooth colormap rendering
    std::vector<int> count(nodes_.size(), 0);
    for (auto& n : nodes_) {
        n.vonMisesStress  = 0.0;
        n.principalStrain = 0.0;
    }
    for (const auto& el : elements_) {
        if (el.broken) continue;
        for (int k = 0; k < 4; ++k) {
            int idx = el.nodeIdx[k];
            nodes_[idx].vonMisesStress  += el.elementVonMises;
            nodes_[idx].principalStrain += el.elementMaxStrain;
            count[idx]++;
        }
    }

    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (count[i] > 0) {
            nodes_[i].vonMisesStress  /= count[i];
            nodes_[i].principalStrain /= count[i];
        }
    }
}

double FiniteElementSolver::getMaxDisplacement() const {
    double maxD = 0.0;
    for (const auto& n : nodes_) {
        maxD = std::max(maxD, (n.pos - n.restPos).norm());
    }
    return maxD;
}

double FiniteElementSolver::getMaxVonMisesStress() const {
    double maxS = 0.0;
    for (const auto& n : nodes_) {
        maxS = std::max(maxS, n.vonMisesStress);
    }
    return maxS;
}

double FiniteElementSolver::getMaxPrincipalStrain() const {
    double maxE = 0.0;
    for (const auto& n : nodes_) {
        maxE = std::max(maxE, n.principalStrain);
    }
    return maxE;
}

double FiniteElementSolver::getTotalElasticStrainEnergy() const {
    double totalU = 0.0;
    for (const auto& el : elements_) {
        if (el.broken || el.restVolume <= 1e-14) continue;
        totalU += el.restVolume * (el.elementVonMises * el.elementVonMises) / (2.0 * mat_.youngsModulus);
    }
    return totalU;
}

void FiniteElementSolver::setFractureCriterion(bool enabled, double ultimateStressPa, double ultimateStrain) {
    enableFracture_   = enabled;
    fractureStressPa_ = std::max(100.0, ultimateStressPa);
    fractureStrain_   = std::max(0.01, ultimateStrain);
}

int FiniteElementSolver::getBrokenElementCount() const {
    int count = 0;
    for (const auto& el : elements_) {
        if (el.broken) ++count;
    }
    return count;
}

double FiniteElementSolver::getIntactVolumeFraction() const {
    if (elements_.empty()) return 1.0;
    double totalVol  = 0.0;
    double intactVol = 0.0;
    for (const auto& el : elements_) {
        totalVol += el.restVolume;
        if (!el.broken) intactVol += el.restVolume;
    }
    return (totalVol > 1e-12) ? (intactVol / totalVol) : 1.0;
}

std::vector<Vec3d> FiniteElementSolver::consumeNewlyFracturedCenters() {
    std::vector<Vec3d> centers;
    for (auto& el : elements_) {
        if (el.justFractured) {
            el.justFractured = false;
            Vec3d c = (nodes_[el.nodeIdx[0]].pos +
                       nodes_[el.nodeIdx[1]].pos +
                       nodes_[el.nodeIdx[2]].pos +
                       nodes_[el.nodeIdx[3]].pos) * 0.25;
            centers.push_back(c);
        }
    }
    return centers;
}

} // namespace dfsim

