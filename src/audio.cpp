#include "red/audio.hpp"

#include <algorithm>
#include <cmath>

namespace red {
namespace {
constexpr Byte masks[] = {
    0x80, 0x3f, 0x00, 0xff, 0xbf, 0xff, 0x3f, 0x00, 0xff, 0xbf,
    0x7f, 0xff, 0x9f, 0xff, 0xbf, 0xff, 0xff, 0x00, 0x00, 0xbf,
    0x00, 0x00
};
constexpr Byte duties[] = {0x01, 0x81, 0x87, 0x7e};
} // namespace

Byte Audio::read(Word address) const {
    const auto offset = address - 0xff10;
    if (offset >= 0x20) return port_[offset];
    if (offset == 0x16) {
        Byte result = power_ ? 0xf0 : 0x70;
        for (int i = 0; i < 4; ++i)
            if (voice_[i].playing) result |= Byte(1 << i);
        return result;
    }
    return offset > 0x16 ? 0xff : Byte(port_[offset] | masks[offset]);
}

bool Audio::dac(int i) const {
    return i == 2 ? (port_[10] & 0x80) != 0 : (port_[5 * i + 2] & 0xf8) != 0;
}

unsigned Audio::pitch(int i) const {
    const int base = 5 * i;
    return port_[base + 3] | ((port_[base + 4] & 7) << 8);
}

unsigned Audio::period(int i) const {
    if (i < 3) return (2048 - pitch(i)) * (i == 2 ? 2 : 4);
    const auto code = port_[18];
    const unsigned divisor = (code & 7) ? 16u * (code & 7) : 8u;
    return divisor << (code >> 4);
}

void Audio::trigger(int i) {
    auto& v = voice_[i];
    v.playing = dac(i);
    v.periodLeft = period(i);
    if (!v.length) v.length = i == 2 ? 256 : 64;
    if (i == 2) {
        v.position = 0;
        return;
    }
    const auto envelope = port_[i * 5 + 2];
    v.volume = envelope >> 4;
    v.envelope = envelope & 7;
    v.envelopeActive = v.envelope != 0;
    if (i == 3) noise_ = 0x7fff;
    if (i != 0) return;
    sweepShadow_ = pitch(0);
    sweepLeft_ = (port_[0] >> 4) & 7;
    sweeping_ = sweepLeft_ || (port_[0] & 7);
    sweepSubtracted_ = false;
    if (!sweepLeft_) sweepLeft_ = 8;
    if (port_[0] & 7) sweep(false);
}

void Audio::sweep(bool store) {
    const auto shift = port_[0] & 7;
    const auto delta = sweepShadow_ >> shift;
    const auto subtract = (port_[0] & 8) != 0;
    sweepSubtracted_ |= subtract;
    const unsigned next = subtract ? sweepShadow_ - delta : sweepShadow_ + delta;
    if (next > 2047) {
        voice_[0].playing = false;
    } else if (store && shift) {
        sweepShadow_ = next;
        port_[3] = Byte(next);
        port_[4] = Byte((port_[4] & 0xf8) | (next >> 8));
        sweep(false);
    }
}

void Audio::write(Word address, Byte value) {
    const int offset = address - 0xff10;
    if (offset >= 0x20) { port_[offset] = value; return; }
    if (offset == 0x16) {
        if (power_ && !(value & 0x80)) {
            std::fill_n(port_.begin(), 0x16, Byte(0));
            for (auto& v : voice_) v = {};
            sequencer_ = 0;
            sweeping_ = false;
        }
        power_ = value & 0x80;
        return;
    }
    if (!power_ || offset > 0x15 || offset == 5 || offset == 15) return;
    if (offset == 0 && (port_[0] & 8) && !(value & 8) && sweepSubtracted_)
        voice_[0].playing = false;
    port_[offset] = value;
    if (offset >= 20) return;
    const int i = offset / 5;
    auto& v = voice_[i];
    if (offset % 5 == 1) v.length = i == 2 ? 256 - value : 64 - (value & 63);
    if (!dac(i)) v.playing = false;
    if (offset % 5 == 4 && (value & 0x80)) trigger(i);
}

void Audio::clockSequencer() {
    if (!power_) return;
    if (!(sequencer_ & 1)) {
        for (int i = 0; i < 4; ++i) {
            auto& v = voice_[i];
            if ((port_[5 * i + 4] & 0x40) && v.length && !--v.length) v.playing = false;
        }
    }
    if ((sequencer_ & 3) == 2 && sweepLeft_ && !--sweepLeft_) {
        sweepLeft_ = (port_[0] >> 4) & 7;
        if (!sweepLeft_) sweepLeft_ = 8;
        else if (sweeping_ && voice_[0].playing) sweep(true);
    }
    if (sequencer_ == 7) {
        for (int i : {0, 1, 3}) {
            auto& v = voice_[i];
            if (!v.playing || !v.envelopeActive || !v.envelope || --v.envelope) continue;
            const Byte config = port_[5 * i + 2];
            v.envelope = config & 7;
            const int next = int(v.volume) + ((config & 8) ? 1 : -1);
            if (next < 0 || next > 15) v.envelopeActive = false;
            else v.volume = unsigned(next);
        }
    }
    sequencer_ = (sequencer_ + 1) & 7;
}

void Audio::resetDivider() {
    if (seqLeft_ <= 4096) clockSequencer();
    seqLeft_ = 8192;
}

int Audio::level(int i) const {
    const auto& v = voice_[i];
    if (!v.playing) return 0;
    if (i < 2)
        return (duties[port_[i * 5 + 1] >> 6] & (1 << v.position)) ? int(v.volume) : -int(v.volume);
    if (i == 3) return (noise_ & 1) ? -int(v.volume) : int(v.volume);
    const int gain = (port_[12] >> 5) & 3;
    if (!gain) return 0;
    const int packed = port_[0x20 + (v.position >> 1)];
    const int sample = (v.position & 1) ? packed & 15 : packed >> 4;
    return (2 * sample - 15) / (1 << (gain - 1));
}

// Integrate between transitions instead of sampling one instantaneous level.
// This also limits aliasing on high pitches and short noise periods.
void Audio::integrate(unsigned dots) {
    const int pan = port_[21];
    int left = 0, right = 0;
    for (int i = 0; i < 4; ++i) {
        const int value = level(i);
        if (pan & (16 << i)) left += value;
        if (pan & (1 << i)) right += value;
    }
    integrated_[0] += left * (((port_[20] >> 4) & 7) + 1) * int(dots);
    integrated_[1] += right * ((port_[20] & 7) + 1) * int(dots);
    sampleDots_ += int(dots);
}

void Audio::emit() {
    for (int side = 0; side < 2; ++side) {
        const double input = integrated_[side] * 52.0 / sampleDots_;
        const double out = input - capacitor_[side];
        capacitor_[side] = input - 0.996 * out;
        samples_.push_back(Sample(std::clamp(std::lround(out), -32768L, 32767L)));
        integrated_[side] = 0;
    }
    sampleDots_ = 0;
}

void Audio::advance(Tick to) {
    while (time_ < to) {
        const unsigned untilSample = (frequency - samplePhase_ + sampleRate - 1) / sampleRate;
        unsigned dots = unsigned(std::min<Tick>(to - time_, std::min(seqLeft_, untilSample)));
        for (const auto& v : voice_) if (v.playing) dots = std::min(dots, v.periodLeft);
        integrate(dots);
        time_ += dots;
        samplePhase_ += sampleRate * dots;
        if (samplePhase_ >= frequency) { samplePhase_ -= frequency; emit(); }
        for (int i = 0; i < 4; ++i) {
            auto& v = voice_[i];
            if (!v.playing || (v.periodLeft -= dots) != 0) continue;
            v.periodLeft = period(i);
            if (i == 3) {
                const Word feedback = (noise_ ^ (noise_ >> 1)) & 1;
                noise_ = Word((noise_ >> 1) | (feedback << 14));
                if (port_[18] & 8) noise_ = Word((noise_ & ~0x40) | (feedback << 6));
            } else {
                v.position = (v.position + 1) & (i == 2 ? 31 : 7);
            }
        }
        if (!(seqLeft_ -= dots)) { seqLeft_ = 8192; clockSequencer(); }
    }
}
} // namespace red
