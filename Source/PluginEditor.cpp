#include "PluginEditor.h"
#include "TypingKeys.h"

using namespace juce;

static_assert (ls::typing::keys.size() == 32, "typingPlaying em PluginEditor.h precisa ter o tamanho da tabela de teclas");

//==============================================================================
SlotPanel::SlotPanel (LightSamplerProcessor& p, int index)
    : proc (p), slot (index)
{
    auto setup = [this] (Slider& s, Slider::SliderStyle style)
    {
        s.setSliderStyle (style);
        s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (s);
    };

    setup (volume, Slider::LinearVertical);
    setup (pan, Slider::RotaryVerticalDrag);
    setup (attack, Slider::RotaryVerticalDrag);
    setup (release, Slider::RotaryVerticalDrag);

    const String i (index);
    volumeA = std::make_unique<SliderAttachment> (proc.apvts, "vol" + i, volume);
    panA = std::make_unique<SliderAttachment> (proc.apvts, "pan" + i, pan);
    attackA = std::make_unique<SliderAttachment> (proc.apvts, "atk" + i, attack);
    releaseA = std::make_unique<SliderAttachment> (proc.apvts, "rel" + i, release);

    channel.addItem ("Omni", 1);
    for (int c = 1; c <= 16; ++c)
        channel.addItem ("Canal " + String (c), c + 1);
    addAndMakeVisible (channel);
    channelA = std::make_unique<ComboAttachment> (proc.apvts, "ch" + i, channel);

    modBox.addItemList (StringArray { "Roda: Vibrato", "Roda: Volume", "Roda: Nada" }, 1);
    addAndMakeVisible (modBox);
    modA = std::make_unique<ComboAttachment> (proc.apvts, "mw" + i, modBox);

    for (auto* b : { &fileButton, &folderButton, &removeButton })
        addAndMakeVisible (b);

    fxButton.setClickingTogglesState (true);
    fxButton.setColour (TextButton::buttonOnColourId, Colour (0xffff9f2e));
    fxButton.setColour (TextButton::textColourOnId, Colours::black);
    fxButton.onClick = [this] { fxShown = fxButton.getToggleState(); applyMode(); };
    addAndMakeVisible (fxButton);

    for (int i = 0; i < kChannelFxSlots; ++i)
    {
        fxRows[(size_t) i] = std::make_unique<FxSlotRow> (proc.getPluginHost(), proc.getChannelFx (slot), i);
        addChildComponent (*fxRows[(size_t) i]);
    }

    // lista de presets (so aparece para SF2 com mais de um preset)
    addChildComponent (presetBox);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();

        if (idx >= 0 && shownPath.isNotEmpty())
            proc.loadInstrumentAsync (slot, File (shownPath), idx);
    };

    fileButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Escolha um arquivo de audio ou SoundFont", File(),
                                                 "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.sf2;*.sfz");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [this] (const FileChooser& fc)
                              {
                                  if (fc.getResult().existsAsFile())
                                      load (fc.getResult());
                              });
    };

    folderButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Escolha uma pasta (C3.wav, F#2.wav, 60.wav...)", File());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [this] (const FileChooser& fc)
                              {
                                  if (fc.getResult().isDirectory())
                                      load (fc.getResult());
                              });
    };

    removeButton.onClick = [this] { if (onRemove) onRemove(); };
}

void SlotPanel::applyMode()
{
    for (auto* c : std::initializer_list<Component*> { &volume, &pan, &attack, &release, &channel, &modBox })
        c->setVisible (! fxShown);

    presetBox.setVisible (! fxShown && presetWanted);

    for (auto& row : fxRows)
        row->setVisible (fxShown);

    fxButton.setToggleState (fxShown, dontSendNotification);
    resized();
    repaint();
}

void SlotPanel::load (const File& f)
{
    if (onSelect)
        onSelect(); // o slot que acabou de receber um instrumento passa a ser o do teclado

    proc.loadInstrumentAsync (slot, f);
}

void SlotPanel::setSelected (bool shouldBeSelected)
{
    if (selected != shouldBeSelected)
    {
        selected = shouldBeSelected;
        repaint();
    }
}

void SlotPanel::filesDropped (const StringArray& files, int, int)
{
    if (files.size() > 0)
        load (File (files[0]));
}

