// The player's responders, unlocks and money, kept on this PC. Answers the questions the game would ask the publisher's
// service, in the same words, from one save file and the game's own tables (level curve, prices, skills). Nothing here
// is reachable from a game server.
// A mod may answer in our place (UnchainedApi::responders). It can build on this class: the virtual functions are what
// makes everything free and unlocked.
#pragma once
#include "local_service.h"
#include "save_file.h"
#include <ctime>
#include <random>
#include <map>
#include <set>

namespace backend {
using json::Value;
using List = std::vector<Value>;

inline Value Lst(List l = {}) {
    Value v = Value::Make(Value::List);
    v.items = std::move(l);
    return v;
}

inline Value Obj(std::vector<std::pair<std::string, Value>> f = {}) {
    Value v = Value::Make(Value::Object);
    v.fields = std::move(f);
    return v;
}

inline std::string Str(const Value& v, const std::string& k) {
    const Value* f = v.Find(k);
    return f && f->kind == Value::String ? f->text : std::string();
}

inline std::string Id() {
    std::string r = net::Random().substr(0, 16);
    for (auto& c : r) c = char(toupper(c));
    return r;
}

inline std::string Own(uint64_t steam) {
    uint64_t h = 14695981039346656037ull;
    for (char c : "unchained " + std::to_string(steam)) h = (h ^ uint8_t(c)) * 1099511628211ull;
    char b[17];
    snprintf(b, sizeof b, "%016llX", (unsigned long long)h);
    return b;
}  // the same person has the same number on every server, and a different one on their official account

inline const std::string kGuest = "unchained-guest=";     // marks the first question of somebody's login
inline const std::string kSheet = "unchained-responder";  // our own question: the responder in use, for a server

class Backend {
public:
    std::filesystem::path folder;
    std::string file = "save.json";
    std::function<uint64_t()> steam = [] { return 0ull; };
    std::function<std::string()> name = [] { return std::string("Player"); };
    std::function<int64_t()> now = [] { return int64_t(time(nullptr)); };
    std::function<void(const std::string&)> log = [](auto&) {};

    // The second copy, in the player's Steam Cloud.
    enum class Cloud { Wait, Off, Empty, Full };  // Wait: Steam has not started yet
    std::function<Cloud(std::string&)> download = [](auto&) { return Cloud::Off; };
    std::function<bool(const std::string&)> upload = [](auto&) { return false; };

    // Somebody else who answers for the player: a call and its question in, the answer out. False if it failed.
    std::function<bool(const std::string&, const std::string&, std::string&)> other;

    virtual ~Backend() = default;

    // A damaged save falls back to the newest of the kept ones.
    bool Open() {
        std::lock_guard l(lock_);
        std::string t;
        if (!disk::Load(folder / "tables.json", t) || !json::Parse(t, tables_) || !tables_.Find("title") ||
            !tables_.Find("shop")) {
            log("progress: no tables");
            return false;
        }
        Prepare();
        for (auto& c : tables_["shop"].fields)  // responders survive death, so this request needs no action
            std::erase_if(c.second.items, [](auto& i) { return Str(i, "ItemId").ends_with("RescueBeacon"); });
        for (int i = 0; i <= 5; ++i) {
            const auto f =
                i ? std::filesystem::path((folder / file).wstring() + L"." + std::to_wstring(i)) : folder / file;
            Value v;
            if (disk::Load(f, t) && IsSave(t, v)) {
                if (i) log("progress: the save was damaged, using backup " + std::to_string(i));
                save_ = std::move(v);
                open_ = true;
                Fix();
                return true;
            }
        }
        std::error_code e;
        if (std::filesystem::exists(folder / file, e)) {
            std::filesystem::copy_file(folder / file, Beside("damaged"),
                                       std::filesystem::copy_options::overwrite_existing, e);
            log("progress: the save cannot be read, kept as " + Beside("damaged").filename().string());
        }
        save_ = First();
        open_ = true;
        Fix();
        log("progress: starting a new save");
        return disk::Save(folder / file, json::Text(save_));
    }

protected:
    // ---- what a mod may do its own way ---------------------------------------------------------
    virtual void Prepare() { Unlock(); }  // the tables, before anybody reads them

    virtual Value First() {  // the save of someone new
        return Obj({{"v", 1},
                    {"account", Obj()},
                    {"money", Obj()},
                    {"items", Lst()},
                    {"characters", Lst()},
                    {"data", Obj({{"NewlyCreated", "true"}})},
                    {"memorial", Lst()}});
    }

    // Unchained has no levels. Levels from an older save stay in the file and out of our answers.
    virtual Value Told(Value stats) {
        for (auto* k : {"currentLevel", "currentXp", "totalXp", "totalRetirementXp"}) stats[k] = 0;
        return stats;
    }

    // The skills a responder can take. instead: one the player is about to replace. Here everything the responder
    // lacks, in its best form.
    virtual Value Skills(Value& c, const std::string& instead) {
        const Value all = Table("characterSkills");
        const Value& have = c["data"]["skills"];
        Value out = Lst();
        if (!instead.empty()) out.items.push_back(instead);  // the way to leave it as it is
        for (auto& s : all.fields) {
            if (s.first == instead || Has(&have, s.first) || !Better(all, s.first).empty()) continue;
            if (!Clash(all, have, s.first, instead)) out.items.push_back(s.first);
        }
        return out;
    }

    // What the picker shows for the next free place.
    virtual Value Offer(Value& c) { return Skills(c, ""); }

    // Everybody owns everything the game does not sell for real money.
    virtual Value Owned(const Value& mine, const char* catalog) {
        Value& all = owned_[catalog];
        std::set<std::string> have;
        if (all.kind != Value::List) {
            all = Lst();
            const Value* shop = tables_.Find("shop")->Find(catalog);
            for (auto& g : shop ? shop->items : Value().items)
                if (const Value* price = g.Find("VirtualCurrencyPrices"); price && price->Find("EC"))
                    for (auto& x : Unpack(g))
                        if (have.insert(Str(x, "ItemId")).second) all.items.push_back(x);
        }
        Value r = all;
        if (have.empty())
            for (auto& x : all.items) have.insert(Str(x, "ItemId"));
        for (auto& x : mine.items)
            if (have.insert(Str(x, "ItemId")).second) r.items.push_back(x);
        return r;
    }

