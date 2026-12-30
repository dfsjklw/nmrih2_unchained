#include "../engine/console/draw.h"
#include <map>
#include <cstdio>
using namespace con;
static int g_fail;

static void Check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_fail += !ok;
}

int wmain(int, wchar_t** argv) {
    {
        const auto a = Split(L"bind n \"noclip; god\"; echo hi // rest");
        Check(a.size() == 2 && a[0].size() == 3 && a[0][2] == L"noclip; god" && a[1].size() == 2,
              "quotes, semicolons and comments");
    }
    {
        const auto a = Split(L"exec http://x");
        Check(a.size() == 1 && a[0].size() == 2 && a[0][1] == L"http://x", "// inside a word is no comment");
    }
    Check(Split(L" ;; \n // x").empty(), "nothing is no command");
    {
        const auto a = Split(L"bind n \"\"");
        Check(a[0].size() == 3 && a[0][2].empty(), "empty quotes count");
    }
    {
        const auto a = Split(L"noclip; LUA  print(\"a;  b\") // 2; x()\r\necho hi");
        Check(a.size() == 3 && a[1].size() == 2 && a[1][1] == L"print(\"a;  b\") // 2; x()" && a[2].size() == 2,
              "lua gets the rest of its line untouched");
        Check(Split(L"lua ")[0].size() == 1 && Split(L"echo lua x;y").size() == 2, "and only lua does");
    }
    Console c;
    int clips = 0, saves = 0;
    std::vector<Str> lines;
    c.printed = [&](const Str& l) { lines.push_back(l); };
    auto last = [&](const wchar_t* t) { return !lines.empty() && lines.back().find(t) != Str::npos; };
    c.commands[L"noclip"] = {L"fly", [&](const Args&) { ++clips; }};
    c.commands[L"god"] = {L"", [](const Args&) {}};
    c.vars[L"showfps"] = {0, 0, L""};
    c.changed = [&] { ++saves; };
    double air = 10;
    c.getOther = [&](const Str& n) { return n == L"sv_airaccelerate" ? std::optional(air) : std::nullopt; };
    c.other = [&](const Args& a) {
        if (a[0] != L"sv_airaccelerate") return false;
        if (a.size() > 1) air = *ToNum(a[1]);
        return true;
    };
    c.Execute(L"bind n noclip");
    Check(c.binds['N'] == L"noclip" && saves == 1, "bind n noclip");
    c.Execute(c.binds['N']);
    Check(clips == 1, "and the key runs it");
    c.Execute(L"BIND N sv_airaccelerate 100");
    Check(c.binds['N'] == L"sv_airaccelerate 100", "commands with values need no quotes");
    c.Execute(c.binds['N']);
    Check(air == 100, "variables of other mods can be set");
    c.Execute(L"toggle sv_airaccelerate 10 100");
    Check(air == 10, "toggle between values");
    c.Execute(L"toggle sv_airaccelerate 10 100");
    Check(air == 100, "and back");
    ++clips;
    c.Execute(L"showfps 1; showfps");
    Check(last(L"showfps = 1") && c.Get(L"SHOWFPS") == 1, "variables");
    c.Execute(L"alias two \"noclip; noclip\"; two");
    Check(clips == 4, "alias");
    c.Execute(L"alias a b; alias b a; a");
    Check(last(L"circle"), "a circle of aliases ends");
    c.Execute(L"alias d \"d;d;d\"; d");
    c.Execute(L"noclip");
    Check(clips == 5, "and the console still works");
    c.Execute(L"alias noclip god");
    Check(!c.aliases.count(L"noclip"), "aliases cannot replace commands");
    c.readFile = [](const Str& f) {
        return f == L"test.cfg" ? std::optional<Str>(L"noclip\r\n// no\r\nbind f \"echo hi\"\r\n") : std::nullopt;
    };
    c.Execute(L"exec test");
    Check(clips == 6 && c.binds['F'] == L"echo hi", "exec runs a file");
    c.Execute(L"exec ..\\test");
    Check(last(L"Only files"), "but only from its folder");
    c.Execute(L"unbind a; bind [ \"noclip; god\"; bind semicolon noclip; cl_x 1");
    Console d;
    d.commands[L"noclip"] = c.commands[L"noclip"];
    d.Execute(c.Save());
    Check(d.binds == c.binds && d.aliases == c.aliases, "saving and loading keeps binds and aliases");
    c.Execute(L"unbindall");
    Check(c.binds.empty(), "unbindall");
    bool names = true;
    for (auto& [n, k] : Keys()) names &= KeyCode(n) == k && KeyCode(KeyName(k)) == k;
    Check(names, "every key name works both ways");
    c.Execute(L"nonsense");
    Check(last(L"Unknown command \"nonsense\""), "unknown commands say so");
    lines.clear();
    c.Print(L"a\r\nb");
    Check(lines.size() == 2 && lines[1] == L"b", "lines");
    (void)argv;
    printf("console: %d failures\n", g_fail);
    return g_fail != 0;
}
