#pragma once
#include "PitchDetectionEngine.h"

namespace pk {

struct PitchEstimate { bool voiced = false; double hz = 0; double midi = 0; double confidence = 0; };

/** Voicing decision, level gate and octave-error protection. */
class PitchConfidenceAnalyzer
{
public:
    void reset() { lastMidi = 0; hasLast = false; jumpCount = 0; silentFrames = 0; voicedRun = 0; }

    static double dipThreshold(double sensitivity) { return 0.08 + 0.17 * sensitivity; }

    PitchEstimate analyse(const RawPitch& raw, const PitchDetectionEngine& det,
                          double sensitivity, double octaveGuard)
    {
        PitchEstimate e;
        const double gate = std::pow(10.0, (-42.0 - 28.0 * sensitivity) / 20.0);
        const double limit = 0.18 + 0.35 * sensitivity;           // max aperiodicity
        const double allowed = (voicedRun > 0) ? limit * 1.25 : limit;  // hysteresis

        if (! raw.found || raw.rms < gate || raw.aperiodicity > allowed)
        {
            voicedRun = 0;
            if (++silentFrames > 40) hasLast = false;
            return e;
        }

        double hz = raw.hz;
        double aper = raw.aperiodicity;
        double midi = hzToMidi(hz);

        if (hasLast && octaveGuard > 0)
        {
            const double jump = std::abs(midi - lastMidi);
            const bool suspicious = std::abs(jump - 12.0) < 1.5 || std::abs(jump - 19.0) < 1.0 || std::abs(jump - 24.0) < 1.5;
            if (suspicious && jumpCount < (int) std::lround(10 * octaveGuard))
            {
                // Is there still a believable dip near the previous period?
                const double prevPeriod = det.sampleRate() / midiToHz(lastMidi);
                for (int i = 0; i < raw.numCandidates; ++i)
                {
                    const auto& c = raw.candidates[i];
                    if (std::abs(c.period / prevPeriod - 1.0) < 0.08
                        && c.aperiodicity < raw.aperiodicity + 0.2 * octaveGuard)
                    {
                        hz = det.sampleRate() / c.period;
                        aper = c.aperiodicity;
                        midi = hzToMidi(hz);
                        ++jumpCount;
                        break;
                    }
                }
            }
            else if (! suspicious)
                jumpCount = 0;
        }

        silentFrames = 0;
        ++voicedRun;
        lastMidi = midi;
        hasLast = true;
        e.voiced = true;
        e.hz = hz;
        e.midi = midi;
        e.confidence = std::max(0.0, std::min(1.0, 1.0 - aper));
        return e;
    }

private:
    double lastMidi = 0;
    bool hasLast = false;
    int jumpCount = 0, silentFrames = 0, voicedRun = 0;
};

} // namespace pk
