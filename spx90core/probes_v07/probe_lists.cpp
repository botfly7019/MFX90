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
static void recall (Spx90* m, int prog) { m->ram()[0x5007] = (uint8_t) prog; m->callRoutine (0xCBAC); m->callRoutine (0xC4B8); m->runCpu (6000); }
int main (int argc, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    rom.assign ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    int prog = atoi (argv[2]), page = atoi (argv[3]), steps = atoi (argv[4]), dir = atoi (argv[5]);
    Spx90* m = boot();
    recall (m, prog);
    for (int p = 0; p <= page; ++p) press (m, 0, 7);
    printf ("[%s]\n", m->lcdLine (1).c_str());
    for (int s = 0; s < steps; ++s) { press (m, 0, dir > 0 ? 6 : 5); printf ("[%s]\n", m->lcdLine (1).c_str()); }
}
