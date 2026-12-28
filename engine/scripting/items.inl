// Things lying in the world, what players carry, and the item wheel. The game's own pickups and inventory do the work;
// scripts only steer them.
struct Thing {
    Keep ref;
    int id;
    bool hidden;
    Vec3 at;
};

static std::vector<Thing> g_things;
static int g_nextThing = 1;
static bool g_giving;
static void* g_newest;

struct Fresh {
    int id;
    ULONGLONG until, fall;
};

static std::vector<Fresh> g_fresh_;  // new ones: the game notes who dropped them a moment later

struct Style {
    int side;
    std::string item;
    std::wstring name, text, icon, model;
    std::string hold;
    double kg;
    Keep desc, action;
    uint8_t old[0x20]{};
    void* oldIcon = nullptr;
    int oldWeight = 0, tries = 0;
    bool on = false;
};  // an item dressed up as something else

static std::vector<Style> g_styles;

static void* LoadAsset(uint32_t cls, const std::wstring& path) {
    return path.starts_with(L"/Game/") || path.starts_with(L"/Engine/")
               ? Fn<void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*)>(
                     off::StaticLoadObject)(Fn<void* (*)()>(cls)(), nullptr, path.c_str(), nullptr, 0, nullptr, true,
                                            nullptr)
               : nullptr;
}

static void* ObjectClass() {
    return static_cast<char*>(At<void**>(Fn<void* (*)()>(off::MaterialClass)(), off::ClassChain)[0]) - off::ClassChain;
}

static void* LoadAny(const wchar_t* path) {
    return Fn<void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*)>(
        off::StaticLoadObject)(ObjectClass(), nullptr, path, nullptr, 0, nullptr, true, nullptr);
}

static bool IsPickup(void* o) {
    return o &&
           (*static_cast<void**>(o) == Base() + off::PickupEvents.vtable ||
            *static_cast<void**>(o) == Base() + off::BonyPickupEvents.vtable) &&
           !Template(o);
}

static Thing* Find_(int id) {
    for (auto& t : g_things)
        if (t.id == id) return t.ref.get() ? &t : nullptr;
    return nullptr;
}

static int Track(void* o) {
    if (!IsPickup(o)) return 0;
    for (auto& t : g_things)
        if (t.ref.o == o && t.ref.get()) return t.id;
    Keep k(o);
    if (!k.index) return 0;
    if (g_things.size() % 256 == 255) std::erase_if(g_things, [](auto& t) { return !t.ref.get(); });
    g_things.push_back({k, g_nextThing++, false});
    return g_things.back().id;
}

static std::string DescName(void* d) {
    std::string n = d ? NameText(At<uint64_t>(d, off::ObjectName)) : "";
    return n.starts_with("ID_") ? n.substr(3) : n;
}

static std::string DescTitle(void* d) {
    static void* lib = nullptr;
    if (!d || !(lib = LoadAny(L"/Script/Engine.Default__KismetTextLibrary"))) return {};
    Block k;
    memcpy(k.b, static_cast<char*>(d) + off::DescName, 16);
    if (!Do(lib, "Conv_TextToString", k)) return {};
    const FString s = k.get<FString>(0x10);
    if (!s.data) return {};
    const std::string r = U(s.data);
    Fn<void (*)(void*)>(off::Free)(s.data);
    return r;
}

static void* EngineMemory(size_t bytes) {  // the game frees this itself one day, so it has to come from its own
                                           // allocator: the text it returns does
    void* lib = LoadAny(L"/Script/Engine.Default__KismetStringLibrary");
    std::wstring a(bytes / 2 + 8, L'x'), b = L"x";
    Block k;
    k.put(0, FString{a.data(), int(a.size()) + 1, int(a.size()) + 1});
    k.put(0x10, FString{b.data(), 2, 2});
    if (!lib || !Do(lib, "Concat_StrStr", k)) return nullptr;
    const FString s = k.get<FString>(0x20);
    if (s.data) memset(s.data, 0, bytes);
    return s.data;
}

