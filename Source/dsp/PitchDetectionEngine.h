#pragma once
#include "Common.h"

namespace pk {

struct PitchCandidate { double period = 0; double aperiodicity = 1; };

struct RawPitch
{
    bool found = false;
    double hz = 0;
    double aperiodicity = 1;   // YIN d'(tau): 0 = perfectly periodic
    double rms = 0;
    double delaySamples = 0;   // how far behind "now" the estimate is centred
    PitchCandidate candidates[16];
    int numCandidates = 0;     // periods in full-rate samples
};

/** YIN (cumulative mean normalised difference) F0 estimator.
    A decimated search finds the period; a full-rate pass refines it. */
class PitchDetectionEngine
{
public:
    void prepare(double sampleRate)
    {
        sr = sampleRate;
        decim = std::max(1, (int) std::floor(sr / 11000.0));
        low.allocate(17);
        cmnd.assign(4096, 1.0);
        const double cutoff = std::min(2800.0, 0.38 * sr / decim);
        lp1.lowpass(sr, cutoff, 0.5412);
        lp2.lowpass(sr, cutoff, 1.3066);
        reset();
    }

    void configure(double minHz, double maxHz, double windowScale)
    {
        fMin = minHz; fMax = maxHz; winScale = windowScale;
    }

    void reset() { low.clear(); lp1.reset(); lp2.reset(); written = 0; }

    void push(double x) { low[written++] = lp2.process(lp1.process(x)); }

    /** threshold: aperiodicity below which the first dip is accepted. */
    RawPitch analyse(double threshold)
    {
        RawPitch r;
        const double dsr = sr / decim;
        const int tauMax = std::min((int) std::ceil(dsr / fMin) + 1, (int) cmnd.size() - 2);
        const int tauMin = std::max(2, (int) std::floor(dsr / fMax));
        const int win = std::max(48, (int) (tauMax * winScale));
        const int64_t end = written - 1;

        double energy = 0;
        for (int j = 0; j < win; ++j) { const double v = low[end - (int64_t) j * decim]; energy += v * v; }
        r.rms = std::sqrt(energy / win);
        if (r.rms < 1.0e-5) return r;

        double running = 0;
        cmnd[0] = 1.0;
        for (int tau = 1; tau <= tauMax + 1; ++tau)
        {
            double d = 0;
            for (int j = 0; j < win; ++j)
            {
                const double e = low[end - (int64_t) j * decim] - low[end - (int64_t) (j + tau) * decim];
                d += e * e;
            }
            running += d;
            cmnd[(size_t) tau] = running > 0 ? d * tau / running : 1.0;
        }

        int chosen = -1, best = -1;
        for (int tau = tauMin; tau <= tauMax; ++tau)
        {
            const double v = cmnd[(size_t) tau];
            if (v > cmnd[(size_t) tau - 1] || v > cmnd[(size_t) tau + 1] || v > 0.7) continue;
            if (r.numCandidates < 16)
                r.candidates[r.numCandidates++] = { (double) tau * decim, v };
            if (chosen < 0 && v < threshold) chosen = tau;
            if (best < 0 || v < cmnd[(size_t) best]) best = tau;
        }
        if (chosen < 0) chosen = best;
        if (chosen < 0) return r;

        r.found = true;
        r.aperiodicity = cmnd[(size_t) chosen];
        const double period = refine(chosen * decim, win * decim);
        r.hz = sr / period;
        r.delaySamples = 0.5 * (win * decim + period);
        return r;
    }

    /** Full-rate refinement of a coarse period, with parabolic interpolation. */
    double refine(int coarse, int winSamples) const
    {
        const int64_t end = written - 1;
        const int lo = std::max(2, coarse - decim - 1), hi = coarse + decim + 1;
        const int step = std::max(1, decim / 2);
        auto diff = [&](int tau)
        {
            double d = 0;
            for (int j = 0; j < winSamples; j += step)
            {
                const double e = low[end - j] - low[end - j - tau];
                d += e * e;
            }
            return d;
        };
        int bt = lo; double bv = diff(lo);
        for (int t = lo + 1; t <= hi; ++t) { const double v = diff(t); if (v < bv) { bv = v; bt = t; } }
        const double a = diff(bt - 1), c = diff(bt + 1), den = a - 2 * bv + c;
        const double off = den > 0 ? std::max(-0.5, std::min(0.5, 0.5 * (a - c) / den)) : 0.0;
        return bt + off;
    }

    double sampleRate() const { return sr; }

private:
    double sr = 48000, fMin = 70, fMax = 1100, winScale = 1.0;
    int decim = 4;
    int64_t written = 0;
    Ring low;
    std::vector<double> cmnd;
    Biquad lp1, lp2;
};

} // namespace pk
