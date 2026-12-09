#include "MappingLogic.h"

#include <map>

using namespace juce;

namespace ls::mapping
{
bool isAudioFile (const File& file)
{
    static const StringArray extensions { ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3" };
    return file.existsAsFile() && extensions.contains (file.getFileExtension().toLowerCase());
}

Zone applyDrag (const Zone& start, DragMode mode, int deltaNotes, int deltaVelocity)
{
    Zone s = start;
    s.lowVel = std::max (1, s.lowVel); // velocity 0 e note-off, nao existe zona nela
    Zone z = s;

    switch (mode)
    {
        case DragMode::move:
        {
            const int dn = std::clamp (deltaNotes, -s.lowNote, 127 - s.highNote);
            const int dv = std::clamp (deltaVelocity, 1 - s.lowVel, 127 - s.highVel);
            z.lowNote += dn;
            z.highNote += dn;
            z.rootNote = std::clamp (s.rootNote + dn, 0, 127);
            z.lowVel += dv;
            z.highVel += dv;
            break;
        }
        case DragMode::left:   z.lowNote = std::clamp (s.lowNote + deltaNotes, 0, s.highNote); break;
        case DragMode::right:  z.highNote = std::clamp (s.highNote + deltaNotes, s.lowNote, 127); break;
        case DragMode::top:    z.highVel = std::clamp (s.highVel + deltaVelocity, s.lowVel, 127); break;
        case DragMode::bottom: z.lowVel = std::clamp (s.lowVel + deltaVelocity, 1, s.highVel); break;
        case DragMode::none:   break;
    }

    return z;
}

void fillGaps (std::vector<Zone>& zones)
{
    std::map<std::pair<int, int>, std::vector<size_t>> layers; // (lowVel, highVel) -> indices

    for (size_t i = 0; i < zones.size(); ++i)
        layers[{ zones[i].lowVel, zones[i].highVel }].push_back (i);

    for (auto& entry : layers)
    {
        auto& indices = entry.second;

        std::stable_sort (indices.begin(), indices.end(),
                          [&] (size_t a, size_t b) { return zones[a].rootNote < zones[b].rootNote; });

        std::vector<size_t> unique;
        for (size_t idx : indices)
            if (unique.empty() || zones[unique.back()].rootNote != zones[idx].rootNote)
                unique.push_back (idx);

        for (size_t k = 0; k < unique.size(); ++k)
        {
            Zone& z = zones[unique[k]];
            z.lowNote = k == 0 ? 0 : zones[unique[k - 1]].highNote + 1;
            z.highNote = k + 1 == unique.size() ? 127 : (z.rootNote + zones[unique[k + 1]].rootNote) / 2;
        }
    }
}

String serialize (const Instrument& inst)
{
    if (! inst.custom)
        return {};

    for (auto& z : inst.zones)
        if (z.file.isEmpty())
            return {};

    XmlElement root ("MAP");
    root.setAttribute ("name", inst.name);

    for (auto& z : inst.zones)
    {
        auto* e = root.createNewChildElement ("ZONE");
        e->setAttribute ("file", z.file);
        e->setAttribute ("name", z.name);
        e->setAttribute ("root", z.rootNote);
        e->setAttribute ("lo", z.lowNote);
        e->setAttribute ("hi", z.highNote);
        e->setAttribute ("vlo", z.lowVel);
        e->setAttribute ("vhi", z.highVel);
        e->setAttribute ("tune", (double) z.tuneCents);
        e->setAttribute ("gain", (double) z.gain);
        e->setAttribute ("pan", (double) z.pan);
        e->setAttribute ("loop", z.loop ? 1 : 0);
        e->setAttribute ("ls", z.loopStart);
        e->setAttribute ("le", z.loopEnd);
        e->setAttribute ("seqlen", z.seqLength);
        e->setAttribute ("seqpos", z.seqPosition);
        e->setAttribute ("lorand", (double) z.lowRand);
        e->setAttribute ("hirand", (double) z.highRand);
    }

    return root.toString (XmlElement::TextFormat().singleLine().withoutHeader());
}

std::shared_ptr<AudioBuffer<float>> readAudio (const File& file, AudioFormatManager& formats, double& sampleRate)
{
    std::unique_ptr<AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);

    if (reader == nullptr || reader->lengthInSamples < 2 || reader->lengthInSamples > 100000000)
        return nullptr;

    auto buffer = std::make_shared<AudioBuffer<float>> (jmin (2, (int) reader->numChannels),
                                                        (int) reader->lengthInSamples);
    reader->read (buffer.get(), 0, (int) reader->lengthInSamples, 0, true, true);
    sampleRate = reader->sampleRate;
    return buffer;
}

std::shared_ptr<Instrument> deserialize (const String& xmlText, AudioFormatManager& formats, String& error)
{
    auto xml = parseXML (xmlText);

    if (xml == nullptr || ! xml->hasTagName ("MAP"))
    {
        error = "Mapping salvo invalido.";
        return nullptr;
    }

    struct Loaded { std::shared_ptr<AudioBuffer<float>> data; double rate = 44100.0; };
    std::map<String, Loaded> cache;
    int total = 0, missing = 0;

    auto instrument = std::make_shared<Instrument>();
    instrument->custom = true;
    instrument->name = xml->getStringAttribute ("name", "Mapping");

    for (auto* e : xml->getChildWithTagNameIterator ("ZONE"))
    {
        ++total;
        const String path = e->getStringAttribute ("file");

        auto it = cache.find (path);

        if (it == cache.end())
        {
            Loaded loaded;
            loaded.data = readAudio (File (path), formats, loaded.rate);
            it = cache.emplace (path, std::move (loaded)).first;
        }

        if (it->second.data == nullptr)
        {
            ++missing;
            continue;
        }

        Zone z;
        z.data = it->second.data;
        z.sourceRate = it->second.rate;
        z.file = path;
        z.name = e->getStringAttribute ("name", File (path).getFileNameWithoutExtension());
        z.rootNote = jlimit (0, 127, e->getIntAttribute ("root", 60));
        z.lowNote = jlimit (0, 127, e->getIntAttribute ("lo", 0));
        z.highNote = jlimit (z.lowNote, 127, e->getIntAttribute ("hi", 127));
        z.lowVel = jlimit (1, 127, e->getIntAttribute ("vlo", 1));
        z.highVel = jlimit (z.lowVel, 127, e->getIntAttribute ("vhi", 127));
        z.tuneCents = (float) e->getDoubleAttribute ("tune", 0.0);
        z.gain = (float) e->getDoubleAttribute ("gain", 1.0);
        z.pan = jlimit (-1.0f, 1.0f, (float) e->getDoubleAttribute ("pan", 0.0));
        z.seqLength = jmax (1, e->getIntAttribute ("seqlen", 1));
        z.seqPosition = jlimit (1, z.seqLength, e->getIntAttribute ("seqpos", 1));
        z.lowRand = (float) e->getDoubleAttribute ("lorand", 0.0);
        z.highRand = (float) e->getDoubleAttribute ("hirand", 1.0);

        const int len = z.data->getNumSamples();
        const int ls0 = e->getIntAttribute ("ls", 0), le0 = e->getIntAttribute ("le", 0);

        if (e->getIntAttribute ("loop", 0) != 0 && ls0 >= 0 && le0 > ls0 && le0 <= len - 1)
        {
            z.loop = true;
            z.loopStart = ls0;
            z.loopEnd = le0;
        }

        instrument->zones.push_back (std::move (z));
    }

    if (instrument->zones.empty() && total > 0)
    {
        error = "Nenhum dos arquivos do mapping foi encontrado.\nConfira se os audios continuam nos mesmos lugares.";
        return nullptr;
    }

    return instrument;
}
} // namespace ls::mapping
