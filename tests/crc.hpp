#pragma once

#include "red/types.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace red::test {
inline std::uint32_t crc(std::span<const Byte> bytes, bool pixels = false) {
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
} // namespace red::test
