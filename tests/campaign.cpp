// Play the public button recordings with just the compiled program.
// The reference comparison in tools/reference.py checks every timestamp,
// while this runner checks named milestones without an external process.
#include "red/game.hpp"
#include "red/save.hpp"
#include "recording.hpp"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace red;
namespace fs = std::filesystem;
namespace {
const std::map<std::string, Byte> input{
    {"wait", 0}, {"a", A}, {"b", B}, {"start", Start}, {"select", Select},
    {"up", Up}, {"down", Down}, {"left", Left}, {"right", Right}
};

unsigned number(std::string_view text, unsigned limit, int base) {
    unsigned v{};
    auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, v, base);
    if (parsed.ec != std::errc{} || parsed.ptr != end || v > limit)
        throw std::runtime_error("Invalid checkpoint value " + std::string(text));
    return v;
}

class Chapter {
    // Measured once from cartridge entry to the first recorded input.
    // The following times come from this game, including periods with
    // the LCD powered off. No clock trace or saved game is loaded.
    Tick due_ = 1'201'472;
    void sample(Byte key) {
        const bool on = game.display.enabled();
        game.keys = key;
        game.audio.discard();
        due_ += dotsPerFrame;
        game.runUntil(due_, -1, Game::Stop::lcdChange);
        if (game.display.enabled() != on) {
            // The input boundary restarts on a power transition. LCD-off
            // periods start on the write bus cycle, four clocks before
            // the store instruction completes.
            due_ = game.display.enabled() ? game.now : game.now - 4;
        }
        game.audio.advance(game.now);
        ++game.frames;
    }

    void mark(const std::string& label, std::istringstream& row) {
        ++markers;
        for (std::string field; row >> field;) {
            const auto eq = field.find('=');
            if (eq == std::string::npos) throw std::runtime_error("Malformed checkpoint " + label);
            const auto address = number(std::string_view(field).substr(0, eq), 0xffff, 16);
            auto text = std::string_view(field).substr(eq + 1);
            const bool hex = text.starts_with("0x");
            if (hex) text.remove_prefix(2);
            const auto expected = number(text, 255, hex ? 16 : 10);
            const auto actual = game.read(Word(address));
            if (actual != expected)
                throw std::runtime_error(label + " expected " + field + ", found " +
                                         std::to_string(actual) + " at " + game.describe());
            ++checks;
        }
    }

public:
    Game game{translatedProgram()};
    unsigned markers = 0, checks = 0;

    void run(const fs::path& path) {
        game.runUntil(due_);
        game.audio.advance(game.now);
        recording(path.string(), [&](int n, const std::string& key) {
            const auto it = input.find(key);
            if (it == input.end()) throw std::runtime_error("Unknown button " + key);
            while (n--) sample(it->second);
        }, [&](const auto& label, auto& row) { mark(label, row); });
        if (!game.frames || !checks) throw std::runtime_error("No input or no checkpoint assertions");
    }
};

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
