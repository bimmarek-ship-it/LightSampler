#pragma once

#include "Common.h"

// Motor do sampler: pensado para gastar pouca CPU.
//  - sem DSP pesado (so interpolacao linear + envelope ADSR simples)
//  - 16 vozes por slot, tudo pre-alocado (nada de new/delete na thread de audio)
//  - amostras ficam na RAM (troca RAM por CPU baixa)

namespace ls
{
constexpr int kNumSlots = 32; // capacidade maxima de canais; o plugin comeca com zero e o usuario adiciona
constexpr int kVoicesPerSlot = 16;
constexpr int kMaxZonesPerNote = 4;
constexpr int kChunk = 256;               // tamanho do pedaco de render (vibrato)
constexpr float kVibratoHz = 5.5f;
constexpr float kVibratoSemitones = 0.5f; // profundidade com o mod wheel no maximo

struct Zone
{
    std::shared_ptr<const juce::AudioBuffer<float>> data; // compartilhado entre zonas (SF2)
    double sourceRate = 44100.0;
    int rootNote = 60, lowNote = 0, highNote = 127, lowVel = 0, highVel = 127;
    float gain = 1.0f;       // linear
    float pan = 0.0f;        // -1..1
    float tuneCents = 0.0f;
    bool loop = false;
    int loopStart = 0, loopEnd = 0; // em amostras, relativos ao inicio de "data"

    // round-robin (SFZ seq_length/seq_position) e aleatorio (lorand/hirand)
    int seqLength = 1, seqPosition = 1;
    float lowRand = 0.0f, highRand = 1.0f;

    juce::String file; // arquivo de origem da amostra (vazio no SF2); usado para salvar o mapping no projeto
    juce::String name; // nome mostrado no Mapping Editor
};

struct Instrument
{
    juce::String name, sourcePath;
    bool custom = false;            // mapping editado no Mapping Editor
    int presetIndex = 0;            // usado por SF2
    juce::StringArray presetNames;  // preenchido para SF2
    std::vector<Zone> zones;

    // seqIndex: quantas vezes essa nota ja foi tocada (0 na primeira); random: sorteio em [0,1)
    int findZones (int note, int velocity, unsigned seqIndex, float random, const Zone** out, int maxOut) const noexcept
    {
        int n = 0;

        for (auto& z : zones)
            if (note >= z.lowNote && note <= z.highNote && velocity >= z.lowVel && velocity <= z.highVel
                && (z.seqLength <= 1 || (int) (seqIndex % (unsigned) z.seqLength) + 1 == z.seqPosition)
                && random >= z.lowRand && random < z.highRand)
            {
                out[n++] = &z;
                if (n >= maxOut)
                    break;
            }

        return n;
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
    unsigned getRevision() const noexcept { return revision.load(); }

    // thread de audio
    void noteOn (int note, float velocity, float attackSeconds, float releaseSeconds);
    void noteOff (int note);
    void allNotesOff();
    void setSustain (bool down);
    void setPitchBend (float semitones);
    void setModWheel (float amount); // 0..1
    void setVibrato (float hz, float semitones) noexcept; // velocidade e profundidade maxima da roda
    void setModMode (int mode) noexcept { modMode = mode; } // 0 = vibrato, 1 = volume, 2 = desligado
    void render (float* left, float* right, int numSamples, float volume, float pan);

    float getLevel() const noexcept { return level.load(); }

private:
    struct Voice
    {
        std::shared_ptr<const Instrument> instrument;
        const Zone* zone = nullptr;
        double position = 0.0, ratio = 1.0;
        float gain = 0.0f, panL = 1.0f, panR = 1.0f;
        int note = -1;
        unsigned age = 0;
        bool active = false, releasing = false, sustained = false;
        juce::ADSR env;
    };

    Voice* allocateVoice();
    void renderChunk (float* left, float* right, int numSamples, float gainL, float gainR,
                      float rampStart, float rampEnd, const float* mod, float& peak);

    mutable juce::SpinLock lock;
    std::shared_ptr<const Instrument> instrument;
    juce::CriticalSection retiredLock;                       // nunca usado na thread de audio
    std::vector<std::shared_ptr<const Instrument>> retired;  // protegido por retiredLock
    std::array<Voice, kVoicesPerSlot> voices;
    double sampleRate = 44100.0;
    unsigned counter = 0;
    std::array<unsigned, 128> noteCount {};       // so thread de audio (round-robin por nota)
    const Instrument* countedInstrument = nullptr; // zera noteCount quando o instrumento troca
    juce::Random rng;
    bool sustainDown = false;     // so thread de audio
    double bendFactor = 1.0;      // so thread de audio
    float modDepth = 0.0f, lfoPhase = 0.0f, lfoIncrement = 0.0f; // so thread de audio
    float vibratoHz = kVibratoHz, vibratoSemis = kVibratoSemitones; // so thread de audio
    int modMode = 0;              // so thread de audio
    bool modSeen = false;         // ja chegou algum CC1? (modo volume so obedece a roda depois disso)
    float volumeRamp = 1.0f;      // ganho do mod wheel no fim do ultimo pedaco
    std::atomic<bool> panic { false };
    std::atomic<float> level { 0.0f };
    std::atomic<unsigned> revision { 0 };
};
// Leva as notas do teclado virtual para o slot escolhido. O note-off sempre volta ao slot
// que recebeu o note-on, mesmo que a selecao mude com a tecla ainda pressionada.
// Usado so na thread de audio.
class KeyboardRouter
{
public:
    KeyboardRouter() { reset(); }
    void reset() { held.fill (-1); }

    // envelope: funcao (int slot) -> std::pair<float attackSeconds, float releaseSeconds>
    template <typename EnvelopeFn>
    void handle (const juce::MidiMessage& m, int target, std::array<Slot, kNumSlots>& slots, EnvelopeFn envelope)
    {
        const bool validTarget = target >= 0 && target < kNumSlots; // -1 = nenhum canal selecionado

        if (m.isNoteOn())
        {
            if (! validTarget)
                return;

            const int note = m.getNoteNumber();

            if (const int previous = held[(size_t) note]; previous >= 0 && previous != target)
                slots[(size_t) previous].noteOff (note); // a tecla ainda soava em outro slot

            held[(size_t) note] = target;
            const auto [attack, release] = envelope (target);
            slots[(size_t) target].noteOn (note, m.getFloatVelocity(), attack, release);
        }
        else if (m.isNoteOff())
        {
            const int note = m.getNoteNumber();

            if (const int slot = held[(size_t) note]; slot >= 0)
            {
                slots[(size_t) slot].noteOff (note);
                held[(size_t) note] = -1;
            }
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            for (int note = 0; note < 128; ++note)
                if (const int slot = held[(size_t) note]; slot >= 0)
                {
                    slots[(size_t) slot].noteOff (note);
                    held[(size_t) note] = -1;
                }
        }
    }

private:
    std::array<int, 128> held;
};
} // namespace ls
