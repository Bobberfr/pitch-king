// Command line renderer so the engine can be auditioned on a real vocal file.
// usage: pitchking_render in.wav out.wav [key 0-11] [scale 0-13] [retune ms] [formant semitones]
// Reads 16/24-bit PCM or 32-bit float WAV, writes 32-bit float.
#include "../Source/dsp/VocalEngine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

static uint32_t u32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }
static uint16_t u16(const unsigned char* p) { return (uint16_t) (p[0] | p[1] << 8); }

int main(int argc, char** argv)
{
    if (argc < 3) { std::puts("usage: pitchking_render in.wav out.wav [key] [scale] [retuneMs] [formantSt]"); return 1; }
    FILE* f = std::fopen(argv[1], "rb");
    if (! f) { std::perror("input"); return 1; }
    std::vector<unsigned char> d;
    unsigned char buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) d.insert(d.end(), buf, buf + n);
    std::fclose(f);
    if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) { std::puts("not a WAV file"); return 1; }

    int format = 0, channels = 0, bits = 0; uint32_t rate = 0; size_t dataAt = 0, dataLen = 0;
    for (size_t p = 12; p + 8 <= d.size();)
    {
        const size_t len = u32(&d[p + 4]);
        if (! std::memcmp(&d[p], "fmt ", 4) && p + 24 <= d.size())
        {
            format = u16(&d[p + 8]); channels = u16(&d[p + 10]); rate = u32(&d[p + 12]); bits = u16(&d[p + 22]);
            if (format == 0xFFFE && p + 34 <= d.size()) format = u16(&d[p + 32]);
        }
        if (! std::memcmp(&d[p], "data", 4)) { dataAt = p + 8; dataLen = std::min(len, d.size() - dataAt); }
        p += 8 + len + (len & 1);
    }
    const bool ok = (format == 1 && (bits == 16 || bits == 24)) || (format == 3 && bits == 32);
    if (! ok || channels < 1 || ! dataAt) { std::puts("unsupported WAV (use 16/24-bit PCM or 32-bit float)"); return 1; }

    const int bytes = bits / 8;
    const size_t frames = dataLen / (size_t) (bytes * channels);
    auto sample = [&](size_t n, int c) -> double
    {
        const unsigned char* p = &d[dataAt + (n * channels + c) * bytes];
        if (format == 3) { float v; std::memcpy(&v, p, 4); return v; }
        if (bits == 16) return (int16_t) u16(p) / 32768.0;
        int32_t v = p[0] | p[1] << 8 | p[2] << 16; if (v & 0x800000) v -= 0x1000000;
        return v / 8388608.0;
    };

    auto engine = std::make_unique<pk::VocalEngine>();
    engine->prepare(rate);
    pk::EngineSettings s;
    s.studioQuality = true;
    const int key = argc > 3 ? std::atoi(argv[3]) % 12 : 0;
    const int scale = argc > 4 ? std::atoi(argv[4]) : 6;
    s.correction.retuneMs = argc > 5 ? std::atof(argv[5]) : 0;
    s.formantShift = argc > 6 ? std::atof(argv[6]) : 0;
    s.correction.vibratoKeep = s.correction.retuneMs < 10 ? 0.0 : 1.0;
    engine->corrector.selector.pitchClassMask = pk::rotateMask(pk::scaleMask(scale), key);
    engine->configure(s);

    const int latency = engine->latencySamples();
    std::vector<float> out; out.reserve(frames * 2);
    for (size_t n = 0; n < frames + (size_t) latency; ++n)
    {
        const double l = n < frames ? sample(n, 0) : 0, r = n < frames ? sample(n, channels > 1 ? 1 : 0) : 0;
        double ol, orr, dl, dr;
        engine->processSample(l, r, ol, orr, dl, dr);
        if (n >= (size_t) latency) { out.push_back((float) ol); out.push_back((float) orr); }
    }

    FILE* o = std::fopen(argv[2], "wb");
    if (! o) { std::perror("output"); return 1; }
    auto put32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, o); };
    auto put16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, o); };
    const uint32_t size = (uint32_t) (out.size() * 4);
    std::fwrite("RIFF", 1, 4, o); put32(36 + size); std::fwrite("WAVEfmt ", 1, 8, o);
    put32(16); put16(3); put16(2); put32(rate); put32(rate * 8); put16(8); put16(32);
    std::fwrite("data", 1, 4, o); put32(size);
    std::fwrite(out.data(), 4, out.size(), o);
    std::fclose(o);
    std::printf("rendered %zu samples at %u Hz (latency compensated)\n", frames, rate);
    return 0;
}
