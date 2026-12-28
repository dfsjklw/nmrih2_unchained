// NMRiH2: Unchained core. Loaded as a proxy dsound.dll next to the modded exe: loads mods, hosts local games,
// and adds pages for servers, hosting and mods to its menus.
#include "steamnet.h"  // before windows.h
#include "share.h"
#include "backend.h"
#include <share.h>
#include <windows.h>
#include <shlwapi.h>
#include "imports.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <set>
#include <thread>
#include <string>
#include <vector>
#include "../sdk/unchained.h"
#include "../sdk/game.h"
#include "../engine/bridge.h"
#include "picture.h"
#include "ui.h"
#include "chat.h"

char* Unchained_Image = nullptr;  // the tests set this
static constexpr int kGameBuild = 27282489;
static std::wstring g_root;  // ...\game\Unchained
#ifdef UNCHAINED_TEST
static char* g_fakeBase;

static char* Base() { return g_fakeBase; }
#else
static char* Base() {
    static char* b = reinterpret_cast<char*>(GetModuleHandleW(nullptr));
    return b;
}
#endif

static void (*g_shown)(const char*);  // other readers of the log

static void Log(const char* fmt, ...) {
    static std::mutex& lock = *new std::mutex;
    std::lock_guard l(lock);  // any thread; others may read the file meanwhile
    SYSTEMTIME t;
    GetLocalTime(&t);
    char line[2048];
    const int at = snprintf(line, sizeof line, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    va_list a;
    va_start(a, fmt);
    vsnprintf(line + at, sizeof line - size_t(at), fmt, a);
    va_end(a);
    if (g_shown) g_shown(line);
    FILE* f = _wfsopen((g_root + L"\\unchained.log").c_str(), L"a", _SH_DENYNO);
    if (!f) return;
    fputs(line, f);
    fputc('\n', f);
    fclose(f);
}

// ---- ini helpers --------------------------------------------------------------------------------
static std::wstring Ini(const std::wstring& file, const wchar_t* sec, const wchar_t* key, const wchar_t* def = L"") {
    wchar_t b[1024];
    const DWORD n = GetPrivateProfileStringW(sec, key, def, b, 1024, file.c_str());
    if (std::all_of(b, b + n, [](wchar_t c) { return c < 128; })) return b;
    // Windows reads these files in the PC's own old encoding; editors write UTF-8.
    char raw[4096];
    wchar_t u[1024];
    const int k = WideCharToMultiByte(CP_ACP, 0, b, -1, raw, sizeof raw, nullptr, nullptr);
    return k && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw, k, u, 1024) ? u : b;
}

static double Num(const std::wstring& s, double def) {
    wchar_t* e;
    const double v = wcstod(s.c_str(), &e);
    return e != s.c_str() && std::isfinite(v) ? v : def;
}

static uint64_t Stamp(const std::wstring& file) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a);
    return uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime;
}

static std::string Narrow(const std::wstring& w) {
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}

static std::wstring MainIni() { return g_root + L"\\unchained.ini"; }

#include "install.h"

// ---- mods ---------------------------------------------------------------------------------------
struct Need {
    std::wstring id, least;
};  // least: its lowest version, if it matters

struct Setting {
    std::wstring key, label, help;
    bool isBool;
    double def, min, max, step, value;
};

struct Mod {
    enum Side {
        Client,
        Host,
        Both
    };  // whose game it changes: only yours, only games you host, or everybody's. On a server only the mods of its list
        // run, the first kind too

    std::wstring id, name, version, dir, error, about, url, thumb, author;
    std::vector<Need> needs, conflicts;
    std::vector<std::wstring> paks;
    bool native = false, allowed = false;  // a DLL, and whether the player let these very files run
    bool mounted = false;                  // there's no safe way to take a pak back out, so it stays till the game closes
    Side side = Client;
    bool removed = false, locked = false, hidden = false;  // locked: on somebody else's server, which decides
    int build = 0, place = 1 << 30;                        // place: in the order the player gave them
    bool enabled = false, loaded = false;
    bool keeps = false;  // wants to answer for the player's responders
    std::vector<Setting> settings;
    uint64_t stamp = 0;
    std::function<bool(int, intptr_t)> event;  // of native code; what scripts do goes through the script engine

    bool Guarded() const { return native || !paks.empty(); }  // runs code we can't check: by hand only, never synced
};

static std::list<Mod> g_mods;  // list: native mods keep pointers to their entry
#include "needs.h"
#include "export.h"
static std::list<Mod> g_base;  // the console and the scripts: always there, on no list the player sees

static std::vector<std::reference_wrapper<Mod>> All() {
    std::vector<std::reference_wrapper<Mod>> r(g_base.begin(), g_base.end());
    r.insert(r.end(), g_mods.begin(), g_mods.end());
    return r;
}

static void Send(Mod& m, int ev, intptr_t arg = 0) {
    if (m.loaded && m.event) m.event(ev, arg);
}

static void ReadSettings(Mod& m) {
    const std::wstring cfg = m.dir + L"\\config.ini";
    m.stamp = Stamp(cfg);
    for (auto& s : m.settings) s.value = std::clamp(Num(Ini(cfg, L"Settings", s.key.c_str()), s.def), s.min, s.max);
}

static bool Fixed(const Mod& m) {
    return m.locked && m.side != Mod::Client;
}  // the server decides its settings; those of a mod that only changes your own screen stay yours

static bool g_menuDirty;

static void SettingsChanged(Mod& m) {
    Send(m, UC_SETTINGS);
    for (Mod& b : g_base) Send(b, UC_SETTINGS);
}

static void WriteSetting(Mod& m, Setting& s, double v) {
    if (Fixed(m)) return;
    g_menuDirty = true;
    s.value = std::clamp(v, s.min, s.max);
    wchar_t b[32];
    swprintf_s(b, L"%.6g", s.value);
    const std::wstring cfg = m.dir + L"\\config.ini";
    WritePrivateProfileStringW(L"Settings", s.key.c_str(), b, cfg.c_str());
    m.stamp = Stamp(cfg);
    SettingsChanged(m);
}

static void ApiLog(void* self, const char* text) { Log("[%s] %s", Narrow(static_cast<Mod*>(self)->id).c_str(), text); }

static double ApiSetting(void* self, const char* key, double fallback) {
    const std::wstring k(key, key + strlen(key));
    for (auto& s : static_cast<Mod*>(self)->settings)
        if (s.key == k) return s.value;
    return fallback;
}

