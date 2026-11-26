#include "Spx90.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <vector>
using namespace spx90;
int main (int, char** argv) {
    std::ifstream fi (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (fi)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double l, r;
    m.ram()[0x5007] = (uint8_t) atoi (argv[2]); m.setKeyRow (0, 0xFE);
    for (int i = 0; i < 31250; ++i) { if (i == 2200) m.setKeyRow (0, 0xFF); m.process (0.1 * std::sin (i * 0.09), l, r); }
    printf ("[%s]\n", m.lcdLine (0).c_str());
    double sl = 0, sr = 0; int n = 0;
    for (int i = 0; i < 31250 * 3; ++i) {
        m.process (0.1 * std::sin (i * 0.09), l, r); sl += l * l; sr += r * r;
        if (++n == 3125) { printf ("%5.2f s  L %6.1f dB  R %6.1f dB\n", i / 31250.0, 10 * std::log10 (sl / n + 1e-12), 10 * std::log10 (sr / n + 1e-12)); sl = sr = 0; n = 0; }
    }
}
