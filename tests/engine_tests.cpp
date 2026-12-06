// Offline validation of the DSP engine against signals with known pitch.
#include "../Source/dsp/VocalEngine.h"
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>

using namespace pk;
using Sig = std::vector<double>;

static int failures = 0;
static void check(bool ok, const char* name, double value, const char* unit)
{
    std::printf("  [%s] %-58s %9.3f %s\n", ok ? "PASS" : "FAIL", name, value, unit);
    if (! ok) ++failures;
}

/** Synthetic vowel: band-limited harmonics shaped by three formant resonances. */
static Sig vowel(double sr, double seconds, std::function<double(double)> f0,
                 double breath = 0.0, double gain = 0.3)
{
    const double F[3] = { 700, 1220, 2600 }, B[3] = { 110, 130, 170 };
    auto env = [&](double f)
    {
        double a = 0.02;
        for (int i = 0; i < 3; ++i) { const double x = (f - F[i]) / B[i]; a += (i == 0 ? 1.0 : i == 1 ? 0.6 : 0.3) / (1 + x * x); }
        return a;
    };
    std::mt19937 rng(7);
    std::normal_distribution<double> nd(0, 1);
    Sig out((size_t) (sr * seconds));
    double phase = 0;
    for (size_t n = 0; n < out.size(); ++n)
    {
        const double f = f0(n / sr);
        phase += 2 * kPi * f / sr;
        double v = 0;
        for (int h = 1; h * f < std::min(5000.0, sr * 0.45); ++h)
            v += env(h * f) * std::sin(h * phase) / std::sqrt((double) h);
        out[n] = gain * v + breath * gain * nd(rng);
    }
    return out;
}

struct Run { Sig out, dry; std::vector<Telemetry> tel; std::vector<double> telTime; int latency = 0; };

static Run process(double sr, const Sig& in, const EngineSettings& s, int block = 256, int mask = 0xFFF)
{
    auto e = std::make_unique<VocalEngine>();
    e->prepare(sr);
    e->corrector.selector.pitchClassMask = mask;
    e->configure(s);
    Run r;
    r.latency = e->latencySamples();
    r.out.resize(in.size()); r.dry.resize(in.size());
    for (size_t start = 0; start < in.size(); start += (size_t) block)
    {
        e->configure(s);
        for (size_t n = start; n < std::min(in.size(), start + block); ++n)
        {
            double l, rr, dl, dr;
            if (e->processSample(in[n], in[n], l, rr, dl, dr)) { r.tel.push_back(e->lastTelemetry()); r.telTime.push_back(n / sr); }
            r.out[n] = l; r.dry[n] = dl;
        }
    }
    return r;
}

/** Independent F0 measurement for the output: long-window autocorrelation. */
static double measureHz(const Sig& x, double sr, size_t at, double expected)
{
    const int N = (int) (0.08 * sr);
    const int lo = (int) (sr / expected / 1.35), hi = (int) (sr / expected * 1.35) + 2;
    auto ac = [&](int lag)
    {
        double xy = 0, xx = 0, yy = 0;
        for (int i = 0; i < N; ++i) { const double a = x[at + i], b = x[at + i + lag]; xy += a * b; xx += a * a; yy += b * b; }
        return xy / std::sqrt(xx * yy + 1e-30);
    };
    int best = lo; double bv = -2;
    for (int l = lo; l <= hi; ++l) { const double v = ac(l); if (v > bv) { bv = v; best = l; } }
    const double a = ac(best - 1), c = ac(best + 1), den = a - 2 * bv + c;
    return sr / (best + (den < 0 ? 0.5 * (a - c) / den : 0));
}

static double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

struct Acc { double meanCents = 0, voicedRatio = 0; int octave = 0; };
static Acc accuracy(const Run& r, std::function<double(double)> truth, double skip = 0.15)
{
    Acc a; int n = 0, total = 0;
    for (size_t i = 0; i < r.tel.size(); ++i)
    {
        if (r.telTime[i] < skip) continue;
        ++total;
        if (! r.tel[i].voiced) continue;
        const double err = 100.0 * std::abs(r.tel[i].inMidi - hzToMidi(truth(r.telTime[i] - 0.012)));
        if (err > 600) ++a.octave; else a.meanCents += err;
        ++n;
    }
    a.meanCents /= std::max(1, n - a.octave);
    a.voicedRatio = (double) n / std::max(1, total);
    return a;
}

