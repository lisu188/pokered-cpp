#!/usr/bin/env python3
"""Optional independent, clock-aligned comparison. No trace or battery is saved."""

import argparse
import hashlib
import io
from pathlib import Path
import subprocess
import sys
import zlib

from translate import source_bytes

KEYS = {"a": 1, "b": 2, "select": 4, "start": 8, "right": 16,
        "left": 32, "up": 64, "down": 128, "wait": 0}
TESTS = Path(__file__).resolve().parents[1] / "tests"
CAMPAIGN = tuple((TESTS / "campaign.list").read_text(encoding="utf-8").split())
if not CAMPAIGN or any(not name.replace("-", "").isalpha() for name in CAMPAIGN):
    raise ValueError("Invalid campaign manifest")


def recording(path, checkpoints=None, through=None):
    frame = 0
    for line in path.read_text(encoding="utf-8").splitlines():
        words = line.split("#")[0].split()
        if not words:
            continue
        if words[0] == "@":
            if checkpoints is not None:
                for condition in words[2:]:
                    address, value = condition.split("=")
                    checkpoints.setdefault(frame, []).append((words[1], int(address, 16), int(value, 0)))
            if through and words[1] == through:
                return
            continue
        key = words[0]
        if len(words) not in (2, 4) or key not in KEYS:
            raise ValueError(f"Bad recording line {line!r}")
        hold, repeats, gap = map(int, words[1:] if len(words) == 4 else [words[1], 1, 0])
        if min(hold, repeats) < 1 or gap < 0:
            raise ValueError(f"Invalid timing in {line!r}")
        for _ in range(repeats):
            for _ in range(hold):
                frame += 1
                yield key
            for _ in range(gap):
                frame += 1
                yield "wait"
    if through:
        raise ValueError(f"Missing checkpoint {through}")


def reference(image, inputs, initial_save=None, checkpoints=None):
    from pyboy import PyBoy

    # Keep sound hardware active. Disabling the hardware makes reads of
    # the volume register return zero and changes the timing of transitions.
    gb = PyBoy(io.BytesIO(image), ram_file=io.BytesIO(initial_save or bytes([255]) * 32768),
               window="null", sound_volume=0, sound_emulated=True, cgb=False, log_level="ERROR")
    gb.set_emulation_speed(0)
    start = []

    def cartridge_entry(_):
        start.append(gb._cycles())

    gb.hook_register(0, 0x100, cartridge_entry, None)
    # Pin PyBoy 2.9.1. Tick 83 is the first complete frame following early
    # initialization. Index samples by absolute clocks, including LCD-off time.
    gb.tick(83, True, False)
    if len(start) != 1:
        raise RuntimeError("The reference did not reach cartridge entry")
    gb.hook_deregister(0, 0x100)
    origin = start[0]
    trace = io.StringIO()
    print(gb._cycles() - origin, file=trace)
    previous = "wait"
    for frame, key in enumerate(inputs, 1):
        if previous != key:
            if previous != "wait":
                gb.button_release(previous)
            if key != "wait":
                gb.button_press(key)
            previous = key
        gb.tick(1, True, False)
        gray = gb.screen.ndarray[:, :, 0].tobytes()
        tilemap = bytes(gb.memory[0xc3a0:0xc508])
        player = bytes(gb.memory[0xd158:0xd35b])
        if checkpoints and frame in checkpoints:
            for name, address, expected in checkpoints[frame]:
                actual = gb.memory[address]
                if actual != expected:
                    raise RuntimeError(f"{name} at frame {frame}, {address:04x} expected {expected}, got {actual}")
        print(gb._cycles() - origin, KEYS[key], zlib.crc32(gray),
              zlib.crc32(tilemap), zlib.crc32(player), file=trace)
    output = io.BytesIO()
    gb.stop(ram_file=output)
    save = output.getvalue()
    if len(save) != 32768:
        raise RuntimeError("Incomplete battery dump")
    print(0, file=trace)
    print(save.hex(), file=trace)
    print(f"Reference SRAM SHA-256 {hashlib.sha256(save).hexdigest()}", flush=True)
    return trace.getvalue(), save


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--runner", type=Path, required=True)
    start = parser.add_mutually_exclusive_group()
    start.add_argument("--input", type=Path, help="Custom recording to start from an empty save")
    start.add_argument("--through", choices=CAMPAIGN, default=None,
                       help="Replay the campaign in order up to and including this recording")
    parser.add_argument("--continue-input", type=Path, action="append", default=[],
                        help="Restart from the previous in-game save and replay another recording")
    parser.add_argument("--exact", action="store_true", help="Also test the generated-only path")
    args = parser.parse_args()
    if args.through:
        paths = [TESTS / (name + ".txt") for name in CAMPAIGN[:CAMPAIGN.index(args.through) + 1]]
    else:
        paths = [args.input or TESTS / "opening.txt"]
    paths.extend(args.continue_input)
    image = source_bytes(args.rom)
    segments = []
    battery = None
    for path in paths:
        print(f"Reference recording {path.name}", flush=True)
        checkpoints = {}
        inputs = list(recording(path, checkpoints))
        trace, battery = reference(image, inputs, battery, checkpoints)
        segments.append(trace)
    trace = "".join(segments).encode("ascii")
    runner = str(args.runner.resolve())
    for options in ([[], ["--exact"]] if args.exact else [[]]):
        result = subprocess.run([runner, "--compare", str(len(segments)), *options], input=trace)
        if result.returncode:
            return result.returncode
    return 0


if __name__ == "__main__":
    sys.exit(main())
