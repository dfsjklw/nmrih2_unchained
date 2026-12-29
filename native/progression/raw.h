// custom xp file: every number in xp.ini next to the mod. a line that's missing or broken keeps the original
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "rewards.h"
#include "xp.h"

namespace raw {
constexpr const char* kDifficulty[] = {"Beginner", "Normal", "Hard", "Nightmare", "Hell"};
constexpr float kMostTimes = 20;

inline std::string Section(const rewards::Reward& r) {
    return r.map.empty() ? "Survival" : std::string(r.map.substr(3));  // without MD_
}

inline bool Write(const std::filesystem::path& p) {
    std::ofstream f(p);
    const auto times = [&](const char* name, const float (&v)[5]) {
        f << "\n[" << name << "]\n";
        for (int i = 0; i < 5; ++i) f << kDifficulty[i] << '=' << v[i] << '\n';
    };
    const xp::Rates r;
    f << "[Match]\nResponderXP=" << r.responder << '\n';
    times("ResponderXP", r.character);
    times("AccountXP", r.account);
    times("Credits", r.credit);
    std::string last;
    for (auto& q : rewards::kRewards) {
        if (Section(q) != last) f << "\n[" << (last = Section(q)) << "]\n";
        f << q.quest << '=' << q.worth << '\n';
    }
    f.close();
    return !f.fail();
}

inline float Number(const std::filesystem::path& p, const std::string& section, const std::string& key, float normal,
                    float most) {
    char b[64];
    GetPrivateProfileStringA(section.c_str(), key.c_str(), "", b, sizeof b, p.string().c_str());
    char* end;
    const float v = strtof(b, &end);
    return end == b || !std::isfinite(v) ? normal : std::clamp(v, 0.0f, most);
}

// without a file: the originals
inline void Read(const std::filesystem::path& p, xp::Rates& r) {
    const xp::Rates normal;
    const bool on = !p.empty();
    const auto get = [&](const std::string& s, const std::string& k, float n, float most) {
        return on ? Number(p, s, k, n, most) : n;
    };
    r.most = on ? xp::kMostRaw : normal.most;
    r.responder = get("Match", "ResponderXP", normal.responder, kMostTimes);
    for (int i = 0; i < 5; ++i) {
        r.character[i] = get("ResponderXP", kDifficulty[i], normal.character[i], kMostTimes);
        r.account[i] = get("AccountXP", kDifficulty[i], normal.account[i], kMostTimes);
        r.credit[i] = get("Credits", kDifficulty[i], normal.credit[i], kMostTimes);
    }
    for (size_t i = 0; i < std::size(rewards::kRewards); ++i) {
        const auto& q = rewards::kRewards[i];
        rewards::g_worth[i] = int(get(Section(q), std::string(q.quest), float(q.worth), 20000));
    }
}
}
