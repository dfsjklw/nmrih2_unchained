// What scripts can do to players and zombies, on the game this machine hosts. Mostly calls the game's own script
// functions by name.
template <class T>
struct Array {
    T* data;
    int num, max;
};

using FString = Array<wchar_t>;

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

static uint64_t N(const char* t) {
    static std::map<std::string, uint64_t> known;
    auto [it, fresh] = known.try_emplace(t, 0);
    if (fresh) Fn<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&it->second, t, 1);
    return it->second;
}

// The same for text that comes from a script. The game keeps every name forever, so they get a limit.
static uint64_t Limited(const std::string& s) {
    static std::map<std::string, uint64_t> known;
    if (const auto i = known.find(s); i != known.end()) return i->second;
    if (s.empty() || s.size() > 200 || known.size() >= 50000) return 0;
    return known[s] = N(s.c_str());
}

struct Block {
    alignas(16) uint8_t b[0x100]{};

    template <class T>
    T get(int at) const {
        T v;
        memcpy(&v, b + at, sizeof v);
        return v;
    }

    template <class T>
    void put(int at, const T& v) {
        memcpy(b + at, &v, sizeof v);
    }
};

static bool Do(void* o, const char* f, Block& k) {
    void* fn = o ? Fn<void* (*)(void*, uint64_t)>(off::FindFunction)(o, N(f)) : nullptr;
    if (!fn) return false;
    Virt<void (*)(void*, void*, void*)>(o, off::VtProcessEvent)(o, fn, k.b);
    return true;
}

template <class T>
static T Get(void* o, const char* f, T none = {}) {
    Block k;
    return Do(o, f, k) ? k.get<T>(0) : none;
}

// An object that may disappear before we use it again.
struct Weak {
    int index = 0, serial = 0;
};

static char* Item(int i) {
    char** chunks = At<char**>(Base(), off::ObjectChunks);
    char* c = chunks && i >= 0 && i < At<int>(Base(), off::ObjectCount) ? chunks[i >> 16] : nullptr;
    return c ? c + 0x18ull * (i & 0xffff) : nullptr;
}

static Weak Hold(void* o) {
    const int i = o ? At<int>(o, off::ObjectIndex) : 0;
    char* item = o ? Item(i) : nullptr;
    return item && At<void*>(item, 0) == o ? Weak{i, At<int>(item, off::ObjectSerial)} : Weak{};
}

static void* Held(Weak w) {
    char* item = w.index > 0 ? Item(w.index) : nullptr;
    return item && !(At<int>(item, 8) & off::ObjectDead) && At<int>(item, off::ObjectSerial) == w.serial
               ? At<void*>(item, 0)
               : nullptr;
}

// The same for one we keep: the game numbers an object only once somebody asks for that, so it can start without one.
struct Keep {
    void* o = nullptr;
    int index = 0, serial = 0;
    Keep() = default;

    Keep(void* p) : o(p) {
        if (p) {
            const Weak w = Hold(p);
            index = w.index;
            serial = w.serial;
        }
    }

    void* get() {
        char* item = o && index > 0 ? Item(index) : nullptr;
        if (!item || At<void*>(item, 0) != o || At<int>(item, 8) & off::ObjectDead) return nullptr;
        const int now = At<int>(item, off::ObjectSerial);
        if (!serial) serial = now;
        return serial == now ? o : nullptr;
    }
};

static bool Template(void* o) { return At<uint32_t>(o, off::ObjectFlags) & 0x10; }

static uint64_t ClassName(void* o) {
    void* c = At<void*>(o, off::ObjectClass);
    return c ? At<uint64_t>(c, off::ObjectName) : 0;
}

struct Undead {
    Keep ref;
    int id;
    bool dead;
};

static std::vector<Undead> g_undead;
static int g_nextUndead = 1;

static struct {
    void *damage = nullptr, *zombies = nullptr, *mode = nullptr, *statics = nullptr, *type = nullptr;
} g_world;

static bool IsZombie(void* o) {
    return o && *static_cast<void**>(o) == Base() + off::ZombieEvents.vtable && !Template(o) &&
           ClassName(o) != N("BP_AnimInstancePoolHost_AI_C");
}  // several classes: shamblers have their own

