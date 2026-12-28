#pragma once

#include "red/types.hpp"

#include <filesystem>

namespace red {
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
