#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pk {

constexpr double kPi = 3.14159265358979323846;

inline double hzToMidi(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
inline double midiToHz(double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); }

/** One-pole coefficient for a step of dt seconds and time constant tau. */
inline double smoothCoeff(double dt, double tau) { return tau <= 1.0e-6 ? 1.0 : 1.0 - std::exp(-dt / tau); }

/** Power-of-two circular buffer addressed by absolute sample position. */
struct Ring
{
    std::vector<double> data;
    int64_t mask = 0;
    void allocate(int bits) { data.assign((size_t) 1 << bits, 0.0); mask = ((int64_t) 1 << bits) - 1; }
    void clear() { std::fill(data.begin(), data.end(), 0.0); }
    double& operator[](int64_t i) { return data[(size_t) (i & mask)]; }
    double operator[](int64_t i) const { return data[(size_t) (i & mask)]; }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    double process(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        if (std::abs(z1) < 1.0e-25) z1 = 0;   // denormal guard
        if (std::abs(z2) < 1.0e-25) z2 = 0;
        return y;
    }
    void lowpass(double sr, double f, double q)
    {
        const double w = 2 * kPi * f / sr, al = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + al;
        b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
    void bandpass(double sr, double f, double q)   // unity gain, zero phase at f
    {
        const double w = 2 * kPi * f / sr, al = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + al;
        b0 = al / a0; b1 = 0; b2 = -al / a0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
};

} // namespace pk
