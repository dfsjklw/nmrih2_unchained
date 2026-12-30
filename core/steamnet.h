// a server is "steam.<id of its host>". a tunnel carries the info port (tcp) and the game (udp) and comes out on this
// pc at both ends, so the game sees an ordinary connection. lobbies are the server list. own thread
#pragma once
#include "net.h"
#include <condition_variable>
#include <deque>
#include <memory>
#include <set>
#pragma comment(lib, "winmm.lib")

namespace p2p {
using namespace net;
inline void* (*g_find)(const char*) = nullptr;  // looks up a function of steam_api64.dll
inline const char* g_tag = "1";                 // this identifies our lobbies

inline std::string Host(uint64_t id) { return "steam." + std::to_string(id); }

inline uint64_t Id(const std::string& host) {
    if (host.size() != 23 || !host.starts_with("steam.") ||
        host.find_first_not_of("0123456789", 6) != std::string::npos)
        return 0;
    return strtoull(host.c_str() + 6, nullptr, 10);
}

#pragma pack(push, 1)

struct Identity {
    int32_t type = 0, size = 0;
    uint64_t id = 0;
    uint8_t rest[120]{};
};

#pragma pack(pop)

struct Status {
    Identity who;
    int64_t user;
    uint32_t listen;
    uint8_t address[18];
    uint16_t pad;
    uint32_t pop, relay;
    int32_t state, reason;
    char debug[128], about[128];
    int32_t flags;
    uint32_t reserved[63];
};

struct Quality {
    int32_t state, ping;
    uint8_t rest[112];
};

struct Changed {
    uint32_t handle;
    Status info;
    int32_t old;
};

struct Message {
    void* data;
    int32_t size;
    uint32_t handle;
    Identity who;
    int64_t user, at, number;
    void *free, *release;
    int32_t channel, flags;
    int64_t mine;
};

struct Option {
    int32_t what, type;

    union {
        int64_t number;
        void* p;
        int32_t i;
    } v;
};

struct Location {
    uint8_t b[512];
};

static_assert(sizeof(Identity) == 136 && sizeof(Status) == 696 && sizeof(Quality) == 120 &&
              offsetof(Status, state) == 176 && offsetof(Changed, info) == 8 && offsetof(Message, user) == 152 &&
              sizeof(Option) == 16);

enum { Unreliable = 1, Reliable = 9, StateConnecting = 1, StateConnected = 3, StateClosed = 4 };

// the game shuts steam down when it closes, so be done before that
inline std::atomic<bool> g_off{false};
inline std::atomic<int> g_inside{0};

struct Inside {
    Inside() { ++g_inside; }

