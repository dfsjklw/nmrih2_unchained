// a click-through window above the game. redraws only when asked
#pragma once
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>

namespace overlay {
inline HWND GameWindow() {
    HWND w = nullptr;
    DWORD pid = 0;
    while ((w = FindWindowExW(nullptr, w, L"UnrealWindow", nullptr))) {
        GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId()) break;
    }
    return w;
}

// waits for the game window and runs until it closes. coordinates are for a 1080-pixel-high screen.
// visible(): anything to show? dirty(): changed since last call? draw(Graphics&, width)
template <class Visible, class Dirty, class Draw>
void Run(const wchar_t* cls, Visible visible, Dirty dirty, Draw draw) {
    HWND game;
    while (!(game = GameWindow())) Sleep(500);
    RECT first{};
    for (int i = 0; i < 100 && (!GetClientRect(game, &first) || first.bottom < 100); ++i) Sleep(200);
    const int width = first.bottom > 0 ? std::clamp(int(1080. * first.right / first.bottom), 800, 4000) : 1920;
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token;
    if (Gdiplus::GdiplusStartup(&token, &in, nullptr) != Gdiplus::Ok) return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = cls;
    wc.hInstance = GetModuleHandleW(nullptr);
    RegisterClassW(&wc);
    HWND w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                             cls, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = nullptr;
    void* bits = nullptr;
    int bw = 0, bh = 0;
    bool shown = false;
    POINT last{};
    while (IsWindow(game)) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        const bool want = GetForegroundWindow() == game && visible();
        if (want) {
            RECT r;
            GetClientRect(game, &r);
            POINT o{0, 0};
            ClientToScreen(game, &o);
            const float k = std::clamp(r.bottom / 1080.f, 0.4f, 4.f);
            bool redraw = dirty() || !shown || o.x != last.x || o.y != last.y;
            last = o;
            if (const int nw = int(width * k), nh = int(1080 * k); nw != bw || nh != bh) {
                BITMAPINFO bi{};
                bi.bmiHeader = {sizeof(BITMAPINFOHEADER), nw, -nh, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
                HBITMAP nb = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (!nb) {
                    Sleep(200);
                    continue;
                }
                SelectObject(dc, nb);
                if (bmp) DeleteObject(bmp);
                bmp = nb;
                bw = nw;
                bh = nh;
                redraw = true;
            }
            if (redraw) {
                {
                    Gdiplus::Bitmap s(bw, bh, bw * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
                    Gdiplus::Graphics g(&s);
                    g.Clear(Gdiplus::Color(0, 0, 0, 0));
                    g.ScaleTransform(k, k);
                    draw(g, width);
                }
                POINT src{0, 0};
                SIZE sz{bw, bh};
                BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                UpdateLayeredWindow(w, nullptr, &o, &sz, dc, &src, 0, &bf, ULW_ALPHA);
            }
        }
        if (want != shown) {
            ShowWindow(w, want ? SW_SHOWNOACTIVATE : SW_HIDE);
            shown = want;
        }
        Sleep(want ? 25 : 60);
    }
}
}
