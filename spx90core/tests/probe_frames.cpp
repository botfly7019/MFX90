#include "Spx90.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <vector>
using namespace spx90;
static int gSample = 0, gBank = 0, gAddr = 0;
static void obs (void*, const uint8_t* f) {
    int dev = (f[0] << 8) | f[1];
    if (dev == 0x0080) {
        if (f[2] == 5) gBank = f[3];
        if (f[2] == 4) gAddr = f[3];
        if (f[2] == 4 || f[2] == 5) printf ("%6d DSP bank %d start %d\n", gSample, gBank, gAddr);
    } else printf ("%6d MOD reg %02X = %02X\n", gSample, f[2], f[3]);
}
int main (int, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double l, r; for (int i = 0; i < 31250; ++i) m.process (0, l, r);
    m.ram()[0x5007] = (uint8_t) atoi (argv[2]);
    m.setKeyRow (0, 0xFE);
    m.setFrameObserver (obs, nullptr);
    for (gSample = 0; gSample < 31250; ++gSample) { if (gSample == 2200) m.setKeyRow (0, 0xFF); m.process (0, l, r); }
}
