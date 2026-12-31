#pragma once
#include "../../core/backend.h"
#include "weekly.h"
#include "xp.h"

namespace progress {
using namespace backend;

class Save : public Backend {
public:
    Save() { file = "progression.json"; }

    xp::Rates rates;

    xp::Gain Apply(const xp::Match& m) {
        std::lock_guard l(lock_);
        if (!open_) return {};
        xp::Gain g = xp::Worth(m, rates);
        if (Value* c = Char(Active())) {
            Value& s = (*c)["stats"];
            Level(s, g.character, Curve("characterLevels"));
            Count(s, "objectivesCompleted", std::clamp(m.objectives, 0, 50));
            if (m.extracted && m.character) {
                Count(s, "successfulExtractions", 1);
                Count(s, "suppliesCollected", std::clamp(m.supplies, 0, std::clamp(m.supplyCap, 0, xp::kMostCap)));
                if (m.difficulty == 3) {
                    Count(s, "nightmareExtractions", 1);
                    Count(save_["account"], "nightmareExtractions", 1);
                }
                if (m.difficulty == 4) Count(s, "hellExtractions", 1);
            }
        } else
            g.character = 0;
        Level(save_["account"], g.account, Curve("accountLevels"));
        Count(save_["money"], "EC", g.credits);
        Write();
        return g;
    }

    void Leave() {
        {
            std::lock_guard l(lock_);
            if (open_ && std::exchange(unwritten_, false)) Write();
        }
        Backend::Leave();
    }

    // -1 where the game gives nothing
    int SupplyCap(const std::string& map) {
        std::lock_guard l(lock_);
        if (!open_) return -1;
        const Value t = Table("clientMatchExperience");
        const Value* p = t.Find("perMapSettings");
        const Value* m = p ? p->Find(map) : nullptr;
        const Value* on = m ? m->Find("awardExperience") : nullptr;
        return on && on->on ? int(std::clamp<int64_t>(m->Int("supplyCap", 500), 0, xp::kMostCap)) : -1;
    }

protected:
    void Prepare() override {}

    Value Told(Value stats) override { return stats; }

    Value Owned(const Value& mine, const char*) override { return mine; }

    // first time: names, looks and levels come along from the unlocked game, and that save stays as it is
    Value First() override {
        Value v = Backend::First(), old;
        std::string t;
        if (!disk::Load(folder / "save.json", t) || !IsSave(t, old)) return v;
        for (auto* k : {"account", "money", "items", "data", "characters"})
            if (const Value* x = old.Find(k)) v[k] = *x;
        const Value all = Table("characterSkills"), templates = Table("characterTemplates");
        save_ = v;  // what the player reached counts below
        for (auto& c : v["characters"].items) {
            Value& d = c["data"];
            Value had = d["skills"], from = Lst();
            for (auto& s : had.items) {
                from.items.push_back(s);
                for (std::string e : {"_Ult", ".Ult"})
                    if (s.text.ends_with(e)) from.items.push_back(s.text.substr(0, s.text.size() - e.size()));
            }
            for (auto& x : templates.items)
                if (const Value* s = x.Find("skills"); s && Str(x, "background") == Str(d, "background"))
                    for (auto& y : s->items) from.items.push_back(y);
            d["skills"] = Lst();
            for (auto& s : from.items)
                if (int(d["skills"].items.size()) < Slots(c) && Reached(c, all, s.text, ""))
                    d["skills"].items.push_back(s);
            d["generatedCharacterSkillOptions"] = Lst();
            std::erase_if(d.fields, [](auto& f) { return f.first == "rerollSkill"; });
            d["loadouts"] = Kit();
        }
        v["time"] = 0;  // a copy in steam cloud is newer
        return v;
    }

    // stays on offer until the player takes one
    Value Offer(Value& c) override {
        const Value o = c["data"]["generatedCharacterSkillOptions"];
        return o.kind == Value::List && !o.items.empty() ? o : Skills(c, "");
    }

