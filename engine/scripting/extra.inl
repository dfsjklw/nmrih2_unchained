// Lines through the world, effects, sounds, keys, what flies through the air, and steering zombies. We call the game's
// functions by the names of their parameters, which we read from the game, so this file works with any layout.
#pragma warning(suppress : 4324)  // padding

// The game ends itself when we ask for a function that an object lacks, so look first.
static void* Function(void* o, const char* name) {
    const uint64_t n = N(name);
    for (void* c = o ? At<void*>(o, off::ObjectClass) : nullptr; c; c = At<void*>(c, off::StructSuper))
        for (void* f = At<void*>(c, off::StructChildren); f; f = At<void*>(f, 0x28))
            if (At<uint64_t>(f, off::ObjectName) == n) return f;
    return nullptr;
}

struct Named {
    alignas(16) uint8_t b[0x800]{};
    void *o, *fn = nullptr;
    bool ok = false;

    Named(void* on, const char* f) : o(on) {
        fn = Function(o, f);
        ok = fn && At<int>(fn, off::StructSize) >= 0 && At<int>(fn, off::StructSize) <= int(sizeof b);
    }

    static int Of(void* type, uint64_t name) {
        for (void* f = At<void*>(type, off::StructProperties); f; f = At<void*>(f, off::PropertyNext))
            if (At<uint64_t>(f, off::PropertyName) == name) return At<int>(f, off::PropertyOffset);
        return -1;
    }

    int at(const char* p) const { return ok ? Of(fn, N(p)) : -1; }

    template <class T>
    Named& set(const char* p, const T& v) {
        const int i = at(p);
        if (i < 0 || size_t(i) + sizeof v > sizeof b)
            ok = false;
        else
            memcpy(b + i, &v, sizeof v);
        return *this;
    }

    template <class T>
    T get(const char* p, T none = {}) const {
        const int i = at(p);
        if (i < 0) return none;
        T v;
        memcpy(&v, b + i, sizeof v);
        return v;
    }

    std::string names() const {
        std::string r;
        for (void* f = fn ? At<void*>(fn, off::StructProperties) : nullptr; f; f = At<void*>(f, off::PropertyNext))
            r += " " + NameText(At<uint64_t>(f, off::PropertyName));
        return r;
    }

    bool run() {
        if (!ok && o) {
            static std::set<uint64_t> said;
            const uint64_t n = fn ? At<uint64_t>(fn, off::ObjectName) : 0;
            if (said.insert(n).second)
                g_api->log(g_self, (fn ? "the game takes other values for " + NameText(n) + ":" + names()
                                       : std::string("the game has no such function"))
                                       .c_str());
        }
        if (ok) Virt<void (*)(void*, void*, void*)>(o, off::VtProcessEvent)(o, fn, b);
        return ok;
    }
};

static int Field(void* o, const char* name) {
    for (void* c = o ? At<void*>(o, off::ObjectClass) : nullptr; c; c = At<void*>(c, off::StructSuper))
        if (const int i = Named::Of(c, N(name)); i >= 0) return i;
    return -1;
}

static void* Library(const wchar_t* path) {
    static std::map<std::wstring, Keep> known;
    Keep& k = known[path];
    if (void* o = k.get()) return o;
    k = Keep(LoadAny(path));
    return k.get();
}

static void* Me() {
    void *c, *m;
    return g_api->player(&c, &m) ? c : nullptr;
}

static void* Asset(const std::string& path) {
    static std::map<std::string, Keep> known;
    if (known.size() > 4000) known.clear();
    if (!path.starts_with("/Game/") || path.find("..") != path.npos) return nullptr;
    Keep& k = known[path];
    if (void* o = k.get()) return o;
    const size_t s = path.rfind('/');
    k = Keep(LoadAny(W(path.find('.', s) == path.npos ? path + "." + path.substr(s + 1) : path).c_str()));
    return k.get();
}

static Out Trace(const Vec3& a,
                 const Vec3& b) {  // share of the way, where, which way the surface faces, and who is there
    void* me = g_api->world();
    if (!me) return {};
    alignas(16) char hit[0x200]{};
    Array<void*> none{};
    const float c[4]{1, 0, 0, 1};
    const bool r =
        Fn<bool (*)(void*, const Vec3*, const Vec3*, uint8_t, bool, const Array<void*>*, int, void*, bool, const float*,
                    const float*, float)>(off::LineTrace)(me, &a, &b, 0, false, &none, 0, hit, true, c, c, 0.f);
    if (!r) return {1, b.x, b.y, b.z, 0, 0, 1};
    Named k(Library(L"/Script/Engine.Default__GameplayStatics"), "BreakHitResult");
    const int h = k.at("Hit");
    if (h < 0 || h + 0xe8 > int(sizeof k.b)) return {};
    memcpy(k.b + h, hit, 0xe8);
    if (!k.run()) return {};
    const Vec3 p = k.get<Vec3>("ImpactPoint"), n = k.get<Vec3>("ImpactNormal");
    return {k.get<float>("Time"), p.x, p.y, p.z, n.x, n.y, n.z};
}

