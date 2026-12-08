// Sample Forge · MBStudio91 — il Push 2 come pannello completo (vedi Push2Surface.h e docs/push2.md)
#include "Push2Surface.h"
#include "PluginProcessor.h"
#include "push2/Push2Display.h"
#include "push2/Push2Protocol.h"
#include "../MBStudioUI/MBStudioLookAndFeel.h"
#include "MBStudioUIFonts.h"
#include <cmath>
#include <cstring>

namespace ui = mbstudio::ui;
using Page = Push2Surface::Page;

namespace
{
// ---- numeri dei controlli (Push2-map.json)
enum CC
{
    tapTempo = 3, metronome = 9, tempoEnc = 14, swingEnc = 15, lowerRow = 20, master = 28, stop = 29, setup = 30,
    layout = 31, convert = 35, scene = 36 /* 36..43, 1/4 ... 1/32t */, arrowLeft = 44, arrowRight = 45, arrowUp = 46, arrowDown = 47,
    selectBtn = 48, shiftBtn = 49, note = 50, session = 51, addDevice = 52, addTrack = 53, octaveDown = 54,
    octaveUp = 55, repeat = 56, accentBtn = 57, scale = 58, user = 59, mute = 60, solo = 61, pageLeft = 62,
    pageRight = 63, trackEnc = 71 /* 71..78 */, masterEnc = 79, play = 85, record = 86, newBtn = 87,
    duplicate = 88, automate = 89, fixedLength = 90, upperRow = 102, device = 110, browse = 111, mix = 112,
    clip = 113, quantize = 116, doubleLoop = 117, deleteBtn = 118, undoBtn = 119
};

// tavolozza di fabbrica (manuale Ableton, "Default Color Palettes")
constexpr int rgbOff = 0, rgbWhite = 122, rgbGrey = 123, rgbDark = 124, rgbBlue = 125, rgbGreen = 126, rgbRed = 127;
constexpr int whiteOff = 0, whiteDim = 16, whiteOn = 127;

bool isRgbButton (int cc)
{
    return cc == mute || cc == solo || cc == stop || cc == automate || cc == record || cc == play
        || (cc >= upperRow && cc < upperRow + 8) || (cc >= lowerRow && cc < lowerRow + 8) || (cc >= scene && cc < scene + 8);
}

// i 65 tasti del Push 2 (Push2-map.json)
const int allButtons[] = { 3, 9, 118, 119, 60, 61, 29, 35, 117, 116, 88, 87, 90, 89, 86, 85,
                           102, 103, 104, 105, 106, 107, 108, 109, 20, 21, 22, 23, 24, 25, 26, 27,
                           43, 42, 41, 40, 39, 38, 37, 36, 30, 59, 52, 53, 110, 112, 111, 113, 28,
                           46, 47, 44, 45, 56, 57, 58, 31, 50, 51, 55, 54, 62, 63, 49, 48 };

// 36 = 1/4 ... 43 = 1/32t -> valore del sequencer (1 = 1/16, 2 = 1/8, 4 = 1/4)
int scenePick (int cc)
{
    switch (cc) { case 36: case 37: return 4; case 38: case 39: return 2; default: return 1; }
}

const char* bankNames[5] = { "DRUMS", "VOCI", "LOOP", "ACCORDI", "BASSO" };
const char* modeNames[3] = { "ONE SHOT", "GATE", "LATCH" };

juce::String pct (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }
juce::String secs (float v) { return v < 1 ? juce::String (juce::roundToInt (v * 1000)) + " MS" : juce::String (v, 2) + " S"; }
juce::String u8 (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); }
juce::String onOff (bool b) { return b ? u8 ("S\xc3\x8c") : juce::String ("NO"); }
}

//==============================================================================
void Push2Surface::log (const juce::String& line)
{
    auto f = juce::FileLogger::getSystemLogFileFolder().getChildFile ("MBStudio91").getChildFile ("SampleForge-Push2.log");
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 200000) f.deleteFile();   // il registro resta piccolo
    f.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + line + "\n", false, false, "\n");
}

void Push2Surface::watchDisplay()
{
    if (display == nullptr) return;
    const int st = (int) display->getState();
    if (st == lastDisplayState) return;
    lastDisplayState = st;
    static const char* names[] = { "display: cerco il Push", "display: occupato da un altro programma", "display: collegato", "display: simulatore" };
    log (juce::String (names[juce::jlimit (0, 3, st)]) + (st == 1 ? " (" + display->getLastError() + ")" : juce::String()));
}

Push2Surface::Push2Surface (SampleForgeProcessor& p) : proc (p) { ledSent.fill (-1); }
Push2Surface::~Push2Surface() { detach(); }

void Push2Surface::attach (std::function<void (const juce::MidiMessage&)> send)
{
    sender = std::move (send);
    ledSent.fill (-1);
    selPad = juce::jlimit (0, 39, proc.uiBank.load() * 8 + selPad.load() % 8);
    if (sender)
    {
        // striscia: punto che torna al centro (pitch bend), come di serie
        const auto strip = push2::setTouchStripConfig (push2::stripPitchBend);
        sender (juce::MidiMessage::createSysExMessage (strip.data() + 1, (int) strip.size() - 2));
    }
    log ("Push collegato: modalita' User");
    lastDisplayState = -1;
    if (display == nullptr && juce::SystemStats::getEnvironmentVariable ("SF_NO_PUSH_DISPLAY", {}).isEmpty())
    {
        display = std::make_unique<Push2Display>();
        display->onLog = [] (const juce::String& s) { log (s); };
    }
    if (juce::SystemStats::getEnvironmentVariable ("SF_NO_PUSH_INTRO", {}).isEmpty()) startIntro();
    else updateLeds (true);
}

void Push2Surface::detach()
{
    if (sender && ! suspended.load())
    {
        // luci spente, tavolozza di prima, modalita' Live: il Push torna com'era
        for (int i = 0; i < 128; ++i) sender (juce::MidiMessage::noteOn (1, i, (juce::uint8) 0));
        for (int cc : allButtons) sender (juce::MidiMessage::controllerEvent (1, cc, 0));
        restorePalette();
        const auto live = push2::setMidiMode (push2::midiModeLive);
        sender (juce::MidiMessage::createSysExMessage (live.data() + 1, (int) live.size() - 2));
        juce::Thread::sleep (100);  // lascia uscire i messaggi prima di azzerare l'USB
        log ("uscita: luci spente, tavolozza di fabbrica, modalita' Live");
    }
    else if (display != nullptr) log ("uscita: nessuna porta MIDI, messaggi non mandati");
    sender = nullptr;
    if (display != nullptr) display->setResetOnClose (true);
    display.reset();   // libera il display e azzera l'USB: il Push riparte da solo
    ledSent.fill (-1);
    intro = false; suspended = false;
}

//==============================================================================
// Animazione d'avvio
void Push2Surface::startIntro()
{
    intro = true; introEnd = false; paletteSet = false; paletteGot = 0;
    introStart = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    if (! sender) return;
    for (int cc : allButtons) setLed (cc, true, 0, true);
    for (int i = 1; i <= 16; ++i)
    {
        // "Get LED Color Palette Entry" (0x04): la risposta torna con i valori di fabbrica da rimettere all'uscita
        const uint8_t get[] = { 0x00, 0x21, 0x1D, 0x01, 0x01, 0x04, (uint8_t) i };
        sender (juce::MidiMessage::createSysExMessage (get, (int) sizeof (get)));
    }
}

