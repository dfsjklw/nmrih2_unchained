// names and types come from the game itself, and every value gets checked. a script can upset the game but not leave
// it. accounts, sign-in, saves, other servers, the console and files are off limits on any object
using script::Value;

namespace reflect {
static bool Hosting() { return g_host; }

static constexpr uint64_t kParm = 0x80, kOut = 0x100, kReturn = 0x400, kConst = 0x2,
                          kRef = 0x8000000;  // FProperty flags
static constexpr uint32_t kStatic = 0x2000, kServer = 0x200000, kCallable = 0x4000000, kEvent = 0x8000000,
                          kPure = 0x10000000, kToClient = 0x1000040;  // UFunction flags

static uint64_t NameOf(void* o) { return At<uint64_t>(o, off::ObjectName); }

static const std::string& Known(uint64_t n) {
    static std::unordered_map<uint64_t, std::string> all;
    auto [i, fresh] = all.try_emplace(n);
    if (fresh) i->second = NameText(n);
    return i->second;
}

static Value Bad(const std::string& why) {
    Value v;
    v.kind = Value::Error;
    v.s = why;
    return v;
}

static uint64_t Name(const std::string& s) { return Limited(s); }

static bool Has(const std::string& text, std::initializer_list<const char*> words) {
    const std::string l = Lower(text);
    for (auto* w : words)
        if (l.find(w) != l.npos) return true;
    return false;
}

static bool ClosedClass(uint64_t cls) {
    static std::unordered_map<uint64_t, bool> known;
    auto [i, fresh] = known.try_emplace(cls);
    if (fresh)
        i->second = Has(Known(cls), {"account",      "backend",
                                     "playfab",      "login",
                                     "session",      "party",
                                     "friend",       "matchmak",
                                     "lobby",        "http",
                                     "online",       "telemetry",
                                     "analytic",     "achievement",
                                     "entitle",      "purchase",
                                     "currency",     "store",
                                     "savegame",     "console",
                                     "commandlet",   "cheat",
                                     "voicechat",    "voiceplayer",
                                     "anticheat",    "steam",
                                     "usersettings", "localplayer",
                                     "gameinstance", "webbrowser",
                                     "filemedia",    "scenecapture",
                                     "replay",       "debugger",
                                     "blueprintfunctionlibrary",
                                     "editabletext"});  // people type passwords into those
    return i->second;
}

static bool ClosedMember(uint64_t name) {
    static std::unordered_map<uint64_t, bool> known;
    auto [i, fresh] = known.try_emplace(name);
    if (fresh)
        i->second =
            Has(Known(name),
                {"account",     "backend",     "playfab",     "login",        "logout",     "session",   "party",
                 "friend",      "matchmak",    "lobby",       "http",         "url",        "online",    "telemetry",
                 "analytic",    "achievement", "entitle",     "purchase",     "currency",   "loadout",   "savegame",
                 "saveto",      "console",     "command",     "exec",         "cheat",      "travel",    "kick",
                 "voice",       "speak",       "mute",        "blockplayer",  "uniqueid",   "uniquenet", "netid",
                 "steam",       "address",     "password",    "token",        "email",      "crash",     "report",
                 "screenshot",  "mainmenu",    "switchlevel", "restartlevel", "changename", "setname",   "debug",
                 "experience",  "leveldata",   "challenge",   "award",        "moderat",    "backfill",  "reconnect",
                 "servertitle", "bandwidth",   "latent"});
    return i->second;
}

static void* Parent(void* c) { return At<void*>(c, off::StructSuper); }

static bool ChildOf(void* c, void* of) {
    for (; c; c = Parent(c))
        if (c == of) return true;
    return false;
}

static bool ChildOf(void* c, uint64_t name) {
    for (; c; c = Parent(c))
        if (NameOf(c) == name) return true;
    return false;
}

static bool IsA(void* o, const char* cls) { return o && ChildOf(At<void*>(o, off::ObjectClass), N(cls)); }

static bool IsClass(void* o) {
    static const uint64_t c = N("Class");
    return o && ChildOf(At<void*>(o, off::ObjectClass), c);
}

static bool Closed(void* cls) {
    for (; cls; cls = Parent(cls))
        if (ClosedClass(NameOf(cls))) return true;
    return false;
}

static std::string Path(void* o) {
    std::string r = Known(NameOf(o));
    std::vector<void*> up;
    for (void* p = At<void*>(o, off::ObjectOuter); p && up.size() < 20; p = At<void*>(p, off::ObjectOuter))
        up.push_back(p);
    for (size_t i = 0; i < up.size(); ++i)
        r = Known(NameOf(up[i])) + (i + 2 == up.size() && up.size() > 1 ? ":" : ".") + r;
    return r;
}

enum Kind {
    None,
    Bool,
    Int,
    UInt,
    Float,
    NameT,
    Str,
    TextT,
    EnumT,
    Struct,
    Object,
    Weak_,
    Soft,
    ClassT,
    Interface,
    List
};

static Kind KindOf(void* p) {
    static const std::unordered_map<std::string, Kind> kinds{
        {"BoolProperty", Bool},           {"IntProperty", Int},        {"Int8Property", Int},
        {"Int16Property", Int},           {"Int64Property", Int},      {"UInt16Property", UInt},
        {"UInt32Property", UInt},         {"UInt64Property", UInt},    {"ByteProperty", EnumT},
        {"EnumProperty", EnumT},          {"FloatProperty", Float},    {"DoubleProperty", Float},
        {"NameProperty", NameT},          {"StrProperty", Str},        {"TextProperty", TextT},
        {"StructProperty", Struct},       {"ObjectProperty", Object},  {"WeakObjectProperty", Weak_},
        {"SoftObjectProperty", Soft},     {"SoftClassProperty", Soft}, {"ClassProperty", ClassT},
        {"InterfaceProperty", Interface}, {"ArrayProperty", List}};
    static std::unordered_map<uint64_t, Kind> known;
    auto [i, fresh] = known.try_emplace(At<uint64_t>(At<void*>(p, 8), 0), None);
    if (fresh)
        if (const auto k = kinds.find(Known(i->first)); k != kinds.end()) i->second = k->second;
    return i->second;
}

static uint64_t Flags(void* p) { return At<uint64_t>(p, 0x38); }

static int Size(void* p) { return At<int>(p, 0x34); }

static int Count(void* p) { return At<int>(p, 0x30); }

static int Place(void* p) { return At<int>(p, off::PropertyOffset); }

static void* Next(void* p) { return At<void*>(p, off::PropertyNext); }

static uint64_t PropName(void* p) { return At<uint64_t>(p, off::PropertyName); }

static void* First(void* type) { return At<void*>(type, off::StructProperties); }

static void* Inner(void* p) { return At<void*>(p, 0x78); }

static void* Sub(void* p) { return At<void*>(p, 0x70); }

static void* Enum(void* p) {
    static const uint64_t e = N("EnumProperty");
    return At<void*>(p, At<uint64_t>(At<void*>(p, 8), 0) == e ? 0x78 : 0x70);
}

static void* Property(void* type, uint64_t name) {
    for (void* c = type; c; c = Parent(c))
        for (void* p = First(c); p; p = Next(p))
            if (PropName(p) == name) return p;
    return nullptr;
}

static const std::vector<std::pair<std::string, int64_t>>& Values(void* e) {
    static std::unordered_map<uint64_t, std::vector<std::pair<std::string, int64_t>>> known;
    auto [i, fresh] = known.try_emplace(NameOf(e));
    if (fresh) {
        struct Pair {
            uint64_t name;
            int64_t value;
        };

        const auto& l = At<Array<Pair>>(e, 0x40);
        for (int k = 0; k < l.num && k < 1000; ++k) {
            std::string s = Known(l.data[k].name);
            if (const size_t c = s.rfind(':'); c != s.npos) s.erase(0, c + 1);
            i->second.push_back({s, l.data[k].value});
        }
    }
    return i->second;
}

static std::string TypeText(void* p) {
    switch (KindOf(p)) {
        case Bool:
            return "bool";
        case Int:
        case UInt:
            return "int";
        case Float:
            return "float";
        case NameT:
        case Str:
        case TextT:
            return "text";
        case EnumT:
            return Enum(p) ? Known(NameOf(Enum(p))) : "int";
        case List:
            return "[" + TypeText(Inner(p)) + "]";
        case ClassT:
            return "class";
        case Struct: {
            const std::string n = Known(NameOf(Sub(p)));
            return n.starts_with("Vector_Net") ? "Vector" : n;
        }
        case Object:
        case Weak_:
        case Soft:
        case Interface:
            return Known(NameOf(Sub(p)));
        default:
            return "?";
    }
}

static std::vector<Keep> g_things;
static std::unordered_map<void*, int> g_numbers;

static void Forget() {
    g_things.clear();
    g_numbers.clear();
}

static Value Thing(void* o) {
    Value v;
    if (!o) return v;
    auto [i, fresh] = g_numbers.try_emplace(o, 0);
    if (fresh || g_things[size_t(i->second) - 1].get() != o) {
        Keep k(o);
        if (!k.get() || g_things.size() > 1000000) {
            g_numbers.erase(i);
            return v;
        }
        g_things.push_back(k);
        i->second = int(g_things.size());
    }
    v.kind = Value::Object;
    v.n = i->second;
    if (IsA(o, "Character")) v.who = Who(o);
    return v;
}

static Value Number(void* o) {
    Value v = Thing(o);
    if (v.kind == Value::Object) v.kind = Value::Int;
    return v;
}

static void* Real(double n) {
    const size_t i = size_t(n) - 1;
    return n >= 1 && i < g_things.size() ? g_things[i].get() : nullptr;
}

static bool Living(void* o) {
    static const uint64_t actor = N("Actor"), component = N("ActorComponent"), world = N("WorldSubsystem"),
                          widget = N("Widget");
    for (int i = 0; o && i < 20; ++i, o = At<void*>(o, off::ObjectOuter)) {
        void* c = At<void*>(o, off::ObjectClass);
        if (ChildOf(c, widget)) return false;
        if (ChildOf(c, actor) || ChildOf(c, component) || ChildOf(c, world)) return true;
    }
    return false;
}  // part of the running level

static void* ClassBy(const std::string& name) {
    if (name.starts_with("/")) {
        if (!name.starts_with("/Game/")) return nullptr;
        std::string p = name;
        const size_t s = p.rfind('/');
        if (p.find('.', s) == p.npos) p += "." + p.substr(s + 1);
        if (!p.ends_with("_C")) p += "_C";
        void* o = Asset(p);
        return IsClass(o) ? o : nullptr;
    }
    static std::unordered_map<std::string, Keep> known;
    static std::unordered_map<std::string, ULONGLONG> missing;
    Keep& k = known[name];
    if (void* o = k.get()) return o;
    if (const auto m = missing.find(name); m != missing.end() && GetTickCount64() - m->second < 3000) return nullptr;
    const uint64_t n = Name(name);
    if (!n) return nullptr;
    for (int i = 0, all = At<int>(Base(), off::ObjectCount); i < all; ++i) {
        char* item = Item(i);
        void* o = item ? At<void*>(item, 0) : nullptr;
        if (o && NameOf(o) == n && !(At<int>(item, 8) & off::ObjectDead) && At<void*>(o, off::ObjectClass) &&
            IsClass(o)) {
            k = Keep(o);
            missing.erase(name);
            return o;
        }
    }
    missing[name] = GetTickCount64();
    return nullptr;
}

struct Quat4 {
    double x, y, z, w;
};

static Quat4 ToQuat(const Vec3& a) {
    const double k = 3.14159265358979 / 360, p = std::remainder(a.x, 360) * k, y = std::remainder(a.y, 360) * k,
                 r = std::remainder(a.z, 360) * k, sp = sin(p), cp = cos(p), sy = sin(y), cy = cos(y), sr = sin(r),
                 cr = cos(r);
    return {cr * sp * sy - sr * cp * cy, -cr * sp * cy - sr * cp * sy, cr * cp * sy - sr * sp * cy,
            cr * cp * cy + sr * sp * sy};
}

static Vec3 ToAngles(const Quat4& q) {
    const double k = 180 / 3.14159265358979, t = q.z * q.x - q.w * q.y,
                 y = atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z)) * k;
    if (t < -0.4999995) return {-90, y, std::remainder(-y - 2 * atan2(q.x, q.w) * k, 360)};
    if (t > 0.4999995) return {90, y, std::remainder(y - 2 * atan2(q.x, q.w) * k, 360)};
    return {asin(2 * t) * k, y, atan2(-2 * (q.w * q.x + q.y * q.z), 1 - 2 * (q.x * q.x + q.y * q.y)) * k};
}

