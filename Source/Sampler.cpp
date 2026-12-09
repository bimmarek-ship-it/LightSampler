#include "Sampler.h"

namespace ls
{
void Slot::prepare (double sr)
{
    sampleRate = sr;
    for (auto& v : voices)
    {
        v.env.setSampleRate (sr);
        v.active = false;
        v.instrument.reset();
    }

    sustainDown = false;
    bendFactor = 1.0;
    modDepth = 0.0f;
    modSeen = false;
    volumeRamp = 1.0f;
    lfoPhase = 0.0f;
    setVibrato (vibratoHz, vibratoSemis);
}

void Slot::setVibrato (float hz, float semitones) noexcept
{
    vibratoHz = juce::jlimit (0.1f, 20.0f, hz);
    vibratoSemis = juce::jlimit (0.0f, 4.0f, semitones);
    lfoIncrement = juce::MathConstants<float>::twoPi * vibratoHz / (float) sampleRate;
}

void Slot::setInstrument (std::shared_ptr<const Instrument> newInstrument)
{
    std::shared_ptr<const Instrument> old;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        old = std::move (instrument);
        instrument = std::move (newInstrument);
    }

    // O instrumento antigo so e liberado aqui (thread de interface ou de carga), nunca na de audio:
    // enquanto alguma voz ainda o usa, ele fica guardado em "retired".
    const juce::CriticalSection::ScopedLockType retiredGuard (retiredLock);

    if (old != nullptr)
        retired.push_back (std::move (old));

    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [] (const auto& p) { return p.use_count() == 1; }),
                   retired.end());

    revision.fetch_add (1);
}

std::shared_ptr<const Instrument> Slot::getInstrument() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return instrument;
}

Slot::Voice* Slot::allocateVoice()
{
    for (auto& v : voices)
        if (! v.active)
            return &v;

    Voice* oldest = &voices[0]; // sem voz livre: rouba a mais antiga
    for (auto& v : voices)
        if (v.age < oldest->age)
            oldest = &v;

    return oldest;
}

void Slot::noteOn (int note, float velocity, float attack, float release)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || instrument == nullptr)
        return;

    const int vel = juce::jlimit (1, 127, (int) std::lround (velocity * 127.0f));
    if (countedInstrument != instrument.get())
    {
        noteCount.fill (0);
        countedInstrument = instrument.get();
    }

    const unsigned seqIndex = noteCount[(size_t) juce::jlimit (0, 127, note)]++;

    const Zone* found[kMaxZonesPerNote];
    const int count = instrument->findZones (note, vel, seqIndex, rng.nextFloat(), found, kMaxZonesPerNote);

    for (int k = 0; k < count; ++k)
    {
        const Zone* zone = found[k];

        if (zone->data == nullptr || zone->data->getNumSamples() < 2)
            continue;

        Voice* v = allocateVoice();

        const float angle = (zone->pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi;

        v->instrument = instrument;
        v->zone = zone;
        v->position = 0.0;
        v->ratio = (zone->sourceRate / sampleRate)
                   * std::pow (2.0, ((note - zone->rootNote) + zone->tuneCents / 100.0) / 12.0);
        v->gain = juce::jlimit (0.0f, 1.0f, velocity) * zone->gain;
        v->panL = std::cos (angle) * 1.41421356f;
        v->panR = std::sin (angle) * 1.41421356f;
        v->note = note;
        v->age = ++counter;
        v->active = true;
        v->releasing = false;
        v->sustained = false;
        v->env.setParameters ({ juce::jmax (0.001f, attack), 0.0f, 1.0f, juce::jmax (0.005f, release) });
        v->env.noteOn();
    }
}

void Slot::noteOff (int note)
{
    for (auto& v : voices)
        if (v.active && ! v.releasing && ! v.sustained && v.note == note)
        {
            if (sustainDown)
            {
                v.sustained = true; // solta so quando o pedal subir
            }
            else
            {
                v.releasing = true;
                v.env.noteOff();
            }
        }
}

void Slot::setSustain (bool down)
{
    sustainDown = down;

    if (down)
        return;

    for (auto& v : voices)
        if (v.active && v.sustained)
        {
            v.sustained = false;
            v.releasing = true;
            v.env.noteOff();
        }
}

