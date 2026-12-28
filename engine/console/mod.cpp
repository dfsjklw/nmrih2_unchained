// The console: turns on the game's own console, registers commands with it, and implements the cheats, which the Cheats
// mod adds to it. Cheats only work in games hosted on this machine.
#include "draw.h"
#include <atomic>
#include <mutex>
#include <set>
#include "../../sdk/unchained.h"
#include "../../sdk/game.h"
#include "../bridge.h"

extern char* Unchained_Image;  // the game; tests point it at a stand-in

namespace feature_console {

static const UnchainedApi* g_api;
static void* g_self;
static bool g_on;
static con::Console g_con;
static std::wstring g_dir;
static std::mutex g_lock;
static std::wstring g_corner;
static bool g_dirty;
static bool g_saveSoon, g_loading, g_skipChar;
#ifdef _MSC_VER
#pragma warning(disable : 4100)
#endif
static char* Base() {
    static char* b = reinterpret_cast<char*>(GetModuleHandleW(nullptr));
    return Unchained_Image ? Unchained_Image : b;
}

template <class F>
static F Fn(uint32_t rva) {
    return reinterpret_cast<F>(Base() + rva);
}

template <class F>
static F Virt(void* o, int slot) {
    return reinterpret_cast<F>((*static_cast<void***>(o))[slot / 8]);
}

template <class T>
struct Array {
    T* data;
    int num, max;
};

using FString = Array<wchar_t>;

static void Log(const char* fmt, ...) {
    char b[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    g_api->log(g_self, b);
}

static double Now() { return GetTickCount64() / 1000.0; }

static uint64_t Name(const char* s) {
    uint64_t n = 0;
    Fn<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&n, s, 1);
    return n;
}

static std::string Utf8(const std::wstring& w) {
    std::string s(size_t(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}

static std::optional<std::wstring> ReadText(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return {};
    std::string b(1 << 20, 0);
    b.resize(fread(b.data(), 1, b.size(), f));
    fclose(f);
    if (b.starts_with("\xef\xbb\xbf")) b.erase(0, 3);
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, b.data(), int(b.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, b.data(), int(b.size()), w.data(), int(w.size()));
    return w;
}

static void Print(const std::wstring& t);
static bool Open();

// ---- the player ---------------------------------------------------------------------------------
static void *g_char, *g_move;
static bool g_noclip, g_god, g_ammo, g_stamina, g_notarget, g_notargetSet, g_godSet;
static double g_speed = 1200, g_time = 1;
static Vec3 g_vel;
static double g_fps;

static bool Player() {
    void *c, *m;
    if (g_char && g_api->player(&c, &m) && c == g_char) return true;
    Print(L"Start a map first.");
    return false;
}

static bool Mine() {
    if (!Player()) return false;
    if (At<uint8_t>(g_char, off::LocalRole) == 3) return true;
    Print(L"Cheats only work in a game you host yourself.");
    return false;
}

static void* Controller() { return g_char ? At<void*>(g_char, off::PawnController) : nullptr; }

// The game's own developer commands. Retail builds do not create the object for the player, so make it on first use.
static void* Cheats() {
    void* pc = Controller();
    if (!pc) return nullptr;
    if (void* c = At<void*>(pc, off::OwnCheatManager)) return c;
    void* cls = Fn<void* (*)()>(off::CheatManagerClass)();
    void*& slot = At<void*>(pc, off::CheatManager);
    if (slot && At<void*>(slot, off::ObjectClass) == cls) return slot;
    void* made = Fn<void* (*)(void*, void*, uint64_t, int, void*, bool, void*, void*)>(off::NewObject)(
        pc, cls, 0, 0, nullptr, false, nullptr, nullptr);
    if (made) {
        slot = made;
        Log("made a cheat manager");
    }
    return made;
}

static void CheatF(int vt, float v) {
    if (void* c = Cheats()) Virt<void (*)(void*, float)>(c, vt)(c, v);
}

static void Cheat(int vt) {
    if (void* c = Cheats()) Virt<void (*)(void*)>(c, vt)(c);
}

// Calls a static script function of the engine, such as those of KismetStringLibrary.
struct Script {
    const wchar_t* library;
    const char* name;
    void *object = nullptr, *function = nullptr;

    bool operator()(void* params) {
        if (!function) {
            void* any = Fn<void* (*)()>(off::MaterialClass)();
            void* cls = static_cast<char*>(At<void**>(any, off::ClassChain)[0]) - off::ClassChain;
            object = Fn<void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*)>(
                off::StaticLoadObject)(cls, nullptr, library, nullptr, 0, nullptr, true, nullptr);
            if (object) function = Fn<void* (*)(void*, uint64_t)>(off::FindFunction)(object, Name(name));
        }
        if (!function) {
            Log("%s is not in this game", name);
            return false;
        }
        Virt<void (*)(void*, void*, void*)>(object, off::VtProcessEvent)(object, function, params);
        return true;
    }
};

static bool TimeScale(double v) {
    static Script s{L"/Script/Engine.Default__GameplayStatics", "SetGlobalTimeDilation"};

    struct {
        void* context;
        float value;
    } p{g_char, float(v)};

    return s(&p);
}

static std::wstring NameText(uint64_t n) {
    static Script s{L"/Script/Engine.Default__KismetStringLibrary", "Conv_NameToString"};

    struct {
        uint64_t name;
        FString out;
    } p{n, {}};

    if (!s(&p) || !p.out.data) return L"";
    std::wstring t(p.out.data, size_t(std::max(0, p.out.num - 1)));
    Fn<void (*)(void*)>(off::Free)(p.out.data);
    return t;
}

// ---- items --------------------------------------------------------------------------------------
static std::vector<std::wstring> g_items;
static bool g_itemsRead;  // "Type:Name", as the game calls them

static void ReadItems() {
    if (g_itemsRead || !g_char) return;
    g_itemsRead = true;
    const auto* types = Fn<Array<uint64_t>* (*)()>(off::ItemTypes)();
    void* manager = Fn<void* (*)()>(off::AssetManager)();
    if (!types || !manager) return;
    for (int i = 0; i < types->num && i < 200; ++i) {
        struct Id {
            uint64_t type, name;
        };

        Array<Id> ids{};
        Virt<bool (*)(void*, uint64_t, Array<Id>*, int)>(manager, off::VtAssetIdList)(manager, types->data[i], &ids, 0);
        const std::wstring type = ids.num ? NameText(types->data[i]) : L"";
        for (int k = 0; k < ids.num && k < 5000; ++k)
            if (const auto n = NameText(ids.data[k].name); !n.empty()) g_items.push_back(type + L":" + n);
        if (ids.data) Fn<void (*)(void*)>(off::Free)(ids.data);
    }
    std::sort(g_items.begin(), g_items.end());
    g_items.erase(std::unique(g_items.begin(), g_items.end()), g_items.end());
    Log("%d items in %d types", int(g_items.size()), types->num);
}

static void Give(const con::Args& a) {
    if (a.size() < 2) {
        Print(L"give <item>. Type part of a name after \"give \" to see what fits, Tab picks it.");
        return;
    }
    if (!Mine()) return;
    ReadItems();
    const std::wstring want = menu::Lower(a[1]);
    std::vector<std::wstring> fit;
    for (auto& i : g_items) {
        const std::wstring n = menu::Lower(i), s = n.substr(n.find(L':') + 1);
        if (n == want || s == want) {
            fit = {i};
            break;
        }
        if (s.find(want) != s.npos) fit.push_back(i);
    }
    if (fit.empty()) {
        Print(g_items.empty() ? L"Could not read the game's item list." : L"No item is called \"" + a[1] + L"\".");
        return;
    }
    if (fit.size() > 1) {
        Print(std::to_wstring(fit.size()) + L" items fit. Which one?");
        for (size_t i = 0; i < fit.size() && i < 30; ++i) Print(L"  " + fit[i].substr(fit[i].find(L':') + 1));
        if (fit.size() > 30) Print(L"  ...");
        return;
    }
    if (void* c = Cheats()) {
        FString s{fit[0].data(), int(fit[0].size()) + 1, int(fit[0].size()) + 1};
        Virt<void (*)(void*, const FString*)>(c, off::VtSpawnItem)(c, &s);
        Print(L"Dropped " + fit[0].substr(fit[0].find(L':') + 1) + L" in front of you.");
    }
}

// ---- hooks --------------------------------------------------------------------------------------
static bool (*oItem)(void*, void*);

static bool hkItem(void* set, void* data) {
    void* d = At<void*>(data, 8);
    if (g_ammo && g_on && g_char && d && At<void*>(set, off::ObjectOuter) == g_char &&
        At<float>(d, off::EffectMagnitude) < 0)
        if (void* p = At<void*>(d, off::AttributeProperty); p && At<int>(p, off::PropertyOffset) == off::CurrentAmmo)
            return false;
    return oItem(set, data);
}

static bool Guarded(void* set, int which) {
    return (which ? g_stamina : g_god) && g_on && g_char && At<void*>(set, off::ObjectOuter) == g_char;
}

template <int W>
struct Attribute {  // 0 health, 1 stamina
    static inline bool (*oEffect)(void*, void*);
    static inline void (*oCurrent)(void*, const void*, float*);
    static inline void (*oBase)(void*, const void*, float*);

    static bool Effect(void* set, void* data) {
        if (void* d = At<void*>(data, 8); d && Guarded(set, W) && At<float>(d, off::EffectMagnitude) < 0) return false;
        return oEffect(set, data);
    }

    static void Keep(void* set, const void* attribute, float* v, int at) {
        if (!Guarded(set, W) || !v || !attribute) return;
        void* p = At<void*>(const_cast<void*>(attribute), off::AttributeProperty);
        if (!p) return;
        const int o = At<int>(p, off::PropertyOffset);
        static bool said;
        if (!said) {
            said = true;
            Log("%s is guarded, offset %x", W ? "stamina" : "health", o);
        }
        if (o == 0x38) *v = std::max(*v, At<float>(set, 0x38 + at));
    }

    static void Current(void* set, const void* a, float* v) {
        oCurrent(set, a, v);
        Keep(set, a, v, 0xc);
    }

    static void Base(void* set, const void* a, float* v) {
        oBase(set, a, v);
        Keep(set, a, v, 8);
    }
};

static bool Down(int vk) {
    static HWND game;
    if (!game) game = overlay::GameWindow();
    return !Open() && GetForegroundWindow() == game && (GetAsyncKeyState(vk) & 0x8000);
}

static void SetNoclip(bool on) {
    g_noclip = on;
    g_vel = {};
    if (!on && g_move) {
        At<Vec3>(g_move, off::Velocity) = {};
        At<uint8_t>(g_move, off::MovementMode) = 3;
    }
}

static void (*oMove)(void*, const Vec3*, float);

static void hkMove(void* c, const Vec3* input, float dt) {
    void* who = At<void*>(c, off::CharacterOwner);
    if (who != g_char) {
        g_char = who;
        g_noclip = g_notargetSet = g_godSet = false;
    }
    g_move = c;
    if (dt > 1e-5) g_fps += (1 / dt * std::max(g_time, 0.01) - g_fps) * 0.05;
    void* root = who ? At<void*>(who, off::RootComponent) : nullptr;
    void* pc = Controller();
    if (!g_noclip || !g_on || !root || !pc || At<uint8_t>(who, off::LocalRole) != 3) {
        oMove(c, input, dt);
        return;
    }
    // The game's own movement runs without a mode, so it stands still. Then we put the player where they fly.
    const Vec3 none{}, in = *input;
    At<uint8_t>(c, off::MovementMode) = 0;
    At<Vec3>(c, off::Velocity) = {};
    oMove(c, &none, dt);
    At<Vec3>(c, off::Velocity) = {};
    At<uint8_t>(c, off::MovementMode) = 3;
    if (At<void*>(who, off::RootComponent) != root) return;
    const Vec3 look = At<Vec3>(pc, off::ControlRotation);
    const double yaw = look.y * 3.14159265358979 / 180, pitch = look.x * 3.14159265358979 / 180, cy = std::cos(yaw),
                 sy = std::sin(yaw);
    double len = std::hypot(in.x, in.y);
    if (len < 1) len = 1;
    const double forward = (in.x * cy + in.y * sy) / len, side = (in.y * cy - in.x * sy) / len,
                 speed = g_speed * (Down(VK_SHIFT) ? 3 : 1), up = (Down(VK_SPACE) ? 1 : 0) - (Down(VK_CONTROL) ? 1 : 0);
    const Vec3 want{(forward * cy * std::cos(pitch) - side * sy) * speed,
                    (forward * sy * std::cos(pitch) + side * cy) * speed, (forward * std::sin(pitch) + up) * speed};
    const double t = std::min(1.0, dt * 12.0);
    g_vel = {g_vel.x + (want.x - g_vel.x) * t, g_vel.y + (want.y - g_vel.y) * t, g_vel.z + (want.z - g_vel.z) * t};
    const Vec3 at = At<Vec3>(root, off::ComponentLocation),
               to{at.x + g_vel.x * dt, at.y + g_vel.y * dt, at.z + g_vel.z * dt}, turn{0, look.y, 0};
    Fn<void (*)(void*, const Vec3*, const Vec3*, bool, void*, uint8_t)>(off::SetWorldPose)(root, &to, &turn, false,
                                                                                           nullptr, 1);
}

// Brings the player in line with the switches; also after a respawn.
static bool g_drop;  // the player switched a mod on or off: it may have added these

static void Tick() {
    if (std::exchange(g_drop, false)) {
        if (g_noclip) SetNoclip(false);
        g_god = g_ammo = g_stamina = g_notarget = false;
        if (g_time != 1 && g_char) {
            g_time = 1;
            TimeScale(1);
        }
    }
    void *c, *m;
    if (!g_char || !g_api->player(&c, &m) || c != g_char || At<uint8_t>(c, off::LocalRole) != 3) return;
    if (g_god != g_godSet) {
        g_godSet = g_god;
        Fn<void (*)(void*, bool)>(off::SetCanBeDamaged)(c, !g_god);
        if (g_god) {
            CheatF(off::VtSetHealth, 100000);
            CheatF(off::VtSetStamina, 100000);
        }
    }
    if (g_notarget != g_notargetSet)
        if (void* cm = Cheats()) {
            g_notargetSet = g_notarget;
            Virt<void (*)(void*, bool)>(cm, off::VtNoTarget)(cm, g_notarget);
        }
}

// ---- commands -----------------------------------------------------------------------------------
#include "engine.inl"

static std::vector<std::pair<std::wstring, std::string>> Maps() {
    std::vector<std::pair<std::wstring, std::string>> o;
    const auto t = ReadText(g_dir + L"\\maps.txt");
    for (size_t i = 0; t && i < t->size();) {
        size_t e = t->find(L'\n', i);
        if (e == t->npos) e = t->size();
        const std::wstring l = menu::Trim(t->substr(i, e - i));
        i = e + 1;
        const size_t q = l.find(L'=');
        if (l.empty() || l[0] == L'#' || q == l.npos) continue;
        const auto path = menu::Trim(l.substr(q + 1));
        if (path.starts_with(L"/Game/") && path.find_first_of(L"? ") == path.npos)
            o.push_back({menu::Trim(l.substr(0, q)), Utf8(path)});
    }
    return o;
}

static std::map<std::wstring, con::Command> g_cheats;

static void Commands() {
    auto& c = g_cheats;
    auto flip = [&c](const wchar_t* name, const wchar_t* help, bool* flag) {
        c[name] = {help, [name, flag](const con::Args& a) {
                       if (!Mine()) return;
                       const auto v = a.size() > 1 ? con::ToNum(a[1]) : std::nullopt;
                       *flag = v ? *v != 0 : !*flag;
                       Tick();
                       Print(std::wstring(name) + (*flag ? L" on" : L" off"));
                   }};
    };
    c[L"noclip"] = {L"Fly through everything. Space up, Ctrl down, Shift faster ", [](const con::Args& a) {
                        if (!Mine()) return;
                        const auto v = a.size() > 1 ? con::ToNum(a[1]) : std::nullopt;
                        SetNoclip(v ? *v != 0 : !g_noclip);
                        Print(g_noclip ? L"noclip on" : L"noclip off");
                    }};
    flip(L"god", L"You take no damage", &g_god);
    flip(L"notarget", L"Zombies do not see you", &g_notarget);
    flip(L"infinite_ammo", L"Guns never use up rounds", &g_ammo);
    flip(L"infinite_stamina", L"Never get tired", &g_stamina);
    auto amount = [&c](const wchar_t* name, const wchar_t* help, int vt, double usual) {
        c[name] = {help, [=](const con::Args& a) {
                       const auto v = a.size() > 1 ? con::ToNum(a[1]) : std::optional(usual);
                       if (!v || *v < 0) {
                           Print(std::wstring(L"") + name + L" <amount>");
                           return;
                       }
                       if (Mine()) CheatF(vt, float(std::min(*v, 1e6)));
                   }};
    };
    amount(L"heal", L"heal [amount]: get health back", off::VtHeal, 1000);
    amount(L"health", L"health <amount>: set your health", off::VtSetHealth, 100);
    amount(L"stamina", L"stamina <amount>: set your stamina", off::VtSetStamina, 100);
    amount(L"hurtme", L"hurtme <amount>: damage yourself", off::VtHurt, 10);
    auto simple = [&c](const wchar_t* name, const wchar_t* help, int vt) {
        c[name] = {help, [vt](const con::Args&) {
                       if (Mine()) Cheat(vt);
                   }};
    };
    simple(L"kill", L"End it all", off::VtSuicide);
    simple(L"revive", L"Get up after being downed", off::VtRecover);
    simple(L"cure", L"Remove the infection", off::VtCure);
    c[L"give"] = {L"give <item>: drop an item in front of you", Give};
    c[L"timescale"] = {L"timescale <0.05-10>: slow motion or fast forward, 1 is normal", [](const con::Args& a) {
                           const auto v = a.size() > 1 ? con::ToNum(a[1]) : std::nullopt;
                           if (!v) {
                               Print(L"timescale = " + con::Num(g_time));
                               return;
                           }
                           if (!Mine()) return;
                           const double t = std::clamp(*v, 0.05, 10.0);
                           if (TimeScale(t)) g_time = t;
                       }};
    g_con.commands[L"getpos"] = {L"Print where you are, ready to paste", [](const con::Args&) {
                                     if (!Player()) return;
                                     if (void* r = At<void*>(g_char, off::RootComponent)) {
                                         const Vec3& p = At<Vec3>(r, off::ComponentLocation);
                                         Print(L"setpos " + con::Num(std::round(p.x)) + L" " +
                                               con::Num(std::round(p.y)) + L" " + con::Num(std::round(p.z)));
                                     }
                                 }};
    c[L"setpos"] = {
        L"setpos <x> <y> <z>: go there", [](const con::Args& a) {
            std::optional<double> v[3];
            for (size_t i = 0; i < 3 && a.size() == 4; ++i) v[i] = con::ToNum(a[i + 1]);
            if (!v[0] || !v[1] || !v[2] || std::max({std::abs(*v[0]), std::abs(*v[1]), std::abs(*v[2])}) > 2e6) {
                Print(L"setpos <x> <y> <z>");
                return;
            }
            if (!Mine()) return;
            void* r = At<void*>(g_char, off::RootComponent);
            void* pc = Controller();
            if (!r || !pc) return;
            const Vec3 to{*v[0], *v[1], *v[2]}, turn{0, At<Vec3>(pc, off::ControlRotation).y, 0};
            if (g_move) At<Vec3>(g_move, off::Velocity) = {};
            Fn<void (*)(void*, const Vec3*, const Vec3*, bool, void*, uint8_t)>(off::SetWorldPose)(r, &to, &turn, false,
                                                                                                   nullptr, 1);
        }};
    g_con.commands[L"map"] = {
        L"map <name>: open a map", [](const con::Args& a) {
            if (a.size() < 2) {
                Print(L"map <name>. \"maps\" lists them.");
                return;
            }
            const auto want = menu::Lower(con::Join(a, 1));
            for (int pass = 0; pass < 2; ++pass)
                for (auto& [n, p] : Maps())
                    if (pass ? menu::Lower(n).find(want) != std::wstring::npos : menu::Lower(n) == want) {
                        if (!g_api->open_map(g_self, p.c_str())) Print(L"Could not open the map.");
                        return;
                    }
            Print(L"No map is called \"" + con::Join(a, 1) + L"\".");
        }};
    g_con.commands[L"maps"] = {L"List the game's maps", [](const con::Args&) {
                                   for (auto& m : Maps()) Print(L"  " + m.first);
                               }};
    g_con.commands[L"quit"] = {L"Close the game", [](const con::Args&) {
                                   if (HWND w = overlay::GameWindow()) PostMessageW(w, WM_CLOSE, 0, 0);
                               }};
    g_con.vars[L"showfps"] = {0, 0, L"Show the frame rate"};
    g_con.vars[L"showpos"] = {0, 0, L"Show position and speed"};
}

static bool Setting(const con::Args& a) {
    struct Look {
        const std::wstring& key;
        bool found = false;
        UnchainedCvar c{};
        std::wstring name, text;
    } l{a[0]};

    g_api->cvars(g_self, &l, [](void* x, const UnchainedCvar* c) {
        Look& l = *static_cast<Look*>(x);
        if (!l.found && !_wcsicmp(c->key, l.key.c_str())) {
            l.found = true;
            l.c = *c;
            l.name = c->key;
            l.text = std::wstring(c->mod) + L": " + c->label;
        }
    });
    if (!l.found) return false;
    if (a.size() < 2) {
        Print(l.name + L" = " + con::Num(l.c.value) + L"  (" + l.text + L")");
        return true;
    }
    const auto v = con::ToNum(a[1]);
    if (!v)
        Print(L"\"" + a[1] + L"\" is not a number");
    else {
        g_api->set_cvar(g_self, l.name.c_str(), *v);
        if (*v < l.c.min || *v > l.c.max)
            Print(l.name + L" goes from " + con::Num(l.c.min) + L" to " + con::Num(l.c.max));
    }
    return true;
}

// ---- window and keys ----------------------------------------------------------------------------
static void Publish() {
    std::wstring corner;
    if (g_on && g_char) {
        const double fps = g_con.vars[L"showfps"].value, pos = g_con.vars[L"showpos"].value;
        void *c, *m;
        if ((fps != 0 || pos != 0) && g_api->player(&c, &m) && c == g_char) {
            if (fps != 0) corner = std::to_wstring(int(g_fps + 0.5)) + L" fps";
            if (pos != 0)
                if (void* r = At<void*>(c, off::RootComponent)) {
                    const Vec3 &p = At<Vec3>(r, off::ComponentLocation),
                               &s = g_noclip ? g_vel : At<Vec3>(m, off::Velocity);
                    wchar_t b[120];
                    swprintf(b, 120, L"pos: %.0f %.0f %.0f\nvel: %.0f", p.x, p.y, p.z,
                             std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z));
                    corner += (corner.empty() ? L"" : L"\n") + std::wstring(b);
                }
        }
    }
    std::lock_guard l(g_lock);
    if (corner != g_corner) {
        g_corner = corner;
        g_dirty = true;
    }
}

static DWORD WINAPI Window(void*) {
    HWND game = nullptr;
    while (!(game = overlay::GameWindow())) Sleep(500);
    RECT r{};
    for (int i = 0; i < 100 && (!GetClientRect(game, &r) || r.bottom < 100); ++i) Sleep(200);
    const int width = r.bottom > 0 ? std::clamp(int(1080. * r.right / r.bottom), 800, 4000) : 1920;
    overlay::Run(
        game, L"UnchainedConsole", width,
        [] {
            std::lock_guard l(g_lock);
            return !g_corner.empty();
        },
        [] {
            std::lock_guard l(g_lock);
            return std::exchange(g_dirty, false);
        },
        [width](Gdiplus::Graphics& g) {
            std::wstring t;
            {
                std::lock_guard l(g_lock);
                t = g_corner;
            }
            con::Draw(g, t, float(width));
        });
    return 0;
}

// A key with a command must stay quiet while the player types in the game's chat or uses a menu.
static bool Typing() {
    CURSORINFO c{sizeof c};
    if (GetCursorInfo(&c) && (c.flags & CURSOR_SHOWING) && c.hCursor) return true;
    if (HWND w = GetForegroundWindow())
        if (HIMC i = [&] {
                static const auto get =
                    reinterpret_cast<HIMC(WINAPI*)(HWND)>(GetProcAddress(LoadLibraryW(L"imm32.dll"), "ImmGetContext"));
                return get ? get(w) : HIMC{};
            }()) {
            static const auto free = reinterpret_cast<BOOL(WINAPI*)(HWND, HIMC)>(
                GetProcAddress(LoadLibraryW(L"imm32.dll"), "ImmReleaseContext"));
            if (free) free(w, i);
            static bool said;
            if (!said) {
                said = true;
                Log("a text field has the keyboard");
            }
            return true;
        }
    return false;
}

static bool ToggleKey(int vk) {
    return MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC) == 0x29;
}  // the key left of 1 on any keyboard; the game itself only knows it on some

