#include "chapter.hpp"
#include "crc.hpp"
#include "move_setup.hpp"

#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace red;
namespace {
template<class T>
T number() {
    T value;
    if (!(std::cin >> value)) throw std::runtime_error("Missing move reference value");
    return value;
}

Tick inputs(Game& g) {
    const auto time = number<Tick>();
    const auto key = number<int>();
    if ((key != A && key != 0) || time <= g.now || time - g.now > 2 * dotsPerFrame)
        throw std::runtime_error("Invalid move sample");
    g.keys = Byte(key);
    g.audio.discard();
    return time;
}

void side(const Game& start, bool enemy) {
    auto before = std::make_unique<Game>(start);
    if (number<int>() != int(enemy) || number<Tick>() != before->now)
        throw std::runtime_error("First battle clock mismatch at " + before->describe());
    const auto frames = number<unsigned>();
    if (frames > 1200) throw std::runtime_error("Invalid turn start");
    for (unsigned i = 0; i < frames; ++i) {
        const auto until = inputs(*before);
        before->runUntil(until);
        before->audio.advance(before->now);
        ++before->frames;
    }
    const Word entry = enemy ? 0x66bc : 0x565e;
    const Word resume = enemy ? 0x43a4 : 0x4380;
    unsigned samples = 0;
    int failures = 0;
    for (int id = 1; id <= 165; ++id) {
        auto game = std::make_unique<Game>(*before);
        auto& g = *game;
        if (number<int>() != id) throw std::runtime_error("Out of order move");
        const auto begin = number<Tick>();
        const auto end = number<Tick>();
        const auto count = number<unsigned>();
        if (begin < g.now || begin >= end || !count || count > 1800)
            throw std::runtime_error("Invalid move clocks");
        int mismatches = 0;
        for (unsigned i = 0; i < count; ++i) {
            const auto until = inputs(g);
            if (!i) {
                if (begin > until) throw std::runtime_error("Entry outside first sample");
                g.runUntil(begin);
                if (g.pc != entry || g.now != begin || g.bank != 15)
                    throw std::runtime_error("Move entry mismatch at " + g.describe());
                test::selectMove(g, id, enemy);
            }
            if (i + 1 == count) {
                if (end > until) throw std::runtime_error("Return outside last sample");
                g.runUntil(end);
                if (g.pc != resume || g.bank != 15 || g.now != end) {
                    if (failures < 10)
                        std::cerr << "Return mismatch for " << id << " at " << end
                                  << ", got " << g.describe() << '\n';
                    ++mismatches;
                }
            }
            g.runUntil(until);
            g.audio.advance(g.now);
            ++g.frames;
            const auto screen = number<std::uint32_t>();
            const auto tiles = number<std::uint32_t>();
            const auto battle = number<std::uint32_t>();
            const auto party = number<std::uint32_t>();
            const bool wrongScreen = test::crc(g.display.frame, true) != screen;
            const bool wrongMap = test::crc({g.ram.data() + 0x3a0, 360}) != tiles;
            const bool wrongBattle = test::crc({g.ram.data() + 0xfcc, 0xd08b - 0xcfcc}) != battle;
            const bool wrongParty = test::crc({g.ram.data() + 0x1158, 0xd35b - 0xd158}) != party;
            if (wrongScreen || wrongMap || wrongBattle || wrongParty) {
                if (!mismatches && failures < 10)
                    std::cerr << "Move " << id << " sample " << i << " screen, tiles, battle, party "
                              << wrongScreen << wrongMap << wrongBattle << wrongParty
                              << ' ' << g.describe() << '\n';
                ++mismatches;
            }
        }
        samples += count;
        failures += mismatches != 0;
    }
    std::cout << (enemy ? "Enemy" : "Player") << " 165 moves, " << samples
              << " samples, " << failures << " differing turns\n";
    if (failures) throw std::runtime_error("Move reference mismatch");
}
} // namespace

int main(int argc, char** argv) try {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    const bool exact = argc == 3 && std::string_view(argv[2]) == "--exact";
    if (argc != 2 && !exact) throw std::runtime_error("Expected opening recording path [--exact]");
    auto opening = std::make_unique<test::Chapter>();
    opening->game.useNative = !exact;
    opening->run(argv[1], "fight");
    side(opening->game, false);
    side(opening->game, true);
    std::string extra;
    if (std::cin >> extra) throw std::runtime_error("Extra move data");
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