void SlotPanel::tick()
{
    bool needRepaint = false;
    const unsigned revision = proc.getSlotRevision (slot);

    if (revision != shownRevision)
    {
        shownRevision = revision;
        const auto info = proc.getSlotInfo (slot);
        shownName = info.name;
        shownPath = info.sourcePath;

        if (info.presets != shownPresets)
        {
            shownPresets = info.presets;
            presetBox.clear (dontSendNotification);
            presetBox.addItemList (shownPresets, 1);
        }

        presetBox.setSelectedItemIndex (info.presetIndex, dontSendNotification);

        const bool show = shownPresets.size() > 1;
        if (show != presetWanted)
        {
            presetWanted = show;
            applyMode();
        }

        needRepaint = true;
    }

    auto& fx = proc.getChannelFx (slot);

    if (fx.getRevision() != shownFxRevision)
    {
        shownFxRevision = fx.getRevision();
        const int n = fx.getNumLoaded();
        fxButton.setButtonText (n > 0 ? "FX " + String (n) : String ("FX"));
    }

    if (fxShown)
        for (auto& row : fxRows)
            row->tick();

    String fxError;
    if (fx.takeError (fxError))
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Efeito do canal " + String (slot + 1), fxError);

    const bool loadingNow = proc.isSlotLoading (slot);
    if (loadingNow != shownLoading)
    {
        shownLoading = loadingNow;
        needRepaint = true;
    }

    const float progressNow = loadingNow ? proc.getLoadProgress (slot) : 0.0f;
    if (std::abs (progressNow - shownProgress) > 0.004f || (! loadingNow && shownProgress != 0.0f))
    {
        shownProgress = progressNow;
        needRepaint = true;
    }

    String loadError;
    if (proc.takeLoadError (slot, loadError))
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Nao foi possivel carregar", loadError);
        shownRevision = 0xffffffffu; // reatualiza a lista de presets com o que esta realmente carregado
    }

    float target = jmax (proc.getSlotLevel (slot), shownLevel * 0.85f);
    if (target < 0.003f)
        target = 0.0f;

    if (target != shownLevel)
    {
        shownLevel = target;
        needRepaint = true;
    }

    if (needRepaint)
        repaint();
}

void SlotPanel::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (Colour (0xff22262e));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (selected ? Colour (0xffff9f2e) : Colour (0xff3a404c));
    g.drawRoundedRectangle (bounds, 6.0f, selected ? 2.0f : 1.0f);

    auto head = getLocalBounds().reduced (10, 8).removeFromTop (22).withTrimmedRight (76);
    g.setColour (Colour (0xff7f8a9c));
    g.setFont (Font (FontOptions (12.0f)));
    g.drawText (String (slot + 1), head.removeFromLeft (14), Justification::centredLeft);

    g.setColour (shownLoading ? Colours::orange : (shownName.isEmpty() ? Colour (0xff6a7080) : Colours::white));
    g.setFont (Font (FontOptions (15.0f, Font::bold)));
    g.drawText (shownLoading ? "Carregando " + String (roundToInt (shownProgress * 100.0f)) + "%"
                             : (shownName.isEmpty() ? String ("- vazio -") : shownName),
                head, Justification::centredLeft, true);

    if (shownLoading)
    {
        auto bar = getLocalBounds().toFloat().reduced (10.0f, 0.0f).withTop (34.0f).withHeight (3.0f);
        g.setColour (Colour (0xff12141a));
        g.fillRoundedRectangle (bar, 1.5f);
        g.setColour (Colours::orange);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, shownProgress)), 1.5f);
    }

    g.setColour (Colour (0xff12141a));
    g.fillRoundedRectangle (meterArea, 2.0f);

    const float h = meterArea.getHeight() * jlimit (0.0f, 1.0f, shownLevel);
    g.setColour (shownLevel > 0.9f ? Colours::orangered : Colour (0xff4fd17a));
    g.fillRect (meterArea.withTop (meterArea.getBottom() - h));

    g.setColour (Colour (0xff9aa4b5));
    g.setFont (Font (FontOptions (11.0f)));
    for (auto& [text, r] : labels)
        g.drawText (text, r, Justification::centred);
}