static bool Key(int vk) {
    if (ToggleKey(vk))
        if (void* c = Shell()) {
            if (Open())
                Virt<void (*)(void*, uint64_t)>(c, off::VtConsoleState)(c, Tall() ? 0 : Name("Open"));
            else {
                const FString none = Text(L"");
                Virt<void (*)(void*, const FString*)>(c, off::VtStartTyping)(c, &none);
            }
            g_skipChar = true;
            return true;
        }
    g_skipChar = false;
    if (Open()) {
        if (vk >= VK_F1 && vk <= VK_F24) return false;
        Press(vk);
        return true;
    }
    const auto b = g_con.binds.find(vk);
    if (b == g_con.binds.end() || !Unchained_Image && Typing()) return false;
    const auto text = b->second;
    g_con.Execute(text);
    return true;
}

static void Settings() { g_speed = std::clamp(g_con.getOther(L"NoclipSpeed").value_or(1200), 50.0, 20000.0); }

static void SaveConfig() {
    const std::string t = Utf8(g_con.Save());
    const std::wstring f = g_dir + L"\\cfg\\config.cfg", tmp = f + L".new";
    FILE* o = nullptr;
    if (_wfopen_s(&o, tmp.c_str(), L"wb") || !o) return;
    const bool ok = fwrite(t.data(), 1, t.size(), o) == t.size();
    if (fclose(o) == 0 && ok) MoveFileExW(tmp.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING);
}