void Push2Surface::parseSysEx (const juce::MidiMessage& m)
{
    const auto* d = m.getSysExData();
    if (m.getSysExDataSize() < 15 || d[0] != 0x00 || d[1] != 0x21 || d[2] != 0x1D || d[5] != 0x04) return;
    const int idx = d[6];
    if (idx < 1 || idx > 16) return;
    auto v = [&] (int k) { return (uint8_t) ((d[k] & 0x7F) | ((d[k + 1] & 0x01) << 7)); };
    paletteBackup[(size_t) idx] = { v (7), v (9), v (11), v (13) };
    paletteGot.fetch_or (1u << idx);
}

void Push2Surface::setBluePalette()
{
    if (! sender) return;
    // 16 sfumature: blu notte -> blu MBStudio -> azzurro -> ghiaccio
    const juce::Colour stops[] = { juce::Colour (0, 8, 48), juce::Colour (0, 60, 200), juce::Colour (40, 140, 255),
                                   juce::Colour (110, 210, 255), juce::Colour (200, 245, 255) };
    for (int i = 1; i <= 16; ++i)
    {
        const float x = (i - 1) / 15.f * 4.f;
        const int k = juce::jmin (3, (int) x);
        const auto c = stops[k].interpolatedWith (stops[k + 1], x - (float) k);
        const auto e = push2::setPaletteEntry (i, c.getRed(), c.getGreen(), c.getBlue(), 0);
        sender (juce::MidiMessage::createSysExMessage (e.data() + 1, (int) e.size() - 2));
    }
    const auto re = push2::reapplyPalette();
    sender (juce::MidiMessage::createSysExMessage (re.data() + 1, (int) re.size() - 2));
    paletteSet = true;
}

void Push2Surface::restorePalette()
{
    if (! sender || ! paletteSet) return;
    const uint32_t got = paletteGot.load();
    for (int i = 1; i <= 16; ++i)
        if (got & (1u << i))
        {
            const auto& b = paletteBackup[(size_t) i];
            const auto e = push2::setPaletteEntry (i, b[0], b[1], b[2], b[3]);
            sender (juce::MidiMessage::createSysExMessage (e.data() + 1, (int) e.size() - 2));
        }
    const auto re = push2::reapplyPalette();
    sender (juce::MidiMessage::createSysExMessage (re.data() + 1, (int) re.size() - 2));
    paletteSet = false;
}

int Push2Surface::introPadShade (int note, double t)
{
    const int i = note - 36, row = i / 8, col = i % 8;
    const double dist = std::hypot (col - 3.5, row - 3.5);
    const double v = 0.5 + 0.5 * std::sin (t * 3.2 - dist * 1.1);
    return 1 + juce::jlimit (0, 15, (int) std::lround (v * 15.0));
}

void Push2Surface::tickIntro()
{
    const double t = juce::Time::getMillisecondCounterHiRes() / 1000.0 - introStart;
    if (introEnd.load())
    {
        intro = false;
        ledSent.fill (-1);
        updateLeds (true);
        frameCountdown = 0;
        flash ("PRONTO");
        return;
    }
    if (! paletteSet && (paletteGot.load() == 0x1FFFEu || t > 0.4)) setBluePalette();
    for (int n = 36; n < 100; ++n) setLed (n, false, paletteSet ? introPadShade (n, t) : rgbBlue, false);
    if (display != nullptr) display->setImage (renderIntro (t));
}

juce::Image Push2Surface::renderIntro (double t) const
{
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (juce::Colours::black);
    const float cx = push2::displayWidth * 0.5f, cy = push2::displayHeight * 0.45f;

    // esplosione di triangoli che zoomano uscendo dal display
    juce::Random rnd (91);
    const juce::Colour blues[] = { juce::Colours::white, ui::colours::ledBlue, juce::Colour (110, 210, 255), juce::Colour (0, 90, 230) };
    for (int i = 0; i < 70; ++i)
    {
        const float ang = rnd.nextFloat() * juce::MathConstants<float>::twoPi;
        const float speed = 260.f + rnd.nextFloat() * 520.f;
        const float spin = (rnd.nextFloat() - 0.5f) * 9.f;
        const float size0 = 3.f + rnd.nextFloat() * 6.f;
        const float delay = rnd.nextFloat() * 0.45f;
        const auto col = blues[i % 4];
        const float tau = (float) t - delay;
        if (tau < 0) continue;
        const float r = speed * tau * (0.6f + tau);           // accelera: sembra venire verso chi guarda
        const float size = size0 * (1.f + tau * 9.f);         // zoom
        const float x = cx + std::cos (ang) * r * 1.6f, y = cy + std::sin (ang) * r * 0.55f;
        if (x < -size * 2 || x > push2::displayWidth + size * 2 || y < -size * 2 || y > push2::displayHeight + size * 2) continue;
        juce::Path tri;
        tri.addTriangle (0, -size, size * 0.87f, size * 0.5f, -size * 0.87f, size * 0.5f);
        tri.applyTransform (juce::AffineTransform::rotation (ang + spin * tau).translated (x, y));
        g.setColour (col.withAlpha (juce::jlimit (0.f, 1.f, 1.2f - tau * 0.6f)));
        if (i % 3 == 0) g.strokePath (tri, juce::PathStrokeType (1.5f + tau * 2.f)); else g.fillPath (tri);
    }

    // il logo bianco entra rimpicciolendo fino alla sua misura e resta
    int size = 0;
    if (const char* data = MBStudioUIFonts::getNamedResource ("mbstudio91logo_png", size))
    {
        const auto logo = juce::ImageCache::getFromMemory (data, size);
        const float a = (float) juce::jlimit (0.0, 1.0, (t - 0.35) / 0.9);
        const float ease = 1.f - (1.f - a) * (1.f - a);
        const float w = 560.f * (1.35f - 0.35f * ease), h = w * (float) logo.getHeight() / (float) logo.getWidth();
        g.setOpacity (ease);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logo, juce::Rectangle<float> (cx - w * 0.5f, 66.f - h * 0.5f, w, h));
        g.setOpacity (1.f);
    }

    // poi l'invito, che lampeggia piano (fermo con "Riduci movimento")
    if (t > 1.8)
    {
        const bool still = ui::systemReducesMotion();
        const float blink = still ? 1.f : (float) (0.55 + 0.45 * std::sin ((t - 1.8) * 4.0));
        g.setColour (juce::Colours::white.withAlpha (juce::jlimit (0.f, 1.f, blink * (float) juce::jmin (1.0, (t - 1.8) / 0.4))));
        g.setFont (ui::Fonts::display (24.f));
        g.drawText ("PREMI UN PAD PER CONTINUARE", 0, 128, push2::displayWidth, 28, juce::Justification::centred, false);
    }
    return img;
}

