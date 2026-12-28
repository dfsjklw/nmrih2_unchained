// The movement script itself, run as the game would run it.
#include "../engine/scripting/script.h"
#include <chrono>
#include <cmath>
#include <map>
using namespace script;
static int fails;
#define CHECK(c, ...)                         \
    do {                                      \
        bool ok = (c);                        \
        printf("%s  ", ok ? "ok  " : "FAIL"); \
        printf(__VA_ARGS__);                  \
        puts("");                             \
        fails += !ok;                         \
    } while (0)
static constexpr double U = 1.905, PI = 3.14159265358979;

struct V {
    double x, y, z;
};

static Engine e;
static std::map<std::string, double> physics;
static std::map<std::string, std::string> hud, cvars;
static bool jumpHeld, landed, answered = true;

static double Sp(const V& v) { return std::hypot(v.x, v.y); }

static void Go(V& v, double ax, double ay, double wish, bool ground, double dt) {
    Step s{};
    s.id = 1;
    s.mine = true;
    s.ground = ground;
    s.landed = landed;
    s.jump = jumpHeld;
    s.dt = dt;
    s.speed = wish;
    const double l = std::hypot(ax, ay);
    if (l > 0) {
        s.wx = ax / l;
        s.wy = ay / l;
    }
    s.side = 1;
    s.v[0] = v.x;
    s.v[1] = v.y;
    s.v[2] = v.z;
    answered &= e.Move(s);
    v = {s.v[0], s.v[1], s.v[2]};
}

// Optimal strafe: wish direction kept just inside the air cap, one tick at a time.
static double Strafe(double start, double secs, double fps) {
    V v{start, 0, 0};
    const double dt = 1 / fps, wish = 400;
    for (int i = 0; i < int(secs * fps + .5); ++i) {
        const double s = Sp(v), a = std::min(10 * wish * dt, 30 * U),
                     ang = std::atan2(v.y, v.x) + std::acos(std::clamp((30 * U - a) / s, -1.0, 1.0));
        Go(v, std::cos(ang), std::sin(ang), wish, false, dt);
    }
    return Sp(v);
}

int main(int, char** argv) {
    std::vector<std::string> log;
    e.host.log = [&](const std::string& s) {
        log.push_back(s);
        printf("     log: %s\n", s.c_str());
    };
    e.host.clients = [] { return std::vector<Client>{{1, "Me", "1", true, true}}; };
    e.host.now = [] { return 0.0; };
    e.host.getCvar = [](const std::string& n, double* d) {
        const auto i = cvars.find(n);
        if (i != cvars.end()) *d = atof(i->second.c_str());
        return i != cvars.end();
    };
    e.host.physics = [](const std::string& n, double d) { physics[n] = d; };
    e.host.hud = [](const std::string& n, const std::string& t, double, double, double, int) {
        hud[n.substr(n.rfind('/') + 1)] = t;
    };
    e.Load({{"source-movement", argv[1], "."}});
    CHECK(e.Count() == 1 && std::abs(physics["gravity"] - 800 * U) < 0.01 && physics["autojump"] == 1,
          "loads and sets gravity and auto jump");
    V v{0, 0, -123};
    for (int i = 0; i < 120; ++i) Go(v, 1, 0, 400, true, 1 / 60.);
    CHECK(std::abs(Sp(v) - 400) < 1e-2, "ground run converges to max speed: %.3f", Sp(v));
    CHECK(v.z == -123, "vertical speed is never touched");
    int n = 0;
    while (Sp(v) > 0 && n < 600) {
        Go(v, 0, 0, 400, true, 1 / 60.);
        ++n;
    }
    CHECK(n > 5 && n < 60, "friction stops fully with no input, in %d ticks", n);
    v = {900, 0, 0};
    for (int i = 0; i < 60; ++i) Go(v, 1, 0, 400, false, 1 / 60.);
    CHECK(v.x == 900, "holding W in the air neither gains nor loses speed: %.3f", v.x);
    v = {900, 0, 0};
    for (int i = 0; i < 60; ++i) Go(v, 0, 0, 400, false, 1 / 60.);
    CHECK(v.x == 900, "no air drag");
    v = {900, 0, 0};
    Go(v, 1, 0, 400, true, 1 / 60.);
    CHECK(v.x < 900, "ground friction applies over max speed: %.1f", v.x);
    jumpHeld = landed = true;
    v = {900, 0, 0};
    Go(v, 1, 0, 400, true, 1 / 60.);
    CHECK(v.x == 900, "held-jump landing frame costs nothing");
    jumpHeld = landed = false;
    v = {0, 0, 0};
    for (int i = 0; i < 60; ++i) Go(v, 0, 1, 400, false, 1 / 60.);
    CHECK(std::abs(v.y - 30 * U) < 1e-2, "straight air acceleration capped at 30 units: %.2f", v.y / U);
    const double s60 = Strafe(400, 2, 60), s240 = Strafe(400, 2, 240);
    CHECK(s60 > 480 && s240 > 480, "air strafing gains speed: 400 -> %.0f at 60fps, %.0f at 240fps", s60, s240);
    v = {1e5, 0, 0};
    Go(v, 0, 0, 0, false, 1 / 60.);
    CHECK(std::abs(Sp(v) - 3500 * U) < 1, "sv_maxvelocity clamps");
    const double before[3] = {700, 50, 0};
    double now[3] = {300, 0, 450};
    CHECK(e.Jump(1, true, before, now) && now[0] == 700 && now[1] == 50 && std::abs(now[2] - 268.328 * U) < 0.1,
          "a jump keeps its speed");
    CHECK(hud["speed"].size() && hud["stats"].starts_with("sync "), "the display is filled: %s | %s | %s",
          hud["speed"].c_str(), hud["pre"].c_str(), hud["stats"].c_str());
    cvars["ShowHud"] = "0";
    cvars["sv_gravity"] = "0";
    e.Fire("settings_changed");
    CHECK(hud["speed"].empty() && physics["gravity"] == 0, "settings apply at once");
    CHECK(answered, "every step was answered");
    const auto t0 = std::chrono::steady_clock::now();
    v = {400, 0, 0};
    for (int i = 0; i < 20000; ++i) Go(v, 0, 1, 400, i % 40 == 0, 1 / 60.);
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 20000;
    CHECK(us < 100, "one step takes %.1f microseconds", us);
    {  // The engine drops a script that fails, which would otherwise fail 60 times a second.
        namespace fs = std::filesystem;
        const fs::path d = fs::path("build") / "movetest";
        fs::create_directories(d);
        std::ofstream(d / "bad.luau") << "On(\"player_move\", function(m) m.nothing.x = 1 end)";
        e.Load({{"bad", d, "."}});
        log.clear();
        v = {5, 0, 0};
        answered = true;
        for (int i = 0; i < 50; ++i) Go(v, 1, 0, 400, true, 0.01);
        CHECK(!answered && v.x == 5 && log.size() <= 4,
              "a broken script is dropped, the game moves the player (%d log lines)", int(log.size()));
        fs::remove_all(d);
    }
    printf("%d failures\n", fails);
    return fails != 0;
}
