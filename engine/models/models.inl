// SetPlayerModel and SetCamera for scripts: shows a MikuMikuDance model in place of our own body, following the game's
// animations, and looks at it from outside. The responder in the menu gets it too. Does nothing until a script asks.
// Included by mod.cpp, whose g_api, g_self and Base it uses.
namespace models {
using namespace rig;

static void Log(const char* fmt, ...) {
    char b[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    g_api->log(g_self, b);
}

// ---- engine calls -------------------------------------------------------------------------------
struct alignas(16) Transform {
    Quat rot;
    Vec3 pos;
    double pad;
    Vec3 scale;
    double pad2;
};

static_assert(sizeof(Transform) == 96);

template <class T>
struct Array {
    T* data;
    int num, max;
};

template <class T>
static Array<T> View(std::vector<T>& v) {
    return {v.data(), int(v.size()), int(v.size())};
}

static uint64_t Name(const char* s) {
    uint64_t n = 0;
    Fn<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&n, s, 1);
    return n;
}

static bool IsA(void* o, uint32_t cls) {
    static std::map<uint32_t, void*> cache;
    void*& c = cache[cls];
    if (!c) c = Fn<void* (*)()>(cls)();
    void* k = At<void*>(o, off::ObjectClass);
    const int depth = At<int>(c, off::ClassDepth);
    return depth <= At<int>(k, off::ClassDepth) &&
           At<void**>(k, off::ClassChain)[depth] == static_cast<char*>(c) + off::ClassChain;
}

// ---- state --------------------------------------------------------------------------------------
enum class View3 { Off, Front, Behind };
static View3 g_want = View3::Off;
static double g_distance = 260, g_turn = 20;
static std::wstring g_file;  // the model to show, empty = the game's own body

struct Body {
    void* who = nullptr;     // the character everything below belongs to
    void* source = nullptr;  // mesh whose bones we follow
    uint8_t sourceTick = 0;
    std::vector<void*> parts;   // body parts that exist right now, refreshed every frame
    std::vector<void*> hidden;  // the game's body parts we hid
    void* mesh = nullptr;
    int sections = 0;  // sections created on mesh
    std::unique_ptr<Actor> actor;
    std::wstring loaded, failed;
    double scanAt = 0;
    Keep alive;  // only in the menu
};

static Body g_mine;                 // the character we play
static std::vector<Body> g_stands;  // the responders in the menu: the home screen, the lobby and the CHARACTER page
static Body* g = &g_mine;           // the one the functions below work on
static void* g_camera;
static std::vector<void*> g_shown, g_away;  // parts shown and hidden because we look from outside
static double g_outsideAt;
static uint64_t g_jointNames[JointCount];
static double g_orbit, g_standsAt;
static View3 g_view = View3::Off;

static double Now() {
    static LARGE_INTEGER f = [] {
        LARGE_INTEGER x;
        QueryPerformanceFrequency(&x);
        return x;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) / f.QuadPart;
}

static void Forget() {  // the objects have gone or belong to another character
    g_mine = {};
    g_stands.clear();
    g_standsAt = 0;
    g_camera = nullptr;
    g_shown.clear();
    g_away.clear();
    g_outsideAt = 0;
    g_view = View3::Off;
}

// The models in the models folder of a mod: a folder each, with a .pmd in it. Scripts name one of these; we refuse
// paths.
static std::vector<std::pair<std::string, std::wstring>> List(const std::filesystem::path& mod) {
    std::vector<std::pair<std::string, std::wstring>> r;
    std::error_code e;
    for (std::filesystem::directory_iterator i(mod / L"models", e), end; !e && i != end && r.size() < 200;
         i.increment(e)) {
        std::error_code x;
        if (!i->is_directory(x)) continue;
        for (std::filesystem::directory_iterator f(i->path(), x), none; !x && f != none; f.increment(x))
            if (!_wcsicmp(f->path().extension().c_str(), L".pmd") && f->file_size(x) < 64 << 20) {
                r.push_back({U(i->path().filename().c_str()), f->path().wstring()});
                break;
            }
    }
    return r;
}

// ---- body ---------------------------------------------------------------------------------------
static Transform BoneWorld(uint64_t name) {
    Transform t;
    Virt<Transform* (*)(void*, Transform*, uint64_t, uint8_t)>(g->source, off::VtGetSocketTransform)(g->source, &t,
                                                                                                     name, 0);
    return t;
}

static void Parts(void* comp, std::vector<void*>& out, int depth = 0) {
    if (!comp || depth > 12 || out.size() > 200) return;
    // In the menu, also the gear that hangs on the responder.
    if ((g != &g_mine || At<void*>(comp, off::ObjectOuter) == g->who) && IsA(comp, off::SkinnedMeshClass))
        out.push_back(comp);
    const auto kids = At<Array<void*>>(comp, off::AttachChildren);
    for (int i = 0; i < kids.num && i < 500; ++i) Parts(kids.data[i], out, depth + 1);
}

static void OnlyOwnerSee(void* c, bool on) { Fn<void (*)(void*, bool)>(off::SetOnlyOwnerSee)(c, on); }

static uint8_t SeeFlags(void* c) {
    return At<uint8_t>(c, off::OwnerSeeFlags) & 3;
}  // 1 = hidden from the player, 2 = first-person only

static bool Seen(void* c) {
    Named k(c, "IsVisible");
    return k.run() && k.get<bool>("ReturnValue");
}

static void FindSource() {
    const auto& parts = g->parts;
    void* own = g == &g_mine ? At<void*>(g->who, off::CharacterMesh) : nullptr;
    int best = -1;
    const uint64_t thigh = Name("SK_L_Thigh"), eye = Name("SK_EyeJoint_L");
    const auto bone = Fn<int (*)(void*, uint64_t)>(off::GetBoneIndex);
    for (void* p : parts) {
        const bool body = bone(p, thigh) >= 0, face = bone(p, eye) >= 0;
        const int flags = SeeFlags(p);
        const int score =
            !body ? -1 : (flags & 2 ? 0 : 4) + (p == own ? 2 : 0) + (face ? 8 : 0) + (own || !Seen(p) ? 0 : 16);
        Log("part %p flags %d body %d face %d%s", p, flags, body, face, p == own ? " (main)" : "");
        if (score > best) {
            best = score;
            g->source = p;
        }
    }
    if (!g->source) {
        Log("no body found among %d parts", int(parts.size()));
        return;
    }
    for (int j = 0; j < JointCount; ++j) g_jointNames[j] = Name(JointName(j));
    g->sourceTick = At<uint8_t>(g->source, off::AnimTickOption);
    Log("following %p, animation option %d", g->source, g->sourceTick);
}

static bool Exists(void* c) { return std::find(g->parts.begin(), g->parts.end(), c) != g->parts.end(); }

static void Refresh() {  // the game may replace body parts, so check that each one still exists
    g->parts.clear();
    Parts(At<void*>(g->who, off::RootComponent), g->parts);
    std::erase_if(g->hidden, [](void* c) { return !Exists(c); });
    if (g->source && !Exists(g->source)) {
        g->source = nullptr;
        g->scanAt = 0;
    }
}

static void HideOwnBody(bool hide) {
    if (!hide) {
        for (void* c : g->hidden) OnlyOwnerSee(c, false);
        g->hidden.clear();
    } else
        for (void* p : g->parts)
            if (!(SeeFlags(p) & 2)) {
                OnlyOwnerSee(p, true);
                g->hidden.push_back(p);
            }
    // Hidden meshes may stop animating; the model needs the bones to keep moving.
    if (g->source && g->sourceTick <= 5) At<uint8_t>(g->source, off::AnimTickOption) = hide ? 0 : g->sourceTick;
}

static bool CreateMesh() {
    if (g->mesh) return true;
    void* cls = Fn<void* (*)()>(off::ProcMeshClass)();
    g->mesh = Fn<void* (*)(void*, void*, uint64_t, int, void*, bool, void*, void*)>(off::NewObject)(
        g->who, cls, 0, 0, nullptr, false, nullptr, nullptr);
    if (!g->mesh) return false;
    const Transform at{{}, {}, 0, {1, 1, 1}, 0};
    Fn<void (*)(void*, void*)>(off::PostCreateComponent)(g->who, g->mesh);
    Fn<void (*)(void*, void*, bool, const Transform*)>(off::FinishAddComponent)(g->who, g->mesh, false, &at);
    Fn<void (*)(void*, bool)>(off::SetOwnerNoSee)(g->mesh, true);  // out of the way of the first-person camera
    Log("mesh component %p", g->mesh);
    return true;
}

using Vecs = Array<Vec3>;

struct Vec2 {
    double x, y;
};

static void MakeSections() {
    static const uint64_t color = Name("Color");
    using LoadFn = void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*);
    void* material = Fn<LoadFn>(off::StaticLoadObject)(Fn<void* (*)()>(off::MaterialClass)(), nullptr,
                                                       L"/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial",
                                                       nullptr, 0, nullptr, true, nullptr);
    const auto create =
        Fn<void (*)(void*, int, const Vecs*, const Array<int>*, const Vecs*, const Array<Vec2>*, const void*,
                    const void*, const void*, const void*, const void*, bool)>(off::CreateSection);
    const Array<int> none{};
    const Vecs noVecs{};
    const Array<Vec2> noUv{};
    const int n = int(g->actor->model.sections.size());
    for (int i = 0; i < std::max(n, g->sections); ++i) {
        if (i >= n) {
            create(g->mesh, i, &noVecs, &none, &noVecs, &noUv, &none, &none, &none, &none, &none, false);
            continue;
        }
        auto& s = const_cast<Section&>(g->actor->model.sections[i]);
        std::vector<Vec3> p, m;
        g->actor->Skin(s, p, m);
        std::vector<Vec2> uv(p.size());
        Vecs pv = View(p), mv = View(m);
        Array<int> t = View(s.tris);
        Array<Vec2> u = View(uv);
        create(g->mesh, i, &pv, &t, &mv, &u, &none, &none, &none, &none, &none, false);
        void* mid =
            material ? Virt<void* (*)(void*, int, void*, uint64_t)>(g->mesh, off::VtCreateMid)(g->mesh, i, material, 0)
                     : nullptr;
        if (!mid) {
            if (!i) Log("no material");
            continue;
        }

        struct Info {
            uint64_t name;
            uint8_t assoc;
            int index;
        };

        struct alignas(16) Color {
            float r, g, b, a;
        };

        const auto set = Fn<void (*)(void*, const Info*, const Color*)>(off::SetMidVector);
        const Info ci{color, 2, -1};
        const Color c{s.color[0], s.color[1], s.color[2], 1};
        set(mid, &ci, &c);
    }
    g->sections = std::max(n, g->sections);
}