//==============================================================================
void Push2Surface::handleMidi (const juce::MidiMessage& m)
{
    if (m.isSysEx()) { parseSysEx (m); return; }
    if (suspended.load())
    {
        if (m.isController() && m.getControllerNumber() == user) enqueue (m);
        return;
    }
    if (intro.load())
    {
        if (m.isNoteOn() && m.getNoteNumber() >= 36 && m.getNoteNumber() < 100) introEnd = true;   // il pad non suona
        return;
    }
    // pad dei 40 campioni: subito al processore, con la forza del colpo
    if (m.isNoteOnOrOff())
    {
        const int n = m.getNoteNumber();
        if (n >= 36 && n < 76)
        {
            const int pad = n - 36;
            if (m.isNoteOn())
            {
                selPad = pad;
                if (del.load()) { enqueue (m); return; }   // Delete + pad: cancella i passi del pad
                if (! select.load()) proc.padDown (pad, accent.load() ? 1.f : juce::jmax (0.05f, m.getFloatVelocity()));
            }
            else proc.padUp (pad);
            return;
        }
    }
    enqueue (m);
}

void Push2Surface::enqueue (const juce::MidiMessage& m)
{
    if (m.getRawDataSize() > 3 || m.isSysEx()) return;
    const juce::SpinLock::ScopedLockType sl (queueLock);
    const auto scope = fifo.write (1);
    auto put = [&] (int at) { auto& q = queue[(size_t) at]; q.fill (0); std::memcpy (q.data(), m.getRawData(), (size_t) m.getRawDataSize()); };
    if (scope.blockSize1 > 0) put (scope.startIndex1);
    else if (scope.blockSize2 > 0) put (scope.startIndex2);
}

void Push2Surface::processQueued()
{
    const auto scope = fifo.read (fifo.getNumReady());
    auto run = [&] (int start, int cnt)
    {
        for (int i = 0; i < cnt; ++i)
        {
            const auto& q = queue[(size_t) (start + i)];
            const int len = juce::MidiMessage::getMessageLengthFromFirstByte (q[0]);
            handleQueued (juce::MidiMessage (q.data(), juce::jlimit (1, 3, len)));
        }
    };
    run (scope.startIndex1, scope.blockSize1);
    run (scope.startIndex2, scope.blockSize2);
}

void Push2Surface::handleQueued (const juce::MidiMessage& m)
{
    if (m.isController())
    {
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        if (cc >= trackEnc && cc < trackEnc + 8) { onEncoder (cc - trackEnc, push2::encoderDelta (v)); return; }
        if (cc == tempoEnc)  { onEncoder (8, push2::encoderDelta (v)); return; }
        if (cc == swingEnc)  { onEncoder (9, push2::encoderDelta (v)); return; }
        if (cc == masterEnc) { onEncoder (10, push2::encoderDelta (v)); return; }
        onButton (cc, v > 0);
        return;
    }
    if (m.isNoteOnOrOff())
    {
        const int n = m.getNoteNumber();
        const bool down = m.isNoteOn();
        if (n >= 36 && n < 76) { if (down) { saveUndo(); proc.seq.steps[(size_t) (n - 36)] = 0; flash ("PASSI DEL PAD CANCELLATI"); } return; }
        if (n >= 76 && n < 92) { onStepPad (n, down); return; }
        if (n >= 92 && n < 100) { onRow (n - 92, down); return; }
        return;   // note 0..10 = tocco dei rotativi, 12 = tocco della striscia
    }
    if (m.isPitchWheel() && proc.hasSong())
    {
        // striscia: punto d'ascolto del brano, dal basso (inizio) all'alto (fine)
        proc.playOriginal (m.getPitchWheelValue() / 16383.0 * proc.getSongDuration());
    }
}

//==============================================================================
void Push2Surface::onStepPad (int note, bool down)
{
    if (! down) return;
    const int idx = note - 76;                 // riga 6 = passi 1-8, riga 7 = passi 9-16
    const int step = shownBar * sf::stepsPerBar + idx;
    if (step >= proc.seq.total()) return;
    const int pad = selPad.load();
    saveUndo();
    proc.seq.set (pad, step, ! proc.seq.get (pad, step));
}

void Push2Surface::selectBank (int bank)
{
    bank = juce::jlimit (0, 4, bank);
    proc.uiBank = bank;
    selPad = bank * 8 + selPad.load() % 8;
}

void Push2Surface::setPage (Page p) { page = p; encAcc.fill (0); }

void Push2Surface::flash (const juce::String& s)
{
    message = s;
    messageUntil = juce::Time::getMillisecondCounter() + 2000;
}

void Push2Surface::saveUndo()
{
    for (int i = 0; i < 40; ++i) undoSteps[(size_t) i] = proc.seq.steps[(size_t) i].load();
    undoBars = proc.seq.bars.load();
    hasUndo = true;
}

void Push2Surface::undo()
{
    if (! hasUndo) { flash ("NIENTE DA ANNULLARE"); return; }
    std::array<uint64_t, 40> redo {};
    for (int i = 0; i < 40; ++i) redo[(size_t) i] = proc.seq.steps[(size_t) i].load();
    const int redoBars = proc.seq.bars.load();
    for (int i = 0; i < 40; ++i) proc.seq.steps[(size_t) i] = undoSteps[(size_t) i];
    proc.seq.bars = undoBars;
    undoSteps = redo; undoBars = redoBars;   // premere di nuovo rifà
    flash ("ANNULLATO");
}

