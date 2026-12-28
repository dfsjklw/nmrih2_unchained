// Shows messages and menus of mods in the game's own look: a small popup on the left with numbered lines, and plain
// lines of text below it.
#pragma once

namespace page::panel {
static const char* const kNeeded[] = {"CanvasPanel",
                                      "VerticalBox",
                                      "HorizontalBox",
                                      "Overlay",
                                      "SizeBox",
                                      "ScaleBox",
                                      "Image",
                                      "W_Header_Popup_C",
                                      "CommonTextBlock",
                                      "CSS_Inventory_Title_C",
                                      "CSS_BodyText_C",
                                      "Default__GameplayStatics",
                                      "Default__WidgetBlueprintLibrary"};

struct Text {
    void *box, *text;
    chat::Hud shown;
    bool missing = false;
};

static struct {
    Ref widget;
    void* world = nullptr;
    void *tree = nullptr, *player = nullptr, *window = nullptr, *head = nullptr, *list = nullptr, *said = nullptr;
    std::map<std::string, void*> parts;
    std::wstring menuKey, saidKey, title;
    std::map<std::wstring, Text> hud;
    void* root = nullptr;
    bool failed = false, cleared = false, covered = false;
    ULONGLONG next = 0;
} w;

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
            Log("messages: the game has no %s", n);
            return false;
        }
    return true;
}

// The helpers of the pages work on their own widgets; lend them ours meanwhile.
struct Lend {
    void *home = g.home, *tree = g.tree, *player = g.player;

    Lend() {
        std::swap(g.parts, w.parts);
        g.home = w.player;
        g.tree = w.tree;
        g.player = w.player;
    }

    ~Lend() {
        std::swap(g.parts, w.parts);
        g.home = home;
        g.tree = tree;
        g.player = player;
    }
};

// Any small widget of the game, with its contents replaced by ours before it is first drawn.
static bool Build(void* player) {
    w.player = player;
    if (!Find()) return false;
    Lend lend;
    void* made = Make("W_Header_Popup_C");
    if (!made) return false;
    const uint64_t cls = N("WidgetTree");
    w.tree = native::Each([&](void* o, char*) { return native::ClassOf(o) == cls && native::Outer(o) == made; });
    if (!w.tree) return false;
    g.tree = w.tree;
    void *root = New("CanvasPanel"), *column = New("VerticalBox");
    w.window = New("Overlay");
    w.said = New("VerticalBox");
    if (!root || !column || !w.window || !w.said) return false;
    void* box = New("VerticalBox");
    w.head = Make("W_Header_Popup_C");
    w.list = New("VerticalBox");
    Put(box, w.head);
    Put(box, w.list, {20, 16, 20, 18});
    Put(w.window, Tint(0, 0, 0, 0.92f));
    Put(w.window, Tint(0.062f, 0.003f, 0, 1, "MI_UI_PopUp_NarratorBG"));
    Put(w.window, Tint(0, 0, 0, 0.5f, "MI_UI_PopUp_Background"));
    Put(w.window, box);
    Show(w.window, false);
    Put(column, Sized(w.window, 420, 0), {}, Left);
    Put(column, w.said, {0, 12, 0, 0}, Left);
    Place(root, column, 48, 0, 640, 0, 0, 0.5, 0, 0.5);

    struct {
        double x, y;
    } middle{0, 0.5};

    Ask(At<void*>(column, off::WidgetSlot), "SetAlignment", middle);
    Ask(At<void*>(column, off::WidgetSlot), "SetAutoSize", true);
    w.root = root;
    w.hud.clear();
    At<void*>(w.tree, off::RootWidget) = root;
    Ask(made, "SetVisibility", uint8_t(NoHit));
    Ask(made, "AddToViewport", -1);
    w.widget = made;
    w.menuKey = w.saidKey = w.title = L"";
    return true;
}