static bool ReadPose(Pose& p, Transform& root) {
    root = At<Transform>(At<void*>(g->who, off::RootComponent), off::ComponentToWorld);
    const Quat inv = Conj(root.rot);
    for (int j = 0; j < JointCount; ++j) {
        p[j] = Rot(inv, BoneWorld(g_jointNames[j]).pos - root.pos);
        if (!std::isfinite(p[j].x + p[j].y + p[j].z)) return false;
    }
    return Len(p[Head] - p[Foot]) > 5;
}

static void ShowModel(double dt, bool shown = true) {
    if (!shown || g_file.empty() || !g->source || g->failed == g_file) {
        if (!g->hidden.empty()) {
            HideOwnBody(false);
            if (g->mesh) OnlyOwnerSee(g->mesh, true);
            g->loaded.clear();
        }  // hidden from everyone
        return;
    }
    Pose p;
    Transform root;
    if (!ReadPose(p, root)) return;
    if (g->loaded != g_file) {
        std::string err;
        auto m = LoadPmd(g_file, TextureSampler(g_file.substr(0, g_file.rfind(L'\\'))), err);
        if (!m || !CreateMesh()) {
            Log("model failed: %s", err.c_str());
            g_api->print(g_self, (L"Could not load the model: " + std::wstring(err.begin(), err.end())).c_str());
            g->failed = g_file;
            return;
        }
        g->actor = std::make_unique<Actor>(std::move(*m), PlayerRest());
        g->actor->Update(p, root.pos, root.rot, 0);
        MakeSections();
        OnlyOwnerSee(g->mesh, false);
        HideOwnBody(true);
        g->loaded = g_file;
        Log("model shown: %d sections", int(g->actor->model.sections.size()));
        return;
    }
    HideOwnBody(true);  // also parts that appeared since
    g->actor->Update(p, root.pos, root.rot, dt);
    static std::vector<Vec3> pos, nrm;
    const Array<int> none{};
    const auto update = Fn<void (*)(void*, int, const Vecs*, const Vecs*, const void*, const void*, const void*,
                                    const void*, const void*, const void*)>(off::UpdateSection);
    for (size_t i = 0; i < g->actor->model.sections.size(); ++i) {
        g->actor->Skin(g->actor->model.sections[i], pos, nrm);
        Vecs a = View(pos), b = View(nrm);
        update(g->mesh, int(i), &a, &b, &none, &none, &none, &none, &none, &none);
    }
}