void Push2Surface::exportToDesktop()
{
    if (! proc.hasSong()) { flash ("NESSUN BRANO CARICATO"); return; }
    auto name = proc.getSongName().upToLastOccurrenceOf (".", false, false).retainCharacters (
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-");
    if (name.isEmpty()) name = "brano";
    auto f = juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                 .getNonexistentChildFile ("Sample Forge " + name.trim(), ".zip");
    proc.exportPack (f, { exportBits, export432, exportStems, exportLoop });
    flash ("ESPORTO SUL DESKTOP: " + f.getFileName());
}

//==============================================================================
juce::String Push2Surface::pageName (Page p)
{
    static const char* n[] = { "BANCO", "SEQUENZA", "MIX", "BRANO", "ESPORTA" };
    return (int) p >= 0 && p < Page::count ? n[(int) p] : "";
}

juce::String Push2Surface::rowLabel (Page p, int i)
{
    static const char* t[5][8] = {
        { "MODO", "CHOKE", "VALORI BASE", "OTTAVA -", "OTTAVA +", "MUTE BANCO", "SOLO BANCO", "PROVA PAD" },
        { "PLAY", "REC", "STOP", "METRONOMO", "MUTE BANCO", "CANC. PAD", "CANC. BANCO", "CANC. TUTTO" },
        { "MUTE 1", "MUTE 2", "MUTE 3", "MUTE 4", "MUTE 5", "SBLOCCA TUTTI", "METRONOMO", "SOLO BANCO" },
        { "ASCOLTA", "CARICA", "BRANO PROVA", "BPM /2", "BPM X2", "RIAFFETTA", "DALL'INIZIO", "FERMA" },
        { "16/24 BIT", "432 HZ", "STEM", "LOOP SEQ", "PREDEFINITE", "SOLO PAD", "COMPLETO", "ESPORTA" } };
    if (p >= Page::count || i < 0 || i > 7) return {};
    return juce::String::fromUTF8 (t[(int) p][i]);
}

juce::String Push2Surface::lowerLabel (int i)
{
    static const char* t[8] = { "1 DRUMS", "2 VOCI", "3 LOOP", "4 ACCORDI", "5 BASSO", "< BATTUTA", "BATTUTA >", "PANIC" };
    return i >= 0 && i < 8 ? juce::String (t[i]) : juce::String();
}

juce::String Push2Surface::upperLabel (int i)
{
    if (i >= 0 && i < (int) Page::count) return pageName ((Page) i);
    static const char* t[3] = { "ASCOLTA", "METRONOMO", "AIUTO" };
    return i >= 5 && i < 8 ? juce::String (t[i - 5]) : juce::String();
}

void Push2Surface::onLower (int i)
{
    if (i < 5)
    {
        if (del.load()) { saveUndo(); proc.seq.clearBank (i); flash ("SEQUENZA DEL BANCO " + juce::String (i + 1) + " CANCELLATA"); }
        else selectBank (i);
    }
    else if (i == 5) shownBar = juce::jmax (0, shownBar - 1);
    else if (i == 6) shownBar = juce::jmin (proc.seq.bars.load() - 1, shownBar + 1);
    else { proc.requestPanic(); flash ("PANIC"); }
}

void Push2Surface::toggleSolo (int bank)
{
    if (soloBank == bank)
    {
        for (int b = 0; b < 5; ++b) proc.seq.mute[(size_t) b] = muteBeforeSolo[(size_t) b];
        soloBank = -1;
    }
    else
    {
        if (soloBank < 0) for (int b = 0; b < 5; ++b) muteBeforeSolo[(size_t) b] = proc.seq.mute[(size_t) b].load();
        for (int b = 0; b < 5; ++b) proc.seq.mute[(size_t) b] = b != bank;
        soloBank = bank;
    }
}

void Push2Surface::toggleUser()
{
    if (! sender) return;
    if (! suspended.load())
    {
        // restituisce il Push ad Ableton Live: modalita' Live e display libero
        const auto live = push2::setMidiMode (push2::midiModeLive);
        sender (juce::MidiMessage::createSysExMessage (live.data() + 1, (int) live.size() - 2));
        display.reset();
        suspended = true;
        setLed (user, true, whiteDim, true);
    }
    else
    {
        const auto usr = push2::setMidiMode (push2::midiModeUser);
        sender (juce::MidiMessage::createSysExMessage (usr.data() + 1, (int) usr.size() - 2));
        suspended = false;
        if (juce::SystemStats::getEnvironmentVariable ("SF_NO_PUSH_DISPLAY", {}).isEmpty())
        {
            display = std::make_unique<Push2Display>();
            display->onLog = [] (const juce::String& s) { log (s); };
        }
        updateLeds (true);
        flash ("PUSH DI NUOVO A SAMPLE FORGE");
    }
}

void Push2Surface::onRow (int i, bool down)
{
    auto& s = proc.sampler.settings[(size_t) proc.uiBank.load()];
    const int bank = proc.uiBank.load();
    if (page == Page::banco && i == 7) { if (down) proc.padDown (selPad.load(), 1.f); else proc.padUp (selPad.load()); return; }
    if (! down) return;
    switch (page)
    {
        case Page::banco:
            if (i == 0) s.mode = (s.mode.load() + 1) % 3;
            else if (i == 1) s.choke = ! s.choke.load();
            else if (i == 2) { proc.sampler.applyDefaults (bank); flash ("BANCO " + juce::String (bank + 1) + ": VALORI DI BASE"); }
            else if (i == 3) s.pitch = juce::jlimit (-12.f, 12.f, s.pitch.load() - 12.f);
            else if (i == 4) s.pitch = juce::jlimit (-12.f, 12.f, s.pitch.load() + 12.f);
            else if (i == 5) proc.seq.mute[(size_t) bank] = ! proc.seq.mute[(size_t) bank].load();
            else if (i == 6) toggleSolo (bank);
            break;
        case Page::sequenza:
            if (i == 0) proc.seq.playing = ! proc.seq.playing.load();
            else if (i == 1) proc.seq.rec = ! proc.seq.rec.load();
            else if (i == 2) { proc.seq.playing = false; proc.seq.rec = false; }
            else if (i == 3) proc.seq.metro = ! proc.seq.metro.load();
            else if (i == 4) proc.seq.mute[(size_t) bank] = ! proc.seq.mute[(size_t) bank].load();
            else if (i == 5) { saveUndo(); proc.seq.steps[(size_t) selPad.load()] = 0; flash ("PASSI DEL PAD CANCELLATI"); }
            else if (i == 6) { saveUndo(); proc.seq.clearBank (bank); flash ("SEQUENZA DEL BANCO CANCELLATA"); }
            else if (shift) { saveUndo(); for (auto& st : proc.seq.steps) st = 0; flash ("SEQUENZA CANCELLATA (UNDO PER TORNARE)"); }
            else flash ("TIENI SHIFT PER CANCELLARE TUTTO");
            break;
        case Page::mix:
            if (i < 5) proc.seq.mute[(size_t) i] = ! proc.seq.mute[(size_t) i].load();
            else if (i == 5) { for (auto& m : proc.seq.mute) m = false; soloBank = -1; flash ("TUTTI I BANCHI SUONANO"); }
            else if (i == 6) proc.seq.metro = ! proc.seq.metro.load();
            else toggleSolo (bank);
            break;
        case Page::brano:
            if (i == 0) proc.playOriginal (proc.isPlayingOriginal() ? -1 : 0);
            else if (i == 1) { if (proc.onRequestLoad) proc.onRequestLoad(); else flash ("APRI LA FINESTRA DI SAMPLE FORGE PER CARICARE"); }
            else if (i == 2) proc.loadDemo();
            else if ((i == 3 || i == 4) && proc.getResult() != nullptr)
            {
                const double b = proc.getResult()->bpm * (i == 3 ? 0.5 : 2.0);
                if (b >= 40 && b <= 300) proc.reslice (std::round (b * 100) / 100); else flash ("BPM FUORI INTERVALLO (40-300)");
            }
            else if (i == 5 && proc.getResult() != nullptr)
            {
                const double b = newBpm > 0 ? newBpm : proc.getResult()->bpm;
                proc.reslice (b); flash ("RIAFFETTO A " + juce::String (b, 1) + " BPM");
            }
            else if (i == 6) proc.playOriginal (0);
            else if (i == 7) proc.playOriginal (-1);
            break;
        case Page::esporta:
            if (i == 0) exportBits = exportBits == 24 ? 16 : 24;
            else if (i == 1) export432 = ! export432;
            else if (i == 2) exportStems = ! exportStems;
            else if (i == 3) exportLoop = ! exportLoop;
            else if (i == 4) { exportBits = 24; export432 = false; exportStems = false; exportLoop = true; }
            else if (i == 5) { export432 = false; exportStems = false; exportLoop = false; }
            else if (i == 6) { exportBits = 24; export432 = true; exportStems = true; exportLoop = true; }
            else if (i == 7) exportToDesktop();
            break;
        case Page::count: break;
    }
}

void Push2Surface::onButton (int cc, bool down)
{
    if (cc == shiftBtn)  { shift = down; return; }
    if (cc == selectBtn) { select = down; return; }
    if (cc == deleteBtn)
    {
        del = down;
        if (down && shift) { saveUndo(); proc.seq.steps[(size_t) selPad.load()] = 0; flash ("PASSI DEL PAD CANCELLATI"); }
        return;
    }
    if (! down) return;

    const int bank = proc.uiBank.load();
    auto& s = proc.sampler.settings[(size_t) bank];

    if (cc == user) { toggleUser(); return; }
    if (cc >= upperRow && cc < upperRow + 8)
    {
        const int i = cc - upperRow;
        if (i < (int) Page::count) { setPage ((Page) i); help = false; }
        else if (i == 5) proc.playOriginal (proc.isPlayingOriginal() ? -1 : 0);
        else if (i == 6) proc.seq.metro = ! proc.seq.metro.load();
        else help = ! help;
        return;
    }
    if (cc >= lowerRow && cc < lowerRow + 8) { onLower (cc - lowerRow); return; }
    if (cc >= scene && cc < scene + 8)
    {
        // colonna delle quantizzazioni: il sequencer ha 1/16, 1/8 e 1/4. Terzine e 1/32 vanno al valore piu' vicino.
        const int q = scenePick (cc);
        proc.seq.quant = q;
        flash ("QUANTIZZAZIONE 1/" + juce::String (16 / q) + (cc == 40 || cc == 38 || cc == 36 ? "" : " (LA PIU' VICINA)"));
        return;
    }

    switch (cc)
    {
        case play:        proc.seq.playing = ! proc.seq.playing.load(); break;
        case record:      proc.seq.rec = ! proc.seq.rec.load(); if (proc.seq.rec.load()) proc.seq.playing = true; break;
        case stop:        proc.seq.playing = false; proc.seq.rec = false; proc.playOriginal (-1); break;
        case metronome:   proc.seq.metro = ! proc.seq.metro.load(); break;
        case tapTempo:
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (! taps.empty() && now - taps.back() > 2000) taps.clear();
            taps.push_back (now);
            if (taps.size() > 5) taps.erase (taps.begin());
            if (taps.size() >= 2)
            {
                const double bpm = 60000.0 * (double) (taps.size() - 1) / (taps.back() - taps.front());
                proc.seq.bpm = (float) juce::jlimit (40.0, 300.0, std::round (bpm * 10) / 10);
            }
            break;
        }
        case undoBtn:     undo(); break;
        case mute:        proc.seq.mute[(size_t) bank] = ! proc.seq.mute[(size_t) bank].load(); break;
        case solo:        toggleSolo (bank); break;
        case arrowUp:          selectBank (bank + 1); break;
        case arrowDown:        selectBank (bank - 1); break;
        case arrowLeft:        shownBar = juce::jmax (0, shownBar - 1); break;
        case arrowRight:       shownBar = juce::jmin (proc.seq.bars.load() - 1, shownBar + 1); break;
        case pageLeft:    setPage ((Page) (((int) page + (int) Page::count - 1) % (int) Page::count)); break;
        case pageRight:   setPage ((Page) (((int) page + 1) % (int) Page::count)); break;
        case octaveUp:    s.pitch = juce::jlimit (-12.f, 12.f, s.pitch.load() + 12.f); break;
        case octaveDown:  s.pitch = juce::jlimit (-12.f, 12.f, s.pitch.load() - 12.f); break;
        case accentBtn:   accent = ! accent.load(); flash (accent.load() ? "ACCENT: PAD SEMPRE AL MASSIMO" : "ACCENT SPENTO: PAD SENSIBILI AL COLPO"); break;
        case doubleLoop:
        {
            const int b = proc.seq.bars.load();
            if (b >= sf::maxBars) { flash (u8 ("GI\xc3\x80 4 BATTUTE")); break; }
            saveUndo();
            for (int p = 0; p < 40; ++p)
            {
                const uint64_t mask = b * sf::stepsPerBar >= 64 ? ~0ull : ((uint64_t) 1 << (b * sf::stepsPerBar)) - 1;
                const uint64_t v = proc.seq.steps[(size_t) p].load() & mask;
                proc.seq.steps[(size_t) p] = v | (v << (b * sf::stepsPerBar));
            }
            proc.seq.bars = juce::jmin (sf::maxBars, b * 2);
            flash ("SEQUENZA RADDOPPIATA: " + juce::String (proc.seq.bars.load()) + " BATTUTE");
            break;
        }
        case fixedLength:
        {
            const int b = proc.seq.bars.load();
            proc.seq.bars = b >= 4 ? 1 : b * 2;
            shownBar = juce::jmin (shownBar, proc.seq.bars.load() - 1);
            flash (juce::String (proc.seq.bars.load()) + (proc.seq.bars.load() == 1 ? " BATTUTA" : " BATTUTE"));
            break;
        }
        case quantize:
        {
            const int q = proc.seq.quant.load();
            proc.seq.quant = q == 1 ? 2 : q == 2 ? 4 : 1;
            flash ("QUANTIZZAZIONE 1/" + juce::String (16 / proc.seq.quant.load()));
            break;
        }
        case duplicate:
        {
            // copia la battuta mostrata del banco in tutte le altre battute
            saveUndo();
            for (int p = bank * 8; p < bank * 8 + 8; ++p)
            {
                const uint64_t bar = (proc.seq.steps[(size_t) p].load() >> (shownBar * sf::stepsPerBar)) & 0xFFFFull;
                uint64_t v = 0;
                for (int k = 0; k < proc.seq.bars.load(); ++k) v |= bar << (k * sf::stepsPerBar);
                proc.seq.steps[(size_t) p] = v;
            }
            flash ("BATTUTA " + juce::String (shownBar + 1) + " COPIATA NEL BANCO");
            break;
        }
        case newBtn:      saveUndo(); proc.seq.clearBank (bank); flash ("NUOVA SEQUENZA NEL BANCO " + juce::String (bank + 1)); break;
        case automate:    proc.requestPanic(); flash ("TUTTI I PAD FERMATI"); break;
        case convert:     setPage (Page::brano); onRow (5, true); break;  // riaffetta al BPM scelto
        case browse:
        case addTrack:    setPage (Page::brano); onRow (1, true); break;  // carica un brano
        case addDevice:   proc.loadDemo(); break;
        case device:
        case note:        setPage (Page::banco); break;
        case clip:
        case session:     setPage (Page::sequenza); break;
        case mix:         setPage (Page::mix); break;
        case master:      setPage (Page::brano); break;
        case setup:       setPage (Page::esporta); break;
        case layout:      selectBank ((bank + 1) % 5); break;
        case repeat:      proc.seq.playing = true; proc.seq.rec = false; break;   // riparte dall'inizio
        case scale:       flash (proc.getResult() != nullptr ? u8 ("TONALIT\xc3\x80: ") + juce::String (juce::CharPointer_UTF8 (proc.getResult()->key.it.c_str())) : juce::String ("NESSUN BRANO")); break;
        default: break;
    }
}

