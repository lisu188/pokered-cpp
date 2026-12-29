#pragma once

#include "red/game.hpp"
#include "recording.hpp"

#include <charconv>
#include <filesystem>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace red::test {
namespace fs = std::filesystem;
inline const std::map<std::string, Byte> input{
    {"wait", 0}, {"a", A}, {"b", B}, {"start", Start}, {"select", Select},
    {"up", Up}, {"down", Down}, {"left", Left}, {"right", Right}
};

inline unsigned number(std::string_view text, unsigned limit, int base) {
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

    void run(const fs::path& path, std::string_view through = {}) {
        bool done = false;
        game.runUntil(due_);
        game.audio.advance(game.now);
        recording(path.string(), [&](int n, const std::string& key) {
            if (done) return;
            const auto it = input.find(key);
            if (it == input.end()) throw std::runtime_error("Unknown button " + key);
            while (n--) sample(it->second);
        }, [&](const auto& label, auto& row) {
            if (done) return;
            mark(label, row);
            done = through == label;
        });
        if (!through.empty() && !done) throw std::runtime_error("Checkpoint not reached");
        if (!game.frames || !checks) throw std::runtime_error("No input or no checkpoint assertions");
    }
};
} // namespace red::test