static bool HookSlot(uint32_t vtable, uint32_t offset, uint32_t expected, void* fn, void** original) {
    static std::map<uint32_t, void*> ours;  // entries we already replaced, with our latest function
    void** slot = reinterpret_cast<void**>(Base() + vtable + offset);
    auto it = ours.find(vtable + offset);
    if (*slot != (it == ours.end() ? static_cast<void*>(Base() + expected) : it->second)) return false;
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *original = *slot;
    *slot = fn;
    VirtualProtect(slot, sizeof(void*), old, &old);
    ours[vtable + offset] = fn;
    return true;
}

static bool ApiHook(void* self, uint32_t vt, uint32_t o, uint32_t expected, void* fn, void** original) {
    if (HookSlot(vt, o, expected, fn, original)) return true;
    Log("[%s] could not hook %x+%x", Narrow(static_cast<Mod*>(self)->id).c_str(), vt, o);
    return false;
}

// A game object we keep between calls. The game deletes things without telling us, and touching a deleted one crashes,
// so every use looks it up in the game's list of live objects, by the number it had when we got it.
struct Ref {
    void* o = nullptr;
    int index = -1;

    Ref& operator=(void* p) {
        o = p;
        index = p ? At<int>(p, off::ObjectIndex) : -1;
        return *this;
    }

    operator void*() const {
        if (!o) return nullptr;
        char** chunks = At<char**>(Base(), off::ObjectChunks);
        const int count = At<int>(Base(), off::ObjectCount);
        if (!chunks || !count) return o;
        char* chunk = index >= 0 && index < count ? chunks[index >> 16] : nullptr;
        if (!chunk) return nullptr;
        char* item = chunk + 0x18ull * (index & 0xffff);
        return At<void*>(item, 0) == o && !(At<int>(item, 8) & off::ObjectDead) ? o : nullptr;
    }
};

static Ref g_player, g_playerMove;
static ULONGLONG g_playerTick;
static Ref g_seat;  // the controller of the host: stays when the character dies or gets out, or if there never was one

static bool g_dedicated = StrStrIW(GetCommandLineW(), L"-UnchainedServer") != nullptr;

static bool Dedicated() { return g_dedicated; }

static bool ApiPlayer(void** character, void** movement) {
    if (!g_player || GetTickCount64() - g_playerTick > 1000) return false;
    *character = g_player;
    *movement = g_playerMove;
    return *character && *movement;
}

static std::string g_map;  // map of the current local game
static bool OpenMap(const std::wstring& map);
static std::map<std::string, std::string> g_notes;  // short texts of mods, by name

static std::wstring Wide(const std::string& s);
static std::string Utf8(const std::wstring& w);

static bool ApiOpenMap(void*, const char* path) { return OpenMap(Wide(path)); }

static const char* ApiCurrentMap() { return g_map.c_str(); }

static HWND g_window;
static bool g_soon;

static void ShowSoon() {
    if (g_window && !g_soon) g_soon = SetTimer(g_window, 0x55c, 10, nullptr) != 0;
}  // before the next slow tick

static void ApiPrint(void* self, const wchar_t* text) {
    Log("[%s] %s", Narrow(static_cast<Mod*>(self)->id).c_str(), Narrow(text).c_str());
    chat::Print(text);
    ShowSoon();
}

static void ApiPanel(void* self, const UnchainedPanel* p) {
    if (!p) {
        if (chat::g_panelOwner == self) {
            chat::ClosePanel();
            ShowSoon();
        }
        return;
    }
    if (void* old = chat::g_panelOwner; old && old != self) {
        chat::ClosePanel();
        Send(*static_cast<Mod*>(old), UC_PANEL_LOST);
    }
    chat::g_panelOwner = self;
    chat::g_title = p->title;
    chat::g_lines.clear();
    for (int i = 0; i < p->count; ++i)
        chat::g_lines.push_back({p->lines[i].key, p->lines[i].text, p->lines[i].enabled});
    ShowSoon();
}

static void CloseGrid(bool tell) {
    void* old = std::exchange(chat::g_gridOwner, nullptr);
    chat::g_grid.clear();
    ShowSoon();
    if (old && tell) Send(*static_cast<Mod*>(old), UC_GRID, -1);
}

static void ApiGrid(void* self, const UnchainedCells* groups, int count) {
    if (count <= 0) {
        if (chat::g_gridOwner == self) CloseGrid(false);
        return;
    }
    if (chat::g_gridOwner && chat::g_gridOwner != self) CloseGrid(true);
    chat::g_gridOwner = self;
    chat::g_grid.clear();
    for (int i = 0; i < std::min(count, 4); ++i) {
        chat::Cells c{groups[i].title, {}, std::clamp(groups[i].slots, 0, 60)};
        for (int k = 0; k < std::min(groups[i].count, 60); ++k)
            c.cells.push_back({groups[i].cells[k].text, groups[i].cells[k].icon});
        chat::g_grid.push_back(std::move(c));
    }
    ShowSoon();
}

static bool ApiCommand(void* self, const wchar_t* text) {
    for (Mod& m : All())
        if (&m != self && m.enabled && m.loaded && m.event && m.event(UC_CHAT, reinterpret_cast<intptr_t>(text)))
            return true;
    return false;
}

static void ApiCvars(void*, void* context, void (*each)(void*, const UnchainedCvar*)) {
    for (auto& m : g_mods)
        if (m.enabled && m.loaded)
            for (auto& s : m.settings) {
                const UnchainedCvar c{m.name.c_str(), s.key.c_str(), s.label.c_str(), s.help.c_str(),
                                      s.value,        s.def,         s.min,           s.max};
                each(context, &c);
            }
}

static bool ApiSetCvar(void*, const wchar_t* key, double v) {
    for (auto& m : g_mods)
        if (m.enabled && m.loaded)
            for (auto& s : m.settings)
                if (!_wcsicmp(s.key.c_str(), key)) {
                    if (Fixed(m)) return false;
                    WriteSetting(m, s, v);
                    return true;
                }
    return false;
}

static void ApiClients(void*, void*, void (*)(void*, const UnchainedClient*));
static void ApiTell(void*, int, const wchar_t*);
static bool ApiKick(void*, int, const wchar_t*, bool);

static const wchar_t* ApiFolder(void* self) { return static_cast<Mod*>(self)->dir.c_str(); }

static void ApiMods(void*, void* context, void (*each)(void*, const wchar_t*, const wchar_t*, bool));
static bool SayToServer(const std::wstring& t);

static bool ApiSay(void*, const wchar_t* text) { return SayToServer(text); }

