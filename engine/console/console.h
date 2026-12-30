// no game in here, mod.cpp does that part
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "../../sdk/menu.h"

namespace con {
using Str = std::wstring;
using Args = std::vector<Str>;

inline Str Num(double v) {
    wchar_t b[40];
    swprintf(b, 40, L"%.6g", v);
    return b;
}

inline std::optional<double> ToNum(const Str& s) {
    wchar_t* e;
    const double v = wcstod(s.c_str(), &e);
    if (e == s.c_str() || *e || !std::isfinite(v)) return {};
    return v;
}

struct Command {
    Str help;
    std::function<void(const Args&)> run;
};

struct Var {
    double value = 0, def = 0;
    Str help;
};

inline const std::vector<std::pair<Str, int>>& Keys() {
    static const std::vector<std::pair<Str, int>> k = [] {
        std::vector<std::pair<Str, int>> v{
            {L"space", 0x20},       {L"enter", 0x0d},      {L"tab", 9},         {L"backspace", 8},
            {L"escape", 0x1b},      {L"shift", 0x10},      {L"ctrl", 0x11},     {L"alt", 0x12},
            {L"capslock", 0x14},    {L"pause", 0x13},      {L"uparrow", 0x26},  {L"downarrow", 0x28},
            {L"leftarrow", 0x25},   {L"rightarrow", 0x27}, {L"ins", 0x2d},      {L"del", 0x2e},
            {L"home", 0x24},        {L"end", 0x23},        {L"pgup", 0x21},     {L"pgdn", 0x22},
            {L"kp_multiply", 0x6a}, {L"kp_plus", 0x6b},    {L"kp_minus", 0x6d}, {L"kp_del", 0x6e},
            {L"kp_slash", 0x6f},    {L"semicolon", 0xba}};
        for (int i = 0; i < 26; ++i) v.push_back({Str(1, wchar_t(L'a' + i)), 'A' + i});
        for (int i = 0; i < 10; ++i)
            v.push_back({Str(1, wchar_t(L'0' + i)), '0' + i}), v.push_back({L"kp_" + std::to_wstring(i), 0x60 + i});
        for (int i = 1; i <= 12; ++i) v.push_back({L"f" + std::to_wstring(i), 0x6f + i});
        for (auto [c, vk] : {std::pair{L'=', 0xbb},
                             {L',', 0xbc},
                             {L'-', 0xbd},
                             {L'.', 0xbe},
                             {L'/', 0xbf},
                             {L'[', 0xdb},
                             {L'\\', 0xdc},
                             {L']', 0xdd},
                             {L'\'', 0xde}})
            v.push_back({Str(1, c), vk});
        return v;
    }();
    return k;
}

inline int KeyCode(const Str& name) {
    const Str n = menu::Lower(name);
    for (auto& [s, k] : Keys())
        if (s == n) return k;
    return 0;
}

inline Str KeyName(int vk) {
    for (auto& [s, k] : Keys())
        if (k == vk) return s;
    return L"?";
}

// "a b; c" is two commands. quotes keep spaces and semicolons together, // starts a comment.
// lua gets its line untouched
inline std::vector<Args> Split(const Str& line) {
    std::vector<Args> out(1);
    Str cur;
    bool quote = false, any = false;
    auto word = [&] {
        if (any) out.back().push_back(cur);
        cur.clear();
        any = false;
    };
    for (size_t i = 0; i < line.size(); ++i) {
        const wchar_t c = line[i];
        if (c == L'"') {
            if (!quote) word();
            quote = !quote;
            any = true;
            if (!quote) word();
        } else if (quote)
            cur += c;
        else if (c == L'\n' || c == L'\r' || c == L';') {
            word();
            if (!out.back().empty()) out.emplace_back();
        } else if (c == L'/' && i + 1 < line.size() && line[i + 1] == L'/' && !any) {
            while (i + 1 < line.size() && line[i + 1] != L'\n') ++i;
        } else if (c == L' ' || c == L'\t') {
            word();
            if (out.back().size() == 1 && menu::Lower(out.back()[0]) == L"lua") {
                const size_t end = std::min(line.find_first_of(L"\r\n", i), line.size());
                cur = menu::Trim(line.substr(i, end - i));
                any = !cur.empty();
                i = end - 1;
            }
        } else {
            cur += c;
            any = true;
        }
    }
    word();
    if (out.back().empty()) out.pop_back();
    return out;
}

inline Str Join(const Args& a, size_t from) {
    Str s;
    for (size_t i = from; i < a.size(); ++i) s += (i > from ? L" " : L"") + a[i];
    return s;
}

class Console {
public:
    std::map<Str, Command> commands;
    std::map<Str, Var> vars;
    std::map<int, Str> binds;
    std::map<Str, Str> aliases;
    std::function<void(const Str&)> printed = [](const Str&) {};
    std::function<std::optional<Str>(const Str&)> readFile = [](const Str&) { return std::optional<Str>{}; };
    std::function<void()> changed = [] {};
    std::function<bool(const Args&)> other = [](const Args&) { return false; };  // anything we don't know
    std::function<bool(int)> reserved = [](int) { return false; };

