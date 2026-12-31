// TankBallistics.cpp
#include "dfsimulatorc++/TankBallistics.h"
#include <random>
#include <cstdio>

namespace dfsim {

std::vector<TankPreset> TankBallisticsEngine::getAllTankPresets() {
    return {
        {TankModelId::Leopard2,       "Leopard 2A7",      "Germany",     64500.0, 70.0, 840.0, 130.0, 68.0, 120.0, 12.5, 0.28f, 0.36f, 0.24f},
        {TankModelId::K2BlackPanther, "K2 Black Panther", "South Korea", 55000.0, 70.0, 810.0, 135.0, 66.0, 120.0, 12.5, 0.34f, 0.38f, 0.27f},
        {TankModelId::Challenger2,    "Challenger 2",     "UK",          68500.0, 59.0, 900.0, 145.0, 64.0, 120.0, 10.4, 0.32f, 0.39f, 0.26f},
        {TankModelId::Type99A,        "Type 99A",         "China",       56000.0, 78.0, 830.0, 125.0, 67.0, 125.0, 12.8, 0.26f, 0.42f, 0.25f},
        {TankModelId::T14Armata,      "T-14 Armata",      "Russia",      55000.0, 78.0, 910.0, 150.0, 68.0, 125.0, 15.0, 0.24f, 0.30f, 0.25f},
        {TankModelId::AlKhalid,       "Al-Khalid",        "Pakistan",    47000.0, 72.0, 660.0, 110.0, 62.0, 125.0, 11.5, 0.56f, 0.47f, 0.30f},
        {TankModelId::M1A2Abrams,     "M1A2 Abrams",      "USA",         65000.0, 67.0, 890.0, 140.0, 65.0, 120.0, 12.2, 0.72f, 0.62f, 0.42f},
        {TankModelId::ArjunMk2,       "Arjun Mk-II",      "India",       64000.0, 65.0, 710.0, 120.0, 60.0, 120.0, 10.8, 0.35f, 0.42f, 0.26f},
        {TankModelId::Leclerc,        "Leclerc",          "France",      56000.0, 72.0, 780.0, 125.0, 65.0, 120.0, 12.6, 0.33f, 0.40f, 0.27f},
        {TankModelId::Zulfiqar3,      "Zulfiqar 3",       "Iran",        52000.0, 70.0, 610.0, 105.0, 60.0, 125.0, 11.0, 0.36f, 0.37f, 0.35f}
    };
}

std::vector<WeaponSpec> TankBallisticsEngine::getAllWeaponSpecs() {
    return {
        {TankWeaponId::KERound,             "KE Round (APFSDS Dart)",     "Kinetic Penetrator", false, false, false, false, 24.0, 1750.0,  4000.0, 820.0,  0.0,  8.5, 2.2},
        {TankWeaponId::CERound,             "CE Round (HEAT-FS)",         "Shaped Charge",      false, false, false, false, 18.0, 1150.0,  3500.0, 650.0,  4.8, 14.0, 2.4},
        {TankWeaponId::ATGM,                "ATGM (Tandem Missile)",      "Guided Missile",      true, false, false, false, 11.5,  280.0,  5500.0, 920.0,  7.5, 24.0, 3.2},
        {TankWeaponId::SmartArtillery,      "Smart Artillery (Top-Atk)",  "Guided Shell",        true, false,  true, false, 14.0,  620.0, 30000.0, 260.0,  8.2, 43.0, 3.8},
        {TankWeaponId::UnguidedArtillery,   "Unguided Artillery (HE)",    "Indirect HE Shell",  false, false,  true, false, 13.5,  680.0, 24000.0, 140.0, 11.5, 45.0, 3.5},
        {TankWeaponId::TerminallyGuidedSub, "Terminally Guided Submun.",   "Top-Attack Dart",     true, false,  true, false, 13.0,  420.0, 15000.0, 240.0,  3.5, 12.0, 3.0},
        {TankWeaponId::GuidedMortar,        "Guided / Unguided Mortar",   "Plunging Mortar",     true, false,  true, false, 11.0,  310.0,  7200.0, 165.0,  6.8, 16.0, 2.8},
        {TankWeaponId::Bomblets,            "Bomblets (Cluster Spread)",  "Cluster Top-Attack", false, false,  true, false, 12.0,  340.0, 12000.0, 190.0,  2.4, 18.0, 3.6},
        {TankWeaponId::RPG,                 "RPG (HEAT Rocket)",          "Infantry Rocket",    false, false, false, false, 12.5,  295.0,   500.0, 440.0,  2.8,  4.5, 1.8},
        {TankWeaponId::Guns,                "Guns (Rapid Autocannon)",    "Continuous Fire",    false,  true, false, false, 20.0,  920.0,  1800.0,  85.0,  0.15, 0.4, 0.14},
        {TankWeaponId::MinesIED,            "Mines / IED (Belly Blast)",  "Emplaced Charge",    false, false, false,  true,  0.0,    0.0,     0.0, 220.0, 12.0, 15.0, 4.0}
    };
}

const WeaponSpec& TankBallisticsEngine::getWeaponSpec(TankWeaponId id) {
    static const std::vector<WeaponSpec> kSpecs = getAllWeaponSpecs();
    size_t idx = static_cast<size_t>(id);
    if (idx >= kSpecs.size()) return kSpecs[0];
    return kSpecs[idx];
}

double TankBallisticsEngine::computeEffectiveArmorMm(double nominalRhaeMm, double slopeDeg,
                                                       double impactAngleRad, bool isTopAttack) {
    if (isTopAttack) {
        // Top-attack munitions strike thin turret/hull roof armor nearly orthogonally
        return nominalRhaeMm * 0.95;
    }
    double effDeg = std::clamp(slopeDeg + std::abs(impactAngleRad) * (180.0 / Constants::PI) * 0.35, 0.0, 82.0);
    double cosTheta = std::max(0.14, std::cos(degToRad(effDeg)));
    return nominalRhaeMm / cosTheta;
}

double TankBallisticsEngine::computePenetrationProbability(const WeaponSpec& w,
                                                           double effectiveArmorMm,
                                                           double intactArmorFrac) {
    // Weakened/fractured FEM armor reduces effective resistance
    double degradedArmor = effectiveArmorMm * (0.25 + 0.75 * std::clamp(intactArmorFrac, 0.0, 1.0));
    if (degradedArmor <= 1.0) return 1.0;
    double ratio = w.penetrationRhaeMm / degradedArmor;
    return std::clamp(0.5 + 1.35 * (ratio - 0.85), 0.05, 1.0);
}

void TankBallisticsEngine::resolveMunitionDetonation(const ActiveMunition& mun,
                                                       TankCombatantState& attacker,
                                                       TankCombatantState& target,
                                                       FiniteVolumeGrid& blastFvm,
                                                       std::vector<SpallDebris>& spallPool,
                                                       std::string& outCombatLog) {
    const WeaponSpec& w = getWeaponSpec(mun.weapon);
    double impactAngle = std::atan2(mun.vel.y, std::max(0.1, std::abs(mun.vel.x)));

    double baseArmor = (w.isTopAttack || w.isEmplacedMine)
        ? target.preset.roofArmorRhaeMm
        : target.preset.frontalArmorRhaeMm;
    double slope = (w.isTopAttack || w.isEmplacedMine) ? 10.0 : target.preset.glacisSlopeDeg;
    double effArmorMm = computeEffectiveArmorMm(baseArmor, slope, impactAngle, w.isTopAttack || w.isEmplacedMine);

    // Scale KE penetration by attacker's gun muzzle energy ratio
    double gunScale = (mun.weapon == TankWeaponId::KERound)
        ? (attacker.preset.muzzleEnergyMJ / 12.5)
        : 1.0;
    WeaponSpec scaledW = w;
    scaledW.penetrationRhaeMm *= gunScale;

    double intactFrac = target.femArmor.getIntactVolumeFraction();
    double penProb = computePenetrationProbability(scaledW, effArmorMm, intactFrac);

    // 1. Check Ricochet on extreme oblique angles for KE/CE rounds
    if (!w.isTopAttack && !w.isEmplacedMine && std::abs(impactAngle) > degToRad(52.0) && penProb < 0.35) {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "%s ricocheted off %s sloped armor! (Eff. Armor %.0f mm)",
                      w.name.c_str(), target.preset.name.c_str(), effArmorMm);
        outCombatLog = buf;

        // Spawn grazing spark shower
        for (int s = 0; s < 14; ++s) {
            SpallDebris sp;
            sp.pos = mun.pos;
            sp.vel = {-mun.vel.x * 0.25, std::abs(mun.vel.x) * (0.35 + 0.05 * s), (s % 3 - 1) * 2.5};
            sp.lifeSec = sp.maxLifeSec = 0.7;
            sp.isHotSpark = true;
            spallPool.push_back(sp);
        }
        return;
    }

