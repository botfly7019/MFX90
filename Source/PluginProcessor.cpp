#include <climits>
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace mfx;

bool MFX90Processor::useUserFiles = true;

MFX90Processor::MFX90Processor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createLayout())
{
    for (int pid = 0; pid < NUM_ALGO_PARAMS; ++pid)
        raw[(size_t) pid] = apvts.getRawParameterValue (paramDef (pid).id);
    pPower = apvts.getRawParameterValue (gid::power);
    pInput = apvts.getRawParameterValue (gid::input);
    pBalance = apvts.getRawParameterValue (gid::balance);
    pOutput = apvts.getRawParameterValue (gid::output);
    pBypass = apvts.getRawParameterValue (gid::bypass);
    pTrigger = apvts.getRawParameterValue (gid::trigger);
    pVintage = apvts.getRawParameterValue (gid::vintage);
    pAbEngine = apvts.getRawParameterValue (gid::abEngine);
    for (int pid = 0; pid < NUM_ALGO_PARAMS; ++pid) valuesB[pid] = paramDef (pid).def;

    panel = std::make_unique<Panel> (apvts, baseProgram, actionBits, triggerCount);

    if (useUserFiles)
    {
        // battery RAM of the last ROM-mode session (memories 31-90, utility settings)
        juce::MemoryBlock ram;
        const auto shared = sharedRomRamFile();
        if (shared.existsAsFile() && shared.loadFileAsData (ram) && ram.getSize() == (size_t) RomEngine::ramSize)
            rom.setRam (ram);
        const auto f = rememberedRomFile();
        if (f != juce::File())
        {
            juce::String msg;
            lastRomFile = f;
            // v0.9: the ROM can be switched off without forgetting the file
            if (userSettings().getBoolValue ("romEnabled", true)) loadRom (f, false, msg);
            else romStatusText = "ROM: off (built-in engine), file remembered";
        }
    }
}

MFX90Processor::~MFX90Processor()
{
    cancelPendingUpdate();
    if (romMode()) saveSharedRomRam();
    panel.reset();
}

// ------------------------------------------------------------------ ROM mode
juce::PropertiesFile& MFX90Processor::userSettings()
{
    if (settings == nullptr)
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "settings";
       #if JUCE_LINUX || JUCE_BSD
        // v0.7: JUCE puts "folderName" directly in the home on Linux; keep the settings in
        // ~/.config/MFX90 with the other files of MFX90 (v0.6 wrote ~/MFX90/settings.xml)
        o.folderName = ".config/MFX90";
       #else
        o.folderName = "MFX90";
       #endif
        o.filenameSuffix = ".xml";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        settings = std::make_unique<juce::PropertiesFile> (o);
       #if JUCE_LINUX || JUCE_BSD
        if (! settings->containsKey ("romPath"))
        {
            const auto old = juce::File ("~/MFX90/settings.xml");
            if (old.existsAsFile())
            {
                juce::PropertiesFile::Options oo = o;
                oo.folderName = "MFX90";
                juce::PropertiesFile legacy (oo);
                if (legacy.containsKey ("romPath"))
                {
                    settings->setValue ("romPath", legacy.getValue ("romPath"));
                    settings->saveIfNeeded();
                }
            }
        }
       #endif
    }
    return *settings;
}

juce::File MFX90Processor::rememberedRomFile() const
{
    const auto path = const_cast<MFX90Processor*> (this)->userSettings().getValue ("romPath");
    return path.isNotEmpty() && juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

juce::File MFX90Processor::sharedRomRamFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("MFX90").getChildFile ("rom_ram.bin");
}

void MFX90Processor::saveSharedRomRam() const
{
    if (! useUserFiles) return;
    juce::MemoryBlock ram;
    if (! rom.getRam (ram)) return;
    const auto f = sharedRomRamFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithData (ram.getData(), ram.getSize());
}

