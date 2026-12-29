#include "red/routines.hpp"

namespace red {
// Named C++ routines replace frequently executed sequences. Bound each fast
// path to a single uninterrupted time interval. The generated version handles
// interrupt boundaries and doubles as an independent differential test.
bool Game::nativeRoutine(Word& next) {
    switch (pc) {
    case 0x0082: return routines::clearSprites(*this, next);
    case 0x00b5: case 0x3913: return routines::copyData(*this, next);
    case 0x0c15: return routines::passable(*this, next);
    case 0x0c4a: return routines::tilePairCollision(*this, next);
    case 0x0e65: case 0x0e6f: case 0x0e79: case 0x0e85:
        return routines::scrollMap(*this, next);
    case 0x18c4: return routines::clearScreenArea(*this, next);
    case 0x2b7f: return routines::countBits(*this, next);
    case 0x34bf: case 0x34c7: case 0x34e4: return routines::checkCoordinates(*this, next);
    case 0x3442: case 0x350c: return routines::scriptedSteps(*this, next);
    case 0x366b: return routines::divideBytes(*this, next);
    case 0x36e0: return routines::fillMemory(*this, next);
    case 0x394a: return routines::calculateStat(*this, next);
    case 0x3a7d: case 0x3a87: return routines::addStrides(*this, next);
    case 0x3df9: return routines::healthColor(*this, next);
    case 0x4000:
        if (bank == 3) return routines::joypad(*this, next);
        return bank == 26 && routines::consumePP(*this, next);
    case 0x435f: return bank == 3 && routines::findWarp(*this, next);
    case 0x443d: return bank == 15 && routines::residualDamage(*this, next);
    case 0x4589: case 0x45be: return bank == 3 && routines::lookAhead(*this, next);
    case 0x464f: return bank == 15 && routines::opponentParty(*this, next);
    case 0x4787: return bank == 28 && routines::warpPad(*this, next);
    case 0x4d43: return bank == 15 && routines::storePlayerHealth(*this, next);
    case 0x4df1: return bank == 6 && routines::playTime(*this, next);
    case 0x4e04: return bank == 3 && routines::addItem(*this, next);
    case 0x4e36: return bank == 6 && routines::inputCountdown(*this, next);
    case 0x4f6a: return bank == 22 && routines::experienceThreshold(*this, next);
    case 0x5dcf: case 0x5e75: return bank == 15 && routines::attackStats(*this, next);
    case 0x5f65: return bank == 15 && routines::calculateDamage(*this, next);
    case 0x6038: return bank == 15 && routines::criticalThreshold(*this, next);
    case 0x6080: return bank == 15 && routines::resolveCritical(*this, next);
    case 0x6373: return bank == 15 && routines::refundPP(*this, next);
    case 0x63a5: return bank == 15 && routines::typeDamage(*this, next);
    case 0x6449: return bank == 15 && routines::typeEffectiveness(*this, next);
    case 0x6687: case 0x669f: return bank == 15 && routines::randomizeDamage(*this, next);
    case 0x6642: return bank == 3 && routines::bonusPP(*this, next);
    case 0x66da: return bank == 14 && routines::trainerPotion(*this, next);
    case 0x66fd: return bank == 20 && routines::lookAhead(*this, next);
    case 0x6abe: return bank == 15 && routines::currentMove(*this, next);
    case 0x6d27: case 0x6d64: return bank == 15 && routines::statusPenalty(*this, next);
    case 0x6e19: return bank == 15 && routines::badgeBoosts(*this, next);
    case 0x7476: return bank == 3 && routines::initialPP(*this, next);
    case 0x7669: return bank == 3 && routines::flags(*this, next);
    case 0x7820: case 0x7839: return bank == 3 && routines::adjustAmount(*this, next);
    case 0x7856: case 0x7858: return bank == 28 && routines::checksum(*this, next);
    case 0x7863: case 0x786b: return bank == 28 && routines::boxChecksums(*this, next);
    case 0x787b: return bank == 28 && routines::boxLocation(*this, next);
    case 0x7a4b: case 0x7a7f: return bank == 28 && routines::emptyBoxes(*this, next);
    case 0x7a84: case 0x7ab8: return bank == 28 && routines::countBoxes(*this, next);
    case 0x78a8: return bank == 3 && routines::bagQuantity(*this, next);
    case 0x79a0: return bank == 3 && routines::npcDirections(*this, next);
    case 0x7a37: return bank == 4 && routines::clearVolatileStatus(*this, next);
    case 0x7a43: return bank == 4 && routines::resetStatStages(*this, next);
    case 0x7a4a: return bank == 4 && routines::restoreBattleStats(*this, next);
    case 0x7d41: return bank == 13 && routines::multiply(*this, next);
    case 0x7da5: return bank == 13 && routines::divide(*this, next);
    default: break;
    }
    if (pc == 0x015f && canBatch(328)) {
        // ReadJoypad combines two active-low ports into the game's bit order.
        high[0x78] = keys;
        r.b = keys & 0xf0;
        r.c = 0;
        r.a = 0x30;
        r.f = Registers::z(keys);
        write(0xff00, r.a);
        next = ret(328);
        return true;
    }
    if (pc == 0x7a8f && bank == 4 && canBatch(104)) {
        // Random_ samples the divider twice. The addition carries into the
        // subtraction, so this is not equivalent to a host random generator.
        advance(8);
        r.b = hi(divider_);
        r.a = high[0x53];
        r.add(r.b, true);
        high[0x53] = r.a;
        advance(44);
        r.b = hi(divider_);
        r.a = high[0x54];
        r.sub(r.b, true);
        high[0x54] = r.a;
        next = ret(52);
        return true;
    }
    if (pc == 0xff80 && canBatch(680)) {
        // OAM transfer and the original high-RAM wait loop.
        advance(20);
        write(0xff46, 0xc3);
        r.a = 0;
        r.f = Byte(Registers::Z | Registers::N | (r.f & Registers::C));
        next = ret(660);
        return true;
    }
    return false;
}
} // namespace red
