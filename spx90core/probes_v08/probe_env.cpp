// Envelope registers (rows 4, 5, C, D, E, F of ch8 / ch9, and ch0 / ch1 C D) against one
// parameter word: probe_env rom prog index v1 v2 ...
#include "common.h"
int main (int argc, char** argv)
{
    Probe p; if (! p.boot (argv[1])) return 1;
    const int prog = std::atoi (argv[2]), idx = std::atoi (argv[3]);
    for (int a = 4; a < argc; ++a)
    {
        p.recall (prog, { { idx, std::atoi (argv[a]) } });
        std::printf ("%6s:", argv[a]);
        for (int ch : { 8, 9 })
        {
            std::printf ("  ch%d", ch);
            for (int row : { 4, 5, 6, 7, 0xC, 0xD, 0xE, 0xF }) std::printf (" %X=%02x", row, p.m.mod().reg (row, ch));
        }
        std::printf ("\n");
    }
}
