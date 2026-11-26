#include "Spx90.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <vector>
using namespace spx90;
int main (int argc, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double ph = 0; double l, r;
    for (int i = 0; i < 31250; ++i) { m.process (0.075 * std::sin (ph), l, r); ph += 2 * M_PI * 200 / 31250; }
    if (argc > 3) {   // start from another program
        m.ram()[0x5007] = (uint8_t) atoi (argv[3]); m.setKeyRow (0, 0xFE);
        for (int i = 0; i < 31250; ++i) { if (i == 2200) m.setKeyRow (0, 0xFF); m.process (0.075 * std::sin (ph), l, r); ph += 2 * M_PI * 200 / 31250; }
    }
    int target = atoi (argv[2]);
    m.ram()[0x5007] = (uint8_t) target;
    m.setKeyRow (0, 0xFE);
    long fr0 = m.framesReceived();
    int lastD0 = -1, lastD1 = -1, lastC0 = -1; long lastFr = fr0;
    double pk = 0; int pkAt = 0;
    for (int i = 0; i < 31250; ++i) {
        if (i == 2200) m.setKeyRow (0, 0xFF);
        m.process (0.075 * std::sin (ph), l, r); ph += 2 * M_PI * 200 / 31250;
        int d0 = m.mod().reg (0xD, 0), d1 = m.mod().reg (0xD, 1), c0 = m.mod().reg (0xC, 0) | (m.mod().reg (0xC, 1) << 8);
        long fr = m.framesReceived();
        double a = std::max (std::fabs (l), std::fabs (r));
        if (d0 != lastD0 || d1 != lastD1 || c0 != lastC0 || (fr - lastFr) > 50) {
            printf ("%6d smp  frames +%5ld  D0 %02X D1 %02X  C0/C1 %04X  ctl01 %02X ctl02 %02X  out %.3f\n", i, fr - fr0, d0, d1, c0, m.mod().reg (0, 1), m.mod().reg (0, 2), a);
            lastD0 = d0; lastD1 = d1; lastC0 = c0; lastFr = fr;
        }
        if (a > pk) { pk = a; pkAt = i; }
        static double bp = 0; bp = std::max (bp, a); if (i % 256 == 255) { if (getenv ("PROFILE")) printf ("   %5d..%5d peak %.3f clr %d\n", i - 255, i, bp, (int) m.dsp().isClearing()); bp = 0; }
    }
    printf ("peak %.3f at %d\n", pk, pkAt);
}
