#pragma once

namespace page::grid {
static const char* const kNeeded[] = {"CanvasPanel",
                                      "VerticalBox",
                                      "HorizontalBox",
                                      "Overlay",
                                      "SizeBox",
                                      "ScaleBox",
                                      "Image",
                                      "UniformGridPanel",
                                      "W_ButtonBase_C",
                                      "W_Button_Primary_C",
                                      "W_Header_Popup_C",
                                      "CommonTextBlock",
                                      "CSS_BodyText_14_C",
                                      "CSS_Inventory_Title_C",
                                      "Default__GameplayStatics",
                                      "Default__WidgetBlueprintLibrary"};

static constexpr double kHold = 350;  // ms

struct Slot {
    int id;
    void *edge, *fill;
    bool over = false, down = false, done = false;
    ULONGLONG since = 0;
};

static struct {
    Ref widget;
    void *world = nullptr, *pc = nullptr, *tree = nullptr, *row = nullptr;
    std::map<std::string, void*> parts;
    std::map<void*, Slot> cells;
    void* close = nullptr;
    bool closing = false;
    std::vector<chat::Cells> shown;
    bool failed = false;
} w;

struct Lend {
    void *home = g.home, *tree = g.tree, *player = g.player;

    Lend() {
        std::swap(g.parts, w.parts);
        g.home = g.player = w.pc;
        g.tree = w.tree;
    }

