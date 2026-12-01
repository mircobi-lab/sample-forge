#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "MBStudioLookAndFeel.h"

/*  MBStudio UI — accessibilità e integrazione col Mac (regole Apple HIG prese nella skill mbstudio-hardware-ui).

    Uso nell'editor del plugin:
        #include "MBStudioAccess.h"
        // le attachment al posto di std::make_unique<...Attachment>: danno il nome del parametro a VoiceOver
        att = mbstudio::ui::attach<juce::AudioProcessorValueTreeState::SliderAttachment> (state, "cutoff", slider);
        ...
        // in fondo al costruttore, quando tutti i controlli sono stati aggiunti:
        mbstudio::ui::makeAccessible (*this);
        mbstudio::ui::installStandaloneMenu ("https://github.com/mircobi-lab/<repo>#readme");

    makeAccessible:
      - manopole e cursori raggiungibili col Tab (le frecce cambiano il valore), il clic del mouse non sposta il fuoco,
        così l'anello LED blu compare solo a chi usa la tastiera;
      - ai controlli senza nome dà quello dell'etichetta attaccata, del testo del pulsante o del tooltip.
    installStandaloneMenu: solo nell'app Standalone sul Mac. Menu dell'app con About e Settings… (⌘,),
      menu Window con Minimize (⌘M) e Zoom, menu Help col link indicato. Nel plugin dentro la DAW non fa nulla.  */
namespace mbstudio::ui
{
// Nome per VoiceOver preso dal parametro collegato (se il controllo non ne ha già uno).
void nameFromParameter (juce::Component& control, const juce::RangedAudioParameter* parameter);

template <typename Attachment, typename Control>
std::unique_ptr<Attachment> attach (juce::AudioProcessorValueTreeState& state, const juce::String& parameterID, Control& control)
{
    nameFromParameter (control, state.getParameter (parameterID));
    return std::make_unique<Attachment> (state, parameterID, control);
}

void makeAccessible (juce::Component& editor);
void installStandaloneMenu (const juce::String& helpUrl = {});
}
