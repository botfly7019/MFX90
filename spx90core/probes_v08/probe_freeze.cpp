// FREEZE A / B in ROM mode through the panel: RECORD page, key, input, PLAY page, key.
// probe_freeze rom prog recordKeyBit [word value ...]   (bit 6 = +1, 5 = -1)
#include "common.h"
#include <string>
static void press (Spx90& m, int bit, double* inPhase, std::vector<double>* out)
{
    m.setKeyRow (bit >= 8 ? 1 : 0, (uint8_t) ~(1 << (bit & 7)));
    double l, r;
    for (int i = 0; i < 2200; ++i) { m.process (inPhase ? 0.1 * std::sin (*inPhase += 2 * M_PI * 440 / 31250) : 0.0, l, r); if (out) out->push_back (l); }
    m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF);
    for (int i = 0; i < 2200; ++i) { m.process (inPhase ? 0.1 * std::sin (*inPhase += 2 * M_PI * 440 / 31250) : 0.0, l, r); if (out) out->push_back (l); }
}
int main (int argc, char** argv)
{
    Probe p; if (! p.boot (argv[1])) return 1;
    const int prog = std::atoi (argv[2]), bit = std::atoi (argv[3]);
    p.recall (prog, parseWords (argc, argv, 4));
    double ph = 0, l, r;
    press (p.m, 7, nullptr, nullptr); press (p.m, 7, nullptr, nullptr);       // -> RECORD page
    std::printf ("page: [%s] [%s]\n", p.m.lcdLine (0).c_str(), p.m.lcdLine (1).c_str());
    std::vector<double> rec;
    if (bit == 99)
    {
        // FOOT TRIGGER on, REC READY with -1, then the MEMORY TRIGGER jack records
        press (p.m, 14, &ph, nullptr);
        press (p.m, 5, &ph, nullptr);
        std::printf ("armed: [%s] [%s] leds %02x\n", p.m.lcdLine (0).c_str(), p.m.lcdLine (1).c_str(), p.m.leds());
        press (p.m, 8, &ph, &rec);
    }
    else press (p.m, bit, &ph, &rec);
    std::printf ("after key: [%s] [%s]\n", p.m.lcdLine (0).c_str(), p.m.lcdLine (1).c_str());
    for (int i = 0; i < 31250; ++i) { p.m.process (0.1 * std::sin (ph += 2 * M_PI * 440 / 31250), l, r); }
    std::printf ("after 1 s input: [%s] [%s]\n", p.m.lcdLine (0).c_str(), p.m.lcdLine (1).c_str());
    for (int i = 0; i < 6250; ++i) p.m.process (0.0, l, r);
    press (p.m, 7, nullptr, nullptr); press (p.m, 7, nullptr, nullptr);       // -> PLAY page
    std::printf ("page: [%s] [%s]\n", p.m.lcdLine (0).c_str(), p.m.lcdLine (1).c_str());
    std::vector<double> out;
    press (p.m, 6, nullptr, &out);
    for (int i = 0; i < 31250; ++i) { p.m.process (0.0, l, r); out.push_back (l); }
    // envelope in 20 ms frames and zero-crossing frequency of the playback
    for (size_t k = 0; k + 625 <= out.size(); k += 625)
    {
        double e = 0; int zc = 0;
        for (size_t i = k; i < k + 625; ++i) { e += out[i] * out[i]; if (i > k && (out[i - 1] < 0) != (out[i] < 0)) ++zc; }
        std::printf ("%4d:%5.1f/%3.0fHz ", (int) (k / 31.25), 10 * std::log10 (e / 625 / 0.005 + 1e-20), zc * 31250.0 / 625 / 2);
        if ((k / 625) % 8 == 7) std::printf ("\n");
    }
    std::printf ("\n");
}
