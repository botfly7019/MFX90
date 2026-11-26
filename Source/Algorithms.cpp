#include "Algorithms.h"

namespace mfx
{
using namespace dsp;

int baseKeyNote (int keyIndex)
{
    return keyIndex <= 0 ? -1 : 36 + (keyIndex - 1);   // C1 = 36 ... C3 = 60 ... C6 = 96
}

namespace
{
inline int iparam (const Ctx& c, int pid) { return juce::roundToInt (c.p[pid]); }
inline float pitchRatio (float semis, float cents) { return std::pow (2.0f, (semis + cents / 100.0f) / 12.0f); }

// Fixed lookahead of the triggered programs (GATE, COMPRESSOR, TRIGGERED PAN):
// the audio runs 100 ms late, so a negative TRG DLY can start the envelope
// before the attack that fired the detector. The host is told this latency.
class Lookahead
{
public:
    static constexpr int ms = 100;
    void allocate (double maxRate) { line.allocate ((int) msToSamples ((float) ms, maxRate) + 4); }
    void setRate (double sr) { len = juce::jmax (1, (int) std::lround (ms * 0.001 * sr)); }
    void reset() { line.clear(); }
    float push (float x) { line.push (x); return line.tapInt (len); }
    // samples to wait from now until the envelope starts
    int inputWait (float tdlyMs, double sr) const    // trigger from the (undelayed) input
    {
        return juce::jmax (0, len + (int) std::lround (tdlyMs * 0.001 * sr));
    }
    static int externalWait (float tdlyMs, double sr) // footswitch / MIDI: no lookahead
    {
        return juce::jmax (0, (int) std::lround (tdlyMs * 0.001 * sr));
    }
private:
    DelayLine line;
    int len = 1;
};

// ====================================================================== reverb core
// v0.7: model fitted on the ROM mode with the A/B bench (tests/AbBench.cpp), own structure:
// - two discrete early taps that do not depend on REV TIME / HIGH: one at DELAY, one some ms
//   later (a little later on R), not filtered by HPF / LPF;
// - a diffuse tail (8-line feedback delay network after an all-pass diffuser) starting about
//   10-25 ms after DELAY, fed through HPF / LPF of first order;
// - low-frequency decay = REV TIME (compressed above 5 s as the unit does);
// - high-frequency decay: extra decay rate at 4 kHz = (inherent part, depends on REV TIME) +
//   (part set by HIGH), scaled per program; one-pole damping per line designed for it;
// - tail energy almost constant over REV TIME (it falls slowly for long times).
class ReverbCore
{
public:
    void allocate (double maxRate)
    {
        pre.allocate ((int) msToSamples (80.0f, maxRate));
        for (auto& l : lines) l.allocate ((int) msToSamples (80.0f, maxRate));
        for (auto& d : diff) d.allocate ((int) msToSamples (8.0f, maxRate));
    }
    void setRate (double sr) { fs = sr; lastKey = -1.0f; }
    void reset()
    {
        pre.clear();
        for (auto& l : lines) l.clear();
        for (auto& d : diff) d.clear();
        for (auto& s : damp) s = 0.0f;
        hpf.reset(); lpf.reset();
        preSmooth.reset();
    }

    // variant: 0 hall, 1 room, 2 vocal, 3 plate
    void setBlock (int variant, float revTime, float high, float hpfHz, float lpfHz)
    {
        const float key = (float) variant * 1.0e6f + revTime * 1000.0f + high * 10.0f + hpfHz * 1.0e-3f + lpfHz * 1.0e-7f;
        if (key == lastKey) return;     // coefficients only when something changed
        lastKey = key;
        v = spec (variant);
        const float tdc = lowDecay (revTime);
        // extra decay rate at 4 kHz (1/s, in units of 60 dB): inherent + HIGH, scaled per program
        const float cInh = v.dampScale * (0.03f + 0.07f / tdc);
        const float cAll = cInh + v.dampScale * highRate (high);
        float sumSec = 0.0f;
        for (int i = 0; i < 8; ++i)
        {
            len[i] = juce::jmax (8, (int) msToSamples (lineMs[i] * v.size, fs));
            const float secs = (float) len[i] / (float) fs;
            sumSec += secs;
            gain[i] = std::pow (10.0f, -3.0f * secs / tdc);
            pole[i] = dampPole (cAll, secs);
            poleInh[i] = dampPole (cInh, secs);
        }
        for (int i = 0; i < 4; ++i) dlen[i] = juce::jmax (2, (int) msToSamples (diffMs[i] * v.size, fs));
        // tail level: the energy of the network for white noise is about (1 / (6.91 * sum of the
        // line lengths)) * mean over frequency of the decay time. The target energy of the unit
        // is reached with the inherent damping; HIGH then lowers the energy only in part, as on
        // the unit.
        const float eInh = networkEnergy (poleInh, tdc, sumSec), eAll = networkEnergy (pole, tdc, sumSec);
        const float highComp = std::pow (eInh / juce::jmax (1.0e-9f, eAll), 0.5f);
        tailGain = std::sqrt (tailEnergy (tdc) / juce::jmax (1.0e-9f, eInh) * highComp) * v.tailTrim;
        if (hpfHz > 0.0f) hpf.setHighPass (hpfHz, fs); else hpf.bypass();
        if (lpfHz > 0.0f) lpf.setLowPass (lpfHz, fs); else lpf.bypass();
        preSmooth.setTime (60.0f, fs);
    }

    void process (float x, float preMs, float& outL, float& outR)
    {
        pre.push (x);
        const bool unitRate = std::abs (fs - 31250.0) < 1.0;
        const float target = unitRate ? std::floor (preMs * 31.25f + 1.0e-3f) : msToSamples (preMs, fs);
        const float pd = juce::jmax (0.0f, preSmooth.next (target));
        const float t1 = pd < 1.0f ? x : pre.tap (pd);
        const float t2l = pre.tap (pd + msToSamples (v.tap2L, fs));
        const float t2r = pre.tap (pd + msToSamples (v.tap2R, fs));

        // tail: first-order HPF / LPF, all-pass diffuser, feedback delay network
        float in = lpf.process (hpf.process (t1));
        for (int i = 0; i < 4; ++i)
        {
            const float bd = diff[i].tapInt (dlen[i] - 1);
            const float w = in + 0.6f * bd;
            diff[i].push (w);
            in = bd - 0.6f * w;
        }
        float y[8];
        for (int i = 0; i < 8; ++i)
        {
            const float r = lines[i].tapInt (len[i] - 1);
            damp[i] = gain[i] * (1.0f - pole[i]) * r + pole[i] * damp[i];
            y[i] = damp[i];
        }
        float m[8];
        std::copy (y, y + 8, m);
        hadamard8 (m);
        for (int i = 0; i < 8; ++i)
            lines[i].push (m[i] + ((i & 1) ? -0.5f : 0.5f) * in);

        const float lateL = 0.5f * (y[0] - y[2] + y[4] - y[6]) * tailGain;
        const float lateR = 0.5f * (y[1] - y[3] + y[5] - y[7]) * tailGain;
        outL = v.tap1L * t1 + v.tap2 * t2l + lateL;
        outR = v.tap1R * t1 + v.tap2 * t2r + lateR;
    }

private:
    struct Spec
    {
        float tap2L, tap2R;        // ms after DELAY
        float tap1L, tap1R, tap2;  // gains of the early taps
        float size;                // scale of the network delays
        float dampScale;           // high-frequency damping of the program
        float tailTrim;            // tail level correction
    };
    static Spec spec (int variant)
    {
        static const Spec s[4] = {
            { 11.0f, 12.5f, 0.258f, 0.243f, 0.317f, 0.70f, 1.00f, 1.44f },   // HALL
            { 11.0f, 12.5f, 0.199f, 0.183f, 0.248f, 0.80f, 1.60f, 1.33f },   // ROOM
            { 16.0f, 17.0f, 0.238f, 0.222f, 0.258f, 0.70f, 1.17f, 1.38f },   // VOCAL
            {  5.0f,  6.0f, 0.346f, 0.331f, 0.367f, 0.35f, 2.05f, 1.29f } }; // PLATE
        return s[juce::jlimit (0, 3, variant)];
    }
    // low-frequency decay time of the unit for a REV TIME setting
    static float lowDecay (float t)
    {
        if (t <= 5.0f)  return t + 0.1f;
        if (t <= 15.0f) return 5.1f + (t - 5.0f) * 0.94f;
        if (t <= 20.0f) return 14.5f + (t - 15.0f) * 0.6f;
        if (t <= 30.0f) return 17.5f + (t - 20.0f) * 0.25f;
        return 20.0f + (t - 30.0f) * 0.05f;
    }
    // extra decay rate at 4 kHz set by HIGH (1/s, HALL scale), HIGH 0.1 .. 1.0
    static float highRate (float high)
    {
        static const float r[10] = { 0.484f, 0.320f, 0.205f, 0.138f, 0.088f, 0.067f, 0.052f, 0.035f, 0.022f, 0.0f };
        const float x = juce::jlimit (0.0f, 9.0f, (high - 0.1f) * 10.0f);
        const int i = juce::jmin (8, (int) x);
        return r[i] + (x - (float) i) * (r[i + 1] - r[i]);
    }
    // tail energy per channel of the unit (unit impulse in, HIGH 1.0), against the decay time
    static float tailEnergy (float t)
    {
        static const float lx[8] = { -0.52f, 0.0f, 0.415f, 0.70f, 1.0f, 1.30f, 1.477f, 2.0f };
        static const float dbs[8] = { -2.0f, -4.6f, -5.95f, -6.65f, -7.6f, -8.9f, -10.5f, -15.6f };
        const float x = juce::jlimit (lx[0], lx[7], std::log10 (juce::jmax (0.1f, t)));
        int i = 0;
        while (i < 6 && x > lx[i + 1]) ++i;
        const float db = dbs[i] + (x - lx[i]) / (lx[i + 1] - lx[i]) * (dbs[i + 1] - dbs[i]);
        return std::pow (10.0f, db / 10.0f);
    }
    // pole of the one-pole damping (1 - p) / (1 - p z^-1) of a line of 'secs' seconds that adds
    // the decay rate c (1/s, units of 60 dB) at 4 kHz
    float dampPole (float c, float secs) const
    {
        const float lossDb = 60.0f * c * secs;
        const float g2 = std::pow (10.0f, -lossDb / 10.0f);
        const float cw = std::cos (twoPi * 4000.0f / (float) fs);
        const float a = 1.0f - g2, b = 1.0f - g2 * cw;
        return a > 1.0e-7f ? juce::jlimit (0.0f, 0.95f, (b - std::sqrt (juce::jmax (0.0f, b * b - a * a))) / a) : 0.0f;
    }
    // output energy of the network for a unit impulse (white noise gain), see setBlock
    float networkEnergy (const float* poles, float tdc, float sumSec) const
    {
        constexpr int nf = 32;
        float e = 0.0f;
        for (int k = 0; k < nf; ++k)
        {
            const float w = pi * ((float) k + 0.5f) / (float) nf;
            float rate = 0.0f;     // mean decay rate (dB per second) at w
            for (int i = 0; i < 8; ++i)
            {
                const float secs = (float) len[i] / (float) fs, p = poles[i];
                const float mag = gain[i] * (1.0f - p) / std::sqrt (1.0f - 2.0f * p * std::cos (w) + p * p);
                rate += -20.0f * std::log10 (juce::jmax (1.0e-6f, mag)) / secs;
            }
            rate /= 8.0f;
            e += (rate > 0.0f ? 60.0f / rate : tdc) / (6.908f * sumSec);
        }
        return e / (float) nf;
    }
    static constexpr float lineMs[8] = { 31.7f, 37.3f, 41.9f, 47.3f, 53.1f, 59.9f, 67.3f, 73.7f };
    static constexpr float diffMs[4] = { 4.77f, 3.59f, 2.73f, 1.81f };

