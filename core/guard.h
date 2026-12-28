// Keeps the game off the publisher's service. We answer everything it would ask there from the local save on this PC
// (backend.h). If that fails, the question goes to a closed port. Crash reports always go to a closed port.
#pragma once

namespace guard {
#ifndef UNCHAINED_CLOUD_FILE
#define UNCHAINED_CLOUD_FILE "unchained_responders.json"
#endif
static backend::Backend g_save;
static void* g_keeper;                 // the mod that answers for the player's responders
static std::atomic<ULONGLONG> g_hold;  // until then the game's first question waits for the mods to load
static std::atomic<bool> g_asked;      // the game has answers now, and keeps them until it closes
static local::Service* g_local;
static int g_arriving = -1;  // game thread: whose login the game is busy with, 0 for the host
using SetUrlFn = void (*)(void*, const FString*);
static SetUrlFn oSetUrl;

static void SetUrl(void* request, std::wstring url) {
    const FString f{url.data(), int(url.size()) + 1, int(url.size()) + 1};
    oSetUrl(request, &f);
}

static void hkSetUrl(void* request, const FString* url) {  // any thread
    const std::wstring u = url && url->data && url->num > 1
                               ? std::wstring(url->data, size_t(std::min(url->num - 1, 4096)))
                               : std::wstring();
    std::wstring host = u.substr(0, u.find_first_of(L"/?#", std::min(u.find(L"://"), u.size()) + 3));
    for (auto& c : host) c = towlower(c);
    const auto has = [&](const wchar_t* name) { return host.find(name) != std::wstring::npos; };
    const bool publisher = has(L"tbsgameservices.io") || has(L"playfab"), crashReport = has(L"bugsplat.com");
    if (!publisher && !crashReport) return oSetUrl(request, url);
    if (publisher && g_local)
        if (std::string here = g_local->Url(Utf8(u)); !here.empty()) {
            if (g_arriving >= 0 && host.find(L"playfab") == std::wstring::npos)
                here +=
                    (here.find('?') == std::string::npos ? "?" : "&") + backend::kGuest + std::to_string(g_arriving);
            return SetUrl(request, Wide(here));
        }
    const std::wstring path = u.substr(0, u.find_first_of(L"?#"));
    Log("not sent: %s", Narrow(path.substr(path.rfind(L'/') + 1)).c_str());
    SetUrl(request, L"http://127.0.0.1:9/");
}

static void OpenSave(const std::wstring& folder) {
    g_save.folder = folder;
    g_save.log = [](const std::string& s) { Log("%s", s.c_str()); };
    g_save.steam = steam::Id;
    g_save.name = steam::Name;
    if (!Headless() && GetPrivateProfileIntW(L"Responders", L"SteamCloud", 1, MainIni().c_str())) {
        g_save.download = [](std::string& t) { return steam::cloud::Read(UNCHAINED_CLOUD_FILE, t); };
        g_save.upload = [](const std::string& t) { return steam::cloud::Write(UNCHAINED_CLOUD_FILE, t); };
    }
    if (!g_save.Open()) return;
    static local::Service service;
    service.answer = [](const local::Request& q) {
        while (GetTickCount64() < g_hold) Sleep(20);
        g_asked = true;
        return g_save.Answer(q);
    };
    if (service.Start()) g_local = &service;
    Log(g_local ? "progress: kept on this PC" : "progress: cannot start");
}

static bool Keep(void* mod, const char* (*answer)(const char*, const char*)) {
    if (g_asked) return false;
    if (!answer && g_keeper == mod) {  // it cannot after all
        g_save.other = nullptr;
        g_keeper = nullptr;
    }
    if (g_keeper || !answer) return false;
    g_save.other = [answer](const std::string& call, const std::string& question, std::string& out) {
        const char* t = answer(call.c_str(), question.c_str());
        if (t) out = t;
        return t != nullptr;
    };
    g_keeper = mod;
    return true;
}

static bool Install() {
    const auto& s = off::SetRequestUrl;
    return HookSlot(s.vtable, s.offset, s.expected, (void*)hkSetUrl, (void**)&oSetUrl);
}
}  // namespace guard
