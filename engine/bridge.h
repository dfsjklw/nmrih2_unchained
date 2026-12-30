#pragma once
#include <functional>
#include <string>
#include <vector>

namespace bridge {
inline constexpr const wchar_t* kNotice = L"\x01US\x01";  // starts a line of chat that the server wrote itself
inline std::function<void(const std::wstring& name, const std::wstring& help)> addCommand;
inline std::function<bool(const std::wstring& line)> runScript;
inline std::function<bool(const std::wstring& code)> runLua;  // false: we are not the host
inline std::function<void(const std::wstring& line)> runConsole;
inline std::function<void(const std::wstring& text)> print;  // to the console
inline std::function<void(const std::wstring& line)> output;  // a server without a screen shows answers itself
inline std::function<bool(const std::wstring& line)> cheat;   // "noclip", "give crowbar"
}
