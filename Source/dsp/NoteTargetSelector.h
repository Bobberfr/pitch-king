#pragma once
#include "Common.h"

namespace pk {

enum class TargetMode { Scale = 0, Midi, Manual };

constexpr int kNumScales = 15;   // last one is Custom

/** Bit n set = n semitones above the root is allowed. */
inline int scaleMask(int scaleIndex)
{
    static const int masks[kNumScales] = {
        0xAB5, // Major
        0x5AD, // Natural Minor
        0x9AD, // Harmonic Minor
        0xAAD, // Melodic Minor
        0x295, // Major Pentatonic
        0x4A9, // Minor Pentatonic
        0xFFF, // Chromatic
        0x6AD, // Dorian
        0x5AB, // Phrygian
        0xAD5, // Lydian
        0x6B5, // Mixolydian
        0x56B, // Locrian
        0x555, // Whole Tone
        0x4E9, // Blues
        0xFFF  // Custom (replaced by the user's note buttons)
    };
    return masks[std::max(0, std::min(kNumScales - 1, scaleIndex))];
}

/** Rotates a root-relative mask into absolute pitch classes (bit 0 = C). */
inline int rotateMask(int mask, int key) { return ((mask << key) | (mask >> (12 - key))) & 0xFFF; }

class NoteTargetSelector
{
public:
    TargetMode mode = TargetMode::Scale;
    int pitchClassMask = 0xFFF;
    int manualNote = 60;
    bool midiHeld[128] = {};

    void reset() { current = -1; }

    /** Returns the target MIDI note, or -1 when nothing should be corrected. */
    int select(double midi)
    {
        if (mode == TargetMode::Manual) return current = manualNote;

        int best = -1; double bestD = 1.0e9;
        const int centre = (int) std::lround(midi);
        auto allowed = [&](int n)
        {
            if (n < 0 || n > 127) return false;
            return mode == TargetMode::Midi ? midiHeld[n] : ((pitchClassMask >> (n % 12)) & 1) != 0;
        };
        const int span = mode == TargetMode::Midi ? 127 : 12;
        for (int n = centre - span; n <= centre + span; ++n)
            if (allowed(n) && std::abs(midi - n) < bestD) { bestD = std::abs(midi - n); best = n; }

        // Hysteresis: hold the current note until another is clearly closer.
        if (current >= 0 && best >= 0 && best != current && allowed(current)
            && bestD + 0.2 > std::abs(midi - current))
            best = current;

        return current = best;
    }

private:
    int current = -1;
};

} // namespace pk
