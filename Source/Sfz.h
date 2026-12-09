#pragma once

#include "Sampler.h"

namespace ls
{
// Le um instrumento SFZ (texto) e carrega as amostras que ele referencia.
// Suporta <control> default_path, <global>/<master>/<group>/<region> e os opcodes:
// sample, key, lokey, hikey, pitch_keycenter, lovel, hivel, volume, pan, tune, transpose,
// loop_mode, loop_start, loop_end, seq_length/seq_position (round-robin por nota) e
// lorand/hirand (aleatorio). Ignora offset/end, envelopes, filtros e CCs.
// Regioes trigger=release sao puladas.
// progress (opcional) recebe 0..1 enquanto carrega; pode ser lido de outra thread.
std::shared_ptr<Instrument> loadSfz (const juce::File& file, juce::AudioFormatManager& formats, juce::String& error,
                                     std::atomic<float>* progress = nullptr);
}