    // The game asks for the rank to know how many gear slots are open.
    virtual Value Rank() {
        return Obj({{"TotalRetirementXp", 0},
                    {"RetirementLevel", 0},
                    {"RetirementXp", 0},
                    {"NextLevelXp", 1},
                    {"LoadoutSlots", kLoadout},
                    {"UnlockedLoadoutItems", Lst()},
                    {"UnlockedSkills", Lst()},
                    {"ResponderLevelBoost", 0}});
    }

    // Retiring frees a place for somebody new.
    virtual Value Retire(Value& c) {
        const std::string id = Str(c, "CharacterId");
        Bury(c);
        Value r = Rank();
        r["CharacterId"] = Value(id);
        r["ExperienceAwarded"] = 0;
        r["ItemRewards"] = Lst();
        return r;
    }

public:
    // ---- players on our server ---------------------------------------------------------------
    // The game asks for a joining player's responder with the host's own account, so it would give everybody a copy of
    // the host's. The questions of one login follow each other: resume address, account, responders, statistics. Only
    // the first identifies the player, so we hold it back until the previous login finishes.

    // What we tell a server about the responder in use.
    std::string Responder() {
        std::lock_guard l(lock_);
        if (std::string t; other) return other(kSheet, "", t) ? t : "";
        const Value* c = open_ ? Char(Active()) : nullptr;
        return c ? json::Text(Obj({{"data", *c->Find("data")},
                                   {"stats", Told(*c->Find("stats"))},
                                   {"account", Told(save_["account"])}}))
                 : "";
    }

    std::atomic<bool> rankAsked = false;

    size_t SkillCount() {
        std::lock_guard l(lock_);
        const Value all = Table("characterSkills");
        return size_t(
            std::count_if(all.fields.begin(), all.fields.end(), [&](auto& s) { return Better(all, s.first).empty(); }));
    }

    void Welcome(int guest, const std::string& player, const std::string& responder) {
        std::lock_guard l(lock_);
        if (open_) guests_[guest] = Check(player, responder);
        while (guests_.size() > 64) guests_.erase(guests_.begin());
    }

    // The answer to one question about the player, for whoever uses this class without a web service around it.
    bool Ask(const std::string& call, const std::string& question, std::string& answer) {
        if (call == kSheet) return !(answer = Responder()).empty();
        std::lock_guard l(lock_);
        if (!open_) return false;
        if (cloud_ == Cloud::Wait) Sync();
        Value q;
        if (!json::Parse(question, q)) q = Obj();
        const Value d = Do(call, q);
        if (!fail_.empty()) log("progress: " + call + ": " + fail_);
        answer = json::Text(d);
        return fail_.empty();
    }

    // Steam closes: the last chance to send what is not there yet.
    void Leave() {
        std::lock_guard l(lock_);
        Sync();
        cloud_ = Cloud::Off;
    }

    local::Reply Answer(const local::Request& a) {
        if (const size_t at = a.target.find(kGuest); at != std::string::npos)
            NextLogin(atoi(a.target.c_str() + at + kGuest.size()));
        std::lock_guard l(lock_);
        if (cloud_ == Cloud::Wait) Sync();
        Value q;
        if (!json::Parse(a.body, q)) q = Obj();
        std::string call = a.target.substr(0, a.target.find_first_of("?#"));
        call = local::Lower(call.substr(call.rfind('/') + 1));
        const bool fab = a.host.ends_with(".playfabapi.com");
        fail_.clear();
        Value d;
        if (call == "getretirementprogress") rankAsked = true;
        if (!open_)
            fail_ = "no save";
        else if (!ForGuest(call, q, d)) {
            if (std::string t; !other)
                d = Do(call, q);
            else if (!other(call, a.body, t) || !json::Parse(t, d))
                fail_ = "no answer";
        }
        local::Reply r;
        if (!fail_.empty()) log("progress: " + call + ": " + fail_);
        if (fab) {
            r.status = fail_.empty() ? 200 : 400;
            r.body = json::Text(fail_.empty() ? Obj({{"code", 200}, {"status", "OK"}, {"data", d}})
                                              : Obj({{"code", 400},
                                                     {"status", "BadRequest"},
                                                     {"error", "InvalidParams"},
                                                     {"errorCode", 1000},
                                                     {"errorMessage", fail_}}));
        } else
            r.body = json::Text(fail_.empty() ? Obj({{"Success", true}, {"Data", d}})
                                              : Obj({{"Success", false}, {"Error", 400}, {"ErrorMessage", fail_}}));
        return r;
    }

    Value Look() {
        std::lock_guard l(lock_);
        return save_;
    }

protected:
    Value Do(const std::string& call, const Value& q) {
        fail_.clear();
        changed_ = false;
        Value d = Fab(call, q);
        if (fail_ == kNotHere) {
            fail_.clear();
            d = Own(call, q);
        }
        if (changed_ && fail_.empty()) Write();
        return d;
    }

    void Write() {
        save_["time"] = Value(std::max(now(), save_.Int("time") + 1));  // later than before, whatever the clock says
        if (!disk::Save(folder / file, json::Text(save_))) log("progress: the save could not be written");
        unsent_ = true;
        Sync();
    }

    std::filesystem::path Beside(const char* what) {
        return folder / (file.substr(0, file.rfind('.')) + "." + what + ".json");
    }

    void NextLogin(int guest) {
        for (;;) {
            {
                std::lock_guard l(lock_);
                if (login_ < 0 || GetTickCount64() > loginUntil_) {
                    login_ = guest;
                    loginUntil_ = GetTickCount64() + 5000;
                    return;
                }
            }
            Sleep(10);
        }
    }

