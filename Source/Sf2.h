#pragma once

#include "Sampler.h"

namespace ls
{
// Le um preset de um arquivo SoundFont 2 (.sf2). Carrega so as amostras que o preset usa,
// com loop, camadas de velocity, pan e atenuacao. Nao interpreta envelopes, filtros nem
// modulacao do SF2 (o envelope e o do proprio slot).
// progress (opcional) recebe 0..1 enquanto carrega; pode ser lido de outra thread.
std::shared_ptr<Instrument> loadSf2Preset (const juce::File& file, int presetIndex, juce::String& error,
                                           std::atomic<float>* progress = nullptr);
}
