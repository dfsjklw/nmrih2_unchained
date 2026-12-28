// The player's Steam account and their Steam Cloud space for this game. C++ mods that keep a save of their own include
// this too, after a steam::Fn that finds a function of steam_api64.dll.
#pragma once
#include "backend.h"

namespace steam {
static void* User() {
    auto f = Fn<void* (*)()>("SteamAPI_SteamUser_v021");
    return f ? f() : nullptr;
}

static uint64_t Id() {
    void* u = User();
    auto f = Fn<uint64_t (*)(void*)>("SteamAPI_ISteamUser_GetSteamID");
    return u && f ? f(u) : 0;
}

static std::string Name() {
    auto g = Fn<void* (*)()>("SteamAPI_SteamFriends_v017");
    auto f = Fn<const char* (*)(void*)>("SteamAPI_ISteamFriends_GetPersonaName");
    void* o = g ? g() : nullptr;
    const char* n = o && f ? f(o) : nullptr;
    const std::string c = net::Clean(n ? n : "", 32);
    return c.empty() ? "Player" : c;
}

// The player's Steam Cloud space for this game. Steam uploads it when the game closes.
namespace cloud {
static constexpr int kMost = 512 * 1024;  // the game has 1 MB, and its own saves are in there too

static void* Storage() {
    auto f = Fn<void* (*)()>("SteamAPI_SteamRemoteStorage_v016");
    return f && Id() ? f() : nullptr;
}

static bool Is(void* s, const char* question) {
    auto f = Fn<bool (*)(void*)>(question);
    return f && f(s);
}

static backend::Backend::Cloud Read(const char* file, std::string& text) {
    using Cloud = backend::Backend::Cloud;
    void* const s = Storage();
    if (!s) return Cloud::Wait;
    auto exists = Fn<bool (*)(void*, const char*)>("SteamAPI_ISteamRemoteStorage_FileExists");
    auto size = Fn<int (*)(void*, const char*)>("SteamAPI_ISteamRemoteStorage_GetFileSize");
    auto read = Fn<int (*)(void*, const char*, void*, int)>("SteamAPI_ISteamRemoteStorage_FileRead");
    if (!exists || !size || !read || !Is(s, "SteamAPI_ISteamRemoteStorage_IsCloudEnabledForAccount") ||
        !Is(s, "SteamAPI_ISteamRemoteStorage_IsCloudEnabledForApp"))
        return Cloud::Off;
    if (!exists(s, file)) return Cloud::Empty;
    const int n = size(s, file);
    if (n <= 0 || n > kMost) return Cloud::Off;
    text.resize(size_t(n));
    return read(s, file, text.data(), n) == n ? Cloud::Full : Cloud::Off;
}

static bool Write(const char* file, const std::string& text) {
    void* const s = Storage();
    auto write = Fn<bool (*)(void*, const char*, const void*, int)>("SteamAPI_ISteamRemoteStorage_FileWrite");
    return s && write && text.size() <= size_t(kMost) && write(s, file, text.data(), int(text.size()));
}
}  // namespace cloud
}  // namespace steam