static bool Effects() {
    return std::count_if(g_boxes.begin(), g_boxes.end(), [](Keep& k) { return k.get() != nullptr; }) < 2000 &&
           g_boxes.size() < 100000;
}

static std::map<int, Vec3> g_walks;  // zombies on their way, and where to

static Out Extra(int who, const std::string& what, const double* v, const std::string& text) {
    const Vec3 at{v[0], v[1], v[2]};
    if (what == "trace") {
        Vec3 to;
        if (sscanf_s(text.c_str(), "%lf %lf %lf", &to.x, &to.y, &to.z) < 3) return {};
        return Trace(at, to);
    }
    if (what == "effect") {
        char path[200];
        double size = 1, yaw = 0;
        if (sscanf_s(text.c_str(), "%lf %lf %199s", &size, &yaw, path, 200) < 3 || !(size > 0 && size < 100) ||
            !Effects())
            return {};
        void* fx = Asset(path);
        if (!fx) return {};
        Named k(Library(L"/Script/Niagara.Default__NiagaraFunctionLibrary"), "SpawnSystemAtLocation");
        k.set("WorldContextObject", g_api->world())
            .set("SystemTemplate", fx)
            .set("Location", at)
            .set("Rotation", Vec3{0, yaw, 0})
            .set("Scale", Vec3{size, size, size})
            .set("bAutoDestroy", true)
            .set("bAutoActivate", true);
        if (!k.run()) return {};
        void* made = k.get<void*>("ReturnValue");
        if (!made) return {};
        g_boxes.push_back(Keep(made));
        return {double(g_boxes.size())};
    }
    if (what == "sound") {  // the game's own sound events, at a place or on the player here
        void* e = Asset(text);
        void* lib = Library(L"/Script/AkAudio.Default__AkGameplayStatics");
        if (!e || !lib) return {};
        void* me = g_api->world();
        const bool own = !v[0] && !v[1] && !v[2];
        if (!me || (own && !Me())) return {};
        const Vec3 here = At<Vec3>(At<void*>(me, off::RootComponent), off::ComponentLocation);
        Named k(lib, "PostEventAtLocation");
        k.set("AkEvent", e).set("Location", own ? here : at).set("WorldContextObject", me);
        return k.run() ? Out{1} : Out{};
    }
    if (what ==
        "key") {  // held down, as far as the game itself hears of it: false while somebody types or is in a menu
        void* me = Me();
        void* pc = me ? At<void*>(me, off::PawnController) : nullptr;
        if (!pc || text.empty() || text.size() > 30) return {};
        Named k(pc, "IsInputKeyDown");
        k.set("Key", Limited(text));
        return {k.run() && k.get<bool>("ReturnValue") ? 1. : 0.};
    }
    if (what ==
        "fade") {  // the whole screen in one colour, from one strength to another: works for players who joined too
        void* me = who > 0 && g_host ? Find(who).character : Me();
        void* pc = me ? At<void*>(me, off::PawnController) : nullptr;
        unsigned rgb = 0;
        if (!pc || sscanf_s(text.c_str(), "%x", &rgb) < 1) return {};

        struct {
            double a, b;
        } alpha{std::clamp(v[0], 0., 1.), std::clamp(v[1], 0., 1.)};

        Named k(pc, "ClientSetCameraFade");
        k.set("bEnableFading", v[2] > 0)
            .set("FadeColor", 0xff000000u | (rgb & 0xffffff))
            .set("FadeAlpha", alpha)
            .set("FadeTime", float(std::clamp(v[2], 0., 60.)))
            .set("bHoldWhenFinished", v[1] > 0);
        return k.run() ? Out{1} : Out{};
    }
    if (what == "unbox") {
        const size_t n = size_t(v[0]) - 1;
        void* o = n < g_boxes.size() ? g_boxes[n].get() : nullptr;
        if (Named k(o, "K2_DestroyActor"); k.fn) return k.run() ? Out{1} : Out{};
        Named k(o, "K2_DestroyComponent");
        k.set("Object", o);
        return o && k.run() ? Out{1} : Out{};
    }
    if (what == "boxalive" || what == "boxat" || what == "boxmove" || what == "boxturn" || what == "boxghost") {
        const size_t n = size_t(who) - 1;
        void* o = n < g_boxes.size() ? g_boxes[n].get() : nullptr;
        if (!o) return {};
        if (what == "boxalive") return {1};
        void* root = Function(o, "K2_GetActorLocation") ? At<void*>(o, off::RootComponent) : nullptr;
        if (!root) return {};
        if (what == "boxat") {
            const Vec3 p = At<Vec3>(root, off::ComponentLocation);
            return {p.x, p.y, p.z};
        }
        if (what == "boxmove") return MoveThing(o, at) ? Out{1} : Out{};
        if (what == "boxghost") {
            Named k(o, "SetActorEnableCollision");
            k.set("bNewActorEnableCollision", v[0] == 0);
            return k.run() ? Out{1} : Out{};
        }
        Named k(o, "K2_SetActorRotation");
        k.set("NewRotation", at).set("bTeleportPhysics", true);
        return k.run() ? Out{1} : Out{};
    }
    if (!g_host) return {};
    if (what == "thrown") {  // grenades and bottles in the air. Looks through everything there is, so ask only after
                             // somebody threw something
        static const uint64_t kinds[] = {N("BP_PRJ_Grenade_M67_C"), N("BP_PRJ_Molotov_C"), N("BP_PRJ_Pipebomb_C"),
                                         N("BP_PRJ_Dynamite_C"), N("BP_PRJ_Bottle_C")};
        Out r;
        for (int i = 0, n = At<int>(Base(), off::ObjectCount); i < n; ++i) {
            char* item = Item(i);
            void* o = item ? At<void*>(item, 0) : nullptr;
            if (!o || At<int>(item, 8) & off::ObjectDead) continue;
            const uint64_t c = ClassName(o);
            const auto kind = std::find(std::begin(kinds), std::end(kinds), c);
            if (kind == std::end(kinds) || Template(o) || !At<void*>(o, off::RootComponent)) continue;
            size_t id = 0;
            while (id < g_boxes.size() && !(g_boxes[id].o == o && g_boxes[id].get())) ++id;
            if (id == g_boxes.size()) {
                if (!Effects()) return r;
                g_boxes.push_back(Keep(o));
            }
            r.push_back(double(id + 1));
            r.push_back(double(kind - kinds));
            r.push_back(Who(o));
        }
        return r;
    }
    void* c = who ? Body(who) : nullptr;
    if (!c) return {};
    void* move = At<void*>(c, off::CharacterMovement);
    if (what == "walk") {
        if (who > 0) return {};
        if (at.x || at.y || at.z)
            g_walks[who] = at;
        else
            g_walks.erase(who);
        return {1};
    }
    if (what == "face") {
        Named k(c, "K2_SetActorRotation");
        k.set("NewRotation", Vec3{0, v[0], 0}).set("bTeleportPhysics", true);
        return k.run() ? Out{1} : Out{};
    }
    if (what == "speed") {
        const int i = who < 0 && move ? Field(move, "MaxWalkSpeed") : -1;
        if (i < 0) return {};
        At<float>(move, i) = float(std::clamp(v[0], 0., 2000.));
        return {1};
    }
    if (what == "mind") {  // whether a zombie thinks for itself
        void* pc = who < 0 ? At<void*>(c, off::PawnController) : nullptr;
        const int i = Field(pc, "BrainComponent");
        void* brain = i >= 0 ? At<void*>(pc, i) : nullptr;
        if (!brain) return {};
        std::wstring why = L"script";
        Named k(brain, v[0] ? "RestartLogic" : "StopLogic");
        if (!v[0]) k.set("Reason", FString{why.data(), int(why.size()) + 1, int(why.size()) + 1});
        return k.run() ? Out{1} : Out{};
    }
    return {};
}

