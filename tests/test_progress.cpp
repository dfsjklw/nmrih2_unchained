#include "../core/backend.h"
static int fails;

static void Check(bool ok, const char* w) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", w);
    fails += !ok;
}

static std::string Http(int port, const std::string& text) {
    net::Socket s(socket(AF_INET, SOCK_STREAM, 0));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(u_short(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s.s, reinterpret_cast<sockaddr*>(&a), sizeof a)) return "no";
    std::string t = text, r;
    net::Transfer(s.s, t.data(), t.size(), true, GetTickCount64() + 3000);
    char b[4096];
    while (net::Wait(s.s, false, GetTickCount64() + 3000)) {
        const int k = recv(s.s, b, sizeof b, 0);
        if (k <= 0) break;
        r.append(b, size_t(k));
    }
    return r;
}

int main(int, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    namespace fs = std::filesystem;
    const fs::path dir = argv[1];
    fs::remove_all(dir);
    fs::create_directories(dir);
    {
        using namespace json;
        Value v;
        const std::string t =
            R"({"a":[1,-2.50,1e3,true,null],"b":{"c":"x\"\\\n\u00e9\ud83d\ude00"},"big":12345678901234567890})";
        Check(Parse(t, v) && v.Find("a")->items[1].text == "-2.50" && v.Find("big")->text == "12345678901234567890" &&
                  v.Find("b")->Find("c")->text == "x\"\\\n\xc3\xa9\xf0\x9f\x98\x80",
              "json is read");
        Value w;
        Check(Parse(Text(v), w) && Text(w) == Text(v), "and written back the same");
        bool bad = false;
        for (auto* s : {"", "{", "[1,]", "{\"a\" 1}", "\"\\q\"", "\"\\ud800\"", "01x", "1 2", "-", "nul", "\"a\nb\""})
            bad |= Parse(s, v);
        Check(!bad, "broken json is refused");
        Check(!Parse(std::string(5000, '['), v), "so is a deep one");
    }
    {
        const fs::path f = dir / "s" / "save.json";
        for (int i = 0; i < 9; ++i) disk::Save(f, "v" + std::to_string(i));
        std::string t;
        Check(disk::Load(f, t) && t == "v8" && disk::Load(f.wstring() + L".1", t) && t == "v7" &&
                  disk::Load(f.wstring() + L".5", t) && t == "v3" && !fs::exists(f.wstring() + L".6"),
              "the save and its last five");
    }
    {
        local::Service s;
        std::atomic<int> asked{0};
        local::Request seen;
        s.answer = [&](const local::Request& q) {
            ++asked;
            seen = q;
            return local::Reply{200, "{\"ok\":1}"};
        };
        Check(s.Start(), "the service starts");
        const std::string u =
            s.Url("https://v22-characters.prod.nmrih2.tbsgameservices.io/client/GetAllCharacters?x=1");
        const std::string path = u.substr(u.find('/', 8));
        Check(u.starts_with("http://127.0.0.1:") && path.size() > 40, "its address");
        Check(s.Url("https://evil.com/a").empty() && s.Url("https://eviltbsgameservices.io/a").empty() &&
                  s.Url("https://evil.com@x.playfabapi.com/a").empty() && s.Url("http://x.playfabapi.com/a").empty(),
              "nobody else's");
        const std::string a =
            Http(s.Port(), "POST " + path + " HTTP/1.1\r\nHost: x\r\nContent-Length: 17\r\n\r\n{\"token\":\"HUSH2\"}");
        Check(a.starts_with("HTTP/1.1 200") && a.ends_with("\r\n\r\n{\"ok\":1}"), "the game gets the answer");
        Check(seen.host == "v22-characters.prod.nmrih2.tbsgameservices.io" &&
                  seen.target == "/client/GetAllCharacters?x=1" && seen.body.size() == 17 && seen.method == "POST",
              "to its question");
        const auto refused = [&](const std::string& p) {
            return Http(s.Port(), "GET " + p + " HTTP/1.1\r\n\r\n").starts_with("HTTP/1.1 403") && asked == 1;
        };
        Check(refused("/x/v.playfabapi.com/Client/GetTitleData"), "nobody gets in without the key");
        std::string other = path;
        other.replace(34, other.find('/', 34) - 34, "evil.com");
        Check(refused(other), "nor asks for another place");
    }
    {  // somebody new, with the game's own tables
        using namespace backend;
        const fs::path to = dir / "me";
        fs::create_directories(to);
        fs::copy_file(argv[2], to / "tables.json");
        Backend b;
        b.folder = to;
        b.steam = [] { return 76561190000000001ull; };
        b.log = [](const std::string& s) { printf("     %s\n", s.c_str()); };
        int64_t clock = 1800000000;
        b.now = [&] { return clock; };
        Check(b.Open(), "a new save");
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
        Check(who.size() == 16 && Str(b.Look()["data"], "ActiveCharacterId") == who, "the first responder is in use");
        Check(ok(create(1, "Two")) && ok(create(2, "Three")), "two more");

        // Every answer needs at least the fields the official one had. "@" stands for a responder.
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
        Value o = own("GenerateCharacterSkillOptions", q);
        const Value opts = at(o, {"Data", "CharacterSkillOptions"});
        const bool best = std::all_of(opts.items.begin(), opts.items.end(), [](const Value& s) {
            return s.text.ends_with("_Ult") || s.text.ends_with(".Ult");
        });
        Check(ok(o) && opts.items.size() >= 40 && opts.items.size() <= b.SkillCount() && best,
              "every skill is offered, as Expert");
        const auto with = [&](const std::string& k, const std::string& v) {
            return "{\"CharacterId\":\"" + who + "\",\"" + k + "\":\"" + v + "\"}";
        };
        Check(!ok(own("AddSkillToCharacter", with("Skill", "Skill.Nope"))) &&
                  ok(own("AddSkillToCharacter", with("Skill", opts.items[1].text))),
              "one of them can be taken");
        Check(!ok(own("AddSkillToCharacter", with("Skill", opts.items[1].text))), "but not twice");
        {
            const Value next = at(own("GenerateCharacterSkillOptions", q), {"Data", "CharacterSkillOptions"});
            const Value a = own("AddSkillToCharacter", with("Skill", next.items[0].text));
            const Value more = at(a, {"Data", "CharacterSkillOptions"});
            Check(ok(a) && more.items.size() > 20, "the answer brings the next choices");
            Check(ok(own("AddSkillToCharacter", with("Skill", more.items[0].text))), "which can be taken right away");
        }
        Value last;
        for (int i = 0; i < 12; ++i) {
            const Value l = at(own("GenerateCharacterSkillOptions", q), {"Data", "CharacterSkillOptions"});
            if (!l.items.empty()) last = own("AddSkillToCharacter", with("Skill", l.items.back().text));
        }
        const auto skills = [&] {
            const Value l = at(own("GetAllCharacters"), {"Data", "Characters"});
            for (auto& c : l.items)
                if (Str(c, "CharacterId") == who) return at(c, {"CharacterReadOnlyData", "skills"});
            return Value();
        };
        const Value ten = skills();
        std::set<std::string> kinds;
        for (auto& k : ten.items) kinds.insert(k.text);
        Check(ten.items.size() == 10 && kinds.size() == 10, "ten at level one");
        const Value* const none = last.Find("Data") ? last.Find("Data")->Find("CharacterSkillOptions") : nullptr;
        Check(none && none->kind == Value::List && none->items.empty(), "with no choices after the last one");
        const Value others =
            at(own("RerollCharacterSkillOptions", with("Skill", ten.items[3].text)), {"Data", "RerollSkillOptions"});
        const auto swap = [&](const std::string& to) {
            return own("ConfirmRerollCharacterSkill", "{\"CharacterId\":\"" + who + "\",\"Skill\":\"" +
                                                          ten.items[3].text + "\",\"RerollSkillOption\":\"" + to +
                                                          "\"}");
        };
        Check(others.items.size() > 20 && others.items[0].text == ten.items[3].text && !ok(swap("Skill.Nope")) &&
                  ok(swap(others.items.back().text)) && skills().items[3].text == others.items.back().text,
              "one can be swapped for any other, or kept");
        {
            const Value gear = at(fab("GetCharacterInventory", q), {"data", "Inventory"}),
                        clothes = at(fab("GetUserInventory"), {"data", "Inventory"}),
                        rank = at(own("GetRetirementProgress"), {"Data"});
            std::set<std::string> have;
            for (auto& i : gear.items) have.insert(Str(i, "ItemId"));
            Check(gear.items.size() == 68 && have.size() == 68 && clothes.items.size() > 300 &&
                      rank.Int("LoadoutSlots") == 5,
                  "all gear, clothes and gear slots are there");
            Check(std::none_of(clothes.items.begin(), clothes.items.end(),
                               [](const Value& i) { return Str(i, "ItemId") == "0020317886742740"; }),
                  "but nothing that is sold for real money");
        }
        Check(!ok(own("CreateCharacter", R"({"CombinationIndex":0,"Name":"X","Gender":"Male"})")),
              "three responders are the most");
        o = own("KillCharacter", q);
        Check(ok(o) && !at(o, {"Data", "Killed"}).on &&
                  at(own("GetAllCharacters"), {"Data", "Characters"}).items.size() == 3,
              "nobody is lost by dying");
        o = own("RetireCharacter", q);
        Check(ok(o) && !at(o, {"Data"}).Int("ExperienceAwarded") &&
                  at(own("GetAllCharacters"), {"Data", "Characters"}).items.size() == 2 &&
                  at(own("GetMemorialWall"), {"Data", "Characters"}).items.size() == 1 &&
                  Str(b.Look()["data"], "ActiveCharacterId") != who,
              "retiring makes room at any time");
        Check(at(own("GenerateCharacterCombinations"), {"Data", "CharacterCombinations"}).items.size() == 3,
              "new ones to choose from");
        o = own("CreateCharacter",
                R"({"CombinationIndex":1,"Name":"New\u202eOne","Gender":"Female","Cosmetics":{"Hair":{"Item":"x"}}})");
        const std::string made = Str(at(o, {"Data"}), "CharacterId");
        Check(ok(o) && made.size() == 16 && at(own("GetAllCharacters"), {"Data", "Characters"}).items.size() == 3,
              "one is made");
        {  // somebody with levels, from an older version
            Value old = b.Look();
            old["account"]["currentLevel"] = 40;
            for (auto& x : old["characters"].items) x["stats"]["currentLevel"] = 70;
            const fs::path at2 = dir / "old";
            fs::create_directories(at2);
            fs::copy_file(argv[2], at2 / "tables.json");
            disk::Save(at2 / "save.json", json::Text(old));
            Backend r;
            r.folder = at2;
            const bool open = r.Open();
            const std::string all2 =
                r.Answer({"POST", "", "{}", "a.tbsgameservices.io", "/client/GetAllCharacters"}).body +
                r.Answer({"POST", "", "{}", "a.playfabapi.com", "/client/GetPlayerStatistics"}).body;
            Check(open && all2.find(":70") == std::string::npos && all2.find(":40") == std::string::npos &&
                      r.Look()["characters"].items[0].Find("stats")->Int("currentLevel") == 70,
                  "older levels are not told, but kept");
        }
        {  // somebody else on our server
            const auto login = [&](int n) {
                b.Answer({"GET", "", "{}", "a.tbsgameservices.io", "/GetResumeAddress?" + kGuest + std::to_string(n)});
            };
            const auto end = [&](const std::string& c) {
                return at(fab("GetCharacterStatistics", "{\"CharacterId\":\"" + c + "\"}"),
                          {"data", "CharacterStatistics"});
            };
            const Value left = b.Look()["characters"];  // one is enough here
            for (auto& x : left.items)
                if (Str(x, "CharacterId") != Str(b.Look()["data"], "ActiveCharacterId"))
                    own("RetireCharacter", "{\"CharacterId\":\"" + Str(x, "CharacterId") + "\"}");
            const std::string mine = Str(b.Look()["data"], "ActiveCharacterId"), before = json::Text(b.Look());
            const std::string sheet = b.Responder();
            b.Welcome(2, "Ann", sheet);
            login(2);
            const Value there = at(own("GetAllCharacters"), {"Data", "Characters"});
            const std::string id = there.items.size() == 1 ? Str(there.items[0], "CharacterId") : "";
            Check(id.size() == 16 && id != mine &&
                      json::Text(at(there.items[0], {"CharacterReadOnlyData", "skills"})) ==
                          json::Text(*b.Look()["characters"].items.back().Find("data")->Find("skills")) &&
                      Str(at(fab("GetPlayerCombinedInfo"),
                             {"data", "InfoResultPayload", "UserData", "ActiveCharacterId"}),
                          "Value") == id,
                  "a guest has a responder of their own");
            Check(ok(fab("UpdateUserData", "{\"Data\":{\"ActiveCharacterId\":\"" + id + "\"}}")) &&
                      Str(b.Look()["data"], "ActiveCharacterId") == mine,
                  "which does not become ours");
            Check(!end(id).fields.empty() || !end(id).items.empty(), "with its numbers");
            Check(at(own("GetAllCharacters"), {"Data", "Characters"}).items.size() == 1 &&
                      Str(at(own("GetAllCharacters"), {"Data", "Characters"}).items[0], "CharacterId") == mine,
                  "and we have ours again");
            Check(!ok(own("KillCharacter", "{\"CharacterId\":\"" + id + "\"}")) && json::Text(b.Look()) == before,
                  "our save does not change");
            const std::string mad =
                R"({"data":{"name":"A\u202eB\nCDEFGHIJKLMNOPQRSTUVWXYZABCDEFG","gender":7,"background":"God","skills":["Skill.Nope",)"
                R"("Skill.Athlete_Ult","Skill.Athlete_Ult",5,{}],"cosmetics":{"Hair":{"Item":"../../x y","Colors":"z"},"a b":{}},)"
                R"("loadouts":{"Slot1":{"ItemId":"Everything"},"Slot2":{"ItemId":"Resource:ID_HerbalRemedy"},"Slot9":{}}},)"
                R"("stats":{"currentLevel":1e99,"totalXp":-5},"account":[]})";
            b.Welcome(3, "Ann", mad);
            login(3);
            const Value whole = at(own("GetAllCharacters"), {"Data", "Characters"}).items.at(0),
                        odd = at(whole, {"CharacterReadOnlyData"});
            const Value* worn = odd.Find("loadouts");
            Check(odd.Find("skills")->items.size() == 1 && Str(odd, "name").size() <= 24 &&
                      json::Text(odd).find("God") == std::string::npos &&
                      json::Text(odd).find("..") == std::string::npos &&
                      json::Text(odd).find("Everything") == std::string::npos && worn && !worn->Find("Slot9") &&
                      Str(*worn->Find("Slot2"), "ItemId") == "Resource:ID_HerbalRemedy",
                  "only what the game knows is taken over");
            end(Str(whole, "CharacterId"));
            for (auto* bad : {"", "[]", "{", "{\"data\":3}", "{\"data\":{\"skills\":{\"a\":1},\"loadouts\":[1]}}"}) {
                b.Welcome(4, "Eve", bad);
                login(4);
                const Value l = at(own("GetAllCharacters"), {"Data", "Characters"});
                if (l.items.size() != 1 || Str(at(l.items[0], {"CharacterReadOnlyData"}), "name") != "Eve")
                    Check(false, bad);
                end(Str(l.items.at(0), "CharacterId"));
            }
            login(2);  // two at once: the second waits for the first
            std::atomic<bool> through = false;
            std::thread second([&] {
                login(0);
                through = true;
            });
            Sleep(200);
            const bool waited = !through;
            end(id);
            second.join();
            Check(waited && Str(at(own("GetAllCharacters"), {"Data", "Characters"}).items.at(0), "CharacterId") == mine,
                  "logins do not mix");
            end(mine);
        }
        Check(!ok(fab("PurchaseItem", R"({"ItemId":"nothing","VirtualCurrency":"EC"})")) &&
                  !ok(fab("AddUserVirtualCurrency", "{}")) &&
                  !ok(own("AddXpToCharacters", "{\"CharacterId\":\"" + who + "\",\"Xp\":1000000}")),
              "there is no call that gives experience or money");
        {  // the second copy in the Steam Cloud
            using Cloud = Backend::Cloud;
            const auto pc = to / "pc", other = to / "other";
            std::string sky, tables, t;
            bool there = false, awake = false, takes = true;
            disk::Load(to / "tables.json", tables);
            for (auto& d : {pc, other}) {
                fs::remove_all(d);
                disk::Save(d / "tables.json", tables);
            }
            auto on = [&](Backend& x, const fs::path& d, int64_t clock) {
                x.folder = d;
                x.now = [clock] { return clock; };
                x.download = [&](std::string& s) {
                    if (!awake) return Cloud::Wait;
                    s = sky;
                    return there ? Cloud::Full : Cloud::Empty;
                };
                x.upload = [&](const std::string& s) {
                    if (takes) sky = s, there = true;
                    return takes;
                };
                return x.Open();
            };
            auto call = [](Backend& x, const char* what, const std::string& body = "{}") {
                local::Request q;
                q.host = "x.tbsgameservices.io";
                q.target = std::string("/client/") + what;
                q.body = body;
                return x.Answer(q);
            };
            auto people = [](Backend& x) { return x.Look()["characters"].items.size(); };
            disk::Load(to / "save.json", t);
            disk::Save(pc / "save.json", t);
            Backend a;
            on(a, pc, 1000);
            const size_t everybody = people(a);
            const std::string first = Str(a.Look()["characters"].items.at(0), "CharacterId");
            const std::string whom = "{\"CharacterId\":\"" + first + "\"}";
            call(a, "GetAllCharacters");
            Check(everybody && !there, "the cloud waits for Steam");
            awake = true;
            call(a, "GetAllCharacters");
            Check(there, "the first copy goes up");
            {
                Backend later;
                on(later, other, 1);
                Check(!people(later), "a new folder starts empty");
                call(later, "GetAllCharacters");
                Check(people(later) == everybody && disk::Load(other / "save.json", t) && t == sky,
                      "and gets its people back");
            }
            takes = false;
            const std::string before = sky;
            call(a, "RetireCharacter", whom);
            Check(people(a) == everybody - 1 && sky == before, "a cloud that is full does not lose the save");
            takes = true;
            a.Leave();
            Check(sky != before && json::Text(a.Look()) == sky, "leaving sends the rest");
            {
                Backend later;  // an older save here, a newer one there
                on(later, other, 1);
                call(later, "GetAllCharacters");
                Check(people(later) == everybody - 1 && disk::Load(other / "save.json.1", t) && t == before,
                      "the newer save wins and the older stays");
            }
            {
                const std::string newer = sky;
                sky = before;
                Backend later;
                on(later, other, 1);
                call(later, "GetAllCharacters");
                Check(people(later) == everybody - 1 && sky == newer && disk::Load(other / "save.cloud.json", t) &&
                          t == before,
                      "an older cloud makes way and stays on the disk");
            }
            for (const char* bad : {"{broken", "[]", "{\"characters\":[]}"}) {
                sky = bad;
                Backend later;
                on(later, other, 1);
                call(later, "GetAllCharacters");
                Check(people(later) == everybody - 1 && sky != bad, "nonsense in the cloud changes nothing here");
            }
        }
        disk::Save(to / "save.json", "{broken");
        Backend r;
        r.folder = to;
        Check(r.Open() && r.Look()["characters"].items.size() >= 1, "a damaged save falls back");
        Check(Own(1) != Own(2) && Own(1).size() == 16, "everybody has a number of their own");
    }
    printf("progress: %d failures\n", fails);
    return fails ? 1 : 0;
}