static void AddWay(
    void* o, void* action) {  // a second thing to do with a pickup; the function for picking it up answers this too
    void* use = At<void*>(o, off::PickupInteract);
    if (!use || !action) return;
    auto& ways = At<Array<void*>>(use, off::InteractWays);
    if (ways.num < 1 || ways.num > 8 || !ways.data) return;
    for (int i = 0; i < ways.num; ++i)
        if (!ways.data[i] || At<void*>(ways.data[i], off::InteractWayAction) == action) return;
    if (At<uint8_t>(action, off::ActionKind) == 2 && !(At<uint32_t>(use, off::InteractKinds) & 4)) {
        At<uint32_t>(use, off::InteractKinds) |= 4;
        At<float>(use, off::InteractKinds + 4) = 0.5f;
    }
    void* way = Fn<void* (*)(void*, void*, uint64_t, int, void*, bool, void*, void*)>(off::NewObject)(
        use, At<void*>(ways.data[0], off::ObjectClass), 0, 0, nullptr, false, nullptr, nullptr);
    if (!way) return;
    At<void*>(way, off::InteractWayAction) = action;
    At<uint8_t>(way, off::InteractWayAction + 8) = 1;
    if (ways.num >= ways.max) {
        void** list = static_cast<void**>(EngineMemory(size_t(ways.num + 4) * 8));
        if (!list) return;
        memcpy(list, ways.data, size_t(ways.num) * 8);
        Fn<void (*)(void*)>(off::Free)(std::exchange(ways.data, list));
        ways.max = ways.num + 4;
    }
    ways.data[ways.num++] = way;
}

static void Dress(void* o) {
    for (auto& s : g_styles)
        if (s.on && s.desc.get() == At<void*>(o, off::PickupDescriptor)) {
            AddWay(o, s.action.get());
            if (g_host && !s.name.empty()) {
                Block k;
                memcpy(k.b, static_cast<char*>(s.desc.o) + off::DescName, 16);
                Do(At<void*>(o, off::PickupName), "SetLocalizedName", k);
            }
        }
    if (*static_cast<void**>(o) != Base() + off::PickupEvents.vtable) return;
    for (auto& s : g_styles)
        if (s.on && !s.model.empty() && s.desc.get() == At<void*>(o, off::PickupDescriptor))
            if (void* m = LoadAsset(off::StaticMeshClass, s.model)) {
                Block k;
                k.put(0, m);
                Do(At<void*>(o, off::PickupMesh), "SetStaticMesh", k);
            }
}

static void Undress(int side) {
    std::erase_if(g_styles, [&](Style& s) {
        if (s.side != side) return false;
        if (void* d = s.on ? s.desc.get() : nullptr) {
            memcpy(static_cast<char*>(d) + off::DescName, s.old, sizeof s.old);
            At<void*>(d, off::DescIcon) = s.oldIcon;
            At<int>(d, off::DescWeight) = s.oldWeight;
        }
        return true;
    });
}

