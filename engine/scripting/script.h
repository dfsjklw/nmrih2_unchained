// each script has its own vm, limits on memory and time, and no files, processes or network. always compiled from text
// here: luau survives any text, made-up bytecode breaks it
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <intrin.h>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include <lua.h>
#include <lualib.h>
#include <luacode.h>

namespace script {
// before the game works out the new velocity. cm and seconds
struct Step {
    int id;
    bool mine, ground, landed, jump, duck;
    double dt, speed, forward, side, wx, wy, v[3];
};

struct Client {
    int id;
    std::string name, steam;
    bool host, admin;
};

// Object: a number the game side gave out. who: the player or zombie it is, if any
struct Value {
    enum Kind : char { Null, Bool, Int, Float, Text, Vec, Object, List, Table, Error } kind = Null;

    double n = 0;
    std::string s;
    double v[3]{};
    int who = 0;
    std::vector<Value> list;
    std::vector<std::string> keys;

    bool Number() const { return kind == Int || kind == Float; }
};

struct Host {
    std::function<void(const std::string&)> log;
    std::function<std::vector<Client>()> clients;
    std::function<void(int, const std::string&)> tell;  // 0 = everybody
    std::function<bool(int, const std::string&)> kick;
    std::function<bool(const std::string&)> changeMap, command;
    std::function<std::string()> map;
    std::function<bool(const std::string&, double*)> getCvar;
    std::function<bool(const std::string&, double)> setCvar;
    std::function<double()> now;
    // who: a player's id, or below zero for a zombie. empty = failed
    std::function<std::vector<double>(int who, const std::string& what, const double* abc, const std::string& text)>
        act;
    std::function<std::vector<std::string>()> items;
    std::function<std::vector<std::string>()> maps;
    std::function<void(const std::string& name, const std::string& help)> added;
    std::function<bool(const std::string&)> cheat;
    std::function<void(const void* owner, int id, const std::string& title, const std::vector<std::string>& items)>
        menu;  // for the player here. no title closes it
    std::function<void(const void* owner, int id, const std::vector<std::string>& cells)>
        grid;  // "#12 Title" starts a group of 12, then names of items. nothing closes it
    std::function<void(const std::string&)> want;
    std::function<void(const std::string& what, double)> physics;
    std::function<void(const std::string& name, const std::string* text)> share;
    std::function<const char*(const std::string& name)> shared;
    // addNative: false if the name is taken
    std::function<bool(const std::string& name)> addNative, hasNative;
    std::function<std::optional<std::string>(const std::string& name, const std::string& text)> callNative;
    std::function<void(const std::string& name, const std::string& text)> forward;
    std::function<void(const std::string& name, const std::string& text, double x, double y, double size, int rgb)>
        hud;  // no text removes it
    // for client scripts: the mod's models, showing one on the player (none: their own body), and the camera
    std::function<std::vector<std::string>(const std::filesystem::path& mod)> models;
    std::function<bool(const std::filesystem::path& mod, const std::string&)> model;
    std::function<void(const std::string& where, double distance, double turn)> camera;
    // name or title of an item, or what a player carries (a line each). another look for an item. a line of chat from
    // the player here
    std::function<std::string(int id, const std::string& what)> text;
    std::function<void(const std::string& item, const std::string& name, const std::string& text,
                       const std::string& icon, const std::string& model, const std::string& hold, double kg)>
        define;
    std::function<bool(const std::string&)> say;
    std::function<bool(const std::string& text)> answer;  // from a client script to the server
    std::function<void(int id, const std::string& text)>
        mail;  // from a server script to the client scripts of a player, 0 = everybody
    // by the game's own names, see reflect.inl. an Error becomes an error in the script
    std::function<Value(const std::string& what, int id, const std::string& name, const std::vector<Value>& args)>
        engine;
    bool client = false;  // client scripts run for one player, on their own computer
    std::function<bool(const std::string&)> nextMap;
};

inline const char* kPrelude =
#include "prelude.inl"
    ;
inline const char* kLibrary =
#include "library.inl"
    ;

inline const char* kMore =
#include "more.inl"
    ;

inline const char* kScreen =
#include "screen.inl"
    ;

inline const char* kVotes =
#include "votes.inl"
    ;

class Plugin {
public:
    std::string name;
    bool ok = false;

    // side: "client" and "shared" scripts keep their data apart from a server script of the same name
    Plugin(Host& h, std::filesystem::path data, const std::string& side = {})
        : host(h), data_(std::move(data)), shared_(side == "shared"), side_(side == "server" ? "" : side) {}

    ~Plugin() {
        for (int id : taps_) host.engine("unhook", id, "", {});
        if (vm) lua_close(vm);
    }

    // something it called switched it off. it finishes what it's doing, then hears nothing more
    void Retire() { ok = false; }

    bool Busy() const { return depth_ > 0; }

    Plugin(const Plugin&) = delete;
    Plugin& operator=(const Plugin&) = delete;

    bool Load(const std::string& file, const std::string& source) {
        name = file.substr(0, 200);
        if (vm = lua_newstate(Alloc, &memory_); !vm) return false;
        auto* c = lua_callbacks(vm);
        c->userdata = this;
        c->interrupt = Interrupt;
        Begin();
        if (!Guard(vm, [&](lua_State* L) { Boot(L); })) return false;
        const size_t skip = source.starts_with("\xEF\xBB\xBF") ? 3 : 0;
        const std::string code = Compile(source.data() + skip, source.size() - skip);
        Begin();
        bool good = false;
        Guard(threads_[0], [&](lua_State* L) {
            lua_getref(L, fault_);
            lua_State* own = lua_newthread(L);
            luaL_sandboxthread(own);
            lua_pushvalue(own, LUA_GLOBALSINDEX);
            lua_setfield(own, LUA_GLOBALSINDEX, "_G");
            lua_pushvalue(own, LUA_GLOBALSINDEX);
            own_ = lua_ref(own, -1);
            lua_pop(own, 1);
            const bool read = luau_load(own, ("=" + name).c_str(), code.data(), code.size(), 0) == 0;
            lua_xmove(own, L, 1);
            if (!read) {
                host.log(Str(L, -1).substr(0, 500));
                return;
            }
            good = lua_pcall(L, 0, 0, 1) == 0;
        });
        return ok = good;
    }

    // a line from the console, with the same globals as the lines before
    void Do(const std::string& line) {
        if (!ok || depth_ >= kDeep) return;
        const std::string code = Compile(line.data(), line.size());
        Begin();
        const bool fine = Guard(threads_[depth_++], [&](lua_State* L) {
            lua_getref(L, fault_);
            lua_getref(L, own_);
            if (luau_load(L, ("=" + name).c_str(), code.data(), code.size(), 2))
                host.log(Str(L, -1).substr(0, 500));
            else
                lua_pcall(L, 0, 0, 1);
        });
        if (!fine) host.log("out of memory");
        --depth_;
    }

    // true stops it
    bool Fire(const std::string& event, int id, const std::string& text) {
        return Yes("fire", [&](lua_State* L) {
            Push(L, event);
            lua_pushinteger(L, id);
            Push(L, text);
        });
    }

