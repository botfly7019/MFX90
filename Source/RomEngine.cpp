#include "RomEngine.h"
#include <cstring>

namespace mfx
{
namespace
{
// keys held at power-on for MEMORY INITIALIZE: BALANCE (row 0 bit 4) + FOOT TRIGGER (row 1 bit 6)
constexpr uint16_t initMask = (uint16_t) ((1u << RomEngine::kBalance) | (1u << RomEngine::kFootTrigger));
// the battery RAM of a machine is trusted (copied for the project) only after its boot
constexpr uint64_t bootSettle = 62500;   // 2 s
// memory titles: factory programs in the ROM, user memories in the battery RAM
constexpr int romTitles = 0x1200, ramTitles = 0x5400 - spx90::Spx90::kBatteryBase, recordSize = 0x28;
}

RomEngine::RomEngine()
{
    for (auto& w : snapLcd) w.store (0x20202020u);
}

RomEngine::~RomEngine() = default;

// ------------------------------------------------------------------ message thread
void RomEngine::install (const std::vector<uint8_t>& rom)
{
    auto m = std::make_unique<spx90::Spx90>();
    if (! m->loadRom (rom)) return;
    std::unique_ptr<spx90::Spx90> old, oldPending;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        old = std::move (retired);
        oldPending = std::move (pendingMachine);
        pendingMachine = std::move (m);
        pendingRemove = false;
        romImage = rom;
    }
    installed.store (true);
}   // old machines are destroyed here, on the message thread

void RomEngine::uninstall()
{
    std::unique_ptr<spx90::Spx90> old, oldPending;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        old = std::move (retired);
        oldPending = std::move (pendingMachine);
        pendingRemove = true;
    }
    installed.store (false);
}

bool RomEngine::getRam (juce::MemoryBlock& out) const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    if (! ramValid) return false;
    out.replaceAll (ram.data(), ram.size());
    return true;
}

void RomEngine::setRam (const juce::MemoryBlock& data)
{
    if (data.getSize() != (size_t) ramSize) return;
    const juce::SpinLock::ScopedLockType sl (lock);
    std::memcpy (ram.data(), data.getData(), ram.size());
    ramValid = true;
    ramToLoad = true;
}

void RomEngine::clearRam()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    ram.fill (0);
    ramValid = false;
    ramToLoad = true;
}

juce::String RomEngine::memoryTitle (int number) const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    const uint8_t* p = nullptr;
    if (number >= 1 && number <= 30 && romImage.size() == 32768)
        p = romImage.data() + romTitles + (number - 1) * recordSize;
    else if (number >= 31 && number <= 90 && ramValid)
        p = ram.data() + ramTitles + (number - 31) * recordSize;
    if (p == nullptr) return {};
    juce::String s;
    for (int i = 0; i < 16; ++i)
        s << juce::String::charToString ((juce::juce_wchar) (p[i] >= 32 && p[i] < 127 ? p[i] : ' '));
    return s.trim();
}

// ------------------------------------------------------------------ any thread
void RomEngine::pushEvent (Event e)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    if (mailCount < (int) mailbox.size()) mailbox[(size_t) mailCount++] = e;
}

void RomEngine::keyDown (int key) { pushEvent ({ Ev::Down, (uint8_t) key }); }
void RomEngine::keyUp (int key)   { pushEvent ({ Ev::Up, (uint8_t) key }); }
void RomEngine::tap (int key)     { pushEvent ({ Ev::Tap, (uint8_t) key }); }

void RomEngine::requestRecall (int memory)
{
    if (memory < 1 || memory > 90 || memory == snapCurrent.load()) return;
    pushEvent ({ Ev::Recall, (uint8_t) memory });
}

// ------------------------------------------------------------------ audio thread
void RomEngine::setPower (bool on)
{
    power = on;
    if (on && ! lastPower) needBoot = true;
    lastPower = on;
}

void RomEngine::handleMailbox()
{
    const juce::SpinLock::ScopedTryLockType tl (lock);
    if (! tl.isLocked()) return;   // the message thread is busy: next block

    if (pendingRemove && retired == nullptr)
    {
        retired = std::move (machine);
        pendingRemove = false;
    }
    if (pendingMachine != nullptr && retired == nullptr)
    {
        retired = std::move (machine);
        machine = std::move (pendingMachine);
        machine->setTriggerThreshold (trigThreshold);
        needBoot = true;
    }
    if (ramToLoad) { ramToLoad = false; needBoot = true; }

    for (int i = 0; i < mailCount; ++i)
        if (localCount < (int) local.size())
        {
            local[(size_t) ((localHead + localCount) % (int) local.size())] = mailbox[(size_t) i];
            ++localCount;
        }
    mailCount = 0;

    if (needBoot && machine != nullptr && power)
    {
        needBoot = false;
        machine->powerOn (ramValid ? ram.data() : nullptr);
        held = 0;
        localCount = 0;
        initUntil = ramValid ? now : now + (uint64_t) initHold;
        bootAt = now;
        nextEvent = now + (uint64_t) initHold;   // panel keys only after the logo
        machine->setKeyRow (0, 0xFF);
        machine->setKeyRow (1, 0xFF);
        appliedMask = 0;
        boots.fetch_add (1);
    }
}

void RomEngine::tapAudio (int key)
{
    if (localCount >= (int) local.size()) return;
    local[(size_t) ((localHead + localCount) % (int) local.size())] = { Ev::Tap, (uint8_t) key };
    ++localCount;
}

