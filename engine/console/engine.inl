// The game's own console (UKConsole). The game contains it and never creates it, so make one, and register our commands
// with the engine as it does its own. Typing, history, completion and drawing are all the game's.
static void Print(const std::wstring& t) { g_con.Print(t); }

static void* Viewport() {
    void* engine = At<void*>(Base(), off::GEngine);
    return engine ? At<void*>(engine, off::GameViewport) : nullptr;
}

static void* Shell() {
    void* v = Viewport();
    return v ? At<void*>(v, off::ViewportConsole) : nullptr;
}

static bool Tall() {
    static const uint64_t open = Name("Open");
    void* c = Shell();
    return c && At<uint64_t>(c, off::ConsoleState) == open;
}

static bool Open() {
    void* c = Shell();
    return c && At<uint64_t>(c, off::ConsoleState) != 0;
}

static FString Text(const std::wstring& t) {
    return {const_cast<wchar_t*>(t.c_str()), int(t.size()) + 1, int(t.size()) + 1};
}

// The keys go to it straight from the window: the menus of the game would keep some of them.
static void Feed(const char* key, int event) {
    void* c = Shell();
    if (!c) return;

    struct {
        uint64_t name;
        void* details[2];
    } k{Name(key), {}};

    Virt<bool (*)(void*, int, void*, int, float, bool)>(c, off::VtConsoleKey)(c, 0, &k, event, 1.0f, false);
}

static void Press(int vk) {
    static const std::map<int, const char*> keys{
        {VK_RETURN, "Enter"},  {VK_BACK, "BackSpace"}, {VK_TAB, "Tab"},      {VK_ESCAPE, "Escape"}, {VK_UP, "Up"},
        {VK_DOWN, "Down"},     {VK_LEFT, "Left"},      {VK_RIGHT, "Right"},  {VK_HOME, "Home"},     {VK_END, "End"},
        {VK_DELETE, "Delete"}, {VK_PRIOR, "PageUp"},   {VK_NEXT, "PageDown"}};
    if (const auto k = keys.find(vk); k != keys.end()) {
        Feed(k->second, 0);
        Feed(k->second, 1);
    } else if (GetKeyState(VK_CONTROL) < 0 && (vk == 'C' || vk == 'V' || vk == 'X')) {
        const char name[2] = {char(vk), 0};
        Feed(name, 0);
        Feed(name, 1);
    }
}

static void Letter(wchar_t t) {
    void* c = Shell();
    if (!c || t < 32 || t == 127) return;
    At<uint8_t>(c, off::ConsoleIgnores) &= ~1;
    const std::wstring s(1, t);
    const FString f = Text(s);
    Virt<bool (*)(void*, int, const FString*)>(c, off::VtConsoleChar)(c, 0, &f);
}

// What the engine takes for a bound function: copied with slot 0x40, called with slot 0x60
static uint64_t Quiet(void*) { return 0; }

static std::vector<std::wstring> g_names;
static std::set<std::wstring> g_taken;
static void* g_calls[32];
static std::map<std::wstring, std::wstring> g_help;

static bool Known(const std::wstring& n) { return std::find(g_names.begin(), g_names.end(), n) != g_names.end(); }

struct Bound {
    void** vt;
    const std::wstring* name;
};  // 16 bytes, which the engine keeps

static bool Call(Bound* b, const Array<FString>* args, void*, void*) {
    if (!g_on) return true;
    con::Args a{*b->name};
    for (int i = 0; args && i < args->num; ++i)
        if (args->data[i].data) a.push_back(args->data[i].data);
    g_con.Step(a);
    return true;
}

static void Copy(Bound* b, Array<Bound>* out) {
    auto* c = static_cast<Bound*>(Fn<void* (*)(size_t, uint32_t)>(off::Malloc)(sizeof(Bound), 0));
    *c = *b;
    out->data = c;
    out->num = 1;
}

static void Register(const std::wstring& name, const std::wstring& help) {
    void* manager = At<void*>(Base(), off::ConsoleManager);
    if (!manager || Known(name) || g_taken.count(name)) return;
    if (!g_calls[0]) {
        for (auto& f : g_calls) f = (void*)Quiet;
        g_calls[0x40 / 8] = (void*)Copy;
        g_calls[0x60 / 8] = (void*)Call;
    }
    if (Virt<void* (*)(void*, const wchar_t*, bool)>(manager, off::VtFindCommand)(manager, name.c_str(), false)) {
        g_taken.insert(name);
        Log("the game already has a command %s", Utf8(name).c_str());
        return;
    }
    Bound b{g_calls, new std::wstring(name)};
    const Array<Bound> bound{&b, 1, 0};
    Virt<void* (*)(void*, const wchar_t*, const wchar_t*, const void*, uint32_t)>(manager, off::VtRegisterCommand)(
        manager, name.c_str(), help.c_str(), &bound, 0);
    g_names.push_back(name);
    g_help[name] = help;
}

