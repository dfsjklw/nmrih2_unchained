// Scripts that try to do harm: the engine may stop them, and must survive without a crash, a hang, full memory or a
// full disk. "1" to "4" runs a quarter, a number above that is a seed for the last.
#include "../engine/scripting/script.h"
#include <random>
using namespace script;
static int g_failed;
namespace fs = std::filesystem;

static void Check(bool ok, const std::string& what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    g_failed += !ok;
}

struct Bench {
    Engine e;
    std::vector<std::string> log;
    double clock = 0;
    size_t sent = 0, natives = 0;
    fs::path dir;
    std::mt19937 rng{1};

    explicit Bench(const fs::path& d) : dir(d) {
        auto& h = e.host;
        h.log = [this](const std::string& s) { log.push_back(s); };
        h.clients = [] { return std::vector<Client>{{1, "Me", "1", true, true}, {2, "You", "2", false, false}}; };
        h.tell = [this](int, const std::string& s) { sent += s.size(); };
        h.kick = [](int, const std::string&) { return true; };
        h.changeMap = h.command = h.cheat = [](const std::string&) { return true; };
        h.map = [] { return std::string("Farm"); };
        h.getCvar = [](const std::string&, double* d) {
            *d = 1;
            return true;
        };
        h.setCvar = [](const std::string&, double) { return true; };
        h.now = [this] { return clock; };
        h.items = h.maps = [] { return std::vector<std::string>{"A", "B"}; };
        h.added = [](auto&&...) {};
        h.menu = [](auto&&...) {};
        h.grid = [](auto&&...) {};
        h.want = [](auto&&...) {};
        h.physics = [](auto&&...) {};
        h.share = [](auto&&...) {};
        h.shared = [](const std::string&) { return "x"; };
        h.hud = [](auto&&...) {};
        h.models = [](auto&&...) { return std::vector<std::string>{"M"}; };
        h.model = [](auto&&...) { return true; };
        h.camera = [](auto&&...) {};
        h.text = [](int, const std::string&) { return std::string("thing\nother\n"); };
        h.define = [](auto&&...) {};
        h.say = [](const std::string&) { return true; };
        h.mail = [this](int, const std::string& s) { sent += s.size(); };
        h.act = [this](int who, const std::string& w, const double* v, const std::string&) -> std::vector<double> {
            ++natives;
            if (w == "hurt") {
                e.Hurt("player_hurt", 1, 2, v[0]);
                e.Death("player_death", 1, who, false, "x");
                return {1};
            }
            if (w == "zombies" || w == "itemsnear") return {-5, -6};
            if (w == "thrown") return {1, 0, 1};
            if (w == "origin" || w == "itemorigin" || w == "angles" || w == "velocity" || w == "boxat")
                return {1, 2, 3};
            if (w == "trace") return {0.5, 1, 2, 3, 0, 0, 1};
            if (w == "health") return {40, 100};
            return {1};
        };
        h.engine = [this](const std::string& what, int id, const std::string& name, const std::vector<Value>& a) {
            ++natives;
            Value v;
            const auto thing = [](int n) {
                Value t;
                t.kind = Value::Object;
                t.n = n;
                return t;
            };
            if (what == "find" || what == "components" || what == "findcomponents" || what == "classes") {
                v.kind = Value::List;
                for (int i = 0; i < 3; ++i) v.list.push_back(thing(i + 1));
                if (what == "classes")
                    for (auto& x : v.list) {
                        x.kind = Value::Text;
                        x.s = "C";
                    }
                return v;
            }
            if (what == "body" || what == "item" || what == "box" || what == "hook") {
                v.kind = Value::Int;
                v.n = 100 + id;
                return v;
            }
            switch (rng() % 6) {
                case 0:
                    return v;
                case 1:
                    v.kind = Value::Error;
                    v.s = "no " + name;
                    return v;
                case 2:
                    v.kind = Value::Float;
                    v.n = 1.5;
                    return v;
                case 3:
                    v.kind = Value::Bool;
                    v.n = 1;
                    return v;
                case 4:
                    return thing(7);
                default:
                    v.kind = Value::List;
                    v.list = a;
                    return v;
            }
        };
    }

