// What mods need and which mods exclude each other: Requires, Conflicts and Unchained in mod.ini. Game thread only.
#pragma once

namespace needs {
static constexpr const wchar_t* kUnchained = L"1.3.1";  // of this program. Mods ask for it with "Unchained=1.0"

static bool GoodId(const std::wstring& id) { return std::regex_match(id, std::wregex(L"[a-z0-9][a-z0-9_-]{0,40}")); }

static bool GoodVersion(const std::wstring& v) {
    return std::regex_match(v, std::wregex(L"[0-9]{1,6}(\\.[0-9]{1,6}){0,3}"));
}

static int Compare(const std::wstring& a, const std::wstring& b) {  // 1.10 is newer than 1.9, and 1.0 is 1
    const wchar_t *x = a.c_str(), *y = b.c_str();
    for (int i = 0; i < 4; ++i) {
        wchar_t *p, *q;
        const unsigned long m = wcstoul(x, &p, 10), n = wcstoul(y, &q, 10);
        if (m != n) return m < n ? -1 : 1;
        x = *p == L'.' ? p + 1 : L"";
        y = *q == L'.' ? q + 1 : L"";
    }
    return 0;
}

// "some-library >= 1.2, other-mod". False when the syntax is wrong.
static bool Read(const std::wstring& text, std::vector<Need>& to, bool versions) {
    static const std::wregex one(L"\\s*([a-z0-9][a-z0-9_-]{0,40})\\s*(?:>=\\s*([0-9.]+)\\s*)?");
    if (text.find_first_not_of(L" \t") == text.npos) return true;
    for (size_t at = 0; at <= text.size();) {
        const size_t e = std::min(text.find(L',', at), text.size());
        const std::wstring part = text.substr(at, e - at);
        at = e + 1;
        std::wsmatch m;
        if (!std::regex_match(part, m, one) || (m[2].matched && (!versions || !GoodVersion(m[2].str()))) ||
            to.size() >= 50)
            return false;
        to.push_back({m[1].str(), m[2].str()});
    }
    return true;
}

static Mod* Find(const std::wstring& id) {
    for (auto& m : g_mods)
        if (m.id == id) return &m;
    return nullptr;
}

static bool Clash(const Mod& a, const Mod& b) {
    auto says = [](const Mod& x, const Mod& y) {
        return std::any_of(x.conflicts.begin(), x.conflicts.end(), [&](auto& n) { return n.id == y.id; });
    };
    return &a != &b && (says(a, b) || says(b, a));
}

static bool Has(const std::vector<Mod*>& v, const Mod& m) { return std::find(v.begin(), v.end(), &m) != v.end(); }

static bool Fits(const Need& n, const Mod* m) {
    return m && m->error.empty() && !m->removed && (n.least.empty() || Compare(m->version, n.least) >= 0);
}

// The mod after everything it needs. Gives the reason when something is missing.
static bool Gather(Mod& m, std::vector<Mod*>& all, std::vector<Mod*>& seen, std::wstring& why) {
    if (Has(seen, m)) return true;
    seen.push_back(&m);
    for (auto& n : m.needs) {
        Mod* x = Find(n.id);
        if (!Fits(n, x)) {
            why = L"Needs " + (x ? x->name : n.id) + (n.least.empty() ? L"" : L" " + n.least);
            return false;
        }
        if (!Gather(*x, all, seen, why)) return false;
    }
    all.push_back(&m);
    return true;
}

static bool With(Mod& m, std::vector<Mod*>& all, std::wstring& why) {
    std::vector<Mod*> seen;
    if (!Gather(m, all, seen, why)) return false;
    for (auto* a : all)
        for (auto* b : all)
            if (Clash(*a, *b)) {
                why = a->name + L" conflicts with " + b->name;
                return false;
            }
    return true;
}

static std::wstring Lacks(Mod& m) {
    std::vector<Mod*> all;
    std::wstring why;
    if (m.error.empty() && !m.needs.empty()) With(m, all, why);
    return why;
}

// Everything in loading order: that of the list, with each mod after the ones it needs.
static std::vector<Mod*> Ordered() {
    std::vector<Mod*> all, seen;
    const std::function<void(Mod&)> add = [&](Mod& m) {
        if (Has(seen, m)) return;
        seen.push_back(&m);
        for (auto& n : m.needs)
            if (Mod* x = Find(n.id)) add(*x);
        all.push_back(&m);
    };
    for (auto& m : g_mods) add(m);
    return all;
}

// The mods that would stop working without these.
static std::vector<Mod*> Leaning(const std::vector<Mod*>& on) {
    std::vector<Mod*> r;
    for (auto* m : Ordered())
        if (!Has(on, *m) && std::any_of(m->needs.begin(), m->needs.end(), [&](auto& n) {
                return std::any_of(on.begin(), on.end(), [&](auto* x) { return x->id == n.id; }) ||
                       std::any_of(r.begin(), r.end(), [&](auto* x) { return x->id == n.id; });
            }))
            r.push_back(m);
    return r;
}
}  // namespace needs
