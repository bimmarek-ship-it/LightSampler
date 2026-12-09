#include "PluginHost.h"

using namespace juce;

File PluginHost::dataFolder()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("LightSampler");
}

PluginHost::PluginHost() : Thread ("Escaneamento de plugins")
{
    formats.addDefaultFormats(); // VST3 (JUCE_PLUGINHOST_VST3=1 no CMake)

    if (auto xml = parseXML (dataFolder().getChildFile ("plugins.xml")))
        known.recreateFromXml (*xml);
}

PluginHost::~PluginHost()
{
    stopThread (15000);
}

void PluginHost::save()
{
    auto folder = dataFolder();
    folder.createDirectory();

    if (auto xml = known.createXml())
        xml->writeTo (folder.getChildFile ("plugins.xml"));
}

void PluginHost::startScan()
{
    if (! isThreadRunning())
    {
        scanning.store (true);
        progress.store (0.0f);
        startThread();
    }
}

void PluginHost::run()
{
    dataFolder().createDirectory();
    const auto deadMans = dataFolder().getChildFile ("scan-crash.txt");

    for (int f = 0; f < formats.getNumFormats() && ! threadShouldExit(); ++f)
    {
        auto* format = formats.getFormat (f);

        if (format->getName() != "VST3")
            continue;

        // se um plugin derrubou o escaneamento anterior, o scanner o coloca na lista negra sozinho
        PluginDirectoryScanner scanner (known, *format, format->getDefaultLocationsToSearch(), true, deadMans);
        String name;

        while (! threadShouldExit() && scanner.scanNextFile (true, name))
            progress.store (scanner.getProgress());
    }

    save();
    progress.store (1.0f);
    scanning.store (false);
}

int PluginHost::scanFile (const File& file)
{
    int found = 0;

    for (int f = 0; f < formats.getNumFormats(); ++f)
    {
        auto* format = formats.getFormat (f);

        if (format->getName() != "VST3")
            continue;

        OwnedArray<PluginDescription> types;
        if (known.scanAndAddFile (file.getFullPathName(), true, types, *format))
            found += types.size();
    }

    if (found > 0)
        save();

    return found;
}

Array<PluginDescription> PluginHost::getEffects() const
{
    Array<PluginDescription> result;

    for (auto& d : known.getTypes())
        if (! d.isInstrument)
            result.add (d);

    std::sort (result.begin(), result.end(), [] (const PluginDescription& a, const PluginDescription& b)
    {
        const int byMaker = a.manufacturerName.compareIgnoreCase (b.manufacturerName);
        return byMaker != 0 ? byMaker < 0 : a.name.compareIgnoreCase (b.name) < 0;
    });

    return result;
}
