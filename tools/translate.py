#!/usr/bin/env python3
"""Build a native C++ program from a locally supplied English Red cartridge."""

import argparse
import hashlib
from pathlib import Path
import re
import sys
from collections import defaultdict

import app_icon
from sm83 import decode, size, word
from memory_names import MemoryNames, read_memory
from validate_flow import validate_flow

SHA256 = "5ca7ba01642a3b27b0cc0b5349b52792795b62d3ed977e98a09390659af96b7b"
PREFIX = """// Private generated file. Do not redistribute.
#include "red/game.hpp"
#include "memory.hpp"

namespace red::translated {
"""

def source_bytes(path):
    if path.stat().st_size != 1048576:
        raise ValueError("Expected the unmodified 1 MiB English Red cartridge.")
    source = path.read_bytes()
    if hashlib.sha256(source).hexdigest() != SHA256:
        raise ValueError("Wrong revision. This build requires English Red, SHA-256 " + SHA256)
    return source


def offset(bank, pc):
    if bank == 0 and 0xff80 <= pc < 0xff8a:
        # The game copies these ten bytes to high RAM before the first VBlank.
        return 0x4bfb + pc - 0xff80
    if bank == 0 and 0 <= pc < 0x4000:
        return pc
    if 1 <= bank < 64 and 0x4000 <= pc < 0x8000:
        return bank * 0x4000 + pc - 0x4000
    raise ValueError(f"unmappable address {bank:02x}:{pc:04x}")


def read_layout(path):
    result = []
    for line_no, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if line.startswith("#") or not line.strip():
            continue
        bank, begin, end, name = line.split()
        bank, begin, end = int(bank, 16), int(begin, 16), int(end, 16)
        if not re.fullmatch(r"[a-zA-Z0-9_]+", name) or not begin < end:
            raise ValueError(f"bad layout on line {line_no}")
        if result and (result[-1][0], result[-1][2]) > (bank, begin):
            raise ValueError(f"overlap on line {line_no}")
        if offset(bank, end - 1) != offset(bank, begin) + end - begin - 1:
            raise ValueError(f"bank crossing on line {line_no}")
        result.append((bank, begin, end, name))
    return result


def lift(source, layout):
    data = bytearray(source)
    parts = defaultdict(list)
    entries = set()
    edges = []
    for bank, start, end, name in layout:
        pc = start
        ops = []
        while pc < end:
            pos = offset(bank, pc)
            length = size(source[pos])
            if pc + length > end:
                raise ValueError(f"split instruction at {bank:02x}:{pc:04x}")
            ins = decode(pc, source[pos:pos + length])
            entries.add((bank, pc))
            if ins.target is not None:
                edges.append((bank, pc, ins.target))
            ops.append((pc, pc + length, ins))
            # Compiled instruction bytes are not needed as a runtime program.
            # The high-RAM routine is also a data source for a startup copy.
            if pc < 0x8000:
                data[pos:pos + length] = bytes(length)
            pc += length
        # Keep individual compiled functions small even for large unrolled copies.
        group = 64 if start >= 0xff80 else bank
        for i in range(0, len(ops), 160):
            parts[group].append((name, ops[i:i + 160]))
    for bank, pc, dest in edges:
        if 0x4000 <= dest < 0x8000 and bank == 0:
            # Switchable-bank target of a home-bank call.
            valid = any((other, dest) in entries for other in range(1, 64))
        else:
            valid = (bank if 0x4000 <= dest < 0x8000 else 0, dest) in entries
        if not valid:
            raise ValueError(f"no target for {bank:02x}:{pc:04x} -> {dest:04x}")
    return data, parts, entries, edges


def function_name(bank, start, title):
    return f"b{bank:02x}_{start:04x}_{title}"


def destinations(parts):
    """Map instructions to the C++ functions that contain them."""
    result = {}
    for bank, regions in parts.items():
        for title, ops in regions:
            name = function_name(bank, ops[0][0], title)
            for pc, _, _ in ops:
                result[bank, pc] = name
    return result


def direct_target(symbols, bank, pc):
    if pc is None:
        return None
    if pc < 0x4000:
        bank = 0
    elif pc >= 0xff80:
        bank = 64
    elif bank in (0, 64):
        # The active switchable bank is only known at runtime.
        return None
    return symbols.get((bank, pc))