static bool ApiJoined();

static void ApiHud(void*, const wchar_t* name, const wchar_t* text, float x, float y, float size, uint32_t rgb) {
    const std::wstring n = name;
    if (text) {
        chat::Hud h{text, std::clamp(x, 0.f, 1.f), std::clamp(y, 0.f, 1.f), std::clamp(size, 0.3f, 8.f), rgb};
        auto [it, fresh] = chat::g_hud.try_emplace(n, h);
        if (!fresh) {
            if (it->second == h) return;
            it->second = h;
        }
    } else if (n.ends_with(L"*")) {
        if (!std::erase_if(chat::g_hud, [&](auto& h) { return h.first.starts_with(n.substr(0, n.size() - 1)); }))
            return;
    } else if (!chat::g_hud.erase(n))
        return;
    ShowSoon();
}

static bool g_notesNew;  // while hosting: what starts with all. goes to everybody who joined. On a server, only the
                         // host sets those.

static void ApiShare(void*, const char* name, const char* text) {
    if (!strncmp(name, "all.", 4)) {
        if (ApiJoined()) return;
        const auto i = g_notes.find(name);
        if (text ? i == g_notes.end() || i->second != text : i != g_notes.end()) g_notesNew = true;
    }
    if (!text)
        g_notes.erase(name);
    else if (g_notes.size() < 1000 || g_notes.count(name))
        g_notes[name] = text;
}

static const char* ApiShared(const char* name) {
    const auto i = g_notes.find(name);
    return i == g_notes.end() ? nullptr : i->second.c_str();
}

// Natives and forwards: how mods work with each other without anybody else knowing of it.
struct Native {
    Mod* by;
    UnchainedNative call;
};

static std::map<std::string, Native> g_natives;

static const Native* FindNative(const char* name) {
    const auto i = g_natives.find(name ? name : "");
    return i != g_natives.end() && i->second.by->enabled && i->second.by->loaded ? &i->second : nullptr;
}

static bool ApiAddNative(void* self, const char* name, UnchainedNative call) {
    if (!name || !*name) return false;
    const auto i = g_natives.find(name);
    if (i != g_natives.end() && i->second.by != self) return false;
    if (call)
        g_natives[name] = {static_cast<Mod*>(self), call};
    else if (i != g_natives.end())
        g_natives.erase(i);
    return true;
}

static bool ApiHasNative(void*, const char* name) { return FindNative(name) != nullptr; }

static const char* ApiCallNative(void*, const char* name, const char* text) {
    const Native* n = FindNative(name);
    return n ? n->call(name, text ? text : "") : nullptr;
}

static void ApiForward(void* self, const char* name, const char* text) {
    const UnchainedForward f{name, text ? text : ""};
    for (Mod& m : All())
        if (&m != self && m.enabled) Send(m, UC_FORWARD, reinterpret_cast<intptr_t>(&f));
}

static bool AtTitle();

static void* ApiWorld() {
    void *c, *m;
    if (ApiPlayer(&c, &m)) return c;
    return AtTitle() ? nullptr : static_cast<void*>(g_seat);
}

static bool ApiResponders(void*, UnchainedResponders);

static const UnchainedApi g_api{UNCHAINED_API, ApiLog,       ApiSetting,    ApiHook,    ApiPlayer,    ApiOpenMap,
                                ApiCurrentMap, ApiPrint,     ApiPanel,      ApiCommand, ApiCvars,     ApiSetCvar,
                                ApiClients,    ApiTell,      ApiKick,       ApiFolder,  ApiMods,      ApiSay,
                                ApiJoined,     ApiHud,       ApiGrid,       ApiShare,   ApiShared,    ApiWorld,
                                ApiAddNative,  ApiHasNative, ApiCallNative, ApiForward, ApiResponders};

// The console and the script engine. The game itself stays as it is: whatever changes how it plays is a mod.
namespace feature_console {
bool Load(const UnchainedApi* api, void* self);
bool Event(int event, intptr_t arg);
}  // namespace feature_console

namespace feature_scripting {
bool Load(const UnchainedApi* api, void* self);
bool Event(int event, intptr_t arg);
}  // namespace feature_scripting

static void StartBase() {
    struct {
        const wchar_t* name;
        bool (*load)(const UnchainedApi*, void*);
        bool (*event)(int, intptr_t);
    } const parts[] = {{L"console", feature_console::Load, feature_console::Event},
                       {L"scripting", feature_scripting::Load, feature_scripting::Event}};

    for (auto& f : parts) {
        Mod& m = g_base.emplace_back();
        m.id = m.name = f.name;
        m.dir = g_root;
        if (f.load(&g_api, &m)) {
            m.event = f.event;
            m.loaded = m.enabled = true;
            Send(m, UC_ENABLE);
        } else
            Log("%s: failed to start", Narrow(m.name).c_str());
    }
}

// Native mods can do anything on the PC. One runs only if it came with Unchained or the player allowed it. A changed
// file needs permission again.
static std::wstring NativeFile(const Mod& m) { return m.dir + L"\\mod.dll"; }

static std::wstring GuardHash(const Mod& m) {
    if (m.paks.empty()) return addon::Hash(NativeFile(m));
    struct Seen {
        uint64_t size;
        std::filesystem::file_time_type at;
        std::string hash;
    };
    static std::map<std::wstring, Seen> seen;  // these get huge
    std::string all = m.native ? Narrow(addon::Hash(NativeFile(m))) + "\n" : "";
    if (m.native && all.size() < 64) return {};
    std::vector<std::filesystem::path> files;  // all of them, big ones come in pieces
    std::error_code e;
    for (std::filesystem::directory_iterator i(m.dir + L"\\paks", e), end; !e && i != end; i.increment(e))
        if (addon::IsPak("paks/" + share::ToUtf8(i->path().filename()))) files.push_back(i->path());
    if (e) return {};
    std::sort(files.begin(), files.end());
    for (auto& f : files) {
        const auto size = std::filesystem::file_size(f, e);
        const auto at = e ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(f, e);
        if (e) return {};
        auto& s = seen[f.wstring()];
        if (s.hash.empty() || s.size != size || s.at != at) s = {size, at, share::HashOf(f)};
        if (s.hash.empty()) return {};
        all += s.hash + " " + share::ToUtf8(f.filename()) + "\n";
    }
    return Wide(share::HashOf(all));
}

static bool Allowed(const Mod& m) {
    const auto said = Ini(MainIni(), L"Native", m.id.c_str());
    if (said.empty() && !addon::BuiltIn(m.id)) return false;
    const auto h = GuardHash(m);
    return !h.empty() && (addon::BuiltIn(m.id) || said == h);
}