    // 2. Apply Localized Impulsive Load to Target's 3D Deformable FEM Armor Block
    double loadScale = (scaledW.penetrationRhaeMm * 280.0) + (w.explosiveTntKg * 14000.0);
    Vec3d impulseDir = (mun.vel.normSq() > 1e-4) ? mun.vel.normalized() : Vec3d{0.0, 1.0, 0.0};
    target.femArmor.applyPointLoad(mun.pos, impulseDir * loadScale, w.isContinuousFire ? 0.25 : 0.55);

    // Give target hull realistic momentum kickback from shell impact
    double impulseNs = w.projectileMassKg * w.realSpeedMs * 0.04 + w.explosiveTntKg * 350.0;
    target.hullVel.x += (impulseDir.x * impulseNs) / std::max(10000.0, target.preset.massKg);

    // 3. Inject Compressible Gas FVM Shockwave at Impact / Detonation Point
    double normX = std::clamp((mun.pos.x + 6.0) / 12.0, 0.08, 0.92);
    double normY = std::clamp((mun.pos.y + 1.5) / 5.0,  0.10, 0.90);
    double blastMomentum = 12.0 + w.explosiveTntKg * 14.0;
    blastFvm.addMomentumImpulse(normX, normY, 0.50, {impulseDir.x * blastMomentum, std::abs(impulseDir.y) * 8.0 + 6.0, 0.0}, 0.65);
    if (w.explosiveTntKg > 0.2) {
        blastFvm.addThermalSource(normX, normY, 0.50, w.explosiveTntKg * 85000.0, 0.05);
    }

