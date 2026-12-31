#pragma once

static std::wstring ShowAddress(const net::Address& a) {
    return p2p::Id(a.host) ? L"Steam" : Wide(a.host) + (a.port == 7777 ? L"" : L":" + std::to_wstring(a.port));
}

static std::wstring TitleOf(const Known& k) {
    return k.ok ? Wide(k.info.name) : k.name.empty() ? ShowAddress(k.a) : Wide(k.name);
}

static void SaveServers() {
    std::ofstream f(HostFile(L"servers.txt"));
    f << "# Your servers, one address per line\n";
    for (auto& k : g_ui.known) {
        if (!k.saved) continue;
        std::string name = k.ok ? k.info.name : k.name;
        std::replace_if(name.begin(), name.end(), [](unsigned char c) { return c < 32; }, ' ');
        f << k.a.host << ":" << k.a.port << "\t" << name << "\n";
    }
}

static void LoadServers() {
    std::ifstream f(HostFile(L"servers.txt"));
    std::string l;
    while (std::getline(f, l) && g_ui.known.size() < 200) {
        if (l.empty() || l[0] == '#') continue;
        while (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t tab = l.find('\t');
        if (auto a = net::ParseAddress(l.substr(0, tab))) {
            g_ui.known.push_back({*a, true});
            if (tab != l.npos) g_ui.known.back().name = l.substr(tab + 1);
        }
    }
}

static void AskServer(net::Address a) {
    Background([a] {
        net::Client c;
        net::Info i;
        std::string e;
        const bool remote = p2p::Id(a.host) != 0;
        int port;
        const std::string ip = Reach(a, port);
        const ULONGLONG t0 = GetTickCount64();
        const bool ok = !ip.empty() && c.Ask(ip, port, i, e);
        if (remote) i.ping = int(GetTickCount64() - t0);
        if (ip.empty()) e = remote ? "The server does not answer" : "Unknown address";
        OnGameThread([=] {
            for (auto& k : g_ui.known)
                if (k.a.host == a.host && k.a.port == a.port) {
                    k.busy = k.part = false;
                    k.ok = ok;
                    k.info = i;
                    k.error = e;
                }
            g_menuDirty = true;
        });
    });
}

// pinned ones stay and we ask them directly, as they may run unlisted
static void Listed(const std::vector<p2p::Found>& found) {
    auto& s = g_ui.s;
    auto& v = g_ui.known;
    const std::string chosen = s.server >= 0 && s.server < int(v.size())
                                   ? v[size_t(s.server)].a.host + ":" + std::to_string(v[size_t(s.server)].a.port)
                                   : "";
    const bool relayOnly = Ini(MainIni(), L"LocalServer", L"RelayOnly") == L"1";
    for (auto& f : found) {
        const std::string host = p2p::Host(f.id);
        auto k = std::find_if(v.begin(), v.end(), [&](auto& x) { return x.a.host == host; });
        if (k == v.end()) {
            v.push_back({{host}});
            k = v.end() - 1;
        }
        k->busy = false;
        k->ok = true;
        k->part = f.part;
        k->direct = f.direct && !relayOnly;
        k->info = f.info;
        k->error.clear();
    }
    auto here = [&](const auto& k) {
        return !p2p::Id(k.a.host) ||
               std::any_of(found.begin(), found.end(), [&](auto& f) { return p2p::Host(f.id) == k.a.host; });
    };
    std::erase_if(v, [&](auto& k) { return !k.saved && !here(k); });
    for (auto& k : v)
        if (!here(k)) {
            k.busy = true;
            AskServer(k.a);
        }
    s.server = -1;
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i].a.host + ":" + std::to_string(v[i].a.port) == chosen) s.server = int(i);
    g_menuDirty = true;
}