static void Restyle() {  // the items load a while after the map
    static ULONGLONG next;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    bool any = false;
    for (auto& s : g_styles) any |= !s.on && s.tries < 40;
    if (!any) return;
    next = now + 500;
    const uint64_t cls = N("KItemDescriptor"), act = N("KInteractAction");
    std::vector<void*> lying;
    for (auto& s : g_styles)
        if (!s.on) ++s.tries;
    for (int i = 0, n = At<int>(Base(), off::ObjectCount); i < n; ++i) {
        char* item = Item(i);
        void* o = item ? At<void*>(item, 0) : nullptr;
        if (!o || At<int>(item, 8) & off::ObjectDead) continue;
        if (IsPickup(o)) {
            lying.push_back(o);
            continue;
        }
        if (Template(o)) continue;
        const uint64_t c = ClassName(o);
        if (c == act) {
            for (auto& s : g_styles)
                if (!s.hold.empty() && !s.action.o &&
                    At<uint64_t>(o, off::ObjectName) == N(("Interact_" + s.hold).c_str()))
                    s.action = Keep(o);
            continue;
        }
        if (c != cls) continue;
        for (auto& s : g_styles)
            if (!s.on && At<uint64_t>(o, off::ObjectName) == N(("ID_" + s.item).c_str())) {
                char* d = static_cast<char*>(o);
                s.desc = Keep(o);
                s.on = true;
                memcpy(s.old, d + off::DescName, sizeof s.old);
                s.oldIcon = At<void*>(o, off::DescIcon);
                s.oldWeight = At<int>(o, off::DescWeight);
                void* lib = LoadAny(L"/Script/Engine.Default__KismetTextLibrary");
                int at = off::DescName;
                for (auto* t : {&s.name, &s.text}) {
                    if (!t->empty() && lib) {
                        Block k;
                        k.put(0, FString{t->data(), int(t->size()) + 1, int(t->size()) + 1});
                        if (Do(lib, "Conv_StringToText", k)) memcpy(d + at, k.b + 0x10, 16);
                    }
                    at += 0x10;
                }
                if (!s.icon.empty())
                    if (void* t = LoadAny(s.icon.c_str())) At<void*>(o, off::DescIcon) = t;
                if (s.kg >= 0) At<int>(o, off::DescWeight) = int(s.kg * 1000);
                g_api->log(g_self, (s.item + " is now " + U(s.name.c_str())).c_str());
            }
    }
    for (void* o : lying) Dress(o);
}

static void Define(int side, const std::string& item, const std::string& name, const std::string& text,
                   const std::string& icon, const std::string& model, const std::string& hold, double kg) {
    if (g_styles.size() < 200 && (icon.empty() || icon.starts_with("/Game/")))
        g_styles.push_back({side, item, W(name), W(text), W(icon), W(model), hold, std::min(kg, 1000.0), {}, {}});
}

static void* Bag(int who) {
    void* c = Find(who).character;
    return c ? Get<void*>(c, "GetInventoryComponent") : nullptr;
}

static std::vector<std::string> Carried(int who) {
    std::vector<std::string> r;
    void* bag = Bag(who);
    const int n = bag ? Get<int>(bag, "GetNumWeightedBackpackEntries") : 0;
    for (int i = 0; i < n && i < 100; ++i) {
        Block k;
        k.put(0, i);
        r.push_back(Do(bag, "GetWeightedBackpackEntryDescriptor", k) ? DescName(k.get<void*>(8)) : "");
    }
    return r;
}

static void* DescOf(const std::string& name) {  // the game's description of an item, by its name
    static std::map<std::string, Keep> known;
    if (auto i = known.find(name); i != known.end())
        if (void* o = i->second.get()) return o;
    const uint64_t cls = N("KItemDescriptor"), id = N(("ID_" + name).c_str());
    void* found = nullptr;
    for (int i = 0, n = At<int>(Base(), off::ObjectCount); i < n && !found; ++i) {
        char* item = Item(i);
        void* o = item ? At<void*>(item, 0) : nullptr;
        if (o && !(At<int>(item, 8) & off::ObjectDead) && At<uint64_t>(o, off::ObjectName) == id &&
            ClassName(o) == cls && !Template(o))
            found = o;
    }
    if (found) known[name] = Keep(found);
    return found;
}

// "Type:ID_Name" as scripts know it: Name
static std::string Plain(const std::string& item) {
    const std::string n = item.substr(item.find(':') + 1);
    return n.starts_with("ID_") ? n.substr(3) : n;
}