static int Undead_(void* o) {
    for (auto& z : g_undead)
        if (z.ref.o == o && z.ref.get()) return -z.id;
    if (!IsZombie(o)) return 0;
    Keep k(o);
    if (!k.index) return 0;
    std::erase_if(g_undead, [](auto& z) { return !z.ref.get(); });
    g_undead.push_back({k, g_nextUndead++, false});
    return -g_undead.back().id;
}

static void FindWorld() {  // once a map
    g_world = {};
    g_undead.clear();
    const uint64_t damage = N("BP_DamageManager_C"), zombies = N("BP_ZombieManager_C"),
                   statics = N("Default__GameplayStatics"), type = N("KZombieComponent"), cls = N("Class");
    const int n = At<int>(Base(), off::ObjectCount);
    for (int i = 0; i < n; ++i) {
        char* item = Item(i);
        void* o = item ? At<void*>(item, 0) : nullptr;
        if (!o || At<int>(item, 8) & off::ObjectDead || !At<void*>(o, off::ObjectClass)) continue;
        const uint64_t c = ClassName(o), name = At<uint64_t>(o, off::ObjectName);
        if (name == statics)
            g_world.statics = o;
        else if (name == type && c == cls)
            g_world.type = o;
        else if (Template(o))
            continue;
        else if (c == damage)
            g_world.damage = o;
        else if (c == zombies)
            g_world.zombies = o;
        else if (IsZombie(o))
            Undead_(o);
    }
}

struct Person {
    int id;
    void *character, *controller;
};

static void* Anybody() {  // the controller of a player who has a character: the host if they play
    void* r = nullptr;
    g_api->clients(g_self, &r, [](void* p, const UnchainedClient* c) {
        void*& r = *static_cast<void**>(p);
        if (!r && c->character) r = c->controller;
    });
    return r;
}

static Person Find(int id, void* like = nullptr) {  // by id, or by any object that stands for a player

    struct Q {
        int id;
        void* like;
        Person out;
    } q{id, like, {}};

    g_api->clients(g_self, &q, [](void* p, const UnchainedClient* c) {
        auto& q = *static_cast<Q*>(p);
        void* state = c->controller ? At<void*>(c->controller, off::PlayerState) : nullptr;
        if (q.like ? q.like == c->character || q.like == c->controller || q.like == state : q.id == c->id)
            q.out = {c->id, c->character, c->controller};
    });
    return q.out;
}

static int Who(void* o) {
    for (int i = 0; o && i < 4; ++i) {
        if (const int p = Find(0, o).id) return p;
        if (const int z = Undead_(o)) return z;
        if (Template(o)) break;
        Block k;
        if (!Fn<void* (*)(void*, uint64_t)>(off::FindFunction)(o, N("GetInstigator")) || !Do(o, "GetInstigator", k))
            break;
        void* next = k.get<void*>(0);
        if (next == o) break;
        o = next;
    }
    return 0;
}

static void* Body(int who) {
    if (who > 0) return Find(who).character;
    for (auto& z : g_undead)
        if (z.id == -who) return z.ref.get();
    return nullptr;
}

static void* Health(void* c) { return c ? At<void*>(c, off::HealthComponent) : nullptr; }

static void* Cheats(void* pc) {  // the game's own developer commands, made on first use
    if (!pc) return nullptr;
    if (void* c = At<void*>(pc, off::OwnCheatManager)) return c;
    void* cls = Fn<void* (*)()>(off::CheatManagerClass)();
    void*& slot = At<void*>(pc, off::CheatManager);
    if (slot && At<void*>(slot, off::ObjectClass) == cls) return slot;
    void* made = Fn<void* (*)(void*, void*, uint64_t, int, void*, bool, void*, void*)>(off::NewObject)(
        pc, cls, 0, 0, nullptr, false, nullptr, nullptr);
    if (made) slot = made;
    return made;
}

static std::string NameText(uint64_t n) {
    static void *lib, *f;
    if (!lib) {
        void* any = Fn<void* (*)()>(off::MaterialClass)();
        void* cls = static_cast<char*>(At<void**>(any, off::ClassChain)[0]) - off::ClassChain;
        lib = Fn<void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*)>(
            off::StaticLoadObject)(cls, nullptr, L"/Script/Engine.Default__KismetStringLibrary", nullptr, 0, nullptr,
                                   true, nullptr);
        if (lib) f = Fn<void* (*)(void*, uint64_t)>(off::FindFunction)(lib, N("Conv_NameToString"));
    }

    struct {
        uint64_t name;
        FString out;
    } p{n, {}};

    if (!f) return {};
    Virt<void (*)(void*, void*, void*)>(lib, off::VtProcessEvent)(lib, f, &p);
    if (!p.out.data) return {};
    const std::string t = U(p.out.data);
    Fn<void (*)(void*)>(off::Free)(p.out.data);
    return t;
}

