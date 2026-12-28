// docs\scripting.html has every function there is for scripts, and no other.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>

static std::string Read(const std::string& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

int main(int argc, char** argv) {
    const std::string root = argc > 1 ? argv[1] : ".";
    std::string page = Read(root + "/docs/scripting.html");
    const size_t from = page.find("id=\"api\">"), to = page.find("</script>", from);
    if (from == page.npos || to == page.npos) return puts("FAIL no page"), 1;
    page = page.substr(from, to - from);

    std::set<std::string> told, there;
    const std::regex entry(R"((?:^|\n)((?:\w+:)?\w+)\()");
    for (std::sregex_iterator i(page.begin(), page.end(), entry), end; i != end; ++i) told.insert((*i)[1]);

    auto add = [&](const std::string& s, const char* what, const char* before = "") {
        const std::regex r(what);
        for (std::sregex_iterator i(s.begin(), s.end(), r), end; i != end; ++i) there.insert(before + (*i)[1].str());
    };
    for (auto* f : {"prelude", "library", "more"}) {
        const std::string s = Read(root + "/engine/scripting/" + f + ".inl");
        add(s, R"(\nfunction ((?:[A-Z]\w*:)?[A-Za-z]\w*)\()");
        add(s, R"(\n    function ((?:[A-Z]\w*:)?[A-Z]\w*)\()");
        add(s, R"(\nfunction V\.([A-Z]\w*)\()", "Vector:");
        add(s, R"(\nfunction Zone\.__index:(\w+)\()", "Zone:");
        add(s, R"(\nfunction Everyone_:(\w+)\()", "Everyone:");
        add(s, R"(\n        (\w+) = \{ \w+, (?:hud|once) \})", "Player:");
    }
    const std::string host = Read(root + "/engine/scripting/script.h");
    add(host, R"re(\{"([A-Z]\w+)", F\w+\})re");

    int bad = 0;
    for (auto& n : there)
        if (!told.count(n) && n.find("Everyone_") == n.npos) printf("FAIL not in the docs: %s\n", n.c_str()), ++bad;
    for (auto& n : told)
        if (!there.count(n)) printf("FAIL only in the docs: %s\n", n.c_str()), ++bad;
    printf("docs: %zu functions, %d failures\n", told.size(), bad);
    return bad != 0;
}