    Console() {
        auto& c = commands;
        c[L"bind"] = {L"bind <key> <command>", [this](const Args& a) {
                          if (a.size() < 2) {
                              for (auto& [k, v] : binds) Print(L"\"" + KeyName(k) + L"\" = \"" + v + L"\"");
                              Print(L"bind <key> <command>");
                              return;
                          }
                          const int k = KeyCode(a[1]);
                          if (!k) {
                              Print(a[1].size() > 5 && menu::Lower(a[1]).starts_with(L"mouse")
                                        ? L"bind takes keyboard keys only"
                                        : L"\"" + a[1] + L"\" is not a key");
                              return;
                          }
                          if (a.size() == 2) {
                              const auto i = binds.find(k);
                              Print(i == binds.end() ? L"\"" + a[1] + L"\" is not bound"
                                                     : L"\"" + a[1] + L"\" = \"" + i->second + L"\"");
                              return;
                          }
                          if (reserved(k)) {
                              Print(L"\"" + a[1] + L"\" is taken");
                              return;
                          }
                          binds[k] = Join(a, 2);
                          changed();
                      }};
        c[L"unbind"] = {L"unbind <key>", [this](const Args& a) {
                            const int k = a.size() > 1 ? KeyCode(a[1]) : 0;
                            if (!k)
                                Print(L"unbind <key>");
                            else if (binds.erase(k))
                                changed();
                            else
                                Print(L"\"" + a[1] + L"\" is not bound");
                        }};
        c[L"unbindall"] = {L"Remove every bind", [this](const Args&) {
                               binds.clear();
                               changed();
                           }};
        c[L"alias"] = {L"alias <name> <commands>", [this](const Args& a) {
                           if (a.size() < 2) {
                               for (auto& [k, v] : aliases) Print(k + L" : " + v);
                               return;
                           }
                           const Str n = menu::Lower(a[1]);
                           if (commands.count(n) || vars.count(n)) {
                               Print(L"\"" + n + L"\" already exists.");
                               return;
                           }
                           if (a.size() == 2)
                               aliases.erase(n);
                           else
                               aliases[n] = Join(a, 2);
                           changed();
                       }};
        c[L"toggle"] = {L"toggle <variable> [value value ...]", [this](const Args& a) {
                            if (a.size() < 2) {
                                Print(L"toggle <variable>");
                                return;
                            }
                            const auto v = Get(a[1]);
                            if (!v) {
                                Print(L"Unknown variable \"" + a[1] + L"\"");
                                return;
                            }
                            size_t i = 2;
                            for (; i < a.size(); ++i)
                                if (ToNum(a[i]) == v) break;
                            const Str next = a.size() > 2 ? a[i + 1 < a.size() ? i + 1 : 2] : *v != 0 ? L"0" : L"1";
                            Step({a[1], next});
                            if (const auto now = Get(a[1])) Print(a[1] + L" = " + Num(*now));
                        }};
        c[L"exec"] = {L"exec <file>", [this](const Args& a) {
                          if (a.size() < 2) {
                              Print(L"exec <file>");
                              return;
                          }
                          Str f = a[1];
                          if (!menu::Lower(f).ends_with(L".cfg")) f += L".cfg";
                          if (f.find_first_of(L"\\/:*?\"<>|") != Str::npos || f.find(L"..") != Str::npos) {
                              Print(L"Only files in the cfg folder");
                              return;
                          }
                          if (const auto t = readFile(f))
                              Execute(*t);
                          else
                              Print(L"No file " + f);
                      }};
    }

    void Print(const Str& t) {
        for (size_t i = 0; i <= t.size();) {
            size_t e = t.find(L'\n', i);
            if (e == Str::npos) e = t.size();
            Str l = t.substr(i, e - i);
            std::erase(l, L'\r');
            printed(l);
            i = e + 1;
        }
    }

    std::function<std::optional<double>(const Str&)> getOther = [](const Str&) { return std::optional<double>{}; };

    std::optional<double> Get(const Str& name) {
        if (auto i = vars.find(menu::Lower(name)); i != vars.end()) return i->second.value;
        return getOther(name);
    }

    void Execute(const Str& text) {
        if (depth_ == 0) budget_ = 2000;  // an alias that calls itself has to end somewhere
        if (depth_ > 30) {
            if (!stopped_) Print(L"Stopped: commands call each other in a circle.");
            stopped_ = true;
            return;
        }
        ++depth_;
        for (auto& a : Split(text)) {
            if (stopped_) break;
            if (--budget_ < 0) {
                Print(L"Stopped: too many commands at once.");
                stopped_ = true;
                break;
            }
            Step(a);
        }
        if (--depth_ == 0) stopped_ = false;
    }

    void Step(const Args& a) {
        if (a.empty() || a[0].empty()) return;
        const Str n = menu::Lower(a[0]);
        if (auto i = commands.find(n); i != commands.end()) {
            const auto run = i->second.run;
            run(a);
            return;
        }
        if (auto i = vars.find(n); i != vars.end()) {
            if (a.size() < 2) {
                Print(n + L" = " + Num(i->second.value));
                return;
            }
            if (const auto v = ToNum(a[1])) {
                i->second.value = *v;
                changed();
            } else
                Print(L"\"" + a[1] + L"\" is not a number");
            return;
        }
        if (auto i = aliases.find(n); i != aliases.end()) {
            const Str t = i->second;
            Execute(t);
            return;
        }
        if (!other(a)) Print(L"Unknown command \"" + a[0] + L"\"");
    }

    Str Save() const {
        Str s = L"// Written by Unchained. Put your own commands in autoexec.cfg.\r\nunbindall\r\n";
        for (auto& [k, v] : binds) s += L"bind \"" + KeyName(k) + L"\" \"" + v + L"\"\r\n";
        for (auto& [k, v] : aliases) s += L"alias \"" + k + L"\" \"" + v + L"\"\r\n";
        for (auto& [k, v] : vars)
            if (v.value != v.def) s += k + L" " + Num(v.value) + L"\r\n";
        return s;
    }

private:
    int depth_ = 0, budget_ = 0;
    bool stopped_ = false;
};

}
