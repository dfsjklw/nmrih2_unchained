// Installs and removes mods from the in-game screen: those the player picks. What servers send (share.h)
// stays separate and consists of scripts and assets. Only the player installs a native mod.
#pragma once
#include <filesystem>
#include <fstream>
#include <regex>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#pragma comment(lib, "shell32.lib")

namespace addon {
namespace fs = std::filesystem;

static bool BuiltIn(const std::wstring& id) { return id == L"progression"; }

static std::wstring Hash(const fs::path& file) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return {};
    std::string b((std::istreambuf_iterator<char>(f)), {});
    uint8_t h[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(b.data()), ULONG(b.size()), h, 32))
        return {};
    std::wstring r;
    for (uint8_t c : h) {
        r += L"0123456789abcdef"[c >> 4];
        r += L"0123456789abcdef"[c & 15];
    }
    return r;
}

// A mod is scripts and assets that our own loaders read; a native one has a mod.dll next to its mod.ini. No other
// programs. Paks go in paks\ and need the same permission, since they can carry the game's own kind of code.
static bool IsDll(const std::string& name) {
    return name == "mod.dll" || (std::count(name.begin(), name.end(), '/') == 1 && name.ends_with("/mod.dll"));
}

static bool IsPak(std::string name) {
    for (char& c : name) c = char(tolower(uint8_t(c)));
    const size_t file = name.rfind('/');
    if (file == name.npos || (name.substr(0, file) != "paks" && !name.substr(0, file).ends_with("/paks")) ||
        std::count(name.begin(), name.end(), '/') > 2)
        return false;
    return name.ends_with(".pak") || name.ends_with(".utoc") || name.ends_with(".ucas");
}

// The kinds of files a download may have. This is a security rule, so it stays one fixed list that no mod can extend,
// although only certain mods read some of these.
static bool Safe(const std::string& name) {
    const std::string file = name.substr(name.rfind('/') + 1);
    if (file.empty() || file == "LICENSE" || file == "README") return true;
    const size_t dot = file.rfind('.');
    std::string e = dot == std::string::npos ? "" : file.substr(dot);
    for (char& c : e) c = char(tolower(uint8_t(c)));
    for (auto* ok : {".ini", ".luau", ".txt", ".md",  ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".wav", ".mp3", ".ogg",
                     ".pmd", ".spa",  ".sph", ".bsp", ".nmo", ".vtf", ".vmt",  ".mdl", ".vvd", ".vtx", ".phy"})
        if (e == ok) return true;
    return false;
}

// Reads the zip's table of contents. Empty when it can be a mod, otherwise the reason it fails.
static std::wstring Inspect(const fs::path& zip, bool* native = nullptr, bool* pak = nullptr) {
    std::ifstream f(zip, std::ios::binary);
    f.seekg(0, std::ios::end);
    const int64_t size = f.tellg();
    if (!f || size < 22) return L"Not a zip";
    auto u16 = [](const std::string& b, size_t o) {
        return uint32_t(uint8_t(b[o])) | uint32_t(uint8_t(b[o + 1])) << 8;
    };
    auto u32 = [&](const std::string& b, size_t o) { return u16(b, o) | u16(b, o + 2) << 16; };
    std::string tail(size_t(std::min<int64_t>(size, 66000)), 0);
    f.seekg(size - int64_t(tail.size()));
    f.read(tail.data(), std::streamsize(tail.size()));
    char first[4]{};
    f.seekg(0);
    f.read(first, 4);
    if (memcmp(first, "PK\3\4", 4)) return L"Not a zip";  // what unpacks it would see another kind of archive
    const size_t e = tail.rfind("PK\5\6");
    if (e == std::string::npos || e + 22 > tail.size()) return L"Not a zip";
    const uint32_t count = u16(tail, e + 10), bytes = u32(tail, e + 12), at = u32(tail, e + 16);
    if (count > 5000 || bytes > 8 << 20 || int64_t(at) + bytes > size) return L"Too large";
    std::string dir(bytes, 0);
    f.seekg(at);
    f.read(dir.data(), bytes);
    if (!f) return L"Damaged zip";
    uint64_t total = 0;
    bool ini = false;
    for (size_t o = 0, i = 0; i < count; ++i) {
        if (o + 46 > dir.size() || dir.compare(o, 4, "PK\1\2")) return L"Damaged zip";
        const size_t n = u16(dir, o + 28);
        if (o + 46 + n > dir.size()) return L"Damaged zip";
        std::string name = dir.substr(o + 46, n);
        total += u32(dir, o + 24);
        o += 46 + n + u16(dir, o + 30) + u16(dir, o + 32);
        std::replace(name.begin(), name.end(), '\\', '/');
        if (name.empty() || name[0] == '/' || name.find(':') != std::string::npos ||
            ("/" + name + "/").find("/../") != std::string::npos)
            return L"Unsafe zip";
        if (!Safe(name) && !IsDll(name) && !IsPak(name))
            return L"Blocked file: " + share::FromUtf8(net::Clean(name.substr(name.rfind('/') + 1), 60)).wstring();
        if (native) *native |= IsDll(name);
        if (pak) *pak |= IsPak(name);
        const size_t s = name.find('/');
        ini |= name == "mod.ini" || (s != std::string::npos && name.substr(s) == "/mod.ini");
    }
    return total > 1ull << 30 ? L"Too large" : ini ? L"" : L"Not a mod";
}

