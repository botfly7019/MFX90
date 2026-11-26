#include "Spx90.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <vector>
using namespace spx90;
static int gS = 0; static bool on = false;
static void obs (void*, const uint8_t* f) { if (on) printf ("%6d %s reg %02X = %02X\n", gS, ((f[0] << 8) | f[1]) == 0x40 ? "MOD" : "DSP", f[2], f[3]); }
int main (int, char** argv) {
    std::ifstream fi (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (fi)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF);
    m.setFrameObserver (obs, nullptr);
    m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double l, r;
    m.ram()[0x5007] = (uint8_t) atoi (argv[2]); m.setKeyRow (0, 0xFE);
    for (int i = 0; i < 25000; ++i) { if (i == 2200) m.setKeyRow (0, 0xFF); m.process (0, l, r); }
    printf ("LCD [%s]\n", m.lcdLine (0).c_str());
    on = true;
    // loud burst at 1000..3000 (trigger by level), silence otherwise
    double bp = 0, bi = 0;
    for (gS = 0; gS < 40000; ++gS) {
        // a quiet tone all the time (-40 dB) and a loud burst at 1000..3000
        double x = 0.005 * std::sin (gS * 0.05) + ((gS >= 1000 && gS < 3000) ? 0.5 * std::sin (gS * 0.05) : 0.0);
        m.process (x, l, r); bp = std::max (bp, std::fabs (l)); bi = std::max (bi, std::fabs (x));
        if (gS % 500 == 499) { printf ("   %5d in %.3f out %.4f ch8 %.3f ch9 %.3f\n", gS, bi, bp, m.mod().value (8), m.mod().value (9)); bp = bi = 0; }
    }
}
