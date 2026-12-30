// without arguments the code below plays steam. "test_steamnet <steam_api64.dll>" uses the real one, which must run
// and have somebody signed in. there this pc connects to itself
#include "../core/steamnet.h"
#include <cstdio>
using namespace p2p;
static int fails;

static void Check(bool ok, const char* w) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", w);
    fails += !ok;
}

namespace fake {
struct End {
    uint32_t other = 0;
    std::deque<Message*> in;
    Status st{};
    bool listen = false;
};

static std::recursive_mutex m;
static std::map<uint32_t, End> ends;
static std::vector<Changed> events;
static void (*callback)(Changed*);
static uint32_t next = 1;
static bool listening;
static uint64_t me = 76561198000000001, claims = me;
static int listenWay = -1, joinWay = -1, drop = 0;
static bool relayed = true;
static std::map<uint64_t, std::map<std::string, std::string>> lobbies;
static int lobbyType;
using G = std::lock_guard<std::recursive_mutex>;

static void* It() { return &m; }

static uint64_t MyId(void*) { return me; }

static void Options(int n, const Option* o, int& way) {
    for (int i = 0; i < n; ++i) {
        if (o[i].what == 201) callback = reinterpret_cast<void (*)(Changed*)>(o[i].v.p);
        if (o[i].what == 104) way = o[i].v.i;
    }
}

static void Tell(uint32_t h, int state) {
    End& e = ends[h];
    Changed c{};
    c.handle = h;
    c.old = e.st.state;
    e.st.state = state;
    c.info = e.st;
    events.push_back(c);
}

static uint32_t Listen(void*, int, int n, const Option* o) {
    G g(m);
    Options(n, o, listenWay);
    listening = true;
    return 77;
}

static bool Unlisten(void*, uint32_t) {
    G g(m);
    listening = false;
    return true;
}

static uint32_t ConnectTo(void*, const Identity* who, int, int n, const Option* o) {
    G g(m);
    Options(n, o, joinWay);
    const uint32_t a = next++, b = next++;
    ends[a].st.who = *who;
    ends[a].other = b;
    Tell(a, 1);
    if (who->id != me || !listening) {
        Tell(a, 5);
        return a;
    }
    End& e = ends[b];
    e.other = a;
    e.st.who.type = 16;
    e.st.who.id = claims;
    e.st.listen = 77;
    Tell(b, 1);
    return a;
}

static int Accept(void*, uint32_t h) {
    G g(m);
    Tell(h, 3);
    Tell(ends[h].other, 3);
    return 1;
}

static bool Close(void*, uint32_t h, int, const char*, bool) {
    G g(m);
    const auto i = ends.find(h);
    if (i == ends.end()) return false;
    const uint32_t o = i->second.other;
    ends.erase(i);
    if (ends.count(o)) Tell(o, 4);
    return true;
}

static bool About(void*, uint32_t h, Status* s) {
    G g(m);
    if (!ends.count(h)) return false;
    *s = ends[h].st;
    s->flags = relayed ? 16 : 0;
    return true;
}

static int Speed(void*, uint32_t, Quality* q, int, void*) {
    q->ping = 42;
    return 1;
}

static void Release(Message* x) {
    free(x->data);
    delete x;
}

static int SendTo(void*, uint32_t h, const void* d, uint32_t n, int flags, int64_t*) {
    G g(m);
    if (!ends.count(h) || !ends.count(ends[h].other)) return 3;
    if (!(flags & 8) && drop && rand() % 100 < drop) return 1;
    auto* x = new Message{};
    x->data = malloc(n + 1);
    memcpy(x->data, d, n);
    x->size = int(n);
    ends[ends[h].other].in.push_back(x);
    return 1;
}

static int Get(void*, uint32_t h, Message** out, int most) {
    G g(m);
    if (!ends.count(h)) return 0;
    auto& q = ends[h].in;
    int n = 0;
    while (n < most && !q.empty()) {
        out[n++] = q.front();
        q.pop_front();
    }
    return n;
}

static void Run(void*) {
    std::vector<Changed> e;
    {
        G g(m);
        e.swap(events);
    }
    for (auto& c : e)
        if (callback) callback(&c);
}

static bool Done(void*, uint64_t, bool* f) {
    *f = false;
    return true;
}

static bool Result(void*, uint64_t call, void* out, int size, int kind, bool* f) {
    G g(m);
    *f = false;
    if (kind == 513 && size == 16) {
        static_cast<int32_t*>(out)[0] = 1;
        static_cast<uint64_t*>(out)[1] = call;
        return true;
    }
    if (kind == 510 && size == 4) {
        *static_cast<uint32_t*>(out) = uint32_t(lobbies.size());
        return true;
    }
    return false;
}

static uint64_t Make(void*, int type, int) {
    G g(m);
    lobbyType = type;
    lobbies[1000 + next];
    return 1000 + next++;
}

static void Leave(void*, uint64_t l) {
    G g(m);
    lobbies.erase(l);
}

static uint64_t Owner(void*, uint64_t) { return me; }

static bool Set(void*, uint64_t l, const char* k, const char* v) {
    G g(m);
    size_t all = strlen(v);
    for (auto& [a, b] : lobbies[l])
        if (a != k) all += a.size() + b.size();
    if (all > 8192) return false;
    lobbies[l][k] = v;
    return true;
}

static uint64_t Ask(void*) { return 5; }

static uint64_t At(void*, int i) {
    G g(m);
    return std::next(lobbies.begin(), i)->first;
}

static const char* Value(void*, uint64_t l, const char* k) {
    G g(m);
    return lobbies[l][k].c_str();
}

static void* Find(const char* n) {
    static const std::map<std::string, void*> f{
        {"SteamAPI_SteamNetworkingSockets_SteamAPI_v012", (void*)It},
        {"SteamAPI_SteamMatchmaking_v009", (void*)It},
        {"SteamAPI_SteamUser_v021", (void*)It},
        {"SteamAPI_SteamUtils_v010", (void*)It},
        {"SteamAPI_ISteamUser_GetSteamID", (void*)MyId},
        {"SteamAPI_ISteamNetworkingSockets_CreateListenSocketP2P", (void*)Listen},
        {"SteamAPI_ISteamNetworkingSockets_CloseListenSocket", (void*)Unlisten},
        {"SteamAPI_ISteamNetworkingSockets_ConnectP2P", (void*)ConnectTo},
        {"SteamAPI_ISteamNetworkingSockets_AcceptConnection", (void*)Accept},
        {"SteamAPI_ISteamNetworkingSockets_CloseConnection", (void*)Close},
        {"SteamAPI_ISteamNetworkingSockets_GetConnectionInfo", (void*)About},
        {"SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus", (void*)Speed},
        {"SteamAPI_ISteamNetworkingSockets_SendMessageToConnection", (void*)SendTo},
        {"SteamAPI_ISteamNetworkingSockets_ReceiveMessagesOnConnection", (void*)Get},
        {"SteamAPI_SteamNetworkingMessage_t_Release", (void*)Release},
        {"SteamAPI_ISteamNetworkingSockets_RunCallbacks", (void*)Run},
        {"SteamAPI_ISteamUtils_IsAPICallCompleted", (void*)Done},
        {"SteamAPI_ISteamUtils_GetAPICallResult", (void*)Result},
        {"SteamAPI_ISteamMatchmaking_CreateLobby", (void*)Make},
        {"SteamAPI_ISteamMatchmaking_LeaveLobby", (void*)Leave},
        {"SteamAPI_ISteamMatchmaking_GetLobbyOwner", (void*)Owner},
        {"SteamAPI_ISteamMatchmaking_SetLobbyData", (void*)Set},
        {"SteamAPI_ISteamMatchmaking_GetLobbyData", (void*)Value},
        {"SteamAPI_ISteamMatchmaking_RequestLobbyList", (void*)Ask},
        {"SteamAPI_ISteamMatchmaking_GetLobbyByIndex", (void*)At}};
    const auto i = f.find(n);
    return i == f.end() ? nullptr : i->second;
}
}