// An item by its title, what players read on the screen. Only the one that fits.
static std::string Titled(const std::string& want) {
    static const uint64_t cls = N("KItemDescriptor");
    std::set<std::string> fit;
    for (int i = 0, all = At<int>(Base(), off::ObjectCount); i < all; ++i) {
        char* entry = Item(i);
        void* o = entry ? At<void*>(entry, 0) : nullptr;
        if (!o || At<int>(entry, 8) & off::ObjectDead || ClassName(o) != cls || Template(o)) continue;
        const std::string title = Lower(DescTitle(o)), name = DescName(o);
        if (title.find(want) == title.npos) continue;
        for (auto& x : Items())
            if (Plain(x) == name) {
                if (title == want) return x;
                fit.insert(x);
            }
    }
    return fit.size() == 1 ? *fit.begin() : "";
}

static std::string Text(int who, const std::string& what) {
    if (what.starts_with("named ")) {
        const std::string t = DescTitle(DescOf(what.substr(6)));
        return t.empty() ? what.substr(6) : t;
    }
    if (what.starts_with("find ")) {
        const std::string t = Item(what.substr(5));
        return Plain(t);
    }
    if (what == "carried") {
        std::string r;
        for (auto& s : Carried(who)) r += s + "\n";
        return r;
    }
    Thing* t = Find_(who);
    void* d = t ? At<void*>(t->ref.o, off::PickupDescriptor) : nullptr;
    return what == "title" ? DescTitle(d) : DescName(d);
}

static void Hide(Thing& t, bool on) {
    void* o = t.ref.o;
    Block a, b, c, d;
    a.put(0, on);
    b.put(0, !on);
    c.put(0, !on);
    d.put(0, !on);
    void* root = At<void*>(o, off::RootComponent);
    t.hidden = on;
    if (on) {
        t.at = At<Vec3>(root, off::ComponentLocation);
        Do(root, "SetSimulatePhysics", b);
        Do(root, "SetEnableGravity", b);
    }
    Do(o, "SetActorHiddenInGame", a);
    Do(o, "SetActorEnableCollision", c);
    Do(At<void*>(o, off::PickupInteract), "SetInteractionEnabled", d);
    if (!on) {
        Block solid;
        solid.put<uint8_t>(0, 3);
        Do(root, "SetCollisionEnabled", solid);
        Do(root, "SetSimulatePhysics", b);
        Do(root, "SetEnableGravity", b);
    }
}

static bool MoveThing(void* o, const Vec3& at) {
    const Vec3 turn{};
    return Virt<bool (*)(void*, const Vec3*, const Vec3*, bool, bool)>(o, off::VtTeleportTo)(o, &at, &turn, false,
                                                                                             true);
}

