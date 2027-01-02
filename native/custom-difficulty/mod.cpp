#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

#include "../../sdk/unchained.h"
#include "../../sdk/game.h"
#include "difficulty.h"

extern char* Unchained_Image;  // the game, or test stand-in

namespace custom_difficulty {

using AttrChangeFn = void (*)(void*, const void*, float*);

struct LiveSet {
    int objIndex = -1;
    bool applied = false;
    bool reported = false;
    TrackedSet state;
};

static const UnchainedApi* g_api = nullptr;
static void* g_self = nullptr;
static bool g_on = false;
static Settings g_settings;
static std::map<void*, LiveSet> g_sets;
static ULONGLONG g_nextScan = 0;
static ULONGLONG g_nextCfgCheck = 0;
static std::filesystem::file_time_type g_cfgMtime{};
static uintmax_t g_cfgSize = 0;
static bool g_hasCfgStat = false;
static AttrChangeFn oCurrent = nullptr;
static AttrChangeFn oBase = nullptr;

static char* Base() {
    static char* b = reinterpret_cast<char*>(GetModuleHandleW(nullptr));
    return Unchained_Image ? Unchained_Image : b;
}

static void* Object(int i) {
    char** chunks = At<char**>(Base(), off::ObjectChunks);
    const int count = At<int>(Base(), off::ObjectCount);
    if (!chunks || i < 0 || i >= count) return nullptr;
    char* chunk = chunks[i >> 16];
    if (!chunk) return nullptr;
    char* item = chunk + 0x18ull * (i & 0xffff);
    return (At<int>(item, 8) & off::ObjectDead) ? nullptr : At<void*>(item, 0);
}

static bool IsLiveGlobalSet(void* o) {
    if (!o) return false;
    if (At<int>(o, off::ObjectFlags) & 0x10) return false;  // skip CDO
    return At<void*>(o, 0) == static_cast<void*>(Base() + off::GlobalCurrent.vtable);
}

static LiveSet& Track(void* set) {
    const int curIdx = At<int>(set, off::ObjectIndex);
    auto [it, inserted] = g_sets.try_emplace(set);
    if (inserted || it->second.objIndex != curIdx) {
        it->second = {};
        it->second.objIndex = curIdx;
        it->second.state.Snapshot(static_cast<const char*>(set));
    }
    return it->second;
}

static float F(const char* key, float def) { return float(g_api->setting(g_self, key, double(def))); }

static bool GetConfigPath(std::filesystem::path& outPath) {
    if (!g_api || !g_api->folder) return false;
    const wchar_t* dir = g_api->folder(g_self);
    if (!dir || !dir[0]) return false;
    outPath = std::filesystem::path(dir) / L"config.ini";
    return true;
}

static void RecordConfigStat(const std::filesystem::path& cfgPath) {
    std::error_code ec1, ec2;
    const auto mt = std::filesystem::last_write_time(cfgPath, ec1);
    const auto sz = std::filesystem::file_size(cfgPath, ec2);
    g_hasCfgStat = (!ec1 && !ec2);
    if (g_hasCfgStat) {
        g_cfgMtime = mt;
        g_cfgSize = sz;
    }
}

static bool ReadSettings(bool keepPreviousOnError = false) {
    Settings s;
    const bool wantFile = g_api->setting(g_self, "UseConfigFile", 1) != 0;
    std::filesystem::path cfgPath;
    if (wantFile && GetConfigPath(cfgPath)) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(cfgPath, ec);
        if (!ec && !exists) {
            std::ofstream out(cfgPath, std::ios::binary | std::ios::trunc);
            if (out) {
                const std::string text = FormatConfigIni(s);
                out.write(text.data(), static_cast<std::streamsize>(text.size()));
                out.flush();
                g_api->log(g_self, "custom-difficulty: created default config.ini");
                RecordConfigStat(cfgPath);
                s.useConfigFile = true;
                g_settings = s;
                return true;
            }
            if (keepPreviousOnError) {
                g_api->log(g_self, "custom-difficulty: failed to create config.ini during reload, keeping previous settings");
                return false;
            }
            g_api->log(g_self, "custom-difficulty: failed to create config.ini, falling back to UI settings");
        } else if (!ec && exists) {
            std::ifstream in(cfgPath, std::ios::binary);
            if (in) {
                std::ostringstream ss;
                ss << in.rdbuf();
                if (!in.bad()) {
                    ParseConfigIni(ss.str(), s);
                    RecordConfigStat(cfgPath);
                    s.useConfigFile = true;
                    g_settings = s;
                    return true;
                }
            }
            if (keepPreviousOnError) {
                g_api->log(g_self, "custom-difficulty: failed to open config.ini during reload, keeping previous settings");
                return false;
            }
            g_api->log(g_self, "custom-difficulty: failed to open config.ini, falling back to UI settings");
        } else {
            if (keepPreviousOnError) {
                g_api->log(g_self, "custom-difficulty: failed to stat config.ini during reload, keeping previous settings");
                return false;
            }
            g_api->log(g_self, "custom-difficulty: failed to stat config.ini, falling back to UI settings");
        }
    }
    if (keepPreviousOnError) return false;
    s.useConfigFile = false;
    g_hasCfgStat = false;
    s.lootOverride = g_api->setting(g_self, "LootOverride", 1) != 0;
    s.ammoSpawn = F("AmmoSpawn", 1.0f);
    s.weaponSpawn = F("WeaponSpawn", 1.0f);
    s.utilitySpawn = F("UtilitySpawn", 1.0f);
    s.supplySpawn = F("SupplySpawn", 1.0f);
    s.firearmMinAmmo = F("FirearmMinAmmo", 1.0f);
    s.firearmMaxAmmo = F("FirearmMaxAmmo", 1.0f);
    s.ammoBoxAmmo = F("AmmoBoxAmmo", 1.0f);

