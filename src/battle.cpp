#include "red/routines.hpp"

#include <bit>

namespace red::routines {
// The generated species loader has already placed the attacker's base
// speed in the header. Preserve its separate bank-switching call and the
// time at which the battle samples the random number generator.
bool criticalThreshold(Game& g, Word& next) {
    constexpr Word baseSpeed = 0xd0bc, highCriticalMoves = 0x608e;
    const bool enemy = g.read(0xfff3) != 0;
    const Word power = enemy ? 0xcfce : 0xcfd4;
    const Word effects = enemy ? 0xd068 : 0xd063;
    const auto speed = g.read(baseSpeed);
    unsigned clocks = enemy ? 100 : 80;
    if (!g.read(power)) {
        if (!g.canBatch(clocks + 32)) return false;
        g.r.b = Byte(speed / 2);
        g.r.a = 0;
        g.r.f = Registers::Z | Registers::H;
        g.r.de(effects);
        g.r.hl(Word(power - 1));
        next = g.ret(clocks + 32);
        return true;
    }

    auto r = g.r;
    r.de(effects);
    r.c = g.read(Word(power - 2));
    // Preserve this revision's Focus Energy behavior, including the
    // reduction in critical chance and the order of integer rounding.
    const bool focus = (g.read(effects) & 4) != 0;
    r.b = Byte(focus ? speed / 4 : (speed / 2) * 2);
    clocks += 52 + (focus ? 20 : 28) + 12;
    Word scan = highCriticalMoves;
    while (scan < 0x6093) {
        const auto move = g.read(scan++);
        if (move == r.c) {
            r.a = move;
            clocks += 24;
            for (int shift = 0; shift < 2; ++shift) {
                r.b = r.sla(r.b);
                clocks += r.carry() ? 24 : 20;
                if (r.carry()) r.b = 255;
            }
            break;
        }
        if (move == 0xff) {
            r.a = 0;
            r.b = r.srl(r.b);
            clocks += 52;
            break;
        }
        clocks += 36;
    }
    if (!g.canBatch(clocks + 24)) return false;
    r.hl(scan);
    g.r = r;
    next = g.call(0x6e9b, 0x6080, clocks + 24);
    return true;
}

bool resolveCritical(Game& g, Word& next) {
    const auto roll = std::rotl(g.r.a, 3);
    const bool critical = roll < g.r.b;
    const unsigned clocks = critical ? 76 : 48;
    if (!g.canBatch(clocks)) return false;
    g.r.a = roll;
    g.r.compare(g.r.b);
    if (critical) {
        g.r.a = 1;
        g.write(0xd05e, 1);
    }
    next = g.ret(clocks);
    return true;
}

bool statusPenalty(Game& g, Word& next) {
    // Penalties apply to the defending side. The two-byte combat stats
    // are big endian and both reductions have a minimum result of one.
    const bool player = g.read(0xfff3) != 0;
    const bool paralysis = g.pc == 0x6d27;
    const Byte mask = paralysis ? 0x40 : 0x10;
    const unsigned side = player ? 0 : 4;
    if (!(g.read(player ? 0xd018 : 0xcfe9) & mask)) {
        if (!g.canBatch(68 + side)) return false;
        g.r.a = 0;
        g.r.f = Registers::Z | Registers::H;
        next = g.ret(68 + side);
        return true;
    }
    const Word attack = player ? 0xd025 : 0xcff6;
    const Word stat = Word(attack + (paralysis ? 4 : 0));
    const Word value = pair(g.read(stat), g.read(Word(stat + 1)));
    const Word reduced = Word(value / (paralysis ? 4 : 2));
    const unsigned clocks = 152 + side + (paralysis ? 16 : 0) + (reduced ? 0 : 4);
    if (!g.canBatch(clocks)) return false;
    g.r.hl(Word(stat + 1));
    g.r.a = Byte(hi(reduced) | lo(reduced));
    g.r.f = Registers::z(g.r.a);
    g.r.b = reduced ? lo(reduced) : 1;
    g.write(stat, hi(reduced));
    g.write(g.r.hl(), g.r.b);
    next = g.ret(clocks);
    return true;
}

bool badgeBoosts(Game& g, Word& next) {
    constexpr Word linkState = 0xd12b, earnedBadges = 0xd356, firstStat = 0xd025;
    constexpr Word statLimit = 999;
    auto& r = g.r;
    if (!g.canBatch(1200)) return false;
    if (g.read(linkState) == 4) {
        r.a = 4;
        r.compare(4);
        next = g.ret(44);
        return true;
    }

    // Boulder, Thunder, Soul and Volcano each increase the corresponding
    // battle stat by one eighth. The original applies the increase to the
    // current value, including any earlier boosts, and rounds down.
    const Byte badges = g.read(earnedBadges);
    unsigned clocks = 324;
    r.a = badges;
    for (unsigned i = 0; i < 4; ++i) {
        if (!(badges & (1u << (2 * i)))) continue;
        const Word address = Word(firstStat + 2 * i);
        const Word value = pair(g.read(address), g.read(address + 1));
        const Word bonus = value / 8;
        const Word boosted = Word(value + bonus);
        const Word result = boosted < statLimit ? boosted : statLimit;
        g.write(address, hi(result));
        g.write(address + 1, lo(result));
        // The helper call leaves its return address in the old stack frame.
        g.write16(Word(r.sp - 2), 0x6e2d);
        r.de(bonus);
        r.a = boosted < statLimit ? hi(Word(boosted - statLimit)) : lo(statLimit);
        clocks += (boosted < statLimit ? 172 : 208);
    }
    r.bc(0);
    r.hl(firstStat + 8);
    r.f = Registers::Z | Registers::N | (badges & 0x80 ? Registers::C : 0);
    next = g.ret(clocks);
    return true;
}

bool opponentParty(Game& g, Word& next) {
    constexpr Word countAddress = 0xd89c, firstHP = 0xd8a5;
    constexpr int partyStride = 44;
    const auto count = g.read(countAddress);
    const unsigned clocks = 64 + 56 * count;
    if (!count || count > 6 || !g.canBatch(clocks)) return false;
    auto& r = g.r;
    // Keep the OR of both HP bytes. The zero flag means all opponents fainted.
    r.a = 0;
    for (int i = 0; i < count; ++i) {
        const auto hp = Word(firstHP + i * partyStride);
        r.a |= g.read(hp);
        r.a |= g.read(Word(hp + 1));
    }
    r.b = 0;
    r.hl(Word(firstHP + count * partyStride));
    r.de(partyStride);
    r.andWith(r.a);
    next = g.ret(clocks);
    return true;
}

bool healthColor(Game& g, Word& next) {
    auto& r = g.r;
    const Byte pixels = r.e;
    const unsigned clocks = pixels >= 27 ? 56 : 76;
    if (!g.canBatch(clocks)) return false;
    // Width is in pixels on a 48-pixel bar. Zero is green, one yellow, two red.
    r.d = pixels >= 27 ? 0 : (pixels >= 10 ? 1 : 2);
    g.write(r.hl(), r.d);
    r.a = pixels;
    if (pixels >= 27) r.compare(27);
    else r.f = pixels < 10 ? Registers::C : 0;
    next = g.ret(clocks);
    return true;
}

bool typeEffectiveness(Game& g, Word& next) {
    // The trainer AI takes the first matching type pair, including against
    // dual types. Its neutral default is hexadecimal 10 in this revision.
    constexpr Word typeTable = 0x6474;
    constexpr Word moveType = 0xcfcf, defender = 0xd019, effectiveness = 0xd11e;
    const Byte attack = g.read(moveType);
    const Byte primary = g.read(defender), secondary = g.read(defender + 1);
    unsigned clocks = 92;
    Byte result = 0x10;
    Word pos = typeTable;
    bool matched = false;
    while (pos < 0x656b) {
        const Byte from = g.read(pos++);
        if (from == 0xff) { clocks += 36; break; }
        if (from != attack) { pos += 2; clocks += 68; continue; }
        const Byte to = g.read(pos++);
        if (to == primary || to == secondary) {
            clocks += to == primary ? 100 : 112;
            result = g.read(pos);
            matched = true;
            break;
        }
        ++pos;
        clocks += 100;
    }
    if (!g.canBatch(clocks)) return false;
    auto& r = g.r;
    g.write(effectiveness, result);
    r.a = matched ? result : 0xff;
    r.f = Registers::Z | Registers::N;
    r.b = primary;
    r.c = secondary;
    r.d = attack;
    r.hl(pos);
    next = g.ret(clocks);
    return true;
}
} // namespace red::routines
