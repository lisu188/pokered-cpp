"""Tests built from synthetic byte sequences. Safe to run without game files."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from app_icon import COLORS, SIZES, decode_sprite, windows_icon
from sm83 import decode, size
from translate import (bank_source, destinations, direct_target, lift, offset,
                       preserve_data_reads, read_layout, source_bytes, source_index)
from reference import CAMPAIGN, TESTS, recording
from memory_names import MemoryNames, read_memory


class TranslationTest(unittest.TestCase):
    def test_icon_conversion(self):
        with self.assertRaises(ValueError):
            decode_sprite(bytes(63))
        sprite = bytearray(64)
        sprite[0], sprite[17] = 128, 1
        sprite[32 + 14] = sprite[32 + 15] = 128
        pixels = decode_sprite(sprite)
        self.assertEqual(len(pixels), 256)
        self.assertEqual([pixels[i] for i in (0, 15, 240, 255)], [COLORS[i] for i in (1, 2, 3, 0)])
        data = windows_icon(pixels)
        self.assertEqual(struct.unpack_from("<HHH", data), (0, 1, len(SIZES)))
        end = 6 + 16 * len(SIZES)
        for i, size in enumerate(SIZES):
            w, h, _, _, planes, bits, length, start = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
            self.assertEqual((w or 256, h or 256, planes, bits), (size, size, 1, 32))
            self.assertEqual(start, end)
            self.assertEqual(struct.unpack_from("<ii", data, start + 4), (size, 2 * size))
            self.assertEqual(struct.unpack_from("<I", data, start + 40)[0], COLORS[3])
            self.assertEqual(data[start + 40 + size * size * 4] & 128, 0)
            end += length
        self.assertEqual(len(data), end)

    def test_instruction_space(self):
        unused = {0xd3, 0xdb, 0xdd, 0xe3, 0xe4, 0xeb, 0xec, 0xed, 0xf4, 0xfc, 0xfd}
        for op in range(256):
            data = bytes([op, 0, 0])[:size(op)]
            if op in unused or op == 0x10:  # no STOP in the mapped game
                with self.assertRaises(ValueError):
                    decode(0x4567, data)
            else:
                statement = decode(0x4567, data)
                self.assertIn(statement.clocks, (0, 4, 8, 12, 16, 20))
        for op in range(256):
            expected = 8 if op & 7 != 6 else (12 if op >> 6 == 1 else 16)
            self.assertEqual(decode(0x4567, bytes([0xcb, op])).clocks, expected)

    def test_addresses(self):
        self.assertEqual(offset(0, 0x100), 0x100)
        self.assertEqual(offset(2, 0x4024), 0x8024)
        self.assertEqual(offset(63, 0x7fff), 0xfffff)
        self.assertEqual(offset(0, 0xff80), 0x4bfb)
        self.assertEqual(decode(0x200, bytes([0x20, 0xfc])).target, 0x1fe)
        self.assertEqual(decode(0x100, bytes([0xcd, 0x41, 0x23])).target, 0x2341)
        for bank, pc in [(64, 0x4000), (0, 0x4000), (2, 0x101), (0, 0xff8a)]:
            with self.assertRaises(ValueError):
                offset(bank, pc)

    def test_build_time_translation(self):
        image = bytes([0x3e, 10, 0x3d, 0x20, 0xfd, 0xc9, 0x42])
        data, groups, entries, edges = lift(image, [(0, 0, 6, "Count")])
        self.assertEqual(data, bytes([0] * 6 + [0x42]))
        self.assertEqual(entries, {(0, 0), (0, 2), (0, 3), (0, 5)})
        self.assertEqual(edges, [(0, 3, 2)])
        generated = bank_source(0, groups[0])
        self.assertIn("r.a = 0x0a", generated)
        self.assertIn("r.a = r.dec(r.a)", generated)
        self.assertIn("if (!r.zero()) return g.go(0x0002, 12)", generated)
        with self.assertRaises(ValueError):
            lift(image, [(0, 0, 1, "Split")])
        with self.assertRaises(ValueError):
            lift(image, [(0, 3, 6, "Missing")])

    def test_data_overlaps(self):
        source = bytearray([0xff]) * 1048576
        source[:0x249] = bytes(i % 251 + 1 for i in range(0x249))
        pos = offset(3, 0x6799)
        source[pos:pos + 16] = bytes(range(1, 17))
        coords = offset(0x18, 0x455e)
        masks = offset(1, 0x4d85)
        source[masks:masks + 256] = bytes(range(256))
        drift = offset(0x1e, 0x5d0d)
        source[drift:drift + 128] = bytes(range(128))
        source[coords:coords + 8] = bytes([1, 2, 3, 0xff, 5, 6, 0xff, 7])
        data = bytearray(len(source))
        preserve_data_reads(source, data)
        self.assertEqual(data[:0x249], source[:0x249])
        self.assertEqual(data[0x249], 0)
        self.assertEqual(data[pos:pos + 15], source[pos:pos + 15])
        self.assertEqual(data[pos + 15], 0)
        self.assertEqual(data[coords:coords + 7], source[coords:coords + 7])
        self.assertEqual(data[coords + 7], 0)
        self.assertEqual(data[masks:masks + 256], source[masks:masks + 256])
        self.assertEqual(data[masks + 256], 0)
        self.assertEqual(data[drift:drift + 128], source[drift:drift + 128])
        self.assertEqual(data[drift + 128], 0)
        name = offset(0x0e, 0x5b81)
        self.assertEqual(data[name:name + 20], source[name:name + 20])
        self.assertEqual(data[name + 20], 0)
        source[coords:coords + 100] = bytes(100)
        with self.assertRaisesRegex(ValueError, "coordinate scan"):
            preserve_data_reads(source, data)

    def test_memory_names(self):
        names = read_memory(ROOT / "layout/memory.tsv")
        self.assertEqual(len(names), 584)
        memory = MemoryNames(names)
        self.assertEqual(memory.format("r.hl(0xd35e);", 1, 1), "r.hl(0xd35e);")
        self.assertEqual(memory.format("g.write(r.hl(), 0xd35e);", 1, 1),
                         "g.write(r.hl(), 0xd35e);")
        image = bytes([0xfa, 0x5e, 0xd3, 0xea, 0x5e, 0xd3, 0xc9])
        _, parts, _, _ = lift(image, [(0, 0, len(image), "Memory")])
        cpp = bank_source(0, parts[0], memory=memory)
        self.assertIn("Word wCurMap = 0xd35e;", memory.header())
        self.assertIn("g.read(mem::wCurMap)", cpp)
        self.assertIn("g.write(mem::wCurMap, r.a)", cpp)
        table = memory.index()
        self.assertIn("`wCurMap` | 1 | 1 |", table)
        for action, bank, line in memory.sites["wCurMap"]:
            self.assertIn(f"g.{action}(mem::wCurMap", cpp.splitlines()[line - 1])
            self.assertIn(f"bank{bank:02d}.cpp#L{line}", table)
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "memory.tsv"
            for bad in ["0000 wNull", "c000 wBad.name", "c000 wA\nc000 wB",
                        "d000 wTest\nd002 wTest", "ff00 rTest__Macro"]:
                path.write_text(bad)
                with self.assertRaises(ValueError):
                    read_memory(path)

    def test_source_links(self):
        image = bytes([0xcd, 4, 0, 0xc9, 0xc9])
        _, parts, _, _ = lift(image, [(0, 0, 4, "Caller"), (0, 4, 5, "Receiver")])
        symbols = destinations(parts)
        index = []
        text = bank_source(0, parts[0], symbols, index)
        self.assertIn(" // b00_0004_Receiver", text)
        self.assertEqual(len(index), 2)
        for title, _, _, line in index:
            self.assertIn("_" + title + "(", text.splitlines()[line - 1])
            self.assertIn(f"(bank00.cpp#L{line})", source_index(index))
        symbols[1, 0x4000] = "Switchable"
        self.assertIsNone(direct_target(symbols, 0, 0x4000))
        self.assertEqual(direct_target(symbols, 1, 0x4000), "Switchable")
        self.assertEqual(direct_target(symbols, 1, 4), "b00_0004_Receiver")

    def test_layout(self):
        intervals = read_layout(ROOT / "layout/red.tsv")
        self.assertEqual(sum(end - start for _, start, end, _ in intervals), 119006)
        self.assertEqual(len(intervals), 2970)
        self.assertTrue(any(name == "OverworldLoop" for *_, name in intervals))
        with tempfile.TemporaryDirectory() as d:
            stub = Path(d) / "stub"
            stub.write_bytes(bytes(1048576))
            with self.assertRaises(ValueError):
                source_bytes(stub)
            stub.write_text("00 100 104 test\n00 103 104 overlap\n")
            with self.assertRaises(ValueError):
                read_layout(stub)


class CampaignTests(unittest.TestCase):
    def test_recordings(self):
        self.assertEqual(len(set(CAMPAIGN)), len(CAMPAIGN))
        for name in (*CAMPAIGN, "link-desk", "squirtle", "bulbasaur"):
            with self.subTest(recording=name):
                checkpoints = {}
                frames = sum(1 for _ in recording(TESTS / (name + ".txt"), checkpoints))
                self.assertGreater(frames, 0)
                self.assertTrue(checkpoints)
                for frame, checks in checkpoints.items():
                    self.assertTrue(0 < frame <= frames)
                    for _, address, value in checks:
                        self.assertTrue(0 <= address <= 0xffff)
                        self.assertTrue(0 <= value <= 255)


if __name__ == "__main__":
    unittest.main()