bool MFX90Processor::loadRom (const juce::File& f, bool remember, juce::String& message)
{
    std::vector<uint8_t> data;
    juce::String err;
    if (! readRomFile (f, data, err))
    {
        message = err;
        if (! romMode()) romStatusText = "ROM: " + err.toLowerCase() + " (built-in engine)";
        return false;
    }
    const auto check = checkRom (data);
    if (check.result == RomCheck::Result::Invalid)
    {
        message = check.message;
        if (! romMode()) romStatusText = "ROM: " + check.message.toLowerCase() + " (built-in engine)";
        return false;
    }
    rom.install (data);
    lastRomFile = f;
    message = check.message;
    romStatusText = "ROM mode: " + (check.version.isNotEmpty() ? check.version : juce::String ("SPX90"))
                    + (check.result == RomCheck::Result::Ok ? "" : " (unknown version, untested)");
    if (remember && useUserFiles)
    {
        userSettings().setValue ("romPath", f.getFullPathName());
        userSettings().setValue ("romEnabled", true);
        userSettings().saveIfNeeded();
    }
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    return true;
}

void MFX90Processor::removeRom()
{
    if (romMode()) saveSharedRomRam();
    rom.uninstall();
    if (useUserFiles)
    {
        userSettings().removeValue ("romPath");
        userSettings().removeValue ("romEnabled");
        userSettings().saveIfNeeded();
    }
    lastRomFile = juce::File();
    romStatusText = "ROM: none (built-in engine)";
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

juce::File MFX90Processor::romFileForReload() const
{
    if (lastRomFile != juce::File()) return lastRomFile;
    return useUserFiles ? rememberedRomFile() : juce::File();
}

bool MFX90Processor::setRomEnabled (bool on, juce::String& message)
{
    if (on)
    {
        const auto f = romFileForReload();
        if (f == juce::File()) { message = "No ROM file known: load one first"; return false; }
        if (! romMode() && ! loadRom (f, false, message)) return false;
    }
    else if (romMode())
    {
        saveSharedRomRam();
        rom.uninstall();
        romStatusText = "ROM: off (built-in engine), file remembered";
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }
    if (useUserFiles)
    {
        userSettings().setValue ("romEnabled", on);
        userSettings().saveIfNeeded();
    }
    return true;
}

void MFX90Processor::romMemoryInitialize()
{
    rom.clearRam();
}

void MFX90Processor::setListenB (bool b)
{
    if (auto* p = apvts.getParameter (gid::abEngine))
        p->setValueNotifyingHost (b ? 1.0f : 0.0f);
}

void MFX90Processor::handleAsyncUpdate()
{
    // ROM mode: the firmware is the master of BYPASS; the host parameter follows it
    if (romMode())
    {
        const bool line = lineState.load();
        if ((pBypass->load() > 0.5f) != line)
            if (auto* p = apvts.getParameter (gid::bypass))
                p->setValueNotifyingHost (line ? 1.0f : 0.0f);
    }
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

int MFX90Processor::getCurrentProgram()
{
    return (romMode() ? rom.currentMemory() : panel->currentMemory()) - 1;
}

void MFX90Processor::setCurrentProgram (int index)
{
    if (romMode()) { if (! romLoading) rom.requestRecall (index + 1); }
    else panel->requestRecall (index + 1);
}

const juce::String MFX90Processor::getProgramName (int index)
{
    if (romMode())
    {
        const auto t = rom.memoryTitle (index + 1);
        if (t.isNotEmpty()) return t;
    }
    return panel->memoryTitle (index + 1);
}

// ------------------------------------------------------------------ audio
bool MFX90Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo()) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void MFX90Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const int n = juce::jmax (16, samplesPerBlock);
    engine.setVintage (pVintage->load() > 0.5f);
    engine.prepare (sampleRate, n);
    engineB.setVintage (pVintage->load() > 0.5f);
    engineB.prepare (sampleRate, n);
    mono.assign ((size_t) n, 0.0f);
    wetL.assign ((size_t) n, 0.0f);
    wetR.assign ((size_t) n, 0.0f);
    wetBL.assign ((size_t) n, 0.0f);
    wetBR.assign ((size_t) n, 0.0f);
    for (auto* v : { &dryInL, &dryInR, &dryCL, &dryCR }) v->assign ((size_t) n, 0.0f);
    int size = 1;
    // VINTAGE converters + 100 ms lookahead at up to 192 kHz
    while (size < 65536) size <<= 1;
    dlyMono.assign ((size_t) size, 0.0f);
    dlyL.assign ((size_t) size, 0.0f);
    dlyR.assign ((size_t) size, 0.0f);
    dlyGain.assign ((size_t) size, 1.0f);
    for (auto* v : { &ringAL, &ringAR, &ringBL, &ringBR, &ringDL, &ringDR }) v->assign ((size_t) size, 0.0f);
    abStep = 1.0f / (0.02f * (float) sampleRate);   // 20 ms A/B crossfade
    abMix = pAbEngine->load() > 0.5f ? 1.0f : 0.0f;
    gains.assign ((size_t) n, 1.0f);
    envCoeff = 1.0f - std::exp (-1.0f / (0.05f * (float) sampleRate));
    envL = envR = 0.0f;
    dlyMask = size - 1;
    dlyW = 0;
    latency = engine.latencySamples();
    setLatencySamples (latency);
    bypassStep = 1.0f / (0.01f * (float) sampleRate);   // 10 ms crossfade
    bypassMix = (pBypass->load() > 0.5f || pPower->load() < 0.5f) ? 1.0f : 0.0f;
    powerHoldLen = (int) sampleRate;
    lastPowerOn = pPower->load() > 0.5f;
    powerHold = 0;
    lastHostBypass = pBypass->load() > 0.5f;
    lastRomTrigger = pTrigger->load() > 0.5f;
    for (auto* s : { &balanceSm, &outputSm, &inputSm }) s->reset (sampleRate, 0.02);
    balanceSm.setCurrentAndTargetValue (pBalance->load() / 100.0f);
    outputSm.setCurrentAndTargetValue (pOutput->load() / 100.0f);
    inputSm.setCurrentAndTargetValue (inputGain (pInput->load()));
}

