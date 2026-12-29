#pragma once

#include "chapter.hpp"
#include "red/link.hpp"
#include "red/save.hpp"

#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace red::test {
inline Save deskSave(const std::filesystem::path& tests, bool exact) {
    // All save data comes from button input. No shipped battery or patches.
    Save battery;
    battery.fill(0xff);
    for (auto path : {"opening.txt", "route.txt", "link-desk.txt"}) {
        auto chapter = std::make_unique<Chapter>();
        auto& game = chapter->game;
        game.useNative = !exact;
        game.sram = battery;
        chapter->run(tests / path);
        if (!game.saveGeneration || !validSave(game.completedSave))
            throw std::runtime_error(std::string("Missing save from ") + path);
        battery = game.completedSave;
    }
    return battery;
}

struct LinkSession {
    Game& left;
    Game& right;
    const LinkCable& wire;
    std::function<void(Byte, Byte, int)> play;
    std::function<void(const char*)> capture = {};

    void check(bool passed, const char* message) {
        if (!passed)
            throw std::runtime_error(std::string(message) + "\nLeft " + left.describe() +
                                     "\nRight " + right.describe() + "\nTransferred bytes " +
                                     std::to_string(wire.transfers()));
    }

    void pairAt(Word address, Byte a, Byte b) {
        if (left.read(address) != a || right.read(address) != b) {
            std::cerr << "Address " << std::hex << address << std::dec << " expected "
                      << int(a) << ',' << int(b) << " got " << int(left.read(address)) << ','
                      << int(right.read(address)) << '\n';
            check(false, "Linked state");
        }
    }

    void wait(int frames) { play(0, 0, frames); }
    void both(Byte key, int duration, int gap, int count = 1) {
        while (count--) {
            play(key, key, duration);
            wait(gap);
        }
    }

    void enter(bool trade) {
        wait(550);
        both(A, 6, 6, 70);
        wait(120);
        both(Up, 5, 32);
        both(A, 6, 142);
        both(A, 6, 12, 10);
        wait(80);
        pairAt(0xffaa, 2, 1);  // Internal and external clock roles.
        check(wire.transfers() && left.saveGeneration == 1 && right.saveGeneration == 1,
              "Cable Club check-in");
        if (!trade) both(Down, 5, 26);
        both(A, 6, 345);
        const Byte room = trade ? 0xef : 0xf0;
        pairAt(0xd35e, room, room);
        pairAt(0xd362, 3, 6);
        pairAt(0xd361, 4, 4);
        if (capture) capture(trade ? "trade-center" : "colosseum");
        play(Right, Left, 5);
        wait(24);
        both(A, 6, trade ? 570 : 610);
        check(wire.transfers() > 600, "Party exchange");
    }

    void reset() {
        // The link rooms provide RESET in place of SAVE on the Start menu.
        both(Start, 6, 99);
        both(Down, 6, 19, 4);
        both(A, 6, 153);
        both(A, 6, 345);
        both(A, 6, 6, 70);
        wait(120);
        pairAt(0xd35e, 41, 41);
        pairAt(0xd12b, 0, 0);
        pairAt(0xffaa, 255, 255);
        check(validSave(left.completedSave) && validSave(right.completedSave), "Invalid battery");
    }

    void trade() {
        enter(true);
        pairAt(0xd12b, 50, 50);
        play(0, Down, 5);  // Left offers Charmander and right offers Rattata.
        wait(20);
        if (capture) capture("trade-selection");
        both(A, 6, 65);
        both(Right, 5, 20);
        both(A, 6, 166);
        both(A, 6, 160);
        both(A, 6, 12, 10);
        wait(771);
        both(A, 6, 10, 70);
        wait(211);
        both(B, 5, 8, 90);
        wait(290);
        check(left.saveGeneration == 2 && right.saveGeneration == 2, "Trade did not save both parties");
        auto parties = [&] {
            pairAt(0xd163, 2, 2);
            pairAt(0xd164, 165, 176);
            pairAt(0xd165, 165, 176);
            pairAt(0xd16b, 165, 176);
            pairAt(0xd197, 165, 176);
            pairAt(0xd18c, 3, 8);
            pairAt(0xd1b8, 3, 8);
        };
        parties();
        check(left.completedSave[0x2f2d] == 165 && right.completedSave[0x2f2e] == 176,
              "Traded party missing from committed battery");
        both(Down, 6, 24, 6);
        both(A, 6, 180);
        pairAt(0xd12b, 1, 1);
        reset();
        parties();
        std::cout << "Trade, save and Continue passed, " << wire.transfers() << " bytes exchanged\n";
    }

    void battle() {
        enter(false);
        both(B, 5, 8, 77);
        wait(110);
        pairAt(0xd12b, 4, 4);
        pairAt(0xd057, 2, 2);
        pairAt(0xd016, 25, 25);
        both(A, 5, 8, 36);
        wait(255);
        pairAt(0xd016, 20, 20);
        // Select different moves and check each player's view of both HP values.
        both(A, 6, 65);
        play(0, Down, 5);
        wait(31);
        both(A, 6, 660);
        both(B, 5, 8, 15);
        pairAt(0xd016, 20, 15);
        pairAt(0xcfe7, 15, 20);
        if (capture) capture("battle");
        both(A, 6, 8, 90);
        wait(130);
        both(A, 6, 8, 140);
        wait(170);
        both(A, 6, 8, 110);
        wait(120);
        pairAt(0xd016, 20, 0);
        play(0, Down, 6);  // The right player sends out Rattata.
        wait(31);
        play(0, A, 6);
        wait(115);
        both(A, 6, 8, 55);
        wait(125);
        pairAt(0xd014, 176, 165);
        pairAt(0xcfe5, 165, 176);
        pairAt(0xd016, 17, 2);
        pairAt(0xcfe7, 2, 17);
        if (capture) capture("battle-round");
        both(A, 6, 8, 34);
        wait(120);
        both(A, 5, 12, 12);
        wait(166);
        pairAt(0xcf0b, 0, 1);  // Win and loss.
        pairAt(0xd016, 14, 0);
        wait(380);
        pairAt(0xd057, 0, 0);
        pairAt(0xd12b, 1, 1);
        pairAt(0xd16d, 25, 25);
        pairAt(0xd199, 15, 15);
        reset();
        pairAt(0xd164, 176, 176);
        pairAt(0xd165, 165, 165);
        pairAt(0xd16d, 25, 25);
        check(left.saveGeneration == 1 && right.saveGeneration == 1, "Battle overwrote a party");
        std::cout << "Colosseum battle and Continue passed, " << wire.transfers() << " bytes exchanged\n";
    }
};
} // namespace red::test
