// getting in takes a pass from the info port, which checks steam, bans, password and mods. game thread unless it says
// otherwise
#pragma once

struct Client {
    int id = 0;
    std::wstring name;
    std::string steam, token, responder, address;
    Ref controller;
    bool host = false, admin = false;
    ULONGLONG left = 0, since = 0, kicked = 0;
};  // left: 1 = still connecting

static std::vector<Client> g_clients;
static int g_nextClient = 2;  // the host is always 1
static net::Server g_server;
static std::mutex g_shared;
static net::Info g_info;
static std::set<std::string> g_banned;
static std::map<std::string, std::string> g_inside;
static std::map<std::string, ULONGLONG> g_cooling;   // g_shared guards the last four, for the network threads
static share::Host& g_uploads = *new share::Host;
static p2p::Tunnel& g_tunnel = *new p2p::Tunnel;  // leaked: windows ends its thread anywhere when the game closes

static struct {
    std::string name = "NMRiH2 server", password;
    int max = 8;
    bool isPublic = false, running = false, open = false, viaSteam = true, direct = false;
    int round = 0;
    ULONGLONG since = 0;  // on this map
    std::wstring map, title, next;
} g_host;

static std::wstring HostFile(const wchar_t* n) { return g_root + L"\\" + n; }

static std::set<std::string> ReadIds(const wchar_t* name) {
    std::set<std::string> r;
    std::ifstream f(HostFile(name));
    std::string l;
    while (std::getline(f, l)) {
        const std::string id = l.substr(0, l.find_first_not_of("0123456789"));
        if (id.size() == 17) r.insert(id);
    }
    return r;
}

static bool Synced(const Mod& m) {
    return m.side != Mod::Host;
}  // runs on the players' pcs, so everybody has the same

// with client mods allowed, the host's are their own business too, unless a shared one needs them
static bool Listed(Mod& m) {
    if (!Synced(m) || !m.enabled || !m.loaded) return false;
    if (!g_host.open || m.side == Mod::Both) return true;
    const auto on = needs::Leaning({&m});
    return std::any_of(on.begin(), on.end(), [](auto* x) { return x->side == Mod::Both && x->enabled; });
}

static void UpdateInfo();

// looking through a big mod takes a while. the first one waits, later ones get what we know while we check for changes
static std::shared_ptr<share::Package> PackageOf(const Mod& m, bool fresh = false) {
    if (m.Guarded() || !Synced(m)) return nullptr;

    struct Known {
        std::shared_ptr<share::Package> package;
        ULONGLONG at;
        bool looking;
    };

    static std::map<std::wstring, Known> known;
    const ULONGLONG now = GetTickCount64();
    const auto i = known.find(m.dir);
    if (fresh || i == known.end() || !i->second.package)
        return (known[m.dir] = {share::Scan(m.dir), now, false}).package;
    Known& k = i->second;
    if (now - k.at > 5000 && !k.looking) {
        k.looking = true;
        Background([dir = m.dir, old = k.package->hash] {
            auto p = share::Scan(dir);
            OnGameThread([=] {
                known[dir] = {p, GetTickCount64(), false};
                if (g_host.running && (!p || p->hash != old)) UpdateInfo();
            });
        });
    }
    return k.package;
}

static std::string Number(double v) {
    char b[32];
    snprintf(b, sizeof b, "%.6g", v);
    return b;
}

static Client* FindClient(int id) {
    for (auto& c : g_clients)
        if (c.id == id && !c.left) return &c;
    return nullptr;
}

static Client* ByController(void* pc) {
    for (auto& c : g_clients)
        if (pc && c.controller == pc && !c.left) return &c;
    return nullptr;
}

static int Online() {
    return int(std::count_if(g_clients.begin(), g_clients.end(), [](auto& c) { return !c.left; }));
}

