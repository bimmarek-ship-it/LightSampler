// So entra no alvo Standalone (ver CMakeLists.txt). Igual ao aplicativo padrao do JUCE, com uma diferenca:
// na primeira execucao (sem configuracao de audio salva) ele escolhe o ASIO4ALL, se estiver instalado.
#include "Common.h"
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace
{
using namespace juce;

// Procura o driver "ASIO4ALL v2" entre os drivers ASIO e o seleciona. Devolve true se conseguiu.
bool preferAsio4All (AudioDeviceManager& manager)
{
    for (auto* type : manager.getAvailableDeviceTypes())
    {
        if (type->getTypeName() != "ASIO")
            continue;

        type->scanForDevices();
        const auto outputs = type->getDeviceNames (false);

        for (const auto& name : outputs)
        {
            if (! name.containsIgnoreCase ("ASIO4ALL"))
                continue;

            manager.setCurrentAudioDeviceType ("ASIO", true);

            auto setup = manager.getAudioDeviceSetup();
            setup.outputDeviceName = name;
            setup.inputDeviceName = {}; // sampler: so saida (a entrada e silenciada no standalone de qualquer forma)
            setup.useDefaultOutputChannels = true;
            return manager.setAudioDeviceSetup (setup, true).isEmpty();
        }
    }

    return false;
}

class LightSamplerStandaloneApp final : public JUCEApplication
{
public:
    LightSamplerStandaloneApp()
    {
        PropertiesFile::Options options;
        options.applicationName = CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        options.folderName = "";
        appProperties.setStorageParameters (options);
    }

    const String getApplicationName() override           { return CharPointer_UTF8 (JucePlugin_Name); }
    const String getApplicationVersion() override        { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override           { return true; }
    void anotherInstanceStarted (const String&) override {}

    void initialise (const String&) override
    {
        if (Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            quit();
            return;
        }

        auto* settings = appProperties.getUserSettings();
        const bool firstRun = settings->getXmlValue ("audioSetup") == nullptr;

        auto holder = std::make_unique<StandalonePluginHolder> (settings, false, String{}, nullptr,
                                                                Array<StandalonePluginHolder::PluginInOuts>{}, false);

        if (firstRun)
            preferAsio4All (holder->deviceManager); // salvo automaticamente pelo holder; se nao houver ASIO4ALL, fica o padrao

        mainWindow = std::make_unique<StandaloneFilterWindow> (
            getApplicationName(),
            LookAndFeel::getDefaultLookAndFeel().findColour (ResizableWindow::backgroundColourId),
            std::move (holder));

        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr)
            mainWindow->pluginHolder->savePluginState();

        if (ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            Timer::callAfterDelay (100, []()
            {
                if (auto app = JUCEApplicationBase::getInstance())
                    app->systemRequestedQuit();
            });
        }
        else
        {
            quit();
        }
    }

private:
    ApplicationProperties appProperties;
    std::unique_ptr<StandaloneFilterWindow> mainWindow;
};
} // namespace

juce::JUCEApplicationBase* juce_CreateApplication() { return new LightSamplerStandaloneApp(); }
