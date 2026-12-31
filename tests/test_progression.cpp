#include "../native/progression/raw.h"
#include "../native/progression/save.h"
#include "../native/progression/tally.h"
#include <array>
static int fails;

static void Check(bool ok, const char* w) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", w);
    fails += !ok;
}

int main(int, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    namespace fs = std::filesystem;
    const fs::path dir = argv[1];
    fs::remove_all(dir);
    fs::create_directories(dir);
    {
        using namespace xp;
        const auto run = [](const char* map, std::set<std::string> done, int difficulty) {
            Match m;
            m.difficulty = difficulty;
            m.character = m.account = rewards::Worth(map, done, true);
            m.extracted = m.over = true;
            return m;
        };
        const auto is = [&](const char* map, std::set<std::string> done, std::array<int, 4> want) {
            for (int d = 0; d < 4; ++d)
                if (Worth(run(map, done, d)).character != want[size_t(d)]) return false;
            return true;
        };
        // full runs against what was seen in official matches. raven rock uses the publisher's own numbers
        const std::set<std::string> rock{"Q_1E_BlastDoorOpened", "Q_1G_PowerStation_Restart_VIP",
                                         "Q_1HB_Resevoire_Exit", "Q_1I_CommandCenterTunnel", "Q_1M_TrainHoldout"};
        Check(is("MD_Bunker", rock, {7750, 9687, 15500, 23250}), "Raven Rock");
        Check(is("MD_Pottsville",
                 {"QG_Pottsville_PurpleSector", "QG_CommunityCenter", "Q_Pottsville_Yellow_DowntownGate",
                  "QG_Pottsville_YellowSector"},
                 {7000, 8750, 14000, 21000}),
              "Pottsville");
        Check(rewards::Worth("MD_Pottsville",
                             {"QG_Pottsville_S2_Downtown", "QG_Pottsville_S2_Midtown", "QG_Pottsville_S2_CC",
                              "QG_Pottsville_S2_SP"},
                             true) == 2500,
              "its second scenario");
        Check(is("MD_Waldoboro",
                 {"QG_Waldo_RepairParts", "QG_Waldo_Medicine", "QG_Church", "QG_Crypts", "Q_Waldo_BoatReward"},
                 {4750, 5937, 9500, 14250}),
              "Lewiston");
        Check(is("MD_Broadway",
                 {"QG_Broadway_Gate_01", "QG_Broadway_Secure_Clinic", "QG_Broadway_Subway",
                  "Q_Broadway_Heli_CallExtraction", "Q_Broadway_Heli_Extract"},
                 {7750, 9687, 15500, 23250}),
              "Broadway");
        Check(is("MD_Hospital", {"QG_Hospital_Wings", "QG_HospitalSample", "QG_CourtyardWing", "QG_Morgue_Randomized"},
                 {7000, 8750, 14000, 21000}),
              "Beaulieu");
        Check(is("MD_Flooded", {"Q_Survival_Wave_01", "Q_Survival_Wave_02", "Q_Survival_Wave_03"},
                 {6250, 7812, 12500, 18750}),
              "survival");
        std::set<std::string> plant{"QG_HeraCamp",
                                    "QG_SluiceGate",
                                    "Q_PowerPlant_MainGate_Filtration",
                                    "Q_PowerPlant_MainGate_FiltrationA",
                                    "Q_PowerPlant_MainGate_FiltrationB",
                                    "QG_PowerPlant_Entrance_Filtration",
                                    "Q_PowerPlant_PowerComplete"};
        Check(is("MD_PowerPlant", plant, {10000, 12500, 20000, 30000}), "Power Plant");
        plant.insert("Q_PP_Scenario2_Complete");
        Check(is("MD_PowerPlant", plant, {12500, 15625, 25000, 37500}), "its longer end");
        for (auto* q : {"QG_Sawmill", "QG_RangerStation", "QG_Checkpoint_01", "QG_DerailedTrain", "QG_FarmHouse",
                        "QG_Church", "QG_RadioStation", "QG_FirewatchTower", "QG_GasStation_01", "QG_Bar"})
            plant.insert(q);
        Check(is("MD_PowerPlant", plant, {22000, 27500, 44000, 66000}), "and all of it");
        Check(!rewards::Find("MD_Bunker", "QG_Bar") && !rewards::Find("TutorialMap", "Q_Survival_Wave_01"),
              "nothing from another map");

        Match m = run("MD_PowerPlant", plant, 1);
        m.supplies = 900;
        m.supplyCap = 650;
        m.critical = m.criticalCap = 2400;
        const std::array<int, 4> credits{2440, 3050, 4575, 6100};
        bool same = true;
        for (int d = 0; d < 4; ++d) {
            m.difficulty = d;
            same &= Worth(m).credits == credits[size_t(d)];
        }
        Check(same, "credits: supplies up to the cap, critical ones on top");
        m.difficulty = 3;
        Check(Worth(m).account == 17600, "account");
        m.extracted = false;
        Check(!Worth(m).character && Worth(m).account == 17600 && Worth(m).credits == 6100,
              "no extraction: no responder experience");
        m.over = false;
        Check(!Worth(m).credits, "leaving: no credits either");
        m.early = m.extracted = m.over = true;
        Check(!Worth(m).character && !Worth(m).credits && Worth(m).account == 17600, "early: only account");
        m = run("MD_PowerPlant", plant, 1);
        m.supplies = m.supplyCap = 100;
        const Gain one = Worth(m), three = Worth(m, {3, 2, 0.5f});
        Check(three.character == one.character * 3 && three.account == one.account * 3 &&
                  three.credits == one.credits * 2,
              "settings: xp and credits go up separately");
        Check(Worth(m, {0, -5, 9}).character == one.character && Worth(m, {99, 1, 0}).account == one.account * 10,
              "settings: 1 to 10");
        m.extracted = false;
        const Gain dead = Worth(m, {1, 1, 0.5f}), both = Worth(m, {3, 1, 0.5f});
        Check(one.character && std::abs(dead.character * 2 - one.character) <= 2 &&
                  both.character == dead.character * 3 && !Worth(m, {3, 2, 0}).character,
              "settings: a part of the xp on death");
        m.over = false;
        Check(Worth(m, {1, 5, 1}).character == one.character && !Worth(m, {1, 5, 1}).credits,
              "settings: leaving keeps it too, without credits");
        m.early = m.extracted = m.over = true;
        Check(Worth(m, {1, 5, 0.5f}).character == dead.character && !Worth(m, {1, 5, 0.5f}).credits,
              "settings: the early way out counts as not extracting");
        {
            const auto file = std::filesystem::absolute("build/raw-test.ini");
            std::error_code e;
            std::filesystem::remove(file, e);
            const std::set<std::string> all{"QG_Hospital_Wings", "QG_Morgue_Randomized"};
            const auto original = rewards::g_worth;
            xp::Rates v;
            Check(raw::Write(file), "raw: writes the file");
            raw::Read(file, v);
            const xp::Rates o;
            Check(rewards::g_worth == original && v.responder == o.responder && !memcmp(v.character, o.character, 20) &&
                      !memcmp(v.account, o.account, 20) && !memcmp(v.credit, o.credit, 20),
                  "raw: a fresh file changes nothing");
            const std::string at = file.string();
            const auto set = [&](const char* s, const char* k, const char* x) {
                WritePrivateProfileStringA(s, k, x, at.c_str());
            };
            set("Hospital", "QG_Hospital_Wings", "1234");
            set("Hospital", "Q_Hospital_Extract", "50");
            set("Hospital", "Q_Hospital_Extract_Fastrope", nullptr);
            set("AccountXP", "Hell", "7.5");
            set("Credits", "Normal", "what");
            set("Survival", "Q_Survival_Wave_01", "-9");
            raw::Read(file, v);
            Check(rewards::Worth("MD_Hospital", all, false) == 2034 && v.account[4] == 7.5f, "raw: edits count");
            Check(rewards::Worth("MD_Hospital", {"QG_Hospital_Wings", "Q_Hospital_Extract"}, true) == 1284,
                  "raw: extraction too");
            Check(rewards::Worth("MD_Hospital", {"QG_Hospital_Wings"}, true) == 1434 && v.credit[1] == 1 &&
                      !rewards::Worth("MD_Mall", {"Q_Survival_Wave_01"}, false),
                  "raw: missing and broken lines keep the original, nothing below 0");
            set("Hospital", "QG_Hospital_Wings", "99999999");
            raw::Read(file, v);
            Match h;
            h.difficulty = 4;
            h.extracted = true;
            h.character = h.account = INT_MAX;
            v.responder = v.character[4] = v.account[4] = raw::kMostTimes;
            v.xp = 10;
            Check(rewards::Worth("MD_Hospital", {"QG_Hospital_Wings"}, false) == 20000 && Worth(h, v).character > 0 &&
                      Worth(h, v).account > 0,
                  "raw: silly numbers stay in range");
            raw::Read({}, v);
            Check(rewards::g_worth == original && v.account[4] == 2.5f && v.most == xp::kMostMatch, "raw: off again");
        }
        Match f;
        f.difficulty = 99;
        f.character = f.account = f.supplies = f.critical = f.supplyCap = f.criticalCap = INT_MAX;
        f.extracted = true;
        Check(Worth(f).character == 200000 && Worth(f).credits == 7625, "made up numbers have an end");
        f.character = f.account = f.supplies = f.critical = -5;
        Check(!Worth(f).character && !Worth(f).account && !Worth(f).credits, "and cannot take any away");
        Level v;
        const std::vector<int> need{1000, 1000, 1500, 0};
        Check(Add(v, 2600, need) == 2 && v.level == 3 && v.xp == 600 && v.total == 2600, "levels");
        Check(Add(v, 90000, need) == 1 && v.level == 4 && !v.xp, "stop at the top");
        Check(!Add(v, -5, need) && v.total == 92600, "never go down");
    }
    {
        using tally::Seen;
        int world = 0, next = 0;
        const auto play = [&](tally::Tally& t, Seen& s, uint64_t& now, int seconds, xp::Match& m) {
            bool r = false;
            for (int i = 0; i < seconds; ++i) r |= t.See(s, now += 1000, m);
            return r;
        };
        const auto begin = [&] {
            Seen s;
            s.world = &world;
            s.map = "MD_Broadway";
            s.cap = 550;
            s.difficulty = 2;
            s.present = s.alive = true;
            return s;
        };
        uint64_t now = 1000;
        xp::Match m;
        tally::Tally t;
        Seen s = begin();
        s.present = false;
        s.done = {"QG_Broadway_Gate_01"};
        Check(!play(t, s, now, 60, m), "nothing before one is there");
        s.present = true;
        play(t, s, now, 20, m);
        s.done.insert("QG_Broadway_Secure_Clinic");
        s.done.insert("QG_Whatever");
        play(t, s, now, 20, m);
        s.alive = false;
        s.done.insert("QG_Broadway_Subway");
        play(t, s, now, 20, m);
        s.alive = true;
        s.own = {100, 300};
        Check(!play(t, s, now, 100, m), "nor before it is over");
        s.extracted = true;
        s.team = {400, 600};
        Check(!play(t, s, now, 5, m), "the others are still playing");
        s.team = {500, 600};
        s.over = true;
        Check(!play(t, s, now, 1, m), "a moment for the last numbers");
        Check(play(t, s, now, 3, m) && m.objectives == 2 && m.character == 1300 && m.account == 700 && m.extracted &&
                  m.difficulty == 2,
              "what was done before joining is not theirs, while dead not for the account");
        Check(m.supplies == 500 && m.critical == 600 && m.supplyCap == 550 && m.criticalCap == 600,
              "extracting gives the team's supplies");
        s.done.insert("QG_Broadway_Courthouse");
        Check(!t.Due() && !play(t, s, now, 50, m) && !t.Finish(m), "once");
        s = begin();
        s.world = &next;
        Check(!play(t, s, now, 5, m), "also when leaving");

        t = {};
        s = begin();
        play(t, s, now, 20, m);
        s.done = {"QG_Broadway_Gate_01"};
        s.own = {100, 0};
        play(t, s, now, 20, m);
        s.world = &next;
        s.map = "MD_Bunker";
        s.done.clear();
        Check(t.See(s, now += 1000, m) && m.account == 1000 && !m.extracted && !m.over && !xp::Worth(m).credits,
              "leaving keeps the account's part");

        t = {};
        s = begin();
        play(t, s, now, 20, m);
        s.done = {"QG_Broadway_Gate_01"};
        s.own = {100, 0};
        play(t, s, now, 20, m);
        s.alive = false;  // dead until the end
        s.team = {500, 600};
        s.over = true;
        Check(play(t, s, now, 5, m) && m.over && !m.extracted, "the dead get to the end too");
        Check(!xp::Worth(m).character && xp::Worth(m).account == 1500 && xp::Worth(m).credits == 150,
              "with their own supplies");

        t = {};
        s = begin();
        play(t, s, now, 20, m);
        s.done = {"QG_Broadway_Gate_01"};
        s.own = {100, 0};
        play(t, s, now, 5, m);
        s.early = true;
        Check(play(t, s, now, 1, m) && m.early && !m.extracted && xp::Worth(m).account == 1500 && !xp::Worth(m).credits,
              "the early way out");

        t = {};
        s = begin();
        s.cap = -1;
        play(t, s, now, 30, m);
        s.done = {"QG_Broadway_Gate_01"};
        s.extracted = s.over = true;
        Check(!play(t, s, now, 9, m), "other maps give nothing");

        t = {};
        s = begin();
        s.difficulty = 0;
        play(t, s, now, 20, m);
        s.difficulty = 4;
        s.done = {"QG_Broadway_Gate_01"};
        s.extracted = s.over = true;
        Check(play(t, s, now, 5, m) && m.difficulty == 0, "the difficulty cannot be raised at the end");

        t = {};
        s = begin();
        play(t, s, now, 12, m);
        for (auto& r : rewards::kRewards)
            if (r.map == s.map) s.done.emplace(r.quest);
        s.extracted = s.over = true;
        Check(play(t, s, now, 5, m) && m.character <= 3200, "a server that finishes everything at once gets little");
    }
    {
        using namespace backend;
        const fs::path to = dir / "me";
        fs::create_directories(to);
        fs::copy_file(argv[2], to / "tables.json");
        Backend b;
        progress::Save p;
        int64_t clock = 1800000000;
        for (Backend* x : {&b, static_cast<Backend*>(&p)}) {
            x->folder = to;
            x->steam = [] { return 76561190000000001ull; };
            x->log = [](const std::string& s) { printf("     %s\n", s.c_str()); };
            x->now = [&] { return clock; };
        }
        Check(b.Open() && p.Open(), "a new save");
        std::string core;
        disk::Load(to / "save.json", core);
        b.other = [&](const std::string& call, const std::string& body, std::string& t) {
            return p.Ask(call, body, t);
        };
        Check(p.SupplyCap("MD_Bunker") == 570 && p.SupplyCap("TutorialMap") == -1, "maps");
        const auto ask = [&](const char* host, const char* call, const std::string& body) {
            Value v;
            json::Parse(b.Answer({"POST", "", body, host, std::string("/client/") + call}).body, v);
            return v;
        };
        const auto own = [&](const char* c, const std::string& q = "{}") { return ask("a.tbsgameservices.io", c, q); };
        const auto fab = [&](const char* c, const std::string& q = "{}") { return ask("a.playfabapi.com", c, q); };
        const auto ok = [](const Value& v) { return v.Find("Success") ? v.Find("Success")->on : v.Int("code") == 200; };
        const auto at = [](const Value& v, std::initializer_list<const char*> p) {
            const Value* x = &v;
            for (auto* k : p) {
                x = x->Find(k);
                if (!x) return Value();
            }
            return *x;
        };
        const auto create = [&](int which, const char* name) {
            own("GenerateCharacterCombinations");
            return own("CreateCharacter", "{\"CombinationIndex\":" + std::to_string(which) + ",\"Name\":\"" + name +
                                              "\",\"Gender\":\"Female\",\"Cosmetics\":{\"Hair\":{\"Item\":\"x\"}}}");
        };
        const std::string who = Str(at(create(0, "One"), {"Data"}), "CharacterId");
        const std::string q = "{\"CharacterId\":\"" + who + "\"}";
        Check(who.size() == 16 && Str(p.Look()["data"], "ActiveCharacterId") == who, "the first responder is in use");
        Check(ok(create(1, "Two")) && ok(create(2, "Three")), "two more");

        // at least the fields the official answer had. "@" stands for a responder
        std::string text;
        Value shapes;
        disk::Load(argv[3], text);
        bool same = json::Parse(text, shapes) && shapes.items.size() >= 9;
        const std::function<bool(const Value&, const Value&, const std::string&)> covers =
            [&](const Value& wanted, const Value& got, const std::string& path) {
                bool good = wanted.kind == got.kind;
                if (!good) printf("     another kind of value: %s\n", path.c_str());
                for (auto& f : wanted.fields) {
                    const Value* o = got.Find(f.first);
                    if (!o) printf("     missing: %s.%s\n", path.c_str(), f.first.c_str());
                    good &= o && covers(f.second, *o, path + "." + f.first);
                }
                if (!wanted.items.empty() && !got.items.empty())
                    good &= covers(wanted.items[0], got.items[0], path + "[]");
                return good;
            };
        for (auto& s : shapes.items) {
            const std::string call = Str(s, "call");
            const std::string body = s.Find("asked")->Find("CharacterId") ? q : json::Text(*s.Find("asked"));
            same &= covers(*s.Find("answer"),
                           Str(s, "service") == "playfab" ? fab(call.c_str(), body) : own(call.c_str(), body), call);
        }
        Check(same, "answers have the shape of the official ones");
        bool all = true;
        for (auto* c : {"LoginPlayFab", "PostLogin", "Echo", "GetMessages", "GetMotd", "RegionQos", "GetFriendsList",
                        "GetPresence", "GetPlayFabIds", "SetClientPresence", "GetBeacons", "GetResumeAddress",
                        "GetAssignments", "GetUrls"})
            if (!ok(own(c))) {
                printf("     no answer to %s\n", c);
                all = false;
            }
        Check(all && at(own("RegionQos"), {"Data", "RegionQos"}).items.size() == 1,
              "everything the menu asks at the start has an answer");
        xp::Match m;
        m.character = m.account = 560;
        m.objectives = 2;
        m.supplies = 400;
        m.supplyCap = 550;
        m.extracted = m.over = true;
        const int64_t money = p.Look()["money"].Int("EC");
        xp::Gain g = p.Apply(m);
        const Value s = at(fab("GetCharacterStatistics", q), {"data", "CharacterStatistics"});
        Check(g.character == 1750 && g.credits == 400 && s.Int("currentLevel") == 1 && s.Int("currentXp") == 750 &&
                  s.Int("totalXp") == 1750 && p.Look()["money"].Int("EC") == money + 400,
              "a match is added");
        m = {};
        m.difficulty = 4;
        m.character = m.account = 1025;
        m.extracted = m.over = true;
        Check(p.Apply(m).character == 10248 && p.Apply({}).character == 0, "and a harder one");
        {
            progress::Save r;
            r.folder = to;
            r.now = p.now;
            r.Open();
            Check(at(r.Look(), {"characters"}).items[0].Find("stats")->Int("totalXp") == 11998,
                  "still there after starting again");
        }
        Value o = own("GenerateCharacterSkillOptions", q);
        const Value opts = at(o, {"Data", "CharacterSkillOptions"});
        Check(ok(o) && opts.items.size() == 3 &&
                  json::Text(at(own("GenerateCharacterSkillOptions", q), {"Data", "CharacterSkillOptions"})) ==
                      json::Text(opts),
              "a level offers three skills, and keeps offering those");
        const auto with = [&](const std::string& k, const std::string& v) {
            return "{\"CharacterId\":\"" + who + "\",\"" + k + "\":\"" + v + "\"}";
        };
        Check(!ok(own("AddSkillToCharacter", with("Skill", "Skill.Nope"))) &&
                  ok(own("AddSkillToCharacter", with("Skill", opts.items[1].text))),
              "one of them can be taken");
        Check(!ok(own("AddSkillToCharacter", with("Skill", opts.items[1].text))), "but not twice");
        const auto one = [&] {
            const Value l = at(own("GetAllCharacters"), {"Data", "Characters"});
            for (auto& c : l.items)
                if (Str(c, "CharacterId") == who) return c;
            return Value();
        };
        const auto skills = [&] { return at(one(), {"CharacterReadOnlyData", "skills"}); };
        const auto gain = [&](int hours) {
            for (int i = 0; i < hours; ++i) {
                clock += 3601;
                p.Apply(m);
            }
        };
        // the first offered skill again and again, each from the answer to the one before
        const auto fill = [&] {
            Value next = at(own("GenerateCharacterSkillOptions", q), {"Data", "CharacterSkillOptions"}), a;
            bool good = !next.items.empty();
            while (good && !next.items.empty()) {
                a = own("AddSkillToCharacter", with("Skill", next.items[0].text));
                const Value* l = a.Find("Data") ? a.Find("Data")->Find("CharacterSkillOptions") : nullptr;
                good = ok(a) && l && l->kind == Value::List && (l->items.empty() || l->items.size() == 3);
                if (good) next = *l;
            }
            return good && !ok(own("GenerateCharacterSkillOptions", q));
        };
        Check(fill() && skills().items.size() == 3, "level 10 has three places, filled one after the other");
        gain(3);
        Check(fill() && skills().items.size() == 6, "level 30 has six");
        gain(15);
        const Value full = fill() ? skills() : Value();
        std::set<std::string> kinds;
        for (auto& k : full.items) kinds.insert(k.text);
        Check(full.items.size() == 10 && kinds.size() == 10, "level 100 has ten");
        {
            const std::string had = full.items[0].text;
            const auto swap = [&](const std::string& to) {
                return own("ConfirmRerollCharacterSkill", "{\"CharacterId\":\"" + who + "\",\"Skill\":\"" + had +
                                                              "\",\"RerollSkillOption\":\"" + to + "\"}");
            };
            const int64_t rich = p.Look()["money"].Int("EC");
            const Value others =
                at(own("RerollCharacterSkillOptions", with("Skill", had)), {"Data", "RerollSkillOptions"});
            Check(others.items.size() == 3 && p.Look()["money"].Int("EC") == rich - 100 && !ok(swap("Skill.Nope")) &&
                      ok(swap(others.items[2].text)) && skills().items[0].text == others.items[2].text,
                  "swapping one costs credits and offers three");
        }
        Check(!ok(own("CreateCharacter", R"({"CombinationIndex":0,"Name":"X","Gender":"Male"})")),
              "three responders are the most");
        const std::string alive = json::Text(one());
        o = own("KillCharacter", q);
        Check(ok(o) && !at(o, {"Data", "Killed"}).on && json::Text(one()) == alive &&
                  at(own("GetMemorialWall"), {"Data", "Characters"}).items.empty(),
              "death takes nothing");
        Check(ok(own("RetireCharacter", q)) && at(own("GetAllCharacters"), {"Data", "Characters"}).items.size() == 2 &&
                  at(own("GetMemorialWall"), {"Data", "Characters"}).items.size() == 1 &&
                  Str(p.Look()["data"], "ActiveCharacterId") != who,
              "level 100 can retire");
        Check(at(own("GenerateCharacterCombinations"), {"Data", "CharacterCombinations"}).items.size() == 3,
              "new ones to choose from");
        o = own("CreateCharacter",
                R"({"CombinationIndex":1,"Name":"New\u202eOne","Gender":"Female","Cosmetics":{"Hair":{"Item":"x"}}})");
        const std::string made = Str(at(o, {"Data"}), "CharacterId");
        Check(ok(o) && made.size() == 16 && at(own("GetAllCharacters"), {"Data", "Characters"}).items.size() == 3,
              "one is made");
        Check(!ok(own("RetireCharacter", "{\"CharacterId\":\"" + made + "\"}")), "too early to retire");
        Check(at(own("GetRetirementProgress"), {"Data", "NextLevelXp"}).Int() == 1500, "retirement");
        const int64_t had = p.Look()["money"].Int("EC");
        const std::string buy =
            R"({"CatalogVersion":"NMRiH2Equipment","ItemId":"AmmoBox:ID_AmmoBox_22LR_Loadout","VirtualCurrency":"EC","Price":-999})";
        Check(ok(fab("PurchaseItem", buy)) && p.Look()["money"].Int("EC") == had - 50,
              "shopping costs what the table says");
        const std::string buyer = Str(p.Look()["data"], "ActiveCharacterId");
        o = own("PurchaseWithVirtualCurrency",
                R"({"ItemId":"AmmoBox:ID_AmmoBox_22LR_Loadout","CurrencyId":"EC","CatalogVersion":"NMRiH2Equipment",)"
                R"("OfferStoreId":"","CharacterId":")" +
                    buyer + "\"}");
        Check(ok(o) && at(o, {"Data", "Items"}).items.size() == 1 && p.Look()["money"].Int("EC") == had - 100,
              "the menus shop for a responder");
        Check(!ok(own("PurchaseWithVirtualCurrency",
                      R"({"ItemId":"nothing","CurrencyId":"EC","CatalogVersion":"NMRiH2Equipment"})")) &&
                  p.Look()["money"].Int("EC") == had - 100,
              "what is not for sale costs nothing");
        Check(
            !ok(fab(
                "PurchaseItem",
                R"({"CatalogVersion":"NMRiH2Equipment","ItemId":"ObjectiveItem:ID_Gear_RescueBeacon","VirtualCurrency":"EC"})")),
            "no rescue beacons");
        {
            const int64_t week = weekly::Week(clock);
            const auto& picks = weekly::kBundles[week % std::size(weekly::kBundles)];
            const weekly::Task &hard = *weekly::Find(picks[0].task), &easy = *weekly::Find(picks[2].task);
            const auto list = [&] { return at(own("GetAssignments"), {"Data", "Assignments"}).items; };
            const auto count = [&](const weekly::Task& t, int n) {
                return ok(own("UpdateAssignmentsStats",
                              "{\"Stats\":{\"" + std::string(t.stat) + "\":" + std::to_string(n) + ",\"else\":9}}"));
            };
            const auto done = [&](int i) { return list().at(i).Find("Stats")->items.at(0).Int("Progress"); };
            const auto claim = [&](int i) {
                return own("ClaimAssignmentRewards",
                           "{\"BundleId\":\"\",\"AssignmentId\":\"" + weekly::Id(picks[i]) + "\"}");
            };
            bool known = true;
            for (auto& bundle : weekly::kBundles)
                for (auto& pick : bundle) known &= weekly::Find(pick.task) != nullptr;
            const int64_t ends = at(own("GetAssignments"), {"Data", "FinishTimestamp"}).Int();
            Check(known && list().size() == 4 && ends > clock && ends - clock <= weekly::kWeek &&
                      Str(list()[0], "State") == "InProgress",
                  "four challenges for the week");
            const int64_t money = p.Look()["money"].Int("EC"), merits = p.Look()["money"].Int("PC");
            Check(count(easy, easy.goal[0] - 1) && done(2) == easy.goal[0] - 1 && !ok(claim(2)) && count(easy, 5) &&
                      done(2) == easy.goal[0] && Str(list()[2], "State") == "Completed" && done(0) == 0,
                  "matches add up");
            Check(ok(claim(2)) && !ok(claim(2)) && Str(list()[2], "State") == "Claimed" &&
                      p.Look()["money"].Int("EC") == money + 500 && p.Look()["money"].Int("PC") == merits + 1,
                  "and pay once");
            count(hard, 3);
            clock = ends;
            Check(list().size() == 4 && done(0) == 0 && done(2) == 0 &&
                      at(own("GetAssignments"), {"Data", "LifetimeCompleted"}).Int() == 1,
                  "a new week starts from nothing");
        }
        {
            const std::string mine = Str(p.Look()["data"], "ActiveCharacterId"), before = json::Text(p.Look());
            p.Apply(m);
            Value sheet;
            const bool read = json::Parse(b.Responder(), sheet);
            const int64_t level = sheet["stats"].Int("currentLevel");
            Check(read && level > 0 && sheet["account"].Int("currentLevel") > 0, "a server hears of the levels");
            Backend host;  // everything unlocked there
            host.folder = to / "host";
            fs::create_directories(host.folder);
            fs::copy_file(argv[2], host.folder / "tables.json");
            host.Open();
            for (Backend* h : {&host, &b}) {
                h->Welcome(2, "Ann", json::Text(sheet));
                const auto say = [&](const std::string& call, const std::string& body = "{}") {
                    Value v;
                    const bool playfab = call.starts_with("UpdateUser");
                    json::Parse(h->Answer({"POST", "", body, playfab ? "a.playfabapi.com" : "a.tbsgameservices.io",
                                           "/client/" + call})
                                    .body,
                                v);
                    return v;
                };
                say("GetResumeAddress?" + kGuest + "2");
                const Value there = at(say("GetAllCharacters"), {"Data", "Characters"});
                const std::string id = there.items.size() == 1 ? Str(there.items[0], "CharacterId") : "";
                int64_t told = -1;
                for (auto& x : at(there.items.at(0), {"CharacterStatistics"}).items)
                    if (Str(x, "StatisticName") == "currentLevel") told = x.Int("StatisticValue");
                Check(id.size() == 16 && id != mine && told == level, "a guest comes with their level");
                say("UpdateUserData", "{\"Data\":{\"ActiveCharacterId\":\"" + id + "\"}}");
                h->Answer({"POST", "", "{\"CharacterId\":\"" + id + "\"}", "a.playfabapi.com",
                           "/client/GetCharacterStatistics"});
            }
            Check(Str(p.Look()["data"], "ActiveCharacterId") == mine &&
                      Str(host.Look()["data"], "ActiveCharacterId").empty(),
                  "and does not take our place");
            std::string t;
            Check(disk::Load(to / "save.json", t) && t == core, "the unlocked save stays as it was");
        }
        Check(!ok(fab("PurchaseItem", R"({"ItemId":"nothing","VirtualCurrency":"EC"})")) &&
                  !ok(fab("AddUserVirtualCurrency", "{}")) &&
                  !ok(own("AddXpToCharacters", "{\"CharacterId\":\"" + who + "\",\"Xp\":1000000}")),
              "there is no call that gives experience or money");
    }
    {
        using namespace backend;
        const fs::path to = dir / "from";
        fs::create_directories(to);
        fs::copy_file(argv[2], to / "tables.json");
        const std::string had =
            R"({"account":{"currentLevel":1,"currentXp":800,"totalXp":2000},"money":{"EC":23},"items":[],"memorial":[{"Status":"retired"}],)"
            R"("data":{"ActiveCharacterId":"B"},"time":77,"characters":[)"
            R"({"CharacterId":"A","Status":"available","stats":{"currentLevel":0},"data":{"name":"Ann","background":"MMAFighter",)"
            R"("skills":["Skill.Sniper_StableShot_Ult","Skill.AdrenalineRush","Skill.Doorbreaker_Ult"],"cosmetics":{"Hair":{"Item":"h"}},)"
            R"("loadouts":{"Slot5":{"ItemId":"x"}}}},)"
            R"({"CharacterId":"B","Status":"available","stats":{"currentLevel":5},"data":{"name":"Bob","background":"CoastGuard",)"
            R"("skills":[],"cosmetics":{},"loadouts":{}}}]})";
        disk::Save(to / "save.json", had);
        progress::Save p;
        p.folder = to;
        Check(p.Open(), "somebody from the unlocked game");
        const Value v = p.Look();
        const Value &a = v.Find("characters")->items.at(0), &b = v.Find("characters")->items.at(1);
        const Value &da = *a.Find("data"), &db = *b.Find("data");
        printf("     %s %s\n", json::Text(*da.Find("skills")).c_str(), json::Text(*db.Find("skills")).c_str());
        Check(da.Find("skills")->items.size() == 1 && !da.Find("skills")->items[0].text.ends_with("_Ult") &&
                  db.Find("skills")->items.size() == 2,
              "keeps as many skills as the level has places for");
        Check(Str(da, "name") == "Ann" && da.Find("cosmetics")->Find("Hair") && da.Find("loadouts")->Find("Slot1") &&
                  json::Text(*da.Find("loadouts")).find("\"x\"") == std::string::npos &&
                  v.Find("account")->Int("currentXp") == 800 && v.Find("money")->Int("EC") == 23 &&
                  v.Find("memorial")->items.empty() && Str(*v.Find("data"), "ActiveCharacterId") == "B",
              "with name, looks, level and money");
        std::string t;
        Check(disk::Load(to / "save.json", t) && t == had, "and the old save is untouched");
        std::string sky;
        progress::Save away, home;
        for (auto* x : {&away, &home}) {
            x->folder = x == &away ? to : dir / "home";
            x->now = [] { return 1900000000; };
            x->download = [&](std::string& s) {
                s = sky;
                return sky.empty() ? Backend::Cloud::Empty : Backend::Cloud::Full;
            };
            x->upload = [&](const std::string& s) {
                sky = s;
                return true;
            };
        }
        away.Open();
        xp::Match m;
        m.character = 1000;
        m.extracted = m.over = true;
        away.Apply(m);
        away.Leave();
        fs::create_directories(home.folder);
        fs::copy_file(argv[2], home.folder / "tables.json");
        disk::Save(home.folder / "save.json", had);
        home.Open();
        std::string answer;
        home.Ask("getallcharacters", "{}", answer);
        Check(!sky.empty() && json::Text(home.Look()) == json::Text(away.Look()), "Steam Cloud wins over a new copy");
    }
    printf("progression: %d failures\n", fails);
    return fails ? 1 : 0;
}