void Push2Surface::onEncoder (int index, int delta)
{
    if (delta == 0) return;
    auto& seq = proc.seq;
    const int bank = proc.uiBank.load();
    auto& s = proc.sampler.settings[(size_t) bank];
    const float f = shift ? 0.25f : 1.f;   // con Shift i rotativi vanno piano

    // valori a scatti: servono piu' tacche per cambiare
    auto stepped = [&] (int slot, int need) -> int
    {
        encAcc[(size_t) slot] += delta;
        const int k = encAcc[(size_t) slot] / need;
        encAcc[(size_t) slot] -= k * need;
        return k;
    };

    if (index == 8)  { seq.bpm = juce::jlimit (40.f, 300.f, seq.bpm.load() + delta * 0.5f * f); return; }
    if (index == 9)  { seq.swing = juce::jlimit (0.f, 100.f, seq.swing.load() + delta * f); return; }
    if (index == 10) { proc.masterGain = juce::jlimit (0.f, 1.5f, proc.masterGain.load() + delta * 0.01f * f); return; }

    switch (page)
    {
        case Page::banco:
            switch (index)
            {
                case 0: s.vol = juce::jlimit (0.f, 1.5f, s.vol.load() + delta * 0.01f * f); break;
                case 1: if (const int k = stepped (index, 4)) s.pitch = juce::jlimit (-12.f, 12.f, s.pitch.load() + (float) k); break;
                case 2: s.attack = juce::jlimit (0.f, 1.f, s.attack.load() + delta * 0.005f * f); break;
                case 3: s.decay = juce::jlimit (0.01f, 2.f, s.decay.load() + delta * 0.01f * f); break;
                case 4: s.sustain = juce::jlimit (0.f, 1.f, s.sustain.load() + delta * 0.01f * f); break;
                case 5: s.release = juce::jlimit (0.005f, 2.f, s.release.load() + delta * 0.005f * f); break;
                case 6: if (const int k = stepped (index, 6)) s.mode = ((s.mode.load() + k) % 3 + 3) % 3; break;
                case 7: if (const int k = stepped (index, 6)) s.choke = k > 0; break;
                default: break;
            }
            break;
        case Page::sequenza:
            switch (index)
            {
                case 0: seq.bpm = juce::jlimit (40.f, 300.f, seq.bpm.load() + delta * 0.5f * f); break;
                case 1: seq.swing = juce::jlimit (0.f, 100.f, seq.swing.load() + delta * f); break;
                case 2: if (const int k = stepped (index, 6)) { const int b = seq.bars.load(); seq.bars = k > 0 ? juce::jmin (4, b * 2) : juce::jmax (1, b / 2); shownBar = juce::jmin (shownBar, seq.bars.load() - 1); } break;
                case 3: if (const int k = stepped (index, 6)) { const int q = seq.quant.load(); seq.quant = k > 0 ? juce::jmin (4, q * 2) : juce::jmax (1, q / 2); } break;
                case 4: if (const int k = stepped (index, 6)) seq.metro = k > 0; break;
                case 5: if (const int k = stepped (index, 4)) shownBar = juce::jlimit (0, seq.bars.load() - 1, shownBar + k); break;
                case 6: if (const int k = stepped (index, 4)) selPad = bank * 8 + juce::jlimit (0, 7, selPad.load() % 8 + k); break;
                default: break;
            }
            break;
        case Page::mix:
            if (index < 5)
            {
                auto& b = proc.sampler.settings[(size_t) index];
                b.vol = juce::jlimit (0.f, 1.5f, b.vol.load() + delta * 0.01f * f);
            }
            else if (index == 7) proc.masterGain = juce::jlimit (0.f, 1.5f, proc.masterGain.load() + delta * 0.01f * f);
            break;
        case Page::brano:
            if (index == 0 && proc.hasSong())
            {
                const double d = proc.getSongDuration();
                const double from = proc.isPlayingOriginal() ? proc.originalPositionSeconds() : 0.0;
                proc.playOriginal (juce::jlimit (0.0, d - 0.1, from + delta * 0.5 * f));
            }
            else if (index == 1 && proc.getResult() != nullptr)
            {
                if (newBpm <= 0) newBpm = proc.getResult()->bpm;
                newBpm = juce::jlimit (40.0, 300.0, std::round ((newBpm + delta * 0.1 * f) * 10) / 10);
            }
            break;
        case Page::esporta:
            if (const int k = stepped (index, 6))
            {
                if (index == 0) exportBits = k > 0 ? 24 : 16;
                else if (index == 1) export432 = k > 0;
                else if (index == 2) exportStems = k > 0;
                else if (index == 3) exportLoop = k > 0;
            }
            break;
        case Page::count: break;
    }
}

