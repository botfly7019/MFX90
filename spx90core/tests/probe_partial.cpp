#include "Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
using namespace spx90;
static int bank = 0, addr = 0, hi = 0, gS = 0, lim = 0;
static void obs (void*, const uint8_t* f) {
    if (((f[0] << 8) | f[1]) != 0x0080 || gS > lim) return;
    switch (f[2]) { case 5: bank = f[3]; printf ("%5d bank %d\n", gS, bank); break; case 4: addr = f[3] & 63; printf ("%5d step %d\n", gS, addr); break; case 7: hi = f[3]; break;
        case 6: if (bank < 5) printf ("%5d   plane%d[%2d] = %02X\n", gS, bank, addr, f[3]); else printf ("%5d   %s[%2d] = %02X%02X\n", gS, bank == 6 ? "ADR" : "COEF", addr, hi, f[3]); addr = (addr + 1) & 63; break; }
}
int main (int, char** argv) {
    std::ifstream fi (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (fi)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double l, r; for (int i = 0; i < 31250; ++i) m.process (0, l, r);
    lim = atoi (argv[3]);
    m.ram()[0x5007] = (uint8_t) atoi (argv[2]); m.setKeyRow (0, 0xFE);
    m.setFrameObserver (obs, nullptr);
    for (gS = 0; gS < 31250; ++gS) { if (gS == 2200) m.setKeyRow (0, 0xFF); m.process (0, l, r); }
}