void SlotPanel::resized()
{
    auto r = getLocalBounds().reduced (8);

    r.removeFromTop (22);
    auto headRow = getLocalBounds().reduced (8).removeFromTop (22);
    removeButton.setBounds (headRow.removeFromRight (22));
    headRow.removeFromRight (4);
    fxButton.setBounds (headRow.removeFromRight (48));
    r.removeFromTop (4);

    auto buttons = r.removeFromTop (24);
    fileButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).withTrimmedRight (2));
    folderButton.setBounds (buttons.withTrimmedLeft (2));
    r.removeFromTop (6);

    if (fxShown)
    {
        for (auto& row : fxRows)
        {
            row->setBounds (r.removeFromTop (30));
            r.removeFromTop (6);
        }

        meterArea = {};
        labels.clear();
        return;
    }

    if (presetBox.isVisible())
    {
        presetBox.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
    }

    channel.setBounds (r.removeFromBottom (22));
    r.removeFromBottom (4);
    modBox.setBounds (r.removeFromBottom (22));
    r.removeFromBottom (4);

    auto left = r.removeFromLeft (52);
    meterArea = left.removeFromRight (8).toFloat().reduced (0.0f, 4.0f);
    volume.setBounds (left.withTrimmedBottom (14));
    labels.clear();
    labels.emplace_back ("Vol", left.removeFromBottom (14));

    r.removeFromLeft (6);
    const int w = r.getWidth() / 3;

    auto place = [this, &r, w] (Slider& s, const String& text, bool last)
    {
        auto cell = last ? r : r.removeFromLeft (w);
        labels.emplace_back (text, cell.removeFromBottom (14));
        s.setBounds (cell);
    };

    place (pan, "Pan", false);
    place (attack, "Atq", false);
    place (release, "Lib", true);
}

//==============================================================================
void CoverageKeyboard::drawWhiteNote (int note, Graphics& g, Rectangle<float> area, bool isDown, bool isOver,
                                      Colour lineColour, Colour textColour)
{
    MidiKeyboardComponent::drawWhiteNote (note, g, area, isDown, isOver, lineColour, textColour);

    if (note < 0 || note > 127 || ! coverage.test ((size_t) note))
    {
        g.setColour (Colour (0xb8141a22)); // tecla sem amostra: escurecida
        g.fillRect (area);
    }
}

void CoverageKeyboard::drawBlackNote (int note, Graphics& g, Rectangle<float> area, bool isDown, bool isOver,
                                      Colour noteFillColour)
{
    MidiKeyboardComponent::drawBlackNote (note, g, area, isDown, isOver, noteFillColour);

    if (note < 0 || note > 127 || ! coverage.test ((size_t) note))
    {
        g.setColour (Colour (0xcc14161a));
        g.fillRect (area);
    }
}

LightSamplerEditor::LightSamplerEditor (LightSamplerProcessor& p)
    : AudioProcessorEditor (&p), proc (p), keyboard (p.keyboardState), mapping (p), masterPanel (p)
{
    rackView.setViewedComponent (&rack, false);
    rackView.setScrollBarsShown (true, false);
    rackView.setScrollBarThickness (10);
    addAndMakeVisible (rackView);

    addButton.setColour (TextButton::buttonColourId, Colour (0xffff9f2e));
    addButton.setColour (TextButton::textColourOffId, Colours::black);
    addButton.onClick = [this] { addChannelClicked(); };
    addAndMakeVisible (addButton);

    slotBox.setTextWhenNothingSelected ("(nenhum canal)");
    slotBox.onChange = [this]
    {
        const int id = slotBox.getSelectedId();

        if (id > 0 && id - 1 != selectedSlot)
            selectSlot (id - 1);
    };
    addAndMakeVisible (slotBox);

    mappingButton.setClickingTogglesState (true);
    mappingButton.setColour (TextButton::buttonOnColourId, Colour (0xffff9f2e));
    mappingButton.setColour (TextButton::textColourOnId, Colours::black);
    mappingButton.onClick = [this] { setMappingShown (mappingButton.getToggleState()); };
    addAndMakeVisible (mappingButton);
    addChildComponent (mapping);

    masterButton.setClickingTogglesState (true);
    masterButton.setColour (TextButton::buttonOnColourId, Colour (0xffff9f2e));
    masterButton.setColour (TextButton::textColourOnId, Colours::black);
    masterButton.onClick = [this] { setMasterShown (masterButton.getToggleState()); };
    addAndMakeVisible (masterButton);
    addChildComponent (masterPanel);

    typingPlaying.fill (-1);
    setWantsKeyboardFocus (true);
    keyboard.setWantsKeyboardFocus (false); // o mapeamento de teclas fica na janela, nao no componente
    keyboard.clearKeyMappings();

    keyboard.setKeyWidth (18.0f);
    keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, Colour (0xccff9f2e));
    keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, Colour (0x55ff9f2e));
    addAndMakeVisible (keyboard);

    master.setSliderStyle (Slider::LinearHorizontal);
    master.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (master);
    masterA = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "master", master);

    for (auto* s : { &vibRate, &vibDepth })
    {
        s->setSliderStyle (Slider::LinearHorizontal);
        s->setTextBoxStyle (Slider::TextBoxRight, false, 64, 20);
        addAndMakeVisible (s);
    }

    vibRate.setTextValueSuffix (" Hz");
    vibDepth.setTextValueSuffix (" st");
    vibRate.setNumDecimalPlacesToDisplay (1);
    vibDepth.setNumDecimalPlacesToDisplay (2);
    vibRateA = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "vibrate", vibRate);
    vibDepthA = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "vibdepth", vibDepth);

    syncChannels();
    setSize (1000, 692);
    startTimerHz (30);
}