    bool Command(const std::string& cmd, int id, const std::string& args) {
        return Yes("command", [&](lua_State* L) {
            Push(L, cmd);
            lua_pushinteger(L, id);
            Push(L, args);
        });
    }

    bool HasNative(const std::string& n) const { return names_[3].count(n) != 0; }

    std::optional<std::string> Native(const std::string& n, const std::string& text) {
        std::optional<std::string> r;
        Run(
            "native",
            [&](lua_State* L) {
                Push(L, n);
                Push(L, text);
            },
            [&](lua_State* L) {
                if (lua_type(L, -1) == LUA_TSTRING) r = Str(L, -1).substr(0, kText);
            });
        return r;
    }

    void Forward(const std::string& n, const std::string& text) {
        Run(
            "forward",
            [&](lua_State* L) {
                Push(L, n);
                Push(L, text);
            },
            [](lua_State*) {});
    }

    bool Item(const std::string& event, int id, int item, const std::string& how) {
        return Yes("item", [&](lua_State* L) {
            Push(L, event);
            lua_pushinteger(L, id);
            lua_pushinteger(L, item);
            Push(L, how);
        });
    }

    bool Called(int id, const Value& who, const Value& args) {
        return Yes("called", [&](lua_State* L) {
            lua_pushinteger(L, id);
            PushValue(L, who);
            PushValue(L, args);
        });
    }

    void Tick() {
        Run("tick", [](lua_State*) {}, [](lua_State*) {});
    }

    void Picked(int id, int n) {
        Run(
            "picked",
            [&](lua_State* L) {
                lua_pushinteger(L, id);
                lua_pushinteger(L, n);
            },
            [](lua_State*) {});
    }

    void Gridded(int id, int n) {
        Run(
            "gridded",
            [&](lua_State* L) {
                lua_pushinteger(L, id);
                lua_pushinteger(L, n);
            },
            [](lua_State*) {});
    }

    void Frame(double dt) {
        Run("frame", [&](lua_State* L) { lua_pushnumber(L, dt); }, [](lua_State*) {});
    }

    void Death(const std::string& event, int id, int by, bool headshot, const std::string& reason) {
        Run(
            "death",
            [&](lua_State* L) {
                Push(L, event);
                lua_pushinteger(L, id);
                lua_pushinteger(L, by);
                lua_pushboolean(L, headshot);
                Push(L, reason);
            },
            [](lua_State*) {});
    }

    double Hurt(const std::string& event, int id, int by, double amount, bool headshot) {
        double out = amount;
        Run(
            "hurt",
            [&](lua_State* L) {
                Push(L, event);
                lua_pushinteger(L, id);
                lua_pushinteger(L, by);
                lua_pushnumber(L, amount);
                lua_pushboolean(L, headshot);
            },
            [&](lua_State* L) {
                const double d = lua_tonumber(L, -1);
                if (lua_type(L, -1) == LUA_TNUMBER && d >= 0 && d < 1e9) out = d;
            });
        return out;
    }

    // true = we changed the velocity, else the game does
    bool Move(Step& s) {
        bool used = false;
        Run(
            "move",
            [&](lua_State* L) {
                lua_pushinteger(L, s.id);
                for (bool b : {s.mine, s.ground, s.landed, s.jump, s.duck}) lua_pushboolean(L, b);
                for (double d : {s.dt, s.speed, s.forward, s.side}) lua_pushnumber(L, d);
                lua_pushvector(L, float(s.wx), float(s.wy), 0);
                PushVec(L, s.v);
            },
            [&](lua_State* L) { used = Velocity(L, s.v); });
        return used;
    }

    bool Jump(int id, bool mine, const double* before, double* v) {
        bool used = false;
        Run(
            "jump",
            [&](lua_State* L) {
                lua_pushinteger(L, id);
                lua_pushboolean(L, mine);
                PushVec(L, before);
                PushVec(L, v);
            },
            [&](lua_State* L) { used = Velocity(L, v); });
        return used;
    }

    static constexpr size_t kMemory = 128 << 20, kMemoryAll = 768 << 20;  // of one script, and of all
private:
    static constexpr std::chrono::milliseconds kTime{500};  // for one event, however much it sets off
    static constexpr size_t kMaxData = 1 << 20, kText = 100000, kMail = 8000;
    static constexpr int kDeep = 6, kNames = 1000;

    struct Memory {
        size_t used = 0;
    };

    static inline size_t s_memory = 0;
    Host& host;
    std::filesystem::path data_;
    bool shared_;  // runs on both sides, each for itself
    std::string side_;
    Memory memory_;
    lua_State* vm = nullptr;
    lua_State* threads_[kDeep]{};
    int table_ = 0, fault_ = 0, own_ = 0, libraries_ = 0, errors_ = 0;
    std::vector<int> taps_;
    std::set<std::string> names_[4];
    int depth_ = 0;  // hurting somebody can call the script again. that's still the time of the first call
    std::chrono::steady_clock::time_point until_;
    uint64_t look_ = 0;
    int looks_ = 0;
    bool spent_ = false, told_ = false;
    double lines_ = 400;
    std::chrono::steady_clock::time_point logged_ = std::chrono::steady_clock::now();

    static void* Alloc(void* ud, void* p, size_t had, size_t want) {
        auto& m = *static_cast<Memory*>(ud);
        if (!want) {
            free(p);
            m.used -= had;
            s_memory -= had;
            return nullptr;
        }
        if (want > had &&
            (want - had > kMemory || m.used + (want - had) > kMemory || s_memory + (want - had) > kMemoryAll))
            return nullptr;
        void* r = realloc(p, want);
        if (r) {
            m.used += want - had;
            s_memory += want - had;
        }
        return r;
    }

    // every loop, call and text search step lands here, so look at the clock only now and then. one long wait means
    // the whole game stood still, so stop a script only after seeing it run many times
    static void Interrupt(lua_State* L, int gc) {
        if (gc >= 0) return;
        auto& p = Self(L);
        const uint64_t t = __rdtsc();
        if (t < p.look_) return;
        p.look_ = t + 500'000;
        if (!p.spent_ && (++p.looks_ < 20 || std::chrono::steady_clock::now() < p.until_)) return;
        p.spent_ = true;
        p.look_ = 0;
        lua_rawcheckstack(L, 1);
        lua_pushstring(L, "script ran for too long");
        lua_error(L);
    }

    void Begin() {
        if (!depth_) {
            until_ = std::chrono::steady_clock::now() + kTime;
            look_ = 0;
            looks_ = 0;
            errors_ = 0;
            spent_ = told_ = false;
        }
    }

    // call luau only inside one of these. running out of memory anywhere else ends the game
    template <class F>
    static bool Guard(lua_State* L, F f) {
        const int s = lua_cpcall(
            L,
            [](lua_State* l) {
                F& g = *static_cast<F*>(lua_tolightuserdata(l, 1));
                lua_settop(l, 0);
                luaL_checkstack(l, 40, nullptr);
                g(l);
                return 0;
            },
            &f);
        lua_settop(L, 0);
        return s == 0;
    }

