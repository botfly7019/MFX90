// MOD registers (rows 1-7, 5, C, D, E, F per channel) and active DSP coefficients after a
// recall: probe_mod rom prog [word value ...]
#include "common.h"
int main (int argc, char** argv)
{
    Probe p; if (argc < 3 || ! p.boot (argv[1])) return 1;
    const int prog = std::atoi (argv[2]);
    p.recall (prog, parseWords (argc, argv, 3));
    std::printf ("prog %d words:", prog);
    for (int i = 2; i < 11; ++i) std::printf (" %d", p.word (prog, i));
    std::printf ("\nrow ");
    for (int c = 0; c < 16; ++c) std::printf ("  ch%-2d", c);
    std::printf ("\n");
    for (int row : { 1, 2, 3, 4, 5, 6, 7, 0xB, 0xC, 0xD, 0xE, 0xF })
    {
        std::printf (" %X  ", row);
        for (int c = 0; c < 16; ++c) std::printf ("  %02x  ", p.m.mod().reg (row, c));
        std::printf ("\n");
    }
    std::printf ("coef:");
    for (int s = 0; s < 64; ++s) std::printf ("%s%2d:%+.4f", s % 8 ? " " : "\n  ", s, p.m.dsp().coefficient (s));
    std::printf ("\nadr:");
    for (int s = 0; s < 64; ++s) std::printf ("%s%2d:%04x", s % 8 ? " " : "\n  ", s, p.m.dsp().address (s));
    std::printf ("\n");
}
