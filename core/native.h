// Changes to the game's own menus, on its live widgets. DEPLOY on the home screen starts our own match with the map and
// difficulty picked there. The parts for matchmaking and the live service disappear.
#pragma once

namespace native {
// Names by text, looked up once.
static uint64_t N(const char* text) {
    static std::map<std::string, uint64_t> known;
    auto [it, fresh] = known.try_emplace(text, 0);
    if (fresh) Game<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&it->second, text, 1);
    return it->second;
}

static uint64_t NameOf(void* o) { return At<uint64_t>(o, off::ObjectName); }

static void* Outer(void* o) { return At<void*>(o, off::ObjectOuter); }

static uint64_t ClassOf(void* o) {
    void* c = At<void*>(o, off::ObjectClass);
    return c ? NameOf(c) : 0;
}

// Every live object of the game, until f returns true.
template <class F>
static void* Each(F f) {
    const int num = At<int>(Base(), off::ObjectCount);
    char** chunks = At<char**>(Base(), off::ObjectChunks);
    if (!chunks) return nullptr;
    for (int i = 0; i < num; ++i) {
        char* c = chunks[i >> 16];
        if (!c) {
            i |= 0xffff;
            continue;
        }
        char* item = c + 0x18ull * (i & 0xffff);
        void* o = At<void*>(item, 0);
        if (o && !(At<int>(item, 8) & off::ObjectDead) && At<void*>(o, off::ObjectClass) && f(o, item)) return o;
    }
    return nullptr;
}

// The game names a widget made while playing after its class plus a number. The class's own template has no number.
static bool Made(void* o, uint64_t cls) {
    const uint64_t n = NameOf(o);
    return uint32_t(n) == uint32_t(cls) && n >> 32 && ClassOf(o) == cls;
}

static bool Inside(void* o, void* parent, int most = 8) {
    for (void* p = Outer(o); p && most--; p = Outer(p))
        if (p == parent) return true;
    return false;
}

// The game ends when we look up a missing function, so ask first wherever that can happen.
static bool Has(void* o, const char* function) {
    const uint64_t n = N(function);
    int most = 64;
    for (void* c = At<void*>(o, off::ObjectClass); c && most--; c = At<void*>(c, off::StructSuper)) {
        int k = 5000;
        for (void* f = At<void*>(c, off::StructChildren); f && k--; f = At<void*>(f, 0x28))
            if (NameOf(f) == n) return true;
    }
    return false;
}

static void Do(void* o, const char* function, void* params) {
    if (void* f = Game<void* (*)(void*, uint64_t)>(off::FindFunction)(o, N(function)))
        Slot<void (*)(void*, void*, void*)>(o, off::VtProcessEvent)(o, f, params);
}

// Some maps keep their sky and sun in layers that only players load. A server skips them, and whoever plays and hosts
// at once is a server too. So their marks are off while the map opens, when the game picks one for the host's graphics.
static std::vector<void*> g_layers;

static void OpenLayers() {
    const uint64_t layer = N("DataLayerAsset"), piece = N("WorldPartitionRuntimeLevelStreamingCell");
    g_layers.clear();
    Each([&](void* o, char*) {
        const uint64_t cls = ClassOf(o);
        if (cls == piece) At<bool>(o, off::PieceOnlyPlayers) = false;
        if (cls != layer || At<uint8_t>(o, off::LayerFilter) != 1 || At<int>(o, off::ObjectFlags) & 0x10) return false;
        At<uint8_t>(o, off::LayerFilter) = 0;
        g_layers.push_back(o);
        return false;
    });
}

// Everybody else picks their own, so the host's choice stays off the lists the server sends. The game writes those anew
// whenever a layer changes, and then calls this.
static std::set<uint64_t> g_hostLayers;  // names
using ProcessFn = void (*)(void*, void*, void*);
static ProcessFn oLayersProcess;

static void KeepLayers(void* sent) {
    for (int at : off::SentLayers) {
        struct List {
            uint64_t* data;
            int num, max;
        }& l = At<List>(sent, at);

        l.num =
            int(std::remove_if(l.data, l.data + l.num, [](uint64_t n) { return g_hostLayers.count(n) > 0; }) - l.data);
    }
}