    template <class A, class R>
    void Run(const char* fn, A arguments, R result) {
        if (!ok || depth_ >= kDeep) return;
        Begin();
        lua_State* T = threads_[depth_++];
        const bool fine = Guard(T, [&](lua_State* L) {
            lua_getref(L, fault_);
            lua_getref(L, table_);
            lua_rawgetfield(L, -1, fn);
            lua_remove(L, -2);
            arguments(L);
            if (!lua_pcall(L, lua_gettop(L) - 2, 1, 1)) result(L);
        });
        if (!fine && errors_ < 3) {
            ++errors_;
            Line(name + ": out of memory");
        }
        --depth_;
    }

    template <class A>
    bool Yes(const char* fn, A arguments) {
        bool r = false;
        Run(fn, arguments, [&](lua_State* L) { r = lua_toboolean(L, -1) != 0; });
        return r;
    }

    void Line(const std::string& s) {  // 40 a second, or a script fills the disk
        const auto now = std::chrono::steady_clock::now();
        lines_ = std::min(400.0, lines_ + std::chrono::duration<double>(now - logged_).count() * 40);
        logged_ = now;
        if (lines_ < 1) return;
        if ((lines_ -= 1) < 1)
            host.log(name + ": too many lines, leaving some out");
        else
            host.log(s);
    }

    static std::string Compile(const char* text, size_t size) {
        lua_CompileOptions o{};
        o.optimizationLevel = 1;
        o.debugLevel = 1;
        size_t n = 0;
        char* b = luau_compile(text, size, &o, &n);
        std::string r(b ? b : "", b ? n : 0);
        free(b);
        return r;
    }

    void Boot(lua_State* L) {
        for (auto [n, f] : {std::pair<const char*, lua_CFunction>{"", luaopen_base},
                            {LUA_TABLIBNAME, luaopen_table},
                            {LUA_STRLIBNAME, luaopen_string},
                            {LUA_MATHLIBNAME, luaopen_math},
                            {LUA_BITLIBNAME, luaopen_bit32},
                            {LUA_UTF8LIBNAME, luaopen_utf8},
                            {LUA_COLIBNAME, luaopen_coroutine},
                            {LUA_BUFFERLIBNAME, luaopen_buffer},
                            {LUA_VECLIBNAME, luaopen_vector}}) {
            lua_pushcfunction(L, f, nullptr);
            lua_pushstring(L, n);
            lua_call(L, 1, 0);
        }
        for (auto* n : {"getfenv", "setfenv", "newproxy", "gcinfo", "collectgarbage", "loadstring"}) {
            lua_pushnil(L);
            lua_setglobal(L, n);
        }
        lua_getglobal(L, "string");
        for (auto* n : {"find", "split"}) {
            lua_getfield(L, -1, n);
            lua_pushcclosure(L, FSearch, n, 1);
            lua_setfield(L, -2, n);
        }
        lua_pop(L, 1);
        for (auto& f : std::initializer_list<luaL_Reg>{{"GetItems", FItems},
                                                       {"GetTime", FNow},
                                                       {"GetMap", FMap},
                                                       {"OpenMap", FChange},
                                                       {"SetNextMap", FNext},
                                                       {"RunCommand", FCommand},
                                                       {"GetSetting", FGetCvar},
                                                       {"SetSetting", FSetCvar},
                                                       {"GetMaps", FMaps},
                                                       {"Cheat", FCheat},
                                                       {"SaveData", FSave},
                                                       {"LoadData", FLoad},
                                                       {"ReadAsset", FAsset},
                                                       {"GetShared", FShared},
                                                       {"GetModels", FModels},
                                                       {"Say", FSay},
                                                       {"ToJson", FToJson},
                                                       {"FromJson", FFromJson}}) {
            lua_pushcfunction(L, f.func, f.name);
            lua_setglobal(L, f.name);
        }
        static const std::string code = Compile((std::string(kPrelude) + kLibrary + kMore).c_str(),
                                                strlen(kPrelude) + strlen(kLibrary) + strlen(kMore));
        lua_pushcfunction(L, FFault, "fault");
        fault_ = lua_ref(L, -1);
        lua_pop(L, 1);
        if (luau_load(L, "=unchained", code.data(), code.size(), 0)) {
            host.log(Str(L, -1));
            lua_error(L);
        }
        lua_newtable(L);
        for (auto& f : std::initializer_list<luaL_Reg>{{"clients", FClients},
                                                       {"tell", FTell},
                                                       {"act", FDo},
                                                       {"log", FLog},
                                                       {"fault", FFault},
                                                       {"added", FAdded},
                                                       {"menu", FMenu},
                                                       {"grid", FGrid},
                                                       {"want", FWant},
                                                       {"physics", FPhysics},
                                                       {"hud", FHud},
                                                       {"share", FShare},
                                                       {"addnative", FAddNative},
                                                       {"hasnative", FHasNative},
                                                       {"callnative", FCallNative},
                                                       {"forward", FForward},
                                                       {"model", FModel},
                                                       {"camera", FCamera},
                                                       {"text", FText},
                                                       {"define", FDefine},
                                                       {"mail", FMail},
                                                       {"answer", FAnswer},
                                                       {"library", FLibrary},
                                                       {"engine", FEngine},
                                                       {"vectors", FVectors}}) {
            lua_pushcfunction(L, f.func, f.name);
            lua_setfield(L, -2, f.name);
        }
        Push(L, name);
        lua_setfield(L, -2, "name");
        lua_pushboolean(L, shared_);
        lua_setfield(L, -2, "shared");
        if (!host.client) {
            lua_pushcfunction(L, FKick, "kick");
            lua_setfield(L, -2, "kick");
        }
        if (lua_pcall(L, 1, 1, 0)) {
            host.log(Str(L, -1));
            lua_error(L);
        }
        table_ = lua_ref(L, -1);
        lua_setreadonly(L, -1, true);
        lua_pop(L, 1);
        luaL_sandbox(L);
        for (auto& t : threads_) {
            t = lua_newthread(L);
            lua_ref(L, -1);
            lua_pop(L, 1);
        }
    }

    static Plugin& Self(lua_State* L) { return *static_cast<Plugin*>(lua_callbacks(L)->userdata); }

    static void Push(lua_State* L, const std::string& s) { lua_pushlstring(L, s.data(), s.size()); }

    static void PushVec(lua_State* L, const double* v) { lua_pushvector(L, float(v[0]), float(v[1]), float(v[2])); }

    static std::string Str(lua_State* L, int i) {
        size_t n = 0;
        const char* s = luaL_checklstring(L, i, &n);
        return std::string(s, n);
    }

    static double Num(lua_State* L, int i) { return luaL_checknumber(L, i); }

    static int Int(lua_State* L, int i) {
        const double d = Num(L, i);
        if (!(d > -2147483648.0 && d < 2147483648.0)) return Fail(L, "number is out of range");
        return int(d);
    }

    static int Bool(lua_State* L, bool b) {
        lua_pushboolean(L, b);
        return 1;
    }

    [[noreturn]] static int Fail(lua_State* L, const std::string& why) {
        Push(L, why);
        lua_error(L);
    }

