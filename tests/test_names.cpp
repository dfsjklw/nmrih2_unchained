// Core, engine and launcher must know no mod by ID or name. test_names <repository>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <vector>
namespace fs = std::filesystem;
static int g_fail;

static void Check(bool ok, const std::string& what) {
    if (!ok) ++g_fail;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

static std::string Read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

// Prints the line and name of every find. An ordinary word (cheats, backpack) is also a word of the game's, so it
// counts only as a separate word in a string. Anything with - _ or a space, or a digit, counts wherever it is.
static std::vector<std::string> Find(const std::string& text, const std::vector<std::string>& names) {
    std::vector<std::string> r;
    auto lower = [](std::string s) {
        for (char& c : s) c = char(tolower(uint8_t(c)));
        return s;
    };
    const std::string small = lower(text);
    for (auto& n : names) {
        const bool word = n.find_first_of("-_ 0123456789") == n.npos;
        const std::string &in = word ? text : small, want = word ? n : lower(n);
        for (size_t at = 0; (at = in.find(want, at)) != in.npos; at += want.size()) {
            const size_t end = at + want.size();
            if ((at && isalnum(uint8_t(in[at - 1]))) || (end < in.size() && isalnum(uint8_t(in[end])))) continue;
            const size_t start = in.rfind('\n', at) + 1;
            bool quoted = false;
            for (size_t i = start; i < at; ++i)
                if (in[i] == '\\')
                    ++i;
                else if (in[i] == '"')
                    quoted = !quoted;
            if (word && !quoted) continue;
            r.push_back(std::to_string(1 + std::count(in.begin(), in.begin() + ptrdiff_t(at), '\n')) + ": " + n);
        }
    }
    return r;
}

int main(int argc, char** argv) {
    const fs::path root = argc > 1 ? argv[1] : ".";
    std::vector<std::string> names;
    for (auto* d : {"mods", "plugins"})
        if (fs::exists(root / d))
            for (auto& m : fs::directory_iterator(root / d)) {
                if (!m.is_directory()) continue;
                names.push_back(m.path().filename().string());
                std::smatch n;
                const std::string ini = Read(m.path() / "mod.ini");
                if (std::regex_search(ini, n, std::regex("(?:^|\n)Name=([^\r\n]+)")))
                    if (const std::string s = n[1]; s.find(' ') != s.npos) names.push_back(s);
            }
    Check(names.size() >= 8, "the mods are found");
    Check(Find("a\nif (m.id == L\"cheats\")", {"cheats"}) == std::vector<std::string>{"2: cheats"} &&
              Find("// for some-mod", {"some-mod"}).size() == 1 && Find("L\"kz.hud\"", {"kz"}).size() == 1 &&
              Find("Cheats(); // cheats\nL\"resizecheats\"", {"cheats"}).empty(),
          "names are recognised");
    int files = 0;
    for (auto* d : {"core", "engine", "launcher"})
        for (fs::recursive_directory_iterator i(root / d), end; i != end; ++i) {
            const std::string n = i->path().filename().string();
            if (i->is_directory()) {
                if (n == "bin" || n == "obj") i.disable_recursion_pending();
                continue;
            }
            std::string t = Read(i->path());
            ++files;
            if (n == "install.h") {  // the bundled mods, the one place that names them
                const size_t a = t.find("static bool BuiltIn("), b = t.find("}", a);
                Check(a != t.npos && b != t.npos, "the list of bundled mods is where it was");
                if (b != t.npos)
                    for (size_t k = a; k < b; ++k)
                        if (t[k] != '\n') t[k] = ' ';
            }
            for (auto& hit : Find(t, names)) Check(false, fs::relative(i->path(), root).generic_string() + ":" + hit);
        }
    Check(files > 30, "the code is found");
    printf("names: %d failures\n", g_fail);
    return g_fail != 0;
}
