#include "../src/Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
using namespace spx90;
int main (int argc, char** argv) {
    std::ifstream f (argc > 1 ? argv[1] : "spx90.bin", std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    auto show = [&] (const char* tag) { uint8_t* r = m.ram();
        printf ("%-14s mem %2d  401F..21: %02X %02X %02X  4262: %02X  [%s]\n", tag, r[0x5007], r[0x401F], r[0x4020], r[0x4021], r[0x4262], m.lcdLine (0).c_str()); };
    show ("boot");
    auto press = [&] (int row, int bit) { m.setKeyRow (row, (uint8_t) ~(1 << bit)); m.runCpu (3125); m.setKeyRow (row, 0xFF); m.runCpu (6250); };
    for (int k = 0; k < 11; ++k) press (0, 2);
    show ("mem up x11");
    press (1, 1); show ("row1 bit1"); press (1, 1); show ("row1 bit1 again");
    for (int b = 2; b < 7; ++b) { press (1, b); char t[20]; snprintf (t, 20, "row1 bit%d", b); show (t); }
    press (0, 1); show ("mem down");
}