    double fs = 31250.0;
    Spec v = spec (0);
    DelayLine pre, lines[8], diff[4];
    int len[8] {}, dlen[4] {};
    float gain[8] {}, pole[8] {}, poleInh[8] {}, damp[8] {};
    float tailGain = 0.5f, lastKey = -1.0f;
    FirstOrder hpf, lpf;
    Smooth preSmooth;
};

// ====================================================================== REV 1-4
class Rev : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); }
    void reset() override { core.reset(); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        core.setBlock (c.variant, c.p[rev_time], c.p[rev_high],
                       listFrequency (List::Hpf, iparam (c, rev_hpf)),
                       listFrequency (List::Lpf, iparam (c, rev_lpf)));
        for (int i = 0; i < n; ++i) core.process (in[i], c.p[rev_delay], L[i], R[i]);
    }
private:
    ReverbCore core;
};

// ====================================================================== EARLY REFLECTIONS
// ER 1 / ER 2 / GATE REVERB / REVERSE GATE. v0.7 model, measured on the ROM mode (A/B bench):
// - 13 discrete taps per channel, pattern by TYPE, times proportional to ROOM SIZE, first tap at
//   DELAY, about 0.19 each. The patterns are generated here (own procedure) with the span,
//   spacing law, clustering and signs balance measured on the unit; they are not the unit's
//   tables, so the fine comb structure differs (the A/B bench compares octave bands).
// - LIVENESS: each tap is attenuated by rank * a, a = a0 * r^LIVENESS dB; the rank follows
//   the time (HALL), is scrambled (RANDOM), reversed (REVERSE, a0 much larger) or rises towards
//   the end (PLATE).
// - ER 2, GATE REVERB, REVERSE GATE: the input of the pattern goes through two all-pass filters
//   (g 0.6, fixed delays): same energy as ER 1, many more reflections.
// - Taps beyond the memory of the unit (about 524 ms) are dropped, as on the unit.
// - LPF of first order on the output.
class EarlyRef : public Algorithm
{
public:
    void allocate (double maxRate) override
    {
        line.allocate ((int) msToSamples (530.0f, maxRate));
        for (auto& a : ap) a.allocate ((int) msToSamples (30.0f, maxRate));
        for (int type = 0; type < 4; ++type)
            for (int ch = 0; ch < 2; ++ch)
                makePattern (type, ch);
    }
    void setRate (double sr) override { fs = sr; }
    void reset() override
    {
        line.clear();
        for (auto& a : ap) a.clear();
        lp[0].reset(); lp[1].reset(); dSmooth.reset(); sSmooth.reset();
    }

    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const int type = juce::jlimit (0, 3, iparam (c, er_type));
        const bool dense = c.variant >= 1;            // ER 2, GATE REVERB, REVERSE GATE
        const float live = juce::jlimit (0.0f, 10.0f, c.p[er_live]);
        static const float a0[4] = { 2.8f, 2.8f, 10.6f, 2.8f };
        static const float ar[4] = { 0.678f, 0.678f, 0.72f, 0.678f };
        const float att = a0[type] * std::pow (ar[type], live);    // dB per rank
        float amp[2][numTaps];
        for (int ch = 0; ch < 2; ++ch)
            for (int k = 0; k < numTaps; ++k)
            {
                const auto& pt = pattern[type][ch];
                amp[ch][k] = pt.g[k] * std::pow (10.0f, -att * (float) pt.rank[k] / 20.0f);
            }
        const float lpfHz = listFrequency (List::Lpf, iparam (c, er_lpf));
        for (auto& f : lp)
        {
            if (lpfHz > 0.0f) f.setLowPass (lpfHz, fs); else f.bypass();
        }
        // all-pass delays (ms) of the dense programs. They do not follow ROOM SIZE: on the unit
        // the diffusion moves the centre time of the reflections by a fixed amount (ER 2: HALL
        // 34 ms, RANDOM 14, REVERSE 18, PLATE 15; GATE REVERB / REVERSE GATE: 14 for every TYPE)
        static const float apMs[2][4][2] = {
            { { 13.3f, 21.0f }, { 5.8f, 8.6f }, { 4.2f, 14.2f }, { 5.8f, 8.9f } },   // ER 2
            { { 5.8f, 8.6f }, { 5.8f, 8.6f }, { 5.8f, 8.6f }, { 5.8f, 8.6f } } };     // GATE REVERB / REVERSE GATE
        const float size = juce::jlimit (0.1f, 20.0f, c.p[er_size]);
        int apLen[2];
        for (int i = 0; i < 2; ++i)
            apLen[i] = juce::jmax (2, (int) msToSamples (apMs[c.variant >= 2 ? 1 : 0][type][i], fs));
        dSmooth.setTime (60.0f, fs);
        sSmooth.setTime (60.0f, fs);
        const bool unitRate = std::abs (fs - 31250.0) < 1.0;
        const float maxDelay = msToSamples (524.0f, fs);

        for (int i = 0; i < n; ++i)
        {
            float x = in[i];
            if (dense)
                for (int k = 0; k < 2; ++k)
                {
                    const float bd = ap[k].tapInt (apLen[k] - 1);
                    const float w = x + 0.6f * bd;
                    ap[k].push (w);
                    x = bd - 0.6f * w;
                }
            line.push (x);
            const float target = unitRate ? std::floor (c.p[er_delay] * 31.25f + 1.0e-3f) + 2.0f : msToSamples (c.p[er_delay], fs);
            const float pd = dSmooth.next (target);
            const float sp = sSmooth.next (msToSamples (size, fs));     // samples per ms of pattern
            float out[2] = { 0.0f, 0.0f };
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto& pt = pattern[type][ch];
                for (int k = 0; k < numTaps; ++k)
                {
                    const float d = pd + pt.t[k] * sp;
                    if (d > maxDelay) break;
                    out[ch] += amp[ch][k] * (d < 1.0f ? x : line.tap (d));
                }
            }
            L[i] = lp[0].process (out[0]);
            R[i] = lp[1].process (out[1]);
        }
    }

