// A server without a player on this PC: "NMRiH2 Unchained.exe" --server. The game runs without window, graphics and
// sound. A console shows what happens and takes commands. Without a console of its own (a service, a control panel) it
// uses the input and output it started with.
#pragma once

namespace dedicated {
static bool g_on;
static std::mutex& g_lines = *new std::mutex;  // stays alive until the program ends, and the thread below with it
static HANDLE g_out;
static bool g_terminal;
static std::string g_waiting;  // a separate thread writes this: a console blocks its writer while somebody selects text
static std::atomic<bool> g_leaving{false};

static void Put(const std::string& s) {
    DWORD n;
    if (g_terminal) {
        const std::wstring w = Wide(s);
        WriteConsoleW(g_out, w.c_str(), DWORD(w.size()), &n, nullptr);
    } else
        WriteFile(g_out, s.c_str(), DWORD(s.size()), &n, nullptr);
}

static void Show(const char* line) {
    std::string s = line;
    std::erase_if(s, [](char c) { return static_cast<unsigned char>(c) < 32 && c != '\t'; });  // names of players too
    s += "\r\n";
    std::lock_guard l(g_lines);
    if (g_waiting.size() < (1 << 20)) g_waiting += s;
}

static DWORD WINAPI Write(LPVOID) {
    for (;; Sleep(50)) {
        std::string s;
        {
            std::lock_guard l(g_lines);
            s.swap(g_waiting);
        }
        if (!s.empty()) Put(s);
    }
}

static void Say(const std::wstring& t) { Show(Utf8(t).c_str()); }

static void Leave() {
    if (g_leaving.exchange(true)) return;
    Log("closing");
    StopHosting();
    void* lib = native::Each([](void* o, char*) {
        static const uint64_t name = native::N("Default__KismetSystemLibrary");
        return native::NameOf(o) == name;
    });
    page::Ask(lib, "QuitGame", World(), static_cast<void*>(nullptr), uint8_t(0), false);
}

// The game may be stuck, or too early in its start to answer.
static DWORD WINAPI Insist(LPVOID) {
    Sleep(15000);
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}

static void AskToLeave() {
    if (HANDLE t = CreateThread(nullptr, 0, Insist, nullptr, 0, nullptr)) CloseHandle(t);
    if (g_window)
        OnGameThread(Leave);
    else
        TerminateProcess(GetCurrentProcess(), 0);
}

static Client* Who(const std::wstring& t) {  // by number, Steam ID or name
    const std::wstring want = menu::Lower(t);
    Client* found = nullptr;
    for (auto& c : g_clients) {
        if (c.left || c.host) continue;
        if (std::to_wstring(c.id) == want || Wide(c.steam) == want) return &c;
        if (menu::Lower(c.name).find(want) == std::wstring::npos) continue;
        if (found) return nullptr;
        found = &c;
    }
    return found;
}

static void Status() {
    net::Info i;
    {
        std::lock_guard l(g_shared);
        i = g_info;
    }
    Say(Wide(g_host.name) + (g_host.running ? L"" : L" (closed)"));
    Say(L"Map      " + Wide(i.map));
    Say(L"Players  " + std::to_wstring(Online()) + L"/" + std::to_wstring(g_host.max));
    for (auto& c : g_clients)
        if (!c.left && !c.host) {
            const ULONGLONG m = (GetTickCount64() - c.since) / 60000;
            Say(L"  " + std::to_wstring(c.id) + L"  " + Wide(c.steam) + L"  " + std::to_wstring(m) + L" min  " +
                c.name);
        }
}

static void Command(const std::wstring& line) {
    const std::wstring t = menu::Trim(line);
    const size_t at = t.find(L' ');
    const std::wstring cmd = menu::Lower(t.substr(0, at)), rest = at == t.npos ? L"" : menu::Trim(t.substr(at));
    if (cmd.empty()) return;
    if (cmd == L"quit" || cmd == L"exit")
        AskToLeave();
    else if (cmd == L"status")
        Status();
    else if (cmd == L"say") {
        if (!rest.empty()) Tell(0, L"Server: " + rest);
    } else if (cmd == L"kick" || cmd == L"ban") {
        Client* c = rest.empty() ? nullptr : Who(rest);
        if (!c)
            Say(rest.empty() ? cmd + L" <number, Steam ID or name>" : L"No player, or more than one: " + rest);
        else if (cmd == L"ban")
            KickClient(c->id, L"The host banned you", true);
        else
            KickClient(c->id, L"The host kicked you", false);
    } else if (cmd == L"mods") {
        for (auto& m : g_mods)
            if (m.enabled) Say(L"  " + m.name + L" " + m.version + (m.loaded ? L"" : L" (" + m.error + L")"));
    } else if (cmd == L"help") {
        Say(L"  status              show the map and players");
        Say(L"  map <name>, maps    change the map, list them");
        Say(L"  say <text>          write to everybody");
        Say(L"  kick, ban <player>  remove by number, Steam ID or name");
        Say(L"  mods                list active mods");
        Say(L"  quit");
        Say(L"Mod and game commands also work.");
    } else if (bridge::runConsole)
        bridge::runConsole(t);
}

static void Line(const std::string& utf8) {
    const std::wstring w = Wide(utf8);
    if (!g_window) {
        const std::wstring c = menu::Lower(menu::Trim(w));
        if (c == L"quit" || c == L"exit") AskToLeave();
        return;
    }
    OnGameThread([w] { Command(w); });
}

static BOOL WINAPI Closing(DWORD) {
    AskToLeave();
    Sleep(4500);  // Windows ends the program once this returns, or after 5 seconds
    return TRUE;
}

// Windows tells the last handler first, and one in the game would end the process on the spot.
static void Catch() {
    if (!g_terminal) return;
    SetConsoleCtrlHandler(nullptr, FALSE);  // Ctrl+C may have been off for whoever started this
    SetConsoleCtrlHandler(Closing, FALSE);
    SetConsoleCtrlHandler(Closing, TRUE);
}

static bool Given(HANDLE h) {
    const DWORD t = h && h != INVALID_HANDLE_VALUE ? GetFileType(h) : FILE_TYPE_UNKNOWN;
    return t == FILE_TYPE_PIPE || t == FILE_TYPE_DISK;
}

static DWORD WINAPI Console(LPVOID) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    bool terminal = false;
    if (!Given(out)) {
        AllocConsole();
        const DWORD rw = GENERIC_READ | GENERIC_WRITE, share = FILE_SHARE_READ | FILE_SHARE_WRITE;
        in = CreateFileW(L"CONIN$", rw, share, nullptr, OPEN_EXISTING, 0, nullptr);
        out = CreateFileW(L"CONOUT$", rw, share, nullptr, OPEN_EXISTING, 0, nullptr);
        SetConsoleTitleW(L"NMRiH2: Unchained server");
        terminal = true;
    }
    g_out = out;
    g_terminal = terminal;
    Catch();
    if (HANDLE t = CreateThread(nullptr, 0, Write, nullptr, 0, nullptr)) CloseHandle(t);
    std::string line;
    for (;;) {
        char b[2048];
        DWORD n = 0;
        if (terminal) {
            wchar_t w[1024];
            if (!ReadConsoleW(in, w, 1024, &n, nullptr)) return 0;
            line += Utf8(std::wstring(w, n));
        } else {
            if (!Given(in) || !ReadFile(in, b, sizeof b, &n, nullptr) || !n) return 0;
            line.append(b, n);
        }
        for (size_t e; (e = line.find('\n')) != std::string::npos; line.erase(0, e + 1)) Line(line.substr(0, e));
        if (line.size() > 8192) line.clear();
    }
}

