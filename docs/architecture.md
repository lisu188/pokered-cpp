# How the translation works

## What runs

The one-time import reads a specific English Red cartridge. It converts the
mapped instructions into C++20 and the rest of the game into C++ data.
Each bank compiles into the game.
Generated C++ uses named functions, direct arithmetic, control transfers,
memory operations and resumable addresses. It retains the original register
and flag conventions because callers depend on them. The hot path has no
instruction-byte reader or runtime opcode interpreter.

The program is a static recompilation with hand-written C++ replacements.
It is intentionally close to the source machine. Expect low-level generated
functions in addition to the readable gameplay routines.

## Reproducing the translation

If you already have the C++ sources, skip this step. CMake automatically
uses `translated/` beside `CMakeLists.txt`. You can also select the folder
with `RED_TRANSLATED_DIR`. The source build does not open a cartridge or
run the translator. It checks for all 65 C++ code files, the C++ data
file, memory names and any icons needed by the selected desktop target.

To generate a new set of files, use Python 3.10+ in the public checkout.
Write to a new directory when preserving edits to an earlier translation.

```sh
python tools/translate.py --rom "/path/to/Pokemon Red.gb" --layout layout/red.tsv --out translated
```

For translator development, configuring a different build with `RED_ROM`
and running `cmake --build build --target translate` generates
`build/translated/`. That build tracks importer and cartridge changes.
The optional [importer](../cmake/Cartridge.cmake) contains all Python
discovery and reference tests. Standalone source packages omit this file.

- `bank00.cpp` through `bank63.cpp` contain the 64 ROM banks. Filenames use
  decimal indices. Addresses, bank labels and function names use hexadecimal.
- `bank64.cpp` contains the ten-byte transfer routine executed in high RAM.
- `app_icon.hpp` and `pokered.ico` use the cartridge's item sprite. The
  former supplies the SDL3 window icon on each platform. The latter is
  embedded in the Windows executable at build time.
- `INDEX.md` lists all 3,001 generated definitions with bank, address,
  filename and line number. Comments on static branches and calls identify
  their destination when the target bank is known.
- `memory.hpp` names 584 RAM locations and hardware registers. Literal reads
  and writes use typed constants such as `mem::wCurMap`. The generator leaves
  ambiguous addresses and numeric operands unchanged. `MEMORY.md` lists
  the counts and first locations for 5,491 named accesses. Computed pointers
  do not contribute to these counts.
- `assets.cpp` holds private data and the compiled function table. The
  generator removes mapped instruction bytes except for narrowly identified
  data reads that overlap code. Examples include fixed-width Gym name copies
  and a tile-pair collision scan. When the standing tile matches the first
  tile in a pair but the destination differs, the scan retries one byte
  early. A misaligned scan can enter the following routine. The build step
  traces those reads through the final sentinel. Other overlaps include
  the key item flags, a channel terminator at address zero and the source of
  the high-RAM copy. Omitting the terminator changes text timing after a
  trainer battle in Saffron Gym. The second floor of Pokémon Tower has a
  coordinate list with an unexpected end marker. The translator follows
  the two-byte stride to the first real row terminator, preserving the
  values read across the intervening code. In Viridian Gym, sprite collision
  handling can read beyond the 16 regular sprite masks. The build preserves
  the two bytes for each possible offset of its eight-bit lookup. These bits
  are also written into the save. Some inventory operations calculate an
  unused price with a null price table. The translated data includes the
  three bytes read for each ordinary item ID below 0xc4, even when the
  current menu does not display a price. The 20-byte trainer name copies
  for Agatha and Lance also read past a terminator into the routine for
  displaying move names. The Petal Dance animation uses a seven-bit step
  to move each petal horizontally. That step can run beyond its nine-entry
  table, so the generator preserves the full range of that lookup.
- `translation.txt` records the input fingerprint and checks performed.

## Address map

[layout/red.tsv](../layout/red.tsv) contains a bank number, start,
exclusive end and symbol for each region. The label is for humans.
Addresses and region boundaries drive the build.

[layout/memory.tsv](../layout/memory.tsv) holds the address and name for
each named location. It resides alongside `red.tsv`. A symbol can describe
the first byte of a larger field, and a field may be reused across modes.
Check the surrounding code when editing these references.