static void RefreshServers() {
    static bool searching, listing;
    g_ui.refreshed = GetTickCount64();
    size_t n = 0;
    for (auto& k : g_ui.known)
        if (!k.busy && !p2p::Id(k.a.host) && ++n <= 40) {
            k.busy = true;
            AskServer(k.a);
        }
    if (!listing && p2p::Lobbies()) {
        listing = true;
        Background([] {
            const auto found = p2p::List();
            OnGameThread([found] {
                listing = false;
                Listed(found);
            });
        });
    }
    if (searching) return;
    searching = true;
    Background([] {
        const auto found = net::Discover(1200);
        OnGameThread([found] {
            searching = false;
            for (auto& a : found)
                if (std::none_of(g_ui.known.begin(), g_ui.known.end(),
                                 [&](auto& k) { return k.a.host == a.host && k.a.port == a.port; })) {
                    g_ui.known.push_back({a});
                    g_ui.known.back().busy = true;
                    AskServer(a);
                }
            g_menuDirty = true;
        });
    });
}

static void LoadUi() {
    LoadServers();
    std::string l;
    std::ifstream m(g_root + L"\\maps.txt");
    while (std::getline(m, l)) {
        const size_t e = l.find('=');
        if (l.empty() || l[0] == '#' || e == std::string::npos) continue;
        auto trim = [](std::string x) {
            x.erase(0, x.find_first_not_of(" \t"));
            while (!x.empty() && isspace(static_cast<unsigned char>(x.back()))) x.pop_back();
            return x;
        };
        const std::string n = trim(l.substr(0, e)), p = trim(l.substr(e + 1));
        if (!n.empty() && p.starts_with("/Game/") && p.find('?') == std::string::npos)
            g_ui.maps.push_back({Wide(n), Wide(p)});
    }
    std::wstring now = Ini(MainIni(), L"LocalServer", L"Map", kDefaultMap);
    if (!now.starts_with(L"/Game/")) now = kDefaultMap;
    auto it = std::find_if(g_ui.maps.begin(), g_ui.maps.end(), [&](auto& x) { return x.second == now; });
    if (it == g_ui.maps.end()) {
        g_ui.maps.insert(g_ui.maps.begin(), {now.substr(now.rfind(L'/') + 1), now});
        it = g_ui.maps.begin();
    }
    auto& s = g_ui.s;
    s.map = int(it - g_ui.maps.begin());
    s.hostName = Ini(MainIni(), L"LocalServer", L"ServerName", L"NMRiH2 server");
    s.difficulty = Difficulty();
    s.minutes = std::max(0, int(TimeLimit()));
    s.open = Ini(MainIni(), L"LocalServer", L"ClientMods", L"0") == L"1";
    s.asList = Ini(MainIni(), L"LocalServer", L"MapList", L"0") == L"1";
    s.viaSteam = Ini(MainIni(), L"LocalServer", L"SteamNetworking", L"1") != L"0";
    s.direct = Ini(MainIni(), L"LocalServer", L"DirectConnections", L"0") == L"1";
    s.maxPlayers = std::clamp(int(Num(Ini(MainIni(), L"LocalServer", L"MaxPlayers"), 8)), 2, 16);
    auto look = [](const wchar_t* k) { return Ini(MainIni(), L"Browser", k); };
    s.sort = std::clamp(int(Num(look(L"Sort"), ui::SortPing - ui::SortName)), 0, 4) + ui::SortName;
    s.down = look(L"Descending") == L"1";
    s.maxPing = std::max(0, int(Num(look(L"MaxPing"), 0)));
    s.notFull = look(L"NotFull") == L"1";
    s.hasPlayers = look(L"HasPlayers") == L"1";
    s.noPassword = look(L"NoPassword") == L"1";
    std::array<float, 4> c{};
    swscanf_s(look(L"Columns").c_str(), L"%f %f %f %f", &c[0], &c[1], &c[2], &c[3]);
    if (*std::min_element(c.begin(), c.end()) >= ui::kNarrow && c[0] + c[1] + c[2] + c[3] <= ui::kAllColumns)
        s.columns = c;
}

