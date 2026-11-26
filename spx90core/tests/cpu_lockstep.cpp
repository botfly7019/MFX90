// Lockstep trace of the C++ CPU with the same I/O stubs as the Python fwrun.Unit:
// prints "n pc a b x sp cc" every K instructions (and every instruction in a window).
#include "../src/Hd6303.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace spx90;
struct CompatBus : Bus {
    std::vector<uint8_t> mem = std::vector<uint8_t> (0x10000, 0);
    uint8_t read (uint16_t a) override {
        if (a == 0x1000) return 0x02;
        if (a == 0x6001) return 0;
        if (a == 0x2002 || a == 0x2004) return 0xFF;
        if (a == 0x0011) return 0x20;
        return mem[a];
    }
    void write (uint16_t a, uint8_t v) override {
        if (a == 0x1000 || a == 0x1001 || a == 0x6000 || a == 0x6001) return;
        if (a >= 0x8000) return;
        mem[a] = v;
    }
};
int main (int argc, char** argv) {
    long N = argc > 2 ? atol (argv[2]) : 200000, K = argc > 3 ? atol (argv[3]) : 1000;
    long w0 = argc > 4 ? atol (argv[4]) : -1, w1 = argc > 5 ? atol (argv[5]) : -1;
    CompatBus bus; FILE* f = fopen (argv[1], "rb");
    if (fread (bus.mem.data() + 0x8000, 1, 0x8000, f) != 0x8000) return 1; fclose (f);
    Hd6303 cpu (bus); cpu.reset();
    for (long n = 1; n <= N; ++n) {
        cpu.step();
        if (n % 1000 == 0 && ! (cpu.cc & 0x10)) cpu.irqNow (0xFFF4);
        if (n % K == 0 || (n >= w0 && n <= w1))
            printf ("%ld %04X %02X %02X %04X %04X %02X\n", n, cpu.pc, cpu.a, cpu.b, cpu.x, cpu.sp, cpu.cc & 0x3F);
    }
}
