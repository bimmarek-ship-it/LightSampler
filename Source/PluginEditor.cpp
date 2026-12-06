#include "PluginEditor.h"

using namespace juce;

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

    for (auto* b : { &fileButton, &folderButton, &clearButton })
        addAndMakeVisible (b);

    fileButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Escolha um arquivo de audio", File(),
                                                 "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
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

    clearButton.onClick = [this] { proc.clearInstrument (slot); };
}

void SlotPanel::load (const File& f)
{
    String error;

    if (! proc.loadInstrument (slot, f, error))
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Nao foi possivel carregar", error);
}

void SlotPanel::filesDropped (const StringArray& files, int, int)
{
    if (files.size() > 0)
        load (File (files[0]));
}

void SlotPanel::tick()
{
    float target = jmax (proc.getSlotLevel (slot), shownLevel * 0.85f);
    if (target < 0.003f)
        target = 0.0f;

    const String name = proc.getInstrumentName (slot);

    if (target != shownLevel || name != shownName)
    {
        shownLevel = target;
        shownName = name;
        repaint();
    }
}

void SlotPanel::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (Colour (0xff22262e));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (Colour (0xff3a404c));
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

    auto head = getLocalBounds().reduced (10, 8).removeFromTop (22).withTrimmedRight (26);
    g.setColour (Colour (0xff7f8a9c));
    g.setFont (Font (FontOptions (12.0f)));
    g.drawText (String (slot + 1), head.removeFromLeft (14), Justification::centredLeft);

    g.setColour (shownName.isEmpty() ? Colour (0xff6a7080) : Colours::white);
    g.setFont (Font (FontOptions (15.0f, Font::bold)));
    g.drawText (shownName.isEmpty() ? "- vazio -" : shownName, head, Justification::centredLeft, true);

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
    clearButton.setBounds (getLocalBounds().reduced (8).removeFromTop (22).removeFromRight (22));
    r.removeFromTop (4);

    auto buttons = r.removeFromTop (24);
    fileButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).withTrimmedRight (2));
    folderButton.setBounds (buttons.withTrimmedLeft (2));
    r.removeFromTop (6);

    channel.setBounds (r.removeFromBottom (22));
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
LightSamplerEditor::LightSamplerEditor (LightSamplerProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    for (int i = 0; i < ls::kNumSlots; ++i)
        addAndMakeVisible (panels.add (new SlotPanel (proc, i)));

    master.setSliderStyle (Slider::LinearHorizontal);
    master.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (master);
    masterA = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "master", master);

    setSize (1000, 520);
    startTimerHz (30);
}

void LightSamplerEditor::paint (Graphics& g)
{
    g.fillAll (Colour (0xff14161a));

    g.setColour (Colours::white);
    g.setFont (Font (FontOptions (20.0f, Font::bold)));
    g.drawText ("Light Sampler", 16, 10, 300, 28, Justification::centredLeft);

    g.setColour (Colour (0xff7f8a9c));
    g.setFont (Font (FontOptions (12.0f)));
    g.drawText ("Arraste um arquivo de audio (ou uma pasta C3.wav, F#2.wav...) para um slot",
                300, 10, getWidth() - 316, 28, Justification::centredRight);

    g.setColour (Colour (0xff9aa4b5));
    g.drawText ("Master", 16, getHeight() - 38, 60, 24, Justification::centredLeft);
}

void LightSamplerEditor::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (44);

    auto footer = r.removeFromBottom (44);
    footer.removeFromLeft (80);
    master.setBounds (footer.removeFromLeft (300).reduced (0, 8));

    r.reduce (12, 0);
    const int cellW = r.getWidth() / 4;
    const int cellH = r.getHeight() / 2;

    for (int i = 0; i < panels.size(); ++i)
        panels[i]->setBounds (Rectangle<int> (r.getX() + (i % 4) * cellW, r.getY() + (i / 4) * cellH, cellW, cellH).reduced (4));
}

void LightSamplerEditor::timerCallback()
{
    for (auto* p : panels)
        p->tick();
}
