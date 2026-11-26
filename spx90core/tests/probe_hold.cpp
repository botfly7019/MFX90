#include "Spx90.h"
#include <cstdio>
#include <fstream>
#include <vector>
using namespace spx90;
int main (int, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    m.runCpu (31250);
    uint8_t* r = m.ram();
    m.setKeyRow (0, (uint8_t) ~0x20);   // hold -1
    for (int i = 0; i < 12; ++i) { m.runCpu (3125); printf ("hold -1 %4d ms [%s]\n", (i + 1) * 100, m.lcdLine (1).c_str()); }
    m.setKeyRow (0, 0xFF); m.runCpu (6250);
    printf ("5007=%d 5008=%d\n", r[0x5007], r[0x5008]);
    auto press = [&] (int row, int bit) { m.setKeyRow (row, (uint8_t) ~(1 << bit)); m.runCpu (2500); m.setKeyRow (row, 0xFF); m.runCpu (2500); };
    press (0, 2); press (0, 2); printf ("after memup x2: 5007=%d 5008=%d LED %02X\n", r[0x5007], r[0x5008], r[0x4021]);
    press (0, 0); printf ("after recall: 5007=%d 5008=%d LED %02X [%s][%s]\n", r[0x5007], r[0x5008], r[0x4021], m.lcdLine (0).c_str(), m.lcdLine (1).c_str());
    press (0, 4); printf ("balance: LED %02X [%s]\n", r[0x4021], m.lcdLine (1).c_str());
    press (0, 4); printf ("balance2: LED %02X [%s]\n", r[0x4021], m.lcdLine (1).c_str());
    press (0, 7); printf ("param: LED %02X [%s]\n", r[0x4021], m.lcdLine (1).c_str());
    press (0, 2); press (0, 3); printf ("memup+store(30->?): 5007=%d LED %02X [%s][%s]\n", r[0x5007], r[0x4021], m.lcdLine (0).c_str(), m.lcdLine (1).c_str());
    // MIDI program change 5 on channel 1
    m.midiIn (0xC0); m.midiIn (0x04); m.runCpu (6250);
    printf ("midi pc 5: 5007=%d 5008=%d [%s]\n", r[0x5007], r[0x5008], m.lcdLine (0).c_str());
}
