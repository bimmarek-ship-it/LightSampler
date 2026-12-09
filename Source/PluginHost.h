#pragma once

#include "Common.h"

// Catalogo de plugins VST3 instalados no computador (para usar como efeito dentro do Light Sampler).
// A lista fica salva em %APPDATA%/LightSampler/plugins.xml, entao o escaneamento so precisa ser feito uma vez.
class PluginHost : private juce::Thread
{
public:
    PluginHost();
    ~PluginHost() override;

    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;

    // Varre as pastas padrao de VST3 em segundo plano. Um plugin que travar o escaneamento
    // e ignorado nas proximas vezes (lista negra automatica do JUCE).
    void startScan();
    bool isScanning() const noexcept { return scanning.load(); }
    float getScanProgress() const noexcept { return progress.load(); }

    // Adiciona um .vst3 especifico (thread de interface). Devolve quantos plugins foram encontrados nele.
    int scanFile (const juce::File&);

    // Descricoes dos plugins que servem como efeito, ordenadas por fabricante e nome.
    juce::Array<juce::PluginDescription> getEffects() const;

private:
    void run() override;
    void save();
    static juce::File dataFolder();

    std::atomic<bool> scanning { false };
    std::atomic<float> progress { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginHost)
};