    ~Lend() {
        std::swap(g.parts, w.parts);
        g.home = home;
        g.tree = tree;
        g.player = player;
    }
};

static bool Find() {
    std::map<uint64_t, const char*> want;
    for (auto* n : kNeeded) want[N(n)] = n;
    const uint64_t cls = N("Class"), bp = N("WidgetBlueprintGeneratedClass"), bpc = N("BlueprintGeneratedClass"),
                   material = N("MaterialInstanceConstant"), paper = N("MI_UI_PopUp_NarratorBG"),
                   fill = N("MI_UI_PopUp_Background");
    native::Each([&](void* o, char*) {
        const uint64_t n = native::NameOf(o);
        if ((n == paper || n == fill) && native::ClassOf(o) == material)
            w.parts[n == paper ? "MI_UI_PopUp_NarratorBG" : "MI_UI_PopUp_Background"] = o;
        if (const auto i = want.find(n); i != want.end()) {
            const uint64_t c = native::ClassOf(o);
            if (c == cls || c == bp || c == bpc || !strncmp(i->second, "Default__", 9)) w.parts[i->second] = o;
        }
        return false;
    });
    for (auto* n : kNeeded)
        if (!w.parts.count(n)) {
            Log("grid: the game has no %s", n);
            return false;
        }
    return true;
}

static void Mouse(bool on) {
    void* lib = Part("Default__WidgetBlueprintLibrary");
    auto& flag = At<uint8_t>(w.pc, off::ShowMouseCursor);
    flag = uint8_t(on ? flag | 1 : flag & ~1);
    if (on)
        Ask(lib, "SetInputMode_UIOnlyEx", w.pc, w.widget.o, uint8_t(0), true);
    else {
        Ask(lib, "SetInputMode_GameOnly", w.pc, true);
        Ask(lib, "SetFocusToGameViewport");
    }
}

static bool Build(void* pc) {
    w.pc = pc;
    w.parts.clear();
    if (!Find()) return false;
    Lend lend;
    void* made = Make("W_Header_Popup_C");
    if (!made) return false;
    const uint64_t cls = N("WidgetTree");
    w.tree = native::Each([&](void* o, char*) { return native::ClassOf(o) == cls && native::Outer(o) == made; });
    if (!w.tree) return false;
    g.tree = w.tree;
    void *root = New("CanvasPanel"), *shade = Tint(0, 0, 0, 0.5f);
    w.row = New("HorizontalBox");
    if (!root || !shade || !w.row) return false;
    Place(root, shade, 0, 0, 0, 0, 0, 0, 1, 1);
    Place(root, w.row, 0, 0, 0, 0, 0.5, 0.5, 0.5, 0.5);

    struct {
        double x, y;
    } middle{0.5, 0.5};

    Ask(At<void*>(w.row, off::WidgetSlot), "SetAlignment", middle);
    Ask(At<void*>(w.row, off::WidgetSlot), "SetAutoSize", true);
    At<void*>(w.tree, off::RootWidget) = root;
    Ask(made, "SetVisibility", uint8_t(Shown));
    Ask(made, "AddToViewport", 50);
    w.widget = made;
    w.shown.clear();
    return true;
}

static void Color(void* image, float red, float green, float blue, float a) {
    struct {
        float c[4];
    } c{{red, green, blue, a}};

    Ask(image, "SetColorAndOpacity", c);
}

static void Scale(void* image, double y) {
    struct {
        double x, y;
    } v{1, y};

    Ask(image, "SetRenderScale", v);
}

static void* Square(const chat::Cell* c, int id) {
    void* all = New("Overlay");
    if (!c) return Sized(all, 124, 124);
    void *edge = Tint(0.75f, 0.75f, 0.75f, 1), *fill = Tint(0.3f, 0.008f, 0.004f, 1), *plate = Make("W_ButtonBase_C");
    Put(all, edge);
    Put(all, Tint(0.004f, 0.004f, 0.004f, 1), {2, 2, 2, 2});
    Put(all, fill, {2, 2, 2, 2});

    struct {
        double x, y;
    } foot{0.5, 1};

    Ask(fill, "SetRenderTransformPivot", foot);
    Scale(fill, 0);
    void* over = New("VerticalBox");
    if (c->icon) {
        void *i = New("Image"), *fit = New("ScaleBox");
        Ask(i, native::ClassOf(c->icon) == N("Texture2D") ? "SetBrushFromTexture" : "SetBrushFromMaterial", c->icon,
            true);
        Put(fit, i, {}, Center, Middle);
        Put(over, Sized(fit, 92, 62), {0, 8, 0, 0}, Center, Middle, 1);
    }
    void* name = Words(c->text, "CSS_BodyText_14_C", true);
    Ask(name, "SetJustification", uint8_t(1));
    Put(over, name, {6, 2, 6, 7}, Fill, Bottom, c->icon ? 0.f : 1.f);
    Show(over, true, NoHit);
    Put(all, over);
    Say(plate, "SetButtonText", L" ");
    Ask(plate, "SetRenderOpacity", 0.f);
    Put(all, plate);
    w.cells[plate] = {id, edge, fill};
    return Sized(all, 124, 124);
}

static void Fill() {
    Ask(w.row, "ClearChildren");
    w.cells.clear();

    struct Shape {
        int have, slots, wide, rows;
    };

    std::vector<Shape> shapes;
    int tall = 0, low = 0;
    for (auto& c : chat::g_grid) {
        const int have = int(c.cells.size()), n = std::max({have, c.slots, 1}),
                  wide = chat::g_grid.size() == 1 ? 6 : std::max(2, (n + 5) / 6);
        shapes.push_back({have, n, wide, (n + wide - 1) / wide});
        tall = std::max(tall, shapes.back().rows);
        if (shapes.back().rows < shapes[size_t(low)].rows) low = int(shapes.size()) - 1;
    }
    w.close = Make("W_Button_Primary_C");
    Say(w.close, "SetButtonText", L"CLOSE");
    const bool room = tall - shapes[size_t(low)].rows > 1;
    void *all = New("VerticalBox"), *columns = New("HorizontalBox");
    for (int g = 0; g < int(shapes.size()); ++g) {
        const auto& c = chat::g_grid[size_t(g)];
        const Shape& s = shapes[size_t(g)];
        void *box = New("VerticalBox"), *squares = New("UniformGridPanel");
        std::wstring title = c.title;
        CharUpperBuffW(title.data(), DWORD(title.size()));
        if (!title.empty()) Put(box, Words(title, "CSS_Inventory_Title_C"), {0, 0, 0, 10}, Center, Top);
        Ask(squares, "SetSlotPadding", Pad{3, 3, 3, 3});
        for (int i = 0; i < std::max(s.slots, s.wide); ++i)
            Ask(squares, "AddChildToUniformGrid", Square(i < s.have ? &c.cells[size_t(i)] : nullptr, g * 1000 + i),
                i / s.wide, i % s.wide);
        Put(box, squares, {}, Center, Top);
        if (room && g == low) Put(box, w.close, {}, Center, Middle, 1);
        Put(columns, box, {g ? 26.f : 0.f, 0, 0, 0});
    }
    Put(all, columns, {}, Center, Top);
    if (!room) Put(all, w.close, {0, 18, 0, 0}, Center, Top);
    Put(w.row, Paper(all, {30, 22, 30, 28}));
    w.shown = chat::g_grid;
}

static bool Clicked(void* button) {
    if (!chat::g_gridOwner) return false;
    if (button == w.close) return w.closing = true;
    return w.cells.count(button) != 0;
}

// the one they held long enough, or -1
static int Held() {
    const ULONGLONG t = GetTickCount64();
    int got = -1;
    for (auto& [plate, s] : w.cells) {
        const bool over = Ask(plate, "IsHovered").get<bool>(0), down = over && Ask(plate, "IsPressed").get<bool>(0);
        if (over != s.over) {
            s.over = over;
            over ? Color(s.edge, 0.6f, 0.01f, 0.005f, 1) : Color(s.edge, 0.75f, 0.75f, 0.75f, 1);
        }
        if (down && !s.down) s.since = t;
        if (!down && s.down) Scale(s.fill, 0);
        if (!down) s.done = false;
        s.down = down;
        if (!down || s.done) continue;
        const double part = double(t - s.since) / kHold;
        Scale(s.fill, std::min(part, 1.0));
        if (part >= 1) {
            s.done = true;
            got = s.id;
        }
    }
    return got;
}

static void Close() {
    if (void* o = w.widget) {
        Lend lend;
        Mouse(false);
        Ask(o, "RemoveFromParent");
    }
    w.widget = nullptr;
    w.cells.clear();
    w.close = nullptr;
    w.closing = false;
    w.shown.clear();
}

static void Tick() {
    void* const world = World();
    if (world != w.world) {
        w = {};
        w.world = world;
        if (chat::g_gridOwner) CloseGrid(true);
        return;
    }
    if (std::exchange(w.closing, false) && chat::g_gridOwner) CloseGrid(true);
    void *c = nullptr, *m = nullptr;
    if (chat::g_gridOwner && (w.failed || !ApiPlayer(&c, &m) || !At<void*>(c, off::PawnController))) CloseGrid(true);
    if (!chat::g_gridOwner) {
        if (w.widget.o) Close();
        return;
    }
    const bool fresh = !static_cast<void*>(w.widget);
    if (fresh && !Build(At<void*>(c, off::PawnController))) {
        w.failed = true;
        w.widget = nullptr;
        CloseGrid(true);
        return;
    }
    int id;
    {
        Lend lend;
        if (fresh || w.shown != chat::g_grid) Fill();
        if (fresh) Mouse(true);
        id = Held();
    }
    if (id >= 0) Send(*static_cast<Mod*>(chat::g_gridOwner), UC_GRID, id);
}
}
