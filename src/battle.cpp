#include "red/routines.hpp"

namespace red::routines {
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
