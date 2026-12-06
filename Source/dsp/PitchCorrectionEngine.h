#pragma once
#include "NoteTargetSelector.h"
#include "PitchConfidenceAnalyzer.h"
#include "VibratoProcessor.h"

namespace pk {

struct CorrectionSettings
{
    double retuneMs = 20, humanize = 0, flex = 0, amount = 1;
    double transitionMs = 0, smoothing = 0.2;
    double vibratoKeep = 1, vibratoDepthCents = 0, vibratoRate = 5.5, vibratoDelayMs = 200;
};

struct CorrectionResult { double shift = 0; int target = -1; double outMidi = 0; };

/** Turns a pitch track into a smooth correction curve (semitones of shift). */
class PitchCorrectionEngine
{
public:
    NoteTargetSelector selector;

    void prepare(double frameRate) { dt = 1.0 / frameRate; vibrato.prepare(frameRate); reset(); }

    void reset()
    {
        selector.reset(); vibrato.reset();
        active = false; corr = 0; shift = 0; note = -1; noteTime = 0; gap = 0;
    }

    CorrectionResult process(const PitchEstimate& e, const CorrectionSettings& s)
    {
        CorrectionResult r;
        if (! e.voiced)
        {
            // Hold briefly through dropouts, then forget the phrase.
            gap += dt;
            if (gap > 0.08) { active = false; corr = 0; shift = 0; selector.reset(); vibrato.reset(); note = -1; }
            r.shift = shift; r.target = note;
            return r;
        }
        gap = 0;
        const double p = e.midi;

        if (! active || std::abs(p - smoothed) > 0.8) smoothed = p;
        else smoothed += smoothCoeff(dt, 0.04 * s.smoothing) * (p - smoothed);

        const int target = selector.select(smoothed - (active ? 0.5 * lastVib : 0.0));
        if (target < 0)
        {
            corr += smoothCoeff(dt, 0.02) * (0.0 - corr);
            shift = corr; note = -1; active = false;
            r.shift = shift; r.outMidi = p + shift;
            return r;
        }

        if (! active)
        {
            glide = target; centre = smoothed; corr = 0; noteTime = 0; lastVib = 0;
            vibrato.newNote(); active = true;
        }
        else if (target != note)
        {
            noteTime = 0; centre = smoothed; vibrato.newNote(); lastVib = 0;
        }
        note = target;
        noteTime += dt;

        glide += smoothCoeff(dt, s.transitionMs * 0.001 / 3.0) * (target - glide);

        const double vib = vibrato.extract(smoothed - centre);
        lastVib = vib;
        const double body = smoothed - vib;
        centre += smoothCoeff(dt, 0.12) * (body - centre);

        // Humanize: on sustained notes, correct the note centre and leave the
        // small movements around it alone.
        const double sustain = std::max(0.0, std::min(1.0, (noteTime - 0.12) / 0.2));
        const double h = s.humanize * sustain;
        const double reference = body + h * (centre - body);

        // Flex Tune: only attract pitches that are already near the note.
        double weight = 1.0;
        if (s.flex > 0)
        {
            const double outer = 0.3 + 1.7 * (1.0 - s.flex);
            const double inner = 0.4 * outer;
            const double d = std::abs(reference - target);
            const double w = std::max(0.0, std::min(1.0, (outer - d) / (outer - inner)));
            weight = 1.0 + std::min(1.0, s.flex * 4.0) * (w - 1.0);
        }

        const double wanted = (glide - reference) * weight;
        corr += smoothCoeff(dt, s.retuneMs * 0.001 / 3.0) * (wanted - corr);

        const double synth = vibrato.synth(s.vibratoRate, s.vibratoDepthCents, noteTime, s.vibratoDelayMs * 0.001);
        shift = s.amount * (corr + (s.vibratoKeep - 1.0) * vib) + synth;
        shift = std::max(-12.0, std::min(12.0, shift));

        r.shift = shift; r.target = target; r.outMidi = p + shift;
        return r;
    }

private:
    VibratoProcessor vibrato;
    double dt = 0.003, smoothed = 0, glide = 0, centre = 0, corr = 0, shift = 0;
    double noteTime = 0, gap = 0, lastVib = 0;
    int note = -1;
    bool active = false;
};

} // namespace pk