static Value Vec(const Vec3& a) {
    Value v;
    v.kind = Value::Vec;
    v.v[0] = a.x;
    v.v[1] = a.y;
    v.v[2] = a.z;
    return v;
}

static Value Num(double n) {
    Value v;
    v.kind = Value::Float;
    v.n = n;
    return v;
}

static Value Whole(double n) {
    Value v;
    v.kind = Value::Int;
    v.n = n;
    return v;
}

static Value Yes(bool b) {
    Value v;
    v.kind = Value::Bool;
    v.n = b;
    return v;
}

static Value Text(const std::string& s) {
    Value v;
    v.kind = Value::Text;
    v.s = s;
    return v;
}

static std::string FromText(const void* text) {
    void* lib = Library(L"/Script/Engine.Default__KismetTextLibrary");
    Block k;
    memcpy(k.b, text, 16);
    if (!lib || !At<void*>(k.b, 0) || !Do(lib, "Conv_TextToString", k)) return {};
    const FString s = k.get<FString>(0x10);
    if (!s.data) return {};
    const std::string r = U(s.data);
    Fn<void (*)(void*)>(off::Free)(s.data);
    return r;
}

static void DropText(void* text) {
    if (void* data = std::exchange(At<void*>(text, 0), nullptr)) Virt<uint32_t (*)(void*)>(data, 0x10)(data);
}

static bool ToText(const std::string& s, void* text) {
    void* lib = Library(L"/Script/Engine.Default__KismetTextLibrary");
    std::wstring w = W(s);
    Block k;
    k.put(0, FString{w.data(), int(w.size()) + 1, int(w.size()) + 1});
    if (!lib || !Do(lib, "Conv_StringToText", k)) return false;
    DropText(text);
    memcpy(text, k.b + 0x10, 16);
    return true;
}

static void* Room(size_t bytes) {
    void* p = Fn<void* (*)(size_t, uint32_t)>(off::Malloc)(bytes, 0);
    if (p) memset(p, 0, bytes);
    return p;
}

static void Drop(void* p) {
    if (p) Fn<void (*)(void*)>(off::Free)(p);
}

static void PutStr(char* at, const std::string& s) {
    auto& f = *reinterpret_cast<FString*>(at);
    Drop(f.data);
    const std::wstring w = W(s.substr(0, 4000));
    f = {};
    if (w.empty()) return;
    f.data = static_cast<wchar_t*>(Room((w.size() + 1) * 2));
    if (!f.data) return;
    memcpy(f.data, w.c_str(), w.size() * 2);
    f.num = f.max = int(w.size()) + 1;
}

static bool IsVector(void* s) {
    static const uint64_t names[] = {N("Vector"),
                                     N("Rotator"),
                                     N("Vector_NetQuantize"),
                                     N("Vector_NetQuantize10"),
                                     N("Vector_NetQuantize100"),
                                     N("Vector_NetQuantizeNormal")};
    return std::find(std::begin(names), std::end(names), NameOf(s)) != std::end(names);
}

static bool IsStruct(void* s, const char* n) { return NameOf(s) == N(n); }

static Value ReadAt(void* p, char* at, int deep);

static Value ReadStruct(void* s, char* at, int deep) {
    if (IsVector(s)) return Vec(*reinterpret_cast<Vec3*>(at));
    if (IsStruct(s, "Vector2D")) {
        const double* d = reinterpret_cast<double*>(at);
        return Vec({d[0], d[1], 0});
    }
    if (IsStruct(s, "GameplayTag")) {
        const uint64_t n = *reinterpret_cast<uint64_t*>(at);
        return Text(n ? Known(n) : "");
    }
    Value v;
    if (IsStruct(s, "GameplayTagContainer")) {
        v.kind = Value::List;
        const auto& l = *reinterpret_cast<Array<uint64_t>*>(at);
        for (int i = 0; i < l.num && i < 200; ++i) v.list.push_back(Text(Known(l.data[i])));
        return v;
    }
    if (IsStruct(s, "GameplayAttributeData")) return Num(*reinterpret_cast<float*>(at + 0xc));
    v.kind = Value::Table;
    auto put = [&](const char* k, Value x) {
        v.keys.push_back(k);
        v.list.push_back(std::move(x));
    };
    if (IsStruct(s, "Transform")) {
        const double* d = reinterpret_cast<double*>(at);
        put("origin", Vec({d[4], d[5], d[6]}));
        put("angles", Vec(ToAngles({d[0], d[1], d[2], d[3]})));
        put("scale", Vec({d[8], d[9], d[10]}));
        return v;
    }
    if (IsStruct(s, "Color")) {
        const auto* c = reinterpret_cast<uint8_t*>(at);
        put("r", Num(c[2] / 255.));
        put("g", Num(c[1] / 255.));
        put("b", Num(c[0] / 255.));
        put("a", Num(c[3] / 255.));
        return v;
    }
    if (IsStruct(s, "LinearColor")) {
        const auto* c = reinterpret_cast<float*>(at);
        put("r", Num(c[0]));
        put("g", Num(c[1]));
        put("b", Num(c[2]));
        put("a", Num(c[3]));
        return v;
    }
    if (deep > 3) return {};
    for (void* c = s; c; c = Parent(c))
        for (void* p = First(c); p; p = Next(p))
            if (KindOf(p) && !ClosedMember(PropName(p)) && v.keys.size() < 200) {
                v.keys.push_back(Known(PropName(p)));
                v.list.push_back(ReadAt(p, at + Place(p), deep + 1));
            }
    return v;
}

