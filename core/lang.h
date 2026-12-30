// menu text in other languages: lang\<code>.ini, utf-8. whatever it leaves out stays english.
// not Ini(): that goes through the pc's old encoding, and a chinese windows chews up utf-8
#pragma once
#include <windows.h>
#include <shlwapi.h>
#include <fstream>
#include <map>
#include <string>

static std::wstring Wide(const std::string& s);

namespace lang {
using Table = std::map<std::wstring, std::wstring>;  // by "section.key", lowercase
static std::wstring g_code;
static Table g_text;

static std::wstring Lower(std::wstring s) {
    CharLowerW(s.data());
    return s;
}

static std::wstring Trim(const std::wstring& s) {
    const size_t a = s.find_first_not_of(L" \t\r\xFEFF");
    return a == s.npos ? L"" : s.substr(a, s.find_last_not_of(L" \t\r") + 1 - a);
}

static Table Read(const std::wstring& folder) {
    Table t;
    if (g_code.empty()) return t;
    std::ifstream f(folder + L"\\lang\\" + g_code + L".ini");
    std::wstring section;
    for (std::string raw; std::getline(f, raw);) {
        const std::wstring line = Trim(Wide(raw));
        const size_t eq = line.find(L'=');
        if (line.starts_with(L'[') && line.ends_with(L']'))
            section = Lower(line.substr(1, line.size() - 2)) + L".";
        else if (!line.starts_with(L';') && eq != line.npos) {
            std::wstring v = Trim(line.substr(eq + 1));
            for (size_t at; (at = v.find(L"\\n")) != v.npos;) v.replace(at, 2, L"\n");
            t[section + Lower(Trim(line.substr(0, eq)))] = v;
        }
    }
    return t;
}

static void Load(const std::wstring& root, const std::wstring& code) {
    g_code = code;
    g_text = Read(root);
}

static const std::wstring& Find(const Table& t, const std::wstring& key, const std::wstring& english) {
    const auto it = t.find(Lower(key));
    return it == t.end() ? english : it->second;
}

static const wchar_t* T(const wchar_t* key, const wchar_t* english) {
    const auto it = g_text.find(key);
    return it == g_text.end() ? english : it->second.c_str();
}

// errors are kept in english for the log, so the english text is the key. a * in it stands for a name
static std::wstring Error(const std::wstring& english) {
    const std::wstring low = L"error." + Lower(english);
    for (auto& [key, text] : g_text) {
        if (!PathMatchSpecW(low.c_str(), key.c_str())) continue;
        std::wstring r = text;
        size_t at = 0, from = 0;
        for (size_t star; (star = key.find(L'*', from)) != key.npos; from = star + 1) {
            at += star - from;
            const std::wstring next = key.substr(star + 1, key.find(L'*', star + 1) - star - 1);
            const size_t end = next.empty() ? low.size() : low.find(next, at);
            if (const size_t put = r.find(L'*'); put != r.npos) r.replace(put, 1, english.substr(at - 6, end - at));
            at = end;
        }
        return r;
    }
    return english;
}
}  // namespace lang
