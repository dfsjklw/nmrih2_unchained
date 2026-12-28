// Experience, levels and credits as in the original game. Reads the match on this PC, works out what it is worth, and
// answers for the player's responders from a save of its own.
#include <atomic>
#include <string_view>

#include "save.h"
#include "tally.h"
#include "../../sdk/unchained.h"
#include "../../sdk/game.h"

extern char* Unchained_Image;  // the game; tests point it at a stand-in

namespace steam {
static std::atomic<bool> g_closed;

template <class F>
static F Fn(const char* n) {
    const HMODULE m = g_closed ? nullptr : GetModuleHandleW(L"steam_api64.dll");
    return m ? reinterpret_cast<F>(GetProcAddress(m, n)) : nullptr;
}
}  // namespace steam

#include "../../core/cloud.h"
#ifndef PROGRESSION_CLOUD_FILE
#define PROGRESSION_CLOUD_FILE "unchained_progression.json"
#endif

namespace progression {
static const UnchainedApi* g_api;
static void* g_self;
static bool g_on;  // answers for the responders since the game started, whatever the switch says now
static progress::Save g_save;
static tally::Tally g_tally;

// ---- the game --------------------------------------------------------------------------------------
static char* Base() {
    static char* b = reinterpret_cast<char*>(GetModuleHandleW(nullptr));
    return Unchained_Image ? Unchained_Image : b;
}

static uint64_t Name(const std::string& s) {
    static std::map<std::string, uint64_t> known;
    auto [i, fresh] = known.try_emplace(s, 0);
    if (fresh)
        reinterpret_cast<void* (*)(uint64_t*, const char*, int)>(Base() + off::FNameCtor)(&i->second, s.c_str(), 1);
    return i->second;
}

static void* Object(int i) {
    char** chunks = At<char**>(Base(), off::ObjectChunks);
    char* chunk = chunks && i >= 0 && i < At<int>(Base(), off::ObjectCount) ? chunks[i >> 16] : nullptr;
    if (!chunk) return nullptr;
    char* item = chunk + 0x18ull * (i & 0xffff);
    return At<int>(item, 8) & off::ObjectDead ? nullptr : At<void*>(item, 0);
}

template <class F>
static void Each(F f) {
    const int n = At<int>(Base(), off::ObjectCount);
    for (int i = 0; i < n; ++i)
        if (void* o = Object(i)) f(o);
}

// An object of the game, as long as it lives.
struct Ref {
    void* o = nullptr;
    int index = -1;

    void operator=(void* p) {
        o = p;
        index = p ? At<int>(p, off::ObjectIndex) : -1;
    }