static Out ItemAct(int who, const std::string& what, const double* v, const std::string& text) {
    if (what == "itemsnear") {
        Out r;
        for (auto& t : g_things)
            if (void* o = t.hidden ? nullptr : t.ref.get())
                if (void* root = At<void*>(o, off::RootComponent)) {
                    const Vec3 p = At<Vec3>(root, off::ComponentLocation);
                    if (std::hypot(p.x - v[0], p.y - v[1], p.z - v[2]) <= atof(text.c_str())) r.push_back(t.id);
                }
        return r;
    }
    if (what == "itemdrop") {
        const auto all = Carried(who);
        for (size_t i = 0; i < all.size(); ++i)
            if (!_stricmp(all[i].c_str(), text.c_str())) {
                Block k;
                k.put<uint8_t>(0, 9);
                k.put(4, int(i));
                return Do(Find(who).character, "DropItemFromContainerSlot", k) ? Out{1} : Out{};
            }
        return {};
    }
    if (what == "itemspawn") {
        void* m = Cheats(Anybody());
        const std::wstring i = W(Item(text));
        if (!m || i.empty()) return {};
        const FString s{const_cast<wchar_t*>(i.c_str()), int(i.size()) + 1, int(i.size()) + 1};
        g_newest = nullptr;
        Virt<void (*)(void*, const FString*)>(m, off::VtSpawnItem)(m, &s);
        const int id = g_newest ? Track(std::exchange(g_newest, nullptr)) : 0;
        if (!id) return {};
        void* o = Find_(id)->ref.o;
        MoveThing(o, {v[0], v[1], v[2]});
        for (auto& f : g_fresh_)
            if (f.id == id) f.fall = GetTickCount64() + 250;
        return {double(id)};
    }
    Thing* t = Find_(who);
    if (!t) return {};
    void* o = t->ref.o;
    if (what == "itemalive") return {1};
    if (what == "itemhidden") return {t->hidden ? 1. : 0.};
    if (what == "itemorigin") {
        void* root = At<void*>(o, off::RootComponent);
        if (!root) return {};
        const Vec3 p = At<Vec3>(root, off::ComponentLocation);
        return {p.x, p.y, p.z};
    }
    if (what == "itemmove") t->at = {v[0], v[1], v[2]};
    if (what == "itemmove") return MoveThing(o, {v[0], v[1], v[2]}) ? Out{1} : Out{};
    if (what == "itemhide") {
        Hide(*t, v[0] != 0);
        return {1};
    }
    if (what == "itemremove") {
        Block k;
        return Do(o, "K2_DestroyActor", k) ? Out{1} : Out{};
    }
    if (what == "itemgive") {  // as if the player had used it. An item that does not fit stays at their feet
        void* c = Find(int(v[0])).character;
        void* root = c ? At<void*>(c, off::RootComponent) : nullptr;
        void* use = At<void*>(o, off::PickupInteract);
        if (!root || !use) return {};
        const auto& ways = At<Array<void*>>(use, off::InteractWays);
        void* way = ways.num > 0 && ways.data ? ways.data[0] : nullptr;
        if (!way) return {};
        MoveThing(o, At<Vec3>(root, off::ComponentLocation));
        if (t->hidden) Hide(*t, false);
        Block k;
        k.put(0, c);
        k.put(8, use);
        k.put(0x10, At<void*>(way, off::InteractWayAction));
        g_giving = true;
        const bool ok = Do(o, "OnActionCompleteUse", k);
        g_giving = false;
        return ok ? Out{1} : Out{};
    }
    return {};
}

static bool Changes(const std::string& what) {
    return what != "itemsnear" && what != "itemalive" && what != "itemhidden" && what != "itemorigin" &&
           what != "itemspawn";
}

static bool Stopped(void* o, void* user, const std::string& how) {  // a script wants to deal with this itself
    if (!g_host || g_giving) return false;
    const int who = Find(0, user).id, id = who ? Track(o) : 0;
    if (!id) return false;
    ++g_busy;
    const bool stop = g_engine.Item("item_use", who, id, how);
    --g_busy;
    return stop;
}

template <int I>
static void (*oUse)(void*, void*, void*, void*, uint8_t);

template <int I>
static void hkUse(void* face, void* user, void* a, void* b, uint8_t kind) {  // kind: 1 tap, 2 hold
    void* o = static_cast<char*>(face) - off::PickupUseBase;
    const bool hold = kind == 2;
    if (user && !At<void*>(o, hold ? off::PickupHoldAction : off::PickupTapAction)) {
        std::string how = hold ? "EquipWeapon" : "Pickup";
        if (hold)
            for (auto& s : g_styles)
                if (s.on && !s.hold.empty() && s.desc.get() == At<void*>(o, off::PickupDescriptor)) how = s.hold;
        if (Stopped(o, user, how)) return;
    }
    oUse<I>(face, user, a, b, kind);
}

template <int I>
static void (*oPickup)(void*, void*, void*);

