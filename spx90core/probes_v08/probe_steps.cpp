// Panel values of every parameter page of a program as the firmware displays them: factory
// value, minimum and maximum (key held 25 s) and the first steps up from the minimum and from
// the factory value. probe_steps rom prog pages
#include "common.h"
#include <string>
static void press (Spx90& m, int row, int bit) { m.setKeyRow (row, (uint8_t) ~(1 << bit)); m.runCpu (2200); m.setKeyRow (row, 0xFF); m.runCpu (2200); }
static void hold (Spx90& m, int bit, double sec) { m.setKeyRow (0, (uint8_t) ~(1 << bit)); m.runCpu ((int) (31250 * sec)); m.setKeyRow (0, 0xFF); m.runCpu (3000); }
static std::string val (Spx90& m) { auto s = m.lcdLine (1); auto p = s.find ('='); return p == std::string::npos ? s : s.substr (p + 1); }
int main (int argc, char** argv)
{
    const int prog = std::atoi (argv[2]), pages = std::atoi (argv[3]);
    for (int page = 0; page < pages; ++page)
    {
        std::string out;
        auto fresh = [&] (Probe& p) { p.boot (argv[1]); p.recall (prog, {}, false); for (int k = 0; k < page; ++k) press (p.m, 0, 7); };
        { Probe p; fresh (p); out = "[" + p.m.lcdLine (1) + "]"; std::string st; for (int k = 0; k < 6; ++k) { press (p.m, 0, 6); st += val (p.m) + " |"; } out += " up: " + st; }
        { Probe p; fresh (p); hold (p.m, 5, std::getenv ("LONG") ? 90.0 : 25.0); std::string st = val (p.m) + " |"; for (int k = 0; k < 6; ++k) { press (p.m, 0, 6); st += val (p.m) + " |"; } out += "\n     min: " + st; }
        { Probe p; fresh (p); hold (p.m, 6, std::getenv ("LONG") ? 90.0 : 25.0); out += "\n     max: " + val (p.m); }
        std::printf ("%2d %s\n", page, out.c_str());
    }
}
