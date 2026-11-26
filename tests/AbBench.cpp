// A/B bench (v0.7): the built-in engine (B) against the ROM mode (A) running the user's
// firmware. Both run at 31.25 kHz on the same test signals (impulse, white noise, stepped
// sine sweep, noise burst) with the same program parameters; metrics: level, response in
// 1/3-octave bands, RT60 (T20) broadband and per octave, early reflections, delay taps,
// gate time. No firmware data is stored here: the ROM is read from the user's file at run
// time, as in the plugin.
#include "AbBench.h"
#include "Algorithms.h"
#include "Spx90.h"
#include <juce_dsp/juce_dsp.h>
#include <cstdio>
#include <map>
#include <cstdarg>
#include <functional>

namespace ab
{
using namespace mfx;
constexpr double fs = 31250.0;
using Sig = std::vector<float>;

// ------------------------------------------------------------------ parameters
// plugin value -> word of the memory record of the firmware (v0.9: shared with the plugin)
static int romWord (int pid, float v) { return romWordOf (pid, v); }

struct Setting { int pid; float value; };

static float choiceValue (int pid, const char* text)
{
    return (float) juce::jmax (0, choiceIndex (paramDef (pid).list, text));
}

// all program parameters: factory values with the overrides applied
static std::vector<std::pair<int, float>> programValues (int prog, const std::vector<Setting>& set)
{
    auto v = programDef (prog).values;
    for (const auto& s : set)
        for (auto& p : v)
            if (p.first == s.pid) p.second = s.value;
    return v;
}

// ------------------------------------------------------------------ ROM side (A)
class RomSide
{
public:
    bool open (const juce::File& f)
    {
        juce::MemoryBlock mb;
        if (! f.loadFileAsData (mb) || mb.getSize() != 32768) return false;
        rom.assign ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize());
        if (! m.loadRom (rom)) return false;
        // power-on with MEMORY INITIALIZE held, then wait for the first program page
        m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF);
        for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
        m.runCpu (31250);
        m.setTriggerThreshold (1.0 / 4096.0);
        return true;
    }

    // recall of a factory program with edited words (user memory 31-60 used as carrier)
    void recall (int prog, const std::vector<std::pair<int, float>>& values)
    {
        uint8_t* r = m.ram();
        const int n = 30 + prog, base = 0x5400 + (n - 31) * 0x28;
        for (int i = 0; i < 0x28; ++i) r[base + i] = rom[(size_t) (0x1200 + (prog - 1) * 0x28 + i)];
        const auto& def = programDef (prog);
        auto put = [&] (int idx, int val)
        {
            r[base + 0x10 + 2 * idx] = (uint8_t) ((val >> 8) & 0xFF);
            r[base + 0x11 + 2 * idx] = (uint8_t) (val & 0xFF);
        };
        put (0, 100);   // BALANCE 100 %: wet only, as the B side
        put (1, 100);   // OUT LVL
        int idx = 2;
        for (const auto& pg : def.pages)
        {
            if (pg.pid >= ACT_RECORD) { ++idx; continue; }   // v0.9: action pages own a word too
            for (const auto& v : values)
                if (v.first == pg.pid) put (idx, romWord (pg.pid, v.second));
            ++idx;
        }
        int sum = 0;
        for (int i = 0x10; i < 0x27; ++i) sum += r[base + i];
        r[base + 0x27] = (uint8_t) ~sum;
        r[0x5007] = (uint8_t) n;
        m.callRoutine (0xCBAC);
        m.callRoutine (0xC4B8);
        m.runCpu (6000);
        double l, rr;
        for (int i = 0; i < 4000; ++i) m.process (0.0, l, rr);
        m.dsp().clearMemory();
        for (int i = 0; i < 200; ++i) m.process (0.0, l, rr);
        m.mod().resetPhase();    // v0.8: LFOs from phase 0, as the built-in engine after reset
    }

    void run (const Sig& in, Sig& L, Sig& R)
    {
        L.resize (in.size()); R.resize (in.size());
        for (size_t i = 0; i < in.size(); ++i)
        {
            double l, r;
            m.process (in[i], l, r);
            L[i] = (float) l; R[i] = (float) r;
        }
    }

private:
    spx90::Spx90 m;
    std::vector<uint8_t> rom;
};

// ------------------------------------------------------------------ built-in side (B)
class BuiltinSide
{
public:
    void prepare (int prog, const std::vector<std::pair<int, float>>& values)
    {
        const auto& def = programDef (prog);
        algo = createAlgorithm (def.algo);
        algo->allocate (fs);
        algo->setRate (fs);
        algo->reset();
        for (int i = 0; i < NUM_ALGO_PARAMS; ++i) p[(size_t) i] = paramDef (i).def;
        for (const auto& v : values) p[(size_t) v.first] = v.second;
        variant = def.variant;
        makeup = juce::Decibels::decibelsToGain (def.makeupDb);
    }
    void run (const Sig& in, Sig& L, Sig& R)
    {
        L.assign (in.size(), 0.0f); R.assign (in.size(), 0.0f);
        Ctx c;
        c.p = p.data();
        c.variant = variant;
        c.level = 0.25f;   // VINTAGE headroom: internal signal = host * 0.25
        const int block = 256;
        for (size_t pos = 0; pos < in.size(); pos += block)
        {
            const int n = (int) juce::jmin ((size_t) block, in.size() - pos);
            algo->process (in.data() + pos, L.data() + pos, R.data() + pos, n, c);
        }
        for (size_t i = 0; i < in.size(); ++i) { L[i] *= makeup; R[i] *= makeup; }
    }
private:
    std::unique_ptr<Algorithm> algo;
    std::array<float, NUM_ALGO_PARAMS> p {};
    int variant = 0;
    float makeup = 1.0f;
};

// ------------------------------------------------------------------ signals
static Sig impulse (int len, float a = 0.25f) { Sig s ((size_t) len, 0.0f); s[0] = a; return s; }

static Sig noise (int len, float rms, int seed = 7)
{
    juce::Random r (seed);
    Sig s ((size_t) len);
    const float a = rms * std::sqrt (3.0f);
    for (auto& x : s) x = a * (r.nextFloat() * 2.0f - 1.0f);
    return s;
}

// ------------------------------------------------------------------ analysis
static double rms (const Sig& s, size_t from, size_t to)
{
    double e = 0;
    to = juce::jmin (to, s.size());
    for (size_t i = from; i < to; ++i) e += (double) s[i] * s[i];
    return std::sqrt (e / (double) juce::jmax ((size_t) 1, to - from));
}

static double db (double x) { return 20.0 * std::log10 (juce::jmax (1.0e-12, x)); }

// magnitude spectrum (power) of a signal, zero padded to 2^order
static std::vector<double> powerSpectrum (const Sig& s, int order)
{
    const int n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) 2 * n, 0.0f);
    for (int i = 0; i < n && i < (int) s.size(); ++i) buf[(size_t) i] = s[(size_t) i];
    fft.performFrequencyOnlyForwardTransform (buf.data(), true);
    std::vector<double> p ((size_t) n / 2 + 1);
    for (size_t k = 0; k < p.size(); ++k) p[k] = (double) buf[k] * buf[k];
    return p;
}

static const double thirdOct[] = { 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600,
                                   2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500 };
constexpr int numThird = (int) (sizeof (thirdOct) / sizeof (thirdOct[0]));

// band levels in dB of an impulse response (energy in each 1/3 octave)
static std::array<double, numThird> bandLevels (const Sig& ir, double inAmp)
{
    int order = 10;
    while ((1 << order) < (int) ir.size() && order < 19) ++order;
    const auto p = powerSpectrum (ir, order);
    const double df = fs / (double) (1 << order);
    std::array<double, numThird> r {};
    for (int b = 0; b < numThird; ++b)
    {
        const double lo = thirdOct[b] / std::pow (2.0, 1.0 / 6.0), hi = thirdOct[b] * std::pow (2.0, 1.0 / 6.0);
        double e = 0; int cnt = 0;
        for (size_t k = 0; k < p.size(); ++k)
        {
            const double f = (double) k * df;
            if (f >= lo && f < hi) { e += p[k]; ++cnt; }
        }
        r[(size_t) b] = 10.0 * std::log10 (juce::jmax (1.0e-30, e / juce::jmax (1, cnt))) - db (inAmp);
    }
    return r;
}

// band-limited copy of a signal (brick wall in the frequency domain), for RT60 per octave
static Sig bandPass (const Sig& s, double lo, double hi)
{
    int order = 10;
    while ((1 << order) < (int) s.size()) ++order;
    const int n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<juce::dsp::Complex<float>> a ((size_t) n), b ((size_t) n);
    for (int i = 0; i < n; ++i) a[(size_t) i] = { i < (int) s.size() ? s[(size_t) i] : 0.0f, 0.0f };
    fft.perform (a.data(), b.data(), false);
    for (int k = 0; k < n; ++k)
    {
        const double f = (double) juce::jmin (k, n - k) * fs / n;
        if (f < lo || f >= hi) b[(size_t) k] = { 0.0f, 0.0f };
    }
    fft.perform (b.data(), a.data(), true);
    Sig r (s.size());
    for (size_t i = 0; i < s.size(); ++i) r[i] = a[i].real();
    return r;
}

// T20 (fit of the Schroeder decay between -5 and -25 dB), in seconds (0 = not measurable)
static double rt60 (const Sig& l, const Sig& r)
{
    std::vector<double> edc (l.size());
    double tot = 0;
    for (size_t i = l.size(); i-- > 0;) { tot += (double) l[i] * l[i] + (double) r[i] * r[i]; edc[i] = tot; }
    if (tot <= 0) return 0;
    double sx = 0, sy = 0, sxx = 0, sxy = 0; int n = 0;
    bool started = false;
    for (size_t i = 0; i < edc.size(); ++i)
    {
        const double d = 10.0 * std::log10 (edc[i] / edc[0] + 1e-30);
        if (d <= -5.0) started = true;
        if (d < -25.0) break;
        if (! started) continue;
        const double t = (double) i / fs;
        sx += t; sy += d; sxx += t * t; sxy += t * d; ++n;
    }
    if (n < 10) return 0;
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    return slope < 0 ? -60.0 / slope : 0;
}

struct Peak { double ms, dbRel; int sign; };

// first local maxima of |x| above 'floorDb' relative to the strongest one
static std::vector<Peak> peaks (const Sig& s, double floorDb, int maxCount, double fromMs = 0, double toMs = 1e9)
{
    double mx = 0;
    for (auto x : s) mx = juce::jmax (mx, (double) std::abs (x));
    std::vector<Peak> r;
    if (mx <= 0) return r;
    const double thr = mx * std::pow (10.0, floorDb / 20.0);
    for (size_t i = 1; i + 1 < s.size() && (int) r.size() < maxCount; ++i)
    {
        const double ms = 1000.0 * (double) i / fs;
        if (ms < fromMs || ms > toMs) continue;
        const double a = std::abs (s[i]);
        if (a >= thr && a > std::abs (s[i - 1]) && a >= std::abs (s[i + 1]))
            r.push_back ({ ms, db (a / mx), s[i] < 0 ? -1 : 1 });
    }
    return r;
}

static double firstArrivalMs (const Sig& l, const Sig& r, double relDb = -20.0)
{
    double mx = 0;
    for (size_t i = 0; i < l.size(); ++i) mx = juce::jmax (mx, (double) juce::jmax (std::abs (l[i]), std::abs (r[i])));
    const double thr = mx * std::pow (10.0, relDb / 20.0);
    for (size_t i = 0; i < l.size(); ++i)
        if (std::abs (l[i]) >= thr || std::abs (r[i]) >= thr) return 1000.0 * (double) i / fs;
    return 0;
}

// centre time (ms) of the energy of a response
static double centreTimeMs (const Sig& l, const Sig& r)
{
    double e = 0, et = 0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double p = (double) l[i] * l[i] + (double) r[i] * r[i];
        e += p; et += p * (double) i;
    }
    return e > 0 ? 1000.0 * et / e / fs : 0;
}

