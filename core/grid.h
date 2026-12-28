// Squares to click on during a match, such as what is in a backpack next to what is in the pockets. Made of the game's
// own plates, headers and item icons.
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
                                      "W_Header_Popup_C",
                                      "CommonTextBlock",
                                      "CSS_BodyText_14_C",
                                      "Default__GameplayStatics",
                                      "Default__WidgetBlueprintLibrary"};

static struct {
    Ref widget;
    void *world = nullptr, *pc = nullptr, *tree = nullptr, *row = nullptr;
    std::map<std::string, void*> parts;
    std::map<void*, int> cells;
    std::vector<int> clicked;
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

static void Mouse(bool on) {  // the pointer, and whether the game or the widgets get the input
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

static void* Square(const chat::Cell* c, int id) {
    void* all = New("Overlay");
    Put(all, Tint(0, 0, 0, 0.55f));
    if (!c) return Sized(all, 112, 112);
    void* plate = Make("W_ButtonBase_C");
    Say(plate, "SetButtonText", L" ");
    Put(all, plate);
    w.cells[plate] = id;
    void* over = New("VerticalBox");
    if (c->icon) {
        void *i = New("Image"), *fit = New("ScaleBox");
        Ask(i, native::ClassOf(c->icon) == N("Texture2D") ? "SetBrushFromTexture" : "SetBrushFromMaterial", c->icon,
            true);
        Put(fit, i, {}, Center, Middle);
        Put(over, Sized(fit, 72, 60), {0, 10, 0, 0}, Center, Middle, 1);
    }
    void* name = Words(c->text, "CSS_BodyText_14_C", true);
    Ask(name, "SetJustification", uint8_t(1));
    Put(over, name, {6, 2, 6, 8}, Fill, Bottom, c->icon ? 0.f : 1.f);
    Show(over, true, NoHit);
    Put(all, over);
    return Sized(all, 112, 112);
}

static void Fill() {
    Ask(w.row, "ClearChildren");
    w.cells.clear();
    int group = 0;
    const int count = int(chat::g_grid.size()), across = count > 2 ? (count + 1) / 2 : count;
    std::vector<void*> columns;  // more than two: in two rows
    for (auto& c : chat::g_grid) {
        void *window = New("Overlay"), *box = New("VerticalBox"), *head = Make("W_Header_Popup_C"),
             *squares = New("UniformGridPanel");
        Say(head, "SetText", c.title);
        Put(box, head);
        Put(box, squares, {16, 16, 16, 16}, Center, Top);
        Ask(squares, "SetSlotPadding", Pad{4, 4, 4, 4});
        Put(window, Tint(0, 0, 0, 0.92f));
        Put(window, Tint(0.062f, 0.003f, 0, 1, "MI_UI_PopUp_NarratorBG"));
        Put(window, Tint(0, 0, 0, 0.5f, "MI_UI_PopUp_Background"));
        Put(window, box);
        const int have = int(c.cells.size()), least = std::max({have, c.slots, 4}), wide = least > 20 ? 6 : 4,
                  n = c.slots ? least : (least + wide - 1) / wide * wide;
        for (int i = 0; i < n; ++i)
            Ask(squares, "AddChildToUniformGrid", Square(i < have ? &c.cells[size_t(i)] : nullptr, group * 1000 + i),
                i / wide, i % wide);
        if (group < across) {
            columns.push_back(New("VerticalBox"));
            Put(w.row, columns.back(), {group ? 24.f : 0.f, 0, 0, 0}, Left, Top);
        }
        Put(columns[size_t(group % across)], window, {0, group < across ? 0.f : 24.f, 0, 0}, page::Fill, Top);
        ++group;
    }
    w.shown = chat::g_grid;
}

static bool Clicked(void* button) {
    const auto i = w.cells.find(button);
    if (i == w.cells.end() || !chat::g_gridOwner) return false;
    w.clicked.push_back(i->second);
    return true;
}  // handled later: a button must survive its own click

static void Close() {
    if (void* o = w.widget) {
        Lend lend;
        Mouse(false);
        Ask(o, "RemoveFromParent");
    }
    w.widget = nullptr;
    w.cells.clear();
    w.clicked.clear();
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
    for (int id : std::exchange(w.clicked, {}))
        if (chat::g_gridOwner) Send(*static_cast<Mod*>(chat::g_gridOwner), UC_GRID, id);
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
    Lend lend;
    if (fresh || w.shown != chat::g_grid) Fill();
    if (fresh) Mouse(true);
}
}  // namespace page::grid