    // three, drawn at random from what the player has reached
    Value Skills(Value& c, const std::string& instead) override {
        const Value all = Table("characterSkills"), brackets = Table("skillWeightBrackets");
        std::vector<std::pair<std::string, double>> pool;
        std::map<std::string, int> size;
        for (auto& s : all.fields)
            if (Reached(c, all, s.first, instead)) {
                ++size[Str(s.second, "weightBracket")];
                pool.push_back({s.first, 0});
            }
        for (auto& p : pool) {
            const std::string b = Str(*all.Find(p.first), "weightBracket");
            for (auto& w : brackets.items)
                if (const Value* x = w.Find("weight"); x && Str(w, "bracket") == b)
                    p.second = std::max(0.0, strtod(x->text.c_str(), nullptr)) / size[b];
        }
        Value out = Lst();
        while (out.items.size() < 3 && !pool.empty()) {
            double sum = 0;
            for (auto& p : pool) sum += p.second;
            double at = std::uniform_real_distribution<double>(0, sum > 0 ? sum : 1)(rng_);
            size_t i = 0;
            while (i + 1 < pool.size() && (at -= pool[i].second) > 0) ++i;
            out.items.push_back(pool[i].first);
            pool.erase(pool.begin() + ptrdiff_t(i));
        }
        return out;
    }

    Value Rank() override {
        const Value t = Table("retirementLevels");
        int64_t left = std::max<int64_t>(0, save_["account"].Int("totalRetirementXp"));
        const int64_t total = left;
        const int most = int(t.Int("maxLevel", 20));
        int level = 0, slots = 0, boost = 0;
        int64_t next = 0;
        Value items = Lst(), skills = Lst();
        const Value* e = t.Find("explicitLevels");
        for (;; ++level) {
            const Value* x = e ? e->Find(std::to_string(level)) : nullptr;
            if (const Value* r = x ? x->Find("levelRewards") : nullptr)
                for (auto& w : r->items) {
                    const std::string k = local::Lower(Str(w, "rewardType"));
                    if (k == "loadoutslot") ++slots;
                    if (k == "skillunlock") skills.items.push_back(Str(w, "skillUnlockName"));
                    if (k.find("loadoutitem") != std::string::npos)
                        for (auto& f : w.fields)
                            if (f.first != "rewardType" && f.second.kind == Value::String)
                                items.items.push_back(f.second);
                }
            next = x ? x->Int("levelUpXpRequirement", 1500) : t.Int("levelUpXpRequirementAfterExplicit", 1500);
            if (level >= most || next <= 0 || left < next) break;
            left -= next;
        }
        for (auto& m : save_["memorial"].items)
            if (Str(m, "Status") == "retired") ++boost;
        return Obj({{"TotalRetirementXp", total},
                    {"RetirementLevel", level},
                    {"RetirementXp", left},
                    {"NextLevelXp", next},
                    {"LoadoutSlots", slots},
                    {"UnlockedLoadoutItems", items},
                    {"UnlockedSkills", skills},
                    {"ResponderLevelBoost", Value(std::min<int64_t>(boost, t.Int("characterLevelMaxBoost", 29)))}});
    }

    Value Retire(Value& c) override {
        const Value t = Table("retirementLevels"), s = c["stats"];
        const int64_t level = s.Int("currentLevel"), from = t.Int("characterLevelThreshold", 99);
        if (level < from) {
            fail_ = "not high enough";
            return Obj();
        }
        int64_t gain = t.Int("experienceReward") + (level - from) * t.Int("experienceBonusForExtraLevel");
        if (!s.Int("rescueBeaconsUsed")) gain += t.Int("experienceBonusForNoRescueBeacon");
        if (const Value* b = t.Find("experienceBonusForSkill"))
            if (const Value* k = c["data"].Find("skills"))
                for (auto& x : k->items) gain += b->Int(x.text);
        if (const Value *h = t.Find("statThresholdForMedalBonus"), *b = t.Find("experienceBonusForMedal"); h && b)
            for (auto& f : h->fields) {
                int64_t best = 0;
                for (auto& m : f.second.fields)
                    if (double(s.Int(f.first)) >= strtod(m.second.text.c_str(), nullptr))
                        best = std::max(best, b->Int(m.first));
                gain += best;
            }
        const std::string id = Str(c, "CharacterId");
        const int64_t was = Rank().Int("RetirementLevel");
        Bury(c);
        Count(save_["account"], "totalRetirementXp", gain);
        Count(save_["money"], "EC", t.Int("creditReward"));
        Count(save_["money"], "PC", t.Int("meritReward"));
        Value r = Rank(), given = Lst();
        const Value* e = t.Find("explicitLevels");
        for (int64_t i = was + 1; e && i <= r.Int("RetirementLevel"); ++i)
            if (const Value* x = e->Find(std::to_string(i)))
                if (const Value* w = x->Find("levelRewards"))
                    for (auto& o : w->items)
                        if (Str(o, "rewardType").starts_with("cosmetic"))
                            for (auto& f : o.fields)
                                if (f.first != "rewardType" && f.second.kind == Value::String &&
                                    Give(save_["items"], f.second.text, ""))
                                    given.items.push_back(
                                        Obj({{"ItemId", f.second}, {"CatalogVersion", "NMRiH2Catalog"}}));
        r["CharacterId"] = Value(id);
        r["ExperienceAwarded"] = Value(gain);
        r["ItemRewards"] = given;
        return r;
    }

