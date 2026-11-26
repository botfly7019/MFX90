#include "Spx90.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
using namespace spx90;
static uint8_t img[0x240]; static int bank = 0, addr = 0, hi = 0, gS = 0;
static std::vector<std::pair<int, std::vector<uint8_t>>> hist;
static void obs (void*, const uint8_t* f) {
    if (((f[0] << 8) | f[1]) != 0x0080) { if (f[2] == 0xD0 || f[2] == 0xD1 || f[2] == 2) hist.push_back ({ -gS - 1 - (f[2] << 20) - (f[3] << 12), {} }); return; }
    switch (f[2]) { case 5: bank = f[3]; break; case 4: addr = f[3] & 63; break; case 7: hi = f[3]; break;
        case 6: if (bank < 5) img[bank * 64 + addr] = f[3]; else if (bank == 6 || bank == 7) { int b = bank == 6 ? 0x140 : 0x1C0; img[b + 2 * addr] = hi; img[b + 2 * addr + 1] = f[3]; }
                addr = (addr + 1) & 63; hist.push_back ({ gS, std::vector<uint8_t> (img, img + 0x240) }); break; }
}
int main (int, char** argv) {
    std::ifstream fi (argv[1], std::ios::binary);
    std::vector<uint8_t> rom ((std::istreambuf_iterator<char> (fi)), std::istreambuf_iterator<char>());
    Spx90 m; m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
    for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
    double l, r; for (int i = 0; i < 31250; ++i) m.process (0, l, r);
    std::memcpy (img, m.ram() + 0x4900, 0x240);   // current image = RAM copy of program 1 (already sent)
    m.ram()[0x5007] = (uint8_t) atoi (argv[2]); m.setKeyRow (0, 0xFE);
    m.setFrameObserver (obs, nullptr);
    for (gS = 0; gS < 31250; ++gS) { if (gS == 2200) m.setKeyRow (0, 0xFF); m.process (0, l, r); }
    std::vector<uint8_t> fin (img, img + 0x240);
    int lastPrinted = -100000;
    for (auto& h : hist) {
        if (h.first < 0) { int v = -h.first - 1; printf ("   [%5d MOD reg %02X = %02X]\n", v & 0xFFF, (v >> 20) & 0xFF, (v >> 12) & 0xFF); continue; }
        int d = 0; for (int i = 0; i < 0x240; ++i) d += h.second[(size_t) i] != fin[(size_t) i];
        if (h.first - lastPrinted > 150) { printf ("%5d  bytes differing from final image: %d\n", h.first, d); lastPrinted = h.first; }
    }
}
