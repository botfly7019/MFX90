// Offline checks of the MFX90 processor: all 30 programs in VINTAGE and HI-FI,
// LCD pages, memory protection, store/recall and state round trip; ROM mode
// (v0.6) when MFX90_TEST_ROM names the user's ROM file.
#include "PluginProcessor.h"
#include "AbBench.h"
#include "SettingsPanel.h"
#include <juce_dsp/juce_dsp.h>
#include <cstdio>

using namespace mfx;

static void setP (MFX90Processor& p, const char* id, float v)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

// POWER on, then past the power-up hold (dry for about 1 s, like the display test)
static void powerUp (MFX90Processor& p)
{
    setP (p, gid::power, 1.0f);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int k = 0; k < (int) (p.getSampleRate() * 1.1 / 512) + 1; ++k) { buf.clear(); p.processBlock (buf, midi); }
}

// trigger of the triggered programs: FOOT TRIGGER on, then the footswitch
static void trig (MFX90Processor& p)
{
    if (! p.panel->footTriggerLed()) p.panel->keyFootTrigger();
    p.panel->footswitch();
}

struct Result { float peak = 0, rms = 0; bool bad = false; };

static Result run (MFX90Processor& p, double sr, int seconds, bool trigger)
{
    const int block = 512;
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    juce::Random rnd (42);
    Result r;
    double sum = 0; long cnt = 0;
    const int total = (int) (sr * seconds);
    for (int pos = 0; pos < total; pos += block)
    {
        if (trigger && pos == block * 4) trig (p);
        if (trigger && pos == 0 && seconds == 1) trig (p);
        for (int i = 0; i < block; ++i)
        {
            const int t = pos + i;
            const bool burst = (t % (int) (sr / 2)) < (int) (sr * 0.06);   // 60 ms burst every 0.5 s
            const float x = burst ? 0.5f * (rnd.nextFloat() * 2 - 1) : 0.0f;
            buf.setSample (0, i, x);
            buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
            {
                const float y = buf.getSample (ch, i);
                if (! std::isfinite (y)) r.bad = true;
                r.peak = std::max (r.peak, std::abs (y));
                if (pos > sr * 0.1) { sum += (double) y * y; ++cnt; }
            }
    }
    r.rms = (float) std::sqrt (sum / std::max (1L, cnt));
    return r;
}


static void debugLatency()
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        MFX90Processor p;
        p.setPlayConfigDetails (2, 2, sr, 512);
        setP (p, gid::vintage, 1.0f);
        p.prepareToPlay (sr, 512);
        powerUp (p);
        p.panel->recallMemory (30);           // PARAMETRIC EQ, flat, DLY 0.1 ms
        setP (p, gid::balance, 100.0f);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        int peakAt = -1; float best = 0;
        for (int b = 0; b < 8; ++b)
        {
            buf.clear();
            if (b == 2) { buf.setSample (0, 0, 1.0f); buf.setSample (1, 0, 1.0f); }
            p.processBlock (buf, midi);
            for (int i = 0; i < 512; ++i)
                if (std::abs (buf.getSample (0, i)) > best) { best = std::abs (buf.getSample (0, i)); peakAt = b * 512 + i - 1024; }
        }
        std::printf ("%.0f Hz: reported latency %d, wet impulse peak at %d (DLY 0.1 ms = %.1f samples)\n",
                     sr, p.getLatencySamples(), peakAt, 0.0001 * sr);
    }
}


#include "PluginEditor.h"
static void snapshot (const char* path, int memory, bool power, int pages, int memSteps = 0, int utilPages = 0, bool foot = false)
{
    MFX90Processor p;
    p.setPlayConfigDetails (2, 2, 48000, 512);
    p.prepareToPlay (48000, 512);
    p.panel->recallMemory (memory);
    for (int k = 0; k < pages; ++k) p.panel->keyParameter();
    setP (p, gid::power, power ? 1.0f : 0.0f);
    for (int k = 0; k < memSteps; ++k) p.panel->keyMemory (1);
    if (memSteps > 0) juce::Thread::sleep (1700);
    for (int k = 0; k < utilPages; ++k) p.panel->keyUtility();
    if (foot != p.panel->footTriggerLed()) p.panel->keyFootTrigger();
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 512; ++i) { buf.setSample (0, i, 0.98f); buf.setSample (1, i, 0.98f); }
    p.processBlock (buf, midi);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (1211, 400);
   #if JUCE_MODAL_LOOPS_PERMITTED
    juce::MessageManager::getInstance()->runDispatchLoopUntil (45);   // a few timer ticks: meter
   #endif
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    juce::File f (path);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
}


// wet level of every program relative to the input (BALANCE 100%), in dB
static void measureLevels()
{
    for (bool vintage : { true, false })
    {
        MFX90Processor p;
        p.setPlayConfigDetails (2, 2, 48000, 512);
        setP (p, gid::vintage, vintage ? 1.0f : 0.0f);
        p.prepareToPlay (48000, 512);
        powerUp (p);
        std::printf ("\n%s\n", vintage ? "VINTAGE" : "HI-FI");
        for (int n = 1; n <= 30; ++n)
        {
            p.panel->recallMemory (n);
            setP (p, gid::balance, 100.0f);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            juce::Random rnd (7);
            float b0 = 0, b1 = 0, b2 = 0;   // pinkish noise
            double sin = 0, sout = 0;
            const int blocks = 48000 * 6 / 512;
            for (int b = 0; b < blocks; ++b)
            {
                if (b == 4) trig (p);
                for (int i = 0; i < 512; ++i)
                {
                    const int t = b * 512 + i;
                    const float w = rnd.nextFloat() * 2 - 1;
                    b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
                    const float pink = (b0 + b1 + b2 + w * 0.1848f) * 0.11f;
                    const float env = ((t / 12000) % 2 == 0) ? 1.0f : 0.15f;   // 250 ms loud, 250 ms soft
                    const float x = pink * env;
                    buf.setSample (0, i, x); buf.setSample (1, i, x);
                    if (b > 40) sin += (double) x * x;
                }
                p.processBlock (buf, midi);
                if (b > 40)
                    for (int i = 0; i < 512; ++i)
                        sout += 0.5 * ((double) buf.getSample (0, i) * buf.getSample (0, i) + (double) buf.getSample (1, i) * buf.getSample (1, i));
            }
            const double db = 10.0 * std::log10 ((sout + 1e-12) / (sin + 1e-12));
            std::printf ("%2d %-16s %+6.1f dB\n", n, programDef (n).name.toRawUTF8(), db);
        }
    }
}


// signal on the left channel only: dry level (BALANCE 0) and wet level vs bypass
static void oneSided()
{
    MFX90Processor p;
    p.setPlayConfigDetails (2, 2, 48000, 512);
    p.prepareToPlay (48000, 512);
    powerUp (p);
    p.panel->recallMemory (7);   // DELAY L,R
    for (float bal : { 0.0f, 100.0f })
    {
        setP (p, gid::balance, bal);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        juce::Random rnd (3);
        double sin = 0, sout = 0;
        for (int b = 0; b < 300; ++b)
        {
            for (int i = 0; i < 512; ++i) { const float x = 0.2f * (rnd.nextFloat() * 2 - 1); buf.setSample (0, i, x); buf.setSample (1, i, 0.0f); if (b > 50) sin += (double) x * x; }
            p.processBlock (buf, midi);
            if (b > 50) for (int i = 0; i < 512; ++i) sout += (double) buf.getSample (0, i) * buf.getSample (0, i);
        }
        std::printf ("left-only input, BALANCE %.0f%%: left output %+5.1f dB vs input\n", bal, 10.0 * std::log10 (sout / sin));
    }
}