// stepped sine sweep: gain in dB at each frequency (left output)
static std::vector<double> sweepGains (const std::vector<double>& freqs, const std::function<void (const Sig&, Sig&, Sig&)>& dut)
{
    std::vector<double> g;
    const int len = 4096, skip = 1024;
    for (double f : freqs)
    {
        Sig x ((size_t) len);
        for (int i = 0; i < len; ++i) x[(size_t) i] = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * f * i / fs);
        Sig L, R;
        dut (x, L, R);
        double re = 0, im = 0;
        const int n = len - skip;
        // whole number of cycles as close as possible
        for (int i = skip; i < len; ++i)
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * f * i / fs;
            const double h = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (i - skip) / (n - 1));
            re += h * L[(size_t) i] * std::cos (w); im += h * L[(size_t) i] * std::sin (w);
        }
        const double amp = 2.0 * std::sqrt (re * re + im * im) / (0.5 * n);
        g.push_back (db (amp / 0.1));
    }
    return g;
}

// time (ms) from the end of a burst until the smoothed output falls 'dropDb' below its level
// during the burst
static double gateTimeMs (const Sig& l, const Sig& r, int burstEnd, double dropDb)
{
    const int win = 160;   // 5 ms
    double ref = 0;
    for (int i = juce::jmax (0, burstEnd - 1600); i < burstEnd; ++i) ref = juce::jmax (ref, (double) l[(size_t) i] * l[(size_t) i] + (double) r[(size_t) i] * r[(size_t) i]);
    double acc = 0;
    std::vector<double> e (l.size());
    for (size_t i = 0; i < l.size(); ++i)
    {
        acc += (double) l[i] * l[i] + (double) r[i] * r[i];
        if (i >= (size_t) win) acc -= (double) l[i - win] * l[i - win] + (double) r[i - win] * r[i - win];
        e[i] = acc / win;
    }
    double peak = 0;
    for (int i = juce::jmax (0, burstEnd - 1600); i < burstEnd; ++i) peak = juce::jmax (peak, e[(size_t) i]);
    const double thr = peak * std::pow (10.0, -dropDb / 10.0);
    for (size_t i = (size_t) burstEnd; i < e.size(); ++i)
        if (e[i] < thr)
        {
            bool stays = true;
            for (size_t k = i; k < juce::jmin (e.size(), i + 3200); ++k) if (e[k] >= thr) { stays = false; break; }
            if (stays) return 1000.0 * (double) (i - (size_t) burstEnd) / fs;
        }
    return 1000.0 * (double) (e.size() - (size_t) burstEnd) / fs;
}

// ------------------------------------------------------------------ v0.8: modulation analysis
struct Tone { double f = 0, amp = 0, phase = 0; };

// sinusoid of a uniformly sampled series at frequency f (Hann window): amplitude and phase
static Tone toneAt (const std::vector<double>& y, double rate, double f)
{
    const size_t n = y.size();
    Tone t; t.f = f;
    if (n < 8) return t;
    double mean = 0; for (auto v : y) mean += v; mean /= (double) n;
    const double dw = 2.0 * juce::MathConstants<double>::pi * f / rate, c = std::cos (dw), s = std::sin (dw);
    double re = 0, im = 0, cr = 1, ci = 0, ws = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (double) i / (double) (n - 1));
        const double v = (y[i] - mean) * w;
        ws += w; re += v * cr; im -= v * ci;
        const double nr = cr * c - ci * s; ci = cr * s + ci * c; cr = nr;
    }
    t.amp = 2.0 * std::sqrt (re * re + im * im) / ws;
    t.phase = std::atan2 (im, re);
    return t;
}

// strongest sinusoid between fLo and fHi (log grid, 0.2 %), optionally outside [xLo, xHi]
static Tone strongestTone (const std::vector<double>& y, double rate, double fLo, double fHi, double xLo = 0, double xHi = 0)
{
    Tone best;
    for (double f = fLo; f <= fHi; f *= 1.002)
    {
        if (f > xLo && f < xHi) continue;
        const auto t = toneAt (y, rate, f);
        if (t.amp > best.amp) best = t;
    }
    return best;
}

static double wrapDeg (double d) { while (d > 180.0) d -= 360.0; while (d <= -180.0) d += 360.0; return d; }

// one voice of a modulated program, tracked with an impulse train
struct Voice
{
    double centreMs = 0, depthMs = 0, freq = 0, phase = 0;   // delay: mean, sinusoid (main LFO)
    double depth2Ms = 0, freq2 = 0;                          // second component (slow LFO)
    double ampDb = 0, am = 0, amFreq = 0, amPhase = 0;       // gain: mean, relative AM
    std::vector<double> d, g;                                // trajectories
    std::vector<double> depthCurve;                          // (max - min) / 2 of d per 0.25 s, ms
};

// impulses every 'spacing' samples; in each window the n strongest arrivals (centroid of the
// interpolated impulse over +-3 samples, gain = sum) sorted by time. n = 0: the median count
// of arrivals above the floor is used and returned. 'bad' = windows with fewer arrivals.
static std::vector<Voice> trackVoices (const Sig& out, int spacing, int windows, int& n, int& bad, double inAmp)
{
    const double thr = inAmp * 0.02;
    std::vector<std::vector<std::pair<double, double>>> win ((size_t) windows);
    std::vector<int> counts;
    for (int k = 0; k < windows; ++k)
    {
        const int a = k * spacing, b = juce::jmin ((int) out.size() - 1, a + spacing);
        std::vector<std::pair<double, double>> pk;   // (pos, gain)
        int last = -100;
        for (int i = a + 1; i < b - 1; ++i)
        {
            const double v = std::abs (out[(size_t) i]);
            if (v < thr || v < std::abs (out[(size_t) i - 1]) || v < std::abs (out[(size_t) i + 1])) continue;
            if (i - last <= 4)
            {
                if (v > std::abs (out[(size_t) last])) { pk.pop_back(); }
                else continue;
            }
            double g = 0, m = 0;
            for (int j = juce::jmax (a, i - 3); j <= juce::jmin (b - 1, i + 3); ++j) { g += out[(size_t) j]; m += (double) j * out[(size_t) j]; }
            const double pos = std::abs (g) > 1e-9 ? m / g : (double) i;
            pk.push_back ({ pos - a, g });
            last = i;
        }
        counts.push_back ((int) pk.size());
        win[(size_t) k] = pk;
    }
    if (n <= 0)
    {
        auto c = counts; std::sort (c.begin(), c.end());
        n = c.empty() ? 0 : c[c.size() / 2];
    }
    std::vector<Voice> v ((size_t) n);
    bad = 0;
    for (int k = 0; k < windows; ++k)
    {
        auto pk = win[(size_t) k];
        if ((int) pk.size() < n)
        {
            // keep the time base: the sample is filled in by interpolation below
            ++bad;
            if (std::getenv ("AB_BAD") && bad < 6)
            {
                std::printf ("bad window %d:", k);
                for (auto& q : pk) std::printf (" %.1f/%.3f", q.first, q.second);
                std::printf ("\n");
            }
            for (auto& x : v) { x.d.push_back (std::nan ("")); x.g.push_back (std::nan ("")); }
            continue;
        }
        std::sort (pk.begin(), pk.end(), [] (auto& x, auto& y) { return std::abs (x.second) > std::abs (y.second); });
        pk.resize ((size_t) n);
        std::sort (pk.begin(), pk.end());
        for (int j = 0; j < n; ++j)
        {
            v[(size_t) j].d.push_back (1000.0 * pk[(size_t) j].first / fs);
            v[(size_t) j].g.push_back (pk[(size_t) j].second / inAmp);
        }
    }
    const double rate = fs / spacing;
    auto fill = [] (std::vector<double>& y)
    {
        int last = -1;
        for (int i = 0; i < (int) y.size(); ++i)
        {
            if (std::isnan (y[(size_t) i])) continue;
            if (last < 0) for (int j = 0; j < i; ++j) y[(size_t) j] = y[(size_t) i];
            else for (int j = last + 1; j < i; ++j) y[(size_t) j] = y[(size_t) last] + (y[(size_t) i] - y[(size_t) last]) * (double) (j - last) / (double) (i - last);
            last = i;
        }
        if (last >= 0) for (int j = last + 1; j < (int) y.size(); ++j) y[(size_t) j] = y[(size_t) last];
    };
    for (auto& x : v)
    {
        fill (x.d); fill (x.g);
        const int cw = juce::jmax (4, (int) (0.25 * rate));
        for (size_t k = 0; k + (size_t) cw <= x.d.size(); k += (size_t) cw)
        {
            const auto mm = std::minmax_element (x.d.begin() + (long) k, x.d.begin() + (long) (k + (size_t) cw));
            x.depthCurve.push_back (0.5 * (*mm.second - *mm.first));
        }
        if (x.d.size() < 16 || bad * 2 > windows) continue;
        double s = 0; for (auto d : x.d) s += d; x.centreMs = s / (double) x.d.size();
        const auto t1 = strongestTone (x.d, rate, 0.05, rate * 0.4);
        x.depthMs = t1.amp; x.freq = t1.f; x.phase = t1.phase;
        const auto t2 = strongestTone (x.d, rate, 0.05, rate * 0.4, t1.f / 1.6, t1.f * 1.6);
        if (t2.amp > 0.15 * t1.amp && t2.amp > 0.005) { x.depth2Ms = t2.amp; x.freq2 = t2.f; }
        {
            // centre = mean with the fitted sinusoids removed (unbiased by partial LFO cycles)
            double r = 0;
            for (size_t i = 0; i < x.d.size(); ++i)
            {
                double y = x.d[i] - t1.amp * std::cos (2.0 * juce::MathConstants<double>::pi * t1.f * (double) i / rate + t1.phase);
                if (x.depth2Ms > 0) y -= t2.amp * std::cos (2.0 * juce::MathConstants<double>::pi * t2.f * (double) i / rate + t2.phase);
                r += y;
            }
            x.centreMs = r / (double) x.d.size();
        }
        double gs = 0; for (auto g : x.g) gs += std::abs (g);
        const double gm = gs / (double) x.g.size();
        x.ampDb = db (gm);
        std::vector<double> rel; for (auto g : x.g) rel.push_back (std::abs (g) / juce::jmax (1e-9, gm));
        const auto ta = strongestTone (rel, rate, 0.05, rate * 0.4);
        x.am = ta.amp; x.amFreq = ta.f; x.amPhase = ta.phase;
    }
    return v;
}

// phases of all voices at the frequency of the reference voice, relative to it (degrees)
static void relativePhases (std::vector<Voice>& l, std::vector<Voice>& r, double spacingRate)
{
    // reference: the voice with the largest delay modulation (phase) and the one with the
    // largest AM (AM phase), searched in L first
    // (first voice, L then R, within 80 % of the largest: ties resolve the same way on both sides)
    double md = 0, ma = 0;
    for (auto* vs : { &l, &r })
        for (auto& x : *vs)
            if (x.d.size() >= 16) { md = juce::jmax (md, x.depthMs); ma = juce::jmax (ma, x.am); }
    const Voice* rd = nullptr; const Voice* ra = nullptr;
    for (auto* vs : { &l, &r })
        for (auto& x : *vs)
        {
            if (x.d.size() < 16) continue;
            if (rd == nullptr && x.depthMs >= 0.8 * md) rd = &x;
            if (ra == nullptr && x.am >= 0.8 * ma) ra = &x;
        }
    if (rd == nullptr || ra == nullptr) return;
    const double f = rd->freq, fa = ra->amFreq;
    auto absg = [] (const Voice& x) { std::vector<double> a; for (auto g : x.g) a.push_back (std::abs (g)); return a; };
    const double p0 = toneAt (rd->d, spacingRate, f).phase, a0 = toneAt (absg (*ra), spacingRate, fa).phase;
    for (auto* vs : { &l, &r })
        for (auto& x : *vs)
            if (x.d.size() >= 16)
            {
                x.phase = wrapDeg ((toneAt (x.d, spacingRate, f).phase - p0) * 180.0 / juce::MathConstants<double>::pi);
                x.amPhase = wrapDeg ((toneAt (absg (x), spacingRate, fa).phase - a0) * 180.0 / juce::MathConstants<double>::pi);
            }
}

