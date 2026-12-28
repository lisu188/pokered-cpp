// Play the public button recordings with just the compiled program.
// The reference comparison in tools/reference.py checks every timestamp,
// while this runner checks named milestones without an external process.
#include "chapter.hpp"
#include "red/save.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace red;
using red::test::Chapter;
namespace fs = std::filesystem;
namespace {
std::vector<std::string> order(const fs::path& list) {
    std::ifstream in(list);
    std::vector<std::string> out;
    for (std::string name; in >> name;) {
        if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") != std::string::npos ||
            std::find(out.begin(), out.end(), name) != out.end())
            throw std::runtime_error("Invalid chapter name " + name);
        out.push_back(name);
    }
    if (out.empty() || !in.eof()) throw std::runtime_error("Cannot read campaign order " + list.string());
    return out;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 2) throw std::runtime_error("Usage: red_campaign tests/campaign.list [--through NAME] [--exact]");
    const fs::path list{argv[1]};
    const auto names = order(list);
    bool exact = false;
    auto last = names.back();
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--exact") exact = true;
        else if (arg == "--through" && i + 1 < argc) last = argv[++i];
        else throw std::runtime_error("Invalid option " + std::string(arg));
    }
    if (std::find(names.begin(), names.end(), last) == names.end())
        throw std::runtime_error("Unknown chapter " + last);

    Save battery;
    battery.fill(0xff);
    Tick frames = 0;
    unsigned markers = 0, checks = 0;
    for (const auto& name : names) {
        std::cout << name << " " << std::flush;
        auto chapter = std::make_unique<Chapter>();
        auto& game = chapter->game;
        game.useNative = !exact;
        game.sram = battery;
        chapter->run(list.parent_path() / (name + ".txt"));
        frames += game.frames;
        markers += chapter->markers;
        checks += chapter->checks;
        std::cout << game.describe() << std::endl;
        if (name != names.back()) {
            if (!game.saveGeneration || !validSave(game.completedSave))
                throw std::runtime_error("Missing or invalid save after " + name);
            battery = game.completedSave;
        }
        if (name == last) break;
    }
    std::cout << (exact ? "Generated" : "Native") << " campaign passed " << frames
              << " samples, " << markers << " checkpoints, " << checks << " assertions\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
