// the server's mods and settings, for the visit only. c++ mods are the player's job
#pragma once

static struct {
    bool on = false, played = false;
    net::Address at;
    net::Info info;
    void* world = nullptr;  // the info is about
    std::string password;
    uint32_t ticket = 0;
    ULONGLONG since = 0, seen = 0, retry = 0, moved = 0;  // moved: when it last followed to another map
    int tries = 0;
    ULONGLONG back = 0;
    int again = 0;
} g_session;

static std::wstring Shown(const Setting& t, double v) {
    return t.isBool ? v != 0 ? lang::T(L"sync.on", L"On") : lang::T(L"sync.off", L"Off") : Wide(Number(v));
}

static std::wstring Size(uint64_t n) {
    wchar_t b[32];
    if (n < 1 << 20)
        swprintf_s(b, L"%llu KB", (n + 1023) / 1024);
    else
        swprintf_s(b, L"%.1f MB", double(n) / 1048576);
    return b;
}

// a client mod of their own stays theirs to switch, even here. so does whatever answers for the responders: the game
// can't swap those on the way
static bool Own(const net::Info& i, const Mod& m) {
    if (&m == guard::g_keeper) return true;
    return i.open && m.side == Mod::Client &&
           std::none_of(i.mods.begin(), i.mods.end(), [&](auto& w) { return w.id == Utf8(m.id); });
}

static bool Stays(const net::Info& i, const Mod& m) {  // unless it needs a mod the server lacks
    return Own(i, m) && std::all_of(m.needs.begin(), m.needs.end(), [&](auto& n) {
               const Mod* x = needs::Find(n.id);
               return (x && Own(i, *x)) ||
                      std::any_of(i.mods.begin(), i.mods.end(), [&](auto& w) { return Wide(w.id) == n.id; });
           });
}

static Plan Compare(const net::Info& i) {
    Plan p;
    if (i.build != std::to_string(kGameBuild)) {
        p.missing.push_back(lang::Error(L"Game version " + Wide(i.build)));
        p.get.push_back({L"NMRiH2", std::to_wstring(kGameBuild) + L" > " + Wide(i.build)});
    }
    for (auto& w : i.mods) {
        Mod* m = nullptr;
        for (auto& x : g_mods)
            if (Utf8(x.id) == w.id) m = &x;
        if (!m || Utf8(m->version) != w.version || !Synced(*m) || !m->error.empty() || (m->Guarded() && !m->allowed) ||
            (!w.hash.empty() && [&] {
                const auto mine = PackageOf(*m, true);
                return !mine || mine->hash != w.hash;
            }())) {
            const bool other = m && Utf8(m->version) != w.version;
            if (const auto had = share::Have(g_root, w.id, w.hash)) {
                if (const auto newer = Newer((had->dir / L"mod.ini").wstring()); !newer.empty()) {
                    p.missing.push_back(Wide(w.name) + L": " + newer);
                    p.get.push_back({Wide(w.name), newer});
                    continue;
                }
                const std::wstring shot = (had->dir / L"thumbnail.png").wstring();
                p.on.push_back(Wide(w.name));
                p.enable.push_back({Wide(w.name), Wide(w.version), L"", Wide(w.id + "-" + w.hash.substr(0, 8)),
                                    PathFileExistsW(shot.c_str()) ? shot : L""});
                continue;
            }
            if (!w.hash.empty() && w.size && w.size <= share::kMostBytes) {
                p.fetch.push_back(w);
                p.bytes += w.size;
                p.get.push_back({Wide(w.name), (other ? m->version + L" > " : L"") + Wide(w.version), Size(w.size)});
                continue;
            }
            p.missing.push_back(Wide(w.name) + L" " + Wide(w.version) +
                                (other ? L"  (yours: " + m->version + L")" : L"") +
                                (w.url.empty() ? L"" : L"   " + Wide(w.url)));
            std::wstring from = Wide(w.url);
            if (from.starts_with(L"https://")) from = from.substr(8, from.find(L'/', 8) - 8);
            if (from.empty())
                from = other                              ? lang::T(L"sync.outdated", L"Outdated")
                       : m && m->Guarded() && !m->allowed ? lang::T(L"sync.not_allowed", L"Not allowed")
                                                          : lang::T(L"sync.missing", L"Missing");
            p.core.push_back({Wide(w.name), (other ? m->version + L" > " : L"") + Wide(w.version), from,
                              m ? m->id : L"", m ? m->thumb : L"", true});
            continue;
        }
        if (m->Guarded())
            p.core.push_back({m->Title(), m->version, lang::T(L"sync.installed", L"Installed"), m->id, m->thumb});
        if (!m->enabled) {
            p.on.push_back(m->Title());
            p.enable.push_back({m->Title(), m->version, L"", m->id, m->thumb});
        }
        if (m->side == Mod::Both)
            for (auto& s : w.settings)
                for (auto& t : m->settings)
                    if (Utf8(t.key) == s.first) {
                        const double to = std::clamp(Num(Wide(s.second), t.def), t.min, t.max);
                        if (Number(to) != Number(t.value)) {
                            ++p.values;
                            p.change.push_back({m->In(L"setting." + t.key + L".label", t.label), m->Title(),
                                                Shown(t, t.value) + L" > " + Shown(t, to)});
                        }
                    }
    }
    for (auto& m : g_mods)
        if (Synced(m) && m.enabled && !Stays(i, m) &&
            std::none_of(i.mods.begin(), i.mods.end(), [&](auto& w) { return w.id == Utf8(m.id); })) {
            p.off.push_back(m.Title());
            p.disable.push_back({m.Title(), m.version, L"", m.id, m.thumb});
        }
    for (auto& m : g_mods)  // switching these off does nothing till a restart
        if (m.mounted && !Stays(i, m) &&
            std::none_of(i.mods.begin(), i.mods.end(), [&](auto& w) { return w.id == Utf8(m.id); })) {
            p.missing.push_back(m.Title() + L": " + lang::T(L"sync.switch_off", L"switch it off and restart"));
            p.core.push_back(
                {m.Title(), m.version, lang::T(L"sync.switch_off_short", L"Switch off, restart"), m.id, m.thumb, true});
        }
    return p;
}

