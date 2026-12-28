#include "red/routines.hpp"

namespace red::routines {
namespace {
// Six boxes per battery bank. The active box lives in work RAM. When a
// box is selected its copy in battery RAM is marked empty, so the count
// displayed for the active box must come from the live data instead.
constexpr Word currentBox = 0xd5a0, liveBox = 0xda80, menuCounts = 0xcd3d;
constexpr int perBank = 6, boxSize = 0x462;
constexpr Word bankStart = 0xa000, bankBytes = perBank * boxSize;
constexpr Word checksumTable = bankStart + bankBytes + 1;

constexpr Word boxAddress(int slot) {
    return Word(bankStart + slot * boxSize);
}

void readCounts(Game& g) {
    for (int i = 0; i < perBank; ++i) {
        g.r.a = g.read(boxAddress(i));
        g.write(g.r.nextHL(), g.r.a);
    }
}

void clearHeader(Game& g, Word box) {
    g.write(box, 0);
    g.write(Word(box + 1), 0xff);
    g.r.a = 0xff;
    g.r.f = Registers::N | Registers::H;
}
} // namespace

bool boxLocation(Game& g, Word& next) {
    // The top bit records whether the player has changed boxes before.
    const Byte number = g.read(currentBox) & 0x7f;
    if (number >= 2 * perBank) return false;
    const unsigned clocks = number < perBank ? 128 : 136;
    if (!g.canBatch(clocks)) return false;
    auto& r = g.r;
    r.b = Byte(2 + number / perBank);
    r.de(Word(number % perBank));
    r.hl(boxAddress(r.e));
    r.a = r.l;
    // The second bank subtracts six before indexing the address table.
    r.f = number == perBank ? Registers::Z : 0;
    next = g.ret(clocks);
    return true;
}

bool countBoxes(Game& g, Word& next) {
    auto& r = g.r;
    if (g.pc == 0x7ab8) {
        if (r.hl() < 0xc000 || r.hl() > 0xe000 - perBank || !g.canBatch(160)) return false;
        readCounts(g);
        next = g.ret(160);
        return true;
    }

    const Byte active = g.read(currentBox) & 0x7f;
    if (active >= 2 * perBank || r.sp < menuCounts + 2 * perBank + 4 ||
        r.sp > 0xdffe || !g.canBatch(624)) return false;
    // Leave the spill and last return address exactly as the two calls do.
    g.write16(Word(r.sp - 2), menuCounts);
    g.write16(Word(r.sp - 4), 0x7aa2);
    r.hl(menuCounts);
    g.ramEnabled = true;
    for (Byte bank : {Byte(2), Byte(3)}) {
        g.ramBank = bank;
        readCounts(g);
    }
    g.ramEnabled = false;
    r.bc(active);
    r.hl(Word(menuCounts + active));
    r.a = g.read(liveBox);
    g.write(r.hl(), r.a);
    r.f = Registers::z(active);
    next = g.ret(624);
    return true;
}

bool emptyBoxes(Game& g, Word& next) {
    auto& r = g.r;
    if (g.pc == 0x7a7f) {
        if (r.hl() < bankStart || r.hl() >= 0xbfff || !g.canBatch(40)) return false;
        clearHeader(g, r.hl());
        r.hl(Word(r.hl() + 1));
        next = g.ret(40);
        return true;
    }

    // Only the size and species terminator are cleared. Unused records
    // are still included in both the bank and individual box checksums.
    constexpr unsigned clocks = perBank * (12 + 24 + 40) + 12 + 12 + 24;
    if (r.sp < 0xc002 || r.sp > 0xdffe || !g.canBatch(clocks)) return false;
    for (int slot = 0; slot < perBank; ++slot) clearHeader(g, boxAddress(slot));
    r.hl(bankStart);
    r.bc(bankBytes);
    next = g.call(0x7856, 0x7a78, clocks);
    return true;
}

bool boxChecksums(Game& g, Word& next) {
    // One box per dispatch. Interrupts or frame deadlines can split a
    // checksum, in which case the generated loop and checksum() take over.
    auto& r = g.r;
    const bool start = g.pc == 0x7863;
    const int left = start ? perBank : r.b;
    if (left < 1 || left > perBank || r.sp < 0xc006 || r.sp > 0xdffe) return false;
    const int slot = perBank - left;
    if (!start && (r.hl() != boxAddress(slot) || r.de() != checksumTable + slot)) return false;
    constexpr unsigned one = 44 * boxSize + 152;
    const unsigned clocks = one + (start ? 32 : 0) + (left == 1 ? 12 : 0);
    if (!g.canBatch(clocks)) return false;

    r.b = Byte(left);
    r.de(Word(checksumTable + slot));
    g.write16(Word(r.sp - 2), r.bc());
    g.write16(Word(r.sp - 4), r.de());
    g.write16(Word(r.sp - 6), 0x7873);
    Byte sum = 0;
    for (Word from = boxAddress(slot); from != boxAddress(slot + 1); ++from)
        sum += g.read(from);
    r.a = Byte(~sum);
    g.write(r.de(), r.a);
    r.hl(boxAddress(slot + 1));
    r.de(Word(r.de() + 1));
    --r.b;
    r.f = Byte(Registers::N | Registers::z(r.b));
    next = r.b ? g.go(0x786b, clocks) : g.ret(clocks);
    return true;
}
} // namespace red::routines
