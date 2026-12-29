// the same formulas as the game's own server, in the same order with the same rounding, read from the program
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <xmmintrin.h>

namespace xp {
constexpr int kMostMatch = 20000, kMostRaw = 100000, kMostCap = 650, kMostCritical = 8 * 300;  // above everything the game's maps have

struct Match {
    int difficulty = 1;              // 0 Beginner 1 Normal 2 Hard 3 Nightmare 4 Hell
    int character = 0, account = 0;  // match experience: of all objectives, and of those finished while alive
    int objectives = 0;              // how many paid
    int supplies = 0, critical = 0;  // the team's after extracting, else the player's own
    int supplyCap = 0, criticalCap = 0;
    bool extracted = false, early = false;  // early: by the way out that is there before the end
    bool over = false;                      // seen to the end, not left
};

struct Gain {
    int character = 0, account = 0, credits = 0;
};

// what the player picked. as it is here, it's the original
struct Rates {
    float xp = 1, credits = 1, kept = 0;  // kept: of the responder's xp without extracting
    float responder = 2.5f;               // since 1.2.5.1. supplies are credits only
    float character[5] = {1, 1.25f, 2, 3, 4}, account[5] = {1, 1, 1.5f, 2, 2.5f}, credit[5] = {0.8f, 1, 1.5f, 2, 2.5f};
    int most = kMostMatch;
};

// the game rounds down after every step, this way
inline int Floor(float x) { return _mm_cvt_ss2si(_mm_set_ss(x + x - 0.5f)) >> 1; }

inline Gain Worth(const Match& m, const Rates& r = {}) {
    const int d = std::clamp(m.difficulty, 0, 4);
    const auto some = [](int v, int most) { return float(std::clamp(v, 0, most)); };
    Gain g;
    g.account = Floor(some(m.account, r.most) * r.account[d]);
    g.character = Floor(float(Floor(some(m.character, r.most) * r.responder)) * r.character[d]);
    if (!m.extracted || m.early) g.character = Floor(float(g.character) * std::clamp(r.kept, 0.0f, 1.0f));
    if (!m.early && (m.extracted || m.over))
        g.credits = Floor((some(m.supplies, std::clamp(m.supplyCap, 0, kMostCap)) +
                           some(m.critical, std::clamp(m.criticalCap, 0, kMostCritical))) *
                          r.credit[d]);
    const auto times = [](int v, float by) { return Floor(float(v) * std::clamp(by, 1.0f, 10.0f)); };
    return {times(g.character, r.xp), times(g.account, r.xp), times(g.credits, r.credits)};
}

struct Level {
    int level = 1, xp = 0;
    int64_t total = 0;
};

// need[n]: from level n + 1 to the next. 0 or the end of the table is the highest level. returns the levels gained
inline int Add(Level& l, int amount, const std::vector<int>& need) {
    const int was = l.level;
    if (amount <= 0) return 0;
    l.total += amount;
    int64_t have = int64_t(l.xp) + amount;
    for (;;) {
        const size_t i = size_t(std::max(1, l.level) - 1);
        if (i >= need.size() || need[i] <= 0) {
            have = 0;
            break;
        }
        if (have < need[i]) break;
        have -= need[i];
        ++l.level;
    }
    l.xp = int(have);
    return l.level - was;
}

}
