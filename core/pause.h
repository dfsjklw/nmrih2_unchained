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

static Ref g_menu, g_vote;
static bool g_voting;

// the game makes new ones when the menu opens
static void Find() {
    w.boards.clear();
    const uint64_t board = N("W_Scoreboard_C"), menu = N("WBP_InGameMenu_C"), library = N("Default__WidgetBlueprintLibrary");
    native::Each([&](void* o, char*) {
        if (native::ClassOf(o) == board)
            w.boards.emplace_back() = o;
        else if (native::ClassOf(o) == menu && At<void*>(o, off::MenuUnstuck))  // the template has none
            g_menu = o;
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
        Say(b, "SetButtonText", ban ? lang::T(L"servers.btn.ban", L"BAN") : lang::T(L"servers.btn.kick", L"KICK"));
        Put(list, b);
        w.buttons.push_back({{}, ban, player});
        w.buttons.back().widget = b;
    }
}

static void AddVote(void* pc) {
    void* const like = At<void*>(g_menu, off::MenuUnstuck);
    void* const list = like ? Ask(like, "GetParent").get<void*>(0) : nullptr;
    if (!list) return;
    g_vote = Ask(w.library, "Create", pc, At<void*>(like, off::ObjectClass), pc).get<void*>(0x18);
    if (!g_vote) return;
    Say(g_vote, "SetButtonText", lang::T(L"servers.btn.vote", L"CALL VOTE"));
    Put(list, g_vote, {0, 20, 0, 0});
}

static bool Clicked(void* button) {
    if (button && button == static_cast<void*>(g_vote)) return g_voting = true;
    for (auto& b : w.buttons)
        if (static_cast<void*>(b.widget) == button) {
            w.chosen = b.player;
            w.ban = b.ban;
            return true;
        }
    return false;
}  // later, a button has to survive its own click

static void Tick() {
    const int chosen = std::exchange(w.chosen, 0);
    if (chosen) KickClient(chosen, w.ban ? L"The host banned you" : L"The host kicked you", w.ban);
    if (std::exchange(g_voting, false) && g_menu) {
        Ask(g_menu, "OnReturnToGame");
        if (!ChatCommand(L"/callvote")) SayToServer(L"/callvote");
    }
    void* const pc = (g_host.running || g_session.on || !g_map.empty()) && !AtTitle() ? LocalController() : nullptr;
    if (!pc || !(At<uint8_t>(pc, off::ShowMouseCursor) & 1)) {
        w = {};
        return;
    }
    const bool guests = std::any_of(g_clients.begin(), g_clients.end(), [](auto& x) { return !x.host && !x.left; });
    if (const ULONGLONG now = GetTickCount64(); (guests || !g_vote) && now >= w.next) {
        w.next = now + 1000;
        Find();
    }
    if (g_menu && w.library && !g_vote) AddVote(pc);
    for (void* const board : w.boards) {
        void* const popup = board ? At<void*>(board, off::BoardPopup) : nullptr;
        void* const row = popup ? At<void*>(board, off::BoardRow) : nullptr;
        if (!row) continue;
        if (chosen) {
            Ask(board, "ResetSelectedPlayer");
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
}
