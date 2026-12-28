#include "red/display.hpp"

#include <algorithm>
#include <utility>

namespace red {
namespace {
Byte shade(Byte palette, Byte color) {
    return Byte((palette >> (color * 2)) & 3);
}
int objectDelay(int x, Byte scroll) {
    return 6 + std::max(0, 5 - ((x + scroll) & 7));
}
} // namespace

void Display::setControl(Byte value) {
    if ((value ^ control) & 0x80) {
        dmaEnd_ = std::max(0, dmaEnd_ - dot_);
        line_ = 0;
        dot_ = 0;
        drawEnd_ = 252;
        windowStarted_ = false;
        windowLine_ = 0;
        startup_ = (value & 0x80) != 0;
        if (!(value & 0x80)) frame.fill(background & 3);
    }
    control = value;
}

int Display::untilVBlank() const {
    if (!enabled()) return dotsPerFrame;
    const int lines = line_ < height ? height - line_ : 154 + height - line_;
    const int adjustment = startup_ ? (line_ == 0 ? -8 : (line_ >= height ? 8 : 0)) : 0;
    return lines * dotsPerLine - dot_ + adjustment;
}

bool Display::advance(unsigned dots) {
    if (!enabled()) {
        dmaEnd_ -= int(std::min(dots, unsigned(dmaEnd_)));
        return false;
    }
    bool vblank = false;
    while (dots) {
        // On LCD restart, the first visible line is eight dots shorter.
        // The extra dots at the end of VBlank keep the frame period fixed.
        const int lineEnd = dotsPerLine + (startup_ ? (line_ == 0 ? -8 : (line_ == 153 ? 8 : 0)) : 0);
        int end = lineEnd;
        if (line_ < height) {
            if (dot_ < 80) end = 80;
            // The last pixel can still see a palette write retiring up to
            // eight dots into HBlank, for example during a battle flash.
            else if (dot_ < compositionDot()) end = compositionDot();
        }
        const int length = std::min(int(dots), end - dot_);
        dots -= unsigned(length);
        dot_ += length;
        if (dot_ != end) break;
        if (end == 80) {
            selectObjects(line_);
        } else if (end != lineEnd) {
            compose(line_);
        } else {
            dmaEnd_ = std::max(0, dmaEnd_ - lineEnd);
            dot_ = 0;
            if (++line_ == height) {
                if (!startup_) frame.swap(writing_);
                else frame.fill(background & 3);
                vblank = true;
            } else if (line_ == 154) {
                line_ = 0;
                startup_ = false;
                windowLine_ = 0;
                windowStarted_ = false;
            }
        }
    }
    return vblank;
}

void Display::selectObjects(int y) {
    lineWindowX_ = windowX;
    windowGap_ = width;
    for (auto& palette : palettes_) palette.split = false;
    if (y == windowY) windowStarted_ = true;
    drawEnd_ = 252 + (scrollX & 7);
    if ((control & 0x21) == 0x21 && windowStarted_ && windowX <= 166) drawEnd_ += 6;
    count_ = 0;
    if (!(control & 2)) return;
    const int size = (control & 4) ? 16 : 8;
    for (int i = 0; i < 160 && count_ < 10; i += 4) {
        const int row = y + 16 - objects[i];
        if (row < 0 || row >= size) continue;
        // The ten-object limit is applied in OAM order, before X priority.
        int n = count_++;
        while (n && objects[selected_[n - 1] + 1] > objects[i + 1]) {
            selected_[n] = selected_[n - 1];
            --n;
        }
        selected_[n] = i;
        if (objects[i + 1] < 168)
            drawEnd_ += objectDelay(objects[i + 1], scrollX);
    }
}

int Display::beamX(int phase) const {
    // Account for initial tile fetch, partial-tile scrolling and the write
    // bus phase. Restarting the fetcher for the window and for objects
    // postpones the pixels to their right.
    int x = dot_ + phase - 98 - (scrollX & 7);
    const int windowLeft = std::max(0, int(lineWindowX_) - 7);
    if ((control & 0x21) == 0x21 && windowStarted_ && x > windowLeft)
        x = std::max(windowLeft, x - 6);
    for (int i = 0; i < count_; ++i) {
        const int ox = objects[selected_[i] + 1];
        const int start = std::max(0, ox - 8);
        if (x <= start) break;
        x = std::max(start, x - objectDelay(ox, scrollX));
    }
    return x;
}

void Display::setPalette(unsigned index, Byte value) {
    Byte& current = index == 0 ? background : (index == 1 ? object0 : object1);
    if (enabled() && line_ < height && dot_ >= 80 && dot_ < compositionDot() && current != value) {
        auto& line = palettes_[index];
        if (!line.split) line.value.fill(current);
        line.split = true;
        // A background write mixes both palettes on the output dot.
        // While a sprite fetch stalls the beam no pixel leaves the FIFO.
        // The next pixel then sees the new palette without mixing.
        const int previous = beamX(-1);
        // On a line with object fetches the last pixel has already
        // cleared the FIFO once the beam passes x=159. A plain line
        // can still mix the final shade at the HBlank boundary.
        const int boundary = count_ ? previous : std::min(width - 1, previous);
        if (index == 0 && boundary >= 0 && boundary < width)
            line.value[boundary] = previous == beamX() ? value : Byte(current | value);
        const int first = std::clamp(boundary + int(index == 0), 0, width);
        std::fill(line.value.begin() + first, line.value.end(), value);
    }
    current = value;
}

void Display::setWindowX(Byte value) {
    // Once a row of the window has started, a horizontal shake changes
    // the next row. Do not shift pixels already scanned out.
    if (dot_ < 80) lineWindowX_ = value;
    else if (const int beam = beamX(); beam < int(lineWindowX_) - 7) {
        // The trigger has already been checked at this position.
        lineWindowX_ = (beam < std::max(0, int(value) - 7)) ? value : 167;
    } else if (value <= 166 && beam < int(value) - 7 && (int(value) - lineWindowX_) % 8 == 0) {
        // A second match at a tile boundary inserts one color-zero pixel
        // into the active window. Subsequent pixels shift right by one.
        windowGap_ = int(value) - 7;
    }
    windowX = value;
}

Byte Display::pixel(int base, int x, int y) const {
    const int p = base + 2 * y;
    const int bit = 7 - (x & 7);
    return Byte(((tiles[p] >> bit) & 1) | (((tiles[p + 1] >> bit) & 1) << 1));
}

void Display::renderLine(Byte line) {
    if (line >= height) return;
    selectObjects(line);
    compose(line);
    std::copy_n(writing_.begin() + line * width, width, frame.begin() + line * width);
}

void Display::compose(int y) {
    const bool bg = control & 1;
    const int left = int(lineWindowX_) - 7;
    const bool window = bg && windowStarted_ && (control & 0x20) && left < width;
    auto* out = writing_.data() + y * width;
    std::array<Byte, width> raw{};
    for (int x = 0; x < width; ++x) {
        if (!bg) { out[x] = 0; continue; }
        const bool inside = window && x >= left;
        const int sx = inside ? x - left - int(x > windowGap_) : (x + scrollX) & 255;
        const int sy = inside ? windowLine_ : (y + scrollY) & 255;
        const int map = (control & (inside ? 0x40 : 0x08)) ? 0x1c00 : 0x1800;
        const Byte tile = tiles[map + (sy / 8) * 32 + sx / 8];
        const int base = (control & 0x10) ? 16 * tile : 0x1000 + 16 * signedByte(tile);
        raw[x] = inside && x == windowGap_ ? 0 : pixel(base, sx, sy & 7);
        out[x] = shade(palettes_[0].at(x, background), raw[x]);
    }
    if (window) ++windowLine_;
    if (!count_) return;

    std::array<bool, width> claimed{};
    const int size = (control & 4) ? 16 : 8;
    int delay = scrollX & 7;
    bool windowFetched = false;
    for (int n = 0; n < count_; ++n) {
        const int i = selected_[n];
        const int x0 = int(objects[i + 1]) - 8;
        if (window && !windowFetched && left <= x0) {
            windowFetched = true;
            // A fetch at the left edge overlaps the window startup.
            if (x0 > 0) delay += 6;
        }
        delay += objectDelay(x0 + 8, scrollX);
        // Red occasionally starts DMA near the end of VBlank. If the
        // transfer still owns the bus when the sprite tile is fetched,
        // both its index and flags come from the byte in flight.
        const int fetch = 92 + std::max(0, x0) + delay;
        const int elapsed = fetch - dmaEnd_ + int(objects.size()) * 4;
        const bool overlap = elapsed >= 0 && fetch < dmaEnd_;
        const Byte attr = objects[overlap ? (elapsed / 4) : i + 3];
        const int tile = objects[overlap ? (elapsed / 4) : i + 2] & (size == 16 ? 0xfe : 0xff);
        int row = y + 16 - objects[i];
        if (row < 0 || row >= size) continue;
        if (attr & 0x40) row = size - 1 - row;
        for (int x = std::max(0, x0); x < std::min(width, x0 + 8); ++x) {
            if (claimed[x]) continue;
            const int dx = x - x0;
            const Byte color = pixel(tile * 16, (attr & 0x20) ? 7 - dx : dx, row);
            if (!color) continue;
            claimed[x] = true;
            if ((attr & 0x80) && raw[x]) continue;
            const Byte pal = (attr & 0x10) ? palettes_[2].at(x, object1) : palettes_[1].at(x, object0);
            out[x] = shade(pal, color);
        }
    }
}
} // namespace red
