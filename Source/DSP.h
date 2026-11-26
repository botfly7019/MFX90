#pragma once
#include <juce_core/juce_core.h>
#include <cmath>
#include <vector>

// Small DSP building blocks. Memory is allocated only in allocate();
// everything else is allocation-free (audio thread).

namespace mfx::dsp
{
constexpr float pi = juce::MathConstants<float>::pi;
constexpr float twoPi = juce::MathConstants<float>::twoPi;

inline float hermite (float xm1, float x0, float x1, float x2, float t)
{
    const float c = (x1 - xm1) * 0.5f;
    const float v = x0 - x1;
    const float w = c + v;
    const float a = w + v + (x2 - x0) * 0.5f;
    const float b = w + a;
    return ((((a * t) - b) * t + c) * t + x0);
}

inline float quantize16 (float x)
{
    x = juce::jlimit (-1.0f, 1.0f, x);
    return std::round (x * 32767.0f) / 32767.0f;
}

inline float msToSamples (float ms, double fs) { return (float) (ms * 0.001 * fs); }

// ------------------------------------------------------------------ delay line
class DelayLine
{
public:
    void allocate (int maxSamples)
    {
        int size = 1;
        while (size < maxSamples + 8) size <<= 1;
        buf.assign ((size_t) size, 0.0f);
        mask = size - 1;
        w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
    int capacity() const { return mask - 4; }

    void push (float x) { w = (w + 1) & mask; buf[(size_t) w] = x; }

    // delay in samples (>= 1); tapInt (0) = last pushed sample
    float tap (float d) const
    {
        d = juce::jlimit (1.0f, (float) (mask - 4), d);
        const int i = (int) d;
        const float f = d - (float) i;
        const int p = w - i;
        const float x0 = buf[(size_t) (p & mask)];
        const float x1 = buf[(size_t) ((p - 1) & mask)];
        const float xm1 = buf[(size_t) ((p + 1) & mask)];
        const float x2 = buf[(size_t) ((p - 2) & mask)];
        return hermite (xm1, x0, x1, x2, f);
    }
    float tapInt (int d) const { return buf[(size_t) ((w - juce::jlimit (0, mask - 4, d)) & mask)]; }
    // linear interpolation (v0.8: the modulated taps of the unit are interpolated linearly)
    float tapLinear (float d) const
    {
        d = juce::jlimit (0.0f, (float) (mask - 4), d);
        const int i = (int) d;
        const float f = d - (float) i;
        const float x0 = buf[(size_t) ((w - i) & mask)], x1 = buf[(size_t) ((w - i - 1) & mask)];
        return x0 + f * (x1 - x0);
    }

private:
    std::vector<float> buf;
    int mask = 0, w = 0;
};

// ------------------------------------------------------------------ filters
struct OnePole   // lowpass: y = (1-a) x + a y
{
    float a = 0.0f, z = 0.0f;
    void setCutoff (float hz, double fs) { a = std::exp (-twoPi * hz / (float) fs); }
    float process (float x) { z = (1.0f - a) * x + a * z; return z; }
    void reset() { z = 0.0f; }
};

// first-order low-pass / high-pass by the bilinear transform: exactly -3 dB at the corner
// (v0.7: the HPF / LPF of the unit are of this kind, 6 dB per octave)
struct FirstOrder
{
    float b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
    bool active = false;
    void setLowPass (float hz, double fs)
    {
        if (hz <= 0.0f || hz >= 0.49f * (float) fs) { active = false; return; }
        const float k = std::tan (pi * hz / (float) fs);
        b0 = b1 = k / (1.0f + k);
        a1 = (1.0f - k) / (1.0f + k);
        active = true;
    }
    void setHighPass (float hz, double fs)
    {
        if (hz <= 0.0f || hz >= 0.49f * (float) fs) { active = false; return; }
        const float k = std::tan (pi * hz / (float) fs);
        b0 = 1.0f / (1.0f + k);
        b1 = -b0;
        a1 = (1.0f - k) / (1.0f + k);
        active = true;
    }
    void bypass() { active = false; }
    float process (float x)
    {
        if (! active) return x;
        const float y = b0 * x + b1 * x1 + a1 * y1;
        x1 = x; y1 = y;
        return y;
    }
    void reset() { x1 = y1 = 0.0f; }
};

struct Biquad
{
    // PeakCq (v0.7): peaking filter of the PARAMETRIC EQ of the unit: the Q of the poles (boost)
    // or of the zeros (cut) is the displayed Q, so the bandwidth does not change with the gain
    enum Type { LP, HP, Peak, PeakCq };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    bool active = false;