static void Start() {
    g_on = Dedicated();
    if (!g_on) return;
    g_shown = Show;
    if (HANDLE t = CreateThread(nullptr, 0, Console, nullptr, 0, nullptr)) CloseHandle(t);
}

static void Title() {
    static std::wstring last;
    if (!g_terminal) return;
    net::Info i;
    {
        std::lock_guard l(g_shared);
        i = g_info;
    }
    const std::wstring t = Wide(g_host.name) + L" - " + Wide(i.map) + L" - " + std::to_wstring(Online()) + L"/" +
                           std::to_wstring(g_host.max);
    if (t != last) SetConsoleTitleW((last = t).c_str());
}

// The game's settings take the limit off again when they load, and then an empty server keeps three cores busy.
static void Limit() {
    static void* world;
    static ULONGLONG at;
    void* const w = World();
    const ULONGLONG now = GetTickCount64();
    if (w != world) {
        world = w;
        at = now + 3000;
    }
    if (!at || now < at || !w || !bridge::runConsole) return;
    at = 0;
    Catch();
    bridge::output = [](const std::wstring&) {};
    const int rate = std::clamp(int(Num(Ini(MainIni(), L"LocalServer", L"TickRate"), 30)), 10, 120);
    bridge::runConsole(L"t.MaxFPS " + std::to_wstring(rate));
    bridge::output = Say;
}

// Opens the server with the HOST settings once the menu settles, and again if the game ends up there.
static void Tick() {
    static ULONGLONG since, next;
    if (!g_on || g_leaving) return;
    if (!bridge::output) bridge::output = Say;
    Title();
    Limit();
    const ULONGLONG now = GetTickCount64();
    if (!AtTitle() || g_autoHost || !g_next.empty()) {
        since = 0;
        return;
    }
    if (!since) since = now;
    if (now - since < 5000 || now < next) return;
    next = now + 30000;
    UpdateState();
    auto& s = g_ui.s;
    const std::wstring want = menu::Lower(Ini(MainIni(), L"LocalServer", L"Map", kDefaultMap));
    const auto it = std::find_if(g_ui.maps.begin(), g_ui.maps.end(), [&](auto& m) {
        return m.second.starts_with(L"/Game/") && (menu::Lower(m.first) == want || menu::Lower(m.second) == want);
    });
    if (it == g_ui.maps.end()) {
        Say(L"No map is called " + want);
        return;
    }
    s.map = int(it - g_ui.maps.begin());
    s.isPublic = true;
    s.hostPassword = Ini(MainIni(), L"LocalServer", L"Password");
    std::wstring why;
    if (!OpenServer(why)) Say(L"Cannot host: " + (why.empty() ? L"the map did not open" : why));
}
}  // namespace dedicated
