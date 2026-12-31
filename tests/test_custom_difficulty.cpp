#include "../native/custom-difficulty/difficulty.h"
#include <cmath>
#include <cstdio>
#include <cstring>

static int g_failures = 0;

static bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

static void Expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}

static void SetAttr(char* buf, int offset, float base, float cur) {
    std::memcpy(buf + offset + 8, &base, sizeof(base));
    std::memcpy(buf + offset + 12, &cur, sizeof(cur));
}

static float GetBase(const char* buf, int offset) {
    float v = 0.0f;
    std::memcpy(&v, buf + offset + 8, sizeof(v));
    return v;
}

static float GetCur(const char* buf, int offset) {
    float v = 0.0f;
    std::memcpy(&v, buf + offset + 12, sizeof(v));
    return v;
}

static void InitDefaults(char* buf) {
    std::memset(buf, 0, 0x300);
    for (int i = 0; i < custom_difficulty::kAttrCount; ++i) {
        const auto& m = custom_difficulty::kAttrs[i];
        const float def = (m.kind == custom_difficulty::Kind::Mul) ? 1.0f : 0.0f;
        SetAttr(buf, m.offset, def, def);
    }
}

int main() {
    using namespace custom_difficulty;
    alignas(16) char buf[0x300];
    InitDefaults(buf);

    // Simulate Nightmare difficulty GameplayEffects
    SetAttr(buf, 0x1c8, 0.5f, 0.5f);  // AmmoSpawnAmountMultiplier
    SetAttr(buf, 0x1d8, 0.5f, 0.5f);  // WeaponSpawnAmountMultiplier
    SetAttr(buf, 0x1e8, 0.5f, 0.5f);  // UtilityItemSpawnAmountMultiplier
    SetAttr(buf, 0x088, 1.6f, 1.6f);  // ZombieSpawnRateModifier
    SetAttr(buf, 0x0d8, 1.5f, 1.5f);  // ShamblerMaxCountModifier
    SetAttr(buf, 0x0c8, 1.5f, 1.5f);  // RunnerMaxCountModifier
    SetAttr(buf, 0x0b8, 1.5f, 1.5f);  // PrimeMaxCountModifier
    SetAttr(buf, 0x048, 2.0f, 2.0f);  // GreenMaxThreatLevelModifier

    TrackedSet tracked;
    tracked.Snapshot(buf);

    // Test 1: Beginner loot (override=true, 1.0) + Nightmare x8 (override=false, 8.0)
    Settings s;
    s.lootOverride = true;
    s.zombieOverride = false;
    s.zombieSpawnRate = 8.0f;
    s.shamblerMaxCount = 8.0f;
    s.runnerMaxCount = 8.0f;
    s.primeMaxCount = 8.0f;

    tracked.ApplyAll(buf, s);
    Expect(Near(GetCur(buf, 0x1c8), 1.0f), "Beginner loot override sets AmmoSpawn to 1.0");
    Expect(Near(GetCur(buf, 0x1d8), 1.0f), "Beginner loot override sets WeaponSpawn to 1.0");
    Expect(Near(GetCur(buf, 0x1e8), 1.0f), "Beginner loot override sets UtilitySpawn to 1.0");
    Expect(Near(GetCur(buf, 0x088), 12.8f), "Nightmare x8 sets ZombieSpawnRate to 12.8 (1.6 * 8)");
    Expect(Near(GetCur(buf, 0x0d8), 12.0f), "Nightmare x8 sets ShamblerMaxCount to 12.0 (1.5 * 8)");
    Expect(Near(GetCur(buf, 0x0c8), 12.0f), "Nightmare x8 sets RunnerMaxCount to 12.0 (1.5 * 8)");
    Expect(Near(GetCur(buf, 0x0b8), 12.0f), "Nightmare x8 sets PrimeMaxCount to 12.0 (1.5 * 8)");

    // Test 2: No double-multiplication on repeated live slider adjustments
    s.zombieSpawnRate = 4.0f;
    tracked.ApplyAll(buf, s);
    Expect(Near(GetCur(buf, 0x088), 6.4f), "Live update to x4 gives 6.4 (no drift)");
    s.zombieSpawnRate = 8.0f;
    tracked.ApplyAll(buf, s);
    Expect(Near(GetCur(buf, 0x088), 12.8f), "Live update back to x8 gives 12.8 (no drift)");

    // Test 3: Intercept mid-match GameplayEffect updates
    const float lootOut = tracked.Intercept(0x1c8, 0.25f, false, s);
    const float rateOut = tracked.Intercept(0x088, 2.0f, false, s);
    Expect(Near(lootOut, 1.0f), "Intercept overrides mid-match AmmoSpawn 0.25 -> 1.0");
    Expect(Near(rateOut, 16.0f), "Intercept multiplies mid-match ZombieSpawnRate 2.0 * 8.0 -> 16.0");

    // Test 4: RestoreAll on UC_DISABLE restores CurrentValue while leaving live BaseValue untouched
    SetAttr(buf, 0x1c8, 0.75f, 9.9f);
    tracked.RestoreAll(buf);
    Expect(Near(GetCur(buf, 0x1c8), 0.25f), "RestoreAll restores updated vanilla AmmoSpawn 0.25");
    Expect(Near(GetCur(buf, 0x088), 2.0f), "RestoreAll restores updated vanilla ZombieSpawnRate 2.0");
    Expect(Near(GetBase(buf, 0x1c8), 0.75f), "RestoreAll leaves live BaseValue untouched");

    // Test 5: zombieOverride=true + additive fields + safe clamping
    Settings o;
    o.zombieOverride = true;
    o.maxThreatBonus = 3.0f;
    o.primeChanceAdd = 0.4f;
    o.runnerChanceAdd = 0.25f;
    o.shamblerCooldown = 0.0f;  // should clamp to >= 0.01f
    o.zombieSpeed = 1.5f;
    tracked.ApplyAll(buf, o);
    Expect(Near(GetCur(buf, 0x048), 3.0f), "zombieOverride replaces GreenMaxThreatLevelModifier with 3.0");
    Expect(Near(GetCur(buf, 0x098), 0.4f), "zombieOverride sets PrimeSpawnChanceIncrease to 0.4");
    Expect(Near(GetCur(buf, 0x0a8), 0.25f), "zombieOverride sets RunnerSpawnChanceIncrease to 0.25");
    Expect(Near(GetCur(buf, 0x108), 0.01f), "ShamblerSelectionCooldownModifier clamps safely to 0.01");
    Expect(Near(GetCur(buf, 0x178), 1.5f), "MovementSpeedMultiplier_Walker set to 1.5");
    Expect(Near(GetCur(buf, 0x1b8), 1.5f), "MovementSpeedMultiplier_Crawler set to 1.5");

    // Test 6: Invalid/unaligned offsets ignored
    Expect(IndexFromOffset(0x030) == -1, "Offset before table returns -1");
    Expect(IndexFromOffset(0x03c) == -1, "Unaligned offset returns -1");
    Expect(IndexFromOffset(0x238) == -1, "Offset past loot block returns -1");

    // Test 7: Default LogReport is off and all 32 attribute names are populated
    Settings def;
    Expect(!def.logReport, "LogReport defaults to false");
    bool allNamed = true;
    for (int i = 0; i < kAttrCount; ++i) {
        if (!kAttrs[i].name || kAttrs[i].name[0] == '\0') allNamed = false;
    }
    Expect(allNamed, "All 32 UKAttributeSet_Global entries have names");

    // Test 8: BaseValue stays untouched to prevent Nightmare GE double-multiplication
    alignas(16) char nmBuf[0x300];
    InitDefaults(nmBuf);
    SetAttr(nmBuf, 0x0b8, 1.0f, 1.0f);  // PrimeMaxCountModifier
    TrackedSet nmTracked;
    nmTracked.Snapshot(nmBuf);
    Settings nmS;
    nmS.zombieOverride = false;
    nmS.primeMaxCount = 8.0f;
    nmTracked.ApplyAll(nmBuf, nmS);
    Expect(Near(GetBase(nmBuf, 0x0b8), 1.0f), "ApplyAll leaves PrimeMaxCount BaseValue at vanilla 1.0");
    Expect(Near(GetCur(nmBuf, 0x0b8), 8.0f), "ApplyAll scales PrimeMaxCount CurrentValue to 8.0");
    const float afterNightmare = nmTracked.Intercept(0x0b8, 1.5f, false, nmS);
    Expect(Near(afterNightmare, 12.0f), "Nightmare GE (1.0 * 1.5) -> Intercept yields 12.0 without double-multiply");

    // INI config parse + format round-trip
    Settings iniSrc;
    iniSrc.lootOverride = false;
    iniSrc.ammoSpawn = 2.5f;
    iniSrc.zombieSpawnRate = 8.0f;
    iniSrc.zombieSpeed = 1.5f;
    iniSrc.maxThreatBonus = 3.25f;
    iniSrc.logReport = true;
    const std::string iniText = FormatConfigIni(iniSrc);
    Settings iniDst;
    const int parsedCount = ParseConfigIni(iniText, iniDst);
    Expect(parsedCount >= 20, "FormatConfigIni -> ParseConfigIni reads all settings");
    Expect(!iniDst.lootOverride && Near(iniDst.ammoSpawn, 2.5f) && Near(iniDst.zombieSpawnRate, 8.0f) &&
               Near(iniDst.zombieSpeed, 1.5f) && Near(iniDst.maxThreatBonus, 3.25f) && iniDst.logReport,
           "INI round-trip preserves values");

    Settings iniEdge;
    ParseConfigIni(
        "\xEF\xBB\xBF; comment\n[Settings]\nZombieSpawnRate = 999 ; clamp\nAmmoSpawn = -5 # clamp\n"
        "LootOverride = off ; inline comment\nWeaponSpawn = 2.5abc\nFirearmMinAmmo = 1.75\nAmmoBoxAmmo = 2.25\n",
        iniEdge);
    Expect(Near(iniEdge.zombieSpawnRate, 16.0f), "INI clamps ZombieSpawnRate to 16 (with inline comment)");
    Expect(Near(iniEdge.ammoSpawn, 0.0f), "INI clamps AmmoSpawn to 0 (with inline comment)");
    Expect(!iniEdge.lootOverride, "INI parses 'off' with inline comment as false");
    Expect(Near(iniEdge.weaponSpawn, 1.0f), "INI rejects float with trailing garbage (2.5abc)");
    Expect(Near(iniEdge.firearmMinAmmo, 1.75f) && Near(iniEdge.ammoBoxAmmo, 2.25f),
           "INI parses FirearmMinAmmo and AmmoBoxAmmo");

    if (g_failures == 0)
        printf("test_custom_difficulty ok\n");
    else
        printf("test_custom_difficulty failed: %d\n", g_failures);
    return g_failures ? 1 : 0;
}