void Slot::setPitchBend (float semitones)
{
    bendFactor = std::pow (2.0, (double) semitones / 12.0);
}

void Slot::allNotesOff()
{
    for (auto& v : voices)
    {
        v.sustained = false;
        v.active = false;
        v.env.reset();
        v.instrument.reset();
    }
}

void Slot::render (float* left, float* right, int numSamples, float volume, float pan)
{
    if (panic.exchange (false))
        allNotesOff();

    const float angle = (pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi;
    const float gainL = std::cos (angle) * volume * 1.41421356f;
    const float gainR = std::sin (angle) * volume * 1.41421356f;

    float peak = 0.0f;
    const bool vibrato = modMode == 0 && modDepth > 0.001f;
    float mod[kChunk];

    // processa em pedacos para calcular o vibrato (LFO) uma vez por amostra, compartilhado por todas as vozes
    for (int done = 0; done < numSamples; done += kChunk)
    {
        const int n = juce::jmin (kChunk, numSamples - done);

        if (vibrato)
        {
            for (int i = 0; i < n; ++i)
            {
                // 2^(s/12) = e^a com a = ln2 * s / 12; serie de 2a ordem (erro < 0.5 cent ate 2 semitons)
                const float a = 0.0577623f * vibratoSemis * modDepth * std::sin (lfoPhase);
                mod[i] = 1.0f + a + 0.5f * a * a;
                lfoPhase += lfoIncrement;
                if (lfoPhase > juce::MathConstants<float>::twoPi)
                    lfoPhase -= juce::MathConstants<float>::twoPi;
            }
        }

        // modo volume: curva quadratica (0.5 na roda = -12 dB); sem nenhum CC1 recebido fica no maximo,
        // para o slot nao nascer mudo. O ganho muda em rampa dentro do pedaco (sem "zipper").
        const float volumeTarget = modMode == 1 && modSeen ? modDepth * modDepth : 1.0f;
        const float rampStart = volumeRamp;
        volumeRamp = volumeTarget;

        renderChunk (left + done, right + done, n, gainL, gainR, rampStart, volumeTarget,
                     vibrato ? mod : nullptr, peak);
    }

    level.store (peak);
}

void Slot::setModWheel (float amount)
{
    modDepth = juce::jlimit (0.0f, 1.0f, amount);
    modSeen = true;
}

void Slot::renderChunk (float* left, float* right, int numSamples, float gainL, float gainR,
                        float rampStart, float rampEnd, const float* mod, float& peak)
{
    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        const Zone& z = *v.zone;
        const auto& buffer = *z.data;
        const int len = buffer.getNumSamples();
        const float* d0 = buffer.getReadPointer (0);
        const float* d1 = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : nullptr;
        const float vl = gainL * v.panL;
        const float vr = gainR * v.panR;
        const double loopLen = (double) (z.loopEnd - z.loopStart);
        const double step = v.ratio * bendFactor;
        const float rampStep = (rampEnd - rampStart) / (float) numSamples;

        for (int i = 0; i < numSamples; ++i)
        {
            const int p = (int) v.position;

            if (p >= len - 1)
            {
                v.active = false;
                v.instrument.reset();
                break;
            }

            const float frac = (float) (v.position - p);
            const float s0 = d0[p] + (d0[p + 1] - d0[p]) * frac;
            const float s1 = d1 != nullptr ? d1[p] + (d1[p + 1] - d1[p]) * frac : s0;
            const float e = v.env.getNextSample() * v.gain * (rampStart + rampStep * (float) i);

            const float outL = s0 * e * vl;
            const float outR = s1 * e * vr;
            left[i] += outL;
            right[i] += outR;
            peak = juce::jmax (peak, std::abs (outL), std::abs (outR));

            v.position += mod != nullptr ? step * (double) mod[i] : step;

            if (z.loop)
                while (v.position >= (double) z.loopEnd)
                    v.position -= loopLen;

            if (! v.env.isActive())
            {
                v.active = false;
                v.instrument.reset();
                break;
            }
        }
    }
}
} // namespace ls