// output / input power in 1/3 octaves, Welch average (time-varying programs)
static std::array<double, numThird> transferBands (const Sig& x, const Sig& y)
{
    constexpr int order = 12, n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<double> px ((size_t) n / 2 + 1, 0.0), py ((size_t) n / 2 + 1, 0.0);
    std::vector<float> bx ((size_t) 2 * n), by ((size_t) 2 * n);
    for (size_t s = (size_t) fs / 2; s + n <= x.size(); s += n / 2)
    {
        std::fill (bx.begin(), bx.end(), 0.0f); std::fill (by.begin(), by.end(), 0.0f);
        for (int i = 0; i < n; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (n - 1));
            bx[(size_t) i] = x[s + (size_t) i] * w; by[(size_t) i] = y[s + (size_t) i] * w;
        }
        fft.performFrequencyOnlyForwardTransform (bx.data(), true);
        fft.performFrequencyOnlyForwardTransform (by.data(), true);
        for (size_t k = 0; k < px.size(); ++k) { px[k] += (double) bx[k] * bx[k]; py[k] += (double) by[k] * by[k]; }
    }
    std::array<double, numThird> r {};
    for (int b = 0; b < numThird; ++b)
    {
        const double lo = thirdOct[b] / std::pow (2.0, 1.0 / 6.0), hi = thirdOct[b] * std::pow (2.0, 1.0 / 6.0);
        double ex = 0, ey = 0;
        for (size_t k = 0; k < px.size(); ++k)
        {
            const double f = (double) k * fs / n;
            if (f >= lo && f < hi) { ex += px[k]; ey += py[k]; }
        }
        r[(size_t) b] = 10.0 * std::log10 ((ey + 1e-30) / (ex + 1e-30));
    }
    return r;
}

// sine input: envelope modulation (2 ms frames) and energy around the carrier in bands of
// distance (0-0.5, 0.5-3, 3-10, 10-30, 30-150 Hz), dB relative to the total within 150 Hz
struct SineStats { double envDepth = 0, envFreq = 0, levelDb = 0; bool clear = false; std::array<double, 5> side {}; };

static SineStats sineStats (const Sig& y, double f0, double inAmp)
{
    SineStats st;
    const int frame = 64, start = (int) fs;
    std::vector<double> e;
    for (int i = start; i + frame <= (int) y.size(); i += frame)
        e.push_back (db (rms (y, (size_t) i, (size_t) (i + frame)) * std::sqrt (2.0) / inAmp));
    if (e.size() < 32) return st;
    auto sorted = e; std::sort (sorted.begin(), sorted.end());
    st.envDepth = sorted[sorted.size() * 97 / 100] - sorted[sorted.size() * 3 / 100];
    st.levelDb = sorted[sorted.size() / 2];
    const auto t1 = strongestTone (e, fs / frame, 0.05, 40.0);
    const auto t2 = strongestTone (e, fs / frame, 0.05, 40.0, t1.f / 1.3, t1.f * 1.3);
    st.envFreq = t1.f;
    st.clear = t1.amp > 2.0 * t2.amp;    // one dominant rate: the frequency is comparable
    constexpr int order = 18, n = 1 << order;
    if ((int) y.size() < start + n) return st;
    juce::dsp::FFT fft (order);
    std::vector<float> b ((size_t) 2 * n, 0.0f);
    for (int i = 0; i < n; ++i)
        b[(size_t) i] = y[(size_t) (start + i)] * (0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (n - 1)));
    fft.performFrequencyOnlyForwardTransform (b.data(), true);
    static const double edges[6] = { 0.0, 0.5, 3.0, 10.0, 30.0, 150.0 };
    double band[5] = {}, tot = 0;
    for (int k = 1; k < n / 2; ++k)
    {
        const double df = std::abs ((double) k * fs / n - f0);
        if (df >= 150.0) continue;
        const double p = (double) b[(size_t) k] * b[(size_t) k];
        tot += p;
        for (int j = 0; j < 5; ++j) if (df >= edges[j] && df < edges[j + 1]) band[j] += p;
    }
    for (int j = 0; j < 5; ++j) st.side[(size_t) j] = 10.0 * std::log10 ((band[j] + 1e-30) / (tot + 1e-30));
    return st;
}

// pitch programs: spectral peaks of the output for a sine input (frequency, dB re input)
struct Peak2 { double f = 0, dbv = -200; };
static std::vector<Peak2> spectralPeaks (const Sig& y, double inAmp, int start, double floorDb)
{
    constexpr int order = 15, n = 1 << order;
    std::vector<Peak2> r;
    if ((int) y.size() < start + n) return r;
    juce::dsp::FFT fft (order);
    std::vector<float> b ((size_t) 2 * n, 0.0f);
    double ws = 0;
    for (int i = 0; i < n; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (n - 1));
        ws += w;
        b[(size_t) i] = y[(size_t) (start + i)] * w;
    }
    fft.performFrequencyOnlyForwardTransform (b.data(), true);
    std::vector<double> m ((size_t) n / 2);
    for (int k = 0; k < n / 2; ++k) m[(size_t) k] = 2.0 * b[(size_t) k] / ws / inAmp;
    double mx = 0; for (auto v : m) mx = juce::jmax (mx, v);
    for (int k = 2; k < n / 2 - 2; ++k)
    {
        if (m[(size_t) k] < m[(size_t) k - 1] || m[(size_t) k] < m[(size_t) k + 1] || m[(size_t) k] < m[(size_t) k - 2] || m[(size_t) k] < m[(size_t) k + 2]) continue;
        if (db (m[(size_t) k] / mx) < floorDb) continue;
        const double a = db (m[(size_t) k - 1]), bb = db (m[(size_t) k]), c = db (m[(size_t) k + 1]);
        const double den = a - 2 * bb + c, dk = std::abs (den) > 1e-9 ? 0.5 * (a - c) / den : 0.0;
        r.push_back ({ ((double) k + dk) * fs / n, bb - 0.25 * (a - c) * dk });
    }
    std::sort (r.begin(), r.end(), [] (const Peak2& x, const Peak2& y) { return x.dbv > y.dbv; });
    return r;
}

// triggered programs: gain curve of each output (1 ms frames) for a noise input with a loud burst,
// aligned with the audio by cross-correlation (the built-in engine runs with its lookahead)
struct GainCurve
{
    std::vector<double> g;        // linear gain per 1 ms frame, frame 0 = 0.3 s before the burst
    double rest = 0, peak = 0;    // gain before the burst, extreme after it
    double tPeak = 0;             // ms after the burst start
    double up50 = 0, up90 = 0, down50 = 0, down10 = 0;   // crossing times, ms after the burst start
    int lag = 0;
};

static const int trigBurstAt = (int) (0.3 * 31250.0);

static GainCurve gainCurve (const Sig& x, const Sig& y, const Sig& yOther)
{
    GainCurve gc;
    // lag: cross-correlation of the burst with the sum of the outputs, 0 .. 140 ms
    double best = -1;
    const int a = trigBurstAt, b = juce::jmin ((int) x.size() - 1, trigBurstAt + (int) (0.6 * fs));
    for (int lag = 0; lag < (int) (0.14 * fs); ++lag)
    {
        double c = 0;
        for (int n = a; n < b - lag; n += 2) c += (double) x[(size_t) n] * ((double) y[(size_t) (n + lag)] + yOther[(size_t) (n + lag)]);
        if (std::abs (c) > best) { best = std::abs (c); gc.lag = lag; }
    }
    const int frame = 31;
    for (int n = 0; n + frame + gc.lag < (int) y.size(); n += frame)
    {
        const double ex = rms (x, (size_t) n, (size_t) (n + frame)), ey = rms (y, (size_t) (n + gc.lag), (size_t) (n + gc.lag + frame));
        gc.g.push_back (ex > 1e-9 ? ey / ex : 0.0);
    }
    const int f0 = trigBurstAt / frame;
    auto tOf = [&] (double k) { return (k - f0) * frame * 1000.0 / fs; };
    std::vector<double> pre (gc.g.begin() + 10, gc.g.begin() + f0 - 10);
    std::sort (pre.begin(), pre.end());
    gc.rest = pre.empty() ? 0.0 : pre[pre.size() / 2];
    int kp = f0;
    for (int k = f0 - 20; k < (int) gc.g.size(); ++k)
        if (std::abs (gc.g[(size_t) k] - gc.rest) > std::abs (gc.g[(size_t) kp] - gc.rest)) kp = k;
    gc.peak = gc.g[(size_t) kp];
    gc.tPeak = tOf (kp);
    auto cross = [&] (double frac, bool rising) -> double
    {
        const double lvl = gc.rest + frac * (gc.peak - gc.rest);
        const bool upward = gc.peak > gc.rest;
        if (rising)
        {
            for (int k = f0 - 120; k <= kp; ++k)
            {
                const double v0 = gc.g[(size_t) k - 1], v1 = gc.g[(size_t) k];
                if (upward ? (v1 >= lvl && v0 < lvl) : (v1 <= lvl && v0 > lvl)) return tOf (k - 1 + (lvl - v0) / (v1 - v0));
            }
            return tOf (kp);
        }
        for (int k = kp + 1; k < (int) gc.g.size(); ++k)
        {
            const double v0 = gc.g[(size_t) k - 1], v1 = gc.g[(size_t) k];
            if (upward ? (v1 <= lvl && v0 > lvl) : (v1 >= lvl && v0 < lvl)) return tOf (k - 1 + (lvl - v0) / (v1 - v0));
        }
        return tOf ((double) gc.g.size());
    };
    gc.up50 = cross (0.5, true); gc.up90 = cross (0.9, true);
    gc.down50 = cross (0.5, false); gc.down10 = cross (0.1, false);
    return gc;
}

// ------------------------------------------------------------------ cases
enum class Kind { Reverb, Early, Delay, Peq, RevGate, Mod, Pitch, Trig };

struct Case
{
    std::string label;
    int prog;
    std::vector<Setting> set;
    Kind kind;
    bool levelOnly = false;   // unstable loop (saturates): only the level is comparable
    double spacingMs = 0;     // Mod: impulse train spacing (0 = no voice tracking)
    double trackSec = 6.0;    // Mod: length of the impulse train
    double loud = 0.06, burstMs = 150.0, lengthSec = 3.0;   // Trig: burst rms, length, run
    double impulseAmp = 0.25, burstAt = 0.0;                  // Mod: impulse train level, trigger burst (s)
    bool curve = false;                                       // Mod: compare the depth over time
};

