#pragma once

#include "FxUi.h"
#include "MappingEditor.h"
#include "PluginProcessor.h"

// Um "slot" do rack, parecido com uma faixa de instrumento do Kontakt.
class SlotPanel : public juce::Component,
                  public juce::FileDragAndDropTarget
{
public:
    SlotPanel (LightSamplerProcessor& processor, int slotIndex);

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick(); // chamado pelo timer do editor (nome, presets e medidor)

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int, int) override;
    void mouseDown (const juce::MouseEvent&) override { if (onSelect) onSelect(); }

    void setSelected (bool shouldBeSelected);
    std::function<void()> onSelect; // clique no painel (ou carga de instrumento) seleciona o slot
    std::function<void()> onRemove; // botao X: remover o canal

private:
    void load (const juce::File&);
    void applyMode(); // alterna entre os controles do canal e os slots de efeito
    bool selected = false;
    bool fxShown = false, presetWanted = false;
    unsigned shownFxRevision = 0xffffffffu;
    juce::TextButton fxButton { "FX" };
    std::array<std::unique_ptr<FxSlotRow>, kChannelFxSlots> fxRows;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    LightSamplerProcessor& proc;
    const int slot;

    juce::TextButton fileButton { "Arquivo" }, folderButton { "Pasta" }, removeButton { "X" };
    juce::Slider volume, pan, attack, release;
    juce::ComboBox channel, modBox, presetBox;

    std::unique_ptr<SliderAttachment> volumeA, panA, attackA, releaseA;
    std::unique_ptr<ComboAttachment> channelA, modA;
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<std::pair<juce::String, juce::Rectangle<int>>> labels;
    juce::Rectangle<float> meterArea;
    float shownLevel = 0.0f;
    bool shownLoading = false;
    float shownProgress = 0.0f;
    unsigned shownRevision = 0xffffffffu;
    juce::String shownName, shownPath;
    juce::StringArray shownPresets;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlotPanel)
};

// Teclado virtual que escurece as teclas que o instrumento carregado nao cobre.
class CoverageKeyboard : public juce::MidiKeyboardComponent
{
public:
    explicit CoverageKeyboard (juce::MidiKeyboardState& state)
        : juce::MidiKeyboardComponent (state, juce::MidiKeyboardComponent::horizontalKeyboard) {}

    void setCoverage (const std::bitset<128>& newCoverage)
    {
        coverage = newCoverage;
        repaint();
    }

    void drawWhiteNote (int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                        juce::Colour lineColour, juce::Colour textColour) override;
    void drawBlackNote (int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                        juce::Colour noteFillColour) override;

private:
    std::bitset<128> coverage;
};

class LightSamplerEditor : public juce::AudioProcessorEditor,
                           private juce::Timer
{
public:
    explicit LightSamplerEditor (LightSamplerProcessor&);
    ~LightSamplerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Teclado do computador (ver TypingKeys.h). Funciona quando a janela do plugin recebe as teclas;
    // alguns hosts nao repassam teclado ao plugin.
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void mouseDown (const juce::MouseEvent&) override { grabKeyboardFocus(); }

private:
    void timerCallback() override;
    void selectSlot (int index);
    void syncChannels();     // cria/remove paineis conforme os canais do processador
    void layoutRack();
    void addChannelClicked();
    void requestRemove (int slot);
    void refreshKeyboard (bool scrollToInstrument);
    void setMappingShown (bool show);
    juce::String instrumentIdentity() const;
    bool updateTypingKeys (bool allowStart); // true se alguma nota mudou

    std::array<int, 32> typingPlaying; // nota que cada tecla do PC esta tocando (-1 = solta)
    int typingBase = 48;
    int typingVelocity = 100;
    bool focusRequested = false;
    juce::Rectangle<int> typingInfoRect;

    LightSamplerProcessor& proc;
    std::array<std::unique_ptr<SlotPanel>, ls::kNumSlots> panels; // so existe painel para canal ativo
    juce::Component rack;
    juce::Viewport rackView;
    juce::TextButton addButton { "+ Adicionar canal" };
    juce::ComboBox slotBox;
    unsigned channelsRevision = 0xffffffffu;
    juce::Rectangle<int> emptyHintArea;
    CoverageKeyboard keyboard;
    MappingEditor mapping;
    juce::TextButton mappingButton { "Mapping Editor" };
    juce::TextButton masterButton { "Master" };
    MasterPanel masterPanel;
    bool masterShown = false;
    void setMasterShown (bool show);
    void updateViews();
    bool mappingShown = false;
    juce::String keyboardIdentity;
    juce::Rectangle<int> keyboardLabel;
    int selectedSlot = -1;
    unsigned keyboardRevision = 0xffffffffu;
    juce::Slider master, vibRate, vibDepth;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterA, vibRateA, vibDepthA;
    juce::Rectangle<int> vibRateLabel, vibDepthLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LightSamplerEditor)
};
