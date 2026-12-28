// What the SERVERS and MODS pages share: the numbers of their buttons and the current choices.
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
    HostSteam,
    HostLess,
    HostMore,
    FieldHostName,
    FieldHostPassword,
    HostDifficulty,
    HostList,
    HostGrid,
    ModReset,
    ModAdd,
    ModRemove,
    ModExport,
    ZipInstall,
    ZipBack,
    Yes,
    No,
    // followed by the place in a list
    Server = 1000,
    Map = 2000,
    Mod = 3000,
    Zip = 4000,
    ModCheck = 5000
};

constexpr const wchar_t* kDifficulties[] = {L"BEGINNER", L"NORMAL", L"HARD", L"NIGHTMARE", L"HELL"};

struct State {
    int tab = TabServers;
    int server = -1;
    std::wstring serverTitle, serverAbout, status;
    std::vector<std::wstring> serverMods;
    bool canJoin = false, canForget = false, needsPassword = false, inSession = false;
    int map = 0, maxPlayers = 8, difficulty = 1;
    bool isPublic = false, hosting = false, open = false;  // open: players keep their client mods
    bool asList = false;                                   // the maps, else as pictures
    bool viaSteam = true;                                  // listed and reached over Steam, else by address only
    int mod = 0;
    bool picking = false;  // from the zips in Downloads
    std::vector<std::wstring> zips;
    int zip = -1;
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
}  // namespace ui