static std::vector<Case> makeCases (bool full)
{
    std::vector<Case> c;
    auto hpf = [] (int pid, const char* t) { return Setting { pid, choiceValue (pid, t) }; };
    for (int p = 1; p <= 4; ++p) c.push_back ({ programDef (p).name.toStdString(), p, {}, Kind::Reverb });
    if (full)
    {
        for (float t : { 0.5f, 1.0f, 5.0f, 10.0f })
            c.push_back ({ "REV 1 TIME " + juce::String (t, 1).toStdString(), 1, { { rev_time, t } }, Kind::Reverb });
        for (float h : { 0.1f, 0.3f, 1.0f })
            c.push_back ({ "REV 1 HIGH " + juce::String (h, 1).toStdString(), 1, { { rev_high, h } }, Kind::Reverb });
        c.push_back ({ "REV 1 DELAY 0.1", 1, { { rev_delay, 0.1f } }, Kind::Reverb });
        c.push_back ({ "REV 1 DELAY 50", 1, { { rev_delay, 50.0f } }, Kind::Reverb });
        c.push_back ({ "REV 1 HPF 250 LPF 2.0k", 1, { hpf (rev_hpf, "250Hz"), hpf (rev_lpf, "2.0kHz") }, Kind::Reverb });
        c.push_back ({ "REV 2 TIME 3.0", 2, { { rev_time, 3.0f } }, Kind::Reverb });
        c.push_back ({ "REV 4 TIME 4.0", 4, { { rev_time, 4.0f } }, Kind::Reverb });
    }
    for (int p : { 5, 6, 16, 17 }) c.push_back ({ programDef (p).name.toStdString(), p, {}, Kind::Early });
    if (full)
    {
        for (const char* t : { "HALL", "RANDOM", "REVERSE", "PLATE" })
        {
            c.push_back ({ std::string ("ER 1 ") + t, 5, { { er_type, choiceValue (er_type, t) } }, Kind::Early });
            c.push_back ({ std::string ("ER 2 ") + t, 6, { { er_type, choiceValue (er_type, t) } }, Kind::Early });
        }
        for (float s : { 0.5f, 5.0f, 10.0f })
            c.push_back ({ "ER 1 SIZE " + juce::String (s, 1).toStdString(), 5, { { er_size, s } }, Kind::Early });
        for (float l : { 0.0f, 10.0f })
            c.push_back ({ "ER 1 LIVE " + juce::String ((int) l).toStdString(), 5, { { er_live, l } }, Kind::Early });
        c.push_back ({ "ER 1 LPF 2.0k", 5, { hpf (er_lpf, "2.0kHz") }, Kind::Early });
        c.push_back ({ "GATE REV LIVE 0", 16, { { er_live, 0.0f } }, Kind::Early });
        for (const char* t : { "HALL", "RANDOM", "REVERSE", "PLATE" })
            for (float sz : { 1.0f, 4.0f })
            {
                c.push_back ({ std::string ("ER 1 ") + t + " SIZE " + juce::String (sz, 1).toStdString(), 5, { { er_type, choiceValue (er_type, t) }, { er_size, sz } }, Kind::Early });
                c.push_back ({ std::string ("ER 2 ") + t + " SIZE " + juce::String (sz, 1).toStdString(), 6, { { er_type, choiceValue (er_type, t) }, { er_size, sz } }, Kind::Early });
                c.push_back ({ std::string ("GATE ") + t + " SIZE " + juce::String (sz, 1).toStdString(), 16, { { er_type, choiceValue (er_type, t) }, { er_size, sz } }, Kind::Early });
            }
        c.push_back ({ "REVERSE SIZE 1.0", 17, { { er_size, 1.0f } }, Kind::Early });
    }
    c.push_back ({ "DELAY L,R", 7, {}, Kind::Delay });
    c.push_back ({ "DELAY FB 50/-50 HIGH 1.0", 7, { { dl_lfb, 50.0f }, { dl_rfb, -50.0f } }, Kind::Delay });
    c.push_back ({ "DELAY FB 70 HIGH 0.3 (saturates)", 7, { { dl_lfb, 70.0f }, { dl_rfb, 70.0f }, { dl_high, 0.3f } }, Kind::Delay, true });
    c.push_back ({ "STEREO ECHO", 8, {}, Kind::Delay });
    if (full)
    {
        c.push_back ({ "DELAY 0.1 / 33.3 ms", 7, { { dl_ltime, 0.1f }, { dl_rtime, 33.3f } }, Kind::Delay });
        c.push_back ({ "ECHO 50/80 FB 40/-40 H 0.5", 8, { { ec_ltime, 50.0f }, { ec_rtime, 80.0f }, { ec_lfb, 40.0f }, { ec_rfb, -40.0f }, { ec_high, 0.5f } }, Kind::Delay });
        c.push_back ({ "ECHO FB 99/0", 8, { { ec_lfb, 99.0f }, { ec_rfb, 0.0f }, { ec_high, 1.0f } }, Kind::Delay });
        c.push_back ({ "ECHO FB 0/99", 8, { { ec_lfb, 0.0f }, { ec_rfb, 99.0f }, { ec_high, 1.0f } }, Kind::Delay });
    }
    c.push_back ({ "PEQ flat", 30, {}, Kind::Peq });
    c.push_back ({ "PEQ MID +12 500 Q1 HI -9 4k Q2", 30, { { eq_mgain, 12.0f }, { eq_hgain, -9.0f }, hpf (eq_hfrq, "4.0kHz"), { eq_hq, 2.0f } }, Kind::Peq });
    c.push_back ({ "PEQ HPF 125 LPF 4.0k", 30, { hpf (eq_hpf, "125Hz"), hpf (eq_lpf, "4.0kHz") }, Kind::Peq });
    if (full)
    {
        c.push_back ({ "PEQ MID -15 1k Q0.5", 30, { { eq_mgain, -15.0f }, hpf (eq_mfrq, "1.0kHz"), { eq_mq, 0.5f } }, Kind::Peq });
        c.push_back ({ "PEQ MID +15 315 Q5", 30, { { eq_mgain, 15.0f }, hpf (eq_mfrq, "315Hz"), { eq_mq, 5.0f } }, Kind::Peq });
        c.push_back ({ "PEQ HI +15 8k Q5", 30, { { eq_hgain, 15.0f }, hpf (eq_hfrq, "8.0kHz"), { eq_hq, 5.0f } }, Kind::Peq });
        c.push_back ({ "PEQ HPF 1k LPF 1k", 30, { hpf (eq_hpf, "1.0kHz"), hpf (eq_lpf, "1.0kHz") }, Kind::Peq });
        c.push_back ({ "PEQ HPF 32 LPF 11k", 30, { hpf (eq_hpf, "32Hz"), hpf (eq_lpf, "11.0kHz") }, Kind::Peq });
    }
    // v0.8: modulation programs. Factory settings (averaged response, sine envelope and sidebands)
    // and settings whose voices do not cross, tracked with an impulse train
    {
        auto mod = [&] (const std::string& l, int prog, std::vector<Setting> st, double sp = 0, double sec = 6.0)
        {
            Case k { l, prog, st, Kind::Mod };
            k.spacingMs = sp; k.trackSec = sec;
            c.push_back (k);
        };
        mod ("FLANGE A", 9, {}, 10.0, 4.0);
        mod ("FLANGE B", 10, {}, 10.0, 8.0);
        mod ("CHORUS A", 11, {});
        mod ("CHORUS B", 12, {}, 12.0, 8.0);
        mod ("PHASING", 13, {});
        mod ("TREMOLO", 14, {});
        mod ("SYMPHONIC", 15, {});
        mod ("AUTO PAN", 27, {}, 10.0, 6.0);
        mod ("DELAY VIBRATO RISE 5", 29, { { vb_rise, 5.0f } }, 15.0, 4.0);
        if (full)
        {
            mod ("FLANGE DLY 5 DEPTH 100 FB 0 1 Hz", 9, { { fl_delay, 5.0f }, { fl_depth, 100.0f }, { fl_fb, 0.0f }, { fl_freq, 1.0f } }, 15.0, 6.0);
            mod ("FLANGE DLY 2 DEPTH 30 FB 90 3 Hz", 9, { { fl_delay, 2.0f }, { fl_depth, 30.0f }, { fl_fb, 90.0f }, { fl_freq, 3.0f } });
            if (std::getenv ("AB_PX"))
            {
                mod ("PX FLANGE FB 90 DEPTH 0", 9, { { fl_delay, 2.0f }, { fl_depth, 0.0f }, { fl_fb, 90.0f } });
                mod ("PX FLANGE FB 90 DEPTH 0 DLY 2.05", 9, { { fl_delay, 2.1f }, { fl_depth, 0.0f }, { fl_fb, 90.0f } });
                mod ("PX FLANGE FB 60 DEPTH 30", 9, { { fl_delay, 2.0f }, { fl_depth, 30.0f }, { fl_fb, 60.0f }, { fl_freq, 3.0f } });
            }
            mod ("CHORUS A DM 10 AM 40 1 Hz", 11, { { ch_dm, 10.0f }, { ch_freq, 1.0f } }, 10.0, 6.0);
            mod ("CHORUS A DM 100 AM 100 5 Hz", 11, { { ch_dm, 100.0f }, { ch_am, 100.0f }, { ch_freq, 5.0f } });
            mod ("CHORUS B DM 100 AM 60 2 Hz", 12, { { ch_dm, 100.0f }, { ch_am, 60.0f }, { ch_freq, 2.0f } }, 12.0, 6.0);
            mod ("PHASING DEPTH 50 2 Hz", 13, { { ph_depth, 50.0f }, { ph_freq, 2.0f } }, 10.0, 6.0);
            mod ("PHASING DLY 8 DEPTH 30", 13, { { ph_delay, 8.0f }, { ph_depth, 30.0f } }, 15.0, 6.0);
            mod ("TREMOLO DEPTH 100 2 Hz", 14, { { tr_depth, 100.0f }, { tr_freq, 2.0f } });
            mod ("TREMOLO DEPTH 20 12 Hz", 14, { { tr_depth, 20.0f }, { tr_freq, 12.0f } });
            mod ("SYMPHONIC DEPTH 100 2 Hz", 15, { { sy_depth, 100.0f }, { sy_freq, 2.0f } });
            mod ("SYMPHONIC DEPTH 20 5 Hz", 15, { { sy_depth, 20.0f }, { sy_freq, 5.0f } });
            for (const char* d : { "R->L", "L<->R" })
                mod (std::string ("AUTO PAN ") + d, 27, { { pn_dir, choiceValue (pn_dir, d) } }, 10.0, 6.0);
            {
                Case k { "DELAY VIBRATO rise 1400", 29, {}, Kind::Mod };
                k.spacingMs = 15.0; k.trackSec = 4.0; k.curve = true;
                c.push_back (k);
                Case t2 { "DELAY VIBRATO trigger (TRG 60, DLY 400, RISE 300)", 29,
                          { { vb_tlev, 60.0f }, { vb_midi, 0.0f }, { vb_dly, 400.0f }, { vb_rise, 300.0f }, { vb_depth, 60.0f } }, Kind::Mod };
                t2.spacingMs = 15.0; t2.trackSec = 4.0; t2.curve = true; t2.impulseAmp = 0.01; t2.burstAt = 1.5;
                c.push_back (t2);
            }
            mod ("AUTO PAN DEPTH 100 3 Hz", 27, { { pn_depth, 100.0f }, { pn_speed, 3.0f } }, 10.0, 4.0);
        }
    }
    // v0.8: triggered programs (gain envelopes)
    {
        auto trg = [&] (const std::string& l, int prog, std::vector<Setting> st, double loud = 0.06, double ms = 150.0, double sec = 3.0)
        {
            Case k { l, prog, st, Kind::Trig };
            k.loud = loud; k.burstMs = ms; k.lengthSec = sec;
            c.push_back (k);
        };
        trg ("GATE", 18, {});
        trg ("COMPRESSOR", 19, {}, 0.15, 150.0, 3.0);
        trg ("TRIGGERED PAN", 28, {}, 0.06, 60.0, 3.0);
        if (full)
        {
            trg ("GATE A 52 D 150 DLVL 50 H 100 R 300", 18, { { gt_atk, 52.0f }, { gt_dcy, 150.0f }, { gt_dlvl, 50.0f }, { gt_hold, 100.0f }, { gt_rel, 300.0f } });
            trg ("GATE TRG DLY +20 MSK 1000", 18, { { gt_tdly, 20.0f }, { gt_tmsk, 1000.0f } });
            trg ("GATE TRG DLY -60 R 1000", 18, { { gt_tdly, -60.0f }, { gt_rel, 1000.0f } });
            trg ("GATE long burst 600 ms", 18, {}, 0.06, 600.0, 3.0);
            trg ("COMPRESSOR A 105 H 300 HL 30 R 1000", 19, { { cp_atk, 105.0f }, { cp_hold, 300.0f }, { cp_hlvl, 30.0f }, { cp_rel, 1000.0f } }, 0.15, 150.0, 3.0);
            trg ("COMPRESSOR TRG LEVEL 40 DLY 0", 19, { { cp_tlev, 40.0f }, { cp_tdly, 0.0f } }, 0.06, 150.0, 3.0);
            trg ("TRIGGERED PAN R->L BAL 70", 28, { { tp_dir, choiceValue (tp_dir, "R->L") }, { tp_bal, 70.0f } }, 0.06, 60.0, 3.0);
            trg ("TRIGGERED PAN A 150 PAN 210 R 300", 28, { { tp_atk, 150.0f }, { tp_pan, 210.0f }, { tp_rel, 300.0f }, { tp_bal, 50.0f } }, 0.06, 60.0, 2.0);
        }
    }
    // v0.8: pitch programs (sine 440 Hz: tones and spurious, noise level, arrival of a burst)
    {
        auto pit = [&] (const std::string& l, int prog, std::vector<Setting> st) { c.push_back ({ l, prog, st, Kind::Pitch, prog == 24 }); };
        pit ("PITCH A +7", 21, { { pa_pitch, 7.0f } });
        pit ("PITCH B +4 / -5", 22, { { pb_1pitch, 4.0f }, { pb_2pitch, -5.0f } });
        pit ("PITCH C +12 / -12", 23, { { pc_lpitch, 12.0f }, { pc_lfine, 0.0f }, { pc_rpitch, -12.0f }, { pc_rfine, 0.0f } });
        pit ("PITCH D +7", 24, { { pa_pitch, 7.0f } });
        if (full)
        {
            pit ("PITCH A factory", 21, {});
            pit ("PITCH A -12 FINE -50", 21, { { pa_pitch, -12.0f }, { pa_fine, -50.0f } });
            pit ("PITCH A +12 DLY 100", 21, { { pa_pitch, 12.0f }, { pa_delay, 100.0f } });
            pit ("PITCH A +5 F.B 50", 21, { { pa_pitch, 5.0f }, { pa_fb, 50.0f } });
            pit ("PITCH A +1", 21, { { pa_pitch, 1.0f } });
            pit ("PITCH B factory", 22, {});
            pit ("PITCH B +12 DLY 300 / -7 DLY 50", 22, { { pb_1pitch, 12.0f }, { pb_1delay, 300.0f }, { pb_2pitch, -7.0f }, { pb_2delay, 50.0f } });
            pit ("PITCH C factory", 23, {});
            pit ("PITCH C +3 DLY 150 / -4 FINE 30", 23, { { pc_lpitch, 3.0f }, { pc_ldelay, 150.0f }, { pc_rpitch, -4.0f }, { pc_rfine, 30.0f } });
            if (std::getenv ("AB_PX"))
            {
                for (auto pr : std::vector<std::pair<float,float>> { { 4, 4 }, { 4, 0 }, { 0, 4 }, { 12, 0 }, { 0, -12 }, { 1, -1 }, { 7, -7 } })
                {
                    pit ("PX B " + juce::String (pr.first).toStdString() + " / " + juce::String (pr.second).toStdString(), 22, { { pb_1pitch, pr.first }, { pb_2pitch, pr.second }, { pb_1fine, 0 }, { pb_2fine, 0 }, { pb_2delay, 0.1f } });
                    pit ("PX C " + juce::String (pr.first).toStdString() + " / " + juce::String (pr.second).toStdString(), 23, { { pc_lpitch, pr.first }, { pc_rpitch, pr.second }, { pc_lfine, 0 }, { pc_rfine, 0 } });
                }
                for (float pa : { 1.0f, 2.0f, 4.0f, 5.0f, -1.0f, -3.0f, -5.0f, -7.0f, -12.0f, 12.0f })
                {
                    pit ("PX A " + juce::String (pa).toStdString(), 21, { { pa_pitch, pa } });
                    pit ("PX D " + juce::String (pa).toStdString(), 24, { { pa_pitch, pa } });
                }
            }
            if (std::getenv ("AB_PX"))
                for (auto pr : std::vector<std::pair<int, float>> { { 24, 0.0f }, { 24, 7.0f }, { 24, -5.0f }, { 21, 7.0f }, { 21, -5.0f } })
                {
                    Case k { "PT " + std::to_string (pr.first) + " " + std::to_string ((int) pr.second), pr.first, { { pa_pitch, pr.second } }, Kind::Mod };
                    k.spacingMs = 60.0; k.trackSec = 3.0;
                    c.push_back (k);
                }
            pit ("PITCH D factory", 24, {});
            pit ("PITCH D -12 F.B 30", 24, { { pa_pitch, -12.0f }, { pa_fb, 30.0f } });
            pit ("PITCH D +3 DLY 200", 24, { { pa_pitch, 3.0f }, { pa_delay, 200.0f } });
        }
    }
    // REVERB & GATE: the reverb is compared with HOLD at its maximum; the gate time separately
    // (v0.8: the gate of the ROM mode closes, envelope model of the notes s7)
    c.push_back ({ "REVERB & GATE (HOLD 30 s)", 20, { { rg_hold, 30000.0f } }, Kind::RevGate });
    c.push_back ({ "R&G factory (gate time)", 20, {}, Kind::RevGate });
    if (full)
    {
        c.push_back ({ "R&G TIME 5.0 (HOLD 30 s)", 20, { { rg_time, 5.0f }, { rg_hold, 30000.0f } }, Kind::RevGate });
        c.push_back ({ "R&G HOLD 500 RELEASE 300", 20, { { rg_hold, 500.0f }, { rg_rel, 300.0f } }, Kind::RevGate });
    }
    return c;
}

