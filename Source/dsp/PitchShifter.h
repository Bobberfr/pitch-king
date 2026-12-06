#pragma once
#include "FormantProcessor.h"

namespace pk {

/** What the shifter needs to know about the input around a given time. */
struct Frame { double time = 0; bool voiced = false; double period = 0; double ratio = 1; };

class FrameHistory
{
public:
    void reset() { count = 0; }
    void push(const Frame& f) { items[count++ & kMask] = f; }
    Frame at(double time) const
    {
        Frame best;
        if (count == 0) return best;
        double bd = 1.0e18;
        const int64_t oldest = std::max<int64_t>(0, count - kSize);
        for (int64_t i = count - 1; i >= oldest; --i)
        {
            const double d = std::abs(items[i & kMask].time - time);
            if (d < bd) { bd = d; best = items[i & kMask]; }
            else if (items[i & kMask].time < time) break;
        }
        return best;
    }
private:
    static constexpr int kSize = 512, kMask = kSize - 1;
    Frame items[kSize];
    int64_t count = 0;
};

/** Time-domain pitch-synchronous overlap-add shifter (TD-PSOLA).
    Both stereo channels share the same marks so the image stays put. */
class PitchShifter
{
public:
    static constexpr int kBits = 17;

    void prepare(double sampleRate)
    {
        sr = sampleRate;
        for (int c = 0; c < 2; ++c) { in[c].allocate(kBits); acc[c].allocate(kBits); }
        mono.allocate(kBits);
        weight.allocate(kBits);
        reset();
    }

    void configure(int maxPeriodSamples, int latencySamples, bool highQuality)
    {
        pMax = maxPeriodSamples; latency = latencySamples; hq = highQuality;
        unvoicedStep = std::max(16, std::min((int) (0.004 * sr), pMax));
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c) { in[c].clear(); acc[c].clear(); }
        mono.clear(); weight.clear();
        now = 0; markCount = 0; nextSynth = 0;
    }

    void push(double l, double r)
    {
        in[0][now] = l; in[1][now] = r; mono[now] = 0.5 * (l + r);
        ++now;
    }

    int64_t inputPosition() const { return now; }

    /** Call once after each push. Returns the sample delayed by the latency. */
    void pull(const FrameHistory& frames, const FormantProcessor& formants,
              double& outL, double& outR, double& dryL, double& dryR)
    {
        placeAnalysisMarks(frames);
        const int64_t t = now - 1 - latency;
        while (markCount > 0 && nextSynth - pMax <= (double) t)
            synthesiseGrain(frames, formants, t);

        outL = outR = dryL = dryR = 0;
        if (t < 0) return;
        const double norm = 1.0 / std::max(0.5, weight[t]);
        outL = acc[0][t] * norm;
        outR = acc[1][t] * norm;
        dryL = in[0][t];
        dryR = in[1][t];
        acc[0][t] = acc[1][t] = weight[t] = 0;
    }

private:
    struct Mark { double pos = 0; double period = 0; bool voiced = false; };
    static constexpr int kMarks = 1024, kMarkMask = kMarks - 1;

    Mark& mark(int64_t i) { return marks[i & kMarkMask]; }

    void addMark(const Mark& m) { marks[markCount++ & kMarkMask] = m; }

    void placeAnalysisMarks(const FrameHistory& frames)
    {
        for (;;)
        {
            const bool first = markCount == 0;
            const Mark prev = first ? Mark{} : mark(markCount - 1);
            const double probe = first ? 0.0 : prev.pos + (prev.voiced ? prev.period : unvoicedStep);
            if (probe + pMax > (double) now) return;

            const Frame f = frames.at(probe);
            if (! f.voiced)
            {
                addMark({ std::floor(first ? 0.0 : prev.pos + unvoicedStep), (double) unvoicedStep, false });
                continue;
            }
            const double P = std::max(16.0, std::min((double) pMax, f.period));
            double pos;
            if (first || ! prev.voiced)
                pos = (double) findPeak((int64_t) (prev.pos + 0.5 * P), (int64_t) P);
            else
                pos = alignToPrevious(prev.pos, prev.pos + P, P);
            const double spacing = first || ! prev.voiced ? P
                                 : std::max(0.8 * P, std::min(1.2 * P, pos - prev.pos));
            addMark({ pos, spacing, true });
        }
    }

    int64_t findPeak(int64_t start, int64_t length) const
    {
        int64_t best = start; double bv = -1;
        for (int64_t i = start; i < start + length; ++i)
            if (std::abs(mono[i]) > bv) { bv = std::abs(mono[i]); best = i; }
        return best;
    }