    static int Texts(lua_State* L, const std::vector<std::string>& l) {
        luaL_checkstack(L, 3, nullptr);
        lua_createtable(L, int(l.size()), 0);
        int k = 0;
        for (auto& s : l) {
            Push(L, s);
            lua_rawseti(L, -2, ++k);
        }
        return 1;
    }

    static std::vector<std::string> List(lua_State* L, int i, int most) {
        luaL_checktype(L, i, LUA_TTABLE);
        std::vector<std::string> l;
        for (int k = 1, n = std::min(lua_objlen(L, i), most); k <= n; ++k) {
            lua_rawgeti(L, i, k);
            l.push_back(Str(L, -1).substr(0, 80));
            lua_pop(L, 1);
        }
        return l;
    }

    bool Named(int set, const std::string& s) {
        auto& n = names_[set];
        if (n.count(s)) return true;
        if (n.size() >= size_t(kNames)) return false;
        n.insert(s);
        return true;
    }

    static bool Velocity(lua_State* L, double* v) {
        const float* f = lua_tovector(L, -1);
        if (!f) return false;
        for (int i = 0; i < 3; ++i)
            if (!(f[i] > -1e6f && f[i] < 1e6f)) return false;
        std::copy(f, f + 3, v);
        return true;
    }

    static void PushValue(lua_State* L,
                          const Value& x) {  // an empty place is false, which keeps the length of the list
        luaL_checkstack(L, 8, nullptr);
        const auto host = [&](const char* fn) {
            lua_getref(L, Self(L).table_);
            lua_rawgetfield(L, -1, fn);
            lua_remove(L, -2);
        };
        switch (x.kind) {
            case Value::Bool:
                lua_pushboolean(L, x.n != 0);
                break;
            case Value::Int:
            case Value::Float:
                lua_pushnumber(L, x.n);
                break;
            case Value::Text:
                Push(L, x.s);
                break;
            case Value::Vec:
                PushVec(L, x.v);
                break;
            case Value::Object:
                host("thing");
                lua_pushnumber(L, x.n);
                lua_pushinteger(L, x.who);
                lua_call(L, 2, 1);
                break;
            case Value::List: {
                lua_createtable(L, int(x.list.size()), 0);
                int k = 0;
                for (auto& i : x.list) {
                    if (i.kind == Value::Null)
                        lua_pushboolean(L, 0);
                    else
                        PushValue(L, i);
                    lua_rawseti(L, -2, ++k);
                }
                break;
            }
            case Value::Table:
                lua_createtable(L, 0, int(x.list.size()));
                for (size_t i = 0; i < x.list.size(); ++i) {
                    Push(L, x.keys[i]);
                    PushValue(L, x.list[i]);
                    lua_rawset(L, -3);
                }
                break;
            default:
                lua_pushnil(L);
        }
    }

    struct Room {
        int things = 100000;
        size_t text = 8 << 20;
    };  // the same big list many times over is small in the script and huge here

    static Value ToValue(lua_State* L, int i, Room& room, int deep = 0) {
        Value r;
        i = lua_absindex(L, i);
        if (deep > 16) Fail(L, "lists too deep in each other");
        if (--room.things < 0) Fail(L, "too much data");
        luaL_checkstack(L, 8, nullptr);
        switch (lua_type(L, i)) {
            case LUA_TBOOLEAN:
                r.kind = Value::Bool;
                r.n = lua_toboolean(L, i);
                break;
            case LUA_TNUMBER:
                r.n = lua_tonumber(L, i);
                r.kind = r.n == std::floor(r.n) && std::abs(r.n) < 9e15 ? Value::Int : Value::Float;
                break;
            case LUA_TSTRING: {
                const size_t n = size_t(lua_objlen(L, i));
                if (n > room.text) Fail(L, "too much data");
                room.text -= n;
                r.kind = Value::Text;
                r.s = Str(L, i);
                break;
            }
            case LUA_TVECTOR: {
                const float* f = lua_tovector(L, i);
                r.kind = Value::Vec;
                std::copy(f, f + 3, r.v);
                break;
            }
            case LUA_TTABLE: {
                if (lua_getmetatable(L, i)) {
                    lua_pop(L, 1);
                    lua_getfield(L, i, "_ref");
                    if (lua_isfunction(L, -1)) {
                        lua_pushvalue(L, i);
                        lua_call(L, 1, 1);
                        r.kind = Value::Object;
                        r.n = Int(L, -1);
                        lua_pop(L, 1);
                        break;
                    }
                    lua_pop(L, 1);
                }
                int all = 0;
                for (int k = 0; (k = lua_rawiter(L, i, k)) >= 0; lua_pop(L, 2))
                    if (++all > room.things) Fail(L, "too much data");
                if (all == lua_objlen(L, i)) {
                    r.kind = Value::List;
                    for (int k = 1; k <= all; ++k) {
                        lua_rawgeti(L, i, k);
                        r.list.push_back(ToValue(L, -1, room, deep + 1));
                        lua_pop(L, 1);
                    }
                    break;
                }
                r.kind = Value::Table;
                for (int k = 0; (k = lua_rawiter(L, i, k)) >= 0; lua_pop(L, 2)) {
                    std::string key;
                    if (lua_type(L, -2) == LUA_TSTRING)
                        key = Str(L, -2);
                    else if (lua_type(L, -2) == LUA_TNUMBER) {
                        char b[40];
                        snprintf(b, sizeof b, "%.14g", lua_tonumber(L, -2));
                        key = b;
                    } else
                        continue;
                    if (key.size() > 4000) Fail(L, "too much data");
                    r.keys.push_back(key);
                    r.list.push_back(ToValue(L, -1, room, deep + 1));
                }
                break;
            }
            default:
                break;
        }
        return r;
    }

    static Value ToValue(lua_State* L, int i) {
        if (lua_isnone(L, i)) return {};
        Room room;
        return ToValue(L, i, room);
    }

    // find and split with a time limit: they compare every place of one text with the other
    static int FSearch(lua_State* L) {
        const int n = lua_gettop(L);
        if (n >= 2 && lua_type(L, 1) == LUA_TSTRING && lua_type(L, 2) == LUA_TSTRING && lua_objlen(L, 2) > 64 &&
            double(lua_objlen(L, 1)) * lua_objlen(L, 2) > 1e9)
            Fail(L, "too much text to search");
        lua_pushvalue(L, lua_upvalueindex(1));
        lua_insert(L, 1);
        lua_call(L, n, LUA_MULTRET);
        return lua_gettop(L);
    }

    // xpcall calls this too, so the whole stack is still there
    static int FFault(lua_State* L) {
        auto& p = Self(L);
        if (p.spent_ && std::exchange(p.told_, true)) return 0;
        if (++p.errors_ > 3) return 0;
        std::string what = lua_type(L, 1) == LUA_TSTRING ? Str(L, 1).substr(0, 500) : "error";
        if (what.starts_with("unchained:"))
            if (const size_t at = what.find(": "); at != what.npos) what.erase(0, at + 2);
        if (!what.starts_with(p.name + ":")) {
            std::string where = p.name;
            lua_Debug d;
            for (int i = 1; lua_getinfo(L, i, "sl", &d); ++i)
                if (d.currentline > 0 && p.name == d.short_src) {
                    where += ":" + std::to_string(d.currentline);
                    break;
                }
            what = where + ": " + what;
        }
        p.Line(what);
        return 0;
    }

