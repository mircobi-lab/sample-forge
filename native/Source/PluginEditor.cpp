#include "PluginEditor.h"

#include "MBStudioAccess.h"
#include "MBStudioLookAndFeel.h"
namespace ui = mbstudio::ui;
namespace C = mbstudio::ui::colours;

namespace
{
const char keyLetters[sf::padsPerBank] = { 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K' };
const char* bankNames[sf::numBanks] = { "BATTERIA", "VOCI", "LOOP", "ACCORDI", "BASSO" };
juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
juce::String fmtBpm (double b) { return std::abs (b - std::round (b)) < 1e-9 ? juce::String ((int) std::round (b)) : juce::String (b, 2); }
}

// ======================================================================== griglia della sequenza
juce::Rectangle<float> SeqGridView::cell (int row, int col) const
{
    const float top = 22.f, gw = (float) (getWidth() - labelW - 4), gh = (float) getHeight() - top;
    const float group = 6.f, cw = (gw - 3 * group) / 16.f, rh = gh / (float) sf::padsPerBank;
    return { (float) labelW + col * cw + (float) (col / 4) * group, top + row * rh, cw, rh };
}

bool SeqGridView::hit (juce::Point<int> p, int& row, int& col) const
{
    for (int r = 0; r < sf::padsPerBank; ++r)
        for (int c = 0; c < sf::stepsPerBar; ++c)
            if (cell (r, c).contains (p.toFloat())) { row = r; col = c; return true; }
    return false;
}

void SeqGridView::paint (juce::Graphics& g)
{
    ui::paintRecess (g, getLocalBounds().toFloat());
    auto& sq = proc.seq;
    const int total = sq.total(), now = proc.seqEngine.stepUi.load();
    const bool muted = sq.mute[(size_t) bank].load();
    const bool barInside = bar * sf::stepsPerBar < total;
    // numeri dei passi e LED del passo che suona
    for (int c = 0; c < sf::stepsPerBar; ++c)
    {
        const auto r = cell (0, c);
        const int st = bar * sf::stepsPerBar + c;
        g.setColour (C::printDim); g.setFont (ui::Fonts::label (11.f));
        g.drawText (juce::String (c + 1), juce::Rectangle<float> (r.getX(), 3.f, r.getWidth() - 10.f, 16.f), juce::Justification::centred);
        ui::paintLed (g, { r.getRight() - 7.f, 11.f }, 2.5f, C::ledGreen, st == now ? 1.f : 0.f);
    }
    for (int row = 0; row < sf::padsPerBank; ++row)
    {
        const int pad = bank * sf::padsPerBank + row;
        const auto lab = juce::Rectangle<float> (10.f, cell (row, 0).getY(), (float) labelW - 16.f, cell (row, 0).getHeight());
        g.setColour (C::print); g.setFont (ui::Fonts::display (15.f));
        g.drawText (juce::String::charToString ((juce::juce_wchar) "ASDFGHJK"[row]), lab.withWidth (16.f), juce::Justification::centredLeft);
        g.setColour (C::printDim); g.setFont (ui::Fonts::label (12.f));
        g.drawFittedText (labels[(size_t) row].isNotEmpty() ? labels[(size_t) row] : juce::String ("-"), lab.withTrimmedLeft (22.f).toNearestInt(), juce::Justification::centredLeft, 1, .8f);
        for (int c = 0; c < sf::stepsPerBar; ++c)
        {
            const int st = bar * sf::stepsPerBar + c;
            auto r = cell (row, c).reduced (2.f, 2.f);
            const bool on = sq.get (pad, st);
            g.setColour (juce::Colour (st == now ? 0xff1d2125 : (c / 4) % 2 ? 0xff131416 : 0xff17181a));
            g.fillRoundedRectangle (r, 2.f);
            if (on)
            {
                const auto col = muted || ! barInside ? C::printDim.withAlpha (.5f) : C::ledGreen;
                g.setColour (col.withAlpha (.25f)); g.fillRoundedRectangle (r.expanded (1.f), 3.f);
                g.setColour (col); g.fillRoundedRectangle (r.reduced (3.f, r.getHeight() * .28f), 2.f);
            }
        }
    }
    if (! barInside)
    {
        g.setColour (juce::Colour (0xb0050506)); g.fillRect (getLocalBounds().withTrimmedLeft (labelW).toFloat());
        g.setColour (C::printDim); g.setFont (ui::Fonts::label (14.f));
        g.drawText ("BATTUTA FUORI DALLA SEQUENZA (BATTUTE = " + juce::String (total / sf::stepsPerBar) + ")", getLocalBounds().withTrimmedLeft (labelW), juce::Justification::centred);
    }
}

void SeqGridView::mouseDown (const juce::MouseEvent& e)
{
    int r, c;
    if (! hit (e.getPosition(), r, c)) return;
    const int pad = bank * sf::padsPerBank + r, st = bar * sf::stepsPerBar + c;
    paintValue = proc.seq.get (pad, st) ? 0 : 1;
    proc.seq.set (pad, st, paintValue == 1);
    lastCell = r * 100 + c;
    repaint();
}

void SeqGridView::mouseDrag (const juce::MouseEvent& e)
{
    int r, c;
    if (paintValue < 0 || ! hit (e.getPosition(), r, c) || r * 100 + c == lastCell) return;
    lastCell = r * 100 + c;
    proc.seq.set (bank * sf::padsPerBank + r, bar * sf::stepsPerBar + c, paintValue == 1);   // trascinando si dipinge
    repaint();
}

// ======================================================================== PadView
void PadView::setPad (std::shared_ptr<const sf::Pad> p)
{
    pad = std::move (p);
    peaks.clear();
    if (pad)
    {
        const auto& L = pad->audio.L; const auto& R = pad->audio.R;
        const int n = 220; peaks.resize (n);
        const size_t step = std::max<size_t> (1, L.size() / n);
        for (int i = 0; i < n; ++i)
        {
            float m = 0;
            for (size_t j = (size_t) i * step; j < (size_t) (i + 1) * step && j < L.size(); j += 2) m = std::max ({ m, std::abs (L[j]), std::abs (R[j]) });
            peaks[(size_t) i] = m;
        }
    }
    repaint();
}

void PadView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f);
    // tasto in gomma
    g.setColour (juce::Colours::black);
    g.fillRoundedRectangle (r.translated (0, pressed ? 1.f : 3.f), 4.f);
    auto body = r.withTrimmedBottom (3.f).translated (0, pressed ? 2.f : 0.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d1e20), body.getX(), body.getY(), juce::Colour (0xff101112), body.getX(), body.getBottom(), false));
    g.fillRoundedRectangle (body, 4.f);
    g.setColour (lit ? juce::Colour (0xff5b5e64) : C::keyEdge);
    g.drawRoundedRectangle (body.reduced (0.5f), 4.f, 1.f);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawHorizontalLine ((int) body.getY() + 1, body.getX() + 4, body.getRight() - 4);

    auto in = body.reduced (8.f, 7.f);
    auto top = in.removeFromTop (18.f);
    const auto key = juce::String::charToString (letter);
    ui::paintChip (g, juce::Rectangle<float> (top.getX(), top.getCentreY() - 9.f, ui::chipWidth (key, 18.f), 18.f), key);
    ui::paintLed (g, { top.getRight() - 5.f, top.getCentreY() }, 4.f, C::ledGreen, lit ? 1.f : 0.f);

    in.removeFromTop (5.f);
    auto wave = in.removeFromTop (std::max (30.f, in.getHeight() - 36.f));
    ui::paintRecess (g, wave, 2.f);
    if (! peaks.empty())
    {
        auto w = wave.reduced (3.f, 3.f);
        g.setColour (juce::Colour (0xffc4c6ca));
        const float cy = w.getCentreY(), hh = w.getHeight() * 0.48f;
        for (int x = 0; x < (int) w.getWidth(); ++x)
        {
            const float v = peaks[(size_t) juce::jlimit (0, (int) peaks.size() - 1, (int) ((float) x * (float) peaks.size() / w.getWidth()))];
            const float h = std::max (0.6f, v * hh);
            g.fillRect (w.getX() + x, cy - h, 1.f, 2 * h);
        }
        if (playhead >= 0)
        {
            const float px = w.getX() + playhead * w.getWidth();
            g.setColour (C::print.withAlpha (0.35f)); g.fillRect (px - 2.f, wave.getY() + 1, 5.f, wave.getHeight() - 2);
            g.setColour (C::print); g.fillRect (px - 0.75f, wave.getY() + 1, 1.5f, wave.getHeight() - 2);
        }
    }
    in.removeFromTop (5.f);
    if (pad)
    {
        g.setColour (C::print); g.setFont (ui::Fonts::display (17.f));
        g.drawFittedText (mbstudio::ui::upper (u8 (pad->label)), in.removeFromTop (17.f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (C::printDim); g.setFont (ui::Fonts::label (12.5f));
        g.drawFittedText (juce::String (pad->dur, 2) + " s  " + u8 (pad->sub), in.toNearestInt(), juce::Justification::topLeft, 1, 0.8f);
    }
    else
    {
        g.setColour (C::printDim.withAlpha (0.6f)); g.setFont (ui::Fonts::display (16.f));
        g.drawText ("VUOTO", in.toNearestInt(), juce::Justification::topLeft);
    }
}

// ======================================================================== Editor
SampleForgeEditor::SampleForgeEditor (SampleForgeProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);

    for (auto* b : { &loadBtn, &panicBtn, &origBtn, &halfBtn, &doubleBtn, &resliceBtn, &exportBtn }) addAndMakeVisible (*b);
    panicBtn.getProperties().set ("led", true); panicBtn.getProperties().set ("ledColour", "ffff3b30");
    panicBtn.setTooltip ("Ferma subito tutti i suoni");
    loadBtn.onClick = [this] { chooseFiles(); };
    proc.onRequestLoad = [this] { chooseFiles(); };   // tasto CARICA sul Push 2
    loadBtn.setTooltip ("Carica un brano (mp3, wav, aiff, flac) oppure tutti gli stem insieme");
    panicBtn.onClick = [this] { proc.requestPanic(); panicFlash = 15; heldKeys.clear(); };
    origBtn.getProperties().set ("led", true);
    origBtn.onClick = [this] { proc.playOriginal (proc.isPlayingOriginal() ? -1 : 0); };

    for (int b = 0; b < sf::numBanks; ++b)
    {
        auto& btn = bankBtns[(size_t) b];
        btn.setButtonText (juce::String (bankNames[b]) + "  " + juce::String (b + 1));
        btn.setClickingTogglesState (true);
        btn.setRadioGroupId (1);
        btn.onClick = [this, b] { selectBank (b); };
        addAndMakeVisible (btn);
    }
    for (int i = 0; i < sf::padsPerBank; ++i)
    {
        padViews[(size_t) i] = std::make_unique<PadView> (i, keyLetters[i]);
        padViews[(size_t) i]->onDown = [this] (int idx) { selectedPad = bank * sf::padsPerBank + idx; proc.padDown (selectedPad); repaint (overviewArea); };
        padViews[(size_t) i]->onUp = [this] (int idx) { proc.padUp (bank * sf::padsPerBank + idx); };
        addAndMakeVisible (*padViews[(size_t) i]);
    }

    const char* names[6] = { "VOLUME", "INTONAZ.", "ATTACCO", "DECAY", "SUSTAIN", "RILASCIO" };
    const double ranges[6][3] = { { 0, 1.5, 0.01 }, { -12, 12, 1 }, { 0, 1, 0.005 }, { 0.01, 2, 0.01 }, { 0, 1, 0.01 }, { 0.005, 2, 0.005 } };
    for (int i = 0; i < 6; ++i)
    {
        auto& k = knobs[(size_t) i];
        k.name = names[i];
        k.slider.setSliderStyle (juce::Slider::LinearHorizontal);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 22);
        k.slider.setRange (ranges[i][0], ranges[i][1], ranges[i][2]);
        k.slider.textFromValueFunction = [i] (double v)
        {
            switch (i) { case 0: case 4: return juce::String (juce::roundToInt (v * 100)) + "%"; case 1: return (v > 0 ? "+" : "") + juce::String ((int) v) + " st";
                         case 2: case 5: return juce::String (v, 3) + "s"; default: return juce::String (v, 2) + "s"; }
        };
        k.slider.onValueChange = [this, i]
        {
            auto& s = proc.sampler.settings[(size_t) bank];
            const float v = (float) knobs[(size_t) i].slider.getValue();
            switch (i) { case 0: s.vol = v; break; case 1: s.pitch = v; break; case 2: s.attack = v; break; case 3: s.decay = v; break; case 4: s.sustain = v; break; default: s.release = v; }
        };
        addAndMakeVisible (k.slider);
    }
    modeBox.addItem ("ONE-SHOT", 1); modeBox.addItem ("GATE (TIENI PREMUTO)", 2); modeBox.addItem ("LATCH (LOOP ON/OFF)", 3);
    modeBox.onChange = [this] { proc.sampler.settings[(size_t) bank].mode = modeBox.getSelectedId() - 1; };
    chokeBtn.onClick = [this] { proc.sampler.settings[(size_t) bank].choke = chokeBtn.getToggleState(); };
    addAndMakeVisible (modeBox); addAndMakeVisible (chokeBtn);

    bpmEdit.setInputRestrictions (6, "0123456789.,");
    bpmEdit.setJustification (juce::Justification::centred);
    bpmEdit.setText ("120");
    addAndMakeVisible (bpmEdit);
    auto bpmValue = [this] { return bpmEdit.getText().replaceCharacter (',', '.').getDoubleValue(); };
    bpmEdit.onTextChange = [this, bpmValue] { const double b = bpmValue(); if (b >= 40 && b <= 300) proc.seq.bpm = (float) b; };   // tempo della sequenza
    halfBtn.onClick = [this, bpmValue] { proc.reslice (std::round (bpmValue() / 2 * 100) / 100); };
    doubleBtn.onClick = [this, bpmValue] { proc.reslice (std::round (bpmValue() * 2 * 100) / 100); };
    resliceBtn.onClick = [this, bpmValue] { const double b = bpmValue(); if (b >= 40 && b <= 300) proc.reslice (b); else showToast ("BPM fuori intervallo (40-300)"); };
    halfBtn.setTooltip ("Dimezza il tempo e ritaglia di nuovo"); doubleBtn.setTooltip ("Raddoppia il tempo e ritaglia di nuovo"); resliceBtn.setTooltip (juce::String::fromUTF8 ("Ritaglia i campioni con il BPM scritto. Se il tempo rilevato è il doppio o la metà, usa /2 o x2"));

    bitsBox.addItem ("WAV 24 BIT", 24); bitsBox.addItem ("WAV 16 BIT", 16); bitsBox.setSelectedId (24);
    addAndMakeVisible (bitsBox); addAndMakeVisible (opt432); addAndMakeVisible (optStems);
    exportBtn.onClick = [this] { chooseExport(); };
    optLoop.setToggleState (true, juce::dontSendNotification);
    optLoop.setTooltip ("Aggiunge allo zip il loop della sequenza, reso alla durata esatta delle battute");
    addAndMakeVisible (optLoop);

    // brano di prova e MVSep
    demoBtn.setTooltip ("Genera un brano sintetico (112 BPM, Am-F-C-G) per provare l'app");
    demoBtn.onClick = [this] { proc.loadDemo(); };
    mvsepBtn.getProperties().set ("led", true);
    mvsepBtn.getProperties().set ("ledColour", "ff3ee05c");
    mvsepBtn.setTooltip ("Separazione con MVSep (serve una chiave API e internet): clic per la chiave e il modello");
    mvsepBtn.onClick = [this] { openMvsepSettings(); };
    for (auto* b : { &demoBtn, &mvsepBtn }) addAndMakeVisible (*b);

    // sequenza
    addChildComponent (seqGrid);
    viewPads.onClick = [this] { setSeqView (false); };
    viewSeq.onClick = [this] { setSeqView (true); };
    for (auto* b : { &viewPads, &viewSeq }) { b->getProperties().set ("led", true); b->getProperties().set ("ledColour", "ff3d8bff"); addAndMakeVisible (*b); }
    playBtn.getProperties().set ("led", true); playBtn.getProperties().set ("ledColour", "ff3ee05c");
    playBtn.setTooltip ("Avvia e ferma la sequenza. In una DAW che suona segue il tempo del progetto");
    playBtn.onClick = [this] { const bool on = ! proc.seq.playing.load(); proc.seq.playing = on; if (! on) proc.seq.rec = false; };
    recBtn.getProperties().set ("led", true); recBtn.getProperties().set ("ledColour", "ffff3b30");
    recBtn.setTooltip ("Con la sequenza in moto, i pad che suoni finiscono nella griglia, quantizzati");
    recBtn.onClick = [this] { const bool on = ! proc.seq.rec.load(); proc.seq.rec = on; if (on && ! proc.seq.playing.load()) proc.seq.playing = true; if (on) setSeqView (true); };
    metroBtn.getProperties().set ("led", true); metroBtn.getProperties().set ("ledColour", "ffffb020");
    metroBtn.onClick = [this] { proc.seq.metro = ! proc.seq.metro.load(); };
    for (int i = 1; i <= sf::maxBars; ++i) if (i != 3) barsBox.addItem (juce::String (i), i);
    barsBox.onChange = [this] { proc.seq.bars = barsBox.getSelectedId(); seqGrid.repaint(); };
    quantBox.addItem ("1/16", 1); quantBox.addItem ("1/8", 2); quantBox.addItem ("1/4", 4);
    quantBox.setTooltip ("Quantizzazione della registrazione");
    quantBox.onChange = [this] { proc.seq.quant = quantBox.getSelectedId(); };
    swingSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    swingSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 22);
    swingSlider.setRange (0, 100, 1);
    swingSlider.setTooltip ("Swing: ritarda i passi pari fino a un terzo di passo");
    swingSlider.onValueChange = [this] { proc.seq.swing = (float) swingSlider.getValue(); };
    for (int i = 0; i < sf::maxBars; ++i)
    {
        barBtns[(size_t) i].setButtonText ("BATT. " + juce::String (i + 1));
        barBtns[(size_t) i].getProperties().set ("led", true); barBtns[(size_t) i].getProperties().set ("ledColour", "ffffb020");
        barBtns[(size_t) i].onClick = [this, i] { seqGrid.setBar (i); };
        addChildComponent (barBtns[(size_t) i]);
    }
    muteBankBtn.getProperties().set ("led", true); muteBankBtn.getProperties().set ("ledColour", "ffff3b30");
    muteBankBtn.onClick = [this] { auto& m = proc.seq.mute[(size_t) bank]; m = ! m.load(); seqGrid.repaint(); };
    clearBankBtn.setTooltip ("Svuota la sequenza del banco scelto (SHIFT + clic)");
    clearBankBtn.onClick = [this]
    {
        if (! juce::ModifierKeys::currentModifiers.isShiftDown()) { showToast ("SHIFT + clic per svuotare la sequenza del banco"); return; }
        proc.seq.clearBank (bank); seqGrid.repaint();
    };
    for (auto* c : std::initializer_list<juce::Component*> { &playBtn, &recBtn, &metroBtn, &barsBox, &quantBox, &swingSlider }) addAndMakeVisible (*c);
    for (auto* c : std::initializer_list<juce::Component*> { &muteBankBtn, &clearBankBtn }) addChildComponent (*c);
    barsBox.setSelectedId (proc.seq.bars.load(), juce::dontSendNotification);
    quantBox.setSelectedId (proc.seq.quant.load(), juce::dontSendNotification);
    swingSlider.setValue (proc.seq.swing.load(), juce::dontSendNotification);
    setSeqView (false);

    addAndMakeVisible (ledBtn);
    ledBtn.setToggleState (proc.controllerLedsOn(), juce::dontSendNotification);
    ledBtn.setTooltip ("Mostra lo stato dei pad sui LED di Push, Launchpad o Launchkey collegato");
    ledBtn.onClick = [this] { proc.setControllerLeds (ledBtn.getToggleState()); };
    ledBtn.setTooltip ("LED dei pad sul controller collegato (Push 2 USER, Launchpad Mini MK3, Launchkey)");

    proc.onStateChanged = [this] { refreshFromResult(); };
    proc.onToast = [this] (juce::String s) { showToast (s); };

    setResizable (true, true);
    setResizeLimits (980, 820, 1800, 1400);
    setSize (1160, 900);
    selectBank (0);
    refreshFromResult();
    startTimerHz (30);

    // prova automatica (CI): carica un file e salva una schermata dopo l'analisi
    if (auto f = juce::SystemStats::getEnvironmentVariable ("SF_AUTOLOAD", {}); f.isNotEmpty() && ! proc.hasSong())
    {
        juce::Array<juce::File> files;
        for (auto& s : juce::StringArray::fromTokens (f, ";", "")) files.add (juce::File (s));
        juce::MessageManager::callAsync ([this, files] { proc.loadFiles (files); });
    }

    // regole Apple: VoiceOver e Tab su tutti i controlli, menu standard nell'app Standalone del Mac
    mbstudio::ui::makeAccessible (*this);
    mbstudio::ui::installStandaloneMenu ("https://github.com/mircobi-lab/sample-forge#readme");
}

