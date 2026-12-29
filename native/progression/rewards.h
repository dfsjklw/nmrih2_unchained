// what a quest pays, by the game's own name for it. the amounts were on the publisher's server, so these are read off
// the screen in official matches (the community's Info Compendium, version 1.2.5.1). raven rock follows the
// publisher's own total instead. nobody measured Q_ScenarioStart2_GasStation_UV and Q_Survival_Heli_ExtractFailXPed1,
// so they pay nothing
#pragma once
#include <algorithm>
#include <array>
#include <set>
#include <string>
#include <string_view>

namespace rewards {
// only the best ending and the best extraction count, everything else adds up
enum Kind { Objective, Ending, Extraction };

struct Reward {
    std::string_view map, quest;
    int worth;
    Kind kind = Objective;
};

inline constexpr Reward kRewards[] = {
    {"MD_PowerPlant", "QG_HeraCamp", 500},
    {"MD_PowerPlant", "QG_SluiceGate", 500},
    {"MD_PowerPlant", "QG_Sawmill", 500},
    {"MD_PowerPlant", "QG_RangerStation", 500},
    {"MD_PowerPlant", "QG_Checkpoint_01", 500},
    {"MD_PowerPlant", "QG_DerailedTrain", 500},
    {"MD_PowerPlant", "QG_FarmHouse", 300},
    {"MD_PowerPlant", "QG_Church", 300},
    {"MD_PowerPlant", "QG_RadioStation", 300},
    {"MD_PowerPlant", "QG_FirewatchTower", 300},
    {"MD_PowerPlant", "QG_GasStation_01", 300},
    {"MD_PowerPlant", "QG_Bar", 300},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_Filtration", 500},  // the gate. A and B are the two laptops before it
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_FiltrationA", 500},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_FiltrationB", 500},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_Substation", 500},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_SubstationA", 500},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_SubstationB", 500},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_Trainyard", 500},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_TrainyardA", 500},
    {"MD_PowerPlant", "Q_PowerPlant_MainGate_TrainyardB", 500},
    {"MD_PowerPlant", "QG_PowerPlant_Entrance_Filtration", 300},
    {"MD_PowerPlant", "QG_PowerPlant_Entrance_Substation", 300},
    {"MD_PowerPlant", "QG_PowerPlant_Entrance_Trainyard", 300},
    {"MD_PowerPlant", "Q_PowerPlant_PowerComplete", 1000, Ending},
    {"MD_PowerPlant", "Q_PP_Scenario2_Complete", 2000, Ending},
    {"MD_PowerPlant", "Q_ScenarioEnd3_Complete", 2000, Ending},
    {"MD_PowerPlant", "QG_PowerPlant_ExtractionChinook", 200, Extraction},

    {"MD_Pottsville", "QG_Pottsville_PurpleSector", 800},
    {"MD_Pottsville", "QG_CommunityCenter", 600},
    {"MD_Pottsville", "Q_Pottsville_Yellow_DowntownGate", 500},
    {"MD_Pottsville", "QG_Pottsville_YellowSector", 700},
    {"MD_Pottsville", "QG_Pottsville_Extraction", 200, Extraction},
    {"MD_Pottsville", "QG_Pottsville_S2_Downtown", 700},
    {"MD_Pottsville", "QG_Pottsville_S2_Midtown", 600},
    {"MD_Pottsville", "QG_Pottsville_S2_CC", 400},
    {"MD_Pottsville", "QG_Pottsville_S2_GG", 500},
    {"MD_Pottsville", "QG_Pottsville_S2_SP", 500},
    {"MD_Pottsville", "QG_Pottsville_S2_Extraction", 300, Extraction},

    {"MD_Waldoboro", "QG_Waldo_RepairParts", 200},
    {"MD_Waldoboro", "QG_Waldo_Medicine", 200},
    {"MD_Waldoboro", "QG_Waldo_FoodStorage", 300},
    {"MD_Waldoboro", "QG_Chapel", 300},
    {"MD_Waldoboro", "QG_Church", 300},
    {"MD_Waldoboro", "QG_FuneralHome", 300},
    {"MD_Waldoboro", "QG_Waldo_Library", 300},
    {"MD_Waldoboro", "QG_Crypts", 300},
    {"MD_Waldoboro", "Q_Waldo_BoatReward", 700},
    {"MD_Waldoboro", "Q_Waldo_TrainyardReward", 700},
    {"MD_Waldoboro", "QG_Waldo_Boat", 200, Extraction},
    {"MD_Waldoboro", "QG_Waldo_Train", 200, Extraction},

    {"MD_Broadway", "QG_Broadway_Gate_01", 1000},
    {"MD_Broadway", "Q_Broadway_Path1B_Sewer", 1000},
    {"MD_Broadway", "Q_Broadway_Path1C_Checkpoint", 1000},
    {"MD_Broadway", "QG_Broadway_Secure_Grocery", 500},
    {"MD_Broadway", "QG_Broadway_Secure_Clinic", 500},
    {"MD_Broadway", "QG_Broadway_Secure_Firehouse", 500},
    {"MD_Broadway", "QG_Broadway_MovieTheatre", 600},
    {"MD_Broadway", "QG_Broadway_Subway", 600},
    {"MD_Broadway", "QG_Broadway_Courthouse", 600},
    {"MD_Broadway", "Q_Broadway_SubwayStation_PowerRailSwitches", 800},
    {"MD_Broadway", "Q_Broadway_Heli_CallExtraction", 800},
    {"MD_Broadway", "Q_Broadway_Heli_Extract", 200, Extraction},
    {"MD_Broadway", "Q_Broadway_Train_Extract", 200, Extraction},

    {"MD_Hospital", "QG_Hospital_Wings", 500},
    {"MD_Hospital", "QG_HospitalSample", 500},
    {"MD_Hospital", "QG_CourtyardWing", 800},
    {"MD_Hospital", "QG_Morgue_Randomized", 800},
    {"MD_Hospital", "Q_Hospital_Extract", 200, Extraction},
    {"MD_Hospital", "Q_Hospital_Extract_Fastrope", 200, Extraction},

    // seen as 500, 500, 500, 1000, 500 and 200, which is 3200. the publisher says a full run is always 7750 responder
    // experience, so 3100. which one is 100 lower is a guess
    {"MD_Bunker", "Q_1E_BlastDoorOpened", 500},
    {"MD_Bunker", "Q_1G_PowerStation_Restart_IMP", 500},
    {"MD_Bunker", "Q_1G_PowerStation_Restart_VIP", 500},
    {"MD_Bunker", "Q_1HA_LivingQrt_EndLockDown", 500},
    {"MD_Bunker", "Q_1HB_Resevoire_Exit", 500},
    {"MD_Bunker", "Q_1HC_Ventilation_Exit", 500},
    {"MD_Bunker", "Q_1I_CommandCenterTunnel", 1000},
    {"MD_Bunker", "Q_1I_CommandCenterTunnel_VIP", 1000},
    {"MD_Bunker", "Q_1LB_StationAntennaActivate", 400},
    {"MD_Bunker", "Q_1M_TrainHoldout", 400},
    {"MD_Bunker", "Q_1N_ExtractHeli", 200, Extraction},
    {"MD_Bunker", "Q_1N_ExtractTrain", 200, Extraction},

    // every survival map
    {"", "Q_Survival_Wave_01", 700},
    {"", "Q_Survival_Wave_02", 700},
    {"", "Q_Survival_Wave_03", 700},
    {"", "QG_Extraction", 400, Extraction},
};