private:
    static constexpr int numTaps = 13;
    struct Pattern { float t[numTaps] {}, g[numTaps] {}; int rank[numTaps] {}; };
    Pattern pattern[4][2];
    DelayLine line, ap[2];
    FirstOrder lp[2];
    Smooth dSmooth, sSmooth;

    // own pattern generator: times in ms at ROOM SIZE 1.0 (span of the unit per TYPE), signs,
    // ranks for LIVENESS
    void makePattern (int type, int ch)
    {
        static const float span[4] = { 47.5f, 84.5f, 37.7f, 7.5f };
        auto& p = pattern[type][ch];
        // seeds chosen with the A/B bench (closest spectral balance to the unit)
        Rng rng ((juce::uint32) (7919 * type + 104729 * ch + 17 + (type == 3 ? 10 : 0)));
        float times[numTaps];
        for (int k = 0; k < numTaps; ++k)
        {
            const float u = (float) k / (float) (numTaps - 1);
            const float j = (rng.next() - 0.5f) * 0.6f / (float) (numTaps - 1);   // jitter, 0.3 of a step
            float f;
            switch (type)
            {
                case 0:  f = 0.55f * u + 0.45f * u * u + j * (0.55f + 0.9f * u); break;   // HALL: gaps grow
                case 1:  f = u + 1.4f * j; break;                                         // RANDOM
                case 2:  f = std::pow (u, 0.85f) + j; break;                              // REVERSE
                default:                                                                  // PLATE: 8 taps over the first
                    f = k < 8 ? 0.6f * std::pow ((float) k / 7.0f, 1.8f) + 0.5f * j        // 60 %, the rest clustered
                              : 0.72f + 0.28f * (float) (k - 8) / 4.0f + 0.5f * j;        // in the last quarter
                    break;
            }
            if (k == 0) f = 0.0f;
            if (k == numTaps - 1) f = 1.0f + (ch == 1 ? 0.03f : 0.0f);
            times[k] = juce::jlimit (0.0f, 1.05f, f) * span[type];
        }
        std::sort (times, times + numTaps);
        int order[numTaps];
        for (int k = 0; k < numTaps; ++k) order[k] = k;
        if (type == 1)          // RANDOM: rank loosely follows the time
        {
            float key[numTaps];
            for (int k = 0; k < numTaps; ++k) key[k] = (float) k + (rng.next() - 0.5f) * 7.0f;
            key[0] = -100.0f;
            std::sort (order, order + numTaps, [&key] (int a, int b) { return key[a] < key[b]; });
        }
        for (int r = 0; r < numTaps; ++r)
        {
            const int k = order[r];
            p.rank[k] = type == 2 || type == 3 ? numTaps - 1 - k : r;   // REVERSE / PLATE: the last tap is the loudest
        }
        for (int k = 0; k < numTaps; ++k)
        {
            p.t[k] = times[k];
            // PLATE: every reflection has the same sign on the unit (low-mid dip of its response)
            const float sign = k == 0 || type == 3 ? 1.0f : (rng.next() < 0.55f ? 1.0f : -1.0f);
            p.g[k] = (type == 2 ? 0.21f : 0.186f) * sign;
        }
        if (type == 3 && ch == 0) p.g[8] *= 2.0f;    // PLATE L: one double reflection
    }
};

// ====================================================================== DELAY L,R and STEREO ECHO
// v0.7, from the firmware (A/B bench):
// - DELAY L,R: ONE memory line read at two taps (L, R); the feedback of both taps goes back to
//   the same input, so Lch F.B also feeds the R output and vice versa (L: 100, 200, 300 ms ...
//   with R echoes in between). Both F.B high makes the loop gain > 1: the unit saturates.
// - STEREO ECHO: two separate lines, each with its own feedback.
// - HIGH: one-pole low-pass on each tap (output and feedback), y = (1 - b) x + b y1,
//   b = (1 - HIGH) / 2.
// - Taps: delay + 2 samples of the 31.25 kHz unit (0.1 ms -> 5 samples, 100 ms -> 3127).
// - The memory saturates at the full scale of the DSP (+12 dB over the host full scale).
class DualDelay : public Algorithm
{
public:
    explicit DualDelay (bool echoMode) : echo (echoMode) {}
    void allocate (double maxRate) override
    {
        for (auto& l : line) l.allocate ((int) msToSamples (520.0f, maxRate));
    }
    void reset() override
    {
        for (auto& l : line) l.clear();
        for (auto& f : damp) f.reset();
        for (auto& s : sm) s.reset();
    }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const float tl = c.p[echo ? ec_ltime : dl_ltime], tr = c.p[echo ? ec_rtime : dl_rtime];
        const float fl = c.p[echo ? ec_lfb : dl_lfb] / 100.0f, fr = c.p[echo ? ec_rfb : dl_rfb] / 100.0f;
        const float high = c.p[echo ? ec_high : dl_high];
        for (auto& f : damp) f.a = 0.5f * (1.0f - juce::jlimit (0.1f, 1.0f, high));
        for (auto& s : sm) s.setTime (80.0f, fs);
        const float full = 4.0f * c.level;    // DSP full scale in the units of the signal
        const float dlT = tapSamples (tl), drT = tapSamples (tr);
        auto& lineR = echo ? line[1] : line[0];

        for (int i = 0; i < n; ++i)
        {
            const float x = in[i];
            const float yl = line[0].tap (sm[0].next (dlT));
            const float yr = lineR.tap (sm[1].next (drT));
            const float hl = damp[0].process (yl), hr = damp[1].process (yr);
            if (echo)
            {
                line[0].push (juce::jlimit (-full, full, x + fl * hl));
                line[1].push (juce::jlimit (-full, full, x + fr * hr));
            }
            else
                line[0].push (juce::jlimit (-full, full, x + fl * hl + fr * hr));
            L[i] = hl;      // HIGH filters the tap itself: output and feedback
            R[i] = hr;
        }
    }
private:
    // read before the write of this sample: tap (d) = d + 1 samples of delay
    float tapSamples (float ms) const
    {
        // at the rate of the unit the delay is a whole number of samples, as in the firmware
        if (std::abs (fs - 31250.0) < 1.0) return std::floor (ms * 31.25f + 1.0e-3f) + 1.0f;
        return juce::jmax (1.0f, msToSamples (ms, fs) + (float) (2.0 * fs / 31250.0) - 1.0f);
    }
    bool echo;
    DelayLine line[2];
    OnePole damp[2];
    Smooth sm[2];
};

// ====================================================================== modulation core
// v0.8: own model of the modulation programs, built from the behaviour of the ROM mode (A/B
// bench) and from the conversion laws of the firmware (see the firmware notes):
// - two delay memories (L, R) written with the input times a fixed gain and, for the flange,
//   the feedback of one voice;
// - up to six read voices; the delay of a voice in samples of the 31.25 kHz unit is
//       M = centre + fast * sin (2 pi (fast LFO + phase)) + slow * sin (2 pi (slow LFO + phase))
//   read with linear interpolation, as the unit does;
// - a gain per voice  g = max (0, offset + am * sin (...)) + amSlow * sin (...)  (the AM of
//   chorus / tremolo / pan);
// - a fixed output mix of the voices, then the output gain.
// The unit converts the displayed rate to an LFO speed S = f[0.1 Hz] * 51 / 16 (integer) and
// runs it at S * 31250 / 2^20 Hz (about 5 % below the display); the slow LFO of TREMOLO /
// SYMPHONIC has S = f[0.1 Hz] * 82 / 256.
namespace unit
{
    constexpr double rate = 31250.0;
    inline double fastHz (float hz) { const int f10 = juce::roundToInt (hz * 10.0f); return juce::jmax (1, (f10 * 51) >> 4) * rate / 1048576.0; }
    inline double slowHz (float hz) { const int f10 = juce::roundToInt (hz * 10.0f); return ((f10 * 82) >> 8) * rate / 1048576.0; }
    inline int samples (float ms) { return (int) (juce::roundToInt (ms * 10.0f) * 0x320) >> 8; }   // 0.1 ms -> samples, truncated
}

class ModCore
{
public:
    struct Voice
    {
        bool right = false;                         // memory read: false L, true R
        float centre = 131.0f;                      // output delay in unit samples
        float lo = 3.0f;                            // delay of a modulation value 0 (range lo .. lo + 256)
        float fast = 0, fastPh = 0, slow = 0, slowPh = 0;
        float amOff = 127.0f / 128.0f, am = 0, amPh = 0, amSlow = 0, amSlowPh = 0;
        float mixL = 0, mixR = 0;
    };
    struct Patch
    {
        int voices = 0;
        Voice v[6];
        float inGain = 1.0f;
        float fb[2] = { 0.0f, 0.0f };
        int fbVoice[2] = { 0, 0 };
        double fastHz = 1.0, slowHz = 0.0;
        float outGain = 127.0f / 128.0f;
        bool fbSmooth = false;      // feedback through 0.7 x[n] + 0.3 x[n-1] (flange)
    };

