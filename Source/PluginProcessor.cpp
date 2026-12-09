#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Sf2.h"
#include "Sfz.h"
#include "MappingLogic.h"

using namespace juce;

LightSamplerProcessor::LightSamplerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    formats.registerBasicFormats();
    keyboardRouter.reset();

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        active[(size_t) i].store (false);
        loading[(size_t) i].store (0);
        loadProgress[(size_t) i].store (0.0f);

        auto& p = params[(size_t) i];
        p.volume = apvts.getRawParameterValue ("vol" + String (i));
        p.pan = apvts.getRawParameterValue ("pan" + String (i));
        p.attack = apvts.getRawParameterValue ("atk" + String (i));
        p.release = apvts.getRawParameterValue ("rel" + String (i));
        p.channel = apvts.getRawParameterValue ("ch" + String (i));
        p.modMode = apvts.getRawParameterValue ("mw" + String (i));
    }

    for (auto& chain : channelFx)
        chain = std::make_unique<FxChain> (pluginHost, kChannelFxSlots);

    masterFx = std::make_unique<FxChain> (pluginHost, kMasterFxSlots);

    monoParam = apvts.getRawParameterValue ("monomaster");
    masterParam = apvts.getRawParameterValue ("master");
    vibRateParam = apvts.getRawParameterValue ("vibrate");
    vibDepthParam = apvts.getRawParameterValue ("vibdepth");
}

LightSamplerProcessor::~LightSamplerProcessor()
{
    alive->store (false); // callbacks pendentes da interface nao tocam mais neste objeto
    loader.removeAllJobs (true, 15000); // espera uma carga em andamento terminar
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
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("mw" + String (i), 1), n + "Mod wheel",
                                                            StringArray { "Roda: Vibrato", "Roda: Volume", "Roda: Nada" }, 0));
    }

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID ("monomaster", 1), "Saida master",
                                                        StringArray { "Stereo", "Mono" }, 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("master", 1), "Master",
                                                       NormalisableRange<float> (0.0f, 1.0f), 0.8f));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("vibrate", 1), "Vibrato velocidade",
                                                       NormalisableRange<float> (0.5f, 12.0f, 0.0f, 0.6f), 5.5f));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID ("vibdepth", 1), "Vibrato profundidade",
                                                       NormalisableRange<float> (0.0f, 2.0f), 0.5f));
    return layout;
}

void LightSamplerProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    for (auto& s : slots)
        s.prepare (sampleRate);

    for (auto& chain : channelFx)
        chain->prepare (sampleRate, samplesPerBlock);

    masterFx->prepare (sampleRate, samplesPerBlock);
    channelBuffers.setSize (2 * ls::kNumSlots, jmax (samplesPerBlock, 4096), false, true, false);

    keyboardRouter.reset();
    keyboardMidi.ensureSize (4096); // evita alocar na thread de audio
    lastMaster = masterParam->load();
}

void LightSamplerProcessor::handleKeyboardMidi (const MidiMessage& m)
{
    const int target = isChannelActive (keyboardSlot.load()) ? keyboardSlot.load() : -1;

    keyboardRouter.handle (m, target, slots, [this] (int slot)
    {
        const auto& p = params[(size_t) slot];
        return std::make_pair (p.attack->load(), p.release->load());
    });
}

std::bitset<128> LightSamplerProcessor::getSlotCoverage (int slot) const
{
    std::bitset<128> covered;

    if (! isValidIndex (slot))
        return covered;

    if (auto inst = slots[(size_t) slot].getInstrument())
        for (auto& z : inst->zones)
            if (z.data != nullptr)
                for (int n = jmax (0, z.lowNote); n <= jmin (127, z.highNote); ++n)
                    covered.set ((size_t) n);

    return covered;
}

bool LightSamplerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

