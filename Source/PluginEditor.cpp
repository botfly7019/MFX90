#include "PluginEditor.h"
#include "BinaryData.h"
#include "LinuxWindowFix.h"

using namespace mfx;

namespace
{
const juce::Colour lcdText   { 0xffffaaaa };
const juce::Colour ledRed    { 0xffaa0000 };
const juce::Colour segRed    { 0xffff0000 };
const juce::Colour meterOff  { 0xff737373 };
// level meter: 7 LEDs, scale of the unit (owner's manual): 4 green, 1 orange, 2 red
constexpr int meterSegs = 7;
const juce::Colour meterCol[meterSegs] = { juce::Colour (0xff00ff00), juce::Colour (0xff00ff00), juce::Colour (0xff00ff00),
                                           juce::Colour (0xff00ff00), juce::Colour (0xffff9900),
                                           juce::Colour (0xffff0000), juce::Colour (0xffff0000) };
const float meterDbs[meterSegs] = { -30.0f, -20.0f, -15.0f, -10.0f, -6.0f, -3.0f, 0.0f };

// rack slots (painted darker than the background image), px at @1x
const juce::Rectangle<float> slots[4] = { { 17.5f, 18.5f, 55.0f, 28.5f }, { 1138.0f, 18.5f, 55.0f, 28.5f },
                                          { 17.5f, 352.75f, 55.0f, 28.5f }, { 1138.0f, 352.75f, 55.0f, 28.5f } };
const juce::Colour slotFill { 0xff1c1c1c };
// v0.9: settings gear (bottom right of the display window) and ROM LED (under the logo)
const juce::Rectangle<float> gearRect { 1088.0f, 143.0f, 22.0f, 22.0f };
const juce::Rectangle<float> romLedRect { 378.0f, 151.0f, 20.0f, 6.0f };
const juce::Rectangle<float> romLabelRect { 404.0f, 145.0f, 60.0f, 18.0f };

const juce::Rectangle<float>& meterSeg (int i)
{
    static const juce::Rectangle<float> r[meterSegs] = { Layout::meter_seg_1, Layout::meter_seg_2, Layout::meter_seg_3,
        Layout::meter_seg_4, Layout::meter_seg_5, Layout::meter_seg_6, Layout::meter_seg_7 };
    return r[i];
}
}

MFX90Editor::MFX90Editor (MFX90Processor& p)
    : AudioProcessorEditor (&p), proc (p), panel (*p.panel)
{
    bg2 = juce::ImageCache::getFromMemory (BinaryData::bg_2x_png, BinaryData::bg_2x_pngSize);
    bg4 = juce::ImageCache::getFromMemory (BinaryData::bg_4x_png, BinaryData::bg_4x_pngSize);
    bgOff2 = juce::ImageCache::getFromMemory (BinaryData::bg_off_2x_png, BinaryData::bg_off_2x_pngSize);
    bgOff4 = juce::ImageCache::getFromMemory (BinaryData::bg_off_4x_png, BinaryData::bg_off_4x_pngSize);
    knobImg = juce::ImageCache::getFromMemory (BinaryData::knob_4x_png, BinaryData::knob_4x_pngSize);
    powerOnImg = juce::ImageCache::getFromMemory (BinaryData::power_on_4x_png, BinaryData::power_on_4x_pngSize);
    powerOffImg = juce::ImageCache::getFromMemory (BinaryData::power_off_4x_png, BinaryData::power_off_4x_pngSize);
    lcdFace = juce::Typeface::createSystemTypefaceFor (BinaryData::DigitalFont_ttf, BinaryData::DigitalFont_ttfSize);

    lastPower = powerOn();
    setResizable (false, false);                 // fixed size window
    setSize ((int) Layout::W, (int) Layout::H);
    setOpaque (true);   // the background covers the whole window

    settings = std::make_unique<SettingsPanel> (proc);
    settings->onLoadRom = [this] { chooseRomFile(); };
    settings->onExport = [this] { chooseBankFile (true); };
    settings->onImport = [this] { chooseBankFile (false); };
    settings->onAbout = [this] { showAbout(); };
    settings->onMemoryInitialize = [this] { memoryInitialize(); };
    addChildComponent (settings.get());
    settings->setBounds (getLocalBounds());
    startTimerHz (30);
}