    Value Fab(const std::string& call, const Value& q) override {
        return call == "purchaseitem" ? Buy(q, Str(q, "VirtualCurrency")) : Backend::Fab(call, q);
    }

    Value Buy(const Value& q, const std::string& m) {
        const Value* g = Goods(Str(q, "ItemId"), Str(q, "CatalogVersion"));
        const Value* p = g ? g->Find("VirtualCurrencyPrices") : nullptr;
        if (!p || !p->Find(m)) {
            fail_ = "not for sale";
            return Obj();
        }
        Value* c = Str(q, "CharacterId").empty() ? nullptr : Need(q);
        if (!fail_.empty() || !Pay(Obj({{"currency", m}, {"price", Value(p->Int(m))}}))) return Obj();
        const Value l = Lst(Unpack(*g));
        Value& to = c ? (*c)["items"] : save_["items"];
        for (auto& x : l.items) to.items.push_back(x);
        changed_ = true;
        return Obj({{"Items", l}});
    }

    Value Own(const std::string& call, const Value& q) override {
        if (call == "purchasewithvirtualcurrency") return Buy(q, Str(q, "CurrencyId"));
        if (call == "getassignments") return Weekly();
        if (call == "claimassignmentrewards") return Claim(Str(q, "AssignmentId"));
        if (call == "updateassignmentsstats") return Track(q);
        Value r = Backend::Own(call, q);
        if (call == "createcharacter" && fail_.empty())  // those who retired give somebody new a head start
            if (Value* c = Char(Str(r, "CharacterId")))
                (*c)["stats"]["currentLevel"] = Rank().Int("ResponderLevelBoost");
        return r;
    }

private:
    bool unwritten_ = false;

    // this week's, with what the player did so far
    Value& Mine() {
        Value& w = save_["weekly"];
        if (const int64_t week = weekly::Week(now()); w.kind != Value::Object || w.Int("week") != week) {
            w = Obj({{"week", week}, {"done", Obj()}, {"claimed", Lst()}, {"total", w.Int("total")}});
            changed_ = true;
        }
        return w;
    }

    // every ten seconds during a match, only what's new. too often to write each time
    Value Track(const Value& q) {
        Value& done = Mine()["done"];
        if (const Value* s = q.Find("Stats"))
            for (auto& p : Picks()) {
                const std::string stat(weekly::Find(p.task)->stat);
                if (const int64_t n = std::clamp<int64_t>(s->Int(stat), 0, 1000)) {
                    Count(done, stat, n);
                    unwritten_ = true;
                }
            }
        return Obj();
    }

    const weekly::Pick (&Picks())[4] { return weekly::kBundles[Mine().Int("week") % std::size(weekly::kBundles)]; }

    static Value Rewards(int tier) {
        Value l = Lst();
        for (auto [money, n] : {std::pair{"EC", weekly::kCredits[tier - 1]}, {"PC", weekly::kMerits[tier - 1]}})
            if (n) l.items.push_back(Obj({{"Type", "Currency"}, {"CurrencyType", money}, {"Amount", n}}));
        return l;
    }

