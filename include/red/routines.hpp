#pragma once

#include "red/game.hpp"

namespace red::routines {
// A successful call has retired exactly the indicated game routine and
// returned its continuation in next. A false result leaves the game untouched.
bool joypad(Game& g, Word& next);
bool scrollMap(Game& g, Word& next);
bool passable(Game& g, Word& next);
bool tilePairCollision(Game& g, Word& next);
bool badgeBoosts(Game& g, Word& next);
bool divideBytes(Game& g, Word& next);
bool inputCountdown(Game& g, Word& next);
bool playTime(Game& g, Word& next);
bool flags(Game& g, Word& next);
bool bagQuantity(Game& g, Word& next);
bool addItem(Game& g, Word& next);
bool opponentParty(Game& g, Word& next);
bool healthColor(Game& g, Word& next);
bool typeEffectiveness(Game& g, Word& next);
bool multiply(Game& g, Word& next);
bool countBits(Game& g, Word& next);
bool addStrides(Game& g, Word& next);
bool checksum(Game& g, Word& next);
} // namespace red::routines
