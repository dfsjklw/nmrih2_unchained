#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>

namespace custom_difficulty {

constexpr int kFirstAttrOffset = 0x038;
constexpr int kLastAttrOffset = 0x228;
constexpr int kAttrStride = 0x10;
constexpr int kAttrCount = 32;  // 0x038..0x228 inclusive

enum class Group { Zombie, Loot };
enum class Kind { Mul, Add };

struct Settings {
    // Loot / Resource Density
    bool lootOverride = true;
    float ammoSpawn = 1.0f;
    float weaponSpawn = 1.0f;
    float utilitySpawn = 1.0f;
    float supplySpawn = 1.0f;
    float firearmMinAmmo = 1.0f;
    float firearmMaxAmmo = 1.0f;
    float ammoBoxAmmo = 1.0f;

    // Zombie Spawn & Threat
    bool zombieOverride = false;
    float zombieSpawnRate = 1.0f;
    float threatTimeScale = 1.0f;
    float maxThreatBonus = 0.0f;

    // Type Multipliers & Distribution
    float primeChanceAdd = 0.0f;
    float runnerChanceAdd = 0.0f;
    float shamblerDistribution = 1.0f;
    float runnerDistribution = 1.0f;
    float primeDistribution = 1.0f;

    // Per-Type Max Count & Cooldowns
    float shamblerMaxCount = 1.0f;
    float runnerMaxCount = 1.0f;
    float primeMaxCount = 1.0f;
    float shamblerCooldown = 1.0f;
    float runnerCooldown = 1.0f;
    float primeCooldown = 1.0f;

    // Movement Speed
    float zombieSpeed = 1.0f;

    // Diagnostics
    bool logReport = false;
};

struct AttrMeta {
    const char* name;
    int offset;
    Group group;
    Kind kind;
    float minVal;
    float maxVal;
};

// Verified UKAttributeSet_Global offsets for Steam build 27282489.
inline constexpr AttrMeta kAttrs[kAttrCount] = {
    {"SectorThreatLevelTimeMultiplier", 0x038, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"GreenMaxThreatLevelModifier", 0x048, Group::Zombie, Kind::Add, -10.0f, 32.0f},
    {"PurpleMaxThreatLevelModifier", 0x058, Group::Zombie, Kind::Add, -10.0f, 32.0f},
    {"YellowMaxThreatLevelModifier", 0x068, Group::Zombie, Kind::Add, -10.0f, 32.0f},
    {"OrangeMaxThreatLevelModifier", 0x078, Group::Zombie, Kind::Add, -10.0f, 32.0f},
    {"ZombieSpawnRateModifier", 0x088, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"PrimeSpawnChanceIncrease", 0x098, Group::Zombie, Kind::Add, -1.0f, 10.0f},
    {"RunnerSpawnChanceIncrease", 0x0a8, Group::Zombie, Kind::Add, -1.0f, 10.0f},
    {"PrimeMaxCountModifier", 0x0b8, Group::Zombie, Kind::Mul, 0.0f, 32.0f},
    {"RunnerMaxCountModifier", 0x0c8, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"ShamblerMaxCountModifier", 0x0d8, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"PrimeSelectionCooldownModifier", 0x0e8, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"RunnerSelectionCooldownModifier", 0x0f8, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"ShamblerSelectionCooldownModifier", 0x108, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"PrimeRespawnCooldownModifier", 0x118, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"RunnerRespawnCooldownModifier", 0x128, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"ShamblerRespawnCooldownModifier", 0x138, Group::Zombie, Kind::Mul, 0.01f, 32.0f},
    {"PrimeDistributionModifier", 0x148, Group::Zombie, Kind::Mul, 0.0f, 32.0f},
    {"RunnerDistributionModifier", 0x158, Group::Zombie, Kind::Mul, 0.0f, 32.0f},
    {"ShamblerDistributionModifier", 0x168, Group::Zombie, Kind::Mul, 0.0f, 32.0f},
    {"MovementSpeedMultiplier_Walker", 0x178, Group::Zombie, Kind::Mul, 0.01f, 10.0f},
    {"MovementSpeedMultiplier_Runner", 0x188, Group::Zombie, Kind::Mul, 0.01f, 10.0f},
    {"MovementSpeedMultiplier_Prime", 0x198, Group::Zombie, Kind::Mul, 0.01f, 10.0f},
    {"MovementSpeedMultiplier_Shambler", 0x1a8, Group::Zombie, Kind::Mul, 0.01f, 10.0f},
    {"MovementSpeedMultiplier_Crawler", 0x1b8, Group::Zombie, Kind::Mul, 0.01f, 10.0f},
    {"AmmoSpawnAmountMultiplier", 0x1c8, Group::Loot, Kind::Mul, 0.0f, 32.0f},
    {"WeaponSpawnAmountMultiplier", 0x1d8, Group::Loot, Kind::Mul, 0.0f, 32.0f},
    {"UtilityItemSpawnAmountMultiplier", 0x1e8, Group::Loot, Kind::Mul, 0.0f, 32.0f},
    {"SupplyItemSpawnAmountMultiplier", 0x1f8, Group::Loot, Kind::Mul, 0.0f, 32.0f},
    {"FirearmMinimumSpawnedAmmoCountMultiplier", 0x208, Group::Loot, Kind::Mul, 0.0f, 32.0f},
    {"FirearmMaximumSpawnedAmmoCountMultiplier", 0x218, Group::Loot, Kind::Mul, 0.0f, 32.0f},
    {"AmmoBoxSpawnedAmmoCountMultiplier", 0x228, Group::Loot, Kind::Mul, 0.0f, 32.0f},
};

constexpr int kIdxSpawnRate = 5;
constexpr int kIdxShamblerMax = 10;
constexpr int kIdxAmmoSpawn = 25;
constexpr int kIdxWeaponSpawn = 26;

inline int IndexFromOffset(int offset) {
    if (offset < kFirstAttrOffset || offset > kLastAttrOffset) return -1;
    const int delta = offset - kFirstAttrOffset;
    if ((delta & (kAttrStride - 1)) != 0) return -1;
    return delta / kAttrStride;
}

inline float SliderFor(const Settings& s, int idx) {
    switch (idx) {
        case 0:  return s.threatTimeScale;
        case 1:
        case 2:
        case 3:
        case 4:  return s.maxThreatBonus;
        case 5:  return s.zombieSpawnRate;
        case 6:  return s.primeChanceAdd;
        case 7:  return s.runnerChanceAdd;
        case 8:  return s.primeMaxCount;
        case 9:  return s.runnerMaxCount;
        case 10: return s.shamblerMaxCount;
        case 11:
        case 14: return s.primeCooldown;
        case 12:
        case 15: return s.runnerCooldown;
        case 13:
        case 16: return s.shamblerCooldown;
        case 17: return s.primeDistribution;
        case 18: return s.runnerDistribution;
        case 19: return s.shamblerDistribution;
        case 20:
        case 21:
        case 22:
        case 23:
        case 24: return s.zombieSpeed;
        case 25: return s.ammoSpawn;
        case 26: return s.weaponSpawn;
        case 27: return s.utilitySpawn;
        case 28: return s.supplySpawn;
        case 29: return s.firearmMinAmmo;
        case 30: return s.firearmMaxAmmo;
        case 31: return s.ammoBoxAmmo;
        default: return 1.0f;
    }
}

inline float Compute(const Settings& s, int idx, float vanilla) {
    if (idx < 0 || idx >= kAttrCount) return vanilla;
    const AttrMeta& meta = kAttrs[idx];
    const float v = SliderFor(s, idx);
    const bool overrideMode = (meta.group == Group::Loot) ? s.lootOverride : s.zombieOverride;
    const float raw =
        (meta.kind == Kind::Mul) ? (overrideMode ? v : (vanilla * v)) : (overrideMode ? v : (vanilla + v));
    if (!std::isfinite(raw)) return vanilla;
    return std::clamp(raw, meta.minVal, meta.maxVal);
}

struct TrackedSet {
    float vanillaBase[kAttrCount]{};
    float vanillaCurrent[kAttrCount]{};
    bool initialized = false;

