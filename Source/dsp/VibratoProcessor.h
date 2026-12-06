#pragma once
#include "Common.h"

namespace pk {

/** Isolates the singer's vibrato (about 3.5-8 Hz pitch movement) and
    generates optional synthetic vibrato. Works in semitones. */
class VibratoProcessor
{
public:
    void prepare(double frameRate) { fr = frameRate; filter.bandpass(fr, 5.5, 1.1); reset(); }
    void reset() { filter.reset(); phase = 0; }
    void newNote() { filter.reset(); }

    double extract(double deviation) { return filter.process(std::max(-2.0, std::min(2.0, deviation))); }

    double synth(double rateHz, double depthCents, double noteSeconds, double delaySeconds)
    {
        phase += 2 * kPi * rateHz / fr;
        if (phase > 2 * kPi) phase -= 2 * kPi;
        const double fade = std::max(0.0, std::min(1.0, (noteSeconds - delaySeconds) / 0.25));
        return fade * (depthCents / 100.0) * std::sin(phase);
    }

private:
    double fr = 375, phase = 0;
    Biquad filter;
};

} // namespace pk