    /** Finds the position one period on whose waveform best matches the last mark. */
    double alignToPrevious(double prevPos, double guess, double P) const
    {
        const int64_t a = (int64_t) std::llround(prevPos);
        const int half = (int) (0.5 * P);
        const int range = std::max(2, (int) (0.12 * P));
        const int step = std::max(1, (int) (sr / 48000.0));
        const int64_t g = (int64_t) std::llround(guess);
        auto score = [&](int64_t b)
        {
            double xy = 0, yy = 1.0e-12;
            for (int i = -half; i <= half; i += step) { const double y = mono[b + i]; xy += mono[a + i] * y; yy += y * y; }
            return xy / std::sqrt(yy);
        };
        int best = 0; double bv = -1.0e18;
        for (int d = -range; d <= range; ++d)
        {
            const double v = score(g + d);
            if (v > bv) { bv = v; best = d; }
        }
        double frac = 0;
        if (best > -range && best < range)
        {
            const double l = score(g + best - 1), r = score(g + best + 1), den = l - 2 * bv + r;
            if (den < 0) frac = std::max(-0.5, std::min(0.5, 0.5 * (l - r) / den));
        }
        return (double) (g + best) + frac;
    }

    double read(const Ring& b, double pos) const
    {
        const int64_t i = (int64_t) std::floor(pos);
        const double t = pos - (double) i;
        if (t < 1.0e-9) return b[i];
        if (! hq)
        {
            const double xm = b[i - 1], x0 = b[i], x1 = b[i + 1], x2 = b[i + 2];
            const double c1 = 0.5 * (x1 - xm), c2 = xm - 2.5 * x0 + 2 * x1 - 0.5 * x2, c3 = 0.5 * (x2 - xm) + 1.5 * (x0 - x1);
            return ((c3 * t + c2) * t + c1) * t + x0;
        }
        // 8-point Hann-windowed sinc
        double sum = 0, norm = 0;
        const double s = std::sin(kPi * t);
        for (int k = -3; k <= 4; ++k)
        {
            const double x = t - k;
            const double sinc = ((k & 1) ? -s : s) / (kPi * x);
            const double h = sinc * (0.5 + 0.5 * std::cos(kPi * x / 4.0));
            sum += h * b[i + k];
            norm += h;
        }
        return sum / norm;
    }

    void synthesiseGrain(const FrameHistory& frames, const FormantProcessor& formants, int64_t t)
    {
        // Nearest analysis mark whose whole grain has already arrived.
        const int64_t oldest = std::max<int64_t>(0, markCount - kMarks);
        int64_t chosen = -1; double bd = 1.0e18;
        for (int64_t i = markCount - 1; i >= oldest; --i)
        {
            const Mark& m = mark(i);
            if (m.pos + m.period + 5 > (double) now) continue;
            const double d = std::abs(m.pos - nextSynth);
            if (d < bd) { bd = d; chosen = i; }
            else if (m.pos < nextSynth) break;
        }
        if (chosen < 0) { nextSynth += unvoicedStep; return; }

        const Mark m = mark(chosen);
        double centre = nextSynth, rate = 1.0, half = m.period, advance = m.period;
        if (m.voiced)
        {
            const double ratio = std::max(0.5, std::min(2.0, frames.at(nextSynth).ratio));
            rate = formants.grainReadRate(ratio);
            half = std::min((double) pMax, m.period / rate);
            advance = m.period / ratio;
        }
        else
        {
            // Unvoiced: copy in place, which reconstructs the input exactly.
            centre = m.pos;
            if (centre < nextSynth - 0.5 * unvoicedStep) centre = nextSynth;   // must always move forward
        }

        const int64_t first = std::max<int64_t>(std::max<int64_t>(0, t), (int64_t) std::ceil(centre - half));
        const int64_t last = (int64_t) std::floor(centre + half);
        const double readCentre = m.voiced ? m.pos : centre;
        for (int64_t n = first; n <= last; ++n)
        {
            const double u = (double) n - centre;
            const double w = 0.5 + 0.5 * std::cos(kPi * u / half);
            const double src = readCentre + u * rate;
            acc[0][n] += w * read(in[0], src);
            acc[1][n] += w * read(in[1], src);
            weight[n] += w;
        }
        nextSynth = centre + advance;
    }

    double sr = 48000;
    int pMax = 800, latency = 1700, unvoicedStep = 192;
    bool hq = false;
    int64_t now = 0, markCount = 0;
    double nextSynth = 0;
    Ring in[2], acc[2], mono, weight;
    Mark marks[kMarks];
};

} // namespace pk