static void UpdateInfo() {
    std::vector<std::shared_ptr<share::Package>> offer;
    net::Info i;
    i.name = g_host.name;
    i.map = Utf8(g_host.title);
    for (auto& n : g_notes)
        if (net::GoodNote(n.first) && i.notes.size() < net::kMostNotes) i.notes.push_back(n);
    i.build = std::to_string(kGameBuild);
    i.max = g_host.max;
    i.round = g_host.round;
    i.players = std::max(Dedicated() ? 0 : 1, Online());
    i.steam = true;
    i.open = g_host.open;
    i.password = !g_host.password.empty();
    i.about = Utf8(Ini(MainIni(), L"LocalServer", L"About"));
    for (auto& m : g_mods)
        if (Listed(m)) {
            net::ModInfo x{Utf8(m.id), Utf8(m.name), Utf8(m.version), Utf8(m.url), {}};
            if (auto p = PackageOf(m)) {
                x.hash = p->hash;
                x.size = p->bytes;
                offer.push_back(std::move(p));
            }
            if (m.side == Mod::Both)
                for (auto& s : m.settings) x.settings.push_back({Utf8(s.key), Number(s.value)});
            i.mods.push_back(std::move(x));
        }
    g_uploads.Offer(std::move(offer));
    std::lock_guard l(g_shared);
    g_info = std::move(i);
    g_inside.clear();
    for (auto& c : g_clients)
        if (!c.left && !c.host) g_inside[c.steam] = c.address;
}

static std::string CheckJoin(const net::Join& j) {  // network thread
    if (j.steam == std::to_string(steam::Id()))
        return "Already connected";  // the game drops whoever has the same account, which would be the host
    {
        std::lock_guard l(g_shared);
        if (g_banned.count(j.steam)) return "The host banned you";
        // or somebody with a copy of their ticket could throw them out
        const auto in = g_inside.find(j.steam);
        if (in != g_inside.end() && in->second != j.address && j.address != "steam." + j.steam)
            return "Already connected";
        const auto it = g_cooling.find(j.steam);
        if (it != g_cooling.end() && GetTickCount64() < it->second) return "The host kicked you. Try again in a minute";
    }
    if (j.steam.size() != 17 ||
        !steam::Begin(j.ticket, strtoull(j.steam.c_str(), nullptr, 10), [] { return !g_server.Running(); }))
        return "Steam could not confirm who you are";
    return {};
}

// a line of chat from nobody, which no player can write. extra.inl takes it out again on the other side
static void Tell(int id, const std::wstring& text) {
    for (auto& c : g_clients) {
        if (c.left || (id && c.id != id)) continue;
        if (c.host) {
            chat::Print(text);
            continue;
        }
        void* comp = c.controller ? At<void*>(c.controller, off::ChatComponent) : nullptr;
        if (!comp || At<void**>(comp, 0) != reinterpret_cast<void**>(Base() + off::SendChat.vtable)) continue;
        const FTextValue t(text.starts_with(L'\x01') ? text : bridge::kNotice + text);
        Slot<void (*)(void*, void*, const FTextValue*, uint64_t, float)>(comp, off::VtClientChat)(
            comp, nullptr, &t, At<uint64_t>(Base(), off::ChatTag), 1.f);
    }
}

static bool KickClient(int id, const std::wstring& reason, bool ban) {
    Client* c = FindClient(id);
    if (!c || c->host || !c->controller) return false;
    Log("%s %s", ban ? "banned" : "kicked", c->steam.c_str());
    {
        std::lock_guard l(g_shared);
        g_cooling[c->steam] = GetTickCount64() + 60000;
        if (ban) g_banned.insert(c->steam);
    }
    if (ban) {
        std::ofstream f(HostFile(L"bans.txt"), std::ios::app);
        f << c->steam << " " << net::Clean(Utf8(c->name), 32) << "\n";
    }
    uint64_t name = 0;
    Game<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&name, "ClientReturnToMainMenuWithTextReason", 1);
    void* pc = c->controller;
    void* f = Game<void* (*)(void*, uint64_t)>(off::FindFunction)(pc, name);
    if (!f) return false;
    FTextValue t(reason);
    Slot<void (*)(void*, void*, void*)>(pc, off::VtProcessEvent)(pc, f, &t);
    c->token.clear();
    c->kicked = GetTickCount64();
    return true;
}