    ~Inside() { --g_inside; }
};

inline void Off() {
    g_off = true;
    for (int i = 0; i < 3000 && g_inside; ++i) Sleep(1);
}

template <class R, class... A>
R Call(const char* name, R none, A... a) {
    const Inside in;
    if (g_off) return none;
    auto f = g_find ? reinterpret_cast<R (*)(A...)>(g_find(name)) : nullptr;
    return f ? f(a...) : none;
}

inline void* Part(const char* name) { return Call<void*>(name, nullptr); }

inline void* Sockets() { return Part("SteamAPI_SteamNetworkingSockets_SteamAPI_v012"); }

inline void* Utils() { return Part("SteamAPI_SteamNetworkingUtils_SteamAPI_v004"); }

inline void* Lobbies() { return Part("SteamAPI_SteamMatchmaking_v009"); }

inline uint64_t Me() {
    void* u = Part("SteamAPI_SteamUser_v021");
    return u ? Call<uint64_t>("SteamAPI_ISteamUser_GetSteamID", 0, u) : 0;
}

inline void Warm() {
    if (void* u = Utils()) Call<int>("SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess", 0, u);
}  // takes a few seconds, so start it early

// 1 it is there, 0 not yet, -1 it failed
template <class T>
int Answer(uint64_t call, int kind, T& out) {
    void* u = Part("SteamAPI_SteamUtils_v010");
    bool failed = false;
    if (!u || !call) return -1;
    if (!Call<bool>("SteamAPI_ISteamUtils_IsAPICallCompleted", false, u, call, &failed)) return failed ? -1 : 0;
    return Call<bool>("SteamAPI_ISteamUtils_GetAPICallResult", false, u, call, static_cast<void*>(&out),
                      int(sizeof out), kind, &failed) &&
                   !failed
               ? 1
               : -1;
}

struct Found {
    uint64_t id = 0;
    Info info;
    bool part = false, direct = false;
};  // part: it doesn't all fit here, so ask the server before joining

constexpr size_t kMostText = 7000;  // steam keeps 8192 bytes for a whole lobby

inline std::string Brief(Info i, bool& part) {
    std::string s = Pack(Write(i));
    part = s.size() > kMostText;
    if (part) {
        for (auto& m : i.mods) {
            m.settings.clear();
            m.url.clear();
            m.hash.clear();
        }
        while ((s = Pack(Write(i))).size() > kMostText && !i.mods.empty()) i.mods.pop_back();
    }
    return s;
}

inline std::vector<Found> List(ULONGLONG ms = 8000) {  // blocks
    const Inside in;
    std::vector<Found> r;
    void *l = Lobbies(), *u = Utils();
    if (!l) return r;
    static std::mutex one;
    std::lock_guard g(one);

    struct {
        uint32_t count;
    } n{};

    Call<int>("SteamAPI_ISteamMatchmaking_AddRequestLobbyListStringFilter", 0, l, "unchained", g_tag, 0);
    Call<int>("SteamAPI_ISteamMatchmaking_AddRequestLobbyListDistanceFilter", 0, l, 3);
    Call<int>("SteamAPI_ISteamMatchmaking_AddRequestLobbyListResultCountFilter", 0, l, 200);
    const uint64_t call = Call<uint64_t>("SteamAPI_ISteamMatchmaking_RequestLobbyList", 0, l);
    const ULONGLONG until = GetTickCount64() + ms;
    int a;
    while (!(a = Answer(call, 510, n)) && GetTickCount64() < until && !g_off) Sleep(30);
    if (a <= 0) return r;
    auto get = [&](uint64_t lobby, const std::string& key) {
        const char* v = Call<const char*>("SteamAPI_ISteamMatchmaking_GetLobbyData", nullptr, l, lobby, key.c_str());
        return std::string(v ? v : "");
    };
    if (n.count && u) {
        Warm();
        Location at{};
        const ULONGLONG most = GetTickCount64() + 8000;
        while (Call<float>("SteamAPI_ISteamNetworkingUtils_GetLocalPingLocation", -1.f, u, &at) < 0 &&
               GetTickCount64() < most && !g_off)
            Sleep(50);
    }  // steam works out pings from our location
    for (uint32_t i = 0; i < n.count && i < 200; ++i) {  // strangers wrote all of it
        const uint64_t lobby = Call<uint64_t>("SteamAPI_ISteamMatchmaking_GetLobbyByIndex", 0, l, int(i));
        if (!lobby) continue;
        Found f;
        f.id = Id("steam." + get(lobby, "host"));
        if (!f.id || f.id == Me()) continue;
        if (const auto same = std::find_if(r.begin(), r.end(), [&](auto& x) { return x.id == f.id; });
            same != r.end()) {
            same->part = true;  // two entries claim to be this server, so only it can say
            continue;
        }
        std::string e;
        Rows rows;
        if (!Unpack(get(lobby, "info"), rows) || !Read(rows, f.info, e)) continue;
        f.part = get(lobby, "part") == "1";
        f.direct = get(lobby, "direct") == "1";
        Location at{};
        const std::string where = get(lobby, "at");
        if (u && !where.empty() && where.size() < 1024 &&
            Call<bool>("SteamAPI_ISteamNetworkingUtils_ParsePingLocationString", false, u, where.c_str(), &at))
            f.info.ping = Call<int>("SteamAPI_ISteamNetworkingUtils_EstimatePingTimeFromLocalHost", -1, u,
                                    static_cast<const Location*>(&at));
        r.push_back(std::move(f));
    }
    return r;
}

class Tunnel {
public:
    std::function<bool(uint64_t)> allow;  // who may connect to our server. called on the tunnel's thread
    std::function<Info()> info;           // what the list says. same thread
    std::function<void(const char*)> log;