// ------------------------------------------------------------------ measurement of one side
struct Metrics
{
    double levelL = 0, levelR = 0;                 // noise gain, dB
    std::array<double, numThird> bands {};         // impulse response, dB per 1/3 octave
    double rt = 0;                                 // broadband T20, s
    std::array<double, 5> rtOct {};                // 250 500 1k 2k 4k
    double arrival = 0, centre = 0;                // ms
    std::vector<Peak> pkL, pkR;
    std::vector<double> sweep;                     // PEQ, dB
    double gate = 0;                               // ms, REVERB & GATE
    std::vector<double> etc;                       // energy per time bin from the arrival, dB
    // v0.8 modulation programs
    std::vector<Voice> vL, vR;
    int nL = 0, nR = 0, badL = 0, badR = 0;
    std::array<double, numThird> transL {}, transR {};
    SineStats sL, sR;
    // v0.8 triggered programs
    GainCurve gL, gR;
    // v0.8 pitch programs
    std::vector<Peak2> pkL2, pkR2;
    double arrL = 0, arrR = 0;
};

// energy-time curve: 5 ms bins over 100 ms after the first arrival, then 50 ms bins up to 600 ms
static std::vector<double> energyTime (const Sig& l, const Sig& r, double arrivalMs)
{
    std::vector<double> e;
    double tot = 0;
    for (size_t i = 0; i < l.size(); ++i) tot += (double) l[i] * l[i] + (double) r[i] * r[i];
    auto bin = [&] (double t0, double t1)
    {
        double s = 0;
        for (size_t i = (size_t) (t0 * fs / 1000.0); i < juce::jmin (l.size(), (size_t) (t1 * fs / 1000.0)); ++i)
            s += (double) l[i] * l[i] + (double) r[i] * r[i];
        return 10.0 * std::log10 (s / juce::jmax (1.0e-30, tot) + 1.0e-12);
    };
    for (double t = 0; t < 100.0; t += 5.0) e.push_back (bin (arrivalMs + t, arrivalMs + t + 5.0));
    for (double t = 100.0; t < 600.0; t += 50.0) e.push_back (bin (arrivalMs + t, arrivalMs + t + 50.0));
    return e;
}

static const double octCentres[5] = { 250, 500, 1000, 2000, 4000 };

static std::vector<double> sweepFreqs()
{
    std::vector<double> f;
    for (double x = 31.5; x < 13000.0; x *= std::pow (2.0, 1.0 / 6.0)) f.push_back (x);
    return f;
}

template <typename Side>
static Metrics measure (Side& side, const Case& cs, const std::function<void()>& prepare, int hintL = 0, int hintR = 0)
{
    Metrics m;
    Sig L, R;
    if (cs.kind == Kind::Trig)
    {
        prepare();
        Sig x = noise ((int) (fs * cs.lengthSec), 0.0015f, 11);
        const auto b = noise ((int) (fs * cs.burstMs / 1000.0), (float) cs.loud, 5);
        for (size_t i = 0; i < b.size(); ++i) x[(size_t) trigBurstAt + i] = b[i];
        side.run (x, L, R);
        m.gL = gainCurve (x, L, R);
        m.gR = gainCurve (x, R, L);
        m.levelL = db (m.gL.peak); m.levelR = db (m.gR.peak);
        return m;
    }
    if (cs.kind == Kind::Pitch)
    {
        prepare();
        const auto nz = noise ((int) (fs * 3.0), 0.03f);
        side.run (nz, L, R);
        const size_t from = (size_t) (fs * 1.0);
        m.levelL = db (rms (L, from, L.size()) / rms (nz, from, nz.size()));
        m.levelR = db (rms (R, from, R.size()) / rms (nz, from, nz.size()));
        prepare();
        Sig x ((size_t) (fs * 2.0));
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * (double) i / fs);
        side.run (x, L, R);
        m.pkL2 = spectralPeaks (L, 0.1, (int) (fs * 0.6), -70.0);
        m.pkR2 = spectralPeaks (R, 0.1, (int) (fs * 0.6), -70.0);
        // arrival: 1 kHz burst after 0.2 s of silence, first 2 ms frame within 20 dB of the steady level
        prepare();
        Sig t ((size_t) (fs * 1.2), 0.0f);
        for (size_t i = (size_t) (fs * 0.2); i < t.size(); ++i) t[i] = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * (double) i / fs);
        side.run (t, L, R);
        auto arrival = [&] (const Sig& y)
        {
            const double ref = rms (y, (size_t) (fs * 0.9), (size_t) (fs * 1.2));
            for (size_t i = (size_t) (fs * 0.2); i + 64 < y.size(); i += 16)
                if (rms (y, i, i + 64) > ref * 0.1) return 1000.0 * ((double) i - fs * 0.2) / fs;
            return 0.0;
        };
        m.arrL = arrival (L); m.arrR = arrival (R);
        return m;
    }
    if (cs.kind == Kind::Mod)
    {
        prepare();
        const auto nz = noise ((int) (fs * 4.0), 0.03f);
        side.run (nz, L, R);
        const size_t from = (size_t) (fs * 1.0);
        m.levelL = db (rms (L, from, L.size()) / rms (nz, from, nz.size()));
        m.levelR = db (rms (R, from, R.size()) / rms (nz, from, nz.size()));
        m.transL = transferBands (nz, L);
        m.transR = transferBands (nz, R);
        prepare();
        Sig x ((size_t) (fs * 9.5));
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * (double) i / fs);
        side.run (x, L, R);
        m.sL = sineStats (L, 1000.0, 0.1);
        m.sR = sineStats (R, 1000.0, 0.1);
        if (cs.spacingMs > 0)
        {
            const int sp = (int) std::lround (cs.spacingMs * fs / 1000.0), w = (int) (cs.trackSec * fs / sp);
            Sig t ((size_t) (sp * w + sp), 0.0f);
            for (int k = 0; k < w; ++k) t[(size_t) (k * sp)] = (float) cs.impulseAmp;
            if (cs.burstAt > 0.0)
            {
                // trigger burst between two impulses (DELAY VIBRATO)
                const auto bn = noise ((int) (fs * 0.03), 0.1f, 9);
                const size_t at = (size_t) (cs.burstAt * fs) / (size_t) sp * (size_t) sp + 20;
                for (size_t i = 0; i < bn.size() && at + i < t.size(); ++i) t[at + i] = bn[i];
            }
            prepare();
            side.run (t, L, R);
            m.nL = hintL; m.nR = hintR;
            m.vL = trackVoices (L, sp, w, m.nL, m.badL, cs.impulseAmp);
            m.vR = trackVoices (R, sp, w, m.nR, m.badR, cs.impulseAmp);
            relativePhases (m.vL, m.vR, fs / sp);
            if (std::getenv ("AB_TRAJ"))
                for (size_t k = 0; k < juce::jmin ((size_t) 40, m.vL.empty() ? (size_t) 0 : m.vL[0].d.size()); ++k)
                {
                    std::printf ("traj %3d", (int) k);
                    for (auto& x : m.vL) std::printf ("  %7.2f/%+.3f", x.d[k], x.g[k]);
                    std::printf ("\n");
                }
        }
        return m;
    }
    const bool longIr = cs.kind == Kind::Reverb || cs.kind == Kind::RevGate;
    const int irLen = longIr ? (int) (fs * 8.0) : (cs.kind == Kind::Delay ? (int) (fs * 2.5) : (int) (fs * 1.6));

    // noise level (gated programs: the gate must stay open, so the noise runs above TRG LEVEL)
    prepare();
    const auto nz = noise ((int) (fs * 3.0), 0.03f);
    side.run (nz, L, R);
    const size_t from = (size_t) (fs * 1.0);
    m.levelL = db (rms (L, from, L.size()) / rms (nz, from, nz.size()));
    m.levelR = db (rms (R, from, R.size()) / rms (nz, from, nz.size()));

    if (cs.kind == Kind::Peq)
    {
        m.sweep = sweepGains (sweepFreqs(), [&] (const Sig& x, Sig& l, Sig& r) { prepare(); side.run (x, l, r); });
    }

    prepare();
    const auto imp = impulse (irLen);
    side.run (imp, L, R);
    Sig mono (L.size());
    for (size_t i = 0; i < L.size(); ++i) mono[i] = 0.5f * (L[i] + R[i]);
    m.bands = bandLevels (cs.kind == Kind::Peq ? L : mono, 0.25);
    m.arrival = firstArrivalMs (L, R, cs.kind == Kind::Early ? -40.0 : -20.0);
    m.centre = centreTimeMs (L, R);
    m.pkL = peaks (L, -24.0, cs.kind == Kind::Delay ? 8 : 10);
    m.pkR = peaks (R, -24.0, cs.kind == Kind::Delay ? 8 : 10);
    m.etc = energyTime (L, R, m.arrival);
    if (longIr)
    {
        m.rt = rt60 (L, R);
        for (int k = 0; k < 5; ++k)
        {
            const double lo = octCentres[k] / std::sqrt (2.0), hi = octCentres[k] * std::sqrt (2.0);
            m.rtOct[(size_t) k] = rt60 (bandPass (L, lo, hi), bandPass (R, lo, hi));
        }
    }
    if (cs.kind == Kind::RevGate)
    {
        // 60 ms burst well above TRG LEVEL, then silence: how long the output stays open
        prepare();
        Sig x ((size_t) (fs * 2.5), 0.0f);
        const auto b = noise ((int) (fs * 0.06), 0.06f, 3);
        std::copy (b.begin(), b.end(), x.begin() + 3125);
        side.run (x, L, R);
        m.gate = gateTimeMs (L, R, 3125 + (int) b.size(), 40.0);
    }
    return m;
}

