#pragma once

#include "red/types.hpp"

#include <filesystem>

namespace red {
bool hasName(const Save& ram);
Byte mainChecksum(const Save& ram);
bool validSave(const Save& ram);
bool erased(const Save& ram);
Save readSave(const std::filesystem::path& path);
void writeSave(const std::filesystem::path& path, const Save& bytes);
} // namespace red
