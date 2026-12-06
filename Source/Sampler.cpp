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
}

void Slot::setInstrument (std::shared_ptr<const Instrument> newInstrument)
{
    std::shared_ptr<const Instrument> old;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        old = std::move (instrument);
        instrument = std::move (newInstrument);
    }

    // O instrumento antigo só é liberado aqui (thread de interface), nunca na de áudio:
    // enquanto alguma voz ainda o usa, ele fica guardado em "retired".
    if (old != nullptr)
        retired.push_back (std::move (old));

    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [] (const auto& p) { return p.use_count() == 1; }),
                   retired.end());
}

std::shared_ptr<const Instrument> Slot::getInstrument() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return instrument;
}

void Slot::noteOn (int note, float velocity, float attack, float release)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || instrument == nullptr)
        return;

    const Zone* zone = instrument->findZone (note);
    if (zone == nullptr || zone->data.getNumSamples() < 2)
        return;

    Voice* target = nullptr;
    for (auto& v : voices)
        if (! v.active) { target = &v; break; }

    if (target == nullptr) // sem voz livre: rouba a mais antiga
    {
        target = &voices[0];
        for (auto& v : voices)
            if (v.age < target->age)
                target = &v;
    }

    target->instrument = instrument;
    target->zone = zone;
    target->position = 0.0;
    target->ratio = (zone->sourceRate / sampleRate) * std::pow (2.0, (note - zone->rootNote) / 12.0);
    target->gain = juce::jlimit (0.0f, 1.0f, velocity);
    target->note = note;
    target->age = ++counter;
    target->active = true;
    target->releasing = false;
    target->env.setParameters ({ juce::jmax (0.001f, attack), 0.0f, 1.0f, juce::jmax (0.005f, release) });
    target->env.noteOn();
}

void Slot::noteOff (int note)
{
    for (auto& v : voices)
        if (v.active && ! v.releasing && v.note == note)
        {
            v.releasing = true;
            v.env.noteOff();
        }
}

void Slot::allNotesOff()
{
    for (auto& v : voices)
    {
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

    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        const Zone& z = *v.zone;
        const int len = z.data.getNumSamples();
        const float* d0 = z.data.getReadPointer (0);
        const float* d1 = z.data.getNumChannels() > 1 ? z.data.getReadPointer (1) : nullptr;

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
            const float e = v.env.getNextSample() * v.gain;

            const float outL = s0 * e * gainL;
            const float outR = s1 * e * gainR;
            left[i] += outL;
            right[i] += outR;
            peak = juce::jmax (peak, std::abs (outL), std::abs (outR));

            v.position += v.ratio;

            if (! v.env.isActive())
            {
                v.active = false;
                v.instrument.reset();
                break;
            }
        }
    }

    level.store (peak);
}
} // namespace ls
