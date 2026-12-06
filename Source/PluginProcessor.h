#pragma once

#include "Common.h"
#include "Sampler.h"

class LightSamplerProcessor : public juce::AudioProcessor
{
public:
    LightSamplerProcessor();
    ~LightSamplerProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Light Sampler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Carrega um arquivo de áudio (1 zona para o teclado todo) ou uma pasta
    // (um arquivo por nota: C3.wav, F#2.wav, 60.wav ...). Thread de interface.
    bool loadInstrument (int slot, const juce::File& fileOrFolder, juce::String& error);
    void clearInstrument (int slot);
    juce::String getInstrumentName (int slot) const;
    float getSlotLevel (int slot) const noexcept { return slots[(size_t) slot].getLevel(); }

    static int parseNoteFromName (const juce::String& stem);

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi (const juce::MidiMessage&);

    struct SlotParams
    {
        std::atomic<float>* volume = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* release = nullptr;
        std::atomic<float>* channel = nullptr;
    };

    std::array<ls::Slot, ls::kNumSlots> slots;
    std::array<SlotParams, ls::kNumSlots> params;
    std::atomic<float>* masterParam = nullptr;
    float lastMaster = 0.8f;

    juce::AudioFormatManager formats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LightSamplerProcessor)
};
