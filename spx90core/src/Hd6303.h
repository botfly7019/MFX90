// HD6303 (6801 superset) CPU core for the SPX90 firmware.
// Part of MFX90 (c) botfly7019, GPLv3. Not cycle exact: cycle counts follow the
// datasheet closely enough for timer-based timing (OCF tick, LCD, key scan).
#pragma once
#include <cstddef>
#include <cstdint>

namespace spx90 {

struct Bus
{
    virtual ~Bus() = default;
    virtual uint8_t read (uint16_t addr) = 0;
    virtual void write (uint16_t addr, uint8_t v) = 0;
};

class Hd6303
{
public:
    explicit Hd6303 (Bus& busRef) : bus (busRef) {}

    void reset();
    // Executes one instruction (or services a pending interrupt); returns E cycles used.
    int step();
    // Interrupt request lines / internal flags.
    void setIrq1 (bool level) { irq1 = level; }
    void requestSci() { sciPending = true; }
    // Immediate interrupt entry (no mask check), used by the Python-compatible test mode.
    void irqNow (uint16_t vector) { interrupt (vector); }

    // Internal timer (FRC / OCR / TCSR at 0x08-0x0C), handled here.
    uint8_t readInternal (uint8_t reg);
    void writeInternal (uint8_t reg, uint8_t v);

    // Registers (public for tests / debugging).
    uint8_t a = 0, b = 0, cc = 0xD0;
    uint16_t x = 0, sp = 0, pc = 0;
    uint64_t cycles = 0;
    bool sleeping = false;

    // Timer state
    uint16_t frc = 0, ocr = 0xFFFF;
    uint8_t tcsr = 0;
    bool ocfReadArmed = false;

private:
    Bus& bus;
    bool irq1 = false, sciPending = false;

    uint8_t rd (uint16_t a_) { return bus.read (a_); }
    void wr (uint16_t a_, uint8_t v) { bus.write (a_, v); }
    uint16_t rd16 (uint16_t a_) { return (uint16_t) ((rd (a_) << 8) | rd ((uint16_t) (a_ + 1))); }
    void wr16 (uint16_t a_, uint16_t v) { wr (a_, (uint8_t) (v >> 8)); wr ((uint16_t) (a_ + 1), (uint8_t) v); }
    void push (uint8_t v) { wr (sp, v); sp = (uint16_t) (sp - 1); }
    uint8_t pull() { sp = (uint16_t) (sp + 1); return rd (sp); }
    void push16 (uint16_t v) { push ((uint8_t) v); push ((uint8_t) (v >> 8)); }
    uint16_t pull16() { uint16_t h = pull(); return (uint16_t) ((h << 8) | pull()); }
    uint16_t d() const { return (uint16_t) ((a << 8) | b); }
    void setD (uint16_t v) { a = (uint8_t) (v >> 8); b = (uint8_t) v; }

    void flag (uint8_t m, bool c) { if (c) cc |= m; else cc = (uint8_t) (cc & ~m); }
    void nz8 (uint8_t r) { flag (0x08, r & 0x80); flag (0x04, r == 0); }
    void nz16 (uint16_t r) { flag (0x08, r & 0x8000); flag (0x04, r == 0); }
    uint8_t add8 (uint8_t x1, uint8_t y, int c);
    uint8_t sub8 (uint8_t x1, uint8_t y, int c);
    uint8_t unary (int kind, uint8_t v);
    void interrupt (uint16_t vector);
    void advanceTimer (int n);
};

} // namespace spx90