// in memory only, so a crash leaves nothing on disk. downloaded mods take the place of the player's own by the same
// name, which wait here
static struct {
    std::list<Mod> away;
    std::vector<std::wstring> guests;
} g_visit;

static std::wstring ChosenId() {
    const int n = g_ui.s.mod;
    return n >= 0 && n < int(g_mods.size()) ? std::next(g_mods.begin(), n)->id : L"";
}

static void ChooseId(const std::wstring& id) {  // the same one, wherever it is in the list now
    const auto it = std::find_if(g_mods.begin(), g_mods.end(), [&](auto& m) { return m.id == id; });
    g_ui.s.mod = it == g_mods.end() ? 0 : int(std::distance(g_mods.begin(), it));
}

static void Invite(const net::Info& i) {
    for (auto& w : i.mods) {
        const std::wstring id = Wide(w.id);
        auto it = std::find_if(g_mods.begin(), g_mods.end(), [&](auto& m) { return m.id == id; });
        if (w.hash.empty() || (it != g_mods.end() && [&] {
                const auto p = PackageOf(*it, true);
                return p && p->hash == w.hash;
            }()))
            continue;
        const auto had = share::Have(g_root, w.id, w.hash);
        if (!had) continue;
        share::Used(had->dir);
        if (it != g_mods.end()) {
            if (it->enabled) Apply(*it, false);
            if (std::erase(g_visit.guests, id))
                g_mods.erase(it);
            else
                g_visit.away.splice(g_visit.away.end(), g_mods, it);
        }
        const size_t n = g_mods.size();
        ReadMod(id, had->dir.wstring());
        if (g_mods.size() == n) continue;
        Mod& m = g_mods.back();
        if (!Synced(m)) m.side = Mod::Both;
        if (m.Guarded()) m.error = L"Not allowed";
        g_visit.guests.push_back(id);
        Log("%s: from the server", Narrow(m.name).c_str());
    }
}

static void SendHome() {
    for (auto& id : std::exchange(g_visit.guests, {})) {
        auto it = std::find_if(g_mods.begin(), g_mods.end(), [&](auto& m) { return m.id == id; });
        if (it == g_mods.end()) continue;
        if (it->enabled) Apply(*it, false);
        g_mods.erase(it);
    }
    for (auto& m : g_visit.away) m.locked = true;
    g_mods.splice(g_mods.end(), g_visit.away);
}

