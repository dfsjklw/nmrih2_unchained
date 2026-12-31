#include <algorithm>
#include <cstdio>
#include <filesystem>
#include "../core/lang.h"
namespace fs = std::filesystem;
static int g_fail;

static std::wstring Wide(const std::string& s) {
    std::wstring w(s.size(), 0);
    w.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()))));
    return w;
}

static void Check(bool ok, const char* what) {
    if (!ok) ++g_fail;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

int main() {
    auto t = [](const wchar_t* key) { return std::wstring(lang::T(key, L"english")); };
    lang::Load(L"core", L"en");
    Check(lang::g_text.empty() && t(L"tab.mods") == L"english", "english unless a language is set");
    lang::Load(L"core", L"zh-Hans");
    Check(t(L"tab.mods") == L"模组" && t(L"diff.4") == L"地狱", "the chinese file is read");
    Check(lang::Error(L"Broken pak") != L"Broken pak" && lang::Error(L"Odd") == L"Odd", "errors go by their text");
    const auto p = lang::Read(L"mods\\progression");
    Check(lang::Find(p, L"mod.name", L"") == L"成长系统" && lang::Find(p, L"setting.XP.label", L"") == L"经验倍率",
          "a mod brings its own");

    lang::g_code = L"es";
    const lang::Table core = lang::Read(L"core");
    for (const wchar_t* code : {L"de", L"fr", L"it", L"pt-BR", L"ru", L"zh-Hans"}) {
        lang::g_code = code;
        const lang::Table there = lang::Read(L"core"), mod = lang::Read(L"mods\\progression");
        bool same = there.size() == core.size() && mod.size() == p.size();
        for (auto& [key, text] : there)
            same &= core.contains(key) && !text.empty() &&
                    std::ranges::count(key, L'*') == std::ranges::count(text, L'*');
        Check(same, ("no line is missing: " + fs::path(code).string()).c_str());
    }

    const fs::path tmp = L"build\\langtest";
    fs::create_directories(tmp / L"lang");
    std::ofstream(tmp / L"lang\\xx.ini", std::ios::binary)
        << "\xEF\xBB\xBF[A]\r\n; k=no\r\n  Some Key =  a = 1\\nb  \r\nnonsense\r\n"
           "[B]\r\nSome Key=2\r\n[Error]\r\nNeeds *=* needed\r\n* eats *=* < *";
    lang::Load(tmp, L"xx");
    Check(t(L"a.some key") == L"a = 1\nb" && t(L"b.some key") == L"2" && lang::g_text.size() == 4,
          "bom, comments, spaces and line breaks");
    Check(lang::Error(L"Needs Big Mod 1.2") == L"Big Mod 1.2 needed" && lang::Error(L"Cat eats Dog") == L"Cat < Dog",
          "names in errors");
    lang::Load(tmp, L"yy");
    Check(t(L"a.some key") == L"english", "a language without a file stays english");
    printf("lang: %d failures\n", g_fail);
    return g_fail != 0;
}