    static int FVectors(lua_State* L) {
        lua_pushvector(L, 0, 0, 0);
        lua_pushvalue(L, 1);
        lua_setmetatable(L, -2);
        return 0;
    }

    static int FEngine(lua_State* L) {
        auto& p = Self(L);
        if (!p.host.engine) {
            lua_pushnil(L);
            return 1;
        }
        const std::string what = Str(L, 1);
        const int id = Int(L, 2);
        const std::string n = Str(L, 3).substr(0, 300);
        std::vector<Value> args;
        {
            Room room;
            for (int i = 4, top = lua_gettop(L); i <= top; ++i) args.push_back(ToValue(L, i, room));
        }
        if ((what == "callnamed" || what == "helper") && !args.empty() && args[0].kind == Value::List &&
            args[0].list.empty())
            args[0].kind = Value::Table;  // {} is both
        if (what == "hook" && p.taps_.size() >= 500) Fail(L, "too many hooks");
        const Value r = p.host.engine(what, id, n, args);
        if (r.kind == Value::Error) Fail(L, r.s);
        if (what == "hook" && r.kind == Value::Int) p.taps_.push_back(int(r.n));
        PushValue(L, r);
        return 1;
    }

    static void Json(const Value& x, std::string& out) {
        const auto text = [&](const std::string& s) {
            out += '"';
            for (char c : s)
                if (c == '"' || c == '\\') {
                    out += '\\';
                    out += c;
                } else if (uint8_t(c) < 32) {
                    char b[8];
                    snprintf(b, sizeof b, "\\u%04x", uint8_t(c));
                    out += b;
                } else
                    out += c;
            out += '"';
        };
        char b[40];
        if (out.size() > kMaxData) return;
        switch (x.kind) {
            case Value::Bool:
                out += x.n != 0 ? "true" : "false";
                break;
            case Value::Int:
                snprintf(b, sizeof b, "%lld", static_cast<long long>(x.n));
                out += b;
                break;
            case Value::Float:
                snprintf(b, sizeof b, "%.17g", x.n);
                if (!strpbrk(b, ".e")) strcat_s(b, ".0");
                if (strpbrk(b, "in")) strcpy_s(b, "null");
                out += b;
                break;
            case Value::Text:
                text(x.s);
                break;
            case Value::Vec:
                snprintf(b, sizeof b, "{\"x\":%.9g,", x.v[0]);
                out += b;
                snprintf(b, sizeof b, "\"y\":%.9g,", x.v[1]);
                out += b;
                snprintf(b, sizeof b, "\"z\":%.9g}", x.v[2]);
                out += b;
                break;
            case Value::List:
                out += '[';
                for (size_t i = 0; i < x.list.size(); ++i) {
                    if (i) out += ',';
                    Json(x.list[i], out);
                }
                out += ']';
                break;
            case Value::Table:
                out += '{';
                for (size_t i = 0; i < x.list.size(); ++i) {
                    if (i) out += ',';
                    text(x.keys[i]);
                    out += ':';
                    Json(x.list[i], out);
                }
                out += '}';
                break;
            default:
                out += "null";
        }
    }

    struct Reader {
        const char *at, *end;
        int left = 200000;

        void Space() {
            while (at < end && isspace(uint8_t(*at))) ++at;
        }

        bool Quoted(std::string& s) {
            if (at >= end || *at != '"') return false;
            for (++at; at < end && *at != '"'; ++at) {
                if (*at != '\\') {
                    s += *at;
                    continue;
                }
                if (++at >= end) return false;
                switch (*at) {
                    case 'n':
                        s += '\n';
                        break;
                    case 't':
                        s += '\t';
                        break;
                    case 'r':
                        s += '\r';
                        break;
                    case 'b':
                        s += '\b';
                        break;
                    case 'f':
                        s += '\f';
                        break;
                    case 'u': {
                        if (end - at < 5) return false;
                        auto four = [&](unsigned& c) {
                            const std::string h(at + 1, 4);
                            char* e;
                            c = strtoul(h.c_str(), &e, 16);
                            at += 4;
                            return !*e;
                        };
                        unsigned c;
                        if (!four(c)) return false;
                        if (c >= 0xd800 && c < 0xe000) {  // half of a pair, which spells one character
                            unsigned low = 0;
                            if (c < 0xdc00 && end - at >= 7 && at[1] == '\\' && at[2] == 'u') {
                                at += 2;
                                if (!four(low)) return false;
                            }
                            if (low >= 0xdc00 && low < 0xe000) {
                                c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
                                s += char(0xf0 | c >> 18);
                                s += char(0x80 | (c >> 12 & 63));
                                s += char(0x80 | (c >> 6 & 63));
                                s += char(0x80 | (c & 63));
                                break;
                            }
                            c = 0xfffd;
                        }
                        if (c < 0x80)
                            s += char(c);
                        else if (c < 0x800) {
                            s += char(0xc0 | c >> 6);
                            s += char(0x80 | (c & 63));
                        } else {
                            s += char(0xe0 | c >> 12);
                            s += char(0x80 | (c >> 6 & 63));
                            s += char(0x80 | (c & 63));
                        }
                        break;
                    }
                    default:
                        s += *at;
                }
            }
            if (at >= end) return false;
            ++at;
            return true;
        }

        bool Read(Value& v, int deep = 0) {
            Space();
            if (at >= end || deep > 16 || --left < 0) return false;
            const char c = *at;
            if (c == '"') {
                v.kind = Value::Text;
                return Quoted(v.s);
            }
            if (c == '[' || c == '{') {
                const char stop = c == '[' ? ']' : '}';
                v.kind = c == '[' ? Value::List : Value::Table;
                ++at;
                Space();
                if (at < end && *at == stop) {
                    ++at;
                    return true;
                }
                for (;;) {
                    if (c == '{') {
                        Space();
                        std::string k;
                        if (!Quoted(k)) return false;
                        Space();
                        if (at >= end || *at++ != ':') return false;
                        v.keys.push_back(k);
                    }
                    v.list.emplace_back();
                    if (!Read(v.list.back(), deep + 1)) return false;
                    Space();
                    if (at >= end) return false;
                    if (*at == ',') {
                        ++at;
                        continue;
                    }
                    return *at++ == stop;
                }
            }
            for (auto& [w, k, n] : {std::tuple{"true", Value::Bool, 1}, std::tuple{"false", Value::Bool, 0},
                                    std::tuple{"null", Value::Null, 0}})
                if (const size_t l = strlen(w); size_t(end - at) >= l && !strncmp(at, w, l)) {
                    at += l;
                    v.kind = k;
                    v.n = n;
                    return true;
                }
            const char* from = at;
            bool whole = true;
            while (at < end && (isdigit(uint8_t(*at)) || strchr("+-.eE", *at))) {
                whole &= isdigit(uint8_t(*at)) || *at == '-';
                ++at;
            }
            const std::string t(from, at);
            if (t.empty() || t.size() > 40) return false;
            char* e;
            v.n = strtod(t.c_str(), &e);
            v.kind = whole ? Value::Int : Value::Float;
            return !*e;
        }
    };