static void TakeNotes(const net::Info* i) {
    std::erase_if(g_notes, [](auto& n) { return n.first.starts_with("all."); });
    if (i)
        for (auto& n : i->notes) g_notes[n.first] = n.second;
}

static void ApplySession(const net::Info& i) {
    TakeNotes(&i);
    Invite(i);
    for (auto& m : g_mods) {
        m.locked = !Own(i, m);
        if (!m.locked) continue;
        if (!Synced(m)) {
            if (m.enabled) Apply(m, false);
            continue;
        }
        const net::ModInfo* w = nullptr;
        for (auto& x : i.mods)
            if (x.id == Utf8(m.id)) w = &x;
        if (w && m.side == Mod::Both)
            for (auto& s : w->settings)
                for (auto& t : m.settings)
                    if (Utf8(t.key) == s.first) t.value = std::clamp(Num(Wide(s.second), t.def), t.min, t.max);
        if ((w != nullptr) != m.enabled)
            Apply(m, w != nullptr);
        else
            SettingsChanged(m);
        Send(m, UC_SYNCED, w != nullptr);
    }
    // both sides run the same scripts, so in the server's order
    std::map<std::string, int> at;
    for (auto& w : i.mods) at.emplace(w.id, int(at.size()) - int(i.mods.size()));
    const std::wstring chosen = ChosenId();
    g_mods.sort([&](auto& a, auto& b) { return at[Utf8(a.id)] < at[Utf8(b.id)]; });
    Settle();
    ChooseId(chosen);
    ApplyWanted();
    for (Mod& m : All()) Send(m, UC_MODS);
    g_menuDirty = true;
}

// files that changed during the visit don't run
static bool AsListed(const Mod& m) {
    for (auto& w : g_session.info.mods)
        if (w.id == Utf8(m.id)) {
            if (w.hash.empty()) return true;
            const auto p = PackageOf(m, true);
            return p && p->hash == w.hash;
        }
    return false;
}

static void EndSession(const char* why) {
    if (!g_session.on) return;
    g_session.on = false;
    g_ui.s.status.clear();
    TakeNotes(nullptr);
    steam::Cancel(g_session.ticket);
    Log("left the server: %s", why);
    const std::wstring chosen = ChosenId();
    SendHome();
    SortMods();
    ChooseId(chosen);
    std::map<Mod*, bool> was;
    for (auto& m : g_mods)
        if (m.locked) {
            m.locked = false;
            ReadSettings(m);
            Send(m, UC_SYNCED, 0);
            was[&m] = m.enabled;
        }
    ApplyWanted();
    for (auto& [m, on] : was)
        if (m->enabled == on) SettingsChanged(*m);
    for (Mod& m : All()) Send(m, UC_MODS);
    g_menuDirty = true;
}

static bool Travel(const std::string& url) {
    g_player = g_playerMove = nullptr;
    g_map.clear();
    return GoTo(url);
}

static void StopDownload() {
    if (g_ui.down) g_ui.down->cancel = true;
    g_ui.down.reset();
}

static void Dialog(std::wstring title, std::vector<std::wstring> lines, std::wstring yes = {}, std::wstring no = {}) {
    if (no.empty()) no = lang::T(L"dlg.btn.ok", L"OK");
    auto& s = g_ui.s;
    StopDownload();
    g_ui.yes = nullptr;
    g_ui.syncing = false;
    s.dialogTitle = std::move(title);
    s.dialog = std::move(lines);
    s.dialogYes = std::move(yes);
    s.dialogNo = std::move(no);
    g_menuDirty = true;
}

static std::vector<std::wstring> Fold(const std::wstring& t, size_t most = 70) {
    std::vector<std::wstring> r(1);
    size_t at = 0;
    while (at < t.size()) {
        size_t e = t.find(L' ', at);
        if (e == std::wstring::npos) e = t.size();
        if (!r.back().empty() && r.back().size() + e - at + 1 > most) r.emplace_back();
        if (!r.back().empty()) r.back() += L' ';
        r.back() += t.substr(at, e - at);
        at = e + 1;
    }
    return r;
}

static std::string Agreed(const net::Info& i) {
    net::Info x = i;
    x.nonce.clear();
    x.key.clear();
    x.notes.clear();
    x.players = x.round = 0;
    x.map.clear();
    x.name.clear();
    x.about.clear();
    return net::Pack(net::Write(x));
}

