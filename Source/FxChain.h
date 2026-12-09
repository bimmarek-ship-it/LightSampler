#pragma once

#include "Common.h"
#include "PluginHost.h"

constexpr int kChannelFxSlots = 4;  // efeitos por canal
constexpr int kMasterFxSlots = 8;   // efeitos no master

// Uma fila de efeitos externos (VST3) em serie. Tudo e estereo (2 entradas, 2 saidas).
// Metodos marcados "interface" so na thread de interface; process() so na thread de audio.
class FxChain
{
public:
    FxChain (PluginHost&, int numSlots);
    ~FxChain();

    int size() const noexcept { return (int) slots.size(); }

    // audio
    void prepare (double sampleRate, int blockSize);
    void process (juce::AudioBuffer<float>& stereo);
    bool hasAny() const noexcept { return anyActive.load(); } // algum efeito carregado e fora de bypass

    // interface
    void load (int slot, const juce::PluginDescription&);
    void clear (int slot);
    void clearAll();
    void showEditor (int slot);
    void setBypassed (int slot, bool bypassed);

    bool isLoaded (int slot) const;
    bool isLoading (int slot) const;
    bool isMissing (int slot) const; // plugin do projeto que nao foi encontrado neste computador
    bool isBypassed (int slot) const;
    juce::String getName (int slot) const;
    int getNumLoaded() const;
    unsigned getRevision() const noexcept { return revision.load(); }
    bool takeError (juce::String& message);

    juce::String saveState() const;                  // vazio se nao houver nenhum efeito
    void restoreState (const juce::String& xmlText); // mantem os plugins que ja estao carregados

private:
    class Window;

    struct Slot
    {
        std::unique_ptr<juce::AudioPluginInstance> instance;
        std::unique_ptr<Window> window;
        juce::PluginDescription description;
        juce::String name, missingXml;
        std::atomic<bool> bypass { false };
        std::atomic<int> generation { 0 };
        std::atomic<bool> loading { false };
    };

    bool valid (int slot) const noexcept { return slot >= 0 && slot < (int) slots.size(); }
    void startLoad (int slot, const juce::PluginDescription&, const juce::String& stateBase64, bool bypass, bool fromRestore);
    void finishInstall (int slot, std::unique_ptr<juce::AudioPluginInstance> instance, const juce::PluginDescription&,
                        const juce::String& stateBase64, bool bypass);
    bool configureStereo (juce::AudioPluginInstance&, juce::String& error) const;
    juce::String slotXml (int slot) const;
    void updateActive();
    void setError (const juce::String&);

    PluginHost& host;
    std::vector<std::unique_ptr<Slot>> slots;
    juce::CriticalSection lock; // protege so a troca do ponteiro da instancia; o audio usa tryEnter
    juce::MidiBuffer midi;
    double sampleRate = 44100.0;
    int blockSize = 512;
    std::atomic<bool> anyActive { false };
    std::atomic<unsigned> revision { 0 };
    juce::CriticalSection errorLock;
    juce::String lastError;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxChain)
};