static void CallOn(void* o, const char* function) {
    uint64_t name = 0;
    Game<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&name, function, 1);
    if (void* f = Game<void* (*)(void*, uint64_t)>(off::FindFunction)(o, name))
        Slot<void (*)(void*, void*, void*)>(o, off::VtProcessEvent)(o, f, nullptr);
}

// asks their game to leave, so they read why. whoever stays loses the controller, and the connection with it
static void Evict() {
    std::vector<void*> out;
    for (auto& c : g_clients)
        if (c.kicked && !c.left && !c.host && GetTickCount64() - c.kicked > 3000) {
            c.kicked = GetTickCount64();
            if (void* pc = c.controller) {
                Log("%s did not leave: closing the connection", c.steam.c_str());
                out.push_back(pc);
            }
        }
    for (void* pc : out) CallOn(pc, "K2_DestroyActor");
}

// for passes nobody showed up with
static void EndSessionOf(const std::string& id) {
    if (std::none_of(g_clients.begin(), g_clients.end(), [&](auto& c) { return c.steam == id && c.left <= 1; }))
        steam::End(strtoull(id.c_str(), nullptr, 10));
}

void steam::SteamAnswer(uint64_t id, int response) {
    if (!response) return;
    const std::string s = std::to_string(id);
    for (auto& c : g_clients)
        if (!c.left && !c.host && c.steam == s) {
            Log("steam refused %s (%d)", s.c_str(), response);
            KickClient(c.id, L"Steam could not confirm that you own the game", false);
            return;
        }
}

// (game mode, options, address, id, error)
using PreLoginFn = void (*)(void*, const FString*, const FString*, const void*, FString*);
using LoginFn = void* (*)(void*, void*, int, const FString*, const FString*, const void*, FString*);
using PostLoginFn = void (*)(void*, void*);

static std::string Token(const FString* options) {
    const std::wstring o = FromF(options);
    const size_t at = o.find(L"uctoken=");
    std::string r;
    if (at != std::wstring::npos)
        for (size_t i = at + 8;
             i < o.size() && r.size() < 32 && ((o[i] >= L'0' && o[i] <= L'9') || (o[i] >= L'a' && o[i] <= L'f')); ++i)
            r += char(o[i]);
    return r;
}

static bool Admit(const FString* options, FString* error) {
    const std::string token = Token(options);
    auto refuse = [&](const wchar_t* why) {
        Log("refused somebody: %s", Narrow(why).c_str());
        SetF(error, why);
    };
    if (!g_host.running) {
        refuse(L"This game is private");
        return false;
    }
    if (token.size() != 32) {
        refuse(L"Join with the SERVERS page of NMRiH2: Unchained");
        return false;
    }
    for (auto& c : g_clients)
        if (c.token == token && c.left == 1) return true;
    if (const auto p = g_server.Use(token)) {
        if (steam::Said(strtoull(p->steam.c_str(), nullptr, 10)).value_or(0)) {
            EndSessionOf(p->steam);
            refuse(L"Steam could not confirm who you are");
            return false;
        }
        std::erase_if(g_clients, [&](auto& c) { return !c.host && c.steam == p->steam && c.left; });
        Client c;
        c.id = g_nextClient++;
        c.name = Wide(p->name);
        c.steam = p->steam;
        c.token = token;
        c.responder = p->responder;
        c.address = p->address;
        // a server you joined can show your ticket around. steam's network proves who is there, so only that makes an
        // admin
        c.admin = ReadIds(L"admins.txt").count(p->steam) != 0;
        if (c.admin && p->address != "steam." + p->steam) {
            c.admin = false;
            Log("%s is no admin this time: they joined by address", p->steam.c_str());
        }
        c.left = 1;
        c.since = GetTickCount64();
        g_clients.push_back(std::move(c));
        return true;
    }
    refuse(L"Your pass has run out. Join again from the SERVERS page");
    return false;
}