bool Load(const UnchainedApi* api, void* self) {
    g_api = api;
    g_self = self;
    g_dir = api->folder(self);
    CreateDirectoryW((g_dir + L"\\cfg").c_str(), nullptr);
    const auto& m = off::ControlledCharacterMove;
    if (!api->hook(self, m.vtable, m.offset, m.expected, (void*)hkMove, (void**)&oMove)) return false;
    auto hook = [&](const off::Slot& s, void* f, void* o) {
        return api->hook(self, s.vtable, s.offset, s.expected, f, static_cast<void**>(o));
    };
    const bool ammo = hook(off::ItemEffect, (void*)hkItem, &oItem);
    using H = Attribute<0>;
    using S = Attribute<1>;
    if (!hook(off::HealthEffect, (void*)H::Effect, &H::oEffect) ||
        !hook(off::HealthCurrent, (void*)H::Current, &H::oCurrent) || !hook(off::HealthBase, (void*)H::Base, &H::oBase))
        Log("god mode may not hold");
    if (!hook(off::StaminaEffect, (void*)S::Effect, &S::oEffect) ||
        !hook(off::StaminaCurrent, (void*)S::Current, &S::oCurrent) ||
        !hook(off::StaminaBase, (void*)S::Base, &S::oBase))
        Log("infinite stamina may not hold");
    Commands();
    if (!ammo) g_cheats.erase(L"infinite_ammo");
    bridge::addCommand = Register;
    bridge::runConsole = [](const std::wstring& l) { g_con.Execute(l); };
    bridge::cheat = [](const std::wstring& l) {
        const auto a = con::Split(l);
        if (a.empty()) return false;
        const auto i = g_cheats.find(menu::Lower(a[0][0]));
        if (i == g_cheats.end()) return false;
        i->second.run(a[0]);
        return true;
    };
    if (!hook(off::ConsoleCommand, (void*)hkCommand, &oCommand) ||
        !hook(off::ConsoleSuggest, (void*)hkSuggest, &oSuggest))
        Log("no console");
    g_con.printed = [](const std::wstring& l) {
        if (bridge::output) return bridge::output(l);
        if (void* c = Shell()) {
            const FString t = Text(l);
            Virt<void (*)(void*, const FString*)>(c, off::VtConsoleOutput)(c, &t);
        }
        if (!Tall() && !g_loading && !l.empty()) {
            static double since;
            static int n;
            if (Now() - since > 2) since = Now(), n = 0;
            if (++n <= 5) g_api->print(g_self, l.c_str());
        }
    };  // answers to binds and chat commands
    g_con.readFile = [](const std::wstring& f) { return ReadText(g_dir + L"\\cfg\\" + f); };
    g_con.changed = [] {
        if (!g_loading) g_saveSoon = true;
        Settings();
    };
    g_con.reserved = [](int vk) { return ToggleKey(vk) || (vk >= VK_F8 && vk <= VK_F10) || vk == VK_ESCAPE; };
    g_con.getOther = [](const std::wstring& n) {
        struct Q {
            const std::wstring& n;
            std::optional<double> v;
        } q{n, {}};
        g_api->cvars(g_self, &q, [](void* x, const UnchainedCvar* c) {
            Q& q = *static_cast<Q*>(x);
            if (!q.v && !_wcsicmp(c->key, q.n.c_str())) q.v = c->value;
        });
        return q.v;
    };
    g_con.other = [](const con::Args& a) {
        if (Setting(a) || (bridge::runScript && bridge::runScript(con::Join(a, 0)))) return true;
        std::wstring t = con::Join(a, 0);
        if (t[0] != L'!' && t[0] != L'/') t = L"!" + t;
        return g_api->command(g_self, t.c_str()) || Refused(menu::Lower(a[0])) || Away(a) ||
               Developer(a, con::Join(a, 0)) || Engine(con::Join(a, 0)) ||
               g_api->say(g_self, (L"/" + t.substr(1)).c_str());  // "/": nobody else reads what is typed here
    };
    g_loading = true;
    for (auto* f : {L"config.cfg", L"autoexec.cfg"})
        if (const auto t = g_con.readFile(f)) g_con.Execute(*t);
    g_loading = false;
    if (HANDLE t = CreateThread(nullptr, 0, Window, nullptr, 0, nullptr)) CloseHandle(t);
    return true;
}