    void set (Type t, float freq, float q, float gainDb, double fs)
    {
        const float nyq = (float) fs * 0.5f;
        if (freq <= 0.0f || freq >= nyq * 0.98f) { active = false; return; }
        active = true;
        const float w0 = twoPi * freq / (float) fs;
        const float cw = std::cos (w0), sw = std::sin (w0);
        const float alpha = sw / (2.0f * q);
        float a0;
        if (t == LP)
        {
            b0 = (1 - cw) * 0.5f; b1 = 1 - cw; b2 = b0;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        }
        else if (t == HP)
        {
            b0 = (1 + cw) * 0.5f; b1 = -(1 + cw); b2 = b0;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        }
        else
        {
            const float A = std::pow (10.0f, gainDb / 40.0f);
            const float al = t == PeakCq ? alpha * juce::jmax (A, 1.0f / A) : alpha;
            b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A;
            a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
    void bypass() { active = false; }
    float process (float x)
    {
        if (! active) return x;
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0.0f; }
};

// 8th-order Butterworth low-pass (4 biquads), used as anti-alias and
// reconstruction filter of the VINTAGE 12 kHz path
struct Butter8
{
    Biquad s[4];
    void set (float freq, double fs)
    {
        const float qs[4] = { 0.5098f, 0.6013f, 0.9000f, 2.5629f };
        for (int i = 0; i < 4; ++i) s[i].set (Biquad::LP, freq, qs[i], 0.0f, fs);
    }
    float process (float x) { for (auto& b : s) x = b.process (x); return x; }
    void reset() { for (auto& b : s) b.reset(); }
};

// ------------------------------------------------------------------ helpers
struct Smooth   // one-pole parameter smoother
{
    float v = 0.0f, a = 0.0f;
    bool init = false;
    void setTime (float ms, double fs) { a = std::exp (-1.0f / (0.001f * ms * (float) fs)); }
    float next (float target)
    {
        if (! init) { v = target; init = true; }
        v = target + a * (v - target);
        return v;
    }
    void reset() { init = false; }
};

struct Lfo
{
    float phase = 0.0f;   // 0..1
    float advance (float hz, double fs)
    {
        phase += hz / (float) fs;
        if (phase >= 1.0f) phase -= 1.0f;
        return phase;
    }
    static float sine (float ph) { return std::sin (twoPi * ph); }
    static float tri (float ph) { return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; }
};

// TRIGGER LEVEL 1-100 -> threshold (ASSUMPTION, to be calibrated):
// 100 = most sensitive (-60 dBFS), 1 = least sensitive (0 dBFS), linear in dB
inline float triggerThreshold (float level)
{
    // v0.6, measured on the firmware (ROM mode): TRG LEVEL sets the gain of the signal sent to
    // the trigger detector, 1 = 0 dB down to 65 = -42 dB, about 0.66 dB per step; a higher
    // level needs a louder signal. With the detector threshold of the ROM mode, level 1 fires
    // at -60 dBFS and about 82 at 0 dBFS (v0.5 had the direction reversed).
    const float db = -60.0f + (juce::jlimit (1.0f, 100.0f, level) - 1.0f) * (42.1f / 64.0f);
    return std::pow (10.0f, db / 20.0f);
}

// input trigger: peak envelope crossing a threshold, with a retrigger mask
class TriggerDetector
{
public:
    void setRate (double fs) { rel = std::exp (-1.0f / (0.03f * (float) fs)); sr = fs; }
    void reset() { env = 0.0f; above = false; maskLeft = 0; }
    float envelope() const { return env; }

    // returns true on a new trigger
    bool process (float x, float threshold, float maskMs)
    {
        const float a = std::abs (x);
        env = a > env ? a : env * rel;
        if (maskLeft > 0) --maskLeft;
        const bool nowAbove = env > threshold;
        bool fire = false;
        if (nowAbove && ! above && maskLeft == 0)
        {
            fire = true;
            maskLeft = (int) (maskMs * 0.001 * sr);
        }
        above = nowAbove;
        return fire;
    }

private:
    float env = 0.0f, rel = 0.99f;
    bool above = false;
    int maskLeft = 0;
    double sr = 44100.0;
};

// fast Walsh-Hadamard transform of 8 values, normalised
inline void hadamard8 (float* x)
{
    for (int h = 1; h < 8; h <<= 1)
        for (int i = 0; i < 8; i += h * 2)
            for (int j = i; j < i + h; ++j)
            {
                const float a = x[j], b = x[j + h];
                x[j] = a + b; x[j + h] = a - b;
            }
    const float n = 0.35355339f;
    for (int i = 0; i < 8; ++i) x[i] *= n;
}

// deterministic pseudo random numbers for tap tables
struct Rng
{
    juce::uint32 s;
    explicit Rng (juce::uint32 seed) : s (seed) {}
    float next() { s = s * 1664525u + 1013904223u; return (float) (s >> 8) / 16777216.0f; }
};
}
