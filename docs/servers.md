# Running a server

## Without a player

`"NMRiH2 Unchained.exe" --server` runs a server in a text window. It has no graphics, sound or character.

- The PC needs the installed game, and Steam signed in to an account that owns it
- To play at the same time, use another PC and account
- The server is always public. Set a password to keep strangers out
- Type `help` for the commands and `quit` to stop


## Settings

These go in `game\Unchained\unchained.ini`, under `[LocalServer]`. The HOST page saves most of them there too.

- `ServerName`
- `Map`: a path, or a name from `game\Unchained\maps.txt`
- `Difficulty`: 0 (beginner) to 4 (hell)
- `MaxPlayers`: 2 to 16, default 8
- `TimeLimit`: minutes on one map, default 30. After that, the end of the match opens a random other one from
  `maps.txt`. 0 keeps the map
- `Password`: only for `--server`. On the HOST page you type it in
- `SteamNetworking`: 1 by default. With 0, players join by address and you forward port 7777 (TCP and UDP)
- `DirectConnections`: 0 by default. With 1, Steam connects players without a relay when that's faster.
  They and the host can see each other's IP
- `RelayOnly`: for joining. With 1, servers on Steam never see your IP. Joining by address still shows it
- `ClientMods`: 0 by default. With 1, players keep their own `Side=client` mods, and yours become optional for them
- `TickRate`: only for `--server`, 10 to 120, default 30
- `UploadLimit`: how many KB per second the host sends while others play, default 1024. 0 removes the limit

`[Mods]` in the same file selects the mods.

```ini
[LocalServer]
ServerName=My server
Map=Broadway
Difficulty=1
MaxPlayers=8
```


## Matches and votes

When everybody dies or gets out, the next match starts and the players stay connected.

Players can call a vote in the pause menu, or with `!callvote` in the chat. It passes when more than half of all players say yes.

- `!callvote restart` starts the match again
- `!callvote nextmap Broadway` picks the map after this match
- `!callvote map Broadway` changes the map right away


## Admins and bans

- `game\Unchained\admins.txt` lists the admins, one SteamID64 per line. They have to join through Steam
- `game\Unchained\bans.txt` lists the bans. Clicking a player on the scoreboard (Esc) lets you kick or ban them


## Mods

- Players download missing Luau mods straight from the host's PC, after they agree
- They install C++ mods by hand. The join window names the missing ones
- Mods with `Side=host` stay on the host's PC
