#include "SettingsPanel.h"

using namespace mfx;

namespace
{
const juce::Colour backdrop  { 0xa0000000 };
const juce::Colour face      { 0xff1e1e1e };
const juce::Colour rim       { 0xff5a5a5a };
const juce::Colour text      { 0xffe6e6e6 };
const juce::Colour dimText   { 0xff9a9a9a };
const juce::Colour keyOff    { 0xff3a3a3a };
const juce::Colour keyOn     { 0xff8a1a1a };   // the red of the unit's LEDs, darker
constexpr int boxW = 720, boxH = 330, labelW = 160, rowH = 30, gap = 8;

// the selected entry of a pair of exclusive buttons is shown lit
void lit (juce::TextButton& b, bool on)
{
    b.setColour (juce::TextButton::buttonColourId, on ? keyOn : keyOff);
    b.setColour (juce::TextButton::buttonOnColourId, keyOn);
}
}

SettingsPanel::SettingsPanel (MFX90Processor& p) : proc (p)
{
    lnf.setColourScheme (juce::LookAndFeel_V4::getMidnightColourScheme());
    lnf.setColour (juce::TextButton::textColourOffId, text);
    lnf.setColour (juce::TextButton::textColourOnId, text);
    lnf.setColour (juce::TextButton::buttonColourId, keyOff);
    lnf.setColour (juce::ComboBox::outlineColourId, rim);
    setLookAndFeel (&lnf);

    for (auto* b : { &vintage, &hifi, &romOn, &romOff, &loadRom, &forgetRom, &initRom, &listenA, &listenB,
                     &exportBank, &importBank, &about, &close })
        addAndMakeVisible (b);

    vintage.onClick = [this] { setParam (gid::vintage, 1.0f); refresh(); };
    hifi.onClick = [this] { setParam (gid::vintage, 0.0f); refresh(); };
    romOn.onClick = [this]
    {
        juce::String msg;
        if (! proc.setRomEnabled (true, msg)) status = msg;
        refresh();
    };
    romOff.onClick = [this] { juce::String msg; proc.setRomEnabled (false, msg); refresh(); };
    loadRom.onClick = [this] { if (onLoadRom) onLoadRom(); };
    forgetRom.onClick = [this] { proc.removeRom(); refresh(); };
    initRom.onClick = [this] { if (onMemoryInitialize) onMemoryInitialize(); };
    listenA.onClick = [this] { proc.setListenB (false); refresh(); };
    listenB.onClick = [this] { proc.setListenB (true); refresh(); };
    exportBank.onClick = [this] { if (onExport) onExport(); };
    importBank.onClick = [this] { if (onImport) onImport(); };
    about.onClick = [this] { if (onAbout) onAbout(); };
    close.onClick = [this] { setVisible (false); };
    refresh();
}

SettingsPanel::~SettingsPanel()
{
    setLookAndFeel (nullptr);
}

void SettingsPanel::setParam (const char* id, float value)
{
    if (auto* prm = proc.apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

void SettingsPanel::refresh()
{
    const bool v = proc.apvts.getRawParameterValue (gid::vintage)->load() > 0.5f;
    romActive = proc.romMode();
    const auto file = proc.romFileForReload();
    romKnown = file != juce::File();
    const bool b = proc.apvts.getRawParameterValue (gid::abEngine)->load() > 0.5f;

    lit (vintage, v);
    lit (hifi, ! v);
    lit (romOn, romActive);
    lit (romOff, ! romActive);
    lit (listenA, romActive && ! b);
    lit (listenB, romActive && b);
    romOn.setEnabled (romKnown);
    forgetRom.setEnabled (romKnown || romActive);
    initRom.setEnabled (romActive);
    listenA.setEnabled (romActive);
    listenB.setEnabled (romActive);
    exportBank.setEnabled (! romActive);
    importBank.setEnabled (! romActive);

    const auto st = proc.romStatus();
    if (! status.startsWith ("No ROM")) status = st;
    else if (romActive) status = st;
    path = romKnown ? file.getFullPathName() : juce::String ("no ROM file");
    repaint();
}

juce::Rectangle<int> SettingsPanel::box() const
{
    return getLocalBounds().withSizeKeepingCentre (boxW, boxH);
}

void SettingsPanel::resized()
{
    auto r = box().reduced (16);
    r.removeFromTop (34);                                   // title
    auto row = [&r] { auto x = r.removeFromTop (rowH); r.removeFromTop (gap); return x; };
    auto place = [] (juce::Rectangle<int>& line, juce::Button& b, int w) { b.setBounds (line.removeFromLeft (w)); line.removeFromLeft (6); };

    auto l1 = row(); l1.removeFromLeft (labelW);
    place (l1, vintage, 100); place (l1, hifi, 100);

    auto l2 = row(); l2.removeFromLeft (labelW);
    place (l2, romOn, 60); place (l2, romOff, 60); place (l2, loadRom, 140); place (l2, forgetRom, 110); place (l2, initRom, 170);
    r.removeFromTop (34);                                   // status and file of the ROM

    auto l3 = row(); l3.removeFromLeft (labelW);
    place (l3, listenA, 100); place (l3, listenB, 110);
    r.removeFromTop (18);                                   // note

    auto l4 = row(); l4.removeFromLeft (labelW);
    place (l4, exportBank, 140); place (l4, importBank, 140);

    auto bottom = box().reduced (16).removeFromBottom (rowH);
    about.setBounds (bottom.removeFromLeft (100));
    close.setBounds (bottom.removeFromRight (100));
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (backdrop);
    const auto b = box();
    g.setColour (face);
    g.fillRoundedRectangle (b.toFloat(), 6.0f);
    g.setColour (rim);
    g.drawRoundedRectangle (b.toFloat().reduced (0.5f), 6.0f, 1.0f);

    auto r = b.reduced (16);
    g.setColour (text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText ("SETTINGS", r.removeFromTop (24), juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (13.0f));
    g.setColour (dimText);
    g.drawText ("MFX90 " MFX90_VERSION_TEXT " - botfly7019", b.reduced (16).removeFromTop (24), juce::Justification::centredRight);
    r.removeFromTop (10);

    auto label = [&g, &r] (const juce::String& s)
    {
        auto line = r.removeFromTop (rowH);
        r.removeFromTop (gap);
        g.setColour (text);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (s, line.removeFromLeft (labelW), juce::Justification::centredLeft);
    };
    auto note = [&g, &r] (const juce::String& s, int h)
    {
        auto line = r.removeFromTop (h);
        line.removeFromLeft (labelW);
        g.setColour (dimText);
        g.setFont (juce::FontOptions (12.5f));
        g.drawFittedText (s, line, juce::Justification::topLeft, 2, 1.0f);
    };

    label ("CONVERTERS");
    label ("ROM MODE");
    note (status + "\n" + path, 34);
    label ("A/B LISTENING");
    note (romActive ? "Same program on both engines; A = original firmware, B = built-in engine."
                    : "Available with the ROM mode on.", 18);
    label ("USER MEMORIES");
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! box().contains (e.getPosition())) setVisible (false);
}