//==============================================================================
std::array<Push2Surface::Cell, 8> Push2Surface::cells() const
{
    std::array<Cell, 8> c;
    const int bank = proc.uiBank.load();
    const auto& s = proc.sampler.settings[(size_t) bank];
    const auto& seq = proc.seq;
    switch (page)
    {
        case Page::banco:
        {
            const float p = s.pitch.load();
            c = { { { "VOLUME", pct (s.vol.load()) }, { "INTONAZ.", (p > 0 ? "+" : "") + juce::String ((int) p) + " ST" },
                    { "ATTACCO", secs (s.attack.load()) }, { "DECAY", secs (s.decay.load()) }, { "SUSTAIN", pct (s.sustain.load()) },
                    { "RILASCIO", secs (s.release.load()) }, { "MODO", modeNames[juce::jlimit (0, 2, s.mode.load())] },
                    { "CHOKE", onOff (s.choke.load()) } } };
            break;
        }
        case Page::sequenza:
            c = { { { "BPM", juce::String (seq.bpm.load(), 1) }, { "SWING", juce::String (juce::roundToInt (seq.swing.load())) + "%" },
                    { "BATTUTE", juce::String (seq.bars.load()) }, { "QUANTIZZ.", "1/" + juce::String (16 / juce::jmax (1, seq.quant.load())) },
                    { "METRONOMO", onOff (seq.metro.load()) }, { "BATTUTA", juce::String (shownBar + 1) + " DI " + juce::String (seq.bars.load()) },
                    { "PAD PASSI", juce::String (bankNames[bank]) + " " + juce::String (selPad.load() % 8 + 1) }, { "", "" } } };
            break;
        case Page::mix:
            for (int b = 0; b < 5; ++b)
                c[(size_t) b] = { bankNames[b], seq.mute[(size_t) b].load() ? "MUTO" : pct (proc.sampler.settings[(size_t) b].vol.load()) };
            c[7] = { "GENERALE", pct (proc.masterGain.load()) };
            break;
        case Page::brano:
        {
            const auto r = proc.getResult();
            const double pos = proc.isPlayingOriginal() ? proc.originalPositionSeconds() : 0.0;
            auto mmss = [] (double t) { const int x = (int) t; return juce::String (x / 60) + ":" + juce::String (x % 60).paddedLeft ('0', 2); };
            c[0] = { "ASCOLTO", proc.hasSong() ? mmss (pos) + " / " + mmss (proc.getSongDuration()) : "--" };
            c[1] = { "NUOVO BPM", r != nullptr ? juce::String (newBpm > 0 ? newBpm : r->bpm, 1) : "--" };
            c[2] = { "BPM BRANO", r != nullptr ? juce::String (r->bpm, 1) : "--" };
            c[3] = { u8 ("TONALIT\xc3\x80"), r != nullptr ? juce::String (juce::CharPointer_UTF8 (r->key.it.c_str())) : juce::String ("--") };
            c[4] = { "BATTUTE", r != nullptr ? juce::String (r->nBars) : "--" };
            break;
        }
        case Page::esporta:
            c[0] = { "BIT", juce::String (exportBits) };
            c[1] = { "COPIA 432", onOff (export432) };
            c[2] = { "STEM", onOff (exportStems) };
            c[3] = { "LOOP SEQ", onOff (exportLoop) };
            c[7] = { "DOVE", "DESKTOP" };
            break;
        case Page::count: break;
    }
    return c;
}

