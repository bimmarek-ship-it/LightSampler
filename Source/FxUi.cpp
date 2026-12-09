#include "FxUi.h"
#include "PluginProcessor.h"

using namespace juce;

//==============================================================================
FxSlotRow::FxSlotRow (PluginHost& h, FxChain& c, int i) : host (h), chain (c), index (i)
{
    for (auto* b : { &nameButton, &editButton, &bypassButton, &removeButton })
        addAndMakeVisible (b);

    bypassButton.setClickingTogglesState (true);
    bypassButton.setColour (TextButton::buttonOnColourId, Colour (0xffd9a13a));
    bypassButton.setColour (TextButton::textColourOnId, Colours::black);

    nameButton.onClick = [this] { showMenu(); };
    editButton.onClick = [this] { chain.showEditor (index); };
    bypassButton.onClick = [this] { chain.setBypassed (index, bypassButton.getToggleState()); };
    removeButton.onClick = [this] { chain.clear (index); };

    tick();
}

void FxSlotRow::paint (Graphics& g)
{
    g.setColour (Colour (0xff7f8a9c));
    g.setFont (Font (FontOptions (12.0f)));
    g.drawText (String (index + 1), getLocalBounds().removeFromLeft (16), Justification::centredLeft);
}

void FxSlotRow::resized()
{
    auto r = getLocalBounds();
    r.removeFromLeft (18);
    removeButton.setBounds (r.removeFromRight (24));
    r.removeFromRight (3);
    bypassButton.setBounds (r.removeFromRight (36));
    r.removeFromRight (3);
    editButton.setBounds (r.removeFromRight (48));
    r.removeFromRight (3);
    nameButton.setBounds (r);
}

void FxSlotRow::tick()
{
    const bool loaded = chain.isLoaded (index);
    const bool missing = chain.isMissing (index);
    String text;

    if (chain.isLoading (index))
        text = "Carregando...";
    else if (loaded)
        text = chain.getName (index);
    else if (missing)
        text = "(nao encontrado) " + chain.getName (index);
    else if (host.isScanning())
        text = "Escaneando plugins " + String (roundToInt (host.getScanProgress() * 100.0f)) + "%";
    else
        text = "- vazio - clique para escolher";

    if (text != shownText)
    {
        shownText = text;
        nameButton.setButtonText (text);
    }

    if (loaded != shownLoaded || missing != shownMissing)
    {
        shownLoaded = loaded;
        shownMissing = missing;
        editButton.setVisible (loaded);
        bypassButton.setVisible (loaded);
        removeButton.setVisible (loaded || missing);
    }

    if (loaded)
        bypassButton.setToggleState (chain.isBypassed (index), dontSendNotification);
}