    s.zombieOverride = g_api->setting(g_self, "ZombieOverride", 0) != 0;
    s.zombieSpawnRate = F("ZombieSpawnRate", 1.0f);
    s.threatTimeScale = F("ThreatTimeScale", 1.0f);
    s.maxThreatBonus = F("MaxThreatBonus", 0.0f);

    s.primeChanceAdd = F("PrimeChanceAdd", 0.0f);
    s.runnerChanceAdd = F("RunnerChanceAdd", 0.0f);
    s.shamblerDistribution = F("ShamblerDistribution", 1.0f);
    s.runnerDistribution = F("RunnerDistribution", 1.0f);
    s.primeDistribution = F("PrimeDistribution", 1.0f);

    s.shamblerMaxCount = F("ShamblerMaxCount", 1.0f);
    s.runnerMaxCount = F("RunnerMaxCount", 1.0f);
    s.primeMaxCount = F("PrimeMaxCount", 1.0f);
    s.shamblerCooldown = F("ShamblerCooldown", 1.0f);
    s.runnerCooldown = F("RunnerCooldown", 1.0f);
    s.primeCooldown = F("PrimeCooldown", 1.0f);

    s.zombieSpeed = F("ZombieSpeed", 1.0f);
    s.logReport = g_api->setting(g_self, "LogReport", 0) != 0;
    g_settings = s;
    return true;
}

static void DumpReport(const char* reason, bool printToScreen) {
    if (!g_api || !g_self) return;
    char buf[512];
    std::snprintf(buf, sizeof(buf), "diag: === custom-difficulty report (%s) ===", reason ? reason : "manual");
    g_api->log(g_self, buf);
    std::snprintf(buf, sizeof(buf),
                  "diag: config[%s]: LootOverride=%d ZombieOverride=%d SpawnRate=%.2f ThreatTime=%.2f MaxThreat=%+.2f "
                  "PrimeChance=%+.2f RunnerChance=%+.2f Dist=(%.2f,%.2f,%.2f) Max=(%.2f,%.2f,%.2f) "
                  "CD=(%.2f,%.2f,%.2f) Speed=%.2f Ammo=%.2f Weapon=%.2f Utility=%.2f Supply=%.2f "
                  "GunAmmo=(%.2f,%.2f) AmmoBox=%.2f",
                  g_settings.useConfigFile ? "config.ini" : "ui", g_settings.lootOverride ? 1 : 0,
                  g_settings.zombieOverride ? 1 : 0, g_settings.zombieSpawnRate, g_settings.threatTimeScale,
                  g_settings.maxThreatBonus, g_settings.primeChanceAdd, g_settings.runnerChanceAdd,
                  g_settings.shamblerDistribution, g_settings.runnerDistribution, g_settings.primeDistribution,
                  g_settings.shamblerMaxCount, g_settings.runnerMaxCount, g_settings.primeMaxCount,
                  g_settings.shamblerCooldown, g_settings.runnerCooldown, g_settings.primeCooldown,
                  g_settings.zombieSpeed, g_settings.ammoSpawn, g_settings.weaponSpawn, g_settings.utilitySpawn,
                  g_settings.supplySpawn, g_settings.firearmMinAmmo, g_settings.firearmMaxAmmo, g_settings.ammoBoxAmmo);
    g_api->log(g_self, buf);

    float liveSpawn = 0.0f, liveShambler = 0.0f, liveAmmo = 0.0f, liveWeapon = 0.0f;
    bool hasLive = false;
    for (const auto& [ptr, live] : g_sets) {
        if (Object(live.objIndex) != ptr) continue;
        hasLive = true;
        const char* mem = static_cast<const char*>(ptr);
        for (int i = 0; i < kAttrCount; ++i) {
            const int off = kAttrs[i].offset;
            const float liveBase = TrackedSet::ReadFloat(mem, off + 8);
            const float liveCur = TrackedSet::ReadFloat(mem, off + 12);
            const float vanBase = live.state.vanillaBase[i];
            const float vanCur = live.state.vanillaCurrent[i];
            const bool modified = (std::fabs(liveCur - vanCur) > 1e-3f) || (std::fabs(liveBase - vanBase) > 1e-3f);
            std::snprintf(buf, sizeof(buf), "diag:   %s: vanilla=(%.2f, %.2f) -> live=(%.2f, %.2f)%s", kAttrs[i].name,
                          vanBase, vanCur, liveBase, liveCur, modified ? " [MODIFIED]" : "");
            g_api->log(g_self, buf);
            if (i == kIdxSpawnRate) liveSpawn = liveCur;
            if (i == kIdxShamblerMax) liveShambler = liveCur;
            if (i == kIdxAmmoSpawn) liveAmmo = liveCur;
            if (i == kIdxWeaponSpawn) liveWeapon = liveCur;
        }
    }

    if (!hasLive) g_api->log(g_self, "diag: no live UKAttributeSet_Global found yet");

    if (printToScreen) {
        wchar_t msg[256];
        const wchar_t* src = g_settings.useConfigFile ? L"config.ini" : L"ui";
        if (hasLive)
            swprintf_s(msg,
                       L"[custom-difficulty|%ls] SpawnRate=%.2f ShamblerMax=%.2f Ammo=%.2f Weapon=%.2f (see unchained.log)",
                       src, liveSpawn, liveShambler, liveAmmo, liveWeapon);
        else
            swprintf_s(msg, L"[custom-difficulty|%ls] no live UKAttributeSet_Global found yet (see unchained.log)", src);
        g_api->print(g_self, msg);
    }
}

