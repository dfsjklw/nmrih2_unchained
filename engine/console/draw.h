// The small position and frame rate display.
#pragma once
#include "../../sdk/overlay.h"
#include "console.h"

namespace con {
inline void Draw(Gdiplus::Graphics& g, const Str& corner, float width) {
    using namespace Gdiplus;
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    FontFamily fam(L"Consolas");
    Font font(&fam, 18, FontStyleRegular, UnitPixel);
    StringFormat f(StringFormat::GenericTypographic());
    f.SetFormatFlags(StringFormatFlagsNoWrap);
    float y = 10;
    for (size_t i = 0; i < corner.size();) {
        size_t e = corner.find(L'\n', i);
        if (e == Str::npos) e = corner.size();
        const Str t = corner.substr(i, e - i);
        RectF r;
        g.MeasureString(t.c_str(), -1, &font, PointF(0, 0), &f, &r);
        const float x = width - r.Width - 16;
        SolidBrush shade(Color(200, 0, 0, 0)), text(Color(255, 214, 210, 204));
        g.DrawString(t.c_str(), -1, &font, PointF(x + 1, y + 1), &f, &shade);
        g.DrawString(t.c_str(), -1, &font, PointF(x, y), &f, &text);
        y += 22;
        i = e + 1;
    }
}
}  // namespace con
