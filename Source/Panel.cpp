#include "Panel.h"
#include "Algorithms.h"

namespace mfx
{
namespace
{
// EDIT TITLE characters (owner's manual p.9, ASCII part)
const juce::String titleChars (" #0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz[]<>:*+-=&',.%!?~");

juce::String fit16 (const juce::String& s)
{
    return s.length() > 16 ? s.substring (0, 16) : s.paddedRight (' ', 16);
}

juce::String channelText (int c)
{
    if (c == Panel::channelOmni) return "OMNI";
    if (c == Panel::channelOff) return "OFF";
    return juce::String (c).paddedLeft (' ', 2);
}
}

Panel::Panel (juce::AudioProcessorValueTreeState& state, std::atomic<int>& baseProgram,
              std::atomic<int>& actionBits, std::atomic<int>& triggerCount)
    : apvts (state), base (baseProgram), actions (actionBits), triggers (triggerCount)
{
    for (int n = 1; n <= numMemories; ++n)
        memories[(size_t) n - 1] = romMemory (n <= numRom ? n : ((n - numRom - 1) % numRom) + 1);
    // MIDI defaults: bank A on OMNI, B-D off; PGM n -> MEM n (wrapping after 90)
    for (int b = 0; b < 4; ++b)
    {
        bankChannel[(size_t) b].store (b == 0 ? channelOmni : channelOff);
        for (int p = 0; p < 128; ++p) pgmTable[(size_t) b][(size_t) p].store ((p % numMemories) + 1);
    }
    loadBank();
    title = memories[0].title;
    apvts.addParameterListener (gid::program, this);
}

Panel::~Panel()
{
    cancelPendingUpdate();
    apvts.removeParameterListener (gid::program, this);
}

// ------------------------------------------------------------------ parameters
void Panel::setParam (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

float Panel::getParam (const juce::String& id) const
{
    if (auto* v = apvts.getRawParameterValue (id)) return v->load();
    return 0.0f;
}

void Panel::setProgramParam (int number)
{
    settingProgram = true;
    setParam (gid::program, (float) number);
    settingProgram = false;
}

void Panel::parameterChanged (const juce::String& id, float value)
{
    if (id == gid::program && ! settingProgram && ! loading)
        requestRecall (juce::roundToInt (value));
}

void Panel::requestRecall (int number)
{
    pendingRecall.store (juce::jlimit (1, numMemories, number));
    triggerAsyncUpdate();
}

void Panel::requestFootswitch()
{
    pendingFootswitch.fetch_add (1);
    triggerAsyncUpdate();
}

void Panel::handleAsyncUpdate()
{
    const int n = pendingRecall.exchange (-1);
    if (n > 0) recallMemory (n);
    for (int k = pendingFootswitch.exchange (0); k > 0; --k) footswitch();
}

bool Panel::previewActive() const
{
    return util == Util::None && selected != current && juce::Time::getMillisecondCounter() < previewUntil;
}

// ------------------------------------------------------------------ memories
void Panel::recallMemory (int number)
{
    number = juce::jlimit (1, numMemories, number);
    const Memory m = memories[(size_t) number - 1];
    base.store (m.base);
    for (const auto& v : m.values)
        setParam (paramDef (v.first).id, v.second);
    setParam (gid::balance, m.balance);
    setParam (gid::output, m.output);
    title = m.title;
    current = selected = number;
    previewUntil = 0;
    page = 0;
    mode = Mode::Param;
    message.clear();
    setProgramParam (number);
}

Memory Panel::captureEditBuffer() const
{
    Memory m = romMemory (base.load());
    m.title = title;
    for (auto& v : m.values)
        v.second = getParam (paramDef (v.first).id);
    m.balance = getParam (gid::balance);
    m.output = getParam (gid::output);
    return m;
}

juce::String Panel::memoryTitle (int number) const
{
    return memories[(size_t) juce::jlimit (1, numMemories, number) - 1].title;
}

// ------------------------------------------------------------------ keys
// In UTILITY the PARAMETER / BALANCE / value / memory keys do the utility
// functions; normal parameter and memory selection is blocked (manual p.9).

void Panel::keyParameter()
{
    message.clear();
    if (util != Util::None)
    {
        if (util == Util::Title) cursor = juce::jmax (0, cursor - 1);   // cursor left
        return;
    }
    endPreview();
    if (mode != Mode::Param) { mode = Mode::Param; return; }
    const auto& pages = programDef (base.load()).pages;
    page = (page + 1) % juce::jmax (1, (int) pages.size());
}

void Panel::keyBalance()
{
    message.clear();
    if (util != Util::None)
    {
        if (util == Util::Title) cursor = juce::jmin (15, cursor + 1);  // cursor right
        return;
    }
    endPreview();
    mode = mode == Mode::Balance ? Mode::Output : Mode::Balance;
}

void Panel::editTitleChar (int dir)
{
    if (current <= numRom)
    {
        showMessage ("#1~#30 READ ONLY");
        return;
    }
    juce::String t = title.paddedRight (' ', 16).substring (0, 16);
    int idx = titleChars.indexOfChar (t[cursor]);
    if (idx < 0) idx = titleChars.indexOfChar (' ');
    idx = (idx + dir + titleChars.length()) % titleChars.length();
    t = t.substring (0, cursor) + juce::String::charToString (titleChars[idx]) + t.substring (cursor + 1);
    title = t.trimEnd();
    memories[(size_t) current - 1].title = title;
}

void Panel::keyValue (int dir)
{
    message.clear();
    switch (util)
    {
        case Util::Title:    editTitleChar (dir); return;
        case Util::MidiCtrl: bankSel = (bankSel + dir + 4) % 4; return;
        case Util::MidiPgm:  pgmSel = ((pgmSel - 1 + dir + 128) % 128) + 1; return;
        case Util::FswRange: fswStart = ((fswStart - 1 + dir + numMemories) % numMemories) + 1; return;
        case Util::None:     break;
    }
    endPreview();
    if (mode == Mode::Balance || mode == Mode::Output)
    {
        const char* id = mode == Mode::Balance ? gid::balance : gid::output;
        setParam (id, juce::jlimit (0.0f, 100.0f, getParam (id) + (float) dir));
        return;
    }
    const auto& pages = programDef (base.load()).pages;
    if (pages.empty()) return;
    const auto& pg = pages[(size_t) juce::jlimit (0, (int) pages.size() - 1, page)];
    if (pg.pid >= ACT_RECORD)
    {
        if (dir > 0)
            actions.fetch_or (pg.pid == ACT_RECORD ? actRecord : pg.pid == ACT_OVERDUB ? actOverdub : actPlay);
        return;
    }
    const juce::String id = paramDef (pg.pid).id;
    setParam (id, stepValue (pg.pid, getParam (id), dir));
}

void Panel::keyMemory (int dir)
{
    message.clear();
    switch (util)
    {
        case Util::MidiCtrl:
        {
            // channel order: OFF, 1 ... 16, OMNI
            auto& ch = bankChannel[(size_t) bankSel];
            ch.store ((ch.load() + dir + 18) % 18);
            return;
        }
        case Util::MidiPgm:
        {
            auto& m = pgmTable[(size_t) bankSel][(size_t) pgmSel - 1];
            m.store (((m.load() - 1 + dir + numMemories) % numMemories) + 1);
            return;
        }
        case Util::FswRange: fswEnd = ((fswEnd - 1 + dir + numMemories) % numMemories) + 1; return;
        case Util::Title:    return;
        case Util::None:     break;
    }
    int n = effectiveSelected() + dir;
    if (n > numMemories) n = 1;
    if (n < 1) n = numMemories;
    selected = n;
    previewUntil = juce::Time::getMillisecondCounter() + previewMs;   // every press restarts the bar
}

void Panel::keyRecall()
{
    if (util != Util::None) return;
    recallMemory (effectiveSelected());
}

void Panel::keyStore()
{
    if (util != Util::None) return;
    const int target = effectiveSelected();
    if (target <= numRom)
    {
        endPreview();
        showMessage ("#1~#30 READ ONLY");
        return;
    }
    memories[(size_t) target - 1] = captureEditBuffer();
    current = selected = target;
    previewUntil = 0;
    setProgramParam (current);
    saveBank();
}

void Panel::keyUtility()
{
    // Normal -> EDIT TITLE -> MIDI CONTROL -> MIDI PGM CHANGE -> F.SW MEMORY RCL -> Normal
    message.clear();
    endPreview();
    switch (util)
    {
        case Util::None:     util = Util::Title; cursor = 0; break;
        case Util::Title:    util = Util::MidiCtrl; break;
        case Util::MidiCtrl: util = Util::MidiPgm; break;
        case Util::MidiPgm:  util = Util::FswRange; break;
        case Util::FswRange: util = Util::None; break;
    }
    saveBank();   // titles and utility settings belong to the unit memory
}

void Panel::keyFootTrigger()
{
    footTriggerOn.store (! footTriggerOn.load());
    saveBank();
}

void Panel::footswitch()
{
    // FOOT TRIGGER on: trigger for GATE / FREEZE / PAN / VIBRATO programs.
    // Off: step through the memories of the F.SW range (wraps; reverse if start > end).
    if (footTriggerOn.load()) { triggers.fetch_add (1); return; }
    int next;
    if (fswStart <= fswEnd)
        next = (current >= fswStart && current < fswEnd) ? current + 1 : fswStart;
    else
        next = (current <= fswStart && current > fswEnd) ? current - 1 : fswStart;
    recallMemory (next);
}

void Panel::toggleBypass() { setParam (gid::bypass, getParam (gid::bypass) > 0.5f ? 0.0f : 1.0f); }
void Panel::togglePower()  { setParam (gid::power,  getParam (gid::power)  > 0.5f ? 0.0f : 1.0f); }

// ------------------------------------------------------------------ MIDI
int Panel::midiMemory (int channel, int program) const
{
    if (program < 0 || program > 127) return -1;
    for (int b = 0; b < 4; ++b)
    {
        const int c = bankChannel[(size_t) b].load();
        if (c == channelOmni || (c != channelOff && c == channel))
            return pgmTable[(size_t) b][(size_t) program].load();
    }
    return -1;
}

bool Panel::midiAccepts (int channel) const
{
    for (const auto& c : bankChannel)
    {
        const int v = c.load();
        if (v == channelOmni || (v != channelOff && v == channel)) return true;
    }
    return false;
}

// ------------------------------------------------------------------ display
void Panel::showMessage (const juce::String& text, int ms)
{
    message = text;
    messageUntil = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
}

int Panel::titleCursor() const
{
    return util == Util::Title ? cursor : -1;
}

juce::String Panel::lcdLine (int line) const
{
    const auto now = juce::Time::getMillisecondCounter();
    const bool msg = message.isNotEmpty() && now < messageUntil;

    switch (util)
    {
        case Util::Title:
            if (line == 0) return fit16 (title);
            return fit16 (msg ? message : "EDIT TITLE");
        case Util::MidiCtrl:
            if (line == 0) return fit16 ("MIDI CONTROL");
            return fit16 ("BANK:" + juce::String::charToString ((juce::juce_wchar) ('A' + bankSel))
                          + "  ch=" + channelText (bankChannel[(size_t) bankSel].load()));
        case Util::MidiPgm:
            if (line == 0) return fit16 ("MIDI PGM CHANGE");
            return fit16 ("PGM" + juce::String (pgmSel).paddedLeft (' ', 3) + " = MEM"
                          + juce::String (pgmTable[(size_t) bankSel][(size_t) pgmSel - 1].load()).paddedLeft (' ', 2));
        case Util::FswRange:
            if (line == 0) return fit16 ("F.SW MEMORY RCL");
            return fit16 ("RANGE " + juce::String (fswStart).paddedLeft (' ', 2) + " TO "
                          + juce::String (fswEnd).paddedLeft (' ', 2));
        case Util::None:
            break;
    }

    const bool preview = previewActive();
    if (line == 0) return fit16 (preview ? memories[(size_t) selected - 1].title : title);
    if (msg) return fit16 (message);

    if (preview)
    {
        // bar of 16 '=' emptying from right to left in 5 s
        const float left = (float) (previewUntil - now) / (float) previewMs;
        const int cells = juce::jlimit (0, 16, (int) std::ceil (left * 16.0f));
        return fit16 (juce::String::repeatedString ("=", cells));
    }

    if (mode == Mode::Balance)
        return fit16 ("BALANCE=" + (juce::String (juce::roundToInt (getParam (gid::balance))) + "%").paddedLeft (' ', 5));
    if (mode == Mode::Output)
        return fit16 ("OUT LVL=" + (juce::String (juce::roundToInt (getParam (gid::output))) + "%").paddedLeft (' ', 5));

    const auto& pages = programDef (base.load()).pages;
    if (pages.empty()) return fit16 ({});
    const auto& pg = pages[(size_t) juce::jlimit (0, (int) pages.size() - 1, page)];
    if (pg.pid >= ACT_RECORD) return fit16 (pg.lcd);
    const juce::String name = pg.lcd;
    const juce::String value = formatValue (pg.pid, getParam (paramDef (pg.pid).id));
    juce::String s = name + "=" + value.paddedLeft (' ', 5);
    if (s.length() > 16) s = name + "=" + value;
    return fit16 (s);
}

bool Panel::parameterLed() const
{
    return util == Util::None && mode == Mode::Param && ! previewActive();
}

bool Panel::balanceLed() const
{
    return util == Util::None && mode != Mode::Param && ! previewActive();
}

// ------------------------------------------------------------------ state
juce::ValueTree Panel::utilityTree() const
{
    juce::ValueTree u ("UTILITY");
    u.setProperty ("footTrigger", footTriggerOn.load(), nullptr);
    u.setProperty ("fswStart", fswStart, nullptr);
    u.setProperty ("fswEnd", fswEnd, nullptr);
    for (int b = 0; b < 4; ++b)
    {
        juce::ValueTree bk ("BANK");
        bk.setProperty ("name", juce::String::charToString ((juce::juce_wchar) ('A' + b)), nullptr);
        bk.setProperty ("channel", bankChannel[(size_t) b].load(), nullptr);
        juce::StringArray tab;
        for (int p = 0; p < 128; ++p) tab.add (juce::String (pgmTable[(size_t) b][(size_t) p].load()));
        bk.setProperty ("table", tab.joinIntoString (","), nullptr);
        u.appendChild (bk, nullptr);
    }
    return u;
}

void Panel::utilityFromTree (const juce::ValueTree& u)
{
    if (! u.hasType ("UTILITY")) return;
    footTriggerOn.store ((bool) u.getProperty ("footTrigger", false));
    fswStart = juce::jlimit (1, numMemories, (int) u.getProperty ("fswStart", 1));
    fswEnd = juce::jlimit (1, numMemories, (int) u.getProperty ("fswEnd", 30));
    int b = 0;
    for (const auto& bk : u)
    {
        if (! bk.hasType ("BANK") || b > 3) continue;
        bankChannel[(size_t) b].store (juce::jlimit (0, 17, (int) bk.getProperty ("channel", 0)));
        juce::StringArray tab;
        tab.addTokens (bk.getProperty ("table").toString(), ",", {});
        for (int p = 0; p < 128 && p < tab.size(); ++p)
            pgmTable[(size_t) b][(size_t) p].store (juce::jlimit (1, numMemories, tab[p].getIntValue()));
        ++b;
    }
}

juce::ValueTree Panel::bankTree() const
{
    juce::ValueTree bank ("USERBANK");
    bank.setProperty ("version", 2, nullptr);
    for (int n = numRom + 1; n <= numMemories; ++n)
        bank.appendChild (memories[(size_t) n - 1].toTree (n), nullptr);
    bank.appendChild (utilityTree(), nullptr);
    return bank;
}

void Panel::bankFromTree (const juce::ValueTree& bank)
{
    for (const auto& m : bank)
    {
        if (m.hasType ("UTILITY")) { utilityFromTree (m); continue; }
        const int n = (int) m.getProperty ("number", 0);
        if (n > numRom && n <= numMemories) memories[(size_t) n - 1] = Memory::fromTree (m);
    }
}

juce::ValueTree Panel::toTree() const
{
    juce::ValueTree t ("PANEL");
    t.setProperty ("current", current, nullptr);
    t.setProperty ("base", base.load(), nullptr);
    t.setProperty ("title", title, nullptr);
    t.appendChild (bankTree(), nullptr);
    return t;
}

void Panel::fromTree (const juce::ValueTree& t)
{
    if (! t.hasType ("PANEL")) return;
    bankFromTree (t.getChildWithName ("USERBANK"));
    current = selected = juce::jlimit (1, numMemories, (int) t.getProperty ("current", 1));
    base.store (juce::jlimit (1, numRom, (int) t.getProperty ("base", 1)));
    title = t.getProperty ("title", memories[(size_t) current - 1].title).toString();
    page = 0;
    mode = Mode::Param;
    util = Util::None;
}

juce::File Panel::bankFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("MFX90").getChildFile ("userbank.xml");
}

bool Panel::useBankFile = true;

void Panel::loadBank()
{
    if (! useBankFile) return;
    const auto f = bankFile();
    if (! f.existsAsFile()) return;
    if (auto xml = juce::XmlDocument::parse (f))
        bankFromTree (juce::ValueTree::fromXml (*xml));
}

void Panel::saveBank() const
{
    if (! useBankFile) return;
    const auto f = bankFile();
    f.getParentDirectory().createDirectory();
    if (auto xml = bankTree().createXml())
        xml->writeTo (f);
}

// ------------------------------------------------------------------ JSON
bool Panel::exportJson (const juce::File& f) const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "MFX90 user bank");
    root->setProperty ("version", 2);   // 2 = v0.7 frequency lists
    juce::Array<juce::var> mems;
    for (int n = numRom + 1; n <= numMemories; ++n)
    {
        const auto& m = memories[(size_t) n - 1];
        auto* o = new juce::DynamicObject();
        o->setProperty ("number", n);
        o->setProperty ("program", m.base);
        o->setProperty ("title", m.title);
        o->setProperty ("balance", m.balance);
        o->setProperty ("output", m.output);
        auto* p = new juce::DynamicObject();
        for (const auto& v : m.values) p->setProperty (paramDef (v.first).id, v.second);
        o->setProperty ("params", juce::var (p));
        mems.add (juce::var (o));
    }
    root->setProperty ("memories", mems);
    auto* u = new juce::DynamicObject();
    u->setProperty ("footTrigger", footTriggerOn.load());
    u->setProperty ("fswStart", fswStart);
    u->setProperty ("fswEnd", fswEnd);
    juce::Array<juce::var> banks;
    for (int b = 0; b < 4; ++b)
    {
        auto* bk = new juce::DynamicObject();
        const int c = bankChannel[(size_t) b].load();
        bk->setProperty ("bank", juce::String::charToString ((juce::juce_wchar) ('A' + b)));
        bk->setProperty ("channel", c == channelOmni ? juce::var ("OMNI") : c == channelOff ? juce::var ("OFF") : juce::var (c));
        juce::Array<juce::var> tab;
        for (int p = 0; p < 128; ++p) tab.add (pgmTable[(size_t) b][(size_t) p].load());
        bk->setProperty ("pgmToMem", tab);
        banks.add (juce::var (bk));
    }
    u->setProperty ("midiBanks", banks);
    root->setProperty ("utility", juce::var (u));
    return f.replaceWithText (juce::JSON::toString (juce::var (root)));
}