SampleForgeEditor::~SampleForgeEditor()
{
    proc.onRequestLoad = nullptr;
    proc.onStateChanged = nullptr; proc.onToast = nullptr;
    setLookAndFeel (nullptr);
}

void SampleForgeEditor::selectBank (int b)
{
    proc.uiBank = b;
    for (int i = 0; i < sf::numBanks; ++i) if (i != b) heldKeys.erase (i);
    bank = b;
    bankBtns[(size_t) b].setToggleState (true, juce::dontSendNotification);
    refreshControls();
    auto r = proc.getResult();
    for (int i = 0; i < sf::padsPerBank; ++i)
        padViews[(size_t) i]->setPad (r ? std::shared_ptr<const sf::Pad> (r, r->banks[(size_t) b].pads[(size_t) i].get()) : nullptr);
    seqGrid.setBank (b);
    refreshSeqLabels();
    repaint();
}

void SampleForgeEditor::refreshSeqLabels()
{
    std::array<juce::String, sf::padsPerBank> l;
    if (auto r = proc.getResult())
        for (int i = 0; i < sf::padsPerBank; ++i)
            if (auto pad = r->banks[(size_t) bank].pads[(size_t) i]) l[(size_t) i] = mbstudio::ui::upper (u8 (pad->label));
    seqGrid.setLabels (l);
}