    void allocate (double maxRate)
    {
        for (auto& m : mem) m.allocate ((int) (520.0 * maxRate / unit::rate) + 8);
        pre.allocate ((int) (4.0 * maxRate / unit::rate) + 8);
    }
    void setRate (double sr) { fs = sr; k = (float) (sr / unit::rate); }
    void reset()
    {
        for (auto& m : mem) m.clear();
        pre.clear();
        phF = phS = 0.0; fbPrev[0] = fbPrev[1] = fbLast[0] = fbLast[1] = 0.0f;
    }
    // v0.9: phases of the fast / slow LFO (cycles, as the base phase of the unit's oscillators)
    void setPhase (double fast, double slow) { phF = fast - std::floor (fast); phS = slow - std::floor (slow); }

    // the output delay includes 2 samples after the memory (latency of the unit's converters):
    // with feedback the loop is one sample shorter than the output delay, as on the unit
    void process (const Patch& p, const float* in, float* L, float* R, int n, float full)
    {
        const double dF = p.fastHz / fs, dS = p.slowHz / fs;
        const float lat = 2.0f * k;
        for (int i = 0; i < n; ++i)
        {
            pre.push (in[i]);
            const float x = (lat < 1.0f ? in[i] : pre.tapLinear (lat)) * p.inGain;
            mem[0].push (juce::jlimit (-full, full, x + p.fb[0] * fbPrev[0]));
            mem[1].push (juce::jlimit (-full, full, x + p.fb[1] * fbPrev[1]));
            const float sf = twoPi * (float) phF, ss = twoPi * (float) phS;
            float t[6] {}, l = 0.0f, r = 0.0f;
            for (int v = 0; v < p.voices; ++v)
            {
                const auto& c = p.v[v];
                // the modulation values of the unit are 8 bit unsigned and saturate: delay
                // offsets 0..256 samples around the base of the voice, gains 0..2
                const float swing = juce::jlimit (c.lo, c.lo + 255.996f, c.centre + c.fast * std::sin (sf + twoPi * c.fastPh)
                                                                                    + c.slow * std::sin (ss + twoPi * c.slowPh));
                const float d = juce::jmax (0.0f, (swing - 2.0f) * k);
                float g = juce::jmax (0.0f, c.amOff + c.am * std::sin (sf + twoPi * c.amPh));
                if (c.amSlow != 0.0f) g = juce::jlimit (0.0f, 255.0f / 128.0f, g + c.amSlow * std::sin (ss + twoPi * c.amSlowPh));
                else g = juce::jmin (255.0f / 128.0f, g);
                t[v] = mem[c.right ? 1 : 0].tapLinear (d) * g;
                l += c.mixL * t[v];
                r += c.mixR * t[v];
            }
            for (int m = 0; m < 2; ++m)
            {
                const float v = t[p.fbVoice[m]];
                fbPrev[m] = p.fbSmooth ? 0.7f * v + 0.3f * fbLast[m] : v;
                fbLast[m] = v;
            }
            L[i] = l * p.outGain;
            R[i] = r * p.outGain;
            phF += dF; if (phF >= 1.0) phF -= 1.0;
            phS += dS; if (phS >= 1.0) phS -= 1.0;
        }
    }

private:
    DelayLine mem[2], pre;
    double phF = 0.0, phS = 0.0;
    float fbPrev[2] {}, fbLast[2] {}, k = 1.0f;
    double fs = unit::rate;
};

constexpr float mixUnit = 127.0f / 128.0f;      // mix coefficient of the unit's programs

// ====================================================================== STEREO FLANGE
// One voice per memory, R at +202.5 deg; depth in samples from DEPTH and DLY as the firmware:
// d < 128: (DEPTH * d / 256) * 5 / 2, else DEPTH * 326 / 256 (max 127); feedback of the voice.
class Flange : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); }
    void reset() override { core.reset(); }
    void syncLfo (const double* ph) override { core.setPhase (ph[2], ph[3]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        ModCore::Patch p;
        const int d = juce::jmin (3125, unit::samples (c.p[fl_delay]));
        const int depth = iparam (c, fl_depth);
        const int dep = d < 128 ? (((depth * d) >> 8) * 5) >> 1 : juce::jmin (127, (depth * 2 * 0xA3) >> 8);
        p.voices = 2;
        p.fastHz = unit::fastHz (c.p[fl_freq]);
        p.inGain = 1.0f;
        for (int v = 0; v < 2; ++v)
        {
            auto& x = p.v[v];
            x.right = v == 1;
            x.centre = (float) d + 4.0f;
            x.lo = x.centre - 128.0f;
            x.fast = (float) dep;
            x.fastPh = v == 0 ? 0.0f : 36.0f / 64.0f;
            (v == 0 ? x.mixL : x.mixR) = mixUnit;
        }
        // percent -> coefficient as the firmware (x * 0x28F3 / 256, 100 % = 0x0FFF); the unit feeds
        // back the output (after mix and output gain) through a fixed 0.7 / 0.3 two-tap smoothing
        p.fb[0] = p.fb[1] = (float) ((iparam (c, fl_fb) * 0x28F3) >> 8) / 4096.0f * mixUnit * (127.0f / 128.0f);
        p.fbSmooth = true;
        p.fbVoice[0] = 0; p.fbVoice[1] = 1;
        core.process (p, in, L, R, n, 4.0f * c.level);
    }
private:
    ModCore core;
};

// ====================================================================== CHORUS A / B
// Three voices: centre (L, R memory) and two at -/+ 1 ms (A) or 2.6 ms (B) around 4.1 ms,
// phases 0 / 135 / 270 deg; AM on each voice at 67.5 / 202.5 / 337.5 deg. L = centre + early
// voice, R = centre + late voice. DM depth: A DEPTH * 246 / 256, B DEPTH * 122 / 256 samples;
// AM depth AM * 162 / 256 (unit steps of 1/64, gain swing twice that).
class Chorus : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); }
    void reset() override { core.reset(); }
    void syncLfo (const double* ph) override { core.setPhase (ph[2], ph[3]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const bool b = c.variant == 1;
        ModCore::Patch p;
        const int dm = (iparam (c, ch_dm) * (b ? 0x7A : 0xF6)) >> 8;
        const int am = (iparam (c, ch_am) * 0xA2) >> 8;
        const float off = b ? 80.0f : 32.0f;
        p.voices = 3;
        p.fastHz = unit::fastHz (c.p[ch_freq]);
        p.inGain = 13.0f / 16.0f;
        const float centre[3] = { 131.0f, 131.0f - off, 131.0f + off };
        const float ph[3] = { 0.0f, 24.0f, 48.0f }, amPh[3] = { 12.0f, 36.0f, 60.0f };
        for (int v = 0; v < 3; ++v)
        {
            auto& x = p.v[v];
            x.right = v == 2;
            x.centre = centre[v];
            x.fast = (float) dm; x.fastPh = ph[v] / 64.0f;
            x.am = 2.0f * (float) am / 128.0f; x.amPh = amPh[v] / 64.0f;
        }
        p.v[0].mixL = p.v[0].mixR = mixUnit;
        p.v[1].mixL = mixUnit;
        p.v[2].mixR = mixUnit;
        core.process (p, in, L, R, n, 4.0f * c.level);
    }
private:
    ModCore core;
};

// ====================================================================== STEREO PHASING
// Three taps: a fixed one at 1 sample, one at DLY / 2 swept by the LFO, one at DLY.
// L = swept + short, R = swept + DLY. Sweep depth (DEPTH * (d / 2) / 256) * 5 / 2 samples.
class Phasing : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); }
    void reset() override { core.reset(); }
    void syncLfo (const double* ph) override { core.setPhase (ph[2], ph[3]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        ModCore::Patch p;
        const int d = juce::jmin (250, unit::samples (c.p[ph_delay]));
        const int h = d / 2;
        p.voices = 3;
        p.fastHz = unit::fastHz (c.p[ph_freq]);
        p.inGain = 13.0f / 16.0f;
        p.v[0].centre = (float) h + 3.0f;
        p.v[0].fast = (float) ((((iparam (c, ph_depth) * h) >> 8) * 5) >> 1);
        p.v[1].centre = 4.0f;
        p.v[2].centre = (float) d + 3.0f;
        p.v[2].right = true;
        p.v[0].mixL = p.v[0].mixR = mixUnit;
        p.v[1].mixL = mixUnit;
        p.v[2].mixR = mixUnit;
        core.process (p, in, L, R, n, 4.0f * c.level);
    }
private:
    ModCore core;
};

