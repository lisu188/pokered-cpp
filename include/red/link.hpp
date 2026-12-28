#pragma once

#include "red/game.hpp"

namespace red {
// A pair of independently clocked copies. The second console powers up
// half a frame later, so two simultaneous inputs need not drive the bus
// on exactly the same clock. A linked game keeps this object for its life.
class LinkCable {
public:
    void frame(Game& left, Byte leftInput, Game& right, Byte rightInput);
    Tick transfers() const { return transfers_; }

private:
    Tick now_ = 0, transfers_ = 0;
    void advance(Game& left, Game& right, Tick until);
    void transfer(Game& driver, Game& peer, Byte sent);
};
} // namespace red
