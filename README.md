# NMRiH2: Unchained

**[Join the Discord](https://discord.gg/ETYcyYVEDD)**

An unofficial launcher for No More Room in Hell 2 that:

- Removes all live service progression (no XP, no levels, no unlocks)
- Lets you mod the client and the server with Luau scripts and C++ extensions
- Lets you host and join community servers

Unchained runs without Easy Anti-Cheat and stays off the official servers.
No game files are changed so you can still launch the Steam version cleanly.

**This project is still in its infancy, so expect shit to blow up.**

![Home screen](docs/images/home.jpg)

## Installing

You need the game on Steam, Steam running, and the [.NET 10 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/10.0) (x64).

1. Unpack the zip into a new folder, outside the game's folder
2. Run `NMRiH2 Unchained.exe` and press **PLAY**

The key left of 1 opens the console.

## Updating

Open the launcher and press **UPDATE**. Your saves, settings and mods stay.

## Account progression

![Character screen](docs/images/character.jpg)

- Responders get access to all skills and non-DLC gear by default, and you can reroll without needing credits.
  If you'd rather earn all that like in the official game, turn on the **Progression** mod.
  Its settings can speed up XP and credits, and **Custom XP file** lets you edit every number in `xp.ini`
- Responders no longer die permanently
- Your progress lives in a local save file that's synced to Steam Cloud, so it doesn't depend on Torn Banner's servers
- The save is `game\Unchained\progress\save.json`. To keep it off Steam Cloud, add this to `game\Unchained\unchained.ini`:
  ```ini
  [Responders]
  SteamCloud=0
  ```


## Servers

![Server list, with made up servers](docs/images/servers.jpg)

![Hosting a server](docs/images/host.jpg)

- There's no matchmaking. Players host their own servers and other Unchained users can find them
- To host a public server, untick **PLAY SOLO** on the HOME screen and press **DEPLOY**, or go to **SERVERS > HOST**
- To join someone else's server, go to **SERVERS**, select an entry, and press **JOIN**
- Connections go through Steam, so you don't have to forward ports and your IP stays hidden.
  If the host ticks **Allow direct connections**, the ping can be lower, but the host and the players can see each other's IP.
  Those servers show **Direct connection** above **JOIN**. To hide yours from them too, set `RelayOnly=1` under `[LocalServer]` in `game\Unchained\unchained.ini`
- To run a server without a player, use `"NMRiH2 Unchained.exe" --server`. It still needs Steam signed in to an account that owns the game.
  The settings are in [docs\servers.md](docs/servers.md)
- To kick or ban someone, press Esc and click their name on the scoreboard
- To add admins, put their SteamID64 in `game\Unchained\admins.txt`, one per line.
  They have to join through Steam, joining by IP gives no admin rights


## Mods

![A made up mod, with everything a mod page can show](docs/images/mods.jpg)

- You can write client and server mods in Luau
- For anything scripts can't do, there are C++ extensions
- `.pak` files work too, for custom models, textures and sounds
- You can toggle and configure mods in the **MODS** tab, and drag them to change their load order
- To install a mod, go to **MODS > ADD MOD** and pick its zip, or put its folder in `game\Unchained\mods`
- When you join a server, you'll be asked to sync mods and download any you're missing.
  (C++ and `.pak` mods can carry code we can't check, so you have to install those by hand)
- Your other mods are turned off while you're on a server, unless the host ticks **Allow client mods**


### Progression

The only mod that comes with Unchained, off by default. It brings back XP, levels, credits and retirement, using the original game's values.


### More mods

Each of these has its own page with a download and instructions. They also work as examples if you want to make your own.

| ![Backpack](docs/images/backpack.jpg) | ![Map Vote](docs/images/vote.jpg) |
| :--- | :--- |
| Backpack | Map Vote |
| [![KZ run with Source movement](docs/images/kz.jpg)](https://youtu.be/jyYJuYgBSqg) | ![Hatsune Miku Responder](docs/images/miku.jpg) |
| [KZ run with Source movement (video)](https://youtu.be/jyYJuYgBSqg) | Hatsune Miku Responder |

- [Source Movement](https://github.com/dysphie/nmr2u_source-movement): bhop, air strafing and the rest of Source's movement
- [Map Vote](https://github.com/dysphie/nmr2u_map-vote): `rtv` and `nominate`
- [Cheats](https://github.com/dysphie/nmr2u_cheats): `noclip`, `god`, `notarget`, `infinite_ammo`, `infinite_stamina`, `heal`, `health`, `stamina`, `hurtme`, `kill`, `revive`, `cure`, `give`, `timescale`, `setpos`, `bring`, `goto`
- [Backpack](https://github.com/dysphie/nmr2u_backpack): a bag you can wear and store items in
- [Photo Mode](https://github.com/dysphie/nmr2u_photo-mode): pauses the game and lets you fly a camera around for screenshots
- [Stow Flashlight](https://github.com/dysphie/nmr2u_stow-flashlight): puts the flashlight away so you can hold pistols with both hands
- [Match Stats](https://github.com/dysphie/nmr2u_match-stats): shows what everybody did in a match and replays where they went
- [KZ](https://github.com/dysphie/nmr2u_kz): a timer, checkpoints and teleports for KZ maps
- [Hatsune Miku Responder](https://github.com/dysphie/nmr2u_hatsune-miku): replaces your responder with Hatsune Miku. Only you can see her
- [All Runners](https://github.com/dysphie/nmr2u_all-runners) (C++): turns every shambler into a runner
- [Zombie Children](https://github.com/dysphie/nmr2u_zombie-children) (C++): puts the zombie kids back in. Still a WIP
- [Source Maps](https://github.com/dysphie/nmr2u_source-maps) (C++): loads maps from NMRiH 1 and other Source games


### Community mods

Third-party open-source mods maintained outside this repository:

- [Skill Multiplier](https://github.com/dfsjklw/nmr2u_skill-multiplier) (C++): independent Buff/Debuff and 12 domain multipliers (0×–10×) with `config.ini` hot-reload for stock and hidden skills
- [Hidden Skills](https://github.com/dfsjklw/nmr2u_hidden-skills) (C++): restores removed and hidden skills still present in game assets for testing
- [Custom Difficulty](https://github.com/dfsjklw/nmr2u_custom-difficulty) (C++): independent sliders and `config.ini` hot-reload for loot density, threat level, zombie spawn rate (up to 16×), max counts, cooldowns, and movement speed


### Making your own

- Open `docs\scripting.html` for the full list of functions and a sample `mod.ini`
- There are working mods in `examples`, copy whatever you need. `replace-model` shows how to swap one of the game's models
- Type `!reload` in chat to reload your scripts without restarting the game
- For C++, see `sdk\unchained.h` in the [repository](https://github.com/dysphie/nmrih2_unchained) and [All Runners](https://github.com/dysphie/nmr2u_all-runners)
- How it all works is in [docs\how-it-works.md](docs/how-it-works.md)


## Building

Clone with `git clone --recursive`, since the mods above are submodules that the tests use. Then run `build.bat`. You need Visual Studio C++ and the .NET 10 SDK. `build.bat release` also packs the zip and needs Python.

Game updates will break this until the addresses in `sdk\game.h` are updated. Until then, the launcher keeps the last version that worked, which may not get along with the new game files.


## If I stop maintaining this

There's a copy on [Radicle](https://radicle.network/nodes/iris.radicle.network/rad:z24B6kFfwVin755Jg2WNisHREcqUK): `rad clone rad:z24B6kFfwVin755Jg2WNisHREcqUK`. The mods are not on there.

There's also a mirror on [GitFlic](https://gitflic.ru/project/dysphie/nmrih2_unchained), releases included. [The mods](https://gitflic.ru/user/dysphie) are on there too.

Fork it, along with the mod repositories in `.gitmodules`. There's no server to keep running, so the only reccuring job is game updates:

1. Install Python and run `pip install numpy`
2. Run `python sdk\find.py "<Steam's NMRiH2-Win64-Shipping.exe>"`. It lists every address its unsure of
3. Open the exe in Ghidra or IDA and look at those. `LIKELY` comes with a guess, `MISSING` means you have to find it yourself. The comments in `sdk\game.h` say what each one is
4. If everything is certain, run it again with `--write <Steam build number>` and skip to step 6. The build number is in `steamapps\appmanifest_292000.acf`
5. Otherwise copy the values from `build\game.h` into `sdk\game.h` by hand, without the `#error` line. Put the same `PeTimestamp` in `launcher\Game.cs`, then run `python sdk\find.py save "<the same exe>"` so the next update has fresh signatures
6. Run `build.bat`, then host a match, shoot something, die, and have someone join. The script does not check member offsets or the `Vt` constants, and those crash the game when theyre wrong. `game\Unchained\unchained.log` says what went wrong on our side, `game\UserData\Saved\Crashes` has the rest
7. Raise `kUnchained` in `core\needs.h`, run `build.bat` and `build.bat release`, and upload the zip to a GitHub release tagged like `v1.4.0`. If you forked it, put your repository in `launcher\Updater.cs`
8. Rebuild the C++ mods too, since they use the same addresses. `build.bat plugins` packs them

If you change what servers and clients say to each other, raise `kProtocol` in `core\net.h`.

Commit `sdk\signatures.json`. The next update needs it and Steam will have already replaced the exe by then.

[docs\how-it-works.md](docs/how-it-works.md) explains the rest.


## Uninstalling

Delete the Unchained folder.


## License

Do whatever you want with it as long as you don't make money from it. The full version is in [LICENSE.md](LICENSE.md).


## Disclaimer

Not affiliated with or endorsed by Torn Banner Studios. Development was carried out independently. You need to own the game.
