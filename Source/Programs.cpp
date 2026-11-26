#include "Programs.h"

namespace mfx
{
namespace
{
struct V { int pid; const char* value; const char* lcd = nullptr; };

ProgramDef make (const char* name, Algo algo, int variant, std::initializer_list<V> vs,
                 float balance = 100.0f, float output = 100.0f)
{
    ProgramDef p;
    p.name = name;
    p.algo = algo;
    p.variant = variant;
    p.balance = balance;
    p.output = output;
    for (const auto& v : vs)
    {
        if (v.pid >= ACT_RECORD)
        {
            p.pages.push_back ({ v.pid, v.value });
            continue;
        }
        const auto& d = paramDef (v.pid);
        p.pages.push_back ({ v.pid, v.lcd != nullptr ? v.lcd : d.lcd });
        float val;
        if (d.fmt == Fmt::Choice)
        {
            const int idx = choiceIndex (d.list, v.value);
            jassert (idx >= 0);
            val = (float) juce::jmax (0, idx);
        }
        else
            val = juce::String (v.value).getFloatValue();
        p.values.push_back ({ v.pid, val });
    }
    return p;
}

std::vector<ProgramDef> buildRom()
{
    std::vector<ProgramDef> r;
    r.push_back (make ("REV 1 HALL", Algo::Rev, 0,
        { { rev_time, "2.6" }, { rev_high, "0.6" }, { rev_delay, "30.0" }, { rev_hpf, "THRU" }, { rev_lpf, "8.0kHz" } }));
    r.push_back (make ("REV 2 ROOM", Algo::Rev, 1,
        { { rev_time, "1.5" }, { rev_high, "0.7" }, { rev_delay, "20.0" }, { rev_hpf, "THRU" }, { rev_lpf, "8.0kHz" } }));
    r.push_back (make ("REV 3 VOCAL", Algo::Rev, 2,
        { { rev_time, "2.4" }, { rev_high, "0.5" }, { rev_delay, "45.0" }, { rev_hpf, "80Hz" }, { rev_lpf, "8.0kHz" } }));
    r.push_back (make ("REV 4 PLATE", Algo::Rev, 3,
        { { rev_time, "1.8" }, { rev_high, "0.7" }, { rev_delay, "10.0" }, { rev_hpf, "40Hz" }, { rev_lpf, "10.0kHz" } }));
    r.push_back (make ("EARLY REF. 1", Algo::Er, 0,
        { { er_type, "HALL" }, { er_size, "2.0" }, { er_live, "5" }, { er_delay, "10.0" }, { er_lpf, "THRU" } }));
    r.push_back (make ("EARLY REF. 2", Algo::Er, 1,
        { { er_type, "HALL" }, { er_size, "2.0" }, { er_live, "5" }, { er_delay, "10.0" }, { er_lpf, "THRU" } }));
    r.push_back (make ("DELAY L,R", Algo::Delay, 0,
        { { dl_ltime, "100.0" }, { dl_lfb, "0" }, { dl_rtime, "200.0" }, { dl_rfb, "0" }, { dl_high, "1.0" } }));
    r.push_back (make ("STEREO ECHO", Algo::Echo, 0,
        { { ec_ltime, "170.0" }, { ec_lfb, "60" }, { ec_rtime, "178.0" }, { ec_rfb, "58" }, { ec_high, "0.9" } }));
    r.push_back (make ("STEREO FLANGE A", Algo::Flange, 0,
        { { fl_freq, "2.5" }, { fl_depth, "50" }, { fl_delay, "1.2" }, { fl_fb, "35" } }, 50.0f));
    r.push_back (make ("STEREO FLANGE B", Algo::Flange, 0,
        { { fl_freq, "0.5" }, { fl_depth, "90" }, { fl_delay, "1.0" }, { fl_fb, "40" } }, 75.0f));
    r.push_back (make ("CHORUS A", Algo::Chorus, 0,
        { { ch_freq, "0.2" }, { ch_dm, "50" }, { ch_am, "40" } }));
    r.push_back (make ("CHORUS B", Algo::Chorus, 1,
        { { ch_freq, "0.6" }, { ch_dm, "50" }, { ch_am, "10" } }));
    r.push_back (make ("STEREO PHASING", Algo::Phasing, 0,
        { { ph_freq, "1.1" }, { ph_depth, "100" }, { ph_delay, "3.0" } }));
    r.push_back (make ("TREMOLO", Algo::Tremolo, 0,
        { { tr_freq, "6.0" }, { tr_depth, "50" } }));
    r.push_back (make ("SYMPHONIC", Algo::Symphonic, 0,
        { { sy_freq, "0.7" }, { sy_depth, "50" } }));
    r.push_back (make ("GATE REVERB", Algo::Er, 2,      // same machine as E/R 2 (firmware: variant 2)
        { { er_type, "RANDOM" }, { er_size, "2.0" }, { er_live, "5" }, { er_delay, "20.0", "DELAY" }, { er_lpf, "6.3kHz" } }));
    r.push_back (make ("REVERSE GATE", Algo::Er, 3,
        { { er_type, "REVERSE" }, { er_size, "3.3" }, { er_live, "5" }, { er_delay, "25.0", "DELAY" }, { er_lpf, "THRU" } }));
    r.push_back (make ("ADR-NOISE GATE", Algo::Gate, 0,
        { { gt_tlev, "65" }, { gt_tdly, "-7" }, { gt_tmsk, "5" }, { gt_atk, "5" }, { gt_dcy, "5" },
          { gt_dlvl, "100" }, { gt_hold, "90" }, { gt_rel, "5" }, { gt_midi, "OFF" } }));
    r.push_back (make ("COMPRESSOR", Algo::Comp, 0,
        { { cp_tlev, "89" }, { cp_tdly, "-25" }, { cp_tmsk, "420" }, { cp_atk, "22" }, { cp_hold, "28" },
          { cp_hlvl, "1" }, { cp_rel, "525" }, { cp_midi, "OFF" } }));
    r.push_back (make ("REVERB & GATE", Algo::RevGate, 0,
        { { rg_time, "2.0" }, { rg_high, "0.6" }, { rg_delay, "10.0" }, { rg_hpf, "THRU" }, { rg_lpf, "THRU" },
          { rg_tlev, "65" }, { rg_hold, "150" }, { rg_rel, "5" }, { rg_midi, "OFF" } }));
    r.push_back (make ("PITCH CHANGE A", Algo::PitchA, 0,
        { { pa_pitch, "0" }, { pa_fine, "0" }, { pa_delay, "0.1" }, { pa_fb, "0" }, { pa_key, "C3" } }));
    r.push_back (make ("PITCH CHANGE B", Algo::PitchB, 0,
        { { pb_1pitch, "0" }, { pb_1fine, "8" }, { pb_1delay, "0.1" }, { pb_2pitch, "0" }, { pb_2fine, "-8" }, { pb_2delay, "20.0" } }));
    r.push_back (make ("PITCH CHANGE C", Algo::PitchC, 0,
        { { pc_lpitch, "0" }, { pc_lfine, "8" }, { pc_ldelay, "0.1" }, { pc_rpitch, "0" }, { pc_rfine, "-8" }, { pc_rdelay, "0.1" } }));
    r.push_back (make ("PITCH CHANGE D", Algo::PitchA, 1,
        { { pa_pitch, "0" }, { pa_fine, "0" }, { pa_delay, "0.1" }, { pa_fb, "0" }, { pa_key, "C3" } }));
    r.push_back (make ("FREEZE A", Algo::FreezeA, 0,
        { { fa_mode, "AUTO" }, { fa_tdly, "-5" }, { ACT_RECORD, "RECORD" }, { ACT_OVERDUB, "OVER DUB" },
          { ACT_PLAY, "PLAY" }, { fa_start, "0" }, { fa_end, "500" }, { fa_itrg, "OFF" } }));
    r.push_back (make ("FREEZE B", Algo::FreezeB, 0,
        { { fb_mode, "MANUAL" }, { fb_tdly, "-50" }, { ACT_RECORD, "RECORD" }, { ACT_OVERDUB, "OVER DUB" },
          { ACT_PLAY, "PLAY" }, { fb_pitch, "0" }, { fb_fine, "0" }, { fb_key, "C3" } }));
    r.push_back (make ("AUTO PAN", Algo::AutoPan, 0,
        { { pn_speed, "0.7" }, { pn_dir, "L->R" }, { pn_depth, "75" } }));
    r.push_back (make ("TRIGGERED PAN", Algo::TrigPan, 0,
        { { tp_tlev, "65" }, { tp_tdly, "-10" }, { tp_tmsk, "1000" }, { tp_atk, "22" }, { tp_pan, "525" },
          { tp_rel, "840" }, { tp_dir, "L->R" }, { tp_bal, "30" }, { tp_midi, "OFF" } }));
    r.push_back (make ("DELAY VIBRATO", Algo::Vibrato, 0,
        { { vb_tlev, "100" }, { vb_dly, "400" }, { vb_rise, "1400" }, { vb_freq, "7.0" }, { vb_depth, "40" }, { vb_midi, "ON" } }));
    r.push_back (make ("PARAMETRIC EQ", Algo::Peq, 0,
        { { eq_hpf, "THRU" }, { eq_mfrq, "500Hz" }, { eq_mgain, "0" }, { eq_mq, "1.0" }, { eq_hfrq, "2.0kHz" },
          { eq_hgain, "0" }, { eq_hq, "1.0" }, { eq_lpf, "THRU" }, { eq_delay, "0.1" } }));
    jassert ((int) r.size() == numRom);

    // Wet level compensation: makes every program about as loud as the
    // input at BALANCE 100% (measured with pink noise, VINTAGE, 48 kHz).
    // Trigger-driven programs (18, 25, 26, 28) are left at 0 dB.
    // v0.8: 0 dB for the programs whose built-in engine reproduces the levels of the unit
    // (A/B bench): all of them since v0.8.
    static const float makeup[numRom] = {
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    for (int i = 0; i < numRom; ++i) r[(size_t) i].makeupDb = makeup[i];
    return r;
}
}

const ProgramDef& programDef (int number)
{
    static const std::vector<ProgramDef> rom = buildRom();
    return rom[(size_t) juce::jlimit (1, numRom, number) - 1];
}

Memory romMemory (int number)
{
    const auto& p = programDef (number);
    Memory m;
    m.base = juce::jlimit (1, numRom, number);
    m.title = p.name;
    m.values = p.values;
    m.balance = p.balance;
    m.output = p.output;
    return m;
}

juce::ValueTree Memory::toTree (int number) const
{
    juce::ValueTree t ("MEMORY");
    t.setProperty ("number", number, nullptr);
    t.setProperty ("base", base, nullptr);
    t.setProperty ("title", title, nullptr);
    t.setProperty ("balance", balance, nullptr);
    t.setProperty ("output", output, nullptr);
    t.setProperty ("lists", listFormat, nullptr);
    for (const auto& v : values)
    {
        juce::ValueTree pv ("P");
        pv.setProperty ("id", paramDef (v.first).id, nullptr);
        pv.setProperty ("v", v.second, nullptr);
        t.appendChild (pv, nullptr);
    }
    return t;
}

Memory Memory::fromTree (const juce::ValueTree& t)
{
    Memory m = romMemory (juce::jlimit (1, numRom, (int) t.getProperty ("base", 1)));
    m.title = t.getProperty ("title", m.title).toString().substring (0, 16);
    m.balance = (float) t.getProperty ("balance", m.balance);
    m.output = (float) t.getProperty ("output", m.output);
    const int lists = (int) t.getProperty ("lists", 1);   // v0.6 and older: 1/3-octave lists
    for (auto& v : m.values)
    {
        for (const auto& pv : t)
            if (pv.getProperty ("id").toString() == paramDef (v.first).id)
            {
                const auto& d = paramDef (v.first);
                float x = (float) pv.getProperty ("v", v.second);
                if (d.fmt == Fmt::Choice)
                {
                    int ix = juce::roundToInt (x);
                    if (lists < listFormat) ix = migrateListIndex (d.list, ix);
                    x = (float) juce::jlimit (0, choiceList (d.list).size() - 1, ix);
                }
                else
                    x = juce::jlimit (d.min, d.max, x);
                v.second = x;
            }
    }
    return m;
}
}
