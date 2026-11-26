#include "../src/Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
using namespace spx90;
static std::vector<uint8_t> rom;
static Spx90* boot() {
    auto* m = new Spx90(); m->setKeyRow (0, 0xEF); m->setKeyRow (1, 0xBF); m->loadRom (rom);
    for (int t = 0; t < 60; ++t) { m->runCpu (1563); if (t == 10) { m->setKeyRow (0, 0xFF); m->setKeyRow (1, 0xFF); } }
    return m;
}
int main (int argc, char** argv) {
    std::ifstream f (argc > 1 ? argv[1] : "spx90.bin", std::ios::binary);
    rom.assign ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90* base = boot();
    printf ("start  [%s] [%s] mem 5007=%d\n", base->lcdLine (0).c_str(), base->lcdLine (1).c_str(), base->ram()[0x5007]);
    for (int row = 0; row < 2; ++row)
        for (int bit = 0; bit < 8; ++bit) {
            Spx90* m = boot();
            m->setKeyRow (row, (uint8_t) ~(1 << bit)); m->runCpu (3125);
            m->setKeyRow (row, 0xFF); m->runCpu (6250);
            std::string a = m->lcdLine (0), b = m->lcdLine (1);
            // second press to see repeated behaviour
            m->setKeyRow (row, (uint8_t) ~(1 << bit)); m->runCpu (3125); m->setKeyRow (row, 0xFF); m->runCpu (6250);
            printf ("row %d bit %d: [%s] [%s]  -> 2nd [%s] [%s]  prog 5007=%d\n", row, bit, a.c_str(), b.c_str(), m->lcdLine (0).c_str(), m->lcdLine (1).c_str(), m->ram()[0x5007]);
            delete m;
        }
}
