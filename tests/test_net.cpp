#include "../core/net.h"
#include <cstdio>
#include <random>
using namespace net;
static int fails;

static void Check(bool ok, const char* w) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", w);
    fails += !ok;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const int port = 38777;
    Rows rows, back{{"a\tb", "c\\\n", ""}, {"", "x"}};
    Check(Unpack(Pack(back), rows) && rows == back, "text survives packing");
    Check(!Unpack("a\\", rows) && !Unpack("a\\q\n", rows) && !Unpack("abc", rows), "damaged text is refused");
    for (const char* s : {"1.2.3.4", " play.example.com:27015 ", "localhost:1"}) Check(ParseAddress(s).has_value(), s);
    for (const char* s : {"", "a b", "1.2.3.4?game=x", "x:0", "x:99999", "x:1:2", "x/../y", "-x", "1.2.3.4:77a"})
        Check(!ParseAddress(s), "a bad address is refused");
    Check(Clean("a\nb\x01 \xE2\x80\xAE"
                "c  ",
                64) == "a b   c" &&
              Clean("\xff\xfe", 5).size() < 16 && Clean(std::string(500, 'x'), 10).size() == 10,
          "names are made safe to show");
    Info i;
    i.name = "Alice's \"server\"\t!";
    i.map = "Pottsville";
    i.about = "Bhop";
    i.build = "27282489";
    i.players = 1;
    i.max = 8;
    i.steam = true;
    i.mods = {{"source-movement", "Source Movement", "1.0.0", "https://example.com/x", {{"sv_airaccelerate", "100"}}},
              {"bad id!", "x", "1", "", {}},
              {"m2", "Two", "2", "javascript:alert(1)", {}}};
    Server s;
    std::atomic<int> players{1};
    s.info = [&] {
        Info x = i;
        x.players = players;
        x.mods.erase(x.mods.begin() + 1);
        return x;
    };
    std::string seen;
    s.check = [&](const Join& j) {
        seen = j.steam + "|" + j.name + "|" + j.ticket + "|" + j.address;
        return j.steam == "13" ? std::string("You are banned") : std::string();
    };
    Check(s.Start(port, "hunter2"), "server starts");
    {
        Server t;
        t.info = s.info;
        t.check = s.check;
        Check(!t.Start(port, ""), "a port in use is noticed");
    }
    Info got;
    std::string e;
    {
        Client c;
        s.alive = [] { return false; };
        Check(!c.Ask("127.0.0.1", port, got, e), "a game that hangs does not answer for its server");
        s.alive = nullptr;
        e.clear();
    }
    {
        Client c;
        Check(c.Ask("127.0.0.1", port, got, e), "info arrives");
    }
    Check(got.name == i.name.substr(0, 16) + " !" || got.name.find("server") != std::string::npos, "name");
    Check(got.mods.size() == 2 && got.mods[0].settings.size() == 1 && got.mods[0].settings[0].second == "100" &&
              got.mods[1].url.empty() && got.password,
          "mods and settings");
    {
        Info x;
        Check(!Read(Write(i), x, e) || x.mods.size() == 2, "a mod with a strange id is dropped");
        Info open = i, y;
        open.open = true;
        Check(!x.open && Read(Write(open), y, e) && y.open, "whether client mods are allowed");
    }
    {
        Info a, x;
        a.name = "n";
        a.notes = {
            {"all.map.name", "kz_a"}, {"map.name", "no"}, {"all.BAD", "no"}, {"all.long", std::string(900, 'x')}};
        Check(Read(Write(a), x, e) && x.notes.size() == 2 && x.notes[0].second == "kz_a" &&
                  x.notes[1].second.size() == 300,
              "texts for everybody: named right, and short");
        for (int n = 0; n < 99; ++n) a.notes.push_back({"all.n" + std::to_string(n), "1"});
        Check(Read(Write(a), x, e) && x.notes.size() == kMostNotes, "and not too many");
    }
    Join j;
    j.steam = "42";
    j.name = "Bob";
    j.ticket = "abcd";
    j.mods = {{"source-movement", "1.0.0"}, {"m2", "2"}};
    auto join = [&](const char* pw, Join w) {
        Client c;
        Info x;
        std::string err;
        if (!c.Ask("127.0.0.1", port, x, err)) return "ask:" + err;
        const std::string t = c.Enter(x, pw, w, err);
        return t.empty() ? err : "ok:" + t;
    };
    std::string r = join("hunter2", j);
    Check(r.starts_with("ok:") && seen == "42|Bob|abcd|127.0.0.1", "a player gets a pass");
    const std::string token = r.substr(3);
    Check(!s.Use("0123") && !s.Use(""), "a made-up pass fails");
    auto p = s.Use(token);
    Check(p && p->steam == "42" && p->name == "Bob", "a pass works");
    Check(!s.Use(token), "but only once");
    Join full = j;
    full.responder = std::string(9000, 'r') + "end";
    p = s.Use(join("hunter2", full).substr(3));
    Check(p && p->responder == full.responder, "the responder comes along");
    full.responder.resize(60000, 'x');
    r = join("hunter2", full);
    p = r.starts_with("ok:") ? s.Use(r.substr(3)) : std::nullopt;
    Check(!p || p->responder.size() <= kMaxResponder, "up to a limit");
    Join old = j;
    old.mods[0].second = "0.9";
    Check(join("hunter2", old) == "You need Source Movement 1.0.0", "an old mod is refused");
    Join ban = j;
    ban.steam = "13";
    Check(join("hunter2", ban) == "You are banned", "a ban");
    Join odd = j;
    odd.steam = "4x";
    Check(join("hunter2", odd) == "Invalid player", "a strange id is refused");
    players = 8;
    Check(join("hunter2", j) == "The server is full", "full");
    players = 1;
    {
        bool all = true;
        for (int k = 0; k < 5; ++k) all &= join("wrong", j) == "Wrong password";
        Check(all, "wrong password");
        Check(join("hunter2", j).starts_with("Too many"), "guessing is slowed down");
    }
    {
        auto f = Discover(400, "127.0.0.1");
        Check(f.size() == 1 && f[0].port == port, "found on the local network");
    }
    std::mt19937 rng(7);
    for (int k = 0; k < 150; ++k) {
        Socket c = Connect("127.0.0.1", port, GetTickCount64() + 1000);
        if (!c) continue;
        std::string junk(rng() % 300, 0);
        for (char& x : junk) x = char(rng());
        if (k % 3 == 0) junk = "NM2U" + junk;
        if (k % 3 == 1) {
            junk = "NM2U";
            const uint32_t n = 0xffffffffu - rng() % 9;
            junk.append(reinterpret_cast<const char*>(&n), 4);
        }
        send(c.s, junk.data(), int(junk.size()), 0);
    }
    for (int k = 0; k < 20000; ++k) {
        std::string junk(rng() % 80, 0);
        for (char& x : junk) x = "server\t1\n\\nab0modset"[rng() % 21];
        if (Unpack(junk, rows) && !rows.empty()) {
            Info x;
            Read(rows, x, e);
        }
    }
    Check(true, "junk does no harm");
    {
        std::vector<Socket> hold;
        for (int k = 0; k < 12; ++k) hold.push_back(Connect("127.0.0.1", port, GetTickCount64() + 500));
        Client c;
        Info x;
        const bool busy = !c.Ask("127.0.0.1", port, x, e);
        Check(busy, "one address cannot take every connection");
    }
    Sleep(300);
    {
        Client c;
        Info x;
        Check(c.Ask("127.0.0.1", port, x, e), "and the server still answers afterwards");
    }
    const auto t0 = GetTickCount64();
    s.Stop();
    Check(GetTickCount64() - t0 < 6000 && !s.Running(), "stops");
    {
        Client c;
        Info x;
        Check(!c.Ask("127.0.0.1", port, x, e) && e == "The server does not answer", "nobody there");
    }
    printf("net: %d failures\n", fails);
    return fails != 0;
}