    double Load(const std::string& s) {
        fs::remove_all(dir);
        fs::create_directories(dir);
        std::ofstream(dir / "s.luau", std::ios::binary) << s;
        return Time([&] { e.Load({{"x", dir, dir / "data"}}); });
    }

    template <class F>
    static double Time(F f) {
        const auto t = std::chrono::steady_clock::now();
        f();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    }

    double Poke() {
        return Time([&] {
            clock += 1;
            e.Tick();
            e.Fire("player_say", 1, "hi");
            e.Hurt("player_hurt", 1, 2, 10);
            e.Frame(0.01);
            Step s{};
            s.id = 1;
            s.v[0] = 5;
            e.Move(s);
            e.Command(1, "!x a b");
            Value w, a;
            a.kind = Value::Table;
            e.Called(100, w, a);
        });
    }
};

static std::string Rep(const std::string& s, int n) {
    std::string r;
    r.reserve(s.size() * size_t(n));
    while (n--) r += s;
    return r;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const fs::path dir = argv[1];
    const int part = argc > 2 ? atoi(argv[2]) : 0;
    const double slow = argc > 3 ? atof(argv[3]) : 1;  // slower with checks built in
    const std::string every =
        "local function all(f) for _, n in { 'player_say', 'player_hurt', 'frame', 'player_move', 'player_death' } do "
        "On(n, f) end Every(0.1, f); AddCommand('x', f); HookFunction('C', 'F', f) end\n";
    const std::string many = "for i = 1, 40 do ";
    const std::vector<std::pair<const char*, std::string>> bad = {
        {"endless loop", "while true do end"},
        {"endless loop that catches", "while true do pcall(function() while true do end end) end"},
        {"loop in a handler", "xpcall(error, function() while true do end end)"},
        {"loops in every event",
         every + "all(function() while true do pcall(function() while true do end end) end end)"},
        {"loop in a coroutine",
         "local c = coroutine.wrap(function() while true do pcall(function() while true do end end) end end) c()"},
        {"text that doubles", "local s = 'x' while true do s = s .. s end"},
        {"text that doubles, caught",
         "while true do pcall(function() local s = 'x' while true do s = s .. s end end) end"},
        {"rep", "string.rep('x', 2^31 - 1)"},
        {"many reps",
         "local t = {} while true do pcall(function() table.insert(t, string.rep(tostring(#t), 1e6)) end) end"},
        {"table.create", "table.create(2^31 - 1, 1)"},
        {"table.create, caught",
         many + "pcall(table.create, 2^i, 1) pcall(table.create, -2^i) pcall(table.create, 2^i * 16) end"},
        {"tables for ever", "local t = {} while true do t = { t, {}, {} } end"},
        {"buffers",
         many + "pcall(buffer.create, 2^i) pcall(buffer.create, -2^i) end local b = buffer.create(8) for _, o in { -1, "
                "8, 7, 2^31, -2^31, 0/0, 1/0 } do pcall(buffer.writef64, b, o, 1) pcall(buffer.readf64, b, o) "
                "pcall(buffer.fill, b, o, 255, 100) pcall(buffer.copy, b, o, b, 0, 8) pcall(buffer.writestring, b, o, "
                "'xxxxxxxxxxxx') pcall(buffer.readstring, b, o, 100) end"},
        {"deep recursion", "local function f(n) return f(n + 1) + 1 end f(1)"},
        {"recursion through pcall", "local function f() pcall(f) pcall(f) end f()"},
        {"recursion through sort",
         "local function f() table.sort({ 3, 2, 1 }, function(a, b) f() return a < b end) end f()"},
        {"recursion through gsub", "local function f() string.gsub('aaa', 'a', f) end f()"},
        {"recursion through metatables",
         "local t = {} setmetatable(t, { __index = function(s, k) return s[k .. 'x'] end }) print(t.a)"},
        {"chain of __index", "local t = {} for i = 1, 1e5 do t = setmetatable({}, { __index = t }) end print(t.x)"},
        {"circle of __index",
         "local a, b = {}, {} setmetatable(a, { __index = b }) setmetatable(b, { __index = a }) print(a.x)"},
        {"recursion through tostring",
         "local t t = setmetatable({}, { __tostring = function() return tostring(t) end }) Log(t)"},
        {"nested coroutines", "local function f() coroutine.wrap(f)() end f()"},
        {"sort that lies",
         "local t = {} for i = 1, 5000 do t[i] = i end pcall(table.sort, t, function() return true end) "
         "pcall(table.sort, t, function() table.clear(t) return math.random() > 0.5 end) pcall(table.sort, t, "
         "function(a, b) t[#t + 1] = 1 return true end)"},
        {"unpack",
         "pcall(function() local t = table.create(1e6, 1) return #{ table.unpack(t) } end) pcall(table.unpack, {}, 1, "
         "2^31 - 1) pcall(table.unpack, {}, -2^31, 2^31 - 1) pcall(string.byte, string.rep('x', 1e7), 1, -1) "
         "pcall(string.char, table.unpack(table.create(7000, 65)))"},
        {"table.move",
         "pcall(table.move, {}, 1, 2^31 - 2, 1) pcall(table.move, { 1 }, 1, 2^31 - 2, 2) pcall(table.move, { 1 }, "
         "-2^31, 1, 5) local t = {} t[2^31 - 2] = 1 pcall(table.move, t, 1, 2^31 - 2, 1, {})"},
        {"long concat", "local t = table.create(1e6, string.rep('x', 1e6)) table.concat(t, 'y')"},
        {"slow pattern", "string.find(string.rep('a', 1e5), string.rep('a?', 200) .. string.rep('a', 200))"},
        {"slow pattern 2", "string.match(string.rep('a', 1e6), '.-.-.-.-.-.-b')"},
        {"slow gsub", "string.gsub(string.rep('a', 1e7), '.-b', '')"},
        {"slow plain search", "string.find(string.rep('a', 4e7), string.rep('a', 2e7) .. 'b', 1, true)"},
        {"slow plain search, many",
         "while true do pcall(string.find, string.rep('a', 4e6), string.rep('a', 240) .. 'b', 1, true) end"},
        {"slow split", "string.split(string.rep('a', 4e7), string.rep('a', 2e7) .. 'b')"},
        {"deep pattern",
         "pcall(string.find, string.rep('(', 1e6), string.rep('(', 1e6)) pcall(string.find, 'x', string.rep('[', 1e6)) "
         "pcall(string.match, 'x', '%f') pcall(string.gsub, 'x', '%', '%')"},
        {"format",
         "for _, f in { '%', '%99999d', '%.99999f', '%s%s%s', '%n', '%*d', '%q', '%c', '%5.5.5d', string.rep('%f', "
         "1e4) } do pcall(string.format, f, 1e308, 2, 3) end"},
        {"pack",
         "for _, f in { 's16', 'i16', '!16i16', 'z', 'c2147483647', 'c99999999999', 'i17', 's0', '>I16', 'xxxx' } do "
         "pcall(string.pack, f, 1) pcall(string.pack, f, 'x') pcall(string.unpack, f, 'xxxxxxxxxxxxxxxxxx', 2^31) "
         "pcall(string.unpack, f, string.rep('\\255', 40), -5) pcall(string.packsize, f) end"},
        {"log for ever", "while true do Log(string.rep('x', 1e4)) end"},
        {"log in every event", every + "all(function() for i = 1, 1e5 do Log('y') end end)"},
        {"names for ever",
         "local i = 0 while true do i += 1 pcall(SetHudText, 'n' .. i, 'x') pcall(Share, 'n' .. i, 'x') "
         "pcall(AddCommand, 'n' .. i, print) pcall(HookFunction, 'C', 'F' .. i, print) end"},
        {"timers for ever", "while true do Every(0.05, function() for i = 1, 100 do Every(0.05, print) end end) end"},
        {"hurting inside hurting",
         "On('player_hurt', function(e) e.player:Hurt(1) end) On('player_death', function(e) GetPlayer(1):Hurt(1) "
         "GetPlayer(1):Hurt(1) end) GetPlayer(1):Hurt(1)"},
        {"hurting from a coroutine",
         "On('player_hurt', function(e) coroutine.wrap(function() e.player:Hurt(1) coroutine.yield() end)() "
         "pcall(coroutine.yield) end) coroutine.wrap(function() GetPlayer(1):Hurt(1) end)()"},
        {"taking hold of our own threads",
         "local c = {} On('player_hurt', function(e) table.insert(c, coroutine.running()) for _, t in c do "
         "pcall(coroutine.resume, t) pcall(coroutine.close, t) pcall(coroutine.status, t) end e.player:Hurt(1) for _, "
         "t in c do pcall(coroutine.close, t) end end) for i = 1, 5 do GetPlayer(1):Hurt(1) end"},
        {"values for the game: a list many times over",
         "local t = {} for i = 1, 16 do local n = {} for k = 1, 10 do n[k] = t end t = n end pcall(ToJson, t) "
         "pcall(function() FindActor('x'):Call('F', t) end) SaveData({ a = t })"},
        {"the same text many times",
         "local s = string.rep('x', 1e7) local t = table.create(1e5, s) pcall(ToJson, t) FindActor('x'):Call('F', "
         "table.unpack(t, 1, 5000))"},
        {"a list in itself",
         "local t = {} t[1] = t t.x = t pcall(ToJson, t) pcall(SaveData, t) FindActor('x'):Set('a', t)"},
        {"a _ref that changes the list",
         "local t = {} for i = 1, 100 do t[i] = setmetatable({}, { __index = { _ref = function() table.clear(t) return "
         "i end } }) end pcall(ToJson, t) pcall(ToJson, { a = t }) for _, r in { 1e300, 0/0, 'x', {}, -1 } do "
         "pcall(ToJson, setmetatable({}, { __index = { _ref = function() return r end } })) end"},
        {"deep JSON",
         "pcall(FromJson, string.rep('[', 1e6)) pcall(FromJson, string.rep('{\"a\":', 1e5)) pcall(FromJson, '[' .. "
         "string.rep('1,', 3e5) .. '1]') pcall(FromJson, '\"\\\\u12') pcall(FromJson, '\"\\\\') pcall(FromJson, '-') "
         "pcall(FromJson, '1e999999')"},
        {"odd numbers",
         every +
             "all(function(e) for _, n in { 0/0, 1/0, -1/0, 1e308, -1e308, 2^53, 2^63, -2^63, 0.5, 2^31, -2^31 - 1 } "
             "do pcall(GetPlayer, n) pcall(After, n, print) pcall(SetGravity, n) pcall(function() "
             "GetPlayer(1):SetOrigin(Vector(n, n, n)) end) pcall(ShowMenu, 'x', { n }, print) pcall(SaveData, { n = n "
             "}) if type(e) == 'table' then e.damage = n e.velocity = Vector(n, n, n) end end return true end)"},
        {"changed objects",
         "local p = GetPlayer(1) for _, i in { 0/0, 1e300, 'x', {}, true, -1, 2^31 } do p.id = i for _, m in { "
         "'GetHealth', 'GetOrigin', 'IsValid', 'GetItems', 'GetClass', 'Kill', 'GetController', 'Print' } do "
         "pcall(p[m], p, 1, 2, 3) end end"},
        {"changing what is ours",
         "for n, v in _G do pcall(function() _G[n] = nil end) end pcall(function() getmetatable(GetPlayer(1)).__index "
         "= nil end) pcall(function() getmetatable(Vector()).__index = nil end) pcall(function() "
         "getmetatable('').__index = nil end) pcall(table.clear, string) pcall(setmetatable, string, {}) pcall(rawset, "
         "math, 'x', 1) pcall(table.clear, getmetatable(_G).__index)"},
        {"finalizers and weak tables",
         "for i = 1, 1e5 do setmetatable({}, { __mode = 'kv', __gc = function() while true do end end, __close = error "
         "}) end"},
        {"error objects", every + "all(function() error(setmetatable({}, { __tostring = function() while true do end "
                                  "end })) end) error({})"},
        {"out of memory, then more",
         every + "local t = {} pcall(function() while true do table.insert(t, buffer.create(1e6)) end end) "
                 "pcall(function() while true do table.insert(t, {}) end end) all(function() local s = '' for i = 1, "
                 "100 do s = s .. string.rep('x', i) end end)"},
    };
    const std::vector<std::pair<const char*, std::string>> text = {
        // for the compiler
        {"bytecode", std::string("\x06\x03\x01\x00\x00\x00", 6) + Rep("\xff", 200)},
        {"zeros", std::string(5000, 0)},
        {"noise",
         [] {
             std::mt19937 r(5);
             std::string s;
             for (int i = 0; i < 100000; ++i) s += char(r());
             return s;
         }()},
        {"deep brackets", "local x = " + Rep("(", 500000)},
        {"deep tables", "local x = " + Rep("{", 500000)},
        {"deep functions", Rep("function() return ", 60000)},
        {"deep blocks", Rep("do ", 300000)},
        {"deep ifs", Rep("if x then else", 70000)},
        {"long unary", "local x = " + Rep("-", 1000) + Rep("not ", 200000) + "x"},
        {"long concat", "local x = ''" + Rep(" .. ''", 160000)},
        {"long sum", "local x = 1" + Rep(" + 1", 250000)},
        {"long and", "local x = y" + Rep(" and y", 160000)},
        {"long call chain", "f" + Rep("()", 500000)},
        {"long index chain", "local x = a" + Rep(".b", 500000)},
        {"many locals", "local a" + Rep(", a", 330000)},
        {"many functions", Rep("local function f() end ", 40000)},
        {"many functions, done well", Rep("function f() end ", 60000)},
        {"many constants",
         [] {
             std::string s = "local t = {";
             for (int i = 0; i < 120000; ++i) s += std::to_string(i) + ".5,";
             return s + "}";
         }()},
        {"interpolation", Rep("`{", 300000)},
        {"long comment", "--[" + Rep("=", 900000) + "["},
        {"long string", "local x = \"" + Rep("\\u{10FFFF}", 90000) + "\""},
        {"type of types", "type a = " + Rep("{", 400000)},
        {"types", "local x: " + Rep("(a) -> ", 140000) + "b"},
        {"loops in loops", Rep("for i = 1, 9 do ", 200) + Rep(" end", 200)},
        {"loops unrolled", Rep("for i = 1, 8 do local x = i * 2 end ", 25000)},
        {"goto like", Rep("while true do continue ", 40000)},
    };
    Bench b(dir);
    double worst = 0;
    const char* which = "";
    const auto took = [&](const char* n, double s, double most) {
        if (s > worst) {
            worst = s;
            which = n;
        }
        if (s > most * slow) {
            printf("     %s took %.1f s\n", n, s);
            return false;
        }
        return true;
    };
    const auto harmless = [&](const char* n) {
        b.e.Load({});
        fs::remove_all(dir);
        fs::create_directories(dir);
        return b.Load("AddCommand('x', function() Log('fine') end)") < 5 && b.e.Count() == 1 &&
                       (b.log.clear(), b.e.Command(1, "!x"), !b.log.empty())
                   ? true
                   : (printf("     nothing works after %s\n", n), false);
    };
    if (part == 1 || part == 2 || !part)
        for (size_t i = 0; i < bad.size(); ++i)
            if (!part || int(i % 2) == part - 1) {
                auto& [n, s] = bad[i];
                b.log.clear();
                bool ok = took(n, b.Load(s), 1.5);
                for (int k = 0; k < 4; ++k) ok &= took(n, b.Poke(), 6);
                size_t lines = b.log.size();
                ok &= lines < 700;
                if (lines >= 700) printf("     %zu lines\n", lines);
                ok &= harmless(n);
                Check(ok, n);
            }
    if (part == 3 || !part)
        for (auto& [n, all] : text) {
            const std::string s = all.substr(0, Engine::kMaxScript);
            b.log.clear();
            Check(s.size() > 5 && took(n, b.Load(s), 5) && harmless(n), std::string("compiler: ") + n);
        }
    if (part >= 4 || !part) {  // everything a script can reach, with nonsense, over and over
        const unsigned seed = part > 4 ? unsigned(part) : 4;
        int calls = 0;
        const double until = argc > 4 ? atof(argv[4]) : 12;
        const std::string fuzz = R"lua(math.randomseed(SEED)
local fns, skip = {}, { pcall = true, xpcall = true, _G = true, error = true, SaveData = true, ReadAsset = true, print = true, Log = true, On = true, Every = true, After = true }
local function add(name, t, deep) for k, v in t do if type(v) == "function" and not skip[k] then table.insert(fns, v) elseif type(v) == "table" and deep < 2 and not skip[k] then add(k, v, deep + 1) end end end
add("", getmetatable(_G).__index, 0)
local things = { GetPlayer(1), GetZombies()[1], SpawnItem("x", Vector()), CreateBox(Vector(), Vector()), FindActor("x"), GetDoors()[1], GetPowerPanels()[1], GetGenerators()[1], GetObjectives()[1], Vector(1, 2, 3) }
for _, t in things do local c = getmetatable(t).__index; while type(c) == "table" do for _, v in c do if type(v) == "function" then table.insert(fns, v) end end local mt = getmetatable(c); c = mt and mt.__index end end
local odd = { 0, 1, -1, 2, 3, 7, 0.5, 255, 256, 65536, 2^31, -2^31, 2^31 - 1, 2^32, 2^53, 1e300, -1e300, 0/0, 1/0, -1/0, "", "x", "10", "%d%s", "[a-z]+", "()", "\0", string.rep("x", 300), string.rep("(", 50), true, false, print, function(...) return ... end, function() error("no") end }
local function value(d)
    local r = math.random(12); if r < 7 then return odd[math.random(#odd)] elseif r < 9 then return things[math.random(#things)] elseif r == 9 then return nil elseif r == 10 then return Vector(value(9) == 1 and 1 or 0, 1, 2)
    elseif r == 11 then return coroutine.create(function(...) coroutine.yield(...) end) elseif d > 2 then return {} end
    local t = {}; for i = 1, math.random(0, 6) do t[if math.random() < 0.7 then i else tostring(value(9))] = value(d + 1) end
    if math.random() < 0.2 then setmetatable(t, { __index = function() return value(9) end, __len = function() return value(9) end, __call = function(...) return ... end, __eq = function() return value(9) end, __lt = function() return true end, __iter = function() return next, {} end }) end return t
end
local calls = 0
local function go() for _ = 1, 3000 do local f, a = fns[math.random(#fns)], {}; local n = math.random(0, 6); for i = 1, n do a[i] = value(0) end local ok, r = pcall(f, table.unpack(a, 1, n)); if ok and r ~= nil and math.random() < 0.05 then things[math.random(11, 40)] = nil; table.insert(odd, r); if #odd > 200 then table.remove(odd, 35) end end calls += 1 end end
AddCommand("x", go); On("player_say", go); On("player_hurt", function(e) for k in e do e[k] = value(0) end return value(0) end); On("player_move", function(m) for k in m do m[k] = value(0) end return true end)
AddCommand("n", function(p) p:Print(#fns .. " " .. calls) end))lua";
        std::string said;
        b.e.host.tell = [&](int, const std::string& s) { said = s; };
        const auto t0 = std::chrono::steady_clock::now();
        size_t loaded = 0;
        bool ok = true;
        for (unsigned k = 0; std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < until;
             ++k) {
            std::string s = fuzz;
            s.replace(s.find("SEED"), 4, std::to_string(seed * 1000 + k));
            b.log.clear();
            b.Load(s);
            loaded += b.e.Count();
            if (!b.e.Count()) {
                for (auto& l : b.log) printf("     %s\n", l.c_str());
                break;
            }
            for (int i = 0; i < 20; ++i) ok &= took("nonsense", b.Poke(), 6);
            said.clear();
            b.e.Command(1, "!n");
            int f = 0, c = 0;
            sscanf_s(said.c_str(), "%d %d", &f, &c);
            if (!k) printf("     %d functions\n", f);
            calls += c;
        }
        printf("     %d calls, %zu of them reached the game, in %zu rounds\n", calls, b.natives, loaded);
        Check(ok && loaded && calls > 1000 && harmless("nonsense"), "nonsense");
    }
    b.e.Unload();
    printf("     slowest: %s, %.2f s\n", which, worst);
    printf("sandbox: %d failures\n", g_failed);
    return g_failed != 0;
}