LightSamplerEditor::~LightSamplerEditor()
{
    proc.keyboardState.allNotesOff (1); // nao deixa tecla presa se a janela fechar com o mouse apertado
}

bool LightSamplerEditor::updateTypingKeys (bool allowStart)
{
    const auto mods = ModifierKeys::getCurrentModifiers();
    const bool shortcutHeld = mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown(); // nao rouba atalhos
    bool changed = false;

    for (size_t i = 0; i < ls::typing::keys.size(); ++i)
    {
        const bool down = ! shortcutHeld && KeyPress::isKeyCurrentlyDown (ls::typing::keys[i].code);

        if (down && typingPlaying[i] < 0 && allowStart)
        {
            const int note = typingBase + ls::typing::keys[i].semitone;

            if (note <= 127)
            {
                proc.keyboardState.noteOn (1, note, (float) typingVelocity / 127.0f);
                typingPlaying[i] = note; // guarda a nota: mudar a oitava com a tecla apertada nao a deixa presa
                changed = true;
            }
        }
        else if (! down && typingPlaying[i] >= 0)
        {
            proc.keyboardState.noteOff (1, typingPlaying[i], 0.0f);
            typingPlaying[i] = -1;
            changed = true;
        }
    }

    return changed;
}

bool LightSamplerEditor::keyStateChanged (bool)
{
    return updateTypingKeys (true);
}

bool LightSamplerEditor::keyPressed (const KeyPress& key)
{
    int newBase = typingBase, newVelocity = typingVelocity;

    if (key == KeyPress::leftKey)       newBase -= 12;
    else if (key == KeyPress::rightKey) newBase += 12;
    else if (key == KeyPress::upKey)    newVelocity += 10;
    else if (key == KeyPress::downKey)  newVelocity -= 10;
    else return false;

    typingBase = ls::typing::clampBase (newBase);
    typingVelocity = jlimit (10, 127, newVelocity);
    repaint (typingInfoRect);
    return true;
}

void LightSamplerEditor::selectSlot (int index)
{
    selectedSlot = proc.isChannelActive (index) ? index : -1;
    proc.setKeyboardSlot (selectedSlot);

    for (int j = 0; j < ls::kNumSlots; ++j)
        if (panels[(size_t) j] != nullptr)
            panels[(size_t) j]->setSelected (j == selectedSlot);

    if (selectedSlot >= 0)
        slotBox.setSelectedId (selectedSlot + 1, dontSendNotification);
    else
        slotBox.setSelectedId (0, dontSendNotification);

    mappingButton.setEnabled (selectedSlot >= 0);

    if (selectedSlot < 0 && mappingShown)
        setMappingShown (false);

    keyboardIdentity = instrumentIdentity();
    refreshKeyboard (true);

    if (mappingShown)
        mapping.setSlot (selectedSlot);

    if (selectedSlot >= 0 && panels[(size_t) selectedSlot] != nullptr)
        rackView.setViewPosition (rackView.getViewPositionX(),
                                  jlimit (0, jmax (0, rack.getHeight() - rackView.getHeight()),
                                          panels[(size_t) selectedSlot]->getY() - 4));
}

void LightSamplerEditor::addChannelClicked()
{
    const int index = proc.addChannel();

    if (index < 0)
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Limite de canais",
                                          "O maximo e " + String (ls::kNumSlots) + " canais.");
        return;
    }

    syncChannels();
    selectSlot (index);
}

