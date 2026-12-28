#include "red/game.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

using namespace red;
namespace {
const auto& data = translatedProgram().data;
Byte byte(int bank, int address) {
    return data.at(bank * bankSize + address - 0x4000);
}
void call(Game& g, Word entry, Byte bank = 1) {
    constexpr Word sentinel = 0xfeff;
    g.r.sp = 0xdff0;
    g.push(sentinel);
    g.bank = bank;
    g.write(0xffb8, bank);
    g.pc = entry;
    g.runUntil(g.now + 3 * frequency, sentinel);
    if (g.pc != sentinel || g.r.sp != 0xdff0)
        throw std::runtime_error("Bad return from " + std::to_string(entry) + " " + g.describe());
}

void expect(int actual, int expected, std::string field) {
    if (actual != expected)
        throw std::runtime_error(field + " expected " + std::to_string(expected) +
                                 ", got " + std::to_string(actual));
}

int requiredExperience(int growth, int level) {
    const int cube = level * level * level;
    switch (growth) {
    case 0: return cube;
    case 3: return 6 * cube / 5 - 15 * level * level + 100 * level - 140;
    case 4: return 4 * cube / 5;
    case 5: return 5 * cube / 4;
    default: throw std::runtime_error("Bad growth rate " + std::to_string(growth));
    }
}

struct Sample {
    int level;
    int iv;
    int effort;
    bool trained;
};

void stats(Game& g, const Sample& sample) {
    const auto [level, iv, effort, trained] = sample;
    g.write(0xd127, Byte(level));
    for (int i = 0; i < 5; ++i) {
        g.write(Word(0xcfa9 + 2 * i), hi(Word(effort)));
        g.write(Word(0xcfaa + 2 * i), lo(Word(effort)));
    }
    g.write(0xcfb3, hi(Word(iv)));
    g.write(0xcfb4, lo(Word(iv)));
    g.r.hl(0xcfa8);
    g.r.de(0xcfba);
    g.r.b = Byte(trained);
    call(g, 0x3936);

    const int hp = (iv >> 9 & 8) | (iv >> 6 & 4) | (iv >> 3 & 2) | (iv & 1);
    const int bonus = trained ? std::min(255, int(std::ceil(std::sqrt(effort)))) / 4 : 0;
    for (int i = 0; i < 5; ++i) {
        const int base = g.read(Word(0xd0b9 + i));
        const int personal = i ? ((iv >> (16 - 4 * i)) & 15) : hp;
        const int expected = (2 * (base + personal) + bonus) * level / 100 + (i ? 5 : level + 10);
        const auto actual = pair(g.read(Word(0xcfba + 2 * i)), g.read(Word(0xcfbb + 2 * i)));
        expect(actual, std::min(999, expected), "Stat " + std::to_string(i) + " L" + std::to_string(level));
    }
    const int growth = g.read(0xd0cb);
    g.r.d = Byte(level);
    call(g, 0x4f6a, 0x16);
    const int result = (g.read(0xff96) << 16) | (g.read(0xff97) << 8) | g.read(0xff98);
    expect(result, requiredExperience(growth, level) & 0xffffff, "Experience L" + std::to_string(level));
}
} // namespace

int main() {
    int species = 0;
    try {
        constexpr std::array<Sample, 5> examples{{{1, 0, 0, false}, {5, 0x7349, 65535, false},
            {23, 0xb29c, 48, true}, {50, 0x1254, 225, true}, {100, 0xffff, 65535, true}}};
        for (bool native : {false,true}) {
            std::array<bool, 152> seen{};
            int count = 0;
            for (species = 1; species <= 190; ++species) {
                const int number = byte(0x10,0x5024 + species - 1);
                if (!number) continue;
                if (number > 151 || seen.at(number)) throw std::runtime_error("Invalid index");
                seen.at(number) = true;
                auto game = std::make_unique<Game>(translatedProgram());
                auto& g = *game;
                g.useNative = native;
                g.write(0xd0b5, Byte(species));
                call(g, 0x1537);
                const int bank = number == 151 ? 1 : 14;
                const int base = number == 151 ? 0x425b : 0x43de + (number - 1) * 28;
                expect(g.read(0xd0b8), species, "Species");
                for (int i = 1; i < 28; ++i)
                    expect(g.read(Word(0xd0b8 + i)), byte(bank, base + i), "Header byte " + std::to_string(i));
                for (const auto& example : examples) stats(g, example);
                ++count;
            }
            expect(count,151,"Species count");
            std::cout << (native ? "Native" : "Generated") << " species " << count
                      << ", stats " << count * examples.size() * 5 << ", experience thresholds "
                      << count * examples.size() << '\n';
        }
    } catch (const std::exception& e) {
        std::cerr << "species " << species << ' ' << e.what() << '\n';
        return 1;
    }
}
