#include "Spx90.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <vector>
using namespace spx90;
int main (int, char** argv) {
    std::ifstream fi (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (fi)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double l, r;
    auto run = [&] (int n) { for (int i = 0; i < n; ++i) m.process (0, l, r); };
    auto tap = [&] (int row, int bit) { m.setKeyRow (row, (uint8_t) ~(1 << bit)); run (2200); m.setKeyRow (row, 0xFF); run (2200); };
    m.ram()[0x5007] = 18; tap (0, 0); run (20000);
    // recall shows TRG LEVEL already
    for (int k = 0; k < 70; ++k) {
        uint16_t w = (uint16_t) ((m.ram()[0x4AC0 + 124] << 8) | m.ram()[0x4AC1 + 124]);
        printf ("[%s] coef62 %04X\n", m.lcdLine (1).c_str(), w);
        tap (0, 5);   // -1
    }
}
