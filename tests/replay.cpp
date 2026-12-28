#include "red/game.hpp"
#include "red/save.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace red;
namespace {
std::uint32_t crc(std::span<const Byte> bytes, bool pixels = false) {
    constexpr auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (unsigned i = 0; i < t.size(); ++i) {
            unsigned v = i;
            for (int j = 0; j < 8; ++j) v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0u);
            t[i] = v;
        }
        return t;
    }();
    constexpr Byte gray[4]{255, 153, 85, 0};
    std::uint32_t value = ~0u;
    for (auto v : bytes)
        value = (value >> 8) ^ table[(value ^ (pixels ? gray[v] : v)) & 255];
    return ~value;
}

void check(bool pass, const std::string& message) {
    if (!pass) throw std::runtime_error(message);
}

int compareReference(bool exact, Save& battery, bool restart, bool another) {
    auto game = std::make_unique<Game>(translatedProgram());
    auto& g = *game;
    g.useNative = !exact;
    if (restart) g.sram = battery;
    Tick until = 0;
    check(bool(std::cin >> until) && until > 0 && until < 2 * frequency, "Missing reference origin");
    g.runUntil(until);
    g.audio.advance(g.now);
    unsigned screens = 0, maps = 0, players = 0;
    while (std::cin >> until && until) {
        std::uint32_t expectedFrame, expectedMap, expectedPlayer;
        int keys;
        check(bool(std::cin >> keys >> expectedFrame >> expectedMap >> expectedPlayer) && keys >= 0 && keys < 256 &&
              until > g.now && until - g.now < 2 * dotsPerFrame, "Invalid reference sample");
        g.keys = Byte(keys);
        g.audio.discard();
        g.runUntil(until);
        g.audio.advance(g.now);
        ++g.frames;
        const auto actualFrame = crc(g.display.frame, true);
        const auto actualMap = crc({g.ram.data() + 0x3a0, 360});
        const auto actualPlayer = crc({g.ram.data() + 0x1158, 0xd35b - 0xd158});
        if (actualFrame != expectedFrame && ++screens <= 4)
            std::cerr << "Screen mismatch at " << g.describe() << '\n';
        if (actualMap != expectedMap && ++maps <= 4)
            std::cerr << "Tilemap mismatch at " << g.describe() << '\n';
        if (actualPlayer != expectedPlayer && ++players <= 4)
            std::cerr << "Player mismatch at " << g.describe() << '\n';
    }
    std::string bytes;
    check(g.frames && until == 0 && bool(std::cin >> bytes) && bytes.size() == 2 * g.sram.size(),
          "Incomplete reference stream");
    std::size_t different = 0;
    for (std::size_t i = 0; i < g.sram.size(); ++i) {
        const char* p = bytes.data() + 2 * i;
        unsigned value = 0;
        auto result = std::from_chars(p, p + 2, value, 16);
        check(result.ec == std::errc{} && result.ptr == p + 2, "Invalid battery bytes");
        if (g.sram[i] != value) ++different;
    }
    std::cout << (exact ? "Generated" : "Native") << " path, " << g.frames << " samples, "
              << screens << " screen mismatches, " << maps << " tilemap mismatches, "
              << players << " player mismatches, " << different << " differing SRAM bytes out of "
              << g.sram.size() << '\n';
    if (another) {
        check(g.saveGeneration && validSave(g.completedSave), "No completed save for restart");
        battery = g.completedSave;
    }
    return screens || maps || players || different ? 1 : 0;
}

const std::map<std::string, Byte> input{
    {"wait", 0}, {"a", A}, {"b", B}, {"start", Start}, {"select", Select},
    {"up", Up}, {"down", Down}, {"left", Left}, {"right", Right}
};

class Run {
public:
    Game g{translatedProgram()};
    std::ofstream trace;
    std::string prefix;
    bool heard = false;
    bool observedBattle = false;
    Tick firstVisible = 0;

    void advance(int frames, Byte keys) {
        while (frames--) {
            g.runFrame(keys);
            if (!heard) heard = std::any_of(g.audio.samples().begin(), g.audio.samples().end(),
                                             [](auto v) { return v > 100 || v < -100; });
            if (!firstVisible && std::any_of(g.display.frame.begin(), g.display.frame.end(),
                                            [](Byte v) { return v != 0; })) firstVisible = g.frames;
            if (g.ram[0x1057] == 2 && g.ram[0xfe5] == 0xb1) observedBattle = true;
            if (trace.is_open()) {
                trace << g.frames << ',' << g.vblanks << ',' << std::hex
                      << crc(g.display.frame, true) << ',' << crc({g.ram.data() + 0x3a0, 360})
                      << std::dec << ',' << int(g.read(0xff04)) << ',' << int(g.bank) << ','
                      << g.pc << ',' << int(keys) << '\n';
            }
        }
    }

