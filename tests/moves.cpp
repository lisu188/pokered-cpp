#include "chapter.hpp"
#include "move_setup.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

using namespace red;
namespace {
constexpr int moveCount = 165;

void check(bool passed, const char* message, int id, const Game& game) {
    if (!passed)
        throw std::runtime_error(std::string(message) + " for move " + std::to_string(id) +
                                 " at " + game.describe());
}

void maxPP(bool native) {
    constexpr Word locations[]{0xd173, 0xd8ac, 0xda9e, 0xda67, 0xd01c};
    auto game = std::make_unique<Game>(translatedProgram());
    auto& g = *game;
    g.useNative = native;
    for (int id = 1; id <= moveCount; ++id) {
        const auto offset = 14 * bankSize + 6 * (id - 1);
        const Byte base = translatedProgram().data.at(offset + 5);
        check(base > 0 && base <= 40, "Invalid base PP", id, g);
        for (int location = 0; location < 5; ++location) {
            for (int boosts = 0; boosts < 4; ++boosts) {
                const int slot = (id + boosts) % 4;
                const int index = location < 2 ? id % 6 : location == 2 ? id % 20 : 0;
                const auto move = Word(locations[location] + (location < 2 ? 44 : 33) * index + slot);
                const auto pp = Word(move + (location == 4 ? 17 : 21));
                g.write(0xcc49, Byte(location));
                g.write(0xcf92, Byte(index));
                g.write(0xcc26, Byte(slot));
                g.write(move, Byte(id));
                g.write(pp, Byte(boosts * 64 + 2));
                g.bank = 3;
                g.write(0xffb8, g.bank);
                g.r.sp = 0xdff0;
                g.push(0xfeff);
                g.pc = 0x6677;
                g.runUntil(g.now + 200'000, 0xfeff);
                check(g.pc == 0xfeff && g.r.sp == 0xdff0, "Max PP return", id, g);
                check(g.read(0xd11e) == base + boosts * std::min(7, base / 5), "Max PP", id, g);
                check(g.read(pp) == boosts * 64 + 2, "Max PP modified current PP", id, g);
                for (int i = 0; i < 6; ++i)
                    check(g.read(Word(0xcd6d + i)) == translatedProgram().data.at(offset + i),
                          "Move record field", id, g);
            }
        }
    }
}

std::unique_ptr<Game> firstTurn(const std::string& path, bool enemy) {
    auto game = std::make_unique<Game>(translatedProgram());
    auto& g = *game;
    const Word target = enemy ? 0x66bc : 0x565e;
    bool battle = false, found = false;
    recording(path, [&](int n, const std::string& key) {
        while (!found && n--) {
            const Byte mask = test::input.at(key);
            if (!battle) {
                g.runFrame(mask);
                continue;
            }
            g.keys = mask;
            g.audio.discard();
            const auto deadline = g.now + dotsPerFrame;
            while (g.now < deadline) {
                g.runUntil(deadline, target);
                if (g.pc != target) break;
                if (g.bank == 15) {
                    found = true;
                    break;
                }
                g.runUntil(g.now + 1);
            }
            g.audio.advance(g.now);
        }
    }, [&](const auto& label, auto&) { if (label == "fight") battle = true; });
    check(found && g.read(0xd057) == 2, "Missing first rival turn", 0, g);
    return game;
}

std::unique_ptr<Game> execute(const Game& before, int id, bool enemy, bool native) {
    // Change only the selected move and corresponding slots in a private
    // copy of the first battle. Run the normal text and animation paths.
    auto game = std::make_unique<Game>(before);
    auto& g = *game;
    g.useNative = native;
    test::selectMove(g, id, enemy);
    const auto sp = g.r.sp;
    const auto resume = pair(g.read(Word(sp + 1)), g.read(sp));
    const Word loaded = enemy ? 0x66fc : 0x568d;
    bool sawMove = false;
    for (int t = 0; t < 1800; ++t) {
        g.keys = t % 12 < 6 ? A : 0;
        g.audio.discard();
        const auto deadline = g.now + dotsPerFrame;
        while (g.now < deadline) {
            const auto stop = sawMove ? resume : loaded;
            g.runUntil(deadline, stop);
            if (g.pc != stop) break;
            if (g.bank == 15 && !sawMove && g.r.sp == sp) {
                for (int i = 0; i < 6; ++i) {
                    const auto field = Word((enemy ? 0xcfcc : 0xcfd2) + i);
                    const auto offset = 14 * bankSize + 6 * (id - 1) + i;
                    check(g.read(field) == translatedProgram().data.at(offset),
                          "Move selection ignored a field", id, g);
                }
                sawMove = true;
                continue;
            }
            if (g.bank == 15 && sawMove && g.r.sp == sp + 2) {
                g.audio.advance(g.now);
                return game;
            }
            g.runUntil(g.now + 1);
        }
        g.audio.advance(g.now);
    }
    check(false, "Move did not return", id, g);
    return game;
}

void turn(const std::string& path, bool enemy) {
    auto before = firstTurn(path, enemy);
    const Word target = enemy ? 0xd015 : 0xcfe6;
    auto hp = [target](Game& g) { return pair(g.read(target), g.read(Word(target + 1))); };
    unsigned damaged = 0;
    for (int id = 1; id <= moveCount; ++id) {
        auto native = execute(*before, id, enemy, true);
        auto exact = execute(*before, id, enemy, false);
        auto& a = *native;
        auto& b = *exact;
        check(a.now == b.now && a.r.af() == b.r.af() && a.r.bc() == b.r.bc() &&
              a.r.de() == b.r.de() && a.r.hl() == b.r.hl() && a.pc == b.pc &&
              a.r.sp == b.r.sp && a.ram == b.ram && a.sram == b.sram && a.high == b.high &&
              a.display.frame == b.display.frame && a.display.tiles == b.display.tiles &&
              a.display.objects == b.display.objects && a.interrupts == b.interrupts,
              "Generated and native turns differ", id, a);
        if (hp(a) < hp(*before)) ++damaged;
    }
    check(damaged == (enemy ? 96u : 89u), "Unexpected damaging turn count", 0, *before);
    std::cout << (enemy ? "Enemy" : "Player") << " used " << moveCount
              << " move choices, " << damaged << " damaged the target\n";
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Expected opening recording path");
    maxPP(false);
    maxPP(true);
    std::cout << "Checked maximum PP for 165 moves, five locations and four PP Up counts\n";
    turn(argv[1], false);
    turn(argv[1], true);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
