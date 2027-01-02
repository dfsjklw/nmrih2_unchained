#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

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
    bool useConfigFile = true;
};

inline std::string_view TrimAscii(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

inline std::string ToLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    for (size_t i = 0; i < s.size(); ++i)
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    return out;
}

inline std::string_view StripInlineComment(std::string_view s) {
    const size_t semi = s.find(';');
    const size_t hash = s.find('#');
    const size_t cut = std::min(semi, hash);
    if (cut != std::string_view::npos) s = s.substr(0, cut);
    return TrimAscii(s);
}

inline bool ParseBoolValue(std::string_view v, bool fallback) {
    const std::string l = ToLowerAscii(StripInlineComment(v));
    if (l == "1" || l == "true" || l == "yes" || l == "on") return true;
    if (l == "0" || l == "false" || l == "no" || l == "off") return false;
    return fallback;
}

inline bool ParseFloatValue(std::string_view v, float& out) {
    const std::string tmp(StripInlineComment(v));
    if (tmp.empty()) return false;
    char* end = nullptr;
    const float val = std::strtof(tmp.c_str(), &end);
    if (end == tmp.c_str() || *end != '\0' || !std::isfinite(val)) return false;
    out = val;
    return true;
}

inline int ParseConfigIni(std::string_view text, Settings& s) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }
    int applied = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view line = TrimAscii(text.substr(pos, nl - pos));
        pos = (nl == text.size()) ? text.size() + 1 : nl + 1;
        if (line.empty() || line.front() == ';' || line.front() == '#' || line.front() == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string key = ToLowerAscii(TrimAscii(line.substr(0, eq)));
        const std::string_view val = StripInlineComment(line.substr(eq + 1));
        float f = 0.0f;
        if (key == "lootoverride") { s.lootOverride = ParseBoolValue(val, s.lootOverride); ++applied; }
        else if (key == "ammospawn" && ParseFloatValue(val, f)) { s.ammoSpawn = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "weaponspawn" && ParseFloatValue(val, f)) { s.weaponSpawn = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "utilityspawn" && ParseFloatValue(val, f)) { s.utilitySpawn = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "supplyspawn" && ParseFloatValue(val, f)) { s.supplySpawn = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "firearmminammo" && ParseFloatValue(val, f)) { s.firearmMinAmmo = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "firearmmaxammo" && ParseFloatValue(val, f)) { s.firearmMaxAmmo = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "ammoboxammo" && ParseFloatValue(val, f)) { s.ammoBoxAmmo = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "zombieoverride") { s.zombieOverride = ParseBoolValue(val, s.zombieOverride); ++applied; }
        else if (key == "zombiespawnrate" && ParseFloatValue(val, f)) { s.zombieSpawnRate = std::clamp(f, 0.25f, 16.0f); ++applied; }
        else if (key == "threattimescale" && ParseFloatValue(val, f)) { s.threatTimeScale = std::clamp(f, 0.25f, 10.0f); ++applied; }
        else if (key == "maxthreatbonus" && ParseFloatValue(val, f)) { s.maxThreatBonus = std::clamp(f, -2.0f, 10.0f); ++applied; }
        else if (key == "primechanceadd" && ParseFloatValue(val, f)) { s.primeChanceAdd = std::clamp(f, -1.0f, 5.0f); ++applied; }
        else if (key == "runnerchanceadd" && ParseFloatValue(val, f)) { s.runnerChanceAdd = std::clamp(f, -1.0f, 5.0f); ++applied; }
        else if (key == "shamblerdistribution" && ParseFloatValue(val, f)) { s.shamblerDistribution = std::clamp(f, 0.0f, 10.0f); ++applied; }
        else if (key == "runnerdistribution" && ParseFloatValue(val, f)) { s.runnerDistribution = std::clamp(f, 0.0f, 10.0f); ++applied; }
        else if (key == "primedistribution" && ParseFloatValue(val, f)) { s.primeDistribution = std::clamp(f, 0.0f, 10.0f); ++applied; }
        else if (key == "shamblermaxcount" && ParseFloatValue(val, f)) { s.shamblerMaxCount = std::clamp(f, 0.25f, 16.0f); ++applied; }
        else if (key == "runnermaxcount" && ParseFloatValue(val, f)) { s.runnerMaxCount = std::clamp(f, 0.25f, 16.0f); ++applied; }
        else if (key == "primemaxcount" && ParseFloatValue(val, f)) { s.primeMaxCount = std::clamp(f, 0.25f, 16.0f); ++applied; }
        else if (key == "shamblercooldown" && ParseFloatValue(val, f)) { s.shamblerCooldown = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "runnercooldown" && ParseFloatValue(val, f)) { s.runnerCooldown = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "primecooldown" && ParseFloatValue(val, f)) { s.primeCooldown = std::clamp(f, 0.0f, 5.0f); ++applied; }
        else if (key == "zombiespeed" && ParseFloatValue(val, f)) { s.zombieSpeed = std::clamp(f, 0.25f, 3.0f); ++applied; }
        else if (key == "logreport") { s.logReport = ParseBoolValue(val, s.logReport); ++applied; }
    }
    return applied;
}

inline std::string FormatConfigIni(const Settings& s) {
    char buf[2048];
    std::snprintf(
        buf, sizeof(buf),
        "; custom-difficulty configuration file (used when UseConfigFile=1 in mod settings)\n"
        "; Edit values below: auto-reloads within ~5s, on map change, or immediately via !diff in chat.\n"
        "\n"
        "[Settings]\n"
        "LootOverride=%d\n"
        "AmmoSpawn=%.2f\n"
        "WeaponSpawn=%.2f\n"
        "UtilitySpawn=%.2f\n"
        "SupplySpawn=%.2f\n"
        "FirearmMinAmmo=%.2f\n"
        "FirearmMaxAmmo=%.2f\n"
        "AmmoBoxAmmo=%.2f\n"
        "\n"
        "ZombieOverride=%d\n"
        "ZombieSpawnRate=%.2f\n"
        "ThreatTimeScale=%.2f\n"
        "MaxThreatBonus=%.2f\n"
        "PrimeChanceAdd=%.2f\n"
        "RunnerChanceAdd=%.2f\n"
        "ShamblerDistribution=%.2f\n"
        "RunnerDistribution=%.2f\n"
        "PrimeDistribution=%.2f\n"
        "ShamblerMaxCount=%.2f\n"
        "RunnerMaxCount=%.2f\n"
        "PrimeMaxCount=%.2f\n"
        "ShamblerCooldown=%.2f\n"
        "RunnerCooldown=%.2f\n"
        "PrimeCooldown=%.2f\n"
        "ZombieSpeed=%.2f\n"
        "\n"
        "LogReport=%d\n",
        s.lootOverride ? 1 : 0, s.ammoSpawn, s.weaponSpawn, s.utilitySpawn, s.supplySpawn, s.firearmMinAmmo,
        s.firearmMaxAmmo, s.ammoBoxAmmo, s.zombieOverride ? 1 : 0, s.zombieSpawnRate, s.threatTimeScale,
        s.maxThreatBonus, s.primeChanceAdd, s.runnerChanceAdd, s.shamblerDistribution, s.runnerDistribution,
        s.primeDistribution, s.shamblerMaxCount, s.runnerMaxCount, s.primeMaxCount, s.shamblerCooldown,
        s.runnerCooldown, s.primeCooldown, s.zombieSpeed, s.logReport ? 1 : 0);
    return std::string(buf);
}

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
            // BaseValue is never modified by this mod; restore CurrentValue only.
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