void MFX90Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    if (n > (int) mono.size())
    {
        buffer.clear();   // larger block than announced: refuse quietly
        return;
    }
    const bool powerOn = pPower->load() > 0.5f;

    // ---------------------------------------------------------------- engine A / B
    // ROM mode: a machine handed over by the message thread is taken here
    rom.setPower (powerOn);
    rom.handleMailbox();
    engine.setExternal (rom.isRunning() ? &rom : nullptr);
    const bool romOn = engine.getExternal() != nullptr;

    // ---------------------------------------------------------------- MIDI
    Ctx ctx;
    if (romOn)
        rom.queueMidi (midi);   // the firmware handles program change, notes and banks
    else
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            // UTILITY MIDI CONTROL: banks A-D, each on a channel (or OMNI / OFF)
            if (m.isProgramChange())
            {
                const int mem = panel->midiMemory (m.getChannel(), m.getProgramChangeNumber());
                if (mem > 0) panel->requestRecall (mem);
            }
            else if (! panel->midiAccepts (m.getChannel())) continue;
            else if (m.isNoteOn()) ctx.noteOn = m.getNoteNumber();
            else if (m.isNoteOff()) ctx.noteOff = true;
        }

    // ---------------------------------------------------------------- mode
    const bool vintage = pVintage->load() > 0.5f;
    if (vintage != engine.isVintage() && ! romOn) engine.setVintage (vintage);

    // ---------------------------------------------------------------- input
    const float* inL = buffer.getReadPointer (0);
    const float* inR = numIn > 1 ? buffer.getReadPointer (1) : inL;
    inputSm.setTargetValue (inputGain (pInput->load()));
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        // mono input of the unit: the two channels weighted by their level, so a
        // signal on one channel only is not halved (L = R gives (L + R) / 2)
        envL += envCoeff * (inL[i] * inL[i] - envL);
        envR += envCoeff * (inR[i] * inR[i] - envR);
        const float wl = (envL + 1.0e-12f) / (envL + envR + 2.0e-12f);
        const float g = inputSm.getNextValue();
        gains[(size_t) i] = g;
        const float x = (wl * inL[i] + (1.0f - wl) * inR[i]) * g;
        mono[(size_t) i] = x;
        dryInL[(size_t) i] = inL[i] * g;
        dryInR[(size_t) i] = inR[i] * g;
        peak = juce::jmax (peak, std::abs (x));
    }
    meterLevel.store (juce::jmax (peak, meterLevel.load()));   // the GUI takes and resets it

    // ---------------------------------------------------------------- triggers, parameters
    const int tc = triggerCount.load();
    const bool tp = pTrigger->load() > 0.5f;
    if (romOn)
    {
        // host TRIGGER = MEMORY TRIGGER jack; the firmware decides (FOOT TRIGGER on:
        // trigger, off: next memory of the F.SW range)
        if (tp && ! lastRomTrigger) rom.tapAudio (RomEngine::kFootSwitch);
        // host BYPASS: only a change made by the host presses the key
        const bool hb = pBypass->load() > 0.5f;
        if (hb != lastHostBypass)
        {
            lastHostBypass = hb;
            if (hb != rom.bypassLine()) rom.tapAudio (RomEngine::kBypass);
        }
        lastTriggerCount = tc;
        lastTriggerParam = tp;
        actionBits.store (0);
    }
    else
    {
        // host TRIGGER parameter = MEMORY TRIGGER jack: with FOOT TRIGGER on it
        // triggers the program, otherwise it steps the memories (F.SW range)
        bool jack = tp && ! lastTriggerParam;
        if (jack && ! panel->footTriggerLed()) { panel->requestFootswitch(); jack = false; }
        ctx.trigger = (tc != lastTriggerCount) || jack;
        lastTriggerCount = tc;
        lastTriggerParam = tp;
        lastHostBypass = pBypass->load() > 0.5f;
        ctx.actions = actionBits.exchange (0);
    }
    lastRomTrigger = tp;
    for (int pid = 0; pid < NUM_ALGO_PARAMS; ++pid) values[pid] = raw[(size_t) pid]->load();
    ctx.p = values;

    // v0.9, A/B listening: the built-in engine runs next to the ROM mode on the program of the
    // firmware. It runs first: the MOD phases are read before the machine advances.
    if (romOn)
    {
        Ctx ctxB;
        updateEngineB (ctxB, midi);
        const bool v = pVintage->load() > 0.5f;
        if (v != engineB.isVintage()) engineB.setVintage (v);
        rom.oscillatorPhases (oscPhase);
        engineB.syncLfo (oscPhase);
        engineB.process (mono.data(), wetBL.data(), wetBR.data(), n, programB, ctxB);
    }

    engine.process (mono.data(), wetL.data(), wetR.data(), n, baseProgram.load(), ctx);
    // latency changes with VINTAGE, ROM mode and the lookahead of the running program; with a
    // ROM the faster of the two engines is delayed to the other one
    const int latA = engine.latencySamples();
    const int latB = romOn ? engineB.latencySamples() : latA;
    if (juce::jmax (latA, latB) != latency)
    {
        latency = juce::jmax (latA, latB);
        setLatencySamples (latency);
    }

    // VINTAGE: the dry part of BALANCE through the converters of the built-in engine, as the
    // unit mixes it inside the DSP (band limited to 12 kHz)
    auto& eb = romOn ? engineB : engine;
    const bool dryConv = eb.getExternal() == nullptr && eb.isVintage();
    if (dryConv) eb.processDry (dryInL.data(), dryInR.data(), dryCL.data(), dryCR.data(), n);
    const int dryOff = dryConv ? latency - eb.converterLatency() : 0;

    bool line = false;
    if (romOn)
    {
        rom.publish();
        line = rom.bypassLine();
        const int mem = rom.currentMemory();
        if (line != lastLine || mem != lastRomMemory)
        {
            lastLine = line;
            lastRomMemory = mem;
            lineState.store (line);
            triggerAsyncUpdate();
        }
    }

    // ---------------------------------------------------------------- mix
    // ROM mode: BALANCE and OUT LVL of the firmware's program (engine B; the ROM mode
    // applies them inside the DSP)
    balanceSm.setTargetValue ((romOn ? balanceB : pBalance->load()) / 100.0f);
    outputSm.setTargetValue ((romOn ? outputB : pOutput->load()) / 100.0f);
    const bool listenB = romOn && pAbEngine->load() > 0.5f;
    // Triggered programs (GATE, COMPRESSOR, TRIGGERED PAN): the unit delays their audio by the
    // 4.1 ms base of block 2 (+ 3 samples) plus |TRG DLY| when it is negative (that is how the
    // trigger comes "early"). The built-in engine sees the input early through its fixed
    // lookahead (part of the reported latency); its wet signal is then delayed by the unit's
    // amount, so it comes as late as on the unit, against the dry signal and the host timeline
    // (v0.9, user decision: with or without the ROM). The reported latency does not change.
    int unitDelayB = 0;
    {
        const int prog = romOn ? programB : baseProgram.load();
        const float* v = romOn ? valuesB : values;
        int tdly = INT_MIN;
        switch (programDef (juce::jlimit (1, 30, prog)).algo)
        {
            case Algo::Gate:    tdly = juce::roundToInt (v[gt_tdly]); break;
            case Algo::Comp:    tdly = juce::roundToInt (v[cp_tdly]); break;
            case Algo::TrigPan: tdly = juce::roundToInt (v[tp_tdly]); break;
            default: break;
        }
        if (tdly != INT_MIN)
        {
            const double unitSamples = 131.0 + std::floor (juce::jmax (0, -tdly) * 31.25);
            unitDelayB = juce::jlimit (0, dlyMask / 2, (int) std::lround (unitSamples * getSampleRate() / 31250.0));
        }
    }
    if (powerOn && ! lastPowerOn) powerHold = powerHoldLen;   // power-up: dry during the display test
    lastPowerOn = powerOn;
    // ROM mode: dry while the firmware boots (logo, then the program is loaded)
    if (rom.bootCount() != lastBootCount)
    {
        lastBootCount = rom.bootCount();
        powerHold = juce::jmax (powerHold, (int) (romBootDry * getSampleRate()));
    }
    // ROM mode: the analog bypass line of the firmware; built-in engine: the parameter
    const bool bypassOn = (romOn ? line : pBypass->load() > 0.5f) || ! powerOn || powerHold > 0;
    powerHold = juce::jmax (0, powerHold - n);
    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    for (int i = 0; i < n; ++i)
    {
        // dry and bypass signals delayed by the latency of the VINTAGE path
        dlyW = (dlyW + 1) & dlyMask;
        dlyMono[(size_t) dlyW] = mono[(size_t) i];
        dlyL[(size_t) dlyW] = inL[i];
        dlyR[(size_t) dlyW] = inR[i];
        dlyGain[(size_t) dlyW] = gains[(size_t) i];
        const int rd = (dlyW - latency) & dlyMask;
        float dryL, dryR;
        if (dryConv)
        {
            ringDL[(size_t) dlyW] = dryCL[(size_t) i];
            ringDR[(size_t) dlyW] = dryCR[(size_t) i];
            const int rdc = (dlyW - dryOff) & dlyMask;
            dryL = ringDL[(size_t) rdc];
            dryR = ringDR[(size_t) rdc];
        }
        else
        {
            dryL = dlyL[(size_t) rd] * dlyGain[(size_t) rd];
            dryR = dlyR[(size_t) rd] * dlyGain[(size_t) rd];
        }

        const float b = balanceSm.getNextValue();
        const float o = outputSm.getNextValue();
        float l, r;
        if (romOn)
        {
            // A: BALANCE and OUT LVL are applied by the firmware inside the DSP
            ringAL[(size_t) dlyW] = wetL[(size_t) i];
            ringAR[(size_t) dlyW] = wetR[(size_t) i];
            ringBL[(size_t) dlyW] = wetBL[(size_t) i];
            ringBR[(size_t) dlyW] = wetBR[(size_t) i];
            const int ra = (dlyW - (latency - latA)) & dlyMask;
            const int rb = (dlyW - (latency - latB) - unitDelayB) & dlyMask;
            // B: dry + wet as the built-in engine, with the program's BALANCE / OUT LVL
            const float lb = (dryL * (1.0f - b) + ringBL[(size_t) rb] * b) * o;
            const float rbv = (dryR * (1.0f - b) + ringBR[(size_t) rb] * b) * o;
            abMix = listenB ? juce::jmin (1.0f, abMix + abStep) : juce::jmax (0.0f, abMix - abStep);
            l = ringAL[(size_t) ra] + (lb - ringAL[(size_t) ra]) * abMix;
            r = ringAR[(size_t) ra] + (rbv - ringAR[(size_t) ra]) * abMix;
        }
        else
        {
            // dry signal: the input in stereo (with INPUT gain), aligned with the wet path; the
            // wet signal of the triggered programs comes later as on the unit (unitDelayB)
            ringBL[(size_t) dlyW] = wetL[(size_t) i];
            ringBR[(size_t) dlyW] = wetR[(size_t) i];
            const int rw = (dlyW - unitDelayB) & dlyMask;
            l = (dryL * (1.0f - b) + ringBL[(size_t) rw] * b) * o;
            r = (dryR * (1.0f - b) + ringBR[(size_t) rw] * b) * o;
        }

        bypassMix = bypassOn ? juce::jmin (1.0f, bypassMix + bypassStep) : juce::jmax (0.0f, bypassMix - bypassStep);
        const float bl = dlyL[(size_t) rd], br = dlyR[(size_t) rd];
        outL[i] = l + (bl - l) * bypassMix;
        if (outR != nullptr) outR[i] = r + (br - r) * bypassMix;
    }
}