    // 4. Compute Structural & Internal Ammo Integrity Damage
    double rawDamage = (penProb >= 0.45)
        ? (18.0 + 24.0 * penProb + w.explosiveTntKg * 2.2)
        : (3.5 + w.explosiveTntKg * 1.4); // Non-penetrating spall/concussion damage
    if (w.isContinuousFire) rawDamage *= 0.22; // Balanced per-bullet damage for rapid autocannon

    target.integrityPct = std::max(0.0, target.integrityPct - rawDamage);

    // 5. Spawn Exterior Armor Fragments & Inward Interior Spall Cone
    int sparkCount = w.isContinuousFire ? 6 : 22;
    for (int s = 0; s < sparkCount; ++s) {
        double a = (2.0 * Constants::PI * s) / sparkCount;
        SpallDebris sp;
        sp.pos = mun.pos;
        sp.vel = {
            impulseDir.x * (penProb >= 0.45 ? 7.5 : -4.5) + 4.0 * std::cos(a),
            3.5 + 4.5 * std::sin(a),
            3.5 * std::sin(a * 1.7)
        };
        sp.lifeSec = sp.maxLifeSec = (penProb >= 0.45) ? 1.4 : 0.85;
        sp.isHotSpark = true;
        spallPool.push_back(sp);
    }

    char buf[200];
    if (target.integrityPct <= 0.0 && !target.destroyed) {
        target.destroyed = true;
        target.turretVel = {impulseDir.x * 2.2, 8.8, 0.8};
        target.turretAngVel = (mun.ownerTankIdx == 0) ? -3.4 : 3.4;

        // Massive catastrophic ammo cook-off FVM blast
        blastFvm.addMomentumImpulse(normX, normY, 0.50, {0.0, 85.0, 0.0}, 1.1);
        blastFvm.addThermalSource(normX, normY, 0.50, 450000.0, 0.08);
        std::snprintf(buf, sizeof(buf), "CATASTROPHIC KILL! %s penetrated %s (%.0f vs %.0f mm RHAe) -> Turret Pop-Off!",
                      w.name.c_str(), target.preset.name.c_str(), scaledW.penetrationRhaeMm, effArmorMm);
    } else if (penProb >= 0.45) {
        std::snprintf(buf, sizeof(buf), "PENETRATION! %s pierced %s (%.0f vs %.0f mm RHAe) | Integrity: %.1f%%",
                      w.name.c_str(), target.preset.name.c_str(), scaledW.penetrationRhaeMm, effArmorMm, target.integrityPct);
    } else {
        std::snprintf(buf, sizeof(buf), "ARMOR HELD! %s non-penetration on %s (%.0f vs %.0f mm RHAe) | Integrity: %.1f%%",
                      w.name.c_str(), target.preset.name.c_str(), scaledW.penetrationRhaeMm, effArmorMm, target.integrityPct);
    }
    outCombatLog = buf;
}

} // namespace dfsim
