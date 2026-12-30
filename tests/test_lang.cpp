#include "../core/lang.h"
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

static int g_failed = 0;

static void Check(bool ok, const char* what, int line) {
    if (ok) return;
    fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++g_failed;
}

#define CHECK(x) Check((x), #x, __LINE__)

static void WriteUtf8(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f.write(content.data(), std::streamsize(content.size()));
}

int main() {
    // 1. SafeCode validation
    CHECK(lang::SafeCode(L"en"));
    CHECK(lang::SafeCode(L"zh-CN"));
    CHECK(lang::SafeCode(L"pt_BR"));
    CHECK(!lang::SafeCode(L""));
    CHECK(!lang::SafeCode(L"../secret"));
    CHECK(!lang::SafeCode(L"a/b"));
    CHECK(!lang::SafeCode(L"a\\b"));
    CHECK(!lang::SafeCode(L"zh CN"));

    // 2. Real core/lang/zh-CN.ini
    lang::Load(L"core", L"zh-CN");
    CHECK(lang::g_code == L"zh-CN");
    CHECK(lang::T("tab.servers", L"Servers") == L"服务器");
    CHECK(lang::T("TAB.MODS", L"Mods") == L"模组");
    CHECK(lang::Difficulty(0) == L"新手");
    CHECK(lang::Difficulty(4) == L"地狱");
    CHECK(lang::Difficulty(99) == L"普通");
    CHECK(lang::T("missing.key", L"Fallback") == L"Fallback");
    CHECK(lang::ModText("progression", "name", L"Progression") == L"成长系统");
    CHECK(lang::ModText("progression", "setting.XP.label", L"XP") == L"经验倍率");

    // 3. Synthetic INI edge cases: BOM, comments, spaces around '=', \n unescape, zh-TW -> zh-CN fallback, per-mod overrides
    const fs::path tmp = fs::temp_directory_path() / L"unchained_test_lang";
    std::error_code ec;
    fs::remove_all(tmp, ec);

    WriteUtf8(tmp / L"lang" / L"zh-CN.ini",
              "\xEF\xBB\xBF; comment\r\n"
              "# another comment\r\n"
              "[UI]\r\n"
              "  spaced.key =   你好世界  \r\n"
              "multi.line=第一行\\n第二行\r\n"
              "[Mod.demo]\r\n"
              "Name = 全局名称\r\n"
              "Description = 全局简介\r\n"
              "Setting.Speed.Label = 全局速度\r\n");

    WriteUtf8(tmp / L"mods" / L"demo" / L"lang" / L"zh-CN.ini",
              "[Mod]\r\n"
              "Name = 模组自带名称\r\n"
              "[Setting.Speed]\r\n"
              "Label = 模组自带速度\r\n"
              "Help = 第一行\\n第二行\r\n");

    // zh-TW falls back to zh-CN when zh-TW.ini does not exist
    lang::Load(tmp.wstring(), L"zh-TW");
    CHECK(lang::g_code == L"zh-CN");
    CHECK(lang::T("spaced.key", L"fallback") == L"你好世界");
    CHECK(lang::T("multi.line", L"fallback") == L"第一行\n第二行");

    // Per-mod overrides global, and missing per-mod fields fall back to global, then default
    std::map<std::string, std::wstring> perMod;
    lang::LoadModFile((tmp / L"mods" / L"demo").wstring(), perMod);
    CHECK(lang::ModText("demo", "name", L"Default", &perMod) == L"模组自带名称");
    CHECK(lang::ModText("demo", "description", L"Default", &perMod) == L"全局简介");
    CHECK(lang::ModText("demo", "setting.Speed.label", L"Speed", &perMod) == L"模组自带速度");
    CHECK(lang::ModText("demo", "setting.Speed.help", L"Help", &perMod) == L"第一行\n第二行");
    CHECK(lang::ModText("demo", "setting.Other.label", L"Other", &perMod) == L"Other");

    // Invalid configured language falls back to English
    lang::Load(tmp.wstring(), L"../zh-CN");
    CHECK(lang::g_code == L"en");
    CHECK(lang::T("spaced.key", L"English") == L"English");

    fs::remove_all(tmp, ec);
    if (!g_failed) printf("test_lang ok\n");
    return g_failed ? 1 : 0;
}