static bool IsExtra(const std::string& w) {
    static const std::set<std::string> all{"trace",    "effect", "sound",   "key",     "fade",     "unbox",
                                           "boxalive", "boxat",  "boxmove", "boxturn", "boxghost", "thrown",
                                           "walk",     "face",   "speed",   "mind"};
    return all.count(w) != 0;
}

// ---- shots, and messages from server scripts to client scripts ----
static std::vector<int> g_shots;
static std::vector<std::string> g_mail;
static const std::string kMail = "\x01UC\x01";
// What starts with this is for our own part of the scripts, see screen.inl and more.inl.
static constexpr char kOwn = '\x02';
static std::set<int> g_ready;                               // players whose scripts we can write to
static std::vector<std::pair<int, std::string>> g_answers;  // of the client scripts here, to the server's
static void (*oShot)(void*, void*, void*, void*);

static int Shooter(void* o) {
    if (const int w = Who(o); w > 0) return w;
    for (auto* n : {"PrimaryPC", "SourceActor", "MasterPC"})
        if (const int i = Field(o, n); i >= 0)
            if (const int w = Who(At<void*>(o, i)); w > 0) return w;
    return 0;
}

static void hkShot(void* self, void* a, void* b, void* c) {
    if (g_host && g_shots.size() < 100)
        if (const int w = Shooter(self); w > 0 && std::find(g_shots.begin(), g_shots.end(), w) == g_shots.end())
            g_shots.push_back(w);
    oShot(self, a, b, c);
}