// ---- camera -------------------------------------------------------------------------------------
static void LookThrough(void* actor) {
    void* pc = At<void*>(g->who, off::PawnController);
    if (pc)
        Virt<void (*)(void*, void*, float, uint8_t, float, bool)>(pc, off::VtSetViewTarget)(pc, actor, 0, 0, 0, false);
}

// The game hides the body and weapons that others see from the player who owns them. From outside we want those, and
// not the arms made for first person.
static void AllParts(void* c, std::vector<void*>& out, int depth = 0) {
    if (!c || depth > 12 || out.size() > 500) return;
    if (IsA(c, off::PrimitiveClass)) out.push_back(c);
    const auto kids = At<Array<void*>>(c, off::AttachChildren);
    for (int i = 0; i < kids.num && i < 500; ++i) AllParts(kids.data[i], out, depth + 1);
}

static void Outside(bool on) {
    if (on && Now() < g_outsideAt) return;
    g_outsideAt = on ? Now() + 0.25 : 0;
    if (!on && g_shown.empty() && g_away.empty()) return;
    std::vector<void*> all;
    AllParts(At<void*>(g->who, off::RootComponent), all);
    const auto gone = [&](void* c) { return std::find(all.begin(), all.end(), c) == all.end(); };
    std::erase_if(g_shown, gone);
    std::erase_if(g_away, gone);
    if (!on) {
        for (void* c : g_shown) Named(c, "SetVisibility").set("bNewVisibility", false).run();
        for (void* c : g_away) OnlyOwnerSee(c, false);
        g_shown.clear();
        g_away.clear();
        return;
    }
    const auto type = [](void* c) { return At<uint8_t>(c, off::FirstPersonType); };
    std::set<void*> held{g->who};  // what is in the hands now; the rest stays hidden
    for (void* c : all)
        if (type(c) == 1 && Seen(c)) held.insert(At<void*>(c, off::ObjectOuter));
    for (void* c : all) {
        void* const outer = At<void*>(c, off::ObjectOuter);
        const bool eyeball = outer == g->who && !IsA(c, off::SkinnedMeshClass);  // a model brings its own
        const bool now = held.count(outer) && !(eyeball && !g->loaded.empty());
        const auto had = std::find(g_shown.begin(), g_shown.end(), c);
        if (type(c) == 1 && !(SeeFlags(c) & 2)) {
            OnlyOwnerSee(c, true);
            g_away.push_back(c);
        } else if (type(c) == 2 && now && !Seen(c)) {
            Named(c, "SetVisibility").set("bNewVisibility", true).run();
            if (had == g_shown.end()) g_shown.push_back(c);
        } else if (type(c) == 2 && !now && had != g_shown.end()) {
            Named(c, "SetVisibility").set("bNewVisibility", false).run();
            g_shown.erase(had);
        }
    }
}