// blocks. nothing if we can't reach it
static std::string Reach(const net::Address& a, int& port) {
    port = a.port;
    const uint64_t id = p2p::Id(a.host);
    if (!id) return net::Resolve(a.host);
    port = g_tunnel.Reach(id, a.direct);
    return port ? "127.0.0.1" : "";
}

static void AskServer(net::Address a);

// asks again, in case the mods changed since the player said yes
static void Enter(net::Address at, std::string password, net::Info theirs) {
    const std::string agreed = Agreed(theirs);
    const uint64_t me = steam::Id();
    uint32_t handle = 0;
    const std::string ticket = steam::Ticket(handle);
    if (!me || ticket.empty()) {
        Dialog(lang::T(L"dlg.cannot_join", L"CANNOT JOIN"),
               {lang::T(L"dlg.steam_not_running", L"Steam is not running.")});
        return;
    }
    net::Join j;
    j.steam = std::to_string(me);
    j.name = steam::Name();
    j.ticket = ticket;
    j.responder = guard::g_save.Responder();
    for (auto& m : g_mods)
        if (Synced(m)) {
            j.mods.push_back({Utf8(m.id), Utf8(m.version)});
            if (const auto p = PackageOf(m, true)) j.hashes[Utf8(m.id)] = p->hash;
        }
    for (auto& w : theirs.mods)
        if (share::Have(g_root, w.id, w.hash)) {
            std::erase_if(j.mods, [&](auto& x) { return x.first == w.id; });
            j.mods.push_back({w.id, w.version});
            j.hashes[w.id] = w.hash;
        }
    const int job = ++g_ui.job;
    g_ui.s.status = lang::T(L"servers.status.joining", L"Joining...");
    g_menuDirty = true;
    Background([=] {
        net::Client c;
        net::Info i;
        std::string error, token;
        int port;
        const std::string ip = Reach(at, port);
        if (ip.empty())
            error = p2p::Id(at.host) ? "The server does not answer" : "That address does not exist";
        else if (c.Ask(ip, port, i, error)) {
            if (Agreed(i) != agreed) {
                error = "Server settings changed, retry";
                OnGameThread([at] { AskServer(at); });  // what the list said is old, or made up
            } else
                token = c.Enter(i, password, j, error);
        }
        OnGameThread([=] {
            if (job != g_ui.job) {
                steam::Cancel(handle);
                return;
            }
            g_ui.s.status.clear();
            g_menuDirty = true;
            if (token.empty()) {
                steam::Cancel(handle);
                if (g_session.on && g_session.tries) {
                    g_session.retry = GetTickCount64() + 6000;
                    Log("rejoin: %s", error.c_str());
                    return;
                }
                EndSession("could not join");
                Dialog(lang::T(L"dlg.cannot_join", L"CANNOT JOIN"), Fold(lang::Error(Wide(error))));
                return;
            }
            if (g_session.on) {
                steam::Cancel(g_session.ticket);
            }
            if (g_host.running) StopHosting();
            g_clients.clear();
            g_session.on = true;
            g_session.played = false;
            g_session.at = at;
            g_session.info = i;
            g_session.password = password;
            g_session.ticket = handle;
            g_session.since = GetTickCount64();
            g_session.tries = 0;
            g_session.back = 0;
            g_autoHost = false;
            ApplySession(i);
            Log("joining %s:%d", at.host.c_str(), at.port);
            if (!Travel(ip + ":" + std::to_string(port) + "?uctoken=" + token)) EndSession("the game is not ready");
        });
    });
}