void SampleForgeEditor::setSeqView (bool on)
{
    seqView = on;
    for (auto& pv : padViews) pv->setVisible (! on);
    seqGrid.setVisible (on);
    for (auto& b : barBtns) b.setVisible (on);
    muteBankBtn.setVisible (on); clearBankBtn.setVisible (on);
    viewPads.setToggleState (! on, juce::dontSendNotification);
    viewSeq.setToggleState (on, juce::dontSendNotification);
    if (getWidth() > 0) resized();
    repaint();
}

void SampleForgeEditor::openMvsepSettings()
{
    auto* w = new juce::AlertWindow ("MVSEP", juce::String::fromUTF8 ("Separazione con MVSep: il brano viene inviato a mvsep.com, che restituisce gli stem. "
                                     "Serve una chiave API (dal tuo account su mvsep.com) e internet. La chiave resta solo su questo computer."),
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("key", proc.mvsep.key, "CHIAVE API", true);
    juce::StringArray models, fmts;
    int mi = 0, fi = 0;
    for (int i = 0; i < (int) std::size (sf::mvsepModels); ++i) { models.add (sf::mvsepModels[i].label); if (sf::mvsepModels[i].value == proc.mvsep.model) mi = i; }
    for (int i = 0; i < (int) std::size (sf::mvsepFormats); ++i) { fmts.add (sf::mvsepFormats[i].label); if (sf::mvsepFormats[i].value == proc.mvsep.format) fi = i; }
    w->addComboBox ("model", models, "MODELLO");
    w->addComboBox ("format", fmts, "FORMATO DEGLI STEM");
    w->getComboBoxComponent ("model")->setSelectedItemIndex (mi);
    w->getComboBoxComponent ("format")->setSelectedItemIndex (fi);
    w->addButton ("USA MVSEP", 1);
    w->addButton ("SEPARAZIONE INTERNA", 2);
    w->addButton ("ANNULLA", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SampleForgeEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int res)
    {
        if (safe == nullptr || res == 0) return;
        auto& m = safe->proc.mvsep;
        m.key = w->getTextEditorContents ("key").trim();
        m.model = sf::mvsepModels[juce::jlimit (0, (int) std::size (sf::mvsepModels) - 1, w->getComboBoxComponent ("model")->getSelectedItemIndex())].value;
        m.format = sf::mvsepFormats[juce::jlimit (0, (int) std::size (sf::mvsepFormats) - 1, w->getComboBoxComponent ("format")->getSelectedItemIndex())].value;
        m.enabled = res == 1 && m.key.isNotEmpty();
        m.save();
        safe->showToast (m.enabled ? juce::String ("MVSep attivo: carica un brano e lo separa mvsep.com")
                                   : res == 1 ? juce::String ("Manca la chiave: resta la separazione interna") : juce::String ("Separazione interna (nel computer)"));
    }), true);
}

