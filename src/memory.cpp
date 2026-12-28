#include "red/routines.hpp"

#include <algorithm>

namespace red::routines {
namespace {
// Only ordinary storage is independent of the exact bus access dot. In
// particular, VRAM and OAM transfers must keep their individual access times.
bool workRam(unsigned begin, unsigned size) {
    return begin >= 0xc000 && begin < 0xe000 && begin + size <= 0xe000;
}
bool copySource(unsigned begin, unsigned size) {
    return begin + size <= 0x8000 || workRam(begin, size) ||
           (begin >= 0xa000 && begin + size <= 0xc000);
}
} // namespace

bool copyData(Game& g, Word& next) {
    auto& r = g.r;
    const unsigned source = r.hl(), target = r.de();
    const bool until = g.pc == 0x3913;
    const unsigned count = until ? Word(r.bc() - source) : r.bc();
    if (!count || !workRam(target, count) || !copySource(source, count)) return false;

    // CopyDataUntil compares the high byte first and only pays for a low
    // byte comparison once it reaches the page containing the end pointer.
    const unsigned lowChecks = std::min(count, unsigned(r.c) + 1);
    const unsigned clocks = 12 + (until ? 44 * count + 16 * lowChecks : 52 * count);
    if (clocks >= dotsPerFrame || !g.canBatch(clocks)) return false;

    // Forward order matters when a template repeats via overlapping buffers.
    for (unsigned i = 0; i < count; ++i)
        g.write(Word(target + i), g.read(Word(source + i)));
    r.hl(Word(source + count));
    r.de(Word(target + count));
    if (!until) r.bc(0);
    r.a = r.c;
    r.f = Byte(Registers::Z | (until ? Registers::N : 0));
    next = g.ret(clocks);
    return true;
}

bool fillMemory(Game& g, Word& next) {
    auto& r = g.r;
    const unsigned count = r.bc(), begin = r.hl(), stack = r.sp;
    const unsigned clocks = 44 + 40 * count;
    if (!count || !workRam(begin, count) || !workRam(stack - 2, 2) ||
        (begin < stack && begin + count > stack - 2) ||
        clocks >= dotsPerFrame || !g.canBatch(clocks)) return false;
    g.write16(Word(stack - 2), r.de());
    std::fill_n(g.ram.begin() + (begin - 0xc000), count, r.a);
    r.hl(Word(begin + count));
    r.bc(0);
    r.a = 0;
    r.f = Registers::Z;
    next = g.ret(clocks);
    return true;
}

bool clearSprites(Game& g, Word& next) {
    // The game stages forty four-byte sprite records at c300 before DMA.
    constexpr unsigned size = 40 * 4;
    constexpr unsigned clocks = 36 + 24 * size;
    if (!g.canBatch(clocks)) return false;
    std::fill_n(g.ram.begin() + 0x300, size, Byte(0));
    g.r.hl(0xc300 + size);
    g.r.b = g.r.a = 0;
    g.r.f = Registers::Z | Registers::N;
    next = g.ret(clocks);
    return true;
}

bool clearScreenArea(Game& g, Word& next) {
    constexpr Word map = 0xc3a0;
    constexpr unsigned columns = 20, rows = 18;
    constexpr Byte space = 0x7f;
    auto& r = g.r;
    const unsigned start = r.hl(), w = r.c, h = r.b;
    if (!w || !h || start < map || (start - map) % columns + w > columns ||
        (start - map) / columns + h > rows || r.sp < map + columns * rows + 4 ||
        r.sp > 0xe000) return false;
    const unsigned clocks = 32 + h * (76 + 24 * w);
    if (!g.canBatch(clocks)) return false;
    for (unsigned row = 0; row < h; ++row)
        std::fill_n(g.ram.begin() + (start - 0xc000) + row * columns, w, space);
    const Word end = Word(start + h * columns);
    // The loop temporarily saves the current row pointer and dimensions.
    g.write16(Word(r.sp - 2), Word(end - columns));
    g.write16(Word(r.sp - 4), pair(1, Byte(w)));
    r.a = space;
    r.de(columns);
    r.hl(end);
    r.b = 0;
    r.f = Registers::Z | Registers::N;
    next = g.ret(clocks);
    return true;
}
} // namespace red::routines
