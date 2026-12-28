// Replaces functions the game takes from other DLLs, found by name, so this works in any version of the game.
#pragma once
#include <windows.h>
#include <shlwapi.h>
#include <atomic>
#include <string>

namespace imports {
static bool Put(void** slot, void* fn) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, fn);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

static bool Replace(char* base, const char* dll, const char* name, void* fn) {
    const auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    bool done = false;
    auto walk = [&](DWORD names, DWORD slots) {
        auto* n = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + names);
        auto* s = reinterpret_cast<void**>(base + slots);
        for (; n->u1.AddressOfData; ++n, ++s)
            if (!IMAGE_SNAP_BY_ORDINAL64(n->u1.Ordinal) &&
                !strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + n->u1.AddressOfData)->Name, name))
                done |= Put(s, fn);
    };
    const auto &i = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT],
               &d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    if (i.VirtualAddress)
        for (auto* m = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + i.VirtualAddress); m->Name; ++m)
            if (!_stricmp(base + m->Name, dll) && m->OriginalFirstThunk) walk(m->OriginalFirstThunk, m->FirstThunk);
    if (d.VirtualAddress)
        for (auto* m = reinterpret_cast<IMAGE_DELAYLOAD_DESCRIPTOR*>(base + d.VirtualAddress); m->DllNameRVA; ++m)
            if (!_stricmp(base + m->DllNameRVA, dll))
                walk(m->ImportNameTableRVA,
                     m->ImportAddressTableRVA);  // the game looks those up on first use; ours is there already
    return done;
}
}  // namespace imports

// Crashes of the modded game are our business. The game starts Unreal's CrashReportClient.exe, which sends to Torn
// Banner's account at BugSplat, so we stop that program from running. The game still says that it crashed, and writes
// its own notes to game\UserData\Saved\Crashes.
namespace crashes {
static std::atomic<int> g_kept{0};
static decltype(&CreateProcessW) oCreateProcess;

static bool Reporter(const wchar_t* app, const wchar_t* cmd) {
    for (const wchar_t* t : {app, cmd})
        if (t && (StrStrIW(t, L"CrashReport") || StrStrIW(t, L"bugsplat"))) return true;
    return false;
}

static BOOL WINAPI hkCreateProcess(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES p, LPSECURITY_ATTRIBUTES t,
                                   BOOL inherit, DWORD flags, LPVOID env, LPCWSTR dir, LPSTARTUPINFOW si,
                                   LPPROCESS_INFORMATION pi) {
    if (Reporter(app, cmd)) {
        ++g_kept;
        if (pi) *pi = {};
        SetLastError(ERROR_ACCESS_DISABLED_BY_POLICY);
        return FALSE;
    }  // the game may be in ruins here, so touch nothing else
    return oCreateProcess(app, cmd, p, t, inherit, flags, env, dir, si, pi);
}

static bool Keep(char* base) {
    oCreateProcess = reinterpret_cast<decltype(&CreateProcessW)>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateProcessW"));
    return oCreateProcess && imports::Replace(base, "KERNEL32.dll", "CreateProcessW", (void*)hkCreateProcess);
}
}  // namespace crashes