static bool Mount(Mod& m) {
    if (m.mounted) return true;
    void** const bound = At<void**>(Base(), off::MountPakDelegate);
    if (!bound || bound[4] != Base() + off::MountPak) return false;
    static int order = 1000;  // the game's own stop at 4. later mods win
    for (auto& pak : m.paks) {
        std::wstring path = pak;
        std::replace(path.begin(), path.end(), L'\\', L'/');
        struct {
            const wchar_t* data;
            int num, max;
        } const s{path.c_str(), int(path.size()) + 1, int(path.size()) + 1};
        if (!reinterpret_cast<void* (*)(void*, const void*, int)>(bound[4])(bound[3], &s, ++order)) return false;
        m.mounted = true;
        Log("%s: mounted %s", Narrow(m.name).c_str(), Narrow(std::filesystem::path(pak).filename().wstring()).c_str());
    }
    return true;
}

static void Apply(Mod& m, bool on) {
    if (on && m.Guarded() && !m.loaded && m.error.empty() && !(m.allowed = Allowed(m))) {
        m.enabled = false;
        Log("%s: not allowed yet", Narrow(m.name).c_str());
        return;
    }
    m.enabled = on;
    if (on && !m.loaded && m.error.empty()) {  // we never load the code of a disabled mod
        if (m.build && m.build != kGameBuild)
            m.error = L"made for another game version";
        else if (!Mount(m))
            m.error = L"Broken pak";
        else if (m.native) {
            const HMODULE h = LoadLibraryW(NativeFile(m).c_str());
            const auto load =
                h ? reinterpret_cast<bool (*)(const UnchainedApi*, void*)>(GetProcAddress(h, "Unchained_Load"))
                  : nullptr;
#ifdef UNCHAINED_TEST
            if (h) reinterpret_cast<void (*)(char*)>(GetProcAddress(h, "Unchained_Test"))(g_fakeBase);
#endif
            const auto event =
                h ? reinterpret_cast<bool (*)(int, intptr_t)>(GetProcAddress(h, "Unchained_Event")) : nullptr;
            if (load && event && load(&g_api, &m))
                m.event = event;
            else
                m.error = L"failed to start";
        }
        m.loaded = m.error.empty();
        Log("%s %s: %s", Narrow(m.name).c_str(), Narrow(m.version).c_str(),
            m.loaded ? "loaded" : Narrow(m.error).c_str());
    }
    if (!on || !m.loaded) std::erase_if(g_natives, [&](auto& n) { return n.second.by == &m; });
    Send(m, on ? UC_ENABLE : UC_DISABLE);
    if (!on && chat::g_panelOwner == &m) chat::ClosePanel();
    if (!on && chat::g_gridOwner == &m) CloseGrid(false);
    for (Mod& x : All()) Send(x, UC_MODS);
}

static uint64_t g_mainStamp;

static bool WantEnabled(const Mod& m) { return Num(Ini(MainIni(), L"Mods", m.id.c_str(), L"0"), 0) != 0; }

static std::wstring Newer(const std::wstring& ini, const std::wstring& otherwise = {}) {
    const auto v = Ini(ini, L"Mod", L"Unchained");
    return v.empty() || (needs::GoodVersion(v) && needs::Compare(v, needs::kUnchained) <= 0) ? otherwise
                                                                                             : L"Needs Unchained " + v;
}

// The mods that run here: those switched on, as far as they have what they need and get along. Of two that do not, the
// first stays.
static void ApplyWanted() {
    std::vector<Mod*> on;
    auto wanted = [](const Mod* m) { return m->locked ? m->enabled : WantEnabled(*m); };
    const auto order = needs::Ordered();
    for (auto* m : order) {
        std::vector<Mod*> all;
        std::wstring why;
        if (!wanted(m) || m->removed || !m->error.empty()) continue;
        bool ok = needs::With(*m, all, why);
        for (auto* x : all) {
            auto must = [&](bool good, const std::wstring& reason) {
                if (!good && ok) why = reason;
                ok &= good;
            };
            must(wanted(x), L"without " + x->name);
            must(!x->Guarded() || x->loaded || (x->allowed = Allowed(*x)), x->name + L" is not allowed yet");
            for (auto* y : on) must(!needs::Clash(*x, *y), L"beside " + y->name);
            for (auto& y : g_mods)  // the server's
                must(m->locked || !y.locked || !y.enabled || !needs::Clash(*x, y), L"beside " + y.name);
        }
        if (ok)
            on.push_back(m);
        else
            Log("%s: stays off, %s", Narrow(m->name).c_str(), Narrow(why).c_str());
    }
    for (auto i = order.rbegin(); i != order.rend(); ++i)
        if (!(*i)->locked && (*i)->enabled && !needs::Has(on, **i)) Apply(**i, false);
    for (auto* m : on)
        if (!m->locked && !m->enabled) Apply(*m, true);
}