def source_index(rows):
    lines = ["# Translated C++ functions", "",
             "Search for a symbol or a hexadecimal bank and address. The file names use",
             "decimal bank numbers. HRAM is the short routine copied into high RAM.",
             "Large routines have multiple entries. Each link points to a C++ definition.",
             "", "| Symbol | Address | Source and line |", "| --- | --- | --- |"]
    for title, bank, address, line in sorted(rows, key=lambda row: (row[0].lower(), *row[1:])):
        location = f"{bank:02x}" if bank < 64 else "HRAM"
        filename = f"bank{bank:02d}.cpp"
        lines.append(f"| `{title}` | `{location}:{address:04x}` | [{filename} L{line}]({filename}#L{line}) |")
    return "\n".join(lines) + "\n"


def bank_source(bank, parts, symbols=None, index=None, memory=None):
    body = [PREFIX]
    regions = []
    for title, ops in parts:
        start = ops[0][0]
        end = ops[-1][1]
        name = function_name(bank, start, title)
        if index is not None:
            index.append((title, bank, start, len(body) + PREFIX.count("\n") + 1))
        regions.append((start, end, name))
        body += [f"static Word {name}(Game& g, Word entry) {{",
                 "    auto& r = g.r;", "    switch (entry) {"]
        for pc, resume, ins in ops:
            body.append(f"    case {word(pc)}:")
            # Only the final party/dex commit and explicit erasure persist.
            # Two earlier checksum writes in the same save are intermediate.
            if bank == 0x1c and pc in (0x7847, 0x7b8e):
                body.append("        g.markSaved();")
            code = ins.body
            if memory:
                code = memory.format(code, bank, len(body) + PREFIX.count("\n") + 1)
            if ins.clocks:
                body.append(f"        g.advance({ins.clocks}); {code}".rstrip())
                if resume < end:
                    body.append(f"        if (g.yield()) return {word(resume)};")
                    body.append("        [[fallthrough]];")
                else:
                    body.append(f"        g.yield(); return {word(resume)};")
            else:
                target = direct_target(symbols, bank, ins.target) if symbols else None
                hint = f"  // {target}" if target and target != name else ""
                body.append("        " + code + hint)
        body += ["    default: return g.unmapped(entry);", "    }", "}", ""]
    body.append(f"Word bank{bank:02x}(Game& g, Word pc) {{")
    if regions:
        # Sparse regions leave tables, text, art and other data non-executable.
        pages = defaultdict(list)
        for start, end, name in regions:
            for page in range(start >> 8, ((end - 1) >> 8) + 1):
                pages[page].append((start, end, name))
        body.append("    switch (pc >> 8) {")
        for page, targets in sorted(pages.items()):
            body.append(f"    case 0x{page:02x}:")
            for start, end, name in targets:
                body.append(f"        if (pc >= {word(start)} && pc < {word(end)}) return {name}(g, pc);")
            body.append("        break;")
        body.append("    }")
    body += ["    return g.unmapped(pc);", "}", "} // namespace red::translated", ""]
    return "\n".join(body)


def data_source(data):
    lines = [PREFIX]
    for bank in range(65):
        lines.append(f"Word bank{bank:02x}(Game&, Word);")
    lines += ["static const Data assets = {"]
    for i in range(0, len(data), 32):
        lines.append("    " + ",".join(str(v) for v in data[i:i+32]) + ",")
    lines += ["};", "} // namespace red::translated", "", "namespace red {",
              "const Program& translatedProgram() {",
              "    static const Program program{translated::assets, {"]
    lines += [f"        translated::bank{bank:02x}," for bank in range(64)]
    lines += ["    }, translated::bank40};", "    return program;", "}",
              "} // namespace red", ""]
    return "\n".join(lines)


def write_if_changed(path, content):
    encoded = content if isinstance(content, bytes) else content.encode()
    if not path.exists() or path.read_bytes() != encoded:
        path.write_bytes(encoded)