// RT60 of the reverb programs (Schroeder backward integration of the impulse response)
static void measureRt()
{
    const double sr = 48000;
    for (int n : { 1, 2, 3, 4, 20 })
    {
        for (bool vintage : { true, false })
        {
            MFX90Processor p;
            p.setPlayConfigDetails (2, 2, sr, 512);
            setP (p, gid::vintage, vintage ? 1.0f : 0.0f);
            p.prepareToPlay (sr, 512);
            powerUp (p);
            p.panel->recallMemory (n);
            setP (p, gid::balance, 100.0f);
            if (n == 20) setP (p, "rg_tlev", 1.0f);   // gate never opens on its own: measure via trigger off
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            std::vector<double> e;
            const int blocks = (int) (sr * 8 / 512);
            for (int b = 0; b < blocks; ++b)
            {
                buf.clear();
                if (b == 2) { buf.setSample (0, 0, 1.0f); buf.setSample (1, 0, 1.0f); }
                p.processBlock (buf, midi);
                if (b >= 2) for (int i = 0; i < 512; ++i) e.push_back ((double) buf.getSample (0, i) * buf.getSample (0, i) + (double) buf.getSample (1, i) * buf.getSample (1, i));
            }
            std::vector<double> sch (e.size());
            double acc = 0;
            for (int i = (int) e.size() - 1; i >= 0; --i) { acc += e[(size_t) i]; sch[(size_t) i] = acc; }
            auto tAt = [&] (double db) { for (size_t i = 0; i < sch.size(); ++i) if (10 * std::log10 (sch[i] / sch[0]) <= db) return (double) i / sr; return -1.0; };
            const double t5 = tAt (-5), t35 = tAt (-35);
            const double rt60 = (t35 - t5) * 2.0;    // T30 extrapolated
            std::printf ("%2d %-14s %s  RT60 %.2f s (set %.1f s)\n", n, programDef (n).name.toRawUTF8(), vintage ? "VINT" : "HIFI",
                         rt60, n == 20 ? 2.0 : (double) programDef (n).values[0].second);
        }
    }
}

static void debugFreeze()
{
    MFX90Processor p;
    p.setPlayConfigDetails (2, 2, 48000, 512);
    setP (p, gid::vintage, 0.0f);
    p.prepareToPlay (48000, 512);
    powerUp (p);
    p.panel->recallMemory (26);
    setP (p, gid::balance, 100.0f);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 200; ++b)
    {
        if (b == 2) trig (p);
        if (b == 120) { for (int k = 0; k < 4; ++k) p.panel->keyParameter(); p.panel->keyValue (1);
                        std::printf ("page [%s]\n", p.panel->lcdLine (1).toRawUTF8()); }
        for (int i = 0; i < 512; ++i) { const float x = (b >= 2 && b < 8) ? 0.3f * std::sin (0.05f * (float) (b * 512 + i)) : 0.0f; buf.setSample (0, i, x); buf.setSample (1, i, x); }
        p.processBlock (buf, midi);
        if (b % 10 == 0 || (b >= 118 && b < 140)) std::printf ("block %3d out peak %.3f\n", b, buf.getMagnitude (0, 0, 512));
    }
}

static int check (bool ok, const char* what, const juce::String& got = {})
{
    std::printf ("%-48s %s %s\n", what, ok ? "ok" : "FAIL", got.toRawUTF8());
    return ok ? 0 : 1;
}

// v0.7: frequency lists of the unit (1/6 octave) and migration of values saved by v0.6
static int migrationChecks()
{
    int f = 0;
    std::printf ("\n=== v0.7 lists and migration ===\n");
    f += check (choiceList (List::Hpf).size() == 32 && choiceList (List::Lpf).size() == 23
                && choiceList (List::EqMid).size() == 23 && choiceList (List::EqHi).size() == 21,
                "1/6-octave lists: HPF 32, LPF 23, MID 23, HI 21");
    f += check (choiceList (List::PeqLpf).contains ("11.0kHz"), "PEQ LPF reaches 11 kHz");
    f += check (migrateListIndex (List::EqMid, 2) == choiceIndex (List::EqMid, "500Hz")
                && migrateListIndex (List::Hpf, 5) == choiceIndex (List::Hpf, "80Hz")
                && migrateListIndex (List::Lpf, 21) == choiceIndex (List::Lpf, "THRU"),
                "old list index -> same frequency");
    {
        auto t = romMemory (30).toTree (31);
        t.removeProperty ("lists", nullptr);
        for (auto pv : t)
            if (pv.getProperty ("id").toString() == "eq_mfrq") pv.setProperty ("v", 7, nullptr);   // v0.6: 1.6kHz
        const auto m = Memory::fromTree (t);
        float v = -1;
        for (auto& x : m.values) if (x.first == eq_mfrq) v = x.second;
        f += check (juce::roundToInt (v) == choiceIndex (List::EqMid, "1.6kHz"), "v0.6 memory migrated", juce::String (v));
    }
    {
        MFX90Processor p;
        juce::MemoryBlock mb;
        p.getStateInformation (mb);
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        xml->setAttribute ("version", 2);
        for (auto* e : xml->getChildIterator())
            for (auto* pe : e->getChildIterator())
                if (pe->getStringAttribute ("id") == "eq_hfrq") pe->setAttribute ("value", 7.0);   // v0.6: 4.0kHz
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        MFX90Processor q;
        q.setStateInformation (old.getData(), (int) old.getSize());
        const float v = q.apvts.getRawParameterValue ("eq_hfrq")->load();
        f += check (juce::roundToInt (v) == choiceIndex (List::EqHi, "4.0kHz"), "v0.6 project state migrated", juce::String (v));
    }
    f += check (stepValue (rev_time, 5.0f, 1) == 5.5f && stepValue (rev_time, 20.0f, 1) == 25.0f
                && stepValue (rev_time, 95.0f, 1) == 99.0f, "REV TIME steps of the unit");
    f += check (stepValue (rg_rel, 5.0f, 1) == 6.0f && stepValue (rg_rel, 525.0f, 1) == 600.0f,
                "RELEASE steps of the unit");
    // v0.8: steps checked on the display of the firmware
    {
        bool ok = true;
        for (int pid : { gt_tmsk, gt_atk, gt_dcy, gt_rel, cp_tmsk, cp_atk, cp_rel, tp_tmsk, tp_atk, tp_pan, tp_rel, vb_rise })
            ok = ok && valueTable (pid).size() == 52 && stepValue (pid, 10.0f, 1) == 13.0f && stepValue (pid, 32000.0f, 1) == 32000.0f
                    && stepValue (pid, 5.0f, -1) == 5.0f;
        f += check (ok, "envelope times (TRG MSK, ATTACK, DECAY, RELEASE, PANNING, VIB RISE) on the table of the unit");
        f += check (stepValue (gt_hold, 150.0f, 1) == 151.0f && stepValue (vb_dly, 999.0f, 1) == 1000.0f && stepValue (cp_hold, 30000.0f, 1) == 30000.0f,
                    "HOLD / VIB DLY steps of 1 ms up to 30000");
        f += check (stepValue (fa_tdly, 200.0f, 1) == 201.0f && stepValue (fb_tdly, -500.0f, -1) == -500.0f && stepValue (fa_end, 300.0f, -1) == 299.0f,
                    "FREEZE TRG DLY / START / END steps of 1 ms");
        f += check (paramDef (pb_1delay).max == 391.0f && paramDef (pb_2delay).max == 400.0f, "PITCH B 1 DLY up to 391.0 ms");
    }
    return f;
}

