// FiniteVolumeGrid.cpp (Core FVM Flux & CFL Stepper)
#include "dfsimulatorc++/FiniteVolumeGrid.h"

namespace dfsim {

FiniteVolumeGrid::FiniteVolumeGrid(int nx, int ny, int nz, double sizeX, double sizeY, double sizeZ)
    : nx_(std::max(4, nx)), ny_(std::max(1, ny)), nz_(std::max(1, nz)),
      lx_(sizeX), ly_(sizeY), lz_(sizeZ),
      dx_(sizeX / nx_), dy_(sizeY / std::max(1, ny_)), dz_(sizeZ / std::max(1, nz_)) {
    cells_.resize(static_cast<size_t>(nx_ * ny_ * nz_));
    nextCells_ = cells_;
}

void FiniteVolumeGrid::step(double dt, double cflNumber) {
    if (dt <= 0.0) return;
    double maxSpeed = std::max(1e-3, computeMaxWaveSpeed());
    double minCell  = dx_;
    if (ny_ > 1) minCell = std::min(minCell, dy_);
    if (nz_ > 1) minCell = std::min(minCell, dz_);
    double maxDt    = cflNumber * (minCell / maxSpeed);

    int subSteps = std::clamp(static_cast<int>(std::ceil(dt / maxDt)), 1, 16);
    double subDt = dt / subSteps;

    for (int s = 0; s < subSteps; ++s) {
        applyWallBoundaries();
        if (mode_ == FvmPhysicsMode::FreeSurfaceWater) {
            stepShallowWater2D(subDt);
        } else if (mode_ == FvmPhysicsMode::CompressibleGas) {
            stepCompressibleEuler(subDt);
        } else {
            stepThermalConvection(subDt);
        }
        std::swap(cells_, nextCells_);
    }
}

// 2D Conservative Shallow-Water FVM (x-z plane, ny = 1) using Rusanov Riemann Flux
void FiniteVolumeGrid::stepShallowWater2D(double dt) {
    const double g = std::abs(gravity_.y);

    #pragma omp parallel for collapse(2) schedule(static)
    for (int k = 0; k < nz_; ++k) {
        for (int i = 0; i < nx_; ++i) {
            int id = idx(i, 0, k);
            const FvmCell& c = cells_[id];
            if (c.solid) continue;

            const FvmCell& cL = (i > 0 && !cells_[idx(i - 1, 0, k)].solid) ? cells_[idx(i - 1, 0, k)] : c;
            const FvmCell& cR = (i + 1 < nx_ && !cells_[idx(i + 1, 0, k)].solid) ? cells_[idx(i + 1, 0, k)] : c;
            const FvmCell& cB = (k > 0 && !cells_[idx(i, 0, k - 1)].solid) ? cells_[idx(i, 0, k - 1)] : c;
            const FvmCell& cT = (k + 1 < nz_ && !cells_[idx(i, 0, k + 1)].solid) ? cells_[idx(i, 0, k + 1)] : c;

            // Reflective boundary velocity flip at walls
            double uL = (i == 0 || cells_[idx(i - 1, 0, k)].solid) ? -c.u : cL.u;
            double uR = (i + 1 == nx_ || cells_[idx(i + 1, 0, k)].solid) ? -c.u : cR.u;
            double wB = (k == 0 || cells_[idx(i, 0, k - 1)].solid) ? -c.w : cB.w;
            double wT = (k + 1 == nz_ || cells_[idx(i, 0, k + 1)].solid) ? -c.w : cT.w;

            // Rusanov X-fluxes (Right face - Left face)
            double sR = std::max(std::abs(c.u) + std::sqrt(g * c.rho), std::abs(uR) + std::sqrt(g * cR.rho));
            double fH_R  = 0.5 * (c.rho * c.u + cR.rho * uR) - 0.5 * sR * (cR.rho - c.rho);
            double fHu_R = 0.5 * (c.rho * c.u * c.u + 0.5 * g * c.rho * c.rho +
                                  cR.rho * uR * uR + 0.5 * g * cR.rho * cR.rho) - 0.5 * sR * (cR.rho * uR - c.rho * c.u);

            double sL = std::max(std::abs(uL) + std::sqrt(g * cL.rho), std::abs(c.u) + std::sqrt(g * c.rho));
            double fH_L  = 0.5 * (cL.rho * uL + c.rho * c.u) - 0.5 * sL * (c.rho - cL.rho);
            double fHu_L = 0.5 * (cL.rho * uL * uL + 0.5 * g * cL.rho * cL.rho +
                                  c.rho * c.u * c.u + 0.5 * g * c.rho * c.rho) - 0.5 * sL * (c.rho * c.u - cL.rho * uL);

            // Rusanov Z-fluxes (Front face - Back face)
            double sT = std::max(std::abs(c.w) + std::sqrt(g * c.rho), std::abs(wT) + std::sqrt(g * cT.rho));
            double fH_T  = 0.5 * (c.rho * c.w + cT.rho * wT) - 0.5 * sT * (cT.rho - c.rho);
            double fHw_T = 0.5 * (c.rho * c.w * c.w + 0.5 * g * c.rho * c.rho +
                                  cT.rho * wT * wT + 0.5 * g * cT.rho * cT.rho) - 0.5 * sT * (cT.rho * wT - c.rho * c.w);

            double sB = std::max(std::abs(wB) + std::sqrt(g * cB.rho), std::abs(c.w) + std::sqrt(g * c.rho));
            double fH_B  = 0.5 * (cB.rho * wB + c.rho * c.w) - 0.5 * sB * (c.rho - cB.rho);
            double fHw_B = 0.5 * (cB.rho * wB * wB + 0.5 * g * cB.rho * cB.rho +
                                  c.rho * c.w * c.w + 0.5 * g * c.rho * c.rho) - 0.5 * sB * (c.rho * c.w - cB.rho * wB);

            double hNew  = std::max(0.02, c.rho - (dt / dx_) * (fH_R - fH_L) - (dt / dz_) * (fH_T - fH_B));
            double huNew = (c.rho * c.u - (dt / dx_) * (fHu_R - fHu_L)) * 0.998;
            double hwNew = (c.rho * c.w - (dt / dz_) * (fHw_T - fHw_B)) * 0.998;

            nextCells_[id].rho = hNew;
            nextCells_[id].u   = huNew / hNew;
            nextCells_[id].w   = hwNew / hNew;
            nextCells_[id].p   = c.rho * g * hNew;
        }
    }
}
// =========================================================================
// 1. 2D/3D Compressible Euler FVM (Shock Waves, Pistons & Acoustic Gas Flow)
//    Conservative State Vector U = [rho, rho*u, rho*v, rho*w, E]^T
//    Ideal Gas EOS: P = (gamma - 1) * (E - 0.5 * rho * |u|^2)
// =========================================================================
void FiniteVolumeGrid::stepCompressibleEuler(double dt) {
    const double gm1 = gamma_ - 1.0;

    auto getNeighbor = [&](int i, int j, int k, int di, int dj, int dk, const FvmCell& center) -> FvmCell {
        int ni = i + di, nj = j + dj, nk = k + dk;
        bool hitWall = (ni < 0 || ni >= nx_ || nj < 0 || nj >= ny_ || nk < 0 || nk >= nz_);
        if (!hitWall && cells_[idx(ni, nj, nk)].solid) hitWall = true;

        if (hitWall) {
            // Reflective slip wall: flip normal velocity component, preserve scalar state
            FvmCell ghost = center;
            if (di != 0) ghost.u = -center.u;
            if (dj != 0) ghost.v = -center.v;
            if (dk != 0) ghost.w = -center.w;
            return ghost;
        }
        return cells_[idx(ni, nj, nk)];
    };

    // Rusanov (Local Lax-Friedrichs) 3D Inter-Cell Flux along normal unit vector (nx, ny, nz)
    auto rusanovFlux = [&](const FvmCell& L, const FvmCell& R, double nxDir, double nyDir, double nzDir,
                           double& fRho, double& fRu, double& fRv, double& fRw, double& fE) {
        double vnL = L.u * nxDir + L.v * nyDir + L.w * nzDir;
        double vnR = R.u * nxDir + R.v * nyDir + R.w * nzDir;

        double cL = std::sqrt(std::max(1e-6, gamma_ * L.p / std::max(1e-6, L.rho)));
        double cR = std::sqrt(std::max(1e-6, gamma_ * R.p / std::max(1e-6, R.rho)));
        double sMax = std::max(std::abs(vnL) + cL, std::abs(vnR) + cR);

        double uL[5] = {L.rho, L.rho * L.u, L.rho * L.v, L.rho * L.w, L.E};
        double uR[5] = {R.rho, R.rho * R.u, R.rho * R.v, R.rho * R.w, R.E};

        double fL[5] = {
            L.rho * vnL,
            L.rho * L.u * vnL + L.p * nxDir,
            L.rho * L.v * vnL + L.p * nyDir,
            L.rho * L.w * vnL + L.p * nzDir,
            (L.E + L.p) * vnL
        };
        double fR[5] = {
            R.rho * vnR,
            R.rho * R.u * vnR + R.p * nxDir,
            R.rho * R.v * vnR + R.p * nyDir,
            R.rho * R.w * vnR + R.p * nzDir,
            (R.E + R.p) * vnR
        };

        fRho = 0.5 * (fL[0] + fR[0]) - 0.5 * sMax * (uR[0] - uL[0]);
        fRu  = 0.5 * (fL[1] + fR[1]) - 0.5 * sMax * (uR[1] - uL[1]);
        fRv  = 0.5 * (fL[2] + fR[2]) - 0.5 * sMax * (uR[2] - uL[2]);
        fRw  = 0.5 * (fL[3] + fR[3]) - 0.5 * sMax * (uR[3] - uL[3]);
        fE   = 0.5 * (fL[4] + fR[4]) - 0.5 * sMax * (uR[4] - uL[4]);
    };

    #pragma omp parallel for collapse(3) schedule(static)
    for (int k = 0; k < nz_; ++k) {
        for (int j = 0; j < ny_; ++j) {
            for (int i = 0; i < nx_; ++i) {
                int id = idx(i, j, k);
                const FvmCell& c = cells_[id];
                if (c.solid) continue;

                double rhoNew = c.rho;
                double ruNew  = c.rho * c.u;
                double rvNew  = c.rho * c.v;
                double rwNew  = c.rho * c.w;
                double eNew   = c.E;

                // X-faces (always active)
                {
                    FvmCell cL = getNeighbor(i, j, k, -1, 0, 0, c);
                    FvmCell cR = getNeighbor(i, j, k, +1, 0, 0, c);
                    double fL[5], fR[5];
                    rusanovFlux(cL, c, 1.0, 0.0, 0.0, fL[0], fL[1], fL[2], fL[3], fL[4]);
                    rusanovFlux(c, cR, 1.0, 0.0, 0.0, fR[0], fR[1], fR[2], fR[3], fR[4]);
                    double dtx = dt / dx_;
                    rhoNew -= dtx * (fR[0] - fL[0]);
                    ruNew  -= dtx * (fR[1] - fL[1]);
                    rvNew  -= dtx * (fR[2] - fL[2]);
                    rwNew  -= dtx * (fR[3] - fL[3]);
                    eNew   -= dtx * (fR[4] - fL[4]);
                }

                // Y-faces (active when ny_ > 1)
                if (ny_ > 1) {
                    FvmCell cB = getNeighbor(i, j, k, 0, -1, 0, c);
                    FvmCell cT = getNeighbor(i, j, k, 0, +1, 0, c);
                    double fB[5], fT[5];
                    rusanovFlux(cB, c, 0.0, 1.0, 0.0, fB[0], fB[1], fB[2], fB[3], fB[4]);
                    rusanovFlux(c, cT, 0.0, 1.0, 0.0, fT[0], fT[1], fT[2], fT[3], fT[4]);
                    double dty = dt / dy_;
                    rhoNew -= dty * (fT[0] - fB[0]);
                    ruNew  -= dty * (fT[1] - fB[1]);
                    rvNew  -= dty * (fT[2] - fB[2]);
                    rwNew  -= dty * (fT[3] - fB[3]);
                    eNew   -= dty * (fT[4] - fB[4]);
                }

                // Z-faces (active when nz_ > 1)
                if (nz_ > 1) {
                    FvmCell cBack  = getNeighbor(i, j, k, 0, 0, -1, c);
                    FvmCell cFront = getNeighbor(i, j, k, 0, 0, +1, c);
                    double fBk[5], fFr[5];
                    rusanovFlux(cBack, c, 0.0, 0.0, 1.0, fBk[0], fBk[1], fBk[2], fBk[3], fBk[4]);
                    rusanovFlux(c, cFront, 0.0, 0.0, 1.0, fFr[0], fFr[1], fFr[2], fFr[3], fFr[4]);
                    double dtz = dt / dz_;
                    rhoNew -= dtz * (fFr[0] - fBk[0]);
                    ruNew  -= dtz * (fFr[1] - fBk[1]);
                    rvNew  -= dtz * (fFr[2] - fBk[2]);
                    rwNew  -= dtz * (fFr[3] - fBk[3]);
                    eNew   -= dtz * (fFr[4] - fBk[4]);
                }

                // Gravitational body force & work source terms
                ruNew += rhoNew * gravity_.x * dt;
                rvNew += rhoNew * gravity_.y * dt;
                rwNew += rhoNew * gravity_.z * dt;
                eNew  += (ruNew * gravity_.x + rvNew * gravity_.y + rwNew * gravity_.z) * dt;

                // Recover primitive variables via Ideal Gas EOS
                rhoNew = std::max(1e-4, rhoNew);
                double invRho = 1.0 / rhoNew;
                double u = ruNew * invRho;
                double v = rvNew * invRho;
                double w = rwNew * invRho;
                double kinE = 0.5 * rhoNew * (u * u + v * v + w * w);
                double pNew = std::max(10.0, gm1 * (eNew - kinE));
                double tNew = pNew / (rhoNew * rGas_);

                FvmCell& out = nextCells_[id];
                out.rho = rhoNew;
                out.u   = u;
                out.v   = v;
                out.w   = w;
                out.E   = kinE + pNew / gm1;
                out.p   = pNew;
                out.T   = tNew;
            }
        }
    }
}

// =========================================================================
// 2. 2D/3D Thermal Convection FVM (Heat Plumes, Conduction & Boussinesq Buoyancy)
//    dT/dt + div(u * T) = alpha * Laplacian(T)
//    F_buoyancy = -rho_0 * beta * (T - T_ambient) * g
// =========================================================================
void FiniteVolumeGrid::stepThermalConvection(double dt) {
    const double tAmbient = 293.15; // 20 C reference temperature
    const double beta     = 1.0 / tAmbient; // Ideal gas thermal expansion coefficient (1/K)
    const double nuVis    = 1.5e-4; // Effective kinematic viscosity for smooth plume eddies

    #pragma omp parallel for collapse(3) schedule(static)
    for (int k = 0; k < nz_; ++k) {
        for (int j = 0; j < ny_; ++j) {
            for (int i = 0; i < nx_; ++i) {
                int id = idx(i, j, k);
                const FvmCell& c = cells_[id];
                if (c.solid) continue;

                // Thermal diffusivity alpha = k / (rho * cp)
                double alphaTherm = kTherm_ / std::max(1e-4, c.rho * cp_);

                // Fetch 6-neighbor cells with adiabatic (zero-flux) thermal & no-slip velocity walls
                auto fetch = [&](int ni, int nj, int nk, bool& isWall) -> const FvmCell& {
                    if (ni < 0 || ni >= nx_ || nj < 0 || nj >= ny_ || nk < 0 || nk >= nz_) {
                        isWall = true;
                        return c;
                    }
                    const FvmCell& nb = cells_[idx(ni, nj, nk)];
                    if (nb.solid) {
                        isWall = true;
                        return c;
                    }
                    isWall = false;
                    return nb;
                };

                bool wL, wR, wB, wT, wBk, wFr;
                const FvmCell& cL  = fetch(i - 1, j, k, wL);
                const FvmCell& cR  = fetch(i + 1, j, k, wR);
                const FvmCell& cB  = fetch(i, j - 1, k, wB);
                const FvmCell& cT  = fetch(i, j + 1, k, wT);
                const FvmCell& cBk = fetch(i, j, k - 1, wBk);
                const FvmCell& cFr = fetch(i, j, k + 1, wFr);

                // 1. First-order conservative upwind convective heat flux div(u * T)
                double uR = wR ? 0.0 : 0.5 * (c.u + cR.u);
                double uL = wL ? 0.0 : 0.5 * (cL.u + c.u);
                double fluxTx_R = (uR >= 0.0) ? (uR * c.T) : (uR * cR.T);
                double fluxTx_L = (uL >= 0.0) ? (uL * cL.T) : (uL * c.T);

                double vT = (ny_ <= 1 || wT) ? 0.0 : 0.5 * (c.v + cT.v);
                double vB = (ny_ <= 1 || wB) ? 0.0 : 0.5 * (cB.v + c.v);
                double fluxTy_T = (vT >= 0.0) ? (vT * c.T) : (vT * cT.T);
                double fluxTy_B = (vB >= 0.0) ? (vB * cB.T) : (vB * c.T);

                double wF = (nz_ <= 1 || wFr) ? 0.0 : 0.5 * (c.w + cFr.w);
                double wK = (nz_ <= 1 || wBk) ? 0.0 : 0.5 * (cBk.w + c.w);
                double fluxTz_F = (wF >= 0.0) ? (wF * c.T) : (wF * cFr.T);
                double fluxTz_K = (wK >= 0.0) ? (wK * cBk.T) : (wK * c.T);

                double advT = (fluxTx_R - fluxTx_L) / dx_
                            + ((ny_ > 1) ? (fluxTy_T - fluxTy_B) / dy_ : 0.0)
                            + ((nz_ > 1) ? (fluxTz_F - fluxTz_K) / dz_ : 0.0);

                // 2. Fourier conductive Laplacian(T)
                double lapT = (cR.T - 2.0 * c.T + cL.T) / (dx_ * dx_)
                            + ((ny_ > 1) ? (cT.T - 2.0 * c.T + cB.T) / (dy_ * dy_) : 0.0)
                            + ((nz_ > 1) ? (cFr.T - 2.0 * c.T + cBk.T) / (dz_ * dz_) : 0.0);

                double tNew = std::max(1.0, c.T + dt * (-advT + alphaTherm * lapT));

                // 3. Momentum update: viscous diffusion + Boussinesq thermal buoyancy + pressure gradient
                double lapU = ((wR ? -c.u : cR.u) - 2.0 * c.u + (wL ? -c.u : cL.u)) / (dx_ * dx_)
                            + ((ny_ > 1) ? ((wT ? -c.u : cT.u) - 2.0 * c.u + (wB ? -c.u : cB.u)) / (dy_ * dy_) : 0.0)
                            + ((nz_ > 1) ? ((wFr ? -c.u : cFr.u) - 2.0 * c.u + (wBk ? -c.u : cBk.u)) / (dz_ * dz_) : 0.0);

                double lapV = ((wR ? -c.v : cR.v) - 2.0 * c.v + (wL ? -c.v : cL.v)) / (dx_ * dx_)
                            + ((ny_ > 1) ? ((wT ? -c.v : cT.v) - 2.0 * c.v + (wB ? -c.v : cB.v)) / (dy_ * dy_) : 0.0)
                            + ((nz_ > 1) ? ((wFr ? -c.v : cFr.v) - 2.0 * c.v + (wBk ? -c.v : cBk.v)) / (dz_ * dz_) : 0.0);

                double lapW = ((wR ? -c.w : cR.w) - 2.0 * c.w + (wL ? -c.w : cL.w)) / (dx_ * dx_)
                            + ((ny_ > 1) ? ((wT ? -c.w : cT.w) - 2.0 * c.w + (wB ? -c.w : cB.w)) / (dy_ * dy_) : 0.0)
                            + ((nz_ > 1) ? ((wFr ? -c.w : cFr.w) - 2.0 * c.w + (wBk ? -c.w : cBk.w)) / (dz_ * dz_) : 0.0);

                // Buoyancy acceleration: a_buoy = -beta * (T - T_ambient) * g
                double buoyFactor = -beta * (tNew - tAmbient);
                double dpdx = (cR.p - cL.p) / (2.0 * dx_);
                double dpdy = (ny_ > 1) ? (cT.p - cB.p) / (2.0 * dy_) : 0.0;
                double dpdz = (nz_ > 1) ? (cFr.p - cBk.p) / (2.0 * dz_) : 0.0;

                double uNew = (c.u + dt * (nuVis * lapU + buoyFactor * gravity_.x - dpdx / c.rho)) * 0.996;
                double vNew = (c.v + dt * (nuVis * lapV + buoyFactor * gravity_.y - dpdy / c.rho)) * 0.996;
                double wNew = (c.w + dt * (nuVis * lapW + buoyFactor * gravity_.z - dpdz / c.rho)) * 0.996;

                // Acoustic pseudo-compressibility pressure relaxation to keep div(u) ~ 0
                double cSound = 18.0; // Artificial sound speed for low-Mach thermal convection
                double divU = (uR - uL) / dx_
                            + ((ny_ > 1) ? (vT - vB) / dy_ : 0.0)
                            + ((nz_ > 1) ? (wF - wK) / dz_ : 0.0);
                double pNew = c.p - dt * (c.rho * cSound * cSound * divU);

                FvmCell& out = nextCells_[id];
                out.T   = tNew;
                out.u   = uNew;
                out.v   = vNew;
                out.w   = wNew;
                out.p   = pNew;
                out.phi = std::clamp((tNew - tAmbient) / 100.0, 0.0, 1.0); // Normalized thermal plume scalar
            }
        }
    }
}

// =========================================================================
// 3. Accessors, Wave Speed & Conservation Diagnostics
// =========================================================================
void FiniteVolumeGrid::setGasProperties(double gamma, double specificGasConstR,
                                        double thermalConductivity, double specificHeatCp) {
    gamma_  = std::max(1.01, gamma);
    rGas_   = std::max(1.0, specificGasConstR);
    kTherm_ = std::max(0.0, thermalConductivity);
    cp_     = std::max(1.0, specificHeatCp);
}

void FiniteVolumeGrid::reset(double initRhoOrDepth, double initPressure, double initTempK) {
    const double gm1 = gamma_ - 1.0;
    for (auto& c : cells_) {
        c.rho   = std::max(1e-4, initRhoOrDepth);
        c.u     = 0.0;
        c.v     = 0.0;
        c.w     = 0.0;
        c.p     = initPressure;
        c.T     = initTempK;
        c.E     = initPressure / gm1;
        c.phi   = 0.0;
        c.solid = false;
    }
    nextCells_ = cells_;
}

void FiniteVolumeGrid::addWaterSplash(double normX, double normZ, double deltaH, double radius) {
    double cx = normX * lx_;
    double cz = normZ * lz_;
    double rSq = std::max(1e-6, radius * radius);

    // 1. Compute raw Mexican-hat perturbation (center depression + outer displaced ring)
    std::vector<double> dh(static_cast<size_t>(nx_ * nz_), 0.0);
    double sumDh = 0.0;
    int fluidCount = 0;

    for (int k = 0; k < nz_; ++k) {
        double z = (k + 0.5) * dz_;
        for (int i = 0; i < nx_; ++i) {
            int id = idx(i, 0, k);
            if (cells_[id].solid) continue;
            ++fluidCount;

            double x = (i + 0.5) * dx_;
            double dSq = (x - cx) * (x - cx) + (z - cz) * (z - cz);
            if (dSq <= rSq * 4.0) {
                double rNormSq = dSq / rSq;
                // Ricker (Mexican-hat) profile: displaces fluid outward rather than creating mass
                double val = deltaH * (1.0 - rNormSq) * std::exp(-rNormSq);
                dh[k * nx_ + i] = val;
                sumDh += val;
            }
        }
    }

    if (fluidCount == 0) return;

    // 2. Subtract residual mean so total volume change is identically zero (sum(dh) == 0)
    double meanCorrection = sumDh / static_cast<double>(fluidCount);
    for (int k = 0; k < nz_; ++k) {
        for (int i = 0; i < nx_; ++i) {
            int id = idx(i, 0, k);
            if (cells_[id].solid) continue;
            cells_[id].rho = std::max(0.05, cells_[id].rho + dh[k * nx_ + i] - meanCorrection);
        }
    }
}


void FiniteVolumeGrid::addThermalSource(double normX, double normY, double normZ, double heatWatts, double dt) {
    double cx = normX * lx_;
    double cy = normY * ly_;
    double cz = normZ * lz_;
    double cellVol = dx_ * ((ny_ > 1) ? dy_ : 1.0) * ((nz_ > 1) ? dz_ : 1.0);

    for (int k = 0; k < nz_; ++k) {
        double z = (k + 0.5) * dz_;
        for (int j = 0; j < ny_; ++j) {
            double y = (j + 0.5) * dy_;
            for (int i = 0; i < nx_; ++i) {
                double x = (i + 0.5) * dx_;
                double dSq = (x - cx) * (x - cx)
                           + ((ny_ > 1) ? (y - cy) * (y - cy) : 0.0)
                           + ((nz_ > 1) ? (z - cz) * (z - cz) : 0.0);
                if (dSq < 0.08) {
                    FvmCell& c = cells_[idx(i, j, k)];
                    double mass = std::max(1e-5, c.rho * cellVol);
                    c.T += (heatWatts * dt * std::exp(-dSq / 0.02)) / (mass * cp_);
                }
            }
        }
    }
}

void FiniteVolumeGrid::addMomentumImpulse(double normX, double normY, double normZ, const Vec3d& impulse, double radius) {
    double cx = normX * lx_;
    double cy = normY * ly_;
    double cz = normZ * lz_;
    double rSq = std::max(1e-6, radius * radius);
    for (int k = 0; k < nz_; ++k) {
        double z = (k + 0.5) * dz_;
        for (int j = 0; j < ny_; ++j) {
            double y = (j + 0.5) * dy_;
            for (int i = 0; i < nx_; ++i) {
                double x = (i + 0.5) * dx_;
                double dSq = (x - cx) * (x - cx)
                           + ((ny_ > 1) ? (y - cy) * (y - cy) : 0.0)
                           + ((nz_ > 1) ? (z - cz) * (z - cz) : 0.0);
                if (dSq <= rSq * 2.0) {
                    double w = std::exp(-dSq / rSq);
                    FvmCell& c = cells_[idx(i, j, k)];
                    c.u += impulse.x * w / c.rho;
                    c.v += impulse.y * w / c.rho;
                    c.w += impulse.z * w / c.rho;
                }
            }
        }
    }
}

void FiniteVolumeGrid::setSolidObstacle(int i, int j, int k, bool isSolid) {
    if (i >= 0 && i < nx_ && j >= 0 && j < ny_ && k >= 0 && k < nz_) {
        int id = idx(i, j, k);
        cells_[id].solid = isSolid;
        nextCells_[id].solid = isSolid;
        if (isSolid) {
            cells_[id].u = cells_[id].v = cells_[id].w = 0.0;
            nextCells_[id].u = nextCells_[id].v = nextCells_[id].w = 0.0;
        }
    }
}


void FiniteVolumeGrid::applyWallBoundaries() {
    for (auto& c : cells_) {
        if (c.solid) {
            c.u = c.v = c.w = 0.0;
        }
    }
}

const FvmCell& FiniteVolumeGrid::at(int i, int j, int k) const {
    return cells_[idx(std::clamp(i, 0, nx_ - 1), std::clamp(j, 0, ny_ - 1), std::clamp(k, 0, nz_ - 1))];
}

FvmCell& FiniteVolumeGrid::atMutable(int i, int j, int k) {
    return cells_[idx(std::clamp(i, 0, nx_ - 1), std::clamp(j, 0, ny_ - 1), std::clamp(k, 0, nz_ - 1))];
}

std::vector<double> FiniteVolumeGrid::extractWaterHeightfield() const {
    std::vector<double> hField(static_cast<size_t>(nx_ * nz_), 0.0);
    for (int k = 0; k < nz_; ++k) {
        for (int i = 0; i < nx_; ++i) {
            hField[k * nx_ + i] = cells_[idx(i, 0, k)].rho;
        }
    }
    return hField;
}

double FiniteVolumeGrid::computeMaxWaveSpeed() const {
    double maxSpd = 0.1;
    const double g = std::abs(gravity_.y);
    for (const auto& c : cells_) {
        if (c.solid) continue;
        double velMag = std::sqrt(c.u * c.u + c.v * c.v + c.w * c.w);
        double waveSpd = 0.0;
        if (mode_ == FvmPhysicsMode::FreeSurfaceWater) {
            waveSpd = std::sqrt(g * std::max(0.01, c.rho));
        } else if (mode_ == FvmPhysicsMode::CompressibleGas) {
            waveSpd = std::sqrt(gamma_ * std::max(1.0, c.p) / std::max(1e-4, c.rho));
        } else {
            waveSpd = 18.0; // Artificial sound speed in Boussinesq solver
        }
        maxSpd = std::max(maxSpd, velMag + waveSpd);
    }
    return maxSpd;
}

double FiniteVolumeGrid::computeTotalMass() const {
    double cellVol = dx_ * ((ny_ > 1) ? dy_ : 1.0) * ((nz_ > 1) ? dz_ : 1.0);
    double total = 0.0;
    for (const auto& c : cells_) {
        if (!c.solid) total += c.rho * cellVol;
    }
    return total;
}

double FiniteVolumeGrid::computeTotalEnergy() const {
    double cellVol = dx_ * ((ny_ > 1) ? dy_ : 1.0) * ((nz_ > 1) ? dz_ : 1.0);
    double total = 0.0;
    for (const auto& c : cells_) {
        if (c.solid) continue;
        if (mode_ == FvmPhysicsMode::ThermalConvection) {
            total += c.rho * cp_ * c.T * cellVol;
        } else {
            total += c.E * cellVol;
        }
    }
    return total;
}

} // namespace dfsim
