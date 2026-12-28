// Counts what this PC saw the player do in a match. It ignores the experience and levels a server reports.
#pragma once
#include "rewards.h"
#include "xp.h"

namespace tally {
struct Supplies {
    int normal = 0, critical = 0;
};

struct Seen {
    const void* world = nullptr;
    std::string map;
    bool present = false;  // in a match, alive or not
    bool alive = false, extracted = false, early = false;
    bool over = false;  // the match has ended for everybody
    int difficulty = 1;
    int cap = -1;        // -1 = a map that gives nothing
    Supplies own, team;  // team: of all who extracted, and what the early ones left
    std::set<std::string> done;
};

class Tally {
public:
    // Now and then during a match. Returns true once per match, when it is over for this player: m is then what they
    // did.
    bool See(const Seen& s, uint64_t now, xp::Match& m) {
        bool left = false;
        if (s.world != world_ || s.map != map_) {
            left = Finish(m);
            *this = {};
            world_ = s.world;
            map_ = s.map;
        }
        if (given_ || s.cap < 0 || !s.present) return left;
        if (!start_) start_ = now;
        difficulty_ = high_ ? std::min(difficulty_, s.difficulty) : s.difficulty;
        high_ = true;
        cap_ = s.cap;
        for (auto& d : s.done) {
            const rewards::Reward* r = rewards::Find(map_, d);
            if (!r || old_.count(d) || all_.count(d)) continue;
            if (now - start_ < kJoining) {
                old_.insert(d);  // done before joining: not theirs
                continue;
            }
            // Nobody plays faster than this. A server that finishes everything at once has to wait for it.
            if (all_.size() >= 3 + (now - start_) / 30000) break;
            all_.insert(d);
            if (s.alive || s.extracted) alive_.insert(d);
        }
        extracted_ |= s.extracted;
        early_ |= s.early;
        supplies_ = extracted_ ? s.team : s.own;
        if (left) return true;
        if (early_) return Finish(m);
        if (!s.over) {
            overAt_ = 0;
            return false;
        }
        if (!overAt_) overAt_ = now;
        over_ = true;
        return now - overAt_ >= kSettle && Finish(m);  // the last numbers come a moment after the end
    }

    bool Finish(xp::Match& m) {
        if (given_ || !start_ || (all_.empty() && !extracted_ && !over_)) return false;
        given_ = true;
        m = Now();
        return true;
    }

    // As it stands. After the end too, until the next level.
    xp::Match Now() const {
        const bool out = extracted_ && !early_;
        xp::Match m;
        m.difficulty = difficulty_;
        m.character = rewards::Worth(map_, all_, out);
        m.account = rewards::Worth(map_, alive_, out);
        for (auto& d : all_) m.objectives += rewards::Find(map_, d)->kind != rewards::Extraction;
        m.supplies = supplies_.normal;
        m.critical = supplies_.critical;
        m.supplyCap = cap_;
        m.criticalCap = rewards::Criticals(map_) * rewards::kCritical;
        m.extracted = out;
        m.early = early_;
        m.over = over_;
        return m;
    }

    bool Counts() const { return start_ != 0; }

    // Something was done, and Finish has not given it out yet.
    bool Due() const { return start_ && !given_ && !all_.empty(); }

private:
    static constexpr uint64_t kJoining = 10000, kSettle = 2000;
    const void* world_ = nullptr;
    std::string map_;
    std::set<std::string> old_, all_, alive_;
    Supplies supplies_;
    uint64_t start_ = 0, overAt_ = 0;
    int difficulty_ = 1, cap_ = 0;
    bool high_ = false, extracted_ = false, early_ = false, over_ = false, given_ = false;
};
}  // namespace tally