MFX90Editor::~MFX90Editor()
{
    stopTimer();
    if (romHeld >= 0) proc.rom.keyUp (romHeld);   // never leave a key down in the matrix
}

float MFX90Editor::param (const char* id) const
{
    return proc.apvts.getRawParameterValue (id)->load();
}

void MFX90Editor::setParam (const char* id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

bool MFX90Editor::powerOn() const { return param (gid::power) > 0.5f; }

// ------------------------------------------------------------------ painting
void MFX90Editor::paintStatic (juce::Graphics& g, bool on)
{
    const juce::Rectangle<float> all (0.0f, 0.0f, Layout::W, Layout::H);
    // switched off: key labels, arrows, lines and jack rings grey; on: white
    const bool hiRes = staticScale > 1.0f;
    g.drawImage (on ? (hiRes ? bg4 : bg2) : (hiRes ? bgOff4 : bgOff2), all, juce::RectanglePlacement::stretchToFit);
    g.drawImage (on ? powerOnImg : powerOffImg, Layout::key_power, juce::RectanglePlacement::centred);
    // v0.9: rack slots darker, ROM label and the dark body of the ROM LED
    g.setColour (slotFill);
    for (const auto& r : slots) g.fillRoundedRectangle (r.expanded (0.6f), r.getHeight() * 0.5f + 0.6f);
    g.setColour (on ? juce::Colours::white : juce::Colour (0xff8c8c8c));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("ROM", romLabelRect, juce::Justification::centredLeft);
    g.setColour (meterOff.darker (0.6f));
    g.fillRect (romLedRect);
}

void MFX90Editor::paint (juce::Graphics& g)
{
    const float s = scale();
    const bool on = powerOn();
    // static layer at the physical pixel scale: rebuilt only when the scale or POWER changes
    const float k = s * (float) g.getInternalContext().getPhysicalPixelScaleFactor();
    if (! staticLayer.isValid() || std::abs (k - staticScale) > 0.001f || on != staticOn)
    {
        staticScale = k;
        staticOn = on;
        staticLayer = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt (Layout::W * k)),
                                   juce::jmax (1, juce::roundToInt (Layout::H * k)), false);
        juce::Graphics sg (staticLayer);
        sg.addTransform (juce::AffineTransform::scale (k));
        sg.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        paintStatic (sg, on);
    }
    g.addTransform (juce::AffineTransform::scale (s));
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImageTransformed (staticLayer, juce::AffineTransform::scale (1.0f / k), false);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);

    drawGear (g, gearRect, on);
    drawLed (g, romLedRect, on && romMode() && proc.rom.snapshotRunning() && ! proc.listeningToB());

    // INPUT knob: sprite pointing up = 5, angle = -150 + 30 * value
    {
        const auto r = Layout::knob_input;
        const float angle = juce::degreesToRadians (-150.0f + 30.0f * param (gid::input));
        const float sc = r.getWidth() / (float) knobImg.getWidth();
        g.drawImageTransformed (knobImg, juce::AffineTransform::translation (-knobImg.getWidth() * 0.5f, -knobImg.getHeight() * 0.5f)
                                             .rotated (angle).scaled (sc).translated (r.getCentreX(), r.getCentreY()), false);
    }

    if (! on)
    {
        g.setColour (meterOff);                    // switched off: unlit segments only
        for (int i = 0; i < meterSegs; ++i) g.fillRect (meterSeg (i));
    }
    else if (romMode())
    {
        // ROM mode: LEDs, digits and LCD exactly as the firmware drives them
        auto& rom = proc.rom;
        drawMeter (g);
        const bool run = rom.snapshotRunning();
        const uint8_t leds = run ? rom.leds() : 0;
        drawLed (g, Layout::led_parameter, (leds & RomEngine::ledParameter) != 0);
        drawLed (g, Layout::led_balance, (leds & RomEngine::ledBalance) != 0);
        drawLed (g, Layout::led_utility, (leds & RomEngine::ledUtility) != 0);
        drawLed (g, Layout::led_foot_trigger, (leds & RomEngine::ledFootTrigger) != 0);
        drawLed (g, Layout::led_bypass, (leds & RomEngine::ledBypass) != 0);
        if (run)
        {
            drawSegments (g, rom.segTens(), rom.segUnits());
            drawLcdText (g, rom.lcdLine (0), rom.lcdLine (1), -1);
        }
    }
    else
    {
        const bool powerUp = juce::Time::getMillisecondCounter() < powerUpUntil;
        drawMeter (g);
        // key LEDs of the unit (owner's manual): PARAMETER, BALANCE, UTILITY, FOOT TRIGGER, BYPASS
        drawLed (g, Layout::led_parameter, ! powerUp && panel.parameterLed());
        drawLed (g, Layout::led_balance, ! powerUp && panel.balanceLed());
        drawLed (g, Layout::led_utility, ! powerUp && panel.utilityLed());
        drawLed (g, Layout::led_foot_trigger, ! powerUp && panel.footTriggerLed());
        drawLed (g, Layout::led_bypass, ! powerUp && param (gid::bypass) > 0.5f);
        const bool blinkOff = panel.displayBlinking() && ((juce::Time::getMillisecondCounter() / 300) % 2) == 1;
        if (powerUp) drawDigits (g, 88, true);
        else if (! blinkOff) drawDigits (g, panel.displayNumber(), false);
        drawLcd (g, powerUp);
    }

    if (pressed != Key::None && pressed != Key::Knob && pressed != Key::Lcd && pressed != Key::Gear)
    {
        auto r = rectFor (pressed);
        if (pressed == Key::JackTrigger || pressed == Key::JackBypass)
        {
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.drawEllipse (r.reduced (1.0f), 2.0f);
        }
        else
        {
            g.setColour (juce::Colours::black.withAlpha (0.3f));
            g.fillRect (r);
        }
    }
}

