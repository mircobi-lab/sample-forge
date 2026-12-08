// Sample Forge · MBStudio91 — il Push 2 come pannello completo (vedi Push2Surface.h e docs/push2.md)
#include "Push2Surface.h"
#include "PluginProcessor.h"
#include "push2/Push2Display.h"
#include "push2/Push2Protocol.h"
#include "../MBStudioUI/MBStudioLookAndFeel.h"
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

const char* bankNames[5] = { "DRUMS", "VOCI", "LOOP", "ACCORDI", "BASSO" };
const char* modeNames[3] = { "ONE SHOT", "GATE", "LATCH" };

juce::String pct (float v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }
juce::String secs (float v) { return v < 1 ? juce::String (juce::roundToInt (v * 1000)) + " MS" : juce::String (v, 2) + " S"; }
juce::String u8 (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); }
juce::String onOff (bool b) { return b ? u8 ("S\xc3\x8c") : juce::String ("NO"); }
}

//==============================================================================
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
    if (display == nullptr && juce::SystemStats::getEnvironmentVariable ("SF_NO_PUSH_DISPLAY", {}).isEmpty())
        display = std::make_unique<Push2Display>();
    updateLeds (true);
}

void Push2Surface::detach()
{
    if (sender)
    {
        for (int i = 0; i < 256; ++i)
            if (ledSent[(size_t) i] > 0)
                sender (i < 128 ? juce::MidiMessage::noteOn (1, i, (juce::uint8) 0)
                                : juce::MidiMessage::controllerEvent (1, i - 128, 0));
    }
    sender = nullptr;
    display.reset();   // il distruttore manda un frame nero e libera l'USB
    ledSent.fill (-1);
}

