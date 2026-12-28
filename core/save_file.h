// Files the player must keep. We write the new one whole beside the old one and then swap them, so a crash or a full
// disk leaves one of the two. The last few versions stay.
#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <windows.h>

namespace disk {
namespace fs = std::filesystem;

inline bool Load(const fs::path& file, std::string& text) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    text.assign((std::istreambuf_iterator<char>(f)), {});
    return !text.empty();
}

inline bool Save(const fs::path& file, const std::string& text, int keep = 5) {
    std::error_code e;
    fs::create_directories(file.parent_path(), e);
    const fs::path fresh = file.wstring() + L".new";
    const HANDLE h = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok =
        WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) {
        fs::remove(fresh, e);
        return false;
    }
    std::string old;
    if (Load(file, old) && old != text) {
        for (int i = keep - 1; i > 0; --i)
            MoveFileExW((file.wstring() + L"." + std::to_wstring(i)).c_str(),
                        (file.wstring() + L"." + std::to_wstring(i + 1)).c_str(), MOVEFILE_REPLACE_EXISTING);
        CopyFileW(file.c_str(), (file.wstring() + L".1").c_str(), FALSE);
    }
    return MoveFileExW(fresh.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}
}  // namespace disk
