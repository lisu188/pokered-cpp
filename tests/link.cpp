#include "link_session.hpp"

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>

using namespace red;

int main(int argc, char** argv) try {
    const bool exact = argc == 3 && std::string_view(argv[2]) == "--exact";
    if (argc != 2 && !exact) throw std::runtime_error("Usage: red_link tests [--exact]");
    const Save battery = test::deskSave(argv[1], exact);
    for (bool trade : {true, false}) {
        auto left = std::make_unique<Game>(translatedProgram());
        auto right = std::make_unique<Game>(translatedProgram());
        left->sram = right->sram = battery;
        left->useNative = right->useNative = !exact;
        LinkCable wire;
        test::LinkSession session{*left, *right, wire, [&](Byte a, Byte b, int frames) {
            while (frames--) wire.frame(*left, a, *right, b);
        }};
        if (trade) session.trade();
        else session.battle();
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