void RomEngine::queueMidi (const juce::MidiBuffer& midi)
{
    if (machine == nullptr || ! power) return;
    for (const auto meta : midi)
        for (int i = 0; i < meta.numBytes; ++i) machine->midiIn (meta.data[i]);
}

void RomEngine::scheduleKeys()
{
    while (localCount > 0 && now >= nextEvent)
    {
        auto& e = local[(size_t) localHead];
        const uint16_t bit = (uint16_t) (1u << (e.value & 15));
        bool pop = true;
        switch (e.type)
        {
            case Ev::Down:
                if ((e.value & 15) == kFootSwitch && (held & bit) == 0) footPresses.fetch_add (1);
                held |= bit;
                downAt[(size_t) (e.value & 15)] = now;
                nextEvent = now + (uint64_t) keyGap;
                break;
            case Ev::Up:
            {
                const uint64_t until = downAt[(size_t) (e.value & 15)] + (uint64_t) keyHold;
                if ((held & bit) != 0 && now < until) { nextEvent = until; pop = false; break; }
                held &= (uint16_t) ~bit;
                nextEvent = now + (uint64_t) keyGap;
                break;
            }
            case Ev::Tap:
                if ((e.value & 15) == kFootSwitch && (held & bit) == 0) footPresses.fetch_add (1);
                held |= bit;
                downAt[(size_t) (e.value & 15)] = now;
                e.type = Ev::Up;
                nextEvent = now + (uint64_t) keyHold;
                pop = false;
                break;
            case Ev::Recall:
                // the firmware recalls the memory number at 0x5007 (as the foot switch does)
                machine->ram()[0x5007] = e.value;
                e.type = Ev::Tap;
                e.value = (uint8_t) kRecall;
                pop = false;
                continue;
        }
        if (pop)
        {
            localHead = (localHead + 1) % (int) local.size();
            --localCount;
        }
        if (! pop) break;
    }

    const uint16_t mask = (uint16_t) (held | (now < initUntil ? initMask : 0));
    if (mask != appliedMask)
    {
        appliedMask = mask;
        machine->setKeyRow (0, (uint8_t) ~(mask & 0xFF));
        machine->setKeyRow (1, (uint8_t) ~(mask >> 8));
    }
}

void RomEngine::run (const float* in, float* outL, float* outR, int n)
{
    if (machine == nullptr || ! power || needBoot)
    {
        for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.0f;
        return;
    }
    for (int i = 0; i < n; ++i)
    {
        scheduleKeys();
        double l = 0.0, r = 0.0;
        machine->process ((double) in[i], l, r);
        outL[i] = (float) l;
        outR[i] = (float) r;
        ++now;
    }
}

void RomEngine::publish()
{
    if (machine == nullptr || ! power)
    {
        snapRunning.store (false);
        return;
    }
    uint8_t b[32];
    machine->lcdRaw (0, b);
    machine->lcdRaw (1, b + 16);
    for (int w = 0; w < 8; ++w)
        snapLcd[(size_t) w].store ((uint32_t) b[4 * w] | ((uint32_t) b[4 * w + 1] << 8)
                                   | ((uint32_t) b[4 * w + 2] << 16) | ((uint32_t) b[4 * w + 3] << 24));
    snapPanel.store ((uint32_t) machine->segUnits() | ((uint32_t) machine->segTens() << 8)
                     | ((uint32_t) machine->leds() << 16) | ((uint32_t) machine->outputLines() << 24));
    const int cur = machine->ram()[0x5008];
    if (cur >= 1 && cur <= 90) snapCurrent.store (cur);
    snapRunning.store (true);

    // battery RAM copy for the project state, once the boot is over
    if (! needBoot && now - bootAt > bootSettle)
    {
        const juce::SpinLock::ScopedTryLockType tl (lock);
        if (tl.isLocked() && ! ramToLoad)
        {
            machine->copyBatteryRam (ram.data());
            ramValid = true;
        }
    }
}

bool RomEngine::readEditBuffer (EditBuffer& e) const
{
    if (machine == nullptr || ! power || needBoot || now < initUntil) return false;
    const uint8_t* r = machine->ram();
    const int prog = r[0x502B] & 0x7F;
    if (prog < 1 || prog > 30) return false;
    auto word = [r] (int a) { return (int) (int16_t) (uint16_t) ((r[a] << 8) | r[a + 1]); };
    e.program = prog;
    e.balance = juce::jlimit (0, 100, word (0x5015));
    e.output = juce::jlimit (0, 100, word (0x5017));
    for (int k = 0; k < maxEditWords; ++k) e.words[k] = word (0x5019 + 2 * k);
    return true;
}

void RomEngine::oscillatorPhases (double* ph16) const
{
    for (int c = 0; c < 16; ++c) ph16[c] = machine != nullptr ? machine->mod().oscillatorPhase (c) : 0.0;
}

// ------------------------------------------------------------------ snapshot
juce::String RomEngine::lcdLine (int line) const
{
    juce::String s;
    for (int w = 0; w < 4; ++w)
    {
        const uint32_t v = snapLcd[(size_t) (line * 4 + w)].load();
        for (int k = 0; k < 4; ++k)
        {
            const auto c = (uint8_t) (v >> (8 * k));
            s << juce::String::charToString ((juce::juce_wchar) (c >= 32 && c < 127 ? c : ' '));
        }
    }
    return s;
}
}