static void UpdateState() {
    auto& s = g_ui.s;
    g_menuDirty = false;
    if (s.server >= int(g_ui.known.size())) s.server = int(g_ui.known.size()) - 1;
    s.canJoin = s.needsPassword = false;
    s.serverMods.clear();
    s.inSession = g_session.on;
    s.hosting = g_host.running;
    if (s.server >= 0) {
        auto& k = g_ui.known[size_t(s.server)];
        s.serverTitle = TitleOf(k);
        s.serverAbout = k.ok ? Wide(k.info.about) : k.busy ? L"" : lang::Error(Wide(k.error));
        if (k.ok) {
            s.canJoin = !g_session.on && !k.part;
            s.needsPassword = k.info.password;
            for (auto& m : k.info.mods) s.serverMods.push_back(Wide(m.name) + L" " + Wide(m.version));
            if (k.info.mods.empty()) s.serverMods.push_back(lang::T(L"servers.no_mods", L"None"));
        }
    }
}

static void SetEnabled(Mod& m, bool on) {
    WritePrivateProfileStringW(L"Mods", m.id.c_str(), on ? L"1" : L"0", MainIni().c_str());
    g_mainStamp = Stamp(MainIni());
    Apply(m, on);
    if (g_host.running) UpdateInfo();
}

static void Switch(Mod& m, bool on);

static void InstallMod(const addon::fs::path& zip, bool native, bool pak) {
    Dialog(lang::T(L"dlg.install_mod", L"INSTALL MOD"),
           {zip.stem().wstring(), L"",
            native ? lang::T(L"dlg.native_warn", L"This mod gets full access to your PC.")
            : pak  ? lang::T(L"dlg.pak_warn", L"This mod can carry code we can't check.")
                   : lang::T(L"dlg.trust_warn", L"Only install mods you trust.")},
           lang::T(L"dlg.btn.install", L"INSTALL"), lang::T(L"servers.btn.cancel", L"CANCEL"));
    g_ui.yes = [zip] {
        static bool busy;
        if (busy) return;
        busy = true;
        g_ui.s.modStatus = lang::T(L"mods.status.installing", L"Installing...");
        Background([zip, root = g_root] {
            std::wstring id;
            const auto why = addon::Install(root, zip, id);
            OnGameThread([=] {
                busy = false;
                auto& t = g_ui.s;
                g_menuDirty = true;
                if (id.empty()) {
                    Log("install: %s", Narrow(why).c_str());
                    t.modStatus = lang::Error(why);
                    return;
                }
                Log("installed %s", Narrow(id).c_str());
                t.modStatus.clear();
                WritePrivateProfileStringW(L"Remove", id.c_str(), nullptr, MainIni().c_str());
                auto it = std::find_if(g_mods.begin(), g_mods.end(), [&](auto& m) { return m.id == id; });
                if (it != g_mods.end() && it->loaded)
                    t.modStatus = lang::T(L"mods.status.restart_update", L"Restart to update");
                else {
                    if (it != g_mods.end())
                        g_mods.erase(it);
                    else
                        WritePrivateProfileStringW(L"Mods", id.c_str(), L"0", MainIni().c_str());
                    ReadMod(id);
                    it = std::prev(g_mods.end());
                    SortMods();
                    if (g_session.on)
                        it->locked = !Own(g_session.info, *it);
                    else
                        ApplyWanted();
                }  // new mods start switched off
                for (t.mod = 0, it = g_mods.begin(); it != g_mods.end() && it->id != id; ++it) ++t.mod;
            });
        });
    };
}

static void PickMod() {
    static bool open;
    if (std::exchange(open, true)) return;
    g_ui.s.modStatus.clear();
    Background([over = g_window] {
        const auto zip = addon::g_browse(over);
        bool native = false, pak = false;
        const auto why = zip.empty() ? L"" : addon::Inspect(zip, &native, &pak);
        OnGameThread([=] {
            open = false;
            if (zip.empty() || g_session.on) return;
            g_menuDirty = true;
            g_ui.s.modStatus = lang::Error(why);
            if (why.empty()) InstallMod(zip, native, pak);
        });
    });
}