static const std::vector<std::string>& Items() {  // "Type:Name", as the game calls them
    static std::vector<std::string> all;
    if (!all.empty()) return all;
    const auto* types = Fn<Array<uint64_t>* (*)()>(off::ItemTypes)();
    void* manager = Fn<void* (*)()>(off::AssetManager)();
    if (!types || !manager) return all;
    for (int i = 0; i < types->num && i < 200; ++i) {
        struct Id {
            uint64_t type, name;
        };

        Array<Id> ids{};
        Virt<bool (*)(void*, uint64_t, Array<Id>*, int)>(manager, off::VtAssetIdList)(manager, types->data[i], &ids, 0);
        const std::string type = ids.num ? NameText(types->data[i]) : "";
        for (int k = 0; k < ids.num && k < 5000; ++k)
            if (const auto n = NameText(ids.data[k].name); !n.empty()) all.push_back(type + ":" + n);
        if (ids.data) Fn<void (*)(void*)>(off::Free)(ids.data);
    }
    std::sort(all.begin(), all.end());
    all.erase(std::unique(all.begin(), all.end()), all.end());
    return all;
}

static std::string Lower(std::string s) {
    for (char& c : s) c = char(tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string Titled(const std::string& want);

static std::string Item(const std::string& part) {
    const std::string want = Lower(part);
    std::string fit;
    int n = 0;
    for (auto& i : Items()) {
        const std::string l = Lower(i), s = l.substr(l.find(':') + 1);
        if (l == want || s == want || s == "id_" + want) return i;
        if (!want.empty() && s.find(want) != s.npos) {
            fit = i;
            ++n;
        }
    }
    if (n || want.empty()) return n == 1 ? fit : "";
    return Titled(want);
}

using Out = std::vector<double>;
static std::vector<Keep> g_boxes;
static Out ItemAct(int who, const std::string& what, const double* v, const std::string& text);
static bool Changes(const std::string& what);
static void ItemFrame();
static Out Extra(int who, const std::string& what, const double* v, const std::string& text);
static bool IsExtra(const std::string& what);
static void ExtraFrame();
static void Walks();
static bool Effects();

static Out Box(const Vec3& at, const std::string& text) {  // centre, "width depth height look"
    double x, y, z;
    char look[180]{};
    if (!Effects() || sscanf_s(text.c_str(), "%lf %lf %lf %179s", &x, &y, &z, look, 180) < 3 ||
        !(x > 0 && y > 0 && z > 0 && x <= 1e6 && y <= 1e6 && z <= 1e6))
        return {};
    void* self = g_api->world();
    void* world =
        self ? Fn<void* (*)(void*, void*, int)>(off::WorldFromContext)(At<void*>(Base(), off::GEngine), self, 1)
             : nullptr;
    if (!world) return {};
    auto load = [](uint32_t cls, const wchar_t* path) {
        return Fn<void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*)>(
            off::StaticLoadObject)(Fn<void* (*)()>(cls)(), nullptr, path, nullptr, 0, nullptr, true, nullptr);
    };
    const bool model = !strncmp(look, "/Game/", 6);
    void* cube = load(off::StaticMeshClass, model ? W(look).c_str() : L"/Engine/BasicShapes/Cube.Cube");
    void* mat = model ? nullptr
                      : load(off::MaterialClass, !strcmp(look, "grid")
                                                     ? L"/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"
                                                     : L"/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
    if (!cube) return {};

    struct alignas(16) Transform {
        double rot[4], pos[4], scale[4];
    } t{{0, 0, 0, 1}, {at.x, at.y, at.z, 0}, {x / (model ? 1 : 100), y / (model ? 1 : 100), z / (model ? 1 : 100), 0}};

    alignas(16) char params[0x200]{};
    Fn<void* (*)(void*)>(off::SpawnParamsCtor)(params);
    params[0x30] = 1;
    params[0x32] |= 4;  // always; we finish it, once it has its mesh
    void* actor = Fn<void* (*)(void*, void*, Transform*, void*)>(off::SpawnActor)(
        world, Fn<void* (*)()>(off::MeshActorClass)(), &t, params);
    void* mesh = actor ? At<void*>(actor, off::MeshComponent) : nullptr;
    if (!mesh) return {};
    Virt<void (*)(void*, int)>(mesh, off::VtSetMobility)(mesh, 2);
    Virt<bool (*)(void*, void*)>(mesh, off::VtSetStaticMesh)(mesh, cube);
    if (mat) Virt<void (*)(void*, int, void*)>(mesh, off::VtSetMaterial)(mesh, 0, mat);
    Fn<void (*)(void*, Transform*, bool, void*, uint8_t)>(off::FinishSpawning)(actor, &t, false, nullptr, 1);
    g_boxes.push_back(Keep(actor));
    return {double(g_boxes.size())};
}

// While the game is in the middle of a hit, changes wait for the next frame.
static int g_busy;
static bool g_wantFrame;
static std::vector<std::function<void()>> g_later;
// Held in place, whatever they press or stand on; scripts can still move them. Flying, because with no movement at all
// the game stops asking.
static std::vector<Keep> g_frozen;
// On a server, the game joins waiting moves together by first putting the player back to where they were. That works
// for walking but shakes a body that a script moves every frame.
static bool g_noJoining;

static void JoinMoves(void* c, bool on) {
    void* pc = c ? At<void*>(c, off::PawnController) : nullptr;
    if (!pc || on != g_noJoining) return;
    wchar_t line[] = L"p.NetEnableMoveCombining 0";
    if (on) line[25] = L'1';

    struct Text {
        wchar_t* data;
        int num, max;
    } in{line, int(std::size(line)), int(std::size(line))}, out{};

    Virt<void* (*)(void*, Text*, const Text*, bool)>(pc, off::VtConsoleCommand)(pc, &out, &in, false);
    if (out.data) Fn<void (*)(void*)>(off::Free)(out.data);
    g_noJoining = !on;
}

static bool Freeze(void* c, bool on) {
    void* m = c ? At<void*>(c, off::CharacterMovement) : nullptr;
    if (!m || At<void*>(m, off::CharacterOwner) != c) return false;
    const auto was = std::find_if(g_frozen.begin(), g_frozen.end(), [&](Keep& k) { return k.get() == c; });
    if ((was != g_frozen.end()) == on) return true;
    Block k;
    k.put<uint8_t>(0, on ? 5 : 3);
    k.put<uint8_t>(1, 0);
    if (!Do(m, "SetMovementMode", k)) return false;
    At<Vec3>(m, off::Velocity) = {};
    if (on)
        g_frozen.push_back(Keep(c));
    else
        g_frozen.erase(was);
    if (on ? g_api->joined() : g_noJoining) JoinMoves(c, !on);
    return true;
}

static bool Frozen(void* m) {
    if (g_frozen.empty()) return false;
    void* c = At<void*>(m, off::CharacterOwner);
    for (auto& k : g_frozen)
        if (k.get() == c) {
            At<uint8_t>(m, off::MovementMode) = 5;
            At<Vec3>(m, off::Velocity) = {};
            return true;
        }
    return false;
}  // a teleport sets them falling again

static void Thaw() {
    for (auto& k : std::vector<Keep>(g_frozen))
        if (void* c = k.get()) Freeze(c, false);
    g_frozen.clear();
}

static void* Me();

static Out Act(int who, const std::string& what, const double* v, const std::string& text) {
    if (IsExtra(what)) {
        static const std::set<std::string> asks{"trace", "key", "thrown", "boxalive", "boxat"};
        if (!g_busy || asks.count(what) || what == "effect") return Extra(who, what, v, text);
        if (g_later.size() < 500)
            g_later.push_back([=, a = v[0], b = v[1], d = v[2]] {
                const double w[3] = {a, b, d};
                Extra(who, what, w, text);
            });
        return {1};
    }
    if (what == "collide") {  // both PCs have to agree, or the server pulls the player back
        void* c = g_host ? Body(who) : who > 0 ? Me() : nullptr;
        void* cap = c ? At<void*>(c, off::CapsuleComponent) : nullptr;
        if (!cap) return {};
        Block k;
        k.put<uint8_t>(0, 2);
        k.put<uint8_t>(1, v[0] ? 2 : 0);
        return Do(cap, "SetCollisionResponseToChannel", k) ? Out{1} : Out{};
    }
    if (!g_host) {  // on somebody else's server a script may look at its own player, no more
        void* me = who > 0 ? Me() : nullptr;
        void* root = me ? At<void*>(me, off::RootComponent) : nullptr;
        if (!root) return {};
        Vec3 p{};
        if (what == "origin")
            p = At<Vec3>(root, off::ComponentLocation);
        else if (what == "velocity") {
            void* m = At<void*>(me, off::CharacterMovement);
            if (!m) return {};
            p = At<Vec3>(m, off::Velocity);
        } else if (what == "angles") {
            void* pc = At<void*>(me, off::PawnController);
            if (!pc) return {};
            p = At<Vec3>(pc, off::ControlRotation);
        } else if (what == "teleport" || what == "turn" ||
                   what == "freeze") {  // on their own screen; the server puts them back unless it said otherwise, see
                                        // SetTrusted
            if (g_busy) {
                if (g_later.size() < 500)
                    g_later.push_back([=, a = v[0], b = v[1], d = v[2]] {
                        const double w[3] = {a, b, d};
                        Act(who, what, w, text);
                    });
                return {1};
            }
            for (int i = 0; i < 3; ++i)
                if (!std::isfinite(v[i]) || std::abs(v[i]) > 1e7) return {};
            if (what == "freeze") return Freeze(me, v[0] != 0) ? Out{1} : Out{};
            void* pc = At<void*>(me, off::PawnController);
            if (!pc) return {};
            if (what == "turn") {
                At<Vec3>(pc, off::ControlRotation) = {std::clamp(v[0], -89.9, 89.9), std::remainder(v[1], 360), v[2]};
                return {1};
            }
            const Vec3 at{v[0], v[1], v[2]}, turn{0, At<Vec3>(pc, off::ControlRotation).y, 0};
            return Virt<bool (*)(void*, const Vec3*, const Vec3*, bool, bool)>(me, off::VtTeleportTo)(me, &at, &turn,
                                                                                                      false, true)
                       ? Out{1}
                       : Out{};
        } else
            return {};
        return {p.x, p.y, p.z};
    }
    if (what.starts_with("item")) {
        if (!g_busy || !Changes(what)) return ItemAct(who, what, v, text);
        if (g_later.size() < 500)
            g_later.push_back([=, a = v[0], b = v[1], d = v[2]] {
                const double w[3] = {a, b, d};
                ItemAct(who, what, w, text);
            });
        return {1};
    }
    if (what == "zombies") {
        Out r;
        for (auto& z : g_undead)
            if (void* o = z.ref.get(); o && !z.dead && At<void*>(o, off::RootComponent)) r.push_back(-z.id);
        return r;
    }
    void* c = who ? Body(who) : nullptr;
    if (who && !c) return {};
    void* root = c ? At<void*>(c, off::RootComponent) : nullptr;
    void* health = Health(c);
    if (what == "alive") {
        const uint8_t s = Get<uint8_t>(health, "GetDeathState", 2);
        return {s == 0 ? 1. : s == 1 ? 2. : 0.};
    }
    if (what == "health") return {Get<float>(health, "GetCurrentHealth"), Get<float>(health, "GetMaxHealth")};
    if (what == "origin") {
        if (!root) return {};
        const Vec3 p = At<Vec3>(root, off::ComponentLocation);
        return {p.x, p.y, p.z};
    }
    if (what == "velocity") {
        Block k;
        if (!Do(c, "GetVelocity", k)) return {};
        const Vec3 p = k.get<Vec3>(0);
        return {p.x, p.y, p.z};
    }
    if (what == "angles") {
        void* pc = Find(who).controller;
        if (!pc) return {};
        const Vec3 p = At<Vec3>(pc, off::ControlRotation);
        return {p.x, p.y, p.z};
    }
    if (what == "infected") {
        void* state = Find(who).controller;
        state = state ? At<void*>(state, off::PlayerState) : nullptr;
        return {Get<bool>(state, "IsInfected") ? 1. : 0.};
    }
    if (what == "type") {
        Block k;
        k.put(0, g_world.type);
        void* t = g_world.type && Do(c, "GetComponentByClass", k) ? k.get<void*>(8) : nullptr;
        return {t && Get<uint8_t>(t, "GetState") == 1 ? 4.
                : t                                   ? double(std::min<int>(Get<uint8_t>(t, "GetSubType"), 3))
                                                      : 3.};
    }
    if (what == "box") return g_busy ? Out{} : Box({v[0], v[1], v[2]}, text);
    if (g_busy) {
        if (g_later.size() < 500)
            g_later.push_back([=, a = v[0], b = v[1], d = v[2]] {
                const double w[3] = {a, b, d};
                Act(who, what, w, text);
            });
        return {1};
    }
    Block k;
    if (what == "turn") {
        void* pc = Find(who).controller;
        if (!pc) return {};
        const Vec3 to{std::clamp(v[0], -89.9, 89.9), std::remainder(v[1], 360), v[2]};
        At<Vec3>(pc, off::ControlRotation) = to;
        if (who != 1) {
            Block r;
            r.put(0, to);
            r.put<uint8_t>(0x18, 0);
            Do(pc, "ClientSetRotation", r);
        }
        return {1};
    }
    if (what == "freeze") return Freeze(c, v[0] != 0) ? Out{1} : Out{};
    if (what == "teleport") {
        const Vec3 at{v[0], v[1], v[2]};
        Vec3 turn{};
        if (who > 0)
            if (void* pc = Find(who).controller) turn.y = At<Vec3>(pc, off::ControlRotation).y;
        return Virt<bool (*)(void*, const Vec3*, const Vec3*, bool, bool)>(c, off::VtTeleportTo)(c, &at, &turn, false,
                                                                                                 true)
                   ? Out{1}
                   : Out{};
    }
    if (what == "jump") return who == 1 && Do(c, v[0] ? "Jump" : "StopJumping", k) ? Out{1} : Out{};
    if (what == "launch") {
        k.put(0, Vec3{v[0], v[1], v[0] || v[1] || v[2] ? v[2] : -0.01}); /* the game takes no push at all for no push */
        k.put<uint8_t>(0x18, 1);
        k.put<uint8_t>(0x19, 1);
        return Do(c, "LaunchCharacter", k) ? Out{1} : Out{};
    }
    if (what == "hurt") {
        if (v[0] <= 0 || !root) return {};
        void* from = Body(int(v[1]));
        const Weak by = Hold(from);
        k.put(0, c);
        k.put(8, by);
        k.put(8 + 8, by);
        k.put(8 + 0x10, Hold(from ? At<void*>(from, off::PawnController) : nullptr));
        k.put<uint8_t>(8 + off::PacketAttack, 8);
        k.put(8 + off::PacketDamage, float(v[0]));
        k.put(8 + 0x48, Vec3{0, 0, -1});
        k.put(8 + 0x60, At<Vec3>(root, off::ComponentLocation));
        k.put(8 + 0x98, -1);
        return Do(g_world.damage, "ApplyDamage", k) ? Out{1} : Out{};
    }
    if (what == "heal") {
        if (v[0] <= 0) return {};
        k.put(0, c);
        k.put(8 + 0x18, float(v[0]));
        return Do(g_world.damage, "ApplyHealing", k) ? Out{1} : Out{};
    }
    if (what == "kill") {
        k.put(0, c);
        k.put<uint8_t>(8, 1);
        return Do(g_world.damage, "InstantKill", k) ? Out{1} : Out{};
    }
    if (what == "infect" || what == "cure") {
        k.put(0, c);
        return Do(g_world.damage, what == "cure" ? "CureInfection" : "Infect", k) ? Out{1} : Out{};
    }
    if (what == "sethealth" || what == "revive") {
        void* m = Cheats(Find(who).controller);
        if (!m) return {};
        if (what == "revive")
            Virt<void (*)(void*)>(m, off::VtRecover)(m);
        else
            Virt<void (*)(void*, float)>(m, off::VtSetHealth)(m, float(std::max(v[0], 1.0)));
        return {1};
    }
    if (what == "give") {
        void* m = Cheats(Find(who).controller);
        const std::wstring i = W(Item(text));
        if (!m || i.empty()) return {};
        const FString s{const_cast<wchar_t*>(i.c_str()), int(i.size()) + 1, int(i.size()) + 1};
        Virt<void (*)(void*, const FString*)>(m, off::VtSpawnItem)(m, &s);
        return {1};
    }
    if (what == "spawn") {
        static const std::map<std::string, const char*> kinds{{"any", "Zombie_Any"},        {"zombie", "Zombie_Any"},
                                                              {"walker", "Walker_Any"},     {"runner", "Runner_Any"},
                                                              {"shambler", "Shambler_Any"}, {"crawler", "Crawler_Any"}};
        const auto kind = kinds.find(text);
        int n = 0;
        for (auto& z : g_undead) n += !z.dead && z.ref.get();
        if (kind == kinds.end() || n >= 150) return {};
        k.put(0, N(kind->second));
        k.put(8, Vec3{v[0], v[1], v[2]});
        k.put(0x20, Vec3{0, double(rand() % 360), 0});
        k.put<uint8_t>(0x38, 2);
        return Do(g_world.zombies, "RequestOneShotSpawn", k) ? Out{1} : Out{};
    }
    if (what == "wear") {  // a model on a player, seen by everybody but them
        int n = 0;
        char bone[64]{};
        double x = 0, y = 0, z = 0;
        if (sscanf_s(text.c_str(), "%d %63s %lf %lf %lf", &n, bone, 64, &x, &y, &z) < 5 || n < 1 ||
            size_t(n) > g_boxes.size())
            return {};
        void* o = g_boxes[size_t(n) - 1].get();
        void* body = At<void*>(c, off::CharacterMesh);
        void* mesh = o ? At<void*>(o, off::MeshComponent) : nullptr;
        if (!mesh || !body) return {};
        Block solid, own, see, at;
        Do(o, "SetActorEnableCollision", solid);
        own.put(0, c);
        Do(o, "SetOwner", own);
        see.put(0, true);
        Do(mesh, "SetOwnerNoSee", see);
        k.put(0, body);
        k.put(8, Limited(bone));
        if (!Do(o, "K2_AttachToComponent", k)) return {};
        alignas(16) static uint8_t big[0x200];
        memset(big, 0, sizeof big);
        const Vec3 pos{v[0], v[1], v[2]}, turn{x, y, z};
        memcpy(big, &pos, 24);
        memcpy(big + 24, &turn, 24);
        void* fn = Fn<void* (*)(void*, uint64_t)>(off::FindFunction)(mesh, N("K2_SetRelativeLocationAndRotation"));
        if (fn) Virt<void (*)(void*, void*, void*)>(mesh, off::VtProcessEvent)(mesh, fn, big);
        return {1};
    }
    if (what == "respawn") {
        void* self = g_api->world();
        if (!self) return {};
        Block q;
        q.put(0, self);
        void* mode = Do(g_world.statics, "GetGameMode", q) ? q.get<void*>(8) : nullptr;
        k.put<uint8_t>(0, 1);
        return Do(mode, "RespawnPlayers", k) ? Out{1} : Out{};
    }
    if (what == "timescale") {
        k.put(0, g_api->world());
        k.put(8, float(std::clamp(v[0], 0.1, 5.0)));
        return Do(g_world.statics, "SetGlobalTimeDilation", k) ? Out{1} : Out{};
    }
    return {};
}

// ---- events ----
static int Attacker(const void* packet) {
    Weak w[3];
    memcpy(w, packet, sizeof w);
    int by = 0;
    for (int i : {2, 1, 0})
        if (!by) by = Who(Held(w[i]));
    return by;
}  // controller, character, weapon

static void (*oDamage)(void*, float);

static void hkDamage(void* manager, float dt) {  // hits of this frame that the game is about to deal
    if (g_host && !g_busy && At<int>(manager, off::DamageList + 8) > 0) {
        auto* lock = &At<CRITICAL_SECTION>(manager, off::DamageLock);
        EnterCriticalSection(lock);
        ++g_busy;
        const auto& list = At<Array<char>>(manager, off::DamageList);
        for (int i = 0; i < list.num; ++i) {
            char* hit = list.data + size_t(i) * off::DamageSize;
            float& amount = At<float>(hit, off::PacketDamage);
            void* c = Held(At<Weak>(hit, off::DamageTarget));
            const int who = amount > 0 && c && At<uint8_t>(c, off::CanBeDamaged) & 4 ? Who(c) : 0;
            if (!who || Body(who) != c) continue;
            const double left = g_engine.Hurt(who > 0 ? "player_hurt" : "zombie_hurt", who, Attacker(hit), amount,
                                              At<uint32_t>(hit, off::PacketBone) == uint32_t(N("head")));
            if (left <= 0)
                for (int at : {off::PacketStability, off::PacketLimb, off::PacketReaction}) At<float>(hit, at) = 0;
            amount = float(std::min(left, 1e6));
        }
        --g_busy;
        LeaveCriticalSection(lock);
    }
    oDamage(manager, dt);
}

static void Died(void* c, const uint8_t* state) {
    if (!g_host || (state[0] != 2 && state[0] != 3)) return;
    const int who = Who(c);
    if (!who) return;
    if (who < 0) {
        for (auto& z : g_undead)
            if (z.id == -who) {
                if (z.dead) return;
                z.dead = true;
            }
    } else {
        static std::map<int, Keep> last;
        Keep& k = last[who];
        if (k.get() == c) return;
        k = Keep(c);
    }
    const uint8_t* packet = state + 8;
    const int by = Attacker(packet);
    uint32_t bone;
    memcpy(&bone, packet + off::PacketBone, 4);
    static const char* const why[] = {"downed", "fall", "infection", "instakill", "damage"};
    ++g_busy;
    g_engine.Death(who > 0 ? "player_death" : "zombie_death", who, by, bone == uint32_t(N("head")),
                   why[std::min<int>(state[1], 4)]);
    --g_busy;
}

template <int I>
static void (*oEvents)(void*, void*, void*);

template <int I>
static void hkEvents(void* o, void* f, void* params) {
    if (g_host && f) {
        const uint64_t n = At<uint64_t>(f, off::ObjectName);
        static const uint64_t death = N("EventDeath"), begin = N("ReceiveBeginPlay");
        if (n == death && params)
            Died(o, static_cast<uint8_t*>(params));
        else if (n == begin && I) {
            if (const int id = Undead_(o)) {
                ++g_busy;
                g_engine.Fire("zombie_spawn", id);
                --g_busy;
            }
        }
    }
    oEvents<I>(o, f, params);
}

static void Frame() {
    if (g_busy) return;
    for (auto& f : std::exchange(g_later, {})) f();
    g_client.Tick();
    ItemFrame();
    ExtraFrame();
    if (!g_host) return;
    g_engine.Tick();
    static ULONGLONG looked;
    const ULONGLONG now = GetTickCount64();
    if (now - looked < 200) return;
    looked = now;
    std::vector<Person> all;
    g_api->clients(g_self, &all, [](void* p, const UnchainedClient* c) {
        static_cast<std::vector<Person>*>(p)->push_back({c->id, c->character, nullptr});
    });
    static std::map<int, Keep> bodies;
    if (g_fresh) {
        bodies.clear();
        g_fresh = false;
    }
    for (auto& p : all)
        if (p.character) {
            Keep& old = bodies[p.id];
            if (old.get() != p.character) {
                old = Keep(p.character);
                g_engine.Fire("player_spawn", p.id);
            }
        }
}

#include "move.inl"
static void AfterMove(void* m, float dt);
static void (*oMove)(void*, const Vec3*, float);

static void Paced() {
    static ULONGLONG last;
    const ULONGLONG now = GetTickCount64();
    if (now - last < 20) return;
    last = now;
    Frame();
}

static void hkMove(void* m, const Vec3* in, float dt) {
    BeforeMove(m);
    if (g_host && !g_busy && Mine(At<void*>(m, off::CharacterOwner))) Walks();
    if (g_wantFrame && !g_busy && Mine(At<void*>(m, off::CharacterOwner))) {
        g_client.Frame(dt);
        if (g_host) g_engine.Frame(dt);
    }
    const Vec3 none{};
    oMove(m, Frozen(m) ? &none : in, dt);
    AfterMove(m, dt);
    Paced();
}

static void Hooks() {
    auto hook = [](const off::Slot& s, void* f, void* o) {
        return g_api->hook(g_self, s.vtable, s.offset, s.expected, f, static_cast<void**>(o));
    };
    if (!hook(off::DamageTick, (void*)hkDamage, &oDamage)) g_api->log(g_self, "no hurt events");
    if (!hook(off::PlayerEvents, (void*)hkEvents<0>, &oEvents<0>) ||
        !hook(off::ZombieEvents, (void*)hkEvents<1>, &oEvents<1>))
        g_api->log(g_self, "no death events");
    if (!hook(off::ControlledCharacterMove, (void*)hkMove, &oMove)) g_api->log(g_self, "timers are coarse");
}
