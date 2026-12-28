"""Readable, address-preserving names for direct accesses in generated C++."""

from collections import defaultdict
import re

ACCESS = re.compile(r"g\.(read|write|write16)\(0x([c-f][0-9a-f]{3})(?=,|\))")


def read_memory(path):
    names = {}
    seen = set()
    for line_no, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if line.startswith("#") or not line.strip():
            continue
        address, name = line.split()
        address = int(address, 16)
        if not (0xc000 <= address <= 0xdfff or 0xff00 <= address <= 0xfffe):
            raise ValueError(f"Bad memory address on line {line_no}")
        if not re.fullmatch(r"[hrw][A-Z][A-Za-z0-9_]*", name) or "__" in name:
            raise ValueError(f"Bad memory symbol on line {line_no}")
        if name in seen or address in names:
            raise ValueError(f"Duplicate memory symbol on line {line_no}")
        names[address] = name
        seen.add(name)
    return names


class MemoryNames:
    def __init__(self, names):
        self.names = names
        self.sites = defaultdict(list)

    def format(self, statement, bank, line):
        # A 16-bit operand can be a numeric constant or a pointer. Name
        # only literal addresses passed to a memory access, never values.
        def replace(match):
            action, address = match.groups()
            name = self.names.get(int(address, 16))
            if name is None:
                return match.group()
            self.sites[name].append((action, bank, line))
            return f"g.{action}(mem::{name}"

        return ACCESS.sub(replace, statement)

    def header(self):
        lines = ['#pragma once', '#include "red/types.hpp"', '',
                 'namespace red::translated::mem {']
        for address, name in sorted(self.names.items()):
            lines.append(f"inline constexpr Word {name} = 0x{address:04x};")
        lines.append('} // namespace red::translated::mem')
        return "\n".join(lines) + "\n"

    def index(self):
        lines = ["# Memory references", "",
                 "The counts describe direct accesses in the translated sources. They",
                 "exclude accesses through a register or a computed pointer. Search for",
                 "a symbol prefixed with `mem::` to see all its uses. Multiple game",
                 "systems can reuse one address. Check the surrounding function.", "",
                 "| Address | Symbol | Reads | Writes | First read | First write |",
                 "| --- | --- | ---: | ---: | --- | --- |"]

        def first(sites):
            if not sites:
                return ""
            _, bank, line = sites[0]
            filename = f"bank{bank:02d}.cpp"
            return f"[{filename} L{line}]({filename}#L{line})"

        for address, name in sorted(self.names.items()):
            reads = [site for site in self.sites[name] if site[0] == "read"]
            writes = [site for site in self.sites[name] if site[0] != "read"]
            lines.append(f"| `{address:04x}` | `{name}` | {len(reads)} | {len(writes)} | "
                         f"{first(reads)} | {first(writes)} |")
        return "\n".join(lines) + "\n"