template <int N>
static PreLoginFn oPreLogin;
template <int N>
static LoginFn oLogin;
template <int N>
static PostLoginFn oPostLogin;
template <int N>
static PostLoginFn oLogout;

template <int N>
static void hkPreLogin(void* gm, const FString* o, const FString* a, const void* u, FString* e) {
    if (Admit(o, e)) oPreLogin<N>(gm, o, a, u, e);
}

namespace native {
static void OpenLayers();
}

template <int N>
static void* hkLogin(void* gm, void* player, int role, const FString* portal, const FString* o, const void* u,
                     FString* e) {
    const std::string t = Token(o);
    if (t.empty() && !Dedicated()) native::OpenLayers();  // before the game picks one for the host
    void* pc = oLogin<N>(gm, player, role, portal, o, u, e);
    if (pc && t.size() == 32)
        for (auto& c : g_clients)
            if (c.token == t) c.controller = pc;
    return pc;
}

// a shared pointer of the engine: the thing and its counters
struct SharedId {
    void* id;
    void* count;
};

static SharedId g_arrivingId;
static SharedId g_hostId;  // we keep it alive, see hkPostLogin
using LocalPlayerIdFn = SharedId* (*)(void*, SharedId*, int, uint64_t);
static LocalPlayerIdFn oLocalPlayerId;

// the game files every account under the player at this pc. fine on dedicated servers, here everybody would get the
// skills of whoever joined last
static SharedId* hkLocalPlayerId(void* self, SharedId* out, int user, uint64_t system) {
    if (!g_arrivingId.id || guard::g_arriving <= 0) return oLocalPlayerId(self, out, user, system);
    *out = g_arrivingId;
    if (out->count) InterlockedIncrement(reinterpret_cast<volatile LONG*>(static_cast<char*>(out->count) + 8));
    return out;
}

// no login on this pc, no account. guard.h answers for them anyway, so the host's will do
using LoginAccountFn = void* (*)(void*, void*, const void*);
static LoginAccountFn oLoginAccount;

static void* hkLoginAccount(void* self, void* out, const void* id) {
    return oLoginAccount(self, out, guard::g_arriving > 0 && g_hostId.id ? g_hostId.id : id);
}

static SharedId IdOf(void* pc) {
    void* state = pc ? At<void*>(pc, off::PlayerState) : nullptr;
    if (!state || !At<uint8_t>(Base(), off::IdKinds + At<uint8_t>(state, off::StateIdKind))) return {};
    return At<SharedId>(state, off::StateId);
}

// spectators get no character and don't count as players. scripts go on through the host's controller
static void Seat(void* pc) {
    void* const state = g_host.running && pc ? At<void*>(pc, off::PlayerState) : nullptr;
    if (!state) return;
    if (Dedicated()) At<uint8_t>(state, off::StateBits) |= off::StateSpectator | off::StateOnlySpectator;
    g_seat = pc;
}

// a match is lost once nobody is alive or on the way in. the seat never spawns, so the game would wait for it forever
static void SeatIsIn(void* pc) {
    At<uint8_t>(pc, off::ControllerBits) |= off::HasSpawned;
    if (void* const intro = Game<void* (*)(void*)>(off::PlayerFlow)(pc)) At<bool>(intro, off::FlowDone) = true;
}

