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
void compare(Byte bank, Word address, int cases, Setup setup, Word stop = sentinel,
             bool singleCall = false) {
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
        const auto deadline = start + (singleCall ? 1'000'000 : 300'000);
        g.runUntil(deadline, stop);
        expected.runUntil(deadline, stop);
        const auto& a = g.r;
        const auto& b = expected.r;
        if (g.pc != stop || expected.pc != stop || !g.nativeCalls ||
            (singleCall && g.nativeCalls != 1) ||
            a.af() != b.af() || a.bc() != b.bc() || a.de() != b.de() || a.hl() != b.hl() ||
            a.sp != b.sp || g.bank != expected.bank || g.ram != expected.ram ||
            g.high != expected.high || g.sram != expected.sram || g.now != expected.now ||
            g.ramBank != expected.ramBank || g.ramEnabled != expected.ramEnabled ||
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
            for (int n = 0; n < 0x2000; ++n)
                if (g.ram[n] != expected.ram[n]) {
                    error << "\n  RAM " << std::hex << 0xc000 + n << ' ' << int(g.ram[n])
                          << " != " << int(expected.ram[n]);
                    break;
                }
            throw std::runtime_error(error.str());
        }
        ++tests;
    }
}
} // namespace

int main() try {
    auto keep = [](Game&, int) {};
    compare(15, 0x6abe, 165 * 3, [](Game& g, int n) {
        g.write(0xffb8, g.bank);
        g.write(0xfff3, Byte(n / 165 == 1));
        g.write(0xd733, Byte(n / 165 == 2));
        g.write(n < 165 ? 0xccdc : n < 330 ? 0xccdd : 0xccd9, Byte(1 + n % 165));
    }, 0x376b);
    compare(3, 0x7476, 165 * 5, [](Game& g, int n) {
        g.write(0xffb8, g.bank);
        g.r.hl(0xd173);
        g.r.de(n % 2 ? 0xd187 : 0xcd77);
        for (int i = 0; i < 4; ++i)
            g.write(Word(g.r.hl() + i), i < n / 165 ? Byte((n + i * 31) % 165 + 1) : 0);
    });
    compare(3, 0x6642, 256 * 4 * 3, [](Game& g, int n) {
        g.write(0xffb8, g.bank);
        g.r.hl(0xcd73);
        g.r.de(0xcd72);
        g.write(0xd11e, Byte(n / 1024));
        g.write(g.r.hl(), Byte((n / 256 % 4) * 64 + (arbitrary() & 63)));
        g.write(g.r.de(), Byte(n));
    });
    constexpr Byte types[]{0, 1, 2, 3, 4, 5, 7, 8, 20, 21, 22, 23, 24, 25, 26};
    compare(15, 0x63a5, 15 * 15 * 15 * 2, [&](Game& g, int n) {
        g.write(0xffb8, g.bank);
        const auto type = types[n % 15];
        const bool enemy = n >= 15 * 15 * 15;
        g.write(0xfff3, Byte(enemy));
        g.write(enemy ? 0xcfcf : 0xcfd5, type);
        const Word attacker = enemy ? 0xcfea : 0xd019;
        const Word target = enemy ? 0xd019 : 0xcfea;
        g.write(attacker, types[n / 15 % 15]);
        g.write(Word(attacker + 1), (n & 2) ? type : types[n / 225 % 15]);
        g.write(target, types[n / 15 % 15]);
        g.write(Word(target + 1), types[n / 225 % 15]);
        if (n % 7 == 0) g.write16(0xd0d7, 0);
        if (n % 7 == 1) g.write16(0xd0d7, 0x0100);
    });
    for (Word pc : {0x787b, 0x7a84, 0x7ab8, 0x7a7f, 0x7863, 0x7a4b}) {
        compare(28, pc, 24, [pc](Game& g, int n) {
            g.ramEnabled = true;
            g.ramBank = Byte(2 + n % 2);
            g.write(0xd5a0, Byte(n % 12 | (n >= 12 ? 0x80 : 0)));
            g.write(0xda80, Byte(n % 21));
            if (pc == 0x7ab8) g.r.hl(Word(0xcd3d + n));
            if (pc == 0x7a7f) g.r.hl(Word(0xa000 + n % 6 * 0x462));
        }, pc == 0x7a4b ? 0x7856 : sentinel);
    }
    for (Word pc : {0x5dcf, 0x5e75}) {
        compare(15, pc, 2048, [pc](Game& g, int n) {
            const bool enemy = pc == 0x5e75;
            g.write(0xd05e, 0);
            g.write(enemy ? 0xcfce : 0xcfd4, Byte(n));
            g.write(enemy ? 0xcfcf : 0xcfd5, n & 1 ? 0x13 : 0x14);
            g.write(enemy ? 0xd064 : 0xd069, Byte((n >> 1) & 6));
            for (Word addr : {0xcff6, 0xcff8, 0xcffc, 0xd025, 0xd027, 0xd02b}) {
                const Word stat = n % 23 == 0 ? 1 : Word(randomBytes() % (n & 2 ? 1000 : 256));
                g.write(addr, hi(stat));
                g.write(Word(addr + 1), lo(stat));
            }
        });
    }
    auto setDamage = [](Game& g, int amount) {
        g.write(0xd0d7, hi(Word(amount)));
        g.write(0xd0d8, lo(Word(amount)));
    };
    compare(15, 0x6687, 2, setDamage);
    compare(15, 0x6687, 998, [&](Game& g, int n) { setDamage(g, n + 2); }, 0x6e9b);
    auto chooseRoll = [](Game& g, int roll) {
        g.write(0xffb8, 15);
        g.r.a = Byte((roll << 1) | (roll >> 7));
        g.r.hl(0xd0d8);
        g.write(0xff96, 0);
        const auto value = Word(randomBytes() % 1000);
        g.write(0xff97, hi(value));
        g.write(0xff98, lo(value));
    };
    compare(15, 0x669f, 217, chooseRoll, 0x669c);
    compare(15, 0x669f, 39 * 16, [&](Game& g, int n) { chooseRoll(g, 217 + n % 39); });
    auto prepareHit = [](Game& g, int n, Byte effect) {
        g.write(0xffb8, 15);
        g.write(0xfff3, Byte(n & 1));
        g.write((n & 1) ? 0xcfcd : 0xcfd3, effect);
        const Word previous = n % 4 == 0 ? 0 : n % 4 == 1 ? Word(800 + n % 256) :
                              n % 4 == 2 ? Word(n % 256) : Word(randomBytes());
        g.write(0xd0d7, hi(previous));
        g.write(0xd0d8, lo(previous));
        g.r.c = n % 7 == 0 ? 1 : Byte(1 + arbitrary() % 255);
        if (n % 11 == 0) g.r.d = 0;
        if (n % 13 == 0) {
            g.r.b = g.r.d = g.r.e = 255;
            g.r.c = 1;
        }
    };
    compare(15, 0x5f65, 4096, [&](Game& g, int n) {
        constexpr Byte effects[]{0, 7, 0x1d, 0x1e, 9, 0x29, 0x23};
        prepareHit(g, n, effects[n % 7]);
    });
    compare(15, 0x5f65, 32, [&](Game& g, int n) { prepareHit(g, n, 0x26); }, 0x6016);
    compare(15, 0x443d, 4096, [](Game& g, int n) {
        const bool enemy = n & 1;
        const Word at = enemy ? 0xcfe6 : 0xd015;
        const Word max = Word(n / 4);
        const Word hp = n & 4 ? Word(max / 3) : Word(max % 31);
        g.r.hl(at);
        g.write(at, hi(hp));
        g.write(Word(at + 1), lo(hp));
        g.write(Word(at + 14), hi(max));
        g.write(Word(at + 15), lo(max));
        g.write(0xfff3, Byte(enemy));
        g.write(enemy ? 0xd069 : 0xd064, Byte(n / 2));
        g.write(enemy ? 0xd071 : 0xd06c, n % 17 ? Byte(n / 32 % 16) : 255);
    }, 0x44f6);
    compare(14, 0x66da, 2048, [](Game& g, int n) {
        const Word hp = Word(n / 2);
        const Word max = Word(hp + ((n & 1) ? 128 : n % 39));
        g.r.b = Byte(n);
        g.write(0xcfe6, hi(hp));
        g.write(0xcfe7, lo(hp));
        g.write(0xcff4, hi(max));
        g.write(0xcff5, lo(max));
    }, 0x6718);
    compare(15, 0x4d43, 192, [](Game& g, int n) {
        g.write(0xcc2f, Byte(n % 6));
        for (Word p = 0xd015; p <= 0xd018; ++p) g.write(p, arbitrary());
    });
    compare(4, 0x7a37, 512, [](Game& g, int n) {
        const Word at = n & 1 ? 0xd062 : 0xd067;
        g.r.hl(at);
        for (int i = 0; i < 3; ++i) g.write(Word(at + i), Byte(n / 2 + i));
    });
    compare(4, 0x7a4a, 256, [](Game& g, int n) {
        g.r.hl(Word(0xcc00 + n));
        g.r.de(Word(0xcd00 - n));
    });
    compare(26, 0x4000, 6 * 4 * 5 * 16, [](Game& g, int n) {
        const Byte slot = Byte(n % 6), index = Byte(n / 6 % 4);
        const int branch = n / 24 % 5;
        g.r.de(0xccdc);
        g.write(g.r.de(), branch == 1 ? 0xa5 : 0x0a);
        g.write(0xd062, Byte((arbitrary() & 0xf8) | (branch == 2 ? 3 : 0)));
        g.write(0xd063, Byte((arbitrary() & 0xbf) | (branch == 3 ? 0x40 : 0)));
        g.write(0xd064, Byte((arbitrary() & 0xf7) | (branch == 4 ? 8 : 0)));
        g.write(0xcc2f, slot);
        g.write(0xcc2e, index);
        g.write(Word(0xd02d + index), Byte((n / 120) * 17));
        g.write(Word(0xd188 + slot * 44 + index), arbitrary());
    });
    compare(15, 0x6373, 6 * 4 * 2 * 16, [](Game& g, int n) {
        const bool enemy = n % 2;
        const Byte slot = Byte(n / 2 % 6), index = Byte(n / 12 % 4);
        g.write(0xfff3, Byte(enemy));
        g.write(enemy ? 0xcfe8 : 0xcc2f, slot);
        g.write(enemy ? 0xcce2 : 0xcc2e, index);
        g.write(Word((enemy ? 0xcffe : 0xd02d) + index), arbitrary());
        g.write(Word((enemy ? 0xd8c1 : 0xd188) + slot * 44 + index), Byte((n / 48) * 17));
    });
    compare(4, 0x7a43, 256, [](Game& g, int n) {
        g.r.hl(Word(0xcd00 + n));
        g.r.a = Byte(n);
    });
    for (Word pc : {0x6d27, 0x6d64})
        compare(15, pc, 4096, [pc](Game& g, int n) {
            const bool player = n & 1;
            const Word address = Word((player ? 0xd025 : 0xcff6) + (pc == 0x6d27 ? 4 : 0));
            g.write(0xfff3, Byte(player));
            g.write(player ? 0xd018 : 0xcfe9, n & 2 ? 0x50 : 0x08);
            g.write(address, hi(Word(n / 4)));
            g.write(Word(address + 1), lo(Word(n / 4)));
        });
    compare(15, 0x6038, 4096, [](Game& g, int n) {
        const bool enemy = n & 256;
        const Word power = enemy ? 0xcfce : 0xcfd4;
        g.write(0xffb8, 15);
        g.write(0xfff3, Byte(enemy));
        g.write(0xd12b, 0);
        g.write(0xd0bc, Byte(n));
        g.write(power, n % 31 ? 60 : 0);
        g.write(enemy ? 0xd068 : 0xd063, n & 512 ? 4 : 0);
        g.write(Word(power - 2), n & 1024 ? g.read(Word(0x608e + n % 4)) : Byte(n));
    });
    compare(15, 0x6080, 1536, [](Game& g, int n) {
        g.r.a = Byte(n);
        const Byte roll = Byte((g.r.a << 3) | (g.r.a >> 5));
        const Byte thresholds[] = {0, 1, 255, roll, Byte(roll - 1), Byte(roll + 1)};
        g.r.b = thresholds[n / 256];
        g.write(0xd05e, 0);
    });
    for (Word pc : {0x4589, 0x45be, 0x66fd})
        compare(pc == 0x66fd ? 20 : 3, pc, 1024, [](Game& g, int n) {
            g.write(0xc109, Byte((n / 256) * 4));
            g.write(0xd361, Byte(n));
            g.write(0xd362, Byte(255 - n));
        });
    compare(3, 0x435f, 528, [](Game& g, int n) {
        const int count = n % 33;
        const int goal = n / 33;
        g.write(0xd3ae, Byte(count));
        g.write(0xd361, 30);
        g.write(0xd362, 14);
        for (int i = 0; i < count; ++i) {
            g.write(Word(0xd3af + 4 * i), i == goal || (i & 1) ? 30 : arbitrary());
            g.write(Word(0xd3b0 + 4 * i), i == goal ? 14 : arbitrary());
        }
    });
    compare(28, 0x4787, 1280, [](Game& g, int n) {
        const Word entry = Word(0x47a9 + 3 * ((n / 256) % 4));
        g.write(0xd367, n >= 1024 ? Byte(n) : g.read(entry));
        g.write(0xc45c, Byte(n));
    });
    // Read spinner coordinates from each translated table, exercising
    // both actual paths and near misses without embedding any route data.
    for (Word table : {0x4e6d, 0x526b}) {
        compare(17, 0x3442, 128, [table](Game& g, int n) {
            g.r.hl(table);
            Word entry = table;
            for (int i = 0; i < (n % 64); ++i) {
                entry += 4;
                if (g.read(entry) == 0xff) entry = table;
            }
            g.r.b = g.read(entry);
            g.r.c = n < 64 ? g.read(Word(entry + 1)) : 250;
        });
    }
    compare(17, 0x350c, 28, [](Game& g, int n) {
        const Word p = Word(0x4e6d + n * 4 + 2);
        g.r.hl(0xccd3);
        g.r.de(pair(g.read(Word(p + 1)), g.read(p)));
    });
    compare(3, 0x79a0, 360, [](Game& g, int n) {
        const auto size = Byte(n % 60 + 1);
        g.write(0xff95, size);
        for (int i = 0; i < size; ++i)
            g.write(Word(0xcc97 + i), n < 240 ? g.read(Word(0x79d2 + (n / 60) * 2)) : arbitrary());
    });
    compare(1, 0x0082, 1, keep);
    for (Word pc : {0x00b5, 0x3913})
        compare(1, pc, 384, [pc](Game& g, int n) {
            const Word count = Word(n % 128 * 5 + 1);
            g.r.hl(n < 128 ? 0x31f8 : 0xc5e0);
            g.r.de(n < 256 ? 0xd000 : 0xc5e7);
            g.r.bc(pc == 0x00b5 ? count : Word(g.r.hl() + count));
        });
    compare(1, 0x36e0, 256, [](Game& g, int n) {
        g.r.hl(0xc300);
        g.r.bc(Word(1 + 6 * n));
    });
    compare(1, 0x18c4, 360, [](Game& g, int n) {
        g.r.hl(0xc3a0);
        g.r.b = Byte(n / 20 + 1);
        g.r.c = Byte(n % 20 + 1);
    });
    for (Word pc : {0x7820, 0x7839})
        compare(3, pc, 1024, [](Game& g, int n) {
            const auto digits = [] {
                const int tens = arbitrary() % 10;
                return Byte(16 * tens + arbitrary() % 10);
            };
            g.r.hl(0xff9f);
            g.r.de(0xd349);
            g.r.c = Byte(n % 8 + 1);
            for (int i = 0; i < g.r.c; ++i) {
                g.write(Word(g.r.hl() - i), n < 16 ? Byte(i == 0) : digits());
                g.write(Word(g.r.de() - i), n < 8 ? 0 : (n < 16 ? 0x99 : digits()));
            }
        });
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
    for (int size = 1; size <= 4; ++size) {
        compare(13, 0x7da5, 4 * 255, [size](Game& g, int n) {
            g.r.b = Byte(size);
            const auto divisor = Byte(1 + n % 255);
            g.write(0xff99, divisor);
            for (Word p = 0xff95; p <= 0xff98; ++p) {
                const int pattern = n / 255;
                g.write(p, pattern == 0 ? 0 : pattern == 1 ? 255 :
                           pattern == 2 ? divisor : arbitrary());
            }
        });
    }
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
    for (Word pc : {0x34bf, 0x34c7, 0x34e4}) {
        compare(24, pc, 1024, [](Game& g, int n) {
            const Byte x = Byte(n), y = Byte(n / 4);
            const Byte id = Byte(n % 16);
            g.r.b = y;
            g.r.c = x;
            g.write(0xd361, y);
            g.write(0xd362, x);
            g.write(0xff8c, id);
            g.write(Word(0xc204 + id * 16), Byte(y + 4));
            g.write(Word(0xc205 + id * 16), Byte(x + 4));
            if (n % 4 == 0) {
                g.r.hl(0x455e);  // Tower rival event, including its unusual terminator
                return;
            }
            g.r.hl(0xc520);
            const int count = n % 35;
            for (int i = 0; i < count; ++i) {
                const bool match = (n & 1) && i == count - 1;
                g.write(Word(0xc520 + 2 * i), match || i % 2 ? y : Byte(y ^ 1));
                g.write(Word(0xc521 + 2 * i), match ? x : Byte(x ^ 1));
            }
            g.write(Word(0xc520 + 2 * count), 0xff);
        });
    }
    compare(28, 0x7856, 10, [](Game& g, int n) {
        constexpr std::array<Word, 10> sizes{1, 2, 12, 255, 256, 257, 512, 2048, 2955, 4000};
        g.ramEnabled = true;
        g.ramBank = 1;
        g.r.hl(0xa000);
        g.r.bc(sizes[n]);
    });
    // Force uninterrupted calls for all six growth groups, including the
    // two unused by ordinary species. Test the original 24-bit underflow.
    compare(22, 0x4f6a, 600, [](Game& g, int n) {
        g.write(0xffb8, g.bank);
        g.write(0xd0cb, Byte(n / 100));
        g.r.d = Byte(n % 100 + 1);
    }, sentinel, true);
    compare(1, 0x394a, 1000, [](Game& g, int n) {
        constexpr std::array<Word, 10> effort{0, 1, 2, 15, 16, 17, 225, 64516, 64517, 65535};
        const auto stat = Byte(1 + n % 5);
        const auto value = effort[(n / 5) % effort.size()];
        g.write(0xffb8, g.bank);
        g.r.hl(0xcfa8);
        g.r.b = Byte((n / 50) % 2);
        g.r.c = stat;
        g.write(0xd127, n >= 900 ? 255 : n >= 800 ? 100 : Byte(1 + (n / 5) % 100));
        g.write(Word(0xd0b8 + stat), n >= 950 ? 255 : arbitrary());
        g.write(Word(g.r.hl() + 2 * stat - 1), hi(value));
        g.write(Word(g.r.hl() + 2 * stat), lo(value));
        g.write(0xcfb3, arbitrary());
        g.write(0xcfb4, arbitrary());
    }, sentinel, true);
    std::cout << tests << " native/generated routine comparisons passed.\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
