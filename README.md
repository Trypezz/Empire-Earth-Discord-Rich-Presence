# Empire Earth Discord presence

Linux program that sets a Discord status for Empire Earth: The Art of Conquest. It shows your civilization, your epoch, and how many players are in the match.

The build it knows is the Steam Gold Edition `EE-AOC.exe`, 6278504 bytes. A different exe will not line up with the offsets in `src/state.c`.

How the reads work is in [DeepDive.md](DeepDive.md).

## INFO

This is currently linux only. I will try to make it cross-plattform if I get the time and motivation for it.

## Build

```
make
```

That writes `ee-discord` in this directory. The binary is not part of the source tree. But can be obtained in the [Releases-Page](https://github.com/Trypezz/Empire-Earth-Discord-Rich-Presence/releases/latest)

## Run

Discord has to be open first. The desktop app, not a browser tab.

Point Steam's launch options at the binary you just built:

```
"/path/to/EE_Discord/ee-discord" %command%
```

If you decided to put the binary into the games directory `your/path/to/steamapps/common/Empire Earth Gold Edition/Empire Earth - The Art of Conquest` you can just do:
```
./ee-discord %command%
```

Start the game from Steam. The program starts the game, talks to Discord, and exits when the game does.

`./ee-discord` with no arguments waits until `EE-AOC.exe` is already running, then sets the same status.

## What Discord shows

Discord only has two lines under the title.

The first line is your civilization and epoch, once you have picked a civilization in the match. Empire Earth does that in the game, not in the lobby. Until then the line says there is no civilization yet, and still shows the age.

The second line is the player count.

If the card still says `Empire Earth: The Art of Conquest` and the picture is a question mark, that is Steam's own status. Turn the game off under Discord's Activity Settings, Registered Games.

## Log

`ee-discord.log` is written next to the binary.

- `Discord connected` means the socket worked.
- `Discord socket not found` means the desktop app is not running, or it is a Flatpak build this program is not looking at.
- `Discord rejected the handshake` means Discord refused the application id built into the program.
- `cannot read game memory` means `/proc/<pid>/mem` was not readable.

## License

[GNU General Public License v3](LICENSE).
