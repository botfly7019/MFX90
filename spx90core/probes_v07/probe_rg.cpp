#include "Spx90.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <vector>
#include <random>
using namespace spx90;
static std::vector<uint8_t> rom;
int main (int argc, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    rom.assign ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    m.runCpu (31250);
    int prog = 20; std::vector<std::pair<int,int>> w;
    for (int a = 2; a + 1 < argc; a += 2) w.push_back ({ atoi (argv[a]), atoi (argv[a + 1]) });
    uint8_t* r = m.ram(); int n = 30 + prog, base = 0x5400 + (n - 31) * 0x28;
    for (int i = 0; i < 0x28; ++i) r[base + i] = rom[0x1200 + (prog - 1) * 0x28 + i];
    for (auto [i, v] : w) { r[base + 0x10 + 2 * i] = (v >> 8) & 0xFF; r[base + 0x11 + 2 * i] = v & 0xFF; }
    int sum = 0; for (int i = 0x10; i < 0x27; ++i) sum += r[base + i]; r[base + 0x27] = (uint8_t) ~sum;
    r[0x5007] = (uint8_t) n; m.callRoutine (0xCBAC); m.callRoutine (0xC4B8); m.runCpu (6000);
    double l, rr; for (int i = 0; i < 4000; ++i) m.process (0, l, rr);
    m.dsp().clearMemory();
    std::mt19937 g (3); std::uniform_real_distribution<double> u (-0.1, 0.1);
    double e = 0; int cnt = 0;
    for (int i = 0; i < 31250 * 3; ++i) {
        double x = (i >= 3125 && i < 3125 + 1875) ? u (g) : 0.0;
        m.process (x, l, rr); e += l * l; if (++cnt == 625) { printf ("%5d %6.1f\n", (i - 3125 - 1875) * 1000 / 31250, 10 * std::log10 (e / cnt + 1e-20)); e = 0; cnt = 0; }
    }
}