// ------------------------------------------------------------------ report
struct Verdict { std::string what; bool ok; std::string detail; };

static std::string fmt (const char* f, ...)
{
    char b[512];
    va_list ap; va_start (ap, f); vsnprintf (b, sizeof b, f, ap); va_end (ap);
    return b;
}

static std::vector<Verdict> compare (const Case& cs, const Metrics& a, const Metrics& b, bool verbose)
{
    std::vector<Verdict> v;
    const double dl = b.levelL - a.levelL, dr = b.levelR - a.levelR;
    if (cs.levelOnly)
    {
        if (verbose) std::printf ("\n--- %s (program %d)\n  noise level dB L/R  A %6.1f %6.1f  B %6.1f %6.1f\n", cs.label.c_str(), cs.prog, a.levelL, a.levelR, b.levelL, b.levelR);
        v.push_back ({ cs.label + ": level", std::abs (dl) <= 1.5 && std::abs (dr) <= 1.5, fmt ("B-A %+.1f / %+.1f dB", dl, dr) });
        return v;
    }
    if (verbose)
    {
        std::printf ("\n--- %s (program %d)\n", cs.label.c_str(), cs.prog);
        std::printf ("  noise level dB L/R       A %6.1f %6.1f   B %6.1f %6.1f   B-A %+5.1f %+5.1f\n", a.levelL, a.levelR, b.levelL, b.levelR, dl, dr);
    }
    if (! (cs.kind == Kind::RevGate && cs.label.find ("HOLD 30") == std::string::npos))
        v.push_back ({ cs.label + ": level", std::abs (dl) <= 1.5 && std::abs (dr) <= 1.5, fmt ("B-A %+.1f / %+.1f dB", dl, dr) });

    // band response, relative to the overall level (shape), over the bands within 30 dB of A's maximum
    double amax = -1e9;
    for (auto x : a.bands) amax = juce::jmax (amax, x);
    double sum = 0, worst = 0; int n = 0;
    const double off = cs.kind == Kind::Peq ? 0.0 : ((b.levelL + b.levelR) - (a.levelL + a.levelR)) * 0.5;
    std::string line;
    for (int k = 0; k < numThird; ++k)
    {
        const double d = b.bands[(size_t) k] - a.bands[(size_t) k] - off;
        line += fmt ("%+5.1f", d);
        if (a.bands[(size_t) k] < amax - 30.0) continue;
        sum += d * d; ++n; worst = juce::jmax (worst, std::abs (d));
    }
    double bandRms = std::sqrt (sum / juce::jmax (1, n));
    if (verbose)
    {
        std::printf ("  1/3 oct A dB    ");
        for (auto x : a.bands) std::printf ("%5.0f", x);
        std::printf ("\n  1/3 oct B-A dB  %s   (rms %.1f, max %.1f; level offset removed)\n", line.c_str(), bandRms, worst);
    }

    if (cs.kind == Kind::Reverb || cs.kind == Kind::RevGate)
    {
        const double rel = a.rt > 0 ? b.rt / a.rt : 0;
        if (verbose)
        {
            std::printf ("  RT60 s bb/250/500/1k/2k/4k  A %5.2f", a.rt);
            for (auto x : a.rtOct) std::printf (" %5.2f", x);
            std::printf ("\n                              B %5.2f", b.rt);
            for (auto x : b.rtOct) std::printf (" %5.2f", x);
            std::printf ("\n  first arrival ms A %6.1f B %6.1f   centre time ms A %6.1f B %6.1f\n", a.arrival, b.arrival, a.centre, b.centre);
            std::printf ("  ETC dB A (5 ms x20, 50 ms x10)");
            for (auto x : a.etc) std::printf ("%4.0f", x);
            std::printf ("\n  ETC dB B                       ");
            for (auto x : b.etc) std::printf ("%4.0f", x);
            std::printf ("\n  A L peaks ms(dB)");
            for (auto& x : a.pkL) std::printf (" %6.1f(%+.0f%s)", x.ms, x.dbRel, x.sign < 0 ? "-" : "");
            std::printf ("\n  B L peaks ms(dB)");
            for (auto& x : b.pkL) std::printf (" %6.1f(%+.0f%s)", x.ms, x.dbRel, x.sign < 0 ? "-" : "");
            std::printf ("\n");
        }
        if (cs.kind == Kind::Reverb || cs.label.find ("HOLD 30") != std::string::npos)
        {
            v.push_back ({ cs.label + ": RT60", rel > 0.9 && rel < 1.1, fmt ("A %.2f s B %.2f s", a.rt, b.rt) });
            double worstOct = 0;
            for (int k = 0; k < 5; ++k)
                if (a.rtOct[(size_t) k] > 0) worstOct = juce::jmax (worstOct, std::abs (b.rtOct[(size_t) k] / a.rtOct[(size_t) k] - 1.0));
            v.push_back ({ cs.label + ": RT60 per octave", worstOct < 0.2, fmt ("worst %.0f %%", 100 * worstOct) });
            v.push_back ({ cs.label + ": first arrival", std::abs (b.arrival - a.arrival) <= 2.0, fmt ("A %.1f B %.1f ms", a.arrival, b.arrival) });
        }
        if (cs.kind == Kind::Reverb || cs.label.find ("HOLD 30") != std::string::npos)
            v.push_back ({ cs.label + ": response", bandRms <= 2.5, fmt ("rms %.1f dB", bandRms) });
    }
    if (cs.kind == Kind::Early)
    {
        // the reflection patterns of the built-in engine are its own (the unit's tables are not
        // copied), so the comb ripple in 1/3 octaves differs by design: the response check uses
        // octave bands 200 Hz .. 6.3 kHz (spectral balance)
        double s2 = 0; int n2 = 0;
        std::string oct;
        for (int k = 4; k + 2 < numThird; k += 3)
        {
            double ea = 0, eb = 0;
            for (int j = 0; j < 3; ++j) { ea += std::pow (10.0, a.bands[(size_t) (k + j)] / 10.0); eb += std::pow (10.0, b.bands[(size_t) (k + j)] / 10.0); }
            const double d = 10.0 * std::log10 (eb / ea) - off;
            oct += fmt ("%+5.1f", d);
            s2 += d * d; ++n2;
        }
        bandRms = std::sqrt (s2 / juce::jmax (1, n2));
        if (verbose) std::printf ("  octaves 200..6300 Hz B-A dB %s  (rms %.1f)\n", oct.c_str(), bandRms);
        if (verbose)
        {
            std::printf ("  first arrival ms A %6.1f B %6.1f   centre time ms A %6.1f B %6.1f\n", a.arrival, b.arrival, a.centre, b.centre);
            std::printf ("  ETC dB A (5 ms x20, 50 ms x10)");
            for (auto x : a.etc) std::printf ("%4.0f", x);
            std::printf ("\n  ETC dB B                       ");
            for (auto x : b.etc) std::printf ("%4.0f", x);
            std::printf ("\n");
            auto pr = [] (const char* t, const std::vector<Peak>& p)
            {
                std::printf ("  %s", t);
                for (auto& x : p) std::printf (" %6.1f(%+.0f)", x.ms, x.dbRel);
                std::printf ("\n");
            };
            pr ("A L peaks ms(dB)", a.pkL); pr ("B L peaks ms(dB)", b.pkL);
            pr ("A R peaks ms(dB)", a.pkR); pr ("B R peaks ms(dB)", b.pkR);
        }
        v.push_back ({ cs.label + ": first arrival", std::abs (b.arrival - a.arrival) <= 1.0, fmt ("A %.1f B %.1f ms", a.arrival, b.arrival) });
        v.push_back ({ cs.label + ": centre time", a.centre > 0 && std::abs (b.centre / a.centre - 1.0) <= 0.15, fmt ("A %.1f B %.1f ms", a.centre, b.centre) });
        v.push_back ({ cs.label + ": response (octaves)", bandRms <= 3.0, fmt ("rms %.1f dB", bandRms) });
    }
    if (cs.kind == Kind::Delay)
    {
        auto pr = [] (const char* t, const std::vector<Peak>& p)
        {
            std::printf ("  %s", t);
            for (auto& x : p) std::printf (" %7.2f(%+.1f%s)", x.ms, x.dbRel, x.sign < 0 ? "-" : "");
            std::printf ("\n");
        };
        if (verbose) { pr ("A L taps ms(dB)", a.pkL); pr ("B L taps ms(dB)", b.pkL); pr ("A R taps ms(dB)", a.pkR); pr ("B R taps ms(dB)", b.pkR); }
        auto tapsMatch = [] (const std::vector<Peak>& x, const std::vector<Peak>& y, double& worstMs, double& worstDb)
        {
            worstMs = worstDb = 0;
            const size_t n = juce::jmin ((size_t) 4, juce::jmin (x.size(), y.size()));
            if (x.size() != y.size() && (x.size() < 4 || y.size() < 4)) return false;
            for (size_t i = 0; i < n; ++i)
            {
                worstMs = juce::jmax (worstMs, std::abs (x[i].ms - y[i].ms));
                worstDb = juce::jmax (worstDb, std::abs (x[i].dbRel - y[i].dbRel));
                if (x[i].sign != y[i].sign) return false;
            }
            return worstMs <= 0.1 && worstDb <= 0.5;
        };
        double ms1, db1, ms2, db2;
        const bool okL = tapsMatch (a.pkL, b.pkL, ms1, db1), okR = tapsMatch (a.pkR, b.pkR, ms2, db2);
        v.push_back ({ cs.label + ": taps", okL && okR, fmt ("worst %.2f ms %.1f dB", juce::jmax (ms1, ms2), juce::jmax (db1, db2)) });
        v.push_back ({ cs.label + ": response", bandRms <= 1.0, fmt ("rms %.1f dB", bandRms) });
    }
    if (cs.kind == Kind::Peq)
    {
        double w = 0;
        const auto f = sweepFreqs();
        std::string sa, sb;
        for (size_t i = 0; i < a.sweep.size(); ++i)
        {
            if (f[i] < 12000.0) w = juce::jmax (w, std::abs (b.sweep[i] - a.sweep[i]));
            sa += fmt ("%5.1f", a.sweep[i]); sb += fmt ("%5.1f", b.sweep[i] - a.sweep[i]);
        }
        if (verbose)
        {
            std::printf ("  sweep Hz        ");
            for (auto x : f) std::printf ("%5.0f", x < 1000 ? x : x / 100.0);
            std::printf ("  (above 1 kHz: x100)\n  sweep A dB      %s\n  sweep B-A dB    %s   (max %.2f)\n", sa.c_str(), sb.c_str(), w);
        }
        v.push_back ({ cs.label + ": sweep", w <= 0.5, fmt ("max %.2f dB", w) });
    }
    if (cs.kind == Kind::RevGate)
    {
        if (verbose) std::printf ("  gate: open after the burst ms A %6.1f B %6.1f\n", a.gate, b.gate);
        // v0.8: the gate of the ROM mode closes (envelope model of the notes s7)
        if (cs.label.find ("HOLD 30") == std::string::npos)
            v.push_back ({ cs.label + ": gate time", std::abs (b.gate - a.gate) <= juce::jmax (10.0, 0.1 * a.gate), fmt ("A %.1f B %.1f ms", a.gate, b.gate) });
    }
    return v;
}