static void* World() {
    return Fn<void* (*)(void*, void*, int)>(off::WorldFromContext)(At<void*>(Base(), off::GEngine), g->who, 1);
}

static bool MakeCamera() {  // an invisible actor to look from
    if (g_camera) return true;
    void* world = World();
    if (!world) return false;
    alignas(16) char params[0x200]{};
    Fn<void* (*)(void*)>(off::SpawnParamsCtor)(params);
    params[0x30] = 1;
    params[0x32] |= 4;
    const Transform t{
        {}, At<Transform>(At<void*>(g->who, off::RootComponent), off::ComponentToWorld).pos, 0, {1, 1, 1}, 0};
    g_camera = Fn<void* (*)(void*, void*, const Transform*, void*)>(off::SpawnActor)(
        world, Fn<void* (*)()>(off::MeshActorClass)(), &t, params);
    if (!g_camera) return false;
    if (void* m = At<void*>(g_camera, off::MeshComponent)) Virt<void (*)(void*, int)>(m, off::VtSetMobility)(m, 2);
    Fn<void (*)(void*, const Transform*, bool, void*, uint8_t)>(off::FinishSpawning)(g_camera, &t, false, nullptr, 1);
    return true;
}

static void MoveCamera(double dt) {
    const View3 want = g_want;
    void* pc = At<void*>(g->who, off::PawnController);
    if (!pc || (want != View3::Off && !MakeCamera())) return;
    const Transform root = At<Transform>(At<void*>(g->who, off::RootComponent), off::ComponentToWorld);
    constexpr double deg = 3.14159265358979 / 180;
    if (want != View3::Off) {
        double yaw, pitch;
        if (want == View3::Front) {
            if (g_view != View3::Front) g_orbit = 0;
            g_orbit += g_turn * dt;
            const Vec3 f = Rot(root.rot, {1, 0, 0});
            yaw = std::atan2(f.y, f.x) / deg + 180 + g_orbit;
            pitch = -5;
        } else {
            const Vec3 r = At<Vec3>(pc, off::ControlRotation);
            pitch = r.x;
            yaw = r.y;
        }
        const Vec3 dir{std::cos(pitch * deg) * std::cos(yaw * deg), std::cos(pitch * deg) * std::sin(yaw * deg),
                       std::sin(pitch * deg)};
        const Vec3 eye = root.pos + Vec3{0, 0, want == View3::Front ? 5. : 60.};
        Vec3 at = eye - dir * g_distance;
        // Stay on this side of walls.
        alignas(16) char hit[0x200]{};
        Array<void*> ignore{&g->who, 1, 1};
        const float red[4]{1, 0, 0, 1};
        if (Fn<bool (*)(void*, const Vec3*, const Vec3*, uint8_t, bool, const Array<void*>*, int, void*, bool,
                        const float*, const float*, float)>(off::LineTrace)(g->who, &eye, &at, 0, false, &ignore, 0,
                                                                            hit, true, red, red, 0.f)) {
            const float time = At<float>(hit, 4);
            if (time > 0 && time <= 1) at = eye - dir * std::max(30.0, g_distance * time - 12);
        }
        const Vec3 rot{pitch, yaw, 0};
        Virt<bool (*)(void*, const Vec3*, const Vec3*, bool, bool)>(g_camera, off::VtTeleportTo)(g_camera, &at, &rot,
                                                                                                 false, true);
    }
    if (want != g_view) {
        if (want == View3::Off || g_view == View3::Off) LookThrough(want == View3::Off ? g->who : g_camera);
        g_view = want;
    }
}

