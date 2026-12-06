#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

LightSamplerProcessor::LightSamplerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    formats.registerBasicFormats();

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        auto& p = params[(size_t) i];
        p.volume = apvts.getRawParameterValue ("vol" + String (i));
        p.pan = apvts.getRawParameterValue ("pan" + String (i));
        p.attack = apvts.getRawParameterValue ("atk" + String (i));
        p.release = apvts.getRawParameterValue ("rel" + String (i));
        p.channel = apvts.getRawParameterValue ("ch" + String (i));
    }

    masterParam = apvts.getRawParameterValue ("master");
}

AudioProcessorValueTreeState::ParameterLayout LightSamplerProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray channels { "Omni" };
    for (int c = 1; c <= 16; ++c)
        channels.add ("Canal " + String (c));

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        const String n = "Slot " + String (i + 1) + " ";

        layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("vol" + String (i), 1), n + "Volume",
                                                           NormalisableRange<float> (0.0f, 1.0f), 0.8f));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("pan" + String (i), 1), n + "Pan",
                                                           NormalisableRange<float> (-1.0f, 1.0f), 0.0f));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("atk" + String (i), 1), n + "Ataque",
                                                           NormalisableRange<float> (0.001f, 5.0f, 0.0f, 0.35f), 0.003f));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("rel" + String (i), 1), n + "Liberacao",
                                                           NormalisableRange<float> (0.005f, 8.0f, 0.0f, 0.35f), 0.2f));
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("ch" + String (i), 1), n + "Canal MIDI",
                                                            channels, 0));
    }

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("master", 1), "Master",
                                                       NormalisableRange<float> (0.0f, 1.0f), 0.8f));
    return layout;
}

void LightSamplerProcessor::prepareToPlay (double sampleRate, int)
{
    for (auto& s : slots)
        s.prepare (sampleRate);

    lastMaster = masterParam->load();
}

bool LightSamplerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

void LightSamplerProcessor::handleMidi (const MidiMessage& m)
{
    const int channel = m.getChannel(); // 1..16 (0 se não for mensagem de canal)

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        const int want = (int) params[(size_t) i].channel->load(); // 0 = omni
        if (want != 0 && want != channel)
            continue;

        auto& slot = slots[(size_t) i];
        const auto& p = params[(size_t) i];

        if (m.isNoteOn())
            slot.noteOn (m.getNoteNumber(), m.getFloatVelocity(), p.attack->load(), p.release->load());
        else if (m.isNoteOff())
            slot.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            slot.allNotesOff();
    }
}

void LightSamplerProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    buffer.clear();

    const int total = buffer.getNumSamples();
    float* left = buffer.getWritePointer (0);
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    int pos = 0;

    auto renderUntil = [&] (int end)
    {
        const int n = end - pos;
        if (n <= 0)
            return;

        for (int i = 0; i < ls::kNumSlots; ++i)
        {
            const auto& p = params[(size_t) i];
            slots[(size_t) i].render (left + pos, right + pos, n, p.volume->load(), p.pan->load());
        }

        pos = end;
    };

    for (const auto meta : midi)
    {
        renderUntil (jlimit (0, total, meta.samplePosition));
        handleMidi (meta.getMessage());
    }

    renderUntil (total);

    const float master = masterParam->load();
    buffer.applyGainRamp (0, total, lastMaster, master);
    lastMaster = master;
}

// ---------------------------------------------------------------------------

int LightSamplerProcessor::parseNoteFromName (const String& stem)
{
    // Convenção: C3 = nota MIDI 60. Aceita "C3", "F#2", "Bb4", "A-1", "60"
    // e prefixos separados por "_" ou espaço ("Piano_C#3").
    String token = stem.fromLastOccurrenceOf ("_", false, false);
    token = token.fromLastOccurrenceOf (" ", false, false).trim();

    if (token.isEmpty())
        return -1;

    if (token.containsOnly ("0123456789"))
    {
        const int n = token.getIntValue();
        return n <= 127 ? n : -1;
    }

    static const int semitones[7] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    const auto letter = CharacterFunctions::toUpperCase (token[0]);
    if (letter < 'A' || letter > 'G')
        return -1;

    int semi = semitones[letter - 'A'];
    int i = 1;

    if (token[i] == '#')
    {
        ++semi;
        ++i;
    }
    else if (token[i] == 'b')
    {
        --semi;
        ++i;
    }

    const String octaveText = token.substring (i);
    if (octaveText.isEmpty() || ! octaveText.containsOnly ("-0123456789"))
        return -1;

    const int midi = (octaveText.getIntValue() + 2) * 12 + semi;
    return (midi >= 0 && midi <= 127) ? midi : -1;
}

