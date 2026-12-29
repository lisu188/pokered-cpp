#include "red/routines.hpp"
#include "arithmetic.hpp"

#include <algorithm>
#include <array>

namespace red::routines {
namespace {
constexpr Word growthRate = 0xd0cb, levelAddress = 0xd127;
constexpr Word coefficientTable = 0x501d;
constexpr Byte multiplyFlags = Registers::Z | Registers::N;
constexpr unsigned multiplyCall = 292, divideCall = 252;

bool validFrame(Game& g) {
    return g.r.sp >= 0xdc20 && g.r.sp <= 0xdffe && g.read(0xffb8) == g.bank;
}

// These scratch buffers are observable to the caller. The shared arithmetic
// routines leave the unadjusted product or quotient in the second buffer.
void storeResult(Game& g, unsigned result, unsigned scratch, Byte remainder, Byte divisor) {
    for (int i = 0; i < 4; ++i) {
        const int shift = 24 - i * 8;
        g.write(Word(0xff95 + i), Byte(result >> shift));
        g.write(Word(0xff9b + i), Byte(scratch >> shift));
    }
    g.write(0xff99, remainder);
    g.write(0xff9a, divisor);
}

struct Effort {
    unsigned root;
    unsigned clocks;
};

Effort effortBonus(unsigned value) {
    // The loop tries squares starting at one. Round up, stopping at 255
    // without multiplying 255 by itself. A zero value still tries one.
    unsigned clocks = 8;
    for (unsigned n = 1; n < 255; ++n) {
        clocks += 52 + 24 + multiplyCall + arithmetic::multiplyClocks(Byte(n)) + 56;
        if (n * n >= value) return {n, clocks + 8};
        clocks += 12;
    }
    return {255, clocks + 56};
}

unsigned individualValue(Word dvs, Byte stat) {
    // Attack, defense, speed and special are packed in successive nibbles.
    // The four low bits of those values form the HP determinant.
    if (stat != 1) return (dvs >> (4 * (5 - stat))) & 15;
    return (dvs >> 9 & 8) | (dvs >> 6 & 4) | (dvs >> 3 & 2) | (dvs & 1);
}

unsigned finishStat(Registers& r, unsigned value) {
    // Leave the flags from the last comparison, even at the 999 cap.
    r.a = hi(Word(value));
    r.compare(4);
    if (!r.carry()) {
        r.a = 0xe7;
        return 32 + 40;
    }
    r.compare(3);
    if (r.carry()) return 48;
    r.a = lo(Word(value));
    r.compare(0xe8);
    if (r.carry()) return 76;
    r.a = 0xe7;
    return 112;
}
} // namespace

bool calculateStat(Game& g, Word& next) {
    auto& r = g.r;
    const Byte stat = r.c;
    const Word record = r.hl();
    if (stat < 1 || stat > 5 || record < 0xc000 || record > 0xdbe0 || !validFrame(g)) return false;
    const Byte level = g.read(levelAddress);
    const auto base = g.read(Word(0xd0b8 + stat));
    const auto dvs = pair(g.read(Word(record + 11)), g.read(Word(record + 12)));
    const auto points = Word(record + 2 * stat);
    const auto effort = r.b ? effortBonus(pair(g.read(Word(points - 1)), g.read(points))) : Effort{};
    const unsigned natural = (base + individualValue(dvs, stat)) * 2;
    const unsigned weighted = natural + effort.root / 4;
    const unsigned product = weighted * level;
    const unsigned scaled = product / 100;
    const bool hp = stat == 1;
    const unsigned adjusted = hp ? scaled + level : scaled;
    const unsigned result = adjusted + (hp ? 10 : 5);

    constexpr std::array<unsigned, 5> selectDV{256, 56, 64, 96, 92};
    unsigned clocks = 156 + (r.b ? 8 : 12) + effort.clocks + 72 + selectDV[stat - 1];
    clocks += 152 + multiplyCall + arithmetic::multiplyClocks(level);
    clocks += 104 + divideCall + arithmetic::divideClocks(scaled, 3);
    clocks += (hp ? 96 : 32) + 44 + 52;
    if (adjusted / 256 != scaled / 256) clocks += 24;
    if (result / 256 != adjusted / 256) clocks += 24;
    auto output = r;
    clocks += finishStat(output, result);
    if (!g.canBatch(clocks)) return false;

    // The final division overwrites all but one word left by the square loop.
    const auto sp = r.sp;
    g.write16(Word(sp - 2), record);
    g.write16(Word(sp - 4), r.de());
    g.write16(Word(sp - 6), r.bc());
    g.write16(Word(sp - 8), 0x3a11);
    g.write16(Word(sp - 10), Word(record + (stat == 2 || stat == 3 ? 11 : 12)));
    g.write16(Word(sp - 12), pair(hi(Word(weighted)), Byte(natural)));
    g.write16(Word(sp - 14), pair(3, stat));
    g.write16(Word(sp - 16), pair(g.bank, multiplyFlags));
    g.write16(Word(sp - 18), 0x38c9);
    if (r.b) g.write16(Word(sp - 20), 0x35e4);
    storeResult(g, std::min(result, 999u), scaled, Byte(product % 100), 100);
    r = output;
    next = g.ret(clocks);
    return true;
}

bool experienceThreshold(Game& g, Word& next) {
    auto& r = g.r;
    const Byte group = g.read(growthRate);
    const Byte level = r.d;
    if (group >= 6 || level > 100 || !validFrame(g)) return false;
    const Word entry = Word(coefficientTable + 4 * group);
    const auto fraction = g.read(entry);
    const Byte numerator = fraction >> 4, denominator = fraction & 15;
    const Byte term = g.read(Word(entry + 1)), slope = g.read(Word(entry + 2));
    const Byte constant = g.read(Word(entry + 3));
    if (!denominator) return false;

    // One four-byte record describes the growth curve. Divide the cubic
    // term before combining terms. Low levels can wrap below zero in 24 bits.
    const unsigned square = level * level;
    const unsigned cubic = square * level * numerator / denominator;
    const unsigned quadratic = square * (term & 0x7f);
    const unsigned linear = level * slope;
    const bool subtract = (term & 0x80) != 0;
    const unsigned partial = (linear - constant + (subtract ? 0u - quadratic : quadratic)) & 0xffffff;
    const unsigned result = (partial + cubic) & 0xffffff;

    // Two calls to square the level, four other multiplies, one divide,
    // and three-byte additions. The positive branch has an extra jump.
    unsigned clocks = 56 + 2 * 72 + 6 * multiplyCall + divideCall;
    clocks += 16 + 36 + 36 + 84 + 28 + 84 + 24 + 64 + 100 + 20 + (subtract ? 12 : 20) + 240 + 16;
    clocks += 3 * arithmetic::multiplyClocks(level) + arithmetic::multiplyClocks(numerator);
    clocks += arithmetic::divideClocks(cubic, 4) + arithmetic::multiplyClocks(term & 0x7f);
    clocks += arithmetic::multiplyClocks(slope);
    if (!g.canBatch(clocks)) return false;

    // Saved terms and the last banked multiply leave a small stack trace.
    const auto sp = r.sp;
    for (int n = 0; n < 3; ++n) {
        const int shift = 16 - n * 8;
        g.write16(Word(sp - 2 - 2 * n), pair(Byte(cubic >> shift), Registers::H));
        g.write16(Word(sp - 8 - 2 * n), pair(Byte(quadratic >> shift), multiplyFlags));
    }
    g.write16(Word(sp - 14), pair(term, multiplyFlags));
    g.write16(Word(sp - 16), 0x4fc0);
    g.write16(Word(sp - 18), Word(entry + 3));
    g.write16(Word(sp - 20), pair(4, Byte(group * 4)));
    g.write16(Word(sp - 22), 0x38b6);
    g.write16(Word(sp - 24), pair(g.bank, Registers::Z));
    g.write16(Word(sp - 26), 0x35e4);
    storeResult(g, result, linear, 0, denominator);
    r.hl(Word(entry + 3));
    r.bc(pair(Byte(cubic >> 16), Registers::H));
    r.a = Byte(partial >> 16);
    r.f = (partial & 0xffff) + (cubic & 0xffff) > 0xffff ? Registers::C : 0;
    r.add(r.b, true);
    next = g.ret(clocks);
    return true;
}
} // namespace red::routines