static Value ReadAt(void* p, char* at, int deep = 0) {
    switch (KindOf(p)) {
        case Bool:
            return Yes((at[At<uint8_t>(p, 0x71)] & At<uint8_t>(p, 0x73)) != 0);
        case Int:
            switch (Size(p)) {
                case 1:
                    return Whole(*reinterpret_cast<int8_t*>(at));
                case 2:
                    return Whole(*reinterpret_cast<int16_t*>(at));
                case 4:
                    return Whole(*reinterpret_cast<int*>(at));
                default:
                    return Whole(double(*reinterpret_cast<int64_t*>(at)));
            }
        case UInt:
            switch (Size(p)) {
                case 2:
                    return Whole(*reinterpret_cast<uint16_t*>(at));
                case 4:
                    return Whole(*reinterpret_cast<uint32_t*>(at));
                default:
                    return Whole(double(*reinterpret_cast<uint64_t*>(at)));
            }
        case Float:
            return Num(Size(p) == 8 ? *reinterpret_cast<double*>(at) : *reinterpret_cast<float*>(at));
        case NameT: {
            const uint64_t n = *reinterpret_cast<uint64_t*>(at);
            return Text(n ? Known(n) : "");
        }
        case Str: {
            const auto& s = *reinterpret_cast<FString*>(at);
            return Text(s.data && s.num > 1 ? U(s.data) : "");
        }
        case TextT:
            return Text(FromText(at));
        case EnumT: {
            const int size = Size(p);
            const int64_t n = size == 1   ? *reinterpret_cast<uint8_t*>(at)
                              : size == 2 ? *reinterpret_cast<uint16_t*>(at)
                                          : *reinterpret_cast<int*>(at);
            if (void* e = Enum(p))
                for (auto& [name, v] : Values(e))
                    if (v == n) return Text(name);
            return Whole(double(n));
        }
        case Struct:
            return ReadStruct(Sub(p), at, deep);
        case Object:
        case Interface:
        case ClassT: {
            void* o = *reinterpret_cast<void**>(at);
            return o && IsClass(o) ? Text(Known(NameOf(o))) : Thing(o);
        }
        case Weak_:
            return Thing(Held(*reinterpret_cast<Weak*>(at)));
        case Soft: {
            const uint64_t package = *reinterpret_cast<uint64_t*>(at + 8),
                           asset = *reinterpret_cast<uint64_t*>(at + 16);
            return Text(package ? Known(package) + "." + Known(asset) : "");
        }
        case List: {
            Value v;
            v.kind = Value::List;
            const auto& l = *reinterpret_cast<Array<char>*>(at);
            void* in = Inner(p);
            if (KindOf(in) && l.data && deep < 4)
                for (int i = 0; i < l.num && i < 2000; ++i)
                    v.list.push_back(ReadAt(in, l.data + size_t(i) * Size(in), deep + 1));
            return v;
        }
        default:
            return {};
    }
}

// only for memory that we filled here or got from a call we made
static void Free(void* p, char* at, int deep = 0) {
    if (deep > 4) return;
    switch (KindOf(p)) {
        case Str:
            Drop(reinterpret_cast<FString*>(at)->data);
            *reinterpret_cast<FString*>(at) = {};
            break;
        case TextT:
            DropText(at);
            break;
        case List: {
            auto& l = *reinterpret_cast<Array<char>*>(at);
            void* in = Inner(p);
            if (l.data)
                for (int i = 0; i < l.num; ++i) Free(in, l.data + size_t(i) * Size(in), deep + 1);
            Drop(l.data);
            l = {};
            break;
        }
        case Struct:
            if (void* s = Sub(p); !IsVector(s)) {
                if (IsStruct(s, "GameplayTagContainer")) {
                    for (int i : {0, 16}) {
                        auto& l = *reinterpret_cast<Array<char>*>(at + i);
                        Drop(l.data);
                        l = {};
                    }
                } else
                    for (void* c = s; c; c = Parent(c))
                        for (void* q = First(c); q; q = Next(q)) Free(q, at + Place(q), deep + 1);
            }
            break;
        default:
            break;
    }
}

static bool Color(const Value& v, float* c) {  // "ff8800", "ff8800cc" or { r, g, b, a }, 0 to 1
    if (v.kind == Value::Text) {
        char* end;
        const unsigned long n = strtoul(v.s.c_str(), &end, 16);
        if (*end || (v.s.size() != 6 && v.s.size() != 8)) return false;
        const bool a = v.s.size() == 8;
        const int s = a ? 8 : 0;
        c[0] = ((n >> (16 + s)) & 255) / 255.f;
        c[1] = ((n >> (8 + s)) & 255) / 255.f;
        c[2] = ((n >> s) & 255) / 255.f;
        c[3] = a ? (n & 255) / 255.f : 1.f;
        return true;
    }
    if (v.kind == Value::Vec) {
        for (int i = 0; i < 3; ++i) c[i] = float(v.v[i]);
        c[3] = 1;
        return true;
    }
    if (v.kind != Value::Table) return false;
    c[0] = c[1] = c[2] = 0;
    c[3] = 1;
    for (size_t i = 0; i < v.keys.size(); ++i)
        for (int k = 0; k < 4; ++k)
            if (v.keys[i].size() == 1 && v.keys[i][0] == "rgba"[k] && v.list[i].Number()) c[k] = float(v.list[i].n);
    return true;
}

static std::string WriteAt(void* p, char* at, const Value& v, int deep = 0);

static std::string WriteStruct(void* s, char* at, const Value& v, int deep) {
    const std::string n = Known(NameOf(s)), no = "expected " + (n.starts_with("Vector_Net") ? "Vector" : n);
    if (IsVector(s)) {
        if (v.kind != Value::Vec) return n == "Rotator" ? "expected Vector(pitch, yaw, roll)" : "expected Vector";
        *reinterpret_cast<Vec3*>(at) = {v.v[0], v.v[1], v.v[2]};
        return {};
    }
    if (n == "Vector2D") {
        if (v.kind != Value::Vec) return "expected Vector";
        memcpy(at, v.v, 16);
        return {};
    }
    if (n == "Color" || n == "LinearColor") {
        float c[4];
        if (!Color(v, c)) return "expected a colour, \"rrggbb\" or { r, g, b, a }";
        if (n == "LinearColor") {
            if (v.kind == Value::Text)
                for (int i = 0; i < 3; ++i) c[i] = std::pow(c[i], 2.2f);
            memcpy(at, c, 16);
        } else
            for (int i = 0; i < 4; ++i) at[i == 3 ? 3 : 2 - i] = char(uint8_t(std::clamp(c[i], 0.f, 1.f) * 255 + 0.5f));
        return {};
    }
    if (n == "GameplayTag") {
        if (v.kind != Value::Text) return no + ", as text";
        *reinterpret_cast<uint64_t*>(at) = Name(v.s);
        return {};
    }
    if (n == "GameplayTagContainer") {
        if (v.kind != Value::List) return "expected a list of tags";
        for (int i : {0, 16}) {
            auto& l = *reinterpret_cast<Array<uint64_t>*>(at + i);
            Drop(l.data);
            l = {};
        }
        auto& l = *reinterpret_cast<Array<uint64_t>*>(at);
        if (v.list.empty()) return {};
        l.data = static_cast<uint64_t*>(Room(v.list.size() * 8));
        if (!l.data) return "out of memory";
        l.max = int(v.list.size());
        for (auto& x : v.list)
            if (x.kind == Value::Text) l.data[l.num++] = Name(x.s);
        return {};
    }
    if (n == "GameplayAttributeData") {
        if (!v.Number()) return "expected a number";
        for (int i : {8, 0xc}) *reinterpret_cast<float*>(at + i) = float(v.n);
        return {};
    }
    if (n == "Transform") {
        Vec3 pos{}, turn{}, scale{1, 1, 1};
        if (v.kind == Value::Vec)
            pos = {v.v[0], v.v[1], v.v[2]};
        else if (v.kind == Value::Table) {
            for (size_t i = 0; i < v.keys.size(); ++i) {
                const Value& x = v.list[i];
                if (x.kind != Value::Vec) continue;
                (v.keys[i] == "origin" ? pos : v.keys[i] == "angles" ? turn : scale) = {x.v[0], x.v[1], x.v[2]};
            }
        } else
            return "expected { origin, angles, scale }";
        const Quat4 q = ToQuat(turn);
        const double d[12]{q.x, q.y, q.z, q.w, pos.x, pos.y, pos.z, 0, scale.x, scale.y, scale.z, 0};
        memcpy(at, d, sizeof d);
        return {};
    }
    if (v.kind != Value::Table) return no + ", as a table";
    for (size_t i = 0; i < v.keys.size(); ++i) {
        void* p = Property(s, Name(v.keys[i]));
        if (!p || ClosedMember(PropName(p))) return n + " has no " + v.keys[i];
        if (const std::string e = WriteAt(p, at + Place(p), v.list[i], deep + 1); !e.empty())
            return v.keys[i] + ": " + e;
    }
    return {};
}

