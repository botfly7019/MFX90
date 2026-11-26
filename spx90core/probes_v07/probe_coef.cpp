#include "Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
using namespace spx90;
static std::vector<uint8_t> rom;
int main (int argc, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    rom.assign ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    m.runCpu (31250);
    int prog = atoi (argv[2]), idx = atoi (argv[3]);
    int s0 = atoi (argv[4]), s1 = atoi (argv[5]);
    for (int a = 6; a < argc; ++a) {
        int v = atoi (argv[a]);
        uint8_t* r = m.ram(); int n = 30 + prog, base = 0x5400 + (n - 31) * 0x28;
        for (int i = 0; i < 0x28; ++i) r[base + i] = rom[0x1200 + (prog - 1) * 0x28 + i];
        r[base + 0x10 + 2 * idx] = (v >> 8) & 0xFF; r[base + 0x11 + 2 * idx] = v & 0xFF;
        int sum = 0; for (int i = 0x10; i < 0x27; ++i) sum += r[base + i]; r[base + 0x27] = (uint8_t) ~sum;
        r[0x5007] = (uint8_t) n; m.callRoutine (0xCBAC); m.callRoutine (0xC4B8); m.runCpu (40000);
        printf ("%5d:", v);
        for (int s = s0; s <= s1; ++s) { double c = m.dsp().coefficient (s); printf (" %8.5f", c); }
        printf ("   adr:");
        for (int s = s0; s <= s1; ++s) printf (" %04X", m.dsp().address (s));
        printf ("\n");
    }
}
