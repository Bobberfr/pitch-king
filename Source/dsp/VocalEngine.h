#pragma once
#include "PitchCorrectionEngine.h"
#include "PitchShifter.h"

namespace pk {

enum class VoiceRange { Auto = 0, Low, Baritone, Tenor, Alto, Soprano, Custom };

struct EngineSettings
{
    CorrectionSettings correction;
    VoiceRange range = VoiceRange::Auto;
    double customMinHz = 80, customMaxHz = 900;
    bool studioQuality = false;
    double sensitivity = 0.5, octaveGuard = 0.7;
    bool formantPreserve = true;
    double formantShift = 0;
};

struct Telemetry { bool voiced = false; float inMidi = 0, outMidi = 0, confidence = 0, shift = 0; int target = -1; };

inline void rangeLimits(const EngineSettings& s, double& lo, double& hi)
{
    switch (s.range)
    {
        case VoiceRange::Low:      lo = 55;  hi = 350;  break;
        case VoiceRange::Baritone: lo = 80;  hi = 450;  break;
        case VoiceRange::Tenor:    lo = 110; hi = 650;  break;
        case VoiceRange::Alto:     lo = 150; hi = 850;  break;
        case VoiceRange::Soprano:  lo = 220; hi = 1300; break;
        case VoiceRange::Custom:   lo = s.customMinHz; hi = std::max(s.customMaxHz, s.customMinHz * 2); break;
        case VoiceRange::Auto:
        default:                   lo = s.studioQuality ? 65 : 90; hi = 1100; break;
    }
    lo = std::max(45.0, std::min(500.0, lo));
    hi = std::min(1600.0, hi);
}

/** The whole signal path. Allocation happens only in prepare(). */
class VocalEngine
{
public:
    PitchCorrectionEngine corrector;

    void prepare(double sampleRate)
    {
        sr = std::max(8000.0, std::min(384000.0, sampleRate));
        hop = std::max(16, (int) std::lround(sr / 375.0));
        detector.prepare(sr);
        shifter.prepare(sr);
        corrector.prepare(sr / hop);
        configuredLo = -1;
        configure(EngineSettings{});
    }

    /** Safe on the audio thread. Resets state only if the latency layout changes. */
    void configure(const EngineSettings& s)
    {
        settings = s;
        formants.preserve = s.formantPreserve;
        formants.shiftSemitones = s.formantShift;

        double lo, hi;
        rangeLimits(s, lo, hi);
        detector.configure(lo, hi, s.studioQuality ? 1.5 : 1.0);
        if (lo != configuredLo || s.studioQuality != configuredStudio)
        {
            configuredLo = lo; configuredStudio = s.studioQuality;
            const int pMax = std::min((int) std::ceil(sr / lo), 8000);
            latency = 2 * pMax + (int) std::lround(sr * (s.studioQuality ? 0.008 : 0.002));
            shifter.configure(pMax, latency, s.studioQuality);
            reset();
        }
    }

    void reset()
    {
        detector.reset(); analyzer.reset(); corrector.reset(); shifter.reset(); frames.reset();
        countdown = hop; telemetry = {};
    }

    int latencySamples() const { return latency; }
    const Telemetry& lastTelemetry() const { return telemetry; }

    /** Returns true when new telemetry was produced by this sample. */
    bool processSample(double inL, double inR, double& outL, double& outR, double& dryL, double& dryR)
    {
        shifter.push(inL, inR);
        detector.push(0.5 * (inL + inR));
        bool updated = false;
        if (--countdown <= 0)
        {
            countdown = hop;
            analyseFrame();
            updated = true;
        }
        shifter.pull(frames, formants, outL, outR, dryL, dryR);
        return updated;
    }

private:
    void analyseFrame()
    {
        const RawPitch raw = detector.analyse(PitchConfidenceAnalyzer::dipThreshold(settings.sensitivity));
        const PitchEstimate e = analyzer.analyse(raw, detector, settings.sensitivity, settings.octaveGuard);
        const CorrectionResult c = corrector.process(e, settings.correction);

        Frame f;
        f.time = (double) shifter.inputPosition() - (e.voiced ? raw.delaySamples : hop);
        f.voiced = e.voiced;
        f.period = e.voiced ? sr / e.hz : 0;
        f.ratio = std::pow(2.0, c.shift / 12.0);
        frames.push(f);

        telemetry.voiced = e.voiced;
        telemetry.inMidi = (float) e.midi;
        telemetry.outMidi = (float) c.outMidi;
        telemetry.confidence = (float) e.confidence;
        telemetry.shift = (float) (e.voiced ? c.shift : 0.0);
        telemetry.target = e.voiced ? c.target : -1;
    }

    double sr = 48000, configuredLo = -1;
    bool configuredStudio = false;
    int hop = 128, countdown = 128, latency = 1000;
    EngineSettings settings;
    PitchDetectionEngine detector;
    PitchConfidenceAnalyzer analyzer;
    PitchShifter shifter;
    FormantProcessor formants;
    FrameHistory frames;
    Telemetry telemetry;
};

} // namespace pk