static void Mail(
    int id, const std::string& text) {  // the host's own scripts get it directly, the others hidden in a line of chat
    for (auto& c : g_engine.host.clients())
        if (!id || c.id == id) {
            if (c.host) {
                if (g_mail.size() < 1000 && !text.empty()) g_mail.push_back(text);
            } else
                g_api->tell(g_self, c.id, W(kMail + text).c_str());
        }
}

static void (*oChatEvents)(void*, void*, void*);

static void hkChatEvents(void* o, void* f, void* params) {
    static const uint64_t name = N("ClientReceiveMessage");
    if (f && params && At<uint64_t>(f, off::ObjectName) == name && g_api->joined() &&
        !At<void*>(params, 0)) {  // from the server
        if (void* lib = Library(L"/Script/Engine.Default__KismetTextLibrary")) {
            Block k;
            memcpy(k.b, static_cast<char*>(params) + 8, 16);
            if (Do(lib, "Conv_TextToString", k)) {
                const FString s = k.get<FString>(0x10);
                if (s.data) {
                    const std::string t = U(s.data);
                    Fn<void (*)(void*)>(off::Free)(s.data);
                    if (t.starts_with(kMail)) {
                        if (g_mail.size() < 1000 && t.size() > kMail.size()) g_mail.push_back(t.substr(kMail.size()));
                        return;
                    }
                    if (const std::wstring l = W(t); l.starts_with(bridge::kNotice)) {
                        g_api->print(g_self, l.c_str() + wcslen(bridge::kNotice));
                        return;
                    }
                }
            }
        }
    }
    oChatEvents(o, f, params);
}

// From a client script to those of the server. A line of chat hides it on the way. The server drops what a changed game
// sends above a generous rate.
static bool Answer(const std::string& text) {
    if (!g_host) return g_api->joined() && g_api->say(g_self, W(kMail + text).c_str());
    if (g_answers.size() < 1000) g_answers.push_back({1, text});
    return true;
}

static void Answered(int id, const std::string& text) {
    static std::map<int, std::pair<ULONGLONG, int>> rate;
    auto& [second, n] = rate[id];
    if (const ULONGLONG now = GetTickCount64() / 1000; now != second) second = now, n = 0;
    if (++n > 100) return;
    if (text[0] != kOwn) {
        g_engine.Fire("client_message", id, text);
    } else if (text.substr(1) == "hello") {
        if (g_ready.insert(id).second) g_engine.Fire("player_ready", id);
    } else
        g_engine.Fire("screen", id, text.substr(1));
}

static void Walks() {
    for (auto w = g_walks.begin(); w != g_walks.end();) {
        void* c = g_host ? Body(w->first) : nullptr;
        if (!c) {
            w = g_walks.erase(w);
            continue;
        }
        Named k(c, "AddMovementInput");
        k.set("WorldDirection", w->second).set("ScaleValue", 1.f).set("bForce", true);
        k.run();
        ++w;
    }
}  // before every step of characters: the general tick comes too rarely

static void ExtraFrame() {
    for (int w : std::exchange(g_shots, {})) g_engine.Fire("player_shoot", w);
    for (auto& m : std::exchange(g_mail, {}))
        if (m[0] == kOwn)
            g_client.Fire("screen", 0, m.substr(1));
        else
            g_client.Fire("message", 0, m);
    for (auto& [id, m] : std::exchange(g_answers, {})) Answered(id, m);
}

static void ExtraHooks() {
    auto hook = [](const off::Slot& s, void* f, void* o) {
        return g_api->hook(g_self, s.vtable, s.offset, s.expected, f, static_cast<void**>(o));
    };
    if (!hook(off::WeaponTrace, (void*)hkShot, &oShot)) g_api->log(g_self, "no shot events");
    if (!hook(off::ChatEvents, (void*)hkChatEvents, &oChatEvents)) g_api->log(g_self, "no messages");
}
