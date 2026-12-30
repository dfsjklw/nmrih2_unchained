// real nmrih 1 maps, if installed. draws a picture from a spawn point
#include "../sdk/overlay.h"
#include "../plugins/source-maps/src/sources.h"
#include <fstream>
#include <chrono>
#include <cstdio>
using namespace src;
static int g_fail;

static void Check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_fail += !ok;
}

// the baked light only, without the game's own
static void Draw(const Scene& S, F3 eyeS, float yawS, const wchar_t* file) {
    const int W = 960, H = 540;
    std::vector<uint32_t> img(size_t(W) * H, 0xff405060);
    std::vector<float> dep(img.size(), 1e9f);
    const Vec3 eye = S.P(eyeS);
    const double y = -yawS * 0.0174533, c = std::cos(y), s = std::sin(y), f = W / 2.0;
    std::map<int, Pixels> tex, pg;
    const auto& lin = ToLinear();
    for (auto& p : S.parts) {
        Vec3 o{};
        std::array<F3, 3> ax = Axes({});
        if (p.entity >= 0) {
            o = S.P(S.entities[p.entity].origin);
            if (!S.entities[p.entity].brush) ax = Axes(S.entities[p.entity].angles);
        }
        for (auto& b : p.batches) {
            const Material& m = S.materials[b.material];
            const Pixels *t = nullptr, *l = nullptr;
            if (m.texture >= 0) {
                auto& q = tex[m.texture];
                if (!q.w) q = Decode(S.textures[m.texture], 1);
                t = &q;
            }
            if (m.page >= 0) {
                auto& q = pg[m.page];
                if (!q.w) q = Decode(S.pages[m.page], 0);
                l = &q;
            }
            for (size_t i = 0; i + 2 < b.tris.size(); i += 3) {
                struct V {
                    double x, y, z, u, v, a, b;
                };

                std::vector<V> in, out;
                Vec3 w[3];
                for (int k = 0; k < 3; ++k) {
                    const int n = b.tris[i + k];
                    Vec3 q = b.pos[n];
                    if (p.entity >= 0) {
                        const F3 r = Turn(ax, F3{float(q.x), float(-q.y), float(q.z)});
                        q = {r.x + o.x, -r.y + o.y, r.z + o.z};
                    }
                    w[k] = q;
                    const double dx = q.x - eye.x, dy = q.y - eye.y;
                    in.push_back(
                        {-dx * s + dy * c, q.z - eye.z, dx * c + dy * s, b.uv[n].u, b.uv[n].v, b.uv2[n].u, b.uv2[n].v});
                }
                {
                    const Vec3 u{w[1].x - w[0].x, w[1].y - w[0].y, w[1].z - w[0].z},
                        v{w[2].x - w[0].x, w[2].y - w[0].y, w[2].z - w[0].z};
                    const double d = (u.y * v.z - u.z * v.y) * (eye.x - w[0].x) +
                                     (u.z * v.x - u.x * v.z) * (eye.y - w[0].y) +
                                     (u.x * v.y - u.y * v.x) * (eye.z - w[0].z);
                    if (d > 0 && !m.twoSided) continue;
                }
                for (int k = 0; k < 3; ++k) {
                    const V &q = in[k], &r = in[(k + 1) % 3];
                    if (q.z > 5) out.push_back(q);
                    if ((q.z > 5) != (r.z > 5)) {
                        const double t2 = (5 - q.z) / (r.z - q.z);
                        out.push_back({q.x + (r.x - q.x) * t2, q.y + (r.y - q.y) * t2, 5, q.u + (r.u - q.u) * t2,
                                       q.v + (r.v - q.v) * t2, q.a + (r.a - q.a) * t2, q.b + (r.b - q.b) * t2});
                    }
                }
                for (size_t k = 2; k < out.size(); ++k) {
                    V v[3] = {out[0], out[k - 1], out[k]};
                    double sx[3], sy[3];
                    for (int q = 0; q < 3; ++q) {
                        sx[q] = W / 2 + v[q].x / v[q].z * f;
                        sy[q] = H / 2 - v[q].y / v[q].z * f;
                    }
                    const double ar = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
                    if (std::abs(ar) < 1e-6) continue;
                    const int x0 = int(std::clamp(std::min({sx[0], sx[1], sx[2]}), 0., W - 1.)),
                              x1 = int(std::clamp(std::max({sx[0], sx[1], sx[2]}), 0., W - 1.)),
                              y0 = int(std::clamp(std::min({sy[0], sy[1], sy[2]}), 0., H - 1.)),
                              y1 = int(std::clamp(std::max({sy[0], sy[1], sy[2]}), 0., H - 1.));
                    for (int yy = y0; yy <= y1; ++yy)
                        for (int xx = x0; xx <= x1; ++xx) {
                            const double b1 = ((xx - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (yy - sy[0])) / ar,
                                         b2 = ((sx[1] - sx[0]) * (yy - sy[0]) - (xx - sx[0]) * (sy[1] - sy[0])) / ar,
                                         b0 = 1 - b1 - b2;
                            if (b0 < 0 || b1 < 0 || b2 < 0) continue;
                            const double iz = b0 / v[0].z + b1 / v[1].z + b2 / v[2].z;
                            const float z = float(1 / iz);
                            float& d = dep[size_t(yy) * W + xx];
                            if (z >= d) continue;
                            auto mix = [&](double V::* q) {
                                return (b0 * v[0].*q / v[0].z + b1 * v[1].*q / v[1].z + b2 * v[2].*q / v[2].z) / iz;
                            };
                            auto look = [](const Pixels& q, double u, double vv) {
                                u -= std::floor(u);
                                vv -= std::floor(vv);
                                return q.px[size_t(std::min(q.h - 1, int(vv * q.h))) * q.w +
                                            std::min(q.w - 1, int(u * q.w))];
                            };
                            const uint32_t tc = t ? look(*t, mix(&V::u), mix(&V::v)) : 0xffffffff;
                            if ((m.look == Look::Mask && tc >> 24 < 128) ||
                                (m.look == Look::Blend && (tc >> 24) * m.alpha < 128))
                                continue;
                            const uint32_t e = l ? look(*l, mix(&V::a), mix(&V::b)) : tc;
                            uint32_t px = 0xff000000;
                            for (int q = 0; q < 3; ++q)
                                px |= uint32_t(ToSrgb(lin[e >> (8 * q) & 255] * m.glow[q] *
                                                      (l ? S.pageRange[m.page] : 1) * 3.f))
                                      << (16 - 8 * q);
                            img[size_t(yy) * W + xx] = px;
                            d = z;
                        }
                }
            }
        }
    }
    Gdiplus::Bitmap bm(W, H, W * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(img.data()));
    CLSID png;
    CLSIDFromString(L"{557cf406-1a04-11d3-9a73-0000f81ef32e}", &png);
    bm.Save(file, &png);
}

// teleports to each trigger, uses each button, and counts the steps that finish without help
static void Play(const Files& fs, const Scene& S, const std::filesystem::path& bsp, uint32_t seed, int& steps,
                 int& alone, bool verbose) {
    std::optional<Nmo> n;
    if (const auto f = Companion(fs, bsp, ".nmo")) n = LoadNmo(*f);
    Game g(S, n, seed);
    if (const auto f = Companion(fs, bsp, "_english.txt")) g.words = LoadWords(*f);
    if (verbose) g.say = [](const std::string& t) { printf("       %s\n", t.c_str()); };
    g.Start();
    Player p;
    const auto sp = g.Spawn();
    if (sp) p.feet = sp->first;
    p.eye = p.feet + F3{0, 0, 64};
    p.look = {1, 0, 0};
    auto run = [&](double t) {
        for (; t > 0; t -= 0.1) {
            g.Tick(0.1, p);
            for (auto& x : g.st) x.dirty = false;
        }
    };
    run(3);
    if (verbose) {
        const auto t0 = GetTickCount64();
        for (int k = 0; k < 2000; ++k) {
            g.Tick(0.001, p);
            for (auto& x : g.st) x.dirty = false;
        }
        printf("     one frame of logic: %.3f ms\n", (GetTickCount64() - t0) / 2000.0);
    }
    if (!n) return;
    for (int guard = 0; guard < 80 && !g.Done(); ++guard) {
        const int was = g.StepNumber();
        const bool ex = g.Extracting();
        auto moved = [&] { return g.StepNumber() != was || g.Extracting() != ex || g.Done(); };
        ++steps;
        bool self = false;
        for (int pass = 0; pass < 3 && !self; ++pass)
            for (size_t i = 0; i < S.entities.size() && !self; ++i) {
                const Entity& e = S.entities[i];
                if (e.part < 0 || !g.st[i].alive || !g.st[i].on) continue;
                const auto& c = e.cls;
                const Part& pt = S.parts[e.part];
                const F3 at = g.Where(int(i)) * ((pt.lo + pt.hi) * 0.5f);
                if (c == "trigger_once" || c == "trigger_multiple" || c == "func_nmrih_extractionzone") {
                    p.feet = at;
                    run(0.2);
                } else if (c.starts_with("trigger_progress") || c == "trigger_keypad" || c == "func_button" ||
                           c == "func_door_rotating" || c == "prop_door_rotating" || c.starts_with("func_breakable")) {
                    p.eye = at + F3{0.1f, 0, 0};
                    p.look = {-1, 0, 0};
                    p.feet = {0, 0, 90000};
                    if (c.starts_with("trigger_p") || c == "trigger_keypad") {
                        p.useHeld = true;
                        run(std::min(20.f, e.Num("use_length", 5)) + 0.5);
                        p.useHeld = false;
                    } else if (c.starts_with("func_br")) {
                        for (int k = 0; k < 12; ++k) {
                            p.attack = true;
                            g.Tick(0.01, p);
                        }
                        p.attack = false;
                    } else {
                        p.use = true;
                        g.Tick(0.05, p);
                        p.use = false;
                    }
                    run(0.1);
                }
                self = moved();
            }
        if (!self) {
            run(40);
            self = moved();
        }
        if (self)
            ++alone;
        else if (!g.Complete())
            break;
        run(0.2);
    }
    if (!g.Done()) {
        printf("FAIL objectives cannot be finished\n");
        ++g_fail;
    }
}

struct Toy {
    Scene s;
    std::optional<Game> g;
    std::vector<Act> acts;
    Player p;

    // a box of this half size, or none
    int Add(std::initializer_list<std::pair<std::string, std::string>> keys, F3 at = {}, F3 half = {}) {
        Entity e;
        for (auto& k : keys) {
            if (k.first == "classname") e.cls = k.second;
            if (k.first == "targetname") e.name = k.second;
            e.keys.push_back(k);
        }
        e.origin = at;
        e.health = e.Num("health");
        if (half.x) {
            Part q;
            q.entity = int(s.entities.size());
            q.lo = half * -1;
            q.hi = half;
            q.hulls = {{{{1, 0, 0}, half.x},
                        {{-1, 0, 0}, half.x},
                        {{0, 1, 0}, half.y},
                        {{0, -1, 0}, half.y},
                        {{0, 0, 1}, half.z},
                        {{0, 0, -1}, half.z}}};
            e.brush = true;
            e.part = int(s.parts.size());
            s.parts.push_back(q);
        }
        s.entities.push_back(e);
        return int(s.entities.size()) - 1;
    }

    void Go(double t) {
        p.eye = p.feet + F3{0, 0, 64};
        if (!g) {
            g.emplace(s, std::nullopt, 7);
            g->npcs = g->items = true;
            g->act = [this](const Act& a) { acts.push_back(a); };
            g->Start();
        }
        for (; t > 1e-6; t -= 0.05) g->Tick(0.05, p);
    }

    int Count(Act::What w) const {
        return int(std::count_if(acts.begin(), acts.end(), [&](auto& a) { return a.what == w; }));
    }
};

static void Entities() {
    const F3 box{32, 32, 32}, far1{5000, 0, 0};
    {
        Toy t;
        t.p.feet = far1;
        t.Add({{"classname", "trigger_once"}, {"spawnflags", "1"}, {"OnStartTouch", "rel,Trigger,,0.5,-1"}}, {}, box);
        t.Add({{"classname", "logic_relay"}, {"targetname", "rel"}, {"OnTrigger", "door,Open,,0,-1"}});
        const int d = t.Add({{"classname", "func_door"},
                             {"targetname", "door"},
                             {"movedir", "-90 0 0"},
                             {"speed", "100"},
                             {"wait", "-1"},
                             {"lip", "0"}},
                            {300, 0, 0}, box);
        for (auto& e : t.s.entities)
            for (auto& [k, v] : e.keys) k = Low(k);
        t.Go(1);
        Check(t.g->Where(d).t.z == 0, "a door stays shut until it is told to open");
        t.p.feet = {0, 0, -20};
        t.Go(0.4);
        Check(t.g->Where(d).t.z == 0, "an output waits for its delay");
        t.Go(2);
        Check(t.g->Where(d).t.z > 55, "trigger, relay and door work together");
    }
    {
        Toy t;
        t.p.feet = {0, 0, -20};
        t.Add({{"classname", "trigger_hurt"}, {"spawnflags", "1"}, {"damage", "10"}}, {}, box);
        t.Add({{"classname", "trigger_push"}, {"spawnflags", "1"}, {"pushdir", "0 90 0"}, {"speed", "200"}}, {}, box);
        t.Go(1.2);
        Check(t.Count(Act::Hurt) >= 2 && t.Count(Act::Hurt) <= 4, "trigger_hurt hurts twice a second");
        Check(std::abs(t.g->bodies[0].push.y - 200) < 1 && std::abs(t.g->bodies[0].push.x) < 1, "trigger_push pushes");
        t.p.feet = far1;
        t.Go(0.1);
        Check(Len(t.g->bodies[0].push) == 0, "and stops when they leave");
    }
    {
        Toy t;
        t.p.feet = far1;
        t.Add({{"classname", "trigger_teleport"}, {"spawnflags", "1"}, {"target", "there"}}, {}, box);
        t.Add({{"classname", "info_teleport_destination"}, {"targetname", "there"}}, {900, 0, 0});
        t.Go(0.1);
        t.p.feet = {0, 0, -20};
        t.Go(0.1);
        const bool one = t.Count(Act::Teleport) >= 1;
        Check(one && t.acts.back().at.x == 900, "trigger_teleport knows where to");
    }
    {
        Toy t;
        t.p.feet = far1;
        const int train = t.Add({{"classname", "func_tracktrain"},
                                 {"targetname", "tr"},
                                 {"target", "p1"},
                                 {"startspeed", "100"},
                                 {"speed", "100"},
                                 {"wheels", "50"},
                                 {"height", "0"}},
                                {}, box);
        const int rider = t.Add({{"classname", "func_brush"}, {"parentname", "tr"}}, {0, 0, 40}, {8, 8, 8});
        t.Add({{"classname", "path_track"}, {"targetname", "p1"}, {"target", "p2"}});
        t.Add({{"classname", "path_track"}, {"targetname", "p2"}, {"onpass", "r,Trigger,,0,-1"}}, {200, 0, 0});
        t.Add({{"classname", "logic_relay"}, {"targetname", "r"}, {"ontrigger", "x,ForceSpawn,,0,-1"}});
        t.Add({{"classname", "point_template"}, {"targetname", "x"}, {"template01", "crate"}});
        t.Add({{"classname", "func_brush"}, {"targetname", "crate"}}, {0, 400, 0}, box);
        t.Add({{"classname", "logic_auto"}, {"onmapspawn", "tr,StartForward,,0,-1"}});
        t.Go(1);
        const float x = t.g->Where(train).t.x;
        Check(x > 60 && x < 130, "a train runs at its speed");
        Check(std::abs(t.g->Where(rider).t.x - x) < 1 && std::abs(t.g->Where(rider).t.z - 40) < 1,
              "what is parented to it comes along");
        int seen = 0;
        const auto crates = [&] {
            seen = 0;
            for (size_t i = 0; i < t.g->ents.size(); ++i)
                seen += t.g->ents[i].name.starts_with("crate") && t.g->Visible(int(i));
        };
        crates();
        Check(!seen, "a template's things are not there at first");
        t.Go(3);
        crates();
        Check(seen == 1, "passing a track makes them");
    }
    for (auto [tool, job] : {std::pair{"tool_welder", "|Weld"}, {"tool_extinguisher", "|Extinguish"}, {"me_abrasivesaw", "|Cut"}}) {
        Toy t;
        const int at = t.Add({{"classname", "trigger_progress_weapon"},
                              {"valid_weapon1", tool},
                              {"use_length", "2"},
                              {"ontrigger", "gate,kill,,0,-1"}},
                             {40, 0, 64}, {8, 8, 8});
        const int gate = t.Add({{"classname", "func_brush"}, {"targetname", "gate"}}, {500, 0, 0}, {8, 8, 8});
        t.p.look = {1, 0, 0};
        t.Go(0.2);
        Check(t.g->Prompt() == std::string("|H0") + job, "says what holding E does");
        t.p.use = t.p.useHeld = true;
        t.Go(1);
        const std::string half = t.g->Prompt();
        Check(half > "|H40" && half < "|H60", "and how far along it is");
        t.Go(1.3);
        Check(!t.g->st[gate].alive && at >= 0, "empty hands do the job of a tool");
    }
    {
        Toy t;
        t.p.feet = far1;
        for (int k = 0; k < 40; ++k)
            t.Add({{"classname", "random_spawner"},
                   {"fa_870", "50"},
                   {"ammobox_9mm", "50"},
                   {"ammo_fill_pct_min", "50"},
                   {"ammo_fill_pct_max", "50"}});
        t.Add({{"classname", "npc_nmrih_shamblerzombie"}}, {50, 0, 0});
        t.Go(0.2);
        int guns = 0, right = 0;
        for (auto& a : t.acts)
            if (a.what == Act::Loot) {
                guns += a.text == "fa_870";
                right += (a.text == "fa_870" || a.text == "ammobox_9mm") && a.b == 0.5f;
            }
        Check(right == 40 && guns > 8 && guns < 32, "random spawners lay out items by their chances");
        Check(t.Count(Act::Npc) == 1, "zombies ask for a body");
    }
    {
        const auto zone = [](Toy& t, const char* name, const char* density, F3 at) {
            return t.Add({{"classname", "func_zombie_spawn"}, {"targetname", name}, {"spawn_density", density}}, at, {250, 250, 4});
        };
        const auto alive = [](Toy& t, int maker) {
            int n = 0;
            for (auto& s : t.g->st) n += s.alive && s.kind == Game::Npc && s.maker == maker;
            return n;
        };
        Toy t;
        t.p.feet = {-900, 0, 0};
        const int near1 = zone(t, "near", "1", {0, 0, 40}), off = zone(t, "off", "1", {0, 600, 40}),
                  away = zone(t, "away", "1", {9000, 0, 40});
        t.Add({{"classname", "overlord_zombie_helper"}, {"targetname", "helper"}});
        t.Add({{"classname", "func_no_zombie_spawn"}}, {0, 600, 0}, {300, 300, 60});
        for (int k = 0; k < 60; ++k) t.Add({{"classname", "npc_nmrih_shamblerzombie"}}, {-5000, float(k * 60), 0});
        t.Go(0);
        t.g->floor = [](F3 p, float) { return p.z; };
        t.Go(20);
        Check(alive(t, near1) == 7, "zones over the floor fill up next to placed zombies");
        Check(!alive(t, away) && !alive(t, off), "zones stay empty far away and where spawning is barred");
        const int before = alive(t, near1);
        for (int k = int(t.g->st.size()) - 1; k >= 0; --k)
            if (t.g->st[k].alive && t.g->st[k].maker == near1) {
                t.g->Died(k);
                break;
            }
        t.Go(5);
        Check(alive(t, near1) == before - 1, "killed ones stay dead in small rooms");
        t.g->Input("helper", "InputSpawn", "6");
        t.Go(12);
        Check(alive(t, -1) == 66, "the helper spawns on command");
    }
    {
        Toy t;
        t.p.feet = far1;
        const auto maker = [&](const char* flags, F3 at) {
            return t.Add({{"classname", "npc_template_maker"}, {"templatename", "body"}, {"spawnflags", flags}, {"spawnfrequency", "1"},
                          {"maxnpccount", "2"}, {"maxlivechildren", "4"}, {"radius", "256"}}, at);
        };
        t.Add({{"classname", "npc_nmrih_runnerzombie"}, {"targetname", "body"}, {"spawnflags", "2048"}});
        const int some = maker("16", {0, 0, 0}), endless = maker("304", {3000, 0, 0});
        t.Go(0);
        t.g->floor = [](F3 p, float) { return p.z; };
        t.Go(1);
        bool there = false;
        for (auto& a : t.acts) there |= a.what == Act::Npc && Len(a.at) < 1;
        Check(there, "makers start at once and ignore their radius without the flag");
        for (int k = 0; k < 10; ++k) {
            t.Go(1);
            for (size_t n = 0; n < t.g->st.size(); ++n)
                if (t.g->st[n].alive && t.g->st[n].maker == some) t.g->Moved(int(n), {0, 500.f + k * 100, 0});
        }
        Check(t.g->st[some].count == 2 && t.g->st[some].full, "makers stop when they are used up");
        Check(t.g->st[endless].count == 4 && !t.g->st[endless].full, "endless makers keep their living ones up");
    }
    {
        Toy t;  // the manhole in nmo_anxiety: a hole 40 wide in ground at 0
        t.s.lo = {-2000, -2000, -2000};
        const auto lid = [&](const char* name, const char* flags, F3 at) {
            return t.Add({{"classname", "func_physbox"}, {"targetname", name}, {"spawnflags", flags}}, at, {24, 24, 2});
        };
        const int a = lid("manhole", "573440", {0, 0, 2}), other = lid("other", "573440", {0, 60, 2}),
                  hung = lid("hung", "0", {500, 0, 2}), box2 = lid("box", "0", {900, 0, 2});
        t.Add({{"classname", "phys_ballsocket"}, {"attach1", "hung"}});
        t.Add({{"classname", "trigger_once"}, {"spawnflags", "1"}, {"onstarttouch", "box,Break,,0,-1"}}, {-800, 0, 0},
              {20, 20, 20});
        t.Add({{"classname", "trigger_once"}, {"spawnflags", "1"}, {"onstarttouch", "bang,Explode,,0.1,-1"}},
              {0, 0, -20}, {20, 20, 4});
        t.Add({{"classname", "env_physexplosion"}, {"targetname", "bang"}, {"targetentityname", "manhole"},
               {"magnitude", "100"}, {"radius", "25"}}, {0, 0, -14});
        t.p.feet = {0, 5, -300};
        t.p.look = {0, 0, 1};
        t.Go(0.1);
        t.g->floor = [](F3 q, float d) {
            const bool hole = std::abs(q.x) < 20 && std::abs(q.y) < 20;
            return !hole && q.z >= 0 && q.z <= d ? q.z : -1.f;
        };
        const auto at = [&](int i) { return t.g->Where(i).t; };
        for (float z = -160; z <= -88; z += 6) t.p.feet.z = z, t.Go(0.05);
        t.Go(1);
        Check(!t.g->st[a].frozen && at(a).z < 3 && std::abs(at(a).x) < 1, "the trigger frees the lid and it lands on the rim");
        Check(t.g->st[other].frozen, "a push meant for one thing leaves the rest alone");
        for (float z = -88; z < 0; z += 8) t.p.feet.z = z, t.Go(0.05);
        t.p.feet = {-200, 0, 0};
        t.Go(1);
        Check(std::hypot(at(a).x, at(a).y) > 25 && at(a).z < 3, "climbing up moves it off the hole");
        t.p.feet = {470, 0, 0};
        t.Go(0.5);
        Check(at(hung).x == 500, "what hangs on something stays");
        t.p.feet = {865, 0, 0};
        t.Go(0.5);
        Check(at(box2).x > 902 && at(box2).x < 920, "walking into something loose pushes it");
        t.p.feet = {at(box2).x - 50, 0, 0};
        t.p.look = Norm(at(box2) - t.p.feet - F3{0, 0, 64});
        t.Go(0.1);
        const auto tap = [&] { t.p.use = true, t.Go(0.05), t.p.use = false; };
        t.g->busy = [](int) { return true; };
        tap();
        Check(t.g->bodies[0].carrying < 0, "items of the game come first");
        t.g->busy = [](int) { return false; };
        tap();
        t.p.look = {1, 0, 0};
        t.Go(0.3);
        Check(t.g->bodies[0].carrying == box2 && std::abs(at(box2).z - 64) < 1 && std::abs(at(box2).y) < 1,
              "E lifts it to the middle of the view");
        Check(t.acts.back().what == Act::Carry && t.acts.back().a == 1, "and takes their hands");
        tap();
        t.Go(1);
        Check(t.g->bodies[0].carrying < 0 && at(box2).z < 3 && t.acts.back().a == 0, "E again drops it");
        t.p.feet = {at(box2).x - 50, 0, 0};
        t.p.look = Norm(at(box2) - t.p.feet - F3{0, 0, 64});
        tap();
        t.p.look = {1, 0, 0};
        t.Go(0.3);
        const float held = at(box2).x;
        t.p.keys = kAttack;
        t.Go(1);
        t.p.keys = 0;
        Check(at(box2).x > held + 60 && at(box2).z < 3, "attack throws it");
        t.g->st[a].grip.t = at(box2) + F3{0, 0, 4};
        t.g->st[a].boxed = false;
        t.p.feet = {-800, 0, -20};
        t.Go(1);
        Check(!t.g->st[box2].alive, "a map can break it");
        Check(at(a).z < 3, "what stood on a broken thing falls");
        t.g->way = [](F3, F3) { return 0.f; };
        const float x = at(a).x;
        t.p.feet = {x - 36, at(a).y, 0};
        t.Go(0.5);
        Check(at(a).x == x, "a wall stops it");
    }
    {
        Toy t;
        t.p.feet = {-60, 0, -64};
        t.p.look = {1, 0, 0};
        const int b = t.Add({{"classname", "item_inventory_box"},
                             {"targetname", "b"},
                             {"spawnempty", "1"},
                             {"onplayertakeitem", "c,Add,1,0,-1"}},
                            {}, box);
        t.Add({{"classname", "math_counter"}, {"targetname", "c"}, {"max", "1"}, {"onhitmax", "z,Kill,,0,-1"}});
        const int z = t.Add({{"classname", "func_brush"}, {"targetname", "z"}}, {0, 500, 0}, box);
        t.Add({{"classname", "logic_auto"},
               {"onmapspawn", "b,AddItem,fa_870,0,-1"},
               {"onmapspawn", "b,AddItem,item_pills,0,-1"},
               {"onmapspawn", "b,AddItem,item_pills,0,-1"}});
        t.Go(0.2);
        std::vector<int> shown;
        std::vector<std::string> got;
        t.g->box = [&](int, int i) { shown.push_back(i); return i >= 0; };
        bool room = false;
        t.g->take = [&](int, const std::string& c) { if (room) got.push_back(c); return room; };
        const auto tap = [&] { t.p.use = true; t.Go(0.05); t.p.use = false; };
        t.g->Pick(0, "fa_870");
        tap();
        t.Go(0.1);
        Check(shown == std::vector{b} && got.empty(), "a box shows what is in it and hands out nothing by itself");
        t.g->Pick(0, "item_pills");
        t.Go(0.1);
        Check(got.empty() && t.g->st[b].goods.size() == 3 && t.g->Visible(z), "it stays in there without room for it");
        room = true;
        t.g->Pick(0, "item_pills");
        t.g->Pick(0, "me_crowbar");
        t.Go(0.1);
        Check(got == std::vector<std::string>{"item_pills"} && shown.size() == 2 && t.g->st[b].goods.size() == 2,
              "you get what you pick, once, and only if it is there");
        Check(!t.g->Visible(z), "and the map hears of it");
        tap();
        t.Go(1);
        Check(shown.back() == -1, "E closes it");
        tap();
        t.p.feet = {-300, 0, -64};
        t.Go(0.1);
        t.g->Pick(0, "fa_870");
        Check(shown.back() == -1 && got.size() == 1, "so does walking off");
    }
    {
        Toy t;
        t.p.feet = {-80, 0, -64};
        t.p.look = {1, 0, 0};
        const int b = t.Add({{"classname", "func_breakable"}, {"health", "50"}, {"onbreak", "c,Add,1,0,-1"}}, {}, box);
        t.Add({{"classname", "math_counter"}, {"targetname", "c"}, {"max", "1"}, {"onhitmax", "z,Kill,,0,-1"}});
        const int z = t.Add({{"classname", "func_brush"}, {"targetname", "z"}}, {0, 500, 0}, box);
        t.Go(0.1);
        t.p.attack = true;
        t.p.damage = 30;
        t.Go(0.05);
        const bool still = t.g->Visible(b);
        t.Go(0.05);
        t.p.attack = false;
        t.Go(0.1);
        Check(still && !t.g->Visible(b) && !t.g->Visible(z), "a breakable breaks after its health and says so");
    }
}

int wmain(int argc, wchar_t** argv) {
    Entities();
    {
        namespace fs = std::filesystem;
        const fs::path t = fs::temp_directory_path() / "unchained_folders", own = t / "own" / "maps",
                       other = t / L"m\u00e4ps here";
        std::error_code ec;
        fs::create_directories(own, ec);
        fs::create_directories(other, ec);
        fs::remove(own / "folders.txt", ec);
        std::ofstream(other / "my_map.bsp");
        auto count = [&] {
            int n = 0;
            for (auto& m : FindLibrary({}, own).maps) n += m.name == L"my_map";
            return n;
        };
        Check(count() == 0, "an unknown folder is not searched");
        KnowFolder(own, other);
        KnowFolder(own, other);
        Check(count() == 1 && KnownFolders(own).size() == 1, "a folder is remembered once its map was opened");
    }  // a folder of installed games or "auto", output folder, maps...
    setvbuf(stdout, nullptr, _IONBF, 0);
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token;
    Gdiplus::GdiplusStartup(&token, &in, nullptr);
    const std::wstring where = argv[1];
    const Library lib =
        FindLibrary(where == L"auto" ? SteamCommon() : std::vector<std::filesystem::path>{where}, "none/maps");
    if (lib.maps.empty()) {
        printf("source maps: skipped, NMRiH 1 is not installed\n");
        return 0;
    }
    for (int i = 3; i < argc; ++i) try {
            const auto t0 = std::chrono::steady_clock::now();
            Files fs;
            for (auto& c : lib.content) fs.AddFolder(c);
            const auto t1 = std::chrono::steady_clock::now();
            std::filesystem::path file;
            if (std::filesystem::path(argv[i]).is_absolute()) file = argv[i];
            for (auto& m : lib.maps)
                if (m.name == argv[i]) file = m.file;
            if (i == 3) printf("     %d maps found\n", int(lib.maps.size()));
            if (file.empty()) {
                printf("     %ls is not installed, skipped\n", argv[i]);
                continue;
            }
            AddOwnFolder(fs, file);
            Scene S = Loader::LoadLit(fs, 2.2, file);
            const auto t2 = std::chrono::steady_clock::now();
            auto ms = [](auto a, auto b) {
                return int(std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count());
            };
            size_t v = 0, t = 0, b = 0, st = 0, tb = 0, bad = 0;
            for (auto& p : S.parts) {
                b += p.batches.size();
                st += p.solid.tris.size() / 3;
                for (auto& q : p.batches) {
                    v += q.pos.size();
                    t += q.tris.size() / 3;
                    for (int k : q.tris) bad += k < 0 || k >= int(q.pos.size());
                    for (auto& w : q.pos) bad += !std::isfinite(w.x + w.y + w.z);
                    if (S.materials[q.material].page >= 0)
                        for (auto& w : q.uv2) bad += !(w.u > -0.01 && w.u < 1.01 && w.v > -0.01 && w.v < 1.01);
                }
            }
            if (!S.sees.empty()) {
                int spots = 0, shown = 0, of = 0, blind = 0;
                for (auto& e : S.entities) {
                    if (e.cls.rfind("info_player", 0)) continue;
                    const F3 at = e.origin + F3{0, 0, 40};
                    const int in = S.clusterAt(at);
                    if (in < 0) continue;
                    ++spots;
                    std::vector<uint64_t> here;
                    S.clustersIn(at, at, here);
                    blind += !S.Sees(in, here);
                    for (size_t k = 0; k < S.parts.size(); ++k)
                        if (S.parts[k].entity < 0 && !S.parts[k].sky && int(k) != S.skyBox && !S.parts[k].in.empty())
                            ++of, shown += S.Sees(in, S.parts[k].in);
                }
                printf("     from %d starts %d%% of the map's parts are drawn\n", spots, of ? shown * 100 / of : 0);
                Check(!blind, "you see the place you stand in");
                int lost = 0;
                for (auto& e : S.entities)
                    if (e.part >= 0 && S.clusterAt(e.origin) >= 0) {
                        std::vector<uint64_t> in;
                        S.clustersIn(e.origin, e.origin, in);
                        lost += in.empty();
                    }
                Check(!lost, "things know where they are, to be hidden");
            }
            for (auto* l : {&S.textures, &S.pages})
                for (auto& q : *l)
                    for (auto& m : q.mips) tb += m.size();
            printf(
                "%ls: files %d ms, map %d ms, faces %d props %d ents %d ladders %d parts %d draws %d verts %d tris %d "
                "solid %d mats %d textures %d pages %d (%d MB) missing %d\n",
                argv[i], ms(t0, t1), ms(t1, t2), S.faces, S.props, int(S.entities.size()), int(S.ladders.size()),
                int(S.parts.size()), int(b), int(v), int(t), int(st), int(S.materials.size()), int(S.textures.size()),
                int(S.pages.size()), int(tb >> 20), S.missing);
            printf("     face sides %d %d / %d %d\n", S.sides[0][0], S.sides[0][1], S.sides[1][0], S.sides[1][1]);
            if (Nmo dummy; S.lightAt) {
                float lo = 99, hi = 0;
                int n = 0;
                for (auto& e : S.entities)
                    if (e.cls.starts_with("info_player") || e.cls.starts_with("item_")) {
                        const F3 l = S.lightAt(e.origin + F3{0, 0, 40});
                        const float m = std::max({l.x, l.y, l.z});
                        lo = std::min(lo, m);
                        hi = std::max(hi, m);
                        ++n;
                    }
                printf("     light on the player at %d places: %.3f to %.3f\n", n, lo, hi);
                Check(!n || (hi > 0.01f && std::isfinite(hi)), "the map's light can be asked for after loading");
            }
            {
                int br = 0;
                for (auto& e : S.entities) br += e.part >= 0 && (e.health > 0 || e.cls.starts_with("func_breakable"));
                size_t far3 = 0;
                for (auto& q : S.parts)
                    if (q.sky)
                        for (auto& b2 : q.batches) far3 += b2.tris.size() / 3;
                printf("     sky box %d, sky triangles %d, breakables %d, sounds %d\n", S.skyBox, int(far3), br,
                       int(S.sounds.size()));
            }
            Check(!bad && S.faces > 0 && st > 0, "map is complete and sound");
            if (GetEnvironmentVariableW(L"SHOW_MISSING", nullptr, 0)) printf("%s", S.missingNames.c_str());
            {
                int steps = 0, alone = 0;
                for (uint32_t seed = 1; seed <= 2; ++seed)
                    Play(fs, S, file, seed, steps, alone, seed == 1 && argc == 4);
                if (steps)
                    printf("     objectives: %d steps played, %d finished by the map's own logic\n", steps, alone);
            }
            if (std::wstring(argv[i]).starts_with(L"de_")) {
                for (auto& e : S.entities)
                    if (e.cls == "info_player_terrorist") {
                        Draw(S, e.origin + F3{0, 0, 64}, e.angles.yaw,
                             (std::filesystem::path(argv[2]) / (file.stem().wstring() + L".png")).c_str());
                        break;
                    }
            }
            for (auto& e : S.entities)
                if (e.cls == "info_player_nmrih") {
                    Draw(S, e.origin + F3{0, 0, 64}, e.angles.yaw,
                         (std::filesystem::path(argv[2]) / (file.stem().wstring() + L".png")).c_str());
                    break;
                }
        } catch (const std::exception& e) {
            printf("FAIL %ls: %s\n", argv[i], e.what());
            ++g_fail;
        }
    printf("source maps: %d failures\n", g_fail);
    return g_fail != 0;
}
