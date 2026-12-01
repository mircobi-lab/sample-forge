#include "MBStudioAccess.h"

namespace mbstudio::ui
{
namespace
{
    // Ridisegna il controllo che perde o prende il fuoco, così l'anello LED blu compare e sparisce subito.
    // Singleton liberato da JUCE allo spegnimento: una static semplice sopravviverebbe a Desktop.
    struct FocusRepainter : juce::DeletedAtShutdown, juce::FocusChangeListener
    {
        FocusRepainter()  { juce::Desktop::getInstance().addFocusChangeListener (this); }
        ~FocusRepainter() override { juce::Desktop::getInstance().removeFocusChangeListener (this); clearSingletonInstance(); }

        void globalFocusChanged (juce::Component* now) override
        {
            if (auto* before = last.getComponent()) before->repaint();
            if (now != nullptr) now->repaint();
            last = now;
        }
        juce::Component::SafePointer<juce::Component> last;
        JUCE_DECLARE_SINGLETON_INLINE (FocusRepainter, false)
    };

    void setTitleIfEmpty (juce::Component& c, const juce::String& text)
    {
        if (c.getTitle().isEmpty() && text.trim().isNotEmpty())
            c.setTitle (text.trim());
    }
}

void nameFromParameter (juce::Component& control, const juce::RangedAudioParameter* parameter)
{
    if (parameter == nullptr) return;
    setTitleIfEmpty (control, parameter->getName (64));
    if (control.getDescription().isEmpty() && parameter->getLabel().isNotEmpty())
        control.setDescription (parameter->getLabel());
}

void makeAccessible (juce::Component& editor)
{
    FocusRepainter::getInstance();

    std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
    {
        if (auto* s = dynamic_cast<juce::Slider*> (&c))
        {
            s->setWantsKeyboardFocus (true);
            s->setMouseClickGrabsKeyboardFocus (false);
            setTitleIfEmpty (*s, s->getName());
        }
        else if (auto* b = dynamic_cast<juce::Button*> (&c))
        {
            b->setMouseClickGrabsKeyboardFocus (false);
            setTitleIfEmpty (*b, b->getButtonText());
            setTitleIfEmpty (*b, b->getTooltip());
        }
        else if (auto* l = dynamic_cast<juce::Label*> (&c))
        {
            if (auto* target = l->getAttachedComponent())
                setTitleIfEmpty (*target, l->getText());
        }

        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*> (&c))
            if (c.getDescription().isEmpty() && tip->getTooltip().isNotEmpty() && tip->getTooltip() != c.getTitle())
                c.setDescription (tip->getTooltip());

        for (auto* child : c.getChildren())
            visit (*child);
    };
    visit (editor);
}

#if ! JUCE_MAC
bool systemReducesMotion()     { return false; }
bool systemIncreasesContrast() { return false; }
void installStandaloneMenu (const juce::String&) {}
#endif
}