static std::vector<Verdict> compareTrig (const Case& cs, const Metrics& a, const Metrics& b, bool verbose)
{
    std::vector<Verdict> v;
    if (verbose) std::printf ("\n--- %s (program %d)\n", cs.label.c_str(), cs.prog);
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& x = ch == 0 ? a.gL : a.gR;
        const auto& y = ch == 0 ? b.gL : b.gR;
        const char* c = ch == 0 ? "L" : "R";
        if (verbose)
        {
            auto pr = [] (const char* w, const GainCurve& g)
            {
                std::printf ("    %s rest %.3f peak %.3f at %7.1f ms | up50 %7.1f up90 %7.1f down50 %7.1f down10 %7.1f ms | lag %d\n",
                             w, g.rest, g.peak, g.tPeak, g.up50, g.up90, g.down50, g.down10, g.lag);
            };
            std::printf ("  %s gain\n", c); pr ("A", x); pr ("B", y);
            if (std::getenv ("AB_CURVE"))
            {
                std::printf ("    A/B curve every 10 ms from -50 ms:");
                for (int k = trigBurstAt / 31 - 50; k < (int) juce::jmin (x.g.size(), y.g.size()); k += 10)
                    std::printf (" %.2f/%.2f", x.g[(size_t) k], y.g[(size_t) k]);
                std::printf ("\n");
            }
        }
        const bool flat = std::abs (x.peak - x.rest) < 0.05;   // nothing happens on this side
        auto tOk = [] (double p, double q) { return std::abs (p - q) <= juce::jmax (4.0, 0.08 * std::abs (p)); };
        bool ok = std::abs (y.rest - x.rest) <= 0.03 && std::abs (y.peak - x.peak) <= juce::jmax (0.03, 0.06 * std::abs (x.peak));
        if (! flat) ok = ok && tOk (x.up50, y.up50) && tOk (x.up90, y.up90) && tOk (x.down50, y.down50) && tOk (x.down10, y.down10);
        v.push_back ({ cs.label + ": gain envelope " + c, ok, fmt ("rest %.2f/%.2f peak %.2f/%.2f up50 %.0f/%.0f down50 %.0f/%.0f down10 %.0f/%.0f ms",
                                                               x.rest, y.rest, x.peak, y.peak, x.up50, y.up50, x.down50, y.down50, x.down10, y.down10) });
    }
    return v;
}

static std::vector<Verdict> comparePitch (const Case& cs, const Metrics& a, const Metrics& b, bool verbose)
{
    std::vector<Verdict> v;
    const double dl = b.levelL - a.levelL, dr = b.levelR - a.levelR;
    if (verbose)
    {
        std::printf ("\n--- %s (program %d)\n", cs.label.c_str(), cs.prog);
        std::printf ("  noise level dB L/R       A %6.1f %6.1f   B %6.1f %6.1f   B-A %+5.1f %+5.1f\n", a.levelL, a.levelR, b.levelL, b.levelR, dl, dr);
        std::printf ("  arrival ms L/R  A %6.1f %6.1f   B %6.1f %6.1f\n", a.arrL, a.arrR, b.arrL, b.arrR);
    }
    const double tol = cs.levelOnly ? 2.5 : 1.0;   // PITCH D: see comparePitch
    v.push_back ({ cs.label + ": level", std::abs (dl) <= tol && std::abs (dr) <= tol, fmt ("B-A %+.1f / %+.1f dB", dl, dr) });
    if (! cs.levelOnly)
        v.push_back ({ cs.label + ": arrival", std::abs (b.arrL - a.arrL) <= 2.0 && std::abs (b.arrR - a.arrR) <= 2.0, fmt ("A %.1f / %.1f B %.1f / %.1f ms", a.arrL, a.arrR, b.arrL, b.arrR) });
    else
        v.push_back ({ cs.label + ": arrival (DLY)", std::abs (b.arrL - a.arrL) <= 25.0, fmt ("A %.1f B %.1f ms (window of the ROM taps)", a.arrL, b.arrL) });
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& pa = ch == 0 ? a.pkL2 : a.pkR2;
        const auto& pb = ch == 0 ? b.pkL2 : b.pkR2;
        const char* c = ch == 0 ? "L" : "R";
        if (verbose)
        {
            std::printf ("  %s peaks Hz(dB) A", c);
            for (size_t k = 0; k < juce::jmin ((size_t) 6, pa.size()); ++k) std::printf (" %7.1f(%+5.1f)", pa[k].f, pa[k].dbv);
            std::printf ("\n  %s peaks Hz(dB) B", c);
            for (size_t k = 0; k < juce::jmin ((size_t) 6, pb.size()); ++k) std::printf (" %7.1f(%+5.1f)", pb[k].f, pb[k].dbv);
            std::printf ("\n");
        }
        // tones: the peaks of A within 20 dB of its strongest, found in B at the same frequency
        bool ok = ! pa.empty() && ! pb.empty();
        double wf = 0, wl = 0;
        std::vector<double> tones;
        for (const auto& x : pa)
        {
            if (! ok || x.dbv < pa[0].dbv - 20.0) break;
            tones.push_back (x.f);
            const Peak2* best = nullptr;
            for (const auto& y : pb) if (std::abs (y.f / x.f - 1.0) < 0.01 && (best == nullptr || std::abs (y.f - x.f) < std::abs (best->f - x.f))) best = &y;
            if (best == nullptr) { ok = false; break; }
            wf = juce::jmax (wf, std::abs (best->f / x.f - 1.0));
            wl = juce::jmax (wl, std::abs (best->dbv - x.dbv));
        }
        for (const auto& y : pb)   // and no other strong tone in B
        {
            if (y.dbv < pb[0].dbv - 20.0) break;
            bool known = false;
            for (auto f : tones) known = known || std::abs (y.f / f - 1.0) < 0.01;
            ok = ok && known;
        }
        if (cs.levelOnly)
        {
            // PITCH D: the ROM model is incomplete; only the main tone (frequency) is compared
            const bool okD = ! pa.empty() && ! pb.empty() && std::abs (pb[0].f / pa[0].f - 1.0) <= 0.003;
            v.push_back ({ cs.label + ": main tone " + c, okD, fmt ("A %.1f Hz %.1f dB, B %.1f Hz %.1f dB", pa.empty() ? 0.0 : pa[0].f, pa.empty() ? 0.0 : pa[0].dbv, pb.empty() ? 0.0 : pb[0].f, pb.empty() ? 0.0 : pb[0].dbv) });
            continue;
        }
        ok = ok && wf <= 0.003 && wl <= 1.0;
        v.push_back ({ cs.label + ": tones " + c, ok, fmt ("%d tones, freq %.2f %%, level %.1f dB", (int) tones.size(), 100 * wf, wl) });
        // spurious: strongest component away from the tones (> 5 Hz), information within 10 dB
        auto spur = [&] (const std::vector<Peak2>& p)
        {
            for (const auto& y : p)
            {
                bool near = false;
                for (auto f : tones) near = near || std::abs (y.f - f) < 5.0;
                if (! near) return y.dbv;
            }
            return -120.0;
        };
        const double sa = spur (pa), sb = spur (pb);
        // the built-in engine may be cleaner than the ROM mode, not dirtier
        v.push_back ({ cs.label + ": spurious " + c, sb <= juce::jmax (sa + 6.0, -50.0), fmt ("A %.1f B %.1f dB", sa, sb) });
    }
    return v;
}

static std::vector<Verdict> compareMod (const Case& cs, const Metrics& a, const Metrics& b, bool verbose)
{
    std::vector<Verdict> v;
    const double dl = b.levelL - a.levelL, dr = b.levelR - a.levelR;
    if (verbose)
    {
        std::printf ("\n--- %s (program %d)\n", cs.label.c_str(), cs.prog);
        std::printf ("  noise level dB L/R       A %6.1f %6.1f   B %6.1f %6.1f   B-A %+5.1f %+5.1f\n", a.levelL, a.levelR, b.levelL, b.levelR, dl, dr);
    }
    v.push_back ({ cs.label + ": level", std::abs (dl) <= 1.0 && std::abs (dr) <= 1.0, fmt ("B-A %+.1f / %+.1f dB", dl, dr) });
    if (cs.levelOnly) return v;

    // averaged response (noise), shape: bands within 25 dB of A's maximum
    double worst = 0, sum = 0; int n = 0;
    std::string line;
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& ta = ch == 0 ? a.transL : a.transR;
        const auto& tb = ch == 0 ? b.transL : b.transR;
        const double off = ch == 0 ? dl : dr;
        double amax = -1e9; for (auto x : ta) amax = juce::jmax (amax, x);
        for (int k = 0; k < numThird; ++k)
        {
            const double d = tb[(size_t) k] - ta[(size_t) k] - off;
            if (ch == 0) line += fmt ("%+5.1f", d);
            if (ta[(size_t) k] < amax - 25.0) continue;
            sum += d * d; ++n; worst = juce::jmax (worst, std::abs (d));
        }
    }
    const double rmsResp = std::sqrt (sum / juce::jmax (1, n));
    if (verbose)
    {
        std::printf ("  1/3 oct A L dB  "); for (auto x : a.transL) std::printf ("%5.0f", x);
        std::printf ("\n  1/3 oct B-A L   %s   (L+R rms %.1f, max %.1f)\n", line.c_str(), rmsResp, worst);
    }
    v.push_back ({ cs.label + ": averaged response", rmsResp <= 1.5, fmt ("rms %.1f dB max %.1f", rmsResp, worst) });

    // sine: envelope and sidebands
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& sa = ch == 0 ? a.sL : a.sR;
        const auto& sb = ch == 0 ? b.sL : b.sR;
        const char* c = ch == 0 ? "L" : "R";
        if (verbose)
            std::printf ("  sine %s: median dB A %6.1f B %6.1f  env depth dB A %5.1f B %5.1f  env freq Hz A %6.2f B %6.2f  side dB A %5.1f %5.1f %5.1f %5.1f %5.1f  B %5.1f %5.1f %5.1f %5.1f %5.1f\n",
                         c, sa.levelDb, sb.levelDb, sa.envDepth, sb.envDepth, sa.envFreq, sb.envFreq,
                         sa.side[0], sa.side[1], sa.side[2], sa.side[3], sa.side[4], sb.side[0], sb.side[1], sb.side[2], sb.side[3], sb.side[4]);
        const bool depthOk = std::abs (sb.envDepth - sa.envDepth) <= juce::jmax (1.5, 0.15 * sa.envDepth);
        const bool freqOk = sa.envDepth < 1.0 || ! sa.clear || std::abs (sb.envFreq / juce::jmax (1e-6, sa.envFreq) - 1.0) <= 0.05;
        v.push_back ({ cs.label + ": sine envelope " + c, depthOk && freqOk, fmt ("depth A %.1f B %.1f dB, freq A %.2f B %.2f Hz", sa.envDepth, sb.envDepth, sa.envFreq, sb.envFreq) });
        double ws = 0;
        for (int j = 0; j < 5; ++j)
            if (sa.side[(size_t) j] > -40.0 || sb.side[(size_t) j] > -40.0) ws = juce::jmax (ws, std::abs (sb.side[(size_t) j] - sa.side[(size_t) j]));
        v.push_back ({ cs.label + ": sidebands " + c, ws <= 3.0, fmt ("worst %.1f dB", ws) });
    }

    if (cs.spacingMs > 0)
    {
        auto pr = [&] (const char* side, const std::vector<Voice>& va, const std::vector<Voice>& vb)
        {
            for (size_t k = 0; k < juce::jmax (va.size(), vb.size()); ++k)
            {
                auto one = [] (const char* w, const std::vector<Voice>& vs, size_t k)
                {
                    if (k >= vs.size()) { std::printf ("    %s -\n", w); return; }
                    const auto& x = vs[k];
                    std::printf ("    %s centre %7.3f ms  depth %6.3f ms %6.3f Hz ph %+6.1f", w, x.centreMs, x.depthMs, x.freq, x.phase);
                    if (x.depth2Ms > 0) std::printf (" + %6.3f ms %6.3f Hz", x.depth2Ms, x.freq2);
                    std::printf ("  gain %+6.2f dB AM %5.3f %6.3f Hz ph %+6.1f\n", x.ampDb, x.am, x.amFreq, x.amPhase);
                };
                std::printf ("  %s voice %d\n", side, (int) k);
                one ("A", va, k); one ("B", vb, k);
            }
        };
        if (verbose)
        {
            std::printf ("  impulse train %.1f ms, voices L A %d B %d (bad %d / %d), R A %d B %d (bad %d / %d)\n", cs.spacingMs, a.nL, b.nL, a.badL, b.badL, a.nR, b.nR, a.badR, b.badR);
            pr ("L", a.vL, b.vL); pr ("R", a.vR, b.vR);
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto& va = ch == 0 ? a.vL : a.vR;
            const auto& vb = ch == 0 ? b.vL : b.vR;
            const int badB = ch == 0 ? b.badL : b.badR, badA = ch == 0 ? a.badL : a.badR;
            const char* c = ch == 0 ? "L" : "R";
            bool ok = va.size() == vb.size() && badB <= badA + 5;
            double wc = 0, wd = 0, wf = 0, wp = 0, wg = 0, wam = 0, wap = 0;
            for (size_t k = 0; ok && k < va.size(); ++k)
            {
                const auto& x = va[k]; const auto& y = vb[k];
                wc = juce::jmax (wc, std::abs (y.centreMs - x.centreMs));
                const double dd = std::abs (y.depthMs - x.depthMs);
                wd = juce::jmax (wd, dd / juce::jmax (0.03, x.depthMs));
                if (x.depthMs > 0.02) { wf = juce::jmax (wf, std::abs (y.freq / x.freq - 1.0)); wp = juce::jmax (wp, std::abs (wrapDeg (y.phase - x.phase))); }
                if (x.depth2Ms > 0.02 || y.depth2Ms > 0.02) wd = juce::jmax (wd, std::abs (y.depth2Ms - x.depth2Ms) / juce::jmax (0.03, x.depth2Ms));
                // AM close to 100 %: the voice vanishes in part of the cycle (mean gain and AM are
                // not measurable with the impulse train; the sine envelope covers it)
                if (x.am < 0.8)
                {
                    wg = juce::jmax (wg, std::abs (y.ampDb - x.ampDb));
                    wam = juce::jmax (wam, std::abs (y.am - x.am));
                }
                if (x.am > 0.05) wap = juce::jmax (wap, std::abs (wrapDeg (y.amPhase - x.amPhase)));
            }
            ok = ok && wc <= 0.05 && wd <= 0.08 && wf <= 0.02 && wp <= 12.0 && wg <= 0.5 && wam <= 0.03 && wap <= 15.0;
            if (cs.curve)
            {
                // depth over time (DELAY VIBRATO): every 0.25 s window
                double wcv = 0;
                std::string ca, cb;
                for (size_t k = 0; k < va.size() && k < vb.size(); ++k)
                    for (size_t j = 0; j < juce::jmin (va[k].depthCurve.size(), vb[k].depthCurve.size()); ++j)
                    {
                        if (cs.burstAt > 0.0 && std::abs ((double) j * 0.25 + 0.125 - cs.burstAt) < 0.25) continue;   // the burst itself
                        const double p = va[k].depthCurve[j], q = vb[k].depthCurve[j];
                        wcv = juce::jmax (wcv, std::abs (q - p) - juce::jmax (0.03, 0.15 * p));
                        if (k == 0) { ca += fmt (" %.2f", p); cb += fmt (" %.2f", q); }
                    }
                if (verbose && ch == 0) std::printf ("  depth ms per 0.25 s A%s\n                       B%s\n", ca.c_str(), cb.c_str());
                v.push_back ({ cs.label + ": depth over time " + c, wcv <= 0.0, fmt ("worst excess %.3f ms", wcv) });
                // the depth curve replaces the stationary fit (the depth changes on purpose)
                ok = va.size() == vb.size() && wc <= 0.05 && wf <= 0.02;
            }
            v.push_back ({ cs.label + ": voices " + c, ok, fmt ("n A %d B %d, centre %.3f ms, depth %.0f %%, freq %.1f %%, phase %.0f deg, gain %.2f dB, AM %.3f / %.0f deg",
                                                                (int) va.size(), (int) vb.size(), wc, 100 * wd, 100 * wf, wp, wg, wam, wap) });
        }
    }
    return v;
}