// ---- the menu -----------------------------------------------------------------------------------
static void Stand(void* o) {
    if (!At<void*>(o, off::RootComponent) ||
        std::any_of(g_stands.begin(), g_stands.end(), [&](Body& b) { return b.who == o; }))
        return;
    g_stands.emplace_back();
    g_stands.back().who = o;
    g_stands.back().alive = Keep(o);
}

// The game lists the actors of a class quickly, but wants one of the same world to start from. We look for that one
// among all objects, which takes a few milliseconds.
static void FindStands() {
    static double next;
    static const uint64_t level = N("PersistentLevel");
    void* const cls = reflect::ClassBy("KCosmeticsDummy");
    if (!cls) return;
    if (g_stands.empty()) {
        if (Now() < next) return;
        next = Now() + 2;
        for (int i = 0, n = At<int>(Base(), off::ObjectCount); i < n && g_stands.empty(); ++i) {
            char* item = Item(i);
            void* o = item ? At<void*>(item, 0) : nullptr;
            if (!o || At<int>(item, 8) & off::ObjectDead || Template(o)) continue;
            void* in = At<void*>(o, off::ObjectOuter);
            if (in && At<uint64_t>(in, off::ObjectName) == level &&
                reflect::ChildOf(At<void*>(o, off::ObjectClass), cls))
                Stand(o);
        }
        if (g_stands.empty()) return;
    }
    void* const lib = Library(L"/Script/Engine.Default__GameplayStatics");
    if (!lib) return;
    Named k(lib, "GetAllActorsOfClass");
    k.set("WorldContextObject", g_stands[0].who).set("ActorClass", cls);
    if (!k.run()) return;
    const auto l = k.get<Array<void*>>("OutActors");
    for (int i = 0; i < l.num; ++i)
        if (l.data[i]) Stand(l.data[i]);
    reflect::Drop(l.data);
}