// mods somebody copied in while we were running. waits till the folder stops growing
static void NoticeMods() {
    if (g_session.on || GetEnvironmentVariableW(L"UNCHAINED_NO_MODS", nullptr, 0)) return;
    static std::map<std::wstring, uint64_t> growing;
    std::map<std::wstring, uint64_t> now;
    const std::wstring chosen = ChosenId();
    bool any = false;
    for (auto& id : ModFolders()) {
        const std::wstring dir = g_root + L"\\mods\\" + id;
        if (std::any_of(g_mods.begin(), g_mods.end(), [&](auto& m) { return !_wcsicmp(m.id.c_str(), id.c_str()); }) ||
            !PathFileExistsW((dir + L"\\mod.ini").c_str()))
            continue;
        const uint64_t size = addon::Bytes(dir);
        const auto was = growing.find(id);
        if (was == growing.end() || was->second != size) {
            now[id] = size;
            continue;
        }
        WritePrivateProfileStringW(L"Mods", id.c_str(), L"0", MainIni().c_str());
        g_mainStamp = Stamp(MainIni());
        ReadMod(id);
        Log("found %s", Narrow(id).c_str());
        any = true;
    }
    growing = std::move(now);
    if (!any) return;
    SortMods();
    ChooseId(chosen);
    g_menuDirty = true;
}

static void AllowNative(Mod& m) {
    if (!m.Guarded() || m.allowed || m.locked) return;
    WritePrivateProfileStringW(L"Native", m.id.c_str(), GuardHash(m).c_str(), MainIni().c_str());
    g_mainStamp = Stamp(MainIni());
    m.allowed = Allowed(m);
    g_menuDirty = true;
    Log("%s: allowed", Narrow(m.name).c_str());
}

static void AskNative(Mod& m, Mod& then) {
    Dialog(m.native ? lang::T(L"dlg.cpp_mod", L"C++ MOD") : lang::T(L"dlg.pak_mod", L"PAK MOD"),
           {m.Title(), L"",
            m.native ? lang::T(L"dlg.native_warn", L"This mod gets full access to your PC.")
                     : lang::T(L"dlg.pak_warn", L"This mod can carry code we can't check.")},
           lang::T(L"dlg.btn.enable", L"ENABLE"), lang::T(L"servers.btn.cancel", L"CANCEL"));
    g_ui.yes = [id = m.id, id2 = then.id] {
        Mod *x = needs::Find(id), *y = needs::Find(id2);
        if (x && y) {
            AllowNative(*x);
            if (x->allowed) Switch(*y, true);
        }
    };
}

// what it needs comes with it, what needs it goes with it, and a conflict asks
static void Switch(Mod& m, bool on) {
    if (m.locked) return;
    if (!on) {
        const auto more = needs::Leaning({&m});
        for (auto i = more.rbegin(); i != more.rend(); ++i)
            if ((*i)->enabled) SetEnabled(**i, false);
        SetEnabled(m, false);
        return;
    }
    std::vector<Mod*> all, off;
    std::wstring why;
    if (!m.error.empty() || !needs::With(m, all, why)) {
        g_ui.s.modStatus = why;
        return;
    }
    for (auto* x : all)
        if (x->Guarded() && !x->loaded && !(x->allowed = Allowed(*x))) {
            AskNative(*x, m);
            return;
        }
    for (auto& x : g_mods)
        if (x.enabled && !needs::Has(all, x) &&
            std::any_of(all.begin(), all.end(), [&](auto* y) { return needs::Clash(x, *y); }))
            off.push_back(&x);
    for (auto* x : needs::Leaning(off))
        if (x->enabled) off.push_back(x);
    if (!off.empty()) {
        std::vector<std::wstring> names, ids;
        for (auto* x : off) {
            names.push_back(x->Title());
            ids.push_back(x->id);
        }
        Dialog(lang::T(L"dlg.conflicting_mods", L"CONFLICTING MODS"), names,
               lang::T(L"dlg.btn.switch_off", L"SWITCH OFF"), lang::T(L"servers.btn.cancel", L"CANCEL"));
        g_ui.yes = [ids, id = m.id] {
            for (auto i = ids.rbegin(); i != ids.rend(); ++i)
                if (Mod* x = needs::Find(*i); x && x->enabled) Switch(*x, false);
            if (Mod* x = needs::Find(id)) Switch(*x, true);
        };
        return;
    }
    for (auto* x : all)
        if (!x->enabled) SetEnabled(*x, true);
}