bool Event(int event, intptr_t arg) {
    bool used = false;
    switch (event) {
        case UC_ENABLE:
            g_on = true;
            Settings();
            break;
        case UC_DISABLE:
            g_drop = true;
            Tick();
            g_on = false;
            ShellTick();
            break;
        case UC_MODS:
            g_drop = true;
            Tick();
            Settings();
            return false;
        case UC_SETTINGS:
            Settings();
            return false;
        case UC_LEVEL:
            g_char = g_move = nullptr;
            g_noclip = g_notargetSet = g_godSet = false;
            g_time = 1;
            g_items.clear();
            g_itemsRead = false;
            break;
        case UC_KEY:
            if (g_on) used = Key(int(arg));
            if (!used) return false;
            break;
        case UC_CHAR:
            if (std::exchange(g_skipChar, false)) return true;
            if (!Open()) return false;
            Letter(wchar_t(arg));
            return true;
        case UC_REPEAT:
            if (Open()) Press(int(arg));
            return false;
        case UC_TICK:
            if (!g_on) return false;
            Settings();
            Tick();
            ShellTick();
            PutBack();
            if (g_saveSoon) {
                g_saveSoon = false;
                SaveConfig();
            }
            if (g_con.vars[L"showfps"].value == 0 && g_con.vars[L"showpos"].value == 0 && g_corner.empty())
                return false;
            break;
        default:
            return false;
    }
    Publish();
    return used;
}
}  // namespace feature_console
