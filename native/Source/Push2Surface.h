// Sample Forge · MBStudio91 — il Push 2 come pannello completo: display, tasti, rotativi, striscia, pad.
//
// Numeri dei controlli: mappa ufficiale Ableton (github.com/Ableton/push-interface, doc/Push2-map.json).
// Il display riceve un'immagine 960x160 via USB (libusb, codice preso da Old Machine Rebirth).
//
// Pad 8x8 (note 36..99, riga 1 in basso):
//   righe 1-5  (36-75)  i 40 pad: banco 1 in basso ... banco 5. Suonano con la forza del colpo.
//   righe 6-7  (76-91)  i 16 passi della battuta mostrata, per il pad scelto (riga 6 = passi 1-8).
//   riga 8     (92-99)  gli 8 comandi della pagina aperta (scritti sul display).
// Tasti sopra la griglia (sotto il display, cc 20-27): banchi 1-5, battuta < e >, PANIC. Sempre uguali.
// Tasti sopra il display (cc 102-109): 5 pagine, poi ASCOLTA, METRONOMO, AIUTO.
//
// Thread: handleMidi arriva dal thread MIDI. I pad vanno subito al processore (senza ritardo),
// tutto il resto entra in una coda letta da tick() sul thread dei messaggi, 25 volte al secondo.
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_graphics/juce_graphics.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>

class SampleForgeProcessor;
class Push2Display;

class Push2Surface
{
public:
    enum class Page { banco, sequenza, mix, brano, esporta, count };

    explicit Push2Surface (SampleForgeProcessor&);
    ~Push2Surface();

    /** Push collegato: send scrive sulla porta User. Accende il display. */
    void attach (std::function<void (const juce::MidiMessage&)> send);
    /** Push scollegato o LED spenti: spegne i LED dei tasti e il display. */
    void detach();
    bool isAttached() const { return sender != nullptr; }

    /** Thread MIDI: i pad suonano subito, il resto va in coda per tick(). */
    void handleMidi (const juce::MidiMessage&);
    /** Thread dei messaggi, 25 volte al secondo. */
    void tick();

    /** Immagine del display (pubblica per la prova e per lo screenshot). */
    juce::Image render() const;

    /** Messaggi in coda dal thread MIDI eseguiti subito (usato dalle prove). */
    void processQueued();

    // ---- stato leggibile dalle prove
    Page getPage() const { return page; }
    int getSelectedPad() const { return selPad.load(); }
    int getShownBar() const { return shownBar; }
    juce::String getMessage() const { return message; }

    // ---- tabelle statiche (prove)
    static juce::String pageName (Page);
    /** Comando del pad i (0..7) della riga 8 nella pagina. */
    static juce::String rowLabel (Page, int index);
    /** Tasti sopra la griglia (cc 20-27), uguali in tutte le pagine. */
    static juce::String lowerLabel (int index);
    /** Tasti sopra il display (cc 102-109). */
    static juce::String upperLabel (int index);
    bool isHelpShown() const { return help; }
    bool isIntroRunning() const { return intro.load(); }
    /** Immagine dell'animazione d'avvio al tempo t (secondi). */
    juce::Image renderIntro (double t) const;
    /** Colore (indice 1..16 della tavolozza blu) del pad nota n al tempo t. */
    static int introPadShade (int note, double t);
    bool isSuspended() const { return suspended.load(); }

private:
    void handleQueued (const juce::MidiMessage&);
    void enqueue (const juce::MidiMessage&);
    void onButton (int cc, bool down);
    void onEncoder (int index, int delta);   // 0..7 in fila, 8 tempo, 9 swing, 10 master
    void onStepPad (int note, bool down);
    void onRow (int index, bool down);
    void onLower (int index);
    void toggleUser();
    void toggleSolo (int bank);
    void selectBank (int bank);
    void setPage (Page);
    void flash (const juce::String&);
    void saveUndo();
    void undo();
    void exportToDesktop();
    void updateLeds (bool force);
    int rowColour (int index) const;
    void setLed (int number, bool isCC, int value, bool force);

    struct Cell { juce::String name, value; };
    std::array<Cell, 8> cells() const;

    SampleForgeProcessor& proc;
    std::function<void (const juce::MidiMessage&)> sender;
    std::unique_ptr<Push2Display> display;

    // coda thread MIDI -> thread dei messaggi
    juce::AbstractFifo fifo { 512 };
    std::array<std::array<uint8_t, 3>, 512> queue {};
    juce::SpinLock queueLock;

    Page page = Page::banco;
    std::atomic<int> selPad { 0 };
    std::atomic<bool> accent { false };
    bool shift = false, help = false;
    // animazione d'avvio: logo, triangoli, pad in blu
    std::atomic<bool> intro { false }, introEnd { false };
    double introStart = 0;
    std::array<std::array<uint8_t, 4>, 17> paletteBackup {};   // r g b w delle voci 1..16
    std::atomic<uint32_t> paletteGot { 0 };                    // bit i = voce i letta
    bool paletteSet = false;
    void startIntro();
    void tickIntro();
    void setBluePalette();
    void restorePalette();
    void parseSysEx (const juce::MidiMessage&);
    void watchDisplay();
    int lastDisplayState = -1;
public:
    /** Registro in ~/Library/Logs/MBStudio91/SampleForge-Push2.log (Mac). */
    static void log (const juce::String&);
private:
    std::atomic<bool> suspended { false };   // Push restituito ad Ableton Live con il tasto User
    std::atomic<bool> select { false }, del { false };   // letti anche dal thread MIDI
    int shownBar = 0;
    std::array<int, 11> encAcc {};
    std::array<int, 256> ledSent {};     // 0..127 note, 128..255 cc; -1 = da mandare
    int frameCountdown = 0, refreshCountdown = 0;
    juce::String message; uint32_t messageUntil = 0;
    std::vector<double> taps;

    // undo di un livello sul sequencer
    std::array<uint64_t, 40> undoSteps {};
    int undoBars = 4;
    bool hasUndo = false;

    // solo: mute di prima
    int soloBank = -1;
    std::array<bool, 5> muteBeforeSolo {};

    // opzioni di esportazione dal Push
    int exportBits = 24;
    bool export432 = false, exportStems = false, exportLoop = true;
    double newBpm = 0;
};
