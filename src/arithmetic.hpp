#pragma once

#include "red/types.hpp"

#include <bit>
#include <cstdint>

namespace red::routines::arithmetic {

// The high byte is reduced by repeated subtraction. The remaining bytes
// contribute one subtraction per set quotient bit. This accounts for both
// the ordinary shift steps and the extra work to bring down the next byte.
constexpr unsigned divideClocks(std::uint32_t quotient, unsigned bytes) {
    const unsigned shifts = (bytes - 1) * 8;
    const unsigned high = quotient >> shifts;
    const unsigned rest = quotient & ((1u << shifts) - 1);
    const unsigned reloads = bytes > 2 ? bytes - 2 : 0;
    return 316 + 344 * shifts + 120 * reloads + 144 * (high + std::popcount(rest));
}

constexpr unsigned multiplyClocks(Byte multiplier) {
    return 1620 + 172 * std::popcount(multiplier);
}
} // namespace red::routines::arithmetic