void MFX90Editor::drawLed (juce::Graphics& g, juce::Rectangle<float> r, bool lit)
{
    if (! lit) return;
    g.setColour (ledRed.withAlpha (0.25f));
    g.fillRect (r.expanded (2.0f));
    g.setColour (ledRed);
    g.fillRect (r);
}

void MFX90Editor::drawGear (juce::Graphics& g, juce::Rectangle<float> r, bool on)
{
    // eight teeth around a ring with a hole, in the colour of the panel labels
    const auto c = r.getCentre();
    const float ro = r.getWidth() * 0.5f, ri = ro * 0.72f, rh = ro * 0.30f;
    juce::Path p;
    constexpr int teeth = 8;
    for (int i = 0; i < teeth * 4; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * ((float) i - 0.5f) / (float) (teeth * 4);
        const float rad = (i % 4 == 0 || i % 4 == 1) ? ro : ri;
        const juce::Point<float> pt (c.x + rad * std::sin (a), c.y - rad * std::cos (a));
        if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
    }
    p.closeSubPath();
    p.addEllipse (c.x - rh, c.y - rh, 2.0f * rh, 2.0f * rh);
    p.setUsingNonZeroWinding (false);
    g.setColour ((on ? juce::Colours::white : juce::Colour (0xff8c8c8c)).withAlpha (pressed == Key::Gear ? 1.0f : 0.8f));
    g.fillPath (p);
}

void MFX90Editor::drawMeter (juce::Graphics& g)
{
    for (int i = 0; i < meterSegs; ++i)
    {
        g.setColour (meterDb >= meterDbs[i] ? meterCol[i] : meterOff);
        g.fillRect (meterSeg (i));
    }
}

void MFX90Editor::drawLcd (juce::Graphics& g, bool allCells)
{
    const auto r = Layout::lcd_window;
    const float em = r.getWidth() / (16.0f * 0.684f);
    const float adv = 0.684f * em;
    g.setColour (lcdText);
    if (allCells)
    {
        // every bar of every cell lit (power-up test)
        const float barW = 0.1369f * em, pitch = 0.1048f * em, barH = 0.065f * em;
        for (int line = 0; line < 2; ++line)
            for (int k = 0; k < 16; ++k)
            {
                const float x0 = r.getX() + (float) k * adv + 0.068f * em;
                const float y0 = r.getY() + (float) line * 1.25f * em;
                for (int row = 0; row < 7; ++row)
                    g.fillRect (x0, y0 + (float) row * pitch, 4.0f * barW, barH);
            }
        return;
    }
    drawLcdText (g, panel.lcdLine (0), panel.lcdLine (1), panel.titleCursor());
}