// v0.5: UTILITY pages, FOOT TRIGGER / footswitch, MIDI banks, lookahead, power-up, JSON
static int utilityChecks()
{
    int f = 0;
    std::printf ("\n=== UTILITY / footswitch / MIDI / lookahead ===\n");
    MFX90Processor p;
    p.setPlayConfigDetails (2, 2, 48000, 512);
    setP (p, gid::vintage, 0.0f);
    p.prepareToPlay (48000, 512);
    powerUp (p);
    auto& pn = *p.panel;
    auto l0 = [&] { return pn.lcdLine (0).trimEnd(); };
    auto l1 = [&] { return pn.lcdLine (1).trimEnd(); };

    // EDIT TITLE on ROM: read only
    pn.recallMemory (3);
    pn.keyUtility();
    f += check (pn.utilityLed() && ! pn.parameterLed() && ! pn.balanceLed(), "UTILITY LED on, PARAMETER/BALANCE off");
    f += check (l1() == "EDIT TITLE" && pn.titleCursor() == 0, "page 1 EDIT TITLE", "[" + l1() + "]");
    pn.keyValue (1);
    f += check (l1() == "#1~#30 READ ONLY", "title of ROM memory protected", "[" + l1() + "]");
    pn.keyStore(); pn.keyRecall(); pn.keyMemory (1);
    f += check (pn.currentMemory() == 3 && pn.displayNumber() == 3, "STORE/RECALL/MEMORY blocked in UTILITY");
    for (int k = 0; k < 4; ++k) pn.keyUtility();
    f += check (! pn.utilityLed() && pn.parameterLed(), "UTILITY off after the 4 pages");

    // EDIT TITLE on a user memory
    pn.recallMemory (31);
    pn.keyUtility();
    const auto before = l0();
    pn.keyBalance(); pn.keyBalance();
    f += check (pn.titleCursor() == 2, "BALANCE moves the cursor right", juce::String (pn.titleCursor()));
    pn.keyParameter();
    f += check (pn.titleCursor() == 1, "PARAMETER moves the cursor left", juce::String (pn.titleCursor()));
    pn.keyValue (1);
    f += check (l0() != before && pn.memoryTitle (31) == l0(), "title edited", "[" + before + "] -> [" + l0() + "]");
    pn.keyValue (-1);
    f += check (l0() == before, "title restored with value down", "[" + l0() + "]");

    // MIDI CONTROL
    pn.keyUtility();
    f += check (l0() == "MIDI CONTROL" && l1() == "BANK:A  ch=OMNI", "MIDI CONTROL default", "[" + l1() + "]");
    f += check (pn.midiMemory (5, 4) == 5 && pn.midiAccepts (9), "bank A OMNI: PGM 5 -> MEM 5");
    pn.keyMemory (1); pn.keyMemory (1); pn.keyMemory (1);              // OMNI -> OFF -> 1 -> 2
    f += check (l1() == "BANK:A  ch= 2", "bank A channel 2", "[" + l1() + "]");
    f += check (pn.midiMemory (3, 4) == -1 && pn.midiMemory (2, 4) == 5 && ! pn.midiAccepts (3), "only channel 2 accepted");
    pn.keyValue (1);
    f += check (l1() == "BANK:B  ch=OFF", "bank B", "[" + l1() + "]");

    // MIDI PGM CHANGE (bank B selected)
    pn.keyUtility();
    f += check (l0() == "MIDI PGM CHANGE" && l1() == "PGM  1 = MEM 1", "MIDI PGM CHANGE page", "[" + l1() + "]");
    pn.keyValue (-1);
    f += check (l1() == "PGM128 = MEM38", "PGM 128 wraps to MEM 38", "[" + l1() + "]");
    pn.keyMemory (1);
    f += check (l1() == "PGM128 = MEM39", "MEMORY key changes the memory", "[" + l1() + "]");

    // F.SW MEMORY RCL
    pn.keyUtility();
    f += check (l0() == "F.SW MEMORY RCL" && l1() == "RANGE  1 TO 30", "F.SW range default", "[" + l1() + "]");
    for (int k = 0; k < 4; ++k) pn.keyValue (1);                       // start 5
    for (int k = 0; k < 27; ++k) pn.keyMemory (-1);                    // end 3
    f += check (l1() == "RANGE  5 TO  3", "range 5 TO 3 (reverse)", "[" + l1() + "]");
    pn.keyUtility();
    f += check (! pn.utilityLed(), "back to normal");

    // footswitch with FOOT TRIGGER off: steps the memories of the range
    if (pn.footTriggerLed()) pn.keyFootTrigger();
    pn.recallMemory (12);
    juce::String seq;
    for (int k = 0; k < 4; ++k) { pn.footswitch(); seq << pn.currentMemory() << " "; }
    f += check (seq == "5 4 3 5 ", "footswitch steps 5 4 3 5 (from 12)", seq);
    pn.keyFootTrigger();
    f += check (pn.footTriggerLed(), "FOOT TRIGGER LED on");
    pn.footswitch();
    f += check (pn.currentMemory() == 5, "footswitch triggers (no memory change)");

    // STORE on ROM
    pn.recallMemory (2);
    pn.keyStore();
    f += check (l1() == "#1~#30 READ ONLY", "STORE on ROM", "[" + l1() + "]");

    // BALANCE LED
    pn.recallMemory (1);
    pn.keyBalance();
    f += check (pn.balanceLed() && ! pn.parameterLed(), "BALANCE LED on BALANCE page");
    pn.keyParameter();
    f += check (! pn.balanceLed() && pn.parameterLed(), "PARAMETER LED on parameter pages");

    // INPUT 10 = +10 dB
    f += check (std::abs (juce::Decibels::gainToDecibels (inputGain (10.0f)) - 10.0f) < 0.01f, "INPUT 10 = +10 dB");

    // lookahead: latency of GATE / COMP / TRG PAN, attack not cut with negative TRG DLY
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int prog : { 18, 19, 28, 1 })
    {
        pn.recallMemory (prog);
        buf.clear(); p.processBlock (buf, midi); p.processBlock (buf, midi);
        const int want = prog == 1 ? 0 : 4800;
        f += check (p.getLatencySamples() == want, ("latency program " + juce::String (prog)).toRawUTF8(),
                    juce::String (p.getLatencySamples()));
    }
    {
        pn.recallMemory (18);
        setP (p, gid::balance, 100.0f);
        juce::Random rnd (5);
        std::vector<float> in, out;
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const int t = b * 512 + i;
                const float x = (t >= 5000 && t < 8000) ? 0.5f * (rnd.nextFloat() * 2 - 1) : 0.0f;
                buf.setSample (0, i, x); buf.setSample (1, i, x); in.push_back (x);
            }
            p.processBlock (buf, midi);
            for (int i = 0; i < 512; ++i) out.push_back (buf.getSample (0, i));
        }
        double ei = 0, eo = 0;
        // v0.9: the wet signal comes as late as on the unit: 131 + |TRG DLY| * 31.25 samples at
        // 31.25 kHz after the latency (factory TRG DLY -7 ms: 349 -> 536 samples at 48 kHz)
        const int late = 4800 + (int) std::lround ((131.0 + std::floor (7.0 * 31.25)) * 48000.0 / 31250.0);
        for (int t = 5000; t < 5000 + 96; ++t) { ei += (double) in[(size_t) t] * in[(size_t) t]; eo += (double) out[(size_t) t + late] * out[(size_t) t + late]; }
        const double db = 10.0 * std::log10 ((eo + 1e-12) / ei);
        f += check (db > -3.0, "GATE: first 2 ms of the attack kept (late as on the unit)", juce::String (db, 1) + " dB");
        double eEarly = 0;
        for (int t = 5000; t < 5000 + 400; ++t) eEarly += (double) out[(size_t) t + 4800] * out[(size_t) t + 4800];
        f += check (eEarly < 1e-9, "GATE: no wet signal before the unit's delay", juce::String (eEarly));
    }

    // power-up: dry for about 1 s
    {
        MFX90Processor q;
        q.setPlayConfigDetails (2, 2, 48000, 512);
        setP (q, gid::vintage, 0.0f);
        q.prepareToPlay (48000, 512);
        q.panel->recallMemory (1);
        setP (q, gid::balance, 100.0f);
        setP (q, gid::power, 1.0f);
        juce::Random rnd (9);
        double diffEarly = 0, diffLate = 0;
        for (int b = 0; b < 200; ++b)
        {
            for (int i = 0; i < 512; ++i) { const float x = 0.3f * (rnd.nextFloat() * 2 - 1); buf.setSample (0, i, x); buf.setSample (1, i, x); }
            juce::AudioBuffer<float> copy (buf);
            q.processBlock (buf, midi);
            for (int i = 0; i < 512; ++i)
            {
                const double d = std::abs (buf.getSample (0, i) - copy.getSample (0, i));
                if (b < 80) diffEarly = std::max (diffEarly, d);
                if (b > 120) diffLate = std::max (diffLate, d);
            }
        }
        f += check (diffEarly < 1e-6 && diffLate > 1e-3, "power-up: dry for 1 s, then the effect",
                    juce::String (diffEarly, 7) + " / " + juce::String (diffLate, 3));
    }

    // JSON export / import
    {
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("mfx90_test_bank.json");
        pn.recallMemory (31);
        const auto t31 = pn.memoryTitle (31);
        f += check (pn.exportJson (file), "export JSON");
        pn.keyUtility(); pn.keyValue (1); pn.keyValue (1);
        for (int k = 0; k < 4; ++k) pn.keyUtility();
        const auto changed = pn.memoryTitle (31);
        const bool ok = pn.importJson (file);
        f += check (ok && changed != t31 && pn.memoryTitle (31) == t31, "import JSON restores memory 31",
                    "[" + changed + "] -> [" + pn.memoryTitle (31) + "]");
        file.deleteFile();
    }

    // state: utility settings in the project
    {
        juce::MemoryBlock mb;
        p.getStateInformation (mb);
        MFX90Processor q;
        q.setStateInformation (mb.getData(), (int) mb.getSize());
        f += check (q.panel->footTriggerLed() && q.panel->midiMemory (2, 4) == 5 && q.panel->midiMemory (1, 4) == -1,
                    "utility settings in the project state");
    }
    return f;
}