// v0.9, A/B listening (audio thread): program, parameters, BALANCE / OUT LVL of engine B from
// the edit buffer of the firmware; MIDI notes (all channels) and the MEMORY TRIGGER presses made
// with FOOT TRIGGER on as triggers. FREEZE record / play are not mirrored.
void MFX90Processor::updateEngineB (Ctx& c, const juce::MidiBuffer& midi)
{
    RomEngine::EditBuffer e;
    if (rom.readEditBuffer (e))
    {
        const auto& def = programDef (e.program);
        if (e.program != programB)
        {
            programB = e.program;
            for (int pid = 0; pid < NUM_ALGO_PARAMS; ++pid) valuesB[pid] = paramDef (pid).def;
        }
        int k = 0;
        for (const auto& pg : def.pages)
        {
            if (k >= RomEngine::maxEditWords) break;
            const int w = e.words[k++];   // FREEZE action pages have a word of their own too
            if (pg.pid >= 0 && pg.pid < NUM_ALGO_PARAMS) valuesB[pg.pid] = valueOfRomWord (pg.pid, w);
        }
        balanceB = (float) e.balance;
        outputB = (float) e.output;
    }
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn()) c.noteOn = m.getNoteNumber();
        else if (m.isNoteOff()) c.noteOff = true;
    }
    const int presses = rom.footSwitchPresses();
    c.trigger = presses != lastFootPresses && (rom.leds() & RomEngine::ledFootTrigger) != 0;
    lastFootPresses = presses;
    c.p = valuesB;
}

