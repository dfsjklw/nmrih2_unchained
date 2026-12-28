// Mods sent from the host to a player. "test_share <folder>" runs on this PC alone, partly over a made-up slow line;
// "test_share <folder> 1" to 3 are its parts, which can run side by side; "test_share <folder> <steam_api64.dll> <MB>"
// measures the way through Steam, from this PC to itself. Steam cuts that short, so the second half makes its two ends
// talk over the network code, on a line that Steam itself slows down.
#include "../core/steamnet.h"
#include "../core/share.h"
#include <cstdio>
#include <random>
using namespace share;
static int fails;

static void Check(bool ok, const char* w) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", w);
    fails += !ok;
}

static void Put(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}

static std::string Get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), {});
}

static std::string Noise(size_t n, int seed) {
    std::mt19937 r{unsigned(seed)};
    std::string s(n, 0);
    for (size_t i = 0; i + 4 <= n; i += 4) {
        const uint32_t v = r();
        memcpy(&s[i], &v, 4);
    }
    return s;
}

// A line between the two: so many bytes a second towards the player, a delay each way, and a deep queue in front, as in
// a home router.
struct Line {
    std::atomic<bool> stop{false};
    std::atomic<int> cutAfter{0};
    std::atomic<double> worst{0}, sum{0};
    std::atomic<int> count{0};
    std::atomic<uint64_t> passed{0};
    double rate, delay;
    int port, to;
    std::thread t;
    Socket l;
    bool spoil = false;

    Line(int p, int upstream, double bytes, double ms) : rate(bytes), delay(ms), port(p), to(upstream) {
        Init();
        l = Socket(socket(AF_INET, SOCK_STREAM, 0));
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(u_short(p));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(l.s, reinterpret_cast<sockaddr*>(&a), sizeof a);
        listen(l.s, 8);
        t = std::thread([this] { Run(); });
    }

    ~Line() {
        stop = true;
        t.join();
    }

    static double Now() {
        LARGE_INTEGER f, c;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&c);
        return double(c.QuadPart) * 1000 / double(f.QuadPart);
    }

    void Run() {
        std::vector<std::thread> all;
        while (!stop) {
            if (!Wait(l.s, false, GetTickCount64() + 50)) continue;
            auto a = std::make_shared<Socket>(accept(l.s, nullptr, nullptr));
            all.emplace_back([this, a] { Pass(*a); });
        }
        for (auto& x : all) x.join();
    }

    void Pass(Socket& a) {
        Socket b = Connect("127.0.0.1", to, GetTickCount64() + 2000);
        if (!b) return;
        u_long nb = 1;
        ioctlsocket(a.s, FIONBIO, &nb);
        Quick(a.s);
        Quick(b.s);
        std::deque<std::pair<double, std::string>> up, down;
        double free = 0;
        size_t queued = 0;
        int seen = 0;
        char buf[16384];
        while (!stop) {
            bool idle = true;
            int n = recv(a.s, buf, sizeof buf, 0);
            if (n > 0) {
                up.push_back({Now() + delay, std::string(buf, size_t(n))});
                idle = false;
            } else if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK)
                return;
            if (queued < 4u << 20) {
                n = recv(b.s, buf, sizeof buf, 0);
                if (n > 0) {
                    const double now = Now(), start = std::max(free, now);
                    free = start + n * 1000 / rate;
                    const double wait = start - now;
                    if (wait > worst) worst = wait;
                    sum = sum + wait;
                    ++count;
                    std::string d(buf, size_t(n));
                    if (spoil && ++seen == 40) d[d.size() / 2] ^= 1;
                    down.push_back({free + delay, std::move(d)});
                    queued += size_t(n);
                    idle = false;
                } else if (n == 0 && down.empty())
                    return;
            }
            while (!up.empty() && up.front().first <= Now()) {
                if (!Transfer(b.s, up.front().second.data(), up.front().second.size(), true, GetTickCount64() + 5000))
                    return;
                up.pop_front();
                idle = false;
            }
            while (!down.empty() && down.front().first <= Now()) {
                auto& d = down.front().second;
                if (!Transfer(a.s, d.data(), d.size(), true, GetTickCount64() + 5000)) return;
                queued -= d.size();
                passed += d.size();
                if (cutAfter && int(passed) > cutAfter) {
                    cutAfter = 0;
                    return;
                }
                down.pop_front();
                idle = false;
            }
            if (idle) Sleep(1);
        }
    }
};

