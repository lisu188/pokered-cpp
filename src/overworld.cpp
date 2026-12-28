#include "red/routines.hpp"

namespace red::routines {
namespace {
constexpr Byte disableJoypad = 1 << 5;
constexpr Word inputFlags = 0xd730;
constexpr Word timerFlags = 0xd732;
constexpr Word ignoreCounter = 0xd13a;
constexpr Word ignoredKeys = 0xcd6b;
constexpr Word joyLast = 0xffb1, released = 0xffb2, pressed = 0xffb3, held = 0xffb4;
constexpr Word clockHours = 0xda41, clockMaxed = 0xda42;
constexpr Word clockMinutes = 0xda43, clockSeconds = 0xda44, clockFrames = 0xda45;
} // namespace

bool scrollMap(Game& g, Word& next) {
    // The map view points into a block grid with a three-block border.
    // Vertical moves skip a padded row. Horizontal moves skip one block.
    auto& r = g.r;
    const Word view = r.de();
    if (view < 0xc000 || view >= 0xdfff || !g.canBatch(84)) return false;
    const bool vertical = g.pc == 0x0e79 || g.pc == 0x0e85;
    const bool forward = g.pc == 0x0e65 || g.pc == 0x0e79;
    const Byte step = vertical ? Byte(r.a + 6) : 1;
    if (vertical) r.b = step;
    r.a = g.read(view);
    if (forward) r.add(step);
    else r.sub(step);
    g.write(view, r.a);
    const bool page = r.carry();
    if (page) {
        r.de(Word(view + 1));
        const Byte upper = g.read(r.de());
        r.a = forward ? r.inc(upper) : r.dec(upper);
        g.write(r.de(), r.a);
    }
    next = g.ret((vertical ? 52 : 44) + (page ? 32 : 0));
    return true;
}

bool passable(Game& g, Word& next) {
    // The preceding bank call has identified the tile in front of the player.
    constexpr Word tileInFront = 0xcfc6, collisions = 0xd530;
    const auto wanted = g.read(tileInFront);
    Word pos = pair(g.read(collisions + 1), g.read(collisions));
    for (unsigned n = 1; n <= 256 && pos < 0x4000; ++n) {
        const Byte tile = g.read(pos++);
        if (tile != wanted && tile != 0xff) continue;
        const unsigned clocks = 52 + 48 * n;
        if (!g.canBatch(clocks)) return false;
        g.r.c = wanted;
        g.r.a = tile;
        g.r.hl(pos);
        g.r.f = Registers::Z | (tile == 0xff ? Registers::C : Registers::N);
        next = g.ret(clocks);
        return true;
    }
    return false;
}

bool tilePairCollision(Game& g, Word& next) {
    // Some pairs of individually walkable tiles cannot be crossed in either
    // direction. The failed forward comparison has an unusual two-byte stride.
    Word pos = g.r.hl();
    if (pos != 0x0c7e && pos != 0x0ca0) return false;
    const Byte tileset = g.read(0xd367);
    const Byte standing = g.read(0xcf0e);
    const Byte target = g.read(0xcfc6);
    unsigned clocks = 20;
    while (pos < 0x4000) {
        const Byte set = g.read(pos++);
        if (set == 0xff) {
            clocks += 68;
            if (!g.canBatch(clocks)) return false;
            g.r.a = set;
            g.r.b = tileset;
            g.r.c = target;
            g.r.f = Registers::H;
            g.r.hl(pos);
            next = g.ret(clocks);
            return true;
        }
        if (set != tileset) {
            clocks += 84;
            pos += 2;
            continue;
        }
        const auto first = g.read(pos++);
        const auto second = g.read(pos);
        if (first == standing) {
            if (second != target) {
                clocks += 144;
                continue; // next search starts at the second tile
            }
            clocks += 156;
        } else {
            ++pos;
            if (second != standing) { clocks += 160; continue; }
            if (first != target) { clocks += 172; continue; }
            clocks += 188;
        }
        if (!g.canBatch(clocks)) return false;
        g.r.a = target;
        g.r.b = standing;
        g.r.c = target;
        g.r.f = Registers::Z | Registers::C;
        g.r.hl(pos);
        next = g.ret(clocks);
        return true;
    }
    return false;
}

bool joypad(Game& g, Word& next) {
    const Byte buttons = g.read(0xfff8);
    if (buttons == (A | B | Start | Select)) return false; // take the soft-reset branch
    const Byte last = g.read(joyLast);
    const Byte changed = last ^ buttons;
    const Byte ignore = g.read(ignoredKeys);
    const bool disabled = g.read(inputFlags) & disableJoypad;
    const unsigned clocks = disabled ? 204 : (ignore ? 276 : 208);
    if (!g.canBatch(clocks)) return false;

    auto& r = g.r;
    r.d = changed;
    r.e = last;
    r.b = buttons;
    g.write(joyLast, buttons);
    if (disabled) {
        g.write(held, 0);
        g.write(pressed, 0);
        g.write(released, 0);
        r.xorWith(r.a);
    } else {
        const Byte allowed = Byte(~ignore);
        g.write(released, changed & last);
        g.write(pressed, changed & buttons & allowed);
        g.write(held, buttons & allowed);
        if (ignore) r.b = allowed;
        r.a = ignore ? g.read(pressed) : 0;
        r.andWith(r.a);
    }
    next = g.ret(clocks);
    return true;
}

bool inputCountdown(Game& g, Word& next) {
    const Byte counter = g.read(ignoreCounter);
    const Byte flags = g.read(inputFlags);
    const bool disabled = flags & disableJoypad;
    const unsigned clocks = counter == 0 ? 88 : (counter != 1 ? 76 : (disabled ? 180 : 148));
    if (!g.canBatch(clocks)) return false;
    auto& r = g.r;
    r.a = Byte(counter - 1);
    g.write(ignoreCounter, r.a);
    r.andWith(r.a);
    if (!r.a) {
        r.a = flags & ~0x26;
        g.write(inputFlags, r.a);
        if (disabled) {
            g.write(pressed, 0);
            g.write(held, 0);
            r.xorWith(r.a);
        }
    }
    next = g.ret(clocks);
    return true;
}

bool playTime(Game& g, Word& next) {
    // The original clock counts 60 VBlanks per second, saturating at
    // 255:00:00. The ignore-input countdown has already returned.
    auto& r = g.r;
    if (!(g.read(timerFlags) & 1)) {
        if (!g.canBatch(44)) return false;
        r.a = g.read(timerFlags);
        r.testBit(r.a, 0);
        next = g.ret(44);
        return true;
    }
    if (g.read(clockMaxed)) {
        if (!g.canBatch(72)) return false;
        r.a = g.read(clockMaxed);
        r.andWith(r.a);
        next = g.ret(72);
        return true;
    }
    if (!g.canBatch(368)) return false;
    unsigned clocks = 60;
    for (Word unit : {clockFrames, clockSeconds, clockMinutes, clockHours}) {
        r.a = Byte(g.read(unit) + 1);
        g.write(unit, r.a);
        r.compare(unit == clockHours ? 255 : 60);
        if (!r.zero()) {
            next = g.ret(clocks + 64);
            return true;
        }
        if (unit == clockHours) {
            g.write(clockMaxed, 255);
            next = g.ret(clocks + 92);
            return true;
        }
        g.write(unit, 0);
        clocks += 72;
    }
    return false;
}

bool flags(Game& g, Word& next) {
    // Shared flag operations for story events, Pokédex and inventory.
    auto& r = g.r;
    const unsigned bit = r.c % 8;
    const auto mask = Byte(1u << bit);
    const Word location = Word(r.hl() + r.c / 8);
    const unsigned clocks = (r.b == 0 ? 264 : (r.b == 2 ? 252 : 268)) + bit * 32;
    if (location < 0xc000 || location >= 0xdf00 || r.sp < 0xdf10 || r.sp > 0xdfff ||
        !g.canBatch(clocks)) return false;

    // Restore the stack's byte contents as well as the visible registers.
    // The cartridge routinely reuses stack storage as ordinary memory.
    g.write16(Word(r.sp - 2), r.hl());
    g.write16(Word(r.sp - 4), r.de());
    g.write16(Word(r.sp - 6), r.bc());
    r.a = g.read(location);
    if (r.b == 2) {
        r.andWith(mask);
    } else {
        if (r.b == 0) r.andWith(Byte(~mask));
        else r.orWith(mask);
        g.write(location, r.a);
    }
    r.c = r.a;
    next = g.ret(clocks);
    return true;
}

bool bagQuantity(Game& g, Word& next) {
    // Items are (ID, quantity) pairs. The terminator ends the search even
    // when an old save's item count disagrees with the list.
    constexpr Word bag = 0xd31e;
    auto& r = g.r;
    for (unsigned i = 0; i <= 20; ++i) {
        const auto address = Word(bag + 2 * i);
        const auto id = g.read(address);
        const bool absent = id == 0xff;
        if (!absent && id != r.b) continue;
        const unsigned clocks = 12 + i * 48 + (absent ? 60 : 72);
        if (!g.canBatch(clocks)) return false;
        r.hl(Word(address + 1));
        r.b = absent ? 0 : g.read(r.hl());
        r.a = absent ? id : r.b;
        r.f = Registers::Z | Registers::N;
        next = g.ret(clocks);
        return true;
    }
    return false;
}
} // namespace red::routines
