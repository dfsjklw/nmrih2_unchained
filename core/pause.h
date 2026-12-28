// KICK and BAN for the host, in the small menu that the game's scoreboard opens for a player.
#pragma once

namespace page::pause {
struct Button {
    Ref widget;
    bool ban;
    int player;
};

static struct {
    std::vector<Ref> boards;
    Ref popup;
    void *row = nullptr, *library = nullptr;
    std::vector<Button> buttons;  // kept until the next menu: the game may close one before the click arrives
    int chosen = 0;
    bool ban = false;
    ULONGLONG next = 0;
} w;

// The game makes new scoreboards when the menu opens.
static void Find() {
    w.boards.clear();
    const uint64_t board = N("W_Scoreboard_C"), library = N("Default__WidgetBlueprintLibrary");
    native::Each([&](void* o, char*) {
        if (native::ClassOf(o) == board)
            w.boards.emplace_back() = o;
        else if (native::NameOf(o) == library)
            w.library = o;
        return false;
    });
}

static int Guest(void* state) {
    for (auto& c : g_clients)
        if (state && !c.host && !c.left && c.controller && At<void*>(c.controller, off::PlayerState) == state)
            return c.id;
    return 0;
}

static void Extend(void* popup, void* row, void* pc) {
    for (auto& b : w.buttons)
        if (b.widget) Ask(b.widget, "RemoveFromParent");
    w.buttons.clear();
    void* const like = At<void*>(popup, off::ActionsBlock);
    void* const list = like ? Ask(like, "GetParent").get<void*>(0) : nullptr;
    const int player = Guest(At<void*>(row, off::RowPlayer));
    if (!list || !player) return;
    for (const bool ban : {false, true}) {
        void* const b = Ask(w.library, "Create", pc, At<void*>(like, off::ObjectClass), pc).get<void*>(0x18);
        if (!b) return;
        Ask(b, "SetStyle", At<void*>(like, off::ButtonStyle));
        Ask(b, "SetMinDimensions", At<int>(like, off::ButtonSize), At<int>(like, off::ButtonSize + 4));
        Say(b, "SetButtonText", ban ? L"BAN" : L"KICK");
        Put(list, b);
        w.buttons.push_back({{}, ban, player});
        w.buttons.back().widget = b;
    }
}

static bool Clicked(void* button) {
    for (auto& b : w.buttons)
        if (static_cast<void*>(b.widget) == button) {
            w.chosen = b.player;
            w.ban = b.ban;
            return true;
        }
    return false;
}  // handled later: a button must survive its own click

static void Tick() {
    const int chosen = std::exchange(w.chosen, 0);
    if (chosen) KickClient(chosen, w.ban ? L"The host banned you" : L"The host kicked you", w.ban);
    void *c, *m;
    void* const pc = g_host.running && !AtTitle() && ApiPlayer(&c, &m) ? At<void*>(c, off::PawnController) : nullptr;
    if (!pc || !(At<uint8_t>(pc, off::ShowMouseCursor) & 1)) {
        w = {};
        return;
    }
    const bool guests = std::any_of(g_clients.begin(), g_clients.end(), [](auto& x) { return !x.host && !x.left; });
    if (const ULONGLONG now = GetTickCount64(); guests && now >= w.next) {
        w.next = now + 1000;
        Find();
    }
    for (void* const board : w.boards) {
        void* const popup = board ? At<void*>(board, off::BoardPopup) : nullptr;
        void* const row = popup ? At<void*>(board, off::BoardRow) : nullptr;
        if (!row) continue;
        if (chosen) {
            Ask(board, "ResetSelectedPlayer");  // closes the menu
            return;
        }
        if (popup != static_cast<void*>(w.popup) || row != w.row) {
            w.popup = popup;
            w.row = row;
            Extend(popup, row, pc);
        }
        return;
    }
    w.popup = nullptr;
    w.row = nullptr;
}
}  // namespace page::pause