// what they pay now, see raw.h
inline auto g_worth = [] {
    std::array<int, std::size(kRewards)> w{};
    for (size_t i = 0; i < w.size(); ++i) w[i] = kRewards[i].worth;
    return w;
}();

// credits for each critical supply. the map's cap doesn't apply
constexpr int kCritical = 300;

constexpr int Criticals(std::string_view map) {
    return map == "MD_PowerPlant"                            ? 8
           : map == "MD_Pottsville" || map == "MD_Waldoboro" ? 4
           : map == "MD_Bunker"                              ? 3
           : map == "MD_Broadway" || map == "MD_Hospital"    ? 2
                                                             : 0;
}

constexpr bool IsSurvival(std::string_view map) {
    return map == "MD_Notld" || map == "MD_Flooded" || map == "MD_LightHouse" || map == "MD_Campblood" ||
           map == "MD_Mall";
}

constexpr const Reward* Find(std::string_view map, std::string_view quest) {
    const std::string_view in = IsSurvival(map) ? "" : map;
    for (auto& r : kRewards)
        if (r.map == in && r.quest == quest) return &r;
    return nullptr;
}

// extracted: with the extraction, also if its quest was not seen to end
inline int Worth(std::string_view map, const std::set<std::string>& done, bool extracted) {
    int sum = 0, ending = 0, extraction = 0;
    for (auto& q : done)
        if (const Reward* r = Find(map, q)) {
            const int pays = g_worth[size_t(r - kRewards)];
            if (r->kind == Ending)
                ending = std::max(ending, pays);
            else if (r->kind == Extraction)
                extraction = std::max(extraction, pays);
            else
                sum += pays;
        }
    if (extracted && sum + ending && !extraction) {
        const bool second =
            std::any_of(done.begin(), done.end(), [](auto& q) { return q.starts_with("QG_Pottsville_S2_"); });
        for (auto& r : kRewards)
            if (r.kind == Extraction && r.map == (IsSurvival(map) ? "" : map) &&
                (second || !r.quest.starts_with("QG_Pottsville_S2_")))
                extraction = second ? g_worth[size_t(&r - kRewards)]
                                    : std::max(extraction, g_worth[size_t(&r - kRewards)]);
    }
    return sum + ending + extraction;
}
}