static HMODULE g_dll;

static void* Real(const char* n) { return reinterpret_cast<void*>(GetProcAddress(g_dll, n)); }

static Socket Bound(int port) {
    Socket s(socket(AF_INET, SOCK_DGRAM, 0));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(u_short(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s.s, reinterpret_cast<sockaddr*>(&a), sizeof a)) return {};
    return s;
}

static sockaddr_in To(int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(u_short(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    net::Init();
    const bool real = argc > 1;
    std::atomic<bool> stop{false};
    std::thread frames;
    if (real) {
        SetEnvironmentVariableA("SteamAppId", "292000");
        SetEnvironmentVariableA("SteamGameId", "292000");
        g_dll = LoadLibraryA(argv[1]);
        g_find = Real;
        if (!g_dll || !Call<bool>("SteamAPI_Init", false)) {
            printf("Steam is not there\n");
            return 2;
        }
        frames = std::thread([&] {
            while (!stop) {
                if (auto f = Real("SteamAPI_RunCallbacks")) reinterpret_cast<void (*)()>(f)();
                Sleep(16);
            }
        });  // as the game does
        Call<int>("SteamAPI_ISteamNetworkingUtils_SetDebugOutputFunction", 0, Utils(), 4,
                  reinterpret_cast<void*>(+[](int, const char* x) { printf("     > %s\n", x); }));
        Warm();
        int s = 0;
        const ULONGLONG t0 = GetTickCount64();
        while (GetTickCount64() - t0 < 20000 && (s = Call<int>("SteamAPI_ISteamNetworkingUtils_GetRelayNetworkStatus",
                                                               0, Utils(), static_cast<void*>(nullptr))) != 100)
            Sleep(50);
        printf("     relay network: %d after %llu ms\n", s, GetTickCount64() - t0);
    } else
        g_find = fake::Find;
    g_tag = "test";
    const uint64_t me = Me();
    Check(me != 0, "we know who we are");
    Check(Id(Host(me)) == me && !Id("steam.1") && !Id("steam.7656119800000000x") && !Id("1.2.3.4") &&
              ParseAddress(Host(me)),
          "a Steam server has an address");

    const int port = 38801;
    Info i;
    i.name = "Tunnel test";
    i.map = "Pottsville";
    i.build = "1";
    i.players = 2;
    i.max = 8;
    i.steam = i.password = true;
    for (int k = 0; k < 60; ++k)
        i.mods.push_back(
            {"mod" + std::to_string(k),
             "Mod \xC3\xB1 " + std::to_string(k),
             "1.0",
             "",
             {{"a", "1"}, {"b", std::string(30, 'x')}, {"c", std::string(30, 'y')}, {"d", std::string(30, 'z')}}});
    Server server;
    std::string from;
    server.info = [&] { return i; };
    server.check = [&](const Join& j) {
        from = j.address;
        return std::string();
    };
    std::atomic<bool> allowed{true};
    Tunnel t;
    t.info = [&] {
        Info x = i;
        x.password = true;
        return x;
    };
    t.allow = [&](uint64_t) { return bool(allowed); };
    std::mutex logs;
    std::vector<std::string> lines;
    t.log = [&](const char* s) {
        std::lock_guard l(logs);
        lines.push_back(s);
        printf("     %s\n", s);
    };
    server.who = [&](int p) { return t.Who(p); };
    Check(server.Start(port, "pw", false), "the server starts");
    Socket game = Bound(port);
    std::atomic<int> sources{0};
    std::thread echo([&] {
        std::set<int> seen;
        while (!stop) {
            if (!Wait(game.s, false, GetTickCount64() + 50)) continue;
            char b[4096];
            sockaddr_in a{};
            int n = sizeof a;
            const int k = recvfrom(game.s, b, sizeof b, 0, reinterpret_cast<sockaddr*>(&a), &n);
            if (k > 0) {
                seen.insert(a.sin_port);
                sources = int(seen.size());
                sendto(game.s, b, k, 0, reinterpret_cast<sockaddr*>(&a), n);
            }
        }
    });
    if (!real) {
        const ULONGLONG t0 = GetTickCount64();
        Check(t.Reach(me + 5) == 0 && GetTickCount64() - t0 < 3000, "a server that is not there");
    }
    Check(t.Open(port, true), "it opens on Steam");
    for (int k = 0; k < (real ? 1200 : 100) && !t.Listed(); ++k) Sleep(20);
    Check(t.Listed(), "and is listed");
    if (real) {
        auto* l = Lobbies();

        struct {
            uint32_t n;
        } n{};

        Sleep(1500);
        Call<int>("SteamAPI_ISteamMatchmaking_AddRequestLobbyListStringFilter", 0, l, "unchained", "test", 0);
        Call<int>("SteamAPI_ISteamMatchmaking_AddRequestLobbyListDistanceFilter", 0, l, 3);
        const uint64_t c = Call<uint64_t>("SteamAPI_ISteamMatchmaking_RequestLobbyList", 0, l);
        int a;
        const ULONGLONG t0 = GetTickCount64();
        while (!(a = Answer(c, 510, n)) && GetTickCount64() - t0 < 10000) Sleep(20);
        printf("     search: %d, %u found, %llu ms\n", a, n.n, GetTickCount64() - t0);
        Check(a == 1 && n.n >= 1, "searching finds it");
        Check(p2p::List().empty(), "our own server is left out");
    } else {
        Check(fake::lobbyType == 3, "beside the game's own lobby");
        Check(p2p::List().empty(), "our own server is left out");
        fake::me += 1;
        auto f = p2p::List();
        fake::me -= 1;
        Check(f.size() == 1 && f[0].id == me && f[0].info.password && !f[0].direct, "others see it");
        if (!f.empty()) {
            Check(f[0].part && f[0].info.mods.size() > 40 && f[0].info.name == i.name,
                  "a long mod list is shortened to what Steam holds");
        }
        {
            Info few = i;
            few.mods.resize(5);
            bool part = true;
            Rows r;
            Info x, y;
            std::string e;
            Read(Write(few), x, e);
            Check(Unpack(Brief(few, part), r) && Read(r, y, e) && !part && Pack(Write(x)) == Pack(Write(y)),
                  "a normal one fits whole");
        }
        {
            fake::G g(fake::m);
            fake::lobbies[1]["host"] = "nonsense";
            fake::lobbies[2] = {{"host", "76561198000000777"}, {"info", "junk\\"}};
            fake::lobbies[3] = {{"host", "76561198000000778"},
                                {"info", "server\t3\tEvil\\nname\tm\t1\t2\t0\t1\t1\t\nmod\t../x\tX\t1\t\n"}};
        }
        fake::me += 1;
        f = p2p::List();
        fake::me -= 1;
        Check(f.size() == 2 && f[0].info.name == "Evil name" && f[0].info.mods.empty(),
              "what strangers write is checked");
        {
            fake::G g(fake::m);
            fake::lobbies[4] = fake::lobbies[3];
        }
        fake::me += 1;
        f = p2p::List();
        fake::me -= 1;
        Check(f.size() == 2 && f[0].part, "with two entries for one server, only it can say which is true");
        {
            fake::G g(fake::m);
            fake::lobbies.erase(1);
            fake::lobbies.erase(2);
            fake::lobbies.erase(3);
            fake::lobbies.erase(4);
        }
    }
    const ULONGLONG t1 = GetTickCount64();
    const int at = t.Reach(me);
    printf("     reached in %llu ms\n", GetTickCount64() - t1);
    Check(at > 0, "the server is reached");
    if (!real) Check(!fake::listenWay && !fake::joinWay, "only through relays, so addresses stay hidden");
    Check(t.Reach(me) == at, "asking twice gives the same way");
    if (at) {
        Info got;
        std::string e;
        Join j;
        j.steam = std::to_string(me);
        j.name = "Bob";
        j.ticket = "ab";
        for (auto& m : i.mods) j.mods.push_back({m.id, m.version});
        {
            Client c;
            Check(c.Ask("127.0.0.1", at, got, e) && got.mods.size() == 60, "the info port answers");
            const std::string pass = c.Enter(got, "pw", j, e);
            Check(pass.size() == 32 && from == Host(me), "a pass, for the account Steam vouches for");
            if (pass.empty()) printf("     %s\n", e.c_str());
        }
        {
            Client c;
            Join liar = j;
            liar.steam = "76561198000000999";
            Check(c.Ask("127.0.0.1", at, got, e) && c.Enter(got, "pw", liar, e).empty() && e == "Invalid player",
                  "nobody can claim to be another");
        }
        {
            Client c;
            Check(c.Ask("127.0.0.1", port, got, e) && c.Enter(got, "pw", j, e).size() == 32 && from == "127.0.0.1",
                  "coming straight to the port still works");
        }
        auto play = [&](Socket& s, int n, int gap) {
            std::vector<double> ms;
            LARGE_INTEGER f, a, b;
            QueryPerformanceFrequency(&f);
            const sockaddr_in to = To(at);
            for (int k = 0; k < n; ++k) {
                char p[1200];
                memset(p, k, sizeof p);
                memcpy(p, &k, 4);
                const int size = 40 + k * 37 % 1100;
                QueryPerformanceCounter(&a);
                sendto(s.s, p, size, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
                char r[2048];
                const ULONGLONG until = GetTickCount64() + 400;
                while (Wait(s.s, false, until)) {
                    const int got2 = recv(s.s, r, sizeof r, 0);
                    int id = -1;
                    if (got2 >= 4) memcpy(&id, r, 4);
                    if (id != k) continue;
                    if (got2 == size && !memcmp(r, p, size_t(size))) {
                        QueryPerformanceCounter(&b);
                        ms.push_back(double(b.QuadPart - a.QuadPart) * 1000 / f.QuadPart);
                    }
                    break;
                }
                if (gap) Sleep(gap);
            }
            std::sort(ms.begin(), ms.end());
            return ms;
        };
        Socket s1 = Bound(0);
        auto ms = play(s1, 300, 3);
        printf("     game packets: %zu of 300, there and back median %.2f ms, worst tenth %.2f ms\n", ms.size(),
               ms.empty() ? 0 : ms[ms.size() / 2], ms.empty() ? 0 : ms[ms.size() * 9 / 10]);
        Check(ms.size() >= (real ? 280u : 300u), "the game's packets arrive whole");
        if (!real) Check(!ms.empty() && ms[ms.size() / 2] < 6, "with next to no delay added");
        {
            const int before = sources;
            Socket s2 = Bound(0);
            auto x = play(s2, 20, 0);
            Check(x.size() >= 18 && sources == before + 1, "joining again looks like a new player to the game");
        }
        {
            Socket s3 = Bound(0);
            const sockaddr_in to = To(at);
            static char big[1000];
            for (int k = 0; k < 4000; ++k) {
                sendto(s3.s, big, sizeof big, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
                if (k % 50 == 0) Sleep(1);
            }
            Client c;
            Check(c.Ask("127.0.0.1", at, got, e), "a flood does not stop it");
            Sleep(300);
        }
        if (!real) {
            fake::drop = 30;
            Socket s4 = Bound(0);
            auto x = play(s4, 30, 0);
            fake::drop = 0;
            Check(x.size() > 5 && x.size() < 30, "lost packets stay lost, as the game expects");
            {
                fake::G g(fake::m);
                srand(3);
                for (auto& [h, end] : fake::ends)
                    for (int k = 0; k < 3000; ++k) {
                        const int n = rand() % 40;
                        auto* m = new Message{};
                        m->data = malloc(41);
                        for (int q = 0; q < n; ++q) static_cast<char*>(m->data)[q] = char(q ? rand() % 5 : rand() % 7);
                        m->size = n;
                        end.in.push_back(m);
                    }
            }
            Sleep(500);
            Client c;
            Check(c.Ask("127.0.0.1", at, got, e) || t.Reach(me) > 0, "junk from the other side does no harm");
        }
    }
    t.Close();
    Sleep(real ? 1500 : 300);
    Check(!t.Listed() && t.Peers() == 0, "closing ends it for everybody");
    if (!real) Check(fake::lobbies.empty(), "and takes it off the list");
    if (!real) {
        allowed = false;
        Check(t.Open(port, false), "opens again");
        Sleep(200);
        Check(t.Reach(me) == 0, "who is banned does not get in");
        allowed = true;
        fake::claims = 0;
        Check(t.Reach(me) == 0, "nor somebody Steam does not know");
        fake::claims = me;
        {
            bool all = true;
            for (int k = 0; k < 60; ++k) {
                all &= t.Reach(me) > 0;
                t.Close();
                Sleep(40);
                t.Open(port, false);
                Sleep(40);
            }
            Check(all, "a free port is always found");
        }
        const int again = t.Reach(me);
        Check(again > 0 && !t.Listed(), "others do, unlisted");
        t.Open(port, true, true);
        for (int k = 0; k < 100 && !(fake::listenWay && t.Listed()); ++k) Sleep(50);
        const int slow = t.Reach(me);
        Check(slow > 0 && fake::listenWay == 6 && !fake::joinWay, "a host who allows direct connections");
        fake::me += 1;
        auto f = p2p::List();
        fake::me -= 1;
        Check(f.size() == 1 && f[0].direct, "says so in the list");
        const int fast = t.Reach(me, true);
        Check(fast > 0 && fast != slow && fake::joinWay == 6, "a player who does too gets a new connection");
        Check(t.Reach(me, true) == fast && t.Reach(me) == slow, "and the old one stays as it was");
        Sleep(500);
        const std::string id = "steam: " + std::to_string(me);
        auto said = [&](const std::string& w) {
            std::lock_guard l(logs);
            return std::count(lines.begin(), lines.end(), id + w);
        };
        Check(said(" through a relay, 42 ms") > 0 && !said(" directly, 42 ms"), "the log names the route");
        fake::relayed = false;
        Sleep(500);
        Check(said(" directly, 42 ms") > 0, "and when it changes");
        t.Open(port, true);
        Sleep(300);
        Check(!fake::listenWay, "switching it off takes a new socket");
    }
    const ULONGLONG t2 = GetTickCount64();
    t.Stop();
    server.Stop();
    Check(GetTickCount64() - t2 < 3000, "stops");
    if (!real) {
        std::atomic<int> late{0};
        static std::atomic<int>* count;
        static std::atomic<bool> shut;
        count = &late;
        g_find = [](const char* n) -> void* {
            if (shut) ++*count;
            return fake::Find(n);
        };
        std::vector<std::thread> many;
        for (int k = 0; k < 6; ++k)
            many.emplace_back([] {
                while (!g_off) {
                    p2p::List(200);
                    Me();
                }
            });
        Sleep(200);
        const ULONGLONG t3 = GetTickCount64();
        Off();
        shut = true;
        Check(g_inside == 0 && GetTickCount64() - t3 < 1500, "closing Steam waits until nobody is using it");
        for (int k = 0; k < 50; ++k) {
            p2p::List();
            Sockets();
        }
        for (auto& x : many) x.join();
        Check(!late && !Me() && !t.Reach(me), "and afterwards nothing is asked");
    }
    stop = true;
    echo.join();
    if (frames.joinable()) frames.join();
    if (real) Call<int>("SteamAPI_Shutdown", 0);
    printf("steamnet: %d failures\n", fails);
    return fails != 0;
}