template <int I>
static void hkPickup(void* o, void* f, void* params) {
    const uint64_t n = f ? At<uint64_t>(f, off::ObjectName) : 0;
    static const uint64_t begin = N("ReceiveBeginPlay"), use = N("OnActionCompleteUse");
    if (n == use && params) {
        void* act = At<void*>(params, 0x10);
        std::string how = act ? NameText(At<uint64_t>(act, off::ObjectName)) : "";
        if (how.starts_with("Interact_")) how.erase(0, 9);
        if (Stopped(o, At<void*>(params, 0), how)) return;
    }
    oPickup<I>(o, f, params);
    if (n == begin)
        if (const int id = Track(o)) {
            g_newest = o;
            g_fresh_.push_back({id, GetTickCount64() + 700, 0});
        }
}

static void Wheel() {  // closing the wheel on something the game cannot hold in a hand tells the scripts
    static void* chosen;
    static bool open;
    void *c, *m;
    if (!g_api->player(&c, &m)) {
        open = false;
        return;
    }
    void* screen = At<void*>(c, off::WheelScreen);
    if (screen) {
        void* box = At<void*>(screen, off::WheelBox);
        void* wheel = box ? At<void*>(box, off::WheelNow) : nullptr;
        if (!wheel) return;
        Block k;
        k.put(0, At<int>(wheel, off::WheelSlot));
        chosen = Do(wheel, "GetItemDescriptorAtSlot", k) ? k.get<void*>(8) : nullptr;
        open = true;
        return;
    }
    if (!std::exchange(open, false) || !chosen) return;
    const std::string name = DescName(std::exchange(chosen, nullptr));
    const auto all = Carried(1);
    if (g_host && std::find(all.begin(), all.end(), name) == all.end()) return;
    g_client.Fire("item_select", 1, name);
    if (g_host) g_engine.Fire("item_select", 1, name);
}

static void ItemFrame() {
    Restyle();
    static ULONGLONG looked;
    const ULONGLONG now = GetTickCount64();
    if (now - looked < 50) return;
    looked = now;
    Wheel();
    for (auto& t : g_things)
        if (void* o = t.hidden ? t.ref.get() : nullptr)
            if (void* root = At<void*>(o, off::RootComponent)) {  // the game lets go of a dropped thing a little later:
                                                                  // without a floor it would fall out of the world
                const Vec3 p = At<Vec3>(root, off::ComponentLocation);
                if (std::hypot(p.x - t.at.x, p.y - t.at.y, p.z - t.at.z) > 1) {
                    const Vec3 at = t.at;
                    MoveThing(o, at);
                    Hide(t, true);
                    t.at = at;
                }
            }
    for (auto f : std::exchange(g_fresh_, {})) {
        Thing* t = Find_(f.id);
        if (!t) continue;
        Dress(t->ref.o);
        if (f.fall && now >= f.fall) {
            f.fall = 0;
            if (!t->hidden) Hide(*t, false);
        }
        void* owner = !g_host ? nullptr : Held(At<Weak>(t->ref.o, off::PickupLastOwner));
        const int who = owner ? Find(0, owner).id : 0;
        if (who)
            g_engine.Item("item_drop", who, f.id);
        else if (now < f.until)
            g_fresh_.push_back(f);
    }
}

static void ItemsBack() {
    for (auto& t : g_things)
        if (t.hidden && t.ref.get()) {
            MoveThing(t.ref.o, {t.at.x, t.at.y, t.at.z + 30});
            Hide(t, false);
        }
}  // the last script that knows about them has gone

static void ItemsGone() {
    g_things.clear();
    g_fresh_.clear();
    g_newest = nullptr;
}

static void ItemHooks() {
    auto hook = [](const off::Slot& s, void* f, void* o) {
        return g_api->hook(g_self, s.vtable, s.offset, s.expected, f, static_cast<void**>(o));
    };
    if (!hook(off::PickupEvents, (void*)hkPickup<0>, &oPickup<0>) ||
        !hook(off::BonyPickupEvents, (void*)hkPickup<1>, &oPickup<1>) ||
        !hook(off::PickupUse, (void*)hkUse<0>, &oUse<0>) || !hook(off::BonyPickupUse, (void*)hkUse<1>, &oUse<1>))
        g_api->log(g_self, "no item events");
}
