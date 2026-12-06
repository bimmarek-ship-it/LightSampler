#pragma once

#include "Common.h"

// Motor do sampler: pensado para gastar pouca CPU.
//  - sem DSP pesado (só interpolação linear + envelope ADSR simples)
//  - 16 vozes por slot, tudo pré-alocado (nada de new/delete na thread de áudio)
//  - amostras ficam na RAM (troca RAM por CPU baixa)

namespace ls
{
constexpr int kNumSlots = 8;
constexpr int kVoicesPerSlot = 16;

struct Zone
{
    juce::AudioBuffer<float> data;
    double sourceRate = 44100.0;
    int rootNote = 60, lowNote = 0, highNote = 127;
};

struct Instrument
{
    juce::String name, sourcePath;
    std::vector<Zone> zones;

    const Zone* findZone (int note) const noexcept
    {
        for (auto& z : zones)
            if (note >= z.lowNote && note <= z.highNote)
                return &z;
        return nullptr;
    }
};

class Slot
{
public:
    void prepare (double sampleRate);

    // thread de interface
    void setInstrument (std::shared_ptr<const Instrument> newInstrument);
    std::shared_ptr<const Instrument> getInstrument() const;
    void requestPanic() noexcept { panic.store (true); }

    // thread de áudio
    void noteOn (int note, float velocity, float attackSeconds, float releaseSeconds);
    void noteOff (int note);
    void allNotesOff();
    void render (float* left, float* right, int numSamples, float volume, float pan);

    float getLevel() const noexcept { return level.load(); }

private:
    struct Voice
    {
        std::shared_ptr<const Instrument> instrument;
        const Zone* zone = nullptr;
        double position = 0.0, ratio = 1.0;
        float gain = 0.0f;
        int note = -1;
        unsigned age = 0;
        bool active = false, releasing = false;
        juce::ADSR env;
    };

    mutable juce::SpinLock lock;
    std::shared_ptr<const Instrument> instrument;
    std::vector<std::shared_ptr<const Instrument>> retired; // só mexe na thread de interface
    std::array<Voice, kVoicesPerSlot> voices;
    double sampleRate = 44100.0;
    unsigned counter = 0;
    std::atomic<bool> panic { false };
    std::atomic<float> level { 0.0f };
};
} // namespace ls