    bool ForGuest(const std::string& call, const Value& q, Value& answer) {
        const auto guest = guests_.find(GetTickCount64() <= loginUntil_ ? login_ : -1);
        if (call == "getcharacterstatistics") {
            login_ = -1;
            for (auto& g : guests_)
                if (Str(g.second["character"], "CharacterId") == Str(q, "CharacterId")) {
                    answer = Obj({{"CharacterStatistics", g.second["character"]["stats"]}});
                    return true;
                }
            return false;
        }
        if (call == "updateuserdata") {
            // The game picks a responder for the guest and wants to note it in the account, which is the host's.
            const Value* data = q.Find("Data");
            const std::string picked = data ? Str(*data, "ActiveCharacterId") : "";
            answer = Obj({{"DataVersion", 1}});
            if (picked.empty() || (!other && Char(picked))) return false;
            return !other || std::any_of(guests_.begin(), guests_.end(),
                                         [&](auto& g) { return Str(g.second["character"], "CharacterId") == picked; });
        }
        if (guest == guests_.end()) return false;
        Value& character = guest->second["character"];
        if (call == "getallcharacters")
            answer = Obj({{"Characters", Lst({Show(character, character["stats"])})}});
        else if (call == "getplayercombinedinfo") {
            answer = Obj({{"PlayFabId", backend::Own(steam())}, {"InfoResultPayload", Info(true)}});
            Value& info = answer["InfoResultPayload"];
            info["UserData"] = Obj({{"ActiveCharacterId", Entry(Str(character, "CharacterId"))}});
            info["PlayerStatistics"] = Stats(guest->second["account"], "Value", true);
            info["CharacterList"] = Lst({Listed(character)});
        } else
            return false;
        return true;
    }

    // A guest's responder comes from another PC. We take over what the game knows and fill in the rest as for a new
    // one.
    Value Check(const std::string& player, const std::string& text) {
        Value in;
        if (!json::Parse(text, in) || in.kind != Value::Object) in = Obj();
        const Value none = Obj();
        const auto part = [&](const Value& v, const char* k) -> const Value& {
            const Value* x = v.Find(k);
            return x && x->kind == Value::Object ? *x : none;
        };
        const Value &data = part(in, "data"), &worn = part(data, "cosmetics"), &gear = part(data, "loadouts");
        const auto word = [](const Value& v) {
            return v.kind == Value::String && v.text.size() <= 80 &&
                           v.text.find_first_not_of(
                               "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_:.#-") ==
                               std::string::npos
                       ? v.text
                       : std::string();
        };
        const auto numbers = [](const Value& from) {
            Value r = Obj();
            for (auto* k : kStats) r[k] = Value(std::clamp<int64_t>(from.Int(k), 0, 100000000));
            r["currentLevel"] = Value(std::min<int64_t>(r.Int("currentLevel"), 999));
            return r;
        };

        const std::string called = net::Clean(Str(data, "name"), 24), background = Str(data, "background");
        const Value templates = Table("characterTemplates"), all = Table("characterSkills");
        const bool known = std::any_of(templates.items.begin(), templates.items.end(),
                                       [&](auto& t) { return Str(t, "background") == background; });
        Value c = Obj({{"CharacterId", Id()},
                       {"Status", "available"},
                       {"data", Obj({{"gender", Str(data, "gender") == "Female" ? "Female" : "Male"},
                                     {"name", called.empty() ? net::Clean(player, 24) : called},
                                     {"background", known                     ? background
                                                    : templates.items.empty() ? ""
                                                                              : Str(templates.items[0], "background")},
                                     {"skills", Lst()},
                                     {"cosmetics", Obj()},
                                     {"version", 1},
                                     {"generatedCharacterSkillOptions", Lst()},
                                     {"loadouts", Kit()}})},
                       {"stats", numbers(part(in, "stats"))},
                       {"items", Lst()}});
        Value& d = c["data"];
        if (const Value* skills = data.Find("skills"))
            for (auto& s : skills->items)
                if (int(d["skills"].items.size()) < Slots(c) && all.Find(s.text) && !Has(&d["skills"], s.text) &&
                    !Clash(all, d["skills"], s.text, ""))
                    d["skills"].items.push_back(s.text);
        for (auto& f : worn.fields) {
            if (d["cosmetics"].fields.size() >= 20 || word(Value(f.first)).empty() || f.second.kind != Value::Object)
                continue;
            Value w = Obj({{"Item", word(f.second.Find("Item") ? *f.second.Find("Item") : Value())}});
            if (const Value* v = f.second.Find("Variant"); v && !word(*v).empty()) w["Variant"] = word(*v);
            if (const Value* l = f.second.Find("Colors"); l && !l->items.empty()) {
                w["Colors"] = Lst();
                for (auto& x : l->items)
                    if (w["Colors"].items.size() < 8) w["Colors"].items.push_back(word(x));
            }
            d["cosmetics"][f.first] = w;
        }
        if (!gear.fields.empty())
            for (int i = 1; i <= kLoadout; ++i) {
                const std::string slot = "Slot" + std::to_string(i), item = Str(part(gear, slot.c_str()), "ItemId");
                d["loadouts"][slot] = Goods(item, "NMRiH2Equipment") ? Obj({{"ItemId", item}}) : Obj();
            }
        return Obj({{"character", c}, {"account", numbers(part(in, "account"))}});
    }

    // What everybody starts with.
    Value Kit() {
        const Value slots = Table("loadoutSlots");
        const Value* given = slots.Find("defaultLoadoutItems");
        Value kit = Obj();
        for (size_t i = 0; i < kLoadout; ++i)
            kit["Slot" + std::to_string(i + 1)] =
                given && i < given->items.size() ? Obj({{"ItemId", given->items[i]}}) : Obj();
        return kit;
    }

    static constexpr const char* kStats[] = {
        "currentLevel",      "currentXp", "objectivesCompleted", "revivesGiven", "successfulExtractions",
        "suppliesCollected", "totalXp"};
    static constexpr int kLoadout = 5;  // places for gear, the most the game's page has