static void RegisterAll() {
    for (auto& [n, c] : g_con.commands) Register(n, c.help);
    for (auto& [n, v] : g_con.vars) Register(n, v.help);
    g_api->cvars(g_self, nullptr, [](void*, const UnchainedCvar* c) {
        Register(menu::Lower(c->key), std::wstring(c->mod) + L": " + c->label);
    });
}

// The engine writes its answers into one of these.
static std::wstring g_heard;

static void Hear(void*, const wchar_t* t, int, const void*, double) {
    if (t && g_heard.size() < 20000) {
        g_heard += t;
        g_heard += L'\n';
    }
}

static bool Refused(const std::wstring& n) {  // nothing that reaches the game's servers or other people's games
    for (auto* p : {L"online", L"playfab", L"eos", L"oss", L"net.", L"party", L"account", L"open", L"travel",
                    L"servertravel", L"connect", L"reconnect", L"matchmak"})
        if (n.starts_with(p)) {
            Print(L"\"" + n + L"\" is not available");
            return true;
        }
    return false;
}

static bool Ask(const std::wstring& line) {
    static void* vt[32];
    if (!vt[0]) {
        for (auto& f : vt) f = (void*)Quiet;
        vt[1] = vt[2] = (void*)Hear;
    }

    struct {
        void** vt;
        uint8_t flags[24];
    } out{vt, {}};

    g_heard.clear();
    void* const from = g_char ? g_char : bridge::output ? Viewport() : nullptr;  // a server has no player here
    if (!from) return false;
    void* world = Fn<void* (*)(void*, void*, int)>(off::WorldFromContext)(At<void*>(Base(), off::GEngine), from, 0);
    void* manager = At<void*>(Base(), off::ConsoleManager);
    if (!manager || !Virt<bool (*)(void*, const wchar_t*, void*, void*)>(manager, off::VtConsoleInput)(
                        manager, line.c_str(), &out, world))
        return false;
    while (!g_heard.empty() && g_heard.back() == L'\n') g_heard.pop_back();
    return true;
}

// On a server everybody sees the same. We refuse engine variables there (fog, lighting, brightness) and put earlier
// changes back.
static std::map<std::wstring, std::wstring> g_before;
static std::map<std::wstring, bool> g_shows;

static bool Engine(const std::wstring& line) {
    const auto all = con::Split(line);
    if (!all.empty() && all[0].size() > 1 && !g_api->joined()) {
        const std::wstring n = menu::Lower(all[0][0]);
        if (!Known(n) && !g_before.count(n) && Ask(all[0][0]))
            if (size_t at = g_heard.find(L'='); at != std::wstring::npos) {
                at = g_heard.find_first_not_of(L" \"", at + 1);
                if (at != std::wstring::npos) {
                    g_before[n] = g_heard.substr(at, g_heard.find_first_of(L"\" \n", at) - at);
                    Log("%s was %s", Utf8(n).c_str(), Utf8(g_before[n]).c_str());
                }
            }
    }
    if (!Ask(line)) return false;
    if (!g_heard.empty()) Print(g_heard);
    g_heard.clear();
    return true;
}

static bool Away(const con::Args& a) {
    if (!g_api->joined()) return false;
    const std::wstring n = menu::Lower(a[0]);
    const bool more = con::Join(a, 0).find(L'|') != std::wstring::npos;
    static const std::set<std::wstring> fine{L"stat",     L"disconnect", L"fov",
                                             L"t.maxfps", L"r.vsync",    L"r.screenpercentage"};
    if (fine.count(n) && !more) return false;
    void* manager = At<void*>(Base(), off::ConsoleManager);
    if (!more && n != L"show" && n.find(L'.') == std::wstring::npos &&
        (!manager ||
         !Virt<void* (*)(void*, const wchar_t*, bool)>(manager, off::VtFindCommand)(manager, n.c_str(), false)))
        return false;
    Print(L"\"" + n + L"\" is not available on servers");
    return true;
}

// The developers' own cheats that scripts and players may use. The same class also has functions for accounts and
// purchases, so this list is complete.
static bool Developer(const con::Args& a, const std::wstring& line) {
    const std::wstring n = menu::Lower(a[0]);
    static const std::set<std::wstring> anyone{L"stat", L"disconnect", L"fov", L"show"},
        host{L"spawnai",
             L"spawnaiwithoutfit",
             L"destroyallai",
             L"cheat_giveammo",
             L"cheat_bottomlessammo",
             L"cheat_infiniteammo",
             L"cheat_infinitestamina",
             L"cheat_sethealth",
             L"cheat_healme",
             L"cheat_hurtme",
             L"cheat_setstamina",
             L"cheat_setstability",
             L"debugcure",
             L"debuginfect",
             L"debugspawnitem",
             L"cheat_recoverfromdowned",
             L"cheat_ignoreplayer",
             L"cheat_unignoreplayer",
             L"cheat_toggledisarm",
             L"cheat_finishcurrentquest",
             L"cheatspawnairdrop",
             L"activateextractionvehicle",
             L"toggleday",
             L"cheat_unstuck",
             L"resizebackpack"};
    if (line.find(L'|') != std::wstring::npos) return false;  // the game would run the rest as well
    const bool cheat = host.count(n);
    if (!cheat && !anyone.count(n)) return false;
    if (cheat && !(Mine() && Cheats())) return true;
    void* pc = Controller();
    if (!pc) return false;
    const FString in = Text(line);
    FString answer{};
    Virt<void* (*)(void*, FString*, const FString*, bool)>(pc, off::VtConsoleCommand)(pc, &answer, &in, false);
    if (answer.data) {
        if (answer.num > 1) Print(answer.data);
        Fn<void (*)(void*)>(off::Free)(answer.data);
    }
    if (n == L"show" && !g_api->joined()) g_shows[menu::Lower(line)] ^= true;
    return true;
}

