#!/usr/bin/env python3
"""Compare the first use of every move for both combatants on the supplied cartridge."""

import argparse
import io
from pathlib import Path
import subprocess
import zlib

from reference import TESTS, recording
from translate import source_bytes


class FirstBattle:
    def __init__(self, image):
        from pyboy import PyBoy

        self.image = image
        self.game = gb = PyBoy(io.BytesIO(image), ram_file=io.BytesIO(bytes([255]) * 32768),
                               window="null", sound_volume=0, sound_emulated=True, cgb=False,
                               log_level="ERROR")
        gb.set_emulation_speed(0)
        start = []
        gb.hook_register(0, 0x100, lambda _: start.append(gb._cycles()), None)
        gb.tick(83, True, False)
        gb.hook_deregister(0, 0x100)
        self.origin, = start
        previous = "wait"
        for key in recording(TESTS / "opening.txt", through="fight"):
            if key != previous:
                if previous != "wait":
                    gb.button_release(previous)
                if key != "wait":
                    gb.button_press(key)
                previous = key
            gb.tick(1, True, False)
        if previous != "wait" or gb.memory[0xd057] != 2:
            raise RuntimeError("The opening did not reach the rival battle")
        self.base = self.clock()
        self.start = self.stop = None
        self.move = 0
        self.enemy = False
        # The opening starter acts first on this recording. Hooks observe
        # real code entry and return points. No game code is replaced.
        for enemy, entry, resume in [(False, 0x565e, 0x4380), (True, 0x66bc, 0x43a4)]:
            gb.hook_register(15, entry, self.begin, enemy)
            gb.hook_register(15, resume, self.finish, enemy)

    def clock(self):
        return self.game._cycles() - self.origin

    def begin(self, enemy):
        if self.enemy != enemy or self.start is not None:
            return
        self.start = self.clock()
        if not self.move:
            return
        # Each synthetic choice changes the selected slot, the active
        # and party copies of that slot, and their current PP.
        m = self.game.memory
        pp = self.image[14 * 0x4000 + 6 * (self.move - 1) + 5]
        m[0xccdd if enemy else 0xccdc] = self.move
        m[0xcce2 if enemy else 0xcc2e] = 0
        m[0xcfed if enemy else 0xd01c] = self.move
        m[0xd8ac if enemy else 0xd173] = self.move
        m[0xcffe if enemy else 0xd02d] = pp
        m[0xd8c1 if enemy else 0xd188] = pp

    def finish(self, enemy):
        if self.enemy == enemy and self.start is not None and self.stop is None:
            self.stop = self.clock()

    def advance(self, step):
        if step % 12 == 0:
            self.game.button_press("a")
        if step % 12 == 6:
            self.game.button_release("a")
        self.game.tick(1, True, False)
        return self.clock(), int(step % 12 < 6)

    def snapshot(self):
        buffer = io.BytesIO()
        self.game.save_state(buffer)
        return buffer.getvalue()

    def side(self, enemy, initial, trace):
        gb = self.game
        self.enemy = enemy
        self.move = 0
        self.start = self.stop = None
        gb.load_state(io.BytesIO(initial))
        before = []
        for step in range(1200):
            snapshot = self.snapshot()
            tick = self.advance(step)
            if self.start is not None:
                break
            before.append(tick)
        else:
            raise RuntimeError("Move entry not reached")
        print(int(enemy), self.base, len(before), file=trace)
        for t in before:
            print(*t, file=trace)
        total = 0
        for move in range(1, 166):
            self.move = move
            self.start = self.stop = None
            gb.load_state(io.BytesIO(snapshot))
            samples = []
            for frame in range(step, step + 1800):
                tick = self.advance(frame)
                pixels = gb.screen.ndarray[:, :, 0].tobytes()
                tilemap = bytes(gb.memory[0xc3a0:0xc508])
                battle = bytes(gb.memory[0xcfcc:0xd08b])
                party = bytes(gb.memory[0xd158:0xd35b])
                samples.append((*tick, zlib.crc32(pixels), zlib.crc32(tilemap),
                                zlib.crc32(battle), zlib.crc32(party)))
                if self.stop is not None:
                    break
            else:
                raise RuntimeError(f"Move {move} did not return")
            print(move, self.start, self.stop, len(samples), file=trace)
            for row in samples:
                print(*row, file=trace)
            total += len(samples)
        print(f"Reference {'enemy' if enemy else 'player'} moves 165 samples {total}", flush=True)

    def run(self):
        trace = io.StringIO()
        initial = self.snapshot()
        for enemy in (False, True):
            self.side(enemy, initial, trace)
        self.game.stop(save=False)
        return trace.getvalue().encode("ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--exact", action="store_true", help="Also test the generated-only path")
    args = parser.parse_args()
    trace = FirstBattle(source_bytes(args.rom)).run()
    for options in ([[], ["--exact"]] if args.exact else [[]]):
        subprocess.run([str(args.runner.resolve()), str(TESTS / "opening.txt"), *options],
                       input=trace, check=True)


if __name__ == "__main__":
    main()