    void Fix() {
        for (auto* k : {"items", "characters", "memorial"})
            if (save_[k].kind != Value::List) save_[k] = Lst();
        for (auto* k : {"account", "money", "data"})
            if (save_[k].kind != Value::Object) save_[k] = Obj();
        for (auto* k : {"EC", "PC"})
            if (save_["money"].Int(k, -1) < 0) save_["money"][k] = 0;
        for (auto* k : {"currentLevel", "currentXp", "totalXp", "nightmareExtractions", "totalRetirementXp"})
            if (save_["account"].Int(k, -1) < 0) save_["account"][k] = 0;
        for (auto& c : save_["characters"].items) {
            for (auto* k : {"stats", "data"})
                if (c[k].kind != Value::Object) c[k] = Obj();
            if (c["items"].kind != Value::List) c["items"] = Lst();
        }
    }

    // Every responder has all skill and loadout places and may use every skill. Gear and looks cost nothing. Items sold
    // for real money keep their price.
    void Unlock() {
        auto& title = tables_["title"];
        const auto change = [&](const std::string& name, const auto& edit) {
            for (auto& f : title.fields)
                if (f.first == name || f.first.starts_with(name + "_")) {
                    Value v;
                    if (f.second.kind != Value::String || !json::Parse(f.second.text, v)) continue;
                    edit(v);
                    f.second = json::Text(v);
                }
        };
        change("characterSkills", [](Value& skills) {
            for (auto& s : skills.fields)
                for (auto* k : {"characterLevelRequirement", "accountLevelRequirement", "retirementLevelRequirement"})
                    s.second[k] = 0;
        });
        change("characterLevels", [](Value& levels) {
            int64_t most = 1;
            for (auto& l : levels["explicitLevels"].fields) most = std::max(most, l.second.Int("skillSlots"));
            for (auto& l : levels["explicitLevels"].fields) l.second["skillSlots"] = Value(most);
        });
        change("loadoutSlots", [](Value& slots) { slots["baseLoadoutSlots"] = slots["maxLoadoutSlots"] = kLoadout; });
        change("characterSlots", [](Value& slots) { slots["rerollPrice"]["price"] = 0; });
        change("skillProgression", [](Value& prices) {
            for (auto& p : prices["rerollPriceBySlot"].items) p["price"] = 0;
            prices["upgradePrice"]["price"] = 0;
        });

        std::set<std::string> earned;  // by retiring
        const Value retirement = Table("retirementLevels");
        const Value* ranks = retirement.Find("explicitLevels");
        for (auto& l : ranks ? ranks->fields : Value().fields)
            if (const Value* rewards = l.second.Find("levelRewards"))
                for (auto& w : rewards->items)
                    if (Str(w, "rewardType").starts_with("cosmetic"))
                        for (auto& f : w.fields)
                            if (f.first != "rewardType") earned.insert(f.second.text);
        change("retirementLevels", [](Value& levels) {  // the page shows a gear slot as locked until its rank
            levels["characterLevelThreshold"] = 0;
            Value all = Lst();
            for (auto& l : levels["explicitLevels"].fields) {
                for (auto& w : l.second["levelRewards"].items) all.items.push_back(w);
                l.second["levelRewards"] = Lst();
            }
            levels["explicitLevels"]["0"]["levelRewards"] = all;
        });
        for (auto& catalog : tables_["shop"].fields)
            for (auto& item : catalog.second.items) {
                const bool gear = catalog.first == "NMRiH2Equipment";
                const Value* price = item.Find("VirtualCurrencyPrices");
                if (!gear && !earned.count(Str(item, "ItemId")) && (!price || !price->Find("EC"))) continue;
                item["VirtualCurrencyPrices"] = Obj({{"EC", 0}});
                Value more;
                if (json::Parse(Str(item, "CustomData"), more)) {
                    more["requirements"] = Lst();
                    more["bOnlyVisibleWhenGranted"] = false;
                    item["CustomData"] = json::Text(more);
                }
                if (gear)
                    for (auto& tag : item["Tags"].items)
                        if (tag.text == "INTERNAL") tag = Shelf(Str(item, "ItemId"));
            }
    }

    // Where the shop lists what it used to hide.
    static const char* Shelf(const std::string& item) {
        const auto is = [&](const char* part) { return item.find(part) != std::string::npos; };
        if (is("ID_Melee_")) return "MELEE";
        if (is("ID_Rifle_") || is("ID_Shotgun_") || is("ID_SMG_")) return "FIREARMS";
        if (is("ID_Med_") || is("MedicalCrate") || is("Adrenaline")) return "MEDICAL";
        return "UTILITY";
    }

    Value Table(const std::string& k) {
        const Value* t = tables_.Find("title")->Find(k);
        Value v;
        if (t && t->kind == Value::String) json::Parse(t->text, v);
        return v;
    }

    std::string Active() { return Str(save_["data"], "ActiveCharacterId"); }

    Value* Char(const std::string& id) {
        for (auto& c : save_["characters"].items)
            if (!id.empty() && Str(c, "CharacterId") == id && Str(c, "Status") == "available") return &c;
        return nullptr;
    }

    Value* Need(const Value& q) {
        Value* c = Char(Str(q, "CharacterId"));
        if (!c) fail_ = "no such responder";
        return c;
    }

    static Value Stats(const Value& s, const char* value, bool version) {
        Value l = Lst();
        for (auto& f : s.fields) {
            Value x = Obj({{"StatisticName", f.first}, {value, f.second}});
            if (version) x["Version"] = 0;
            l.items.push_back(x);
        }
        return l;
    }

    Value Show(const Value& c) { return Show(c, Told(*c.Find("stats"))); }

    static Value Show(const Value& c, const Value& stats) {
        return Obj({{"CharacterId", Str(c, "CharacterId")},
                    {"Status", Str(c, "Status")},
                    {"CharacterReadOnlyData", *c.Find("data")},
                    {"CharacterStatistics", Stats(stats, "StatisticValue", false)}});
    }