// "\1<width> <height> <opacity> [/Game/... picture]": a plain box or a picture in place of words, in pixels of a 1080
// line screen.
static void* Picture(const std::wstring& path) {
    if (!path.starts_with(L"/Game/") || path.find(L"..") != path.npos) return nullptr;
    const size_t s = path.rfind(L'/');
    const std::wstring full = path.find(L'.', s) == path.npos ? path + L"." + path.substr(s + 1) : path;
    void* any = Game<void* (*)()>(off::MaterialClass)();
    void* cls = static_cast<char*>(At<void**>(any, off::ClassChain)[0]) - off::ClassChain;
    void* o = Game<void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*)>(
        off::StaticLoadObject)(cls, nullptr, full.c_str(), nullptr, 0, nullptr, true, nullptr);
    const uint64_t c = o ? native::ClassOf(o) : 0;
    return c == N("Texture2D") || c == N("Material") || c == N("MaterialInstanceConstant") ? o : nullptr;
}

static void FillBox(Text& t, const chat::Hud& want, bool fresh) {
    float wide = 0, high = 0, solid = 1;
    wchar_t path[200]{};
    swscanf_s(want.text.c_str() + 1, L"%f %f %f %199s", &wide, &high, &solid, path, 200);
    wide = std::clamp(wide, 0.f, 4000.f);
    high = std::clamp(high, 0.f, 4000.f);
    if (fresh) {
        t.box = New("SizeBox");
        t.text = New("Image");
        void* o = Picture(path);
        t.missing = path[0] && !o;
        if (o)
            Ask(t.text, native::ClassOf(o) == N("Texture2D") ? "SetBrushFromTexture" : "SetBrushFromMaterial", o,
                false);
        Put(t.box, t.text);
        Place(w.root, t.box, 0, 0, 0, 0, want.x, want.y, want.x, want.y);
        Ask(At<void*>(t.box, off::WidgetSlot), "SetAutoSize", true);
    }
    Ask(t.box, "SetWidthOverride", wide);
    Ask(t.box, "SetHeightOverride", high);
    auto lin = [](uint32_t c) { return std::pow(float(c & 255) / 255, 2.2f); };

    struct {
        float c[4];
    } c{{lin(want.rgb >> 16), lin(want.rgb >> 8), lin(want.rgb), t.missing ? 0.f : std::clamp(solid, 0.f, 1.f)}};

    Ask(t.text, "SetColorAndOpacity", c);
}

static std::wstring PathOf(const std::wstring& t) {
    const size_t p = t.find(L'/');
    return p == t.npos ? L"" : t.substr(p);
}

static void FillHud() {
    std::erase_if(w.hud, [](auto& h) {
        if (chat::g_hud.count(h.first)) return false;
        Ask(h.second.box, "RemoveFromParent");
        return true;
    });
    for (auto& [name, want] : chat::g_hud) {
        const bool box = want.text.starts_with(L'\1');
        if (const auto old = w.hud.find(name);
            old != w.hud.end() && (old->second.shown.text.starts_with(L'\1') != box ||
                                   (box && PathOf(old->second.shown.text) != PathOf(want.text)))) {
            Ask(old->second.box, "RemoveFromParent");
            w.hud.erase(old);
        }
        auto [it, fresh] = w.hud.try_emplace(name);
        auto& t = it->second;
        if (!fresh && t.shown == want) continue;
        const bool moved = fresh || t.shown.x != want.x || t.shown.y != want.y;
        if (box)
            FillBox(t, want, fresh);
        else if (fresh) {
            t.box = New("ScaleBox");
            Ask(t.box, "SetStretch", uint8_t(7));
            t.text = Words(want.text, "CSS_Inventory_Title_C");
            Put(t.box, t.text);
            Place(w.root, t.box, 0, 0, 0, 0, want.x, want.y, want.x, want.y);
            Ask(At<void*>(t.box, off::WidgetSlot), "SetAutoSize", true);
        }
        void* slot = At<void*>(t.box, off::WidgetSlot);
        if (moved) {
            struct {
                double a[4];
            } at{{want.x, want.y, want.x, want.y}};

            Ask(slot, "SetAnchors", at);

            struct {
                double x, y;
            } middle{0.5, 0.5};

            Ask(slot, "SetAlignment", middle);
        }
        if (box) {
            t.shown = want;
            continue;
        }
        if (fresh || t.shown.size != want.size) Ask(t.box, "SetUserSpecifiedScale", want.size);
        if (!fresh && t.shown.text != want.text) Say(t.text, "SetText", want.text);
        if (fresh || t.shown.rgb != want.rgb) {
            auto lin = [](uint32_t c) { return std::pow(float(c & 255) / 255, 2.2f); };

            struct {
                float c[4];
                uint8_t rule, pad[3];
            } c{{lin(want.rgb >> 16), lin(want.rgb >> 8), lin(want.rgb), 1}, 0, {}};

            Ask(t.text, "SetColorAndOpacity", c);
        }
        t.shown = want;
    }
}

