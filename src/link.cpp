#include "red/link.hpp"

#include <algorithm>

namespace red {
namespace {
constexpr Tick skew = dotsPerFrame / 2;
}

void LinkCable::transfer(Game& driver, Game& peer, Byte sent) {
    // At the last clock edge, the sender has already raised its serial
    // interrupt and released SC. An unarmed peer leaves the input high.
    if ((peer.serialControl_ & 0x81) != 0x80) return;
    driver.serialData_ = peer.serialData_;
    peer.serialData_ = sent;
    peer.serialControl_ &= 0x7f;
    peer.interrupts |= 8;
    ++transfers_;
}

void LinkCable::advance(Game& left, Game& right, Tick until) {
    // A transfer lasts 4096 clocks. Even while idle, synchronize at
    // shorter intervals so a new transfer cannot finish unnoticed.
    while (now_ < until) {
        Tick stop = std::min(until, now_ + 2048);
        const Tick first = left.now + left.serialLeft_;
        const Tick second = skew + right.now + right.serialLeft_;
        const bool clock1 = left.serialLeft_ > 0;
        const bool clock2 = right.serialLeft_ > 0;
        if (clock1) stop = std::min(stop, first);
        if (clock2) stop = std::min(stop, second);
        const Byte a = left.serialData_, b = right.serialData_;
        if (left.now < stop) left.runUntil(stop);
        if (right.now + skew < stop) right.runUntil(stop - skew);

        // A CPU instruction can end just beyond the current deadline.
        // Settle both serial ports before either CPU handles an interrupt.
        if (clock1 && left.now >= first && !left.serialLeft_ && (left.serialControl_ & 0x81) == 1)
            transfer(left, right, a);
        if (clock2 && right.now + skew >= second && !right.serialLeft_ && (right.serialControl_ & 0x81) == 1)
            transfer(right, left, b);
        now_ = stop;
    }
}

void LinkCable::frame(Game& left, Byte leftInput, Game& right, Byte rightInput) {
    left.keys = leftInput;
    right.keys = rightInput;
    left.audio.discard();
    right.audio.discard();
    advance(left, right, now_ + dotsPerFrame);
    left.audio.advance(left.now);
    right.audio.advance(right.now);
    ++left.frames;
    ++right.frames;
}
} // namespace red
