// What the console and the script engine offer each other.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace bridge {
inline constexpr const wchar_t* kNotice = L"\x01US\x01";  // starts a line of chat that the server wrote itself
inline std::function<void(const std::wstring& name, const std::wstring& help)> addCommand;  // to the game's console
inline std::function<bool(const std::wstring& line)> runScript;  // a command added by a script
inline std::function<void(const std::wstring& line)> runConsole;
inline std::function<void(const std::wstring& line)> output;  // a server without a screen shows answers itself
inline std::function<bool(const std::wstring& line)> cheat;   // "noclip", "give crowbar"
}  // namespace bridge
