#pragma once

#include "../src/desktop.hpp"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace red::desktop {
// The render tests normally write nothing except temporary test saves.
// Opt in to a new directory when keeping private readbacks for inspection.
struct Captures {
    std::filesystem::path directory;

    Captures(int argc, char** argv) {
        if (argc == 2) return;
        if (argc != 4 || std::string_view(argv[2]) != "--capture")
            throw std::runtime_error("Expected test input followed by optional --capture NEW_DIRECTORY");
        directory = utf8Path(argv[3]);
        if (!std::filesystem::create_directory(directory))
            throw std::runtime_error("Choose a new directory for the private captures.");
    }

    bool enabled() const { return !directory.empty(); }

    std::filesystem::path file(std::string_view name) const {
#if SDL_VERSION_ATLEAST(3, 4, 0)
        constexpr auto extension = ".png";
#else
        constexpr auto extension = ".bmp";
#endif
        return directory / (std::string(name) + extension);
    }
};
} // namespace red::desktop
