# Verification

All input files in this directory's companion [tests](../tests/) folder
contain button names, durations and assertions. No ROM, battery file,
screenshot or execution trace is checked in.

## Local suite

Run `ctest --test-dir build -C Release --output-on-failure` after building.

| Test | What it checks |
| --- | --- |
| `core` | Register arithmetic, memory and timer behavior, display, audio, save validation and replacement |
| `translator` | Decoder coverage, branches, invalid inputs, overlapping data reads, source links, layout and recording format |
| `routine_equivalence` | Named C++ routines against generated code with the same initial state and return address |
| `maps` | Load every active map, compare headers, connections, warps, signs, objects, map blocks and the visible tilemap copied to VRAM. Check entrance lookup at all 813 warp records |
| `species` | Load all 151 species, compare base data and calculate five stats and experience thresholds at five levels |
| `gameplay` | A fixed-clock input replay, audio activity, first battle, save, and Continue from the committed save |
| `desktop` | The built SDL3 app with dummy video and audio, software render readback, integer scaling, and invalid-save protection |
| `controller` | Use an SDL3 virtual gamepad to play the opening, save, start a new desktop session, Continue and unplug. Check the stick, pause, palette, mute and quit controls |

The first two require only the checkout. The remaining tests need the
supported cartridge at build time. The desktop and controller tests need the SDL3 target.

To inspect the fixed-clock route, run the replay executable with
`tests/opening.txt`. Add `--exact` for the generated-only path. Add
`--trace build/private_` to save a timing CSV and labeled grayscale frames
locally. Replay executables are in `build/Release/` for a multi-configuration
Release build and `build/` for Ninja or Makefiles.

## Independent comparison

Install PyBoy **2.9.1** in a separate Python environment. Only this test
needs it. Point `Python3_EXECUTABLE` at that environment when enabling
`-DRED_REFERENCE_TESTS=ON`, or run the comparison directly.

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
| [resume.txt](../tests/resume.txt) | 1,510 | Continue with all eight badges, five party members and TM27 |

The fixed-clock desktop loop and the reference can sample input at
different instants. Even small timing differences can affect encounters.
The longer recordings use the reference clock and are run with
`tools/reference.py`. The start of each continuation requires the preceding
recording. Each command is a button and a hold duration in frames, optionally
followed by a repeat count and release duration. A line starting with
`@` gives a checkpoint label and optional hexadecimal WRAM addresses with
expected values.

These tests cover specified routes, saved data and finite cases. They do
not compare audio waveforms, establish full campaign equivalence or test
physical controller and sound output on every system.
