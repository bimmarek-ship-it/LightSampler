# Light Sampler

Sampler leve para Windows (VST3 + standalone), com rack de 8 slots no estilo Kontakt.

## Como compilar (Windows)

Precisa de Visual Studio 2022 (carga "Desenvolvimento para desktop com C++") e CMake.

```
cmake -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
```

O CMake baixa o JUCE 8.0.4 sozinho. Se você já tem o JUCE em disco:
`cmake -B build -DJUCE_PATH=C:/caminho/JUCE`

Resultado em `build/LightSampler_artefacts/Release/` (pastas `VST3` e `Standalone`).
Copie o `.vst3` para `C:\Program Files\Common Files\VST3`.

## Como usar

- Arraste um arquivo de áudio para um slot: ele é espalhado pelo teclado inteiro (nota raiz C3 = 60).
- Arraste uma pasta com um arquivo por nota: `C3.wav`, `F#2.wav`, `Bb4.wav` ou `60.wav`
  (aceita prefixo, ex. `Piano_C#3.wav`). Cada arquivo cobre a faixa até o meio do caminho para o vizinho.
- Cada slot tem volume, pan, ataque, liberação e canal MIDI (Omni ou 1–16), então dá para tocar
  8 instrumentos ao mesmo tempo em canais diferentes.
- O estado (parâmetros e caminhos dos instrumentos) é salvo no projeto da DAW.

## Por que é leve

- Só interpolação linear + envelope ADSR por voz; sem efeitos, sem filtro, sem time-stretch.
- 16 vozes por slot, tudo pré-alocado; nada de alocação na thread de áudio.
- As amostras ficam inteiras na RAM (troca memória por CPU baixa; sem streaming do disco).

## Limitações atuais

- Sem pedal de sustain, pitch bend ou mod wheel.
- Sem loop de amostra, sem camadas de velocity, sem round-robin.
- Carregar instrumentos grandes trava a interface por alguns segundos.
- Formatos: WAV, AIFF, FLAC, OGG (MP3 depende da plataforma).

JUCE é GPLv3/comercial: se for distribuir o plugin, confira a licença.
