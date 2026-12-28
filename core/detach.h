// The game runs on its own. It and the libraries it brings look servers up by name, so we answer that: this PC and
// plain addresses exist, nothing else does. Steam's library is not among them.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <winhttp.h>
#include <algorithm>
#include <mutex>
#include <set>
#include <string>

namespace detach {
static decltype(&::getaddrinfo) oLookup;
static std::mutex g_lock;
static std::set<std::string> g_refused;

static bool Here(const char* name) {
    in_addr four;
    in6_addr six;
    if (!name || !*name || inet_pton(AF_INET, name, &four) == 1 || inet_pton(AF_INET6, name, &six) == 1) return true;
    char own[256]{};
    return !_stricmp(name, "localhost") || (!gethostname(own, sizeof own - 1) && !_stricmp(name, own));
}

static bool Refuse(const std::string& name) {
    if (Here(name.c_str())) return false;
    std::lock_guard l(g_lock);
    if (g_refused.size() < 64 && g_refused.insert(name).second) Log("not contacted: %.200s", name.c_str());
    return true;
}

static int WSAAPI Lookup(const char* name, const char* service, const addrinfo* hints, addrinfo** found) {
    if (!name || !Refuse(name)) return oLookup(name, service, hints, found);
    if (found) *found = nullptr;
    WSASetLastError(WSAHOST_NOT_FOUND);
    return WSAHOST_NOT_FOUND;
}

static decltype(&::GetAddrInfoExW) oLookupEx;

static int WSAAPI LookupEx(PCWSTR name, PCWSTR service, DWORD space, LPGUID id, const ADDRINFOEXW* hints,
                           PADDRINFOEXW* found, timeval* timeout, LPOVERLAPPED later,
                           LPLOOKUPSERVICE_COMPLETION_ROUTINE done, LPHANDLE handle) {
    if (!name || !Refuse(Narrow(name)))
        return oLookupEx(name, service, space, id, hints, found, timeout, later, done, handle);
    if (found) *found = nullptr;
    WSASetLastError(WSAHOST_NOT_FOUND);
    return WSAHOST_NOT_FOUND;
}

static decltype(&::WinHttpConnect) oConnect;

static HINTERNET WINAPI Connect(HINTERNET session, LPCWSTR name, INTERNET_PORT port, DWORD zero) {
    if (!name || !Refuse(Narrow(name))) return oConnect(session, name, port, zero);
    SetLastError(ERROR_WINHTTP_NAME_NOT_RESOLVED);
    return nullptr;
}

struct Text {
    USHORT size, most;
    const wchar_t* text;
};

struct Loaded {
    ULONG flags;
    const Text *file, *name;
    void* base;
};

static bool Take(void* module) {
    const auto base = static_cast<char*>(module);
    imports::Replace(base, "WS2_32.dll", "GetAddrInfoExW", (void*)LookupEx);
    imports::Replace(base, "WINHTTP.dll", "WinHttpConnect", (void*)Connect);
    return imports::Replace(base, "WS2_32.dll", "getaddrinfo", (void*)Lookup);
}

// Epic's library, and PlayFab's for voices. They may come later, when the game asks for them.
static constexpr const wchar_t* kTheirs[]{L"EOSSDK-Win64-Shipping.dll", L"PartyWin.dll"};

static void CALLBACK OnLibrary(ULONG why, const Loaded* what, void*) {
    if (why != 1 || !what->name) return;
    const std::wstring name(what->name->text, what->name->size / sizeof(wchar_t));
    for (auto* t : kTheirs)
        if (!_wcsicmp(name.c_str(), t)) Take(what->base);
}

static bool Install() {
    const HMODULE sockets = GetModuleHandleW(L"ws2_32.dll"), http = LoadLibraryW(L"winhttp.dll");
    oLookup = reinterpret_cast<decltype(oLookup)>(GetProcAddress(sockets, "getaddrinfo"));
    oLookupEx = reinterpret_cast<decltype(oLookupEx)>(GetProcAddress(sockets, "GetAddrInfoExW"));
    oConnect = reinterpret_cast<decltype(oConnect)>(GetProcAddress(http, "WinHttpConnect"));
    using Register = LONG(NTAPI*)(ULONG, void(CALLBACK*)(ULONG, const Loaded*, void*), void*, void**);
    static void* cookie;
    auto r = reinterpret_cast<Register>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification"));
    if (!oLookup || !oLookupEx || !oConnect || !Take(Base()) || !r || r(0, OnLibrary, nullptr, &cookie) < 0)
        return false;
    for (auto* t : kTheirs)
        if (HMODULE m = GetModuleHandleW(t); m && !Take(m)) return false;
    return true;
}
}  // namespace detach
