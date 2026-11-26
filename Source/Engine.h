#pragma once
#include "Algorithms.h"
#include <array>

namespace mfx
{
// streaming resampler (cubic Hermite), any ratio
class StreamResampler
{
public:
    void setRates (double inRate, double outRate) { step = inRate / outRate; }
    void reset() { for (auto& h : hist) h = 0.0f; t = 0.0; }
    // pushes one input sample, writes 0..k output samples, returns k
    int push (float x, float* out)
    {
        hist[0] = hist[1]; hist[1] = hist[2]; hist[2] = hist[3]; hist[3] = x;
        int k = 0;
        while (t < 1.0)
        {
            out[k++] = dsp::hermite (hist[0], hist[1], hist[2], hist[3], (float) t);
            t += step;
        }
        t -= 1.0;
        return k;
    }
private:
    float hist[4] {};
    double t = 0.0, step = 1.0;
};

// Wet path processed at 31.25 kHz by something else than the built-in algorithms
// (ROM mode: emulation of the original hardware). Called on the audio thread.
struct ExternalDsp
{
    virtual ~ExternalDsp() = default;
    virtual void run (const float* in, float* outL, float* outR, int n) = 0;
};

// Wet path of the unit: one algorithm at a time, optionally at 31.25 kHz /
// 12 kHz / 16 bit (VINTAGE). Program changes fade out / in.
class Engine
{
public:
    static constexpr double vintageRate = 31250.0;

    void prepare (double hostRate, int maxBlock);
    void setVintage (bool v);            // audio thread, no allocation
    bool isVintage() const { return vintage || external != nullptr; }
    // ROM mode (audio thread, no allocation): the wet path is computed by 'e' at
    // 31.25 kHz through the VINTAGE converters; nullptr = built-in algorithms
    void setExternal (ExternalDsp* e);
    ExternalDsp* getExternal() const { return external; }
    int latencySamples() const;          // host samples, VINTAGE path
    // v0.9, A/B listening: LFOs of the running algorithm in step with the ROM mode
    void syncLfo (const double* chPhase);

    // in: mono host-rate input; out: stereo wet signal
    void process (const float* in, float* outL, float* outR, int n, int baseProgram, const Ctx& ctx);
    // v0.9, VINTAGE: the dry signal through the same converters as the wet one (on the unit the
    // dry part of BALANCE is mixed inside the DSP, so it is band limited as well). Same latency
    // as the converters of the wet path (latencySamples() without the lookahead).
    void processDry (const float* inL, const float* inR, float* outL, float* outR, int n);
    int converterLatency() const { return measuredLatency; }

private:
    void runAlgorithm (const float* in, float* l, float* r, int n, int baseProgram, const Ctx& ctx);
    void resetAll();
    int calibrate (int maxBlock);         // measures the VINTAGE path latency

    std::array<std::unique_ptr<Algorithm>, (size_t) Algo::Count> algos;
    double hostRate = 48000.0;
    bool vintage = true;
    int current = 1;                     // base program running
    int pending = -1;                    // program waiting for the fade-out
    float fadeGain = 1.0f;
    bool passThrough = false;            // used by calibrate()
    ExternalDsp* external = nullptr;
    int measuredLatency = 0;

    // VINTAGE path
    dsp::Butter8 aaIn, recon[2];
    StreamResampler down, up[2];
    std::vector<float> intIn, intL, intR;
    std::vector<float> fifoL, fifoR;
    int fifoW = 0, fifoR_ = 0, fifoCount = 0, fifoMask = 0;
    static constexpr int fifoPrime = 16;

    // dry path (VINTAGE), two channels
    struct DryChannel
    {
        dsp::Butter8 aa, recon;
        StreamResampler down, up;
        std::vector<float> fifo;
        int w = 0, r = 0, count = 0;
    } dry[2];
    std::vector<float> dryInt;
    // the 16-bit converters run 12 dB below full scale, so a hot input
    // does not clip the VINTAGE path (it is restored after the D/A)
    static constexpr float headroom = 0.25f;
};
}