    void mark(const std::string& title) {
        std::cout << title << ' ' << g.describe() << " lab=" << int(g.ram[0x15f0])
                  << " event=" << int(g.ram[0x174b]) << " flags=" << int(g.ram[0x1730])
                  << " crc=" << std::hex << crc(g.display.frame, true)
                  << " tilemap=" << crc({g.ram.data() + 0x3a0, 360})
                  << std::dec << " first=" << firstVisible << " native=" << g.nativeCalls << std::endl;
        if (prefix.empty()) return;
        check(title.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789") == std::string::npos,
              "Invalid label");
        std::ofstream pgm(prefix + title + ".pgm", std::ios::binary);
        pgm << "P5\n160 144\n255\n";
        for (auto b : g.display.frame) pgm.put(char(255 - 85 * b));
    }

    void replay(const std::string& file) {
        std::ifstream in(file);
        check(bool(in), "Unable to open input recording");
        for (std::string line; std::getline(in, line);) {
            std::istringstream row(line);
            std::string key;
            if (!(row >> key) || key.front() == '#') continue;
            if (key == "@") {
                std::string label;
                row >> label;
                mark(label);
                continue;
            }
            int hold = 0, count = 1, gap = 0;
            check(bool(row >> hold), "Bad input duration");
            if (row >> count) check(bool(row >> gap), "Missing release duration");
            check(hold > 0 && count > 0 && gap >= 0, "Invalid timing");
            for (int i = 0; i < count; ++i) {
                advance(hold, input.at(key));
                advance(gap, 0);
            }
        }
    }
};
} // namespace

int main(int argc, char** argv) try {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    if (argc < 2) throw std::runtime_error("Usage: red_replay INPUT [--trace PREFIX] [--exact] [--probe]");
    if (std::string_view(argv[1]) == "--compare") {
        const bool exact = std::string_view(argv[argc - 1]) == "--exact";
        const int count = argc > 2 + int(exact) ? std::stoi(argv[2]) : 1;
        check(count >= 1 && count <= 100, "Invalid number of recordings");
        Save battery{};
        int failures = 0;
        for (int i = 0; i < count; ++i)
            failures += compareReference(exact, battery, i > 0, i + 1 < count);
        return failures ? 1 : 0;
    }
    auto run = std::make_unique<Run>();
    bool probe = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view flag(argv[i]);
        if (flag == "--exact") run->g.useNative = false;
        else if (flag == "--probe") probe = true;
        else if (flag == "--trace" && i + 1 < argc) {
            run->prefix = argv[++i];
            run->trace.open(run->prefix + "frames.csv");
            run->trace << "frame,vblanks,screen,tilemap,div,bank,pc,keys\n";
        } else throw std::runtime_error("Bad option");
    }
    run->replay(argv[1]);
    if (probe) return 0;
    check(run->heard, "Silent audio stream");
    check(run->observedBattle, "Rival battle with Squirtle did not start");
    const auto& g = run->g;
    check(g.saveGeneration && validSave(g.completedSave), "Game did not commit a valid save");
    check(g.state().level == 6 && g.ram[0x1164] == 0xb0, "Starter did not win the battle");
    auto restart = std::make_unique<Run>();
    restart->g.sram = g.completedSave;
    restart->g.useNative = g.useNative;
    restart->advance(550, 0);
    for (int i = 0; i < 70; ++i) {
        restart->advance(6, A);
        restart->advance(6, 0);
    }
    restart->advance(120, 0);
    restart->mark("continued");
    const auto& continued = restart->g;
    for (int i : {0x1088, 0x135e, 0x1362, 0x1361, 0x1163, 0x1164, 0x118c, 0x174b, 0x15f0})
        check(g.ram[i] == continued.ram[i], "Continue lost progress at WRAM offset " + std::to_string(i));
    check(continued.ram[0x1088] == 2 && continued.state().party == 1, "Continue failed");
    std::cout << "Opening, rival battle, save, and Continue passed.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
