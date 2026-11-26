#include "Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
using namespace spx90;
static uint8_t regs[256], key[16]; static int sel = 0;
static std::vector<int> log4022;
static void obs (void*, const uint8_t* f) {
    if (((f[0] << 8) | f[1]) != 0x0040) return;
    regs[f[2]] = f[3];
    if (f[2] == 1) sel = f[3] & 15;
    if (f[2] == 2) key[sel] = f[3] & 1;
}
int main (int, char** argv) {
    std::ifstream fi (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (fi)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF);
    m.setFrameObserver (obs, nullptr);
    m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double l, r;
    for (int p = 1; p <= 30; ++p) {
        m.ram()[0x5007] = (uint8_t) p; m.setKeyRow (0, 0xFE);
        for (int i = 0; i < 25000; ++i) { if (i == 2200) m.setKeyRow (0, 0xFF); m.process (0, l, r); }
        printf ("%2d:", p);
        for (int c = 0; c < 16; ++c) if (regs[0x40 + c] & 0x40) printf ("  ch%X m%02X k%d C%02X 5%02X E%02X F%02X D%02X", c, regs[0x40 + c], key[c], regs[0xC0 + c], regs[0x50 + c], regs[0xE0 + c], regs[0xF0 + c], regs[0xD0 + c]);
        printf ("\n");
    }
}