// ====================================================================== TREMOLO
// Five voices around 4.1 ms with a small delay modulation and a strong AM, fast LFO at phases
// 0 / 135 / 270 deg (AM 33.75 / 168.75 / 303.75 deg); two of them also carry a slow LFO at a
// tenth of the rate (delay 22 samples, gain 26 / 128). L = voices 0 + 1 + 2, R = 0 + 3 + 4.
class Tremolo : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); }
    void reset() override { core.reset(); }
    void syncLfo (const double* ph) override { core.setPhase (ph[2], ph[3]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        ModCore::Patch p;
        const int depth = iparam (c, tr_depth);
        const float dm = (float) ((depth * 0x29) >> 8), am = 2.0f * (float) ((depth * 0x83) >> 8) / 128.0f;
        p.voices = 5;
        p.fastHz = unit::fastHz (c.p[tr_freq]);
        p.slowHz = unit::slowHz (c.p[tr_freq]);
        p.inGain = 0.75f;
        //                      fast ph  slow ph  am ph  slow am ph  memory
        const float fph[5] = { 0, 0, 24, 24, 48 }, sph[5] = { 0, 0, 0, 36, 0 };
        const float aph[5] = { 6, 6, 30, 30, 54 }, asph[5] = { 0, 10, 0, 46, 0 };
        const bool slow[5] = { false, true, false, true, false };
        for (int v = 0; v < 5; ++v)
        {
            auto& x = p.v[v];
            x.right = v >= 3;
            x.centre = 131.0f;
            x.fast = dm; x.fastPh = fph[v] / 64.0f;
            x.am = am; x.amPh = aph[v] / 64.0f;
            if (slow[v])
            {
                x.slow = 22.0f; x.slowPh = sph[v] / 64.0f;
                x.amSlow = 26.0f / 128.0f; x.amSlowPh = asph[v] / 64.0f;
            }
        }
        p.v[0].mixL = p.v[1].mixL = p.v[2].mixL = mixUnit;
        p.v[0].mixR = p.v[3].mixR = p.v[4].mixR = mixUnit;
        core.process (p, in, L, R, n, 4.0f * c.level);
    }
private:
    ModCore core;
};

// ====================================================================== SYMPHONIC
// Three voices at 4.1 ms, each with the fast LFO and a slow LFO at a tenth of the rate, at
// phases 0 / 135 / 270 deg; fast depth DEPTH * 255 / 256, slow min (127, DEPTH * 213 / 128)
// samples. L = voices 0 + 1, R = voices 1 + 2.
class Symphonic : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); }
    void reset() override { core.reset(); }
    void syncLfo (const double* ph) override { core.setPhase (ph[2], ph[3]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        ModCore::Patch p;
        const int depth = iparam (c, sy_depth);
        p.voices = 3;
        p.fastHz = unit::fastHz (c.p[sy_freq]);
        p.slowHz = unit::slowHz (c.p[sy_freq]);
        p.inGain = 13.0f / 16.0f;
        for (int v = 0; v < 3; ++v)
        {
            auto& x = p.v[v];
            x.right = v >= 1;
            x.centre = 131.0f;
            x.fast = (float) ((depth * 0xFF) >> 8);
            x.slow = (float) juce::jmin (127, (depth * 0xD5) >> 7);
            x.fastPh = x.slowPh = (float) (24 * v) / 64.0f;
        }
        p.v[0].mixL = p.v[1].mixL = mixUnit;
        p.v[1].mixR = p.v[2].mixR = mixUnit;
        core.process (p, in, L, R, n, 4.0f * c.level);
    }
private:
    ModCore core;
};

// ====================================================================== triggered programs (v0.8)
// Model of the ROM mode (firmware notes s7), own code:
// - trigger: the input sample against the TRG LEVEL threshold (no envelope follower: the unit
//   compares the input scaled by a coefficient); a trigger is accepted when TRG MSK has passed
//   since the last accepted one (and while the signal stays above the threshold it is accepted
//   again every TRG MSK); TRG LEVEL 99 / 100 never fires (coefficient 0);
// - envelopes: linear segments whose times are the panel values; a "held" envelope stays at its
//   level until the key goes off, a "one shot" one decays right after its attack;
// - the CPU keys the envelopes on at a trigger and off after ATTACK + DECAY + HOLD (GATE),
//   ATTACK + HOLD (COMPRESSOR), HOLD (REVERB & GATE); a trigger in the hold restarts HOLD.
struct LinEnv
{
    float e = 0.0f, target = 0.0f, rate = 0.0f, decayMs = 5.0f;
    int stage = 0;          // 0 idle, 1 attack, 2 held, 3 decay / release
    bool held = false;
    double fs = 31250.0;
    void attack (float to, float ms, bool hold, float decay)
    {
        target = to; held = hold; decayMs = decay; stage = 1;
        const float n = ms * 0.001f * (float) fs;
        rate = n > 0.5f ? std::abs (to - e) / n : 2.0f;
    }
    void release (float ms)
    {
        if (stage != 1 && stage != 2) return;
        stage = 3;
        rate = e / juce::jmax (1.0f, ms * 0.001f * (float) fs);
    }
    float next()
    {
        if (stage == 1)
        {
            e = e < target ? juce::jmin (target, e + rate) : juce::jmax (target, e - rate);
            if (e == target)
            {
                if (held) stage = 2;
                else { stage = 3; rate = e / juce::jmax (1.0f, decayMs * 0.001f * (float) fs); }
            }
        }
        else if (stage == 3)
        {
            e = juce::jmax (0.0f, e - rate);
            if (e <= 0.0f) stage = 0;
        }
        return e;
    }
    void reset() { e = target = rate = 0.0f; stage = 0; }
};

class UnitTrigger
{
public:
    void setRate (double sr) { fs = sr; }
    void reset() { maskLeft = 0; }
    // threshold in the units of the signal (<= 0: never)
    bool process (float x, float thr, float maskMs)
    {
        if (maskLeft > 0) --maskLeft;
        if (thr <= 0.0f || std::abs (x) < thr || maskLeft > 0) return false;
        maskLeft = juce::jmax (1, (int) (maskMs * 0.001 * fs));
        return true;
    }
private:
    int maskLeft = 0;
    double fs = 31250.0;
};

// triggers waiting for their time (TRG DLY + lookahead): every accepted trigger is kept, so the
// retriggers of a long signal reach the key timer as on the unit
class TrigQueue
{
public:
    void reset() { head = count = 0; }
    void push (int wait) { if (count < (int) q.size()) { q[(size_t) ((head + count) % (int) q.size())] = wait; ++count; } }
    // advance one sample; true if a trigger is due now
    bool tick()
    {
        bool due = false;
        for (int k = 0; k < count; ++k)
        {
            auto& w = q[(size_t) ((head + k) % (int) q.size())];
            if (w-- == 0) due = true;
        }
        while (count > 0 && q[(size_t) head] < 0) { head = (head + 1) % (int) q.size(); --count; }
        return due;
    }
private:
    std::array<int, 64> q {};
    int head = 0, count = 0;
};

// the unit's audio passes a 128-sample memory (4.1 ms) and the CPU keys the envelope about
// 1.6 ms after the trigger: the envelope runs 2.6 ms earlier against the audio than TRG DLY says
constexpr float unitEarlyMs = 2.6f;

inline float unitThreshold (float level, float scale)
{
    return juce::roundToInt (level) >= 99 ? 0.0f : triggerThreshold (level) * scale;
}

// key timing of the CPU: key on at a trigger, off 'onTime' later, a trigger after 'holdFrom'
// (the hold phase) moves the key off to trigger + 'hold'
struct KeyTimer
{
    bool on = false;
    long long now = 0, offAt = 0, holdFrom = 0;
    // returns true when the key goes on
    bool trigger (double fs, float onMs, float holdStartMs, float holdMs)
    {
        if (! on)
        {
            on = true;
            offAt = now + (long long) (onMs * 0.001 * fs);
            holdFrom = now + (long long) (holdStartMs * 0.001 * fs);
            return true;
        }
        if (now >= holdFrom) offAt = juce::jmax (offAt, now + (long long) (holdMs * 0.001 * fs));
        return false;
    }
    // returns true when the key goes off
    bool tick()
    {
        ++now;
        if (on && now >= offAt) { on = false; return true; }
        return false;
    }
    void reset() { on = false; now = offAt = holdFrom = 0; }
};

