#include "red/routines.hpp"
#include "arithmetic.hpp"

#include <algorithm>
#include <bit>

namespace red::routines {
bool divideBytes(Game& g, Word& next) {
    constexpr Word dividend = 0xffe5, divisor = 0xffe6, quotient = 0xffe7;
    const auto a = g.read(dividend), b = g.read(divisor);
    const Byte result = b ? Byte(a / b) : 0;
    const unsigned clocks = b ? 116 + 56 * result : 92;
    if (!g.canBatch(clocks)) return false;
    auto& r = g.r;
    g.write16(Word(r.sp - 2), r.hl());
    g.write(quotient, result);
    if (b) {
        // The last failed subtraction leaves its flags and wrapped remainder.
        r.a = Byte(a % b);
        r.sub(b);
    } else {
        r.a = 0;
        r.andWith(r.a);
    }
    next = g.ret(clocks);
    return true;
}

bool divide(Game& g, Word& next) {
    auto& r = g.r;
    const unsigned bytes = r.b;
    const auto divisor = g.read(0xff99);
    if (!divisor || bytes < 1 || bytes > 4) return false;

    std::uint32_t dividend = 0;
    for (unsigned i = 0; i < bytes; ++i)
        dividend = (dividend << 8) | g.read(Word(0xff95 + i));
    const auto quotient = dividend / divisor;
    const unsigned clocks = arithmetic::divideClocks(quotient, bytes);
    if (!g.canBatch(clocks)) return false;

    // The one-byte entry stops before shifting down the divisor. It
    // returns the untouched second input byte in the remainder slot.
    const Byte remainder = bytes == 1 ? g.read(0xff96) : Byte(dividend % divisor);
    for (int i = 0; i < 4; ++i) {
        const auto digit = Byte(quotient >> (24 - 8 * i));
        g.write(Word(0xff95 + i), digit);
        g.write(Word(0xff9b + i), digit);
    }
    g.write(0xff99, remainder);
    g.write(0xff9a, bytes == 1 ? 0 : divisor);
    r.a = Byte(quotient >> 24);
    r.b = 1;
    r.c = bytes == 1 ? divisor : 0;
    r.d = bytes == 1 ? remainder : Byte(remainder - divisor);
    r.e = bytes == 1 ? 9 : 1;
    r.f = Registers::Z | Registers::N;
    next = g.ret(clocks);
    return true;
}

bool multiply(Game& g, Word& next) {
    // Big-endian 24 by 8 bit multiplication. Keep the high byte of the
    // penultimate partial product in C and both copies of the final result.
    const Byte multiplier = g.read(0xff99);
    const unsigned clocks = arithmetic::multiplyClocks(multiplier);
    if (!g.canBatch(clocks)) return false;
    const auto multiplicand = (unsigned(g.read(0xff96)) << 16) |
                              (unsigned(g.read(0xff97)) << 8) | g.read(0xff98);
    const auto product = multiplicand * multiplier;
    if (multiplier) {
        auto prior = multiplier - std::bit_floor(multiplier);
        g.r.c = Byte((multiplicand * prior) >> 24);
    }
    for (int i = 0; i < 4; ++i) {
        const Byte part = Byte(product >> (24 - 8 * i));
        g.write(Word(0xff95 + i), part);
        g.write(Word(0xff9b + i), part);
    }
    g.write(0xff99, 0);
    g.r.a = Byte(product >> 24);
    g.r.b = 0;
    g.r.f = Registers::Z | Registers::N;
    next = g.ret(clocks);
    return true;
}

bool countBits(Game& g, Word& next) {
    auto& r = g.r;
    const auto count = r.b;
    const unsigned clocks = 40 + 352 * count;
    if (!count || count > 64 || unsigned(r.hl()) + count > 0xe000 || !g.canBatch(clocks))
        return false;
    unsigned total = 0;
    Byte last = 0;
    for (int i = 0; i < count; ++i) {
        last = g.read(r.nextHL());
        total += std::popcount(last);
    }
    r.a = r.c = Byte(total);
    r.b = r.d = r.e = 0;
    r.f = Byte(Registers::Z | Registers::N | (!r.a && (last & 128) ? Registers::C : 0));
    g.write(0xd11e, r.a);
    next = g.ret(clocks);
    return true;
}

bool addStrides(Game& g, Word& next) {
    auto& r = g.r;
    const bool name = g.pc == 0x3a7d && r.a;
    const unsigned clocks = 24 + 24 * r.a + (name ? 12 : 0);
    if (!g.canBatch(clocks)) return false;
    if (name) r.bc(11);
    if (r.a) {
        const unsigned result = r.hl() + r.a * r.bc();
        const bool carried = Word(result) < r.bc();
        r.hl(Word(result));
        r.a = 0;
        r.f = Byte(Registers::Z | Registers::N | (carried ? Registers::C : 0));
    } else {
        r.f = Registers::Z | Registers::H;
    }
    next = g.ret(clocks);
    return true;
}

bool checksum(Game& g, Word& next) {
    // Long checksums span several frames. Process at most 256 bytes at a
    // time and allow the ordinary translation to resume on an interrupt.
    auto& r = g.r;
    const bool start = g.pc == 0x7856;
    const unsigned n = std::min<unsigned>(256, r.bc());
    const bool last = n == r.bc();
    const unsigned clocks = (start ? 8 : 0) + 44 * n + (last ? 20 : 0);
    if (!n || r.hl() < 0xa000 || r.hl() + n > 0xc000 || !g.canBatch(clocks)) return false;
    if (start) r.d = 0;
    for (unsigned i = 0; i < n; ++i) r.d += g.read(r.nextHL());
    r.bc(Word(r.bc() - n));
    if (last) {
        r.a = Byte(~r.d);
        r.f = Registers::Z | Registers::N | Registers::H;
        next = g.ret(clocks);
    } else {
        r.a = r.b | r.c;
        r.f = 0;
        next = g.go(0x7858, clocks);
    }
    return true;
}
} // namespace red::routines
