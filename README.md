# Pokémon Red • C++20 and SDL3

Build a desktop version of English Pokémon Red from your own cartridge dump.
The translator runs once at build time. The resulting program runs natively
with SDL3 for video, controls and audio. Gameplay uses a mixture of named
C++ routines and generated C++ control flow that preserves the original
eight-bit arithmetic, memory layout and timing.

The repository contains source, a code address map, tools and tests. It has
no cartridge, game assets, saves or playable binary. Keep your build directory,
generated C++ and executable private. They contain material from your cartridge.

## Build on Windows

Use a 64-bit Visual Studio 2022 installation with Desktop development with
C++, CMake 3.24 or newer, and Python 3.10 or newer. From PowerShell in this
checkout, replace the path with your local file.

```powershell
$rom = 'D:\Games\Pokemon Red.gb'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DRED_ROM=$rom" -DRED_FETCH_SDL=ON
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
.\build\Release\pokered.exe
```

With the fetch option, CMake can download the official SDL3 development
archive and verify its SHA-256. For an offline build, point
`-DSDL3_DIR=C:/path/to/SDL3/cmake` at a local SDK instead. Keep
`SDL3.dll` next to the executable.

## Build on Linux

Install a C++20 compiler, CMake, Python and the SDL3 development package
(version 3.2 or newer). Use a local path in the first command.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DRED_ROM="/path/to/Pokemon Red.gb"
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/pokered
```

With no installed SDL3, add `-DRED_FETCH_SDL=ON` to configure. This uses
Git to fetch SDL 3.4.18 and requires the usual
[Linux SDL build dependencies](https://wiki.libsdl.org/SDL3/README-linux#build-dependencies).
Use `-DRED_BUILD_SDL=OFF` for the translation and headless tests alone.

## Supported input

The layout is specific to one unmodified 1,048,576-byte English Red revision.
CMake and the Python translator both reject other revisions before producing
a new game build.

```text
SHA-256  5ca7ba01642a3b27b0cc0b5349b52792795b62d3ed977e98a09390659af96b7b
```

Use `Get-FileHash -Algorithm SHA256 $rom` on Windows or
`sha256sum "Pokemon Red.gb"` on Linux. No assembler, external disassembly,
emulator, ROM file or Python installation is needed to run the built game.

## Play

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Move | Arrow keys | D-pad or left stick |
| A / confirm | Z | South |
| B / back | X | East |
| Start | Enter | Start |
| Select | Shift or Backspace | Back |
| Pause | P | |
| Fast-forward | Hold Tab | |
| Mute | M | |
| Palette | F2 | |
| Full screen | F11 | |
| Help and save path | F1 | |
| Quit | Escape | |

Open the in-game Start menu and choose **SAVE** before closing the window.
The next launch offers **CONTINUE**. The default is `Red.sav` in the SDL user
preferences folder. On Windows this is normally
`%APPDATA%\pokered-cpp\Red\Red.sav`. F1 shows the actual path. The app
never searches for saves next to the cartridge.

To use an existing compatible save, make a separate copy and pass
`--save "path/to/copy.sav"`. The app checks the 32 KiB length, name terminator
and main checksum before accepting a file. An in-game save stages and checks
the new file before replacing the old one. The previous valid save is kept
as `.sav.bak`. An interactive window holds a lock for each save it uses.
Close the solo game before opening local two-player mode with the same
save. An empty `.sav.lock` file may remain after exit. The operating system
releases the lock when the process ends. Leave this file in place.

Startup options include `--scale 1` through `--scale 12`, `--fullscreen`
and `--mute`. A bounded render check with no controller input is available
with `--hidden --frames 800 --scale 3 --screenshot frame.bmp`. A build
with SDL 3.4 or newer also accepts a `.png` filename.

## Local two-player mode

Launch with `--link` to run two players side by side. The left player uses
the solo controls and save. The right player uses **WASD** to move, **G / H**
for A and B, **R** for Start and **T** for Select. You can also use two
gamepads. **F3** switches which player's audio you hear. **F4** swaps
gamepads. Pause and fast-forward affect both players together.

The second save defaults to `Red-2.sav` beside the first one. To choose both
files, supply separate paths. For example, from a Windows Release build

```powershell
.\pokered.exe --save "D:\Games\Player1.sav" --link-save "D:\Games\Player2.sav"
```

Each player can start a new game or continue a separate one. Take both
players to the Cable Club desk in a Pokémon Center. Check in around the
same time, let both games save and choose the same room. Face the table
from opposite sides and press the A button on both sides (**Z** and **G**).
After trading, choose CANCEL to finish the exchange, then use **Start →
RESET** in the room to return to the title. Choose CONTINUE to resume.

Trade saves are staged and verified together. A power loss between file
replacements can still leave different generations on disk. Keep both
pre-trade backups together if you need to restore them.

## Development

To find a routine after building, open `build/translated/INDEX.md`. It
lists symbols, addresses and C++ source locations. For example, search for
`OverworldLoop` to find the main movement loop. The companion `MEMORY.md`
links to reads and writes of named game state and hardware registers.
Search the C++ files for `mem::wCurMap` to follow the current map.

To play the recorded single-player campaign headlessly, run
`./build/red_campaign tests/campaign.list` on Linux or
`.\build\Release\red_campaign.exe tests/campaign.list` on Windows.
This C++ test starts with an empty save and uses in-game button presses
through all eight Gyms, the League, credits and a postgame capture.
It keeps saves in memory. Add `--through first-gym` for a shorter check.

For shorter gameplay checks, `red_starters tests` plays all three starter
choices through the first battle and reopens each save. The command
`red_moves tests/opening.txt` checks all 165 moves for both sides in
separate copies of the first battle. These tools run locally and leave
the desktop saves alone.

- [Translation and runtime](docs/architecture.md) covers the address map,
  generated sources, handwritten game logic and timing.
- [Verification](docs/verification.md) explains the test recordings, build
  checks and optional independent comparison.

A checkout without a cartridge still supports development and testing of
the core and translator.

```sh
cmake -S . -B build-core -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

The Cable Club connects two local copies of Red. There is no network or
physical cable interface, Super Game Boy host or execution of arbitrary
code from corrupted game data.
Coverage of the address map is wider than the gameplay routes tested. For
issues, include the build version, input sequence and the error message.
Keep saves, game binaries and generated files out of public reports.
