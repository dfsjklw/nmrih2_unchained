// A paged, numbered menu. Pure logic; show it with UnchainedApi::panel.
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "unchained.h"

namespace menu {
struct Item {
    std::wstring text;
    bool enabled = true;
    int id = 0;
};

struct Line {
    int key;
    std::wstring text;
    bool enabled;
};  // key 0-9 as shown

inline std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = wchar_t(towlower(c));
    return s;
}

inline std::wstring Trim(const std::wstring& s) {
    const auto a = s.find_first_not_of(L" \t\r\n");
    return a == s.npos ? L"" : s.substr(a, s.find_last_not_of(L" \t\r\n") - a + 1);
}

struct Menu {
    std::wstring title, exit = L"Close";
    std::vector<Item> items;
    int page = 0;
    bool open = false;

    bool Paged() const { return items.size() > 7; }

    // Up to seven items, then Back/Next/Exit.
    std::vector<Line> Lines() const {
        std::vector<Line> out;
        const int first = page * 7, n = int(items.size());
        for (int i = first; i < std::min(n, first + 7); ++i)
            out.push_back({i - first + 1, items[i].text, items[i].enabled});
        if (Paged()) {
            out.push_back({8, L"Back", page > 0});
            out.push_back({9, L"Next", first + 7 < n});
        }
        out.push_back({0, exit, true});
        return out;
    }

    enum { Closed = -1, Handled = -2, Exit = -3 };

    // Returns the index of a chosen item, or one of the above. Closes the menu on Exit only.
    int Press(int key) {
        if (!open) return Closed;
        for (const Line& l : Lines())
            if (l.key == key && l.enabled) {
                if (key == 0) {
                    open = false;
                    return Exit;
                }
                if (key >= 8) {
                    page += key == 9 ? 1 : -1;
                    return Handled;
                }
                return page * 7 + key - 1;
            }
        return Handled;  // other numbers do not switch weapons while a menu is up
    }
};

// Key code to digit, or -1. 0x60 = numpad 0.
inline int Digit(int vk) { return vk >= '0' && vk <= '9' ? vk - '0' : vk >= 0x60 && vk <= 0x69 ? vk - 0x60 : -1; }

inline void Show(const UnchainedApi* api, void* self, const Menu& m, const std::wstring& title) {
    if (!m.open) {
        api->panel(self, nullptr);
        return;
    }
    const auto lines = m.Lines();
    std::vector<UnchainedPanelLine> l;
    for (auto& x : lines) l.push_back({x.key, x.text.c_str(), x.enabled});
    const UnchainedPanel p{title.c_str(), l.data(), int(l.size())};
    api->panel(self, &p);
}
}  // namespace menu