void MFX90Editor::drawLcdText (juce::Graphics& g, const juce::String& line0, const juce::String& line1, int cursorCol)
{
    const auto r = Layout::lcd_window;
    const float em = r.getWidth() / (16.0f * 0.684f);
    const float adv = 0.684f * em;
    g.setColour (lcdText);
    juce::Font font (juce::FontOptions (lcdFace).withHeight (em));
    for (int line = 0; line < 2; ++line)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (font, line == 0 ? line0 : line1, r.getX(), r.getY() + 0.7f * em + (float) line * 1.25f * em);
        ga.draw (g);
    }
    // EDIT TITLE: blinking underline cursor under the character being edited
    if (cursorCol >= 0 && (juce::Time::getMillisecondCounter() / 400) % 2 == 0)
        g.fillRect (r.getX() + (float) cursorCol * adv + 0.068f * em, r.getY() + 0.80f * em, 0.548f * em, 0.065f * em);
}

void MFX90Editor::drawDigits (juce::Graphics& g, int number, bool all)
{
    static const int segs[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };  // gfedcba
    if (all) { drawSegments (g, 0x7f, 0x7f); return; }
    // 1-9: left digit completely dark
    drawSegments (g, number >= 10 ? segs[juce::jlimit (0, 9, number / 10)] : 0, segs[number % 10]);
}

void MFX90Editor::drawSegments (juce::Graphics& g, int tensMask, int unitsMask)
{
    // slanted 7-segment digits, masks in gfedcba order (the firmware codes)
    const auto r = Layout::seg_display;
    const float h = r.getHeight() * 0.68f, w = h * 0.55f, t = h * 0.11f, gap = w * 0.38f;
    const float slant = 0.12f;
    const float totalW = 2.0f * w + gap;
    const float x0 = r.getCentreX() - totalW * 0.5f, yb = r.getCentreY() + h * 0.5f;

    auto digit = [&] (int index, int m)
    {
        const float dx = x0 + (float) index * (w + gap);
        const float yt = yb - h, ym = yb - h * 0.5f;
        const float in = t * 0.15f;
        juce::Path p;
        auto hseg = [&] (float y) { p.addRectangle (dx + t * 0.5f + in, y - t * 0.5f, w - t - 2.0f * in, t); };
        auto vseg = [&] (float x, float y1, float y2) { p.addRectangle (x - t * 0.5f, y1 + t * 0.5f + in, t, y2 - y1 - t - 2.0f * in); };
        if (m & 0x01) hseg (yt + t * 0.5f);
        if (m & 0x02) vseg (dx + w - t * 0.5f, yt, ym);
        if (m & 0x04) vseg (dx + w - t * 0.5f, ym, yb);
        if (m & 0x08) hseg (yb - t * 0.5f);
        if (m & 0x10) vseg (dx + t * 0.5f, ym, yb);
        if (m & 0x20) vseg (dx + t * 0.5f, yt, ym);
        if (m & 0x40) hseg (ym);
        g.setColour (segRed);
        g.fillPath (p, juce::AffineTransform::shear (-slant, 0.0f).translated (slant * yb, 0.0f));
    };
    if (tensMask & 0x7f) digit (0, tensMask);
    if (unitsMask & 0x7f) digit (1, unitsMask);
}

// ------------------------------------------------------------------ input
juce::Rectangle<float> MFX90Editor::rectFor (Key k) const
{
    using namespace Layout;
    switch (k)
    {
        case Key::Power:       return key_power;
        case Key::Knob:        return knob_input.expanded (6.0f);
        case Key::Parameter:   return key_parameter;
        case Key::ValueUp:     return key_value_up;
        case Key::ValueDown:   return key_value_down;
        case Key::Balance:     return key_balance;
        case Key::Store:       return key_store;
        case Key::MemUp:       return key_mem_up;
        case Key::MemDown:     return key_mem_down;
        case Key::Recall:      return key_recall;
        case Key::Utility:     return key_utility;
        case Key::FootTrigger: return key_foot_trigger;
        case Key::Bypass:      return key_bypass;
        case Key::JackTrigger: return jack_memory_trigger;
        case Key::JackBypass:  return jack_bypass;
        case Key::Lcd:         return lcd_window.expanded (8.0f);
        case Key::Gear:        return gearRect.expanded (4.0f);
        case Key::None:        break;
    }
    return {};
}

