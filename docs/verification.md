# Verification

The button recordings in the [tests](../tests/) folder
contain button names, durations and assertions. No ROM, battery file,
screenshot or execution trace is checked in.

## Local suite

Run `ctest --test-dir build -C Release --output-on-failure` after building.

| Test | What it checks |
| --- | --- |
| `core` | Register arithmetic, memory and timer behavior, display, audio, serial transfer in both directions, save validation, lock release and paired replacement |
| `translator` | Decoder coverage, branches, invalid inputs, overlapping data reads, source links, layout and recording format |
| `source_configuration` | In a native core-only build, check the CMake target list with placeholder files, missing inputs, paths containing spaces and no importer |
| `routine_equivalence` | Named C++ routines against generated code with the same initial state and return address |
| `maps` | Load every active map, compare headers, connections, warps, signs, objects, map blocks and the visible tilemap copied to VRAM. Check entrance lookup at all 813 warp records |
| `species` | Load all 151 species, compare base data and calculate five stats and experience thresholds at five levels |
| `storage` | Move synthetic records through all 12 boxes, check menu counts, bank and individual checksums, save and reload, reject damaged data and erase an in-memory battery |
| `gameplay` | A fixed-clock input replay, audio activity, first battle, save, and Continue from the committed save |
| `campaign_opening` | First chapter of the C++ campaign, including state assertions and a valid save |
| `moves` | Check all 165 move records, maximum PP and first-turn behavior for both sides in separate battle snapshots |
| `starters` | Play each starter choice through the first rival battle, save, reload and verify the full party record on both C++ paths |
| `cable` | Check in with two players, trade and reload both parties. In a separate session, complete a Colosseum battle and confirm both results and restored parties |
| `desktop` | Read back solo and dual SDL3 renders with dummy video and audio. Check integer scaling, conflicting paths and invalid-save protection |
| `controller` | Use an SDL3 virtual gamepad to play the opening, save, start a new desktop session, Continue and unplug. Check the stick, pause, palette, mute and quit controls |
| `cable_desktop` | Trade and battle with two SDL3 virtual controllers, inspect both displays and backups, reload the traded parties and disconnect one pad |

The core test needs only the public C++ checkout. The translator and
configuration tests use Python when available in a checkout without
translated sources.
The private C++ project runs 12 tests with SDL3 and no Python or cartridge.
These include both virtual controller tests. The `desktop` readback test
and `translator` test are part of the additional Python checks in a
`RED_ROM` build.

### Check a standalone build

Point CMake at existing private C++ files in a fresh build and disable
Python package discovery. These commands exercise the same C++ tests
without running a translation. For Visual Studio, add `-A x64` to the
configure step.

```sh
cmake -S . -B build-native -DCMAKE_BUILD_TYPE=Release -DRED_TRANSLATED_DIR="/path/to/translated" -DCMAKE_DISABLE_FIND_PACKAGE_Python3=ON
cmake --build build-native --config Release --parallel 4
ctest --test-dir build-native -C Release --output-on-failure --no-tests=error
```

CMake may report the Python setting as unused because this path never
looks for Python. The input folder must contain every bank. An incomplete
directory fails configuration and reports the missing file.

The routine comparisons check the experience formula at each level from
1 to 100 for all six coefficient records. They also cover all five stats
with and without training, square-root boundaries, carries and the stat cap.
These cases require the entire routine to complete in one native call.

To inspect the fixed-clock route, run the replay executable with
`tests/opening.txt`. Add `--exact` for the generated-only path. Add
`--trace build/private_` to save a timing CSV and labeled grayscale frames
locally. Replay executables are in `build/Release/` for a multi-configuration
Release build and `build/` for Ninja or Makefiles.

## Private screenshots

The SDL3 tests accept `--capture` and a new directory name. They read the
renderer before presentation at selected checkpoints. The commands below
use virtual controllers, dummy video and audio, and software rendering.
Each run uses its own temporary saves. Keep the results local.

```sh
export SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy SDL_RENDER_DRIVER=software
./build/red_controller tests/opening.txt --capture build/solo
./build/red_link_desktop tests --capture build/link
```

For a Visual Studio Release build, use CMake to set these variables for
each test process from PowerShell.

```powershell
$drivers = 'SDL_VIDEO_DRIVER=dummy', 'SDL_AUDIO_DRIVER=dummy', 'SDL_RENDER_DRIVER=software'
cmake -E env @drivers .\build\Release\red_controller.exe tests/opening.txt --capture build/solo
cmake -E env @drivers .\build\Release\red_link_desktop.exe tests --capture build/link
```

Builds with SDL 3.4 or newer write PNG files. Earlier builds write BMP.

## C++ campaign