    bool Pay(const Value& price) {
        const std::string m = Str(price, "currency");
        const int64_t n = price.Int("price");
        if (n <= 0) return true;
        if (save_["money"].Int(m) < n) {
            fail_ = "not enough money";
            return false;
        }
        save_["money"][m] = Value(save_["money"].Int(m) - n);
        return true;
    }

    static void Newer(Value& c) { c["data"]["version"] = Value(c["data"].Int("version") + 1); }

    static bool Has(const Value* l, const std::string& s) {
        if (l)
            for (auto& i : l->items)
                if (i.text == s) return true;
        return false;
    }

    int Random(int n) { return n > 0 ? int(rng_() % unsigned(n)) : 0; }

    // ---- skills ------------------------------------------------------------------------------
    static bool Clash(const Value& all, const Value& have, const std::string& skill, const std::string& instead) {
        const auto excludes = [&](const std::string& a, const std::string& b) {
            const Value* s = all.Find(a);
            return s && (Has(s->Find("avoidSkills"), b) || Has(s->Find("blockSkills"), b));
        };
        return std::any_of(have.items.begin(), have.items.end(), [&](const Value& h) {
            return h.text != instead && (excludes(skill, h.text) || excludes(h.text, skill));
        });
    }

    static std::string Better(const Value& all, const std::string& skill) {
        for (auto* e : {"_Ult", ".Ult"})
            if (all.Find(skill + e)) return skill + e;
        return {};
    }

    int Slots(Value& c) {
        const Value t = Table("characterLevels");
        const Value* e = t.Find("explicitLevels");
        int most = 1;
        if (e)
            for (auto& f : e->fields)
                if (atoi(f.first.c_str()) <= c["stats"].Int("currentLevel"))
                    most = std::max(most, int(f.second.Int("skillSlots", 1)));
        return most;
    }

    void Bury(Value& c) {
        const Value s = c["stats"];
        save_["memorial"].items.push_back(Obj({{"CharacterId", Str(c, "CharacterId")},
                                               {"Name", Str(c["data"], "name")},
                                               {"Level", Value(Told(s).Int("currentLevel"))},
                                               {"Status", "retired"},
                                               {"MemorialDate", Value(now())},
                                               {"SuppliesCollected", Value(s.Int("suppliesCollected"))},
                                               {"SuccessfulExtractions", Value(s.Int("successfulExtractions"))},
                                               {"MissionsCompleted", Value(s.Int("objectivesCompleted"))},
                                               {"ZombieKills", Value(s.Int("zombieKills"))},
                                               {"NightmareRuns", Value(s.Int("nightmareExtractions"))},
                                               {"RescueBeaconsActivated", Value(s.Int("rescueBeaconsUsed"))}}));
        const std::string id = Str(c, "CharacterId");
        std::erase_if(save_["characters"].items, [&](auto& x) { return Str(x, "CharacterId") == id; });
        if (Active() == id)
            save_["data"]["ActiveCharacterId"] = Value(
                save_["characters"].items.empty() ? std::string() : Str(save_["characters"].items[0], "CharacterId"));
        changed_ = true;
    }

    // ---- things ------------------------------------------------------------------------------
    const Value* Goods(const std::string& item, const std::string& catalog) {
        for (auto& c : tables_.Find("shop")->fields)
            if (catalog.empty() || c.first == catalog)
                for (auto& i : c.second.items)
                    if (Str(i, "ItemId") == item) return &i;
        return nullptr;
    }

    static Value Instance(const Value& g) {
        Value x = Obj({{"ItemId", Str(g, "ItemId")},
                       {"ItemInstanceId", Id()},
                       {"PurchaseDate", Date(time(nullptr))},
                       {"CatalogVersion", Str(g, "CatalogVersion")},
                       {"UnitPrice", 0}});
        for (auto* k : {"ItemClass", "DisplayName"})
            if (const Value* v = g.Find(k)) x[k] = *v;
        return x;
    }

    std::vector<Value> Unpack(const Value& g) {
        std::vector<Value> r{Instance(g)};
        if (const Value* b = g.Find("Bundle"))
            if (const Value* l = b->Find("BundledItems"))
                for (auto& i : l->items)
                    if (const Value* o = Goods(i.text, Str(g, "CatalogVersion")); o && r.size() < 200)
                        r.push_back(Instance(*o));
        return r;
    }

    bool Give(Value& to, const std::string& item, const std::string& catalog) {
        const Value* g = Goods(item, catalog);
        if (!g) return false;
        for (auto& x : Unpack(*g)) to.items.push_back(x);
        return true;
    }

    static std::string Date(int64_t t) {
        const time_t x = time_t(t);
        tm d{};
        gmtime_s(&d, &x);
        char b[40];
        strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S.000Z", &d);
        return b;
    }

    Value Entry(const Value& v) { return Obj({{"Value", v}, {"LastUpdated", Date(now())}, {"Permission", "Private"}}); }

    static Value Listed(Value& c) {
        return Obj({{"CharacterId", Str(c, "CharacterId")},
                    {"CharacterName", Str(c["data"], "name")},
                    {"CharacterType", Str(c["data"], "background")}});
    }

    Value Data() {
        Value d = Obj();
        for (auto& f : save_["data"].fields) d[f.first] = Entry(f.second);
        return d;
    }