// a mod stays below those it needs
static void MoveMod(const std::wstring& id, int to) {
    if (g_session.on) return;
    const auto natives = [] {
        std::vector<Mod*> r;
        for (auto& m : g_mods)
            if (m.native && m.loaded) r.push_back(&m);
        return r;
    };
    const auto was = natives();
    const auto from = std::find_if(g_mods.begin(), g_mods.end(), [&](auto& m) { return m.id == id; });
    if (from == g_mods.end()) return;
    std::list<Mod> one;
    one.splice(one.begin(), g_mods, from);
    g_mods.splice(std::next(g_mods.begin(), std::clamp(to, 0, int(g_mods.size()))), one);
    Settle();
    int n = 0;
    for (auto& m : g_mods) {
        m.place = ++n;
        WritePrivateProfileStringW(L"Order", m.id.c_str(), std::to_wstring(n).c_str(), MainIni().c_str());
        if (m.id == id) g_ui.s.mod = n - 1;
    }
    g_mainStamp = Stamp(MainIni());
    g_ui.s.modStatus =
        natives() == was ? L""
                         : lang::T(L"mods.status.restart_apply", L"Restart to apply");  // the dlls are already in place
    for (Mod& m : All()) Send(m, UC_MODS);
    if (g_host.running) UpdateInfo();
    g_menuDirty = true;
}

static void AskRemove(Mod& m) {
    if (addon::BuiltIn(m.id) || m.removed) return;
    Dialog(lang::T(L"dlg.remove_mod", L"REMOVE MOD"), {m.Title()}, lang::T(L"mods.remove", L"REMOVE"),
           lang::T(L"servers.btn.cancel", L"CANCEL"));
    g_ui.yes = [id = m.id] {
        auto it = std::find_if(g_mods.begin(), g_mods.end(), [&](auto& x) { return x.id == id; });
        if (it == g_mods.end() || it->locked) return;
        if (it->enabled) Switch(*it, false);
        Log("removing %s", Narrow(id).c_str());
        if (it->loaded) {
            WritePrivateProfileStringW(L"Remove", id.c_str(), L"1", MainIni().c_str());
            it->removed = true;
            it->error = L"Removed on restart";
            return;
        }  // its code may still be in use
        if (!addon::Recycle(it->dir)) {
            g_ui.s.modStatus = lang::T(L"mods.status.could_not_remove", L"Could not remove");
            return;
        }
        WritePrivateProfileStringW(L"Mods", id.c_str(), nullptr, MainIni().c_str());
        WritePrivateProfileStringW(L"Native", id.c_str(), nullptr, MainIni().c_str());
        WritePrivateProfileStringW(L"Order", id.c_str(), nullptr, MainIni().c_str());
        g_mods.erase(it);
        g_ui.s.mod = 0;
    };
}

static bool OpenServer(std::wstring& why) {
    auto& s = g_ui.s;
    auto save = [](const wchar_t* key, const std::wstring& v) {
        WritePrivateProfileStringW(L"LocalServer", key, v.c_str(), MainIni().c_str());
        g_mainStamp = Stamp(MainIni());
    };
    if (s.map < 0 || s.map >= int(g_ui.maps.size())) return false;
    const auto m = g_ui.maps[size_t(s.map)];
    save(L"Map", m.second);
    const bool began = !g_host.running && s.isPublic;
    if (began) {
        g_host.name = net::Clean(Utf8(s.hostName), 48);
        if (g_host.name.empty()) g_host.name = "NMRiH2 server";
        save(L"ServerName", Wide(g_host.name));
        g_host.password = Utf8(s.hostPassword);
        g_host.max = s.maxPlayers;
        g_host.open = s.open;
        g_host.viaSteam = s.viaSteam;
        g_host.direct = s.direct;
        EndSession("hosting");
        g_host.title = m.first;
        if (!StartHosting(why)) return false;
    }
    if (!OpenMap(m.second)) {
        if (began) StopHosting();
        return false;
    }
    g_autoHost = true;  // if the game goes back to its title screen, AutoHost opens it again
    g_autoTries = 1;
    g_autoLast = GetTickCount64();
    return true;
}

