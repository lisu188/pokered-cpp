#include "red/game.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace red;
namespace {
constexpr Word sentinel = 0xfeff;
std::mt19937 randomBytes{0x4017};
Byte arbitrary() { return Byte(randomBytes()); }
int tests = 0;

template<class Setup>
void compare(Byte bank, Word address, int cases, Setup setup) {
    auto base = std::make_unique<Game>(translatedProgram());
    std::generate(base->ram.begin(), base->ram.end(), arbitrary);
    std::generate(base->sram.begin(), base->sram.end(), arbitrary);
    std::generate(base->high.begin(), base->high.end(), arbitrary);
    for (int i = 0; i < cases; ++i) {
        auto actual = std::make_unique<Game>(*base);
        auto& g = *actual;
        g.bank = bank;
        g.pc = address;
        g.r.af(Word(randomBytes()));
        g.r.bc(Word(randomBytes()));
        g.r.de(Word(randomBytes()));
        g.r.hl(Word(randomBytes()));
        g.r.sp = 0xdff0;
        g.keys = arbitrary();
        g.advance(arbitrary());
        g.push(sentinel);
        setup(g, i);
        auto reference = std::make_unique<Game>(g);
        auto& expected = *reference;
        expected.useNative = false;
        const Tick start = g.now;
        g.runUntil(start + 300'000, sentinel);
        expected.runUntil(start + 300'000, sentinel);
        const auto& a = g.r;
        const auto& b = expected.r;
        if (g.pc != sentinel || expected.pc != sentinel || !g.nativeCalls ||
            a.af() != b.af() || a.bc() != b.bc() || a.de() != b.de() || a.hl() != b.hl() ||
            a.sp != b.sp || g.bank != expected.bank || g.ram != expected.ram ||
            g.high != expected.high || g.sram != expected.sram || g.now != expected.now ||
            g.display.objects != expected.display.objects || g.interrupts != expected.interrupts ||
            g.read(0xff00) != expected.read(0xff00) || g.read(0xff46) != expected.read(0xff46)) {
            std::ostringstream error;
            error << std::hex << int(bank) << ':' << address << std::dec << " case " << i
                  << " native calls " << g.nativeCalls << " expected " << expected.now - start
                  << " clocks, got " << g.now - start << "\n  native    " << g.describe()
                  << "\n  generated " << expected.describe();
            for (int n = 0; n < 128; ++n)
                if (g.high[n] != expected.high[n])
                    error << "\n  high " << std::hex << 0xff80 + n << ' ' << int(g.high[n])
                          << " != " << int(expected.high[n]);
            throw std::runtime_error(error.str());
        }
        ++tests;
    }
}
} // namespace

int main() try {
    auto keep = [](Game&, int) {};
    compare(1, 0x015f, 256, [](Game& g, int n) { g.keys = Byte(n); });
    compare(1, 0xff80, 8, keep);
    for (Word pc : {0x0e65, 0x0e6f, 0x0e79, 0x0e85})
        compare(1, pc, 256, [](Game& g, int n) {
            g.r.de(0xd35f);
            g.write(0xd35f, Byte(n));
            g.r.a = Byte(n % 50 + 1);
        });
    compare(1, 0x0c15, 256, [](Game& g, int n) {
        g.write16(0xd530, 0x1735);
        g.write(0xcfc6, Byte(n));
    });
    for (Word table : {0x0c7e, 0x0ca0}) {
        compare(1, 0x0c4a, 1024, [table](Game& g, int n) {
            g.r.hl(table);
            g.write(0xd367, n & 256 ? 17 : 3);
            g.write(0xcf0e, Byte(n));
            g.write(0xcfc6, n & 512 ? (n & 256 ? 5 : 0x2e) : 0x20);
        });
    }
    // Forest movement depends on a scan through the next region of code.
    if (translatedProgram().data[0x0dca] != 0xff)
        throw std::runtime_error("Missing collision scan end marker");
    compare(15, 0x6e19, 1024, [](Game& g, int n) {
        g.write(0xd12b, n >= 768 ? 4 : 0);
        g.write(0xd356, Byte(n));
        for (int i = 0; i < 4; ++i) {
            const Word value = n < 256 ? Word(randomBytes() % 999 + 1)
                                     : Word((n < 512 ? 887 : 996) + i);
            g.write(Word(0xd025 + 2 * i), hi(value));
            g.write(Word(0xd026 + 2 * i), lo(value));
        }
    });
    compare(1, 0x366b, 1024, [](Game& g, int n) {
        g.write(0xffe5, Byte(n));
        g.write(0xffe6, n < 768 ? Byte(n >> 8) : arbitrary());
    });
    compare(4, 0x7a8f, 512, keep);
    compare(3, 0x4000, 512, [](Game& g, int n) {
        g.write(0xfff8, n % 256 == 15 ? 0 : Byte(n));
        g.write(0xffb1, arbitrary());
        g.write(0xd730, n < 256 ? 0 : 32);
        g.write(0xcd6b, n % 2 ? arbitrary() : 0);
    });
    compare(6, 0x4e36, 16, [](Game& g, int n) {
        g.write(0xd13a, Byte(n / 2));
        g.write(0xd730, n % 2 ? 0xff : 0xdf);
    });
    compare(6, 0x4df1, 12, [](Game& g, int n) {
        g.write(0xd732, Byte(n > 0));
        g.write(0xda42, Byte(n == 1));
        g.write(0xda45, n < 3 ? 17 : 59);
        g.write(0xda44, n < 4 ? 12 : 59);
        g.write(0xda43, n < 5 ? 13 : 59);
        g.write(0xda41, n < 6 ? 14 : 254);
    });
    compare(3, 0x7669, 768, [](Game& g, int n) {
        g.r.hl(Word(0xc0fe + (n & 3)));
        g.r.b = Byte(n / 256);
        g.r.c = Byte(n);
    });
    compare(3, 0x4e04, 400, [](Game& g, int n) {
        const Word list = n % 2 ? 0xd31d : 0xd53a;
        const Byte capacity = n % 2 ? 20 : 50;
        const Byte count = n < 2 ? 0 : (n < 100 ? capacity : Byte(2 + n % (capacity - 2)));
        g.r.hl(list);
        g.write(list, count);
        g.write(0xcf91, n % 4 < 2 ? 100 : 1);
        g.write(0xcf96, n % 8 < 4 ? 1 : 75);
        for (int i = 0; i < count; ++i) {
            g.write(Word(list + 1 + 2 * i), Byte(i + 1));
            g.write(Word(list + 2 + 2 * i), 50);
        }
        if (n >= 100 && count > 2 && n % 16 >= 14) {
            g.write(Word(list + 3), 1);
            g.write(Word(list + 4), 20);
        }
        g.write(Word(list + 1 + 2 * count), 0xff);
    });
    compare(3, 0x78a8, 24, [](Game& g, int n) {
        g.r.b = Byte(n + 1);
        for (int i = 0; i < 20; ++i) {
            g.write(Word(0xd31e + 2 * i), Byte(i + 1));
            g.write(Word(0xd31f + 2 * i), Byte((i + 1) * 2));
        }
        g.write(0xd346, 0xff);
    });
    compare(15, 0x464f, 12, [](Game& g, int n) {
        g.write(0xd89c, Byte(n % 6 + 1));
        if (n < 6) for (int i = 0; i <= n; ++i) g.write16(Word(0xd8a5 + 44 * i), 0);
    });
    compare(15, 0x6449, 1024, [](Game& g, int n) {
        g.write(0xcfcf, Byte(n & 31));
        g.write(0xd019, Byte(n >> 5));
        g.write(0xd01a, arbitrary() & 31);
    });
    compare(1, 0x3df9, 256, [](Game& g, int n) { g.r.hl(0xcf1d); g.r.e = Byte(n); });
    compare(13, 0x7d41, 768, [](Game& g, int n) {
        g.write(0xff99, Byte(n));
        for (Word p = 0xff96; p <= 0xff98; ++p)
            g.write(p, n < 256 ? 0 : (n < 512 ? 255 : arbitrary()));
    });
    compare(1, 0x2b7f, 128, [](Game& g, int n) {
        g.r.hl(0xd2f7);
        g.r.b = Byte(n % 64 + 1);
        if (n >= 64) std::fill_n(g.ram.begin() + 0x12f7, 64, Byte(0xff));
    });
    for (const Word pc : {0x3a7d, 0x3a87})
        compare(1, pc, 256, [](Game& g, int n) { g.r.a = Byte(n); });
    compare(28, 0x7856, 10, [](Game& g, int n) {
        constexpr std::array<Word, 10> sizes{1, 2, 12, 255, 256, 257, 512, 2048, 2955, 4000};
        g.ramEnabled = true;
        g.ramBank = 1;
        g.r.hl(0xa000);
        g.r.bc(sizes[n]);
    });
    std::cout << tests << " native/generated routine comparisons passed.\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