    // ---- PlayFab's part ----------------------------------------------------------------------
    Value Info(bool characters) {
        const std::string id = backend::Own(steam());
        const Value who = Obj({{"Id", id}, {"Type", "title_player_account"}, {"TypeString", "title_player_account"}});
        Value r = Obj({{"AccountInfo", Obj({{"PlayFabId", id},
                                            {"Created", Date(0)},
                                            {"TitleInfo", Obj({{"DisplayName", name() + ":" + id},
                                                               {"Origination", "Steam"},
                                                               {"Created", Date(0)},
                                                               {"LastLogin", Date(now())},
                                                               {"FirstLogin", Date(0)},
                                                               {"isBanned", false},
                                                               {"TitlePlayerAccount", who}})},
                                            {"PrivateInfo", Obj()},
                                            {"SteamInfo", Obj({{"SteamId", std::to_string(steam())},
                                                               {"SteamName", name()},
                                                               {"SteamCountry", "US"},
                                                               {"SteamCurrency", "USD"}})}})},
                       {"UserInventory", Lst()},
                       {"UserData", Data()},
                       {"UserDataVersion", 1},
                       {"UserReadOnlyData", Obj()},
                       {"UserReadOnlyDataVersion", 0},
                       {"CharacterInventories", Lst()}});
        if (characters) {
            Value l = Lst();
            for (auto& c : save_["characters"].items) l.items.push_back(Listed(c));
            r["CharacterList"] = l;
            r["PlayerStatistics"] = Stats(Told(save_["account"]), "Value", true);
        }
        return r;
    }

    virtual Value Fab(const std::string& call, const Value& q) {
        const std::string id = backend::Own(steam());
        if (call == "loginwithsteam" || call == "loginwithcustomid")
            return Obj(
                {{"SessionTicket", id + "-LOCAL"},
                 {"PlayFabId", id},
                 {"NewlyCreated", false},
                 {"SettingsForUser",
                  Obj({{"NeedsAttribution", false}, {"GatherDeviceInfo", false}, {"GatherFocusInfo", false}})},
                 {"LastLoginTime", Date(now())},
                 {"InfoResultPayload", Info(false)},
                 {"EntityToken",
                  Obj({{"EntityToken", "LOCAL"},
                       {"TokenExpiration", Date(now() + 86400 * 30)},
                       {"Entity",
                        Obj({{"Id", id}, {"Type", "title_player_account"}, {"TypeString", "title_player_account"}})}})},
                 {"TreatmentAssignment", Obj({{"Variants", Lst()}, {"Variables", Lst()}})}});
        if (call == "gettitledata") {
            Value d = Obj();
            const Value* k = q.Find("Keys");
            for (auto& f : tables_.Find("title")->fields)
                if (!k || k->items.empty() || Has(k, f.first))
                    d[f.first] = f.first.starts_with("RewardMultipliers")
                                     ? Value("{\"CharacterXp\":1,\"AccountXp\":1,\"Credits\":1,\"Merits\":1}")
                                     : f.second;
            return Obj({{"Data", d}});
        }
        if (call == "getcatalogitems") {
            const Value* c = tables_.Find("shop")->Find(Str(q, "CatalogVersion"));
            return Obj({{"Catalog", c ? *c : Lst()}});
        }
        if (call == "getuserinventory")
            return Obj({{"Inventory", Owned(save_["items"], "NMRiH2Catalog")},
                        {"VirtualCurrency", save_["money"]},
                        {"VirtualCurrencyRechargeTimes", Obj()}});
        if (call == "getplayerstatistics") return Obj({{"Statistics", Stats(Told(save_["account"]), "Value", true)}});
        if (call == "getplayercombinedinfo") return Obj({{"PlayFabId", id}, {"InfoResultPayload", Info(true)}});
        if (call == "getcharacterstatistics") {
            Value* c = Need(q);
            return c ? Obj({{"CharacterStatistics", Told((*c)["stats"])}}) : Obj();
        }
        if (call == "getcharacterinventory") {
            Value* c = Need(q);
            return c ? Obj({{"CharacterId", Str(*c, "CharacterId")},
                            {"Inventory", Owned((*c)["items"], "NMRiH2Equipment")},
                            {"VirtualCurrency", Obj({{"EC", 0}, {"PC", 0}})},
                            {"VirtualCurrencyRechargeTimes", Obj()}})
                     : Obj();
        }
        if (call == "getuserdata") return Obj({{"Data", Data()}, {"DataVersion", 1}});
        if (call == "getuserreadonlydata") return Obj({{"Data", Obj()}, {"DataVersion", 0}});
        if (call == "updateuserdata") {
            Value& d = save_["data"];
            if (const Value* n = q.Find("Data"))
                for (auto& f : n->fields)
                    if (f.first.size() < 100 && (d.Find(f.first) || d.fields.size() < 200)) {
                        if (f.second.kind == Value::Null)
                            std::erase_if(d.fields, [&](auto& x) { return x.first == f.first; });
                        else if (f.second.kind == Value::String && f.second.text.size() < 200000)
                            d[f.first] = f.second;
                    }
            if (const Value* k = q.Find("KeysToRemove"))
                for (auto& r : k->items) std::erase_if(d.fields, [&](auto& x) { return x.first == r.text; });
            changed_ = true;
            return Obj({{"DataVersion", 1}});
        }
        if (call == "writeplayerevent" || call == "writeevents" || call == "writetelemetryevents" ||
            call == "reportdeviceinfo")
            return Obj();
        fail_ = kNotHere;
        return Obj();
    }

