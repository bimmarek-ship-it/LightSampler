# Light Sampler

Sampler leve para Windows (VST3 + standalone), com rack de canais no estilo Kontakt. O plugin abre **vazio**: você adiciona quantos canais precisar (até 32).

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

- **Canais:** clique em **+ Adicionar canal** (no topo) para criar um canal; arraste o arquivo para ele. O **X** do painel remove o canal (pede confirmação se houver instrumento). A lista de canais existentes é salva no projeto; projetos antigos mantêm só os slots que tinham instrumento.
- Arraste um arquivo de áudio (WAV, MP3, FLAC, OGG, AIFF) para um slot: ele é espalhado pelo teclado inteiro (nota raiz C3 = 60).
- Arraste uma pasta com um arquivo por nota: `C3.wav`, `F#2.wav`, `Bb4.wav` ou `60.wav`
  (aceita prefixo, ex. `Piano_C#3.wav`). Cada arquivo cobre a faixa até o meio do caminho para o vizinho.
- Arraste um SoundFont (.sf2): se tiver vários presets, aparece uma lista no slot para escolher. Loops, camadas de velocity, pan e atenuação do SF2 são respeitados; filtros, envelopes e modulação do SF2 não (o envelope é o do slot).
- Arraste um instrumento SFZ (.sfz): as amostras são lidas das pastas que o próprio arquivo indica (`default_path`, `sample=`). Suporta key/lokey/hikey/pitch_keycenter, lovel/hivel, volume, pan, tune, transpose e loop_mode. Ignora offset/end, envelopes, filtros e CCs; regiões `trigger=release` são puladas. Round-robin (`seq_length`/`seq_position`, contado por nota) e aleatório (`lorand`/`hirand`) funcionam.
- MIDI: pedal de sustain (CC64), pitch bend (±2 semitons) e mod wheel (CC1) funcionam em todos os slots. O que a roda faz é escolhido em cada slot (caixa "Roda"): **Vibrato** (velocidade de 0,5 a 12 Hz e profundidade de 0 a 2 semitons, ajustáveis no rodapé; padrão 5,5 Hz e ±0,5 semitom; valem para todos os slots), **Volume** (curva quadrática: roda no meio = −12 dB, no zero = mudo; enquanto nenhum CC1 chegar, o slot toca em volume cheio) ou **Nada**.
- **Efeitos externos (VST3):** o Light Sampler não tem efeitos próprios (continua enxuto), mas hospeda os seus plugins VST3.
  - Em cada canal, o botão **FX** troca os controles do painel por **4 slots de efeito** (o botão mostra quantos estão carregados). Clique num slot vazio para escolher o plugin, **Abrir** mostra a janela dele, **Byp** faz bypass, **X** remove.
  - Botão **Master** (no topo): **Saída Stereo/Mono** (mono soma L+R no fim da cadeia) e **8 slots de efeito** que processam o mix de todos os canais, antes do volume master.
  - A lista de plugins vem de **Escanear plugins VST3** (pastas padrão do Windows) ou **Adicionar arquivo .vst3...**; fica salva em `%APPDATA%/LightSampler/plugins.xml`. Só aparecem efeitos (instrumentos são filtrados). O escaneamento roda em segundo plano; um plugin que travar o escaneamento é ignorado nas próximas vezes.
  - Os plugins e o estado deles (presets/ajustes) são salvos no projeto. Se um plugin do projeto não existir no computador, o slot mostra "(nao encontrado)" e o estado é preservado.
  - Limites: tudo é estéreo; plugins que exigem outra configuração de canais são recusados; **não há compensação de latência** (plugins com latência, como limiters lookahead, atrasam só o canal em que estão); canais sem efeito não têm custo extra.