bool Panel::importJson (const juce::File& f)
{
    const auto v = juce::JSON::parse (f);
    if (v.getProperty ("format", {}).toString() != "MFX90 user bank") return false;
    const auto* mems = v.getProperty ("memories", {}).getArray();
    if (mems == nullptr) return false;
    const int version = (int) v.getProperty ("version", 1);
    for (const auto& mv : *mems)
    {
        const int n = (int) mv.getProperty ("number", 0);
        if (n <= numRom || n > numMemories) continue;
        Memory m = romMemory (juce::jlimit (1, numRom, (int) mv.getProperty ("program", 1)));
        m.title = mv.getProperty ("title", m.title).toString().substring (0, 16);
        m.balance = juce::jlimit (0.0f, 100.0f, (float) mv.getProperty ("balance", m.balance));
        m.output = juce::jlimit (0.0f, 100.0f, (float) mv.getProperty ("output", m.output));
        const auto params = mv.getProperty ("params", {});
        for (auto& pv : m.values)
        {
            const auto& d = paramDef (pv.first);
            if (! params.hasProperty (d.id)) continue;
            float x = (float) params.getProperty (d.id, pv.second);
            if (d.fmt == Fmt::Choice)
            {
                int ix = juce::roundToInt (x);
                if (version < 2) ix = migrateListIndex (d.list, ix);
                x = (float) juce::jlimit (0, choiceList (d.list).size() - 1, ix);
            }
            else
                x = juce::jlimit (d.min, d.max, x);
            pv.second = x;
        }
        memories[(size_t) n - 1] = m;
    }
    const auto u = v.getProperty ("utility", {});
    if (u.isObject())
    {
        footTriggerOn.store ((bool) u.getProperty ("footTrigger", false));
        fswStart = juce::jlimit (1, numMemories, (int) u.getProperty ("fswStart", 1));
        fswEnd = juce::jlimit (1, numMemories, (int) u.getProperty ("fswEnd", 30));
        if (const auto* banks = u.getProperty ("midiBanks", {}).getArray())
            for (int b = 0; b < 4 && b < banks->size(); ++b)
            {
                const auto bk = (*banks)[b];
                const auto c = bk.getProperty ("channel", "OFF");
                bankChannel[(size_t) b].store (c.toString() == "OMNI" ? channelOmni
                                               : c.toString() == "OFF" ? channelOff
                                               : juce::jlimit (1, 16, (int) c));
                if (const auto* tab = bk.getProperty ("pgmToMem", {}).getArray())
                    for (int p = 0; p < 128 && p < tab->size(); ++p)
                        pgmTable[(size_t) b][(size_t) p].store (juce::jlimit (1, numMemories, (int) (*tab)[p]));
            }
    }
    saveBank();
    return true;
}
}