static void ReadMod(const std::wstring& id, const std::wstring& dir = {}) {
    Mod m;
    m.id = id;
    m.dir = dir.empty() ? g_root + L"\\mods\\" + m.id : dir;
    const std::wstring ini = m.dir + L"\\mod.ini";
    if (!PathFileExistsW(ini.c_str())) return;
    m.name = Ini(ini, L"Mod", L"Name", m.id.c_str());
    m.version = Ini(ini, L"Mod", L"Version");
    m.about = Ini(ini, L"Mod", L"Description");
    m.url = Ini(ini, L"Mod", L"Url");
    const auto side = Ini(ini, L"Mod", L"Side");
    m.hidden = Ini(MainIni(), L"Hidden", m.id.c_str(), L"0") == L"1";
    m.place = int(Num(Ini(MainIni(), L"Order", m.id.c_str()), m.place));
    m.side = side == L"both" ? Mod::Both : side == L"host" ? Mod::Host : Mod::Client;
    m.author = Ini(ini, L"Mod", L"Author").substr(0, 60);
    for (size_t at; (at = m.about.find(L"\\n")) != m.about.npos;) m.about.replace(at, 2, L"\n");
    m.build = int(Num(Ini(ini, L"Mod", L"GameBuild"), 0));
    const auto native = Ini(ini, L"Mod", L"Native");
    m.native = !native.empty();
    if (!Ini(ini, L"Mod", L"Dll").empty() || (m.native && native != L"mod.dll"))
        m.error = L"Made for another Unchained";
    std::error_code e;
    for (std::filesystem::directory_iterator i(m.dir + L"\\paks", e), end; !e && i != end; i.increment(e))
        if (!_wcsicmp(i->path().extension().c_str(), L".pak")) m.paks.push_back(i->path().wstring());
    std::sort(m.paks.begin(), m.paks.end());
    if (m.Guarded() && m.error.empty()) m.allowed = Allowed(m);
    if (!needs::Read(Ini(ini, L"Mod", L"Requires"), m.needs, true)) m.error = L"Invalid Requires";
    if (!needs::Read(Ini(ini, L"Mod", L"Conflicts"), m.conflicts, false)) m.error = L"Invalid Conflicts";
    m.error = Newer(ini, m.error);
    std::vector<wchar_t> names(32768);
    GetPrivateProfileSectionNamesW(names.data(), DWORD(names.size()), ini.c_str());
    for (const wchar_t* s = names.data(); *s; s += wcslen(s) + 1) {
        if (wcsncmp(s, L"Setting.", 8)) continue;
        Setting t;
        t.key = s + 8;
        t.label = Ini(ini, s, L"Label", s + 8);
        t.help = Ini(ini, s, L"Help");
        t.isBool = Ini(ini, s, L"Type") == L"bool";
        t.def = Num(Ini(ini, s, L"Default"), 0);
        t.min = t.isBool ? 0 : Num(Ini(ini, s, L"Min"), -1e9);
        t.max = std::max(t.min, t.isBool ? 1 : Num(Ini(ini, s, L"Max"), 1e9));
        t.step = t.isBool ? 1 : Num(Ini(ini, s, L"Step"), 1);
        t.value = t.def;
        m.settings.push_back(t);
    }
    if (PathFileExistsW((m.dir + L"\\thumbnail.png").c_str())) m.thumb = m.dir + L"\\thumbnail.png";
    ReadSettings(m);
    g_mods.push_back(std::move(m));
}

// Puts each mod after the ones it needs, so the list shows the real order. [Hidden] in unchained.ini: your own lists
// leave these out.
static void Settle() {
    std::map<const Mod*, int> at;
    for (auto* m : needs::Ordered()) at.emplace(m, int(at.size()));
    g_mods.sort([&](auto& a, auto& b) { return a.hidden != b.hidden ? b.hidden : at[&a] < at[&b]; });
}

static void SortMods() {
    g_mods.sort([](auto& a, auto& b) {
        return a.place != b.place ? a.place < b.place : _wcsicmp(a.id.c_str(), b.id.c_str()) < 0;
    });
    Settle();
}  // new ones come last

static std::vector<std::wstring> ModFolders() {
    std::vector<std::wstring> ids;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_root + L"\\mods\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return ids;
    do
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') ids.push_back(fd.cFileName);
    while (FindNextFileW(h, &fd));
    FindClose(h);
    return ids;
}

static void FindMods() {
    for (auto& id : ModFolders()) {
        if (Ini(MainIni(), L"Remove", id.c_str()) == L"1" && !addon::BuiltIn(id) &&
            addon::Recycle(g_root + L"\\mods\\" + id)) {
            for (auto* s : {L"Remove", L"Mods", L"Native", L"Order"})
                WritePrivateProfileStringW(s, id.c_str(), nullptr, MainIni().c_str());
            continue;
        }
        ReadMod(id);
    }
    SortMods();
}

// ---- local hosting ------------------------------------------------------------------------------
static void* World() {
    void* engine = At<void*>(Base(), off::GEngine);
    void* viewport = engine ? At<void*>(engine, off::GameViewport) : nullptr;
    return viewport
               ? reinterpret_cast<void* (*)(void*, void*, int)>(Base() + off::WorldFromContext)(engine, viewport, 0)
               : nullptr;
}

static bool WorldIs(uint64_t& name, const char* text) {
    void* w = World();
    if (!w) return false;
    if (!name) reinterpret_cast<void* (*)(uint64_t*, const char*, int)>(Base() + off::FNameCtor)(&name, text, 1);
    return At<uint64_t>(w, off::ObjectName) == name;
}

static uint64_t g_introName, g_titleName;

static bool AtIntro() { return WorldIs(g_introName, "Intro"); }

static bool AtTitle() { return WorldIs(g_titleName, "MainMenu"); }

static std::string g_next;
static std::atomic<ULONGLONG> g_beat{0};  // when the game last had time for us: long ago means it hangs or crashed
static ULONGLONG g_nextSettled, g_nextUntil;
static void* g_openedFrom;
static ULONGLONG g_autoLast;  // when we last opened a map

static bool OpenLevelNow(const std::string& url) {
    void* engine = At<void*>(Base(), off::GEngine);
    void* viewport = engine ? At<void*>(engine, off::GameViewport) : nullptr;
    if (!viewport) return false;

    struct {
        void* data;
        int num, max;
    } none{};

    uint64_t name = 0;
    g_openedFrom = World();
    reinterpret_cast<void* (*)(uint64_t*, const char*, int)>(Base() + off::FNameCtor)(&name, url.c_str(), 1);
    reinterpret_cast<void (*)(void*, uint64_t, bool, void*)>(Base() + off::OpenLevel)(viewport, name, true, &none);
    return true;
}

static ULONGLONG g_skipAt;
static int g_skips;
static bool LoginOver();

// The intro stops here at "You must sign in to access online content". Go on to the title screen, which works without
// it. This signs nobody in.
static void SkipIntro() {
    static ULONGLONG since;
    const ULONGLONG now = GetTickCount64();
    if (AtTitle() && now - g_skipAt > 10000) g_skips = 0;
    if (!AtIntro()) {
        since = 0;
        return;
    }
    if (!since) since = now;
    if ((g_skipAt && now - g_skipAt < 3000) || g_skips >= 5 || !(LoginOver() || now - since > 25000)) return;
    ++g_skips;
    g_skipAt = now;
    Log("skipping the sign-in screen");
    OpenLevelNow("/Game/Maps/GameFlow/MainMenu");
}

// The game discards a map we open before the title screen settles, or crashes in between.
static bool GoTo(const std::string& url) {
    g_next.clear();
    if (!AtIntro() && !(g_skipAt && GetTickCount64() - g_skipAt < 6000)) return OpenLevelNow(url);
    g_next = url;
    g_nextSettled = 0;
    g_nextUntil = GetTickCount64() + 60000;
    Log("title screen first");
    g_skips = 0;
    SkipIntro();
    return true;
}

