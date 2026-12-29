#pragma once

#include "red/types.hpp"

#include <filesystem>

namespace red {
// Hold one of these per interactive save. The handle owns the lock, so
// closing the game (even after a crash) does not leave a stale owner.
class SaveLock {
    int file_ = -1;
public:
    explicit SaveLock(const std::filesystem::path& path);
    SaveLock(const SaveLock&) = delete;
    SaveLock& operator=(const SaveLock&) = delete;
    ~SaveLock();
};

bool hasName(const Save& ram);
Byte mainChecksum(const Save& ram);
bool validSave(const Save& ram);
bool erased(const Save& ram);
Save readSave(const std::filesystem::path& path);
void validatePaths(const std::filesystem::path& left, const std::filesystem::path& right,
                   const std::filesystem::path& screenshot);
void writeSave(const std::filesystem::path& path, const Save& bytes);
void writeSavePair(const std::filesystem::path& left, const Save& first,
                   const std::filesystem::path& right, const Save& second);
} // namespace red
