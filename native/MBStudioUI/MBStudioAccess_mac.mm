// Parte Mac di MBStudioAccess: impostazioni di Accessibilità e barra dei menu dell'app Standalone.
#include "MBStudioAccess.h"
#import <AppKit/AppKit.h>

#if defined (JucePlugin_Build_Standalone) && JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/juce_audio_plugin_client.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
 #define MBSTUDIO_HAS_STANDALONE 1
#else
 #define MBSTUDIO_HAS_STANDALONE 0
#endif

namespace mbstudio::ui
{
bool systemReducesMotion()     { return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion]; }
bool systemIncreasesContrast() { return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldIncreaseContrast]; }

namespace
{
    NSWindow* frontWindow()
    {
        if (NSWindow* w = [NSApp keyWindow]) return w;
        return [NSApp mainWindow];
    }

    // Barra dei menu nell'ordine di Apple: NomeApp (About, Settings…, poi i voci di sistema), Window, Help.
    struct StandaloneMenu : juce::DeletedAtShutdown, juce::MenuBarModel, juce::ApplicationCommandTarget
    {
        enum Cmd { about = 0x4d4201, settings, minimise, zoom, help };

        StandaloneMenu()
        {
            commands.registerAllCommandsForTarget (this);
            commands.setFirstCommandTarget (this);
            setApplicationCommandManagerToWatch (&commands);
            appMenu.addCommandItem (&commands, about);
            appMenu.addSeparator();
            appMenu.addCommandItem (&commands, settings);
            juce::MenuBarModel::setMacMainMenu (this, &appMenu);
        }
        ~StandaloneMenu() override
        {
            juce::MenuBarModel::setMacMainMenu (nullptr);
            clearSingletonInstance();
        }

        juce::String appName() const
        {
            if (auto* app = juce::JUCEApplicationBase::getInstance()) return app->getApplicationName();
            return "MBStudio91";
        }

        // ---- MenuBarModel
        juce::StringArray getMenuBarNames() override
        {
            juce::StringArray n { "Window" };
            if (helpUrl.isNotEmpty()) n.add ("Help");
            return n;
        }
        juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
        {
            juce::PopupMenu m;
            if (index == 0) { m.addCommandItem (&commands, minimise); m.addCommandItem (&commands, zoom); }
            else            { m.addCommandItem (&commands, help); }
            return m;
        }
        void menuItemSelected (int, int) override {}

        // ---- ApplicationCommandTarget
        juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
        void getAllCommands (juce::Array<juce::CommandID>& c) override { c.addArray ({ about, settings, minimise, zoom, help }); }
        void getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info) override
        {
            const auto cmd = juce::ModifierKeys::commandModifier;
            switch (id)
            {
                case about:    info.setInfo ("About " + appName(), {}, "App", 0); break;
                case settings: info.setInfo (juce::String::fromUTF8 ("Settings\xe2\x80\xa6"), "Audio and MIDI settings", "App", 0);
                               info.addDefaultKeypress (',', cmd);
                               info.setActive (MBSTUDIO_HAS_STANDALONE != 0); break;
                case minimise: info.setInfo ("Minimize", {}, "Window", 0); info.addDefaultKeypress ('m', cmd);
                               info.setActive (frontWindow() != nil); break;
                case zoom:     info.setInfo ("Zoom", {}, "Window", 0); info.setActive (frontWindow() != nil); break;
                case help:     info.setInfo (appName() + " Help", {}, "Help", 0); break;
                default: break;
            }
        }
        bool perform (const InvocationInfo& i) override
        {
            switch (i.commandID)
            {
                case about:
                {
                    // pannello About standard del Mac: icona, nome e versione dal bundle
                    NSString* credits = [NSString stringWithUTF8String: "MBStudio91 \xe2\x80\x94 Piedmont Electronic Sound"];
                    NSAttributedString* c = [[NSAttributedString alloc] initWithString: credits];
                    [NSApp orderFrontStandardAboutPanelWithOptions: @{ NSAboutPanelOptionCredits: c }];
                   #if ! __has_feature (objc_arc)
                    [c release];
                   #endif
                    return true;
                }
                case settings:
                   #if MBSTUDIO_HAS_STANDALONE
                    if (auto* holder = juce::StandalonePluginHolder::getInstance()) holder->showAudioSettingsDialog();
                   #endif
                    return true;
                case minimise: [frontWindow() performMiniaturize: nil]; return true;
                case zoom:     [frontWindow() performZoom: nil]; return true;
                case help:     juce::URL (helpUrl).launchInDefaultBrowser(); return true;
                default:       return false;
            }
        }

        juce::ApplicationCommandManager commands;
        juce::PopupMenu appMenu;
        juce::String helpUrl;
        JUCE_DECLARE_SINGLETON_INLINE (StandaloneMenu, false)
    };
}

void installStandaloneMenu (const juce::String& helpUrl)
{
    if (! juce::JUCEApplicationBase::isStandaloneApp()) return;
    auto* m = StandaloneMenu::getInstance();
    if (m->helpUrl != helpUrl) { m->helpUrl = helpUrl; m->menuItemsChanged(); }
}
}