// ------------------------------------------------------------------ v0.6: ROM mode
// Runs only when MFX90_TEST_ROM names the user's SPX90 ROM file (never in the repository).
struct RomRig
{
    MFX90Processor p;
    double sr;
    int block = 512;
    juce::AudioBuffer<float> buf { 2, 512 };
    juce::MidiBuffer midi;
    double phase = 0.0;
    float amp = 0.0f, freq = 200.0f;
    float maxStep = 0.0f, lastY = 0.0f;
    std::vector<float> capL;
    bool capture = false;

    explicit RomRig (double rate) : sr (rate)
    {
        p.setPlayConfigDetails (2, 2, sr, block);
        p.prepareToPlay (sr, block);
    }
    void blockOnce()
    {
        for (int i = 0; i < block; ++i)
        {
            const float x = amp * (float) std::sin (phase);
            phase += 2.0 * juce::MathConstants<double>::pi * freq / sr;
            buf.setSample (0, i, x); buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);
        midi.clear();
        for (int i = 0; i < block; ++i)
        {
            const float y = buf.getSample (0, i);
            maxStep = std::max (maxStep, std::abs (y - lastY));
            lastY = y;
            if (capture) capL.push_back (y);
        }
    }
    void runFor (double seconds)
    {
        const int n = (int) (seconds * sr / block) + 1;
        for (int k = 0; k < n; ++k) blockOnce();
       #if JUCE_MODAL_LOOPS_PERMITTED
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1);   // async updates (BYPASS, programs)
       #endif
    }
    juce::String lcd() const { return p.rom.lcdLine (0).trim() + " | " + p.rom.lcdLine (1).trim(); }
    float rmsOf (double seconds)
    {
        capL.clear(); capture = true; runFor (seconds); capture = false;
        double s = 0; for (auto v : capL) s += (double) v * v;
        return (float) std::sqrt (s / std::max<size_t> (1, capL.size()));
    }
};