void SampleForgeEditor::refreshControls()
{
    auto& s = proc.sampler.settings[(size_t) bank];
    const float vals[6] = { s.vol.load(), s.pitch.load(), s.attack.load(), s.decay.load(), s.sustain.load(), s.release.load() };
    for (int i = 0; i < 6; ++i) knobs[(size_t) i].slider.setValue (vals[i], juce::dontSendNotification);
    modeBox.setSelectedId (s.mode.load() + 1, juce::dontSendNotification);
    chokeBtn.setToggleState (s.choke.load(), juce::dontSendNotification);
}

void SampleForgeEditor::refreshFromResult()
{
    auto r = proc.getResult();
    if (r != shown)
    {
        shown = r;
        if (r) bpmEdit.setText (fmtBpm (r->bpm), juce::dontSendNotification);
        selectedPad = -1;
        selectBank (bank);
        refreshSeqLabels();
    }
    const bool ready = r != nullptr;
    for (auto* b : { &halfBtn, &doubleBtn, &resliceBtn, &exportBtn, &origBtn }) b->setEnabled (ready);
    repaint();
}

void SampleForgeEditor::showToast (const juce::String& s)
{
    toastText = s; toastUntil = juce::Time::currentTimeMillis() + 4000; repaint();
}

void SampleForgeEditor::chooseFiles()
{
    chooser = std::make_unique<juce::FileChooser> ("Scegli il brano oppure tutti gli stem insieme", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto files = fc.getResults();
                              if (! files.isEmpty()) proc.loadFiles (files);
                          });
}