static void hkLayersProcess(void* layers, void* function, void* params) {
    oLayersProcess(layers, function, params);
    if (g_host.running && !g_hostLayers.empty()) KeepLayers(layers);
}

static void CloseLayers() {
    if (g_layers.empty()) return;
    const uint64_t kind = N("DataLayerInstanceWithAsset"), sent = N("WorldDataLayers");
    g_hostLayers.clear();
    Each([&](void* o, char*) {
        if (ClassOf(o) != kind || At<int>(o, off::ObjectFlags) & 0x10) return false;
        void* asset = nullptr;
        Do(o, "GetAsset", &asset);
        if (asset && std::find(g_layers.begin(), g_layers.end(), asset) != g_layers.end())
            g_hostLayers.insert(NameOf(o));
        return false;
    });
    Each([&](void* o, char*) {
        if (ClassOf(o) == sent && !(At<int>(o, off::ObjectFlags) & 0x10)) KeepLayers(o);
        return false;
    });
    for (void* o : g_layers) At<uint8_t>(o, off::LayerFilter) = 1;
    g_layers.clear();
}

// The "You must sign in" popup of the intro, or nullptr. It means that the login attempt is over: leaving before that
// crashes the game when the answer comes.
static void* Alert() {
    const uint64_t cls = N("W_SimplePopup_C");
    return Each([&](void* o, char*) { return Made(o, cls); });
}

static void Hide(void* widget) { Game<void (*)(void*, float)>(off::SetRenderOpacity)(widget, 0.f); }

static bool g_menuFailed;              // we could not change the home screen
static bool (*g_matchClicked)(void*);  // what we show during a match
static void (*g_alsoClicked)(void*);   // our tabs, see modpage.h

// ---- home screen ---------------------------------------------------------------------------------
static struct {
    void* home = nullptr;
    char* item = nullptr;
    void *deploy = nullptr, *solo = nullptr, *checked = nullptr, *options = nullptr, *settings = nullptr,
         *mode = nullptr;
    bool start = false, chosen = false;
    std::wstring map;
    int level = -1;
    std::vector<void*> gone, on;
} g_menu;  // options: the game's own for private lobbies, which hold the map and the difficulty. map, level: what we
           // chose there

static ULONGLONG g_looked;
using ClickFn = void (*)(void*);
template <int N>
static ClickFn oClick;

template <int N>
static void hkClick(void* button) {
    if (button && (button == g_menu.deploy || button == g_menu.solo) && AtTitle()) {
        if (button == g_menu.deploy)
            g_menu.start = true;  // later: the button must survive its own click
        else
            Click(ui::HostPublic);
        return;
    }
    if (g_matchClicked && g_matchClicked(button)) return;
    if (g_alsoClicked && AtTitle()) g_alsoClicked(button);
    oClick<N>(button);
}

static bool Alive() {
    return g_menu.home && At<void*>(g_menu.item, 0) == g_menu.home && !(At<int>(g_menu.item, 8) & off::ObjectDead);
}

// The social screen and the menu during a match list the assignments too. The game makes them from these templates when
// they open.
static int NoAssignments() {
    int n = 0;
    const uint64_t panel = N("Panel_WeeklyAssignments");
    Each([&](void* o, char*) {
        if (NameOf(o) == panel) {
            uint8_t hide[8]{1};
            Do(o, "SetVisibility", hide);
            ++n;
        }
        return false;
    });
    return n;
}

