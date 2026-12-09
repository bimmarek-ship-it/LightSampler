#pragma once

#include "Common.h"
#include "FxChain.h"
#include "PluginHost.h"

class LightSamplerProcessor;

// Uma linha de efeito: [n] [nome do plugin (clique para escolher)] [Abrir] [Byp] [X]
class FxSlotRow : public juce::Component
{
public:
    FxSlotRow (PluginHost&, FxChain&, int index);

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

private:
    void showMenu();

    PluginHost& host;
    FxChain& chain;
    const int index;
    juce::TextButton nameButton, editButton { "Abrir" }, bypassButton { "Byp" }, removeButton { "X" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shownText;
    bool shownLoaded = false, shownMissing = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxSlotRow)
};

// Secao Master: saida estereo/mono e fila de efeitos do master.
class MasterPanel : public juce::Component
{
public:
    explicit MasterPanel (LightSamplerProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

private:
    LightSamplerProcessor& proc;
    juce::ComboBox mode;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeA;
    juce::TextButton scanButton { "Escanear plugins VST3" };
    juce::OwnedArray<FxSlotRow> rows;
    juce::Rectangle<int> modeLabel, rowsLabel, scanInfo;
    juce::String scanText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterPanel)
};
