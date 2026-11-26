#include "Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
using namespace spx90;
static std::vector<uint8_t> rom;
static Spx90* boot() {
    auto* m = new Spx90(); m->setKeyRow (0, 0xEF); m->setKeyRow (1, 0xBF); m->loadRom (rom);
    for (int t = 0; t < 60; ++t) { m->runCpu (1563); if (t == 10) { m->setKeyRow (0, 0xFF); m->setKeyRow (1, 0xFF); } }
    m->runCpu (31250);
    return m;
}
static void press (Spx90* m, int row, int bit) { m->setKeyRow (row, (uint8_t) ~(1 << bit)); m->runCpu (2200); m->setKeyRow (row, 0xFF); m->runCpu (2200); }
int main (int argc, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    rom.assign ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    int prog = atoi (argv[2]), idx = atoi (argv[3]), page = atoi (argv[4]);
    Spx90* m = boot();
    for (int a = 5; a < argc; ++a) {
        int val = atoi (argv[a]);
        uint8_t* r = m->ram(); int n = 30 + prog, base = 0x5400 + (n - 31) * 0x28;
        for (int i = 0; i < 0x28; ++i) r[base + i] = rom[0x1200 + (prog - 1) * 0x28 + i];
        r[base + 0x10 + 2 * idx] = (val >> 8) & 0xFF; r[base + 0x11 + 2 * idx] = val & 0xFF;
        int sum = 0; for (int i = 0x10; i < 0x27; ++i) sum += r[base + i]; r[base + 0x27] = (uint8_t) ~sum;
        r[0x5007] = (uint8_t) n; m->callRoutine (0xCBAC); m->callRoutine (0xC4B8); m->runCpu (6000);
        for (int p = 0; p <= page; ++p) press (m, 0, 7);
        printf ("%5d -> [%s]\n", val, m->lcdLine (1).c_str());
    }
}
