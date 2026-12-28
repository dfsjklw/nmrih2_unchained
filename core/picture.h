// Pictures of mods, cut to size for the game to show: the small one in the list and the large one beside the name.
#pragma once
#include <windows.h>
#include <objidl.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <gdiplus.h>

namespace picture {
using namespace Gdiplus;

// Runs draw on a new picture and saves it as a png.
// shade: how much of the picture shows at a place, both from 0 to 1.
inline bool Save(const std::wstring& to, int width, int height, const std::function<bool(Graphics&)>& draw,
                 const std::function<float(float, float)>& shade = nullptr) {
    GdiplusStartupInput in;
    ULONG_PTR token;
    if (GdiplusStartup(&token, &in, nullptr) != Ok) return false;
    bool ok = false;
    {
        Bitmap b(width, height, PixelFormat32bppARGB);
        {
            Graphics g(&b);
            g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            ok = draw(g);
        }
        BitmapData d;
        const Rect all(0, 0, width, height);
        if (ok && shade &&
            (ok = b.LockBits(&all, ImageLockModeRead | ImageLockModeWrite, PixelFormat32bppARGB, &d) == Ok)) {
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    BYTE& a = (static_cast<BYTE*>(d.Scan0) + ptrdiff_t(y) * d.Stride)[x * 4 + 3];
                    a = BYTE(a * std::clamp(shade((x + 0.5f) / width, (y + 0.5f) / height), 0.f, 1.f));
                }
            b.UnlockBits(&d);
        }
        CLSID png;
        ok = ok && SUCCEEDED(CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png)) &&
             b.Save(to.c_str(), &png) == Ok;
    }
    GdiplusShutdown(token);
    return ok;
}

// The middle of a picture file, as large as fits. False for other
// files and for oversized pictures.
inline bool Fit(Graphics& g, const std::wstring& file, int width, int height) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a) || a.nFileSizeHigh || a.nFileSizeLow > 8u << 20)
        return false;
    Bitmap full(file.c_str());
    const UINT w = full.GetWidth(), h = full.GetHeight();
    if (full.GetLastStatus() != Ok || !w || !h || w > 4096 || h > 4096) return false;
    const float k = std::min(float(w) / width, float(h) / height), cw = width * k, ch = height * k;
    ImageAttributes edge;
    edge.SetWrapMode(WrapModeTileFlipXY);
    return g.DrawImage(&full, RectF(0, 0, float(width), float(height)), (w - cw) / 2, (h - ch) / 2, cw, ch, UnitPixel,
                       &edge) == Ok;
}

inline float Noise(float x, float y, int seed) {
    const auto at = [&](int i, int j) {
        uint32_t h = uint32_t(i) * 374761393u + uint32_t(j) * 668265263u + uint32_t(seed) * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return float((h ^ (h >> 16)) & 0xffff) / 65535.f;
    };
    const int i = int(std::floor(x)), j = int(std::floor(y));
    float u = x - i, w = y - j;
    u = u * u * (3 - 2 * u);
    w = w * w * (3 - 2 * w);
    const float a = at(i, j), b = at(i + 1, j), c = at(i, j + 1), d = at(i + 1, j + 1);
    return a + (b - a) * u + (c - a) * w + (a - b - c + d) * u * w;
}

// For mods without a picture: a letter on scuffed dark red, like the game's buttons.
inline bool Letter(Graphics& g, wchar_t letter, int size) {
    constexpr int n = 46;
    Bitmap plate(n, n, PixelFormat32bppARGB);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float dirt = Noise(x / 70.f, y / 40.f, 21) * 0.5f + Noise(x / 22.f, y / 14.f, 22) * 0.3f +
                               Noise(x / 5.f, y / 4.f, 23) * 0.2f,
                        k = 1 - 0.5f * std::clamp((dirt - 0.32f) * 1.9f, 0.f, 1.f);
            plate.SetPixel(x, y, Color(BYTE(70 * k), BYTE(14 * k), BYTE(17 * k)));
        }
    const RectF all(0, 0, float(size), float(size));
    ImageAttributes edge;
    edge.SetWrapMode(WrapModeTileFlipXY);
    g.DrawImage(&plate, all, 0, 0, n, n, UnitPixel, &edge);
    const Font font(L"Courier New", size * 0.57f, FontStyleBold, UnitPixel);
    StringFormat middle;
    middle.SetAlignment(StringAlignmentCenter);
    middle.SetLineAlignment(StringAlignmentCenter);
    const SolidBrush white(Color(236, 232, 226));
    return g.DrawString(&letter, 1, &font, all, &middle, &white) == Ok;
}

inline bool Thumbnail(const std::wstring& name, const std::wstring& from, const std::wstring& to, int size) {
    return Save(to, size, size, [&](Graphics& g) {
        return (!from.empty() && Fit(g, from, size, size)) || Letter(g, name.empty() ? L'?' : name[0], size);
    });
}

inline float Ramp(float from, float to, float x) {
    const float t = std::clamp((x - from) / (to - from), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// Darkness that starts softly on the left, for text on top of the scene.
inline bool Dusk(const std::wstring& to) {
    return Save(
        to, 256, 4, [](Graphics& g) { return g.Clear(Color(0, 3, 3)) == Ok; },
        [](float x, float) { return 0.55f * Ramp(0, 0.1f, x); });
}

}  // namespace picture