void SampleForgeEditor::chooseExport()
{
    auto name = "MBStudio91_SampleForge_" + juce::File::createLegalFileName (proc.getSongName()).replaceCharacter (' ', '_') + ".zip";
    chooser = std::make_unique<juce::FileChooser> ("Salva il pacchetto", juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (name), "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (! f.hasFileExtension ("zip")) f = f.withFileExtension ("zip");
                              proc.exportPack (f, { bitsBox.getSelectedId(), opt432.getToggleState(), optStems.getToggleState(), optLoop.getToggleState() });
                          });
}

void SampleForgeEditor::filesDropped (const juce::StringArray& paths, int, int)
{
    dragOver = false;
    juce::Array<juce::File> files;
    for (auto& p : paths)
    {
        juce::File f (p);
        if (f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a;caf")) files.add (f);
    }
    if (files.isEmpty()) showToast ("Nessun file audio riconosciuto");
    else proc.loadFiles (files);
    repaint();
}

bool SampleForgeEditor::keyPressed (const juce::KeyPress& k)
{
    const auto c = juce::CharacterFunctions::toUpperCase (k.getTextCharacter());
    if (k == juce::KeyPress::spaceKey) { proc.requestPanic(); proc.playOriginal (-1); heldKeys.clear(); return true; }
    if (c >= '1' && c <= '5') { selectBank (c - '1'); return true; }
    for (int i = 0; i < sf::padsPerBank; ++i)
        if (c == keyLetters[i])
        {
            if (! heldKeys.count (i)) { heldKeys.insert (i); selectedPad = bank * sf::padsPerBank + i; proc.padDown (selectedPad); repaint (overviewArea); }
            return true;
        }
    return false;
}

bool SampleForgeEditor::keyStateChanged (bool isKeyDown)
{
    if (isKeyDown) return false;
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
    {
        const int i = *it;
        if (! juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) keyLetters[i])) && ! juce::KeyPress::isKeyCurrentlyDown (keyLetters[i]))
        {
            proc.padUp (bank * sf::padsPerBank + i);
            it = heldKeys.erase (it);
        }
        else ++it;
    }
    return false;
}

void SampleForgeEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (overviewArea.contains (e.getPosition()) && proc.hasSong())
        proc.playOriginal ((e.x - overviewArea.getX()) / (double) overviewArea.getWidth() * proc.getSongDuration());
}

