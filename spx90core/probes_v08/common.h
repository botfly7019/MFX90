// Shared helpers of the v0.8 probes: boot the user's ROM and recall a factory program with
// edited parameter words (user memory 31-60 as carrier). No firmware data is stored here.
#pragma once
#include "Spx90.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <vector>
#include <map>
using namespace spx90;

struct Probe
{
    std::vector<uint8_t> rom;
    Spx90 m;
    bool boot (const char* path)
    {
        std::ifstream f (path, std::ios::binary);
        rom.assign ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
        if (rom.size() != 32768) { std::printf ("ROM not readable\n"); return false; }
        m.setKeyRow (0, 0xEF); m.setKeyRow (1, 0xBF); m.loadRom (rom);
        for (int t = 0; t < 60; ++t) { m.runCpu (1563); if (t == 10) { m.setKeyRow (0, 0xFF); m.setKeyRow (1, 0xFF); } }
        m.runCpu (31250);
        m.setTriggerThreshold (1.0 / 4096.0);
        return true;
    }
    // words: index 0 BALANCE, 1 OUT LVL, 2.. program parameters (LCD page order)
    void recall (int prog, const std::map<int, int>& words, bool clear = true)
    {
        uint8_t* r = m.ram(); const int n = 30 + prog, base = 0x5400 + (n - 31) * 0x28;
        for (int i = 0; i < 0x28; ++i) r[base + i] = rom[(size_t) (0x1200 + (prog - 1) * 0x28 + i)];
        auto put = [&] (int i, int v) { r[base + 0x10 + 2 * i] = (uint8_t) ((v >> 8) & 0xFF); r[base + 0x11 + 2 * i] = (uint8_t) (v & 0xFF); };
        put (0, 100); put (1, 100);
        for (auto [i, v] : words) put (i, v);
        int sum = 0; for (int i = 0x10; i < 0x27; ++i) sum += r[base + i]; r[base + 0x27] = (uint8_t) ~sum;
        r[0x5007] = (uint8_t) n; m.callRoutine (0xCBAC); m.callRoutine (0xC4B8); m.runCpu (6000);
        double l, rr; for (int i = 0; i < 4000; ++i) m.process (0, l, rr);
        if (clear) m.dsp().clearMemory();
        for (int i = 0; i < 200; ++i) m.process (0, l, rr);
    }
    int word (int prog, int i) const
    {
        const size_t a = (size_t) (0x1200 + (prog - 1) * 0x28 + 0x10 + 2 * i);
        return (int16_t) ((rom[a] << 8) | rom[a + 1]);
    }
};

inline std::map<int, int> parseWords (int argc, char** argv, int from)
{
    std::map<int, int> w;
    for (int a = from; a + 1 < argc; a += 2) w[std::atoi (argv[a])] = std::atoi (argv[a + 1]);
    return w;
}