static HMODULE g_dll;
static bool g_wire;
static uint8_t g_at[18]{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 127, 0, 0, 1};

static uint32_t WireListen(void* s, int, int n, const p2p::Option* o) {
    return reinterpret_cast<uint32_t (*)(void*, const void*, int, const p2p::Option*)>(
        GetProcAddress(g_dll, "SteamAPI_ISteamNetworkingSockets_CreateListenSocketIP"))(s, g_at, n, o);
}

static uint32_t WireConnect(void* s, const p2p::Identity*, int, int n, const p2p::Option* o) {
    return reinterpret_cast<uint32_t (*)(void*, const void*, int, const p2p::Option*)>(
        GetProcAddress(g_dll, "SteamAPI_ISteamNetworkingSockets_ConnectByIPAddress"))(s, g_at, n, o);
}

static void* Real(const char* n) {
    if (g_wire && strstr(n, "CreateListenSocketP2P")) return reinterpret_cast<void*>(WireListen);
    if (g_wire && strstr(n, "ConnectP2P")) return reinterpret_cast<void*>(WireConnect);
    return reinterpret_cast<void*>(GetProcAddress(g_dll, n));
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    net::Init();
    timeBeginPeriod(1);
    const fs::path root = fs::absolute(argc > 1 ? argv[1] : "build/sharetest");
    std::error_code e;
    fs::remove_all(root / "host", e);
    fs::remove_all(root / "guest", e);
    const fs::path mod = root / "host" / "good-mod", guest = root / "guest";
    const int part = argc > 2 && !argv[2][1] ? argv[2][0] - '0' : 0;
    const bool real = argc > 2 && !part;
    const int base = 38811 + part * 10;
    const size_t big = real && argc > 3 ? size_t(atoi(argv[3])) << 20 : (part == 2 ? 3u : part == 3 ? 24u : 6u) << 20;
    std::string text;
    for (int i = 0; i < 60000; ++i) text += std::to_string(i * 7919 % 100003) + " " + std::to_string(i) + "\n";
    Put(mod / "mod.ini", "[Mod]\nId=good-mod\nSide=both\n");
    Put(mod / "client/hud.luau", "Log(\"hi\")\n");
    Put(mod / "assets/empty.txt", "");
    Put(mod / "assets/exact.txt", std::string(kPiece * 2, 'x'));
    Put(mod / L"assets/Mi\u00f1o.txt", text);
    Put(mod / "assets/map.bsp", Noise(big, 1));
    Put(mod / "config.ini", "secret");
    Put(mod / "data/save.txt", "secret");
    Put(mod / "notes.docx", "no");
    auto p = Scan(mod);
    Check(p && p->files.size() == 6 && p->bytes > big, "a mod is listed, without the player's own settings and saves");
    if (!p) return 1;
    {
        const auto again = Scan(mod);
        Check(again && again->hash == p->hash, "always the same way");
    }
    {
        Put(root / "host/native/mod.ini", "x");
        Put(root / "host/native/mod.dll", "MZ");
        Check(!Scan(root / "host/native"), "programs are never sent");
    }
    for (const char* x : {"../a.luau",     "a/../b.luau",
                          "/a.luau",       "a//b.luau",
                          "C:/a.luau",     "a\\b.luau",
                          "x.dll",         "x.exe",
                          "x.luau.exe",    "x.pak",
                          "x.lnk",         "con.luau",
                          "a/NUL.txt",     "com1.txt",
                          "lpt9.luau",     "a.luau ",
                          "a.luau.",       ".hidden.txt",
                          "config.ini",    "Config.INI",
                          "data/x.txt",    "DATA/x.txt",
                          "a.luau:b.luau", "a\x01.luau",
                          "noext",         ""})
        if (GoodPath(x)) {
            printf("     %s\n", x);
            Check(false, "a bad path is refused");
        }
    Check(GoodPath("assets/kz_cg.beginner.txt") && GoodPath("models/Hatsune Miku/Miku.pmd") && GoodPath("LICENSE") &&
              GoodPath("command.luau"),
          "good ones are not");
    {
        std::vector<File> f;
        uint64_t n;
        const std::string h(64, 'a');
        Check(ReadList(h + " 5 mod.ini\n", f, n) && n == 5, "a list is read");
        for (auto& bad : {std::string(), h + " 5 mod.ini", h + " 5 a.luau\n", h + " 5 mod.ini\n" + h + " 5 MOD.ini\n",
                          h + " -5 mod.ini\n", h + " 9999999999 mod.ini\n", h + " 99999999999999999999 mod.ini\n",
                          h + "  mod.ini\n", h + " 5 mod.ini\n" + h + " 5 x.dll\n",
                          std::string(63, 'a') + "g 5 mod.ini\n", h + "\n"})
            Check(!ReadList(bad, f, n), "a bad list is not");
        std::mt19937 r(5);
        int through = 0;
        for (int k = 0; k < 20000; ++k) {
            std::string s = p->list;
            for (int q = 0; q < 3; ++q) s[r() % s.size()] = char(r());
            through += ReadList(s, f, n);
        }
        printf("     %d of 20000 damaged lists readable\n", through);
    }

    Host host;
    host.Offer({p});
    Server server;
    Info info;
    info.name = "x";
    info.build = "1";
    info.mods = {{"good-mod", "Good Mod", "1", "", {}, p->hash, p->bytes}};
    server.info = [&] { return info; };
    server.check = [](const Join&) { return std::string(); };
    server.files = [&](SOCKET s, const std::string& h, const std::string&, const std::function<bool()>& stop) {
        host.Serve(s, h, stop);
    };
    const int port = base;
    Check(server.Start(port, "pw", false), "the server starts");
    const ModInfo want = info.mods[0];
    auto none = [](const std::string&) { return std::vector<fs::path>(); };
    auto fresh = [&] {
        std::error_code x;
        fs::remove_all(guest, x);
    };
    auto run = [&](int at, const char* what, bool ok = true) {
        fresh();
        Progress now;
        const double t0 = Line::Now();
        const auto why = TakeAll(
            {want}, "pw", guest, none,
            [&](int& q) {
                q = at;
                return std::string("127.0.0.1");
            },
            now);
        const double s = (Line::Now() - t0) / 1000;
        if (!why.empty())
            printf("     %s\n", why.c_str());
        else
            printf("     %s: %.1f MB in %.2f s, %.2f MB/s (%.2f MB on the wire)\n", what, double(p->bytes) / 1048576, s,
                   double(p->bytes) / 1048576 / s, double(now.wire) / 1048576);
        Check(why.empty() == ok && (!ok || now.done == p->bytes), what);
        return s;
    };
    if (real) {
        SetEnvironmentVariableA("SteamAppId", "292000");
        SetEnvironmentVariableA("SteamGameId", "292000");
        g_dll = LoadLibraryA(argv[2]);
        p2p::g_find = Real;
        if (!g_dll || !p2p::Call<bool>("SteamAPI_Init", false)) {
            printf("Steam is not there\n");
            return 2;
        }
        std::atomic<bool> stop{false};
        std::thread frames([&] {
            while (!stop) {
                if (auto f = Real("SteamAPI_RunCallbacks")) reinterpret_cast<void (*)()>(f)();
                Sleep(16);
            }
        });
        p2p::Warm();
        const ULONGLONG t0 = GetTickCount64();
        while (GetTickCount64() - t0 < 20000 && p2p::Call<int>("SteamAPI_ISteamNetworkingUtils_GetRelayNetworkStatus",
                                                               0, p2p::Utils(), static_cast<void*>(nullptr)) != 100)
            Sleep(50);
        p2p::g_tag = "test";
        {
            p2p::Tunnel t;
            t.log = [](const char* s) { printf("     %s\n", s); };
            t.info = server.info;
            server.who = [&](int q) { return t.Who(q); };
            t.Open(port, false);
            const int at = t.Reach(p2p::Me());
            Check(at > 0, "reached through Steam");
            if (at) {
                Info i;
                for (int k = 0; k < 3; ++k) {
                    std::string er;
                    Client c;
                    const double a = Line::Now();
                    c.Ask("127.0.0.1", at, i, er);
                    printf("     asking takes %.0f ms\n", Line::Now() - a);
                }
                run(at, "through Steam");
                run(at, "through Steam, again");
            }
            t.Stop();
        }
        const uint16_t udp = 38899;
        memcpy(g_at + 16, &udp, 2);
        g_wire = true;
        auto fake = [](int what, int v) {
            p2p::Call<bool>("SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueInt32", false, p2p::Utils(), what, v);
        };
        auto loss = [](float v) {
            p2p::Call<bool>("SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueFloat", false, p2p::Utils(), 2, v);
        };

        struct Net {
            const char* name;
            int lag, rate;
            float lost;
        };

        for (auto& q :
             {Net{"Steam's network code, a perfect line", 0, 0, 0}, Net{"40 ms away, 1% lost", 20, 0, 0.5f},
              Net{"40 ms away, 1% lost, 10 Mbit", 20, 1250000, 0.5f}, Net{"100 ms away, 2% lost", 50, 0, 1.f}}) {
            fake(4, q.lag);
            fake(42, q.rate);
            fake(43, 64 * 1024);
            loss(q.lost);
            p2p::Tunnel t;
            t.log = [](const char* s) { printf("     %s\n", s); };
            t.info = server.info;
            server.who = [&](int k) { return t.Who(k); };
            t.Open(port, false);
            Sleep(200);
            const int at = t.Reach(p2p::Me());
            Check(at > 0, "reached over the network code");
            if (at) {
                Info i;
                std::string er;
                {
                    Client c;
                    const double a = Line::Now();
                    c.Ask("127.0.0.1", at, i, er);
                    printf("     asking takes %.0f ms\n", Line::Now() - a);
                }
                std::atomic<bool> done{false};
                std::vector<double> asks;
                std::thread game([&] {
                    while (!done) {
                        Sleep(150);
                        Client c;
                        Info x;
                        std::string y;
                        const double a = Line::Now();
                        if (c.Ask("127.0.0.1", at, x, y)) asks.push_back(Line::Now() - a);
                    }
                });
                run(at, q.name);
                done = true;
                game.join();
                std::sort(asks.begin(), asks.end());
                if (!asks.empty())
                    printf("     asking meanwhile: %.0f ms, worst %.0f ms\n", asks[asks.size() / 2], asks.back());
            }
            t.Stop();
        }
        fake(4, 0);
        fake(42, 0);
        loss(0);
        server.Stop();
        stop = true;
        frames.join();
        p2p::Call<int>("SteamAPI_Shutdown", 0);
        printf("share: %d failures\n", fails);
        return fails != 0;
    }
    if (part < 2) {
        run(port, "straight from the server");
        const auto had = Have(guest, "good-mod", p->hash);
        Check(had && Get(had->dir / L"assets/Mi\u00f1o.txt") == text &&
                  Get(had->dir / "assets/map.bsp") == Get(mod / "assets/map.bsp") &&
                  fs::exists(had->dir / "assets/empty.txt"),
              "every file is as it was");
        Check(!fs::exists(had->dir / "config.ini") && !fs::exists(had->dir / "data") &&
                  !fs::exists(had->dir / "notes.docx"),
              "and nothing else");
        {
            Progress now;
            int asked = 0;
            TakeAll(
                {want}, "pw", guest, none,
                [&](int& q) {
                    ++asked;
                    q = port;
                    return std::string("127.0.0.1");
                },
                now);
            Check(!asked, "what is there is not fetched twice");
            Put(had->dir / "client/hud.luau", "Log(\"changed\")\n");
            Check(!Have(guest, "good-mod", p->hash), "unless it was changed");
        }
        {
            Progress now;
            fresh();
            const auto w = TakeAll(
                {want}, "nope", guest, none,
                [&](int& q) {
                    q = port;
                    return std::string("127.0.0.1");
                },
                now);
            Check(w == "Wrong password", "the password is asked first");
        }
        {
            Progress now;
            fresh();
            auto less = want;
            less.size = 1000;
            const auto w = TakeAll(
                {less}, "pw", guest, none,
                [&](int& q) {
                    q = port;
                    return std::string("127.0.0.1");
                },
                now);
            Check(!w.empty() && !Have(guest, "good-mod", p->hash), "a mod bigger than it was said to be is refused");
        }
        {
            const fs::path old = root / "guest-own";
            fs::remove_all(old, e);
            fs::create_directories(old / "assets");
            fs::copy_file(mod / "assets/map.bsp", old / "assets/map.bsp");
            fresh();
            Progress now;
            const auto w = TakeAll(
                {want}, "pw", guest, [&](const std::string&) { return std::vector<fs::path>{old}; },
                [&](int& q) {
                    q = port;
                    return std::string("127.0.0.1");
                },
                now);
            Check(w.empty() && now.wire < 1 << 20 && now.done == p->bytes, "files the player already has are not sent");
        }
        {
            Line line(base + 1, port, 3e6, 5);
            line.cutAfter = 3 << 20;
            fresh();
            Progress now;
            const auto w = TakeAll(
                {want}, "pw", guest, none,
                [&](int& q) {
                    q = base + 1;
                    return std::string("127.0.0.1");
                },
                now);
            if (!w.empty()) printf("     %s\n", w.c_str());
            printf("     %.1f MB passed for %.1f MB\n", double(line.passed) / 1048576, double(p->bytes) / 1048576);
            Check(w.empty() && line.passed < p->bytes + (1 << 20), "a broken connection carries on where it was");
        }
        {
            Line line(base + 2, port, 5e7, 1);
            line.spoil = true;
            fresh();
            Progress now;
            const auto w = TakeAll(
                {want}, "pw", guest, none,
                [&](int& q) {
                    q = base + 2;
                    return std::string("127.0.0.1");
                },
                now);
            Check(w == Taker::Bad && !Have(guest, "good-mod", p->hash), "damaged files are thrown away");
        }
        {
            fresh();
            Progress now;
            Line line(base + 3, port, 1e6, 5);
            std::thread c([&] {
                Sleep(700);
                now.cancel = true;
            });
            const double t0 = Line::Now();
            const auto w = TakeAll(
                {want}, "pw", guest, none,
                [&](int& q) {
                    q = base + 3;
                    return std::string("127.0.0.1");
                },
                now);
            c.join();
            Check(w == "cancelled" && Line::Now() - t0 < 1500, "cancelling works at once");
        }
        {
            ModInfo other = want;
            other.hash = std::string(64, 'b');
            fresh();
            Progress now;
            const auto w = TakeAll(
                {other}, "pw", guest, none,
                [&](int& q) {
                    q = port;
                    return std::string("127.0.0.1");
                },
                now);
            Check(w.find("changed") != std::string::npos, "only what is offered");
        }
    }
    const std::tuple<double, double, const char*> lines[]{{250e3, 40., "a 2 Mbit line"},
                                                          {1.25e6, 20., "a 10 Mbit line"},
                                                          {2.5e6, 30., "a 20 Mbit line"},
                                                          {6.25e6, 60., "a 50 Mbit line far away"}};
    for (int k = 0; k < 4; ++k)
        if (!part || part == (k < 2 ? 2 : 3)) {
            const auto [rate, ms, name] = lines[k];
            bool good = false;
            for (int tries = 0; tries < 2 && !good; ++tries) {  // a busy PC can spoil one measurement
                Line line(base + 4, port, rate, ms);
                const double s = run(base + 4, name), used = double(line.passed) / s / rate;
                const double wait = line.sum / std::max(1, int(line.count));
                printf("     %.0f%% of the line used, queue %.0f ms on average, %.0f at worst\n", used * 100, wait,
                       double(line.worst));
                good = used > 0.7 && wait < 180;
            }
            Check(good, "used well without a long queue");
        }
    if (part < 2) {
        host.limit = 3 << 20;
        {
            const double s = run(port, "with a limit of 3 MB/s");
            Check(s > 1.7 && s < 3.5, "the host's limit holds");
        }
        host.limit = 12 << 20;
        host.players = 2;
        {
            std::vector<std::thread> many;
            std::atomic<int> good{0}, waited{0};
            for (int k = 0; k < 9; ++k)
                many.emplace_back([&, k] {
                    std::error_code x;
                    const fs::path g = root / ("many" + std::to_string(k));
                    fs::remove_all(g, x);
                    Progress now;
                    std::thread watch;
                    std::atomic<bool> done{false};
                    watch = std::thread([&] {
                        bool w = false;
                        while (!done) {
                            w |= now.waiting;
                            Sleep(2);
                        }
                        waited += w;
                    });
                    std::string why;
                    for (int q = 0; q < 20; ++q) {
                        why = TakeAll(
                            {want}, "pw", g, none,
                            [&](int& a) {
                                a = port;
                                return std::string("127.0.0.1");
                            },
                            now);
                        if (why.empty()) break;
                        Sleep(200);
                    }
                    good += why.empty();
                    done = true;
                    watch.join();
                    fs::remove_all(g, x);
                });
            for (auto& t : many) t.join();
            printf("     %d waited for their turn\n", int(waited));
            host.limit = 0;
            host.players = 6;
            Check(good == 9 && waited > 0 && host.Busy() == 0, "many at once all get it");
        }
        {
            fresh();
            Progress now;
            Line line(base + 5, port, 5e5, 5);
            std::string w;
            std::thread t([&] {
                w = TakeAll(
                    {want}, "pw", guest, none,
                    [&](int& q) {
                        q = base + 5;
                        return std::string("127.0.0.1");
                    },
                    now);
            });
            Sleep(800);
            const auto t0 = GetTickCount64();
            server.Stop();
            Check(GetTickCount64() - t0 < 1500, "the host can stop at any time");
            now.cancel = true;
            t.join();
        }
        {
            for (int k = 0; k < 4; ++k)
                Put(guest / "synced" / "m" / std::to_string(k) / "mod.ini", std::string(1000, 'x'));
            for (int k = 0; k < 4; ++k) {
                fs::last_write_time(guest / "synced/m" / std::to_string(k),
                                    fs::file_time_type::clock::now() - std::chrono::hours(9 - k));
            }
            fs::remove_all(guest / "synced/good-mod", e);
            Used(guest / "synced/m/0");
            Tidy(guest, 2500);
            Check(fs::exists(guest / "synced/m/0") && fs::exists(guest / "synced/m/3") &&
                      !fs::exists(guest / "synced/m/1"),
                  "old downloads make room");
        }
    }
    fs::remove_all(root, e);
    printf("share: %d failures\n", fails);
    return fails != 0;
}
