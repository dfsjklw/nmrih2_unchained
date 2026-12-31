# How it works
For the curious, and for whoever has to fix it after the next game update.

## Getting in
The launcher copies the game's binaries (about 200 MB) into `game` and links the big folders (`Engine`, `Content`, `Plugins`) to your Steam install, so the copy stays small. Then it starts the game with `-NoEAC` and its own `-UserDir`.

Next to the exe sits our `dsound.dll`. Windows looks there first, so the game loads it at startup, thinks it got its sound library, and is mostly right: the DLL passes those calls on to the real one.

From inside, Unchained swaps entries in the game's virtual function tables and import table. It checks that each table entry holds the function it expects before it touches it, and it leaves the game's machine code as it was. The addresses belong to one build, 27282489. The launcher compares the exe's timestamp. It never copies or starts any other build, since without our code the game would go to the official servers.

`sdk/find.py` finds the addresses again after a game update. The README has the steps, and `tests/test_find.py` runs it on made-up updates.

## Updates
The launcher downloads the zip of the newest GitHub release and swaps the files that changed. Every file has to match its SHA-256 hash in `files\installed.json`. Tags look like `v1.4.0`, and pre-releases are skipped.

It swaps the files once the game is closed. If that fails halfway, it puts the old ones back, at the latest on the next start. The `game` folder gets the new files when you press PLAY.

Updates aren't signed, so whoever controls the GitHub account controls them.

The launcher won't update itself next to a `.git` folder.

## The live service, or lack of it
The game asks PlayFab about everything: who you are, what you own, what your responder wears. Unchained redirects those requests to a small HTTP server on `127.0.0.1`, which answers in the same format from `game\Unchained\progress\save.json`. If that server fails, the requests go to a closed port.
Crash reports also go to a closed port, and stay in `game\UserData\Saved\Crashes`.
The game also signs in to Epic Online Services and brings PlayFab's voice library. When either looks up a server, Unchained answers that there is no such name. That goes for the game itself too, so the only company it still talks to is Valve.

## Servers
Matches are the game's own Unreal listen servers. Unchained adds what goes around them.
- **Finding one.** A public server is a Steam lobby that holds its name, map and mods. The browser asks Steam for those, and your network for local ones. There is no master server for us to forget to pay for.
- **Getting there.** A tunnel over Steam's peer-to-peer networking carries the game's UDP traffic and a small TCP channel on the same port number (7777). It goes through Steam's relays, so nobody learns anybody's IP address. If the host ticks **Allow direct connections**, Steam also tries a direct route and uses the faster one. Then the host and the players can see each other's IP.
- **Getting in.** The client sends a Steam ticket, a proof of the password and hashes of its mods. The host checks all three, waits for Steam to confirm the ticket, and hands out a pass that works once and lasts two minutes. This exchange is encrypted (ECDH P-256, AES-GCM), also when you join by address.
- **Trust.** The host decides the match, as in the original game. Admin rights need a join through Steam, since a server you visited could show your ticket to another one.

## Mod sync
Each mod has a list of its files with their SHA-256 hashes, and the hash of that list identifies the version. The client asks for the files it lacks in compressed 32 KB pieces, checks every hash, and keeps the result in `game\Unchained\synced`.
Only known kinds of files get through: scripts, text, images, sounds, models and maps. Paks and DLLs never do. A mod to download can have up to 512 MB and 5000 files.

## Scripts
Each script runs in its own Luau VM. It has no `io`, no `os`, and no way to load a DLL. One script gets 128 MB, all of them share 768 MB, and an event that keeps a script busy for more than half a second ends with an error in the log. An endless loop costs you a hitch.
Scripts can read and call much of the game through reflection. Anything about accounts, purchases, the network or the console is off limits.
Mods talk to each other with natives and forwards (`AddNative`, `CallNative`, `Forward`, `OnForward`). If you wrote SourceMod plugins, you already know how this goes.

Paks (`.pak`, `.utoc`, `.ucas`) can carry Blueprint code, so they follow the same rules as C++ mods. Unchained mounts them through the engine's own `MountPak` delegate when the mod is switched on. There's no safe way to unmount one with its assets in use, so switching the mod off needs a restart, and until then you can't join servers that don't allow it.

C++ mods are plain DLLs with everything that implies. Unchained asks before it loads one, remembers its hash, and asks again when the file changes.