    static float ReadFloat(const char* mem, int offset) {
        float v = 0.0f;
        std::memcpy(&v, mem + offset, sizeof(v));
        return v;
    }

    static void WriteFloat(char* mem, int offset, float v) { std::memcpy(mem + offset, &v, sizeof(v)); }

    void Snapshot(const char* setMem) {
        if (initialized || !setMem) return;
        for (int i = 0; i < kAttrCount; ++i) {
            vanillaBase[i] = ReadFloat(setMem, kAttrs[i].offset + 8);
            vanillaCurrent[i] = ReadFloat(setMem, kAttrs[i].offset + 12);
        }
        initialized = true;
    }

    void ApplyAll(char* setMem, const Settings& s, int skipOffset = -1) const {
        if (!initialized || !setMem) return;
        for (int i = 0; i < kAttrCount; ++i) {
            const int off = kAttrs[i].offset;
            if (off == skipOffset) continue;
            // Only scale CurrentValue; leave BaseValue untouched so GAS difficulty GEs never double-multiply.
            WriteFloat(setMem, off + 12, Compute(s, i, vanillaCurrent[i]));
        }
    }

    void RestoreAll(char* setMem) const {
        if (!initialized || !setMem) return;
        for (int i = 0; i < kAttrCount; ++i) {
            const int off = kAttrs[i].offset;
            WriteFloat(setMem, off + 8, vanillaBase[i]);
            WriteFloat(setMem, off + 12, vanillaCurrent[i]);
        }
    }

    void RecordVanilla(int offset, float incomingVanilla, bool isBase) {
        const int idx = IndexFromOffset(offset);
        if (idx < 0) return;
        if (isBase)
            vanillaBase[idx] = incomingVanilla;
        else
            vanillaCurrent[idx] = incomingVanilla;
    }

    float Intercept(int offset, float incomingVanilla, bool isBase, const Settings& s) {
        const int idx = IndexFromOffset(offset);
        if (idx < 0) return incomingVanilla;
        RecordVanilla(offset, incomingVanilla, isBase);
        return Compute(s, idx, incomingVanilla);
    }
};

}  // namespace custom_difficulty