    static int FToJson(lua_State* L) {
        std::string s;
        Json(ToValue(L, 1), s);
        if (s.size() > kMaxData) Fail(L, "ToJson: too much data (1 MB at most)");
        Push(L, s);
        return 1;
    }

    static int FFromJson(lua_State* L) {
        const std::string s = Str(L, 1);
        Reader r{s.data(), s.data() + s.size()};
        Value x;
        if (!r.Read(x) || (r.Space(), r.at != r.end)) Fail(L, "FromJson: this is not JSON");
        PushValue(L, x);
        return 1;
    }

    static int FClients(lua_State* L) {
        const auto all = Self(L).host.clients();
        lua_createtable(L, int(all.size()), 0);
        int k = 0;
        for (auto& c : all) {
            lua_createtable(L, 0, 5);
            lua_pushinteger(L, c.id);
            lua_rawsetfield(L, -2, "id");
            Push(L, c.name);
            lua_rawsetfield(L, -2, "name");
            Push(L, c.steam);
            lua_rawsetfield(L, -2, "steamid");
            lua_pushboolean(L, c.host);
            lua_rawsetfield(L, -2, "host");
            lua_pushboolean(L, c.admin);
            lua_rawsetfield(L, -2, "admin");
            lua_rawseti(L, -2, ++k);
        }
        return 1;
    }

    static int FTell(lua_State* L) {
        Self(L).host.tell(Int(L, 1), Str(L, 2).substr(0, 400));
        return 0;
    }

    static int FKick(lua_State* L) { return Bool(L, Self(L).host.kick(Int(L, 1), Str(L, 2).substr(0, 200))); }

    static int FLog(lua_State* L) {
        auto& p = Self(L);
        p.Line(p.name + ": " + Str(L, 1).substr(0, 1000));
        return 0;
    }

    // act(who, what, a, b, c, text): nil when it failed, a number, or a list
    static int FDo(lua_State* L) {
        double abc[3]{};
        for (int i = 0; i < 3; ++i)
            if (!lua_isnoneornil(L, 3 + i))
                if (abc[i] = Num(L, 3 + i); !(abc[i] > -1e8 && abc[i] < 1e8)) Fail(L, "number is out of range");
        const std::string what = Str(L, 2);
        const auto r =
            Self(L).host.act(Int(L, 1), what, abc, lua_isnoneornil(L, 6) ? std::string() : Str(L, 6).substr(0, 200));
        const bool list = what == "zombies" || what == "itemsnear" || what == "thrown";
        if (r.empty() && !list) {
            lua_pushnil(L);
            return 1;
        }
        if (r.size() == 1 && !list) {
            lua_pushnumber(L, r[0]);
            return 1;
        }
        lua_createtable(L, int(r.size()), 0);
        int k = 0;
        for (double d : r) {
            lua_pushnumber(L, d);
            lua_rawseti(L, -2, ++k);
        }
        return 1;
    }

    static int FItems(lua_State* L) { return Texts(L, Self(L).host.items()); }

    static int FMaps(lua_State* L) { return Texts(L, Self(L).host.maps()); }

    static int FAdded(lua_State* L) {
        auto& p = Self(L);
        const std::string n = Str(L, 1).substr(0, 60);
        if (!p.Named(0, n)) Fail(L, "too many commands");
        p.host.added(n, Str(L, 2).substr(0, 200));
        return 0;
    }

    static int FCheat(lua_State* L) {
        return Bool(L, Self(L).host.cheat(
                           (Str(L, 1) + " " + (lua_isnoneornil(L, 2) ? std::string() : Str(L, 2))).substr(0, 200)));
    }

    static int FText(lua_State* L) {
        auto& p = Self(L);
        Push(L, p.host.text ? p.host.text(Int(L, 1), Str(L, 2)) : std::string());
        return 1;
    }

    static int FDefine(lua_State* L) {
        auto& p = Self(L);
        if (p.host.define)
            p.host.define(Str(L, 1).substr(0, 80), Str(L, 2).substr(0, 60), Str(L, 3).substr(0, 300),
                          Str(L, 4).substr(0, 200), Str(L, 5).substr(0, 180), Str(L, 6).substr(0, 60), Num(L, 7));
        return 0;
    }

    static int FSay(lua_State* L) {
        auto& p = Self(L);
        return Bool(L, p.host.say && p.host.say(Str(L, 1).substr(0, 200)));
    }

    static int FMail(lua_State* L) {
        if (auto& f = Self(L).host.mail) f(Int(L, 1), Str(L, 2).substr(0, kMail));
        return 0;
    }

    static int FAnswer(lua_State* L) {
        auto& f = Self(L).host.answer;
        return Bool(L, f && f(Str(L, 1).substr(0, 1000)));
    }

    // require("name"): lib\name.luau of the script's own mod, with the script's globals
    static int FLibrary(lua_State* L) {
        auto& p = Self(L);
        const std::string n = Str(L, 1);
        if (n.empty() || n.size() > 60 ||
            n.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != n.npos)
            Fail(L, "require: the name of a file in the lib folder, without .luau");
        if (++p.libraries_ > 100) Fail(L, "require: too many files");
        std::string src;
        {
            const auto file = p.data_.parent_path() / "lib" / (n + ".luau");
            std::error_code e;
            if (std::filesystem::is_regular_file(file, e) && std::filesystem::file_size(file, e) <= 400 << 10) {
                std::ifstream in(file, std::ios::binary);
                src.assign(std::istreambuf_iterator<char>(in), {});
                if (src.starts_with("\xEF\xBB\xBF")) src.erase(0, 3);
                src = Compile(src.data(), src.size());
            }
        }
        if (src.empty()) Fail(L, "require: no lib/" + n + ".luau in this mod");
        lua_getref(L, p.own_);
        if (luau_load(L, ("=" + p.name.substr(0, p.name.find('/')) + "/lib/" + n + ".luau").c_str(), src.data(),
                      src.size(), lua_gettop(L)))
            lua_error(L);
        return 1;
    }

    static int FModels(lua_State* L) {
        auto& p = Self(L);
        return Texts(L, p.host.models ? p.host.models(p.data_.parent_path()) : std::vector<std::string>{});
    }

    static int FModel(lua_State* L) {
        auto& p = Self(L);
        return Bool(L, p.host.model && p.host.model(p.data_.parent_path(), Str(L, 1)));
    }

    static int FCamera(lua_State* L) {
        if (auto& f = Self(L).host.camera) f(Str(L, 1), Num(L, 2), Num(L, 3));
        return 0;
    }

    static int FWant(lua_State* L) {
        if (auto& f = Self(L).host.want) f(Str(L, 1).substr(0, 80));
        return 0;
    }

    static int FPhysics(lua_State* L) {
        if (auto& f = Self(L).host.physics) f(Str(L, 1), Num(L, 2));
        return 0;
    }

    static int FAddNative(lua_State* L) {
        auto& p = Self(L);
        const std::string n = Str(L, 1);
        if (n.empty() || n.size() > 80) Fail(L, "a native needs a name of up to 80 letters");
        if (!p.HasNative(n) && (!p.host.addNative || !p.host.addNative(n))) Fail(L, n + " belongs to another script");
        if (!p.Named(3, n)) Fail(L, "too many natives");
        return 0;
    }