//==============================================================================
void Push2Surface::handleMidi (const juce::MidiMessage& m)
{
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
        if (n >= 92 && n < 97) { if (down) { if (del.load()) { saveUndo(); proc.seq.clearBank (n - 92); flash ("CANCELLATO BANCO " + juce::String (n - 91)); } else selectBank (n - 92); } return; }
        if (n == 98 && down) { shownBar = juce::jmax (0, shownBar - 1); return; }
        if (n == 99 && down) { shownBar = juce::jmin (proc.seq.bars.load() - 1, shownBar + 1); return; }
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

juce::String Push2Surface::lowerLabel (Page p, int i)
{
    static const char* t[5][8] = {
        { "BANCO 1", "BANCO 2", "BANCO 3", "BANCO 4", "BANCO 5", "MODO", "CHOKE", "VALORI BASE" },
        { "PLAY", "REC", "STOP", "METRONOMO", "MUTE BANCO", "CANC. PAD", "CANC. BANCO", "CANC. TUTTO" },
        { "MUTE 1", "MUTE 2", "MUTE 3", "MUTE 4", "MUTE 5", "", "", "PANIC" },
        { "ASCOLTA", "CARICA", "BRANO PROVA", "BPM /2", "BPM X2", "RIAFFETTA", "", "" },
        { "16/24 BIT", "432 HZ", "STEM", "LOOP SEQ", "", "", "", "ESPORTA" } };
    if (p >= Page::count || i < 0 || i > 7) return {};
    return juce::String::fromUTF8 (t[(int) p][i]);
}

void Push2Surface::onLower (int i)
{
    auto& s = proc.sampler.settings[(size_t) proc.uiBank.load()];
    const int bank = proc.uiBank.load();
    switch (page)
    {
        case Page::banco:
            if (i < 5) selectBank (i);
            else if (i == 5) s.mode = (s.mode.load() + 1) % 3;
            else if (i == 6) s.choke = ! s.choke.load();
            else { proc.sampler.applyDefaults (bank); flash ("BANCO " + juce::String (bank + 1) + ": VALORI DI BASE"); }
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
            else if (i == 7) { proc.requestPanic(); flash ("PANIC"); }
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
            break;
        case Page::esporta:
            if (i == 0) exportBits = exportBits == 24 ? 16 : 24;
            else if (i == 1) export432 = ! export432;
            else if (i == 2) exportStems = ! exportStems;
            else if (i == 3) exportLoop = ! exportLoop;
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

    if (cc >= upperRow && cc < upperRow + 8) { if (cc - upperRow < (int) Page::count) setPage ((Page) (cc - upperRow)); return; }
    if (cc >= lowerRow && cc < lowerRow + 8) { onLower (cc - lowerRow); return; }
    if (cc >= scene && cc < scene + 8)
    {
        // colonna delle quantizzazioni: il sequencer ha 1/16, 1/8 e 1/4 (niente terzine, niente 1/32)
        const int q = cc == 40 ? 1 : cc == 38 ? 2 : cc == 36 ? 4 : 0;
        if (q > 0) { proc.seq.quant = q; flash ("QUANTIZZAZIONE 1/" + juce::String (16 / q)); }
        else flash ("IL SEQUENCER LAVORA IN 1/16, 1/8 O 1/4");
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
        case solo:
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
            break;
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
        case convert:     onLower (5); setPage (Page::brano); break;      // riaffetta al BPM scelto
        case browse:
        case addTrack:    setPage (Page::brano); onLower (1); break;      // carica un brano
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
        default: break;   // User (59) cambia modalita' del Push: non si tocca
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

juce::Image Push2Surface::render() const
{
    juce::Image img (juce::Image::RGB, push2::displayWidth, push2::displayHeight, true);
    juce::Graphics g (img);
    g.fillAll (ui::colours::recess);
    const int colW = push2::displayWidth / 8;
    const int bank = proc.uiBank.load();

    // fila in alto: le pagine, sopra ai tasti 102-109
    for (int i = 0; i < 8; ++i)
    {
        const juce::Rectangle<int> r (i * colW + 4, 2, colW - 8, 20);
        const auto name = i < (int) Page::count ? pageName ((Page) i) : juce::String();
        if (name.isEmpty()) continue;
        if (i == (int) page) { g.setColour (ui::colours::chip); g.fillRect (r); g.setColour (ui::colours::chipText); }
        else g.setColour (ui::colours::printDim);
        g.setFont (ui::Fonts::bold (15.f));
        g.drawText (name, r, juce::Justification::centred, false);
    }

    // intestazione: brano, tempo, tonalita', banco, pad scelto, trasporto
    {
        const auto r = proc.getResult();
        const auto st = proc.getStatus();
        juce::String left = proc.hasSong() ? proc.getSongName() : juce::String ("NESSUN BRANO: CARICA DA PAGINA BRANO");
        if (st.busy) left = st.message + (st.progress >= 0 ? "  " + juce::String (juce::roundToInt (st.progress * 100)) + "%" : juce::String());
        const uint32_t now = juce::Time::getMillisecondCounter();
        if (message.isNotEmpty() && now < messageUntil) left = message;

        g.setColour (ui::colours::print);
        g.setFont (ui::Fonts::display (26.f));
        g.drawText (ui::upper (left), 12, 26, 560, 30, juce::Justification::centredLeft, true);

        juce::String right;
        right << juce::String (proc.seq.bpm.load(), 1) << " BPM";
        if (r != nullptr && ! r->key.it.empty()) right << "   " << juce::String (juce::CharPointer_UTF8 (r->key.it.c_str()));
        right << "   " << bankNames[bank];
        const int sp = selPad.load();
        const auto& pads = r != nullptr ? r->banks[(size_t) (sp / 8)].pads : std::array<std::shared_ptr<sf::Pad>, 8> {};
        if (r != nullptr && pads[(size_t) (sp % 8)]) right << "   PAD " << (sp % 8 + 1) << ": " << juce::String (pads[(size_t) (sp % 8)]->label);
        g.setFont (ui::Fonts::label (18.f));
        g.drawText (ui::upper (right), 560, 26, 388, 30, juce::Justification::centredRight, true);

        // LED di trasporto
        auto led = [&] (int x, juce::Colour c, bool on, const char* t)
        {
            g.setColour (on ? c : ui::colours::ledOff);
            g.fillEllipse ((float) x, 63.f, 8.f, 8.f);
            g.setColour (on ? ui::colours::print : ui::colours::printDim);
            g.setFont (ui::Fonts::label (13.f));
            g.drawText (t, x + 12, 58, 70, 18, juce::Justification::centredLeft, false);
        };
        led (12, ui::colours::ledGreen, proc.seq.playing.load(), "PLAY");
        led (82, ui::colours::ledRed, proc.seq.rec.load(), "REC");
        led (142, ui::colours::ledAmber, proc.seq.metro.load(), "METRO");
        led (222, ui::colours::ledBlue, accent.load(), "ACCENT");
        led (312, ui::colours::ledBlue, shift, "SHIFT");

        // posizione nel sequencer: 16 tacche della battuta mostrata
        const int cur = proc.seqEngine.stepUi.load();
        for (int k = 0; k < 16; ++k)
        {
            const int step = shownBar * 16 + k;
            const bool on = proc.seq.get (sp, step), here = cur == step;
            g.setColour (here ? ui::colours::ledGreen : on ? ui::colours::ledBlue : ui::colours::ledOff);
            g.fillRect (560 + k * 24, 62, 20, 10);
        }
    }

    // linea incisa
    g.setColour (ui::colours::recessEdge);
    g.drawHorizontalLine (80, 8.f, (float) push2::displayWidth - 8.f);

    // otto colonne: parametri dei rotativi
    const auto c = cells();
    for (int i = 0; i < 8; ++i)
    {
        if (c[(size_t) i].name.isEmpty()) continue;
        const int x = i * colW;
        g.setColour (ui::colours::printDim);
        g.setFont (ui::Fonts::label (14.f));
        g.drawText (ui::upper (c[(size_t) i].name), x + 6, 84, colW - 12, 16, juce::Justification::centred, true);
        g.setColour (ui::colours::print);
        g.setFont (ui::Fonts::display (26.f));
        g.drawFittedText (ui::upper (c[(size_t) i].value), x + 4, 100, colW - 8, 30, juce::Justification::centred, 1, 0.6f);
    }

    // fila in basso: i tasti 20-27 della pagina
    for (int i = 0; i < 8; ++i)
    {
        const auto t = lowerLabel (page, i);
        if (t.isEmpty()) continue;
        const juce::Rectangle<int> r (i * colW + 4, 138, colW - 8, 20);
        bool lit = false;
        if (page == Page::banco && i < 5) lit = i == bank;
        if (page == Page::sequenza) lit = (i == 0 && proc.seq.playing.load()) || (i == 1 && proc.seq.rec.load()) || (i == 3 && proc.seq.metro.load()) || (i == 4 && proc.seq.mute[(size_t) bank].load());
        if (page == Page::mix && i < 5) lit = proc.seq.mute[(size_t) i].load();
        if (page == Page::brano && i == 0) lit = proc.isPlayingOriginal();
        if (lit) { g.setColour (ui::colours::chip); g.fillRect (r); g.setColour (ui::colours::chipText); }
        else { g.setColour (ui::colours::recessEdge); g.drawRect (r); g.setColour (ui::colours::print); }
        g.setFont (ui::Fonts::bold (14.f));
        g.drawText (ui::upper (t), r, juce::Justification::centred, false);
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
    if (! sender) return;
    const int bank = proc.uiBank.load();
    auto rgbBtn = [&] (int cc, int colour) { setLed (cc, true, colour, force); };
    auto whiteBtn = [&] (int cc, bool on, bool available = true) { setLed (cc, true, ! available ? whiteOff : on ? whiteOn : whiteDim, force); };

    for (int i = 0; i < 8; ++i)
    {
        rgbBtn (upperRow + i, i < (int) Page::count ? (i == (int) page ? rgbWhite : rgbDark) : rgbOff);
        int col = lowerLabel (page, i).isEmpty() ? rgbOff : rgbDark;
        if (page == Page::banco && i < 5 && i == bank) col = rgbBlue;
        if (page == Page::sequenza && ((i == 0 && proc.seq.playing.load()) || (i == 3 && proc.seq.metro.load()))) col = rgbGreen;
        if (page == Page::sequenza && i == 1 && proc.seq.rec.load()) col = rgbRed;
        if (page == Page::sequenza && i == 4 && proc.seq.mute[(size_t) bank].load()) col = rgbBlue;
        if (page == Page::mix && i < 5 && proc.seq.mute[(size_t) i].load()) col = rgbBlue;
        if (page == Page::mix && i == 7) col = rgbRed;
        if (page == Page::brano && i == 0 && proc.isPlayingOriginal()) col = rgbGreen;
        if (page == Page::esporta && i == 7) col = rgbGreen;
        rgbBtn (lowerRow + i, col);
    }
    const int q = proc.seq.quant.load();
    for (int k = 0; k < 8; ++k)
    {
        const int cc = scene + k;
        const bool usable = cc == 36 || cc == 38 || cc == 40;
        const bool on = (cc == 40 && q == 1) || (cc == 38 && q == 2) || (cc == 36 && q == 4);
        rgbBtn (cc, ! usable ? rgbOff : on ? rgbBlue : rgbDark);
    }
    rgbBtn (play, proc.seq.playing.load() ? rgbGreen : rgbDark);
    rgbBtn (record, proc.seq.rec.load() ? rgbRed : rgbDark);
    rgbBtn (stop, rgbDark);
    rgbBtn (automate, rgbDark);
    rgbBtn (mute, proc.seq.mute[(size_t) bank].load() ? rgbBlue : rgbDark);
    rgbBtn (solo, soloBank == bank ? rgbBlue : rgbDark);

    whiteBtn (metronome, proc.seq.metro.load());
    whiteBtn (accentBtn, accent.load());
    whiteBtn (shiftBtn, shift);
    whiteBtn (selectBtn, select.load());
    whiteBtn (deleteBtn, del.load());
    whiteBtn (undoBtn, hasUndo);
    for (int cc : { (int) tapTempo, (int) arrowUp, (int) arrowDown, (int) arrowLeft, (int) arrowRight, (int) pageLeft, (int) pageRight,
                    (int) octaveUp, (int) octaveDown, (int) doubleLoop, (int) quantize, (int) duplicate, (int) newBtn,
                    (int) fixedLength, (int) convert, (int) browse, (int) addTrack, (int) addDevice, (int) device,
                    (int) note, (int) clip, (int) session, (int) mix, (int) master, (int) setup, (int) layout,
                    (int) repeat, (int) scale })
        whiteBtn (cc, false);
    whiteBtn (device, page == Page::banco);
    whiteBtn (clip, page == Page::sequenza);
    whiteBtn (mix, page == Page::mix);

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
    setLed (97, false, rgbOff, force);
    setLed (98, false, shownBar > 0 ? rgbWhite : rgbDark, force);
    setLed (99, false, shownBar < proc.seq.bars.load() - 1 ? rgbWhite : rgbDark, force);
}

void Push2Surface::tick()
{
    processQueued();
    if (! sender) return;
    const bool force = --refreshCountdown <= 0;
    if (force) refreshCountdown = 125;   // ogni 5 s rimanda tutto
    updateLeds (force);
    if (display != nullptr && --frameCountdown <= 0)
    {
        frameCountdown = 2;              // circa 12 immagini al secondo
        display->setImage (render());
    }
}