    ~Tunnel() { Stop(); }

    bool Open(int port, bool listed, bool direct = false) {
        if (!Sockets() || !Me()) return false;
        {
            std::lock_guard l(m_);
            port_ = port;
            listed_ = listed;
            direct_ = direct;
        }
        Run();
        return true;
    }

    void Close() {
        std::lock_guard l(m_);
        port_ = 0;
        cv_.notify_all();
    }

    bool Listed() const { return shown_; }

    // nothing if it came another way
    uint64_t Who(int port) {
        std::lock_guard l(m_);
        const auto i = who_.find(port);
        return i == who_.end() ? 0 : i->second;
    }

    // blocks. returns the port on this pc that leads there, or 0
    int Reach(uint64_t id, bool direct = false, ULONGLONG ms = 15000) {
        if (!Sockets() || !id) return 0;
        auto w = std::make_shared<Wish>();
        w->id = id;
        w->direct = direct;
        Run();
        std::unique_lock l(m_);
        wishes_.push_back(w);
        cv_.notify_all();
        w->cv.wait_for(l, std::chrono::milliseconds(ms), [&] { return w->done || stop_; });
        w->done = true;
        return w->port;
    }

    void Stop() {
        {
            std::lock_guard l(m_);
            stop_ = true;
            cv_.notify_all();
        }
        if (thread_.joinable()) thread_.join();
    }

    int Peers() const { return count_; }

private:
    enum Kind : uint8_t {
        Game,
        Begin,
        Data,
        End,
        Fresh
    };  // the first byte, then for the middle three the number of the stream

    struct Stream {
        Socket s;
        std::string out, held;
        bool closing = false, over = false;
        int port = 0;
    };  // held: steam had no room for it yet. over: our end is done, the other still has to hear

    struct Peer {
        uint32_t handle = 0;
        uint64_t id = 0;
        bool ours = false, up = false, direct = false;
        int way = 0;
        Socket udp, tcp;
        int port = 0;
        sockaddr_in game{};
        std::map<uint16_t, Stream> streams;
        uint16_t next = 0;
        ULONGLONG used = 0;
        bool dead = false;
    };

    struct Wish {
        uint64_t id = 0;
        int port = 0;
        bool done = false, tried = false, direct = false;
        std::condition_variable cv;
    };

    struct Event {
        uint32_t handle;
        int state;
        uint64_t id;
        bool in;
    };

    std::mutex m_;
    std::condition_variable cv_;
    std::thread thread_;
    bool stop_ = false, listed_ = false, direct_ = false;
    int port_ = 0;
    std::map<int, uint64_t> who_;
    std::deque<std::shared_ptr<Wish>> wishes_;
    std::atomic<bool> shown_{false};
    std::atomic<int> count_{0};
    std::vector<Peer> peers_;
    uint32_t listen_ = 0;
    int open_ = 0;
    bool openDirect_ = false;
    uint64_t lobby_ = 0, making_ = 0;
    ULONGLONG lobbyAt_ = 0;
    std::map<std::string, std::string> told_;  // only the thread touches these
    static inline std::mutex g_events;
    static inline std::vector<Event> g_queue;

    static void OnChanged(Changed* c) {
        std::lock_guard l(g_events);
        if (g_queue.size() < 1000)
            g_queue.push_back(
                {c->handle, c->info.state, c->info.who.type == 16 ? c->info.who.id : 0, c->info.listen != 0});
    }

