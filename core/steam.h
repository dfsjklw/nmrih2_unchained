// Steam: who a player is, and that they own the game.
#pragma once

static bool Headless();

namespace steam {
void SteamAnswer(uint64_t id, int response);

// What Steam said last about each player's ticket. It takes a moment to answer.
static std::mutex g_said;
static std::map<uint64_t, int> g_answers;

static std::optional<int> Said(uint64_t id) {
    std::lock_guard l(g_said);
    const auto i = g_answers.find(id);
    return i == g_answers.end() ? std::nullopt : std::optional(i->second);
}

struct Result {
    uint64_t id;
    int response;
    uint64_t owner;
};

struct Callback {  // layout of Steam's CCallbackBase

    virtual void Run(void* p) {
        const Result r = *static_cast<Result*>(p);
        {
            constexpr int kCancelled = 6;  // an earlier ticket of somebody who comes back
            std::lock_guard l(g_said);
            if (r.response != kCancelled || !g_answers.count(r.id)) g_answers[r.id] = r.response;
        }
        OnGameThread([r] { SteamAnswer(r.id, r.response); });
    }

    virtual void Run(void* p, bool, uint64_t) { Run(p); }

    virtual int Size() { return sizeof(Result); }

    uint8_t flags = 0;
    int id = 0;
};
#ifdef UNCHAINED_TEST
static std::map<std::string, void*> g_fake;

template <class F>
static F Fn(const char* n) {
    const auto i = g_fake.find(n);
    return i == g_fake.end() ? nullptr : reinterpret_cast<F>(i->second);
}
#else
template <class F>
static F Fn(const char* n) {
    if (p2p::g_off) return nullptr;
    static HMODULE m;
    if (!m) m = GetModuleHandleW(L"steam_api64.dll");
    return m ? reinterpret_cast<F>(GetProcAddress(m, n)) : nullptr;
}
#endif
}  // namespace steam

#include "cloud.h"

namespace steam {
static std::string Ticket(uint32_t& handle) {
    uint8_t b[1024];
    uint32_t n = 0;
    void* u = User();
    auto f = Fn<uint32_t (*)(void*, void*, int, uint32_t*, const void*)>("SteamAPI_ISteamUser_GetAuthSessionTicket");
    handle = u && f ? f(u, b, sizeof b, &n, nullptr) : 0;
    return handle && n <= sizeof b ? net::Hex(b, n) : "";
}

static void WINAPI hkShutdown();

static void Cancel(uint32_t handle) {
    void* u = User();
    auto f = Fn<void (*)(void*, uint32_t)>("SteamAPI_ISteamUser_CancelAuthTicket");
    if (u && f && handle) f(u, handle);
}

static void End(uint64_t id) {
    void* u = User();
    auto f = Fn<void (*)(void*, uint64_t)>("SteamAPI_ISteamUser_EndAuthSession");
    if (u && f && id) f(u, id);
}

// Asks Steam whether the ticket is good and its owner has the game. Blocks until it says so.
static bool Begin(const std::string& hex, uint64_t id, const std::function<bool()>& stop) {
    static Callback cb;
    static bool registered;
    if (!registered)
        if (auto r = Fn<void (*)(Callback*, int)>("SteamAPI_RegisterCallback")) {
            r(&cb, 143);
            registered = true;
        }
    std::vector<uint8_t> t;
    void* u = User();
    auto f = Fn<int (*)(void*, const void*, int, uint64_t)>("SteamAPI_ISteamUser_BeginAuthSession");
    if (!registered || !u || !f || !net::Unhex(hex, t) || t.empty()) return false;
    const auto before = Said(id);
    {
        std::lock_guard l(g_said);
        g_answers.erase(id);
    }
    int r = f(u, t.data(), int(t.size()), id);
    if (r == 2) {
        End(id);
        r = f(u, t.data(), int(t.size()), id);
    }
    if (r) {  // a bad ticket says nothing about whoever has this ID here already
        std::lock_guard l(g_said);
        if (before) g_answers.try_emplace(id, *before);
        return false;
    }
    const ULONGLONG until = GetTickCount64() + 10000;
    std::optional<int> said;
    while (!(said = Said(id)) && GetTickCount64() < until && !stop()) Sleep(20);
    if (said == 0) return true;
    End(id);
    if (before) {
        std::lock_guard l(g_said);
        g_answers[id] = *before;
    }
    return false;
}
}  // namespace steam