static int romChecks (const juce::File& romFile)
{
    int f = 0;
    std::printf ("\n=== ROM mode (%s) ===\n", romFile.getFileName().toRawUTF8());

    // recognition
    {
        const auto tmp = juce::File::createTempFile ("bin");
        tmp.replaceWithText ("not a rom");
        MFX90Processor p;
        juce::String msg;
        f += check (! p.loadRom (tmp, false, msg) && ! p.romMode(), "short file refused", msg);
        juce::MemoryBlock junk (32768, true);
        tmp.replaceWithData (junk.getData(), junk.getSize());
        f += check (! p.loadRom (tmp, false, msg) && ! p.romMode(), "32 KB without version string refused", msg);
        tmp.deleteFile();
        f += check (p.loadRom (romFile, false, msg) && p.romMode(), "SPX90 V1.2 ROM accepted", msg);
        f += check (p.romStatus().contains ("V1.2"), "status shows the version", p.romStatus());
    }

    RomRig rig (48000.0);
    auto& p = rig.p;
    juce::String msg;
    p.loadRom (romFile, false, msg);
    setP (p, gid::power, 1.0f);

    // first power-on without RAM: MEMORY INITIALIZE, then the last program (REV 1)
    rig.runFor (3.0);
    f += check (p.rom.snapshotRunning() && p.rom.currentMemory() == 1, "first boot: memory 1", rig.lcd());
    f += check (p.getProgramName (30) == p.getProgramName (0), "memory 31 = factory REV 1 after initialize", p.getProgramName (30));
    f += check (p.getProgramName (29) == "PARAMETRIC EQ.", "memory 30 title from the ROM", p.getProgramName (29));
    f += check (p.getLatencySamples() > 0, "latency reported", juce::String (p.getLatencySamples()));

    // host program change -> firmware recall
    p.setCurrentProgram (29);
    rig.runFor (0.6);
    f += check (p.getCurrentProgram() == 29 && rig.lcd().contains ("PARAMETRIC EQ"), "host program 30 recalled", rig.lcd());

    // PEQ flat: unity gain (BALANCE 100 %), output aligned with the reported latency
    rig.amp = 0.25f; rig.freq = 440.0f;
    rig.runFor (0.3);
    const float g = rig.rmsOf (0.5) / (0.25f / std::sqrt (2.0f));
    f += check (std::abs (juce::Decibels::gainToDecibels (g)) < 1.0f, "PEQ flat: unity gain (+-1 dB)",
                juce::String (juce::Decibels::gainToDecibels (g), 2) + " dB");
    {
        rig.amp = 0.0f; rig.runFor (0.3);
        rig.capL.clear(); rig.capture = true;
        // one impulse at the start of a block
        for (int i = 0; i < rig.block; ++i) { rig.buf.setSample (0, i, i == 0 ? 0.5f : 0.0f); rig.buf.setSample (1, i, i == 0 ? 0.5f : 0.0f); }
        p.processBlock (rig.buf, rig.midi);
        for (int i = 0; i < rig.block; ++i) rig.capL.push_back (rig.buf.getSample (0, i));
        for (int k = 0; k < 4; ++k) { rig.buf.clear(); p.processBlock (rig.buf, rig.midi); for (int i = 0; i < rig.block; ++i) rig.capL.push_back (rig.buf.getSample (0, i)); }
        rig.capture = false;
        int at = 0; for (int i = 1; i < (int) rig.capL.size(); ++i) if (std::abs (rig.capL[(size_t) i]) > std::abs (rig.capL[(size_t) at])) at = i;
        // PEQ DLY 0.1 ms + DSP pipeline: a few samples after the converter latency
        const int extra = at - p.getLatencySamples();
        f += check (extra >= 0 && extra < 12, "impulse after the reported latency + PEQ DLY", juce::String (at) + " vs " + juce::String (p.getLatencySamples()));
    }

    // panel keys through the matrix: MEMORY up x2 (preview) + RECALL
    p.rom.tap (RomEngine::kMemUp);
    p.rom.tap (RomEngine::kMemUp);
    rig.runFor (0.6);
    f += check (p.rom.currentMemory() == 30, "MEMORY up only selects (no recall yet)", juce::String (p.rom.currentMemory()));
    p.rom.tap (RomEngine::kRecall);
    rig.runFor (0.6);
    f += check (p.rom.currentMemory() == 32, "RECALL loads the selected memory (32)", rig.lcd());

    // MIDI program change (bank A, OMNI by default): PC 5 -> memory 5
    rig.midi.addEvent (juce::MidiMessage::programChange (1, 4), 0);
    rig.runFor (0.6);
    f += check (p.rom.currentMemory() == 5 && p.getCurrentProgram() == 4, "MIDI program change 5", rig.lcd());

    // click-free program changes: 200 Hz sine, between programs whose own output has no
    // abrupt onset (a long delay starts its echo abruptly, as on the hardware). Before the
    // reload mute of v0.6 these changes produced full-scale bursts (step 5.3).
    rig.amp = 0.25f; rig.freq = 200.0f;
    p.setCurrentProgram (0); rig.runFor (1.0);
    rig.maxStep = 0.0f;
    for (int prog : { 29, 10, 0, 2, 29, 14, 20, 29 }) { p.setCurrentProgram (prog); rig.runFor (0.8); }
    f += check (rig.maxStep < 0.05f, "program changes without clicks", "max step " + juce::String (rig.maxStep, 4));

    // BYPASS key -> analog bypass line -> host parameter follows
    p.setCurrentProgram (0); rig.runFor (0.6);
    p.rom.tap (RomEngine::kBypass);
    rig.runFor (0.4);
    f += check (p.rom.bypassLine() && (p.rom.leds() & RomEngine::ledBypass) != 0, "BYPASS key: line + LED", rig.lcd());
    f += check (p.apvts.getRawParameterValue (gid::bypass)->load() > 0.5f, "host BYPASS follows the firmware");
    const float byp = rig.rmsOf (0.3) / (0.25f / std::sqrt (2.0f));
    f += check (std::abs (juce::Decibels::gainToDecibels (byp)) < 0.5f, "bypass = dry signal", juce::String (byp, 3));
    setP (p, gid::bypass, 0.0f);
    rig.runFor (0.4);
    f += check (! p.rom.bypassLine(), "host BYPASS off presses the key once");

    // FOOT TRIGGER key and LED
    p.rom.tap (RomEngine::kFootTrigger);
    rig.runFor (0.4);
    f += check ((p.rom.leds() & RomEngine::ledFootTrigger) != 0, "FOOT TRIGGER key: LED on");
    p.rom.tap (RomEngine::kFootTrigger);
    rig.runFor (0.4);
    f += check ((p.rom.leds() & RomEngine::ledFootTrigger) == 0, "FOOT TRIGGER key: LED off");

    // foot switch (MEMORY TRIGGER jack) with FOOT TRIGGER off: next memory of F.SW range
    const int before = p.rom.currentMemory();
    p.rom.tap (RomEngine::kFootSwitch);
    rig.runFor (0.6);
    f += check (p.rom.currentMemory() == before + 1, "foot switch: next memory", juce::String (before) + " -> " + juce::String (p.rom.currentMemory()));

    // STORE: DELAY L,R into memory 31 (EDIT, MEMORY up to 31, STORE)
    p.setCurrentProgram (6); rig.runFor (0.6);
    p.rom.tap (RomEngine::kParameter);
    p.rom.tap (RomEngine::kValueUp);
    for (int k = 0; k < 24; ++k) p.rom.tap (RomEngine::kMemUp);
    p.rom.tap (RomEngine::kStore);
    rig.runFor (6.0);
    f += check (p.getProgramName (30) == "DELAY L,R", "STORE into memory 31", p.getProgramName (30) + " / " + rig.lcd());

    // state: battery RAM in the project, normal boot (no LOW BATTERY) in a new instance
    juce::MemoryBlock mb;
    rig.runFor (2.2);   // RAM copy is refreshed every block after the boot
    p.getStateInformation (mb);
    {
        RomRig rig2 (44100.0);
        rig2.p.loadRom (romFile, false, msg);
        rig2.p.setStateInformation (mb.getData(), (int) mb.getSize());
        setP (rig2.p, gid::power, 1.0f);
        bool lowBattery = false;
        for (int k = 0; k < 30; ++k) { rig2.runFor (0.1); if (rig2.lcd().contains ("BATTERY")) lowBattery = true; }
        f += check (! lowBattery && rig2.p.getProgramName (30) == "DELAY L,R", "state round trip: memories, normal boot", rig2.lcd());
        f += check (rig2.p.rom.currentMemory() == p.rom.currentMemory(), "state round trip: same program",
                    juce::String (rig2.p.rom.currentMemory()) + " / " + juce::String (p.rom.currentMemory()));
    }

    // POWER off = dry, on = reboot with the same memories
    setP (p, gid::power, 0.0f);
    rig.runFor (0.2);
    const float off = rig.rmsOf (0.3) / (0.25f / std::sqrt (2.0f));
    f += check (std::abs (juce::Decibels::gainToDecibels (off)) < 0.5f && ! p.rom.snapshotRunning(), "POWER off: dry, machine stopped");
    const int boots = p.rom.bootCount();
    setP (p, gid::power, 1.0f);
    rig.runFor (0.3);
    const bool logo = rig.lcd().contains ("YAMAHA") || rig.lcd().contains ("SPX90");
    rig.runFor (2.5);
    f += check (p.rom.bootCount() == boots + 1 && logo, "POWER on: firmware boots (logo)", rig.lcd());
    f += check (p.getProgramName (30) == "DELAY L,R", "memories kept across POWER off/on");

    // every program at 44.1 / 48 / 96 kHz: finite, bounded output
    for (double sr : { 44100.0, 96000.0, 48000.0 })
    {
        RomRig r (sr);
        r.p.loadRom (romFile, false, msg);
        setP (r.p, gid::power, 1.0f);
        r.runFor (2.0);
        int bad = 0;
        juce::Random rnd (7);
        for (int prog = 1; prog <= 30; ++prog)
        {
            r.p.setCurrentProgram (prog - 1);
            r.amp = 0.3f; r.freq = 150.0f + 40.0f * (float) prog;
            float peak = 0.0f; bool finite = true;
            for (int k = 0; k < (int) (0.8 * sr / r.block); ++k)
            {
                r.blockOnce();
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < r.block; ++i)
                    {
                        const float y = r.buf.getSample (ch, i);
                        if (! std::isfinite (y)) finite = false;
                        peak = std::max (peak, std::abs (y));
                    }
            }
            if (! finite || peak > 4.0f || r.p.rom.currentMemory() != prog) ++bad;
            if (std::getenv ("ROM_VERBOSE"))
                std::printf ("  %2d cur %2d peak %7.3f %s [%s]\n", prog, r.p.rom.currentMemory(), peak, finite ? "" : "NaN", r.lcd().toRawUTF8());
        }
        f += check (bad == 0, ("30 programs at " + juce::String (sr / 1000.0, 1) + " kHz").toRawUTF8(), juce::String (bad) + " bad");
    }

    // back to the built-in engine
    p.removeRom();
    rig.runFor (0.2);
    f += check (! p.romMode() && ! p.rom.isRunning(), "ROM removed: built-in engine");
    return f;
}

// v0.6: editor snapshot in ROM mode (panel driven by the firmware)
static void romSnapshot (const juce::File& romFile, const char* path, int memory, bool bypass, bool openSettings = false, bool listenB = false)
{
    RomRig rig (48000.0);
    juce::String msg;
    rig.p.loadRom (romFile, false, msg);
    setP (rig.p, gid::power, 1.0f);
    rig.runFor (3.0);
    rig.p.setCurrentProgram (memory - 1);
    rig.runFor (0.8);
    if (bypass) { rig.p.rom.tap (RomEngine::kBypass); rig.runFor (0.4); }
    rig.p.rom.tap (RomEngine::kParameter);
    rig.runFor (0.4);
    if (listenB) { setP (rig.p, gid::abEngine, 1.0f); rig.runFor (0.1); }
    std::unique_ptr<juce::AudioProcessorEditor> ed (rig.p.createEditor());
    ed->setSize (1211, 400);
    if (openSettings)
        for (auto* c : ed->getChildren())
            if (auto* sp = dynamic_cast<SettingsPanel*> (c)) { sp->setBounds (ed->getLocalBounds()); sp->refresh(); sp->setVisible (true); }
   #if JUCE_MODAL_LOOPS_PERMITTED
    juce::MessageManager::getInstance()->runDispatchLoopUntil (45);
   #endif
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    juce::File f (path);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
}


