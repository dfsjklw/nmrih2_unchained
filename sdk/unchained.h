// The functions the core gives its console and script engine (engine\) and native mods (native\).
// Write a script first; docs\scripting.html lists what scripts can do. A native mod covers the rest: put Native=mod.dll
// in mod.ini and UNCHAINED_NATIVE of native.h at the end of the code. Players install native mods by hand and allow
// each file before it runs. The core makes every call on the game thread.
#pragma once
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

constexpr uint32_t UNCHAINED_API = 12;  // only grows

enum UnchainedEvent {
    UC_ENABLE = 1,  // the player switched the mod on (also sent once after loading)
    UC_DISABLE,     // switched off: stop having any effect
    UC_SETTINGS,    // a setting changed; re-read them
    UC_KEY,         // arg = virtual key. Return true to keep the key from the game.
    UC_REPEAT,      // arg = virtual key, still held down, that you kept from the game
    UC_LEVEL,       // a new level is about to open; drop pointers to game objects
    UC_CHAR,        // arg = typed UTF-16 character. Return true to keep it from the game.
    UC_TICK,        // about four times a second
    UC_CHAT,        // arg = const wchar_t*, a line typed in chat. Return true if it was your command.
    UC_PANEL_LOST,  // another mod opened its menu and closed yours
    // While hosting. arg = id of the player; ask api->clients about them.
    UC_JOIN,
    UC_LEAVE,
    UC_SAY,     // arg = const UnchainedSay*, a line of chat from any player, as the server sees it. Return true to hide
                // it.
    UC_MODS,    // the player switched any mod on or off
    UC_SYNCED,  // arg = 1: we are on somebody else's server that uses this mod (Side=both in mod.ini); 0: no longer
    UC_GRID,    // arg = group * 1000 + cell the player held in your grid, or -1 when they closed it
    UC_FRAME,   // arg = const float*, seconds since the last. Only at the title screen and on a server without a
                // character of its own, where no movement of the player here tells the time
    UC_FORWARD,  // arg = const UnchainedForward*, something another mod tells whoever listens
    UC_CLOSE,    // the game closes, and Steam right after: the last chance to save
};

struct UnchainedForward {
    const char *name, *text;
};

// Something a mod does for others: text in, text out, or null when it failed. The answer has to last until the next
// call.
using UnchainedNative = const char* (*)(const char* name, const char* text);

// The answer to a question of the game about the player's responders, as JSON, or null when there is none. It has to
// last until the next call. Comes from any thread, one at a time.
using UnchainedResponders = const char* (*)(const char* call, const char* question);

struct UnchainedPanelLine {
    int key;
    const wchar_t* text;
    bool enabled;
};  // key 0-9

struct UnchainedPanel {
    const wchar_t* title;
    const UnchainedPanelLine* lines;
    int count;
};

struct UnchainedCell {
    const wchar_t* text;
    void* icon;
};  // icon: a texture or material of the game, or null

struct UnchainedCells {
    const wchar_t* title;
    const UnchainedCell* cells;
    int count, slots;
};  // slots: how many squares to draw at least

struct UnchainedCvar {
    const wchar_t *mod, *key, *label, *help;
    double value, fallback, min, max;
};

struct UnchainedSay {
    int client;
    const wchar_t* text;
};

struct UnchainedClient {
    int id;
    const wchar_t* name;
    const char* steam;
    void *controller, *character;
    bool host, admin;
};  // id 1 is the host. character may be null

