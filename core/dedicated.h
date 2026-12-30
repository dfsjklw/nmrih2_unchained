// no player, window, graphics or sound. without a console of its own it uses whatever input and output it got
#pragma once

namespace dedicated {
static bool g_on;
// leaked on purpose, the thread below lives till the program ends
static std::mutex& g_lines = *new std::mutex;
static std::condition_variable& g_more = *new std::condition_variable;
static HANDLE g_out;
static bool g_terminal;
static std::string g_waiting;  // own thread: selecting text in a console blocks whoever writes to it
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
    std::erase_if(s, [](char c) { return static_cast<unsigned char>(c) < 32 && c != '\t'; });  // player names too
    s += "\r\n";
    std::lock_guard l(g_lines);
    if (g_waiting.size() < (1 << 20)) g_waiting += s;
    g_more.notify_one();
}

static DWORD WINAPI Write(LPVOID) {
    for (;;) {
        std::string s;
        {
            std::unique_lock l(g_lines);
            g_more.wait(l, [] { return !g_waiting.empty(); });
            s.swap(g_waiting);
        }
        Put(s);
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

// the game may be stuck, or too early to answer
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

static Client* Who(const std::wstring& t) {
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
    Sleep(4500);  // windows ends us once this returns, or after 5 seconds
    return TRUE;
}

// the last handler gets called first, and one in the game would end it on the spot
static void Catch() {
    if (!g_terminal) return;
    SetConsoleCtrlHandler(nullptr, FALSE);  // whoever started us may have turned ctrl+c off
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

// the game's settings undo the limit when they load, and then an empty server eats three cores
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

// again if the game ends up back there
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
}