void LightSamplerEditor::requestRemove (int slot)
{
    auto doRemove = [this, slot] { proc.removeChannel (slot); }; // o timer percebe e tira o painel

    if (proc.getInstrument (slot) == nullptr)
    {
        doRemove();
        return;
    }

    const auto name = proc.getSlotInfo (slot).name;
    AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Remover canal " + String (slot + 1),
                                  "Remover o canal " + String (slot + 1) + (name.isNotEmpty() ? " (" + name + ")" : String())
                                      + "? O instrumento e o mapping dele serao descartados.",
                                  "Remover", "Cancelar", this,
                                  ModalCallbackFunction::create ([safe = Component::SafePointer<LightSamplerEditor> (this), slot] (int result)
                                  {
                                      if (result == 1 && safe != nullptr)
                                          safe->proc.removeChannel (slot);
                                  }));
}

void LightSamplerEditor::syncChannels()
{
    channelsRevision = proc.getChannelsRevision();

    slotBox.clear (dontSendNotification);

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        auto& panel = panels[(size_t) i];

        if (proc.isChannelActive (i))
        {
            if (panel == nullptr)
            {
                panel = std::make_unique<SlotPanel> (proc, i);
                panel->onSelect = [this, i] { selectSlot (i); };
                panel->onRemove = [this, i] { requestRemove (i); };
                rack.addAndMakeVisible (*panel);
            }

            slotBox.addItem ("Canal " + String (i + 1), i + 1);
        }
        else if (panel != nullptr)
        {
            panel.reset();
        }
    }

    addButton.setEnabled (proc.getNumChannels() < ls::kNumSlots);

    if (! proc.isChannelActive (selectedSlot))
    {
        int next = -1;

        for (int i = 0; i < ls::kNumSlots && next < 0; ++i)
            if (proc.isChannelActive (i))
                next = i;

        selectSlot (next);
    }
    else
    {
        selectSlot (selectedSlot);
    }

    layoutRack();
    repaint();
}

void LightSamplerEditor::layoutRack()
{
    const int cols = 4, panelH = 246;
    const int width = rackView.getMaximumVisibleWidth();
    const int cellW = jmax (1, width / cols);
    int n = 0;

    for (auto& panel : panels)
        if (panel != nullptr)
        {
            panel->setBounds (Rectangle<int> ((n % cols) * cellW, (n / cols) * panelH, cellW, panelH).reduced (4));
            ++n;
        }

    rack.setSize (width, jmax (1, (n + cols - 1) / cols) * panelH);
}

String LightSamplerEditor::instrumentIdentity() const
{
    // muda quando o instrumento do slot e outro (arquivo, preset); editar zonas nao muda
    if (selectedSlot < 0)
        return {};

    const auto info = proc.getSlotInfo (selectedSlot);
    return info.sourcePath + "|" + String (info.presetIndex) + "|" + info.name;
}

void LightSamplerEditor::setMappingShown (bool show)
{
    mappingShown = show;
    mappingButton.setToggleState (show, dontSendNotification);

    if (show && masterShown)
    {
        masterShown = false;
        masterButton.setToggleState (false, dontSendNotification);
    }

    updateViews();

    if (show)
        mapping.setSlot (selectedSlot);
}

void LightSamplerEditor::setMasterShown (bool show)
{
    masterShown = show;
    masterButton.setToggleState (show, dontSendNotification);

    if (show && mappingShown)
    {
        mappingShown = false;
        mappingButton.setToggleState (false, dontSendNotification);
    }

    updateViews();
    repaint();
}

void LightSamplerEditor::updateViews()
{
    rackView.setVisible (! mappingShown && ! masterShown);
    mapping.setVisible (mappingShown);
    masterPanel.setVisible (masterShown);
}

void LightSamplerEditor::refreshKeyboard (bool scrollToInstrument)
{
    keyboardRevision = proc.getSlotRevision (selectedSlot);
    const auto coverage = proc.getSlotCoverage (selectedSlot);
    keyboard.setCoverage (coverage);

    if (! scrollToInstrument || coverage.none())
        return;

    // o teclado do PC passa a tocar na regiao em que o instrumento tem amostras
    typingBase = ls::typing::baseForCoverage (coverage, typingBase);
    repaint (typingInfoRect);

    int first = 0;
    while (first < 127 && ! coverage.test ((size_t) first))
        ++first;

    // instrumento que cobre o teclado todo: mostra a regiao central em vez das notas graves
    keyboard.setLowestVisibleKey (coverage.count() > 100 ? 36 : first - (first % 12));
}