// Colore di un comando della riga 8 nella pagina (indice della tavolozza del Push)
int Push2Surface::rowColour (int i) const
{
    const int bank = proc.uiBank.load();
    const auto& s = proc.sampler.settings[(size_t) bank];
    const auto& q = proc.seq;
    switch (page)
    {
        case Page::banco:
            if (i == 1 && s.choke.load()) return rgbBlue;
            if (i == 5 && q.mute[(size_t) bank].load()) return rgbBlue;
            if (i == 6 && soloBank == bank) return rgbBlue;
            if (i == 7) return rgbGreen;
            return rgbGrey;
        case Page::sequenza:
            if (i == 0) return q.playing.load() ? rgbGreen : rgbGrey;
            if (i == 1) return q.rec.load() ? rgbRed : rgbGrey;
            if (i == 3 && q.metro.load()) return rgbBlue;
            if (i == 4 && q.mute[(size_t) bank].load()) return rgbBlue;
            if (i == 7) return rgbRed;
            return rgbGrey;
        case Page::mix:
            if (i < 5) return q.mute[(size_t) i].load() ? rgbBlue : rgbGrey;
            if (i == 6 && q.metro.load()) return rgbBlue;
            if (i == 7 && soloBank == bank) return rgbBlue;
            return rgbGrey;
        case Page::brano:
            if (i == 0 && proc.isPlayingOriginal()) return rgbGreen;
            return rgbGrey;
        case Page::esporta:
            if (i == 1 && export432) return rgbBlue;
            if (i == 2 && exportStems) return rgbBlue;
            if (i == 3 && exportLoop) return rgbBlue;
            if (i == 7) return rgbGreen;
            return rgbGrey;
        case Page::count: break;
    }
    return rgbGrey;
}

juce::Image Push2Surface::render() const
{
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (ui::colours::recess);
    const int colW = push2::displayWidth / 8;
    const int bank = proc.uiBank.load();
    auto chip = [&] (juce::Rectangle<int> r, const juce::String& t, bool lit, float fh, juce::Colour litCol)
    {
        if (lit) { g.setColour (litCol); g.fillRect (r); g.setColour (ui::colours::chipText); }
        else { g.setColour (ui::colours::recessEdge); g.drawRect (r); g.setColour (ui::colours::print); }
        g.setFont (ui::Fonts::bold (fh));
        g.drawFittedText (ui::upper (t), r.reduced (3, 0), juce::Justification::centred, 1, 0.7f);
    };
    auto palette = [] (int idx)
    {
        switch (idx)
        {
            case rgbBlue:  return ui::colours::ledBlue;
            case rgbGreen: return ui::colours::ledGreen;
            case rgbRed:   return ui::colours::ledRed;
            default:       return ui::colours::chip;
        }
    };

    // fila in alto: i tasti 102-109 (5 pagine, ASCOLTA, METRONOMO, AIUTO)
    for (int i = 0; i < 8; ++i)
    {
        const juce::Rectangle<int> r (i * colW + 4, 2, colW - 8, 18);
        bool lit = i < (int) Page::count ? (i == (int) page && ! help) : i == 5 ? proc.isPlayingOriginal() : i == 6 ? proc.seq.metro.load() : help;
        chip (r, upperLabel (i), lit, 14.f, i == 5 ? ui::colours::ledGreen : i == 6 ? ui::colours::ledBlue : ui::colours::chip);
    }

    // intestazione: brano (o ultimo messaggio) a sinistra, tempo, tonalita', banco e pad a destra
    {
        const auto r = proc.getResult();
        const auto st = proc.getStatus();
        juce::String left = proc.hasSong() ? proc.getSongName() : juce::String ("NESSUN BRANO: PREMI BROWSE PER CARICARE");
        if (st.busy) left = st.message + (st.progress >= 0 ? "  " + juce::String (juce::roundToInt (st.progress * 100)) + "%" : juce::String());
        if (message.isNotEmpty() && juce::Time::getMillisecondCounter() < messageUntil) left = message;
        g.setColour (ui::colours::print);
        g.setFont (ui::Fonts::display (24.f));
        g.drawText (ui::upper (left), 10, 22, 520, 26, juce::Justification::centredLeft, true);

        juce::String right;
        right << juce::String (proc.seq.bpm.load(), 1) << " BPM";
        if (r != nullptr && ! r->key.it.empty()) right << "   " << juce::String (juce::CharPointer_UTF8 (r->key.it.c_str()));
        right << "   " << bankNames[bank];
        const int sp = selPad.load();
        if (r != nullptr)
            if (const auto& pd = r->banks[(size_t) (sp / 8)].pads[(size_t) (sp % 8)]) right << "   PAD " << (sp % 8 + 1) << ": " << juce::String (pd->label);
        g.setFont (ui::Fonts::label (17.f));
        g.drawText (ui::upper (right), 530, 22, 420, 26, juce::Justification::centredRight, true);

        auto led = [&] (int x, juce::Colour c, bool on, const char* t)
        {
            g.setColour (on ? c : ui::colours::ledOff);
            g.fillEllipse ((float) x, 52.f, 8.f, 8.f);
            g.setColour (on ? ui::colours::print : ui::colours::printDim);
            g.setFont (ui::Fonts::label (13.f));
            g.drawText (t, x + 12, 47, 70, 18, juce::Justification::centredLeft, false);
        };
        led (10, ui::colours::ledGreen, proc.seq.playing.load(), "PLAY");
        led (80, ui::colours::ledRed, proc.seq.rec.load(), "REC");
        led (140, ui::colours::ledAmber, proc.seq.metro.load(), "METRO");
        led (220, ui::colours::ledBlue, accent.load(), "ACCENT");
        led (310, ui::colours::ledBlue, shift, "SHIFT");
        g.setColour (ui::colours::printDim);
        g.setFont (ui::Fonts::label (13.f));
        g.drawText ("BATTUTA " + juce::String (shownBar + 1) + "/" + juce::String (proc.seq.bars.load()), 440, 47, 110, 18, juce::Justification::centredRight, false);

        const int cur = proc.seqEngine.stepUi.load();
        for (int k = 0; k < 16; ++k)
        {
            const int step = shownBar * 16 + k;
            const bool on = proc.seq.get (sp, step), here = cur == step && proc.seq.playing.load();
            g.setColour (here ? ui::colours::ledGreen : on ? ui::colours::ledBlue : ui::colours::ledOff);
            g.fillRect (566 + k * 24, 51, 20, 10);
        }
    }

    g.setColour (ui::colours::recessEdge);
    g.drawHorizontalLine (66, 8.f, (float) push2::displayWidth - 8.f);

    if (help)
    {
        static const char* lines[] = {
            "PAD RIGHE 1-5: I 40 CAMPIONI   RIGHE 6-7: I 16 PASSI DEL PAD SCELTO   RIGA 8: COMANDI DELLA PAGINA",
            "TASTI SOPRA I PAD: BANCHI 1-5, BATTUTA, PANIC   SELECT + PAD: SCEGLIE SENZA SUONARE",
            "DELETE + PAD O BANCO: CANCELLA I PASSI   SHIFT + ROTATIVO: PIANO   USER: PUSH A LIVE E RITORNO" };
        g.setColour (ui::colours::print);
        g.setFont (ui::Fonts::label (14.f));
        for (int k = 0; k < 3; ++k) g.drawFittedText (lines[k], 12, 69 + k * 14, 936, 14, juce::Justification::centredLeft, 1, 0.8f);
    }
    else
    {
        // otto colonne: i valori dei rotativi
        const auto c = cells();
        for (int i = 0; i < 8; ++i)
        {
            if (c[(size_t) i].name.isEmpty()) continue;
            const int x = i * colW;
            g.setColour (ui::colours::printDim);
            g.setFont (ui::Fonts::label (13.f));
            g.drawText (ui::upper (c[(size_t) i].name), x + 6, 68, colW - 12, 14, juce::Justification::centred, true);
            g.setColour (ui::colours::print);
            g.setFont (ui::Fonts::display (24.f));
            g.drawFittedText (ui::upper (c[(size_t) i].value), x + 4, 82, colW - 8, 24, juce::Justification::centred, 1, 0.6f);
        }
    }

    // riga 8 dei pad: i comandi della pagina, con un quadratino del colore del pad
    g.setColour (ui::colours::printDim);
    for (int i = 0; i < 8; ++i)
    {
        const juce::Rectangle<int> r (i * colW + 4, 112, colW - 8, 20);
        const int col = rowColour (i);
        g.setColour (ui::colours::recessEdge);
        g.drawRect (r);
        g.setColour (col == rgbGrey ? ui::colours::printDim : palette (col));
        g.fillRect (r.getX() + 5, r.getCentreY() - 3, 7, 7);
        g.setColour (ui::colours::print);
        g.setFont (ui::Fonts::bold (13.f));
        g.drawFittedText (ui::upper (rowLabel (page, i)), r.withTrimmedLeft (14).reduced (2, 0), juce::Justification::centred, 1, 0.7f);
    }

    // fila in basso: i tasti sopra la griglia (banchi, battuta, PANIC)
    for (int i = 0; i < 8; ++i)
    {
        const juce::Rectangle<int> r (i * colW + 4, 138, colW - 8, 20);
        chip (r, lowerLabel (i), i < 5 && i == bank, 14.f, ui::colours::ledBlue);
    }
    return img;
}