static bool CheckConfigFileModified() {
    if (!g_settings.useConfigFile) return false;
    std::filesystem::path cfgPath;
    if (!GetConfigPath(cfgPath)) return false;
    std::error_code ec1, ec2;
    const auto mt = std::filesystem::last_write_time(cfgPath, ec1);
    const auto sz = std::filesystem::file_size(cfgPath, ec2);
    if (ec1 || ec2) return false;
    if (!g_hasCfgStat || mt != g_cfgMtime || sz != g_cfgSize) {
        if (!ReadSettings(true)) return false;
        g_api->log(g_self, "custom-difficulty: reloaded modified config.ini");
        return true;
    }
    return false;
}

static void RestoreTrackedSets() {
    for (auto it = g_sets.begin(); it != g_sets.end();) {
        if (Object(it->second.objIndex) != it->first) {
            it = g_sets.erase(it);
            continue;
        }
        it->second.state.RestoreAll(static_cast<char*>(it->first));
        it->second.applied = false;
        ++it;
    }
}

static bool HasWorld() { return !(g_api && g_api->world) || (g_api->world() != nullptr); }

static void ScanAndSync(bool forceScan = false, bool forceApply = false) {
    // Prune dead objects first
    for (auto it = g_sets.begin(); it != g_sets.end();) {
        if (Object(it->second.objIndex) != it->first)
            it = g_sets.erase(it);
        else
            ++it;
    }

    if (g_api && g_api->joined()) {
        for (auto& [ptr, live] : g_sets) {
            live.state.RestoreAll(static_cast<char*>(ptr));
            live.applied = false;
        }
        return;
    }

    const ULONGLONG now = GetTickCount64();
    const bool hasWorld = HasWorld();
    const bool shouldScan = forceScan || (hasWorld && now >= g_nextScan);
    if (!shouldScan) {
        if (forceApply) {
            for (auto& [ptr, live] : g_sets) {
                if (g_on) {
                    live.state.ApplyAll(static_cast<char*>(ptr), g_settings);
                    live.applied = true;
                } else {
                    live.state.RestoreAll(static_cast<char*>(ptr));
                    live.applied = false;
                }
            }
        }
        return;
    }
    g_nextScan = now + (g_sets.empty() ? 1000 : 5000);

    // Discover any live UKAttributeSet_Global instances (handles Beginner where no GE fires
    // and ensures attributes untouched by difficulty GEs are applied even if hkBase ran first).
    bool needInitReport = false;
    const int count = At<int>(Base(), off::ObjectCount);
    for (int i = 0; i < count; ++i) {
        void* o = Object(i);
        if (!IsLiveGlobalSet(o)) continue;
        LiveSet& live = Track(o);
        if (g_on) {
            if (!live.applied || forceApply) {
                live.state.ApplyAll(static_cast<char*>(o), g_settings);
                live.applied = true;
            }
            if (!live.reported) {
                live.reported = true;
                needInitReport = true;
            }
        } else if (live.applied || forceApply) {
            live.state.RestoreAll(static_cast<char*>(o));
            live.applied = false;
        }
    }
    if (g_on && g_settings.logReport && needInitReport) DumpReport("match-init", false);
}

