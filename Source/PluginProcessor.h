#pragma once

#include "Common.h"
#include "Sampler.h"
#include "FxChain.h"
#include "PluginHost.h"

class LightSamplerProcessor : public juce::AudioProcessor
{
public:
    LightSamplerProcessor();
    ~LightSamplerProcessor() override;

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

    // Carrega um arquivo (wav, aiff, flac, ogg, mp3, sf2) ou uma pasta
    // (um arquivo por nota: C3.wav, F#2.wav, 60.wav ...). Thread de interface.
    // presetIndex so vale para SF2.
    // Canais: o plugin comeca vazio e o usuario adiciona quantos precisar (ate ls::kNumSlots). Thread de interface.
    bool isChannelActive (int slot) const noexcept { return slot >= 0 && slot < ls::kNumSlots && active[(size_t) slot].load(); }
    int getNumChannels() const noexcept;
    int addChannel();              // devolve o indice do canal criado, ou -1 se chegou no limite
    void removeChannel (int slot); // limpa o instrumento e volta os controles do canal ao padrao
    unsigned getChannelsRevision() const noexcept { return channelsRevision.load(); }

    bool loadInstrument (int slot, const juce::File& fileOrFolder, juce::String& error, int presetIndex = 0);
    void clearInstrument (int slot);

    // Mesma coisa, mas em segundo plano (a interface nao trava). Erros ficam
    // guardados e sao lidos depois com takeLoadError().
    void loadInstrumentAsync (int slot, const juce::File& fileOrFolder, int presetIndex = 0);
    bool isSlotLoading (int slot) const noexcept { return loading[(size_t) slot].load() > 0; }
    float getLoadProgress (int slot) const noexcept { return loadProgress[(size_t) slot].load(); } // 0..1
    bool takeLoadError (int slot, juce::String& message);

    struct SlotInfo
    {
        juce::String name, sourcePath;
        juce::StringArray presets;
        int presetIndex = 0;
    };

    SlotInfo getSlotInfo (int slot) const;
    // Mapping Editor (chamar da thread da interface). Toda edicao troca o instrumento por uma copia nova.
    std::shared_ptr<const ls::Instrument> getInstrument (int slot) const { return isValidIndex (slot) ? slots[(size_t) slot].getInstrument() : nullptr; }
    void editZones (int slot, const std::function<void (std::vector<ls::Zone>&)>& edit);
    void updateZone (int slot, int index, const ls::Zone& zone);
    void removeZone (int slot, int index);
    void fillZoneGaps (int slot);
    // Le os arquivos em segundo plano e cria uma zona por arquivo, uma tecla cada, a partir de startNote.
    void addZonesFromFilesAsync (int slot, juce::Array<juce::File> files, int startNote);

    unsigned getSlotRevision (int slot) const noexcept { return isValidIndex (slot) ? slots[(size_t) slot].getRevision() : 0u; }

    // Teclado virtual: toca so o slot escolhido, ignorando o filtro de canal MIDI do slot.
    juce::MidiKeyboardState keyboardState;
    void setKeyboardSlot (int slot) noexcept { keyboardSlot.store (juce::jlimit (-1, ls::kNumSlots - 1, slot)); }
    int getKeyboardSlot() const noexcept { return keyboardSlot.load(); }

    // Quais notas (0..127) o instrumento carregado no slot realmente cobre.
    std::bitset<128> getSlotCoverage (int slot) const;
    float getSlotLevel (int slot) const noexcept { return isValidIndex (slot) ? slots[(size_t) slot].getLevel() : 0.0f; }

    // Efeitos externos (VST3): uma fila por canal e uma no master. Thread de interface.
    PluginHost& getPluginHost() noexcept { return pluginHost; }
    FxChain& getChannelFx (int slot) noexcept { return *channelFx[(size_t) slot]; }
    FxChain& getMasterFx() noexcept { return *masterFx; }

    static int parseNoteFromName (const juce::String& stem);

    juce::AudioProcessorValueTreeState apvts;

private:
    static bool isValidIndex (int slot) noexcept { return slot >= 0 && slot < ls::kNumSlots; }
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi (const juce::MidiMessage&);
    void handleKeyboardMidi (const juce::MidiMessage&);
    void installInstrument (int slot, std::shared_ptr<const ls::Instrument> instrument);
    bool loadMappingXml (int slot, const juce::String& xmlText, juce::String& error);

    struct SlotParams
    {
        std::atomic<float>* volume = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* release = nullptr;
        std::atomic<float>* channel = nullptr;
        std::atomic<float>* modMode = nullptr;
    };

    std::array<ls::Slot, ls::kNumSlots> slots;
    std::array<std::atomic<bool>, ls::kNumSlots> active;
    std::atomic<unsigned> channelsRevision { 0 };
    std::array<SlotParams, ls::kNumSlots> params;
    std::atomic<float>* masterParam = nullptr;
    std::atomic<int> keyboardSlot { -1 };
    ls::KeyboardRouter keyboardRouter;     // so thread de audio
    juce::MidiBuffer keyboardMidi;         // pre-alocado em prepareToPlay
    std::atomic<float>* vibRateParam = nullptr;
    std::atomic<float>* vibDepthParam = nullptr;
    float lastMaster = 0.8f;

    juce::AudioFormatManager formats;

    PluginHost pluginHost;                                    // antes das filas: e destruido depois delas
    std::array<std::unique_ptr<FxChain>, ls::kNumSlots> channelFx;
    std::unique_ptr<FxChain> masterFx;
    juce::AudioBuffer<float> channelBuffers;                  // 2 canais por canal do rack, so para os que tem efeito
    std::atomic<float>* monoParam = nullptr;

    juce::CriticalSection loadLock, errorLock, editLock;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::array<juce::String, ls::kNumSlots> loadErrors;
    std::array<std::atomic<int>, ls::kNumSlots> loading;
    std::array<std::atomic<float>, ls::kNumSlots> loadProgress;
    juce::ThreadPool loader { 1 }; // declarado por ultimo: e destruido primeiro

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LightSamplerProcessor)
};
