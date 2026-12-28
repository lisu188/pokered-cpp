#include "red/game.hpp"
#include "red/save.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace red;
namespace {
constexpr int boxSize = 1122;
using Box = std::array<Byte, boxSize>;

void check(bool pass, std::string_view what) {
    if (!pass) throw std::runtime_error(std::string(what));
}

void call(Game& g, Word entry) {
    constexpr Word stop = 0xfeff;
    g.r.sp = 0xdff0;
    g.push(stop);
    g.bank = 28;
    g.write(0xffb8, 28);
    g.pc = entry;
    g.runUntil(g.now + 3 * frequency, stop);
    if (g.pc != stop || g.r.sp != 0xdff0)
        throw std::runtime_error("Storage routine did not return " + g.describe());
}

void checkBanks(const Save& battery) {
    auto checksum = [&](int start, int count) {
        Byte sum = 0;
        for (int i = start; i < start + count; ++i) sum += battery[i];
        return Byte(255 - sum);
    };
    for (int bank : {2, 3}) {
        const int base = bank * 8192;
        check(checksum(base, 6 * boxSize) == battery[base + 0x1a4c], "Bank checksum");
        for (int box = 0; box < 6; ++box)
            check(checksum(base + box * boxSize, boxSize) == battery[base + 0x1a4d + box],
                  "Individual box checksum");
    }
}

void slots(Game& g) {
    call(g, 0x7a29);  // Initialize box headers and checksums.
    checkBanks(g.sram);
    check(!g.saveGeneration && !g.ramEnabled, "Initializing boxes saved prematurely");

    std::array<Box, 12> records{};
    for (int i = 0; i < 12; ++i) {
        auto& box = records[i];
        for (int j = 0; j < boxSize; ++j) box[j] = Byte(i * 23 + j * 7);
        box[0] = Byte(i + 1);
        box[i + 2] = 0xff;
        const int offset = (2 + i / 6) * 8192 + i % 6 * boxSize;
        check(g.sram[offset] == 0 && g.sram[offset + 1] == 255, "Empty box header");
        g.write(0xd5a0, Byte(i | 0x80));
        call(g, 0x787b);
        check(g.r.b == 2 + i / 6 && g.r.hl() == 0xa000 + i % 6 * boxSize, "Box bank and address");
        std::copy(box.begin(), box.end(), g.ram.begin() + 0x1a80);
        g.r.de(g.r.hl());
        g.r.hl(0xda80);
        call(g, 0x790e);  // Copy out of live RAM and clear the live list.
        check(std::equal(box.begin(), box.end(), g.sram.begin() + offset), "Archived box bytes");
        check(g.read(0xda80) == 0 && g.read(0xda81) == 255, "Live header after deposit");
        checkBanks(g.sram);
    }

    for (int i = 11; i >= 0; --i) {
        g.write(0xd5a0, Byte(i | 0x80));
        call(g, 0x787b);
        g.r.de(0xda80);
        call(g, 0x790e);  // Copy into live RAM and clear the archived list.
        const int offset = (2 + i / 6) * 8192 + i % 6 * boxSize;
        check(g.sram[offset] == 0 && g.sram[offset + 1] == 255, "Archived header after load");
        check(std::equal(records[i].begin(), records[i].end(), g.ram.begin() + 0x1a80), "Loaded box");
        checkBanks(g.sram);
        call(g, 0x7a84);  // Counts include the active box, even though its bank slot is empty.
        for (int j = 0; j < 12; ++j)
            check(g.read(Word(0xcd3d + j)) == (j <= i ? j + 1 : 0), "Box selection menu counts");
    }
    check(!g.saveGeneration && !g.ramEnabled, "Intermediate box transfer saved prematurely");
}

void commits(Game& g) {
    // Use synthetic patterns so a partial copy or swapped field is visible.
    for (int i = 0x100; i < 0x300; ++i) g.ram[i] = Byte(i * 11);
    for (int i = 0x1158; i < 0x1a80; ++i) g.ram[i] = Byte(i * 37 + 13);
    g.write(0xd162, 0x50);
    g.write(0xd5a0, 0x80);
    g.write(0xd163, 2);
    g.write(0xffd7, 3);
    const auto original = g.ram;
    call(g, 0x778c);
    call(g, 0x77e2);
    check(!g.saveGeneration && validSave(g.sram), "Only the final write may commit a save");
    call(g, 0x780f);
    check(g.saveGeneration == 1 && g.completedSave == g.sram && validSave(g.completedSave),
          "Final party and Pokédex commit");
    check(g.sram[0x3522] == 3, "Animation mode");

    g.ram.fill(0);
    for (Word pc : {0x7623, 0x7690, 0x76bd}) {
        call(g, pc);
        check(!g.r.carry(), "Loading intact save failed");
    }
    check(std::equal(original.begin() + 0x100, original.begin() + 0x300, g.ram.begin() + 0x100),
          "Sprite state");
    check(std::equal(original.begin() + 0x1158, original.begin() + 0x1a80 + boxSize,
                     g.ram.begin() + 0x1158), "Player, party, main state and live box");
    g.sram[0x2601] ^= 0x80;
    for (Word pc : {0x7623, 0x7690, 0x76bd}) {
        call(g, pc);
        check(g.r.carry(), "A damaged save passed the in-game checksum");
    }
    check(g.saveGeneration == 1 && validSave(g.completedSave), "A failed load changed the snapshot");
    call(g, 0x7b6a);  // Explicit erase on the private in-memory battery.
    check(g.saveGeneration == 2 && erased(g.sram) && erased(g.completedSave), "Battery erase");
}
} // namespace

int main() try {
    for (bool native : {false, true}) {
        auto game = std::make_unique<Game>(translatedProgram());
        game->useNative = native;
        slots(*game);
        commits(*game);
        std::cout << (native ? "Native" : "Generated")
                  << " 12 boxes, bank checksums, save, load, damaged data and erase passed.\n";
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