static void HandleAttrChange(void* set, const void* attr, float* newValue, bool isBase) {
    if (!set || !newValue || !attr) return;
    if (At<int>(set, off::ObjectFlags) & 0x10) return;  // skip CDO
    void* prop = At<void*>(const_cast<void*>(attr), off::AttributeProperty);
    if (!prop) return;
    const int propOff = At<int>(prop, off::PropertyOffset);
    const int idx = IndexFromOffset(propOff);
    if (idx < 0) return;

    LiveSet& live = Track(set);
    if (isBase) {
        // Keep BaseValue as pure vanilla so difficulty GEs compute from original values.
        live.state.RecordVanilla(propOff, *newValue, true);
        return;
    }
    if (g_on && !(g_api && g_api->joined())) {
        const float incoming = *newValue;
        // Call AFTER oCurrent so we aren't clamped to [0.01, 1.0] by vanilla PreAttributeChange.
        const float applied = live.state.Intercept(propOff, incoming, false, g_settings);
        *newValue = applied;
        if (g_settings.logReport && std::fabs(applied - incoming) > 1e-4f) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "diag: intercept Current %s: vanilla=%.3f -> applied=%.3f",
                          kAttrs[idx].name, incoming, applied);
            g_api->log(g_self, buf);
        }
        if (!live.applied) {
            live.state.ApplyAll(static_cast<char*>(set), g_settings, propOff);
            live.applied = true;
        }
    } else {
        live.state.RecordVanilla(propOff, *newValue, false);
    }
}

static void hkCurrent(void* set, const void* attr, float* newValue) {
    oCurrent(set, attr, newValue);
    HandleAttrChange(set, attr, newValue, false);
}

static void hkBase(void* set, const void* attr, float* newValue) {
    oBase(set, attr, newValue);
    HandleAttrChange(set, attr, newValue, true);
}

static bool Load(const UnchainedApi* api, void* self) {
    g_api = api;
    g_self = self;
    ReadSettings();

    const auto& cur = off::GlobalCurrent;
    const auto& base = off::GlobalBase;
    if (!api->hook(self, cur.vtable, cur.offset, cur.expected, (void*)hkCurrent, (void**)&oCurrent) ||
        !api->hook(self, base.vtable, base.offset, base.expected, (void*)hkBase, (void**)&oBase)) {
        api->log(self, "custom-difficulty: failed to hook UKAttributeSet_Global");
        return false;
    }

    api->log(self, "custom-difficulty: hooked UKAttributeSet_Global");
    return true;
}

static bool Event(int event, intptr_t arg) {
    switch (event) {
        case UC_ENABLE:
            g_on = true;
            ReadSettings();
            ScanAndSync(HasWorld(), true);
            break;
        case UC_DISABLE:
            g_on = false;
            RestoreTrackedSets();
            break;
        case UC_SETTINGS:
            ReadSettings();
            if (g_on) {
                ScanAndSync(HasWorld(), true);
                if (g_settings.logReport && !g_sets.empty()) DumpReport("settings-changed", false);
            }
            break;
        case UC_LEVEL:
            g_sets.clear();
            g_nextScan = 0;
            g_nextCfgCheck = 0;
            ReadSettings();
            break;
        case UC_TICK:
            if (g_on) {
                const ULONGLONG now = GetTickCount64();
                bool cfgChanged = false;
                if (now >= g_nextCfgCheck) {
                    g_nextCfgCheck = now + 5000;
                    cfgChanged = CheckConfigFileModified();
                }
                ScanAndSync(false, cfgChanged);
                if (cfgChanged && g_settings.logReport && !g_sets.empty()) DumpReport("config.ini-changed", false);
            }
            break;
        case UC_CHAT:
            if (g_on && arg && !_wcsicmp(reinterpret_cast<const wchar_t*>(arg), L"!diff")) {
                ReadSettings();
                ScanAndSync(true, true);
                DumpReport("chat:!diff", true);
                return true;
            }
            break;
        default:
            break;
    }
    return false;
}

}  // namespace custom_difficulty

#include "../../sdk/native.h"
UNCHAINED_NATIVE(custom_difficulty)
