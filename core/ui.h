#pragma once
#include <string>
#include <vector>

namespace ui {
enum Id {
    None,
    TabServers,
    TabHost,
    TabMods,
    Refresh,
    Add,
    JoinIt,
    Forget,
    Leave,
    FieldAddress,
    FieldPassword,
    HostStart,
    HostPublic,
    HostOpen,
    HostDirect,
    HostLess,
    HostMore,
    FieldHostName,
    FieldHostPassword,
    HostDifficulty,
    HostTime,
    HostList,
    HostGrid,
    ModReset,
    ModAdd,
    ModRemove,
    Yes,
    No,
    // followed by the place in a list
    Server = 1000,
    Map = 2000,
    Mod = 3000,
    ModCheck = 5000
};

constexpr const wchar_t* kDifficulties[] = {L"BEGINNER", L"NORMAL", L"HARD", L"NIGHTMARE", L"HELL"};

struct State {
    int tab = TabServers;
    int server = -1;
    std::wstring serverTitle, serverAbout, status;
    std::vector<std::wstring> serverMods;
    bool canJoin = false, canForget = false, needsPassword = false, inSession = false;
    int map = 0, maxPlayers = 8, difficulty = 1, minutes = 30;  // minutes: on one map, 0 for ever
    bool isPublic = false, hosting = false, open = false;       // open: players keep their client mods
    bool asList = false;
    bool viaSteam = true;                                  // else by address only
    bool direct = false;                                   // both sides see each other's address
    int mod = 0;
    std::wstring modStatus;
    std::wstring address, password, hostName, hostPassword;
    std::wstring dialogTitle, dialogYes, dialogNo;
    std::vector<std::wstring> dialog;
};

inline std::wstring* Text(State& s, int id) {
    return id == FieldAddress        ? &s.address
           : id == FieldPassword     ? &s.password
           : id == FieldHostName     ? &s.hostName
           : id == FieldHostPassword ? &s.hostPassword
                                     : nullptr;
}
}