// ------------------------------------------------------------------ v0.9: A/B listening
// Engine B follows the program of the firmware (edit buffer): every factory program, its
// parameters, BALANCE / OUT LVL.
static int abFollowChecks (const juce::File& romFile)
{
    int f = 0;
    std::printf ("\n=== A/B listening: engine B follows the firmware ===\n");
    RomRig rig (48000.0);
    juce::String msg;
    rig.p.loadRom (romFile, false, msg);
    setP (rig.p, gid::power, 1.0f);
    rig.runFor (3.0);
    int badProg = 0, badVal = 0;
    juce::String detail;
    for (int prog = 1; prog <= 30; ++prog)
    {
        rig.p.setCurrentProgram (prog - 1);
        rig.runFor (0.6);
        const auto& def = programDef (prog);
        if (rig.p.engineBProgram() != prog) { ++badProg; detail << " prog" << prog; continue; }
        for (const auto& v : def.values)
        {
            const float got = rig.p.engineBValue (v.first);
            const auto& d = paramDef (v.first);
            const float tol = d.fmt == Fmt::Choice ? 0.01f : 0.051f;
            const bool table = ! valueTable (v.first).empty();
            const float want = table ? valueTable (v.first)[(size_t) juce::jmax (0, tableIndex (v.first, v.second))] : v.second;
            if (std::abs (got - want) > tol)
            {
                ++badVal;
                if (detail.length() < 400) detail << " " << prog << ":" << d.id << "=" << juce::String (got, 2) << "(" << juce::String (want, 2) << ")";
            }
        }
        if (std::abs (rig.p.engineBBalance() - def.balance) > 0.5f) { ++badVal; detail << " " << prog << ":balance"; }
    }
    f += check (badProg == 0, "engine B runs the program of the firmware (30 programs)", detail);
    f += check (badVal == 0, "engine B parameters = factory values read from the edit buffer", detail);

    // an edit on the panel of the firmware reaches engine B: DELAY L,R, PARAMETER, +1 on the page
    // the firmware shows (exactly one parameter moves by one step)
    rig.p.setCurrentProgram (6);
    rig.runFor (0.6);
    std::vector<float> before;
    for (const auto& pg : programDef (7).pages) before.push_back (rig.p.engineBValue (pg.pid));
    rig.p.rom.tap (RomEngine::kParameter);
    rig.p.rom.tap (RomEngine::kValueUp);
    rig.runFor (0.6);
    int moved = 0;
    juce::String what;
    for (size_t k = 0; k < before.size(); ++k)
    {
        const int pid = programDef (7).pages[k].pid;
        const float now = rig.p.engineBValue (pid);
        if (now != before[k]) { ++moved; what << paramDef (pid).id << " " << juce::String (before[k], 1) << " -> " << juce::String (now, 1) << " "; }
        if (now != before[k] && std::abs (stepValue (pid, before[k], 1) - now) > 0.001f) moved += 10;
    }
    f += check (moved == 1, "panel edit (+1 step) followed by engine B", what + "[" + rig.lcd() + "]");

    // ROM mode off / on without choosing the file again (v0.9)
    juce::String m2;
    f += check (rig.p.setRomEnabled (false, m2) && ! rig.p.romMode() && rig.p.romFileForReload() == romFile,
                "ROM off: built-in engine, file kept", rig.p.romStatus());
    rig.runFor (0.3);
    f += check (rig.p.setRomEnabled (true, m2) && rig.p.romMode(), "ROM on again from the kept file", rig.p.romStatus());
    rig.runFor (3.0);
    f += check (rig.p.rom.snapshotRunning() && rig.p.rom.currentMemory() == 7, "ROM mode running again, same memory (RAM kept)", rig.lcd());
    return f;
}

// Two processors with the ROM on the same program, one listening to A (ROM mode), one to B
// (built-in engine through the A/B switch); white noise at -20 dBFS RMS for 8 s; output /
// input spectrum in 1/3-octave bands (Welch, Hann 8192) per channel and the time-domain
// difference (both engines run with the same latency and the LFOs in step).
// PLUGIN_AB=<program 1-30 | all> [PLUGIN_AB_HIFI=1: engine B in HI-FI]
struct AbResult { double maxDiff = 0.0, meanDiff = 0.0, errDb = 0.0, levelA = 0.0, levelB = 0.0; };

static std::vector<double> welch (const std::vector<float>& x, int order)
{
    const int n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> win ((size_t) n), buf ((size_t) 2 * n);
    for (int i = 0; i < n; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) n);
    std::vector<double> p ((size_t) n / 2 + 1, 0.0);
    int segs = 0;
    for (size_t pos = 0; pos + (size_t) n <= x.size(); pos += (size_t) n / 2)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < n; ++i) buf[(size_t) i] = x[pos + (size_t) i] * win[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        for (size_t k = 0; k < p.size(); ++k) p[k] += (double) buf[k] * buf[k];
        ++segs;
    }
    for (auto& v : p) v /= juce::jmax (1, segs);
    return p;
}

