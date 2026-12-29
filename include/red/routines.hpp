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
bool calculateStat(Game& g, Word& next);
bool experienceThreshold(Game& g, Word& next);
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
bool divide(Game& g, Word& next);
bool countBits(Game& g, Word& next);
bool addStrides(Game& g, Word& next);
bool checksum(Game& g, Word& next);
bool boxLocation(Game& g, Word& next);
bool countBoxes(Game& g, Word& next);
bool emptyBoxes(Game& g, Word& next);
bool boxChecksums(Game& g, Word& next);
bool adjustAmount(Game& g, Word& next);
bool copyData(Game& g, Word& next);
bool fillMemory(Game& g, Word& next);
bool clearSprites(Game& g, Word& next);
bool clearScreenArea(Game& g, Word& next);
bool lookAhead(Game& g, Word& next);
bool checkCoordinates(Game& g, Word& next);
bool findWarp(Game& g, Word& next);
bool warpPad(Game& g, Word& next);
bool scriptedSteps(Game& g, Word& next);
bool npcDirections(Game& g, Word& next);
bool criticalThreshold(Game& g, Word& next);
bool attackStats(Game& g, Word& next);
bool typeDamage(Game& g, Word& next);
bool calculateDamage(Game& g, Word& next);
bool randomizeDamage(Game& g, Word& next);
bool resolveCritical(Game& g, Word& next);
bool statusPenalty(Game& g, Word& next);
bool currentMove(Game& g, Word& next);
bool initialPP(Game& g, Word& next);
bool bonusPP(Game& g, Word& next);
bool consumePP(Game& g, Word& next);
bool refundPP(Game& g, Word& next);
bool resetStatStages(Game& g, Word& next);
bool residualDamage(Game& g, Word& next);
bool trainerPotion(Game& g, Word& next);
bool storePlayerHealth(Game& g, Word& next);
bool clearVolatileStatus(Game& g, Word& next);
bool restoreBattleStats(Game& g, Word& next);
} // namespace red::routines
