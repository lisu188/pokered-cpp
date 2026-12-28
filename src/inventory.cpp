#include "red/routines.hpp"

#include <array>

namespace red::routines {
bool addItem(Game& g, Word& next) {
    constexpr Word bag = 0xd31d, storage = 0xd53a, currentItem = 0xcf91, itemQuantity = 0xcf96;
    constexpr Byte stackLimit = 99;
    auto& r = g.r;
    const Word list = r.hl();
    if (list != bag && list != storage) return false;
    const Byte capacity = list == bag ? 20 : 50;
    const Byte count = g.read(list);
    const Byte item = g.read(currentItem);
    const Byte amount = g.read(itemQuantity);
    if (!item || item == 0xff || !amount || amount > stackLimit || count > capacity ||
        g.read(Word(list + 1 + 2 * count)) != 0xff) return false;

    // Find a matching stack before allocating a slot. The original checks
    // for a free slot on each overflow, even if a later stack might fit.
    // Stage changes so an interrupt can still take the translated path.
    unsigned clocks = (list == bag ? 152 : 128) + (count ? 36 : 40);
    Byte remaining = amount;
    bool success = false, rejected = false;
    std::array<Word, 50> filled{};
    unsigned fullStacks = 0;
    Word updated = 0;
    for (unsigned i = 0; i < count; ++i) {
        const Word slot = Word(list + 1 + 2 * i);
        const auto id = g.read(slot);
        if (id == 0xff) return false;
        if (id != item) {
            clocks += (i + 1 == count ? 76 : 80);
            continue;
        }
        const auto quantity = g.read(slot + 1);
        if (quantity > stackLimit) return false;
        const int combined = quantity + remaining;
        clocks += 48;
        if (combined <= stackLimit) {
            remaining = Byte(combined);
            updated = slot + 1;
            clocks += 56 + 24;
            success = true;
            break;
        }
        if (count == capacity) {
            rejected = true;
            clocks += 52 + 44 + 28;
            break;
        }
        // A final overflowing stack takes an unusual path that scans past
        // the end marker. Leave that original edge case to the generated code.
        if (i + 1 == count) return false;
        remaining = Byte(combined - stackLimit);
        filled[fullStacks++] = slot + 1;
        clocks += 52 + 40 + 32;
    }

    const bool append = !updated && count < capacity;
    if (append) { clocks += 156; success = true; }
    else if (!updated && !rejected) clocks += 32;
    clocks += 84;
    if (!g.canBatch(clocks)) return false;
    for (unsigned i = 0; i < fullStacks; ++i) g.write(filled[i], stackLimit);
    if (updated) g.write(updated, remaining);
    if (append) {
        const Word slot = Word(list + 1 + 2 * count);
        g.write(list, Byte(count + 1));
        g.write(slot, item);
        g.write(slot + 1, remaining);
        g.write(slot + 2, 0xff);
    }

    // Preserve the five stack stores and the unusual return convention.
    const Word saved = pair(amount, r.f);
    const std::array<Word, 5> frame{saved, r.bc(), r.de(), list, list};
    for (unsigned i = 0; i < frame.size(); ++i)
        g.write16(Word(r.sp - 2 * (i + 1)), frame[i]);
    r.bc(saved);
    r.a = amount;
    r.f = success ? Registers::C : Registers::Z | Registers::H;
    next = g.ret(clocks);
    return true;
}
} // namespace red::routines