The [campaign manifest](../tests/campaign.list) orders 25 recordings
with 1,180,818 input samples. Run these commands from the source directory.
Use `build/Release/red_campaign.exe` for a Visual Studio Release build.

```sh
./build/red_campaign tests/campaign.list
./build/red_campaign tests/campaign.list --exact
```

By default the test plays the entire route. Pass `--through champion` to
stop after the credits or `--through first-gym` to stop after Brock.
Set `-DRED_CAMPAIGN_TESTS=ON` to add both long campaign tests and the
generated-only cable session to CTest.
The runner boots from an empty battery. It creates a new game instance
for every recording and passes only the previous completed in-game save
to the next one. It checks named milestones against memory and requires a
valid save before a restart. No memory values from the recordings are
written into the game.

The desktop polls at fixed time intervals. The campaign runner starts
at a measured clock offset and adjusts input timing when the game turns
the LCD on or off. This matters because a small delay can change an
encounter. The independent test below additionally checks the screen,
tilemap and player data at the reference clock for every sample.

## Starter choices and battle moves

[Squirtle](../tests/squirtle.txt) and [Bulbasaur](../tests/bulbasaur.txt)
are alternative openings from empty batteries. They do not form part of
the 25-chapter campaign. The `starters` test also plays the regular
Charmander route. Each starter reaches level six and retains its full
44-byte party record on Continue.

The `moves` test checks maximum PP for four PP Up counts and five
locations. It then clones the first player and enemy turns of a real
battle. For each of the 165 moves, it sets the selected slot, active and
party move IDs, and current PP in a fresh copy. The test checks the six
move fields after selection and compares both C++ implementations at
return, including registers, clocks, RAM, video memory and the screen.
These are synthetic choices. A starter cannot learn all these moves.
A choice that charges, misses or has no effect is a valid first turn.

The optional `reference_moves` test repeats those choices on the locally
supplied cartridge in PyBoy and compares each turn with C++. It uses
the recorded opening's clock schedule. The checks cover entry and return
clocks and CRCs of the screen, tilemap, battle state and party at every
sample. No snapshot or recording of the output is distributed. Configure
with `-DRED_REFERENCE_TESTS=ON` to build this additional runner.
Run the test with

```sh
ctest --test-dir build -C Release -R '^reference_moves$' --output-on-failure
```

This comparison caught three wave effects that depend on the exact
horizontal blanking phase, including a different Psywave damage roll.
It also caught the out-of-table movement of sprites in Petal Dance.

## Cable Club

The cable route starts with the first two chapters and a separate
[walk to the desk](../tests/link-desk.txt). Both players load copies of
that in-memory save. The tests drive the game's own check-in, trade and
battle menus. The trade swaps Charmander for Rattata, saves and reloads
both parties. The battle checks both views of damage, fainting, a second
Pokémon entering battle, the win and loss, and restoration after the fight.
Run the two paths directly with

```sh
./build/red_link tests
./build/red_link tests --exact
```

The SDL3 test also uses independent save files in a temporary directory.
It verifies the keyboard mappings, controller exchange, audio selection,
both screen buffers, pre-trade backups and a fresh desktop session reading
the resulting saves. A second pair plays the battle with separate files.
The independent single-player
comparison below does not test the cable protocol.

## Independent comparison

Install PyBoy **2.9.1** in a separate Python environment for the optional
reference tests. For CTest, use a separate import build with `RED_ROM`,
`-DRED_REFERENCE_TESTS=ON` and `Python3_EXECUTABLE` pointing at that
environment. You can also compare an existing C++ build directly from the
public checkout. Only the reference program needs the original file in
the following command.

```sh
python -m pip install pyboy==2.9.1
python tools/reference.py --rom "/path/to/Pokemon Red.gb" --runner build/red_replay --exact --through resume
```

For a Visual Studio build use `build/Release/red_replay.exe`.
Use `--through first-gym` for a shorter check or omit `--through` to play
only the opening. The table gives the order and names of the recordings.
Pass the name without the `.txt` extension. The `--exact` option runs a
second pass with all native shortcuts disabled.
The Python reference uses PyBoy's headless driver, muted output and active
sound hardware. An SDL2 notice from PyBoy concerns the comparison process.
The game itself links SDL3.

The first recording starts with an erased, in-memory battery. Each later
recording starts a new process-level game state with that implementation's
own previous save. Reference inputs come from memory streams, so PyBoy
cannot pick up or replace a neighboring save. No test writes to the
normal desktop save folder.

For every sample, the reference sends a timestamp, button mask and CRC-32
checks of three regions to the C++ test runner. These checks cover the
displayed shades, the 20 by 18 tilemap and player data at
`d158` through `d35a`, including the party, bag and money. The runner
executes until the specified clock and compares its own results.
The comparison finishes each recording with a byte-by-byte check of all
32,768 bytes of battery RAM. Expected values are used only for checks.