void SampleForgeEditor::timerCallback()
{
    if (const int ctrlBank = proc.uiBank.load(); ctrlBank != bank) selectBank (ctrlBank);   // banco scelto sul controller
    if (const auto name = proc.controllerName(); name.isNotEmpty()) ledBtn.setButtonText ("LED: " + name);
    else ledBtn.setButtonText ("LED CONTROLLER");

    for (int i = 0; i < sf::padsPerBank; ++i)
    {
        const int idx = bank * sf::padsPerBank + i;
        const float ph = proc.sampler.playhead[(size_t) idx].load();
        padViews[(size_t) i]->setPlayhead (ph);
        padViews[(size_t) i]->setLit (ph >= 0 || proc.sampler.latched[(size_t) idx].load());
    }
    playBtn.setToggleState (proc.seq.playing.load(), juce::dontSendNotification);
    recBtn.setToggleState (proc.seq.rec.load(), juce::dontSendNotification);
    metroBtn.setToggleState (proc.seq.metro.load(), juce::dontSendNotification);
    mvsepBtn.setToggleState (proc.mvsep.enabled, juce::dontSendNotification);
    muteBankBtn.setToggleState (proc.seq.mute[(size_t) bank].load(), juce::dontSendNotification);
    for (int i = 0; i < sf::maxBars; ++i) barBtns[(size_t) i].setToggleState (i == seqGrid.getBar(), juce::dontSendNotification);
    if (seqView) seqGrid.repaint();
    const bool orig = proc.isPlayingOriginal();
    origBtn.setToggleState (orig, juce::dontSendNotification);
    origBtn.setButtonText (orig ? "FERMA ORIGINALE" : "ASCOLTA ORIGINALE");
    panicBtn.setToggleState (panicFlash > 0, juce::dontSendNotification);
    if (panicFlash > 0) panicFlash--;
    const auto st = proc.getStatus();
    loadBtn.setEnabled (! st.busy);
    exportBtn.setEnabled (! st.busy && proc.getResult() != nullptr);
    repaint (lcdArea); repaint (overviewArea);
    if (toastUntil > 0 && juce::Time::currentTimeMillis() > toastUntil) { toastUntil = 0; repaint(); }

    static const juce::String shotPath = juce::SystemStats::getEnvironmentVariable ("SF_SCREENSHOT", {});
    if (shotPath.isNotEmpty() && proc.getResult() != nullptr && ! st.busy)
    {
        if (++shotCountdown == 20)
        {
            if (juce::SystemStats::getEnvironmentVariable ("SF_SCREENSHOT_SEQ", {}).isNotEmpty())
            {
                // schermata della vista SEQUENZA: un giro di batteria in moto
                selectBank (0);
                for (int st = 0; st < 16; st += 4) proc.seq.set (0, st, true);
                for (int st = 4; st < 16; st += 8) proc.seq.set (1, st, true);
                for (int st = 2; st < 16; st += 2) proc.seq.set (2, st, true);
                proc.seq.playing = true;
                setSeqView (true);
            }
            else { selectBank (2); proc.padDown (2 * sf::padsPerBank); }   // un loop in play per vedere la linea
        }
        if (shotCountdown == 50)
        {
            juce::File out (shotPath); out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat().writeImageToStream (createComponentSnapshot (getLocalBounds()), os);
            os.flush();
            std::printf ("SCREENSHOT %s\n", out.getFullPathName().toRawUTF8());
            if (auto r = proc.getResult()) { int n = 0; for (auto& b : r->banks) for (auto& p : b.pads) if (p) n++;
                std::printf ("RISULTATO bpm %g key %s pad %d\n", r->bpm, r->key.name.c_str(), n); }
            std::fflush (stdout);
            if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
        }
    }
}

