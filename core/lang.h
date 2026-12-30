// UTF-8 INI localization for Unchained UI and built-in/third-party mod metadata.
// Uses a simple line parser (no Windows GetPrivateProfileStringW length or ACP limits).
// Falls back to the original English text whenever a key or language file is missing.
#pragma once
#include <windows.h>
#include <fstream>
#include <map>
#include <string>

namespace lang {
inline std::wstring g_code = L"en";
inline std::map<std::string, std::wstring> g_text;

inline std::wstring Utf16(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

inline std::string Lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

inline bool SafeCode(const std::wstring& code) {
    if (code.empty() || code.size() > 32) return false;
    for (wchar_t c : code)
        if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' ||
              c == L'_'))
            return false;
    return true;
}

inline std::wstring DetectLocale() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) <= 0) return L"en";
    const std::wstring loc(name);
    if (loc.starts_with(L"zh-Hans") || loc.starts_with(L"zh-CN") || loc.starts_with(L"zh-SG")) return L"zh-CN";
    if (loc.starts_with(L"zh-Hant") || loc.starts_with(L"zh-TW") || loc.starts_with(L"zh-HK") ||
        loc.starts_with(L"zh-MO"))
        return L"zh-TW";
    if (loc.starts_with(L"zh-")) return L"zh-CN";
    return L"en";
}

inline std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    const size_t at = s.find_first_not_of(" \t");
    return at == std::string::npos ? std::string{} : s.substr(at);
}

inline std::wstring Unescape(std::wstring w) {
    for (size_t at = 0; (at = w.find(L"\\n", at)) != std::wstring::npos; ++at) w.replace(at, 2, L"\n");
    return w;
}

inline bool LoadFile(const std::wstring& path, std::map<std::string, std::wstring>& out, bool perMod = false) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string line, section;
    bool first = true;
    while (std::getline(f, line)) {
        if (first && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        first = false;
        line = Trim(std::move(line));
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = Lower(Trim(line.substr(1, line.size() - 2)));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = Lower(Trim(line.substr(0, eq)));
        std::string val = Trim(line.substr(eq + 1));
        if (perMod) {
            if (!section.empty() && section != "mod") key = section + "." + key;
        } else {
            if (section == "diff")
                key = "diff." + key;
            else if (section.starts_with("mod."))
                key = "mod." + section.substr(4) + "." + key;
        }
        out[key] = Unescape(Utf16(val));
    }
    return true;
}

inline void Load(const std::wstring& root, const std::wstring& configured = L"") {
    g_text.clear();
    const bool custom = !configured.empty() && configured != L"auto";
    g_code = custom ? (SafeCode(configured) ? configured : L"en") : DetectLocale();
    if (g_code == L"en") return;
    if (!LoadFile(root + L"\\lang\\" + g_code + L".ini", g_text) && g_code == L"zh-TW") {
        if (LoadFile(root + L"\\lang\\zh-CN.ini", g_text)) g_code = L"zh-CN";
    }
}

inline const std::wstring& T(const char* key, const wchar_t* fallback) {
    const std::string k = Lower(key);
    if (const auto it = g_text.find(k); it != g_text.end()) return it->second;
    static std::map<std::string, std::wstring> cache;
    const auto [it, _] = cache.try_emplace(k, fallback);
    return it->second;
}

inline std::wstring ModText(const std::string& modId, const std::string& field, const std::wstring& fallback,
                            const std::map<std::string, std::wstring>* perMod = nullptr) {
    const std::string f = Lower(field);
    if (perMod) {
        if (const auto it = perMod->find(f); it != perMod->end()) return it->second;
    }
    const std::string key = Lower("mod." + modId + "." + f);
    if (const auto it = g_text.find(key); it != g_text.end()) return it->second;
    return fallback;
}

inline void LoadModFile(const std::wstring& modDir, std::map<std::string, std::wstring>& out) {
    out.clear();
    if (g_code == L"en") return;
    if (!LoadFile(modDir + L"\\lang\\" + g_code + L".ini", out, true) && g_code == L"zh-TW")
        LoadFile(modDir + L"\\lang\\zh-CN.ini", out, true);
}

inline const std::wstring& Difficulty(int i) {
    static const char* const keys[] = {"diff.0", "diff.1", "diff.2", "diff.3", "diff.4"};
    static const wchar_t* const defs[] = {L"BEGINNER", L"NORMAL", L"HARD", L"NIGHTMARE", L"HELL"};
    if (i < 0 || i > 4) i = 1;
    return T(keys[i], defs[i]);
}
}