static void NextTick() {
    if (g_next.empty()) return;
    const ULONGLONG now = GetTickCount64();
    if (now > g_nextUntil) {
        g_next.clear();
        Log("the title screen did not come up");
        return;
    }
    if (!AtTitle()) {
        g_nextSettled = 0;
        return;
    }
    if (!g_nextSettled) g_nextSettled = now;
    if (now - g_nextSettled < 5000) return;
    const std::string url = std::move(g_next);
    g_next.clear();
    g_autoLast = now;
    for (Mod& m : All()) Send(m, UC_LEVEL);
    OpenLevelNow(url);
}

// Opens a map on this machine. The online login and matchmaking stay out of it.
static void LevelGone(const std::wstring& map);
static void EndSession(const char* why);
static int MaxPlayers();

static constexpr const wchar_t* kDefaultMap = L"/Game/Maps/Broadway/NMO_Broadway_WP";

// 0 Beginner, 1 Normal, 2 Hard, 3 Nightmare, 4 Hell: the game's own numbers.
static int Difficulty() { return std::clamp(int(Num(Ini(MainIni(), L"LocalServer", L"Difficulty"), 1)), 0, 4); }

static bool OpenMap(const std::wstring& map) {
    // Options go in the level name, as the engine joins them with '?' anyway.
    std::wstring url = map + L"?listen?DifficultyOverride=" + std::to_wstring(Difficulty());
    if (const int most = MaxPlayers()) url += L"?MaxPlayers=" + std::to_wstring(most);
    void* engine = At<void*>(Base(), off::GEngine);
    void* viewport = engine ? At<void*>(engine, off::GameViewport) : nullptr;
    if (!viewport || map.empty() || url.size() > 900) {
        Log("host: not ready");
        return false;
    }
    const std::string name8 = Narrow(url);
    Log("host: opening %s", name8.c_str());
    EndSession("playing locally");
    LevelGone(map);
    g_player = g_playerMove = g_seat = nullptr;
    g_map = Narrow(map);
    for (Mod& m : All()) Send(m, UC_LEVEL);
    return GoTo(name8);
}

static void HostLocal() { OpenMap(Ini(MainIni(), L"LocalServer", L"Map", kDefaultMap)); }

// Going straight into the map, or starting a server from the title screen. The game's own startup can replace a map
// opened too early with the main menu, so wait for the loaded world to settle, and try again if we settled somewhere
// without a player.
static bool g_autoHost;
static int g_autoTries;
static ULONGLONG g_autoFirst;  // when we began waiting

static void AutoHost() {
    static void* world;
    static ULONGLONG since;
    ULONGLONG &first = g_autoFirst, &lastTry = g_autoLast;
    const ULONGLONG now = GetTickCount64();
    if (!first) first = now;
    void* w = World();
    if (w != world) {
        world = w;
        since = now;
        Log("start: level changed after %.1f s", (now - first) / 1000.0);
    }
    if (g_autoTries && (g_player || (Dedicated() && g_seat && !AtTitle() && g_next.empty()))) {
        g_autoHost = false;
        return;
    }
    if (!g_next.empty() || (lastTry && !AtTitle() && !AtIntro()))
        return;  // a map that starts slowly still counts as opening
    if (!w || now - first < 6000 || now - since < (lastTry ? 10000u : 4000u) || (lastTry && now - lastTry < 15000))
        return;
    if (++g_autoTries > 3) {
        g_autoHost = false;
        Log("start: gave up, press F9");
        return;
    }
    lastTry = now;
    HostLocal();
}

// ---- core hooks ---------------------------------------------------------------------------------
using ControlledMoveFn = void (*)(void*, const Vec3*, float);
static ControlledMoveFn oMove;

// A player who died may get up as a zombie: the host then moves that body too, with the movement of players.
static uint64_t g_aiName;

static bool Walking(void* controller) {
    if (!g_aiName)
        reinterpret_cast<void* (*)(uint64_t*, const char*, int)>(Base() + off::FNameCtor)(&g_aiName, "AIController", 1);
    int most = 64;
    for (void* k = At<void*>(controller, off::ObjectClass); k && most--; k = At<void*>(k, off::StructSuper))
        if (At<uint64_t>(k, off::ObjectName) == g_aiName) return true;
    return false;
}

static void hkMove(void* c, const Vec3* input, float dt) {
    void* owner = At<void*>(c, off::CharacterOwner);
    void* pc = owner ? At<void*>(owner, off::PawnController) : nullptr;
    static void *known, *knownFor;
    if (owner && owner == g_player && pc == known && knownFor == owner)
        g_playerTick = GetTickCount64();
    else if (pc && !Walking(pc)) {
        if (owner != g_player) Log("player spawned, role %d", At<uint8_t>(owner, off::LocalRole));
        g_player = owner;
        g_playerMove = c;
        g_playerTick = GetTickCount64();
        known = pc;
        knownFor = owner;
    }
    oMove(c, input, dt);
}

// Without this the game dereferences null and crashes while building the HUD of a local game.
using WidgetFn = void (*)(void*);
static WidgetFn oHintConstruct;

static void hkHintConstruct(void* widget) {
    if (!At<void*>(widget, off::HintCached)) {
        void* cls = reinterpret_cast<void* (*)()>(Base() + off::HintComponentClass)();
        void* comp =
            reinterpret_cast<void* (*)(void*, void**, bool)>(Base() + off::FindHudComponent)(widget, &cls, true);
        if (!comp || !At<void*>(comp, off::HintComponentData))
            return reinterpret_cast<WidgetFn>(Base() + off::HintSuperConstruct)(widget);
    }
    oHintConstruct(widget);
}

// ---- chat commands --------------------------------------------------------------------------------
static bool ChatCommand(const std::wstring& t) {
    for (Mod& m : All())
        if (m.enabled && m.loaded && m.event && m.event(UC_CHAT, reinterpret_cast<intptr_t>(t.c_str()))) return true;
    return false;
}

// The game's own chat: called with every line the player sends.
struct FStringView {
    const wchar_t* data;
    int num, max;
};

using SendFn = void (*)(void*, const FStringView*);
static SendFn oSend;

static void hkSend(void* c, const FStringView* text) {
    if (text && text->data && text->num > 1 && text->num < 512) {
        const std::wstring t(text->data, size_t(text->num) - 1);
        if (ChatCommand(t) && t[0] == L'/') return;  // "/rtv" stays out of the chat
    }
    oSend(c, text);
}