    static int FHasNative(lua_State* L) {
        auto& f = Self(L).host.hasNative;
        return Bool(L, f && f(Str(L, 1)));
    }

    static int FCallNative(lua_State* L) {
        auto& f = Self(L).host.callNative;
        const auto r = f ? f(Str(L, 1), Str(L, 2).substr(0, kText)) : std::nullopt;
        if (r)
            Push(L, *r);
        else
            lua_pushnil(L);
        return 1;
    }

    static int FForward(lua_State* L) {
        if (auto& f = Self(L).host.forward) f(Str(L, 1).substr(0, 80), Str(L, 2).substr(0, kText));
        return 0;
    }

    static int FShare(lua_State* L) {
        auto& p = Self(L);
        const std::string n = Str(L, 1).substr(0, 80);
        if (!p.host.share) return 0;
        if (lua_isnoneornil(L, 2)) {
            p.host.share(n, nullptr);
            return 0;
        }
        if (!p.Named(1, n)) Fail(L, "too many shared names");
        const std::string t = Str(L, 2).substr(0, 1000);
        p.host.share(n, &t);
        return 0;
    }

    static int FShared(lua_State* L) {
        auto& f = Self(L).host.shared;
        const char* t = f ? f(Str(L, 1)) : nullptr;
        if (t)
            lua_pushstring(L, t);
        else
            lua_pushnil(L);
        return 1;
    }

    // plain names only, no folders
    static int FAsset(lua_State* L) {
        const std::string n = Str(L, 1);
        bool plain = !n.empty() && n.size() < 80 && n[0] != '.' && n.back() != '.';
        for (char c : n) plain &= isalnum(uint8_t(c)) || c == '_' || c == '-' || c == '.';
        if (!plain) Fail(L, "ReadAsset: only names of files in assets");
        const auto f = Self(L).data_.parent_path() / "assets" / n;
        std::error_code ec;
        const auto size = std::filesystem::file_size(f, ec);
        if (ec || size > 4 << 20 || !std::filesystem::is_regular_file(std::filesystem::symlink_status(f, ec))) {
            lua_pushnil(L);
            return 1;
        }
        std::ifstream in(f, std::ios::binary);
        Push(L, std::string((std::istreambuf_iterator<char>(in)), {}));
        return 1;
    }

    static int FHud(lua_State* L) {
        auto& p = Self(L);
        if (!p.host.hud) return 0;
        const std::string n = Str(L, 1).substr(0, 160), t = Str(L, 2).substr(0, 300);
        if (t.empty())
            p.names_[2].erase(n);
        else if (!p.Named(2, n))
            Fail(L, "too much on the screen");
        p.host.hud(p.name + "/" + n, t, Num(L, 3), Num(L, 4), Num(L, 5),
                   int(strtoul(Str(L, 6).c_str(), nullptr, 16) & 0xffffff));
        return 0;
    }

    static int FMenu(lua_State* L) {
        auto& p = Self(L);
        p.host.menu(&p, Int(L, 1), Str(L, 2).substr(0, 80), List(L, 3, 200));
        return 0;
    }

    static int FGrid(lua_State* L) {
        auto& p = Self(L);
        if (p.host.grid) p.host.grid(&p, Int(L, 1), List(L, 2, 260));
        return 0;
    }

    static int FNow(lua_State* L) {
        lua_pushnumber(L, Self(L).host.now());
        return 1;
    }

    static int FMap(lua_State* L) {
        Push(L, Self(L).host.map());
        return 1;
    }

    static int FChange(lua_State* L) { return Bool(L, Self(L).host.changeMap(Str(L, 1))); }

    static int FNext(lua_State* L) { return Bool(L, Self(L).host.nextMap(Str(L, 1))); }

    static int FCommand(lua_State* L) { return Bool(L, Self(L).host.command(Str(L, 1))); }

    static int FGetCvar(lua_State* L) {
        double d;
        if (Self(L).host.getCvar(Str(L, 1), &d))
            lua_pushnumber(L, d);
        else
            lua_pushnil(L);
        return 1;
    }

    static int FSetCvar(lua_State* L) { return Bool(L, Self(L).host.setCvar(Str(L, 1), Num(L, 2))); }

    // "key <tab> type <tab> value" lines. tables and lists as json
    static std::string Esc(const std::string& s) {
        std::string r;
        for (char c : s)
            if (c == '\\')
                r += "\\\\";
            else if (c == '\n')
                r += "\\n";
            else if (c == '\t')
                r += "\\t";
            else if (c == '\r')
                r += "\\r";
            else
                r += c;
        return r;
    }

    static std::string Unesc(const std::string& s) {
        std::string r;
        for (size_t i = 0; i < s.size(); ++i)
            if (s[i] == '\\' && i + 1 < s.size()) {
                const char c = s[++i];
                r += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
            } else
                r += s[i];
        return r;
    }

    static int FSave(lua_State* L) {
        luaL_checktype(L, 1, LUA_TTABLE);
        const Value all = ToValue(L, 1);
        if (all.kind != Value::Table && !all.list.empty()) Fail(L, "SaveData: names must be text");
        std::string out;
        for (size_t i = 0; i < all.list.size(); ++i) {
            const Value& x = all.list[i];
            char type = 0, b[40];
            std::string value;
            switch (x.kind) {
                case Value::Text:
                    type = 's';
                    value = x.s;
                    break;
                case Value::Int:
                    snprintf(b, sizeof b, "%.0f", x.n);
                    type = 'i';
                    value = b;
                    break;
                case Value::Float:
                    snprintf(b, sizeof b, "%.17g", x.n);
                    type = 'f';
                    value = b;
                    break;
                case Value::Bool:
                    type = 'b';
                    value = x.n != 0 ? "1" : "0";
                    break;
                case Value::Table:
                case Value::List:
                case Value::Vec:
                    type = 'j';
                    Json(x, value);
                    break;
                default:
                    Fail(L, "SaveData: only text, numbers, true/false and tables of them can be saved");
            }
            out += Esc(all.keys[i]) + '\t' + type + '\t' + Esc(value) + '\n';
            if (out.size() > kMaxData) Fail(L, "SaveData: too much data (1 MB at most)");
        }
        auto& p = Self(L);
        std::error_code ec;
        std::filesystem::create_directories(p.data_, ec);
        const auto file = p.File(), tmp = std::filesystem::path(file.wstring() + L".tmp");
        {
            std::ofstream f(tmp, std::ios::binary);
            f << out;
            f.close();
            if (!f) return Bool(L, false);
        }
        std::filesystem::rename(tmp, file, ec);
        return Bool(L, !ec);
    }