static void Download(net::Address at, std::string password, net::Info theirs, std::vector<net::ModInfo> mods,
                     uint64_t bytes) {
    Dialog(lang::T(L"dlg.downloading", L"DOWNLOADING"), {L"..."}, {}, lang::T(L"servers.btn.cancel", L"CANCEL"));
    const auto now = g_ui.down = std::make_shared<share::Progress>();
    now->total = bytes;
    Log("downloading %d mods, %.1f MB", int(mods.size()), double(bytes) / 1048576);
    Background([=, root = g_root] {
        const ULONGLONG t0 = GetTickCount64();
        std::string why;
        try {
            for (auto& m : theirs.mods)
                if (const auto had = share::Have(root, m.id, m.hash)) share::Used(had->dir);
            share::Tidy(root, 2ull << 30);
            const auto reuse = [&](const std::string& id) {
                std::vector<std::filesystem::path> r{std::filesystem::path(root) / L"mods" / id};
                std::error_code e;
                for (std::filesystem::directory_iterator i(std::filesystem::path(root) / L"synced" / id, e), end;
                     !e && i != end; i.increment(e))
                    if (i->path().extension() != L".part") r.push_back(i->path());
                return r;
            };
            why = share::TakeAll(mods, password, root, reuse, [&](int& port) { return Reach(at, port); }, *now);
        } catch (const std::exception&) {
            why = share::Taker::Disk;
        }
        const double s = double(GetTickCount64() - t0) / 1000;
        OnGameThread([=] {
            if (why.empty())
                Log("downloaded in %.1f s, %.1f MB sent", s, double(now->wire) / 1048576);
            else
                Log("download: %s", why.c_str());
            if (g_ui.down != now) return;
            g_ui.down.reset();
            g_ui.s.dialogTitle.clear();
            g_menuDirty = true;
            if (why.empty())
                Enter(at, password, theirs);
            else if (why != "cancelled")
                Dialog(lang::T(L"dlg.cannot_join", L"CANNOT JOIN"), Fold(lang::Error(Wide(why))));
        });
    });
}

static void DownloadTick() {
    static std::shared_ptr<share::Progress> shown;
    static uint64_t last;
    static ULONGLONG at;
    static double rate;
    if (!g_ui.down) {
        shown.reset();
        return;
    }
    if (g_ui.s.dialogTitle.empty()) {
        StopDownload();
        return;
    }
    const auto& d = *g_ui.down;
    const ULONGLONG now = GetTickCount64();
    if (shown != g_ui.down) {
        shown = g_ui.down;
        last = 0;
        at = now;
        rate = 0;
    }
    if (now - at >= 400) {
        const double r = double(d.wire - last) * 1000 / double(now - at);
        rate = rate > 0 ? rate * 0.6 + r * 0.4 : r;
        last = d.wire;
        at = now;
    }
    const std::wstring line =
        d.waiting ? lang::T(L"dlg.waiting", L"Waiting")
                  : Size(d.done) + L" / " + Size(d.total) + (rate > 0 ? L"    " + Size(uint64_t(rate)) + L"/s" : L"");
    if (g_ui.s.dialog != std::vector<std::wstring>{line}) {
        g_ui.s.dialog = {line};
        g_menuDirty = true;
    }
}

static void JoinChosen(bool agreed) {
    auto& s = g_ui.s;
    g_session.again = 0;
    if (s.server < 0 || s.server >= int(g_ui.known.size()) || !g_ui.known[size_t(s.server)].ok ||
        g_ui.known[size_t(s.server)].part)
        return;
    auto& k = g_ui.known[size_t(s.server)];
    const Plan p = Compare(k.info);
    if (!p.missing.empty()) {
        std::vector<std::wstring> l;
        for (size_t i = 0; i < p.missing.size() && i < 10; ++i) l.push_back(p.missing[i]);
        l.push_back(L"");
        l.push_back(lang::T(L"dlg.trust_warn", L"Only install mods you trust."));
        Dialog(lang::T(L"dlg.mods_missing", L"MODS MISSING"), l);
        g_ui.plan = p;
        g_ui.syncing = true;
        return;
    }
    if (p.Any() && !agreed) {
        std::vector<std::wstring> l;
        for (size_t i = 0; i < p.on.size() && i < 8; ++i) l.push_back(L"+ " + p.on[i]);
        for (size_t i = 0; i < p.off.size() && i < 8; ++i) l.push_back(L"- " + p.off[i]);
        if (p.values)
            l.push_back(L"~ " + std::to_wstring(p.values) + L" " +
                        (p.values == 1 ? lang::T(L"dlg.setting", L"setting") : lang::T(L"dlg.settings", L"settings")));
        g_ui.chosen = k.info;
        Dialog(lang::T(L"dlg.sync_mods", L"SYNC MODS"), l, lang::T(L"servers.btn.sync_join", L"SYNC & JOIN"),
               lang::T(L"servers.btn.cancel", L"CANCEL"));
        g_ui.plan = p;
        g_ui.syncing = true;
        return;
    }
    net::Address a = k.a;
    a.direct = k.direct;
    if (!p.fetch.empty()) {
        if (Agreed(k.info) != Agreed(g_ui.chosen)) {
            Dialog(lang::T(L"dlg.cannot_join", L"CANNOT JOIN"),
                   {lang::T(L"dlg.settings_changed", L"Server settings changed, retry")});
            AskServer(k.a);
            return;
        }
        Download(a, Utf8(s.password), g_ui.chosen, p.fetch, p.bytes);
        return;
    }
    Enter(a, Utf8(s.password), agreed ? g_ui.chosen : k.info);
}