The map uses the English Red layout in
[lisu188/pokered](https://github.com/lisu188/pokered/tree/380c771158ab9801c85dd740d8e8e3b1f548e1fc),
a fork of the [pret disassembly](https://github.com/pret/pokered).
For this port the
instruction boundaries were identified with an instrumented RGBDS assembly
of a matching local checkout. The assembled Red image was compared to the
entire input file. This repository uses the resulting address metadata and
symbol names. Neither the disassembly nor RGBDS is needed to build.

The 2,970 mapped regions contain 57,061 instruction entries covering
119,006 bytes, including the high-RAM region. The build decoder rejects
split instructions and unknown direct targets. [validate_flow.py](../tools/validate_flow.py)
also checks sequential execution and known tables of indirect calls, including
map scripts, item actions, battle effects and in-text commands. This is a
static check. It cannot prove a particular gameplay route reached every
target. A transfer to an unmapped address produces a diagnostic with the
bank, PC, registers and game state.

## Where to make changes

| File | Responsibility |
| --- | --- |
| [tools/sm83.py](../tools/sm83.py) | Decode each instruction at build time and emit C++ expressions |
| [tools/memory_names.py](../tools/memory_names.py) | Name direct memory accesses and generate a searchable index |
| [tools/translate.py](../tools/translate.py) | Layout validation, scheduling boundaries, function dispatch, and private data generation |
| [src/game.cpp](../src/game.cpp) | Registers, memory banks, interrupts, timer, and time progression |
| [src/native.cpp](../src/native.cpp) | Select handwritten implementations by call address |
| [src/overworld.cpp](../src/overworld.cpp) | Player inputs, passability, tile pairs, map scrolling, flags, and play time |
| [src/movement.cpp](../src/movement.cpp) | Facing direction, scripted steps, NPCs, player and boulder coordinates, warp entrances and pads |
| [src/memory.cpp](../src/memory.cpp) | Block copies, fills, sprite clearing and screen rectangles |
| [src/battle.cpp](../src/battle.cpp) | Parties, HP, potions, residual damage, type matchups, badges, critical hits, PP and status changes |
| [src/moves.cpp](../src/moves.cpp) | Load the selected move, initialize the PP of each slot and apply PP Up bonuses |
| [src/growth.cpp](../src/growth.cpp) | Calculate HP, the four other stats, and minimum experience for a level |
| [src/damage.cpp](../src/damage.cpp) | Select attacking and defending stats, apply screens, calculate damage, check both types and apply a battle roll |
| [src/inventory.cpp](../src/inventory.cpp) | Stack and capacity handling for the bag and PC, money arithmetic |
| [src/storage.cpp](../src/storage.cpp) | Pokémon storage box selection, counts, initialization and checksums |
| [src/math.cpp](../src/math.cpp) | Multi-byte arithmetic, counting bits, strides and battery checksum |
| [src/arithmetic.hpp](../src/arithmetic.hpp) | Input-dependent clock counts for multiplication and long division |
| [src/display.cpp](../src/display.cpp) | Background, window, sprites, palette changes, and LCD timing |
| [src/audio.cpp](../src/audio.cpp) | Pulse, wave and noise voices, mixer and PCM output |
| [src/link.cpp](../src/link.cpp) | Schedule two game instances and exchange bytes for a local cable session |
| [src/save.cpp](../src/save.cpp) | Validate, stage, back up, and replace battery files |
| [src/main.cpp](../src/main.cpp) | SDL3 startup and shutdown |
| [src/desktop.hpp](../src/desktop.hpp) | SDL3 events, pixel scaling, controls, sound output and pacing |

The generated program can resume after any instruction. A handwritten
routine is allowed to batch work only when it can finish before the next
scheduler deadline and relevant interrupt. If it declines, control resumes
in the generated implementation. A replacement must preserve registers,
flags, memory side effects, the stack, return address and elapsed clocks.
Add cases to [tests/routines.cpp](../tests/routines.cpp) when adding one.

For a concrete example, [damage.cpp](../src/damage.cpp) preserves the
division by five before multiplying power and attack. It then divides by
defense and by fifty, accumulates previous damage and applies the cap
before adding two. The random factor comes from the game's battle random
number source. Arithmetic uses the original rounding order. Only the time
calculation depends on how many subtraction and shift steps the cartridge
would have taken. The game can observe that time through its divider.
The tests compare both paths across physical and special attacks, screens,
Explosion, zero-power moves, extreme input values and every random roll.

In [growth.cpp](../src/growth.cpp), the experience threshold uses the
cartridge's coefficients for each growth group. Integer division occurs
before the quadratic and linear terms are applied. The result wraps at 24
bits, including a negative result at level one for medium slow growth.
The stat calculation uses four packed determinant values. Their low bits
give the HP determinant. The effort bonus uses a square root rounded up,
capped at 255 and then divided by four. HP adds the level and ten after
scaling, while each other stat adds five. The final limit is 999.

The same-type attack bonus adds half the current damage before type
effectiveness. Each matching row of the game's type table applies in order.
Rounding follows each multiplication and division. Against a single type
stored twice, one row still applies only once. The trainer AI checks
only the first matching row when judging a move.

The display is a 160 by 144 shade buffer. The desktop scales by whole
pixels and centers the result. VRAM is unavailable to the CPU during
pixel transfer. Reads return `0xff` and writes are ignored. The display
keeps track of palette and window changes within each scanline. A second
window trigger on a tile boundary inserts a color-zero pixel. Late
transfers to object attribute memory can overlap the first visible line.
The renderer checks the timing of the sprite fetch and uses the byte
in transit for the tile number and flags during a bus conflict.
See Pan Docs on the [pixel FIFO](https://gbdev.io/pandocs/pixel_fifo.html)
and [OAM DMA](https://gbdev.io/pandocs/OAM_DMA_Transfer.html).

The LCD status register and the line renderer observe different points
in the fetch cycle. During the wave effect the game repeatedly polls
STAT for horizontal blanking, updates the horizontal scroll register and
checks the current line. Shifting that status read by even one instruction
can change the picture and the divider value used by a later damage roll.

The application advances by 70,224 clocks
per host game frame at 4,194,304 clocks per second. The independent
comparison uses clock timestamps because disabling and restarting the
LCD can change where another implementation returns a frame.

A battery contains four 8 KiB banks. Some of that storage is used as
scratch space. The translator marks completed in-game writes at
`1c:7847` and explicit erasure at `1c:7b8e`. Only these snapshots go to the
desktop save writer. Closing during a normal frame does not autosave.

Each interactive session holds a separate operating system lock beside
each save. The companion file stays in place as the live save is replaced.
This keeps a solo window and a local link window from silently overwriting
one another's progress. The lock protects cooperating instances of this
program. Other editors or games may ignore it. Fixed-length render checks
never acquire a write lock or persist in-game saves.

The active Pokémon box is held in work RAM. The two storage banks each
hold six 1,122-byte boxes. Changing boxes moves the live list into the old
slot, loads the new slot, clears its header and saves the active list
separately. The menu therefore reads the active count from work RAM.
Each bank has its own checksum and one more per box. Unused records
still contribute to those checksums. The storage test exercises both
directions for all twelve slots and checks every byte of the transferred
records.

## Local cable

The SDL3 desktop can run two independent copies of the translated program
in one process. They share the read-only code and assets. Each side
has its own register state, memory, sound, display and battery. The second
starts half a frame later so the two games can negotiate clock roles even
when they receive identical inputs. The desktop uploads a single 320 by
144 texture and queues sound from the selected player.

The link scheduler advances the games in steps of at most 2,048 clocks,
shortened at pending serial deadlines. When the internal clock completes
a 4,096-clock transfer, a peer waiting on an external clock sends its
byte back. Both games then see the serial interrupt. If nobody is
listening, the internal clock receives `0xff`. This model exchanges whole
bytes at instruction boundaries. It does not simulate the electrical
signals on a cable.

Entering a link room commits each check-in save independently. During a
trade the desktop holds the first completed snapshot until both games
have saved. It stages both files, verifies their contents and prepares
both backups before replacing either live save. Failure on the second
replacement triggers an attempt to restore the first. Two file renames
cannot guarantee atomicity across a power loss.

## Limits

The runtime models the subset of Game Boy behavior this game needs.
It has no network peer, physical cable or SGB host. Timing, sound quality
and edge cases that depend on unusual hardware behavior may differ.
The plain generated route
and the handwritten route share the same video, sound and memory code.
Their agreement alone does not establish hardware accuracy. The separate
reference comparison is described in [Verification](verification.md).