// ------------------------------------------------------------------------ disegno
void SampleForgeEditor::paint (juce::Graphics& g)
{
    ui::paintChassis (g, getLocalBounds());
    ui::paintBrand (g, headerArea.toFloat().withTrimmedRight (670).removeFromTop (34.f), "SAMPLE FORGE");
    g.setColour (C::printDim); g.setFont (ui::Fonts::label (13.f));
    g.drawText ("BRANO DENTRO  >  PACCHETTO DI CAMPIONI FUORI", headerArea.withTrimmedTop (38).withTrimmedRight (670), juce::Justification::topLeft);

    // display
    ui::paintRecess (g, lcdArea.toFloat());
    auto lcd = lcdArea.reduced (14, 10);
    auto r = proc.getResult();
    const auto st = proc.getStatus();
    auto right = lcd.removeFromRight (230);
    g.setColour (C::print); g.setFont (ui::Fonts::thin (46.f));
    auto bpmRow = right.removeFromTop (48);
    g.drawText (r ? fmtBpm (r->bpm) : juce::String ("-"), bpmRow.withTrimmedRight (40), juce::Justification::centredRight);
    g.setColour (C::printDim); g.setFont (ui::Fonts::display (16.f));
    g.drawText ("BPM", bpmRow.removeFromRight (36), juce::Justification::centredRight);
    g.setColour (C::print); g.setFont (ui::Fonts::label (15.f));
    const juce::String song = proc.hasSong() ? proc.getSongName() + "  -  " + juce::String ((int) proc.getSongDuration() / 60) + ":" + juce::String ((int) proc.getSongDuration() % 60).paddedLeft ('0', 2)
                                             : juce::String::fromUTF8 ("NESSUN BRANO CARICATO - TRASCINA QUI UN FILE AUDIO O GLI STEM");
    g.drawFittedText (mbstudio::ui::upper (song), lcd.removeFromTop (22), juce::Justification::centredLeft, 1, 0.85f);
    g.drawText (r ? juce::String::fromUTF8 ("TONALITÀ: ") + u8 (r->key.name) + " (" + mbstudio::ui::upper (u8 (r->key.it)) + ")" : juce::String::fromUTF8 ("TONALITÀ: -"), lcd.removeFromTop (22), juce::Justification::centredLeft);
    juce::StringArray prog;
    if (r) for (auto& c : r->progression) { auto s = u8 (c); if (prog.isEmpty() || prog[prog.size() - 1] != s) prog.add (s); }
    g.setColour (C::printDim); g.setFont (ui::Fonts::label (14.f));
    g.drawFittedText ("Accordi: " + (prog.isEmpty() ? juce::String ("-") : prog.joinIntoString ("  ")), lcd.removeFromTop (20), juce::Justification::centredLeft, 1, 0.9f);
    auto statusRow = lcd.removeFromTop (22);
    g.setColour (C::print); g.setFont (ui::Fonts::label (14.f));
    g.drawFittedText (st.message.isEmpty() ? juce::String ("Pronto. Carica un brano (mp3, wav, aiff, flac) o gli stem separati.") : st.message, statusRow, juce::Justification::centredLeft, 1, 0.9f);
    if (st.busy && st.progress >= 0)
    {
        auto bar = lcdArea.reduced (14, 0).removeFromBottom (12).withHeight (5).toFloat();
        g.setColour (juce::Colour (0xff0d0e0f)); g.fillRoundedRectangle (bar, 2.f);
        auto fill = bar.withWidth (bar.getWidth() * (float) juce::jlimit (0.0, 1.0, st.progress));
        g.setColour (C::ledGreen.withAlpha (0.35f)); g.fillRoundedRectangle (fill.expanded (0, 2), 3.f);
        g.setColour (C::ledGreen); g.fillRoundedRectangle (fill, 2.f);
    }

    // forma d'onda del brano
    ui::paintRecess (g, overviewArea.toFloat());
    const auto& ov = proc.getOverview();
    auto ow = overviewArea.reduced (3, 4).toFloat();
    if (! ov.empty() && proc.getSongDuration() > 0)
    {
        const double dur = proc.getSongDuration();
        if (r)
        {
            g.setColour (C::print.withAlpha (0.08f));
            for (double t = r->beat0; t < dur; t += r->T * 4) g.fillRect ((float) (ow.getX() + t / dur * ow.getWidth()), ow.getY(), 1.f, ow.getHeight());
            if (selectedPad >= 0)
                if (auto pad = r->banks[(size_t) (selectedPad / 8)].pads[(size_t) (selectedPad % 8)])
                {
                    g.setColour (C::ledGreen.withAlpha (0.22f));
                    g.fillRect ((float) (ow.getX() + pad->start / dur * ow.getWidth()), ow.getY(), (float) std::max (2.0, pad->dur / dur * ow.getWidth()), ow.getHeight());
                }
        }
        g.setColour (C::printDim);
        for (int x = 0; x < (int) ow.getWidth(); ++x)
        {
            const float v = ov[(size_t) juce::jlimit (0, (int) ov.size() - 1, (int) ((float) x * (float) ov.size() / ow.getWidth()))];
            const float h = std::max (0.5f, v * ow.getHeight() * 0.46f);
            g.fillRect (ow.getX() + x, ow.getCentreY() - h, 1.f, 2 * h);
        }
        const double op = proc.originalPositionSeconds();
        if (op >= 0) { g.setColour (C::print); g.fillRect ((float) (ow.getX() + op / dur * ow.getWidth()), ow.getY(), 2.f, ow.getHeight()); }
    }
    else
    {
        g.setColour (C::printDim.withAlpha (0.7f)); g.setFont (ui::Fonts::label (14.f));
        g.drawText (juce::String::fromUTF8 ("LA FORMA D'ONDA DEL BRANO APPARIRÀ QUI  -  CLIC PER ASCOLTARE DA QUEL PUNTO"), ow.toNearestInt().reduced (10, 0), juce::Justification::centredLeft);
    }

    // sezioni incise con titolo-chip
    auto section = [&g] (juce::Rectangle<int> area, const juce::String& title)
    {
        ui::paintEngravedLine (g, { (float) area.getX(), (float) area.getY() }, { (float) area.getRight(), (float) area.getY() });
        if (title.isNotEmpty()) ui::paintChip (g, juce::Rectangle<float> ((float) area.getX(), area.getY() + 12.f, ui::chipWidth (title, 20.f), 20.f), title);
    };
    section (padsArea.withX (getLocalBounds().reduced (20).getX()).withWidth (getWidth() - 40).withHeight (2).translated (0, -18), {});
    ui::paintChip (g, bankChipArea.toFloat().withWidth (ui::chipWidth (juce::String ("BANCO ") + bankNames[bank], 22.f)), juce::String ("BANCO ") + bankNames[bank]);
    auto ctrl = controlsArea.withTrimmedTop (36);
    g.setColour (C::print); g.setFont (ui::Fonts::label (14.f));
    for (int i = 0; i < 6; ++i)
        g.drawText (knobs[(size_t) i].name, ctrl.getX(), knobs[(size_t) i].slider.getY(), 74, knobs[(size_t) i].slider.getHeight(), juce::Justification::centredLeft);
    ui::paintEngravedLine (g, { (float) controlsArea.getX() - 14, (float) padsArea.getY() }, { (float) controlsArea.getX() - 14, (float) padsArea.getBottom() });

    section (transportArea, "TEMPO, RITAGLIO E SEQUENZA");
    g.setColour (C::print); g.setFont (ui::Fonts::label (14.f));
    g.drawText ("BPM", bpmEdit.getBounds().translated (-48, 0).withWidth (40), juce::Justification::centredRight);
    g.setColour (C::printDim); g.setFont (ui::Fonts::label (12.f));
    auto labelAbove = [&g] (const juce::Component& c, const juce::String& t) { g.drawText (t, c.getX(), c.getY() - 18, c.getWidth() + 40, 16, juce::Justification::centredLeft); };
    labelAbove (playBtn, "SEQUENZA");
    labelAbove (barsBox, "BATTUTE");
    labelAbove (quantBox, "QUANT REC");
    labelAbove (swingSlider, "SWING");

    section (exportArea, "ESPORTA PACCHETTO");

    // piede
    ui::paintEngravedLine (g, { (float) footerArea.getX(), (float) footerArea.getY() }, { (float) footerArea.getRight(), (float) footerArea.getY() });
    g.setColour (C::printDim); g.setFont (ui::Fonts::label (13.f));
    g.drawFittedText ("TASTI A-K: PAD  -  1-5: BANCHI  -  SPAZIO: STOP  -  MIDI: NOTE 36-75 (C1-D#4)  -  USA SOLO BRANI DI CUI HAI I DIRITTI",
                      footerArea.withTrimmedTop (8).withTrimmedRight (240), juce::Justification::centredLeft, 1, 0.8f);
    ui::paintLogo (g, footerArea.withTrimmedTop (6).removeFromRight (220).toFloat().withHeight (24), false, ui::Imprint::debossed, juce::Justification::right);
}