    static int FLoad(lua_State* L) {
        lua_newtable(L);
        std::error_code ec;
        auto file = Self(L).File();
        if (!std::filesystem::exists(file, ec)) file = Self(L).File(false);  // from before they were kept apart
        std::ifstream f(file, std::ios::binary);
        std::string line;
        size_t total = 0;
        while (std::getline(f, line) && (total += line.size()) <= kMaxData + 65536) {
            const size_t a = line.find('\t');
            if (a == std::string::npos || line.size() < a + 3 || line[a + 2] != '\t') continue;
            const std::string k = Unesc(line.substr(0, a)), val = Unesc(line.substr(a + 3));
            Push(L, k);
            switch (line[a + 1]) {
                case 'i':
                case 'f':
                    lua_pushnumber(L, strtod(val.c_str(), nullptr));
                    break;
                case 'b':
                    lua_pushboolean(L, val == "1");
                    break;
                case 'j': {
                    Reader r{val.data(), val.data() + val.size()};
                    Value x;
                    if (!r.Read(x)) x = {};
                    PushValue(L, x);
                    break;
                }
                default:
                    Push(L, val);
            }
            lua_rawset(L, -3);
        }
        return 1;
    }

    std::filesystem::path File(bool apart = true) const {
        std::filesystem::path p = std::filesystem::path(name).stem();
        if (apart && !side_.empty()) p += "." + side_;
        return data_ / (p += ".txt");
    }
};

class Engine {
public:
    struct Source {
        std::string mod;
        std::filesystem::path scripts, data;
    };

    Host host;
    std::string builtin;  // always runs first
    static constexpr size_t kMaxScript = 400 << 10;

    void Load(const std::vector<Source>& mods) {
        Unload();
        const auto began = std::chrono::steady_clock::now();
        if (!builtin.empty()) {
            auto p = std::make_unique<Plugin>(host, std::filesystem::path());
            if (p->Load(host.client ? "unchained/screen" : "unchained/votes", builtin)) plugins.push_back(std::move(p));
        }
        for (auto& m : mods) {
            std::error_code ec;
            std::vector<std::filesystem::path> files;
            for (std::filesystem::directory_iterator i(m.scripts, ec), end; !ec && i != end; i.increment(ec))
                if (std::error_code e;
                    i->is_regular_file(e) && i->path().extension() == L".luau" && i->file_size(e) <= kMaxScript)
                    files.push_back(i->path());
            std::sort(files.begin(), files.end());
            if (files.size() > 100) files.resize(100);
            for (auto& f : files) {
                if (std::chrono::steady_clock::now() - began > std::chrono::seconds(10)) {
                    host.log(m.mod + ": loading takes too long, leaving the rest out");
                    return;
                }
                std::ifstream in(f, std::ios::binary);
                const std::string src((std::istreambuf_iterator<char>(in)), {});
                const auto u8 = f.filename().u8string();
                auto p = std::make_unique<Plugin>(host, m.data, m.scripts.filename().string());
                const bool ok = p->Load(m.mod + "/" + std::string(u8.begin(), u8.end()), src);
                host.log(p->name + (ok ? ": loaded" : ": not loaded"));
                if (ok) plugins.push_back(std::move(p));
            }
        }
    }

    // a script can cause this while it runs, so a busy one stays until the next tick. moving the list keeps it valid
    // for the loops below
    void Unload() {
        for (auto& p : plugins) p->Retire();
        if (std::any_of(plugins.begin(), plugins.end(), [](auto& p) { return p->Busy(); }))
            retired.push_back(std::move(plugins));
        plugins.clear();
        console_ = nullptr;
    }

    // runs until the map changes or scripts reload, and hears events like the others
    void Do(const std::string& line, const std::function<void(const std::string&)>& say,
            const std::filesystem::path& data) {
        if (!console_) {
            shell_ = host;
            shell_.log = [say](const std::string& s) { say(s.starts_with("console: ") ? s.substr(9) : s); };
            auto p = std::make_unique<Plugin>(shell_, data);
            if (!p->Load("console", "")) return;
            console_ = p.get();
            plugins.push_back(std::move(p));
        }
        console_->Do(line);
    }

    size_t Count() const { return plugins.size() - (builtin.empty() || plugins.empty() ? 0 : 1); }

    bool Fire(const std::string& event, int client = 0, const std::string& text = {}) {
        bool stop = false;
        for (auto& p : plugins) stop |= p->Fire(event, client, text);
        return stop;
    }

    bool HasNative(const std::string& n) const {
        return std::any_of(plugins.begin(), plugins.end(), [&](auto& p) { return p->HasNative(n); });
    }

    std::optional<std::string> Native(const std::string& n, const std::string& text) {
        for (auto& p : plugins)
            if (p->HasNative(n)) return p->Native(n, text);
        return {};
    }

    void Forward(const std::string& n, const std::string& text) {
        for (auto& p : plugins) p->Forward(n, text);
    }

    bool Item(const std::string& event, int who, int item, const std::string& how = {}) {
        bool stop = false;
        for (auto& p : plugins) stop |= p->Item(event, who, item, how);
        return stop;
    }

    double Hurt(const std::string& event, int who, int by, double amount, bool headshot = false) {
        for (auto& p : plugins)
            if (amount > 0) amount = p->Hurt(event, who, by, amount, headshot);
        return amount;
    }

    void Death(const std::string& event, int who, int by, bool headshot, const std::string& reason) {
        for (auto& p : plugins) p->Death(event, who, by, headshot, reason);
    }

    bool Move(Step& s) {
        bool used = false;
        for (auto& p : plugins) used |= p->Move(s);
        return used;
    }

    bool Jump(int id, bool mine, const double* before, double* v) {
        bool used = false;
        for (auto& p : plugins) used |= p->Jump(id, mine, before, v);
        return used;
    }

    bool Called(int id, const Value& who, const Value& args) {
        bool stop = false;
        for (auto& p : plugins) stop |= p->Called(id, who, args);
        return stop;
    }

    void Frame(double dt) {
        for (auto& p : plugins) p->Frame(dt);
    }

    void Tick() {
        std::erase_if(retired,
                      [](auto& l) { return std::none_of(l.begin(), l.end(), [](auto& p) { return p->Busy(); }); });
        for (auto& p : plugins) p->Tick();
    }

    void Gridded(const void* owner, int id, int cell) {
        for (auto& p : plugins)
            if (p.get() == owner) {
                p->Gridded(id, cell);
                return;
            }
    }

    void Picked(const void* owner, int id, int choice) {
        for (auto& p : plugins)
            if (p.get() == owner) {
                p->Picked(id, choice);
                return;
            }
    }

    // "!slap bob" or "/slap bob". with bare also "slap bob"
    bool Command(int client, std::string text, bool bare = false) {
        if (text.starts_with("!") || text.starts_with("/"))
            text.erase(0, 1);
        else if (!bare)
            return false;
        const size_t sp = text.find(' ');
        std::string cmd = text.substr(0, sp), args = sp == std::string::npos ? "" : text.substr(sp + 1);
        for (char& c : cmd) c = char(tolower(static_cast<unsigned char>(c)));
        args.erase(0, args.find_first_not_of(' '));
        if (cmd.empty()) return false;
        for (auto& p : plugins)
            if (p->Command(cmd, client, args)) return true;
        return false;
    }

private:
    Host shell_;
    Plugin* console_ = nullptr;
    std::vector<std::unique_ptr<Plugin>> plugins;
    std::vector<std::vector<std::unique_ptr<Plugin>>> retired;
};
}