MFX90Editor::Key MFX90Editor::hitTest (juce::Point<float> p) const
{
    if (rectFor (Key::Gear).contains (p)) return Key::Gear;
    const Key keys[] = { Key::Power, Key::Knob, Key::Parameter, Key::ValueUp, Key::ValueDown, Key::Balance,
                         Key::Store, Key::MemUp, Key::MemDown, Key::Recall, Key::Utility, Key::FootTrigger,
                         Key::Bypass, Key::JackTrigger, Key::JackBypass, Key::Lcd };
    for (auto k : keys)
        if (rectFor (k).contains (p)) return k;
    return Key::None;
}

int MFX90Editor::romKey (Key k)
{
    switch (k)
    {
        case Key::Parameter:   return RomEngine::kParameter;
        case Key::ValueUp:     return RomEngine::kValueUp;
        case Key::ValueDown:   return RomEngine::kValueDown;
        case Key::Balance:     return RomEngine::kBalance;
        case Key::Store:       return RomEngine::kStore;
        case Key::MemUp:       return RomEngine::kMemUp;
        case Key::MemDown:     return RomEngine::kMemDown;
        case Key::Recall:      return RomEngine::kRecall;
        case Key::Utility:     return RomEngine::kUtility;
        case Key::FootTrigger: return RomEngine::kFootTrigger;
        case Key::Bypass:      return RomEngine::kBypass;
        case Key::JackTrigger: return RomEngine::kFootSwitch;
        case Key::JackBypass:  return RomEngine::kBypassJack;
        default: break;
    }
    return -1;
}

bool MFX90Editor::romMode() const { return proc.romMode(); }

void MFX90Editor::press (Key k)
{
    switch (k)
    {
        case Key::Parameter:   panel.keyParameter(); break;
        case Key::ValueUp:     panel.keyValue (1); break;
        case Key::ValueDown:   panel.keyValue (-1); break;
        case Key::Balance:     panel.keyBalance(); break;
        case Key::Store:       panel.keyStore(); break;
        case Key::MemUp:       panel.keyMemory (1); break;
        case Key::MemDown:     panel.keyMemory (-1); break;
        case Key::Recall:      panel.keyRecall(); break;
        case Key::Utility:     panel.keyUtility(); break;
        case Key::FootTrigger: panel.keyFootTrigger(); break;
        case Key::JackTrigger: panel.footswitch(); break;
        case Key::Bypass:
        case Key::JackBypass:  panel.toggleBypass(); break;
        default: break;
    }
}

void MFX90Editor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.position / scale();
    const Key k = hitTest (p);
    if (k == Key::Gear) { showSettings(); return; }
    if (k == Key::Power) { panel.togglePower(); pressed = k; repaint(); return; }
    if (! powerOn() || k == Key::None) return;

    pressed = k;
    pressTime = lastRepeat = juce::Time::getMillisecondCounter();
    if (k == Key::Knob)
    {
        dragStartY = p.y;
        dragStartValue = param (gid::input);
        if (auto* prm = proc.apvts.getParameter (gid::input)) prm->beginChangeGesture();
    }
    else if (k == Key::Lcd)
        lcdDragAcc = 0.0f;
    else if (romMode())
    {
        // ROM mode: the key stays down in the matrix while the mouse button is held
        // (the firmware does its own auto-repeat); the jacks are foot switch presses
        const int code = romKey (k);
        if (k == Key::JackTrigger || k == Key::JackBypass) proc.rom.tap (code);
        else if (code >= 0) { proc.rom.keyDown (code); romHeld = code; }
    }
    else
        press (k);
    repaint();
}

void MFX90Editor::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = e.position / scale();
    if (pressed == Key::Knob)
    {
        setParam (gid::input, juce::jlimit (0.0f, 10.0f, dragStartValue + (dragStartY - p.y) / 15.0f));
        repaint();
    }
    else if (pressed == Key::Lcd)
    {
        lcdDragAcc += (dragStartY - p.y);
        dragStartY = p.y;
        while (lcdDragAcc > 8.0f)  { valueStep (1);  lcdDragAcc -= 8.0f; }
        while (lcdDragAcc < -8.0f) { valueStep (-1); lcdDragAcc += 8.0f; }
        repaint();
    }
}