static std::string WriteAt(void* p, char* at, const Value& v, int deep) {
    if (deep > 5) return "too deep";
    const Kind k = KindOf(p);
    switch (k) {
        case Bool: {
            if (v.kind != Value::Bool && !v.Number()) return "expected true or false";
            auto& b = reinterpret_cast<uint8_t*>(at)[At<uint8_t>(p, 0x71)];
            const uint8_t mask = At<uint8_t>(p, 0x73), bit = At<uint8_t>(p, 0x72);
            b = uint8_t(v.n != 0 ? (b & ~mask) | bit : b & ~mask);
            return {};
        }
        case Int:
        case UInt: {
            if (!v.Number()) return "expected a number";
            const int bits = Size(p) * 8;
            const double top = std::ldexp(1., k == Int ? bits - 1 : bits), n = std::trunc(v.n);
            if (!(n < top && n >= (k == Int ? -top : 0))) return "number is out of range";
            if (k == Int) {
                const int64_t i = int64_t(n);
                memcpy(at, &i, size_t(Size(p)));
            } else {
                const uint64_t i = uint64_t(n);
                memcpy(at, &i, size_t(Size(p)));
            }
            return {};
        }
        case Float:
            if (!v.Number()) return "expected a number";
            if (!(std::abs(v.n) < 1e30)) return "number is out of range";
            if (Size(p) == 8)
                *reinterpret_cast<double*>(at) = v.n;
            else
                *reinterpret_cast<float*>(at) = float(v.n);
            return {};
        case NameT:
            if (v.kind != Value::Text) return "expected text";
            *reinterpret_cast<uint64_t*>(at) = Name(v.s);
            return {};
        case Str:
            if (v.kind != Value::Text) return "expected text";
            PutStr(at, v.s);
            return {};
        case TextT:
            if (v.kind != Value::Text) return "expected text";
            return ToText(v.s.substr(0, 2000), at) ? "" : "no text";
        case EnumT: {
            double n = v.n;
            if (v.kind == Value::Text) {
                void* e = Enum(p);
                if (!e) return "expected a number";
                const auto& all = Values(e);
                const auto i = std::find_if(all.begin(), all.end(),
                                            [&](auto& x) { return !_stricmp(x.first.c_str(), v.s.c_str()); });
                if (i == all.end()) {
                    std::string l = "expected one of";
                    for (auto& x : all)
                        if (!x.first.ends_with("_MAX") && l.size() < 400) l += " " + x.first;
                    return l;
                }
                n = double(i->second);
            } else if (!v.Number())
                return "expected a name or number";
            if (!(n >= 0 && n < (Size(p) == 1 ? 256 : 65536))) return "number is out of range";
            const int i = int(n);
            memcpy(at, &i, size_t(std::min(Size(p), 4)));
            return {};
        }
        case Struct:
            return WriteStruct(Sub(p), at, v, deep);
        case Object:
        case Weak_:
        case Interface:
        case ClassT: {
            void* o = nullptr;
            if (v.kind == Value::Object) {
                o = Real(v.n);
                if (!o) return "it is gone";
            } else if (v.kind == Value::Text) {
                o = k == ClassT ? ClassBy(v.s) : Asset(v.s);
                if (!o) return "nothing called " + v.s;
            } else if (v.kind != Value::Null)
                return "expected " + TypeText(p);
            if (o && k == ClassT) {
                if (!IsClass(o) || Closed(o) || (At<void*>(p, 0x78) && !ChildOf(o, At<void*>(p, 0x78))))
                    return v.s + " is not such a class";
            } else if (o && k != Interface && !ChildOf(At<void*>(o, off::ObjectClass), Sub(p)))
                return "expected " + TypeText(p) + ", not " + Known(ClassName(o));
            if (o && k == Interface) return "cannot be set";
            if (k == Weak_) {
                const Weak w = Hold(o);
                if (o && !w.serial) return "cannot be set";
                memcpy(at, &w, 8);
            } else
                *reinterpret_cast<void**>(at) = o;
            return {};
        }
        case Soft: {
            std::string s = v.s;
            if (v.kind == Value::Object) {
                void* o = Real(v.n);
                if (!o) return "it is gone";
                s = Path(o);
            } else if (v.kind != Value::Text)
                return "expected the path of an asset";
            const size_t slash = s.rfind('/');
            if (!s.starts_with("/Game/")) return "expected a path that begins with /Game/";
            size_t dot = s.find('.', slash);
            if (dot == s.npos) {
                dot = s.size();
                s += "." + s.substr(slash + 1);
            }
            memset(at, 0, 8);
            *reinterpret_cast<uint64_t*>(at + 8) = Name(s.substr(0, dot));
            *reinterpret_cast<uint64_t*>(at + 16) = Name(s.substr(dot + 1));
            return {};
        }
        case List: {
            if (v.kind != Value::List) return "expected a list";
            if (v.list.size() > 5000) return "too long";
            void* in = Inner(p);
            const Kind ik = KindOf(in);
            if (!ik) return "cannot be set";
            const size_t size = size_t(Size(in));
            Array<char> made{};
            if (!v.list.empty()) {
                made.data = static_cast<char*>(Room(size * v.list.size()));
                if (!made.data) return "out of memory";
                made.num = made.max = int(v.list.size());
            }
            for (size_t i = 0; i < v.list.size(); ++i)
                if (const std::string e = WriteAt(in, made.data + i * size, v.list[i], deep + 1); !e.empty()) {
                    Free(p, reinterpret_cast<char*>(&made));
                    return e;
                }
            Free(p, at, deep);
            memcpy(at, &made, sizeof made);
            return {};
        }
        default:
            return "cannot be set";
    }
}

// "Health", "Supplies.NormalSupplies", "Slots[2]"
struct Spot {
    void* prop = nullptr;
    char* at = nullptr;
    std::string wrong;
};

static Spot Walk(void* o, const std::string& path) {
    Spot r;
    void* type = At<void*>(o, off::ObjectClass);
    char* base = static_cast<char*>(o);
    size_t from = 0;
    for (int deep = 0; deep < 6; ++deep) {
        const size_t dot = path.find('.', from);
        std::string part = path.substr(from, dot == path.npos ? dot : dot - from);
        int index = 0;
        bool indexed = false;
        if (const size_t b = part.find('['); b != part.npos) {
            index = atoi(part.c_str() + b + 1);
            part.resize(b);
            indexed = true;
        }
        void* p = part.empty() ? nullptr : Property(type, Name(part));
        if (!p || ClosedMember(PropName(p))) {
            r.wrong = Known(NameOf(type)) + " has no " + part;
            return r;
        }
        char* at = base + Place(p);
        if (indexed && Count(p) > 1) {
            if (index < 0 || index >= Count(p)) {
                r.wrong = part + " has " + std::to_string(Count(p));
                return r;
            }
            at += index * Size(p);
        } else if (indexed) {
            if (KindOf(p) != List) {
                r.wrong = part + " is not a list";
                return r;
            }
            auto& l = *reinterpret_cast<Array<char>*>(at);
            if (index < 0 || index >= l.num) {
                r.wrong = part + " has " + std::to_string(l.num);
                return r;
            }
            p = Inner(p);
            at = l.data + size_t(index) * Size(p);
        }
        if (dot == path.npos) {
            r.prop = p;
            r.at = at;
            return r;
        }
        if (KindOf(p) != Struct) {
            r.wrong = part + " has nothing inside";
            return r;
        }
        type = Sub(p);
        base = at;
        from = dot + 1;
    }
    r.wrong = "too deep";
    return r;
}

