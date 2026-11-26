// Keys of the 16 MOD channels after a recall and around an input burst (trigger programs)
#include "common.h"
int main (int argc, char** argv)
{
    Probe p; if (! p.boot (argv[1])) return 1;
    for (int a = 2; a < argc; ++a)
    {
        const int prog = std::atoi (argv[a]);
        p.recall (prog, {});
        std::printf ("prog %2d keys after recall:", prog);
        for (int c = 0; c < 16; ++c) std::printf ("%d", p.m.mod().keyOf (c));
        double l, r;
        std::string trace;
        for (int i = 0; i < 31250; ++i)
        {
            const double x = (i >= 3125 && i < 3125 + 3125) ? 0.2 * std::sin (i * 0.2) : 0.0;
            p.m.process (x, l, r);
            if (i % 1563 == 0)
            {
                char b[64]; std::snprintf (b, sizeof b, " %d:%d%d%d%d", i / 31, p.m.mod().keyOf (0), p.m.mod().keyOf (1), p.m.mod().keyOf (8), p.m.mod().keyOf (9));
                trace += b;
            }
        }
        std::printf ("  ms:k0k1k8k9%s\n", trace.c_str());
    }
}
