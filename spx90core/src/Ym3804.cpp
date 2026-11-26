// YM3804 (DSP) model v4 - see Ym3804.h. Part of MFX90 (c) botfly7019, GPLv3.
#include "Ym3804.h"
#include <algorithm>
#include <cmath>

namespace spx90 {

namespace {
inline double clamp1 (double v) { return v > 1.0 ? 1.0 : (v < -1.0 ? -1.0 : v); }
inline double coef13 (uint16_t w) { int v = w & 0x1FFF; if (v & 0x1000) v -= 0x2000; return v / 4096.0; }
constexpr int kGainSeq[4] = { 0, 1, 14, 15 };
}

Ym3804::Ym3804() : mem (16384, 0.0) {}

void Ym3804::setImage (const uint8_t* img)
{
    for (int k = 0; k < 5; ++k)
        for (int i = 0; i < 64; ++i) p[(std::size_t) k][(std::size_t) i] = img[k * 64 + i];
    for (int i = 0; i < 64; ++i)
    {
        adr[(std::size_t) i] = (uint16_t) ((img[0x140 + 2 * i] << 8) | img[0x141 + 2 * i]);
        coef[(std::size_t) i] = coef13 ((uint16_t) ((img[0x1C0 + 2 * i] << 8) | img[0x1C1 + 2 * i]));
    }
    // DRAM clear of the firmware before a new program: steps 2, 4 ... 24 become memory writes
    // (plane 4 = 0x60, odd steps 1-25 = 0x00) at addresses k * 16384 / 12 (0x0555, 0x0AAA,
    // 0x1000 ...), i.e. 12 writes per sample spread over the 16K words. ASSUMPTION: the hardware writes 0 there (the old
    // program's accumulator would fill the memory with noise that the new program reads).
    bool clr = true;
    for (int i = 1; i <= 25 && clr; ++i)
    {
        const bool even = (i % 2) == 0;
        if (p[4][(std::size_t) i] != (even ? 0x60 : 0x00)) clr = false;
        if (even && adr[(std::size_t) i] != (uint16_t) ((((i / 2) - 1) * 0x4000) / 12)) clr = false;
    }
    clearing = clr;
}

void Ym3804::clearMemory()
{
    std::fill (mem.begin(), mem.end(), 0.0);
    temp.fill (0.0); R.fill (0.0); pendHas.fill (false);
    acc = mdLast = yreg = frc = 0.0; adrs = 0;
}

void Ym3804::process (double in, Ym3807& mod, double& outL, double& outR, double& outAux)
{
    mod.tick();
    int gptr = 0, lptr = 2, pending = -1;
    bool haveAf = false; int newAdrs = 0; double newFrc = 0.0;
    double oL = 0.0, oR = 0.0, oA = 0.0;
    for (int i = 0; i < 64; ++i)
    {
        if (haveAf) { adrs = newAdrs; frc = newFrc; haveAf = false; }
        const uint8_t p0 = p[0][(std::size_t) i], p1 = p[1][(std::size_t) i], p2 = p[2][(std::size_t) i],
                      p3 = p[3][(std::size_t) i], p4 = p[4][(std::size_t) i];
        const int sh = (p3 >> 1) & 3;
        double shifted = acc * ((sh == 1 || sh == 2) ? 2.0 : 1.0);
        if (sh == 0 || sh == 1) shifted = clamp1 (shifted);
        bool hasMd = pendHas[(std::size_t) i];
        double md = pendVal[(std::size_t) i];
        pendHas[(std::size_t) i] = false;
        const int slot = ((i >> 2) - 1) & 15;
        if (p3 & 0x80) R[p0 & 7] = in;
        if (p3 & 0x40) R[p0 & 7] = hasMd ? md : mdLast;
        if (hasMd) mdLast = md;
        const double tr = temp[(std::size_t) ((p1 >> 4) & 15)];
        const double X = (p2 & 0x02) ? tr : R[(std::size_t) ((p0 >> 4) & 7)];
        double Y;
        if (p2 & 0x04) Y = coef[(std::size_t) i];
        else if (p2 & 0x08) Y = yreg;
        else Y = frc;
        double B;
        if (p2 & 0x40) B = 0.0;
        else if (p2 & 0x01) B = acc;
        else B = tr;
        if (p2 & 0x20) B = -B;
        if (p1 & 0x08) temp[(std::size_t) (((p1 & 7) << 1) | (p0 >> 7))] = shifted;
        if (p3 & 0x20)
        {
            if (p3 & 0x08) oA = shifted;
            else if (p3 & 0x10) oR = shifted;
            else oL = shifted;
        }
        const double newAcc = X * Y + B;
        // ---- MOD interface ----
        if (p2 & 0x10)
        {
            const int src = (p0 >> 4) & 7;
            int c;
            if (src >= 4) c = kGainSeq[(gptr++) & 3];
            else if (src == 0 && pending >= 0) { c = pending; pending = -1; }
            else c = (lptr++) & 15;
            const double v = mod.value (c);
            yreg = ((mod.format (c) & 0xC0) == 0 && ! mod.isFixed (c)) ? v - std::floor (v) : v;
        }
        if ((p0 & 8) && ! (p3 & 0xC0) && (p0 & 7) == 3 && (mod.format (slot) & 0xC0) == 0xC0)
        {
            R[3] = mod.value (slot);
            pending = slot + 1;
        }
        if (p3 & 1)
        {
            if (p2 & 0x80)
            {
                const double v = shifted * 2048.0, fl = std::floor (v);
                newAdrs = (int) fl & 0xFFF; newFrc = v - fl; haveAf = true;
            }
            else adrs = (int) std::floor (mod.value (slot));
        }
        if (p4 & 0x20)
        {
            int a = adr[(std::size_t) i] + counter;
            if (p4 & 0x04) a += adrs;
            if (p4 & 0x08) a += 1;
            a &= 0x3FFF;
            if (p4 & 0x40)
            {
                // the DRAM data latch holds the last transfer, write or read
                mem[(std::size_t) a] = clearing ? 0.0 : clamp1 (newAcc);
                if (clearing) mdLast = 0.0;
            }
            else { const int j = (i + 3) & 63; pendVal[(std::size_t) j] = mem[(std::size_t) a]; pendHas[(std::size_t) j] = true; }
        }
        acc = newAcc;
    }
    outL = oL; outR = oR; outAux = oA;
    counter = (uint16_t) (counter - 1);
}

} // namespace spx90