static bool Input(void* p) {
    const uint64_t f = Flags(p);
    return f & kParm && !(f & kReturn) && (!(f & kOut) || f & (kConst | kRef));
}

static bool Result(void* p) {
    const uint64_t f = Flags(p);
    return f & kParm && (f & kReturn || (f & kOut && !(f & kConst)));
}

static Value Invoke(void* o, void* f, const std::vector<Value>& args,
                    bool named) {  // by position, or one table with names
    const int size = At<int>(f, off::StructSize);
    if (size < 0 || size > 0x4000) return Bad("cannot be called");
    const std::string fn = Known(NameOf(f));
    std::vector<uint8_t> room(size_t(size) + 64);
    char* b = reinterpret_cast<char*>((reinterpret_cast<uintptr_t>(room.data()) + 15) & ~uintptr_t(15));
    size_t next = 0, used = 0;
    std::string wrong;
    static const Value none;
    static const uint64_t world = N("WorldContextObject"), world2 = N("WorldContext");
    for (void* p = First(f); p && wrong.empty(); p = Next(p)) {
        if (!(Flags(p) & kParm)) continue;
        const std::string& n = Known(PropName(p));
        char* at = b + Place(p);
        if (KindOf(p) == TextT) ToText("", at);
        if (KindOf(p) == Struct && IsStruct(Sub(p), "Transform")) WriteStruct(Sub(p), at, Vec({}), 0);
        if (KindOf(p) == Struct && IsStruct(Sub(p), "LatentActionInfo")) {
            wrong = "cannot be called";
            break;
        }
        if (!Input(p)) continue;
        if (PropName(p) == world || PropName(p) == world2) {
            *reinterpret_cast<void**>(at) = g_api->world();
            continue;
        }
        const Value* v = &none;
        if (named) {
            if (!args.empty() && args[0].kind == Value::Table)
                for (size_t i = 0; i < args[0].keys.size(); ++i)
                    if (!_stricmp(args[0].keys[i].c_str(), n.c_str())) {
                        v = &args[0].list[i];
                        ++used;
                    }
        } else if (next < args.size())
            v = &args[next++];
        if (v->kind == Value::Null) continue;
        if (const std::string e = WriteAt(p, at, *v); !e.empty()) wrong = n + ": " + e;
    }
    if (wrong.empty() &&
        (named ? !args.empty() && args[0].kind == Value::Table && used < args[0].keys.size() : next < args.size())) {
        wrong = "takes (";
        bool first = true;
        for (void* p = First(f); p; p = Next(p))
            if (Input(p)) {
                wrong += (first ? "" : ", ") + Known(PropName(p)) + " " + TypeText(p);
                first = false;
            }
        wrong += ")";
    }
    Value out;
    if (wrong.empty()) {
        Virt<void (*)(void*, void*, void*)>(o, off::VtProcessEvent)(o, f, b);
        for (void* p = First(f); p; p = Next(p))
            if (Result(p) && KindOf(p)) {
                out.keys.push_back(Flags(p) & kReturn ? "result" : Known(PropName(p)));
                out.list.push_back(ReadAt(p, b + Place(p)));
            }
    }
    for (void* p = First(f); p; p = Next(p))
        if (Flags(p) & kParm) Free(p, b + Place(p));
    if (!wrong.empty()) return Bad(fn + ": " + wrong);
    if (out.list.empty()) return {};
    if (out.list.size() == 1) {
        Value one = std::move(out.list[0]);
        return one;
    }
    out.kind = Value::Table;
    return out;
}

// on somebody else's server, only how things look and sound for the player here
static bool Cosmetic(void* o, const std::string& fn) {
    void* c = At<void*>(o, off::ObjectClass);
    for (auto* n :
         {"LightComponent", "SkyLightComponent", "ExponentialHeightFogComponent", "PostProcessComponent",
          "FXSystemComponent", "AkComponent", "DecalComponent", "TextRenderComponent", "MaterialInstanceDynamic",
          "PlayerCameraManager", "Light", "DecalActor", "TextRenderActor", "CameraActor"})
        if (ChildOf(c, N(n))) return true;
    static const std::set<std::string> looks{"SetMaterial",
                                             "SetMaterialByName",
                                             "CreateDynamicMaterialInstance",
                                             "SetRenderCustomDepth",
                                             "SetCustomDepthStencilValue",
                                             "SetScalarParameterValueOnMaterials",
                                             "SetVectorParameterValueOnMaterials",
                                             "SetCastShadow",
                                             "SetGlowState",
                                             "SetGlowColor"};
    return looks.count(fn) != 0;
}

static bool ToOwner(void* cls, uint32_t flags) {  // the server telling the owner's game about one of their parts
    return Hosting() && (flags & kToClient) == kToClient &&
           (ChildOf(cls, N("ActorComponent")) || ChildOf(cls, N("KNetworkedObject")));
}

static bool Pure(void* f) {
    const uint32_t flags = At<uint32_t>(f, 0xb0);
    const std::string& n = Known(NameOf(f));
    return flags & kPure || n.starts_with("Get") || n.starts_with("K2_Get") || n.starts_with("Is") ||
           n.starts_with("Has");
}

// take a world in place of a thing. these and no others
static void* Helper(const std::string& name, void** f) {
    static const std::map<std::string, std::pair<const wchar_t*, std::set<std::string>>> all{
        {"GameplayStatics",
         {L"/Script/Engine.Default__GameplayStatics",
          {"SpawnDecalAtLocation", "SpawnDecalAttached", "PlayWorldCameraShake", "GetGameMode", "GetGameState",
           "GetPlayerCameraManager", "GetGlobalTimeDilation", "ProjectWorldToScreen", "DeprojectScreenToWorld",
           "BreakHitResult", "GetTimeSeconds"}}},
        {"KItemDescriptorStatics",
         {L"/Script/Kosovo.Default__KItemDescriptorStatics", {"GetDescriptorFragment_AmmoBox"}}},
        {"KismetSystemLibrary",
         {L"/Script/Engine.Default__KismetSystemLibrary",
          {"LineTraceSingle", "SphereTraceSingle", "SphereOverlapActors", "BoxOverlapActors", "GetActorBounds"}}},
        {"NavigationSystemV1",
         {L"/Script/NavigationSystem.Default__NavigationSystemV1",
          {"K2_ProjectPointToNavigation", "K2_GetRandomReachablePointInRadius", "K2_GetRandomLocationInNavigableRadius",
           "FindPathToLocationSynchronously"}}},
        {"NiagaraFunctionLibrary",
         {L"/Script/Niagara.Default__NiagaraFunctionLibrary", {"SpawnSystemAtLocation", "SpawnSystemAttached"}}},
        {"AkGameplayStatics",
         {L"/Script/AkAudio.Default__AkGameplayStatics",
          {"PostEventAttached", "PostEvent", "PostEventAtLocation", "StopActor", "SetRTPCValue"}}},
        {"AIBlueprintHelperLibrary",
         {L"/Script/AIModule.Default__AIBlueprintHelperLibrary", {"SimpleMoveToLocation", "SimpleMoveToActor"}}},
        {"AbilitySystemBlueprintLibrary",
         {L"/Script/GameplayAbilities.Default__AbilitySystemBlueprintLibrary",
          {"AddLooseGameplayTags", "RemoveLooseGameplayTags"}}},
        {"KGameplayStatics",
         {L"/Script/Kosovo.Default__KGameplayStatics",
          {"ExtractPlayer", "IsPlayerExtracted", "GetNumConnectedPlayers"}}}};
    const size_t dot = name.find('.');
    const auto i = all.find(name.substr(0, dot));
    if (dot == name.npos || i == all.end() || !i->second.second.count(name.substr(dot + 1))) return nullptr;
    void* lib = Library(i->second.first);
    *f = Function(lib, name.c_str() + dot + 1);
    return *f ? lib : nullptr;
}