struct UnchainedApi {
    uint32_t version;
    void (*log)(void* self, const char* text);
    // Value of a setting declared in mod.ini.
    double (*setting)(void* self, const char* key, double fallback);
    // Replaces a vtable entry. Fails (and changes nothing) if the game's own function is not `expected`.
    // Several mods may hook the same entry: call *original to continue the chain.
    bool (*hook)(void* self, uint32_t vtable, uint32_t offset, uint32_t expected, void* replacement, void** original);
    // The local player, if spawned and moving within the last second.
    bool (*player)(void** character, void** movement);
    // Opens a map such as "/Game/Maps/Pottsville/Pottsville" as a local game.
    bool (*open_map)(void* self, const char* path);
    // Path of the local game's map, or "" before the first one.
    const char* (*current_map)();
    // Shows a line for a few seconds.
    void (*print)(void* self, const wchar_t* text);
    // Shows a menu, or closes yours with null. Handle its number keys in UC_KEY. sdk/menu.h does the rest.
    void (*panel)(void* self, const UnchainedPanel* panel);
    // Gives a chat command such as "!rtv" to the other mods. False if none of them knows it.
    bool (*command)(void* self, const wchar_t* text);
    // The settings of every active mod, and a way to change one (saved, as from the mod menu). Names ignore case.
    void (*cvars)(void* self, void* context, void (*each)(void* context, const UnchainedCvar* cvar));
    bool (*set_cvar)(void* self, const wchar_t* key, double value);
    // while hosting: the players, a line of chat to one of them (0: everybody), and removing one.
    void (*clients)(void* self, void* context, void (*each)(void* context, const UnchainedClient* client));
    void (*tell)(void* self, int client, const wchar_t* text);
    bool (*kick)(void* self, int client, const wchar_t* reason, bool ban);
    // Where the mod that uses this feature keeps its files.
    const wchar_t* (*folder)(void* self);
    // The active mods. both: the players of a server must have the same (Side=both).
    void (*mods)(void* self, void* context,
                 void (*each)(void* context, const wchar_t* id, const wchar_t* folder, bool both));
    // Sends a line of chat to the server we are on. False in our own game.
    bool (*say)(void* self, const wchar_t* text);
    // True on somebody else's server.
    bool (*joined)();
    // Text that stays on screen until changed; null removes it, and a name ending in * removes all that start so. x and
    // y are 0 to 1, of its middle. rgb as 0xffffff.
    void (*hud)(void* self, const wchar_t* name, const wchar_t* text, float x, float y, float size, uint32_t rgb);
    // Shows squares to hold the mouse on, with a cursor, or changes what yours shows. It stays until the player closes it
    // or you do, with a count of 0. See UC_GRID.
    void (*grid)(void* self, const UnchainedCells* groups, int count);
    // Short texts any mod or script can leave for the others, by name; null removes yours. shared gives null if there
    // is none.
    void (*share)(void* self, const char* name, const char* text);
    const char* (*shared)(const char* name);
    // Something that stands in the open level, for game functions that ask which world you mean: the player here, or,
    // on a server whose host has no character (dead, extracted, or none at all), the host's controller. Null while
    // there is none.
    void* (*world)();
    // Offers a function to other mods, C++ or script, or takes it back (null). Begin the name with the id of your mod:
    // "my-mod.count". False if another mod has it. Switching your mod off removes all of yours, so offer them on
    // UC_ENABLE. Only the server's scripts can call it, and they may ask for whatever it does.
    bool (*add_native)(void* self, const char* name, UnchainedNative call);
    bool (*has_native)(void* self, const char* name);
    const char* (*call_native)(void* self, const char* name, const char* text);
    // Tells all other mods something: UC_FORWARD, or OnForward in scripts.
    void (*forward)(void* self, const char* name, const char* text);
    // Answers for the player's responders, unlocks and money in place of core\backend.h, which you can build on. Ask
    // for it in Load. False if the game has asked already: it keeps the answers until it closes, so your turn comes
    // with the next start. Null gives it back, while nothing was asked. The CHARACTER page then stays as the game made
    // it. Besides the game's calls there is "unchained-responder": the sheet of the responder in use, for the server
    // the player joins. Such a mod stays on when the player visits a server.
    bool (*responders)(void* self, UnchainedResponders answer);
    // The map a server opens when the match is over, as in open_map. False if you don't run one.
    bool (*next_map)(void* self, const char* path);
};

template <class T>
T& At(void* o, intptr_t offset) {
    return *reinterpret_cast<T*>(static_cast<char*>(o) + offset);
}

struct Vec3 {
    double x, y, z;
};