//==============================================================================
void Push2Surface::setLed (int number, bool isCC, int value, bool force)
{
    const int slot = isCC ? 128 + number : number;
    if (! force && ledSent[(size_t) slot] == value) return;
    ledSent[(size_t) slot] = value;
    if (sender) sender (isCC ? juce::MidiMessage::controllerEvent (1, number, value)
                             : juce::MidiMessage::noteOn (1, number, (juce::uint8) value));
}

void Push2Surface::updateLeds (bool force)
{
    if (! sender || suspended.load()) return;
    const int bank = proc.uiBank.load();
    const auto r = proc.getResult();
    auto rgbBtn = [&] (int cc, int colour) { setLed (cc, true, colour, force); };
    auto whiteBtn = [&] (int cc, bool on) { setLed (cc, true, on ? whiteOn : whiteDim, force); };

    // sopra il display: pagine, ASCOLTA, METRONOMO, AIUTO
    for (int i = 0; i < 8; ++i)
    {
        int col = rgbDark;
        if (i < (int) Page::count) col = i == (int) page && ! help ? rgbWhite : rgbDark;
        else if (i == 5) col = proc.isPlayingOriginal() ? rgbGreen : rgbDark;
        else if (i == 6) col = proc.seq.metro.load() ? rgbBlue : rgbDark;
        else col = help ? rgbWhite : rgbDark;
        rgbBtn (upperRow + i, col);
    }
    // sopra la griglia: banchi (blu quello mostrato, grigio quelli con campioni), battuta, PANIC
    for (int i = 0; i < 5; ++i)
    {
        bool has = false;
        if (r != nullptr) for (auto& pd : r->banks[(size_t) i].pads) if (pd) has = true;
        rgbBtn (lowerRow + i, i == bank ? rgbBlue : has ? rgbGrey : rgbDark);
    }
    rgbBtn (lowerRow + 5, shownBar > 0 ? rgbGrey : rgbDark);
    rgbBtn (lowerRow + 6, shownBar < proc.seq.bars.load() - 1 ? rgbGrey : rgbDark);
    rgbBtn (lowerRow + 7, rgbRed);

    // colonna delle quantizzazioni: tutte accese, blu quella in uso
    const int q = proc.seq.quant.load();
    for (int k = 0; k < 8; ++k)
    {
        const int cc = scene + k;
        const bool exact = (cc == 40 && q == 1) || (cc == 38 && q == 2) || (cc == 36 && q == 4);
        rgbBtn (cc, exact ? rgbBlue : rgbDark);
    }
    rgbBtn (play, proc.seq.playing.load() ? rgbGreen : rgbGrey);
    rgbBtn (record, proc.seq.rec.load() ? rgbRed : rgbGrey);
    rgbBtn (stop, rgbGrey);
    rgbBtn (automate, rgbGrey);
    rgbBtn (mute, proc.seq.mute[(size_t) bank].load() ? rgbBlue : rgbGrey);
    rgbBtn (solo, soloBank == bank ? rgbBlue : rgbGrey);

    // tasti bianchi: tutti accesi piano, pieni quando attivi
    whiteBtn (metronome, proc.seq.metro.load());
    whiteBtn (accentBtn, accent.load());
    whiteBtn (shiftBtn, shift);
    whiteBtn (selectBtn, select.load());
    whiteBtn (deleteBtn, del.load());
    whiteBtn (undoBtn, hasUndo);
    whiteBtn (user, true);
    whiteBtn (device, page == Page::banco && ! help);
    whiteBtn (note, page == Page::banco && ! help);
    whiteBtn (clip, page == Page::sequenza && ! help);
    whiteBtn (session, page == Page::sequenza && ! help);
    whiteBtn (mix, page == Page::mix && ! help);
    whiteBtn (master, page == Page::brano && ! help);
    whiteBtn (setup, page == Page::esporta && ! help);
    for (int cc : { (int) tapTempo, (int) arrowUp, (int) arrowDown, (int) arrowLeft, (int) arrowRight, (int) pageLeft, (int) pageRight,
                    (int) octaveUp, (int) octaveDown, (int) doubleLoop, (int) quantize, (int) duplicate, (int) newBtn,
                    (int) fixedLength, (int) convert, (int) browse, (int) addTrack, (int) addDevice, (int) layout,
                    (int) repeat, (int) scale })
        whiteBtn (cc, false);

    // righe 6-7 dei pad: i 16 passi della battuta mostrata per il pad scelto
    const int sp = selPad.load(), cur = proc.seqEngine.stepUi.load();
    for (int k = 0; k < 16; ++k)
    {
        const int step = shownBar * 16 + k;
        int col = rgbOff;
        if (step < proc.seq.total()) col = proc.seq.get (sp, step) ? rgbBlue : rgbDark;
        if (step == cur && proc.seq.playing.load()) col = rgbGreen;
        setLed (76 + k, false, col, force);
    }
    // riga 8: i comandi della pagina
    for (int i = 0; i < 8; ++i) setLed (92 + i, false, rowColour (i), force);
}

void Push2Surface::tick()
{
    processQueued();
    if (! sender) return;
    watchDisplay();
    if (intro.load()) { tickIntro(); return; }
    const bool force = --refreshCountdown <= 0;
    if (force) refreshCountdown = 125;   // ogni 5 s rimanda tutto
    updateLeds (force);
    if (display != nullptr && --frameCountdown <= 0)
    {
        frameCountdown = 2;              // circa 12 immagini al secondo
        display->setImage (render());
    }
}
