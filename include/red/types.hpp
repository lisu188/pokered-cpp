#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace red {
using Byte = std::uint8_t;
using Word = std::uint16_t;
using Tick = std::uint64_t;
using Frame = std::array<Byte, 160 * 144>;
using Save = std::array<Byte, 32 * 1024>;
inline constexpr int width = 160;
inline constexpr int height = 144;
inline constexpr int frequency = 4'194'304;
inline constexpr int dotsPerLine = 456;
inline constexpr int dotsPerFrame = dotsPerLine * 154;
inline constexpr std::size_t bankSize = 0x4000;
inline constexpr std::size_t bankCount = 64;
constexpr Word pair(Byte hi, Byte lo) { return Word((unsigned(hi) << 8) | lo); }
constexpr Byte hi(Word v) { return Byte(v >> 8); }
constexpr Byte lo(Word v) { return Byte(v); }
constexpr int signedByte(Byte v) { return v < 128 ? int(v) : int(v) - 256; }
} // namespace red