static AbResult pluginAb (const juce::File& romFile, int prog, bool hifi, bool verbose)
{
    const double sr = 48000.0;
    RomRig a (sr), b (sr);
    juce::String msg;
    for (auto* r : { &a, &b })
    {
        r->p.loadRom (romFile, false, msg);
        setP (r->p, gid::power, 1.0f);
        r->runFor (3.0);
        r->p.setCurrentProgram (prog - 1);
    }
    setP (b.p, gid::abEngine, 1.0f);
    if (hifi) setP (b.p, gid::vintage, 0.0f);
    for (auto* r : { &a, &b }) r->runFor (1.0);

    const int block = a.block, total = (int) (8.5 * sr), skip = (int) (0.5 * sr);
    juce::Random rnd (1234);
    const float amp = 0.1f * std::sqrt (3.0f);   // -20 dBFS RMS
    std::vector<float> in, aL, aR, bL, bR;
    for (int pos = 0; pos < total; pos += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const float x = amp * (rnd.nextFloat() * 2.0f - 1.0f);
            a.buf.setSample (0, i, x); a.buf.setSample (1, i, x);
            b.buf.setSample (0, i, x); b.buf.setSample (1, i, x);
            if (pos >= skip) in.push_back (x);
        }
        a.p.processBlock (a.buf, a.midi);
        b.p.processBlock (b.buf, b.midi);
        if (pos < skip) continue;
        for (int i = 0; i < block; ++i)
        {
            aL.push_back (a.buf.getSample (0, i)); aR.push_back (a.buf.getSample (1, i));
            bL.push_back (b.buf.getSample (0, i)); bR.push_back (b.buf.getSample (1, i));
        }
    }
    const int order = 13;
    const auto pin = welch (in, order);
    const std::vector<double> sA[2] = { welch (aL, order), welch (aR, order) };
    const std::vector<double> sB[2] = { welch (bL, order), welch (bR, order) };
    const double binHz = sr / (double) (1 << order);
    AbResult res;
    int cnt = 0;
    if (verbose)
        std::printf ("\n%2d %-16s %s  (out/in dB per 1/3 octave)\n   band      A L     B L    diff     A R     B R    diff\n",
                     prog, programDef (prog).name.toRawUTF8(), hifi ? "B in HI-FI" : "B in VINTAGE");
    for (int k = -15; k <= 13; ++k)   // 31.5 Hz .. 20 kHz
    {
        const double fc = 1000.0 * std::pow (2.0, k / 3.0);
        const int lo = juce::jmax (1, (int) std::floor (fc * std::pow (2.0, -1.0 / 6.0) / binHz));
        const int hi = juce::jmin ((int) pin.size() - 1, (int) std::ceil (fc * std::pow (2.0, 1.0 / 6.0) / binHz));
        if (hi <= lo) continue;
        double ei = 0, ea[2] = {}, eb[2] = {};
        for (int q = lo; q < hi; ++q)
        {
            ei += pin[(size_t) q];
            for (int c = 0; c < 2; ++c) { ea[c] += sA[c][(size_t) q]; eb[c] += sB[c][(size_t) q]; }
        }
        double gA[2], gB[2];
        for (int c = 0; c < 2; ++c)
        {
            gA[c] = 10.0 * std::log10 (juce::jmax (1.0e-20, ea[c] / ei));
            gB[c] = 10.0 * std::log10 (juce::jmax (1.0e-20, eb[c] / ei));
            if (fc >= 100.0 && fc <= 10000.0 && juce::jmax (gA[c], gB[c]) > -40.0)
            {
                const double d = std::abs (gB[c] - gA[c]);
                res.maxDiff = juce::jmax (res.maxDiff, d);
                res.meanDiff += d;
                ++cnt;
            }
        }
        if (verbose)
            std::printf ("%7.0f  %7.1f %7.1f %+6.1f  %7.1f %7.1f %+6.1f\n", fc, gA[0], gB[0], gB[0] - gA[0], gA[1], gB[1], gB[1] - gA[1]);
    }
    res.meanDiff /= juce::jmax (1, cnt);
    double ea = 0, eb = 0, ed = 0;
    for (size_t i = 0; i < aL.size(); ++i)
    {
        ea += (double) aL[i] * aL[i] + (double) aR[i] * aR[i];
        eb += (double) bL[i] * bL[i] + (double) bR[i] * bR[i];
        ed += (double) (bL[i] - aL[i]) * (bL[i] - aL[i]) + (double) (bR[i] - aR[i]) * (bR[i] - aR[i]);
    }
    const double ei = [&in] { double e = 0; for (auto x : in) e += (double) x * x; return 2.0 * e; }();
    res.levelA = 10.0 * std::log10 (juce::jmax (1.0e-20, ea / ei));
    res.levelB = 10.0 * std::log10 (juce::jmax (1.0e-20, eb / ei));
    res.errDb = 10.0 * std::log10 (juce::jmax (1.0e-20, ed / juce::jmax (1.0e-20, ea)));
    if (verbose)
    {
        // lag of B against A (cross-correlation of L over 1 s, +-150 ms)
        int best = 0; double bestC = -1.0;
        const int len = (int) sr, from = (int) sr;
        for (int lag = -7200; lag <= 7200; ++lag)
        {
            double c = 0;
            for (int i = from; i < from + len; i += 2) c += (double) aL[(size_t) i] * bL[(size_t) (i + lag)];
            if (c > bestC) { bestC = c; best = lag; }
        }
        std::printf ("   level A %+.1f dB, B %+.1f dB; |diff| 100 Hz-10 kHz mean %.1f max %.1f dB; B - A error %.1f dB; B lag %d samples\n",
                     res.levelA, res.levelB, res.meanDiff, res.maxDiff, res.errDb, best);
    }
    return res;
}

static int pluginAbReport (const juce::File& romFile, const juce::String& which, bool hifi)
{
    if (which != "all") { pluginAb (romFile, juce::jlimit (1, 30, which.getIntValue()), hifi, true); return 0; }
    std::printf ("\nPLUGIN_AB, all programs (%s): level A / B, |diff| per 1/3 octave 100 Hz-10 kHz, B - A error\n",
                 hifi ? "B in HI-FI" : "B in VINTAGE");
    for (int prog = 1; prog <= 30; ++prog)
    {
        const auto r = pluginAb (romFile, prog, hifi, std::getenv ("PLUGIN_AB_VERBOSE") != nullptr);
        std::printf ("%2d %-16s A %+6.1f B %+6.1f dB  mean %4.1f max %5.1f dB  err %6.1f dB\n", prog,
                     programDef (prog).name.toRawUTF8(), r.levelA, r.levelB, r.meanDiff, r.maxDiff, r.errDb);
    }
    return 0;
}

// v0.9: cost of the editor painting (EDITOR_BENCH=1): full frames and the dynamic regions only
static int editorBench()
{
    MFX90Processor p;
    p.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (1211, 400);
    for (float k : { 1.0f, 2.0f })
    {
        juce::Image img (juce::Image::ARGB, (int) (1211 * k), (int) (400 * k), true);
        auto run = [&] (juce::Rectangle<int> clip, int n)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < n; ++i)
            {
                juce::Graphics g (img);
                g.addTransform (juce::AffineTransform::scale (k));
                g.reduceClipRegion (clip);
                ed->paintEntireComponent (g, false);
            }
            return (juce::Time::getMillisecondCounterHiRes() - t0) / n;
        };
        run (ed->getLocalBounds(), 5);
        std::printf ("scale %.0fx: full frame %.2f ms, meter only %.3f ms, LCD only %.3f ms\n", k,
                     run (ed->getLocalBounds(), 60), run ({ 612, 62, 34, 92 }, 200), run ({ 814, 82, 258, 49 }, 200));
    }
    return 0;
}