template <int N>
static void hkPostLogin(void* gm, void* pc) {
    int guest = 0;
    for (auto& c : g_clients)
        if (pc && c.controller == pc && !c.host && c.left) {
            guest = c.id;
            guard::g_save.Welcome(c.id, Utf8(c.name), c.responder);
        }
    guard::g_arriving = guest;
    g_arrivingId = guest ? IdOf(pc) : SharedId{};
    if (!guest)
        if (const SharedId host = IdOf(pc); host.id && host.id != g_hostId.id) {
            g_hostId = host;
            if (host.count) InterlockedIncrement(reinterpret_cast<volatile LONG*>(static_cast<char*>(host.count) + 8));
        }
    if (!guest) Seat(pc);
    oPostLogin<N>(gm, pc);
    if (Dedicated() && pc == g_seat) SeatIsIn(pc);
    guard::g_arriving = -1;
    g_arrivingId = {};
    for (auto& c : g_clients)
        if (pc && c.controller == pc && !c.host && c.left) {
            c.left = 0;
            Log("%s joined: %s", c.steam.c_str(), net::Clean(Utf8(c.name), 48).c_str());
            const int id = c.id;
            for (Mod& m : All()) Send(m, UC_JOIN, id);
            UpdateInfo();
            g_menuDirty = true;
            if (const auto said = steam::Said(strtoull(c.steam.c_str(), nullptr, 10)); said && *said)
                steam::SteamAnswer(strtoull(c.steam.c_str(), nullptr, 10), *said);
            break;
        }
}

static void Gone(Client& c) {
    if (c.left) return;
    const int id = c.id;
    for (Mod& m : All()) Send(m, UC_LEAVE, id);
    steam::End(strtoull(c.steam.c_str(), nullptr, 10));
    c.left = GetTickCount64();
    c.controller = nullptr;
    c.token.clear();
    Log("%s left: %s", c.steam.c_str(), net::Clean(Utf8(c.name), 48).c_str());
    g_menuDirty = true;
}

template <int N>
static void hkLogout(void* gm, void* pc) {
    if (Client* c = ByController(pc); c && !c->host) Gone(*c);
    oLogout<N>(gm, pc);
    UpdateInfo();
}

// every line of chat on the server, whoever wrote it
using ServerSayFn = void (*)(void*, const void*);
static ServerSayFn oServerSay;

static void hkServerSay(void* comp, const void* text) {
    if (Client* c = ByController(At<void*>(comp, off::ComponentOwner))) {
        if (c->kicked) return;
        const std::wstring t = FromF(Game<const FString* (*)(const void*)>(off::TextToString)(text)).substr(0, 4000);
        if (g_shown && !t.empty() && t[0] != 1) Log("%s: %s", Utf8(c->name).c_str(), Utf8(t).c_str());
        const UnchainedSay say{c->id, t.c_str()};
        bool hide = false;
        if (!t.empty())
            for (Mod& m : All())
                if (m.enabled && m.loaded && m.event && m.event(UC_SAY, reinterpret_cast<intptr_t>(&say))) hide = true;
        if (hide) return;
    }
    oServerSay(comp, text);
}

template <int N>
static bool HookModes(const uint32_t* vts, size_t count, uint32_t pre, uint32_t login, uint32_t post, uint32_t out) {
    for (size_t i = 0; i < count; ++i)
        if (!HookSlot(vts[i], off::VtPreLogin, pre, (void*)hkPreLogin<N>, (void**)&oPreLogin<N>) ||
            !HookSlot(vts[i], off::VtLogin, login, (void*)hkLogin<N>, (void**)&oLogin<N>) ||
            !HookSlot(vts[i], off::VtPostLogin, post, (void*)hkPostLogin<N>, (void**)&oPostLogin<N>) ||
            !HookSlot(vts[i], off::VtLogout, out, (void*)hkLogout<N>, (void**)&oLogout<N>))
            return false;
    return true;
}

// heals, throws and shoves happen in the first person animation. the game only runs that one for others on a real
// dedicated server, which we are not
static void KeepArms() {
    for (auto& c : g_clients) {
        void* const body = c.host || !c.controller ? nullptr : At<void*>(c.controller, off::ControllerCharacter);
        if (!body || At<char*>(body, 0) != Base() + off::CharVt) continue;
        void* const arms = At<void*>(body, off::Mesh1P);
        if (At<uint8_t>(arms, off::AnimTickOption) != 4) continue;
        Slot<void (*)(void*, bool)>(arms, off::VtTickEnabled)(arms, true);
        At<uint8_t>(arms, off::AnimTickOption) = 2;
    }
}