void LightSamplerProcessor::handleMidi (const MidiMessage& m)
{
    const int channel = m.getChannel(); // 1..16 (0 se nao for mensagem de canal)

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        if (! active[(size_t) i].load())
            continue;

        const int want = (int) params[(size_t) i].channel->load(); // 0 = omni
        if (want != 0 && want != channel)
            continue;

        auto& slot = slots[(size_t) i];
        const auto& p = params[(size_t) i];

        if (m.isNoteOn())
            slot.noteOn (m.getNoteNumber(), m.getFloatVelocity(), p.attack->load(), p.release->load());
        else if (m.isNoteOff())
            slot.noteOff (m.getNoteNumber());
        else if (m.isPitchWheel())
            slot.setPitchBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f); // +-2 semitons
        else if (m.isController() && m.getControllerNumber() == 64)
            slot.setSustain (m.getControllerValue() >= 64);
        else if (m.isController() && m.getControllerNumber() == 1)
            slot.setModWheel ((float) m.getControllerValue() / 127.0f);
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

    // canais com efeito tocam num buffer proprio (para o efeito ver so aquele canal); os outros vao direto para a saida
    std::array<bool, ls::kNumSlots> separate {};
    const bool stereoOut = buffer.getNumChannels() > 1;
    const bool canSeparate = stereoOut && total <= channelBuffers.getNumSamples();

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        separate[(size_t) i] = canSeparate && active[(size_t) i].load() && channelFx[(size_t) i]->hasAny();

        if (separate[(size_t) i])
        {
            channelBuffers.clear (2 * i, 0, total);
            channelBuffers.clear (2 * i + 1, 0, total);
        }
    }

    int pos = 0;

    auto renderUntil = [&] (int end)
    {
        const int n = end - pos;
        if (n <= 0)
            return;

        for (int i = 0; i < ls::kNumSlots; ++i)
        {
            if (! active[(size_t) i].load())
                continue;

            const auto& p = params[(size_t) i];
            slots[(size_t) i].setModMode ((int) p.modMode->load());
            slots[(size_t) i].setVibrato (vibRateParam->load(), vibDepthParam->load());
            float* outL = separate[(size_t) i] ? channelBuffers.getWritePointer (2 * i) + pos : left + pos;
            float* outR = separate[(size_t) i] ? channelBuffers.getWritePointer (2 * i + 1) + pos : right + pos;
            slots[(size_t) i].render (outL, outR, n, p.volume->load(), p.pan->load());
        }

        pos = end;
    };

    // teclado virtual: eventos do bloco aplicados no inicio dele (diferenca de no maximo um buffer)
    keyboardMidi.clear();
    keyboardState.processNextMidiBuffer (keyboardMidi, 0, total, true);

    for (const auto meta : keyboardMidi)
        handleKeyboardMidi (meta.getMessage());

    for (const auto meta : midi)
    {
        renderUntil (jlimit (0, total, meta.samplePosition));
        handleMidi (meta.getMessage());
    }

    renderUntil (total);

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        if (! separate[(size_t) i])
            continue;

        float* pointers[2] = { channelBuffers.getWritePointer (2 * i), channelBuffers.getWritePointer (2 * i + 1) };
        AudioBuffer<float> view (pointers, 2, total);
        channelFx[(size_t) i]->process (view);
        buffer.addFrom (0, 0, pointers[0], total);
        buffer.addFrom (1, 0, pointers[1], total);
    }

    if (stereoOut && masterFx->hasAny())
        masterFx->process (buffer);

    if (stereoOut && monoParam->load() > 0.5f)
    {
        for (int i = 0; i < total; ++i)
        {
            const float m = 0.5f * (left[i] + right[i]);
            left[i] = right[i] = m;
        }
    }

    const float master = masterParam->load();
    buffer.applyGainRamp (0, total, lastMaster, master);
    lastMaster = master;
}

// ---------------------------------------------------------------------------

