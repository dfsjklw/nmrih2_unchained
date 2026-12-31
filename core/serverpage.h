#pragma once

namespace page::panel {
static void* Picture(const std::wstring& path);
}

namespace page::servers {
struct Late {
    void* w;
    const char* set;
    std::wstring text;
};  // the game resets these when they first appear

struct Field {
    void* w = nullptr;
    int id = 0;
    std::wstring shown;
};

struct Tile {
    bool on = false, over = false;
    void* slot = nullptr;
};

static struct {
    void *root = nullptr, *head = nullptr, *list = nullptr, *title = nullptr, *side = nullptr, *address = nullptr,
         *add = nullptr, *refresh = nullptr, *host = nullptr, *back = nullptr, *status = nullptr, *isPublic = nullptr,
         *direct = nullptr, *open = nullptr, *most = nullptr, *veil = nullptr, *window = nullptr, *bar = nullptr,
         *progress = nullptr, *over = nullptr, *views = nullptr, *filters = nullptr, *maxPing = nullptr,
         *notFull = nullptr, *hasPlayers = nullptr, *noPassword = nullptr, *menu = nullptr, *menuSlot = nullptr;
    bool fresh = false, active = false, mods = false, asked = false;
    double shown = 0;
    std::vector<Field> fixed, fields;
    std::map<void*, int> buttons;
    std::map<void*, Tile> cards;
    std::map<int, void*> arrows, titles;
    std::array<void*, 4> heads{}, grips{};
    std::array<std::vector<void*>, 4> cells;  // everything as wide as its column
    std::wstring listKey, sideKey, statusText, askKey, progressText;
    std::vector<Late> late;
} p;

static bool Hosting() { return g_ui.s.tab == ui::TabHost; }

static std::wstring Read(void* text) {
    const FString* s = Game<const FString* (*)(const void*)>(off::TextToString)(text);
    return s && s->data && s->num > 1 ? std::wstring(s->data, size_t(s->num - 1)) : L"";
}

static void Sync(Field& f) {
    std::wstring &mine = *ui::Text(g_ui.s, f.id), t = Read(static_cast<char*>(f.w) + off::EditText);
    if (t.size() > 100) t.resize(100);
    if (t != f.shown)
        mine = f.shown = t;
    else if (mine != f.shown) {
        f.shown = mine;
        Say(f.w, "SetText", mine);
    }
}

static void* Input(int id, const wchar_t* hint, std::vector<Field>& to, float height = 48) {
    void *all = New("Overlay"), *edit = New("EditableText");
    Put(all, Tint(1, 1, 1, 0.07f));
    {
        void* like = Words(L"", "CSS_BodyText_C");
        Block k;
        memcpy(k.b, static_cast<char*>(like) + off::TextFont, 0x60);
        Do(edit, "SetFont", k.b);
    }
    Say(edit, "SetHintText", hint);
    if (id == ui::FieldPassword) Ask(edit, "SetIsPassword", true);
    const std::wstring& t = *ui::Text(g_ui.s, id);
    Say(edit, "SetText", t);
    Put(all, edit, {14, 0, 14, 0}, Fill, Middle);
    to.push_back({edit, id, t});
    return Sized(all, 0, height);
}

static void* Button(const std::wstring& t, int id) {
    void* w = Make("W_Button_Primary_C");
    Say(w, "SetButtonText", t);
    p.buttons[w] = id;
    return w;
}

static void* Plate(void* over, int id, bool chosen, float height) {
    void *all = New("Overlay"), *plate = Make("W_ButtonBase_C");
    Say(plate, "SetButtonText", L" ");
    Ask(plate, "SetIsSelectable", true);
    Ask(plate, "SetIsInteractableWhenSelected", true);
    Mark(plate, chosen);
    p.buttons[plate] = id;
    Show(over, true, NoHit);
    Put(all, plate);
    Put(all, over, {12, 0, 12, 0}, Fill, Middle);
    return Sized(all, 0, height);
}

// budget icons: 2 columns is a grid, 1 is a list
static void* Blocks(int columns) {
    void* all = New("VerticalBox");
    const int rows = columns == 2 ? 2 : 3;
    for (int y = 0; y < rows; ++y) {
        void* row = New("HorizontalBox");
        for (int x = 0; x < columns; ++x)
            Put(row, Sized(Tint(1, 1, 1, 0.9f), columns == 2 ? 8.f : 20.f, columns == 2 ? 8.f : 3.f),
                {x ? 4.f : 0.f, 0, 0, 0});
        Put(all, row, {0, y ? (columns == 2 ? 4.f : 5.f) : 0.f, 0, 0}, Center);
    }
    return all;
}

static void* Cell(void* w, float width) {
    void* s = Sized(w, width, 0, Fill, Middle);
    Ask(s, "SetClipping", uint8_t(1));
    return s;
}

static void* Table(void* name, const std::array<void*, 4>& rest) {
    void* b = New("HorizontalBox");
    Put(b, Cell(name, 0), {}, Fill, VFill, 1);
    for (size_t i = 0; i < rest.size(); ++i) {
        void* c = Cell(rest[i], g_ui.s.columns[i]);
        p.cells[i].push_back(c);
        Put(b, c, {10, 0, 0, 0});
    }
    return b;
}

static bool Fits(const Known& k) {
    const auto& s = g_ui.s;
    const auto& i = k.info;
    if (s.maxPing && (!k.ok || i.ping < 0 || i.ping > s.maxPing)) return false;
    if (s.hasPlayers && (!k.ok || !i.players)) return false;
    if (k.ok && ((s.notFull && i.max > 0 && i.players >= i.max) || (s.noPassword && i.password))) return false;
    return s.search.empty() || StrStrIW(TitleOf(k).c_str(), s.search.c_str()) ||
           StrStrIW(Wide(i.map).c_str(), s.search.c_str()) || StrStrIW(ShowAddress(k.a).c_str(), s.search.c_str());
}

static std::vector<int> Order() {
    std::vector<int> v;
    for (size_t i = 0; i < g_ui.known.size(); ++i)
        if (Fits(g_ui.known[i])) v.push_back(int(i));
    std::stable_sort(v.begin(), v.end(), [](int a, int b) {
        const auto &x = g_ui.known[size_t(a)], &y = g_ui.known[size_t(b)];
        if (x.saved != y.saved) return x.saved;
        if (x.ok != y.ok) return x.ok;
        if (!x.ok) return false;
        const auto &i = x.info, &j = y.info;
        const int by = g_ui.s.sort;
        const int c = by == ui::SortAddress
                          ? x.a.host != y.a.host ? _stricmp(x.a.host.c_str(), y.a.host.c_str()) : x.a.port - y.a.port
                      : by == ui::SortName ? _stricmp(i.name.c_str(), j.name.c_str())
                      : by == ui::SortMap  ? _stricmp(i.map.c_str(), j.map.c_str())
                      : by == ui::SortPlayers
                          ? i.players - j.players
                          : int(std::min(unsigned(i.ping), 99999u)) - int(std::min(unsigned(j.ping), 99999u));
        return g_ui.s.down ? c > 0 : c < 0;
    });
    return v;
}

static bool Cards() { return Part("W_Button_MapSelection_C"); }

constexpr float kEdge = 10;  // so fat cards dont get their heads cut off

static int Columns() { return std::max(1, int((Room() + kFrom + kRight - 80 - 680 - 12 - kEdge * 2) / 278)); }

static void Choose(void* w, bool on) {
    const auto i = p.cards.find(w);
    if (i == p.cards.end()) return Mark(w, on);
    if (std::exchange(i->second.on, on) != on) Ask(w, "SetSelected", on);
}

// the game's own button, filled from its own description
static void Card(void* to, const std::wstring& name, const std::wstring& path, int n) {
    void* w = Make("W_Button_MapSelection_C");
    void* about = nullptr;
    const auto* maps = native::g_menu.options ? &At<void*>(native::g_menu.options, off::LobbyMaps) : nullptr;
    const int count = maps && maps[0] ? At<int>(native::g_menu.options, off::LobbyMaps + 8) : 0;
    for (int i = 0; i < count && count < 200 && !about; ++i)
        if (void* m = static_cast<void* const*>(maps[0])[i]; native::PathOf(m) == path) about = m;
    if (about) {
        Ask(w, "SetFromMapDescriptor", about);  // all but the name
        Block title;
        memcpy(title.b, static_cast<char*>(about) + off::MapTitle, 16);
        Do(w, "SetButtonText", title.b);
    } else {
        Say(w, "SetButtonText", name);
        if (const int at = page::Field(w, "Text_GameMode")) Say(At<void*>(w, at), "SetText", L" ");
        const std::wstring file = g_root + L"\\cache\\map.png";
        static const bool drawn = CreateDirectoryW((g_root + L"\\cache").c_str(), nullptr),
                          ok = picture::Thumbnail(L"?", L"", file, 512);
        (void)drawn;
        if (void* picture = ok ? Import(file) : nullptr) Ask(w, "SetMapImage", picture);
    }
    p.buttons[w] = ui::Map + n;
    void* fit = New("ScaleBox");
    Put(fit, w, {}, Center, Middle);
    const int c = Columns();
    p.cards[w].slot = Place(to, fit, kEdge + float(n % c) * 278, kEdge + float(n / c) * 324, 272, 318, 0, 0, 0, 0);
}

// cards get fat when hovered. last one touched wins
static void Lift() {
    static int top;
    for (auto& [w, t] : p.cards)
        if (const bool over = Ask(w, "IsHovered").get<bool>(0); std::exchange(t.over, over) != over && over)
            Ask(t.slot, "SetZOrder", ++top);
}

static void FillList() {
    Ask(p.list, "ClearChildren");
    p.cards.clear();
    for (auto& c : p.cells) c.clear();
    std::erase_if(p.buttons, [](auto& b) { return b.second >= ui::Server; });
    const auto& s = g_ui.s;
    if (Hosting() && !s.asList && Cards()) {
        void* all = New("CanvasPanel");
        const int n = int(g_ui.maps.size()), c = Columns();
        for (int i = 0; i < n; ++i) Card(all, g_ui.maps[size_t(i)].first, g_ui.maps[size_t(i)].second, i);
        Put(p.list, Sized(all, 0, float((n + c - 1) / c) * 324 + kEdge * 2));
        for (auto& [w, id] : p.buttons)
            if (id >= ui::Server) Choose(w, id == ui::Map + s.map);
        return;
    }
    if (Hosting()) {
        for (size_t i = 0; i < g_ui.maps.size(); ++i)
            Put(p.list,
                Plate(Words(g_ui.maps[i].first, "CSS_Inventory_Title_C"), ui::Map + int(i), s.map == int(i), 44),
                {0, 0, 12, 4});
        return;
    }
    const auto order = Order();
    bool above = false;
    for (int i : order) {
        const auto& k = g_ui.known[size_t(i)];
        if (std::exchange(above, k.saved) && !k.saved) Put(p.list, Sized(Tint(1, 1, 1, 0.25f), 0, 2), {4, 6, 16, 10});
        void* name = New("HorizontalBox");
        if (k.ok && k.info.password) {
            void* lock = New("Image");
            if (void* t = Part("T_UI_Lock_Icon")) Ask(lock, "SetBrushFromTexture", t, false);
            Put(name, Sized(lock, 22, 22), {0, 0, 10, 0}, Left, Middle);
        }
        Put(name, Words(TitleOf(k), "CSS_Inventory_Title_C"), {}, Left, Middle, 1);
        auto plain = [](const std::wstring& t) { return Words(t, "CSS_BodyText_C"); };
        const int ms = k.info.ping;
        const bool full = k.ok && k.info.max > 0 && k.info.players >= k.info.max;
        void* players = plain(k.ok ? std::to_wstring(k.info.players) + L"/" + std::to_wstring(k.info.max) : L"");
        void* ping = plain(k.ok ? ms < 0 ? L"-" : std::to_wstring(ms) : k.busy ? L"..." : L"-");
        if (full) g.tints.push_back({players, kAlarm});
        if (k.ok && ms >= 0) g.tints.push_back({ping, ms < 80 ? kScript : ms < 160 ? kCore : kAlarm});
        void* row =
            Table(name, {plain(k.ok ? ShowAddress(k.a) : L""), plain(k.ok ? Wide(k.info.map) : L""), players, ping});
        if (!k.ok || full) Ask(row, "SetRenderOpacity", 0.5f);
        Put(p.list, Plate(row, ui::Server + i, s.server == i, 44), {0, 0, 12, 4});
    }
    if (order.empty()) Put(p.list, Words(lang::T(L"servers.none", L"No servers"), "CSS_BodyText_C"), {12, 12, 0, 0});
}

static bool Asking() { return !g_ui.s.dialogTitle.empty(); }

static void* Option(const wchar_t* name, void* w) {
    void* line = New("HorizontalBox");
    Put(line, Words(name, "CSS_BodyText_C"), {8, 0, 8, 0}, Fill, Middle, 1);
    Put(line, w, {0, 0, 8, 0}, Right, Middle);
    return Sized(line, 0, 48);
}

static void FillSide() {
    const auto& s = g_ui.s;
    Ask(p.side, "ClearChildren");
    p.fields.clear();
    p.isPublic = p.direct = p.open = p.most = nullptr;
    std::erase_if(p.buttons, [](auto& b) {
        const int i = b.second;
        return i == ui::JoinIt || i == ui::Leave || i == ui::HostStart || i == ui::HostDifficulty || i == ui::HostTime;
    });
    auto text = [&](const std::wstring& t) { Put(p.side, Words(t, "CSS_BodyText_C", true), {8, 0, 8, 8}); };
    auto push = [&](const wchar_t* t, int id) {
        void* b = Button(t, id);
        Put(p.side, Sized(b, 0, 103), {-4, 8, 8, 8});  // as tall as the two lines on the left
        return b;
    };
    if (Hosting()) {
        Say(p.title, "SetDividerText", lang::T(L"servers.host.title", L"HOST"));
        Put(p.side, Option(lang::T(L"servers.host.public", L"Public"), Checkbox(s.isPublic, !s.hosting, &p.isPublic)));
        Put(p.side,
            Option(lang::T(L"servers.host.difficulty", L"Difficulty"),
                   Button(lang::T((L"diff." + std::to_wstring(s.difficulty)).c_str(), ui::kDifficulties[s.difficulty]),
                          ui::HostDifficulty)));
        if (s.isPublic) {
            Put(p.side, Option(lang::T(L"servers.host.time", L"Time limit"),
                               Button(s.minutes ? std::to_wstring(s.minutes) + L" MIN"
                                                : lang::T(L"servers.host.no_limit", L"NONE"),
                                      ui::HostTime)));
            if (s.viaSteam) {
                void* o = Option(lang::T(L"servers.host.direct", L"Allow direct connections"),
                                 Checkbox(s.direct, !s.hosting, &p.direct));
                Tip(o, lang::T(L"servers.host.direct_tip",
                               L"Routes traffic directly between you and your players when possible. This can "
                               L"improve the connection, but you and your players can see each other's IP"));
                Put(p.side, o);
            }
            Put(p.side,
                Option(lang::T(L"servers.host.open", L"Allow client mods"), Checkbox(s.open, !s.hosting, &p.open)));
        }
        if (s.isPublic && !s.hosting) {
            p.most = Make("W_Option_Slider_C");
            p.fresh = true;
            Put(p.side, Option(lang::T(L"servers.host.max_players", L"Max players"), Sized(p.most, 280, 0)));
            Put(p.side, Input(ui::FieldHostName, lang::T(L"servers.hint.host_name", L"Server name"), p.fields),
                {8, 12, 8, 12});
            Put(p.side, Input(ui::FieldHostPassword, lang::T(L"servers.hint.host_password", L"Password"), p.fields),
                {8, 0, 8, 12});
        }
        Put(p.side, New("SizeBox"), {}, Fill, VFill, 1);
        Put(p.side,
            Sized(Button(s.isPublic ? lang::T(L"servers.btn.start", L"START SERVER")
                                    : lang::T(L"servers.btn.play", L"PLAY"),
                         ui::HostStart),
                  0, 72),
            {8, 8, 8, 8});
    } else if (s.server >= 0 && s.server < int(g_ui.known.size())) {
        Say(p.title, "SetDividerText", s.serverTitle);
        if (!s.serverAbout.empty()) text(s.serverAbout);
        void* mods = New("ScrollBox");
        for (auto& m : g_ui.known[size_t(s.server)].info.mods) {
            const Mod* x = needs::Find(Wide(m.id));
            const bool have = (x && Utf8(x->version) == m.version) || share::Have(g_root, m.id, m.hash);
            void *all = New("Overlay"), *line = New("HorizontalBox"), *about = New("VerticalBox");
            Put(line, Sized(Shot(Texture(x ? x->id : L"unknown", x ? x->name : L"?", x ? x->thumb : L"")), 44, 44),
                {6, 0, 0, 0}, Left, Middle);
            Put(about, Words(Wide(m.name), "CSS_Inventory_Title_C"));
            Put(about, Words(Wide(m.version), "CSS_BodyText_14_C"));
            Put(line, about, {14, 0, 8, 0}, Fill, Middle, 1);
            if (!have) {
                void* t = Words(m.hash.empty() ? lang::T(L"servers.mod.by_hand", L"BY HAND")
                                : x            ? lang::T(L"servers.mod.update", L"UPDATE")
                                               : lang::T(L"servers.mod.download", L"DOWNLOAD"),
                                "CSS_BodyText_14_C");
                g.tints.push_back({t, m.hash.empty() ? kAlarm : kScript});
                Put(line, t, {0, 0, 14, 0}, Right, Middle);
            }
            Put(all, Tint(1, 1, 1, 0.05f));
            Put(all, line);
            Put(mods, Sized(all, 0, 56), {0, 0, 12, 4});
        }
        Put(p.side, mods, {}, Fill, VFill, 1);
        if (g_ui.known[size_t(s.server)].direct && !s.inSession) {
            void* t = Words(lang::T(L"servers.direct", L"Direct connection"), "CSS_BodyText_C");
            Tip(t, lang::T(L"servers.direct_tip", L"The host can see your IP"));
            Put(p.side, t, {8, 8, 8, 8}, Center);
        }
        if (s.needsPassword && !s.inSession)
            Put(p.side, Input(ui::FieldPassword, lang::T(L"servers.hint.password", L"Password"), p.fields),
                {0, 8, 12, 8});
        if (s.inSession)
            push(lang::T(L"servers.btn.leave", L"LEAVE"), ui::Leave);
        else
            Enable(push(lang::T(L"servers.btn.join", L"JOIN"), ui::JoinIt), s.canJoin);
    } else {
        Say(p.title, "SetDividerText", L" ");
        if (s.inSession) push(lang::T(L"servers.btn.leave", L"LEAVE"), ui::Leave);
    }
}

static void Titled(void* w, const char* set, const std::wstring& t) {
    Say(w, set, t);
    p.late.push_back({w, set, t});
}

static void Section(void* to, const wchar_t* title, const std::vector<SyncRow>& rows, bool pictures) {
    if (rows.empty()) return;
    void* h = Make("WBP_Inventory_Divider_C");
    Titled(h, "SetDividerText", std::wstring(title) + L"  " + std::to_wstring(rows.size()));
    Put(to, h, {0, 4, 12, 8});
    void* unknown = nullptr;
    for (auto& r : rows) {
        void *all = New("Overlay"), *line = New("HorizontalBox"), *text = New("VerticalBox");
        if (pictures) {
            void* shot = r.id.empty() ? Shot(unknown ? unknown : unknown = Texture(L"unknown", L"?", L""))
                                      : Shot(Texture(r.id, r.name, r.thumb));
            if (shot) Put(line, Sized(shot, 44, 44), {6, 0, 0, 0}, Left, Middle);
        }
        Put(text, Words(r.name, "CSS_Inventory_Title_C"));
        if (!r.detail.empty()) Put(text, Words(r.detail, "CSS_BodyText_14_C"));
        Put(line, Cell(text, 0), {14, 0, 8, 0}, Fill, Middle, 1);
        if (!r.right.empty()) {
            void* right = Words(r.right, "CSS_BodyText_14_C");
            if (r.bad) g.tints.push_back({right, kBad});
            Put(line, right, {0, 0, 14, 0}, Right, Middle);
        }
        Put(all, Tint(1, 1, 1, 0.05f));
        Put(all, line);
        Put(to, Sized(all, 0, 56), {0, 0, 12, 4});
    }
}

constexpr float kBar = 640;

static void Question() {
    const auto& s = g_ui.s;
    p.bar = p.progress = nullptr;
    Ask(p.window, "ClearChildren");
    p.late.clear();
    std::erase_if(p.buttons, [](auto& b) { return b.second == ui::Yes || b.second == ui::No; });
    Show(p.veil, Asking());
    if (!Asking()) return;
    void *box = New("VerticalBox"), *head = Make("W_Header_Popup_C"), *row = New("HorizontalBox"), *body;
    Titled(head, "SetText", g_ui.syncing ? lang::T(L"dlg.sync_mods", L"SYNC MODS") : s.dialogTitle);
    Put(box, head);
    float width = 760, height = 0;
    const bool ready = !s.dialogYes.empty();
    if (g_ui.syncing) {
        const Plan& q = g_ui.plan;
        body = New("HorizontalBox");
        const bool l = !q.get.empty() || !q.enable.empty() || !q.core.empty(),
                   r = !q.disable.empty() || !q.change.empty();
        width = l && r ? 1160.f : 700.f;
        height = 680;
        if (l) {
            void* c = New("ScrollBox");
            Section(c, lang::T(L"sync.core", L"C++ AND PAK"), q.core, true);
            Section(c, lang::T(L"sync.get", L"DOWNLOAD"), q.get, true);
            Section(c, lang::T(L"sync.enable", L"ENABLE"), q.enable, true);
            Put(body, c, {0, 0, r ? 16.f : 0.f, 0}, Fill, VFill, 1);
        }
        if (r) {
            void* c = New("ScrollBox");
            Section(c, lang::T(L"sync.disable", L"DISABLE"), q.disable, true);
            Section(c, lang::T(L"sync.change", L"SETTINGS"), q.change, false);
            Put(body, c, {l ? 16.f : 0.f, 0, 0, 0}, Fill, VFill, 1);
        }
    } else if (g_ui.down) {
        body = New("VerticalBox");
        void* bar = New("Overlay");
        Put(bar, Tint(1, 1, 1, 0.1f));
        Put(bar, p.bar = Sized(Tint(0.45f, 0.02f, 0.01f, 1), 1, 0), {}, Left);
        Put(body, Sized(bar, kBar, 14), {0, 12, 0, 12}, Center);
        Put(body, p.progress = Words(L" ", "CSS_BodyText_C"), {0, 4, 0, 4}, Center);
        p.progressText.clear();
    } else {
        body = New("VerticalBox");
        for (auto& t : s.dialog) Put(body, Words(t.empty() ? L" " : t, "CSS_BodyText_C", true), {0, 4, 0, 4}, Center);
    }
    Put(box, body, {24, 24, 24, 16}, Fill, VFill, height > 0 ? 1.f : 0.f);
    if (ready || g_ui.syncing) {
        void* yes = Button(ready ? s.dialogYes : lang::T(L"servers.btn.sync_join", L"SYNC & JOIN"), ui::Yes);
        Enable(yes, ready);
        Put(row, yes, {8, 0, 8, 0});
    }
    Put(row, Button(g_ui.syncing ? lang::T(L"servers.btn.cancel", L"CANCEL") : s.dialogNo, ui::No), {8, 0, 8, 0});
    Put(box, row, {0, 0, 0, 24}, Center);
    Put(p.window, Sized(Paper(box, {}), width, height));
}

static void Reset() { p = {}; }

static void* Build() {
    p.root = New("CanvasPanel");
    void* shade = Tint(0, 0, 0, 0.55f);
    Show(shade, true, NoHit);
    Place(p.root, shade, 0, 0, 0, 0, 0, 0, 1, 1);
    void *left = New("VerticalBox"), *right = New("VerticalBox"), *below = New("HorizontalBox");
    Place(p.root, left, 80, 48, 680, 90, 0, 0, 1, 1);
    Place(p.root, right, -80, 48, 540, 90, 1, 0, 1, 1, 1);
    const auto& s = g_ui.s;
    p.head = New("HorizontalBox");
    auto head = [&](const wchar_t* t, int id) {
        void* title = New("HorizontalBox");
        Put(title, Words(t, "CSS_BodyText_C"), {}, Left, Middle);
        void* arrow = Tint(1, 1, 1, 1);
        Ask(arrow, "SetBrushFromTexture",
            panel::Picture(L"/Game/Environments/Materials/Legacy/UI/Icon_Triangle_128_01"), false);
        Put(title, p.arrows[id] = Sized(arrow, 14, 14), {6, 0, 0, 0}, Left, Middle);
        void* c = Plate(Cell(title, 0), id, s.sort == id, 38);
        p.titles[id] = title;
        if (id == ui::SortName) return void(Put(p.head, c, {}, Fill, VFill, 1));
        const size_t i = size_t(id - ui::SortAddress);
        void *all = New("Overlay"), *grip = Tint(1, 1, 1, 0), *line = Tint(1, 1, 1, 0.15f);
        Put(all, c);
        Put(all, p.grips[i] = Sized(grip, 12, 0), {}, Left);
        Put(all, Sized(line, 2, 0), {0, 10, 0, 10}, Left);
        Show(grip, true);
        Show(line, true, NoHit);
        Ask(grip, "SetCursor", uint8_t(3));  // <->
        Put(p.head, p.heads[i] = Sized(all, s.columns[i] + (id == ui::SortPing ? 24 : 0), 0), {10, 0, 0, 0});
    };
    head(lang::T(L"servers.col.server", L"SERVER"), ui::SortName);
    head(lang::T(L"servers.col.address", L"ADDRESS"), ui::SortAddress);
    head(lang::T(L"servers.col.map", L"MAP"), ui::SortMap);
    head(lang::T(L"servers.col.players", L"PLAYERS"), ui::SortPlayers);
    head(lang::T(L"servers.col.ping", L"PING"), ui::SortPing);
    Put(left, p.head, {0, 0, 12, 4});
    p.views = New("HorizontalBox");
    for (auto& [t, id] : {std::pair{lang::T(L"servers.view.grid", L"Grid"), ui::HostGrid},
                          std::pair{lang::T(L"servers.view.list", L"List"), ui::HostList}}) {
        void* c = Sized(Plate(Blocks(id == ui::HostGrid ? 2 : 1), id, false, 38), 48, 0);
        Tip(c, t);
        Put(p.views, c, {0, 0, 4, 0});
    }
    Show(p.views, false);
    Put(left, p.views, {kEdge, 0, 12, 0});
    p.list = New("ScrollBox");
    Put(left, p.list, {}, Fill, VFill, 1);
    p.filters = New("HorizontalBox");
    Put(p.filters, p.maxPing = Button(L" ", ui::FilterPing), {0, 0, 12, 0}, Left, Middle);
    for (auto& [t, on, w] :
         {std::tuple{lang::T(L"servers.filter.full", L"Not full"), s.notFull, &p.notFull},
          std::tuple{lang::T(L"servers.filter.empty", L"Has players"), s.hasPlayers, &p.hasPlayers},
          std::tuple{lang::T(L"servers.filter.locked", L"No password"), s.noPassword, &p.noPassword}}) {
        Put(p.filters, Checkbox(on, true, w), {12, 0, 0, 0}, Left, Middle);
        Put(p.filters, Words(t, "CSS_BodyText_C"), {10, 0, 12, 0}, Left, Middle);
    }
    Put(p.filters, Input(ui::FieldSearch, lang::T(L"servers.hint.search", L"Search"), p.fixed, 38), {12, 0, 0, 0}, Fill,
        Middle, 1);
    Put(left, p.filters, {0, 8, 12, 0});
    p.address = Sized(Input(ui::FieldAddress, lang::T(L"servers.hint.address", L"Address"), p.fixed), 320, 0);
    Put(below, p.address, {0, 8, 8, 8}, Left, Middle);
    p.add = Button(lang::T(L"servers.btn.add", L"ADD"), ui::Add);
    p.refresh = Button(lang::T(L"servers.btn.refresh", L"REFRESH"), ui::Refresh);
    p.host = Button(lang::T(L"servers.btn.host", L"HOST"), ui::TabHost);
    p.back = Button(lang::T(L"servers.btn.back", L"BACK"), ui::TabServers);
    for (void* b : {p.add, p.refresh, p.back}) Put(below, b, {0, 8, 8, 8});
    p.status = Words(L"", "CSS_BodyText_C");
    Put(below, p.status, {12, 0, 0, 0}, Left, Middle, 1);
    Put(below, p.host, {8, 8, 12, 8});
    Put(left, below);
    p.title = Heading(L"");
    Put(right, p.title, {0, 0, 0, 16});
    p.side = New("VerticalBox");
    Put(right, p.side, {}, Fill, VFill, 1);
    p.menu = New("Overlay");
    p.menuSlot = Place(p.root, p.menu, 0, 0, 0, 0, 0, 0, 0, 0);
    Ask(p.menuSlot, "SetAutoSize", true);
    p.veil = New("Overlay");
    p.window = New("Overlay");
    void* blur = New("BackgroundBlur");
    Ask(blur, "SetBlurStrength", 10.f);
    Put(p.veil, blur);
    Put(p.veil, Tint(0, 0, 0, 0.5f));
    Put(p.veil, p.window, {}, Center, Middle);
    Show(p.veil, false);
    Place(p.root, p.veil, 0, 0, 0, 0, 0, 0, 1, 1);
    p.over = p.root;
    return p.root;  // without a parent the game throws it away
}

// the edge between two columns moves, the others stay put
static std::array<float, 4> Moved(std::array<float, 4> c, int edge, float by) {
    const size_t i = size_t(edge);
    const float all = c[0] + c[1] + c[2] + c[3];
    by = std::min(by, c[i] - ui::kNarrow);
    by = std::max(by, i ? ui::kNarrow - c[i - 1] : all - ui::kAllColumns);
    c[i] -= by;
    if (i) c[i - 1] += by;
    return c;
}

static void CloseMenu() {
    std::erase_if(p.buttons, [](auto& b) { return b.second == ui::Pin; });
    Ask(p.menu, "ClearChildren");
}

static float Unit() {
    RECT r{0, 0, 1920, 1080};
    GetClientRect(g_window, &r);
    return std::max(1920.f / float(std::max(1L, r.right)), 1080.f / float(std::max(1L, r.bottom)));
}

static void OpenMenu() {
    const auto d = std::exchange(drag::g_now, {});
    CloseMenu();
    if (Hosting() || Asking() || !drag::Over(p.list, d.x, d.from)) return;
    const auto row = std::find_if(p.buttons.begin(), p.buttons.end(),
                                  [&](auto& b) { return b.second >= ui::Server && drag::Over(b.first, d.x, d.from); });
    if (row == p.buttons.end()) return;
    Click(row->second);
    const bool on = g_ui.known[size_t(g_ui.s.server)].saved;
    void* pin = Words(on ? lang::T(L"servers.unpin", L"Unpin") : lang::T(L"servers.pin", L"Pin"), "CSS_BodyText_C");
    Put(p.menu, Sized(Paper(Plate(pin, ui::Pin, false, 40), {4, 4, 4, 4}), 180, 0));

    struct {
        double x, y;
    } at{(d.x - drag::Box(p.root)[0]) * Unit(), (d.from - drag::Box(p.root)[1]) * Unit()};

    Ask(p.menuSlot, "SetPosition", at);
}

static void Resize() {
    static std::array<float, 4> from;
    auto& d = drag::g_now;
    auto& s = g_ui.s;
    if (!std::exchange(d.looked, true)) {
        if (!drag::Over(p.menu, d.x, d.from)) CloseMenu();
        from = s.columns;
        for (int i = 0; i < 4 && !Hosting() && !Asking(); ++i)
            if (drag::Over(p.grips[size_t(i)], d.x, d.from)) d.row = i;
    }
    if (d.row < 0) {
        d = {};
        return;
    }
    s.columns = Moved(from, d.row, float(d.across - d.x) * Unit());
    for (size_t i = 0; i < 4; ++i) {
        Ask(p.heads[i], "SetWidthOverride", s.columns[i] + (i == 3 ? 24 : 0));
        for (void* c : p.cells[i]) Ask(c, "SetWidthOverride", s.columns[i]);
    }
    if (!d.up) return;
    d = {};
    std::wstring t;
    for (float c : s.columns) t += std::to_wstring(int(c)) + L" ";
    WritePrivateProfileStringW(L"Browser", L"Columns", t.c_str(), MainIni().c_str());
    g_mainStamp = Stamp(MainIni());
}

static bool Clicked(void* button) {
    static int last;
    static ULONGLONG at;
    const auto i = p.buttons.find(button);
    if (i == p.buttons.end()) return false;
    const int id = i->second;
    const ULONGLONG now = GetTickCount64();
    const auto& s = g_ui.s;
    const bool twice = id == last && now - at < 450;
    last = id;
    at = now;
    if (id >= ui::Server && id < ui::Map && id == ui::Server + s.server) {
        if (twice && s.canJoin && (!s.needsPassword || !s.password.empty())) g_clicked.push_back(ui::JoinIt);
        return true;
    }
    g_clicked.push_back(id);
    return true;
}

static void Questions(void* root) {
    const auto& s = g_ui.s;
    if (p.over != root) {
        p.over = root;
        Place(root, p.veil, 0, 0, 0, 0, 0, 0, 1, 1);
    }
    for (auto& l : std::exchange(p.late, {})) Say(l.w, l.set, l.text);
    std::wstring key;
    if (Asking() && g_ui.down)
        key = L"down";
    else if (Asking()) {
        key = (g_ui.syncing ? L"+" : L"?") + s.dialogTitle + s.dialogYes;
        for (auto& l : s.dialog) key += L"|" + l;
    }
    if (key != p.askKey) {
        p.askKey = key;
        Question();
    }
    if (g_ui.down && p.progress && !s.dialog.empty() && s.dialog[0] != p.progressText) {
        p.progressText = s.dialog[0];
        Say(p.progress, "SetText", p.progressText);
        Ask(p.bar, "SetWidthOverride",
            std::max(1.f, float(kBar * std::min(1.0, double(g_ui.down->done) /
                                                         double(std::max<uint64_t>(1, g_ui.down->total))))));
    }
}

static void Left() {
    const bool was = std::exchange(p.mods, false);
    if (p.active) CloseMenu();
    if ((std::exchange(p.active, false) || was) && Asking()) Click(ui::No);
}  // another tab: forget any open question

static void Tick() {
    auto& s = g_ui.s;
    const bool came = !std::exchange(p.active, true), asked = std::exchange(p.asked, false);
    if (came && !asked && Hosting()) Click(ui::TabServers);  // the tab is the list, CREATE SERVER goes to hosting
    if (came && GetTickCount64() - g_ui.refreshed > 5000) RefreshServers();
    for (auto* all : {&p.fixed, &p.fields})
        for (auto& f : *all) Sync(f);
    auto check = [](void* w, bool on, int id) {
        if (w && Ask(w, "IsChecked").get<bool>(0) != on) Click(id);
    };
    for (int id : std::exchange(g_clicked, {})) {
        Click(id);
        CloseMenu();
    }
    check(p.isPublic, s.isPublic, ui::HostPublic);
    check(p.direct, s.direct, ui::HostDirect);
    check(p.open, s.open, ui::HostOpen);
    check(p.notFull, s.notFull, ui::FilterFull);
    check(p.hasPlayers, s.hasPlayers, ui::FilterEmpty);
    check(p.noPassword, s.noPassword, ui::FilterLocked);
    if (p.most) {
        if (std::exchange(p.fresh, false)) {
            Ask(p.most, "SetMinValue", 2.0);
            Ask(p.most, "SetMaxValue", 16.0);
            Ask(p.most, "SetStep", 1.0);
            Say(p.most, "SetSuffix", L"");
            Ask(p.most, "SetValue", double(s.maxPlayers));
            p.shown = Ask(p.most, "GetValue").get<double>(0);
        } else if (const double v = Ask(p.most, "GetValue").get<double>(0); std::abs(v - p.shown) > 0.01) {
            p.shown = v;
            const int to = std::clamp(int(std::lround(v)), 2, 16);
            while (s.maxPlayers != to) Click(s.maxPlayers < to ? ui::HostMore : ui::HostLess);
        }
    }
    std::wstring key = !Hosting() ? L"servers" + std::to_wstring(s.sort) + (s.down ? L"-" : L"+") + L"<" +
                                        std::to_wstring(s.maxPing) + (s.notFull ? L"f" : L"") +
                                        (s.hasPlayers ? L"e" : L"") + (s.noPassword ? L"p" : L"") + s.search
                       : s.asList ? L"maps"
                                  : L"cards" + std::to_wstring(Columns());
    if (!Hosting())
        for (auto& k : g_ui.known) {
            key += L"|" + Wide(k.a.host) + std::to_wstring(k.a.port) + (k.saved ? L"s" : L"");
            if (k.ok)
                key += Wide(k.info.name) + L"/" + Wide(k.info.map) + L"/" + std::to_wstring(k.info.players) + L"/" +
                       std::to_wstring(k.info.max) + L"/" + std::to_wstring(k.info.ping) +
                       (k.info.password ? L"*" : L"");
            else
                key += k.busy ? L"..." : L"-";
        }
    if (key != p.listKey) {
        p.listKey = key;
        FillList();
        const bool h = Hosting();
        for (void* w : {p.head, p.filters, p.address, p.add, p.refresh, p.host}) Show(w, !h);
        Say(p.maxPing, "SetButtonText",
            s.maxPing ? lang::T(L"servers.col.ping", L"PING") + (L" < " + std::to_wstring(s.maxPing))
                      : lang::T(L"servers.filter.any_ping", L"ANY PING"));
        for (auto& [id, w] : p.arrows) {
            struct {
                double x, y;
            } way{1, s.down ? -1. : 1.};

            Show(w, id == s.sort, NoHit);
            Ask(w, "SetRenderScale", way);
        }
        Show(p.back, h);
        Show(p.views, h && Cards());
        for (auto& [w, id] : p.buttons)
            if (id == ui::HostList || id == ui::HostGrid) Mark(w, id == (s.asList ? ui::HostList : ui::HostGrid));
    } else
        for (auto& [w, id] : p.buttons)
            if (id >= ui::Server) Choose(w, id == (Hosting() ? ui::Map + s.map : ui::Server + s.server));
    for (auto& [w, id] : p.buttons)
        if (id >= ui::SortName && id <= ui::SortPing) {
            const bool over = Ask(w, "IsHovered").get<bool>(0);
            Ask(w, "SetRenderOpacity", over ? 0.4f : 0.f);
            Ask(p.titles[id], "SetRenderOpacity", over || id == s.sort ? 1.f : 0.6f);
        }
    if (Hosting())
        key = std::wstring(L"host") + (s.isPublic ? L"1" : L"0") + (s.hosting ? L"1" : L"0") +
              std::to_wstring(s.difficulty);
    else {
        key = std::to_wstring(s.server) + s.serverTitle + L"|" + s.serverAbout + (s.canJoin ? L"j" : L"") +
              (s.needsPassword ? L"p" : L"") + (s.inSession ? L"s" : L"");
        for (auto& m : s.serverMods) key += L"|" + m;
        if (s.server >= 0 && s.server < int(g_ui.known.size())) {
            const Known& k = g_ui.known[size_t(s.server)];
            key += std::wstring(k.direct ? L"|d" : L"|");
            for (auto& m : k.info.mods)
                if (const Mod* x = needs::Find(Wide(m.id))) key += L"|" + x->version;
        }
    }
    if (key != p.sideKey) {
        p.sideKey = key;
        FillSide();
    }
    Lift();
    Questions(p.root);
    if (s.status != p.statusText) {
        p.statusText = s.status;
        Say(p.status, "SetText", s.status);
    }
}
}

