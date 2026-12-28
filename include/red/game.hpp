#pragma once

#include "red/audio.hpp"
#include "red/display.hpp"
#include "red/registers.hpp"

#include <array>
#include <span>
#include <string>

namespace red {
class Game;
using Routine = Word (*)(Game&, Word);
using Data = std::array<Byte, bankSize * bankCount>;
struct Program {
    const Data& data;
    std::array<Routine, bankCount> banks;
    Routine dma;
};
const Program& translatedProgram();

enum Button : Byte {
    A = 1, B = 2, Select = 4, Start = 8, Right = 16, Left = 32, Up = 64, Down = 128
};

struct State {
    Byte map, x, y, facing, battle, party, starter, level, badges, menu;
    Word hp, enemyHP;
};

class Game {
public:
    explicit Game(const Program& program);
    Registers r;
    Display display;
    Audio audio;
    Save sram;
    std::array<Byte, 8192> ram{};
    std::array<Byte, 128> high{};
    Word pc = 0x100;
    Byte bank = 1, ramBank = 0, keys = 0;
    bool ramEnabled = false, ime = false, halted = false;
    bool useNative = true;
    Tick nativeCalls = 0;
    Byte interrupts = 0, enabled = 0;
    Tick now = 0, frames = 0, vblanks = 0;
    std::uint64_t saveGeneration = 0;
    Save completedSave{};

    void runFrame(Byte buttons);
    // Recorded button changes can be aligned to LCD power transitions.
    // The normal desktop scheduler always runs to its absolute deadline.
    enum class Stop { deadline, lcdChange };
    void runUntil(Tick end, int stopPC = -1, Stop stop = Stop::deadline);
    Word dispatch();
    State state() const;
    std::string describe() const;
    Word unmapped(Word address) const;

    Byte read(Word address);
    void write(Word address, Byte value);
    Word pop() {
        const auto low = read(r.sp++);
        const auto highByte = read(r.sp++);
        return pair(highByte, low);
    }
    void push(Word v) { write(--r.sp, hi(v)); write(--r.sp, lo(v)); }
    void write16(Word address, Word v) {
        write(address, lo(v));
        write(Word(address + 1), hi(v));
    }

    // Every translated operation retires at an instruction boundary. The
    // scheduler can return to this address after a video interrupt or a pause.
    void advance(unsigned clocks);
    bool yield() {
        if (enableDelay_ && --enableDelay_ == 0) ime = true;
        return now >= deadline_ || (ime && pending());
    }
    Word go(Word target, unsigned clocks) {
        advance(clocks);
        yield();
        return target;
    }
    Word call(Word target, Word resume, unsigned clocks = 24) {
        push(resume);
        return go(target, clocks);
    }
    Word ret(unsigned clocks = 16) { return go(pop(), clocks); }
    Word reti() { ime = true; enableDelay_ = 0; return ret(); }
    void disableInterrupts() { ime = false; enableDelay_ = 0; }
    void enableInterrupts() { enableDelay_ = 2; }
    bool pending() const { return (interrupts & enabled & 31) != 0; }
    void markSaved();
    bool canBatch(unsigned clocks) const {
        return !enableDelay_ && now + clocks <= deadline_ &&
               (!ime || (!pending() && !serialLeft_ && !(timerControl_ & 4)
                          && clocks < unsigned(display.untilVBlank())));
    }

private:
    friend class LinkCable;
    const Program& program_;
    Tick deadline_ = 0, nextFrame_ = 0;
    Stop stop_ = Stop::deadline;
    unsigned enableDelay_ = 0;
    Word divider_ = 0;
    Byte select_ = 0x30, serialData_ = 0, serialControl_ = 0;
    Byte timer_ = 0, modulo_ = 0, timerControl_ = 0;
    int serialLeft_ = 0;
    Byte stat_ = 0, dma_ = 0xff;
    Byte joypad() const;
    void interrupt();
    bool nativeRoutine(Word& next);
    Byte readPort(Word address);
    void writePort(Word address, Byte value);
};
} // namespace red