int LightSamplerProcessor::parseNoteFromName (const String& stem)
{
    // Convencao: C3 = nota MIDI 60. Aceita "C3", "F#2", "Bb4", "A-1", "60"
    // e prefixos separados por "_" ou espaco ("Piano_C#3").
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

bool LightSamplerProcessor::loadInstrument (int slotIndex, const File& source, String& error, int presetIndex)
{
    if (! isChannelActive (slotIndex))
    {
        error = "Esse canal nao existe.";
        return false;
    }

    const ScopedLock serialize (loadLock); // uma carga por vez
    auto* progress = &loadProgress[(size_t) slotIndex];
    progress->store (0.0f);

    const String ext = source.getFileExtension().toLowerCase();

    if (ext == ".nki" || ext == ".nkm" || ext == ".nkb" || ext == ".nkc" || ext == ".nkx" || ext == ".nks")
    {
        error = "Arquivos do Kontakt (NKI e similares) sao um formato fechado da Native Instruments\n"
                "e nao podem ser lidos por este programa.\n\n"
                "Converta o instrumento para SFZ ou SF2, ou exporte as amostras em WAV (uma pasta com C3.wav, F#2.wav...).";
        return false;
    }

    if (ext == ".sfz")
    {
        auto sfz = ls::loadSfz (source, formats, error, progress);

        if (sfz == nullptr)
            return false;

        installInstrument (slotIndex, std::move (sfz));
        return true;
    }

    if (ext == ".sf2")
    {
        auto sf2 = ls::loadSf2Preset (source, presetIndex, error, progress);

        if (sf2 == nullptr)
            return false;

        installInstrument (slotIndex, std::move (sf2));
        return true;
    }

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

    int fileIndex = 0;

    for (auto& f : files)
    {
        progress->store ((float) fileIndex++ / (float) files.size());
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

        auto buffer = std::make_shared<AudioBuffer<float>> (jmin (2, (int) reader->numChannels),
                                                            (int) reader->lengthInSamples);
        reader->read (buffer.get(), 0, (int) reader->lengthInSamples, 0, true, true);

        ls::Zone zone;
        zone.data = buffer;
        zone.sourceRate = reader->sampleRate;
        zone.rootNote = root;
        zone.file = f.getFullPathName();
        zone.name = f.getFileNameWithoutExtension();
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

    installInstrument (slotIndex, std::move (instrument));
    return true;
}

void LightSamplerProcessor::loadInstrumentAsync (int slot, const File& source, int presetIndex)
{
    if (! isChannelActive (slot))
        return;

    {
        const ScopedLock sl (errorLock);
        loadErrors[(size_t) slot].clear();
    }

    loading[(size_t) slot].fetch_add (1);

    loader.addJob ([this, slot, source, presetIndex]
    {
        String error;

        if (! loadInstrument (slot, source, error, presetIndex))
        {
            const ScopedLock sl (errorLock);
            loadErrors[(size_t) slot] = error;
        }

        loading[(size_t) slot].fetch_sub (1);
    });
}

bool LightSamplerProcessor::takeLoadError (int slot, String& message)
{
    if (! isValidIndex (slot))
        return false;

    const ScopedLock sl (errorLock);
    auto& e = loadErrors[(size_t) slot];

    if (e.isEmpty())
        return false;

    message = e;
    e.clear();
    return true;
}

void LightSamplerProcessor::installInstrument (int slot, std::shared_ptr<const ls::Instrument> instrument)
{
    const ScopedLock sl (editLock); // curta; nao segura enquanto o arquivo e lido

    if (! active[(size_t) slot].load())
        return; // o canal foi removido enquanto o arquivo carregava

    slots[(size_t) slot].requestPanic();
    slots[(size_t) slot].setInstrument (std::move (instrument));
}

// --- Canais ----------------------------------------------------------------

int LightSamplerProcessor::getNumChannels() const noexcept
{
    int n = 0;

    for (auto& a : active)
        n += a.load() ? 1 : 0;

    return n;
}

int LightSamplerProcessor::addChannel()
{
    const ScopedLock sl (editLock);

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        if (active[(size_t) i].load())
            continue;

        slots[(size_t) i].requestPanic();
        slots[(size_t) i].setInstrument (nullptr); // comeca sempre vazio
        channelFx[(size_t) i]->clearAll();
        {
            const ScopedLock errors (errorLock);
            loadErrors[(size_t) i].clear();
        }

        active[(size_t) i].store (true);
        ++channelsRevision;
        return i;
    }

    return -1;
}

void LightSamplerProcessor::removeChannel (int slot)
{
    if (! isChannelActive (slot))
        return;

    {
        const ScopedLock sl (editLock);
        active[(size_t) slot].store (false); // a thread de audio para de renderizar o canal
        slots[(size_t) slot].requestPanic();
        slots[(size_t) slot].setInstrument (nullptr);
        ++channelsRevision;
    }

    channelFx[(size_t) slot]->clearAll();

    const String i (slot);

    for (auto* id : { "vol", "pan", "atk", "rel", "ch", "mw" })
        if (auto* p = apvts.getParameter (id + i))
            p->setValueNotifyingHost (p->getDefaultValue());
}

// --- Mapping Editor --------------------------------------------------------

void LightSamplerProcessor::editZones (int slot, const std::function<void (std::vector<ls::Zone>&)>& edit)
{
    // Copia o instrumento (as amostras sao compartilhadas, so a lista de zonas e copiada), altera a copia
    // e troca de uma vez: a thread de audio nunca ve um instrumento pela metade.
    const ScopedLock sl (editLock);

    if (! active[(size_t) slot].load())
        return;

    auto current = slots[(size_t) slot].getInstrument();
    auto copy = current != nullptr ? std::make_shared<ls::Instrument> (*current) : std::make_shared<ls::Instrument>();

    if (current == nullptr)
        copy->name = "Mapping " + String (slot + 1);

    edit (copy->zones);
    copy->custom = true;
    copy->presetNames.clear(); // a lista de presets do SF2 nao vale mais para um mapping editado
    slots[(size_t) slot].setInstrument (std::move (copy));
}

void LightSamplerProcessor::updateZone (int slot, int index, const ls::Zone& zone)
{
    editZones (slot, [&] (std::vector<ls::Zone>& zones)
    {
        if (index >= 0 && index < (int) zones.size())
            zones[(size_t) index] = zone;
    });
}

void LightSamplerProcessor::removeZone (int slot, int index)
{
    editZones (slot, [&] (std::vector<ls::Zone>& zones)
    {
        if (index >= 0 && index < (int) zones.size())
            zones.erase (zones.begin() + index);
    });
}

void LightSamplerProcessor::fillZoneGaps (int slot)
{
    editZones (slot, [] (std::vector<ls::Zone>& zones) { ls::mapping::fillGaps (zones); });
}

void LightSamplerProcessor::addZonesFromFilesAsync (int slot, Array<File> files, int startNote)
{
    if (! isChannelActive (slot) || files.isEmpty())
        return;

    loading[(size_t) slot].fetch_add (1);
    auto flag = alive;

    loader.addJob ([this, flag, slot, files, startNote]
    {
        struct Decoded { File file; std::shared_ptr<AudioBuffer<float>> data; double rate = 44100.0; };
        std::vector<Decoded> decoded;
        int failed = 0;

        for (auto& f : files)
        {
            Decoded d;
            d.file = f;
            d.data = ls::mapping::readAudio (f, formats, d.rate);

            if (d.data != nullptr)
                decoded.push_back (std::move (d));
            else
                ++failed;
        }

        if (failed > 0)
        {
            const ScopedLock sl (errorLock);
            loadErrors[(size_t) slot] = String (failed) + " arquivo(s) nao puderam ser lidos.";
        }

        // a alteracao do instrumento acontece na thread da interface, junto com as outras edicoes
        MessageManager::callAsync ([this, flag, slot, decoded, startNote]
        {
            if (! flag->load())
                return;

            editZones (slot, [&] (std::vector<ls::Zone>& zones)
            {
                int note = startNote;

                for (auto& d : decoded)
                {
                    if (note > 127)
                        break;

                    ls::Zone z;
                    z.data = d.data;
                    z.sourceRate = d.rate;
                    z.rootNote = note;
                    z.lowNote = z.highNote = note; // so a tecla onde o arquivo foi solto
                    z.lowVel = 1;
                    z.highVel = 127;
                    z.file = d.file.getFullPathName();
                    z.name = d.file.getFileNameWithoutExtension();
                    zones.push_back (std::move (z));
                    ++note; // varios arquivos: uma tecla para cada, subindo
                }
            });

            loading[(size_t) slot].fetch_sub (1);
        });
    });
}

bool LightSamplerProcessor::loadMappingXml (int slot, const String& xmlText, String& error)
{
    auto instrument = ls::mapping::deserialize (xmlText, formats, error);

    if (instrument == nullptr)
        return false;

    installInstrument (slot, std::move (instrument));
    return true;
}

void LightSamplerProcessor::clearInstrument (int slot)
{
    if (! isChannelActive (slot))
        return;

    installInstrument (slot, nullptr);
}

LightSamplerProcessor::SlotInfo LightSamplerProcessor::getSlotInfo (int slot) const
{
    SlotInfo info;

    if (! isValidIndex (slot))
        return info;

    if (auto inst = slots[(size_t) slot].getInstrument())
    {
        info.name = inst->name;
        info.sourcePath = inst->sourcePath;
        info.presets = inst->presetNames;
        info.presetIndex = inst->presetIndex;
    }

    return info;
}

// ---------------------------------------------------------------------------

void LightSamplerProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = apvts.copyState();

    StringArray activeList;

    for (int i = 0; i < ls::kNumSlots; ++i)
        if (active[(size_t) i].load())
            activeList.add (String (i));

    state.setProperty ("channels", activeList.joinIntoString (","), nullptr);
    state.setProperty ("fxmaster", masterFx->saveState(), nullptr);

    for (int i = 0; i < ls::kNumSlots; ++i)
        state.setProperty (Identifier ("fx" + String (i)),
                           active[(size_t) i].load() ? channelFx[(size_t) i]->saveState() : String(), nullptr);

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        auto inst = slots[(size_t) i].getInstrument();
        const String map = inst != nullptr ? ls::mapping::serialize (*inst) : String();

        // mapping editado (com arquivos) e guardado inteiro; o resto continua sendo so o caminho do arquivo
        state.setProperty (Identifier ("map" + String (i)), map, nullptr);
        state.setProperty (Identifier ("path" + String (i)), map.isEmpty() && inst != nullptr ? inst->sourcePath : String(), nullptr);
        state.setProperty (Identifier ("preset" + String (i)), inst != nullptr ? inst->presetIndex : 0, nullptr);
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

    // quais canais existem; projetos antigos (sem a lista) mantem so os que tinham instrumento
    std::bitset<ls::kNumSlots> wanted;

    if (tree.hasProperty ("channels"))
    {
        for (auto& token : StringArray::fromTokens (tree.getProperty ("channels").toString(), ",", ""))
            if (const int n = token.getIntValue(); n >= 0 && n < ls::kNumSlots && token.containsOnly ("0123456789"))
                wanted.set ((size_t) n);
    }
    else
    {
        for (int i = 0; i < ls::kNumSlots; ++i)
            if (tree.getProperty (Identifier ("path" + String (i))).toString().isNotEmpty()
                || tree.getProperty (Identifier ("map" + String (i))).toString().isNotEmpty())
                wanted.set ((size_t) i);
    }

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        const bool isActive = active[(size_t) i].load();

        if (wanted.test ((size_t) i) && ! isActive)
        {
            const ScopedLock sl (editLock);
            slots[(size_t) i].requestPanic();
            slots[(size_t) i].setInstrument (nullptr);
            active[(size_t) i].store (true);
            ++channelsRevision;
        }
        else if (! wanted.test ((size_t) i) && isActive)
        {
            removeChannel (i);
        }
    }

    masterFx->restoreState (tree.getProperty ("fxmaster").toString());

    for (int i = 0; i < ls::kNumSlots; ++i)
        if (wanted.test ((size_t) i))
            channelFx[(size_t) i]->restoreState (tree.getProperty (Identifier ("fx" + String (i))).toString());

    for (int i = 0; i < ls::kNumSlots; ++i)
    {
        if (! wanted.test ((size_t) i))
            continue;

        const String path = tree.getProperty (Identifier ("path" + String (i))).toString();
        const int preset = (int) tree.getProperty (Identifier ("preset" + String (i)), 0);
        const String map = tree.getProperty (Identifier ("map" + String (i))).toString();

        if (map.isNotEmpty())
        {
            auto current = slots[(size_t) i].getInstrument();

            if (current == nullptr || ls::mapping::serialize (*current) != map) // igual ao que ja esta: nao recarrega
            {
                String ignored;
                loadMappingXml (i, map, ignored); // se os audios sumiram, o slot fica como estava
            }

            continue;
        }

        if (path.isEmpty())
        {
            clearInstrument (i);
            continue;
        }

        auto current = slots[(size_t) i].getInstrument();

        if (current == nullptr || current->sourcePath != path || current->presetIndex != preset)
        {
            String ignored;
            loadInstrument (i, File (path), ignored, preset); // se o arquivo sumiu, o slot fica vazio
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
