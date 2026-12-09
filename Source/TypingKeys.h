#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <string>

// Teclado do computador como piano (estilo "piano roll" das DAWs).
// Fileira de baixo: Z S X D C V G B H N J M , L .   -> base + 0 ... 14
// Fileira de cima:  Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P -> base + 12 ... 28
// So usa teclas que sao as mesmas em layouts US e ABNT2 (letras, digitos, virgula e ponto).
namespace ls::typing
{
struct Key
{
    int code;     // codigo de tecla do JUCE (letras em maiusculo, digitos e pontuacao em ASCII)
    int semitone; // distancia da nota base
};

inline constexpr std::array<Key, 32> keys { {
    { 'Z', 0 },  { 'S', 1 },  { 'X', 2 },  { 'D', 3 },  { 'C', 4 },  { 'V', 5 },  { 'G', 6 },  { 'B', 7 },
    { 'H', 8 },  { 'N', 9 },  { 'J', 10 }, { 'M', 11 }, { ',', 12 }, { 'L', 13 }, { '.', 14 },
    { 'Q', 12 }, { '2', 13 }, { 'W', 14 }, { '3', 15 }, { 'E', 16 }, { 'R', 17 }, { '5', 18 }, { 'T', 19 },
    { '6', 20 }, { 'Y', 21 }, { '7', 22 }, { 'U', 23 }, { 'I', 24 }, { '9', 25 }, { 'O', 26 }, { '0', 27 },
    { 'P', 28 },
} };

inline constexpr int maxBase = 96; // base + 28 + folga ainda cabe em 127

inline int clampBase (int base) { return std::clamp ((base / 12) * 12, 0, maxBase); }

// Nota base que centraliza as ~2,3 oitavas do teclado do PC na regiao que o instrumento cobre.
inline int baseForCoverage (const std::bitset<128>& coverage, int fallback = 48)
{
    int first = -1, last = -1;

    for (int n = 0; n < 128; ++n)
        if (coverage.test ((size_t) n))
        {
            if (first < 0) first = n;
            last = n;
        }

    if (first < 0)
        return fallback;

    return clampBase ((((first + last) / 2) / 12) * 12 - 12);
}

// Convencao do projeto: C3 = nota MIDI 60.
inline std::string noteName (int note)
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return std::string (names[((note % 12) + 12) % 12]) + std::to_string (note / 12 - 2);
}
} // namespace ls::typing