// In somebody else's game, what no mod here knows is for the server: its scripts have commands of their own.
static bool SayToServer(const std::wstring& t) {
    void *c, *m;
    if (!oSend || !ApiPlayer(&c, &m) || At<uint8_t>(c, off::LocalRole) == 3) return false;
    void* pc = At<void*>(c, off::PawnController);
    void* comp = pc ? At<void*>(pc, off::ChatComponent) : nullptr;
    if (!comp || At<void**>(comp, 0) != reinterpret_cast<void**>(Base() + off::SendChat.vtable)) return false;
    const FStringView v{t.c_str(), int(t.size()) + 1, int(t.size()) + 1};
    oSend(comp, &v);
    return true;
}

#include "engine.h"
#include "steam.h"
#include "guard.h"
#include "detach.h"
#include "hosting.h"
#include "joining.h"
#include "screen.h"

static bool ApiJoined() { return g_session.on; }

static bool ApiResponders(void* self, UnchainedResponders answer) {
    static_cast<Mod*>(self)->keeps = true;
    const bool ok = guard::Keep(self, answer);
    if (ok) Log("%s answers for the responders", Narrow(static_cast<Mod*>(self)->name).c_str());
    return ok;
}

static void ApiMods(void*, void* context, void (*each)(void*, const wchar_t*, const wchar_t*, bool)) {
    for (Mod* p : needs::Ordered())
        if (auto& m = *p; m.enabled && m.error.empty()) {
            const bool own = g_session.on && Own(g_session.info, m);
            if (g_session.on && !own && !AsListed(m)) {
                Log("%s: not as on the server, left out", Narrow(m.name).c_str());
                continue;
            }
            each(context, m.id.c_str(), m.dir.c_str(), Synced(m) && !own);
        }
}

#include "native.h"
#include "modpage.h"
#include "serverpage.h"
#include "panel.h"
#include "grid.h"
#include "pause.h"
#include "alerts.h"
#include "character.h"
#include "reason.h"
#include "dedicated.h"

static bool LoginOver() {
    void* w = native::Alert();
    if (w) native::Hide(w);
    return w;
}

static int MaxPlayers() { return g_host.running ? g_host.max : 0; }

// ---- game window --------------------------------------------------------------------------------
static WNDPROC oWndProc;
static constexpr UINT kStart = WM_APP + 0x55a;
static constexpr UINT_PTR kTimer = 0x55a,
                          kIntroTimer = 0x55b,  // quick enough to hide the sign-in popup
    kFrameTimer = 0x55d;

// The player left through the game's own menu: the level goes without a call to OpenMap.
static void HomeTick() {
    static ULONGLONG since;
    if (!AtTitle()) {
        since = 0;
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (!since) {
        since = now;
        g_map.clear();
        for (Mod& m : All()) Send(m, UC_LEVEL);
    }
    if (dedicated::g_on && g_host.running && !g_autoHost && g_next.empty() && now - since > 5000) {
        since = now;  // nobody is here to start the next match
        OpenMap(g_host.map);
        return;
    }
    if (g_host.running && !g_autoHost && g_next.empty() && now - since > 5000) {
        Log("back at the title screen, closing the server");
        StopHosting();
        g_menuDirty = true;
    }
}

static void OnTimer() {
    g_beat = GetTickCount64();
    HomeTick();
    for (Mod& m : All()) Send(m, UC_TICK);
    chat::Tick();
    SkipIntro();
    NextTick();
    native::Tick();
    page::Tick();
    page::panel::Tick();
    page::grid::Tick();
    page::pause::Tick();
    alerts::NoMatchmaking();
    alerts::Moved();
    character::Tick();
    reason::Tick();
    if (g_autoHost) AutoHost();
    dedicated::Tick();
    CommunityTick();
    if (const uint64_t s = Stamp(MainIni()); s != g_mainStamp) {  // edited outside the game
        g_mainStamp = s;
        ApplyWanted();
        if (g_host.running) UpdateInfo();
        g_menuDirty = true;
    }
    for (auto& m : g_mods)
        if (!Fixed(m) && Stamp(m.dir + L"\\config.ini") != m.stamp) {
            ReadSettings(m);
            SettingsChanged(m);
            g_menuDirty = true;
        }
}

static void FrameTick() {  // the game reads messages once a frame, so this comes at most as often
    static ULONGLONG last;
    LARGE_INTEGER now, rate;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&rate);
    const float dt = last ? float(double(now.QuadPart - last) / rate.QuadPart) : 0;
    last = now.QuadPart;
    void *c, *m;
    if (AtTitle()) page::Drag();
    native::CloseLayers();
    if (dt <= 0 || ApiPlayer(&c, &m) || !(AtTitle() || (Dedicated() && ApiWorld()))) return;
    const float step = std::min(dt, 0.25f);
    for (Mod& x : All()) Send(x, UC_FRAME, reinterpret_cast<intptr_t>(&step));
}

static LRESULT CALLBACK hkWndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case kRun: {
            std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(lp));
            (*f)();
            return 0;
        }
        case kStart: {
            g_window = w;
            const bool safe = GetEnvironmentVariableW(L"UNCHAINED_NO_MODS", nullptr, 0) != 0;
            if (safe)
                Log("started without mods");
            else {
                FindMods();
                StartBase();
                ApplyWanted();
            }
            guard::g_hold = 0;
            g_mainStamp = Stamp(MainIni());
            LoadUi();
            UpdateState();
            SetTimer(w, kTimer, 250, nullptr);
            SetTimer(w, kIntroTimer, 15, nullptr);
            SetTimer(w, kFrameTimer, 10, nullptr);
            SetWindowTextW(w, L"NMRiH2: Unchained");
            Log("ready");
            return 0;
        }
        case WM_TIMER:
            if (wp == 0x55c) {
                KillTimer(w, wp);
                g_soon = false;
                page::panel::Tick();
                page::grid::Tick();
                page::pause::Tick();
                return 0;
            }
            if (wp == kFrameTimer) {
                FrameTick();
                return 0;
            }
            if (wp == kTimer) {
                OnTimer();
                return 0;
            }
            if (wp == kIntroTimer) {
                SkipIntro();
                if (AtTitle()) KillTimer(w, kIntroTimer);
                return 0;
            }
            break;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONUP:
        case WM_MOUSEMOVE:
            page::drag::Mouse(msg, wp, lp);
            break;
        case WM_CHAR: {
            bool used = false;
            for (Mod& m : All())
                if (m.enabled && m.loaded && m.event) used |= m.event(UC_CHAR, intptr_t(wp));
            if (used) return 0;
            break;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {        // F10 arrives as WM_SYSKEYDOWN
            static bool taken[256];  // keys kept from the game stay kept while held down
            const bool repeat = lp & (1 << 30);
            const int vk = int(wp & 0xff);
            if (vk == VK_F9 && AtTitle()) {
                if (!repeat) {
                    g_autoHost = false;
                    HostLocal();
                }
                return 0;
            }
            if (!repeat) {
                if (chat::g_gridOwner) {
                    if (vk == VK_ESCAPE || vk == VK_TAB || vk == 'E') CloseGrid(true);
                    taken[vk] = true;
                    return 0;
                }
                taken[vk] = vk == VK_F10;  // F10 would open the window menu
                for (Mod& m : All())
                    if (m.enabled && m.loaded && m.event && m.event(UC_KEY, vk)) {
                        taken[vk] = true;
                        break;
                    }
            } else if (taken[vk])
                for (Mod& m : All()) Send(m, UC_REPEAT, vk);
            if (taken[vk]) return 0;
            break;
        }
    }
    return CallWindowProcW(oWndProc, w, msg, wp, lp);
}

