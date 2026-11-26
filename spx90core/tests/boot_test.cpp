#include "../src/Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
using namespace spx90;
int main (int argc, char** argv) {
    std::ifstream f (argc > 1 ? argv[1] : "spx90.bin", std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90 m;
    m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF);   // keys held at power-on: memory initialize
    m.loadRom (rom);
    for (int t = 0; t < 120; ++t) {
        m.runCpu (1563);   // 50 ms steps
        if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); }
        if (t % 10 == 9) printf ("%4d ms [%s] [%s]\n", (t + 1) * 50, m.lcdLine (0).c_str(), m.lcdLine (1).c_str());
    }
    // second power-on with the same RAM (battery-backed): should boot normally
    std::vector<uint8_t> ram (m.ram() + 0x4000, m.ram() + 0x6000);
    Spx90 m2; m2.loadRom (rom);
    for (int i = 0; i < 0x2000; ++i) m2.ram()[0x4000 + i] = ram[(size_t) i];
    // reset() cleared RAM in loadRom; copy again then restart CPU only
    m2.cpu().reset();
    for (int t = 0; t < 60; ++t) { m2.runCpu (1563); if (t % 10 == 9) printf ("reboot %4d ms [%s] [%s]\n", (t + 1) * 50, m2.lcdLine (0).c_str(), m2.lcdLine (1).c_str()); }
}