void FxSlotRow::showMenu()
{
    const auto effects = host.getEffects();
    PopupMenu menu;

    if (chain.isLoaded (index))
    {
        menu.addItem (1, "Abrir janela do plugin");
        menu.addItem (2, "Remover");
        menu.addSeparator();
    }

    if (effects.isEmpty())
    {
        menu.addItem (-1, "(nenhum plugin na lista: escaneie abaixo)", false, false);
    }
    else
    {
        String maker;
        PopupMenu sub;

        for (int i = 0; i < effects.size(); ++i)
        {
            if (i > 0 && effects[i].manufacturerName != maker)
            {
                menu.addSubMenu (maker.isEmpty() ? String ("Outros") : maker, sub);
                sub = PopupMenu();
            }

            maker = effects[i].manufacturerName;
            sub.addItem (1000 + i, effects[i].name);
        }

        menu.addSubMenu (maker.isEmpty() ? String ("Outros") : maker, sub);
    }

    menu.addSeparator();
    menu.addItem (10, "Escanear plugins VST3 (pastas padrao)", ! host.isScanning());
    menu.addItem (11, "Adicionar arquivo .vst3...");

    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&nameButton),
                        [safe = Component::SafePointer<FxSlotRow> (this), effects] (int result)
                        {
                            if (safe == nullptr || result <= 0)
                                return;

                            auto* self = safe.getComponent();

                            if (result >= 1000)
                            {
                                self->chain.load (self->index, effects[result - 1000]);
                            }
                            else if (result == 1)
                            {
                                self->chain.showEditor (self->index);
                            }
                            else if (result == 2)
                            {
                                self->chain.clear (self->index);
                            }
                            else if (result == 10)
                            {
                                self->host.startScan();
                            }
                            else if (result == 11)
                            {
                                self->chooser = std::make_unique<FileChooser> ("Escolha um plugin VST3", File(), "*.vst3");
                                self->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles
                                                                | FileBrowserComponent::canSelectDirectories,
                                                            [safe] (const FileChooser& fc)
                                                            {
                                                                if (safe == nullptr || fc.getResult() == File())
                                                                    return;

                                                                const int found = safe->host.scanFile (fc.getResult());
                                                                AlertWindow::showMessageBoxAsync (
                                                                    found > 0 ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon,
                                                                    "Plugins VST3",
                                                                    found > 0 ? String (found) + " plugin(s) adicionado(s) a lista. Clique no slot para escolher."
                                                                              : "Nenhum plugin VST3 valido (ou ja estava na lista, ou e um instrumento).");
                                                            });
                            }
                        });
}

//==============================================================================
MasterPanel::MasterPanel (LightSamplerProcessor& p) : proc (p)
{
    mode.addItemList (StringArray { "Stereo", "Mono" }, 1);
    addAndMakeVisible (mode);
    modeA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "monomaster", mode);

    scanButton.onClick = [this] { proc.getPluginHost().startScan(); };
    addAndMakeVisible (scanButton);

    for (int i = 0; i < kMasterFxSlots; ++i)
        addAndMakeVisible (rows.add (new FxSlotRow (proc.getPluginHost(), proc.getMasterFx(), i)));
}

void MasterPanel::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (Colour (0xff22262e));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (Colour (0xff3a404c));
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

    g.setColour (Colours::white);
    g.setFont (Font (FontOptions (16.0f, Font::bold)));
    g.drawText ("Master", getLocalBounds().reduced (14, 10).removeFromTop (24), Justification::centredLeft);

    g.setColour (Colour (0xff9aa4b5));
    g.setFont (Font (FontOptions (12.0f)));
    g.drawText ("Saida:", modeLabel, Justification::centredLeft);
    g.drawText ("Efeitos externos (VST3), em serie, do 1 ao " + String (kMasterFxSlots)
                    + " - depois do mix de todos os canais", rowsLabel, Justification::centredLeft);
    g.drawText (scanText, scanInfo, Justification::centredRight);
}

void MasterPanel::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    r.removeFromTop (30);

    auto top = r.removeFromTop (26);
    modeLabel = top.removeFromLeft (50);
    mode.setBounds (top.removeFromLeft (140));
    top.removeFromLeft (20);
    scanButton.setBounds (top.removeFromLeft (170));
    scanInfo = top;

    r.removeFromTop (12);
    rowsLabel = r.removeFromTop (20);
    r.removeFromTop (6);

    for (auto* row : rows)
    {
        row->setBounds (r.removeFromTop (30).withWidth (jmin (r.getWidth(), 620)));
        r.removeFromTop (4);
    }
}

void MasterPanel::tick()
{
    const String text = proc.getPluginHost().isScanning()
                            ? "Escaneando... " + String (roundToInt (proc.getPluginHost().getScanProgress() * 100.0f)) + "%"
                            : String (proc.getPluginHost().getEffects().size()) + " efeitos na lista";

    if (text != scanText)
    {
        scanText = text;
        repaint (scanInfo);
    }

    scanButton.setEnabled (! proc.getPluginHost().isScanning());

    String error;
    if (proc.getMasterFx().takeError (error))
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Efeito do master", error);

    for (auto* row : rows)
        row->tick();
}
