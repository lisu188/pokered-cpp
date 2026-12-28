#include "red/routines.hpp"

#include <algorithm>
#include <bit>

namespace red::routines {
namespace {
constexpr Word battlePP = 0xd02d, partyPP = 0xd188;
constexpr Word enemyBattlePP = 0xcffe, enemyPartyPP = 0xd8c1;
constexpr Word playerMove = 0xcc2e, playerSlot = 0xcc2f;
constexpr Word enemyMove = 0xcce2, enemySlot = 0xcfe8;
constexpr Word partyStride = 44;
}

bool consumePP(Game& g, Word& next) {
    constexpr Byte struggle = 0xa5;
    constexpr Word status1 = 0xd062, status2 = 0xd063, status3 = 0xd064;
    auto& r = g.r;
    if (r.de() < 0xc000 || r.de() >= 0xe000) return false;
    const Byte move = g.read(r.de());
    const Byte lock = g.read(status1) & 7;
    const bool charging = (g.read(status2) & 0x40) != 0;
    const bool transformed = (g.read(status3) & 8) != 0;
    const Byte slot = g.read(playerSlot), index = g.read(playerMove);
    if (slot >= 6 || index >= 4) return false;

    // Struggle has no PP. Do not charge a second time for a continuing
    // attack. A transformed combatant uses only its temporary move list.
    unsigned clocks = 364 + 24 * slot;
    if (move == struggle) clocks = 36;
    else if (lock) clocks = 72;
    else if (charging) clocks = 92;
    else if (transformed) clocks = 224;
    if (!g.canBatch(clocks)) return false;
    if (move == struggle) {
        r.a = move;
        r.compare(struggle);
    } else if (lock || charging) {
        r.a = lock;
        r.hl(status2);
        r.f = Registers::H;
    } else {
        // The PP Up count shares the high two bits. This revision
        // decrements the packed byte directly, including wraparound.
        r.bc(index);
        r.f = 0;
        r.hl(Word(battlePP + index));
        g.write(r.hl(), r.dec(g.read(r.hl())));
        if (transformed) {
            r.a = g.read(status3);
            r.testBit(r.a, 3);
            g.write16(Word(r.sp - 2), 0x4014);
        } else {
            r.a = index;
            r.hl(Word(partyPP + slot * partyStride + index));
            g.write(r.hl(), r.dec(g.read(r.hl())));
            g.write16(Word(r.sp - 2), 0x4026);
        }
    }
    next = g.ret(clocks);
    return true;
}

bool refundPP(Game& g, Word& next) {
    const bool enemy = g.read(0xfff3) != 0;
    const Byte slot = g.read(enemy ? enemySlot : playerSlot);
    const Byte index = g.read(enemy ? enemyMove : playerMove);
    const unsigned clocks = (enemy ? 296 : 248) + 24 * slot;
    if (slot >= 6 || index >= 4 || !g.canBatch(clocks)) return false;
    const Word current = Word((enemy ? enemyBattlePP : battlePP) + index);
    const Word first = enemy ? enemyPartyPP : partyPP;
    const Word persistent = Word(first + slot * partyStride + index);
    auto& r = g.r;
    r.a = r.f = 0;
    r.bc(partyStride);
    r.de(first);
    r.hl(persistent);
    g.write(current, r.inc(g.read(current)));
    g.write16(Word(r.sp - 2), 0x63a3);
    g.write(persistent, r.inc(g.read(persistent)));
    next = g.ret(clocks);
    return true;
}

bool resetStatStages(Game& g, Word& next) {
    auto& r = g.r;
    constexpr unsigned clocks = 212;
    if (r.hl() < 0xc000 || r.hl() > 0xdff8 || !g.canBatch(clocks)) return false;
    for (int i = 0; i < 8; ++i) g.write(r.nextHL(), r.a);
    r.b = 0;
    r.f = Byte(Registers::Z | Registers::N | (r.f & Registers::C));
    next = g.ret(clocks);
    return true;
}

namespace {
// HP values on a combatant are big-endian. The animation buffer uses
// the opposite byte order for maximum, current and new HP.
constexpr Word playerHP = 0xd015, opponentHP = 0xcfe6;
constexpr Word maxHP = 0xcee9, oldHP = 0xceeb, newHP = 0xceed;
Word readHP(Game& g, Word address) {
    return pair(g.read(address), g.read(Word(address + 1)));
}

void updateHP(Game& g, Word address, Word maximum, Word hp, Word result) {
    g.write16(maxHP, maximum);
    g.write16(oldHP, hp);
    g.write16(newHP, result);
    g.write(address, hi(result));
    g.write(Word(address + 1), lo(result));
}
} // namespace

// Burn, poison and Leech Seed use the same end-of-turn damage step.
// Toxic increases its counter before multiplying. The selected side also
// determines which persistent counter the other effects will read.
bool residualDamage(Game& g, Word& next) {
    auto& r = g.r;
    const Word at = r.hl();
    if (at != playerHP && at != opponentHP) return false;
    const Word hp = readHP(g, at), maximum = readHP(g, Word(at + 14));
    if (maximum >= 1024) return false;
    const bool enemy = g.read(0xfff3) != 0;
    const Word counter = enemy ? 0xd071 : 0xd06c;
    const bool toxic = (g.read(enemy ? 0xd069 : 0xd064) & 1) != 0;
    // The original loop counts down in eight bits. A wrap to zero runs
    // all 256 additions and writes zero to the stored counter.
    const unsigned factor = toxic ? 1u + g.read(counter) : 1u;
    const Word damage = Word(std::max(1, maximum / 16) * factor);
    const Word remaining = hp >= damage ? Word(hp - damage) : 0;
    const unsigned clocks = 388 + (enemy ? 20 : 0) + (toxic ? 32 + 24 * factor : 0)
                              + (hp < damage ? 48 : 0);
    if (!g.canBatch(clocks)) return false;
    if (toxic) g.write(counter, Byte(factor));
    g.push(at);
    g.write16(Word(r.sp - 2), at);
    updateHP(g, at, maximum, hp, remaining);
    r.de(counter);
    r.bc(damage);
    if (hp < damage) {
        r.hl(Word(at + 1));
        r.xorWith(r.a);
    } else {
        r.a = hi(hp);
        r.f = lo(hp) < lo(damage) ? Registers::C : 0;
        r.sub(hi(damage), true);
    }
    // Preserve the call to the animated HP bar, which may wait for input
    // or an interrupt. The caller restores the saved HP pointer afterwards.
    next = g.go(0x449e, clocks);
    return true;
}

bool trainerPotion(Game& g, Word& next) {
    auto& r = g.r;
    const Word hp = readHP(g, opponentHP);
    const Word maximum = readHP(g, Word(opponentHP + 14));
    const Word healed = Word(hp + r.b);
    const bool capped = healed > maximum;
    const Word result = std::min(maximum, healed);
    const unsigned clocks = 252 + (lo(hp) + r.b > 255 ? 24 : 0) + (capped ? 76 : 0);
    if (!g.canBatch(clocks)) return false;
    g.write(0xcf05, r.a);
    updateHP(g, opponentHP, maximum, hp, result);
    r.b = hi(healed);
    r.de(Word(opponentHP + 14));
    r.hl(Word(opponentHP + (capped ? 0 : 1)));
    r.a = hi(maximum);
    r.f = lo(maximum) < lo(healed) ? Registers::C : 0;
    r.sub(r.b, true);
    if (capped) r.a = hi(maximum);
    next = g.go(0x6718, clocks);
    return true;
}

bool storePlayerHealth(Game& g, Word& next) {
    const Byte slot = g.read(playerSlot);
    const unsigned clocks = 356 + 24 * slot;
    if (slot >= 6 || !g.canBatch(clocks)) return false;
    // Copy the active HP, level byte and status back to the party record.
    const Word to = Word(0xd16c + slot * partyStride);
    auto& r = g.r;
    g.write16(Word(r.sp - 2), 0x4d4f);
    for (int i = 0; i < 4; ++i) g.write(Word(to + i), g.read(Word(playerHP + i)));
    r.af(Registers::Z);
    r.bc(0);
    r.de(Word(to + 4));
    r.hl(Word(playerHP + 4));
    next = g.ret(clocks);
    return true;
}

bool clearVolatileStatus(Game& g, Word& next) {
    auto& r = g.r;
    constexpr unsigned clocks = 88;
    if (r.hl() < 0xc000 || r.hl() > 0xdffd || !g.canBatch(clocks)) return false;
    const Word at = r.hl();
    g.write(at, g.read(at) & 0x7f);
    g.write(Word(at + 1), g.read(Word(at + 1)) & 0x78);
    r.hl(Word(at + 2));
    r.a = g.read(r.hl());
    r.andWith(0xf8);
    g.write(r.hl(), r.a);
    next = g.ret(clocks);
    return true;
}

bool restoreBattleStats(Game& g, Word& next) {
    auto& r = g.r;
    constexpr unsigned clocks = 340;
    if (r.hl() < 0xc000 || r.hl() > 0xdff8 || r.de() < 0xc000 ||
        r.de() > 0xdff8 || !g.canBatch(clocks)) return false;
    // Attack, Defense, Speed and Special are two bytes each.
    for (int i = 0; i < 8; ++i) {
        r.a = g.read(r.nextHL());
        g.write(r.de(), r.a);
        r.de(Word(r.de() + 1));
    }
    r.b = 0;
    r.f = Byte(Registers::Z | Registers::N | (r.f & Registers::C));
    next = g.ret(clocks);
    return true;
}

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