static const std::set<std::string>& Powers() {  // only those that concern the match
    static const std::set<std::string> all{"Cheat_GiveAmmo",
                                           "Cheat_InfiniteAmmo",
                                           "Cheat_InfiniteStamina",
                                           "Cheat_BottomlessAmmo",
                                           "SetGodMode",
                                           "Cheat_IgnorePlayer",
                                           "Cheat_UnIgnorePlayer",
                                           "Cheat_SetStamina",
                                           "Cheat_SetStability",
                                           "Cheat_FinishCurrentQuest",
                                           "CheatSpawnAirDrop",
                                           "ActivateExtractionVehicle",
                                           "ToggleDay",
                                           "SpawnAI",
                                           "SpawnAIWithOutfit",
                                           "DestroyAllAI",
                                           "DebugAddAttachment",
                                           "DebugRemoveAttachment",
                                           "DebugToggleFly",
                                           "DebugToggleGhost",
                                           "PostAudioEvent",
                                           "StopAudioEvent",
                                           "Subtitle_TriggerForName",
                                           "Subtitle_StopAll",
                                           "ApplyGameplayTag",
                                           "RemoveGameplayTag",
                                           "ResizeBackpack",
                                           "ResizeQuickSlots",
                                           "GivePlayerSkill",
                                           "GiveDifficultyModifier",
                                           "RegisterGlobalMemory",
                                           "ForgetGlobalMemory",
                                           "ForceHitReaction",
                                           "DisableVisualStim",
                                           "Cheat_CraftItem",
                                           "Cheat_RechargeEquippedFlashlight",
                                           "Cheat_ApplyBloodBuildup"};
    return all;
}

struct Tap {
    int id, side;
    uint64_t fn, cls;
};

static std::vector<Tap> g_taps;

// a call the game made that some script wants to wait. goes through once everybody let go of it
struct Held {
    int id;
    Keep on;
    void* fn;
    Value args;
    std::vector<int> taps;
};

static std::vector<Held> g_held;
static std::vector<std::pair<int, Keep>> g_quests;  // what scripts added, by tap
static int g_nextHeld = 1;
static bool g_through = false;

static struct {
    void *on, *fn;
    const Value* args;
} g_now;

static void LetGo(int tap, int id) {  // no id: all of them
    std::vector<Held> go;
    for (size_t i = 0; i < g_held.size();) {
        auto& h = g_held[i];
        const bool had = (!id || h.id == id) && std::erase(h.taps, tap);
        if (had && h.taps.empty()) {
            go.push_back(std::move(h));
            g_held.erase(g_held.begin() + ptrdiff_t(i));
        } else
            ++i;
    }
    for (auto& h : go)
        if (void* o = h.on.get()) {
            g_through = true;
            Invoke(o, h.fn, {h.args}, true);
            g_through = false;
        }
}

static void Leave(int tap) {  // its script is gone, don't let the match hang on it
    std::vector<Keep> left;
    std::erase_if(g_quests, [&](auto& q) {
        if (q.first == tap) left.push_back(q.second);
        return q.first == tap;
    });
    for (auto& q : left)
        if (void* o = q.get())
            if (void* f = Function(o, "FinishQuest")) Invoke(o, f, {Text("Failed")}, false);
    LetGo(tap, 0);
}

static void DropHeld() {
    g_held.clear();
    g_quests.clear();
}
static int g_nextTap = 1;
static std::unordered_map<void*, void*> g_before;
static DWORD g_thread;

static bool Tell(void* o, void* f, void* params) {
    const uint64_t n = NameOf(f);
    bool stop = false;
    std::vector<Tap> hit;
    for (auto& t : g_taps)
        if (t.fn == n && ChildOf(At<void*>(o, off::ObjectClass), t.cls)) hit.push_back(t);
    if (hit.empty()) return false;
    Value args;
    args.kind = Value::Table;
    if (params)
        for (void* p = First(f); p; p = Next(p))
            if (Input(p) && KindOf(p) && !ClosedMember(PropName(p))) {
                args.keys.push_back(Known(PropName(p)));
                args.list.push_back(ReadAt(p, static_cast<char*>(params) + Place(p)));
            }
    const Value who = Thing(o);
    const auto was = g_now;
    g_now = {o, f, &args};
    ++g_busy;
    for (auto& t : hit) stop |= (t.side ? g_client : g_engine).Called(t.id, who, args);
    --g_busy;
    g_now = was;
    return stop && Hosting();
}

static bool Tapped(void* o, void* f, void* params) {
    if (g_taps.empty() || !f || !o || GetCurrentThreadId() != g_thread) return false;
    if (std::exchange(g_through, false)) return false;
    const uint64_t n = NameOf(f);
    for (auto& t : g_taps)
        if (t.fn == n) return Tell(o, f, params);
    return false;
}

static void hkAny(void* o, void* f, void* params) {
    const auto i = g_before.find(*static_cast<void**>(o));
    void* const before = i == g_before.end() ? nullptr : i->second;  // a script can add hooks meanwhile
    if (!Tapped(o, f, params) && before) reinterpret_cast<void (*)(void*, void*, void*)>(before)(o, f, params);
}

static void Nothing(void*, void*, void*) {}

static void Refuse() {  // dev leftovers a server could poke on your pc. one opens files
    static const std::pair<const char*, const char*> all[]{{"KMovementDebugger", "ClientLoadFromFile"},
                                                           {"KMovementDebugger", "ClientSendFrame"},
                                                           {"KPropertyDebugger", "ClientReturnSelectedClass"}};
    for (auto& [cls, fn] : all) {
        const uint64_t n = Name(fn);
        void* c = ClassBy(cls);
        for (void* x = c ? At<void*>(c, off::StructChildren) : nullptr; x; x = At<void*>(x, 0x28))
            if (NameOf(x) == n) At<void*>(x, off::FunctionCode) = reinterpret_cast<void*>(&Nothing);
    }
}

static Value Listen(int side, const std::string& cls, const std::string& fn) {
    void* c = ClassBy(cls);
    if (!c) return {};
    const uint64_t n = Name(fn);
    if (Closed(c) || ClosedMember(n)) return Bad(cls + "." + fn + " is off limits");
    void* f = nullptr;
    for (void* s = c; s && !f; s = Parent(s))
        for (void* x = At<void*>(s, off::StructChildren); x && !f; x = At<void*>(x, 0x28))
            if (NameOf(x) == n) f = x;
    if (!f) return Bad(cls + " has no function " + fn);
    if (g_taps.size() >= 500) return Bad("too many hooks");
    g_thread = GetCurrentThreadId();
    for (int i = 0, all = At<int>(Base(), off::ObjectCount); i < all;
         ++i) {  // every kind of object of that class, by its table of functions
        char* item = Item(i);
        void* o = item ? At<void*>(item, 0) : nullptr;
        if (!o || At<int>(item, 8) & off::ObjectDead || !At<void*>(o, off::ObjectClass) ||
            !ChildOf(At<void*>(o, off::ObjectClass), c))
            continue;
        void* table = *static_cast<void**>(o);
        if (g_before.count(table)) continue;
        const char* slot = static_cast<char**>(table)[off::VtProcessEvent / 8];
        void* before = nullptr;
        g_before[table] = nullptr;
        const ptrdiff_t at = static_cast<char*>(table) - Base();
        if (at > 0 && at < 0x7fffffff &&
            g_api->hook(g_self, uint32_t(at), off::VtProcessEvent, uint32_t(slot - Base()), (void*)hkAny, &before) &&
            before)
            g_before[table] = before;
        else
            g_before.erase(table);
    }
    g_taps.push_back({g_nextTap++, side, n, NameOf(c)});
    return Whole(g_taps.back().id);
}

static Value Actors(void* cls, const Vec3* near_, double radius) {
    Value v;
    v.kind = Value::List;
    void* lib = Library(L"/Script/Engine.Default__GameplayStatics");
    void* me = g_api->world();
    if (!lib || !me) return v;
    Named k(lib, "GetAllActorsOfClass");
    k.set("WorldContextObject", me).set("ActorClass", cls);
    if (!k.run()) return v;
    const auto l = k.get<Array<void*>>("OutActors");
    std::vector<std::pair<double, void*>> found;
    for (int i = 0; i < l.num; ++i) {
        void* o = l.data[i];
        if (!o || Closed(At<void*>(o, off::ObjectClass))) continue;
        double d = 0;
        if (near_) {
            void* root = At<void*>(o, off::RootComponent);
            if (!root) continue;
            const Vec3 p = At<Vec3>(root, off::ComponentLocation);
            d = std::sqrt((p.x - near_->x) * (p.x - near_->x) + (p.y - near_->y) * (p.y - near_->y) +
                          (p.z - near_->z) * (p.z - near_->z));
            if (d > radius) continue;
        }
        found.push_back({d, o});
    }
    Drop(l.data);
    if (near_) std::stable_sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.first < b.first; });
    for (auto& f : found)
        if (v.list.size() < 20000) v.list.push_back(Thing(f.second));
    return v;
}

