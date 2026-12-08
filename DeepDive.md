# How the status is read

This is the record of the reads, not the setup guide. [README.md](README.md) is the setup guide.

The source is the authority. Offsets below are for the Steam Gold Edition `EE-AOC.exe`, 6278504 bytes, preferred image base `0x400000`. If that exe is mapped somewhere else, the vtables move by the same delta. A different build is a different program.

## What this is not

An early idea was an in-process `dinput.dll` on Linux. That was dropped. The host program talks to Discord itself.

Steam's helper process also has `EE-AOC.exe` in its command line. The search does not trust the command line. `find_game()` in `src/main.c` walks `/proc` and keeps the process that has `EE-AOC.exe` mapped.

## Discord

The desktop client listens on `$XDG_RUNTIME_DIR/discord-ipc-0`, then `-1`, and so on, and also under `/tmp`. The handshake is a version-1 IPC frame with the application id compiled into `src/main.c`.

A status update is a `SET_ACTIVITY` frame. Discord shows two lines under the application name. `details` is the first. `state` is the second. There is no third line, so civilization and epoch share `details`. The player count is `state`.

Discord drops updates that arrive faster than about 15 seconds. `discord_set()` sends when the text or the epoch picture changes, and not more often than that.

The large image key is `logo`. The small image key is `epoch_01` through `epoch_15`. Those keys are names on the Discord application.

The elapsed timer starts when the process starts. It restarts when a match starts, and goes back to the process start when you return to the menu.

## Finding a match

`state_read()` opens `/proc/<pid>/mem` and scans writable anonymous mappings for the `EEWorld` vtable, `0x841FEC` at the preferred base. A hit is only kept if the eight pointers at world `+0x74` are either null or an `EEHumanPlayer` (`0x83C330`) or `EEComputerPlayer` (`0x83A57C`). The menu does not have that object. No world means the status says `In the menu`.

The world object on this build sits in the exe image, around `0x930D40`, not on the heap. The scan still looks, because the image base is not assumed.

## Who you are

`world+0xB84` is the local slot index. It is 0-based. The game itself does `slots[index]` with that value. The pointer array starts at `world+0x74`.

Slot 0 is a World dummy. Its name string is `World`. It is not you. Treating the index as 1-based read that dummy, which is why an earlier build could show the right age and still miss the civilization. Every slot starts in the same epoch, so the age did not give the mistake away.

Your civilization is chosen in the match, not in the lobby. Until that choice, `player+0x48c` is not a civilization name.

## Epoch

Each player has a tech tree pointer at `player+0x9cc`. The current epoch is the dword at tech `+0x538`. It is 0-based. Prehistoric is 0. Dark Age is 4. Space Age is 14. The status adds 1 and uses that as `epoch_01` through `epoch_15`.

Age-up writes `+0x538` and refuses a lower value. That write is per player. The computer aging up does not change your field.

Two nearby fields are not the current age. `+0x544` is set to 1 in the constructor and stays there. `player+0xA64` was 5 in both a Prehistoric game and a Dark Age game. Reading either of those is why the card used to stick on one age.

`+0x53c` is the starting epoch. `+0x540` is the ending epoch. Both are 0-based. They are not what the card shows.

## Civilization

`player+0x48c` is a pointer to the civilization name. On this build it is a normal C string. A German install stores the German name, so `Deutschland` is what the pointer leads to, not `Germany`.

`match_civ()` folds case and maps ä, ö, ü, and ß to `ae`, `oe`, `ue`, and `ss`. It always returns the English name. `Deutschland` becomes `Germany`. `Frankreich` becomes `France`. `Österreich` and `Oesterreich` both become `Austria`. An English name is returned unchanged. A string that is not in the table is not shown.

The name is only read from the local slot. The computer's object has its own name at the same offset. That is not yours.

## Player count

The count is occupied slots, minus the one named `World`. That dummy sits in the same array as the players. `player+0x9E0` is not the count. It was 1 on the dummy and on some other slots. In a game of you plus one computer, that filter happened to be 2. In a 2v2 it was also 2, which is the number of teams, not the four players.

The local slot is still counted if its name is `World`. Nobody else named `World` is.

## The two lines

The strings are built at the end of `state_read()` in `src/state.c`. With a civilization and an age, `details` is `Plays as %s, in the %s`. With only an age, it says there is no civilization yet. `state` is the player count.

Change those `snprintf` calls if you want different wording. Discord will still only show those two lines.