void SampleForgeEditor::paintOverChildren (juce::Graphics& g)
{
    if (dragOver)
    {
        g.fillAll (juce::Colour (0xe0050506));
        g.setColour (C::printDim); g.drawRect (getLocalBounds().reduced (6), 2);
        g.setColour (C::print); g.setFont (ui::Fonts::display (38.f));
        g.drawText ("RILASCIA IL BRANO O GLI STEM", getLocalBounds(), juce::Justification::centred);
    }
    if (toastUntil > 0)
    {
        g.setFont (ui::Fonts::label (15.f));
        const int w = std::min (getWidth() - 40, 40 + (int) juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), toastText));
        auto r = juce::Rectangle<int> (w, 40).withCentre ({ getWidth() / 2, getHeight() - 60 });
        g.setColour (C::recess); g.fillRoundedRectangle (r.toFloat(), 3.f);
        g.setColour (C::keyEdge); g.drawRoundedRectangle (r.toFloat(), 3.f, 1.f);
        g.setColour (C::print); g.drawFittedText (toastText, r.reduced (14, 0), juce::Justification::centred, 1, 0.8f);
    }
}

void SampleForgeEditor::resized()
{
    auto area = getLocalBounds().reduced (20, 16);
    headerArea = area.removeFromTop (58);
    {
        auto h = headerArea.withTrimmedTop (8).removeFromTop (34);
        panicBtn.setBounds (h.removeFromRight (90));
        h.removeFromRight (8);
        ledBtn.setBounds (h.removeFromRight (150));
        h.removeFromRight (8);
        mvsepBtn.setBounds (h.removeFromRight (90));
        h.removeFromRight (8);
        demoBtn.setBounds (h.removeFromRight (140));
        h.removeFromRight (8);
        loadBtn.setBounds (h.removeFromRight (160));
    }
    area.removeFromTop (10);
    lcdArea = area.removeFromTop (118);
    origBtn.setBounds (lcdArea.getRight() - 14 - 200, lcdArea.getY() + 68, 200, 30);
    area.removeFromTop (8);
    overviewArea = area.removeFromTop (78);
    area.removeFromTop (16);
    {
        auto banks = area.removeFromTop (38);
        const int w = (banks.getWidth() - 4 * 8) / 5;
        for (int b = 0; b < sf::numBanks; ++b) { bankBtns[(size_t) b].setBounds (banks.removeFromLeft (w)); banks.removeFromLeft (8); }
    }
    area.removeFromTop (34);
    footerArea = area.removeFromBottom (40);
    exportArea = area.removeFromBottom (92);
    transportArea = area.removeFromBottom (84);
    area.removeFromBottom (14);
    padsArea = area;
    controlsArea = padsArea.removeFromRight (300);
    padsArea.removeFromRight (28);
    // vista PAD / SEQUENZA: i due tasti stanno sopra l'angolo destro dei pad
    viewSeq.setBounds (padsArea.getRight() - 110, padsArea.getY() - 30, 110, 24);
    viewPads.setBounds (padsArea.getRight() - 196, padsArea.getY() - 30, 80, 24);
    {
        auto top = padsArea.withHeight (28);
        for (auto& b : barBtns) { b.setBounds (top.removeFromLeft (92)); top.removeFromLeft (6); }
        clearBankBtn.setBounds (top.removeFromRight (130)); top.removeFromRight (6);
        muteBankBtn.setBounds (top.removeFromRight (120));
        seqGrid.setBounds (padsArea.withTrimmedTop (34));
    }
    {
        const int gap = 10, cols = 4, rows = 2;
        const int pw = (padsArea.getWidth() - gap * (cols - 1)) / cols, ph = (padsArea.getHeight() - gap * (rows - 1)) / rows;
        for (int i = 0; i < sf::padsPerBank; ++i)
            padViews[(size_t) i]->setBounds (padsArea.getX() + (i % cols) * (pw + gap), padsArea.getY() + (i / cols) * (ph + gap), pw, ph);
    }
    {
        auto c = controlsArea;
        bankChipArea = c.removeFromTop (22).withWidth (180);
        c.removeFromTop (14);
        const int rowH = std::max (28, std::min (36, (c.getHeight() - 44) / 6));
        for (auto& k : knobs) { auto row = c.removeFromTop (rowH); k.slider.setBounds (row.withTrimmedLeft (78)); }
        c.removeFromTop (8);
        auto last = c.removeFromTop (32);
        modeBox.setBounds (last.removeFromLeft (190));
        last.removeFromLeft (10);
        chokeBtn.setBounds (last);
    }
    {
        auto t = transportArea.withTrimmedTop (42).removeFromTop (34);
        t.removeFromLeft (52);
        bpmEdit.setBounds (t.removeFromLeft (90)); t.removeFromLeft (10);
        halfBtn.setBounds (t.removeFromLeft (54)); t.removeFromLeft (6);
        doubleBtn.setBounds (t.removeFromLeft (54)); t.removeFromLeft (6);
        resliceBtn.setBounds (t.removeFromLeft (110));
        t.removeFromLeft (28);
        playBtn.setBounds (t.removeFromLeft (74)); t.removeFromLeft (6);
        recBtn.setBounds (t.removeFromLeft (64)); t.removeFromLeft (6);
        metroBtn.setBounds (t.removeFromLeft (80)); t.removeFromLeft (16);
        barsBox.setBounds (t.removeFromLeft (66)); t.removeFromLeft (10);
        quantBox.setBounds (t.removeFromLeft (80)); t.removeFromLeft (12);
        swingSlider.setBounds (t.removeFromLeft (std::min (200, t.getWidth())));
    }
    {
        auto e = exportArea.withTrimmedTop (44).removeFromTop (34);
        bitsBox.setBounds (e.removeFromLeft (160)); e.removeFromLeft (16);
        opt432.setBounds (e.removeFromLeft (170)); e.removeFromLeft (8);
        optStems.setBounds (e.removeFromLeft (170)); e.removeFromLeft (8);
        optLoop.setBounds (e.removeFromLeft (220));
        exportBtn.setBounds (e.removeFromRight (230));
    }
}