static Value Spawn(const std::string& name, const std::vector<Value>& a) {
    void* cls = ClassBy(name);
    if (!cls) return Bad("no class called " + name);
    if (!ChildOf(cls, N("Actor"))) return Bad(name + " cannot stand in the world");
    for (auto* n : {"GameModeBase", "GameStateBase", "PlayerState", "PlayerController", "WorldSettings", "HUD"})
        if (ChildOf(cls, N(n))) return Bad(name + " is off limits");
    if (Closed(cls)) return Bad(name + " is off limits");
    if (!Hosting()) {
        bool fine = false;
        for (auto* n :
             {"Light", "DecalActor", "TextRenderActor", "StaticMeshActor", "CameraActor", "ExponentialHeightFog"})
            fine |= ChildOf(cls, N(n));
        if (!fine) return Bad(name + ": only the server can make these");
    }
    if (!Effects()) return Bad("too many things");
    void* me = g_api->world();
    void* world =
        me ? Fn<void* (*)(void*, void*, int)>(off::WorldFromContext)(At<void*>(Base(), off::GEngine), me, 1) : nullptr;
    if (!world) return {};
    auto vec = [&](size_t i, Vec3 none) {
        return a.size() > i && a[i].kind == Value::Vec ? Vec3{a[i].v[0], a[i].v[1], a[i].v[2]} : none;
    };
    const Vec3 at = vec(0, {}), turn = vec(1, {}), scale = vec(2, {1, 1, 1});
    const Quat4 q = ToQuat(turn);

    struct alignas(16) Transform {
        double rot[4], pos[4], scale[4];
    } t{{q.x, q.y, q.z, q.w}, {at.x, at.y, at.z, 0}, {scale.x, scale.y, scale.z, 0}};

    alignas(16) char params[0x200]{};
    Fn<void* (*)(void*)>(off::SpawnParamsCtor)(params);
    params[0x30] = 1;
    void* actor = Fn<void* (*)(void*, void*, Transform*, void*)>(off::SpawnActor)(world, cls, &t, params);
    if (!actor) return {};
    g_boxes.push_back(Keep(actor));
    return Thing(actor);
}