namespace page {
static bool Open(int id) {
    if (!Ready()) return false;
    g_stayHome = 0;
    auto& s = g_ui.s;
    s.tab = id;
    servers::p.asked = id != ui::TabMods;
    s.status.clear();
    if (id == ui::TabMods) s.modStatus.clear();
    g_menuDirty = true;
    Ask(g.header, "SelectTabByID", N(id == ui::TabMods ? "UnchainedMods" : "UnchainedServers"));
    return true;
}

// the row under the mouse follows it
static void Drag() {
    auto& d = drag::g_now;
    if (!d.down && !d.up && !d.right) return;
    if (Ready() && At<uint64_t>(g.header, off::TabsActive) == N("UnchainedServers"))
        return d.right ? servers::OpenMenu() : servers::Resize();
    d.right = false;
    if (!d.down && !d.up) return;
    if (!Ready() || At<uint64_t>(g.header, off::TabsActive) != N("UnchainedMods") || g_session.on ||
        servers::Asking()) {
        d = {};
        return;
    }
    const int n = drag::Step();
    if (n < 0) return;
    g_clicked.clear();
    TickMods();
}

static void Clicked(void* button) {
    g_stayHome = 0;
    if (!Ready() || servers::Clicked(button)) return;
    const auto i = g.buttons.find(button);
    if (i != g.buttons.end() && !(i->second >= ui::Mod && GetTickCount64() < drag::g_quiet))
        g_clicked.push_back(i->second);
}  // later, a button has to survive its own click

static void Tick() {
    if (!native::g_menu.home || !native::Alive()) {
        g_clicked.clear();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    static ULONGLONG listened;
    const bool speak = now - listened > 1000;
    if (speak) listened = now;
    if ((speak && NewLanguage()) || g.home != native::g_menu.home) {
        g = {};
        servers::Reset();
        g.home = native::g_menu.home;
        g_clicked.clear();
        g_polled = now + 200;
    }
    if (g.failed || now < g_polled) return;
    if (!g.root) {
        g_polled = now + 250;
        if (!Build(servers::Build)) return;
    }
    g_polled = now + 60;
    const uint64_t active = At<uint64_t>(g.header, off::TabsActive);
    if (now < g_stayHome && active != N("Home")) {
        g_stayHome = 0;
        Ask(g.header, "SelectTabByID", N("Home"));
        return;
    }
    if (active != N("UnchainedServers") && active != N("UnchainedMods")) servers::Left();
    if (active != N("UnchainedMods")) g.sure = false;
    if (active == N("UnchainedServers")) {
        Colour();
        servers::Tick();
    } else if (active == N("UnchainedMods")) {
        servers::p.active = false;
        servers::p.mods = true;
        static ULONGLONG looked;
        if (now - looked > 1000 && !drag::g_now.down) {
            looked = now;
            NoticeMods();
        }
        TickMods();
        servers::Questions(g.root);
    } else {
        g_clicked.clear();
        if (servers::Asking()) Open(ui::TabServers);  // an answer that came after leaving the tab
    }
}
}
