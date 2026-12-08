// Prova colori del Push 2: accende la prima riga di pad (note 36-43) con gli indici di tavolozza
// 120..127, uno alla volta, e stampa l'indice. Serve a confermare quali indici sono blu e verde.
//
// Uso:  sf_push_colour_test [primo_indice ultimo_indice] [secondi_per_colore]
// Richiede il Push 2 collegato con la porta "User" (modalita' USER attiva sul controller).
#include <juce_audio_devices/juce_audio_devices.h>
#include <cstdio>
#include <cstdlib>

int main (int argc, char** argv)
{
    const int from = argc > 2 ? std::atoi (argv[1]) : 120;
    const int to   = argc > 2 ? std::atoi (argv[2]) : 127;
    const int secs = argc > 3 ? std::atoi (argv[3]) : 2;

    std::unique_ptr<juce::MidiOutput> out;
    for (auto& d : juce::MidiOutput::getAvailableDevices())
    {
        const auto n = d.name.toLowerCase();
        if (n.contains ("push 2") && n.contains ("user")) { out = juce::MidiOutput::openDevice (d.identifier); std::printf ("Porta: %s\n", d.name.toRawUTF8()); break; }
    }
    if (out == nullptr)
    {
        std::printf ("Push 2 (porta User) non trovato. Porte disponibili:\n");
        for (auto& d : juce::MidiOutput::getAvailableDevices()) std::printf ("  %s\n", d.name.toRawUTF8());
        return 1;
    }

    for (int idx = from; idx <= to; ++idx)
    {
        for (int pad = 36; pad <= 43; ++pad)
            out->sendMessageNow (juce::MidiMessage::noteOn (1, pad, (juce::uint8) idx));
        std::printf ("indice %3d  -> guarda i pad in basso a sinistra (prima riga)\n", idx);
        std::fflush (stdout);
        juce::Thread::sleep (secs * 1000);
    }
    for (int pad = 36; pad <= 43; ++pad)
        out->sendMessageNow (juce::MidiMessage::noteOff (1, pad));
    std::printf ("fine. Dimmi il colore di ogni indice.\n");
    return 0;
}
