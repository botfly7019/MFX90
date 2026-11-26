#include "Engine.h"

namespace mfx
{
void Engine::prepare (double rate, int maxBlock)
{
    hostRate = rate;
    const double maxRate = juce::jmax (rate, vintageRate);
    for (int a = 0; a < (int) Algo::Count; ++a)
    {
        if (algos[(size_t) a] == nullptr) algos[(size_t) a] = createAlgorithm ((Algo) a);
        algos[(size_t) a]->allocate (maxRate);
    }
    const int intMax = (int) std::ceil ((double) maxBlock * juce::jmax (1.0, vintageRate / rate)) + 16;
    const int big = juce::jmax (intMax, maxBlock) + 16;
    intIn.assign ((size_t) big, 0.0f);
    intL.assign ((size_t) big, 0.0f);
    intR.assign ((size_t) big, 0.0f);
    int f = 1;
    while (f < 4 * maxBlock + 256) f <<= 1;
    fifoL.assign ((size_t) f, 0.0f);
    fifoR.assign ((size_t) f, 0.0f);
    fifoMask = f - 1;

    aaIn.set (12000.0f, rate);
    for (auto& r : recon) r.set (12000.0f, rate);
    down.setRates (rate, vintageRate);
    for (auto& u : up) u.setRates (vintageRate, rate);
    dryInt.assign ((size_t) big, 0.0f);
    for (auto& d : dry)
    {
        d.aa.set (12000.0f, rate);
        d.recon.set (12000.0f, rate);
        d.down.setRates (rate, vintageRate);
        d.up.setRates (vintageRate, rate);
        d.fifo.assign ((size_t) f, 0.0f);
    }
    measuredLatency = calibrate (maxBlock);
    resetAll();
}

int Engine::calibrate (int maxBlock)
{
    // send an impulse through the VINTAGE path with an identity algorithm
    const bool wasVintage = vintage;
    vintage = true;
    passThrough = true;
    resetAll();
    std::vector<float> in ((size_t) maxBlock, 0.0f), l ((size_t) maxBlock, 0.0f), r ((size_t) maxBlock, 0.0f);
    Ctx ctx;
    float dummy[NUM_ALGO_PARAMS] {};
    ctx.p = dummy;
    int peakAt = 0;
    float best = 0.0f;
    const int blocks = 2 + 512 / juce::jmax (1, maxBlock);
    for (int b = 0; b < blocks; ++b)
    {
        std::fill (in.begin(), in.end(), 0.0f);
        if (b == 0) in[0] = 1.0f;
        process (in.data(), l.data(), r.data(), maxBlock, current, ctx);
        for (int i = 0; i < maxBlock; ++i)
            if (std::abs (l[(size_t) i]) > best) { best = std::abs (l[(size_t) i]); peakAt = b * maxBlock + i; }
    }
    passThrough = false;
    vintage = wasVintage;
    return peakAt;
}

void Engine::resetAll()
{
    const double r = vintage ? vintageRate : hostRate;
    for (auto& a : algos) { a->setRate (r); a->reset(); }
    aaIn.reset();
    for (auto& f : recon) f.reset();
    down.reset();
    for (auto& u : up) u.reset();
    std::fill (fifoL.begin(), fifoL.end(), 0.0f);
    std::fill (fifoR.begin(), fifoR.end(), 0.0f);
    fifoR_ = 0;
    fifoW = fifoPrime;
    fifoCount = fifoPrime;
    for (auto& d : dry)
    {
        d.aa.reset(); d.recon.reset(); d.down.reset(); d.up.reset();
        std::fill (d.fifo.begin(), d.fifo.end(), 0.0f);
        d.r = 0; d.w = fifoPrime; d.count = fifoPrime;
    }
    fadeGain = 1.0f;
    pending = -1;
}

void Engine::setExternal (ExternalDsp* e)
{
    if (e == external) return;
    external = e;
    if (fifoMask != 0) resetAll();
}

void Engine::setVintage (bool v)
{
    if (v == vintage) return;
    vintage = v;
    if (fifoMask != 0) resetAll();
}

int Engine::latencySamples() const
{
    // VINTAGE converters + lookahead of the running program (GATE, COMP, TRG PAN)
    const int look = algos[(size_t) programDef (current).algo] != nullptr
                         ? algos[(size_t) programDef (current).algo]->lookaheadMs() : 0;
    if (external != nullptr) return measuredLatency;   // ROM mode: converters only
    return (vintage ? measuredLatency : 0) + (int) std::lround (look * 0.001 * hostRate);
}

void Engine::syncLfo (const double* chPhase)
{
    if (external != nullptr || passThrough || pending > 0) return;
    if (auto& a = algos[(size_t) programDef (current).algo]) a->syncLfo (chPhase);
}

void Engine::runAlgorithm (const float* in, float* l, float* r, int n, int baseProgram, const Ctx& ctx)
{
    // program change: fade the old algorithm out, then start the new one
    if (baseProgram != current && pending < 0) pending = baseProgram;

    if (passThrough)
    {
        std::copy (in, in + n, l);
        std::copy (in, in + n, r);
        return;
    }
    if (external != nullptr)
    {
        external->run (in, l, r, n);
        return;
    }
    const auto& def = programDef (current);
    Ctx c = ctx;
    c.variant = def.variant;
    c.level = vintage ? headroom : 1.0f;
    algos[(size_t) def.algo]->process (in, l, r, n, c);
    const float makeup = juce::Decibels::decibelsToGain (def.makeupDb);
    for (int i = 0; i < n; ++i) { l[i] *= makeup; r[i] *= makeup; }

    if (pending > 0)
    {
        const float step = 1.0f / (float) juce::jmax (1, n);
        for (int i = 0; i < n; ++i)
        {
            fadeGain = juce::jmax (0.0f, fadeGain - step);
            l[i] *= fadeGain; r[i] *= fadeGain;
        }
        current = pending;
        pending = -1;
        algos[(size_t) programDef (current).algo]->reset();
        fadeGain = 0.0f;
    }
    else if (fadeGain < 1.0f)
    {
        const float step = 1.0f / (float) juce::jmax (1, n);
        for (int i = 0; i < n; ++i)
        {
            fadeGain = juce::jmin (1.0f, fadeGain + step);
            l[i] *= fadeGain; r[i] *= fadeGain;
        }
    }
}

void Engine::processDry (const float* inL, const float* inR, float* outL, float* outR, int n)
{
    for (int c = 0; c < 2; ++c)
    {
        auto& d = dry[c];
        const float* in = c == 0 ? inL : inR;
        float* out = c == 0 ? outL : outR;
        // same steps as the wet path: A/D (12 kHz, 31.25 kHz, 16 bit), D/A (16 bit, host rate)
        int m = 0;
        float tmp[8];
        for (int i = 0; i < n; ++i)
        {
            const int k = d.down.push (d.aa.process (in[i] * headroom), tmp);
            for (int j = 0; j < k && m < (int) dryInt.size(); ++j) dryInt[(size_t) m++] = dsp::quantize16 (tmp[j]);
        }
        for (int i = 0; i < m; ++i)
        {
            float o[8];
            const int k = d.up.push (dsp::quantize16 (dryInt[(size_t) i]), o);
            for (int j = 0; j < k; ++j)
            {
                if (d.count > fifoMask) break;
                d.fifo[(size_t) d.w] = d.recon.process (o[j]) / headroom;
                d.w = (d.w + 1) & fifoMask;
                ++d.count;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            if (d.count > 0) { out[i] = d.fifo[(size_t) d.r]; d.r = (d.r + 1) & fifoMask; --d.count; }
            else out[i] = 0.0f;
        }
    }
}

void Engine::process (const float* in, float* outL, float* outR, int n, int baseProgram, const Ctx& ctx)
{
    baseProgram = juce::jlimit (1, numRom, baseProgram);
    if (! vintage && external == nullptr)
    {
        runAlgorithm (in, outL, outR, n, baseProgram, ctx);
        return;
    }

    // A/D: anti-alias 12 kHz, resample to 31.25 kHz, 16 bit
    int m = 0;
    float tmp[8];
    for (int i = 0; i < n; ++i)
    {
        const int k = down.push (aaIn.process (in[i] * headroom), tmp);
        for (int j = 0; j < k && m < (int) intIn.size(); ++j) intIn[(size_t) m++] = dsp::quantize16 (tmp[j]);
    }

    runAlgorithm (intIn.data(), intL.data(), intR.data(), m, baseProgram, ctx);

    // D/A: 16 bit, resample to the host rate, reconstruction filter, FIFO
    for (int i = 0; i < m; ++i)
    {
        float ol[8], orr[8];
        const int kl = up[0].push (dsp::quantize16 (intL[(size_t) i]), ol);
        const int kr = up[1].push (dsp::quantize16 (intR[(size_t) i]), orr);
        const int k = juce::jmin (kl, kr);
        for (int j = 0; j < k; ++j)
        {
            if (fifoCount > fifoMask) break;
            fifoL[(size_t) fifoW] = recon[0].process (ol[j]) / headroom;
            fifoR[(size_t) fifoW] = recon[1].process (orr[j]) / headroom;
            fifoW = (fifoW + 1) & fifoMask;
            ++fifoCount;
        }
    }
    for (int i = 0; i < n; ++i)
    {
        if (fifoCount > 0)
        {
            outL[i] = fifoL[(size_t) fifoR_];
            outR[i] = fifoR[(size_t) fifoR_];
            fifoR_ = (fifoR_ + 1) & fifoMask;
            --fifoCount;
        }
        else
            outL[i] = outR[i] = 0.0f;
    }
}
}