// ROM-side measurement grid for the reverb model (AB_GRID=1): RT60 per octave against REV TIME
// and HIGH, level, early taps and the energy fraction of the tail, per REV program
void grid (const juce::File& romFile)
{
    RomSide rom;
    if (! rom.open (romFile)) return;
    auto one = [&] (int prog, std::vector<Setting> set, const char* label)
    {
        const auto values = programValues (prog, set);
        Case cs { label, prog, set, Kind::Reverb };
        const auto m = measure (rom, cs, [&] { rom.recall (prog, values); });
        // tail fraction: energy from arrival + 20 ms
        rom.recall (prog, values);
        Sig L, R;
        rom.run (impulse ((int) (fs * 8.0)), L, R);
        double tot = 0, tail = 0;
        const size_t t0 = (size_t) ((m.arrival + 20.0) * fs / 1000.0);
        for (size_t i = 0; i < L.size(); ++i) { const double e = (double) L[i] * L[i] + (double) R[i] * R[i]; tot += e; if (i >= t0) tail += e; }
        std::printf ("%-28s lvl %5.1f %5.1f RT %5.2f |", label, m.levelL, m.levelR, m.rt);
        for (auto x : m.rtOct) std::printf (" %5.2f", x);
        std::printf (" | tail %5.1f dB |", 10 * std::log10 (tail / tot));
        auto pk = peaks (L, -12.0, 3), pr = peaks (R, -12.0, 3);
        for (auto& x : pk) std::printf (" L%.2f(%+.1f%s)", x.ms, x.dbRel, x.sign < 0 ? "-" : "");
        for (auto& x : pr) std::printf (" R%.2f(%+.1f%s)", x.ms, x.dbRel, x.sign < 0 ? "-" : "");
        double mx = 0; for (auto x : L) mx = juce::jmax (mx, (double) std::abs (x));
        std::printf (" peakL %.3f\n", mx / 0.25);
    };
    for (int p = 1; p <= 4; ++p)
    {
        for (float h = 0.1f; h < 1.05f; h += 0.1f)
            one (p, { { rev_time, 2.6f }, { rev_high, h } }, (programDef (p).name + " T2.6 H" + juce::String (h, 1)).toRawUTF8());
        for (float t : { 0.3f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 7.5f, 10.0f, 15.0f, 20.0f, 30.0f })
            one (p, { { rev_time, t }, { rev_high, 1.0f } }, (programDef (p).name + " H1.0 T" + juce::String (t, 1)).toRawUTF8());
    }
}

// early reflection patterns of the ROM mode (AB_GRID=3): taps of every ER program and TYPE at
// SIZE 1.0 (times in ms after DELAY), energy against LIVENESS and SIZE
void erPatterns (const juce::File& romFile)
{
    RomSide rom;
    if (! rom.open (romFile)) return;
    const char* types[4] = { "HALL", "RANDOM", "REVERSE", "PLATE" };
    for (int p : { 5, 6, 16, 17 })
        for (int t = 0; t < 4; ++t)
        {
            for (float live : { 10.0f, 5.0f, 0.0f })
            {
                const auto values = programValues (p, { { er_type, (float) t }, { er_size, 1.0f }, { er_live, live }, { er_delay, 0.1f }, { er_lpf, choiceValue (er_lpf, "THRU") } });
                rom.recall (p, values);
                Sig L, R;
                rom.run (impulse ((int) (fs * 0.6)), L, R);
                double el = 0, er = 0;
                for (size_t i = 0; i < L.size(); ++i) { el += (double) L[i] * L[i]; er += (double) R[i] * R[i]; }
                std::printf ("prog %2d %-8s LIVE %2.0f  energy L %5.1f R %5.1f dB\n", p, types[t], live, 10 * std::log10 (el / 0.0625), 10 * std::log10 (er / 0.0625));
                if (live != 10.0f && live != 0.0f) continue;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto& x = ch == 0 ? L : R;
                    std::printf ("   %c:", ch == 0 ? 'L' : 'R');
                    for (size_t i = 0; i < x.size(); ++i)
                        if (std::abs (x[i]) > 0.25f * 0.003f)
                            std::printf (" %.2f/%.3f", 1000.0 * ((double) i - 3.0) / fs, x[i] / 0.25);
                    std::printf ("\n");
                }
            }
        }
    // SIZE law
    for (float sz : { 0.5f, 2.0f, 5.0f, 10.0f, 20.0f })
    {
        const auto values = programValues (5, { { er_size, sz }, { er_live, 10.0f }, { er_delay, 0.1f } });
        rom.recall (5, values);
        Sig L, R;
        rom.run (impulse ((int) (fs * 1.6)), L, R);
        auto pk = peaks (L, -30.0, 40);
        std::printf ("ER1 HALL SIZE %4.1f: last tap %.1f ms, taps %d, first three", sz, pk.empty() ? 0.0 : pk.back().ms, (int) pk.size());
        for (size_t k = 0; k < 3 && k < pk.size(); ++k) std::printf (" %.2f", pk[k].ms);
        std::printf ("\n");
    }
}

// tail level calibration of the built-in reverb (AB_GRID=2): correction in dB that the B tail
// needs to have the energy of the ROM tail (early taps excluded), per program and REV TIME
void tailCalibration (const juce::File& romFile)
{
    RomSide rom;
    if (! rom.open (romFile)) return;
    BuiltinSide bi;
    const float tap1[4][2] = { { 0.258f, 0.243f }, { 0.199f, 0.183f }, { 0.238f, 0.222f }, { 0.346f, 0.331f } };
    const float tap2[4] = { 0.317f, 0.248f, 0.258f, 0.367f };
    for (int p = 1; p <= 4; ++p)
        for (float h : { 1.0f, 0.1f })
        {
            std::printf ("%-12s H%.1f:", programDef (p).name.toRawUTF8(), h);
            for (float t : { 0.3f, 0.5f, 1.0f, 1.5f, 2.0f, 2.6f, 3.0f, 4.0f, 5.0f, 7.5f, 10.0f, 15.0f, 20.0f, 30.0f, 50.0f, 99.0f })
            {
                if (h < 0.5f && t != 2.6f && t != 10.0f) continue;
                const auto values = programValues (p, { { rev_time, t }, { rev_high, h } });
                Sig L, R, l2, r2;
                const auto imp = impulse ((int) (fs * 10.0));
                rom.recall (p, values); rom.run (imp, L, R);
                bi.prepare (p, values); bi.run (imp, l2, r2);
                auto energy = [] (const Sig& x) { double e = 0; for (auto v : x) e += (double) v * v; return e / (0.25 * 0.25); };
                const double early = 0.5 * (tap1[p - 1][0] * tap1[p - 1][0] + tap1[p - 1][1] * tap1[p - 1][1]) + tap2[p - 1] * tap2[p - 1];
                const double ea = 0.5 * (energy (L) + energy (R)) - early, eb = 0.5 * (energy (l2) + energy (r2)) - early;
                std::printf (" T%g:%+.1f", t, 10.0 * std::log10 (juce::jmax (1e-9, ea) / juce::jmax (1e-9, eb)));
                if (std::getenv ("AB_DEBUG")) std::printf ("[A %.3f B %.3f e %.3f]", ea + early, eb + early, early);
            }
            std::printf ("\n");
        }
}

int run (const juce::File& romFile, bool verbose, const juce::String& only)
{
    RomSide rom;
    if (! rom.open (romFile)) { std::printf ("A/B bench: ROM not readable\n"); return 1; }
    BuiltinSide bi;
    int failures = 0, checks = 0;
    std::printf ("\n=== A/B bench: built-in engine (B) vs ROM mode (A), 31.25 kHz ===\n");
    for (const auto& cs : makeCases (verbose))
    {
        if (only.isNotEmpty() && ! juce::String (cs.label).containsIgnoreCase (only)) continue;
        const auto values = programValues (cs.prog, cs.set);
        const auto a = measure (rom, cs, [&] { rom.recall (cs.prog, values); });
        const auto b = measure (bi, cs, [&] { bi.prepare (cs.prog, values); }, a.nL, a.nR);
        for (const auto& v : (cs.kind == Kind::Mod ? compareMod (cs, a, b, verbose)
                              : cs.kind == Kind::Pitch ? comparePitch (cs, a, b, verbose)
                              : cs.kind == Kind::Trig ? compareTrig (cs, a, b, verbose) : compare (cs, a, b, verbose)))
        {
            ++checks;
            if (! v.ok) ++failures;
            if (! verbose || ! v.ok)
                std::printf ("A/B %-46s %s %s\n", v.what.c_str(), v.ok ? "ok" : "OUT", v.detail.c_str());
        }
    }
    std::printf ("A/B bench: %d checks, %d outside tolerance\n", checks, failures);
    return failures;
}
}