static void Click(int id) {
    auto& s = g_ui.s;
    auto save = [](const wchar_t* k, const std::wstring& v, const wchar_t* section = L"LocalServer") {
        WritePrivateProfileStringW(section, k, v.c_str(), MainIni().c_str());
        g_mainStamp = Stamp(MainIni());
    };
    Mod* mod = s.mod >= 0 && s.mod < int(g_mods.size()) ? &*std::next(g_mods.begin(), s.mod) : nullptr;
    if (id >= ui::ModCheck) {
        const size_t n = size_t(id - ui::ModCheck);
        if (n < g_mods.size()) {
            Mod& m = *std::next(g_mods.begin(), int(n));
            if (!m.locked && (m.enabled || m.error.empty())) {
                s.modStatus.clear();
                Switch(m, !m.enabled);
                if ((m.keeps && m.enabled != (&m == guard::g_keeper)) || (m.mounted && !m.enabled))
                    s.modStatus = lang::T(L"mods.status.restart_apply", L"Restart to apply");
            }
        }
    } else if (id >= ui::Mod) {
        s.modStatus.clear();
        s.mod = id - ui::Mod;
    } else if (id >= ui::Map)
        s.map = id - ui::Map;
    else if (id >= ui::Server) {
        s.server = id - ui::Server;
        s.password.clear();
        if (s.server < int(g_ui.known.size()))
            if (auto& k = g_ui.known[size_t(s.server)]; k.part && !k.busy) {
                k.busy = true;
                AskServer(k.a);
            }
    } else
        switch (id) {
            case ui::TabServers:
            case ui::TabHost:
            case ui::TabMods:
                s.tab = id;
                s.modStatus.clear();
                if (id == ui::TabServers && GetTickCount64() - g_ui.refreshed > 5000) RefreshServers();
                break;
            case ui::Refresh:
                RefreshServers();
                break;
            case ui::Add:
                if (auto a = net::ParseAddress(Utf8(s.address))) {
                    auto it = std::find_if(g_ui.known.begin(), g_ui.known.end(),
                                           [&](auto& k) { return k.a.host == a->host && k.a.port == a->port; });
                    if (it == g_ui.known.end()) {
                        g_ui.known.push_back({*a});
                        it = g_ui.known.end() - 1;
                    }
                    it->saved = it->busy = true;
                    AskServer(*a);
                    s.server = int(it - g_ui.known.begin());
                    s.address.clear();
                    s.status.clear();
                    SaveServers();
                } else
                    s.status = lang::T(L"servers.status.invalid_address", L"Invalid address");
                break;
            case ui::Pin:
                if (s.server >= 0 && s.server < int(g_ui.known.size())) {
                    auto& k = g_ui.known[size_t(s.server)];
                    k.saved = !k.saved;
                    if (k.ok) k.name = k.info.name;
                    SaveServers();
                }
                break;
            case ui::FilterPing:
                s.maxPing = s.maxPing == 0    ? 50
                            : s.maxPing < 100 ? 100
                            : s.maxPing < 150 ? 150
                            : s.maxPing < 250 ? 250
                                              : 0;
                save(L"MaxPing", std::to_wstring(s.maxPing), L"Browser");
                break;
            case ui::FilterFull:
                s.notFull = !s.notFull;
                save(L"NotFull", s.notFull ? L"1" : L"0", L"Browser");
                break;
            case ui::FilterEmpty:
                s.hasPlayers = !s.hasPlayers;
                save(L"HasPlayers", s.hasPlayers ? L"1" : L"0", L"Browser");
                break;
            case ui::FilterLocked:
                s.noPassword = !s.noPassword;
                save(L"NoPassword", s.noPassword ? L"1" : L"0", L"Browser");
                break;
            case ui::SortName:
            case ui::SortAddress:
            case ui::SortMap:
            case ui::SortPlayers:
            case ui::SortPing:
                s.down = id == s.sort ? !s.down : id == ui::SortPlayers;
                s.sort = id;
                save(L"Sort", std::to_wstring(id - ui::SortName), L"Browser");
                save(L"Descending", s.down ? L"1" : L"0", L"Browser");
                break;
            case ui::JoinIt:
                JoinChosen(false);
                break;
            case ui::Leave: {
                void *c, *m;
                if (ApiPlayer(&c, &m))
                    if (void* pc = At<void*>(c, off::PawnController)) {
                        const FTextValue t(lang::T(L"servers.status.left", L"You left the server"));
                        Slot<void (*)(void*, const FTextValue*)>(pc, off::VtReturnToMenu)(pc, &t);
                        g_player = g_playerMove = nullptr;
                    }
                EndSession("by choice");
                break;
            }
            case ui::HostDifficulty:
                s.difficulty = (s.difficulty + 1) % int(std::size(ui::kDifficulties));
                save(L"Difficulty", std::to_wstring(s.difficulty));
                break;
            case ui::HostTime:
                s.minutes = s.minutes >= 60 ? 0 : (s.minutes / 15 + 1) * 15;
                save(L"TimeLimit", std::to_wstring(s.minutes));
                break;
            case ui::ModAdd:
                PickMod();
                break;
            case ui::ModRemove:
                if (mod) AskRemove(*mod);
                break;
            case ui::HostPublic:
                s.isPublic = !s.isPublic;
                break;
            case ui::HostOpen:
                s.open = !s.open;
                save(L"ClientMods", s.open ? L"1" : L"0");
                break;
            case ui::HostList:
            case ui::HostGrid:
                s.asList = id == ui::HostList;
                save(L"MapList", s.asList ? L"1" : L"0");
                break;
            case ui::HostDirect:
                s.direct = !s.direct;
                save(L"DirectConnections", s.direct ? L"1" : L"0");
                break;
            case ui::HostLess:
            case ui::HostMore:
                s.maxPlayers = std::clamp(s.maxPlayers + (id == ui::HostMore ? 1 : -1), 2, 16);
                save(L"MaxPlayers", std::to_wstring(s.maxPlayers));
                break;
            case ui::HostStart: {
                std::wstring why;
                if (!OpenServer(why) && !why.empty())
                    Dialog(lang::T(L"dlg.cannot_host", L"CANNOT HOST"), Fold(lang::Error(why)));
                break;
            }
            case ui::ModReset:
                if (mod && !Fixed(*mod)) {
                    for (auto& t : mod->settings) WriteSetting(*mod, t, t.def);
                    if (g_host.running) UpdateInfo();
                }
                break;
            case ui::Yes: {
                s.dialogTitle.clear();
                const auto yes = std::move(g_ui.yes);
                g_ui.yes = nullptr;
                if (yes)
                    yes();
                else
                    JoinChosen(true);
                break;
            }
            case ui::No:
                StopDownload();
                s.dialogTitle.clear();
                break;
            default:
                break;
        }
    UpdateState();
}

static void CommunityTick() {
    if (g_notesNew && g_host.running) {
        g_notesNew = false;
        UpdateInfo();
        g_menuDirty = true;
    }
    static bool warm;
    if (!warm && p2p::Utils() && steam::Id()) {
        warm = true;
        p2p::Warm();
    }  // early, so pings are known by the time anybody looks for servers
    DownloadTick();
    g_uploads.limit = Online() > 1 ? std::max(0, int(Num(Ini(MainIni(), L"LocalServer", L"UploadLimit"), 1024))) * 1024
                                   : 0;  // KB a second, while others play
    if (g_host.running || g_player) HostSelf();
    SessionTick();
    Evict();
    std::vector<std::string> over = g_server.Over();
    std::erase_if(g_clients, [&](auto& c) {
        if (!c.host && c.left == 1 && GetTickCount64() - c.since > 180000) {
            over.push_back(c.steam);
            return true;
        }
        return !c.host && c.left > 1 && GetTickCount64() - c.left > 60000;
    });
    for (auto& id : over) EndSessionOf(id);
    if (g_menuDirty) UpdateState();
}
