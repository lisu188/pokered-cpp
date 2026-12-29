#include "chapter.hpp"
#include "red/save.hpp"

#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

using namespace red;
namespace fs = std::filesystem;
namespace {
void opening(const fs::path& path, Byte starter, Byte rival, bool native) {
    auto story = std::make_unique<test::Chapter>();
    auto& game = story->game;
    game.useNative = native;
    story->run(path);
    auto checkParty = [&](Game& g) {
        if (g.read(0xd35e) != 0 || g.read(0xd163) != 1 || g.read(0xd164) != starter ||
            g.read(0xd717) != starter || g.read(0xd715) != rival || g.read(0xd18c) != 6 ||
            g.read(0xd088) != 2)
            throw std::runtime_error(path.string() + " starter or rival mismatch " + g.describe());
    };
    checkParty(game);
    if (!game.saveGeneration || !validSave(game.completedSave))
        throw std::runtime_error("No valid save in " + path.string());
    auto restart = std::make_unique<Game>(translatedProgram());
    restart->useNative = native;
    restart->sram = game.completedSave;
    for (int i = 0; i < 550; ++i) restart->runFrame(0);
    for (int i = 0; i < 840; ++i) restart->runFrame(i % 12 < 6 ? A : 0);
    for (int i = 0; i < 120; ++i) restart->runFrame(0);
    checkParty(*restart);
    for (Word p = 0xd16b; p < 0xd16b + 44; ++p)
        if (game.read(p) != restart->read(p))
            throw std::runtime_error("Continue changed the starter in " + path.string());
    std::cout << path.filename().string() << (native ? " native" : " generated")
              << " selection, victory, save and Continue passed\n";
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Expected tests directory");
    const fs::path folder = argv[1];
    for (bool native : {true, false}) {
        opening(folder / "opening.txt", 176, 177, native);
        opening(folder / "squirtle.txt", 177, 153, native);
        opening(folder / "bulbasaur.txt", 153, 176, native);
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