    void Say(const std::string& s) {
        if (log) log(s.c_str());
    }

    void Run() {
        std::lock_guard l(m_);
        cv_.notify_all();
        if (!thread_.joinable() && !stop_) thread_ = std::thread([this] { Loop(); });
    }

    static std::vector<Option>
    // 24, 25: how long to wait. 9: bytes that may queue. 10, 11: bytes a second, steam takes the lower one after the
    // first loss. 104: 0 is only steam's relays, 6 shows the other side our addresses and takes the faster way. 201:
    // the callback
    Options(bool direct) {
        std::vector<Option> o;
        for (auto [k, v] :
             {std::pair{24, 12000}, {25, 15000}, {9, 2 << 20}, {10, 4 << 20}, {11, 16 << 20}, {104, direct ? 6 : 0}}) {
            Option x{};
            x.what = k;
            x.type = 1;
            x.v.i = v;
            o.push_back(x);
        }
        Option c{};
        c.what = 201;
        c.type = 5;
        c.v.p = reinterpret_cast<void*>(&OnChanged);
        o.push_back(c);
        return o;
    }

    static Socket Udp(int port) {
        Socket s(socket(AF_INET, SOCK_DGRAM, 0));
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(u_short(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (!s || bind(s.s, reinterpret_cast<sockaddr*>(&a), sizeof a)) return {};
        u_long nb = 1;
        ioctlsocket(s.s, FIONBIO, &nb);
        int big = 1 << 20;
        setsockopt(s.s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<char*>(&big), sizeof big);
        setsockopt(s.s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<char*>(&big), sizeof big);
        BOOL off = FALSE;
        DWORD n = 0;
        WSAIoctl(s.s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, nullptr, 0, &n, nullptr, nullptr);
        return s;  // a closed port at the other end is normal here
    }

    static int PortOf(SOCKET s) {
        sockaddr_in a{};
        int n = sizeof a;
        return getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) ? 0 : ntohs(a.sin_port);
    }

    enum { Sent = 1, Full = 25 };  // steam's own numbers

    static int Post(Peer& p, Kind k, uint16_t stream, const char* data, size_t n) {
        char b[3 + 16384];
        size_t h = 1;
        b[0] = char(k);
        if (k == Begin || k == Data || k == End) {
            memcpy(b + 1, &stream, 2);
            h = 3;
        }
        if (n > 16384) return 0;
        if (n) memcpy(b + h, data, n);
        return Call<int>("SteamAPI_ISteamNetworkingSockets_SendMessageToConnection", 2, Sockets(), p.handle,
                         static_cast<const void*>(b), uint32_t(h + n), int(k == Game ? Unreliable : Reliable),
                         static_cast<int64_t*>(nullptr));
    }

    void Drop(Peer& p, const char* why) {
        if (p.dead) return;
        p.dead = true;
        if (p.handle)
            Call<bool>("SteamAPI_ISteamNetworkingSockets_CloseConnection", false, Sockets(), p.handle, 0,
                       static_cast<const char*>(nullptr), true);
        {
            std::lock_guard l(m_);
            for (auto& s : p.streams) who_.erase(s.second.port);
        }
        p.streams.clear();
        Say((p.ours ? "steam: closed the way to " : "steam: closed ") + std::to_string(p.id) + ", " + why);
    }

    void Forget(Peer& p, uint16_t n) {
        const auto i = p.streams.find(n);
        if (i == p.streams.end()) return;
        {
            std::lock_guard l(m_);
            who_.erase(i->second.port);
        }
        p.streams.erase(i);
    }

    static void Flush(Stream& s) {
        while (!s.out.empty()) {
            const int k = send(s.s.s, s.out.data(), int(s.out.size()), 0);
            if (k <= 0) {
                if (k < 0 && WSAGetLastError() != WSAEWOULDBLOCK) {
                    s.out.clear();
                    s.closing = true;
                }
                return;
            }
            s.out.erase(0, size_t(k));
        }
    }

    bool Local(Peer& p) {  // the same port number for both halves
        for (int i = 0; i < 300;
             ++i) {  // windows keeps whole ranges for itself, often for one half only, so neighbours are no use
            uint16_t r = 0;
            BCryptGenRandom(nullptr, reinterpret_cast<uint8_t*>(&r), 2, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
            p.port = 20000 + r % 29000;
            p.udp = Udp(p.port);
            if (!p.udp) continue;
            p.tcp = Socket(socket(AF_INET, SOCK_STREAM, 0));
            BOOL on = TRUE;
            setsockopt(p.tcp.s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&on), sizeof on);
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(u_short(p.port));
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (!p.tcp || bind(p.tcp.s, reinterpret_cast<sockaddr*>(&a), sizeof a) || listen(p.tcp.s, 4)) continue;
            u_long nb = 1;
            ioctlsocket(p.tcp.s, FIONBIO, &nb);
            return true;
        }
        return false;
    }

    bool ToGame(Peer& p) {
        p.udp = Udp(0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(u_short(open_));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        p.game = a;
        return bool(p.udp);
    }

    void Take(Peer& p, const char* d, size_t n) {  // from the other side, which may send anything
        if (!n) return;
        const auto k = Kind(uint8_t(d[0]));
        uint16_t id = 0;
        p.used = GetTickCount64();
        if (k == Game) {
            if (n > 1 && n <= 2049 && p.game.sin_port)
                sendto(p.udp.s, d + 1, int(n - 1), 0, reinterpret_cast<sockaddr*>(&p.game), sizeof p.game);
            return;
        }
        if (k == Fresh) {
            if (!p.ours) ToGame(p);
            return;
        }
        if (n < 3) return;
        memcpy(&id, d + 1, 2);
        d += 3;
        n -= 3;
        if (k == Begin) {
            if (p.ours || p.streams.size() >= size_t(kMaxPerAddress) || p.streams.count(id)) return;
            Stream s;
            s.s = Socket(socket(AF_INET, SOCK_STREAM, 0));
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (!s.s || bind(s.s.s, reinterpret_cast<sockaddr*>(&a), sizeof a)) return;
            s.port = PortOf(s.s.s);
            {
                std::lock_guard l(m_);
                who_[s.port] = p.id;
            }  // before it connects, so the server can ask who it is
            a.sin_port = htons(u_short(open_));
            if (connect(s.s.s, reinterpret_cast<sockaddr*>(&a), sizeof a)) {
                {
                    std::lock_guard l(m_);
                    who_.erase(s.port);
                }
                Post(p, End, id, nullptr, 0);
                return;
            }
            u_long nb = 1;
            ioctlsocket(s.s.s, FIONBIO, &nb);
            p.streams[id] = std::move(s);
            return;
        }
        const auto i = p.streams.find(id);
        if (i == p.streams.end()) return;
        Stream& s = i->second;
        if (k == Data) {
            if (s.out.size() + n > (p.ours ? 16u << 20 : 4 * kMaxMessage)) {
                s.out.clear();
                s.closing = true;
            } else if (!s.closing) {
                s.out.append(d, n);
                Flush(s);
            }
        } else if (k == End)
            s.closing = true;
    }

    void Pump(Peer& p) {
        void* so = Sockets();
        Message* in[64];
        for (int round = 0; round < 8; ++round) {
            const int n =
                Call<int>("SteamAPI_ISteamNetworkingSockets_ReceiveMessagesOnConnection", 0, so, p.handle, in, 64);
            for (int i = 0; i < n; ++i) {
                Take(p, static_cast<char*>(in[i]->data), size_t(std::max(0, in[i]->size)));
                Call<int>("SteamAPI_SteamNetworkingMessage_t_Release", 0, in[i]);
            }
            if (n < 64) break;
        }
        if (!p.up) return;
        const ULONGLONG now = GetTickCount64();
        char b[16384];
        for (int i = 0; i < 512; ++i) {
            sockaddr_in a{};
            int len = sizeof a;
            const int n = recvfrom(p.udp.s, b, 2048, 0, reinterpret_cast<sockaddr*>(&a), &len);
            if (n < 0) break;
            if (n == 0) continue;
            if (p.ours) {
                if (a.sin_port != p.game.sin_port) {
                    if (p.game.sin_port) Post(p, Fresh, 0, nullptr, 0);
                    p.game = a;
                }
            } else if (a.sin_port != p.game.sin_port)
                continue;
            p.used = now;
            Post(p, Game, 0, b, size_t(n));
        }
        if (p.ours) {
            Socket s(accept(p.tcp.s, nullptr, nullptr));
            if (s) {
                u_long nb = 1;
                ioctlsocket(s.s, FIONBIO, &nb);
                const uint16_t id = ++p.next;
                if (p.streams.size() < size_t(kMaxPerAddress) && Post(p, Begin, id, nullptr, 0) == Sent)
                    p.streams[id].s = std::move(s);
                p.used = now;
            }
        }
        std::vector<uint16_t> gone;
        for (auto& [id, s] : p.streams) {
            Flush(s);
            if (s.closing) {
                if (s.out.empty()) gone.push_back(id);
                continue;
            }
            for (int k = 0; k < 16; ++k) {
                if (!s.held.empty()) {
                    const int r = Post(p, Data, id, s.held.data(), s.held.size());
                    if (r == Full) break;
                    s.held.clear();
                    p.used = now;
                    if (r != Sent) s.over = true;
                }
                if (s.over) {
                    if (Post(p, End, id, nullptr, 0) != Full) gone.push_back(id);
                    break;
                }
                const int n = recv(s.s.s, b, sizeof b, 0);
                if (n > 0)
                    s.held.assign(b, size_t(n));
                else if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK)
                    s.over = true;
                else
                    break;
            }
        }
        for (uint16_t id : gone) Forget(p, id);
    }

    void Serve(bool on, int port, bool direct) {
        void* so = Sockets();
        if (listen_ && (!on || direct != openDirect_)) {
            for (auto& p : peers_)
                if (!p.ours) Drop(p, "the server closed");
            Call<bool>("SteamAPI_ISteamNetworkingSockets_CloseListenSocket", false, so, listen_);
            listen_ = 0;
        }
        if (on && !listen_) {
            Warm();
            auto o = Options(direct);
            listen_ = Call<uint32_t>("SteamAPI_ISteamNetworkingSockets_CreateListenSocketP2P", 0, so, 0, int(o.size()),
                                     static_cast<const Option*>(o.data()));
            open_ = port;
            openDirect_ = direct;
            Say(listen_ ? "steam: players can connect" : "steam: could not open the server");
        }
    }

    void List(bool on) {
        void* l = Lobbies();
        if (!l) return;
        const ULONGLONG now = GetTickCount64();
        auto leave = [&] {
            if (lobby_) Call<int>("SteamAPI_ISteamMatchmaking_LeaveLobby", 0, l, lobby_);
            lobby_ = 0;
            shown_ = false;
            told_.clear();
        };
        if (making_) {
            struct {
                int32_t result;
                uint64_t lobby;
            } r{};

            const int a = Answer(making_, 513, r);
            if (!a) {
                if (now > lobbyAt_ + 30000) making_ = 0;
                return;
            }
            making_ = 0;
            if (a > 0 && r.result == 1) {
                lobby_ = r.lobby;
                Say("steam: listed");
            } else
                Say("steam: could not list the server");
            lobbyAt_ = now;
        }
        if (!on) {
            leave();
            lobbyAt_ = 0;
            return;
        }
        if (!lobby_) {
            if (lobbyAt_ && now < lobbyAt_ + 20000) return;
            lobbyAt_ = now;
            making_ = Call<uint64_t>("SteamAPI_ISteamMatchmaking_CreateLobby", 0, l, 3, 250);
            return;
        }  // 3: found by searching, and leaves the game free to have its own lobby
        if (now < lobbyAt_) return;
        lobbyAt_ = now + 2000;
        if (Call<uint64_t>("SteamAPI_ISteamMatchmaking_GetLobbyOwner", 0, l, lobby_) != Me()) {
            leave();
            lobbyAt_ = now;
            return;
        }  // steam was away for a while
        bool part = false;
        const std::string text = Brief(info(), part);
        std::map<std::string, std::string> say{{"unchained", g_tag},
                                               {"host", std::to_string(Me())},
                                               {"info", text},
                                               {"part", part ? "1" : ""},
                                               {"direct", openDirect_ ? "1" : ""}};
        if (void* u = Utils()) {
            Location at{};
            char s[1024]{};
            if (Call<float>("SteamAPI_ISteamNetworkingUtils_GetLocalPingLocation", -1.f, u, &at) >= 0) {
                Call<int>("SteamAPI_ISteamNetworkingUtils_ConvertPingLocationToString", 0, u,
                          static_cast<const Location*>(&at), s, int(sizeof s));
                if (!told_.count("at") || told_["at"].empty())
                    say["at"] = s;
                else
                    say["at"] = told_["at"];
            }
        }
        for (auto& [k, v] : say)
            if (const auto had = told_.find(k); had == told_.end() ? !v.empty() : had->second != v)
                if (Call<bool>("SteamAPI_ISteamMatchmaking_SetLobbyData", false, l, lobby_, k.c_str(), v.c_str()))
                    told_[k] = v;
        shown_ = told_.count("info") != 0;
    }

    void Events() {
        void* so = Sockets();
        Call<int>("SteamAPI_ISteamNetworkingSockets_RunCallbacks", 0, so);
        std::vector<Event> q;
        {
            std::lock_guard l(g_events);
            q.swap(g_queue);
        }
        for (auto& e : q) {
            auto p =
                std::find_if(peers_.begin(), peers_.end(), [&](auto& x) { return x.handle == e.handle && !x.dead; });
            if (e.state == StateConnecting && e.in && p == peers_.end()) {
                const size_t guests =
                                 size_t(std::count_if(peers_.begin(), peers_.end(), [](auto& x) { return !x.ours; })),
                             same = size_t(std::count_if(peers_.begin(), peers_.end(),
                                                         [&](auto& x) { return !x.ours && x.id == e.id; }));
                Peer n;
                n.handle = e.handle;
                n.id = e.id;
                n.direct = openDirect_;
                n.used = GetTickCount64();
                if (!listen_ || !e.id || guests >= 64 || same >= 3 || (allow && !allow(e.id)) || !ToGame(n) ||
                    Call<int>("SteamAPI_ISteamNetworkingSockets_AcceptConnection", 2, so, e.handle) != 1) {
                    Call<bool>("SteamAPI_ISteamNetworkingSockets_CloseConnection", false, so, e.handle, 0,
                               static_cast<const char*>(nullptr), false);
                    continue;
                }
                Say("steam: " + std::to_string(e.id) + " connects");
                peers_.push_back(std::move(n));
            } else if (p != peers_.end() && e.state == StateConnected)
                p->up = true;
            else if (p != peers_.end() && (e.state >= StateClosed || e.state <= 0)) {
                if (!p->ours) Pump(*p);
                Drop(*p, "the connection ended");
            }
        }
    }

    void Ways() {  // steam changes its mind on the go
        for (auto& p : peers_) {
            Status s{};
            Quality q{};
            if (!p.direct || !p.up || p.dead ||
                !Call<bool>("SteamAPI_ISteamNetworkingSockets_GetConnectionInfo", false, Sockets(), p.handle, &s) ||
                Call<int>("SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus", 2, Sockets(), p.handle, &q, 0,
                          static_cast<void*>(nullptr)) != 1 ||
                q.ping < 0)
                continue;
            const int way = s.relay || s.flags & 16 ? 1 : 2;
            if (std::exchange(p.way, way) != way)
                Say("steam: " + std::to_string(p.id) + (way == 1 ? " through a relay, " : " directly, ") +
                    std::to_string(q.ping) + " ms");
        }
    }

    void Grant() {  // wakes whoever waits in Reach
        std::vector<std::shared_ptr<Wish>> w;
        {
            std::lock_guard l(m_);
            std::erase_if(wishes_, [](auto& x) { return x->done; });
            w.assign(wishes_.begin(), wishes_.end());
        }
        for (auto& x : w) {
            auto p = std::find_if(peers_.begin(), peers_.end(),
                                  [&](auto& y) { return y.ours && y.id == x->id && y.direct == x->direct && !y.dead; });
            int port = -1;
            if (p == peers_.end() && !x->tried) {
                x->tried = true;
                Warm();
                Peer n;
                n.ours = true;
                n.id = x->id;
                n.direct = x->direct;
                n.used = GetTickCount64();
                Identity who;
                who.type = 16;
                who.size = 8;
                who.id = x->id;
                auto o = Options(x->direct);
                const bool local = Local(n);
                if (local)
                    n.handle = Call<uint32_t>("SteamAPI_ISteamNetworkingSockets_ConnectP2P", 0, Sockets(),
                                              static_cast<const Identity*>(&who), 0, int(o.size()),
                                              static_cast<const Option*>(o.data()));
                if (n.handle) {
                    peers_.push_back(std::move(n));
                    continue;
                }
                port = 0;
                Say(local ? "steam: could not start connecting" : "steam: no free port");
            } else if (p == peers_.end())
                port = 0;
            else if (p->up) {
                port = p->port;
                p->used = GetTickCount64();
            }
            if (port >= 0) {
                std::lock_guard l(m_);
                x->port = port;
                x->done = true;
                x->cv.notify_all();
            }
        }
    }

    void Loop() {
        Init();
        bool quick = false;
        ULONGLONG listAt = 0;
        for (;;) {
            bool stop, listed, direct;
            int port;
            {
                std::unique_lock l(m_);
                if (peers_.empty() && !stop_ && wishes_.empty())
                    cv_.wait_for(l, std::chrono::milliseconds(port_ || listen_ || lobby_ || making_ ? 15 : 500));
                stop = stop_;
                port = port_;
                listed = listed_;
                direct = direct_;
            }
            Serve(port && !stop, port, direct);
            const ULONGLONG now = GetTickCount64();
            if (now >= listAt || stop || (!port && lobby_)) {
                listAt = now + 200;
                List(port && listed && !stop);
                Ways();
            }
            Events();
            Grant();
            for (auto& p : peers_)
                if (!p.dead) {
                    Pump(p);
                    if (now > p.used + 45000) Drop(p, "nothing was sent");
                }
            if (stop)
                for (auto& p : peers_) Drop(p, "the game closes");
            std::erase_if(peers_, [](auto& p) { return p.dead; });
            count_ = int(peers_.size());
            if (stop) break;
            if (peers_.empty() == quick) {
                quick = !quick;
                if (quick)
                    timeBeginPeriod(1);
                else
                    timeEndPeriod(1);
            }
            if (quick) {
                std::vector<WSAPOLLFD> f;
                for (auto& p : peers_)
                    if (p.up) {
                        f.push_back({p.udp.s, POLLRDNORM, 0});
                        if (p.tcp) f.push_back({p.tcp.s, POLLRDNORM, 0});
                        for (auto& s : p.streams)
                            if (!s.second.closing && s.second.held.empty() && !s.second.over)
                                f.push_back({s.second.s.s, POLLRDNORM, 0});
                    }
                if (f.empty())
                    Sleep(1);
                else
                    WSAPoll(f.data(), ULONG(f.size()), 1);
            }  // steam offers nothing to wait on, so nap
        }
        if (quick) timeEndPeriod(1);
    }
};
}
