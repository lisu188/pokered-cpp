#include "red/routines.hpp"
#include "arithmetic.hpp"

#include <algorithm>
#include <bit>

namespace red::routines {
namespace {
constexpr Word damage = 0xd0d7;
constexpr Byte explosion = 0x07, twoToFive = 0x1d, unused1e = 0x1e, oneHitKO = 0x26;

struct Hit {
    unsigned level, power, attack, defense;

    unsigned beforeScaling(unsigned& clocks) const {
        // The game divides separately before and after the two products.
        // Rounding at these particular points matters for low-level attacks.
        const auto scale = 2 * level / 5;
        const auto numerator = (scale + 2) * power * attack;
        const auto defended = numerator / defense;
        const auto result = defended / 50;
        // The original uses the two common banked arithmetic helpers.
        clocks += 332 + (level >= 128 ? 40 : 0);
        clocks += 3 * 228 + 2 * 268;
        clocks += arithmetic::divideClocks(scale, 4) + arithmetic::multiplyClocks(Byte(power)) +
                  arithmetic::multiplyClocks(Byte(attack)) + arithmetic::divideClocks(defended, 4) +
                  arithmetic::divideClocks(result, 4);
        return defended;
    }
};

struct DamageResult {
    unsigned adjusted;
    Byte lastHigh;
    Word total;
};

DamageResult accumulate(unsigned base, Word previous, unsigned& clocks) {
    // When accumulating, the cartridge adds the previous high byte to
    // the low byte of the quotient before adding the whole previous value.
    // The limit before the flat +2 bonus is 997.
    const Byte high = hi(previous);
    const auto sum = base + high;
    const bool carry = (base & 255) + high > 255;
    const bool overflow = (base & 0xffff) + high > 0xffff;
    const auto adjusted = (base & 0xffff0000u) | (sum & 0xffff);
    clocks += carry ? (overflow ? 100 : 96) : 60;

    bool capped = overflow;
    Byte lastHigh = high;
    if (!capped) {
        lastHigh = Byte(base >> 24);
        capped = sum >= 998;
        if (sum >= 65536) clocks += 44;
        else {
            clocks += 40;
            if (sum < 768) clocks += 32;
            else if (sum >= 1024) clocks += 48;
            else clocks += 44 + (capped ? 32 : 28);
        }
    }

    auto combined = sum + previous;
    if (!capped) {
        lastHigh = high;
        capped = combined >= 998;
        if (combined >= 65536) clocks += 84;
        else {
            clocks += 80;
            if (combined < 768) clocks += 28;
            else if (combined >= 1024) clocks += 44;
            else clocks += 40 + (capped ? 32 : 36);
        }
    }
    if (capped) { combined = 997; clocks += 32; }
    clocks += (combined & 255) >= 254 ? 80 : 72;
    return {adjusted, lastHigh, Word(combined + 2)};
}

void divisionStack(Game& g, Word resume, Word pointer, Word count, unsigned saved = 0) {
    // Words left behind by the public Divide entry and its inner call.
    const auto sp = g.r.sp - saved;
    g.write16(Word(sp - 12), 0x38c9);
    g.write16(Word(sp - 10), pair(g.bank, Registers::Z | Registers::N));
    g.write16(Word(sp - 8), count);
    g.write16(Word(sp - 6), g.r.de());
    g.write16(Word(sp - 4), pointer);
    g.write16(Word(sp - 2), resume);
}

void storeQuotient(Game& g, unsigned quotient, unsigned adjusted, Byte remainder, Byte divisor) {
    for (int i = 0; i < 4; ++i) {
        const int shift = 24 - 8 * i;
        g.write(Word(0xff95 + i), Byte(adjusted >> shift));
        g.write(Word(0xff9b + i), Byte(quotient >> shift));
    }
    g.write(0xff99, remainder);
    g.write(0xff9a, divisor);
}
} // namespace

bool typeDamage(Game& g, Word& next) {
    auto& r = g.r;
    if (r.sp < 0xd130 || r.sp > 0xdffe || g.read(0xffb8) != g.bank) return false;
    const bool enemy = g.read(0xfff3) != 0;
    const Word attacker = enemy ? 0xcfea : 0xd019;
    const Word target = enemy ? 0xd019 : 0xcfea;
    const auto type = g.read(enemy ? 0xcfcf : 0xcfd5);
    const auto first = g.read(target), second = g.read(Word(target + 1));
    const auto primary = g.read(attacker), secondary = g.read(Word(attacker + 1));
    const bool sameType = type == primary || type == secondary;
    unsigned clocks = (enemy ? 216 : 124) + (type == primary ? 32 : sameType ? 44 : 52);
    auto total = pair(g.read(damage), g.read(damage + 1));
    auto multipliers = g.read(0xd05b);
    Byte low = secondary;
    if (sameType) {
        // Add half the damage before checking either defending type.
        const Word half = total / 2;
        total = Word(total + half);
        low = lo(half);
        multipliers |= 0x80;
        clocks += 132;
    }

    // Every matching row applies separately in table order, with integer
    // rounding after each. A repeated defending type still matches once.
    bool missed = false;
    Word row = 0x6474, last = 0;
    unsigned quotient = 0;
    Byte remainder = 0;
    clocks += 32;
    while (row < 0x656b) {
        const auto from = g.read(row++);
        if (from == 0xff) break;
        if (from != type) {
            row += 2;
            clocks += 72;
            continue;
        }
        const auto to = g.read(row);
        if (to == first || to == second) {
            last = row;
            const Byte factor = g.read(Word(row + 1));
            const auto product = unsigned(total) * factor;
            quotient = product / 10;
            remainder = Byte(product % 10);
            total = Word(quotient);
            missed |= !total;
            multipliers = Byte((multipliers & 0x80) + factor);
            clocks += (to == first ? 60 : 72) + 176 + 292 + 28 + 252 + 116 + (total ? 0 : 16);
            clocks += arithmetic::multiplyClocks(factor) + arithmetic::divideClocks(quotient, 4);
        } else clocks += 112;
        row += 2;
    }
    clocks += 44;
    if (row > 0x656b || !g.canBatch(clocks)) return false;

    r.a = 0xff;
    r.f = Registers::Z | Registers::N;
    r.bc(pair(type, low));
    r.de(pair(first, second));
    r.hl(row);
    g.write(0xd11e, type);
    g.write(0xd05b, multipliers);
    g.write(damage, hi(total));
    g.write(damage + 1, lo(total));
    if (missed) g.write(0xd05f, 1);
    if (last) {
        g.write16(Word(r.sp - 2), last);
        g.write16(Word(r.sp - 4), r.bc());
        divisionStack(g, 0x6433, damage, pair(4, low), 4);
        storeQuotient(g, quotient, quotient, remainder, 10);
    }
    next = g.ret(clocks);
    return true;
}

bool attackStats(Game& g, Word& next) {
    auto& r = g.r;
    const bool enemy = g.pc == 0x5e75;
    const Word movePower = enemy ? 0xcfce : 0xcfd4;
    const Byte power = g.read(movePower);
    if (!power) {
        if (!g.canBatch(80)) return false;
        g.write16(damage, 0);
        r.hl(Word(movePower + 1));
        r.d = r.a = 0;
        r.f = Registers::H | Registers::Z;
        next = g.ret(80);
        return true;
    }
    // A critical hit reloads unmodified party or species stats. Keep that
    // path in the generated routine, including any bank or linked-party reads.
    if (g.read(0xd05e)) return false;
    const bool special = g.read(Word(movePower + 1)) >= 0x14;
    const bool screened = (g.read(enemy ? 0xd064 : 0xd069) & (special ? 2 : 4)) != 0;
    auto stat = [&](Word base, int offset) {
        const Word address = Word(base + (special ? 6 : offset));
        return pair(g.read(address), g.read(Word(address + 1)));
    };
    Word attack = stat(enemy ? 0xcff6 : 0xd025, 0);
    Word defense = stat(enemy ? 0xd025 : 0xcff6, 2);
    if (screened) defense = Word(defense * 2);
    // Both operands must fit in the eight-bit damage calculation. The game
    // only clamps Attack to a minimum of one after this shared scale step.
    const bool scale = (attack | defense) > 255;
    if (scale) {
        attack = std::max<Word>(1, Word(attack / 4));
        defense /= 4;
    }
    const unsigned clocks = 324 + (enemy ? 4 : 0) + (special ? 4 : 0) +
                            (screened ? 12 : 0) + (scale ? 80 : 0);
    if (!g.canBatch(clocks)) return false;
    g.write16(damage, 0);
    r.hl(attack);
    r.b = lo(attack);
    r.c = lo(defense);
    r.d = power;
    r.e = g.read(enemy ? 0xcff3 : 0xd022);
    r.a = 1;
    r.f = Registers::H;
    next = g.ret(clocks);
    return true;
}

bool calculateDamage(Game& g, Word& next) {
    auto& r = g.r;
    const bool enemy = g.read(0xfff3) != 0;
    const Byte effect = g.read(enemy ? 0xcfcd : 0xcfd3);
    const Byte defense = effect == explosion ? Byte(std::max(1, r.c / 2)) : r.c;
    unsigned clocks = (enemy ? 56 : 44) + (effect == explosion ? 36 : 20);
    if (effect == oneHitKO) {
        clocks += 56;
        if (!g.canBatch(clocks)) return false;
        r.a = effect;
        r.f = Registers::Z | Registers::N;
        next = g.go(0x6016, clocks);
        return true;
    }
    if (effect == twoToFive) clocks += 20;
    else if (effect == unused1e) clocks += 36;
    else {
        if (!r.d) {
            clocks += 80;
            if (!g.canBatch(clocks)) return false;
            r.c = defense;
            r.a = 0;
            r.f = Registers::Z | Registers::H;
            next = g.ret(clocks);
            return true;
        }
        clocks += 68;
    }

    if (!defense || r.sp < 0xd0e7 || r.sp > 0xdffe || g.read(0xffb8) != g.bank) return false;
    const Hit hit{r.e, r.d, r.b, defense};
    const Word previous = pair(g.read(damage), g.read(damage + 1));
    const auto defended = hit.beforeScaling(clocks);
    const auto quotient = defended / 50;
    const auto result = accumulate(quotient, previous, clocks);
    if (clocks >= dotsPerFrame || !g.canBatch(clocks)) return false;

    // Preserve the work area and stack bytes that survive the calls.
    // The first Divide has an additional saved BC above its frame.
    g.write16(Word(r.sp - 14), 0x38c9);
    divisionStack(g, 0x5fbd, 0xff99, pair(4, defense));
    storeQuotient(g, quotient, result.adjusted, Byte(defended % 50), 50);
    g.write(damage, hi(result.total));
    g.write(damage + 1, lo(result.total));
    r.hl(damage);
    r.a = 1;
    r.f = Registers::H;
    r.b = result.lastHigh;
    r.c = defense;
    next = g.ret(clocks);
    return true;
}

bool randomizeDamage(Game& g, Word& next) {
    auto& r = g.r;
    if (g.pc == 0x6687) {
        const auto amount = pair(g.read(damage), g.read(damage + 1));
        if (amount < 2) {
            if (!g.canBatch(68)) return false;
            r.hl(damage + 1);
            r.a = lo(amount);
            r.compare(2);
            next = g.ret(68);
            return true;
        }
        const unsigned clocks = hi(amount) ? 124 : 144;
        if (!g.canBatch(clocks)) return false;
        g.write(0xff96, 0);
        g.write(0xff97, hi(amount));
        g.write(0xff98, lo(amount));
        r.hl(damage + 1);
        r.a = lo(amount);
        r.f = Registers::Z;
        // Let the game consume the next battle random number. A cable
        // battle reads from its shared list instead of the local timer.
        next = g.call(0x6e9b, 0x669f, clocks);
        return true;
    }

    const Byte roll = std::rotr(r.a, 1);
    if (roll < 217) {
        if (!g.canBatch(24)) return false;
        r.a = roll;
        r.compare(217);
        next = g.go(0x669c, 24);
        return true;
    }
    if (r.sp < 0xd0e7 || r.sp > 0xdffe || g.read(0xffb8) != g.bank ||
        r.hl() != damage + 1 || g.read(0xff96)) return false;
    const unsigned product = unsigned(pair(g.read(0xff97), g.read(0xff98))) * roll;
    const unsigned scaled = product / 255;
    const unsigned clocks = 20 + 36 + 268 + arithmetic::multiplyClocks(roll) +
                            52 + 228 + arithmetic::divideClocks(scaled, 4) + 68;
    if (!g.canBatch(clocks)) return false;
    r.b = 4;
    divisionStack(g, 0x66b2, r.hl(), r.bc());
    storeQuotient(g, scaled, scaled, Byte(product % 255), 255);
    r.a = lo(Word(scaled));
    r.f = Registers::Z | Registers::N;
    g.write(damage, hi(Word(scaled)));
    g.write(damage + 1, r.a);
    next = g.ret(clocks);
    return true;
}
} // namespace red::routines
