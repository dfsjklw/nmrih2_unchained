// Reads model textures (bmp, png, jpg) with GDI+.
#pragma once
#include "../../sdk/overlay.h"
#include <map>
#include <memory>
#include <string>
#include "rig.h"

inline rig::Sampler TextureSampler(std::wstring dir) {
    auto cache = std::make_shared<std::map<std::string, std::unique_ptr<Gdiplus::Bitmap>>>();
    auto pixels = std::make_shared<uint64_t>(0);
    return [dir, cache, pixels](const std::string& file, double u, double v, float rgb[3]) {
        auto& b = (*cache)[file];
        if (!b) {
            if (file.find_first_of("\\/:") != file.npos) return false;
            wchar_t w[64]{};
            MultiByteToWideChar(932, 0, file.c_str(), -1, w, 63);
            b = std::make_unique<Gdiplus::Bitmap>((dir + L"\\" + w).c_str());
            *pixels += uint64_t(b->GetWidth()) * b->GetHeight();  // a small file can hold a huge picture
            if (*pixels > 128u << 20) b = std::make_unique<Gdiplus::Bitmap>(1, 1);
        }
        if (b->GetLastStatus() != Gdiplus::Ok || !b->GetWidth()) return false;
        Gdiplus::Color c;
        u -= std::floor(u);
        v -= std::floor(v);
        b->GetPixel(std::min(INT(u * b->GetWidth()), INT(b->GetWidth()) - 1),
                    std::min(INT(v * b->GetHeight()), INT(b->GetHeight()) - 1), &c);
        rgb[0] = c.GetR() / 255.f;
        rgb[1] = c.GetG() / 255.f;
        rgb[2] = c.GetB() / 255.f;
        return true;
    };
}