// Without graphics the game has no window. The parts that need one get a window that stays hidden.
static DWORD g_gameThread;
static HHOOK g_pump;

static bool Headless() { return StrStrIW(GetCommandLineW(), L"-nullrhi") != nullptr; }

static LRESULT CALLBACK hkPump(int code, WPARAM wp, LPARAM lp) {
    if (code >= 0 && !oWndProc) {
        WNDCLASSW c{};
        c.lpfnWndProc = hkWndProc;
        c.lpszClassName = L"UnchainedServer";
        c.hInstance = GetModuleHandleW(nullptr);
        oWndProc = DefWindowProcW;
        RegisterClassW(&c);
        const HWND w = CreateWindowW(c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, c.hInstance, nullptr);
        if (w)
            PostMessageW(w, kStart, 0, 0);
        else
            Log("no window for the server (%lu)", GetLastError());
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

static DWORD WINAPI WaitForPump(LPVOID) {
    g_pump = SetWindowsHookExW(WH_GETMESSAGE, hkPump, nullptr, g_gameThread);
    if (!g_pump) Log("cannot reach the game thread (%lu)", GetLastError());
    for (int i = 0; g_pump && !oWndProc && i < 600; ++i, Sleep(200)) PostThreadMessageW(g_gameThread, WM_NULL, 0, 0);
    if (g_pump) UnhookWindowsHookEx(g_pump);
    if (!oWndProc) Log("the game does not answer");
    return 0;
}

static DWORD WINAPI WaitForWindow(LPVOID) {
    for (int i = 0; i < 600; ++i, Sleep(200)) {
        HWND w = nullptr;
        DWORD pid = 0;
        while ((w = FindWindowExW(nullptr, w, L"UnrealWindow", nullptr))) {
            GetWindowThreadProcessId(w, &pid);
            if (pid != GetCurrentProcessId()) continue;
            oWndProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(w, GWLP_WNDPROC));
            if (!oWndProc || !SetWindowLongPtrW(w, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hkWndProc))) {
                Log("could not attach to the game window");
                return 0;
            }
            PostMessageW(w, kStart, 0, 0);  // continue on the game thread
            return 0;
        }
    }
    Log("game window not found");
    return 0;
}

// no guard, no game
static void Close(const wchar_t* why) {
    Log("%s: closing the game", Narrow(why).c_str());
    // loader lock. make windows show the box, ours would hang and then i would cry
    if (!Dedicated()) MessageBoxW(nullptr, why, L"NMRiH2: Unchained", MB_OK | MB_ICONWARNING | MB_SERVICE_NOTIFICATION);
    TerminateProcess(GetCurrentProcess(), 1);
}

static void Install() {
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(Base() + reinterpret_cast<IMAGE_DOS_HEADER*>(Base())->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != off::PeTimestamp || nt->OptionalHeader.SizeOfImage != off::SizeOfImage) {
        Log("game version %08lx, expected %08x", nt->FileHeader.TimeDateStamp, off::PeTimestamp);
        return Close(L"Unsupported game version");
    }
    if (!guard::Install() || !detach::Install()) return Close(L"Cannot protect the online account");
    guard::OpenSave(g_root + L"\\progress");
    if (!StrStrIW(GetCommandLineW(), L"-NoEAC")) {
        Log("not started with -NoEAC: mods are off");
        return;
    }
    const auto &h = off::HintConstruct, &c = off::ControlledCharacterMove;
    if (!HookSlot(h.vtable, h.offset, h.expected, (void*)hkHintConstruct, (void**)&oHintConstruct) ||
        !HookSlot(c.vtable, c.offset, c.expected, (void*)hkMove, (void**)&oMove)) {
        Log("game code is not as expected: mods are off");
        return;
    }
    const auto& s = off::SendChat;  // optional: the console does the same
    if (!HookSlot(s.vtable, s.offset, s.expected, (void*)hkSend, (void**)&oSend))
        Log("game chat unavailable, use the console");
    if (!imports::Replace(Base(), "steam_api64.dll", "SteamAPI_Shutdown", (void*)steam::hkShutdown))
        Log("cannot tell when Steam closes");
    InstallCommunity();
    native::Install();
    reason::Install();
    native::g_alsoClicked = page::Clicked;
    native::g_matchClicked = [](void* b) {
        if (!page::grid::Clicked(b) && !page::pause::Clicked(b)) return false;
        ShowSoon();
        return true;
    };
    g_gameThread = GetCurrentThreadId();
    guard::g_hold = GetTickCount64() + 60000;
    if (HANDLE t = CreateThread(nullptr, 0, Headless() ? WaitForPump : WaitForWindow, nullptr, 0, nullptr))
        CloseHandle(t);
}

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        const bool kept =
            crashes::Keep(reinterpret_cast<char*>(GetModuleHandleW(nullptr)));  // first, whatever else fails
        wchar_t p[MAX_PATH];
        GetModuleFileNameW(self, p, MAX_PATH);  // game\NMRiH2\Binaries\Win64\dsound.dll
        for (int i = 0; i < 4; ++i) PathRemoveFileSpecW(p);
        g_root = std::wstring(p) + L"\\Unchained";
        if (PathIsDirectoryW(g_root.c_str())) {
            DeleteFileW((g_root + L"\\unchained.log").c_str());
            dedicated::Start();
            Log(kept ? "crash reports stay on this PC" : "cannot stop crash reports");
            Install();
        }
    }
    return TRUE;
}