    operator void*() const { return o && Object(index) == o ? o : nullptr; }
};

static uint64_t NameOf(void* o) { return At<uint64_t>(o, off::ObjectName); }

static bool Is(void* cls, void* of) {
    for (int i = 0; cls && of && i < 64; ++i, cls = At<void*>(cls, off::StructSuper))
        if (cls == of) return true;
    return false;
}

static bool Inside(void* o, void* parent) {
    for (int i = 0; o && i < 12; ++i, o = At<void*>(o, off::ObjectOuter))
        if (o == parent) return true;
    return false;
}

static void* World() {
    void* engine = At<void*>(Base(), off::GEngine);
    void* view = engine ? At<void*>(engine, off::GameViewport) : nullptr;
    return view ? reinterpret_cast<void* (*)(void*, void*, int)>(Base() + off::WorldFromContext)(engine, view, 0)
                : nullptr;
}

// ---- the match -------------------------------------------------------------------------------------
static Ref g_state, g_quests, g_level;
static void* g_world;
static ULONGLONG g_next, g_look;
static int g_cap = -1;
static std::string g_map;

// What the game's own tables call its levels.
static std::string MapNow(void* world) {
    static constexpr const char* kLevels[][2] = {
        {"NMO_Waldoboro_WP", "MD_Waldoboro"}, {"PowerPlant", "MD_PowerPlant"},
        {"Pottsville", "MD_Pottsville"},      {"NMO_Broadway_WP", "MD_Broadway"},
        {"NMO_Hospital_WP", "MD_Hospital"},   {"NightoftheLivingDead_WP", "MD_Notld"},
        {"Flooded_WP", "MD_Flooded"},         {"NMO_Bunker_WP", "MD_Bunker"},
        {"Lighthouse_WP", "MD_LightHouse"},   {"CampBlood_WP", "MD_Campblood"}};
    if (world)
        for (auto& l : kLevels)
            if (Name(l[0]) == NameOf(world)) return l[1];
    return {};
}

// The parts of a match, by what they can do: found once per level. This only reads, because some objects are still
// being made and calling anything on them crashes.
static void Find() {
    static void *quests, *level, *main;
    if (!quests || !level || !main) {
        const uint64_t a = Name("OnRep_CompletedQuests"), b = Name("OnRep_CurrentDifficulty"),
                       c = Name("GetActiveMainQuest"), fn = Name("Function");
        Each([&](void* o) {
            const uint64_t n = NameOf(o);
            void* const cls = At<void*>(o, off::ObjectClass);
            if ((n == a || n == b || n == c) && cls && NameOf(cls) == fn)
                (n == a ? quests : n == b ? level : main) = At<void*>(o, off::ObjectOuter);
        });
    }
    if (!quests || !level) return;
    std::map<void*, int> known;
    void *q = nullptr, *d = nullptr;
    bool best = false;
    Each([&](void* o) {
        if (At<int>(o, off::ObjectFlags) & 0x10) return;
        void* const cls = At<void*>(o, off::ObjectClass);
        auto [it, fresh] = known.try_emplace(cls, 0);
        if (fresh) it->second = Is(cls, quests) ? 1 : Is(cls, level) ? 2 : 0;
        if (!it->second || !Inside(o, g_world)) return;
        if (it->second == 2) {
            d = o;
            return;
        }
        // Players have quests of their own. The match's are on the one with the main quest.
        void* const owner = At<void*>(o, off::ObjectOuter);
        const bool good = owner && Is(At<void*>(owner, off::ObjectClass), main);
        if (good || !best) q = o;
        best |= good;
    });
    g_quests = q;
    g_level = d;
}

// What the game's end screen would count: the supplies of everybody who extracted, and what the early ones left.
static tally::Supplies Team(void* match) {
    tally::Supplies t{At<int>(match, off::MatchPool), 0};
    char* l = At<char*>(match, off::MatchPlayers);
    const int n = At<int>(match, off::MatchPlayers + 8);
    if (l && n > 0 && n <= 256)
        for (int i = 0; i < n; ++i) {
            void* p = At<void*>(l, 8 * i);
            if (!p || !(At<uint8_t>(p, off::PlayerBits) & 8) || At<uint8_t>(p, off::PlayerBits + 1) & 4) continue;
            t.normal += At<int>(p, off::PlayerSupplies);
            t.critical += At<int>(p, off::PlayerSupplies + 4);
        }
    return t;
}

// The names of the quests that pay on this map, among those that went well.
static void Done(void* quests, std::set<std::string>& done) {
    char* l = At<char*>(quests, off::QuestsDone);
    const int n = At<int>(quests, off::QuestsDone + 8);
    if (!l || n <= 0 || n >= 2000) return;
    for (int i = 0; i < n; ++i) {
        char* e = l + 0x30 * i;  // a package's name, the quest's, and how it ended
        if (At<uint8_t>(e, 0x28) != 2) continue;
        for (auto& r : rewards::kRewards)
            if (Name(std::string(r.quest)) == At<uint64_t>(e, 16)) {
                done.emplace(r.quest);
                break;
            }
    }
}

// ---- the game's own displays -------------------------------------------------------------------------
// Our server hands out no experience, so the numbers in the inventory and on the end screen would stay 0.
static void Earned(void* state, int field, const char* told, int now) {
    const int was = At<int>(state, field);
    if (was == now) return;
    At<int>(state, field) = now;
    if (void* f = reinterpret_cast<void* (*)(void*, uint64_t)>(Base() + off::FindFunction)(state, Name(told)))
        At<void (*)(void*, void*, void*)>(At<void*>(state, 0), off::VtProcessEvent)(state, f, const_cast<int*>(&was));
}

static xp::Match Expected() {
    xp::Match m = g_tally.Now();
    m.over = true;
    return m;
}

static void Show() {
    void* const p = g_state;
    if (!p || !g_tally.Counts()) return;
    const xp::Match m = Expected();
    const xp::Gain g = xp::Worth(m);
    Earned(p, off::PlayerMatchXp, "OnRep_AwardedMatchXP", m.character);
    Earned(p, off::PlayerAccountXp, "OnRep_AwardedAccountXP", g.account);
    At<int>(p, off::PlayerCharacterXp) = g.character;
    int* const credits = &At<int>(p, off::PlayerCredits);
    credits[0] = m.supplies;
    credits[1] = m.critical;
    credits[2] = g.credits;
}

// The server's last word before the end screen opens.
using EndFn = void (*)(void*, void*);
static EndFn oEnd;

static void hkEnd(void* controller, void* data) {
    if (g_on && data && g_tally.Counts()) {
        const xp::Gain g = xp::Worth(Expected());
        At<int>(data, off::EndCharacterXp) = g.character;
        At<int>(data, off::EndCredits) = g.credits;
    }
    oEnd(controller, data);
}

// ---------------------------------------------------------------------------------------------------
static void Give(const xp::Match& m) {
    const xp::Gain g = g_save.Apply(m);
    char b[300];
    snprintf(b, sizeof b,
             "match %d (%d alive) in %d objectives, supplies %d + %d, difficulty %d, %s: responder %d, account %d, "
             "credits %d",
             m.character, m.account, m.objectives, m.supplies, m.critical, m.difficulty,
             m.early       ? "left early"
             : m.extracted ? "extracted"
             : m.over      ? "not extracted"
                           : "left",
             g.character, g.account, g.credits);
    g_api->log(g_self, b);
}

static std::atomic<bool> g_due;  // a match earned something and is not in the save yet

static void Look() {
    const ULONGLONG now = GetTickCount64();
    void* const world = World();
    if (now < g_next && world == g_world) return;
    g_next = now + 1000;
    if (world != g_world) {
        g_world = world;
        for (Ref* r : {&g_state, &g_quests, &g_level}) *r = nullptr;
        g_look = now + 3000;
        g_map = MapNow(world);
        g_cap = g_save.SupplyCap(g_map);
    }
    tally::Seen s;
    s.world = world;
    s.map = g_map;
    // A map from another game, built inside this one, counts for nothing.
    s.cap = g_api->shared("map.name") || g_api->shared("all.map.name") ? -1 : g_cap;
    if (world && g_cap >= 0) {
        void *c, *mv;
        if (g_api->player(&c, &mv))
            if (void* pc = At<void*>(c, off::PawnController)) g_state = At<void*>(pc, off::PlayerState);
        if (now > g_look && (!g_quests || !g_level)) {
            g_look = now + 5000;
            Find();
        }
        void *const match = At<void*>(world, off::WorldMatch), *const p = g_state, *const level = g_level,
                    *const quests = g_quests;
        if (p && match && quests && level) {
            const uint8_t a = At<uint8_t>(p, off::PlayerBits), b = At<uint8_t>(p, off::PlayerBits + 1);
            s.present = true;
            s.alive = a & 4;
            s.early = b & 4;
            s.extracted = a & 8 && !s.early;
            s.over = At<uint64_t>(match, off::MatchState) == Name("WaitingPostMatch");
            s.own = {At<int>(p, off::PlayerSupplies), At<int>(p, off::PlayerSupplies + 4)};
            s.team = Team(match);
            const uint8_t d = At<uint8_t>(level, off::LevelNow);
            s.difficulty = d <= 4 ? d : 1;
            Done(quests, s.done);
        }
    }
    xp::Match m;
    if (g_tally.See(s, now, m)) Give(m);
    g_due = g_tally.Due();
    Show();
}

static const char* Answer(const char* call, const char* question) {
    static std::string answer;
    // On the way out of a match the game asks this once and keeps the answer, a moment before the level closes.
    if (const std::string_view c = call; c == "getplayercombinedinfo" || c == "getallcharacters")
        for (int i = 0; i < 150 && g_due; ++i) Sleep(20);
    return g_save.Ask(call, question, answer) ? answer.c_str() : nullptr;
}

bool Load(const UnchainedApi* api, void* self) {
    g_api = api;
    g_self = self;
    const auto root = std::filesystem::path(api->folder(self)).parent_path().parent_path();
    g_save.folder = root / "progress";
    g_save.log = [](const std::string& s) { g_api->log(g_self, s.c_str()); };
    g_save.steam = steam::Id;
    g_save.name = steam::Name;
    if (GetPrivateProfileIntW(L"Responders", L"SteamCloud", 1, (root / "unchained.ini").c_str())) {
        g_save.download = [](std::string& t) { return steam::cloud::Read(PROGRESSION_CLOUD_FILE, t); };
        g_save.upload = [](const std::string& t) { return steam::cloud::Write(PROGRESSION_CLOUD_FILE, t); };
    }
    if (!api->responders(self, Answer)) return true;  // with the next start
    if (!g_save.Open()) {
        api->responders(self, nullptr);
        return false;
    }
    const auto& e = off::EndProperties;
    api->hook(self, e.vtable, e.offset, e.expected, (void*)hkEnd, (void**)&oEnd);
    g_on = true;
    return true;
}

bool Event(int event, intptr_t) {
    if (!g_on) return false;
    if (event == UC_TICK) Look();
    if (event == UC_CLOSE) {
        xp::Match m;
        if (g_tally.Finish(m)) Give(m);
        g_save.Leave();
        steam::g_closed = true;
    }
    return false;
}
}  // namespace progression

#include "../../sdk/native.h"
UNCHAINED_NATIVE(progression)