| Recording | Frames | Input milestones |
| --- | ---: | --- |
| [opening.txt](../tests/opening.txt) | 18,791 | Name both characters, select Charmander, win the rival battle, and save outside the lab |
| [route.txt](../tests/route.txt) | 35,328 | Continue, battle on Route 1, collect and return the parcel, receive the Pokédex, heal, buy ten Poké Balls, catch Rattata, and save |
| [first-gym.txt](../tests/first-gym.txt) | 58,391 | Continue, cross Viridian Forest, reorder moves, defeat Brock and save in Pewter City |
| [cerulean.txt](../tests/cerulean.txt) | 74,366 | Cross Route 3, evolve Charmander, choose a fossil in Mt. Moon, heal and save in Cerulean City |
| [second-gym.txt](../tests/second-gym.txt) | 105,859 | Defeat the rival and bridge trainers, help Bill, learn Dig and defeat Misty |
| [third-gym.txt](../tests/third-gym.txt) | 61,130 | Board the S.S. Anne, learn Cut, open both Gym switches and defeat Lt. Surge |
| [rock-tunnel.txt](../tests/rock-tunnel.txt) | 78,402 | Use Cut on Route 9, cross Rock Tunnel, learn Slash and heal in Lavender Town |
| [fourth-gym.txt](../tests/fourth-gym.txt) | 50,961 | Reach Celadon City, evolve into Charizard and earn the Rainbow Badge |
| [hideout.txt](../tests/hideout.txt) | 47,031 | Navigate spinners, find the Lift Key, defeat Giovanni, collect the Silph Scope and buy Fresh Water |
| [tower.txt](../tests/tower.txt) | 63,377 | Cross Saffron, face the rival and Marowak, rescue Mr. Fuji and receive the Poké Flute |
| [silph.txt](../tests/silph.txt) | 67,050 | Use the elevator, Card Key and teleporters, take Lapras and win the Master Ball |
| [sabrina.txt](../tests/sabrina.txt) | 35,106 | Sell items, navigate Saffron Gym, learn Flamethrower and win the Marsh Badge |
| [cycling-road.txt](../tests/cycling-road.txt) | 58,886 | Catch Pidgey, get the Bicycle, teach Fly, wake Snorlax and reach Fuchsia City |
| [safari-zone.txt](../tests/safari-zone.txt) | 72,266 | Defeat Koga, find the Gold Teeth and Secret House, reach the Safari step limit, teach Surf and Strength, then push a boulder |
| [power-plant.txt](../tests/power-plant.txt) | 33,758 | Fly, Surf, use the Master Ball on Zapdos and reach Cinnabar Island |
| [mansion.txt](../tests/mansion.txt) | 48,230 | Operate the statues, find the Secret Key, answer the six quiz questions and earn the Volcano Badge |
| [viridian-gym.txt](../tests/viridian-gym.txt) | 31,700 | Reposition the trainer, use the spinners and defeat Giovanni for the Earth Badge |
| [league-gate.txt](../tests/league-gate.txt) | 53,209 | Defeat the rival on Route 22, deposit items, shop, present all eight badges and reach Victory Road |
| [victory-road.txt](../tests/victory-road.txt) | 41,267 | Solve the four boulder switches, drop a rock through the hole and reach Indigo Plateau |
| [elite-four.txt](../tests/elite-four.txt) | 57,151 | Lead with Zapdos, learn Thunder, defeat Lorelei, Bruno, Agatha and Lance, and save |
| [champion.txt](../tests/champion.txt) | 32,430 | Switch to Charizard, win the final battle, enter the Hall of Fame and let the game save automatically during the ending |
| [postgame.txt](../tests/postgame.txt) | 38,803 | Restart in Pallet Town, check the Hall of Fame PC, navigate Cerulean Cave and catch Mewtwo with an Ultra Ball |
| [full-party.txt](../tests/full-party.txt) | 8,546 | Check Mewtwo's stats on Continue, catch Marowak with a full party, use Dig and switch to Box 7 |
| [storage.txt](../tests/storage.txt) | 7,270 | Deposit Rattata, switch back to Box 1, withdraw Marowak, then return to Box 7 |
| [resume.txt](../tests/resume.txt) | 1,510 | Continue from the box change and check the party, active box, deposited Pokémon and all eight badges |

Each continuation requires the preceding recording. Each command is a
button and a hold duration in samples, optionally
followed by a repeat count and release duration. A line starting with
`@` gives a checkpoint label and optional hexadecimal WRAM addresses with
expected values.

The campaign test covers one route through the story. Other choices and
timings can produce different encounters. The tests do not compare audio
waveforms or verify physical controllers and speakers.
