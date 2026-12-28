#include "red/game.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

using namespace red;
namespace {
const auto& data = translatedProgram().data;
Byte byte(int bank, int address) {
    if (address < 0 || address >= 0x8000 || bank < 0 || bank >= 64)
        throw std::runtime_error("Bad ROM address");
    return data.at(address < 0x4000 ? address : bank * bankSize + address - 0x4000);
}
Word word(int bank, int address) {
    return pair(byte(bank, address + 1), byte(bank, address));
}
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Counts { unsigned maps = 0, links = 0, warps = 0, signs = 0, sprites = 0; };

void load(int map, bool native, Counts& total) {
    auto game = std::make_unique<Game>(translatedProgram());
    auto& g = *game;
    g.useNative = native;
    g.r.sp = 0xdff0;
    g.write(0xffb8, g.bank);
    g.write(0xd35e, Byte(map));
    g.write(0xd367, 0);
    g.write(0xd365, 0);
    g.write(0xffff, 1);
    g.ime = true;
    g.write(0xc0ef, 2);
    // Start with a defined sound bank and suppress the map music transition.
    g.write(0xd733, 0xff);
    const int bank = byte(3, 0x423d + map);
    const int header = word(0, 0x01ae + 2 * map);
    const int h = byte(bank, header + 1), w = byte(bank, header + 2);
    // View at (0,0) including the map loader's border.
    g.write16(0xd35f, Word(0xc6e8 + 1 + w + 6));
    // Launch the real map loader with a fresh WRAM and a known return address.
    // This is a loader test, not a normal warp or scripted map entry.
    constexpr Word entry = 0x1241, sentinel = 0xfeff;
    g.push(sentinel);
    g.pc = entry;
    g.runUntil(4 * frequency, sentinel);
    if (g.pc != sentinel || g.r.sp != 0xdff0) throw std::runtime_error(g.describe());
    check(g.bank == 1 && g.read(0xffb8) == 1, "Restored bank");
    for (int i = 0; i < 10; ++i)
        check(g.read(Word(0xd367 + i)) == byte(bank, header + i), "Fixed header");
    check(g.read(0xd524) == h * 2 && g.read(0xd525) == w * 2, "Walking dimensions");
    int at = header + 10;
    const int directions = byte(bank, header + 9);
    for (int n = 0; n < 4; ++n) {
        const auto dest = 0xd371 + 11 * n;
        if (!(directions & (8 >> n))) {
            check(g.read(Word(dest)) == 0xff, "Disconnected edge");
            continue;
        }
        for (int i = 0; i < 11; ++i)
            check(g.read(Word(dest + i)) == byte(bank, at++), "Connection");
        ++total.links;
    }
    at = word(bank, at);
    check(g.read(0xd3ad) == byte(bank, at++), "Border block");
    const auto warps = byte(bank, at++);
    check(g.read(0xd3ae) == warps, "Warp count");
    for (int i = 0; i < 4 * warps; ++i)
        check(g.read(Word(0xd3af + i)) == byte(bank, at++), "Warp destination");
    const auto signs = byte(bank, at++);
    check(g.read(0xd4b0) == signs, "Sign count");
    for (int i = 0; i < signs; ++i) {
        check(g.read(Word(0xd4b1 + 2 * i)) == byte(bank, at++), "Sign Y");
        check(g.read(Word(0xd4b2 + 2 * i)) == byte(bank, at++), "Sign X");
        check(g.read(Word(0xd4d1 + i)) == byte(bank, at++), "Sign text ID");
    }
    const auto sprites = byte(bank, at++);
    check(g.read(0xd4e1) == sprites, "Sprite count");
    for (int i = 0; i < sprites; ++i) {
        check(g.read(Word(0xc110 + 16 * i)) == byte(bank, at), "Sprite graphic ID");
        check(g.read(Word(0xc214 + 16 * i)) == byte(bank, at + 1), "Sprite Y");
        check(g.read(Word(0xc215 + 16 * i)) == byte(bank, at + 2), "Sprite X");
        const auto id = byte(bank, at + 5);
        at += 6;
        if (id & 0x40) at += 2;
        else if (id & 0x80) ++at;
    }
    const auto blockData = word(bank, header + 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Word address = Word(0xc6e8 + (y + 3) * (w + 6) + x + 3);
            check(g.read(address) == byte(bank, blockData + y * w + x), "Block differs");
        }
    // The loader may return during drawing. Inspect VRAM directly since
    // CPU reads during that interval return 0xff regardless of the tile.
    for (int y = 0; y < 18; ++y)
        for (int x = 0; x < 20; ++x)
            check(g.read(Word(0xc3a0 + y * 20 + x)) == g.display.tiles[0x1800 + y * 32 + x],
                  "VRAM viewport differs");
    // Run the same entrance lookup the overworld uses after a step. Clear
    // the pending flag and poison both outputs before each call. If two
    // records share a coordinate the first one has priority.
    g.disableInterrupts();
    g.bank = 3;
    for (int i = 0; i <= warps; ++i) {
        const auto entry = Word(0xd3af + 4 * i);
        const Byte y = i == warps ? 255 : g.read(entry);
        const Byte x = i == warps ? 255 : g.read(Word(entry + 1));
        g.write(0xd361, y);
        g.write(0xd362, x);
        g.write(0xd736, 0x80);
        g.write(0xd42f, 0xb5);
        g.write(0xff8b, 0xaa);
        g.push(sentinel);
        g.pc = 0x435f;
        g.runUntil(g.now + 10'000, sentinel);
        check(g.pc == sentinel && g.r.sp == 0xdff0, "Warp search failed to return");
        if (i == warps) {
            check(g.read(0xd736) == 0x80 && g.read(0xd42f) == 0xb5 && g.read(0xff8b) == 0xaa,
                  "Search outside map changed the warp state");
            continue;
        }
        Word match = 0xd3af;
        while (match < entry && (g.read(match) != y || g.read(Word(match + 1)) != x))
            match += 4;
        check(g.read(0xd736) == 0x84, "Warp pending flag");
        check(g.read(0xd42f) == g.read(Word(match + 2)), "Warp exit index");
        check(g.read(0xff8b) == g.read(Word(match + 3)), "Warp target map");
    }
    total.warps += warps;
    total.signs += signs;
    total.sprites += sprites;
    ++total.maps;
}
} // namespace

int main() {
    constexpr std::array<int, 22> unused{
        0x0b, 0x69, 0x6a, 0x6b, 0x6d, 0x6e, 0x6f, 0x70, 0x72, 0x73, 0x74,
        0x75, 0xcc, 0xcd, 0xce, 0xe7, 0xed, 0xee, 0xf1, 0xf2, 0xf3, 0xf4};
    int index = -1;
    try {
        for (bool native : {false, true}) {
            Counts total;
            for (index = 0; index < 248; ++index) {
                if (std::find(unused.begin(), unused.end(), index) != unused.end()) continue;
                load(index, native, total);
            }
            std::cout << (native ? "Native" : "Generated") << " maps " << total.maps
                      << ", connections " << total.links << ", warps " << total.warps
                      << ", signs " << total.signs << ", objects " << total.sprites << '\n';
            check(total.maps == 226 && total.links == 78 && total.warps == 813 &&
                  total.signs == 202 && total.sprites == 924, "Unexpected map totals");
        }
    } catch (const std::exception& e) {
        std::cerr << "map " << index << " (0x" << std::hex << index << ") " << e.what() << '\n';
        return 1;
    }
}