static Value Ask(int side, const std::string& op, int id, const std::string& name, const std::vector<Value>& a) {
    if (op == "body") {
        void* o = Body(id);
        return Number(o || Hosting() || id <= 0 ? o : Me());
    }
    if (op == "controller" || op == "state") {
        void* body = id < 0 ? Body(id) : nullptr;
        void* pc = id > 0 ? Find(id).controller : body ? At<void*>(body, off::PawnController) : nullptr;
        if (id > 0 && !pc && !Hosting())
            if (void* me = Me()) pc = At<void*>(me, off::PawnController);
        return Thing(pc && op == "state" ? At<void*>(pc, off::PlayerState) : pc);
    }
    if (op == "me") return Thing(Me());
    if (op == "box") {
        const size_t n = size_t(id) - 1;
        return n < g_boxes.size() ? Number(g_boxes[n].get()) : Value{};
    }
    if (op == "item") {
        auto* t = Find_(id);
        return t ? Number(t->ref.get()) : Value{};
    }
    if (op == "classes") {
        Value v;
        v.kind = Value::List;
        const std::string want = Lower(name);
        const uint64_t actor = N("Actor");
        for (int i = 0, all = At<int>(Base(), off::ObjectCount); i < all && v.list.size() < 1000; ++i) {
            char* item = Item(i);
            void* o = item ? At<void*>(item, 0) : nullptr;
            if (!o || At<int>(item, 8) & off::ObjectDead || !At<void*>(o, off::ObjectClass) || !IsClass(o) ||
                !ChildOf(o, actor) || Closed(o))
                continue;
            const std::string n = NameText(NameOf(o));
            if (Lower(n).find(want) != std::string::npos && !n.starts_with("SKEL_") && !n.starts_with("REINST_"))
                v.list.push_back(Text(n));
        }
        return v;
    }
    if (op == "find") {
        void* c = ClassBy(name);
        if (!c || Closed(c)) {
            Value v;
            v.kind = Value::List;
            return v;
        }
        if (!ChildOf(c, N("Actor"))) return Bad(name + " does not stand in the world; look for its actor");
        if (a.size() > 1 && a[0].kind == Value::Vec) {
            const Vec3 at{a[0].v[0], a[0].v[1], a[0].v[2]};
            return Actors(c, &at, a[1].n);
        }
        return Actors(c, nullptr, 0);
    }
    if (op == "findcomponents") {  // looks through everything there is
        Value v;
        v.kind = Value::List;
        void* c = ClassBy(name);
        if (!c || Closed(c)) return v;
        if (!ChildOf(c, N("ActorComponent"))) return Bad("no component called " + name);
        void* me = g_api->world();
        void* world =
            me ? Fn<void* (*)(void*, void*, int)>(off::WorldFromContext)(At<void*>(Base(), off::GEngine), me, 1)
               : nullptr;
        for (int i = 0, all = At<int>(Base(), off::ObjectCount); world && i < all && v.list.size() < 20000; ++i) {
            char* item = Item(i);
            void* o = item ? At<void*>(item, 0) : nullptr;
            if (!o || At<int>(item, 8) & off::ObjectDead || !At<void*>(o, off::ObjectClass) ||
                !ChildOf(At<void*>(o, off::ObjectClass), c) || Template(o))
                continue;
            bool here = false, fake = false;
            for (void* p = o; p && !here; p = At<void*>(p, off::ObjectOuter)) {
                fake |= Template(p);
                here =
                    p == world ||
                    (ClassName(p) == N("Level") && Named::Of(At<void*>(p, off::ObjectClass), N("OwningWorld")) >= 0 &&
                     At<void*>(p, Named::Of(At<void*>(p, off::ObjectClass), N("OwningWorld"))) == world);
            }
            if (here && !fake) v.list.push_back(Thing(o));
        }
        return v;
    }
    if (op == "findwidgets") {
        Value v;
        v.kind = Value::List;
        void* c = ClassBy(name);
        if (!c || Closed(c)) return v;
        if (!ChildOf(c, N("Widget"))) return Bad("no widget called " + name);
        for (int i = 0, all = At<int>(Base(), off::ObjectCount); i < all && v.list.size() < 20000; ++i) {
            char* item = Item(i);
            void* o = item ? At<void*>(item, 0) : nullptr;
            if (!o || At<int>(item, 8) & off::ObjectDead || !At<void*>(o, off::ObjectClass) ||
                !ChildOf(At<void*>(o, off::ObjectClass), c))
                continue;
            bool fine = true;  // not a blueprint's own copy, nor a part of something closed
            for (void* p = o; p && fine; p = At<void*>(p, off::ObjectOuter))
                fine = !Template(p) && !IsClass(p) && !(IsA(p, "Widget") && Closed(At<void*>(p, off::ObjectClass)));
            if (fine) v.list.push_back(Thing(o));
        }
        return v;
    }
    if (op == "subsystem") {
        void* c = ClassBy(name);
        if (!c || Closed(c) || !ChildOf(c, N("WorldSubsystem"))) return Bad("no part of the world called " + name);
        void* me = g_api->world();
        void* world =
            me ? Fn<void* (*)(void*, void*, int)>(off::WorldFromContext)(At<void*>(Base(), off::GEngine), me, 1)
               : nullptr;
        for (int i = 0, all = At<int>(Base(), off::ObjectCount); world && i < all; ++i) {
            char* item = Item(i);
            void* o = item ? At<void*>(item, 0) : nullptr;
            if (o && !(At<int>(item, 8) & off::ObjectDead) && At<void*>(o, off::ObjectClass) &&
                At<void*>(o, off::ObjectOuter) == world && ChildOf(At<void*>(o, off::ObjectClass), c))
                return Thing(o);
        }
        return {};
    }
    const auto later = [&] {
        if (g_later.size() < 500)
            g_later.push_back([=] {
                if (const Value r = Ask(side, op, id, name, a); r.kind == Value::Error) g_api->log(g_self, r.s.c_str());
            });
        return Value{};
    };
    if (op == "spawn") return g_busy ? later() : Spawn(name, a);
    if (op == "hook") return Listen(side, name, a.empty() ? "" : a[0].s);
    if (op == "unhook") {
        std::erase_if(g_taps, [&](Tap& t) { return t.id == id && t.side == side; });
        if (!side) Leave(id);  // a reload has emptied the list by now, so don't ask it
        return {};
    }
    if (op == "hold") {
        if (!Hosting() || side || !g_now.on) return {};
        for (auto& h : g_held)
            if (h.on.get() == g_now.on && h.fn == g_now.fn) {
                h.taps.push_back(id);
                return Whole(h.id);
            }
        g_held.push_back({g_nextHeld++, Keep(g_now.on), g_now.fn, *g_now.args, {id}});
        return Whole(g_held.back().id);
    }
    if (op == "dress") {  // the hud reads the text the moment a quest starts, so it has to be in there before
        void* q = Hosting() && !side && !a.empty() ? Asset(name) : nullptr;
        if (!q || !IsA(q, "Quest")) return {};
        const Spot subs = Walk(q, "SubScripts");
        if (!subs.prop) return Bad(subs.wrong);
        const auto& l = *reinterpret_cast<Array<void*>*>(subs.at);
        for (int i = 0; i < l.num; ++i)
            if (IsA(l.data[i], "KQuestScript_Objective")) {
                const Spot s = Walk(l.data[i], "Objective");
                const std::string e = s.prop ? WriteAt(s.prop, s.at, a[0]) : s.wrong;
                return e.empty() ? Yes(true) : Bad(e);
            }
        return {};
    }
    if (op == "letgo") {
        if (!Hosting() || side) return {};
        if (g_busy) return later();
        LetGo(id, a.empty() ? -1 : int(a[0].n));
        return {};
    }
    if (op == "power") {
        if (!Hosting() || side) return Bad(name + ": only for server scripts");
        if (!Powers().count(name)) return Bad("no power called " + name);
        if (g_busy) return later();
        void* m = Cheats(Find(id).controller);
        void* f = Function(m, name.c_str());
        return m && f ? (Invoke(m, f, a, false).kind == Value::Error ? Bad(name + ": wrong values") : Yes(true))
                      : Value{};
    }
    if (op == "helper") {
        void* f = nullptr;
        void* lib = Helper(name, &f);
        if (!lib) return Bad("no helper called " + name);
        static const std::set<std::string> host{
            "KGameplayStatics.ExtractPlayer", "AIBlueprintHelperLibrary.SimpleMoveToLocation",
            "AIBlueprintHelperLibrary.SimpleMoveToActor", "AbilitySystemBlueprintLibrary.AddLooseGameplayTags",
            "AbilitySystemBlueprintLibrary.RemoveLooseGameplayTags"};
        if (!Hosting() && host.count(name)) return Bad(name + ": only the server can do this");
        if (!g_api->world()) return {};
        return g_busy && host.count(name) ? later() : Invoke(lib, f, a, true);
    }

    void* o = Real(id);
    if (!o) return {};
    void* cls = At<void*>(o, off::ObjectClass);
    if (Closed(cls) || Template(o)) return Bad(Known(NameOf(cls)) + " is off limits");
    if (op == "mine") {
        if (!Hosting() || side || a.empty() || !IsA(o, "Quest")) return {};
        std::erase_if(g_quests, [&](auto& q) { return q.second.get() == o; });
        if (a[0].n > 0) g_quests.push_back({int(a[0].n), Keep(o)});
        return {};
    }
    if (op == "class") return Text(Known(NameOf(cls)));
    if (op == "name") return Text(Known(NameOf(o)));
    if (op == "path") return Text(Path(o));
    if (op == "isa") return Yes(ChildOf(cls, Name(name)));
    if (op == "outer") return Thing(At<void*>(o, off::ObjectOuter));
    if (op == "at") {
        void* c = IsA(o, "Actor") ? At<void*>(o, off::RootComponent) : IsA(o, "SceneComponent") ? o : nullptr;
        return c ? Vec(At<Vec3>(c, off::ComponentLocation)) : Value{};
    }
    if (op == "has") {
        const uint64_t n = Name(name);
        return Yes(!ClosedMember(n) && (Property(cls, n) || Function(o, name.c_str())));
    }
    if (op == "properties" || op == "functions") {
        Value v;
        v.kind = Value::Table;
        for (void* c = cls; c; c = Parent(c)) {
            if (op == "properties") {
                for (void* p = First(c); p; p = Next(p))
                    if (KindOf(p) && !ClosedMember(PropName(p))) {
                        v.keys.push_back(Known(PropName(p)));
                        v.list.push_back(
                            Text(TypeText(p) + (Count(p) > 1 ? "[" + std::to_string(Count(p)) + "]" : "")));
                    }
            } else
                for (void* f = At<void*>(c, off::StructChildren); f; f = At<void*>(f, 0x28)) {
                    static const uint64_t function = N("Function");
                    if (ClassName(f) != function || ClosedMember(NameOf(f)) ||
                        !(At<uint32_t>(f, 0xb0) & (kCallable | kEvent)) || At<uint32_t>(f, 0xb0) & kStatic)
                        continue;
                    std::string t = "(", r;
                    for (void* p = First(f); p; p = Next(p)) {
                        if (Input(p)) t += (t.size() > 1 ? ", " : "") + Known(PropName(p)) + " " + TypeText(p);
                        if (Result(p)) r += (r.empty() ? "" : ", ") + TypeText(p);
                    }
                    v.keys.push_back(Known(NameOf(f)));
                    v.list.push_back(Text(t + ")" + (r.empty() ? "" : " " + r)));
                }
        }
        return v;
    }
    if (op == "get") {
        const Spot s = Walk(o, name);
        return s.prop ? ReadAt(s.prop, s.at) : Bad(s.wrong);
    }
    if (op == "set") {
        if (!Living(o)) return Bad(Known(NameOf(cls)) + " is shared by the whole game and can only be read");
        const Spot s = Walk(o, name);
        if (!s.prop) return Bad(s.wrong);
        if (!Hosting() && !Cosmetic(o, "")) return Bad(name + ": only the server can change this");
        if (a.empty()) return Bad("no value");
        if (const Kind k = KindOf(s.prop); (k == Object || k == ClassT || k == Weak_ || k == Interface || k == List) &&
                                           (!(Flags(s.prop) & 5) || PropName(s.prop) == N("RootComponent")))
            return Bad(name + " can only be read");
        const std::string e = WriteAt(s.prop, s.at, a[0]);
        return e.empty() ? Yes(true) : Bad(name + ": " + e);
    }
    if (op == "call" || op == "callnamed") {
        void* f = Function(o, name.c_str());
        if (!f || ClosedMember(NameOf(f))) return Bad(Known(NameOf(cls)) + " has no function " + name);
        const uint32_t flags = At<uint32_t>(f, 0xb0);
        if (flags & kStatic || (!(flags & (kCallable | kEvent | 0x200)) && !ToOwner(cls, flags) &&
                                !(Hosting() && name.starts_with("OnRep_"))))
            return Bad(name + " cannot be called");
        const bool pure = Pure(f);
        if (!pure && !Living(o)) return Bad(Known(NameOf(cls)) + " is shared by the whole game and can only be read");
        if (!pure && !Hosting() && (flags & kServer || !Cosmetic(o, name)))
            return Bad(name + ": only the server can do this");
        return g_busy && !pure ? later() : Invoke(o, f, a, op == "callnamed");
    }
    if (op == "components") {
        void* c = ClassBy(name);
        if (!c || !ChildOf(c, N("ActorComponent"))) return Bad("no component called " + name);
        Named k(o, "K2_GetComponentsByClass");
        if (!k.ok) return {};
        k.set("ComponentClass", c);
        if (!k.run()) return {};
        const auto l = k.get<Array<void*>>("ReturnValue");
        Value v;
        v.kind = Value::List;
        for (int i = 0; i < l.num; ++i)
            if (l.data[i] && !Closed(At<void*>(l.data[i], off::ObjectClass))) v.list.push_back(Thing(l.data[i]));
        Drop(l.data);
        return v;
    }
    if (op == "destroy") {
        if (g_busy) return later();
        const bool ours = std::any_of(g_boxes.begin(), g_boxes.end(), [&](Keep& k) { return k.get() == o; });
        if (!Hosting() && !ours) return Bad("only the server can remove this");
        if (IsA(o, "PlayerController") || IsA(o, "Info") || IsA(o, "KPlayerCharacter"))
            return Bad(Known(NameOf(cls)) + " has to stay");
        if (IsA(o, "Actor")) {
            Named k(o, "K2_DestroyActor");
            return Yes(k.run());
        }
        if (IsA(o, "ActorComponent")) {
            Named k(o, "K2_DestroyComponent");
            k.set("Object", o);
            return Yes(k.run());
        }
        return Bad("cannot be removed");
    }
    return Bad("cannot " + op);
}
}
