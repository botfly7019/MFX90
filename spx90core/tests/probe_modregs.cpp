#include "Spx90.h"
#include <cstdio>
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
    for (int i = 0; i < 31250; ++i) { if (i == 2200) m.setKeyRow (0, 0xFF); m.process (0, l, r); }
    printf ("[%s]\nrow:", m.lcdLine (0).c_str());
    for (int row = 1; row < 16; ++row) printf ("  %X", row); printf ("\n");
    for (int c = 0; c < 16; ++c) { printf ("ch%X:", c); for (int row = 1; row < 16; ++row) printf (" %02X", m.mod().reg (row, c)); printf ("\n"); }
    const uint8_t* img = m.ram() + 0x4900;
    for (int i = 0; i < 64; ++i) if (img[2 * 64 + i] & 0x10) printf ("latch step %d p0 %02X p2 %02X\n", i, img[i], img[128 + i]);
}
