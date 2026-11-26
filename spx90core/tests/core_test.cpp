// Offline test of the C++ SPX90 core: boots the user-supplied ROM, recalls programs with
// edited parameters (same trick as recall_with.py) and repeats the validate4.py checks.
#include "../src/Spx90.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <vector>
using namespace spx90;

static std::vector<uint8_t> readFile (const char* path)
{
    std::ifstream f (path, std::ios::binary);
    return std::vector<uint8_t> ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
}

static void recall (Spx90& m, const std::vector<uint8_t>& rom, int prog, const std::map<int, int>& words)
{
    uint8_t* r = m.ram();
    const int n = 30 + prog, base = 0x5400 + (n - 31) * 0x28;
    for (int i = 0; i < 0x28; ++i) r[base + i] = rom[(std::size_t) (0x1200 + (prog - 1) * 0x28 + i)];
    for (auto [idx, val] : words) { r[base + 0x10 + 2 * idx] = (uint8_t) ((val >> 8) & 0xFF); r[base + 0x11 + 2 * idx] = (uint8_t) (val & 0xFF); }
    int sum = 0; for (int i = 0x10; i < 0x27; ++i) sum += r[base + i];
    r[base + 0x27] = (uint8_t) ~sum;
    r[0x5007] = (uint8_t) n;
    m.callRoutine (0xCBAC); m.callRoutine (0xC4B8);
    m.runCpu (6000);
    // the output gains of the fixed MOD channels ramp with the audio clock: let them settle
    double ol, orr; for (int i = 0; i < 4000; ++i) m.process (0.0, ol, orr);
}

static std::vector<double> runAudio (Spx90& m, const std::vector<double>& in, std::vector<double>* outR = nullptr)
{
    std::vector<double> L (in.size()); if (outR) outR->resize (in.size());
    for (std::size_t i = 0; i < in.size(); ++i) { double l, rr; m.process (in[i], l, rr); L[i] = l; if (outR) (*outR)[i] = rr; }
    return L;
}

static void taps (const char* label, const std::vector<double>& s, double thr = 0.05)
{
    double mx = 0; for (double v : s) mx = std::max (mx, std::fabs (v));
    printf ("%s:", label); int k = 0;
    for (std::size_t i = 0; i < s.size() && k < 4; ++i) if (std::fabs (s[i]) > thr * mx) { printf (" (%zu, %.3f)", i, s[i]); ++k; }
    printf ("\n");
}

// strongest frequency (0.5 Hz grid around candidates) via Goertzel over a Hann window
static double peakFreq (const std::vector<double>& s, double f0, double f1)
{
    const std::size_t a = 4000, n = s.size() - a; double best = 0, bf = 0;
    for (double f = f0; f <= f1; f += 0.5)
    {
        double w = 2 * M_PI * f / Spx90::kSampleRate, re = 0, im = 0;
        for (std::size_t i = 0; i < n; ++i) { double h = 0.5 - 0.5 * std::cos (2 * M_PI * i / (n - 1)); re += h * s[a + i] * std::cos (w * i); im += h * s[a + i] * std::sin (w * i); }
        double p = re * re + im * im; if (p > best) { best = p; bf = f; }
    }
    return bf;
}

int main (int argc, char** argv)
{
    auto rom = readFile (argc > 1 ? argv[1] : "spx90.bin");
    Spx90 m;
    if (! m.loadRom (rom)) { printf ("bad ROM size\n"); return 1; }
    // boot until the LCD shows the first program page
    for (int i = 0; i < 400; ++i) { m.runCpu (1000); if (m.lcdLine (1).find ("REV TIME") != std::string::npos || m.lcdLine (0).find ("REV TIME") != std::string::npos) break; }
    printf ("LCD: [%s] [%s]  frames %ld\n", m.lcdLine (0).c_str(), m.lcdLine (1).c_str(), m.framesReceived());

    std::vector<double> imp (300, 0.0); imp[0] = 0.5;
    recall (m, rom, 30, {}); m.dsp().clearMemory(); taps ("PEQ flat L", runAudio (m, imp));
    std::vector<double> imp2 (6600, 0.0); imp2[0] = 0.5; std::vector<double> R;
    recall (m, rom, 7, {}); m.dsp().clearMemory(); auto L = runAudio (m, imp2, &R); taps ("DELAY L", L); taps ("DELAY R", R);

    std::vector<double> sine (16000); for (std::size_t i = 0; i < sine.size(); ++i) sine[i] = 0.3 * std::sin (2 * M_PI * 440 * i / Spx90::kSampleRate);
    struct P { int prog; std::map<int, int> w; const char* label; double lo, hi; };
    std::vector<P> ps = { { 21, { { 2, 12 } }, "PITCH A +12 (exp 880)", 800, 960 }, { 21, { { 2, -7 } }, "PITCH A -7 (exp 293.7)", 250, 340 },
                          { 23, { { 2, 12 }, { 3, 0 }, { 5, -12 }, { 6, 0 } }, "PITCH C L+12 (exp 880)", 800, 960 },
                          { 24, { { 2, 7 } }, "PITCH D +7 (exp 659.3)", 600, 720 } };
    for (auto& p : ps)
    {
        recall (m, rom, p.prog, p.w); m.dsp().clearMemory();
        auto o = runAudio (m, sine, &R);
        printf ("%-26s L %.1f Hz  R %.1f Hz\n", p.label, peakFreq (o, p.lo, p.hi), p.prog == 23 ? peakFreq (R, 180, 260) : peakFreq (R, p.lo, p.hi));
    }
    // RT60 of REV 1
    recall (m, rom, 1, {}); m.dsp().clearMemory();
    std::vector<double> x (50000, 0.0); x[10] = 0.5;
    auto rv = runAudio (m, x);
    std::vector<double> edc (rv.size()); double tot = 0;
    for (std::size_t i = rv.size(); i-- > 0;) { tot += rv[i] * rv[i]; edc[i] = tot; }
    double t5 = 0, t25 = 0;
    for (std::size_t i = 0; i < edc.size(); ++i) { double db = 10 * std::log10 (edc[i] / edc[0] + 1e-30); if (! t5 && db <= -5) t5 = i / Spx90::kSampleRate; if (! t25 && db <= -25) { t25 = i / Spx90::kSampleRate; break; } }
    printf ("REV 1 HALL RT60 (T20) %.2f s\n", 3 * (t25 - t5));
    return 0;
}
