// HmmwvFordingChapter.cpp
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/RigidBodyWorld.h>
#include <dfsimulatorc++/FluidNavierStokes.h>
#include <dfsimulatorc++/MultiphysicsCoupling.h>
#include <dfsimulatorc++/FiniteVolumeGrid.h>
#include <dfsimulatorc++/FiniteElementSolver.h>

#include "dfsimulatorc++/ChapterBase.h"
#include "dfsimulatorc++/AppHost.h"

namespace dfsim_ui {

class HmmwvFordingChapter : public ChapterBase {
public:
    HmmwvFordingChapter()
        : world_(true),
          sph_(0.22, 998.0),
          fvmBasin_(48, 1, 16, 11.6, 1.0, 0.80) {
        fvmBasin_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
    }

    std::string getWindowTitle() const override {
        return "DFSimulatorC++ | 4-Way FSI: Rigid Vehicle + SPH/FVM Basin + Neo-Hookean FEA Tires";
    }

    std::string getChapterHeading() const override {
        return "4-Way Multiphysics FSI : Wheeled Vehicle + SPH/FVM Basin + Deformable FEA Rubber Tires";
    }

    void reset() override {
        selectedBodyId_ = -1;
        tHist_.clear();
        chassisYHist_.clear();
        speedHist_.clear();
        tireStressHist_.clear();

        world_.clear();
        world_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});

        // V-shaped river basin (taller ramps to contain deep fording water up to y = +1.15 m)
        dfsim::PhysicsMaterial groundMat{2500.0, 0.1, 0.95, 0.90};
        world_.createBox2D("Entry Ramp", dfsim::BodyType::Static, {-4.4, 0.44, 0.0}, 5.0, 0.35, dfsim::degToRad(-24.0), 0.0, groundMat);
        world_.createBox2D("Riverbed",   dfsim::BodyType::Static, { 0.4, -0.58, 0.0}, 5.2, 0.35, 0.0, 0.0, groundMat);
        world_.createBox2D("Exit Ramp",  dfsim::BodyType::Static, { 5.0, 0.44, 0.0}, 5.0, 0.35, dfsim::degToRad(24.0), 0.0, groundMat);

        // HMMWV-style Chassis + Front/Rear Lugged Tires (spawned cleanly above the -24 deg entry ramp)
        dfsim::PhysicsMaterial carMat{1200.0, 0.15, 0.98, 0.95};
        chassisId_    = world_.createBox2D("Vehicle Chassis", dfsim::BodyType::Dynamic, {-4.40, 1.65, 0.0}, 2.3, 0.65, dfsim::degToRad(-24.0), 45.0, carMat);
        rearWheelId_  = world_.createCircle2D("Rear Wheel",  dfsim::BodyType::Dynamic, {-5.15, 1.48, 0.0}, 0.44, 6.0, carMat);
        frontWheelId_ = world_.createCircle2D("Front Wheel", dfsim::BodyType::Dynamic, {-3.55, 0.78, 0.0}, 0.44, 6.0, carMat);

        world_.addWheelMotorJoint(chassisId_, rearWheelId_,  {-0.82, -0.45, 0.0}, 950.0, 45.0, driveOmega_, 85.0);
        world_.addWheelMotorJoint(chassisId_, frontWheelId_, { 0.82, -0.45, 0.0}, 950.0, 45.0, driveOmega_, 85.0);

        // Fill river basin with SPH fluid/granular particles
        dfsim::FluidProperties fluidProps = getMediumProperties(fluidTypeIdx_);
        sph_.clear();
        sph_.setFluid(fluidProps);
        sph_.setDomainBounds({-6.5, -0.38, -1.0}, {6.8, 4.0, 1.0}, true);
        sph_.setRampFloor(-6.5, -2.3, 1.48, -0.38);
        sph_.spawnBlock({-2.4, -0.32, 0.0}, {3.1, waterDepth_, 0.0}, 0.16, true);

