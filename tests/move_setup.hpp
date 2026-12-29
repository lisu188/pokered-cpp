#pragma once

#include "red/game.hpp"

namespace red::test {
inline void selectMove(Game& g, int id, bool enemy) {
    // Replace both copies of the chosen move in a private battle snapshot.
    const Byte base = translatedProgram().data.at(14 * bankSize + (id - 1) * 6 + 5);
    g.write(enemy ? 0xccdd : 0xccdc, Byte(id));
    g.write(enemy ? 0xcce2 : 0xcc2e, 0);
    g.write(enemy ? 0xcfed : 0xd01c, Byte(id));
    g.write(enemy ? 0xd8ac : 0xd173, Byte(id));
    g.write(enemy ? 0xcffe : 0xd02d, base);
    g.write(enemy ? 0xd8c1 : 0xd188, base);
}
} // namespace red::test
