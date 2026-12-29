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
    // The generated load reads STAT at retirement. The status signal
    // observed by the load still refers to the preceding bus cycle.
    // On a visible line the OAM phase is reported after line advance.
    int statusMode() const {
        if (!enabled()) return 0;
        if (line_ >= height) return 1;
        if (dot_ < 8 && !startup_) return line_ == 0 ? 1 : 0;
        if (dot_ < 84) return 2;
        return dot_ < drawEnd_ + 4 ? 3 : 0;
    }
    // VRAM bus accesses are sampled four dots before retirement.
    bool vramAllowed() const {
        return !enabled() || line_ >= height || dot_ < 84 || dot_ >= drawEnd_ + 4;
    }
    void setControl(Byte value);
    void setPalette(unsigned index, Byte value);
    void setWindowX(Byte value);
    // The DMA bus carries one of the 160 bytes for four dots at a time.
    void startObjectTransfer() { dmaEnd_ = dot_ + int(objects.size()) * 4; }
    // Return true at entry to VBlank. A call never spans a whole frame.
    bool advance(unsigned dots);
    int untilVBlank() const;
    void renderLine(Byte line);

private:
    Byte line_ = 0;
    int dot_ = 0, drawEnd_ = 252, windowLine_ = 0;
    int dmaEnd_ = 0, windowGap_ = width;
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
    int compositionDot() const { return drawEnd_ + 9; }
    int beamX(int phase = 0) const;
    void selectObjects(int y);
    void compose(int y);
    Byte pixel(int base, int x, int y) const;
};
} // namespace red
