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
static void press (Spx90* m, int row, int bit) { m->setKeyRow (row, (uint8_t) ~(1 << bit)); m->runCpu (3125); m->setKeyRow (row, 0xFF); m->runCpu (3125); }
static std::string st (Spx90* m) {
    uint8_t* r = m->ram(); char b[256];
    // sample blink over 1 s
    int on = 0; for (int i = 0; i < 20; ++i) { m->runCpu (1563); if (r[0x401F]) ++on; }
    snprintf (b, sizeof b, "5007=%2d LED=%02X 4262=%02X blink=%2d/20 frames=%ld [%s][%s]", r[0x5007], r[0x4021], r[0x4262], on, m->framesReceived(), m->lcdLine (0).c_str(), m->lcdLine (1).c_str());
    return b;
}
int main (int argc, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    rom.assign ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    for (int bit = 0; bit < 8; ++bit) {
        Spx90* m = boot();
        printf ("== row1 bit%d\n  boot      %s\n", bit, st (m).c_str());
        press (m, 1, bit); printf ("  press     %s\n", st (m).c_str());
        press (m, 1, bit); printf ("  press2    %s\n", st (m).c_str());
        // after memory up (preview) then this key
        delete m; m = boot();
        press (m, 0, 2); press (m, 0, 2); printf ("  memup x2  %s\n", st (m).c_str());
        press (m, 1, bit); printf ("  +key      %s\n", st (m).c_str());
        delete m;
    }
}
