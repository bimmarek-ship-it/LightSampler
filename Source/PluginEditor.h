#pragma once

#include "PluginProcessor.h"

// Um "slot" do rack, parecido com uma faixa de instrumento do Kontakt.
class SlotPanel : public juce::Component,
                  public juce::FileDragAndDropTarget
{
public:
    SlotPanel (LightSamplerProcessor& processor, int slotIndex);

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick(); // chamado pelo timer do editor (nome + medidor)

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void load (const juce::File&);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    LightSamplerProcessor& proc;
    const int slot;

    juce::TextButton fileButton { "Arquivo" }, folderButton { "Pasta" }, clearButton { "X" };
    juce::Slider volume, pan, attack, release;
    juce::ComboBox channel;

    std::unique_ptr<SliderAttachment> volumeA, panA, attackA, releaseA;
    std::unique_ptr<ComboAttachment> channelA;
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<std::pair<juce::String, juce::Rectangle<int>>> labels;
    juce::Rectangle<float> meterArea;
    float shownLevel = 0.0f;
    juce::String shownName;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlotPanel)
};

class LightSamplerEditor : public juce::AudioProcessorEditor,
                           private juce::Timer
{
public:
    explicit LightSamplerEditor (LightSamplerProcessor&);
    ~LightSamplerEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    LightSamplerProcessor& proc;
    juce::OwnedArray<SlotPanel> panels;
    juce::Slider master;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterA;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LightSamplerEditor)
};