static void Fill() {
    FillHud();
    std::wstring key;
    if (chat::g_panelOwner) {
        key = L"+";
        for (auto& l : chat::g_lines) key += std::to_wstring(l.key) + (l.enabled ? L" " : L"-") + l.text + L"\n";
    }
    if (key != w.menuKey) {
        w.menuKey = key;
        Show(w.window, !key.empty(), NoHit);
        Ask(w.list, "ClearChildren");
        bool apart = false;
        for (auto& l : chat::g_lines) {
            const bool gap = !apart && (l.key == 8 || l.key == 0);
            apart |= gap;
            void* row = New("HorizontalBox");
            Put(row, Sized(Words(std::to_wstring(l.key), "CSS_BodyText_C"), 32, 0), {}, Left, Middle);
            Put(row, Words(l.text, "CSS_Inventory_Title_C"), {}, page::Fill, Middle, 1);
            if (!l.enabled) Ask(row, "SetRenderOpacity", 0.35f);
            Put(w.list, row, {0, gap ? 14.f : 3.f, 0, 3});
        }
    }
    if (chat::g_title != w.title) {
        w.title = chat::g_title;
        if (!w.title.empty()) Say(w.head, "SetText", w.title);
    }
    key.clear();
    for (auto& s : chat::g_said) key += s.text + L"\n";
    if (key == w.saidKey) return;
    w.saidKey = key;
    Ask(w.said, "ClearChildren");
    for (auto& s : chat::g_said) {
        void* line = New("Overlay");
        Put(line, Tint(0, 0, 0, 0.55f));
        Put(line, Words(s.text, "CSS_BodyText_C"), {12, 5, 12, 5});
        Put(w.said, line, {0, 0, 0, 3}, Left);
    }
}

static void Tick() {
    const ULONGLONG now = GetTickCount64();
    void* const world = World();
    if (world != w.world) {
        w = {};
        w.world = world;
        w.next = now + 500;
    }
    if (w.failed || now < w.next) return;
    void *c, *m;
    void* const pc = !AtTitle() && ApiPlayer(&c, &m) ? At<void*>(c, off::PawnController) : nullptr;
    // The game's own menus show the pointer, so we hide ours over them.
    if (const bool menu = pc && At<uint8_t>(pc, off::ShowMouseCursor) & 1; pc && menu != w.covered) {
        w.covered = menu;
        if (menu) native::NoAssignments();
        if (w.widget) Show(w.widget.o, !menu, NoHit);
    }
    if (pc && !w.cleared) {
        w.cleared = true;
        native::NoAssignments();
    }
    if (!w.widget) {
        if (!pc || (chat::g_said.empty() && !chat::g_panelOwner && chat::g_hud.empty())) return;
        w.parts.clear();
        if (!Build(pc)) {
            w.failed = true;
            Log("messages cannot be shown");
            return;
        }
    }
    Lend lend;
    Fill();
}
}  // namespace page::panel
