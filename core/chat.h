#pragma once
#include <map>
#include <string>
#include <vector>
#include "../sdk/menu.h"

namespace chat {
struct Said {
    std::wstring text;
    double until;
};

inline std::vector<Said> g_said;
inline void* g_panelOwner;
inline std::wstring g_title;
inline std::vector<menu::Line> g_lines;

struct Cell {
    std::wstring text;
    void* icon;
    bool operator==(const Cell&) const = default;
};

struct Cells {
    std::wstring title;
    std::vector<Cell> cells;
    int slots;
    bool operator==(const Cells&) const = default;
};

inline void* g_gridOwner;
inline ULONGLONG g_gridAt;
inline std::vector<Cells> g_grid;

struct Hud {
    std::wstring text;
    float x, y, size;
    uint32_t rgb;
    bool operator==(const Hud&) const = default;
};

inline std::map<std::wstring, Hud> g_hud;

inline double Now() { return GetTickCount64() / 1000.0; }

inline void Print(const std::wstring& t) {
    g_said.push_back({t, Now() + 8});
    if (g_said.size() > 5) g_said.erase(g_said.begin());
}

inline void Tick() {
    std::erase_if(g_said, [](const Said& c) { return Now() >= c.until; });
}

inline void ClosePanel() {
    g_panelOwner = nullptr;
    g_title.clear();
    g_lines.clear();
}
}