juce::AudioProcessorEditor* MFX90Processor::createEditor()
{
    return new MFX90Editor (*this);
}

// ------------------------------------------------------------------ state
void MFX90Processor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree root ("MFX90STATE");
    root.setProperty ("version", 3, nullptr);   // 3 = v0.7 frequency lists (1/6 octave)
    root.appendChild (apvts.copyState(), nullptr);
    root.appendChild (panel->toTree(), nullptr);
    // ROM mode: battery-backed RAM of the unit (memories 31-90, utility settings).
    // It holds user data only; the ROM itself is never stored.
    juce::MemoryBlock ram;
    if (rom.getRam (ram))
    {
        juce::ValueTree r ("ROMRAM");
        r.setProperty ("data", ram.toBase64Encoding(), nullptr);
        root.appendChild (r, nullptr);
        if (romMode()) saveSharedRomRam();
    }
    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, destData);
}

void MFX90Processor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;
    const auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType ("MFX90STATE")) return;
    panel->setLoading (true);
    romLoading = true;
    auto params = root.getChildWithName (apvts.state.getType()).createCopy();
    if ((int) root.getProperty ("version", 1) < 3)
    {
        // v0.6 and older saved the indices of the 1/3-octave frequency lists
        for (auto pv : params)
        {
            const auto id = pv.getProperty ("id").toString();
            for (int pid = 0; pid < NUM_ALGO_PARAMS; ++pid)
            {
                const auto& d = paramDef (pid);
                if (id == d.id && d.fmt == Fmt::Choice && isFrequencyList (d.list))
                    pv.setProperty ("value", migrateListIndex (d.list, juce::roundToInt ((float) pv.getProperty ("value", 0))), nullptr);
            }
        }
    }
    if (params.isValid()) apvts.replaceState (params);
    panel->fromTree (root.getChildWithName ("PANEL"));
    const auto r = root.getChildWithName ("ROMRAM");
    if (r.isValid())
    {
        juce::MemoryBlock ram;
        if (ram.fromBase64Encoding (r.getProperty ("data").toString()) && ram.getSize() == (size_t) RomEngine::ramSize)
            rom.setRam (ram);
    }
    romLoading = false;
    panel->setLoading (false);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MFX90Processor();
}
