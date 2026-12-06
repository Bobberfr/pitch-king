#pragma once
#include "Common.h"

namespace pk {

/** In pitch-synchronous synthesis each grain carries the vocal tract response,
    so the formants are set by how fast a grain is read, independently of how
    often grains are placed (which sets the pitch). */
struct FormantProcessor
{
    bool preserve = true;
    double shiftSemitones = 0;

    double grainReadRate(double pitchRatio) const
    {
        const double user = std::pow(2.0, shiftSemitones / 12.0);
        const double rate = preserve ? user : user * pitchRatio;
        return std::max(0.5, std::min(2.0, rate));
    }
};

} // namespace pk