static void Listen(ULONGLONG now) {
    static ULONGLONG next;
    static bool busy;
    if (busy || now < next) return;
    busy = true;
    next = now + 2000;
    const auto at = g_session.at;
    const uint32_t visit = g_session.ticket;
    Background([=] {
        net::Client q;
        net::Info i;
        std::string e;
        int port;
        const std::string ip = Reach(at, port);
        const bool ok = !ip.empty() && q.Ask(ip, port, i, e);
        OnGameThread([=] {
            busy = false;
            if (ok && g_session.on && g_session.ticket == visit) {
                TakeNotes(&i);
                g_session.info.map = i.map;
                if (std::exchange(g_session.world, World()) != World()) g_session.info.round = i.round;
            }
        });
    });
}

static void SessionTick() {
    const ULONGLONG now = GetTickCount64();
    void *c, *m;
    if (!g_session.on) {  // LEAVE, just before the server let us in: our own mods stay off there
        static ULONGLONG next;
        if (now < next || AtTitle() || !ApiPlayer(&c, &m) || At<uint8_t>(c, off::LocalRole) != 2) return;
        next = now + 3000;
        if (void* pc = At<void*>(c, off::PawnController)) {
            const FTextValue t(lang::T(L"servers.status.left", L"You left the server"));
            Slot<void (*)(void*, const FTextValue*)>(pc, off::VtReturnToMenu)(pc, &t);
        }
        return;
    }
    if (!g_session.played && g_ui.s.status.empty() && AtTitle()) {
        g_ui.s.status = lang::T(L"servers.status.connecting", L"Connecting...");
        g_menuDirty = true;
    }
    if (ApiPlayer(&c, &m)) {
        if (void* const pc = LocalController(); pc && At<uint8_t>(pc, off::LocalRole) == 3) {  // a dead body lies
            EndSession("playing locally");
            return;
        }
        if (!std::exchange(g_session.played, true)) g_ui.s.status.clear();
        g_session.seen = now;
        g_session.tries = 0;
        Listen(now);
        return;
    }
    if (!g_session.played && g_next.empty() &&
        g_session.again < 3) {  // startup can drag us back to the title screen. go in again
        if (World() == g_openedFrom || !AtTitle())
            g_session.back = 0;
        else if (!g_session.back)
            g_session.back = now;
        else if (now - g_session.back > 3000) {
            ++g_session.again;
            g_session.back = now + 60000;
            Log("back at the title screen, joining again");
            Enter(g_session.at, g_session.password, g_session.info);
            return;
        }
    }
    if (!g_session.played) {
        if (now - g_session.since > 180000) EndSession("could not connect");
        return;
    }
    if (!AtTitle()) {  // dead and waiting, or a map is loading. a lost connection ends at the title screen
        g_session.seen = now;
        return;
    }
    if (now - g_session.seen < 8000 || now < g_session.retry) return;
    if (g_session.tries >= 12) {
        EndSession("the connection was lost");
        return;
    }
    ++g_session.tries;
    g_session.retry = now + 6000;
    const auto at = g_session.at;
    const int round = g_session.info.round;
    const std::string pw = g_session.password;
    // the server changed map, so follow it. if it didn't, we left or got removed
    const net::Info theirs = g_session.info;
    Background([=] {
        net::Client q;
        net::Info i;
        std::string e;
        int port;
        const std::string ip = Reach(at, port);
        if (ip.empty() || !q.Ask(ip, port, i, e)) return;
        const bool follow = i.round != round;
        OnGameThread([=] {
            if (!g_session.on || g_session.tries == 0) return;
            if (!follow)
                EndSession("disconnected");
            else {
                g_session.retry = GetTickCount64() + 60000;
                g_session.moved = GetTickCount64();
                Enter(at, pw, theirs);
            }
        });
    });
}