// ====================================================================== ADR-NOISE GATE
// Two envelopes as on the unit: one rises in ATTACK to DECAY LVL and holds until the key goes
// off, then RELEASE; the other rises in ATTACK to the rest (100 % - DECAY LVL) and falls in DECAY.
// Their sum is the gain: attack to 100 %, decay to DECAY LVL, hold, release.
class Gate : public Algorithm
{
public:
    void allocate (double maxRate) override { look.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; trg.setRate (sr); look.setRate (sr); e1.fs = e2.fs = sr; }
    void reset() override { trg.reset(); look.reset(); e1.reset(); e2.reset(); keys.reset(); pend.reset(); }
    int lookaheadMs() const override { return Lookahead::ms; }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const float thr = unitThreshold (c.p[gt_tlev], c.level);
        const bool midi = iparam (c, gt_midi) == 1;
        bool ext = c.trigger || (midi && c.noteOn >= 0);
        const float atk = c.p[gt_atk], dcy = c.p[gt_dcy], hold = c.p[gt_hold], rel = c.p[gt_rel];
        const int dl = (int) std::floor (127.0f * c.p[gt_dlvl] / 100.0f);
        for (int i = 0; i < n; ++i)
        {
            const float x = look.push (in[i]);
            if (trg.process (in[i], thr, c.p[gt_tmsk])) pend.push (look.inputWait (c.p[gt_tdly] - unitEarlyMs, fs));
            if (ext) { pend.push (look.externalWait (c.p[gt_tdly], fs)); ext = false; }
            if (pend.tick() && keys.trigger (fs, atk + dcy + hold, atk + dcy, hold))
            {
                e1.attack ((float) dl / 127.0f, atk, true, rel);
                e2.attack ((float) (127 - dl) / 127.0f, atk, false, dcy);
            }
            if (keys.tick()) e1.release (rel);
            const float g = (127.0f / 128.0f) * (e1.next() + e2.next());
            L[i] = R[i] = x * g;
        }
    }
private:
    UnitTrigger trg;
    Lookahead look;
    LinEnv e1, e2;
    KeyTimer keys;
    TrigQueue pend;
};

// ====================================================================== COMPRESSOR
// Unity gain at rest; a trigger brings the gain down to HOLD LEVEL in ATTACK, it stays there
// until ATTACK + HOLD after the trigger (a trigger in the hold restarts HOLD), then it comes back
// in RELEASE (gain = (127 - 127 * env) / 128, env up to (127 - HOLD LEVEL * 1.27) / 127).
class Comp : public Algorithm
{
public:
    void allocate (double maxRate) override { look.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; trg.setRate (sr); look.setRate (sr); env.fs = sr; }
    int lookaheadMs() const override { return Lookahead::ms; }
    void reset() override { trg.reset(); look.reset(); env.reset(); keys.reset(); pend.reset(); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const float thr = unitThreshold (c.p[cp_tlev], c.level);
        const bool midi = iparam (c, cp_midi) == 1;
        bool ext = c.trigger || (midi && c.noteOn >= 0);
        const float atk = c.p[cp_atk], hold = c.p[cp_hold], rel = c.p[cp_rel];
        const float depth = (float) (127 - juce::roundToInt (1.27f * c.p[cp_hlvl])) / 127.0f;
        for (int i = 0; i < n; ++i)
        {
            const float x = look.push (in[i]);
            if (trg.process (in[i], thr, c.p[cp_tmsk])) pend.push (look.inputWait (c.p[cp_tdly] - unitEarlyMs, fs));
            if (ext) { pend.push (look.externalWait (c.p[cp_tdly], fs)); ext = false; }
            if (pend.tick() && keys.trigger (fs, atk + hold, atk, hold))
                env.attack (depth, atk, true, rel);
            if (keys.tick()) env.release (rel);
            const float g = (127.0f - 127.0f * env.next()) / 128.0f;
            L[i] = R[i] = x * g;
        }
    }
private:
    UnitTrigger trg;
    Lookahead look;
    LinEnv env;
    KeyTimer keys;
    TrigQueue pend;
};

// ====================================================================== REVERB & GATE
// The reverb output is gated as on the unit: closed until the first trigger (input against
// TRG LEVEL), open at once at a trigger, closed in RELEASE when HOLD has passed since the last
// trigger.
class RevGate : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); trg.setRate (sr); env.fs = sr; }
    void reset() override { core.reset(); trg.reset(); env.reset(); keys.reset(); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        core.setBlock (0, c.p[rg_time], c.p[rg_high],
                       listFrequency (List::Hpf, iparam (c, rg_hpf)),
                       listFrequency (List::Lpf, iparam (c, rg_lpf)));
        const float thr = unitThreshold (c.p[rg_tlev], c.level);
        const bool midi = iparam (c, rg_midi) == 1;
        bool ext = c.trigger || (midi && c.noteOn >= 0);
        const float hold = c.p[rg_hold];
        for (int i = 0; i < n; ++i)
        {
            float l, r;
            core.process (in[i], c.p[rg_delay], l, r);
            if (trg.process (in[i], thr, 4.0f) || ext)
            {
                ext = false;
                if (keys.trigger (fs, hold, 0.0f, hold)) env.attack (1.0f, 0.0f, true, c.p[rg_rel]);
            }
            if (keys.tick()) env.release (c.p[rg_rel]);
            const float g = env.next();
            L[i] = l * g;
            R[i] = r * g;
        }
    }
private:
    ReverbCore core;
    UnitTrigger trg;
    LinEnv env;
    KeyTimer keys;
};

// ====================================================================== pitch shifter
// v0.8, structure of the unit (firmware notes, ROM mode on the A/B bench): read taps sweeping a
// span of about 1280 samples (41 ms at 31.25 kHz) at the speed S = |ratio - 1| * 819 (integer,
// in 1/2^20 of a cycle per sample; the span is adjusted so that the slope is exactly ratio - 1);
// each tap is weighted by a triangle window of its own ramp (zero at the jump); taps at evenly
// spread phases (PITCH A / B / C: two at 180 deg, PITCH D: five). Linear interpolation; the
// delay of the ramp start is DLY + 1 sample (v0.9, plugin A/B). A ratio of exactly 1 stops the ramps.
class Shifter
{
public:
    void allocate (double maxRate) { line.allocate ((int) (560.0 * 0.001 * maxRate) + 8); }
    void reset() { line.clear(); phase = 0.0; }
    void setRate (double sr) { fs = sr; k = (float) (sr / unit::rate); }
    // v0.9, A/B listening: ramp phase from the MOD oscillator (cycles)
    void setPhase (double p) { phase = p - std::floor (p); }
    void setVoices (int n, const float* phases, float gain)
    {
        nv = juce::jlimit (1, 5, n);
        for (int i = 0; i < nv; ++i) ph[i] = phases[i];
        g = gain;
    }
    void setPitch (float ratio, float dlyMs)
    {
        const double dr = std::abs ((double) ratio - 1.0);
        const int s = dr < 1.0e-6 ? 0 : juce::jmax (1, (int) (dr * 819.2));     // truncated, as the firmware
        rate = s * unit::rate / 1048576.0;                       // ramp cycles per second
        span = s > 0 ? (float) (dr * 1048576.0 / s) : 0.0f;     // unit samples
        up = ratio > 1.0f;
        // v0.9: DLY + 1 sample (was + 3): measured on the whole plugin against the ROM mode with
        // the A/B switch (PLUGIN_AB, PITCH A at ratio 1: error -35 dB, it was +3.7 dB at + 3)
        d0 = (float) unit::samples (dlyMs) + 1.0f;
    }
    void push (float x) { line.push (x); }
    float read()
    {
        float y = 0.0f;
        for (int i = 0; i < nv; ++i)
        {
            double f = phase + ph[i];
            f -= std::floor (f);
            const float r = (float) f;
            // window: triangle over the whole ramp (two taps) or over 2 / n of it (n taps, so
            // that two neighbours always add up to one)
            float w;
            if (span <= 0.0f) w = 1.0f / (float) nv;
            else if (nv == 2) w = 1.0f - std::abs (2.0f * r - 1.0f);
            else { const float u = r * (float) nv * 0.5f; w = u < 1.0f ? 1.0f - std::abs (2.0f * u - 1.0f) : 0.0f; }
            const float d = d0 + span * (up ? 1.0f - r : r);
            y += w * line.tapLinear (d * k);
        }
        phase += rate / fs;
        if (phase >= 1.0) phase -= 1.0;
        return y * g;
    }
private:
    DelayLine line;
    double phase = 0.0, rate = 0.0, fs = unit::rate;
    float k = 1.0f, span = 0.0f, d0 = 3.0f, g = 1.0f, ph[5] { 0.0f, 0.5f, 0, 0, 0 };
    int nv = 2;
    bool up = false;
};

static const float twoTaps[2] = { 0.0f, 0.5f };