void MFX90Editor::mouseUp (const juce::MouseEvent&)
{
    if (pressed == Key::Knob)
        if (auto* prm = proc.apvts.getParameter (gid::input)) prm->endChangeGesture();
    if (romHeld >= 0) { proc.rom.keyUp (romHeld); romHeld = -1; }
    pressed = Key::None;
    repaint();
}

void MFX90Editor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (hitTest (e.position / scale()) == Key::Knob && powerOn())
        setParam (gid::input, 8.0f);
}

void MFX90Editor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! powerOn()) return;
    const Key k = hitTest (e.position / scale());
    const int dir = w.deltaY > 0 ? 1 : (w.deltaY < 0 ? -1 : 0);
    if (dir == 0) return;
    if (k == Key::Knob) setParam (gid::input, juce::jlimit (0.0f, 10.0f, param (gid::input) + 0.1f * (float) dir));
    else if (k == Key::Lcd) valueStep (dir);
    repaint();
}

void MFX90Editor::valueStep (int dir)
{
    if (romMode()) proc.rom.tap (dir > 0 ? RomEngine::kValueUp : RomEngine::kValueDown);
    else panel.keyValue (dir);
}

void MFX90Editor::repeatStep()
{
    // held arrow keys repeat, faster and faster (ROM mode: the firmware repeats)
    if (romMode()) return;
    if (pressed != Key::ValueUp && pressed != Key::ValueDown && pressed != Key::MemUp && pressed != Key::MemDown) return;
    const auto now = juce::Time::getMillisecondCounter();
    const auto held = now - pressTime;
    if (held < 400) return;
    const juce::uint32 interval = held < 1500 ? 100 : 33;
    if (now - lastRepeat < interval) return;
    lastRepeat = now;
    const int times = held > 3000 ? 4 : 1;
    for (int i = 0; i < times; ++i) press (pressed);
}

void MFX90Editor::timerCallback()
{
    // fixed-size window also in hosts that ignore it (applied a few times,
    // because some hosts resize their window after showing it)
    ++ticks;
    if (ticks == 10 || ticks == 30 || ticks == 90)
        if (auto* peer = getPeer())
            fixHostWindowSize (peer->getNativeHandle(), getWidth(), getHeight());

    const bool on = powerOn();
    if (on && ! lastPower && ! romMode()) powerUpUntil = juce::Time::getMillisecondCounter() + 1000;
    lastPower = on;

    if (settings != nullptr && settings->isVisible() && ticks % 6 == 0) settings->refresh();
    const float peak = proc.meterLevel.exchange (0.0f);
    const float db = juce::Decibels::gainToDecibels (peak, -100.0f);
    meterDb = juce::jmax (db, meterDb - 133.0f / 30.0f);   // about 300 ms release over 40 dB
    repeatStep();

    // repaint only what changed (a full frame costs about 4 ms at 1x and 15 ms at 2x in software)
    const auto now = currentState();
    if (! shown.valid || now.on != shown.on || now.rom != shown.rom || now.powerUp != shown.powerUp)
        repaint();
    else
    {
        if (now.meter != shown.meter) repaintArea (meterSeg (0).getUnion (meterSeg (meterSegs - 1)));
        if (now.leds != shown.leds)
            for (const auto& r : { Layout::led_parameter, Layout::led_balance, Layout::led_utility,
                                   Layout::led_foot_trigger, Layout::led_bypass, romLedRect })
                repaintArea (r);
        if (now.digits != shown.digits) repaintArea (Layout::seg_display);
        if (now.lcd != shown.lcd) repaintArea (Layout::lcd_window);
        if (now.knob != shown.knob) repaintArea (Layout::knob_input);
    }
    shown = now;
}

void MFX90Editor::repaintArea (juce::Rectangle<float> r)
{
    repaint ((r * scale()).expanded (6.0f).getSmallestIntegerContainer());
}