    // ---- the studio's part -------------------------------------------------------------------
    virtual Value Own(const std::string& call, const Value& q) {
        const std::string id = backend::Own(steam());
        if (call == "loginplayfab")
            return Obj({{"PlayFabId", id},
                        {"Session", Id()},
                        {"ResumeAddress", ""},
                        {"TokenRefresh", Value(now() + 86400 * 29)},
                        {"TokenExpiration", Value(now() + 86400 * 30)},
                        {"OwnershipExpiration", 0},
                        {"Token", "LOCAL"},
                        {"CountryCode", "US"},
                        {"TransientAccessType", ""},
                        {"UnixTime", Value(now())},
                        {"EntityId", id},
                        {"LogToken", ""},
                        {"LogConfig", Obj({{"Api", ""}})},
                        {"InfoResultPayload", Info(false)},
                        {"IotClientId", ""},
                        {"IotEndpoint", ""},
                        {"IotCertificate", ""},
                        {"IotKey", ""}});
        if (call == "postlogin") return Obj({{"Fulfilled", Lst()}});
        if (call == "echo" || call == "setclientpresence" || call == "logout" || call == "eventsex" ||
            call == "attributeinstall")
            return Obj();
        if (call == "getmessages") return Obj({{"Messages", Lst()}});
        if (call == "getresumeaddress") return Obj({{"ResumeAddress", ""}});
        if (call == "getmotd")
            return Obj({{"Motd", "Host or join community servers and play with mods."},
                        {"HellMotd", ""},
                        {"HellMotdTitle", ""},
                        {"MotdTitle", "Welcome to NMRiH2: Unchained"},
                        {"Signature", ""},
                        {"Link", ""},
                        {"LinkText", ""},
                        {"Time", Value(now())},
                        {"Expiration", Value(now() + 86400 * 30)}});
        if (call == "regionqos") {
            Value l = Lst();
            if (const Value* a = q.Find("RegionQos"))
                for (auto& r : a->items)
                    if (l.items.size() < 50)
                        l.items.push_back(
                            Obj({{"Region", Str(r, "Region")},
                                 {"Latency",
                                  Value(r.Int("Latency") > 0 && r.Int("Latency") < 1000 ? r.Int("Latency") : 100)}}));
            if (l.items.empty()) l.items.push_back(Obj({{"Region", "us-east-1"}, {"Latency", 50}}));
            return Obj({{"RegionQos", l}});
        }
        if (call == "getfriendslist")
            return Obj(
                {{"Friends", Lst()}, {"IncomingRequests", Lst()}, {"OutgoingRequests", Lst()}, {"Blocked", Lst()}});
        if (call == "getpresence") return Obj({{"Presence", Lst()}});
        if (call == "getplayfabids") return Obj({{"PlayFabIds", Lst()}});
        if (call == "getbeacons") return Obj({{"Beacons", Lst()}});
        if (call == "geturls") {
            Value u = Obj();
            if (const Value* v = q.Find("versions"))
                for (auto& f : v->fields)
                    if (f.first.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") == std::string::npos)
                        u[f.first] = Value("https://local-" + f.first + ".tbsgameservices.io");
            return Obj({{"Urls", u}});
        }
        if (call == "getassignments")
            return Obj({{"LifetimeCompleted", 0},
                        {"BundleId", ""},
                        {"FinishTimestamp", Value(now() + 86400 * 30)},
                        {"Assignments", Lst()}});
        if (call == "updateassignmentsstats") return Obj();
        if (call == "getallcharacters") {
            Value l = Lst();
            for (auto& c : save_["characters"].items) l.items.push_back(Show(c));
            return Obj({{"Characters", l}});
        }
        if (call == "getcharacter") {
            Value* c = Need(q);
            return c ? Obj({{"Character", Show(*c)}}) : Obj();
        }
        if (call == "getmemorialwall") return Obj({{"Characters", save_["memorial"]}, {"CharacterStatistics", Lst()}});
        if (call == "getretirementprogress") return Rank();
        if (call == "generatecharactercombinations" || call == "regeneratecharactercombinations") {
            Value& l = save_["combinations"];
            if (call[0] == 'r') {
                const Value t = Table("characterSlots");
                if (const Value* p = t.Find("rerollPrice"); p && !Pay(*p)) return Obj();
                l = Value();
            }
            if (l.kind != Value::List || l.items.empty()) {
                l = Lst();
                std::vector<Value> t = Table("characterTemplates").items;
                for (int i = 0; i < 3 && !t.empty(); ++i) {
                    const size_t n = size_t(Random(int(t.size())));
                    Value k = Lst();
                    if (const Value* s = t[n].Find("skills"); s && !s->items.empty())
                        k.items.push_back(s->items[size_t(Random(int(s->items.size())))]);
                    l.items.push_back(
                        Obj({{"CombinationIndex", i}, {"Background", Str(t[n], "background")}, {"Skills", k}}));
                    t.erase(t.begin() + ptrdiff_t(n));
                }
            }
            changed_ = true;
            return Obj({{"CharacterCombinations", l}});
        }
        if (call == "createcharacter") {
            const Value* pick = nullptr;
            for (auto& c : save_["combinations"].items)
                if (c.Int("CombinationIndex", -1) == q.Int("CombinationIndex", -2)) pick = &c;
            const std::string who = net::Clean(Str(q, "Name"), 24), sex = Str(q, "Gender");
            if (!pick || who.empty() || (sex != "Male" && sex != "Female")) {
                fail_ = "cannot be made";
                return Obj();
            }
            if (int64_t(save_["characters"].items.size()) >= Table("characterSlots").Int("maxSlots", 3)) {
                fail_ = "no free place";
                return Obj();
            }
            const std::string fresh = Id();
            Value stats = Obj();
            for (auto* k : kStats) stats[k] = 0;
            const Value* wear = q.Find("Cosmetics");
            Value c = Obj({{"CharacterId", fresh},
                           {"Status", "available"},
                           {"data", Obj({{"gender", sex},
                                         {"name", who},
                                         {"background", Str(*pick, "Background")},
                                         {"skills", *pick->Find("Skills")},
                                         {"cosmetics", wear ? *wear : Obj()},
                                         {"version", 1},
                                         {"generatedCharacterSkillOptions", Lst()},
                                         {"loadouts", Kit()}})},
                           {"stats", stats},
                           {"items", Lst()}});
            save_["characters"].items.push_back(c);
            save_["combinations"] = Lst();
            if (!Char(Active())) save_["data"]["ActiveCharacterId"] = Value(fresh);
            changed_ = true;
            return Obj({{"CharacterId", fresh}, {"Version", 1}});
        }
        Value* c = nullptr;
        for (auto* k : {"generatecharacterskilloptions", "addskilltocharacter", "rerollcharacterskilloptions",
                        "confirmrerollcharacterskill", "upgradecharacterskill", "setcharactercosmetics",
                        "updatecharacter", "killcharacter", "retirecharacter"})
            if (call == k) {
                c = Need(q);
                if (!c) return Obj();
            }
        if (!c) {
            fail_ = kNotHere;
            return Obj();
        }
        const std::string cid = Str(*c, "CharacterId"), skill = Str(q, "Skill");
        Value& d = (*c)["data"];
        if (d["skills"].kind != Value::List) d["skills"] = Lst();
        const auto done = [&] {
            Newer(*c);
            changed_ = true;
            return Obj({{"CharacterId", cid}, {"Skills", d["skills"]}, {"Version", d["version"]}});
        };
        if (call == "generatecharacterskilloptions") {
            Value& o = d["generatedCharacterSkillOptions"];
            if (int(d["skills"].items.size()) >= Slots(*c)) {
                fail_ = "no free place";
                return Obj();
            }
            o = Offer(*c);
            changed_ = true;
            return Obj({{"CharacterSkillOptions", o}, {"CharacterId", cid}});
        }
        if (call == "addskilltocharacter") {
            const Value offered = Offer(*c);
            if (!Has(&offered, skill) || int(d["skills"].items.size()) >= Slots(*c)) {
                fail_ = "not offered";
                return Obj();
            }
            d["skills"].items.push_back(skill);
            // The game ignores the whole answer without the choices for the next place.
            const bool more = int(d["skills"].items.size()) < Slots(*c);
            d["generatedCharacterSkillOptions"] = more ? Skills(*c, "") : Lst();
            Value answer = done();
            answer["CharacterSkillOptions"] = d["generatedCharacterSkillOptions"];
            return answer;
        }
        if (call == "rerollcharacterskilloptions" || call == "upgradecharacterskill" ||
            call == "confirmrerollcharacterskill") {
            auto& have = d["skills"].items;
            size_t i = 0;
            while (i < have.size() && have[i].text != skill) ++i;
            if (i == have.size()) {
                fail_ = "not one of theirs";
                return Obj();
            }
            const Value prices = Table("skillProgression");
            if (call[0] == 'u') {
                const std::string up = Better(Table("characterSkills"), skill);
                if (up.empty()) {
                    fail_ = "has no better one";
                    return Obj();
                }
                if (const Value* p = prices.Find("upgradePrice"); p && !Pay(*p)) return Obj();
                have[i] = Value(up);
                return done();
            }
            if (call[0] == 'r') {
                if (const Value* p = prices.Find("rerollPriceBySlot");
                    p && !p->items.empty() && !Pay(p->items[std::min(i, p->items.size() - 1)]))
                    return Obj();
                const Value o = Skills(*c, skill);
                d["rerollSkill"] = Obj({{"Skill", skill}, {"Options", o}});
                Newer(*c);
                changed_ = true;
                return Obj({{"RerollSkillOptions", o}, {"CharacterId", cid}, {"Skill", skill}});
            }
            const std::string to = Str(q, "RerollSkillOption");
            const Value r = d["rerollSkill"];
            if (to != skill && (Str(r, "Skill") != skill || !Has(r.Find("Options"), to))) {
                fail_ = "not offered";
                return Obj();
            }
            have[i] = Value(to);
            std::erase_if(d.fields, [](auto& f) { return f.first == "rerollSkill"; });
            return done();
        }
        if (call == "setcharactercosmetics" || call == "updatecharacter") {
            if (const Value* w = q.Find("Cosmetics"); w && w->kind == Value::Object)
                for (auto& f : w->fields) d["cosmetics"][f.first] = f.second;
            if (const Value* w = q.Find("Loadouts"); w && w->kind == Value::Object)
                for (auto& f : w->fields) d["loadouts"][f.first] = f.second;
            Newer(*c);
            changed_ = true;
            return Obj({{"CharacterId", cid}, {"Version", d["version"]}, {"Character", Show(*c)}});
        }
        if (call == "killcharacter")  // the responder survives
            return Obj({{"Killed", false}, {"RescueBeaconUsed", false}, {"CharacterId", cid}});
        return Retire(*c);
    }

    static bool IsSave(const std::string& text, Value& v) {
        return json::Parse(text, v) && v.kind == Value::Object && v.Find("characters") && v.Find("account");
    }

    // The first time, the newer save wins and the other one stays on the disk. After that the cloud follows this PC.
    void Sync() {
        if (!open_ || cloud_ == Cloud::Off) return;
        if (cloud_ == Cloud::Wait) {
            std::string t;
            Value v;
            cloud_ = download(t);
            if (cloud_ == Cloud::Wait || cloud_ == Cloud::Off) return;
            const std::string ours = json::Text(save_);
            unsent_ = save_.Int("time") > 0 || !save_["characters"].items.empty();
            if (cloud_ == Cloud::Full && t != ours && IsSave(t, v)) {
                if (v.Int("time") > save_.Int("time") || !unsent_) {
                    if (!disk::Save(folder / file, t)) {
                        log("progress: the save from Steam Cloud could not be written");
                        cloud_ = Cloud::Off;
                        return;
                    }
                    save_ = std::move(v);
                    Fix();
                    unsent_ = false;
                    log("progress: restored from Steam Cloud");
                } else if (!disk::Save(Beside("cloud"), t, 1)) {
                    cloud_ = Cloud::Off;  // we do not replace what we could not keep
                    return;
                }
            } else if (cloud_ == Cloud::Full && t == ours) {
                unsent_ = false;
            }
        }
        if (!unsent_) return;
        unsent_ = !upload(json::Text(save_));
        if (unsent_) log("progress: Steam Cloud did not take the save");
    }

    static constexpr const char* kNotHere = "not here";

    std::mutex lock_;
    Cloud cloud_ = Cloud::Wait;
    bool unsent_ = false;
    Value tables_, save_;
    bool open_ = false, changed_ = false;
    std::map<std::string, Value> owned_;  // by catalog
    std::map<int, Value> guests_;
    int login_ = -1;  // whose questions we answer: a guest, 0 the host, -1 nobody
    ULONGLONG loginUntil_ = 0;
    std::string fail_;
    std::mt19937 rng_{std::random_device{}()};
};
}  // namespace backend
