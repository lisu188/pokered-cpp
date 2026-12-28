#include "red/save.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace red {
namespace fs = std::filesystem;

bool hasName(const Save& ram) {
    auto first = ram.begin() + 0x2598;
    return std::find(first, first + 11, 0x50) != first + 11;
}

Byte mainChecksum(const Save& ram) {
    Byte sum = 0;
    for (std::size_t i = 0x2598; i < 0x3523; ++i) sum += ram[i];
    return Byte(~sum);
}

bool validSave(const Save& ram) {
    return hasName(ram) && mainChecksum(ram) == ram[0x3523];
}

bool erased(const Save& ram) {
    return std::all_of(ram.begin(), ram.end(), [](Byte b) { return b == 0xff; });
}

Save readSave(const fs::path& path) {
    Save result;
    result.fill(0xff);
    if (!fs::exists(path)) return result;
    std::ifstream in(path, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(result.data()), result.size()) ||
        in.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("Cannot load this save. Expected 32,768 bytes. The file was left untouched.");
    if (!validSave(result) && !erased(result))
        throw std::runtime_error("Save validation failed. Preserve the file and restore a valid backup.");
    return result;
}

static void replaceFile(const fs::path& from, const fs::path& to) {
#ifdef _WIN32
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::system_error(int(GetLastError()), std::system_category(), "Replacing save");
#else
    fs::rename(from, to);
#endif
}

void writeSave(const fs::path& path, const Save& bytes) {
    if (!validSave(bytes) && !erased(bytes))
        throw std::runtime_error("Refusing to persist an incomplete save.");
    if (path.empty()) throw std::runtime_error("Save path is empty.");
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    const auto suffix = ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto temp = path;
    temp += suffix;
    auto backup = path;
    backup += ".bak";
    auto staging = backup;
    staging += suffix;
    try {
        {
            std::ofstream out(temp, std::ios::binary);
            out.exceptions(std::ios::badbit | std::ios::failbit);
            out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            out.close();
        }
        if (readSave(temp) != bytes) throw std::runtime_error("Save verification failed.");
        if (fs::exists(path)) {
            const auto prior = readSave(path);
            if (prior == bytes) { fs::remove(temp); return; }
            if (validSave(prior)) {
                fs::copy_file(path, staging);
                if (readSave(staging) != prior) throw std::runtime_error("Backup verification failed.");
                replaceFile(staging, backup);
            }
        }
        replaceFile(temp, path);
    } catch (...) {
        std::error_code ec;
        fs::remove(temp, ec);
        fs::remove(staging, ec);
        throw;
    }
}
} // namespace red
