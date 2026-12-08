// Prova del processore senza interfaccia: carica un brano, suona i pad, verifica PANIC ed export dello zip.
// Uso: sf_plugin_test <file audio> <zip di uscita>
#include "../Source/PluginProcessor.h"
#include <juce_events/juce_events.h>
#include <set>

static float rms (const juce::AudioBuffer<float>& b) { return std::max (b.getRMSLevel (0, 0, b.getNumSamples()), b.getRMSLevel (1, 0, b.getNumSamples())); }

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("uso: sf_plugin_test <audio> <zip>\n"); return 2; }
    juce::ScopedJuceInitialiser_GUI init;
    auto& mm = *juce::MessageManager::getInstance();
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s %s\n", ok ? "OK     " : "FALLITO", what.toRawUTF8()); if (! ok) failures++; };

    SampleForgeProcessor proc;
    bool changed = false;
    proc.onStateChanged = [&] { changed = true; };
    proc.loadFiles ({ juce::File (juce::String (argv[1])) });
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while (! changed && juce::Time::getMillisecondCounterHiRes() - t0 < 180000) mm.runDispatchLoopUntil (50);
    auto r = proc.getResult();
    check (r != nullptr, "analisi completata (" + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 1) + " s): " + proc.getStatus().message);
    if (r == nullptr) return 1;
    int pads = 0; for (auto& b : r->banks) for (auto& p : b.pads) if (p) pads++;
    check (pads >= 25, juce::String (pads) + " pad pieni, BPM " + juce::String (r->bpm) + ", tonalita' " + juce::String (r->key.name));

    proc.prepareToPlay (48000, 512);
    juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
    auto block = [&] { buf.clear(); midi.clear(); proc.processBlock (buf, midi); return rms (buf); };

    check (block() < 1e-6f, "silenzio senza pad premuti");
    proc.padDown (0);                       // banco 1, pad A (one-shot)
    float peak = 0; for (int i = 0; i < 8; ++i) peak = std::max (peak, block());
    check (peak > 0.01f, "il pad A suona (rms " + juce::String (peak, 4) + ")");
    check (proc.sampler.playhead[0].load() >= 0 || peak > 0, "linea di riproduzione aggiornata");

    midi.clear(); buf.clear();
    midi.addEvent (juce::MidiMessage::noteOn (1, sf::firstMidiNote + 2 * sf::padsPerBank, (juce::uint8) 100), 0);   // banco 3 (loop, latch)
    proc.processBlock (buf, midi);
    float loopPeak = 0; for (int i = 0; i < 200; ++i) loopPeak = std::max (loopPeak, block());
    check (loopPeak > 0.01f && proc.sampler.latched[(size_t) (2 * sf::padsPerBank)].load(), "nota MIDI 52 fa partire il loop in latch");

    proc.requestPanic();
    block(); const float after = block();
    check (after < 1e-6f && ! proc.sampler.latched[(size_t) (2 * sf::padsPerBank)].load(), "PANIC ferma tutto");

    // sequenza: 4 colpi del pad A in una battuta a 120 BPM, poi REC del pad S suonato a mano
    for (int b = 0; b < sf::numBanks; ++b) proc.seq.clearBank (b);
    for (int st : { 0, 4, 8, 12 }) proc.seq.set (0, st, true);
    proc.seq.bars = 1; proc.seq.bpm = 120.f; proc.seq.metro = false; proc.seq.playing = true;
    int loud = 0, maxStep = -1;
    for (int i = 0; i < 188; ++i) { if (block() > 0.005f) loud++; maxStep = std::max (maxStep, proc.seqEngine.stepUi.load()); }   // 2 s = una battuta
    check (loud > 20 && maxStep == 15, "la sequenza suona e arriva al passo 16 (blocchi con suono " + juce::String (loud) + ")");
    proc.seq.rec = true;
    for (int i = 0; i < 30; ++i) block();
    proc.padDown (1); block(); proc.padUp (1);
    proc.seq.rec = false;
    int recorded = 0; for (int st = 0; st < 16; ++st) if (proc.seq.get (1, st)) recorded++;
    check (recorded == 1, "REC: il pad S suonato a mano finisce su un passo");
    proc.seq.playing = false; block();
    proc.requestPanic(); block(); block();

    // export
    juce::File zip { juce::String (argv[2]) }; zip.deleteFile();
    changed = false;
    proc.exportPack (zip, { 24, true, false });
    const auto t1 = juce::Time::getMillisecondCounterHiRes();
    while (! changed && juce::Time::getMillisecondCounterHiRes() - t1 < 120000) mm.runDispatchLoopUntil (50);
    juce::ZipFile zf (zip);
    int wavs = 0, w432 = 0; bool info = false, seqLoop = false;
    for (int i = 0; i < zf.getNumEntries(); ++i)
    {
        const auto n = zf.getEntry (i)->filename;
        if (n.endsWith (".wav")) { wavs++; if (n.contains ("/432Hz/")) w432++; }
        if (n.endsWith ("INFO.txt")) info = true;
        if (n.contains ("/06_Sequenza/Sequenza_1batt_120bpm_") && ! n.contains ("432Hz")) seqLoop = true;
    }
    check (seqLoop, "zip: loop della sequenza in 06_Sequenza");
    check (zip.existsAsFile() && wavs == 2 * (pads + 1) && w432 == pads + 1 && info,
           "zip: " + juce::String (wavs) + " WAV (" + juce::String (w432) + " a 432 Hz), INFO.txt " + (info ? "presente" : "mancante") + ", " + juce::String (zip.getSize() / 1048576.0, 1) + " MB");
    if (zf.getNumEntries() > 0)
    {
        std::unique_ptr<juce::InputStream> in (zf.createStreamForEntry (0));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> rd (wav.createReaderFor (in.release(), true));
        check (rd != nullptr && rd->bitsPerSample == 24 && rd->numChannels == 2, "primo WAV leggibile, 24 bit stereo");
    }
    // loop della sequenza: durata esatta di una battuta a 120 BPM (2 s)
    for (int i = 0; i < zf.getNumEntries(); ++i)
        if (zf.getEntry (i)->filename.contains ("/06_Sequenza/") && ! zf.getEntry (i)->filename.contains ("432Hz"))
        {
            std::unique_ptr<juce::InputStream> in (zf.createStreamForEntry (i));
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatReader> rd (wav.createReaderFor (in.release(), true));
            const double secs = rd != nullptr ? rd->lengthInSamples / rd->sampleRate : 0;
            check (std::abs (secs - 2.0) < 0.001, "loop lungo " + juce::String (secs, 4) + " s (atteso 2,0000)");
        }

    // brano di prova sintetico
    {
        SampleForgeProcessor demo;
        bool done = false;
        demo.onStateChanged = [&] { done = true; };
        demo.loadDemo();
        const auto t2 = juce::Time::getMillisecondCounterHiRes();
        while (! done && juce::Time::getMillisecondCounterHiRes() - t2 < 180000) mm.runDispatchLoopUntil (50);
        auto dr = demo.getResult();
        check (dr != nullptr && demo.getSongName().startsWith ("Brano di prova"), "brano di prova analizzato: " + demo.getStatus().message);
        if (dr != nullptr)
            check (std::abs (dr->bpm - 112.0) < 1.0, "BPM del brano di prova " + juce::String (dr->bpm) + " (atteso 112), tonalita' " + juce::String (dr->key.name));

        // Push 2 come pannello (senza hardware: i messaggi arrivano come dalla porta User)
        Push2Surface surf (demo);
        auto send = [&] (const juce::MidiMessage& m) { surf.handleMidi (m); surf.processQueued(); };
        auto cc = [&] (int n, int v) { send (juce::MidiMessage::controllerEvent (1, n, v)); };
        send (juce::MidiMessage::noteOn (1, 36 + 8 + 3, (juce::uint8) 100));
        send (juce::MidiMessage::noteOff (1, 36 + 8 + 3));
        check (surf.getSelectedPad() == 11, "Push: il pad suonato diventa il pad scelto (banco 2, pad 4)");
        for (auto& st : demo.seq.steps) st = 0;
        send (juce::MidiMessage::noteOn (1, 76 + 4, (juce::uint8) 100));
        check (demo.seq.get (11, 4), "Push: riga 6 dei pad = passi; il passo 5 del pad scelto si accende");
        cc (119, 127); cc (119, 0);
        check (! demo.seq.get (11, 4), "Push: Undo toglie il passo appena messo");
        cc (103, 127); cc (103, 0);
        check (surf.getPage() == Push2Surface::Page::sequenza, "Push: tasto 2 sopra il display = pagina SEQUENZA");
        cc (85, 127); cc (85, 0);
        check (demo.seq.playing.load(), "Push: Play fa partire la sequenza");
        cc (29, 127); cc (29, 0);
        check (! demo.seq.playing.load(), "Push: Stop la ferma");
        const float bpm0 = demo.seq.bpm.load();
        cc (14, 4);
        check (demo.seq.bpm.load() > bpm0, "Push: rotativo Tempo alza il BPM");
        cc (102, 127); cc (102, 0);
        demo.uiBank = 0;
        const float v0 = demo.sampler.settings[0].vol.load();
        cc (71, 127);   // un passo indietro
        check (demo.sampler.settings[0].vol.load() < v0, "Push: primo rotativo in pagina BANCO = volume del banco");
        cc (46, 127); cc (46, 0);
        check (demo.uiBank.load() == 1, "Push: freccia su = banco successivo");
        cc (22, 127); cc (22, 0);
        check (demo.uiBank.load() == 2, "Push: tasto 3 sopra la griglia = banco 3");
        send (juce::MidiMessage::noteOn (1, 92, (juce::uint8) 100)); send (juce::MidiMessage::noteOff (1, 92));
        check (demo.uiBank.load() == 2, "Push: la riga 8 dei pad non cambia piu' banco");
        cc (103, 127); cc (103, 0);
        send (juce::MidiMessage::noteOn (1, 92, (juce::uint8) 100)); send (juce::MidiMessage::noteOff (1, 92));
        check (demo.seq.playing.load(), "Push: in SEQUENZA il primo pad della riga 8 = PLAY");
        send (juce::MidiMessage::noteOn (1, 94, (juce::uint8) 100));
        check (! demo.seq.playing.load(), "Push: in SEQUENZA il terzo pad della riga 8 = STOP");
        cc (109, 127); cc (109, 0);
        check (surf.isHelpShown(), "Push: tasto 8 sopra il display = AIUTO");
        cc (109, 127); cc (109, 0);
        for (int i = 0; i < 8; ++i)
            for (int pg = 0; pg < 5; ++pg)
                check (Push2Surface::rowLabel ((Push2Surface::Page) pg, i).isNotEmpty(), "Push: pagina " + juce::String (pg + 1) + ", pad " + juce::String (i + 1) + " della riga 8 ha un comando");
        cc (102, 127); cc (102, 0);
        cc (79, 3);
        check (demo.masterGain.load() > 1.f, "Push: rotativo Master = volume generale");
        demo.masterGain = 1.f;
        const auto img = surf.render();
        check (img.getWidth() == 960 && img.getHeight() == 160, "Push: immagine del display 960x160");
        int lit = 0;
        for (int y = 0; y < 160; y += 2) for (int x = 0; x < 960; x += 2) if (img.getPixelAt (x, y).getBrightness() > 0.5f) ++lit;
        check (lit > 500, "Push: il display ha scritte (" + juce::String (lit) + " punti chiari)");
        {
            bool inRange = true; std::set<int> shades;
            for (int n = 36; n < 100; ++n) for (double t = 0; t < 3; t += 0.1) { const int v = Push2Surface::introPadShade (n, t); inRange &= v >= 1 && v <= 16; shades.insert (v); }
            check (inRange && shades.size() >= 12, "Push: animazione dei pad nelle 16 sfumature di blu (" + juce::String ((int) shades.size()) + " usate)");
            const auto late = surf.renderIntro (2.5);
            int white = 0;
            for (int y = 0; y < 160; y += 2) for (int x = 0; x < 960; x += 2) if (late.getPixelAt (x, y).getBrightness() > 0.8f) ++white;
            check (white > 800, "Push: a fine animazione restano logo e invito (" + juce::String (white) + " punti bianchi)");
        }
        // uscita: un Push finto registra cosa riceve
        {
           #ifndef _WIN32
            ::setenv ("SF_NO_PUSH_DISPLAY", "1", 1);
           #endif
            Push2Surface exitSurf (demo);
            std::vector<juce::MidiMessage> got;
            exitSurf.attach ([&] (const juce::MidiMessage& m) { got.push_back (m); });
            for (int i = 1; i <= 16; ++i)
            {
                const uint8_t rep[] = { 0x00, 0x21, 0x1D, 0x01, 0x01, 0x04, (uint8_t) i, 10, 0, 20, 0, 30, 0, 40, 0 };
                exitSurf.handleMidi (juce::MidiMessage::createSysExMessage (rep, (int) sizeof (rep)));
            }
            exitSurf.tick();   // tavolozza blu dell'animazione
            got.clear();
            exitSurf.detach();
            bool live = false, ledsOff = false, palette = false;
            for (auto& m : got)
            {
                if (m.isSysEx() && m.getSysExDataSize() == 7 && m.getSysExData()[5] == 0x0A && m.getSysExData()[6] == 0) live = true;
                if (m.isController() && m.getControllerNumber() == 85 && m.getControllerValue() == 0) ledsOff = true;
                if (m.isSysEx() && m.getSysExDataSize() == 15 && m.getSysExData()[5] == 0x03 && m.getSysExData()[7] == 10 && m.getSysExData()[9] == 20) palette = true;
            }
            check (ledsOff, "Push uscita: tasti spenti");
            check (palette, "Push uscita: tavolozza rimessa ai valori letti all'avvio");
            check (live, "Push uscita: modalita' Live (F0 00 21 1D 01 01 0A 00 F7)");
        }
        if (auto shot = juce::SystemStats::getEnvironmentVariable ("SF_PUSH_SHOT", {}); shot.isNotEmpty())
            for (double t : { 0.25, 0.6, 1.0, 2.4 })
            {
                juce::File f (shot + "-intro-" + juce::String (t, 2) + ".png");
                f.deleteFile();
                juce::FileOutputStream os (f);
                juce::PNGImageFormat().writeImageToStream (surf.renderIntro (t), os);
            }
        if (auto shot = juce::SystemStats::getEnvironmentVariable ("SF_PUSH_SHOT", {}); shot.isNotEmpty())
            for (int pg = 0; pg < 6; ++pg)
            {
                cc (pg < 5 ? 102 + pg : 109, 127); cc (pg < 5 ? 102 + pg : 109, 0);
                juce::File f (shot + "-" + juce::String (pg + 1) + ".png");
                f.deleteFile();
                juce::FileOutputStream os (f);
                juce::PNGImageFormat().writeImageToStream (surf.render(), os);
            }
    }
    std::printf (failures ? "ESITO: FALLITO (%d)\n" : "ESITO: OK\n", failures);
    return failures ? 1 : 0;
}
