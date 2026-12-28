// EXPORT on the mods tab: writes one of your mods as a zip in Downloads, ready to share, without your settings and
// saves.
#pragma once

namespace addon {
struct Exported {
    std::wstring why, file;
    std::vector<std::wstring> left;
};  // left: files that mods cannot have

// Runs on a thread of its own.
static Exported Export(const std::wstring& root, const std::wstring& dir, const std::wstring& id,
                       const std::wstring& name, const std::wstring& version, bool native) {
    Exported r;
    auto fail = [&](const wchar_t* why) {
        r.why = why;
        return r;
    };
    const std::wstring own = Ini(dir + L"\\mod.ini", L"Mod", L"Id");
    if (!needs::GoodId(id) || BuiltIn(id)) return fail(L"Invalid mod ID");
    if (own != id) return fail(L"Folder and Id differ");
    if (name.empty() || Ini(dir + L"\\mod.ini", L"Mod", L"Name").empty()) return fail(L"No name");
    if (!needs::GoodVersion(version)) return fail(L"Invalid version");
    if (g_downloads.empty()) {
        PWSTR p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &p))) g_downloads = p;
        CoTaskMemFree(p);
    }
    if (g_downloads.empty()) return fail(L"No Downloads folder");
    const fs::path tmp =
        fs::path(root) / (L"tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    try {
        fs::create_directories(tmp / id);
        uint64_t total = 0;
        for (fs::recursive_directory_iterator i(dir), end; i != end; ++i) {
            const auto rel = i->path().lexically_relative(dir);
            if (GetFileAttributesW(i->path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) {
                i.disable_recursion_pending();
                r.left.push_back(rel.wstring());
                continue;
            }
            if (!i->is_regular_file()) continue;
            const std::string path = share::ToUtf8(rel), low = share::Lower(path);
            if (low == "config.ini" || low.starts_with("data/")) continue;
            if (!share::GoodPath(path) && !(native && low == "mod.dll") && !IsPak(path)) {
                r.left.push_back(rel.wstring());
                continue;
            }
            if ((total += i->file_size()) > share::kMostBytes) {
                r.why = L"Too large";
                break;
            }
            fs::create_directories((tmp / id / rel).parent_path());
            fs::copy_file(i->path(), tmp / id / rel);
        }
        if (r.why.empty() && !Tar(L"tar -a --options zip:hdrcharset=UTF-8 -cf mod.zip " + id, tmp))
            r.why = L"Could not write files";
        if (r.why.empty()) r.why = Inspect(tmp / L"mod.zip");
        if (r.why.empty()) {
            fs::path to;
            for (int n = 1; n == 1 || fs::exists(to); ++n)
                to = fs::path(g_downloads) /
                     (id + L"_" + version + (n > 1 ? L" (" + std::to_wstring(n) + L")" : L"") + L".zip");
            fs::copy_file(tmp / L"mod.zip", to);
            r.file = to.wstring();
        }
    } catch (const std::exception&) {
        r.why = L"Could not write files";
    }
    std::error_code e;
    fs::remove_all(tmp, e);
    return r;
}
}  // namespace addon