static bool Native(const fs::path& zip) {
    bool n = false;
    Inspect(zip, &n);
    return n;
}

static bool Paks(const fs::path& zip) {
    bool n = false, p = false;
    Inspect(zip, &n, &p);
    return p;
}

// windows' own file window. needs a thread to itself, comes back empty if they change their mind
static fs::path Browse(HWND over) {
    using Microsoft::WRL::ComPtr;
    fs::path r;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return r;
    {
        ComPtr<IFileOpenDialog> d;
        ComPtr<IShellItem> at;
        FILEOPENDIALOGOPTIONS o = 0;
        const COMDLG_FILTERSPEC zips{L"Mods (*.zip)", L"*.zip"};
        static const GUID ours{0x6f0d5a52, 0x3c1e, 0x4b7a, {0x9d, 0x21, 0x5e, 0x88, 0x0c, 0x47, 0xb3, 0x16}};
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
            d->SetClientGuid(ours);  // so windows remembers the last folder
            d->SetFileTypes(1, &zips);
            d->SetTitle(L"Add mod");
            d->GetOptions(&o);
            d->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR);
            if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_Downloads, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&at))))
                d->SetDefaultFolder(at.Get());
            PWSTR p = nullptr;
            if (SUCCEEDED(d->Show(over)) && SUCCEEDED(d->GetResult(&at)) &&
                SUCCEEDED(at->GetDisplayName(SIGDN_FILESYSPATH, &p)))
                r = p;
            CoTaskMemFree(p);
        }
    }
    CoUninitialize();
    return r;
}

static fs::path (*g_browse)(HWND) = Browse;

static uint64_t Bytes(const fs::path& dir) {
    uint64_t n = 0;
    std::error_code e, x;
    for (fs::recursive_directory_iterator i(dir, e), end; !e && i != end; i.increment(e))
        if (i->is_regular_file(x)) n += i->file_size(x);
    return n;
}

constexpr uint64_t kMostUnpacked = 1ull << 30;

