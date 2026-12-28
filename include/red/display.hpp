#pragma once

#include "red/types.hpp"

namespace red {
// A line is composed at the transition into HBlank. Changes to SCX during
// HBlank apply to the following line (title, battle entry and wave effects).
class Display {
public:
    std::array<Byte, 8192> tiles{};
    std::array<Byte, 160> objects{};
    Frame frame{};
    Byte control = 0x91, scrollY = 0, scrollX = 0, compare = 0;
    Byte background = 0xfc, object0 = 0xff, object1 = 0xff;
    Byte windowY = 0, windowX = 0;

    bool enabled() const { return (control & 0x80) != 0; }
    Byte ly() const {
        if (line_ == 153 && !startup_) return 0;
        if (line_ < 143 && dot_ >= dotsPerLine - 4 - (startup_ && !line_ ? 8 : 0))
            return Byte(line_ + 1);
        return line_;
    }
    int mode() const {
        if (!enabled()) return 0;
        if (line_ >= height) return 1;
        if (dot_ < 80) return 2;
        return dot_ < drawEnd_ ? 3 : 0;
    }
    void setControl(Byte value);
    void setPalette(unsigned index, Byte value);
    void setWindowX(Byte value);
    // Return true at entry to VBlank. A call never spans a whole frame.
    bool advance(unsigned dots);
    int untilVBlank() const;
    void renderLine(Byte line);

private:
    Byte line_ = 0;
    int dot_ = 0, drawEnd_ = 252, windowLine_ = 0;
    bool windowStarted_ = false, startup_ = false;
    Frame writing_{};
    std::array<int, 10> selected_{};
    int count_ = 0;
    Byte lineWindowX_ = 0;
    struct PaletteLine {
        std::array<Byte, width> value{};
        bool split = false;
        Byte at(int x, Byte current) const { return split ? value[x] : current; }
    };
    std::array<PaletteLine, 3> palettes_{};
    int beamX() const;
    void selectObjects(int y);
    void compose(int y);
    Byte pixel(int base, int x, int y) const;
};
} // namespace red