def preserve_data_reads(source, data):
    """Keep mapped bytes that the original game also reads through data pointers."""
    # A failed comparison against the first tile retries on the last byte
    # of the pair, one byte early. The search can pass the actual terminator.
    # Trace the longest possible miss for each tileset and standing tile.
    for base in (0x0c7e, 0x0ca0):
        end = base
        for tileset in range(24):
            for standing in range(256):
                pos = base
                while pos < 0x4000 and source[pos] != 0xff:
                    pos += 2 if source[pos] == tileset and source[pos + 1] == standing else 3
                if pos >= 0x4000:
                    raise ValueError("Unterminated pair collision search")
                end = max(end, pos + 1)
        data[base:end] = source[base:end]

    # The collision mask lookup at 01:4d57 doubles an eight-bit index,
    # discards the carry and adds the result to the table address. The
    # Viridian Gym spinners can leave an index beyond the 16 sprites.
    # Preserve both bytes at every possible even offset, including 0xfe.
    base = offset(1, 0x4d85)
    data[base:base + 256] = source[base:base + 256]

    # FallingObjects_UpdateOAMEntry uses a seven-bit step for horizontal
    # drift. Petal Dance can start past the nine normal entries, where
    # the lookup reads bytes from the adjacent update routines.
    drift = offset(0x1e, 0x5d0d)
    data[drift:drift + 128] = source[drift:drift + 128]

    # The rival's second-floor event has a nonstandard marker. CheckCoords
    # consumes Y/X pairs until it sees 0xff in a Y slot. On a miss this
    # can scan through the next function into the following movement data.
    start = offset(0x18, 0x455e)
    stop = next((i for i in range(start, offset(0x18, 0x45bb), 2)
                 if source[i] == 0xff), None)
    if stop is None:
        raise ValueError("Unterminated rival coordinate scan")
    data[start:stop + 1] = source[start:stop + 1]

    # LoadGymLeaderAndCityName performs fixed-width copies even after a text
    # terminator. In several gyms these overlap the following instructions.
    names = ((0x12, 0x4930, 0x493d), (0x17, 0x43ad, 0x43b9),
             (0x17, 0x46d9, 0x46e7), (0x17, 0x4a55, 0x4a64),
             (0x17, 0x5033, 0x5040), (0x1d, 0x48bf, 0x48cd),
             (0x1d, 0x5465, 0x5472), (0x1d, 0x577b, 0x578b))
    for bank, city, leader in names:
        for address, width in ((city, 17), (leader, 11)):
            pos = offset(bank, address)
            data[pos:pos + width] = source[pos:pos + width]

    # GetName copies 20 bytes, even after the name terminator. The last
    # trainer class starts six bytes before FormatMovesString. Both Agatha
    # and Lance read into that routine when the battle is set up.
    last_class = offset(0x0e, 0x5b81)
    data[last_class:last_class + 20] = source[last_class:last_class + 20]

    # Outside the shop, GetItemPrice can run with a null table pointer,
    # e.g. when depositing a stack or choosing a Super Repel. It reads
    # three bytes per item ID below 0xc4. Item IDs are one-based. This
    # range also includes the sound channel terminator at address zero.
    prices_end = (0xc4 - 1) * 3
    data[:prices_end] = source[:prices_end]

    # The key item check copies 15 bytes starting at 03:6799, four bytes
    # past its flag table. Also preserve name copies and the Card Key tile.
    for bank, start, end in ((1, 0x45b6, 0x45bc), (1, 0x6b21, 0x6b2f),
                             (3, 0x4586, 0x4587), (3, 0x6799, 0x67a8)):
        pos = offset(bank, start)
        data[pos:pos + end - start] = source[pos:pos + end - start]


def generate(rom, layout_path, directory):
    source = source_bytes(rom)
    layout = read_layout(layout_path)
    data, parts, entries, edges = lift(source, layout)
    checks = validate_flow(source, entries, offset, size)
    preserve_data_reads(source, data)
    byte_count = sum(end - start for _, start, end, _ in layout)
    if not {(0, 0x100), (0, 0x2024), (0, 0xff80), (0x1c, 0x7847)} <= entries:
        raise ValueError("incomplete layout")
    directory.mkdir(parents=True, exist_ok=True)
    symbols = destinations(parts)
    index = []
    memory = MemoryNames(read_memory(layout_path.with_name("memory.tsv")))
    # Turn the supplied overworld item sprite into the window icon.
    item = offset(4, 0x5140)
    pixels = app_icon.decode_sprite(source[item:item + 64])
    write_if_changed(directory / "app_icon.hpp", app_icon.header(pixels))
    write_if_changed(directory / "pokered.ico", app_icon.windows_icon(pixels))
    write_if_changed(directory / "memory.hpp", memory.header())
    for bank in range(65):
        cpp = bank_source(bank, parts[bank], symbols, index, memory)
        write_if_changed(directory / f"bank{bank:02d}.cpp", cpp)
    write_if_changed(directory / "MEMORY.md", memory.index())
    write_if_changed(directory / "INDEX.md", source_index(index))
    write_if_changed(directory / "assets.cpp", data_source(data))
    summary = (f"{len(entries):,} instructions in {len(layout):,} regions, "
               f"{byte_count:,} code bytes, {len(edges):,} direct targets checked")
    report = "".join(f"{key}: {value}\n" for key, value in sorted(checks.items()))
    write_if_changed(directory / "translation.txt", SHA256 + "\n" + summary + "\n" + report)
    print(summary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--layout", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        generate(args.rom, args.layout, args.out)
    except (ValueError, OSError) as exc:
        sys.exit(f"Translation failed: {exc}")