static bool Tar(std::wstring cmd,
                const fs::path& tmp) {  // Windows' own, which also refuses paths that lead out of the folder
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    const std::wstring exe = std::wstring(sys) + L"\\tar.exe";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, tmp.c_str(), &si,
                        &pi))
        return false;
    DWORD code = 1;
    const ULONGLONG until = GetTickCount64() + 120000;
    DWORD state;
    while ((state = WaitForSingleObject(pi.hProcess, 500)) == WAIT_TIMEOUT && GetTickCount64() < until &&
           (!fs::exists(tmp / L"x") || Bytes(tmp / L"x") <= kMostUnpacked)) {}
    if (state == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &code);
    else
        TerminateProcess(pi.hProcess, 1), WaitForSingleObject(pi.hProcess, 5000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

// the game won't let go of a pak, not even for a rename
static bool InUse(const fs::path& dir) {
    std::error_code e;
    for (fs::directory_iterator i(dir, e), end; !e && i != end; i.increment(e)) {
        const HANDLE h = CreateFileW(i->path().c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return true;
        CloseHandle(h);
    }
    return false;
}

// Windows refuses to overwrite a file in use but lets us rename it.
static void Put(const fs::path& from, const fs::path& to) {
    fs::create_directories(to.parent_path());
    if (fs::exists(to)) {
        std::error_code e;
        fs::remove(to, e);
        if (e) fs::rename(to, to.wstring() + L"." + std::to_wstring(GetTickCount64()) + L".old");
    }
    fs::copy_file(from, to);
}

// Runs on its own thread. Returns why it failed; sets id on success.
static std::wstring Install(const std::wstring& root, const fs::path& zip, std::wstring& id) {
    const fs::path tmp =
        fs::path(root) / (L"tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    std::wstring why;
    try {
        fs::create_directories(tmp / L"x");
        fs::copy_file(zip, tmp / L"mod.zip");
        why = Inspect(tmp / L"mod.zip");  // the copy, so it cannot change after the check
        if (why.empty() && !Tar(L"tar -xf mod.zip -C x", tmp)) why = L"Damaged zip";
        if (why.empty() && Bytes(tmp / L"x") > kMostUnpacked) why = L"Too large";
        fs::path from;
        if (why.empty()) {
            if (fs::exists(tmp / L"x" / L"mod.ini"))
                from = tmp / L"x";
            else
                for (auto& d : fs::directory_iterator(tmp / L"x"))
                    if (from.empty() && fs::exists(d.path() / L"mod.ini")) from = d.path();
            if (from.empty()) why = L"Not a mod";
        }
        if (why.empty())
            for (auto& f : fs::recursive_directory_iterator(from))
                if (GetFileAttributesW(f.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
                    why = L"Unsafe zip";
                else if (std::error_code x; f.is_regular_file(x)) {  // the zip's list can leave something out
                    const std::string n = share::ToUtf8(f.path().lexically_relative(from));
                    if (!Safe(n) && !IsDll(n) && (!IsPak(n) || std::count(n.begin(), n.end(), '/') > 1)) why = L"Blocked file: " + f.path().filename().wstring();
                }
        if (why.empty()) {
            const std::wstring ini = (from / L"mod.ini").wstring(), name = Ini(ini, L"Mod", L"Id");
            bool stray = Ini(ini, L"Mod", L"Native").empty() != !fs::exists(from / L"mod.dll");
            for (auto& f : fs::recursive_directory_iterator(from))
                stray |= !_wcsicmp(f.path().extension().c_str(), L".dll") && f.path() != from / L"mod.dll";
            if (stray)
                why = L"Blocked file: mod.dll";
            else if (!std::regex_match(name, std::wregex(L"[a-z0-9][a-z0-9_-]{0,40}")))
                why = L"Invalid mod ID";
            else if (BuiltIn(name))
                why = L"Built-in mod ID";
            else if (InUse(fs::path(root) / L"mods" / name / L"paks"))
                why = L"In use. Switch it off and restart";
            else {
                const fs::path to = fs::path(root) / L"mods" / name;
                std::error_code old;
                fs::remove_all(to / L"paks", old);  // whatever we find in there gets mounted
                for (auto& f : fs::recursive_directory_iterator(from))
                    if (f.is_regular_file()) {
                        const auto rel = fs::relative(f.path(), from);
                        if (!_wcsicmp(rel.c_str(), L"config.ini") && fs::exists(to / rel)) continue;
                        Put(f.path(), to / rel);
                    }
                id = name;
            }
        }
    } catch (const std::exception&) {
        why = L"Could not write files";
        id.clear();
    }
    std::error_code e;
    fs::remove_all(tmp, e);
    return why;
}

static bool Recycle(const std::wstring& dir) {
    std::wstring from = dir;
    from.push_back(0);
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return !SHFileOperationW(&op) && !fs::exists(dir);
}
}  // namespace addon