static bool Look() {
    g_menu = {};
    const uint64_t cls = N("WBP_HomeScreen_New_C");
    Each([&](void* o, char* item) {
        if (!Made(o, cls)) return false;
        g_menu.home = o;
        g_menu.item = item;
        return true;
    });
    if (!g_menu.home) return false;
    void* solo = nullptr;
    Each([&](void* o, char*) {
        const uint64_t n = NameOf(o);
        void** const to = n == N("W_Button_Deploy")            ? &g_menu.deploy
                          : n == N("W_SoloMode_Option")        ? &solo
                          : n == N("OptionsSwitcher")          ? &g_menu.settings
                          : n == N("W_Options_PrivateLobbies") ? &g_menu.options
                                                               : nullptr;
        if (to && Inside(o, g_menu.home, 2)) *to = o;
        return false;
    });
    if (!g_menu.deploy || !solo || !g_menu.options) return true;
    const std::set<uint64_t> gone{N("Panel_GlobalLobbyOptions"), N("HellMode"), N("W_ChallengeLogPanel")};
    const uint64_t clear = N("W_Button_Clear"), look = N("WS_Selection"), table = N("Panel_OptionTable");
    Each([&](void* o, char*) {
        const uint64_t n = NameOf(o);
        if (n == look && Inside(o, solo, 2))
            g_menu.checked = o;
        else if (n == clear && Inside(o, solo, 2))
            g_menu.solo = o;
        else if ((n == N("W_MapButton_New") || n == N("W_DifficultyPreferenceWidget_new") || n == N("W_Button_Map") ||
                  n == N("Btn_Change")) &&
                 Inside(o, g_menu.options, 4)) {
            g_menu.on.push_back(o);
            if (n == N("W_DifficultyPreferenceWidget_new")) g_menu.mode = o;
        } else if ((gone.count(n) && Inside(o, g_menu.home, 2)) || (n == table && Inside(o, g_menu.options, 2)))
            g_menu.gone.push_back(o);
        return false;
    });
    NoAssignments();
    return true;
}

// The path of a map as we know it, from the game's description of it.
static std::wstring PathOf(void* map) {
    uint8_t p[16]{};
    if (map) Do(map, "GetLevelPath", p);
    const std::wstring path = FromF(reinterpret_cast<const FString*>(p));
    return path.substr(0, path.find(L'.'));
}

// Starts with the last map played. Otherwise the game would choose Power Plant, which sometimes fails to load.
static void ChooseLast() {
    auto& s = g_ui.s;
    if (s.map < 0 || s.map >= int(g_ui.maps.size())) return;
    const auto* maps = &At<void*>(g_menu.options, off::LobbyMaps);
    const int count = At<int>(g_menu.options, off::LobbyMaps + 8);
    if (!maps[0] || count <= 0 || count > 200) return;  // not there yet
    void* const* const list = static_cast<void* const*>(maps[0]);
    const std::wstring& last = g_ui.maps[size_t(s.map)].second;
    g_menu.chosen = true;
    g_menu.map = last;
    g_menu.level = s.difficulty;
    uint8_t level[8]{uint8_t(s.difficulty)};
    Do(g_menu.options, "SetDifficulty", level);
    for (int i = 0; i < count; ++i)
        if (PathOf(list[i]) == last) {
            void* p[1]{list[i]};
            Do(g_menu.options, "SetMap", p);
        }
    if (g_menu.mode) {  // the button keeps a text of its own

        struct {
            uint8_t (*text)[16];
            int num, max;
        } names[2]{};

        Do(g_menu.options, "GetDifficultyLabels", names);  // copies, ours to give away
        if (names[0].text && s.difficulty >= 0 && s.difficulty < names[0].num) {
            memcpy(&At<uint8_t>(g_menu.mode, off::PreferenceShown), names[0].text[s.difficulty], 16);
            uint8_t name[64]{};
            memcpy(name, names[0].text[s.difficulty], 16);
            if (void* text = At<void*>(g_menu.mode, off::PreferenceText)) Do(text, "SetText", name);
        }
    }
    if (Has(g_menu.options, "Update Map Value")) Do(g_menu.options, "Update Map Value", level);  // the name shown
}