void LightSamplerEditor::paint (Graphics& g)
{
    g.fillAll (Colour (0xff14161a));

    g.setColour (Colours::white);
    g.setFont (Font (FontOptions (20.0f, Font::bold)));
    g.drawText ("Light Sampler", 16, 10, 300, 28, Justification::centredLeft);

    g.setColour (Colour (0xff7f8a9c));
    g.setFont (Font (FontOptions (12.0f)));
    g.drawText ("Arraste WAV, MP3, SF2, SFZ ou pasta para um canal",
                560, 10, getWidth() - 576, 28, Justification::centredRight);

    if (proc.getNumChannels() == 0 && ! mappingShown && ! masterShown)
    {
        g.setColour (Colour (0xff7f8a9c));
        g.setFont (Font (FontOptions (16.0f)));
        g.drawFittedText ("Nenhum canal ainda.\nClique em \"+ Adicionar canal\" para criar o primeiro\n"
                          "e arraste um arquivo ou pasta de amostras para ele.",
                          emptyHintArea, Justification::centred, 4);
    }

    g.setColour (Colour (0xff9aa4b5));
    g.drawText ("Master", 16, getHeight() - 38, 60, 24, Justification::centredLeft);
    g.drawText ("Teclado no canal:", keyboardLabel, Justification::centredLeft);

    g.setFont (Font (FontOptions (11.0f)));
    g.drawText ("Teclado do PC: Z a M = " + String (ls::typing::noteName (typingBase))
                    + ", Q a I = " + String (ls::typing::noteName (typingBase + 12))
                    + " | setas: oitava e velocidade (" + String (typingVelocity) + ")",
                typingInfoRect, Justification::centredLeft, true);
    g.setFont (Font (FontOptions (12.0f)));
    g.drawText ("Vibrato vel.", vibRateLabel, Justification::centredLeft);
    g.drawText ("Vibrato prof.", vibDepthLabel, Justification::centredLeft);
}

void LightSamplerEditor::resized()
{
    auto r = getLocalBounds();
    addButton.setBounds (getLocalBounds().removeFromTop (44).withTrimmedLeft (180).withWidth (170).reduced (0, 8));
    masterButton.setBounds (getLocalBounds().removeFromTop (44).withTrimmedLeft (360).withWidth (110).reduced (0, 8));
    r.removeFromTop (44);

    auto footer = r.removeFromBottom (44);

    auto keyboardBar = r.removeFromBottom (112);
    auto buttonRow = keyboardBar.removeFromTop (30).reduced (12, 2);
    keyboardLabel = buttonRow.removeFromLeft (118);

    slotBox.setBounds (buttonRow.removeFromLeft (130));

    mappingButton.setBounds (buttonRow.removeFromRight (140));
    buttonRow.removeFromLeft (10);
    typingInfoRect = buttonRow;

    keyboardBar.removeFromTop (2);
    keyboard.setBounds (keyboardBar.reduced (12, 0));

    footer.removeFromLeft (80);
    master.setBounds (footer.removeFromLeft (300).reduced (0, 8));
    footer.removeFromLeft (24);
    vibRateLabel = footer.removeFromLeft (92);
    vibRate.setBounds (footer.removeFromLeft (190).reduced (0, 10));
    footer.removeFromLeft (12);
    vibDepthLabel = footer.removeFromLeft (92);
    vibDepth.setBounds (footer.removeFromLeft (190).reduced (0, 10));

    r.reduce (12, 0);
    mapping.setBounds (r);
    emptyHintArea = r;
    masterPanel.setBounds (r);
    rackView.setBounds (r);
    layoutRack();
}

void LightSamplerEditor::timerCallback()
{
    if (! focusRequested && isShowing())
    {
        focusRequested = true;
        grabKeyboardFocus(); // para o teclado do PC funcionar sem precisar clicar antes
    }

    updateTypingKeys (false); // solta teclas que foram liberadas sem avisar (janela perdeu o foco)

    if (mappingShown)
        mapping.refresh();

    if (masterShown)
        masterPanel.tick();

    if (proc.getChannelsRevision() != channelsRevision)
        syncChannels();

    if (proc.getSlotRevision (selectedSlot) != keyboardRevision)
    {
        // so rola o teclado e reposiciona o teclado do PC quando o instrumento e outro;
        // editar zonas no Mapping Editor atualiza so as teclas escurecidas
        const auto identity = instrumentIdentity();
        const bool differentInstrument = identity != keyboardIdentity;
        keyboardIdentity = identity;
        refreshKeyboard (differentInstrument);
    }
    for (auto& p : panels)
        if (p != nullptr)
            p->tick();
}