static void (*oEngineTick)(void*, float, bool);

static void hkEngineTick(void* engine, float dt, bool idle) {
    if (g_host.running) KeepArms();
    oEngineTick(engine, dt, idle);
}

using LoadMapFn = bool (*)(void*, void*, void*, void*, void*);
static LoadMapFn oLoadMap;

static bool hkLoadMap(void* engine, void* context, void* url, void* pending, void* error) {
    g_player = g_playerMove = g_seat = nullptr;
    for (Mod& m : All()) Send(m, UC_LEVEL);
    return oLoadMap(engine, context, url, pending, error);
}

using LoadPackageFn = int (*)(void*, const uint64_t*, uint64_t, void*, uint32_t, int, int, void*, uint32_t);
static LoadPackageFn oLoadPackage;

// power plant wants spawners nobody shipped. the game looks for them by loading the map again on top of the one in
// play, then trips over whatever died meanwhile. not found is a fine answer too
static int hkLoadPackage(void* self, const uint64_t* path, uint64_t as, void* done, uint32_t flags, int pie,
                         int priority, void* context, uint32_t load) {
    void* const w = GetCurrentThreadId() == g_gameThread ? World() : nullptr;
    void* const map = w ? At<void*>(w, off::ObjectOuter) : nullptr;
    if (!map || *path != At<uint64_t>(map, off::ObjectName) || (as && as != *path))
        return oLoadPackage(self, path, as, done, flags, pie, priority, context, load);
    static const uint64_t missing = [] {
        uint64_t n = 0;
        Game<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&n, "/Game/Missing", 1);
        return n;
    }();
    const uint64_t nowhere[] = {missing, path[1]};
    return oLoadPackage(self, nowhere, 0, done, flags, pie, priority, context, load);
}

static std::wstring NextMap();
static void (*oLeaveMap)(void*);

// the game would send everybody home and close. loading a level gets here too
static void hkLeaveMap(void* gm) {
    void* const match = World() ? At<void*>(World(), off::WorldMatch) : nullptr;
    const bool over = match && At<float>(match, off::MatchTimeLeft) <= 0 &&
                      At<uint64_t>(gm, off::ModeState) == At<uint64_t>(Base(), off::WaitingPostMatch);
    static bool busy;
    if (busy || !over || (!g_host.running && g_host.next.empty())) {
        oLeaveMap(gm);
        return;
    }
    busy = true;
    if (!OpenMap(NextMap())) oLeaveMap(gm);
    busy = false;
}

// the players wait behind a loading screen and come along, instead of getting dropped
static bool ServerTravel(std::wstring url) {
    void* const w = World();
    void* const gm = w ? At<void*>(w, off::WorldMode) : nullptr;
    if (!g_host.running || !gm || AtTitle() || AtIntro() || At<int>(w, off::WorldNextUrl + 8) > 1) return false;
    At<uint8_t>(gm, off::ModeBits) &= ~off::ModeSeamless;  // crashes the game, on both ends
    const FString f{url.data(), int(url.size()) + 1, int(url.size()) + 1};
    return Game<bool (*)(void*, const FString*, bool, bool)>(off::ServerTravel)(w, &f, true, false);
}

static bool g_canHost;

