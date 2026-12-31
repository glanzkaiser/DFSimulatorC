// TankBallistics.h
#pragma once

#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include "MathTypes.h"
#include "FiniteElementSolver.h"
#include "FiniteVolumeGrid.h"

namespace dfsim {

enum class TankModelId {
    Leopard2 = 0,
    K2BlackPanther,
    Challenger2,
    Type99A,
    T14Armata,
    AlKhalid,
    M1A2Abrams,
    ArjunMk2,
    Leclerc,
    Zulfiqar3,
    Count
};

enum class TankWeaponId {
    KERound = 0,          // APFSDS Fin-Stabilized Kinetic Penetrator
    CERound,              // HEAT-FS Shaped Charge
    ATGM,                 // Guided Anti-Tank Missile
    SmartArtillery,       // Top-Attack Sensor-Fuzed Artillery Shell
    UnguidedArtillery,    // 155 mm High-Explosive Parabolic Shell
    TerminallyGuidedSub,  // Vertical Top-Attack Submunition
    GuidedMortar,         // High-Angle Plunging Mortar
    Bomblets,             // Multi-Submunition Cluster Spread
    RPG,                  // Rocket-Propelled Grenade
    Guns,                 // Continuous Rapid-Fire Autocannon / Coaxial Burst
    MinesIED,             // Emplaced Under-Belly / Roadside Blast Charge
    Count
};

struct TankPreset {
    TankModelId id;
    std::string name;
    std::string country;
    double massKg;               // Combat mass (kg)
    double maxRoadSpeedKmh;      // Max road speed (km/h)
    double frontalArmorRhaeMm;   // Nominal frontal RHAe protection (mm)
    double roofArmorRhaeMm;      // Top/roof RHAe protection (mm)
    double glacisSlopeDeg;       // Frontal glacis slope from vertical (deg)
    double gunCaliberMm;         // Main gun caliber (120 or 125 mm)
    double muzzleEnergyMJ;       // Nominal APFSDS kinetic energy (MJ)
    float bodyR, bodyG, bodyB;   // Camouflage base color
};

struct WeaponSpec {
    TankWeaponId id;
    std::string name;
    std::string category;
    bool isMissileGuided;        // Active guidance in flight
    bool isContinuousFire;       // Rapid-fire burst while trigger held
    bool isTopAttack;            // Dives onto thin roof armor
    bool isEmplacedMine;         // Deploys under enemy tank belly
    double launchSpeedMs;        // Scaled simulation flight speed (m/s)
    double realSpeedMs;          // Real-world velocity (m/s)
    double maxRangeM;            // Effective range (m)
    double penetrationRhaeMm;    // RHAe penetration capability (mm)
    double explosiveTntKg;       // High-explosive / blast equivalent (kg)
    double projectileMassKg;     // Projectile mass for recoil & momentum (kg)
    double reloadTimeSec;        // Reload / burst interval (s)
};

struct ActiveMunition {
    bool active = false;
    int ownerTankIdx = 0;        // 0 = Left Tank, 1 = Right Tank
    TankWeaponId weapon = TankWeaponId::KERound;
    Vec3d pos{0.0, 0.0, 0.0};
    Vec3d vel{0.0, 0.0, 0.0};
    double ageSec = 0.0;
    double fuseDelaySec = 0.0;
    bool hasSplitCluster = false;
};

struct SpallDebris {
    Vec3d pos{0.0, 0.0, 0.0};
    Vec3d vel{0.0, 0.0, 0.0};
    double lifeSec = 1.5;
    double maxLifeSec = 1.5;
    bool isHotSpark = true;
};

struct TankCombatantState {
    TankPreset preset;
    TankWeaponId primaryWeapon   = TankWeaponId::KERound;
    TankWeaponId secondaryWeapon = TankWeaponId::ATGM;
    int activeWeaponSlot         = 0; // 0 = Primary, 1 = Secondary

    Vec3d hullPos{0.0, 0.0, 0.0};
    Vec3d hullVel{0.0, 0.0, 0.0};
    double barrelElevDeg = 4.0;
    double reloadTimer   = 0.0;

    double integrityPct  = 100.0; // Structural + Ammo rack integrity [0..100%]
    bool destroyed       = false;
    Vec3d turretOffset{0.0, 0.0, 0.0};
    Vec3d turretVel{0.0, 0.0, 0.0};
    double turretPitchRad = 0.0;
    double turretAngVel   = 0.0;

    FiniteElementSolver femArmor; // Deformable & fracturable 3D frontal/roof armor block
};

class TankBallisticsEngine {
public:
    static std::vector<TankPreset> getAllTankPresets();
    static std::vector<WeaponSpec> getAllWeaponSpecs();
    static const WeaponSpec& getWeaponSpec(TankWeaponId id);

    // Lanz-Odermatt & sloped armor penetration calculator
    static double computeEffectiveArmorMm(double nominalRhaeMm, double slopeDeg, double impactAngleRad, bool isTopAttack);
    static double computePenetrationProbability(const WeaponSpec& w, double effectiveArmorMm, double intactArmorFrac);

    // Apply ballistic impact onto target FEM armor, FVM blast grid, and spall debris pool
    static void resolveMunitionDetonation(const ActiveMunition& mun,
                                          TankCombatantState& attacker,
                                          TankCombatantState& target,
                                          FiniteVolumeGrid& blastFvm,
                                          std::vector<SpallDebris>& spallPool,
                                          std::string& outCombatLog);
};

} // namespace dfsim