        // Initialize lightweight 2D Shallow-Water FVM surface grid (48 x 1 x 16 = 768 cells)
        fvmBasin_ = dfsim::FiniteVolumeGrid(48, 1, 16, 11.6, 1.0, 0.80);
        fvmBasin_.setMode(dfsim::FvmPhysicsMode::FreeSurfaceWater);
        fvmBasin_.setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});
        fvmBasin_.reset(0.50, 101325.0, 293.15);

        // Initialize Neo-Hookean Hyperelastic FEA Rubber Tires (inner rim r=0.24m, outer tread r=0.45m)
        dfsim::FemMaterial rubberMat{
            dfsim::FemMaterialModel::NeoHookean,
            "Off-Road Lugged Tire Rubber",
            tireYoungsModulusPa_,
            0.38,
            1150.0,
            3.5,
            0.0002
        };

        for (int w = 0; w < 2; ++w) {
            femTires_[w].setMaterial(rubberMat);
            femTires_[w].setGravity({0.0, -dfsim::Constants::g_EARTH, 0.0});
            femTires_[w].buildCylindricalShell(24, 2, 0.24, 0.45, 0.34, true);
        }
        syncFemTiresWithWheels(0.016, true);
    }

    void stepPhysics(double dt) override {
        for (auto& j : world_.getJointsMutable()) {
            if (j.isMotorWheel) j.motorSpeed = driveOmega_;
        }
        world_.step(dt, 6);

        dfsim::FluidProperties fluidProps = getMediumProperties(fluidTypeIdx_);
        sph_.setFluid(fluidProps);
        sph_.step(dt);
        // Zero rigid-body lift (0.0) so wheels never ride on top of SPH particles; particles splash around wheels
        sph_.coupleWithRigidBodies(world_, 0.0);

        // Archimedes buoyancy & viscous/granular wading drag on submerged vehicle components
        bool isGranular = (fluidTypeIdx_ >= 5);
        double surfaceTopY = -0.38 + waterDepth_;
        {
            auto& bodies = world_.getBodiesMutable();
            for (int bIdx : {chassisId_, rearWheelId_, frontWheelId_}) {
                if (bIdx < 0 || bIdx >= static_cast<int>(bodies.size())) continue;
                auto& b = bodies[bIdx];
                double halfH = (bIdx == chassisId_) ? 0.325 : 0.44;
                double bottomY = b.pos.y - halfH;
                if (bottomY < surfaceTopY) {
                    double subFrac = dfsim::clampDouble((surfaceTopY - bottomY) / (2.0 * halfH), 0.0, 1.0);
                    // Calibrated displaced volume so vehicle stays firmly planted on riverbed in water/oil
                    double bodyVol = (bIdx == chassisId_) ? 0.022 : 0.003;
                    double fBuoy = fluidProps.density * (bodyVol * subFrac) * dfsim::Constants::g_EARTH;
                    b.vel.y += (fBuoy / b.mass) * dt;

                    double dragFactor = (isGranular ? (fluidTypeIdx_ == 5 ? 2.4 : 4.2)
                                                    : (0.85 + 0.18 * std::log10(1.0 + fluidProps.viscosity * 1000.0))) * subFrac;
                    b.vel.x *= std::max(0.0, 1.0 - dragFactor * dt);
                    b.vel.y *= std::max(0.0, 1.0 - 0.8 * dragFactor * dt);
                }
            }
        }

        // Couple vehicle wheels & chassis bow-wave into the 2D Shallow-Water FVM surface grid
        const auto& bodies = world_.getBodies();
        if (chassisId_ >= 0 && chassisId_ < static_cast<int>(bodies.size())) {
            const auto& chassis = bodies[chassisId_];
            double spd = chassis.vel.norm();
            if (chassis.pos.y - 0.55 < surfaceTopY && spd > 0.15) {
                double normX = dfsim::clampDouble((chassis.pos.x + 5.6) / 11.6, 0.06, 0.94);
                double bowWave = dfsim::clampDouble(spd * 0.016 * dt * 60.0, 0.0, 0.045);
                fvmBasin_.addWaterSplash(std::min(0.95, normX + 0.06), 0.50, bowWave, 0.65);
                fvmBasin_.addWaterSplash(std::max(0.05, normX - 0.06), 0.50, -0.7 * bowWave, 0.65);
                fvmBasin_.addMomentumImpulse(normX, 0.50, 0.50, {chassis.vel.x * 0.08 * dt, 0.0, 0.0}, 0.75);
            }
        }

        fvmBasin_.step(dt, 0.45);
        double damp = isGranular
            ? 0.90
            : dfsim::clampDouble(1.0 - 0.015 * std::log10(1.0 + fluidProps.viscosity * 1000.0) * dt * 60.0, 0.93, 0.998);
        int nx = fvmBasin_.getNx();
        int nz = fvmBasin_.getNz();
        for (int k = 0; k < nz; ++k) {
            for (int i = 0; i < nx; ++i) {
                auto& cell = fvmBasin_.atMutable(i, 0, k);
                cell.rho = 0.50 + (cell.rho - 0.50) * damp;
                cell.u *= damp;
                cell.w *= damp;
            }
        }

        // Sync & step Neo-Hookean FEA rubber tires against basin terrain & fluid drag
        if (enableFeaTires_) {
            syncFemTiresWithWheels(dt, false);
        }

        double peakTireStressKPa = enableFeaTires_
            ? std::max(femTires_[0].getMaxVonMisesStress(), femTires_[1].getMaxVonMisesStress()) * 1e-3
            : 0.0;

        if (tHist_.empty() || (simTime_ - tHist_.back()) >= 0.02) {
            if (tHist_.size() >= 1200) {
                tHist_.erase(tHist_.begin());
                chassisYHist_.erase(chassisYHist_.begin());
                speedHist_.erase(speedHist_.begin());
                tireStressHist_.erase(tireStressHist_.begin());
            }
            const auto& chassis = world_.getBodies()[chassisId_];
            tHist_.push_back(simTime_);
            chassisYHist_.push_back(chassis.pos.y);
            speedHist_.push_back(chassis.vel.norm());
            tireStressHist_.push_back(peakTireStressKPa);
        }
    }

    void onKeyHeld(int glfwKey, double dt) override {
        auto& bodies = world_.getBodiesMutable();
        if (chassisId_ < 0 || chassisId_ >= static_cast<int>(bodies.size())) return;
        dfsim::RigidBody& chassis = bodies[chassisId_];
        if (glfwKey == GLFW_KEY_D) chassis.vel.x += 12.0 * dt;
        if (glfwKey == GLFW_KEY_A) chassis.vel.x -= 12.0 * dt;
    }

    void onMouseClick(const dfsim::Vec3d& rayOrigin, const dfsim::Vec3d& rayDir, bool is2D) override {
        selectedBodyId_ = world_.pickBody(rayOrigin, rayDir, is2D);
    }

    void renderWorld(Renderer& renderer, const Camera& camera) override {
        bool is3D = !camera.is2D();
        renderer.drawGridAndAxes(camera, 1.0, 14);
        renderer.drawRigidBodyWorld(world_, is3D);

        // Render Deformable Neo-Hookean FEA Rubber Tires with live Jet von Mises stress colormap
        if (enableFeaTires_) {
            renderer.drawFiniteElementMesh(femTires_[0], is3D, false);
            renderer.drawFiniteElementMesh(femTires_[1], is3D, false);
        }

        bool isGranular = (fluidTypeIdx_ >= 5);
        Color4 baseCol = getMediumColor(fluidTypeIdx_);
        double surfaceTopY = -0.38 + waterDepth_;

        if (isGranular) {
            // Discrete DEM/SPH grains for Dry Desert Sand & Wet Mud
            for (const auto& p : sph_.getParticles()) {
                if (is3D) {
                    for (double zLayer : {-0.26, 0.0, 0.26}) {
                        renderer.drawSphere3D({p.pos.x, p.pos.y, zLayer}, 0.075, baseCol);
                    }
                } else {
                    renderer.drawCircleOrCylinder(p.pos, 0.075, 0.0, baseCol, {0.2f, 0.15f, 0.1f, 0.35f}, false);
                }
            }
        } else if (!is3D) {
            // 2D Orthographic Liquid Mode: Continuous translucent water cross-section with FVM wave surface
            std::vector<double> fvmH = fvmBasin_.extractWaterHeightfield();
            int nx = fvmBasin_.getNx();
            int midZ = fvmBasin_.getNz() / 2;

            Color4 water2DCol{baseCol.r, baseCol.g, baseCol.b, 0.48f};
            double dx = 11.6 / (nx - 1);
            std::vector<dfsim::Vec3d> waveCrest;
            waveCrest.reserve(nx);

            for (int i = 0; i < nx; ++i) {
                double wx = -5.6 + i * dx;
                double floorY = computeBasinFloorY(wx);
                double surfY = std::max(floorY, surfaceTopY + (fvmH[midZ * nx + i] - 0.50));
                if (surfY > floorY + 0.01) {
                    double hCol = surfY - floorY;
                    renderer.drawBox({wx, floorY + 0.5 * hCol, 0.2}, {0.55 * dx, 0.5 * hCol, 0.1}, 0.0,
                                     water2DCol, {0, 0, 0, 0}, false);
                    waveCrest.push_back({wx, surfY, 0.25});
                }
            }
            if (waveCrest.size() >= 2) {
                renderer.drawPolyline(waveCrest, {0.75f, 0.95f, 1.0f, 0.92f}, false);
            }
        } else {

            // In 3D Perspective for real fluids (Water, Syrup, Oil, Honey, Mercury):
            // Render continuous refractive & caustic-lit water volume driven by the 2D FVM heightfield
            std::vector<double> fvmH = fvmBasin_.extractWaterHeightfield();
            int nx = fvmBasin_.getNx();
            int nz = fvmBasin_.getNz();
            std::vector<double> surfaceHeights(fvmH.size());

            for (int k = 0; k < nz; ++k) {
                for (int i = 0; i < nx; ++i) {
                    double wx = -5.6 + (11.6 * i) / (nx - 1);
                    double rampFloorY = computeBasinFloorY(wx);
                    double waveY = surfaceTopY + (fvmH[k * nx + i] - 0.50);
                    surfaceHeights[k * nx + i] = std::max(rampFloorY + 0.02, waveY);
                }
            }

            renderer.setWaterLevel(surfaceTopY, simTime_);
            renderer.drawWaterSurface(surfaceHeights, nx, nz,
                                      -5.6, 6.0, -0.40, 0.40, -0.38,
                                      baseCol, simTime_, true);
        }

        // Highlight selected body if clicked
        const auto& bodies = world_.getBodies();
        if (selectedBodyId_ >= 0 && selectedBodyId_ < static_cast<int>(bodies.size())) {
            const auto& b = bodies[selectedBodyId_];
            renderer.drawCircleOrCylinder(b.pos, b.getBoundingRadius() * 1.15, b.orientationRad.z,
                                          {1.0f, 0.9f, 0.2f, 0.08f},
                                          {1.0f, 0.9f, 0.2f, 1.0f}, false);
        }
    }

    void renderTelemetryHUD() override {
        const auto& chassis = world_.getBodies()[chassisId_];
        dfsim::FluidProperties props = getMediumProperties(fluidTypeIdx_);
        double peakStressKPa = enableFeaTires_
            ? std::max(femTires_[0].getMaxVonMisesStress(), femTires_[1].getMaxVonMisesStress()) * 1e-3
            : 0.0;

        ImGui::Text("Click chassis/wheel to edit Mass | Hold A/D for throttle boost | Tab for 2D/3D");
        ImGui::Text("Medium: %s (rho = %.0f kg/m^3) | Speed = %.2f m/s | Altitude y = %.2f m | FVM Wave = %.2f m/s",
                    props.name.c_str(), props.density, chassis.vel.norm(), chassis.pos.y, fvmBasin_.computeMaxWaveSpeed());
        if (enableFeaTires_) {
            ImGui::Text("Neo-Hookean FEA Tires: E = %.2f MPa | Peak Tread von Mises Stress = %.2f kPa | Max Strain = %.4f",
                        tireYoungsModulusPa_ * 1e-6, peakStressKPa,
                        std::max(femTires_[0].getMaxPrincipalStrain(), femTires_[1].getMaxPrincipalStrain()));
        }
    }

    void renderControlsWindow(Camera&) override {
        // Preserve 2D/3D camera view when switching fluid or granular medium
        if (ImGui::Combo("Basin Medium", &fluidTypeIdx_,
                         "Water (20 C)\0"
                         "Maple / Corn Syrup\0"
                         "SAE 30 Motor Oil\0"
                         "Honey\0"
                         "Mercury (Hg)\0"
                         "Dry Desert Sand (Granular)\0"
                         "Wet Mud / Quicksand\0")) {
            resetSimTime();
            reset();
        }

        float omega = static_cast<float>(driveOmega_);
        if (ImGui::SliderFloat("Wheel Drive Speed (rad/s)", &omega, -18.0f, 8.0f, "%.1f rad/s")) {
            driveOmega_ = static_cast<double>(omega);
        }

        float depth = static_cast<float>(waterDepth_);
        if (ImGui::SliderFloat("Basin Surface Level y_top (m)", &depth, 0.10f, 1.35f, "%.2f m")) {
            waterDepth_ = static_cast<double>(depth);
            resetSimTime();
            reset();
        }

        ImGui::Separator();
        if (ImGui::Checkbox("Enable Neo-Hookean FEA Rubber Tires", &enableFeaTires_) && enableFeaTires_) {
            syncFemTiresWithWheels(0.016, true); // Re-snap tire nodes cleanly to current wheel positions
        }
        if (enableFeaTires_) {
            float eMPa = static_cast<float>(tireYoungsModulusPa_ * 1e-6);
            if (ImGui::SliderFloat("Tire Rubber Modulus E (MPa)", &eMPa, 0.8f, 8.0f, "%.2f MPa")) {
                tireYoungsModulusPa_ = static_cast<double>(eMPa) * 1e6;
                for (int w = 0; w < 2; ++w) {
                    auto mat = femTires_[w].getMaterial();
                    mat.youngsModulus = tireYoungsModulusPa_;
                    femTires_[w].setMaterial(mat);
                }
            }
        }

        drawRigidBodyInspector(world_, selectedBodyId_);
    }

    void renderPlotsWindow() override {
        if (tHist_.empty()) {
            ImGui::Text("Press Play (Space) to stream vehicle & FEA tire telemetry...");
            return;
        }

        ImGui::Checkbox("Auto-Fit Y-Axis", &autoFitYAxis_);
        ImGui::SameLine();
        ImGui::TextDisabled("(Uncheck to manually zoom/pan Y-axis)");
        ImPlotCond yLimitCond = autoFitYAxis_ ? ImPlotCond_Always : ImPlotCond_Once;

        auto [minVIt, maxVIt] = std::minmax_element(speedHist_.begin(), speedHist_.end());
        auto [minHIt, maxHIt] = std::minmax_element(chassisYHist_.begin(), chassisYHist_.end());
        double yMin = std::min({0.0, *minVIt, *minHIt});
        double yMax = std::max({1.0, *maxVIt, *maxHIt}) * 1.15;

        if (ImPlot::BeginPlot("Vehicle Speed & Chassis Height During Fording", ImVec2(-1, 185))) {
            ImPlot::SetupAxes("Time t (s)", "Speed (m/s) / Height (m)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, yMin, yMax, yLimitCond);
            ImPlot::PlotLine("Vehicle Speed |v| (m/s)", tHist_.data(), speedHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::PlotLine("Chassis Height y (m)", tHist_.data(), chassisYHist_.data(),
                             static_cast<int>(tHist_.size()));
            ImPlot::EndPlot();
        }

        if (enableFeaTires_ && !tireStressHist_.empty()) {
            auto [minSIt, maxSIt] = std::minmax_element(tireStressHist_.begin(), tireStressHist_.end());
            double sMin = std::min(0.0, *minSIt);
            double sMax = std::max(5.0, *maxSIt * 1.15);

            if (ImPlot::BeginPlot("Deformable FEA Tire Peak von Mises Stress sigma_vM(t) [kPa]", ImVec2(-1, 185))) {
                ImPlot::SetupAxes("Time t (s)", "von Mises Stress (kPa)",
                                  ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
                ImPlot::SetupAxisLimits(ImAxis_Y1, sMin, sMax, yLimitCond);
                ImPlot::PlotLine("Peak Tire sigma_vM (kPa)", tHist_.data(), tireStressHist_.data(),
                                 static_cast<int>(tHist_.size()));
                ImPlot::EndPlot();
            }
        }
    }

protected:
    void configureCamera(Camera& camera) override {
        camera.reset2D(0.0, 0.8, 4.2);
    }

private:
    void syncFemTiresWithWheels(double dt, bool snapAllNodes) {
        auto& bodies = world_.getBodiesMutable();
        const int wheelIds[2] = {rearWheelId_, frontWheelId_};
        dfsim::FluidProperties fluidProps = getMediumProperties(fluidTypeIdx_);
        double surfaceTopY = -0.38 + waterDepth_;

        for (int w = 0; w < 2; ++w) {
            int bId = wheelIds[w];
            if (bId < 0 || bId >= static_cast<int>(bodies.size())) continue;
            dfsim::RigidBody& wheel = bodies[bId];

            auto& nodes = femTires_[w].getNodesMutable();
            for (auto& n : nodes) {
                dfsim::Vec3d worldTarget = wheel.localToWorld(n.restPos);
                if (snapAllNodes || n.fixed) {
                    n.pos = worldTarget;
                    n.vel = wheel.vel;
                } else {
                    // Apply viscous fluid / sand drag on submerged outer rubber tread nodes
                    if (n.pos.y < surfaceTopY) {
                        double drag = std::min(0.35, (0.015 + 0.002 * fluidProps.density) * dt);
                        n.vel.x *= (1.0 - drag);
                        n.vel.y *= (1.0 - drag);
                    }
                }
            }

            if (!snapAllNodes) {
                // Sub-step Neo-Hookean FEA rubber tire (CFL-guarded internally) & resolve smooth ground contact
                femTires_[w].step(dt, 36, -10.0);

                double contactImpulseY = 0.0;
                for (auto& n : femTires_[w].getNodesMutable()) {
                    if (n.fixed) continue;
                    double solidGroundY = computeSolidTerrainTopY(n.pos.x);
                    if (n.pos.y < solidGroundY) {
                        double pen = std::min(0.08, solidGroundY - n.pos.y);
                        // Smooth penalty contact instead of discontinuous position teleport
                        n.pos.y += 0.35 * pen;
                        if (n.vel.y < 0.0) n.vel.y *= 0.2;
                        n.vel.x = 0.5 * (n.vel.x + wheel.vel.x);
                        contactImpulseY += pen * 8.0;
                    }
                }
                // Feed bounded elastic tire reaction force back into the rigid wheel hub
                wheel.vel.y += std::min(0.35, contactImpulseY * dt);
            }
        }
    }

    static double computeSolidTerrainTopY(double x) {
        // Matches top surface of the 3 static basin boxes in reset()
        if (x < -2.15) return 0.54 + (-4.2 - x) * std::tan(dfsim::degToRad(24.0));
        if (x >  2.65) return 0.54 + (x - 4.8) * std::tan(dfsim::degToRad(24.0));
        return -0.405;
    }

    static double computeBasinFloorY(double x) {
        if (x < -2.3) return -0.38 + (-2.3 - x) * std::tan(dfsim::degToRad(24.0));
        if (x >  2.8) return -0.38 + (x - 2.8) * std::tan(dfsim::degToRad(24.0));
        return -0.38;
    }

    static dfsim::FluidProperties getMediumProperties(int idx) {
        if (idx <= 4) {
            return dfsim::getFluidPreset(static_cast<dfsim::FluidType>(idx));
        }
        if (idx == 5) {
            return {dfsim::FluidType::Custom, "Dry Desert Sand", 1600.0, 4.5, 1.8e7};
        }
        return {dfsim::FluidType::Custom, "Wet Mud / Quicksand", 1850.0, 14.0, 2.2e7};
    }

    static Color4 getMediumColor(int idx) {
        switch (idx) {
            case 0: return {0.18f, 0.60f, 0.95f, 0.85f}; // Water
            case 1: return {0.72f, 0.35f, 0.10f, 0.90f}; // Maple / Corn Syrup
            case 2: return {0.62f, 0.50f, 0.15f, 0.88f}; // SAE 30 Motor Oil
            case 3: return {0.92f, 0.68f, 0.12f, 0.92f}; // Honey
            case 4: return {0.76f, 0.79f, 0.84f, 0.95f}; // Mercury (Hg)
            case 5: return {0.86f, 0.74f, 0.46f, 1.00f}; // Dry Desert Sand
            case 6: return {0.38f, 0.28f, 0.20f, 1.00f}; // Wet Mud / Quicksand
        }
        return {0.18f, 0.60f, 0.95f, 0.85f};
    }

    dfsim::RigidBodyWorld world_;
    dfsim::SPHFluidSolver sph_;
    dfsim::FiniteVolumeGrid fvmBasin_;
    dfsim::FiniteElementSolver femTires_[2];

    int chassisId_              = 0;
    int rearWheelId_            = 1;
    int frontWheelId_           = 2;
    int selectedBodyId_         = -1;
    int fluidTypeIdx_           = 0;
    bool autoFitYAxis_          = true;
    bool enableFeaTires_        = true;
    double driveOmega_          = -7.5;
    double waterDepth_          = 1.25; // Puts water surface at y = +0.87 m (half-submerging chassis on riverbed)
    double tireYoungsModulusPa_ = 2.6e6;

    std::vector<double> tHist_;
    std::vector<double> chassisYHist_;
    std::vector<double> speedHist_;
    std::vector<double> tireStressHist_;
};

} // namespace dfsim_ui

int main() {
    dfsim_ui::HmmwvFordingChapter chapter;
    dfsim_ui::AppHost app;
    return app.run(chapter, 1480, 880);
}