MFX90Editor::Shown MFX90Editor::currentState() const
{
    Shown st;
    st.valid = true;
    st.on = powerOn();
    st.rom = romMode();
    st.powerUp = ! st.rom && juce::Time::getMillisecondCounter() < powerUpUntil;
    st.knob = param (gid::input);
    int lit = 0;
    for (int i = 0; i < meterSegs; ++i) if (meterDb >= meterDbs[i]) ++lit;
    st.meter = st.on ? lit : -2;
    int leds = 0;
    if (st.rom)
    {
        auto& rom = proc.rom;
        const bool run = rom.snapshotRunning();
        leds = run ? rom.leds() : 0;
        st.digits = run ? (rom.segTens() << 8 | rom.segUnits()) : -3;
        if (run) st.lcd = rom.lcdLine (0) + "|" + rom.lcdLine (1);
    }
    else
    {
        leds = (panel.parameterLed() ? 1 : 0) | (panel.balanceLed() ? 2 : 0) | (panel.utilityLed() ? 4 : 0)
             | (panel.footTriggerLed() ? 8 : 0) | (param (gid::bypass) > 0.5f ? 16 : 0);
        const bool blinkOff = panel.displayBlinking() && ((juce::Time::getMillisecondCounter() / 300) % 2) == 1;
        st.digits = blinkOff ? -1 : panel.displayNumber();
        const int cur = panel.titleCursor();
        st.lcd = panel.lcdLine (0) + "|" + panel.lcdLine (1) + "|" + juce::String (cur)
               + (cur >= 0 && (juce::Time::getMillisecondCounter() / 400) % 2 == 0 ? "c" : "");
    }
    if (st.on && st.rom && proc.rom.snapshotRunning() && ! proc.listeningToB()) leds |= 32;   // ROM LED
    st.leds = leds;
    return st;
}

void MFX90Editor::showSettings()
{
    settings->setBounds (getLocalBounds());
    settings->refresh();
    settings->setVisible (true);
    settings->toFront (false);
}

void MFX90Editor::memoryInitialize()
{
    juce::Component::SafePointer<MFX90Editor> safe (this);
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "MEMORY INITIALIZE",
        "Memories 31-90 and the UTILITY settings of ROM mode are replaced by the factory programs. "
        "The unit restarts.", "Initialize", "Cancel", this,
        juce::ModalCallbackFunction::create ([safe] (int ok)
        {
            if (ok != 0 && safe != nullptr) safe->proc.romMemoryInitialize();
        }));
}

void MFX90Editor::showAbout()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "About MFX90",
        "MFX90 " MFX90_VERSION_TEXT "\n"
        "Digital multi-effect, recreation of a classic 1985 rack unit.\n"
        "botfly7019 - open source project, built with JUCE\n\n"
        + proc.romStatus() + "\n"
        "ROM mode runs the original firmware from the user's own ROM file;\n"
        "the ROM is never copied into projects or files.\n"
        "With the ROM on, CONVERTERS (VINTAGE / HI-FI) apply to engine B of the A/B listening.\n\n"
        "User memories and UTILITY settings (built-in engine):\n"
        + juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
              .getChildFile ("MFX90").getChildFile ("userbank.xml").getFullPathName(), {}, this);
}

void MFX90Editor::chooseRomFile()
{
    auto start = proc.rememberedRomFile();
    if (start == juce::File()) start = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Load SPX90 ROM (32 KB EPROM dump)", start, "*.bin;*.BIN;*.rom;*.ROM;*");
    juce::Component::SafePointer<MFX90Editor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr) return;
        const auto f = fc.getResult();
        if (f == juce::File()) return;
        juce::String msg;
        const bool ok = safe->proc.loadRom (f, true, msg);
        if (! ok) safe->panel.showMessage (msg, 2500);
        if (ok && msg != "ROM V1.2 OK")
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "SPX90 ROM",
                "This ROM is not the tested version (V1.2 8706). It is used anyway; "
                "some functions may not work.\n\n" + safe->proc.romStatus());
    });
}

void MFX90Editor::chooseBankFile (bool save)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> (save ? "Export user memories" : "Import user memories",
                                                    dir.getChildFile ("MFX90_userbank.json"), "*.json");
    const int modeFlags = (save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                            : juce::FileBrowserComponent::openMode)
                      | juce::FileBrowserComponent::canSelectFiles;
    juce::Component::SafePointer<MFX90Editor> safe (this);
    chooser->launchAsync (modeFlags, [safe, save] (const juce::FileChooser& fc)
    {
        if (safe == nullptr) return;
        const auto f = fc.getResult();
        if (f == juce::File()) return;
        const bool ok = save ? safe->panel.exportJson (f.withFileExtension ("json")) : safe->panel.importJson (f);
        safe->panel.showMessage (ok ? (save ? "BANK EXPORTED" : "BANK IMPORTED") : "FILE ERROR", 2000);
    });
}
