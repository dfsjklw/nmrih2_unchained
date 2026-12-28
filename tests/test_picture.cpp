#include "../core/picture.h"
#include <cstdio>
static int fails;

static void Check(bool ok, const char* w) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", w);
    fails += !ok;
}

static bool Is(const std::wstring& file, UINT width, UINT height) {
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token;
    Gdiplus::GdiplusStartup(&token, &in, nullptr);
    bool ok;
    {
        Gdiplus::Bitmap b(file.c_str());
        ok = b.GetWidth() == width && b.GetHeight() == height;
    }
    Gdiplus::GdiplusShutdown(token);
    return ok;
}

static int Alpha(const std::wstring& file, int x, int y) {
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token;
    Gdiplus::GdiplusStartup(&token, &in, nullptr);
    Gdiplus::Color c;
    {
        Gdiplus::Bitmap b(file.c_str());
        b.GetPixel(x, y, &c);
    }
    Gdiplus::GdiplusShutdown(token);
    return c.GetA();
}

int wmain(int, wchar_t** argv) {
    const std::wstring to = std::wstring(argv[1]) + L"\\picture.png", from = L"plugins\\source-movement\\",
                       bad = L"tests\\test_picture.cpp";
    for (auto& f : {from + L"thumbnail.png", bad, std::wstring()}) {
        DeleteFileW(to.c_str());
        Check(picture::Thumbnail(L"Console", f, to, 112) && Is(to, 112, 112), "thumbnail");
    }
    Check(picture::Dusk(to) && Alpha(to, 0, 1) < 10 && Alpha(to, 255, 1) > 100, "the dark behind the text");
    const HANDLE f =
        CreateFileW((from + L"thumbnail.png").c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, 0, nullptr);
    Check(f != INVALID_HANDLE_VALUE, "pictures are not kept open");
    CloseHandle(f);
    printf("picture: %d failures\n", fails);
    return fails != 0;
}