// Every frame at the title screen.
static void Menu(double dt) {
    if (g_file.empty() && g_stands.empty()) return;
    std::erase_if(g_stands, [](Body& b) { return !b.alive.get(); });
    if (!g_file.empty() && Now() >= g_standsAt) {
        g_standsAt = Now() + 0.1;
        FindStands();
    }
    for (Body& b : g_stands) {
        if (g_file.empty() && b.hidden.empty()) continue;
        g = &b;
        Refresh();
        const bool shown =
            !(At<uint8_t>(b.who, off::ActorHidden) & 0x80) && std::any_of(b.parts.begin(), b.parts.end(), Seen);
        if (shown && !b.source && Now() >= b.scanAt) {
            b.scanAt = Now() + 2;
            FindSource();
        }
        ShowModel(dt, shown);
    }
    g = &g_mine;
}

// ---- every frame, after the player moved --------------------------------------------------------
static void Frame(void* c, double dt) {
    void *who, *move;
    if ((g_want == View3::Off && g_view == View3::Off) || !g_api->player(&who, &move) || move != c)
        return;  // nothing to see in first person, so nothing to do
    if (who != g->who) {
        Forget();
        g->who = who;
    }
    Refresh();
    if (!g->source && Now() >= g->scanAt) {
        g->scanAt = Now() + 2;
        FindSource();
    }
    Outside(g_want != View3::Off);
    ShowModel(dt);
    MoveCamera(dt);
}

static void Reset() {  // back to normal at once
    void *who, *move;
    g_want = View3::Off;
    g_file.clear();
    Menu(0);
    if (!g->who) return;
    if (g_api->player(&who, &move) && who == g->who) {
        if (g_view != View3::Off) LookThrough(g->who);
        g_view = View3::Off;
        Outside(false);
        Refresh();
        if (!g->hidden.empty()) HideOwnBody(false);
        if (g->mesh) OnlyOwnerSee(g->mesh, true);
        g->loaded.clear();
    } else
        Forget();
}

static bool Show(const std::filesystem::path& mod, const std::string& name) {
    if (name.empty()) {
        g_file.clear();
        return true;
    }
    static const bool ready = [] {
        static ULONG_PTR token;
        Gdiplus::GdiplusStartupInput in;
        return Gdiplus::GdiplusStartup(&token, &in, nullptr) == Gdiplus::Ok;
    }();
    (void)ready;
    for (auto& [n, file] : List(mod))
        if (n == name) {
            g_file = file;
            g->failed.clear();
            for (Body& b : g_stands) b.failed.clear();
            return true;
        }
    return false;
}

static void Camera(const std::string& where, double distance, double turn) {
    g_want = where == "front" ? View3::Front : where == "behind" ? View3::Behind : View3::Off;
    g_distance = std::clamp(distance, 50.0, 2000.0);
    g_turn = std::clamp(turn, -360.0, 360.0);
}
}  // namespace models