    Value Weekly() {
        const Value w = Mine();
        changed_ |= std::exchange(unwritten_, false);
        Value l = Lst();
        for (auto& p : Picks()) {
            const weekly::Task& t = *weekly::Find(p.task);
            const std::string id = weekly::Id(p), stat(t.stat);
            const int64_t goal = t.goal[p.tier - 1], have = std::min(goal, w.Find("done")->Int(stat));
            l.items.push_back(
                Obj({{"Id", id},
                     {"State", Has(w.Find("claimed"), id) ? "Claimed" : have < goal ? "InProgress" : "Completed"},
                     {"Stats", Lst({Obj({{"StatName", stat}, {"Goal", goal}, {"Progress", have}})})},
                     {"Rewards", Rewards(p.tier)}}));
        }
        const int64_t week = w.Int("week");
        return Obj({{"LifetimeCompleted", w.Int("total")},
                    {"BundleId", "Bundle" + std::to_string(week % int64_t(std::size(weekly::kBundles)) + 1)},
                    {"FinishTimestamp", weekly::End(week)},
                    {"Assignments", l}});
    }

    Value Claim(const std::string& id) {
        Value& w = Mine();
        for (auto& p : Picks()) {
            const weekly::Task& t = *weekly::Find(p.task);
            if (local::Lower(weekly::Id(p)) != local::Lower(id) || Has(w.Find("claimed"), weekly::Id(p)) ||
                w["done"].Int(std::string(t.stat)) < t.goal[p.tier - 1])
                continue;
            w["claimed"].items.push_back(weekly::Id(p));
            Count(w, "total", 1);
            Value paid = Lst();
            for (auto& r : Rewards(p.tier).items) {
                const std::string money = Str(r, "CurrencyType");
                Count(save_["money"], money, r.Int("Amount"));
                paid.items.push_back(Obj({{"VirtualCurrency", money},
                                          {"Balance", save_["money"].Int(money)},
                                          {"BalanceChange", r.Int("Amount")}}));
            }
            changed_ = true;
            return Obj({{"Items", Lst()}, {"VirtualCurrencies", paid}});
        }
        fail_ = "nothing to claim";
        return Obj();
    }

    bool Reached(Value& c, const Value& all, const std::string& skill, const std::string& instead) {
        const Value* r = all.Find(skill);
        const Value& have = c["data"]["skills"];
        if (!r || skill == instead || Has(&have, skill) || Clash(all, have, skill, instead)) return false;
        if (const Value* b = r->Find("backgroundRequirements");
            b && !b->items.empty() && !Has(b, Str(c["data"], "background")))
            return false;
        if (const Value* n = r->Find("skillRequirements"))
            for (auto& x : n->items)
                if (!Has(&have, x.text)) return false;
        if (const int64_t need = r->Int("retirementLevelRequirement")) {
            const Value rank = Rank();
            if (rank.Int("RetirementLevel") < need && !Has(rank.Find("UnlockedSkills"), skill)) return false;
        }
        return c["stats"].Int("currentLevel") >= r->Int("characterLevelRequirement") &&
               save_["account"].Int("currentLevel") >= r->Int("accountLevelRequirement");
    }

    static void Count(Value& v, const std::string& k, int64_t n) { v[k] = Value(std::max<int64_t>(0, v.Int(k)) + n); }

    // need[n]: from level n to the next, counted from 0 like the game does
    std::vector<int> Curve(const char* table) {
        const Value t = Table(table);
        std::vector<int> r;
        const Value* e = t.Find("explicitLevels");
        const int most = int(std::clamp<int64_t>(t.Int("maxLevel", 999), 1, 2000)),
                  after = int(std::clamp<int64_t>(t.Int("levelUpXpRequirementAfterExplicit", 15000), 1, 1 << 30));
        for (int i = 0; i < most; ++i) {
            const Value* x = e ? e->Find(std::to_string(i)) : nullptr;
            r.push_back(int(std::clamp<int64_t>(x ? x->Int("levelUpXpRequirement", after) : after, 1, 1 << 30)));
        }
        return r;
    }

    static void Level(Value& s, int amount, const std::vector<int>& need) {
        xp::Level l{int(std::clamp<int64_t>(s.Int("currentLevel"), 0, 5000)) + 1,
                    int(std::clamp<int64_t>(s.Int("currentXp"), 0, 1 << 30)), std::max<int64_t>(0, s.Int("totalXp"))};
        xp::Add(l, amount, need);
        s["currentLevel"] = l.level - 1;
        s["currentXp"] = l.xp;
        s["totalXp"] = l.total;
    }
};
}