static void InstallCommunity() {
    const auto &s = off::ServerChat, &id = off::LocalPlayerId, &login = off::LoginAccount, &tick = off::EngineTick,
               &load = off::LoadMap;
    g_canHost = HookModes<0>(off::GameModesA, std::size(off::GameModesA), off::PreLoginA, off::LoginA, off::PostLoginA,
                             off::LogoutA) &&
                HookModes<2>(off::GameModesC, std::size(off::GameModesC), off::PreLoginA, off::LoginA, off::PostLoginA,
                             off::LogoutC) &&
                HookModes<1>(off::GameModesB, std::size(off::GameModesB), off::PreLoginB, off::LoginB, off::PostLoginB,
                             off::LogoutB) &&
                HookSlot(s.vtable, s.offset, s.expected, (void*)hkServerSay, (void**)&oServerSay) &&
                HookSlot(id.vtable, id.offset, id.expected, (void*)hkLocalPlayerId, (void**)&oLocalPlayerId) &&
                HookSlot(login.vtable, login.offset, login.expected, (void*)hkLoginAccount, (void**)&oLoginAccount) &&
                HookSlot(tick.vtable, tick.offset, tick.expected, (void*)hkEngineTick, (void**)&oEngineTick) &&
                HookSlot(load.vtable, load.offset, load.expected, (void*)hkLoadMap, (void**)&oLoadMap);
    for (const uint32_t vt : off::GameModesA)
        g_canHost = g_canHost && HookSlot(vt, off::VtLeaveMap, off::LeaveMap, (void*)hkLeaveMap, (void**)&oLeaveMap);
    for (const uint32_t vt : off::GameModesC)
        g_canHost = g_canHost && HookSlot(vt, off::VtLeaveMap, off::LeaveMap, (void*)hkLeaveMap, (void**)&oLeaveMap);
    if (!g_canHost) Log("hosting for others is unavailable: game code is not as expected");
    const auto& pkg = off::LoadPackage;
    HookSlot(pkg.vtable, pkg.offset, pkg.expected, (void*)hkLoadPackage, (void**)&oLoadPackage);
    g_server.info = [] {
        std::lock_guard l(g_shared);
        return g_info;
    };
    g_server.check = CheckJoin;
    g_server.alive = [] { return GetTickCount64() - g_beat < 15000; };
    g_server.files = [](SOCKET s, const std::string& hash, const std::string& from, const std::function<bool()>& stop) {
        if (from.starts_with("steam.")) {
            std::lock_guard l(g_shared);
            if (g_banned.count(from.substr(6))) return;
        }
        g_uploads.Serve(s, hash, stop);
    };
    p2p::g_find = [](const char* n) { return steam::Fn<void*>(n); };
    g_server.who = [](int port) { return g_tunnel.Who(port); };
    g_tunnel.info = g_server.info;
    g_tunnel.log = [](const char* s) { Log("%s", s); };
    g_tunnel.allow = [](uint64_t id) {
        std::lock_guard l(g_shared);
        return !g_banned.count(std::to_string(id));
    };
}

struct SyncRow {
    std::wstring name, detail, right, id, thumb;
    bool bad = false;
};

struct Plan {
    std::vector<std::wstring> missing, on, off;
    int values = 0;
    std::vector<SyncRow> get, enable, disable, change, core; /* core: c++ mods, which nobody sends */
    std::vector<net::ModInfo> fetch;
    uint64_t bytes = 0;

    bool Any() const { return !fetch.empty() || !on.empty() || !off.empty() || values; }
};

struct Known {
    net::Address a;
    bool saved = false, busy = false, ok = false, part = false, direct = false;
    net::Info info;
    std::string error, name;  // name: what it was called last time, for when it's off
};

static struct {
    Plan plan;
    bool syncing = false;
    std::vector<std::pair<std::wstring, std::wstring>> maps;
    ui::State s;
    net::Info chosen;
    int job = 0;
    std::vector<Known> known;
    ULONGLONG refreshed = 0;
    std::function<void()> yes;
    std::shared_ptr<share::Progress> down;
} g_ui;

static void HostSelf() {
    void* pc = g_player ? At<void*>(g_player, off::PawnController) : nullptr;
    if (!pc || At<uint8_t>(g_player, off::LocalRole) != 3) return;
    for (auto& c : g_clients)
        if (c.host) {
            c.controller = pc;
            return;
        }
    Client c;
    c.id = 1;
    c.name = Wide(steam::Name());
    c.steam = std::to_string(steam::Id());
    c.controller = pc;
    c.host = c.admin = true;
    g_clients.insert(g_clients.begin(), std::move(c));
    for (Mod& m : All()) Send(m, UC_JOIN, 1);
    UpdateInfo();
    g_menuDirty = true;
}

