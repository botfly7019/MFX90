// HD6303 CPU core - see Hd6303.h. Part of MFX90 (c) botfly7019, GPLv3.
#include "Hd6303.h"

namespace spx90 {

namespace {
enum Mode : uint8_t { INH, IMM8, IMM16, DIR, IDX, EXT, REL, BIDX, BDIR, BAD };

struct OpInfo { Mode mode; uint8_t cyc; };

// Addressing mode and approximate E cycles per opcode (HD6303 datasheet values).
constexpr OpInfo makeInfo (int op)
{
    if (op == 0x00 || op == 0x02 || op == 0x03 || op == 0x12 || op == 0x13 || op == 0x14 || op == 0x15
        || op == 0x1C || op == 0x1D || op == 0x1E || op == 0x1F) return { BAD, 1 };
    if (op < 0x20)
    {
        if (op == 0x18) return { INH, 2 };          // XGDX
        if (op == 0x19) return { INH, 2 };          // DAA
        if (op == 0x1A) return { INH, 4 };          // SLP
        if (op == 0x04 || op == 0x05) return { INH, 1 };
        return { INH, 1 };
    }
    if (op < 0x30) return { REL, 3 };
    if (op < 0x40)
    {
        switch (op)
        {
            case 0x30: case 0x31: case 0x34: case 0x35: case 0x3A: return { INH, 1 };
            case 0x32: case 0x33: return { INH, 3 };
            case 0x36: case 0x37: return { INH, 4 };
            case 0x38: return { INH, 4 };
            case 0x39: return { INH, 5 };
            case 0x3B: return { INH, 10 };
            case 0x3C: return { INH, 5 };
            case 0x3D: return { INH, 7 };
            case 0x3E: return { INH, 9 };
            case 0x3F: return { INH, 12 };
        }
    }
    if (op < 0x60)
    {
        int k = op & 0x0F;
        if (k == 1 || k == 2 || k == 5 || k == 0xB || k == 0xE) return { BAD, 1 };
        return { INH, 1 };
    }
    if (op < 0x80)
    {
        bool idx = op < 0x70;
        int k = op & 0x0F;
        if (k == 1 || k == 2 || k == 5 || k == 0xB) return { idx ? BIDX : BDIR, (uint8_t) (k == 0xB ? (idx ? 5 : 4) : (idx ? 7 : 6)) };
        if (k == 0xE) return { idx ? IDX : EXT, 3 };
        return { idx ? IDX : EXT, 6 };
    }
    int hi = (op >> 4) & 3, k = op & 0x0F;
    if (op == 0x8D) return { REL, 5 };
    if (op == 0x9D) return { DIR, 5 };
    if (op == 0xAD) return { IDX, 5 };
    if (op == 0xBD) return { EXT, 6 };
    if (op == 0x87 || op == 0xC7 || op == 0x8F || op == 0xCD || op == 0xCF) return { BAD, 1 };
    bool wide = (k == 3 || k == 0xC || k == 0xE || ((op & 0x40) && (k == 0xD || k == 0xF)) || (! (op & 0x40) && k == 0xF));
    if (k == 0xD && ! (op & 0x40)) return { BAD, 1 };   // 0x9D/AD/BD handled above
    Mode m = hi == 0 ? (wide ? IMM16 : IMM8) : hi == 1 ? DIR : hi == 2 ? IDX : EXT;
    uint8_t c = 0;
    if (wide) c = (uint8_t) (hi == 0 ? 3 : hi == 1 ? 4 : 5);
    else c = (uint8_t) (hi == 0 ? 2 : hi == 1 ? 3 : 4);
    return { m, c };
}

struct Table { OpInfo t[256]; constexpr Table() : t() { for (int i = 0; i < 256; ++i) t[i] = makeInfo (i); } };
constexpr Table kTable;
} // namespace

void Hd6303::reset()
{
    cc = 0xD0; a = b = 0; x = 0; sp = 0;
    pc = rd16 (0xFFFE);
    frc = 0; ocr = 0xFFFF; tcsr = 0; sleeping = false;
}

uint8_t Hd6303::add8 (uint8_t x1, uint8_t y, int c)
{
    int r = x1 + y + c;
    flag (0x20, ((x1 & 0xF) + (y & 0xF) + c) > 0xF);
    flag (0x02, (~(x1 ^ y) & (x1 ^ r) & 0x80) != 0);
    flag (0x01, r > 0xFF);
    nz8 ((uint8_t) r);
    return (uint8_t) r;
}

uint8_t Hd6303::sub8 (uint8_t x1, uint8_t y, int c)
{
    int r = x1 - y - c;
    flag (0x02, ((x1 ^ y) & (x1 ^ r) & 0x80) != 0);
    flag (0x01, r < 0);
    nz8 ((uint8_t) r);
    return (uint8_t) r;
}

// kind = low nibble of the 0x40-0x7F unary opcodes
uint8_t Hd6303::unary (int kind, uint8_t v)
{
    uint8_t r = v;
    auto vnc = [this] { flag (0x02, ((cc >> 3) ^ cc) & 1); };
    switch (kind)
    {
        case 0x0: r = sub8 (0, v, 0); break;                                         // NEG
        case 0x3: r = (uint8_t) ~v; nz8 (r); flag (0x02, false); flag (0x01, true); break; // COM
        case 0x4: flag (0x01, v & 1); r = (uint8_t) (v >> 1); nz8 (r); vnc(); break;   // LSR
        case 0x6: { int c = cc & 1; flag (0x01, v & 1); r = (uint8_t) ((v >> 1) | (c << 7)); nz8 (r); vnc(); break; } // ROR
        case 0x7: flag (0x01, v & 1); r = (uint8_t) ((v >> 1) | (v & 0x80)); nz8 (r); vnc(); break; // ASR
        case 0x8: flag (0x01, v & 0x80); r = (uint8_t) (v << 1); nz8 (r); vnc(); break; // ASL
        case 0x9: { int c = cc & 1; flag (0x01, v & 0x80); r = (uint8_t) ((v << 1) | c); nz8 (r); vnc(); break; } // ROL
        case 0xA: r = (uint8_t) (v - 1); nz8 (r); flag (0x02, v == 0x80); break;       // DEC
        case 0xC: r = (uint8_t) (v + 1); nz8 (r); flag (0x02, v == 0x7F); break;       // INC
        case 0xD: nz8 (v); flag (0x02, false); flag (0x01, false); break;            // TST
        case 0xF: r = 0; cc = (uint8_t) ((cc & ~0x0F) | 0x04); break;                // CLR
        default: break;
    }
    return r;
}

void Hd6303::interrupt (uint16_t vector)
{
    push16 (pc); push16 (x); push (a); push (b); push (cc);
    cc |= 0x10;
    pc = rd16 (vector);
    sleeping = false;
}

uint8_t Hd6303::readInternal (uint8_t reg)
{
    switch (reg)
    {
        case 0x08: if (tcsr & 0x40) ocfReadArmed = true; return tcsr;
        case 0x09: return (uint8_t) (frc >> 8);
        case 0x0A: return (uint8_t) frc;
        case 0x0B: return (uint8_t) (ocr >> 8);
        case 0x0C: return (uint8_t) ocr;
        default: return 0;
    }
}

void Hd6303::writeInternal (uint8_t reg, uint8_t v)
{
    switch (reg)
    {
        case 0x08: tcsr = (uint8_t) ((tcsr & 0xE0) | (v & 0x1F)); break;
        case 0x09: frc = 0xFFF8; break;                     // write to FRC presets it
        case 0x0B: ocr = (uint16_t) ((v << 8) | (ocr & 0xFF)); if (ocfReadArmed) { tcsr &= (uint8_t) ~0x40; ocfReadArmed = false; } break;
        case 0x0C: ocr = (uint16_t) ((ocr & 0xFF00) | v); if (ocfReadArmed) { tcsr &= (uint8_t) ~0x40; ocfReadArmed = false; } break;
        default: break;
    }
}

void Hd6303::advanceTimer (int n)
{
    uint16_t before = frc;
    frc = (uint16_t) (frc + n);
    // compare match within (before, frc]
    uint16_t dist = (uint16_t) (ocr - before);
    if (dist != 0 && dist <= (uint16_t) n) tcsr |= 0x40;
    if (frc < before) tcsr |= 0x20;                         // overflow (TOF)
}

int Hd6303::step()
{
    // interrupts (maskable): IRQ1 > ICF > OCF > TOF > SCI
    if (! (cc & 0x10))
    {
        if (irq1) { interrupt (0xFFF8); cycles += 12; advanceTimer (12); return 12; }
        if ((tcsr & 0x40) && (tcsr & 0x08)) { interrupt (0xFFF4); cycles += 12; advanceTimer (12); return 12; }
        if (sciPending) { sciPending = false; interrupt (0xFFF0); cycles += 12; advanceTimer (12); return 12; }
    }
    if (sleeping) { cycles += 4; advanceTimer (4); return 4; }

    const uint16_t pc0 = pc;
    const uint8_t op = rd (pc0);
    const OpInfo info = kTable.t[op];
    int n = 1;
    switch (info.mode)
    {
        case INH: n = 1; break;
        case IMM8: case DIR: case IDX: case REL: n = 2; break;
        case IMM16: case EXT: case BIDX: case BDIR: n = 3; break;
        case BAD: n = 1; break;
    }
    const uint8_t b1 = n > 1 ? rd ((uint16_t) (pc0 + 1)) : 0;
    const uint8_t b2 = n > 2 ? rd ((uint16_t) (pc0 + 2)) : 0;
    pc = (uint16_t) (pc0 + n);

    uint16_t ea = 0; uint16_t imm = 0;
    switch (info.mode)
    {
        case IMM8: imm = b1; break;
        case IMM16: imm = (uint16_t) ((b1 << 8) | b2); break;
        case DIR: ea = b1; break;
        case EXT: ea = (uint16_t) ((b1 << 8) | b2); break;
        case IDX: ea = (uint16_t) (x + b1); break;
        case REL: ea = (uint16_t) (pc + (int8_t) b1); break;
        case BIDX: imm = b1; ea = (uint16_t) (x + b2); break;
        case BDIR: imm = b1; ea = b2; break;
        default: break;
    }
    auto v8 = [&] { return info.mode == IMM8 ? (uint8_t) imm : rd (ea); };
    auto v16 = [&] { return info.mode == IMM16 ? imm : rd16 (ea); };

    const int cyc = info.cyc;
    cycles += (uint64_t) cyc;

    if (op >= 0x20 && op < 0x30)
    {
        const int N = (cc >> 3) & 1, Z = (cc >> 2) & 1, V = (cc >> 1) & 1, C = cc & 1;
        bool t = false;
        switch (op & 0x0F)
        {
            case 0x0: t = true; break;       case 0x1: t = false; break;
            case 0x2: t = ! (C || Z); break; case 0x3: t = C || Z; break;
            case 0x4: t = ! C; break;        case 0x5: t = C; break;
            case 0x6: t = ! Z; break;        case 0x7: t = Z; break;
            case 0x8: t = ! V; break;        case 0x9: t = V; break;
            case 0xA: t = ! N; break;        case 0xB: t = N; break;
            case 0xC: t = N == V; break;     case 0xD: t = N != V; break;
            case 0xE: t = ! Z && N == V; break;
            case 0xF: t = Z || N != V; break;
        }
        if (t) pc = ea;
        advanceTimer (cyc);
        return cyc;
    }

    switch (op)
    {
        // ---- inherent ----
        case 0x01: break;                                                    // NOP
        case 0x04: { uint16_t v = d(); flag (0x01, v & 1); v = (uint16_t) (v >> 1); setD (v); nz16 (v); flag (0x02, cc & 1); break; } // LSRD
        case 0x05: { uint32_t v = (uint32_t) d() << 1; flag (0x01, v > 0xFFFF); setD ((uint16_t) v); nz16 ((uint16_t) v); flag (0x02, ((cc >> 3) ^ cc) & 1); break; } // ASLD
        case 0x06: cc = (uint8_t) (a | 0xC0); break;                         // TAP
        case 0x07: a = (uint8_t) (cc | 0xC0); break;                         // TPA
        case 0x08: x = (uint16_t) (x + 1); flag (0x04, x == 0); break;      // INX
        case 0x09: x = (uint16_t) (x - 1); flag (0x04, x == 0); break;      // DEX
        case 0x0A: cc &= (uint8_t) ~0x02; break;
        case 0x0B: cc |= 0x02; break;
        case 0x0C: cc &= (uint8_t) ~0x01; break;
        case 0x0D: cc |= 0x01; break;
        case 0x0E: cc &= (uint8_t) ~0x10; break;                             // CLI
        case 0x0F: cc |= 0x10; break;                                        // SEI
        case 0x10: a = sub8 (a, b, 0); break;                                // SBA
        case 0x11: sub8 (a, b, 0); break;                                    // CBA
        case 0x16: b = a; nz8 (b); flag (0x02, false); break;                // TAB
        case 0x17: a = b; nz8 (a); flag (0x02, false); break;                // TBA
        case 0x18: { uint16_t t = d(); setD (x); x = t; break; }             // XGDX
        case 0x19: {                                                         // DAA
            int lo = a & 0x0F, hi = a >> 4, corr = 0; bool c = cc & 1;
            if ((cc & 0x20) || lo > 9) corr |= 0x06;
            if (c || hi > 9 || (hi > 8 && lo > 9)) { corr |= 0x60; c = true; }
            int r = a + corr; a = (uint8_t) r; nz8 (a); flag (0x01, c || r > 0xFF); break; }
        case 0x1A: sleeping = true; break;                                   // SLP
        case 0x1B: a = add8 (a, b, 0); break;                                // ABA
        case 0x30: x = (uint16_t) (sp + 1); break;                           // TSX
        case 0x31: sp = (uint16_t) (sp + 1); break;                          // INS
        case 0x32: a = pull(); break;
        case 0x33: b = pull(); break;
        case 0x34: sp = (uint16_t) (sp - 1); break;                          // DES
        case 0x35: sp = (uint16_t) (x - 1); break;                           // TXS
        case 0x36: push (a); break;
        case 0x37: push (b); break;
        case 0x38: x = pull16(); break;
        case 0x39: pc = pull16(); break;                                     // RTS
        case 0x3A: x = (uint16_t) (x + b); break;                            // ABX
        case 0x3B: cc = pull(); b = pull(); a = pull(); x = pull16(); pc = pull16(); break; // RTI
        case 0x3C: push16 (x); break;
        case 0x3D: setD ((uint16_t) (a * b)); flag (0x01, b & 0x80); break;  // MUL
        case 0x3E: sleeping = true; break;                                   // WAI
        case 0x3F: interrupt (0xFFFA); break;                                // SWI
        // ---- jumps ----
        case 0x6E: case 0x7E: pc = ea; break;                                // JMP
        case 0x8D: case 0x9D: case 0xAD: case 0xBD: push16 (pc); pc = ea; break; // BSR / JSR
        // ---- 16-bit ----
        case 0x83: case 0x93: case 0xA3: case 0xB3: { uint16_t m = v16(); int r = d() - m; flag (0x02, ((d() ^ m) & (d() ^ r) & 0x8000) != 0); flag (0x01, r < 0); nz16 ((uint16_t) r); setD ((uint16_t) r); break; } // SUBD
        case 0xC3: case 0xD3: case 0xE3: case 0xF3: { uint16_t m = v16(); int r = d() + m; flag (0x02, (~(d() ^ m) & (d() ^ r) & 0x8000) != 0); flag (0x01, r > 0xFFFF); nz16 ((uint16_t) r); setD ((uint16_t) r); break; } // ADDD
        case 0x8C: case 0x9C: case 0xAC: case 0xBC: { uint16_t m = v16(); int r = x - m; flag (0x02, ((x ^ m) & (x ^ r) & 0x8000) != 0); flag (0x01, r < 0); nz16 ((uint16_t) r); break; } // CPX
        case 0x8E: case 0x9E: case 0xAE: case 0xBE: sp = v16(); nz16 (sp); flag (0x02, false); break;  // LDS
        case 0x9F: case 0xAF: case 0xBF: wr16 (ea, sp); nz16 (sp); flag (0x02, false); break;         // STS
        case 0xCC: case 0xDC: case 0xEC: case 0xFC: { uint16_t v = v16(); setD (v); nz16 (v); flag (0x02, false); break; } // LDD
        case 0xDD: case 0xED: case 0xFD: wr16 (ea, d()); nz16 (d()); flag (0x02, false); break;      // STD
        case 0xCE: case 0xDE: case 0xEE: case 0xFE: x = v16(); nz16 (x); flag (0x02, false); break;  // LDX
        case 0xDF: case 0xEF: case 0xFF: wr16 (ea, x); nz16 (x); flag (0x02, false); break;          // STX
        default:
        {
            if (op >= 0x40 && op < 0x60)
            {
                uint8_t& r = op < 0x50 ? a : b;
                const int k = op & 0x0F;
                uint8_t res = unary (k, r);
                if (k != 0xD) r = res;
                break;
            }
            if (op >= 0x60 && op < 0x80)
            {
                const int k = op & 0x0F;
                if (k == 1 || k == 2 || k == 5 || k == 0xB)                     // AIM OIM EIM TIM
                {
                    uint8_t v = rd (ea);
                    uint8_t res = k == 1 || k == 0xB ? (uint8_t) (v & imm) : k == 2 ? (uint8_t) (v | imm) : (uint8_t) (v ^ imm);
                    nz8 (res); flag (0x02, false);
                    if (k != 0xB) wr (ea, res);
                    break;
                }
                uint8_t v = rd (ea);
                uint8_t res = unary (k, v);
                if (k != 0xD) wr (ea, res);
                break;
            }
            if (op >= 0x80)
            {
                uint8_t& r = (op & 0x40) ? b : a;
                const int k = op & 0x0F;
                switch (k)
                {
                    case 0x0: r = sub8 (r, v8(), 0); break;                      // SUB
                    case 0x1: sub8 (r, v8(), 0); break;                          // CMP
                    case 0x2: r = sub8 (r, v8(), cc & 1); break;                 // SBC
                    case 0x4: r = (uint8_t) (r & v8()); nz8 (r); flag (0x02, false); break; // AND
                    case 0x5: { uint8_t t = (uint8_t) (r & v8()); nz8 (t); flag (0x02, false); break; } // BIT
                    case 0x6: r = v8(); nz8 (r); flag (0x02, false); break;      // LDA
                    case 0x7: wr (ea, r); nz8 (r); flag (0x02, false); break;    // STA
                    case 0x8: r = (uint8_t) (r ^ v8()); nz8 (r); flag (0x02, false); break; // EOR
                    case 0x9: r = add8 (r, v8(), cc & 1); break;                 // ADC
                    case 0xA: r = (uint8_t) (r | v8()); nz8 (r); flag (0x02, false); break; // ORA
                    case 0xB: r = add8 (r, v8(), 0); break;                      // ADD
                    default: break;
                }
                break;
            }
            break;   // undefined opcode: treated as NOP
        }
    }
    advanceTimer (cyc);
    return cyc;
}

} // namespace spx90
