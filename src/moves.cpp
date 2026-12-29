#include "red/routines.hpp"
#include "arithmetic.hpp"

#include <algorithm>
#include <array>

namespace red::routines {
namespace {
constexpr Byte lastMove = 165, moveBank = 14;
constexpr Word bankMirror = 0xffb8;
constexpr Word scratch = 0xcd6d;
constexpr Word selected = 0xd11e;

bool outsideCallFrame(Game& g) {
    return g.r.sp < 0xdc10 || g.r.sp > 0xdffe || g.bank != g.read(bankMirror);
}

struct Move {
    // Animation, effect, power, type, accuracy and starting PP.
    std::array<Byte, 6> record;
    Byte pp() const { return record.back(); }

    static constexpr Word address(Byte id) { return Word(0x4000 + 6 * (id - 1)); }
    static constexpr unsigned lookupTime(Byte id) {
        // AddNTimes steps through each preceding record. FarCopyData
        // changes banks twice and transfers the six fields in order.
        return 24 * id + 492;
    }

    static Move load(Game& g, Byte id, Word destination, Word stack) {
        const auto source = address(id);
        const auto prior = g.bank;
        const Byte flags = id == 1 ? Registers::Z | Registers::H : Registers::Z | Registers::N;
        g.write(0xcee9, moveBank);
        g.write16(Word(stack - 2), pair(prior, flags));
        g.write16(Word(stack - 4), 0x00ae);
        g.bank = moveBank;
        Move move{};
        for (int i = 0; i < 6; ++i) {
            move.record[i] = g.read(Word(source + i));
            g.write(Word(destination + i), move.record[i]);
        }
        g.bank = prior;
        return move;
    }
};
}

bool currentMove(Game& g, Word& next) {
    const bool enemy = g.read(0xfff3) != 0;
    const bool testBattle = (g.read(0xd733) & 1) != 0;
    const Byte id = g.read(enemy ? 0xccdd : testBattle ? 0xccd9 : 0xccdc);
    const Word destination = enemy ? 0xcfcc : 0xcfd2;
    const unsigned select = enemy ? 68 : testBattle ? 96 : 108;
    const unsigned clocks = select + 44 + 24 + 8 + 24 + Move::lookupTime(id) + 48 + 24;
    if (!id || id > lastMove || outsideCallFrame(g) || !g.canBatch(clocks)) return false;

    auto& r = g.r;
    g.write(0xd0b5, id);
    Move::load(g, id, destination, Word(r.sp - 2));
    g.write(0xd0b7, 0x2c);
    g.write(0xd0b6, 2);
    r.a = 2;
    r.f = id == 1 ? Registers::Z | Registers::H : Registers::Z | Registers::N;
    r.bc(0);
    r.hl(Word(Move::address(id) + 6));
    r.de(Word(destination + 6));
    // The name lookup has an independent text and character-set routine.
    next = g.call(0x376b, 0x6afb, clocks);
    return true;
}

bool initialPP(Game& g, Word& next) {
    auto& r = g.r;
    const Word moves = r.hl(), output = Word(r.de() + 1);
    // Fall through for unusual overlapping source and destination buffers.
    if (moves < 0xd000 || moves > 0xdafc || (output != 0xcd78 &&
        (output < 0xd000 || output > 0xdafc || (moves < output + 4 && output < moves + 4))) ||
        outsideCallFrame(g)) return false;
    unsigned clocks = 20;
    std::array<Byte, 4> moveset{};
    for (int i = 0; i < 4; ++i) {
        const Byte id = g.read(Word(moves + i));
        if (id > lastMove) return false;
        moveset[i] = id;
        clocks += id ? 248 + Move::lookupTime(id) : 56;
    }
    if (!g.canBatch(clocks)) return false;
    for (int i = 0; i < 4; ++i) {
        const auto id = moveset[i];
        r.a = 0;
        if (id) {
            // Keep the register spill area left by the last nonempty slot.
            g.write16(Word(r.sp - 2), Word(moves + i + 1));
            g.write16(Word(r.sp - 4), Word(output + i - 1));
            g.write16(Word(r.sp - 6), pair(Byte(4 - i), r.c));
            g.write16(Word(r.sp - 8), 0x7491);
            r.a = Move::load(g, id, scratch, Word(r.sp - 8)).pp();
        }
        g.write(Word(output + i), r.a);
    }
    r.hl(Word(moves + 4));
    r.de(Word(output + 3));
    r.b = 0;
    r.f = Registers::Z | Registers::N;
    next = g.ret(clocks);
    return true;
}

bool bonusPP(Game& g, Word& next) {
    auto& r = g.r;
    if (r.de() < 0xc000 || r.de() >= 0xdc00 || r.hl() < 0xc000 || r.hl() >= 0xdc00 ||
        r.hl() == selected || outsideCallFrame(g)) return false;
    const auto base = g.read(r.de());
    const auto packed = g.read(r.hl());
    const auto mode = g.read(selected);
    // Applying a PP Up adds one fifth of the move's base PP, at most
    // seven. Healing restores the full bonus for all the applied PP Ups.
    // The original do-while loop executes 256 times for an unboosted move.
    const bool one = mode == 1;
    const unsigned boosts = packed >> 6;
    const unsigned count = one ? 1 : boosts ? boosts : 256;
    const auto fifth = base / 5;
    const auto bonus = std::min(fifth, 7);
    const auto clocks = 104 + 252 + arithmetic::divideClocks(fifth, 4) + 48 +
                        count * ((one ? 72 : 84) + (fifth >= 8 ? 4 : 0)) + 36 - (one ? 0 : 4);
    if (!g.canBatch(clocks)) return false;

    g.write16(Word(r.sp - 2), r.bc());
    g.write16(Word(r.sp - 4), 0x6656);
    g.write16(Word(r.sp - 6), r.hl());
    g.write16(Word(r.sp - 8), r.de());
    g.write16(Word(r.sp - 10), pair(4, r.c));
    g.write16(Word(r.sp - 12), pair(g.bank, Registers::Z));
    g.write16(Word(r.sp - 14), 0x38c9);
    for (Word buffer : {Word{0xff95}, Word{0xff9b}}) {
        for (int i = 0; i < 3; ++i) g.write(Word(buffer + i), 0);
        g.write(Word(buffer + 3), Byte(fifth));
    }
    g.write(0xff99, Byte(base % 5));
    g.write(0xff9a, 5);
    const auto beforeLast = Byte(packed + (count - 1) * bonus);
    g.write(r.hl(), Byte(beforeLast + bonus));
    r.a = Byte(mode - 1);
    r.f = Byte(Registers::Z | Registers::N | (beforeLast + bonus > 255 ? Registers::C : 0));
    next = g.ret(clocks);
    return true;
}
} // namespace red::routines