// ====================================================================== PITCH CHANGE A / D
// A: two taps, unity. D (variant 1): the ROM mode of PITCH D is an incomplete model (irregular
// taps, strong window sidebands, see the firmware notes s7); the built-in engine uses the shifter
// of A at -2 dB (level of the ROM mode). F.B GAIN feeds the output back to the input.
class PitchA : public Algorithm
{
public:
    void allocate (double maxRate) override { sh.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; sh.setRate (sr); }
    void reset() override { sh.reset(); last = 0.0f; midiPitch = 0; midiActive = false; }
    void syncLfo (const double* ph) override { sh.setPhase (ph[2]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const int key = baseKeyNote (iparam (c, pa_key));
        if (c.noteOn >= 0 && key >= 0) { midiPitch = juce::jlimit (-12, 12, c.noteOn - key); midiActive = true; }
        const float semis = midiActive ? (float) midiPitch : c.p[pa_pitch];
        sh.setVoices (2, twoTaps, c.variant == 1 ? 0.794f : 1.0f);
        sh.setPitch (pitchRatio (semis, c.p[pa_fine]), c.p[pa_delay]);
        const float fb = (float) ((iparam (c, pa_fb) * 0x28F3) >> 8) / 4096.0f;
        const float full = 4.0f * c.level;
        for (int i = 0; i < n; ++i)
        {
            sh.push (juce::jlimit (-full, full, in[i] + fb * last));
            last = sh.read();
            L[i] = R[i] = last;
        }
    }
private:
    Shifter sh;
    float last = 0.0f;
    int midiPitch = 0;
    bool midiActive = false;
};

// ====================================================================== PITCH CHANGE B (2 voices, centre)
// both voices on both outputs, each at -3 dB (ROM mode)
class PitchB : public Algorithm
{
public:
    void allocate (double maxRate) override { a.allocate (maxRate); b.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; a.setRate (sr); b.setRate (sr); }
    void reset() override { a.reset(); b.reset(); }
    void syncLfo (const double* ph) override { a.setPhase (ph[2]); b.setPhase (ph[8]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        a.setVoices (2, twoTaps, 0.7071f); b.setVoices (2, twoTaps, 0.7071f);
        a.setPitch (pitchRatio (c.p[pb_1pitch], c.p[pb_1fine]), c.p[pb_1delay]);
        b.setPitch (pitchRatio (c.p[pb_2pitch], c.p[pb_2fine]), c.p[pb_2delay]);
        for (int i = 0; i < n; ++i)
        {
            a.push (in[i]); b.push (in[i]);
            L[i] = R[i] = a.read() + b.read();
        }
    }
private:
    Shifter a, b;
};

// ====================================================================== PITCH CHANGE C (L / R)
class PitchC : public Algorithm
{
public:
    void allocate (double maxRate) override { a.allocate (maxRate); b.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; a.setRate (sr); b.setRate (sr); }
    void reset() override { a.reset(); b.reset(); }
    void syncLfo (const double* ph) override { a.setPhase (ph[2]); b.setPhase (ph[8]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        a.setVoices (2, twoTaps, 1.0f); b.setVoices (2, twoTaps, 1.0f);
        a.setPitch (pitchRatio (c.p[pc_lpitch], c.p[pc_lfine]), c.p[pc_ldelay]);
        b.setPitch (pitchRatio (c.p[pc_rpitch], c.p[pc_rfine]), c.p[pc_rdelay]);
        for (int i = 0; i < n; ++i)
        {
            a.push (in[i]); b.push (in[i]);
            L[i] = a.read();
            R[i] = b.read();
        }
    }
private:
    Shifter a, b;
};

// ====================================================================== FREEZE A / B
// 500 ms sampler with a continuous pre-roll buffer
class Freeze : public Algorithm
{
public:
    explicit Freeze (bool modeB) : isB (modeB) {}
    void allocate (double maxRate) override
    {
        cap = (int) msToSamples (500.0f, maxRate) + 4;
        sample.assign ((size_t) cap, 0.0f);
        pre.allocate (cap);
    }
    void setRate (double sr) override { fs = sr; det.setRate (sr); }
    void reset() override
    {
        std::fill (sample.begin(), sample.end(), 0.0f);
        pre.clear(); det.reset();
        state = Idle; recPos = 0; playPos = 0.0f; length = 0; waitRec = -1; overdub = false; midiPitch = 0;
    }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const int mode = iparam (c, isB ? fb_mode : fa_mode);            // 0 MANUAL, 1 AUTO
        const float tdly = c.p[isB ? fb_tdly : fa_tdly];
        const int full = juce::jmin (cap - 1, (int) msToSamples (500.0f, fs));
        const float autoThr = triggerThreshold (50.0f) * c.level;

        auto startRecord = [&] (bool dub)
        {
            overdub = dub;
            if (tdly < 0.0f)
            {
                // copy the pre-roll: the recording starts |TRG DLY| before the trigger
                const int back = juce::jmin (full, (int) msToSamples (-tdly, fs));
                for (int k = 0; k < back; ++k)
                {
                    const float x = pre.tapInt (back - 1 - k);
                    sample[(size_t) k] = dub ? sample[(size_t) k] + x : x;
                }
                recPos = back;
                state = Recording;
                waitRec = -1;
            }
            else
            {
                recPos = 0;
                waitRec = (int) msToSamples (tdly, fs);
                state = Waiting;
            }
        };

        if (c.actions & actRecord || (c.trigger && mode == 0)) startRecord (false);
        if (c.trigger && mode == 1) state = Armed;
        if ((c.actions & actOverdub) && length > 0) startRecord (true);
        bool playReq = (c.actions & actPlay) != 0;
        if (c.noteOn >= 0)
        {
            const int key = isB ? baseKeyNote (iparam (c, fb_key)) : -1;
            if (key >= 0) midiPitch = juce::jlimit (-24, 24, c.noteOn - key);
            playReq = true;
        }

        float ratio = 1.0f;
        if (isB) ratio = pitchRatio (c.p[fb_pitch] + (float) midiPitch, c.p[fb_fine]);
        const bool inputTrig = ! isB && iparam (c, fa_itrg) == 1;
        const float startS = isB ? 0.0f : msToSamples (c.p[fa_start], fs);
        const float endS = isB ? (float) length : juce::jmin ((float) length, msToSamples (c.p[fa_end], fs));

        for (int i = 0; i < n; ++i)
        {
            const float x = in[i];
            pre.push (x);
            const bool hit = det.process (x, autoThr, 50.0f);

            if (state == Armed && hit) startRecord (false);
            if (state == Waiting && waitRec-- <= 0) state = Recording;
            if (state == Recording)
            {
                sample[(size_t) recPos] = overdub ? sample[(size_t) recPos] + x : x;
                if (++recPos >= full) { length = full; state = Ready; }
            }
            if ((playReq || (inputTrig && hit)) && length > 0 && state != Recording)
            {
                playPos = startS;
                state = Playing;
                playReq = false;
            }
            float y = 0.0f;
            if (state == Playing)
            {
                const int ip = (int) playPos;
                const float f = playPos - (float) ip;
                if (ip + 1 < length) y = sample[(size_t) ip] + f * (sample[(size_t) ip + 1] - sample[(size_t) ip]);
                playPos += ratio;
                if (playPos >= endS - 1.0f) state = Ready;
            }
            L[i] = R[i] = y;
        }
    }
private:
    enum State { Idle, Armed, Waiting, Recording, Ready, Playing };
    bool isB;
    std::vector<float> sample;
    DelayLine pre;
    TriggerDetector det;
    State state = Idle;
    int cap = 0, recPos = 0, length = 0, waitRec = -1, midiPitch = 0;
    float playPos = 0.0f;
    bool overdub = false;
};

// ====================================================================== AUTO PAN
inline void panGains (float pos, float& gl, float& gr)   // pos -1 (L) .. +1 (R), equal power
{
    const float a = (juce::jlimit (-1.0f, 1.0f, pos) + 1.0f) * 0.25f * pi;
    gl = std::cos (a) * 1.41421356f;
    gr = std::sin (a) * 1.41421356f;
}

// v0.8, as the ROM mode: L and R are the input (4.1 ms late) with a sine AM each, the R one at a
// phase set by DIRECTION (L->R 303.75, R->L 56.25, L<->R 180 deg); gain swing DEPTH * 162 / 256
// steps of 1/64 around 127/128.
class AutoPan : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); }
    void reset() override { core.reset(); }
    void syncLfo (const double* ph) override { core.setPhase (ph[8], 0.0); }   // pan oscillator: ch8
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        ModCore::Patch p;
        const float am = 2.0f * (float) ((iparam (c, pn_depth) * 0xA2) >> 8) / 128.0f;
        static const float dirPh[3] = { 54.0f, 10.0f, 32.0f };
        p.voices = 2;
        p.fastHz = unit::fastHz (c.p[pn_speed]);
        p.inGain = 1.0f;
        for (int v = 0; v < 2; ++v)
        {
            auto& x = p.v[v];
            x.right = v == 1;
            x.centre = 131.0f;
            x.am = am;
            x.amPh = v == 0 ? 0.0f : dirPh[juce::jlimit (0, 2, iparam (c, pn_dir))] / 64.0f;
        }
        p.v[0].mixL = 1.0f;
        p.v[1].mixR = 1.0f;
        core.process (p, in, L, R, n, 4.0f * c.level);
    }
