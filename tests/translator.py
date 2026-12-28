"""Tests built from synthetic byte sequences. Safe to run without game files."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from sm83 import decode, size
from translate import bank_source, lift, offset, read_layout, source_bytes
from reference import CAMPAIGN, TESTS, recording


class TranslationTest(unittest.TestCase):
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
        for name in CAMPAIGN:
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
