#include "red/routines.hpp"

#include <algorithm>
#include <array>

namespace red::routines {
namespace {
constexpr Word playerY = 0xd361, playerX = 0xd362, facing = 0xc109;
constexpr Word currentTile = 0xc45c, tileSet = 0xd367, tileInFront = 0xcfc6;
constexpr Word walkBuffer = 0xccd3;
constexpr unsigned maxSteps = 100;
constexpr Byte endOfList = 0xff;
} // namespace

bool lookAhead(Game& g, Word& next) {
    // All three routines return the adjacent map coordinate. One also
    // samples the tile *two* steps ahead to check for ledges and barriers.
    constexpr int offset[] = {40, -40, -2, 2};  // two tiles per map step
    constexpr unsigned cost[] = {0, 20, 40, 48};
    const Byte direction = g.read(facing);
    if (direction > 12 || direction % 4) return false;
    const unsigned i = direction / 4;
    const bool coordsOnly = g.pc == 0x66fd;
    const bool farTile = g.pc == 0x45be;
    const unsigned clocks = coordsOnly ? 88 + (i == 3 ? 44 : cost[i])
                                       : (farTile ? 188 : 136) + cost[i];
    if (!g.canBatch(clocks)) return false;
    auto& r = g.r;
    r.d = g.read(playerY);
    r.e = g.read(playerX);
    r.f = 0;
    switch (i) {
    case 0: r.d = r.inc(r.d); break;
    case 1: r.d = r.dec(r.d); break;
    case 2: r.e = r.dec(r.e); break;
    case 3: r.e = r.inc(r.e); break;
    }
    if (coordsOnly) {
        r.a = direction;
    } else {
        const auto location = Word(currentTile + (farTile ? 2 : 1) * offset[i]);
        r.a = r.c = g.read(location);
        g.write(tileInFront, r.a);
        if (farTile) {
            r.hl(0xffdb);
            g.write(r.hl(), Byte(1u << i));
            g.write(0xd71c, r.a);
        }
    }
    next = g.ret(clocks);
    return true;
}

bool checkCoordinates(Game& g, Word& next) {
    // Events can test the player, a pushed boulder or a supplied Y/X pair.
    // The returned index counts pairs, even on a failed search.
    constexpr Word coordinateIndex = 0xcd3d;
    const bool player = g.pc == 0x34bf, boulder = g.pc == 0x34e4;
    auto& r = g.r;
    Byte y = r.b, x = r.c;
    Word actor = 0;
    unsigned clocks = 20;
    if (player) {
        y = g.read(playerY);
        x = g.read(playerX);
        clocks += 40;
    } else if (boulder) {
        const Byte id = g.read(0xff8c);
        actor = Byte((id << 4) | (id >> 4));
        y = Byte(g.read(Word(0xc204 + actor)) - 4);
        x = Byte(g.read(Word(0xc205 + actor)) - 4);
        clocks += 136;
    }
    // Scan without side effects. Fall back for I/O, writable aliases,
    // a non-standard stack or a scheduling boundary inside the loop.
    if (r.sp < 0xd000 || r.sp > 0xdffe) return false;
    Word cursor = r.hl(), lastPush = cursor;
    Byte count = 0;
    bool found = false;
    for (;;) {
        if (cursor >= 0x7fff && (cursor < 0xc000 || cursor >= coordinateIndex - 1))
            return false;
        const Byte row = g.read(cursor++);
        if (row == endOfList) {
            clocks += 48;
            break;
        }
        ++count;
        lastPush = cursor;
        const bool sameRow = y == row;
        found = sameRow && g.read(cursor) == x;
        ++cursor;
        if (found) {
            clocks += 132;
            break;
        }
        clocks += sameRow ? 116 : 108;
        if (count == 255 || !g.canBatch(clocks)) return false;
    }
    if (!g.canBatch(clocks)) return false;
    if (boulder) r.de(actor);
    if (boulder || count) g.write16(Word(r.sp - 2), lastPush);
    g.write(coordinateIndex, count);
    r.b = y;
    r.c = x;
    r.hl(cursor);
    r.a = found ? x : endOfList;
    r.f = found ? Registers::Z | Registers::C : Registers::H;
    next = g.ret(clocks);
    return true;
}

bool findWarp(Game& g, Word& next) {
    constexpr Word warpCount = 0xd3ae, first = 0xd3af, destinationWarp = 0xd42f;
    constexpr Word destinationMap = 0xff8b, movementFlags = 0xd736;
    const Byte count = g.read(warpCount);
    if (count > 32) return false;
    if (!count) {
        if (!g.canBatch(40)) return false;
        g.r.a = 0;
        g.r.f = Registers::Z | Registers::H;
        next = g.ret(40);
        return true;
    }

    // The map's first matching entrance wins. The row test can skip
    // the column read, and its carry survives the final loop decrement.
    const Byte y = g.read(playerY), x = g.read(playerX);
    Word entry = first;
    unsigned clocks = 44;
    Byte index = 0;
    Byte last = 0;
    bool carry = false;
    for (; index < count; ++index, entry += 4) {
        const bool sameRow = g.read(entry) == y;
        last = sameRow ? x : y;
        const Byte goal = g.read(Word(entry + int(sameRow)));
        if (last == goal) break;
        carry = last < goal;
        clocks += sameRow ? 116 : 84;
    }
    const bool found = index < count;
    clocks += found ? 168 : 12;
    if (!g.canBatch(clocks)) return false;
    auto& r = g.r;
    r.c = Byte(count - index);
    r.f = Registers::Z | Registers::N;
    if (found) {
        r.a = g.read(Word(entry + 3));
        g.write(destinationWarp, g.read(Word(entry + 2)));
        g.write(destinationMap, r.a);
        r.hl(movementFlags);
        g.write(movementFlags, Byte(g.read(movementFlags) | 4));
    } else {
        r.a = last;
        r.hl(entry);
        if (carry) r.f |= Registers::C;
    }
    next = g.ret(clocks);
    return true;
}

bool warpPad(Game& g, Word& next) {
    constexpr Word table = 0x47a9, afterTable = 0x47b6, warpKind = 0xcd5b;
    const Byte set = g.read(tileSet), tile = g.read(currentTile);
    unsigned clocks = 76;
    Word p = table;
    Byte result = 0;
    while (p < afterTable) {
        const auto kind = g.read(p++);
        if (kind == endOfList) { clocks += 28; break; }
        if (set == kind && g.read(p) == tile) {
            result = g.read(++p);
            clocks += 88;
            break;
        }
        clocks += set == kind ? 96 : 68;
        p += 2;
    }
    if (p > afterTable || !g.canBatch(clocks)) return false;
    auto& r = g.r;
    r.hl(p);
    r.a = r.b = result;
    r.c = set;
    r.f = Registers::Z | Registers::N;
    g.write(warpKind, result);
    next = g.ret(clocks);
    return true;
}

bool scriptedSteps(Game& g, Word& next) {
    // Movement scripts encode (button, duration) pairs. Spinner floors
    // first use the player's row and column to find the script pointer.
    constexpr Word length = 0xccd2, button = 0xff8b, remaining = 0xcd38;
    auto& r = g.r;
    const bool spinner = g.pc == 0x3442;
    if (r.sp < 0xcd40 || r.sp > 0xe000) return false;
    unsigned clocks = 0;
    Word source = r.de();
    if (spinner) {
        Word lookup = r.hl();
        for (;;) {
            if (lookup > 0x7ffc) return false;
            const Byte y = g.read(lookup);
            if (y == endOfList) {
                if (!g.canBatch(clocks + 36)) return false;
                r.hl(Word(lookup + 1));
                r.a = endOfList;
                r.f = Registers::Z | Registers::N;
                next = g.ret(clocks + 36);
                return true;
            }
            if (r.b == y && r.c == g.read(Word(lookup + 1))) {
                source = pair(g.read(Word(lookup + 3)), g.read(Word(lookup + 2)));
                clocks += 148;
                break;
            }
            clocks += r.b == y ? 88 : 76;
            lookup += 4;
        }
    } else if (r.hl() != walkBuffer) {
        return false;
    }

    std::array<Byte, maxSteps> steps;
    unsigned size = 0;
    clocks += 100;
    while (source < 0x7fff) {
        const Byte key = g.read(source);
        if (key == endOfList) break;
        const Byte duration = g.read(Word(source + 1));
        if (!duration || size + duration >= steps.size()) return false;
        std::fill_n(steps.begin() + size, duration, key);
        size += duration;
        clocks += 200 + 40 * duration;
        source += 2;
    }
    if (!size || source >= 0x7fff || clocks >= dotsPerFrame || !g.canBatch(clocks)) return false;

    steps[size] = endOfList;
    std::copy_n(steps.begin(), size + 1, g.ram.begin() + (walkBuffer - 0xc000));
    g.write(length, Byte(size));
    g.write(button, steps[size - 1]);
    // Mirror the pointers left on the stack by the final run.
    const Word stack = Word(r.sp - (spinner ? 2 : 0));
    if (spinner) g.write16(stack, 0x3456);
    g.write16(Word(stack - 2), 0x3528);
    g.write16(Word(stack - 4), Word(source - 1));
    r.bc(0);
    r.de(source);
    r.hl(Word(walkBuffer + size));
    r.f = 0;
    r.a = r.inc(Byte(size));
    if (spinner) {
        r.a = r.dec(r.a);
        g.write(remaining, r.a);
    }
    next = g.ret(clocks);
    return true;
}

bool npcDirections(Game& g, Word& next) {
    // The path is consumed from its end. Each direction maps to a
    // joypad mask in the current bank. Unknown directions use 0xff.
    constexpr Word directions = 0xcc97, count = 0xff95, queued = 0xcd37;
    constexpr Word mapping = 0x79d2;
    auto& r = g.r;
    const Byte size = g.read(count);
    if (!size || size > walkBuffer - directions || r.sp < queued + 5 || r.sp > 0xe000)
        return false;
    std::array<Byte, walkBuffer - directions> masks;
    unsigned clocks = 88;
    for (unsigned i = 0; i < size; ++i) {
        const Byte direction = g.read(Word(directions + size - 1 - i));
        Word p = mapping;
        while (p < 0x7fff && g.read(p) != endOfList && g.read(p) != direction) {
            clocks += 56;
            p += 2;
        }
        if (p >= 0x7fff) return false;
        const bool unknown = g.read(p) == endOfList;
        clocks += unknown ? 176 : 196;
        masks[i] = unknown ? endOfList : g.read(Word(p + 1));
    }
    if (clocks >= dotsPerFrame || !g.canBatch(clocks)) return false;
    std::copy_n(masks.begin(), size, g.ram.begin() + (walkBuffer - 0xc000));
    g.write(queued, size);
    g.write(count, 0);
    g.write16(Word(r.sp - 2), 0x79b5);
    g.write16(Word(r.sp - 4), directions - 1);
    r.hl(directions - 1);
    r.de(Word(walkBuffer + size));
    r.b = g.read(directions);
    r.a = 0;
    r.f = Registers::Z | Registers::N;
    next = g.ret(clocks);
    return true;
}
} // namespace red::routines
