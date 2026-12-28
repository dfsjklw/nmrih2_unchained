// The CHARACTER page with everything unlocked. The skill picker lists all skills instead of three, and the page leaves
// out levels and credits.
#pragma once

namespace character {
static constexpr size_t kMost = 64;
static constexpr float kPickerHeight = 440;

struct List {
    void** data;
    int num, max;
};

// The picker fills as many buttons as it has and hides the rest, so it gets more of them, in a list that scrolls.
static bool Extend(void* picker) {
    using namespace page;
    void* const panel = At<void*>(picker, off::PickerPanel);
    List& buttons = At<List>(picker, off::PickerButtons);
    const size_t want = std::min(guard::g_save.SkillCount(), kMost);
    if (!panel || size_t(buttons.num) >= want) return false;
    void* const cls = At<void*>(buttons.data[0], off::ObjectClass);
    auto** all = static_cast<void**>(Game<void* (*)(size_t)>(off::Malloc)(want * sizeof(void*)));
    void* const list = New("ScrollBox");
    int n = 0;
    for (; n < buttons.num; ++n) {
        all[n] = buttons.data[n];
        Ask(all[n], "RemoveFromParent");
    }
    for (; size_t(n) < want; ++n) {
        all[n] = Ask(Part("Default__WidgetBlueprintLibrary"), "Create", g.home, cls, g.player).get<void*>(0x18);
        if (!all[n]) break;
    }
    for (int i = 0; i < n; ++i) Put(list, all[i], {0, 0, 12, 10});
    Put(panel, Sized(list, 0, kPickerHeight));
    // "You have acquired a new ability through experience in the field"
    const uint64_t about = native::N("CommonTextBlock_67");
    void* const text =
        native::Each([&](void* o, char*) { return native::NameOf(o) == about && native::Inside(o, picker, 2); });
    if (text) Show(text, false);
    Ask(At<void*>(picker, off::PickerReroll), "RemoveFromParent");  // there are no others
    void* const old = buttons.data;
    buttons = {all, n, int(want)};
    Game<void (*)(void*)>(off::Free)(old);
    return true;
}

static void* Find(const char* cls) {
    const uint64_t name = native::N(cls);
    return native::Each([&](void* o, char*) {
        if (native::Made(o, name)) return true;
        void* parent = At<void*>(At<void*>(o, off::ObjectClass), off::StructSuper);
        return parent && native::NameOf(parent) == name && native::Outer(o) && At<int>(o, off::PickerButtons + 8) > 0;
    });
}

// The game asks for the retirement rank, which here only gives the number of open gear slots. We skip the part of the
// game's start that sets it.
static void AskRank() {
    const uint64_t name = native::N("KBackendPlayer_Client");
    void* const player = native::Each([&](void* o, char*) { return native::Made(o, name); });
    void* nobody[2]{};  // an empty callback: the answer goes to nobody
    if (player) Game<void (*)(void*, void*)>(off::QueryRetirement)(player, nobody);
}

// Whether a widget is part of a page of this class.
static bool On(void* widget, uint64_t page) {
    void* const tree = native::Outer(widget);
    void* const owner = tree ? native::Outer(tree) : nullptr;
    return owner && (native::ClassOf(owner) == page || native::NameOf(owner) == page);
}

// Levels, ranks, credits and what counts towards them: the game's widgets for that, wherever they are. We also hide the
// ones the game copies new widgets from, so an occasional look is enough.
static void HideProgress() {
    using native::N;
    static const uint64_t loss = N("CommonTextBlock_73"), loadout = N("W_Character_Customization_LoadoutLayer_C");
    static const std::set<uint64_t> kinds{N("W_AccountLevel_New_C"),
                                          N("W_AccountLevelValue_C"),
                                          N("W_RetirementLevelValue_C"),
                                          N("W_CharacterLevel_C"),
                                          N("W_Character_InlineLevel_C"),
                                          N("W_InlineStat_C"),
                                          N("W_CurrencyWidget_C"),
                                          N("W_CurrencyWidget_Merits_C"),
                                          N("W_CurrencyWidget_HellTokens_C"),
                                          N("W_InventoryExperienceDisplay_C")};
    static const std::set<uint64_t> names{N("Button_ServiceRank"),
                                          N("Panel_NextSkillUnlock"),
                                          N("VB_Rewards"),
                                          N("Text_LevelRequirement_Locked"),
                                          N("Text_LevelRequirement_Unlocked"),
                                          N("Text_LevelRequirement_Ready"),
                                          N("W_ProgressionWidget_Account"),
                                          N("W_ProgressionWidget_Operator"),
                                          N("W_CreditsRewardWidget"),
                                          N("Text_MatchXP"),
                                          N("Text_CurrentAccountLevel"),
                                          N("W_MatchXPRatingWidget"),
                                          N("Text_LevelRequirement_Assigned")};
    // By page: "Purchased and Equipped Loadout Items ... will be removed on Responder death", the reward for retiring,
    // "The Skill Pool displays ... both locked and unlocked skills" and the space for skill levels.
    static const uint64_t pool = N("W_Skill_Catalog_C"), difficulty = N("W_DifficultyPreferenceOptionDetails_C"),
                          frame = N("SizeBox_0");
    // The game shows these two again by itself, so what is in them goes.
    static const uint64_t display = N("W_DifficultyDisplay_C"), level = N("W_AccountLevel_New_C");
    static const std::map<uint64_t, uint64_t> parts{{N("SB_Rewards"), difficulty},
                                                    {N("Recommendation"), difficulty},
                                                    {N("Box_Rewards"), display},
                                                    {N("Img_Rewards_Bg"), display},
                                                    {N("Box_ContainerText"), level},
                                                    {N("Box_LockedSkill"), level},
                                                    {N("SizeBox_2"), level},
                                                    {N("VB_XP"), N("W_InventoryMatchInfoWidget_C")},
                                                    {N("CommonTextBlock_57"), pool},
                                                    {N("Spacer_87"), pool},
                                                    {loss, loadout},
                                                    {N("Overlay_1"), N("W_CharacterRetirement_Popup_C")}};
    static const uint64_t rewards = N("OV_Rewards");
    std::vector<void*> found, frames, empty;
    native::Each([&](void* o, char*) {
        if (At<int>(o, off::ObjectFlags) & 0x10) return false;  // a class's own
        const uint64_t name = native::NameOf(o);
        if (guard::g_keeper) {  // only what is wrong whoever keeps them
            if (name == loss && On(o, loadout)) found.push_back(o);
            return false;
        }
        const auto part = parts.find(name);
        if (kinds.count(native::ClassOf(o)) || names.count(name) || (part != parts.end() && On(o, part->second)))
            found.push_back(o);
        else if (name == frame && On(o, pool))
            frames.push_back(o);
        else if (name == rewards && On(o, display))
            empty.push_back(o);
        return false;
    });
    for (void* o : frames)
        if (native::Has(o, "SetWidthOverride")) page::Ask(o, "SetWidthOverride", 820.0f);

    struct Size {
        float value;
        int rule;  // 0: as large as what is in it
    };

    for (void* o : empty)
        if (void* slot = At<void*>(o, off::WidgetSlot); slot && native::Has(slot, "SetSize")) {
            page::Ask(slot, "SetSize", Size{1, 0});
            page::Ask(slot, "SetPadding", 0.0f, 0.0f, 0.0f, 0.0f);
        }
    for (void* o : found)
        if (native::Has(o, "SetVisibility") && page::Ask(o, "GetVisibility").get<uint8_t>(0) != page::Collapsed)
            page::Show(o, false);
}

// The game lets a responder retire from level 99 on, and here nobody has a level.
static void hkMayRetire(void* character, void* frame, bool* answer) {
    if (auto& code = At<uint8_t*>(frame, off::FrameCode)) ++code;  // past the end of the parameters
    *answer = !At<bool>(character, off::CharacterRetired);
}

static void AllowRetiring() {
    const uint64_t name = native::N("IsRetirementAvailable"), cls = native::N("KBackendCharacter");
    void* const f = native::Each([&](void* o, char*) {
        return native::NameOf(o) == name && native::Outer(o) && native::NameOf(native::Outer(o)) == cls;
    });
    if (f && At<void*>(f, off::FunctionCode) == Base() + off::IsRetirementAvailable)
        At<void*>(f, off::FunctionCode) = reinterpret_cast<void*>(hkMayRetire);
    else
        Log("retiring is not available");
}

// The window that asks keeps only the question.
static void TrimRetiring() {
    using native::N;
    static const uint64_t window = N("W_CharacterRetirement_Popup_C"), frame = N("SizeBox_1");
    void* const box = native::Each([&](void* o, char*) {
        return native::NameOf(o) == frame && !(At<int>(o, off::ObjectFlags) & 0x30) && On(o, window);
    });
    if (!box) return;
    page::Ask(box, "ClearMinDesiredHeight");
    page::Ask(box, "ClearHeightOverride");
    if (void* slot = At<void*>(box, off::WidgetSlot))
        if (native::Has(slot, "SetVerticalAlignment")) page::Ask(slot, "SetVerticalAlignment", uint8_t(page::Middle));
}

static void Tick() {
    static void *home, *world;
    static ULONGLONG next, since;
    static int looks;
    static bool extended;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 1000;
    if (world != World()) {
        world = World();
        since = now;
        looks = 0;
    }
    if (!AtTitle()) {  // a few looks while a match starts, none while playing
        if (world && looks < 3 && now - since > 4000ull * (looks + 1)) {
            ++looks;
            HideProgress();
        }
        return;
    }
    if (!page::Ready()) return;
    if (home != page::g.home) {
        home = page::g.home;
        extended = false;
        guard::g_save.rankAsked = false;
    }
    HideProgress();
    if (!guard::g_save.rankAsked) AskRank();
    if (guard::g_keeper) return;
    TrimRetiring();
    static bool allowed;
    if (!allowed) AllowRetiring();
    allowed = true;
    if (extended) return;
    if (void* picker = Find("KSkillSelectionWidget")) {
        extended = true;
        if (Extend(picker)) Log("skill picker extended");
    }
}
}  // namespace character
