#pragma once

#include "Sampler.h"

// Logica do Mapping Editor sem nada de interface (para poder ser testada sozinha).
namespace ls::mapping
{
enum class DragMode { none, move, left, right, top, bottom };

// Zona resultante de arrastar "start" por deltaNotes (teclas) e deltaVelocity (valores de velocity,
// positivo = para cima). Mover desloca teclas e velocity juntos e a nota raiz acompanha as teclas;
// as bordas mudam so a faixa correspondente.
Zone applyDrag (const Zone& start, DragMode mode, int deltaNotes, int deltaVelocity);

// Estica as zonas ate se encontrarem (a divisa fica no meio entre as notas raiz), separadamente
// para cada camada de velocity. Zonas com a mesma raiz numa camada ficam como estao.
void fillGaps (std::vector<Zone>& zones);

// Texto XML do mapping para guardar no projeto. Vazio se o instrumento nao foi editado
// ou se alguma zona nao tem arquivo de origem (SF2).
juce::String serialize (const Instrument& inst);

// Reconstroi o instrumento lendo de novo os arquivos de audio. Devolve nullptr (e "error") se o
// XML for invalido ou se nenhum dos arquivos existir mais.
std::shared_ptr<Instrument> deserialize (const juce::String& xmlText, juce::AudioFormatManager& formats,
                                         juce::String& error);

std::shared_ptr<juce::AudioBuffer<float>> readAudio (const juce::File& file, juce::AudioFormatManager& formats,
                                                     double& sampleRate);

bool isAudioFile (const juce::File& file);
} // namespace ls::mapping