static void StopHosting() {
    if (g_host.running) Log("server closed");
    g_tunnel.Close();
    g_server.Stop();
    for (auto& c : g_clients)
        if (!c.host) Gone(c);
    g_clients.clear();
    g_host.running = false;
    g_host.next.clear();
    g_menuDirty = true;
}

static bool StartHosting(std::wstring& why) {
    if (!g_canHost) {
        why = L"Unsupported game version";
        return false;
    }
    if (!steam::Id()) {
        why = L"Steam is not running";
        return false;
    }
    UpdateInfo();
    {
        std::lock_guard l(g_shared);
        g_banned = ReadIds(L"bans.txt");
        g_cooling.clear();
    }
    if (!g_server.Start(7777, g_host.password)) {
        why = L"Port 7777 in use";
        return false;
    }
    g_host.running = true;
    g_host.since = GetTickCount64();
    Log("server open on port 7777");
    if (!g_host.viaSteam)
        Log("Steam networking is off: only by address");
    else if (!g_tunnel.Open(7777, true, g_host.direct))
        Log("Steam networking is not available: only by address");
    return true;
}

static double TimeLimit() { return Num(Ini(MainIni(), L"LocalServer", L"TimeLimit"), 30); }  // minutes

static std::wstring NextMap() {
    if (!g_host.next.empty()) return std::exchange(g_host.next, {});
    const double limit = TimeLimit() * 60000;
    std::vector<std::wstring> others;
    for (auto& m : g_ui.maps)
        if (m.second != g_host.map) others.push_back(m.second);
    if (limit <= 0 || double(GetTickCount64() - g_host.since) < limit || others.empty()) return g_host.map;
    return others[std::random_device{}() % others.size()];
}

// whoever doesn't make it along comes back by themselves (SessionTick)
static void LevelGone(const std::wstring& map) {
    ++g_host.round;
    for (auto& c : g_clients) {
        if (c.host || c.left > 1) continue;
        if (c.kicked) {
            Gone(c);
            continue;
        }
        if (!c.left)
            for (Mod& m : All()) Send(m, UC_LEAVE, c.id);
        c.left = 1;  // same pass, new controller
        c.since = GetTickCount64();
        c.controller = nullptr;
    }
    std::erase_if(g_clients, [](auto& c) { return c.host; });
    if (g_host.map != map) g_host.since = GetTickCount64();
    g_host.map = map;
    g_host.title = map.substr(map.rfind(L'/') + 1);
    for (auto& m : g_ui.maps)
        if (m.second == map) g_host.title = m.first;
    if (g_host.running) UpdateInfo();
}

// steam is about to go, and our threads have to be done with it first
void WINAPI steam::hkShutdown() {
    auto f = steam::Fn<void (*)()>("SteamAPI_Shutdown");
    g_tunnel.Stop();
    g_server.Stop();
    for (Mod& m : All()) Send(m, UC_CLOSE);
    guard::g_save.Leave();
    p2p::Off();
    Log("Steam closes");
    if (f) f();
}

static void ApiClients(void*, void* context, void (*each)(void*, const UnchainedClient*)) {
    for (auto& c : g_clients)
        if (!c.left) {
            const UnchainedClient x{c.id,
                                    c.name.c_str(),
                                    c.steam.c_str(),
                                    c.controller,
                                    c.controller ? At<void*>(c.controller, off::ControllerCharacter) : nullptr,
                                    c.host,
                                    c.admin};
            each(context, &x);
        }
}

static bool ApiNextMap(void*, const char* path) {
    if (g_map.empty()) return false;
    g_host.next = Wide(path);
    return true;
}

static void ApiTell(void*, int client, const wchar_t* text) { Tell(client, text); }

static bool ApiKick(void*, int client, const wchar_t* reason, bool ban) { return KickClient(client, reason, ban); }