// v0.9: audio processing cost per program (CPU_BENCH=1 [MFX90_TEST_ROM=rom]): percent of one core
// at 48 kHz, block 256, white noise, VINTAGE and HI-FI (ROM mode: the firmware program)
static int cpuBench (const juce::File& romFile)
{
    const double sr = 48000.0;
    const int block = 256, seconds = 6;
    auto bench = [&] (bool vintage, bool rom, int prog)
    {
        RomRig rig (sr);
        rig.block = block;
        rig.p.prepareToPlay (sr, block);
        rig.buf.setSize (2, block);
        juce::String msg;
        if (rom) rig.p.loadRom (romFile, false, msg);
        setP (rig.p, gid::power, 1.0f);
        setP (rig.p, gid::vintage, vintage ? 1.0f : 0.0f);
        rig.runFor (rom ? 3.0 : 0.3);
        rig.p.setCurrentProgram (prog - 1);
        rig.runFor (rom ? 1.0 : 0.3);
        juce::Random rnd (7);
        const int n = (int) (seconds * sr / block);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < n; ++b)
        {
            for (int i = 0; i < block; ++i)
            {
                const float x = 0.1f * (rnd.nextFloat() * 2.0f - 1.0f);
                rig.buf.setSample (0, i, x); rig.buf.setSample (1, i, x);
            }
            rig.p.processBlock (rig.buf, rig.midi);
        }
        return 100.0 * (juce::Time::getMillisecondCounterHiRes() - t0) / (1000.0 * seconds);
    };
    std::printf ("\nAudio cost, %% of one core (48 kHz, block 256)\nprog name              VINTAGE  HI-FI%s\n",
                 romFile.existsAsFile() ? "    ROM" : "");
    for (int prog = 1; prog <= 30; ++prog)
    {
        const double v = bench (true, false, prog), h = bench (false, false, prog);
        if (romFile.existsAsFile())
            std::printf ("%2d   %-16s %6.1f %6.1f %6.1f\n", prog, programDef (prog).name.toRawUTF8(), v, h, bench (true, true, prog));
        else
            std::printf ("%2d   %-16s %6.1f %6.1f\n", prog, programDef (prog).name.toRawUTF8(), v, h);
    }
    return 0;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    MFX90Processor::useUserFiles = false;   // never touch the user's ROM path / memories
    Panel::useBankFile = false;
    const juce::File testRom (juce::SystemStats::getEnvironmentVariable ("MFX90_TEST_ROM", {}));
    if (std::getenv ("SNAPSHOT_ROM"))
    {
        romSnapshot (testRom, "/tmp/snap_rom_flange.png", 9, false);
        romSnapshot (testRom, "/tmp/snap_rom_bypass.png", 12, true);
        romSnapshot (testRom, "/tmp/snap_rom_settings.png", 11, false, true);
        romSnapshot (testRom, "/tmp/snap_rom_listenb.png", 11, false, false, true);
        return 0;
    }
    if (std::getenv ("EDITOR_BENCH")) return editorBench();
    if (std::getenv ("CPU_BENCH")) return cpuBench (testRom);
    if (std::getenv ("PLUGIN_AB"))
        return pluginAbReport (testRom, juce::String (std::getenv ("PLUGIN_AB")), std::getenv ("PLUGIN_AB_HIFI") != nullptr);
    if (std::getenv ("AB_GRID")) { const juce::String g (std::getenv ("AB_GRID")); if (g == "2") ab::tailCalibration (testRom); else if (g == "3") ab::erPatterns (testRom); else ab::grid (testRom); return 0; }
    if (std::getenv ("AB"))
    {
        // full A/B report (built-in engine vs ROM mode); AB=<text> runs the matching cases only
        const juce::String only (std::getenv ("AB"));
        const int bad = ab::run (testRom, true, only == "1" ? juce::String() : only);
        return bad == 0 ? 0 : 1;
    }
    if (std::getenv ("ROM_ONLY"))
    {
        const int rf = testRom.existsAsFile() ? romChecks (testRom) : 1;
        std::printf ("\nfailures: %d\n", rf);
        return rf == 0 ? 0 : 1;
    }
    if (std::getenv ("DEBUG_FREEZE")) { debugFreeze(); return 0; }
    if (std::getenv ("SNAPSHOT")) { snapshot ("/home/claude/work/snap_on.png", 8, true, 1); snapshot ("/home/claude/work/snap_off.png", 1, false, 0); snapshot ("/home/claude/work/snap_m5.png", 5, true, 3); snapshot ("/home/claude/work/snap_preview.png", 1, true, 0, 14); snapshot ("/home/claude/work/snap_title.png", 31, true, 0, 0, 1, true); snapshot ("/home/claude/work/snap_midi.png", 1, true, 0, 0, 3, false); snapshot ("/home/claude/work/snap_bal.png", 1, true, 0, 0, 0, false); return 0; }
    if (std::getenv ("RT60")) { measureRt(); return 0; }
    if (std::getenv ("LEVELS")) { measureLevels(); oneSided(); return 0; }
    if (std::getenv ("DEBUG_LATENCY")) { debugLatency(); return 0; }
    int failures = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        for (bool vintage : { true, false })
        {
            MFX90Processor p;
            p.setPlayConfigDetails (2, 2, sr, 512);
            setP (p, gid::vintage, vintage ? 1.0f : 0.0f);
            p.prepareToPlay (sr, 512);
            powerUp (p);
            std::printf ("\n=== %.0f Hz %s  latency %d samples ===\n", sr, vintage ? "VINTAGE" : "HI-FI", p.getLatencySamples());
            for (int n = 1; n <= 30; ++n)
            {
                p.panel->recallMemory (n);
                setP (p, gid::balance, 100.0f);   // wet only, to see the algorithm itself
                const auto& def = programDef (n);
                const bool trig = def.algo == Algo::FreezeA || def.algo == Algo::FreezeB || def.algo == Algo::Vibrato;
                if (def.algo == Algo::FreezeA || def.algo == Algo::FreezeB)
                {
                    // record with the trigger key, then PLAY via the page action
                    run (p, sr, 1, true);   // trigger at the start: records the first burst
                    p.panel->keyParameter(); p.panel->keyParameter(); p.panel->keyParameter(); p.panel->keyParameter();
                    p.panel->keyValue (1);   // PLAY page
                }
                const auto r = run (p, sr, 3, trig && def.algo == Algo::Vibrato);
                const bool isFreeze = def.algo == Algo::FreezeA || def.algo == Algo::FreezeB;
                const bool fail = r.bad || r.peak > 4.0f || (isFreeze ? r.peak < 0.01f : r.rms < 1.0e-5f);
                if (fail) ++failures;
                std::printf ("%2d %-16s peak %6.3f rms %8.5f %s\n", n, def.name.toRawUTF8(), r.peak, r.rms,
                             r.bad ? "NaN/INF!" : (fail ? "CHECK" : "ok"));
            }
        }
    }

    {
        MFX90Processor q;
        std::printf ("new instance: POWER %s\n", q.apvts.getRawParameterValue (gid::power)->load() > 0.5f ? "ON" : "OFF");
    }

    // LCD pages of every program
    {
        MFX90Processor p;
        p.setPlayConfigDetails (2, 2, 48000, 512);
        p.prepareToPlay (48000, 512);
        powerUp (p);
        std::printf ("\n=== LCD pages ===\n");
        for (int n = 1; n <= 30; ++n)
        {
            p.panel->recallMemory (n);
            std::printf ("%2d [%s]", n, p.panel->lcdLine (0).toRawUTF8());
            const int pages = (int) programDef (n).pages.size();
            for (int k = 0; k < pages; ++k)
            {
                std::printf (" [%s]", p.panel->lcdLine (1).toRawUTF8());
                p.panel->keyParameter();
            }
            std::printf ("\n");
        }
        // value keys and protection
        p.panel->recallMemory (1);
        p.panel->keyValue (1); p.panel->keyValue (1);
        std::printf ("\nREV TIME +2 steps: [%s]\n", p.panel->lcdLine (1).toRawUTF8());
        p.panel->keyMemory (1);
        std::printf ("selected %d blinking %d\n", p.panel->displayNumber(), (int) p.panel->displayBlinking());
        std::printf ("preview: [%s] [%s]\n", p.panel->lcdLine (0).toRawUTF8(), p.panel->lcdLine (1).toRawUTF8());
        juce::Thread::sleep (2600);
        std::printf ("preview after 2.6 s: [%s] [%s]\n", p.panel->lcdLine (0).toRawUTF8(), p.panel->lcdLine (1).toRawUTF8());
        juce::Thread::sleep (2600);
        std::printf ("after 5.2 s: number %d blinking %d [%s] [%s]\n", p.panel->displayNumber(), (int) p.panel->displayBlinking(),
                     p.panel->lcdLine (0).toRawUTF8(), p.panel->lcdLine (1).toRawUTF8());
        p.panel->keyMemory (1); p.panel->keyMemory (1);
        p.panel->keyRecall();
        std::printf ("after RECALL: number %d [%s] [%s]\n", p.panel->displayNumber(),
                     p.panel->lcdLine (0).toRawUTF8(), p.panel->lcdLine (1).toRawUTF8());
        p.panel->recallMemory (1);
        p.panel->keyValue (1); p.panel->keyValue (1);
        p.panel->keyMemory (1);
        p.panel->keyStore();
        std::printf ("store on ROM 2: [%s]\n", p.panel->lcdLine (1).toRawUTF8());
        for (int i = 0; i < 30; ++i) p.panel->keyMemory (1);   // 1 -> 31
        p.panel->keyStore();
        std::printf ("store on %d: current %d title [%s]\n", p.panel->displayNumber(), p.panel->currentMemory(),
                     p.panel->memoryTitle (31).toRawUTF8());
        p.panel->recallMemory (31);
        p.panel->keyParameter(); p.panel->keyParameter(); p.panel->keyParameter(); p.panel->keyParameter();
        p.panel->keyParameter();
        std::printf ("memory 31 page 1: [%s]\n", p.panel->lcdLine (1).toRawUTF8());

        juce::MemoryBlock mb;
        p.getStateInformation (mb);
        MFX90Processor q;
        q.setStateInformation (mb.getData(), (int) mb.getSize());
        std::printf ("state round trip: current %d title [%s] rev_time %.1f\n", q.panel->currentMemory(),
                     q.panel->lcdLine (0).toRawUTF8(), q.apvts.getRawParameterValue ("rev_time")->load());
    }
    failures += utilityChecks();
    failures += migrationChecks();
    if (testRom.existsAsFile())
    {
        failures += romChecks (testRom);
        failures += abFollowChecks (testRom);
        failures += ab::run (testRom, false, {});   // v0.7: built-in engine against the ROM mode
    }
    else std::printf ("\nROM mode checks skipped (set MFX90_TEST_ROM to the SPX90 ROM file)\n");
    std::printf ("\nfailures: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