- **Teclado virtual** (parte de baixo da janela): escolha o canal na caixa ao lado de "Teclado no canal" ou clicando no painel do slot (carregar um instrumento num slot também o seleciona) e toque com o mouse. O teclado toca só o slot escolhido, ignorando o canal MIDI dele. As teclas que o instrumento não cobre ficam escurecidas, e ao trocar de slot ou carregar um instrumento o teclado rola para a região em que ele toca.
- **Teclado do computador:** com a janela do plugin em foco, a fileira **Z S X D C V G B H N J M , L .** toca a partir de uma nota base e a fileira **Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P** toca uma oitava acima (letras = teclas brancas, números e S D G H J L = pretas). As setas ← → mudam a oitava e ↑ ↓ a velocidade (10 a 127). A nota base vai para o meio da região que o instrumento cobre sempre que você troca de slot ou carrega algo; o texto ao lado dos botões de slot mostra a base atual. Ctrl/Alt/Cmd apertados não tocam nota (não atrapalha atalhos). Em alguns hosts o teclado do computador não chega ao plugin; nesse caso use o mouse.
- **Mapping Editor** (botão "Mapping Editor" na barra do teclado; edita o slot selecionado): grade parecida com a do Kontakt, teclas na horizontal e velocity na vertical, cada zona é um retângulo e o triângulo branco marca a nota raiz.
  - Arraste um ou mais arquivos de áudio (WAV, MP3, FLAC, OGG, AIFF) para a tecla desejada: nasce uma zona só naquela tecla, com a raiz nela. Vários arquivos vão para teclas seguidas, em ordem de nome.
  - Clique numa zona para selecionar. Arraste o corpo para mover (a raiz acompanha), as bordas esquerda/direita para mudar a faixa de teclas e as de cima/baixo para a faixa de velocity (camadas). Delete ou "Remover zona" apaga.
  - "Preencher lacunas" estica as zonas até se encontrarem (a divisa fica no meio entre as raízes), por camada de velocity, para as teclas vizinhas tocarem a mesma amostra mais grave/aguda.
  - Barra de informações: faixa de teclas e de velocity da zona, e controles de raiz, volume, pan, afinação (±12 semitons) e loop. Os botões − e + mudam o zoom; a barra de rolagem desloca a grade.
  - Funciona também sobre um instrumento carregado (pasta de WAVs, SFZ ou SF2): a primeira edição o transforma em mapping editado.
  - O mapping editado é salvo no projeto da DAW junto com o caminho de cada áudio (os arquivos precisam continuar nos mesmos lugares). Em instrumentos vindos de SF2 as edições não são salvas, porque as amostras ficam dentro do .sf2.
- Cada slot tem volume, pan, ataque, liberação e canal MIDI (Omni ou 1–16), então dá para tocar
  vários instrumentos ao mesmo tempo em canais diferentes.
- Instrumentos carregam em segundo plano (o slot mostra "Carregando N%" com uma barra de progresso); erros aparecem numa janela de aviso.
- O estado (parâmetros e caminhos dos instrumentos) é salvo no projeto da DAW.

## Por que é leve

- Só interpolação linear + envelope ADSR por voz; sem efeitos, sem filtro, sem time-stretch.
- 16 vozes por slot, tudo pré-alocado; nada de alocação na thread de áudio.
- As amostras ficam inteiras na RAM (troca memória por CPU baixa; sem streaming do disco).

## Limitações atuais

- Round-robin só no SFZ; WAV/MP3 não têm loop.
- Arquivos NKI (Kontakt) não são lidos: o formato é fechado e muitas vezes criptografado. Converta para SFZ/SF2 ou exporte as amostras em WAV.
- Formatos: WAV, AIFF, FLAC, OGG, MP3, SF2 e SFZ.

JUCE é GPLv3/comercial: se for distribuir o plugin, confira a licença.

## ASIO / ASIO4ALL (versão Standalone)

O JUCE só enxerga drivers ASIO se for compilado com o **ASIO SDK da Steinberg**, que não acompanha o JUCE (veja a licença dele no site de desenvolvedores da Steinberg). Para habilitar:

1. Baixe o ASIO SDK e coloque a pasta dele em `ASIOSDK/` na raiz do repositório (precisa existir `ASIOSDK/common/asio.h`), **ou** passe `-DASIO_SDK_PATH=C:/caminho/ASIOSDK` ao rodar o CMake.
2. No AppVeyor, em vez de commitar o SDK, você pode definir a variável de ambiente `ASIO_SDK_URL` (link de um .zip do SDK); o `appveyor.yml` baixa e usa.
3. Instale o **ASIO4ALL v2** no Windows (é um driver à parte).

Na primeira execução do Standalone, sem configuração de áudio salva, o Light Sampler escolhe o ASIO4ALL sozinho se ele estiver instalado. Depois disso vale o que estiver em **Options > Audio/MIDI Settings** (tipo de driver "ASIO", dispositivo "ASIO4ALL v2"; o botão "Control Panel" abre o painel do ASIO4ALL para escolher placa e tamanho do buffer). Sem o SDK, o app compila normalmente e usa WASAPI/DirectSound.

Observação: no **VST3**, o driver de áudio é o do seu DAW; essa configuração vale só para o Standalone.
