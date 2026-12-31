// the weekly challenges, copied from the game's own ChallengeRotation and CT_ChallengeSystem_Tunables. the publisher's
// server only picked the week and kept the count
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace weekly {
struct Task {
    std::string_view name, stat;  // ChallengeTask_<name>, and what its tracker reports
    int goal[3];                  // by tier
};

inline constexpr Task kTasks[] = {
    {"Kill_Zombies", "kills", {50, 100, 150}},
    {"Headshots", "headshots", {30, 60, 90}},
    {"Kills_Pistol", "kills_pistol", {30, 60, 90}},
    {"Kills_Rifle", "kills_rifle", {30, 60, 90}},
    {"Kills_Shotgun", "kills_shotgun", {30, 60, 90}},
    {"Kills_Melee_Bladed", "kills_melee_bladed", {25, 50, 75}},
    {"Kills_Melee_Blunt", "kills_melee_blunt", {25, 50, 75}},
    {"Kills_Explosive", "kills_explosive", {20, 35, 50}},
    {"Kills_Thrown", "kills_thrown", {5, 10, 15}},
    {"Dismemberments", "dismember", {40, 80, 120}},
    {"Kicks", "kicks", {30, 60, 90}},
    {"Shoves", "shoves", {40, 80, 120}},
    {"Barricades", "place_barricade", {10, 25, 40}},
    {"DeployItems", "place_deployables", {5, 10, 20}},
    {"GatherSupplies", "pickup_supplies", {60, 90, 120}},
    {"ObjectiveCompletions", "objective_completions", {6, 12, 20}},
    {"Extractions", "extract", {3, 6, 10}},
};

constexpr int kCredits[] = {500, 1500, 0}, kMerits[] = {1, 2, 3};

struct Pick {
    std::string_view task;
    int tier;
};

inline constexpr Pick kBundles[][4] = {
    {{"Kill_Zombies", 3}, {"GatherSupplies", 2}, {"Dismemberments", 1}, {"ObjectiveCompletions", 1}},
    {{"Kills_Melee_Blunt", 3}, {"Barricades", 2}, {"Kills_Pistol", 1}, {"Extractions", 1}},
    {{"Kills_Melee_Bladed", 3}, {"Kills_Explosive", 2}, {"Kills_Thrown", 1}, {"Barricades", 1}},
    {{"Kills_Pistol", 3}, {"Kills_Shotgun", 2}, {"Shoves", 1}, {"Headshots", 1}},
    {{"Kills_Shotgun", 3}, {"Kills_Melee_Blunt", 2}, {"Kill_Zombies", 1}, {"DeployItems", 1}},
    {{"Kills_Rifle", 3}, {"Kicks", 2}, {"Headshots", 1}, {"Kills_Explosive", 1}},
    {{"Headshots", 3}, {"ObjectiveCompletions", 2}, {"Kills_Explosive", 1}, {"Extractions", 1}},
    {{"Extractions", 3}, {"Kill_Zombies", 2}, {"Headshots", 1}, {"Dismemberments", 1}},
    {{"Dismemberments", 3}, {"Headshots", 2}, {"Shoves", 1}, {"Extractions", 1}},
    {{"Kills_Thrown", 3}, {"DeployItems", 2}, {"Kills_Melee_Blunt", 1}, {"ObjectiveCompletions", 1}},
    {{"Kills_Explosive", 3}, {"Extractions", 2}, {"Kicks", 1}, {"Barricades", 1}},
    {{"ObjectiveCompletions", 3}, {"Kills_Thrown", 2}, {"Kill_Zombies", 1}, {"DeployItems", 1}},
};

constexpr const Task* Find(std::string_view name) {
    for (auto& t : kTasks)
        if (t.name == name) return &t;
    return nullptr;
}

// a new one every monday, utc. 1970 began on a thursday
constexpr int64_t kWeek = 7 * 86400, kMonday = 3 * 86400;

constexpr int64_t Week(int64_t now) { return (now + kMonday) / kWeek; }

constexpr int64_t End(int64_t week) { return (week + 1) * kWeek - kMonday; }

inline std::string Id(const Pick& p) { return "challenge_" + std::string(p.task) + "_tier" + std::to_string(p.tier); }
}
