// Log of the MOD key writes (registers 0x01 / 0x02) and of row C / E / 5 / D writes of the
// envelope channels during a 100 ms burst: probe_keylog rom prog [word value ...]
#include "common.h"
static long sampleNow = 0;
static int selCh = 0;
static void obs (void*, const uint8_t* f)
{
    if (f[0] != 0x00 || f[1] != 0x40) return;
    const int reg = f[2], v = f[3];
    if (reg == 0x01) { selCh = v; return; }
    if (reg == 0x02) { std::printf ("  %7.1f ms key ch%-2d = %d\n", sampleNow / 31.25, selCh, v); return; }
    const int row = reg >> 4, ch = reg & 15;
    if ((ch == 8 || ch == 9 || ch < 3) && (row == 0xC || row == 0xE || row == 5 || row == 0xD))
        std::printf ("  %7.1f ms row %X ch%d = %02x\n", sampleNow / 31.25, row, ch, v);
}
int main (int argc, char** argv)
{
    Probe p; if (! p.boot (argv[1])) return 1;
    const int prog = std::atoi (argv[2]);
    p.recall (prog, parseWords (argc, argv, 3));
    p.m.setFrameObserver (obs, nullptr);
    double l, r;
    for (sampleNow = 0; sampleNow < 31250; ++sampleNow)
    {
        const double x = (sampleNow >= 3125 && sampleNow < 6250) ? 0.2 * std::sin (sampleNow * 0.2) : 0.0;
        p.m.process (x, l, r);
    }
}