/** Amplitude of the signal at one frequency. */
static double toneAmp(const Sig& x, double sr, size_t at, size_t N, double f)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < N; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / N), p = 2 * kPi * f * i / sr;
        re += w * x[at + i] * std::cos(p); im += w * x[at + i] * std::sin(p);
    }
    return std::sqrt(re * re + im * im) / N;
}

/** Spectral-envelope peak (first formant region) estimated from the harmonics. */
static double formantCentroid(const Sig& x, double sr, size_t at, double f0, double lo, double hi)
{
    double num = 0, den = 0;
    for (int h = 1; h * f0 < hi; ++h)
    {
        if (h * f0 < lo) continue;
        const double a = toneAmp(x, sr, at, (size_t) (0.2 * sr), h * f0) * std::sqrt((double) h);
        num += a * a * h * f0; den += a * a;
    }
    return num / den;
}

static EngineSettings hard()
{
    EngineSettings s;
    s.correction.retuneMs = 0; s.correction.vibratoKeep = 0; s.correction.smoothing = 0.1;
    return s;
}

int main()
{
    const double sr = 48000;

    std::puts("Detection: sine waves");
    for (double f : { 98.0, 146.83, 220.0, 329.63, 523.25, 880.0 })
    {
        Sig in((size_t) sr);
        for (size_t n = 0; n < in.size(); ++n) in[n] = 0.4 * std::sin(2 * kPi * f * n / sr);
        const auto a = accuracy(process(sr, in, EngineSettings{}), [f](double) { return f; });
        char name[80]; std::snprintf(name, sizeof name, "%.0f Hz mean error (voiced %.0f%%, octave errs %d)", f, a.voicedRatio * 100, a.octave);
        check(a.meanCents < 5 && a.voicedRatio > 0.98 && a.octave == 0, name, a.meanCents, "cents");
    }

    std::puts("Detection: synthetic vowels");
    struct Case { const char* name; double f, breath, gain, limit; VoiceRange range; };
    for (const Case& c : { Case{ "low voice 75 Hz", 75, 0, 0.3, 12, VoiceRange::Low },
                           Case{ "mid voice 190 Hz", 190, 0, 0.3, 8, VoiceRange::Auto },
                           Case{ "high voice 700 Hz", 700, 0, 0.3, 10, VoiceRange::Soprano },
                           Case{ "breathy 190 Hz", 190, 0.25, 0.3, 20, VoiceRange::Auto },
                           Case{ "quiet 190 Hz (-50 dB)", 190, 0.02, 0.004, 15, VoiceRange::Auto },
                           Case{ "noisy 240 Hz", 240, 0.15, 0.3, 18, VoiceRange::Auto } })
    {
        auto f0 = [&](double) { return c.f; };
        EngineSettings s; s.range = c.range; s.sensitivity = 0.65;
        const auto a = accuracy(process(sr, vowel(sr, 1.0, f0, c.breath, c.gain), s), f0);
        char name[96]; std::snprintf(name, sizeof name, "%s (voiced %.0f%%, octave errs %d)", c.name, a.voicedRatio * 100, a.octave);
        check(a.meanCents < c.limit && a.voicedRatio > 0.9 && a.octave == 0, name, a.meanCents, "cents");
    }
    {
        auto vib = [](double t) { return 220.0 * std::pow(2.0, 0.8 * std::sin(2 * kPi * 5.5 * t) / 12.0); };
        auto a = accuracy(process(sr, vowel(sr, 2.0, vib), EngineSettings{}), vib);
        check(a.meanCents < 25 && a.octave == 0, "strong vibrato +-80 cents", a.meanCents, "cents");
        auto slide = [](double t) { return 130.0 * std::pow(2.0, std::min(1.0, t / 2.0) * 1.5); };
        a = accuracy(process(sr, vowel(sr, 2.0, slide), EngineSettings{}), slide);
        check(a.meanCents < 25 && a.octave == 0, "1.5 octave slide", a.meanCents, "cents");
        Sig noise((size_t) sr); std::mt19937 rng(3); std::normal_distribution<double> nd(0, 0.1);
        for (auto& v : noise) v = nd(rng);
        const auto r = process(sr, noise, EngineSettings{});
        int voiced = 0; for (auto& t : r.tel) voiced += t.voiced;
        check(voiced < (int) r.tel.size() / 50, "white noise reported as voiced", 100.0 * voiced / r.tel.size(), "%");
    }

    std::puts("Correction: hard tune lands on the note");
    for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        const double fin = 220.0 * std::pow(2.0, 0.4 / 12.0);
        const auto in = vowel(rate, 1.2, [&](double) { return fin; });
        const auto r = process(rate, in, hard());
        const double got = measureHz(r.out, rate, (size_t) (0.6 * rate), 220.0);
        char name[80]; std::snprintf(name, sizeof name, "40 cents sharp -> A3 at %.0f Hz", rate);
        check(std::abs(cents(got, 220.0)) < 5, name, cents(got, 220.0), "cents");
    }
    {
        const auto in = vowel(sr, 1.2, [](double) { return 320.0; });   // between D#4 and E4
        const auto r = process(sr, in, hard(), 256, rotateMask(scaleMask(0), 0));
        const double got = measureHz(r.out, sr, 28800, 329.63);
        check(std::abs(cents(got, 329.63)) < 5, "C major: 320 Hz -> E4", cents(got, 329.63), "cents");
    }
    {
        auto vib = [](double t) { return 220.0 * std::pow(2.0, 0.3 * std::sin(2 * kPi * 5.5 * t) / 12.0); };
        const auto in = vowel(sr, 2.5, vib);
        auto depth = [&](const EngineSettings& s)
        {
            const auto r = process(sr, in, s);
            double sum = 0; int n = 0;
            for (size_t at = 48000; at < 100000; at += 1200)
            {
                // short window so the vibrato is not averaged away
                const int N = 960; double best = -2; int bl = 0;
                for (int l = 190; l < 250; ++l)
                {
                    double xy = 0, xx = 0, yy = 0;
                    for (int i = 0; i < N; ++i) { const double a = r.out[at + i], b = r.out[at + i + l]; xy += a * b; xx += a * a; yy += b * b; }
                    const double v = xy / std::sqrt(xx * yy + 1e-30);
                    if (v > best) { best = v; bl = l; }
                }
                const double c = cents(sr / bl, 220.0); sum += c * c; ++n;
            }
            return std::sqrt(sum / n);
        };
        const double flat = depth(hard());
        EngineSettings keep = hard(); keep.correction.vibratoKeep = 1.0;
        const double kept = depth(keep);
        check(flat < 9, "vibrato left after hard tune (preserve 0%)", flat, "cents rms");
        check(kept > 14, "vibrato left with preserve 100%", kept, "cents rms");
    }

    std::puts("Controls change the correction as intended");
    {
        auto offset = [](double c) { return [c](double) { return 220.0 * std::pow(2.0, c / 1200.0); }; };
        auto outCents = [&](const EngineSettings& s, double inCents, double at)
        {
            const auto in = vowel(sr, 1.5, offset(inCents));
            const auto r = process(sr, in, s);
            return cents(measureHz(r.out, sr, (size_t) (at * sr), 220.0 * std::pow(2.0, inCents / 2400.0)), 220.0);
        };
        EngineSettings slow = hard(); slow.correction.retuneMs = 500;
        const double a = outCents(hard(), 40, 0.12), b = outCents(slow, 40, 0.12);
        // 167 ms time constant: roughly 17 of the 40 cents remain at this point.
        check(std::abs(a) < 8 && b > 12 && b < 25, "retune 500 ms is still sharp early in the note", b, "cents");
        EngineSettings half = hard(); half.correction.amount = 0.5;
        const double h = outCents(half, 40, 0.8);
        check(std::abs(h - 20) < 6, "amount 50% removes half the error", h, "cents");
        EngineSettings flex = hard(); flex.correction.flex = 1.0;
        const double fx = outCents(flex, 40, 0.8);
        check(fx > 30, "flex 100% leaves a 40 cent deviation alone", fx, "cents");
        // Humanize: slow drift around the note survives only when it is up.
        auto drift = [](double t) { return 220.0 * std::pow(2.0, 0.25 * std::sin(2 * kPi * 1.5 * t) / 12.0); };
        auto spread = [&](double hum)
        {
            EngineSettings s = hard(); s.correction.humanize = hum;
            const auto r = process(sr, vowel(sr, 3.0, drift), s);
            double sum = 0; int n = 0;
            for (size_t at = 36000; at < 130000; at += 4000) { const double c = cents(measureHz(r.out, sr, at, 220.0), 220.0); sum += c * c; ++n; }
            return std::sqrt(sum / n);
        };
        const double h0 = spread(0.0), h1 = spread(1.0);
        check(h1 > h0 + 4, "humanize 100% keeps more sustained-note movement", h1 - h0, "cents rms");
    }
    {
        auto steps = [](double t) { return t < 0.8 ? 220.0 : 246.94; };
        const auto in = vowel(sr, 1.6, steps);
        auto timeToArrive = [&](double transition)
        {
            EngineSettings s = hard(); s.correction.transitionMs = transition;
            const auto r = process(sr, in, s);
            for (size_t i = 0; i < r.tel.size(); ++i)
                if (r.telTime[i] > 0.8 && r.tel[i].voiced && std::abs(r.tel[i].outMidi - 59.0f) < 0.1f)
                {
                    bool stays = true;
                    for (size_t k = i; k < std::min(r.tel.size(), i + 30); ++k) stays &= std::abs(r.tel[k].outMidi - 59.0f) < 0.15f;
                    if (stays) return (r.telTime[i] - 0.8) * 1000.0;
                }
            return 1000.0;
        };
        const double fast = timeToArrive(0), slow = timeToArrive(200);
        check(fast < 60, "note change settles quickly at transition 0", fast, "ms");
        check(slow > fast + 60, "transition 200 ms glides", slow, "ms");
    }

    std::puts("Formants");
    {
        const double f0 = 150.0;
        const auto in = vowel(sr, 2.0, [&](double) { return f0; });
        const double up = f0 * std::pow(2.0, 4.0 / 12.0);
        EngineSettings s = hard(); s.formantPreserve = true;
        auto manual = [&](const EngineSettings& st, int note)
        {
            auto e = std::make_unique<VocalEngine>(); e->prepare(sr);
            e->corrector.selector.mode = TargetMode::Manual; e->corrector.selector.manualNote = note;
            e->configure(st);
            Sig out(in.size());
            for (size_t n = 0; n < in.size(); ++n) { double l, r, a, b; e->processSample(in[n], in[n], l, r, a, b); out[n] = l; }
            return out;
        };
        const int note = (int) std::lround(hzToMidi(up));
        const double target = midiToHz(note);
        const double ref = formantCentroid(in, sr, 48000, f0, 300, 1000);
        const auto pres = manual(s, note);
        EngineSettings off = s; off.formantPreserve = false;
        const auto moved = manual(off, note);
        const double got = measureHz(pres, sr, 48000, target);
        check(std::abs(cents(got, target)) < 8, "large upward shift reaches target pitch", cents(got, target), "cents");
        const double cp = formantCentroid(pres, sr, 48000, target, 300, 1000);
        const double cm = formantCentroid(moved, sr, 48000, target, 300, 1100);
        check(std::abs(cp / ref - 1) < 0.08, "preserve on: first formant moved by", 100 * (cp / ref - 1), "%");
        check(cm / ref > 1.12, "preserve off: first formant moved by", 100 * (cm / ref - 1), "%");
        EngineSettings fs = s; fs.formantShift = 4;
        const auto shifted = manual(fs, (int) std::lround(hzToMidi(f0)));
        const double nf = midiToHz(std::lround(hzToMidi(f0)));
        const double cs = formantCentroid(shifted, sr, 48000, nf, 350, 1200);
        check(cs / ref > 1.1, "formant shift +4 st moves formant by", 100 * (cs / ref - 1), "%");
    }

    std::puts("Signal integrity");
    {
        std::mt19937 rng(11); std::normal_distribution<double> nd(0, 0.2);
        Sig noise((size_t) sr); for (auto& v : noise) v = nd(rng);
        auto r = process(sr, noise, EngineSettings{});
        double err = 0;
        for (size_t n = 8000; n < noise.size(); ++n) err = std::max(err, std::abs(r.out[n] - noise[n - r.latency]));
        check(err < 0.05, "unvoiced audio passes through (peak error)", err, "");
        err = 0;
        for (size_t n = 8000; n < noise.size(); ++n) err = std::max(err, std::abs(r.dry[n] - noise[n - r.latency]));
        check(err < 1e-12, "dry path delay equals reported latency", err, "");

        const auto in = vowel(sr, 2.0, [](double t) { return t < 0.7 ? 205.0 : t < 1.3 ? 262.0 : 175.0; });
        const auto a = process(sr, in, hard(), 32), b = process(sr, in, hard(), 2048);
        double diff = 0; for (size_t n = 0; n < in.size(); ++n) diff = std::max(diff, std::abs(a.out[n] - b.out[n]));
        check(diff < 1e-12, "identical output for 32 and 2048 sample blocks", diff, "");
        auto maxStep = [](const Sig& x) { double m = 0; for (size_t i = 4000; i < x.size(); ++i) m = std::max(m, std::abs(x[i] - x[i - 1])); return m; };
        auto peak = [](const Sig& x) { double m = 0; for (double v : x) m = std::max(m, std::abs(v)); return m; };
        check(maxStep(a.out) < 1.5 * maxStep(in), "no clicks on large jumps (max step vs input)", maxStep(a.out) / maxStep(in), "x");
        check(peak(a.out) < 1.4 * peak(in), "peak level vs input", peak(a.out) / peak(in), "x");
        double dc = 0; for (double v : a.out) dc += v; dc /= a.out.size();
        check(std::abs(dc) < 0.005, "DC offset", dc, "");
        bool finite = true;
        Sig silence((size_t) sr, 0.0), loud((size_t) sr, 0.0);
        for (size_t n = 0; n < loud.size(); ++n) loud[n] = (n / 100) % 2 ? 1.0 : -1.0;
        for (const auto& x : { silence, loud })
            for (double v : process(sr, x, hard()).out) finite &= std::isfinite(v) && std::abs(v) < 4;
        check(finite, "silence and full-scale square stay finite", finite, "");
    }

    std::puts("Rough voice: jitter, shimmer, breath, consonants, gaps");
    {
        std::mt19937 rng(23); std::normal_distribution<double> nd(0, 1);
        const double notes[] = { 57.3, 59.7, 60.4, 55.6, 62.2, 57.8 };   // deliberately off pitch
        double wander = 0;
        auto f0 = [&](double t)
        {
            wander = 0.995 * wander + 0.008 * nd(rng);
            return midiToHz(notes[std::min(5, (int) (t / 0.5))] + 0.12 * std::sin(2 * kPi * 5.2 * t) + 0.15 * wander);
        };
        Sig in = vowel(sr, 3.0, f0, 0.05);
        double shimmer = 1;
        for (size_t n = 0; n < in.size(); ++n)
        {
            if (n % 200 == 0) shimmer = 1.0 + 0.08 * nd(rng);
            in[n] *= shimmer;
            const double t = std::fmod(n / sr, 0.5);
            if (t < 0.05) in[n] = 0.08 * nd(rng);          // consonant
            else if (t > 0.46) in[n] = 0.0005 * nd(rng);   // gap
        }
        const auto r = process(sr, in, hard());
        // Re-analyse the processed audio and see how close it sits to a semitone.
        const auto again = process(sr, r.out, hard());
        const auto before = process(sr, in, hard());
        auto score = [&](const Run& run, double& within, double& oct)
        {
            int n = 0, good = 0, jumps = 0;
            for (size_t i = 0; i < run.tel.size(); ++i)
            {
                const double t = std::fmod(run.telTime[i] - run.latency / sr, 0.5);
                if (! run.tel[i].voiced || t < 0.13 || t > 0.44) continue;
                const double m = run.tel[i].inMidi;
                ++n; good += std::abs(m - std::round(m)) < 0.10;
                const int idx = std::max(0, std::min(5, (int) ((run.telTime[i] - run.latency / sr) / 0.5)));
                jumps += std::abs(m - notes[idx]) > 6;
            }
            within = 100.0 * good / std::max(1, n); oct = 100.0 * jumps / std::max(1, n);
        };
        double wIn, oIn, wOut, oOut;
        score(before, wIn, oIn); score(again, wOut, oOut);
        check(wOut > 90, "output frames within 10 cents of a note", wOut, "%");
        std::printf("         (same measure on the unprocessed input: %.1f%%)\n", wIn);
        check(oOut < 0.5, "octave-sized errors in processed audio", oOut, "%");
    }

    std::puts("Latency and CPU (48 kHz)");
    for (int studio = 0; studio < 2; ++studio)
        for (auto range : { VoiceRange::Auto, VoiceRange::Low, VoiceRange::Tenor, VoiceRange::Soprano })
        {
            EngineSettings s = hard(); s.studioQuality = studio; s.range = range;
            const auto in = vowel(sr, 2.0, [](double) { return 233.0; });
            const auto t0 = std::chrono::steady_clock::now();
            const auto r = process(sr, in, s);
            const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            static const char* names[] = { "Auto", "Low", "Baritone", "Tenor", "Alto", "Soprano" };
            char name[96]; std::snprintf(name, sizeof name, "%s %s: latency %.1f ms, CPU", studio ? "Studio" : "Live", names[(int) range], 1000.0 * r.latency / sr);
            check(el / 2.0 < 0.5, name, 100 * el / 2.0, "% of one core");
        }

    std::printf("\n%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