static void PutBack() {  // once we stand on the server
    if (!g_char || !g_api->joined() || (g_before.empty() && g_shows.empty())) return;
    for (auto& [n, v] : std::exchange(g_before, {}))
        if (Ask(n + L" " + v)) Log("%s is %s again", Utf8(n).c_str(), Utf8(v).c_str());
    g_heard.clear();
    for (auto& [l, odd] : std::exchange(g_shows, {}))
        if (odd) Developer(con::Split(l)[0], l);
}

static void Run(const std::wstring& line) {
    const auto all = con::Split(line);
    if (all.empty()) return;
    const auto& a = all[0];
    const std::wstring n = menu::Lower(a[0]);
    if (all.size() > 1 && n != L"bind" && n != L"alias") {
        g_con.Execute(line);
        return;
    }
    if (Known(n)) {
        if (!Engine(line)) g_con.Step(a);
    } else
        g_con.Step(a);
}

// The console notes a line in its history and passes it to the player's controller. A stand-in takes the line there and
// runs only what we allow.
static void (*oCommand)(void*, const FString*);

static FString* Typed(void*, FString* answer, const FString* line, bool) {
    *answer = {};
    if (line && line->data && line->num > 1) Run(std::wstring(line->data, size_t(line->num - 1)));
    return answer;
}

static void hkCommand(void* console, const FString* line) {
    static void* vt[off::VtConsoleCommand / 8 + 1];
    vt[off::VtConsoleCommand / 8] = (void*)Typed;
    static void** controller = vt;
    static void* player[8];
    player[off::PlayerController / 8] = &controller;
    void*& target = At<void*>(console, off::ConsoleTarget);
    void* const old = std::exchange(target, player);
    oCommand(console, line);
    target = old;
}

// What it suggests while typing. The retail game comes without its list of commands, so this adds ours to the empty
// result.
static void (*oSuggest)(void*);

static void hkSuggest(void* console) {
    oSuggest(console);

    struct Entry {
        FString name, help;
        uint32_t colour, flags;
    };

    auto& out = At<Array<Entry>>(console, off::ConsoleSuggestions);
    const auto& in = At<FString>(console, off::ConsoleInput);
    if (!g_on || out.num || in.num < 2) return;
    const std::wstring typed = menu::Lower(std::wstring(in.data, size_t(in.num - 1)));
    std::vector<const std::pair<const std::wstring, std::wstring>*> fit;
    for (int pass = 0; pass < 2; ++pass)
        for (auto& h : g_help)
            if (const size_t at = h.first.find(typed); pass ? at != 0 && at != h.first.npos : at == 0)
                fit.push_back(&h);
    if (fit.empty() || (fit.size() == 1 && fit[0]->first == typed)) return;
    if (fit.size() > 12) fit.resize(12);
    const auto alloc = Fn<void* (*)(size_t, uint32_t)>(off::Malloc);
    const auto copy = [&](const std::wstring& t) {
        auto* p = static_cast<wchar_t*>(alloc((t.size() + 1) * 2, 0));
        memcpy(p, t.c_str(), (t.size() + 1) * 2);
        return FString{p, int(t.size()) + 1, int(t.size()) + 1};
    };
    if (out.max < int(fit.size())) {
        if (out.data) Fn<void (*)(void*)>(off::Free)(out.data);
        out.data = static_cast<Entry*>(alloc(fit.size() * sizeof(Entry), 0));
        out.max = int(fit.size());
    }
    for (auto* h : fit) out.data[out.num++] = {copy(h->first), copy(h->second), 0xffd6d2cc, 0};
}

static void ShellTick() {
    void* v = Viewport();
    if (!v) return;
    void*& slot = At<void*>(v, off::ViewportConsole);
    static void* made;
    if (!g_on) {
        if (slot && slot == made) slot = nullptr;
        return;
    }
    RegisterAll();
    if (slot) return;
    void* cls = At<void*>(At<void*>(Base(), off::GEngine), off::EngineConsoleClass);
    if (!cls || !oCommand) return;
    made = Fn<void* (*)(void*, void*, uint64_t, int, void*, bool, void*, void*)>(off::NewObject)(
        v, cls, 0, 0, nullptr, false, nullptr, nullptr);
    slot = made;
    if (made) Log("console ready");
}