private:
    ModCore core;
};

// ====================================================================== TRIGGERED PAN
// As the ROM mode: at a trigger the start side rises in ATTACK and fades out in PANNING, the end
// side rises in ATTACK + PANNING (nearest step of the time table) and fades out in RELEASE
// (one-shot envelopes). L/R BALANCE sets the levels: L = BAL * 2, R = (100 - BAL) * 2 (max
// 100 %). L->R starts on L; R->L and L<->R start on R.
class TrigPan : public Algorithm
{
public:
    void allocate (double maxRate) override { look.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; trg.setRate (sr); look.setRate (sr); es.fs = ee.fs = sr; }
    int lookaheadMs() const override { return Lookahead::ms; }
    void reset() override { trg.reset(); look.reset(); es.reset(); ee.reset(); pend.reset(); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const float thr = unitThreshold (c.p[tp_tlev], c.level);
        const bool midi = iparam (c, tp_midi) == 1;
        bool ext = c.trigger || (midi && c.noteOn >= 0);
        const bool startL = iparam (c, tp_dir) == 0;
        const float bal = c.p[tp_bal];
        const float lvlL = (float) juce::jmin (127, (int) std::floor (bal * 127.0f / 50.0f)) / 127.0f;
        const float lvlR = (float) juce::jmin (127, (int) std::floor ((100.0f - bal) * 127.0f / 50.0f)) / 127.0f;
        // the end side rises in ATTACK + PANNING (nearest panel time, as the firmware sets it)
        const float endAttack = valueTable (tp_atk)[(size_t) juce::jmax (0, tableIndex (tp_atk, c.p[tp_atk] + c.p[tp_pan]))];
        for (int i = 0; i < n; ++i)
        {
            const float x = look.push (in[i]);
            if (trg.process (in[i], thr, c.p[tp_tmsk])) pend.push (look.inputWait (c.p[tp_tdly] - unitEarlyMs, fs));
            if (ext) { pend.push (look.externalWait (c.p[tp_tdly], fs)); ext = false; }
            if (pend.tick())
            {
                es.attack (startL ? lvlL : lvlR, c.p[tp_atk], false, c.p[tp_pan]);
                ee.attack (startL ? lvlR : lvlL, endAttack, false, c.p[tp_rel]);
            }
            const float gs = (127.0f / 128.0f) * es.next(), ge = (127.0f / 128.0f) * ee.next();
            L[i] = x * (startL ? gs : ge);
            R[i] = x * (startL ? ge : gs);
        }
    }
private:
    UnitTrigger trg;
    Lookahead look;
    LinEnv es, ee;
    TrigQueue pend;
};

// ====================================================================== DELAY VIBRATO
// As the ROM mode: one voice around 9.2 ms modulated by the LFO (depth DEPTH * 246 / 256
// samples); a trigger (input above TRG LEVEL, retriggering while it stays above, or a MIDI note
// with MIDI TRG ON) stops the vibrato in 32 ms; VIB DLY after the last trigger it rises again in
// VIB RISE. After a program recall the vibrato is there at once (ROM mode).
class Vibrato : public Algorithm
{
public:
    void allocate (double maxRate) override { core.allocate (maxRate); }
    void setRate (double sr) override { fs = sr; core.setRate (sr); trg.setRate (sr); env.fs = sr; }
    void reset() override { core.reset(); trg.reset(); env.reset(); started = false; untilOn = -1; }
    void syncLfo (const double* ph) override { core.setPhase (ph[2], ph[3]); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const bool midi = iparam (c, vb_midi) == 1;
        const float thr = unitThreshold (c.p[vb_tlev], c.level);
        if (! started) { env.attack (1.0f, 0.0f, true, 32.0f); started = true; }   // full at once, as the ROM mode after a recall
        bool ext = c.trigger || (midi && c.noteOn >= 0);
        const float depth = (float) ((iparam (c, vb_depth) * 0xF6) >> 8);
        ModCore::Patch p;
        p.voices = 1;
        p.fastHz = unit::fastHz (c.p[vb_freq]);
        p.inGain = 1.0f;
        p.v[0].mixL = p.v[0].mixR = 1.0f;
        p.v[0].centre = 131.0f + vibBase;      // the vibrato tap sits 5 ms further (ROM mode)
        p.v[0].lo = 3.0f + vibBase;
        for (int i = 0; i < n; ++i)
        {
            if (trg.process (in[i], thr, 4.0f) || ext)
            {
                ext = false;
                env.release (32.0f);
                untilOn = (long long) (c.p[vb_dly] * 0.001 * fs);
            }
            if (untilOn >= 0 && untilOn-- == 0) env.attack (1.0f, c.p[vb_rise], true, 32.0f);
            p.v[0].fast = depth * env.next();
            core.process (p, in + i, L + i, R + i, 1, 4.0f * c.level);
        }
    }
private:
    ModCore core;
    UnitTrigger trg;
    LinEnv env;
    bool started = false;
    long long untilOn = -1;
    static constexpr float vibBase = 156.0f;
};

// ====================================================================== PARAMETRIC EQ
// v0.7, from the coefficients computed by the firmware: HPF and LPF of first order (bilinear,
// -3 dB at the set frequency), MID and HI peaking filters with the displayed Q kept by the poles
// (boost) or by the zeros (cut), w0 = 2 pi f / fs; then the DELAY.
class Peq : public Algorithm
{
public:
    void allocate (double maxRate) override { line.allocate ((int) msToSamples (510.0f, maxRate)); }
    void reset() override { line.clear(); hp.reset(); mid.reset(); hi.reset(); lp.reset(); sm.reset(); }
    void process (const float* in, float* L, float* R, int n, const Ctx& c) override
    {
        const float hpfHz = listFrequency (List::Hpf, iparam (c, eq_hpf));
        const float lpfHz = listFrequency (List::PeqLpf, iparam (c, eq_lpf));
        if (hpfHz > 0.0f) hp.setHighPass (hpfHz, fs); else hp.bypass();
        if (lpfHz > 0.0f) lp.setLowPass (lpfHz, fs); else lp.bypass();
        mid.set (Biquad::PeakCq, listFrequency (List::EqMid, iparam (c, eq_mfrq)), c.p[eq_mq], c.p[eq_mgain], fs);
        hi.set (Biquad::PeakCq, listFrequency (List::EqHi, iparam (c, eq_hfrq)), c.p[eq_hq], c.p[eq_hgain], fs);
        sm.setTime (80.0f, fs);
        const float full = 4.0f * c.level;
        const float d = std::abs (fs - 31250.0) < 1.0 ? std::floor (c.p[eq_delay] * 31.25f + 1.0e-3f)
                                                       : msToSamples (c.p[eq_delay], fs);
        for (int i = 0; i < n; ++i)
        {
            const float x = lp.process (hi.process (mid.process (hp.process (in[i]))));
            line.push (juce::jlimit (-full, full, x));
            L[i] = R[i] = line.tap (juce::jmax (1.0f, sm.next (d)));
        }
    }
private:
    DelayLine line;
    FirstOrder hp, lp;
    Biquad mid, hi;
    Smooth sm;
};
} // namespace

std::unique_ptr<Algorithm> createAlgorithm (Algo a)
{
    switch (a)
    {
        case Algo::Rev:       return std::make_unique<Rev>();
        case Algo::Er:        return std::make_unique<EarlyRef>();
        case Algo::Delay:     return std::make_unique<DualDelay> (false);
        case Algo::Echo:      return std::make_unique<DualDelay> (true);
        case Algo::Flange:    return std::make_unique<Flange>();
        case Algo::Chorus:    return std::make_unique<Chorus>();
        case Algo::Phasing:   return std::make_unique<Phasing>();
        case Algo::Tremolo:   return std::make_unique<Tremolo>();
        case Algo::Symphonic: return std::make_unique<Symphonic>();
        case Algo::Gate:      return std::make_unique<Gate>();
        case Algo::Comp:      return std::make_unique<Comp>();
        case Algo::RevGate:   return std::make_unique<RevGate>();
        case Algo::PitchA:    return std::make_unique<PitchA>();
        case Algo::PitchB:    return std::make_unique<PitchB>();
        case Algo::PitchC:    return std::make_unique<PitchC>();
        case Algo::FreezeA:   return std::make_unique<Freeze> (false);
        case Algo::FreezeB:   return std::make_unique<Freeze> (true);
        case Algo::AutoPan:   return std::make_unique<AutoPan>();
        case Algo::TrigPan:   return std::make_unique<TrigPan>();
        case Algo::Vibrato:   return std::make_unique<Vibrato>();
        case Algo::Peq:       return std::make_unique<Peq>();
        case Algo::Count:     break;
    }
    return nullptr;
}
}