bool LightSamplerProcessor::loadInstrument (int slotIndex, const File& source, String& error)
{
    if (slotIndex < 0 || slotIndex >= ls::kNumSlots)
        return false;

    const bool isFolder = source.isDirectory();
    Array<File> files;

    if (isFolder)
        files = source.findChildFiles (File::findFiles, false, formats.getWildcardForAllFormats());
    else if (source.existsAsFile())
        files.add (source);

    if (files.isEmpty())
    {
        error = "Nenhum arquivo de audio encontrado.";
        return false;
    }

    std::sort (files.begin(), files.end(),
               [] (const File& a, const File& b) { return a.getFileName() < b.getFileName(); });

    auto instrument = std::make_shared<ls::Instrument>();
    instrument->name = isFolder ? source.getFileName() : source.getFileNameWithoutExtension();
    instrument->sourcePath = source.getFullPathName();

    for (auto& f : files)
    {
        int root = 60;

        if (isFolder)
        {
            root = parseNoteFromName (f.getFileNameWithoutExtension());
            if (root < 0)
                continue;
        }

        std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (f));

        if (reader == nullptr || reader->lengthInSamples < 2 || reader->lengthInSamples > 100000000)
            continue;

        ls::Zone zone;
        zone.sourceRate = reader->sampleRate;
        zone.rootNote = root;
        zone.data.setSize (jmin (2, (int) reader->numChannels), (int) reader->lengthInSamples);
        reader->read (&zone.data, 0, (int) reader->lengthInSamples, 0, true, true);
        instrument->zones.push_back (std::move (zone));
    }

    auto& zones = instrument->zones;

    if (zones.empty())
    {
        error = isFolder ? "Nenhum arquivo com nome de nota na pasta.\n"
                           "Use nomes como C3.wav, F#2.wav, Bb4.wav ou 60.wav."
                         : "Nao foi possivel ler esse arquivo.";
        return false;
    }

    std::sort (zones.begin(), zones.end(),
               [] (const ls::Zone& a, const ls::Zone& b) { return a.rootNote < b.rootNote; });

    zones.erase (std::unique (zones.begin(), zones.end(),
                              [] (const ls::Zone& a, const ls::Zone& b) { return a.rootNote == b.rootNote; }),
                 zones.end());

    for (size_t i = 0; i < zones.size(); ++i)
    {
        zones[i].lowNote = i == 0 ? 0 : zones[i - 1].highNote + 1;
        zones[i].highNote = i + 1 == zones.size() ? 127 : (zones[i].rootNote + zones[i + 1].rootNote) / 2;
    }

    slots[(size_t) slotIndex].requestPanic();
    slots[(size_t) slotIndex].setInstrument (std::move (instrument));
    return true;
}

void LightSamplerProcessor::clearInstrument (int slot)
{
    if (slot < 0 || slot >= ls::kNumSlots)
        return;

    slots[(size_t) slot].requestPanic();
    slots[(size_t) slot].setInstrument (nullptr);
}

String LightSamplerProcessor::getInstrumentName (int slot) const
{
    auto inst = slots[(size_t) slot].getInstrument();
    return inst != nullptr ? inst->name : String();
}

// ---------------------------------------------------------------------------

void LightSamplerProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = apvts.copyState();

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        auto inst = slots[(size_t) i].getInstrument();
        state.setProperty (Identifier ("path" + String (i)), inst != nullptr ? inst->sourcePath : String(), nullptr);
    }

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void LightSamplerProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr)
        return;

    auto tree = ValueTree::fromXml (*xml);
    if (! tree.hasType (apvts.state.getType()))
        return;

    apvts.replaceState (tree);

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        const String path = tree.getProperty (Identifier ("path" + String (i))).toString();

        if (path.isEmpty())
        {
            clearInstrument (i);
        }
        else if (auto current = slots[(size_t) i].getInstrument(); current == nullptr || current->sourcePath != path)
        {
            String ignored;
            loadInstrument (i, File (path), ignored); // se o arquivo sumiu, o slot fica vazio
        }
    }
}

AudioProcessorEditor* LightSamplerProcessor::createEditor()
{
    return new LightSamplerEditor (*this);
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LightSamplerProcessor();
}
