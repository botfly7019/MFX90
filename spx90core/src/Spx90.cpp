// SPX90 machine - see Spx90.h. Part of MFX90 (c) botfly7019, GPLv3.
#include "Spx90.h"
#include <algorithm>
#include <cmath>

namespace spx90 {

Spx90::Spx90() : mem (0x10000, 0), core (*this) {}

bool Spx90::loadRom (const std::vector<uint8_t>& rom)
{
    if (rom.size() != 0x8000) return false;
    for (std::size_t i = 0; i < rom.size(); ++i) mem[0x8000 + i] = rom[i];
    romLoaded = true;
    reset();
    return true;
}

void Spx90::reset()
{
    for (std::size_t i = 0; i < 0x8000; ++i) mem[i] = 0;
    dspImage.fill (0); modRegs.fill (0);
    imageDirty = modDirty = true;
    frameLen = 0; dspBank = dspAddr = 0; dspHi = 0;
    ddram.fill (0x20); lcdAddr = 0;
    trigLatch = false; port1 = 0xFF; trcsr = 0x20;
    reloadGain = 1.0; dspQuiet = 0;
    midiHead = midiCount = 0; midiCountdown = 0;
    cycleDebt = 0.0;
    dspChip.clearMemory();
    modChip.reset();
    core.reset();
}

void Spx90::powerOn (const uint8_t* battery)
{
    reset();
    if (battery != nullptr)
        for (int i = 0; i < kBatterySize; ++i) mem[(std::size_t) (kBatteryBase + i)] = battery[i];
}

void Spx90::copyBatteryRam (uint8_t* dst) const
{
    for (int i = 0; i < kBatterySize; ++i) dst[i] = mem[(std::size_t) (kBatteryBase + i)];
}

void Spx90::midiIn (uint8_t byte)
{
    if (midiCount >= kMidiQueue) return;
    midiQueue[(std::size_t) ((midiHead + midiCount) % kMidiQueue)] = byte;
    ++midiCount;
}

// ---------------------------------------------------------------- bus
uint8_t Spx90::read (uint16_t a)
{
    if (a < 0x20)
    {
        switch (a)
        {
            case 0x02: return (uint8_t) ((port1 & 0xFE) | (trigLatch ? 1 : 0));
            case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: return core.readInternal ((uint8_t) a);
            case 0x11: return trcsr;
            case 0x12: { uint8_t v = rdr; trcsr &= (uint8_t) ~0x80; return v; }
            default: return mem[a];
        }
    }
    if (a == 0x1000) return 0x02;                    // ACIA status: TDRE
    if (a == 0x2002) return keyRow[0];
    if (a == 0x2004) return keyRow[1];
    if (a == 0x6001) return (uint8_t) (lcdAddr & 0x7F);   // HD44780: never busy
    if (a == 0x6000) return ddram[(std::size_t) (lcdAddr & 0x7F)];
    return mem[a];
}

void Spx90::write (uint16_t a, uint8_t v)
{
    if (a < 0x20)
    {
        switch (a)
        {
            case 0x02: port1 = v; if (! (v & 0x02)) trigLatch = false; break;   // bit1 low resets the trigger flip-flop
            case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: core.writeInternal ((uint8_t) a, v); break;
            case 0x11: trcsr = (uint8_t) ((trcsr & 0xE0) | (v & 0x1F)); break;
            default: mem[a] = v; break;
        }
        return;
    }
    if (a == 0x1000) { if ((v & 3) == 3) frameLen = 0; return; }       // ACIA master reset
    if (a == 0x1001)
    {
        frame[(std::size_t) frameLen++] = v;
        if (frameLen == 4) { onFrame(); frameLen = 0; }
        return;
    }
    if (a == 0x6000) { ddram[(std::size_t) (lcdAddr & 0x7F)] = v; lcdAddr = (lcdAddr + 1) & 0x7F; return; }
    if (a == 0x6001) { lcdInstruction (v); return; }
    if (a >= 0x8000) return;
    mem[a] = v;
}

// ---------------------------------------------------------------- serial link
void Spx90::onFrame()
{
    ++frameCount;
    if (frameObserver != nullptr) frameObserver (frameUser, frame.data());
    const int dev = (frame[0] << 8) | frame[1];
    const uint8_t reg = frame[2], val = frame[3];
    if (dev == 0x0080)
    {
        switch (reg)
        {
            case 5: dspBank = val; break;
            case 4: dspAddr = val & 63; break;
            case 7: dspHi = val; break;
            case 6:
                if (dspBank < 5) dspImage[(std::size_t) (dspBank * 64 + dspAddr)] = val;
                else if (dspBank == 6 || dspBank == 7)
                {
                    const std::size_t base = dspBank == 6 ? 0x140 : 0x1C0;
                    dspImage[base + (std::size_t) (2 * dspAddr)] = dspHi;
                    dspImage[base + (std::size_t) (2 * dspAddr) + 1] = val;
                }
                dspAddr = (dspAddr + 1) & 63;
                imageDirty = true;
                dspQuiet = 0;
                break;
            default: break;
        }
    }
    else if (dev == 0x0040)
    {
        modRegs[reg] = val;
        // v0.8 ASSUMPTION: while the firmware reloads the DSP (program change, DRAM clear program
        // or an image not committed yet) a key event does not start the one-shot envelopes of
        // channels 2..13 (otherwise the "keys on for every channel" of the change protocol fires
        // TRIGGERED PAN / GATE envelopes once after each program change)
        modChip.setSuppressKeyOn (dspChip.isClearing() || imageDirty);
        modChip.writeRegister (reg, val);   // applied at once (keys / triggers are edges)
    }
}

void Spx90::applyUpdates()
{
    if (imageDirty && dspQuiet >= kCommitQuiet) { dspChip.setImage (dspImage.data()); imageDirty = false; }
    modDirty = false;
}

// ---------------------------------------------------------------- HD44780
void Spx90::lcdInstruction (uint8_t v)
{
    if (v & 0x80) { lcdAddr = v & 0x7F; return; }       // DDRAM address
    if (v & 0x40) return;                               // CGRAM address (custom chars ignored)
    if (v == 0x01) { ddram.fill (0x20); lcdAddr = 0; return; }
    if ((v & 0xFE) == 0x02) { lcdAddr = 0; return; }
}

void Spx90::lcdRaw (int line, uint8_t* dst16) const
{
    const int base = line ? 0x40 : 0x00;
    for (int i = 0; i < 16; ++i) dst16[i] = ddram[(std::size_t) (base + i)];
}

std::string Spx90::lcdLine (int line) const
{
    std::string s;
    const int base = line ? 0x40 : 0x00;
    for (int i = 0; i < 16; ++i)
    {
        const uint8_t c = ddram[(std::size_t) (base + i)];
        s += (c >= 32 && c < 127) ? (char) c : ' ';
    }
    return s;
}

// ---------------------------------------------------------------- execution
void Spx90::cpuCycles (int n)
{
    int done = 0;
    while (done < n)
    {
        // MIDI byte arrival: 31250 baud = 320 us per byte (10 bits)
        if (midiCount > 0 && midiCountdown <= 0 && ! (trcsr & 0x80))
        {
            rdr = midiQueue[(std::size_t) midiHead];
            midiHead = (midiHead + 1) % kMidiQueue; --midiCount;
            trcsr |= 0x80;
            midiCountdown = (int) (eClock * 320.0e-6);
        }
        if ((trcsr & 0x80) && (trcsr & 0x10)) core.requestSci();
        core.setIrq1 (trigLatch);
        const int c = core.step();
        done += c;
        if (midiCountdown > 0) midiCountdown -= c;
    }
}

void Spx90::runCpu (int samples)
{
    for (int i = 0; i < samples; ++i)
    {
        cycleDebt += eClock / kSampleRate;
        const int n = (int) cycleDebt;
        cycleDebt -= n;
        cpuCycles (n);
        ++dspQuiet;
    }
    dspQuiet = kCommitQuiet;   // test helper: no audio, apply what was received
    applyUpdates();
}

void Spx90::process (double in, double& outL, double& outR)
{
    cycleDebt += eClock / kSampleRate;
    const int n = (int) cycleDebt;
    cycleDebt -= n;
    if (romLoaded) cpuCycles (n);
    if (dspQuiet < kCommitQuiet) ++dspQuiet;
    applyUpdates();
    double aux = 0.0;
    dspChip.process (in, modChip, outL, outR, aux);
    if (dspChip.isClearing()) reloadGain = std::max (0.0, reloadGain - 1.0 / (0.002 * kSampleRate));
    else if (reloadGain < 1.0) reloadGain = std::min (1.0, reloadGain + 1.0 / (0.010 * kSampleRate));
    outL *= reloadGain;
    outR *= reloadGain;
    if ((port1 & 0x02) && std::fabs (aux) >= trigThreshold) trigLatch = true;
}

bool Spx90::runUntilPc (uint16_t target, long maxInstructions)
{
    for (long i = 0; i < maxInstructions; ++i)
    {
        if (core.pc == target) return true;
        cpuCycles (1);
    }
    return core.pc == target;
}

bool Spx90::callRoutine (uint16_t addr, long maxInstructions)
{
    if (! runUntilPc (0xC363, 4000000)) return false;     // main-loop top: no routine half-way
    const uint16_t sentinel = 0xFFF0, oldPc = core.pc;
    // push return address the way JSR does
    write (core.sp, (uint8_t) sentinel); core.sp = (uint16_t) (core.sp - 1);
    write (core.sp, (uint8_t) (sentinel >> 8)); core.sp = (uint16_t) (core.sp - 1);
    core.pc = addr;
    for (long i = 0; i < maxInstructions; ++i)
    {
        cpuCycles (1);
        if (core.pc == sentinel) { core.pc = oldPc; dspQuiet = kCommitQuiet; applyUpdates(); return true; }
    }
    return false;
}

} // namespace spx90