static void Deploy() {
    auto& s = g_ui.s;
    void* map[1]{};
    Do(g_menu.options, "GetMap", map);
    const std::wstring path = PathOf(map[0]);
    if (path.empty()) return;
    auto it = std::find_if(g_ui.maps.begin(), g_ui.maps.end(), [&](auto& m) { return m.second == path; });
    if (it == g_ui.maps.end()) it = g_ui.maps.insert(it, {path.substr(path.rfind(L'/') + 1), path});
    s.map = int(it - g_ui.maps.begin());
    uint8_t level[8]{};
    Do(g_menu.options, "GetDifficulty", level);
    if (level[0] < std::size(ui::kDifficulties)) {
        s.difficulty = level[0];
        WritePrivateProfileStringW(L"LocalServer", L"Difficulty", std::to_wstring(s.difficulty).c_str(),
                                   MainIni().c_str());
        g_mainStamp = Stamp(MainIni());
    }
    Log("deploy: %s, difficulty %d, %s", Narrow(path).c_str(), s.difficulty, s.isPublic ? "public" : "solo");
    Click(ui::HostStart);
}

// The logo with "Enter to start" in front of the home screen: answered as soon as it is there.
static void SkipTitle() {
    static void* home;
    static ULONGLONG next, until;
    const ULONGLONG now = GetTickCount64();
    if (home != g_menu.home) {
        home = g_menu.home;
        next = now;
        until = now + 30000;
    }
    if (now < next || now > until) return;
    next = now + 250;
    const uint64_t cls = N("WBP_TitleScreen_C");
    void* title = Each([&](void* o, char*) { return Made(o, cls); });
    uint8_t p[8]{};
    if (title) Do(title, "IsActivated", p);
    if (p[0]) {
        until = 0;
        Log("skipping the title screen");
        Do(title, "OnBtnOkayClicked", p);
    }
}

static void Tick() {
    if (!AtTitle()) {
        g_menu = {};
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (!Alive()) {
        if (now - g_looked < 500) return;
        g_looked = now;
        if (!Look()) return;
        const bool ok = g_menu.deploy && g_menu.solo && g_menu.checked && g_menu.options && g_menu.settings;
        g_menuFailed = !ok;
        if (ok)
            Log("home screen ready");
        else
            Log("home screen is not as expected");
    }
    SkipTitle();
    if (g_menuFailed) return;
    if (std::exchange(g_menu.start, false)) return Deploy();
    const auto& s = g_ui.s;
    if (!g_menu.chosen || s.difficulty != g_menu.level ||
        (s.map >= 0 && s.map < int(g_ui.maps.size()) && g_ui.maps[size_t(s.map)].second != g_menu.map))
        ChooseLast();  // also after another choice on the server page
    // The game sets these again whenever its matchmaking changes.
    for (void* w : g_menu.gone) {
        uint8_t p[8]{1};
        Do(w, "SetVisibility", p);
    }  // 1 = collapsed
    int32_t map[2]{1}, solo[2]{!g_ui.s.isPublic};
    Do(g_menu.settings, "SetActiveWidgetIndex", map);  // the map in place of the search target
    Do(g_menu.checked, "SetActiveWidgetIndex", solo);
    std::vector<void*> on = g_menu.on;
    on.insert(on.end(), {g_menu.options, g_menu.deploy, g_menu.solo});
    for (void* w : on) {
        uint8_t p[8]{};
        const bool button = Has(w, "IsInteractionEnabled");
        Do(w, button ? "IsInteractionEnabled" : "GetIsEnabled", p);
        if (!p[0]) {
            uint8_t yes[8]{1};
            Do(w, "SetIsEnabled", yes);
            if (button) Do(w, "SetIsInteractionEnabled", yes);
        }
    }
}

static void Install() {
    const auto &a = off::DeployClicked, &b = off::ClearClicked;
    if (!HookSlot(a.vtable, a.offset, a.expected, (void*)hkClick<0>, (void**)&oClick<0>) ||
        !HookSlot(b.vtable, b.offset, b.expected, (void*)hkClick<1>, (void**)&oClick<1>)) {
        g_menuFailed = true;
        Log("home screen buttons are not as expected");
    }
    const auto& l = off::LayersProcess;
    if (!HookSlot(l.vtable, l.offset, l.expected, (void*)hkLayersProcess, (void**)&oLayersProcess))
        Log("map layers are not as expected");
}
}  // namespace native
