#pragma once

#include "red/types.hpp"

#include <vector>

namespace red {
// A stereo playback device for the four hardware voices. All sound events
// originate in the user's cartridge. No sequencer or recording lives here.
class Audio {
public:
    static constexpr int sampleRate = 48'000;
    using Sample = std::int16_t;
    void advance(Tick to);
    void write(Word address, Byte value);
    Byte read(Word address) const;
    void resetDivider();
    const std::vector<Sample>& samples() const { return samples_; }
    void discard() { samples_.clear(); }

private:
    struct Voice {
        unsigned periodLeft = 0, position = 0, length = 0, volume = 0, envelope = 0;
        bool playing = false, envelopeActive = false;
    };
    Voice voice_[4]{};
    std::array<Byte, 0x30> port_{};
    bool power_ = true;
    unsigned sequencer_ = 0, seqLeft_ = 8192, sweepLeft_ = 0, sweepShadow_ = 0;
    bool sweeping_ = false, sweepSubtracted_ = false;
    Word noise_ = 0x7fff;
    Tick time_ = 0;
    unsigned samplePhase_ = 0;
    int sampleDots_ = 0;
    std::array<int, 2> integrated_{};
    std::array<double, 2> capacitor_{};
    std::vector<Sample> samples_;

    bool dac(int i) const;
    unsigned pitch(int i) const;
    unsigned period(int i) const;
    void trigger(int i);
    void sweep(bool store);
    void clockSequencer();
    void integrate(unsigned dots);
    void emit();
    int level(int i) const;
};
} // namespace red
