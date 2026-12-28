#pragma once

#include "red/types.hpp"

namespace red {
// The game's calling convention is shared across banks. Keep the low flag
// nibble clear, including when a stack frame is restored with pop AF.
struct Registers {
    static constexpr Byte Z = 0x80, N = 0x40, H = 0x20, C = 0x10;
    Byte a = 1, f = 0xb0, b = 0, c = 0x13, d = 0, e = 0xd8, h = 1, l = 0x4d;
    Word sp = 0xfffe;

    Word af() const { return pair(a, f); }
    Word bc() const { return pair(b, c); }
    Word de() const { return pair(d, e); }
    Word hl() const { return pair(h, l); }
    void af(Word v) { a = hi(v); f = lo(v) & 0xf0; }
    void bc(Word v) { b = hi(v); c = lo(v); }
    void de(Word v) { d = hi(v); e = lo(v); }
    void hl(Word v) { h = hi(v); l = lo(v); }
    Word nextHL() { const Word p = hl(); hl(Word(p + 1)); return p; }
    Word prevHL() { const Word p = hl(); hl(Word(p - 1)); return p; }

    bool zero() const { return (f & Z) != 0; }
    bool carry() const { return (f & C) != 0; }
    static Byte z(Byte v) { return v ? 0 : Z; }
    void add(Byte v, bool withCarry = false) {
        const int c0 = withCarry && carry();
        const int result = a + v + c0;
        f = Byte(z(Byte(result)) | (((a & 15) + (v & 15) + c0 > 15) ? H : 0)
                 | (result > 255 ? C : 0));
        a = Byte(result);
    }
    void compare(Byte v, bool withCarry = false) {
        const int c0 = withCarry && carry();
        f = Byte(N | z(Byte(a - v - c0)) | (((a & 15) < (v & 15) + c0) ? H : 0)
                 | (a < v + c0 ? C : 0));
    }
    void sub(Byte v, bool withCarry = false) {
        const int result = a - v - (withCarry && carry());
        compare(v, withCarry);
        a = Byte(result);
    }
    void andWith(Byte v) { a &= v; f = Byte(z(a) | H); }
    void orWith(Byte v) { a |= v; f = z(a); }
    void xorWith(Byte v) { a ^= v; f = z(a); }
    void addHL(Word v) {
        const unsigned sum = unsigned(hl()) + v;
        f = Byte((f & Z) | (((hl() & 4095) + (v & 4095) > 4095) ? H : 0)
                 | (sum > 65535 ? C : 0));
        hl(Word(sum));
    }
    Word offsetSP(Byte v) {
        f = Byte((((sp & 15) + (v & 15) > 15) ? H : 0) | (lo(sp) + v > 255 ? C : 0));
        return Word(sp + signedByte(v));
    }
    Byte inc(Byte v) {
        f = Byte((f & C) | z(Byte(v + 1)) | ((v & 15) == 15 ? H : 0));
        return Byte(v + 1);
    }
    Byte dec(Byte v) {
        f = Byte((f & C) | N | z(Byte(v - 1)) | ((v & 15) == 0 ? H : 0));
        return Byte(v - 1);
    }
    void decimalAdjust() {
        int correction = 0;
        bool c0 = carry();
        if (f & N) {
            if (c0) correction += 0x60;
            if (f & H) correction += 6;
            a = Byte(a - correction);
        } else {
            if (c0 || a > 0x99) { correction += 0x60; c0 = true; }
            if ((f & H) || (a & 15) > 9) correction += 6;
            a = Byte(a + correction);
        }
        f = Byte((f & N) | z(a) | (c0 ? C : 0));
    }
    void complement() { a = Byte(~a); f |= N | H; }
    void setCarry() { f = Byte((f & Z) | C); }
    void flipCarry() { f = Byte((f & Z) | ((f & C) ^ C)); }
    void testBit(Byte v, unsigned bit) { f = Byte((f & C) | H | z(Byte(v & (1u << bit)))); }
    Byte shifted(Byte result, bool out) {
        f = Byte(z(result) | (out ? C : 0));
        return result;
    }
    Byte rlc(Byte v) { return shifted(Byte((v << 1) | (v >> 7)), v & 128); }
    Byte rrc(Byte v) { return shifted(Byte((v >> 1) | (v << 7)), v & 1); }
    Byte rl(Byte v) { return shifted(Byte((v << 1) | int(carry())), v & 128); }
    Byte rr(Byte v) { return shifted(Byte((v >> 1) | (carry() ? 128 : 0)), v & 1); }
    Byte sla(Byte v) { return shifted(Byte(v << 1), v & 128); }
    Byte sra(Byte v) { return shifted(Byte((v >> 1) | (v & 128)), v & 1); }
    Byte swap(Byte v) { return shifted(Byte((v >> 4) | (v << 4)), false); }
    Byte srl(Byte v) { return shifted(Byte(v >> 1), v & 1); }
};
} // namespace red
