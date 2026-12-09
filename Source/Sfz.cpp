#include "Sfz.h"

#include <map>

using namespace juce;

namespace ls
{
namespace
{
using Opcodes = std::map<String, String>;

int sfzNote (const String& text, int fallback)
{
    const String t = text.trim().toLowerCase();

    if (t.isEmpty())
        return fallback;

    if (t.containsOnly ("-0123456789"))
        return jlimit (0, 127, t.getIntValue());

    static const int semitones[7] = { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
    const auto c = t[0];
    if (c < 'a' || c > 'g')
        return fallback;

    int semi = semitones[c - 'a'];
    int i = 1;

    if (t[i] == '#')      { ++semi; ++i; }
    else if (t[i] == 'b') { --semi; ++i; }

    const String octave = t.substring (i);
    if (octave.isEmpty() || ! octave.containsOnly ("-0123456789"))
        return fallback;

    return jlimit (0, 127, (octave.getIntValue() + 1) * 12 + semi); // padrao SFZ: c4 = 60
}

struct SfzParser
{
    Opcodes control, global, master, group, region, dummy;
    Opcodes* current = &dummy;
    bool inRegion = false;
    std::vector<Opcodes> regions;

    void flush()
    {
        if (! inRegion)
            return;

        Opcodes effective = global;
        for (auto* level : { &master, &group, &region })
            for (auto& kv : *level)
                effective[kv.first] = kv.second;

        regions.push_back (std::move (effective));
        region.clear();
        inRegion = false;
    }

    void header (const String& name)
    {
        const String h = name.trim().toLowerCase();
        flush();

        if (h == "region")       { region.clear(); current = &region; inRegion = true; }
        else if (h == "group")   { group.clear(); current = &group; }
        else if (h == "master")  { master.clear(); group.clear(); current = &master; }
        else if (h == "global")  { global.clear(); master.clear(); group.clear(); current = &global; }
        else if (h == "control") { current = &control; }
        else                     { dummy.clear(); current = &dummy; }
    }

    void parseLine (const String& line)
    {
        const int n = line.length();
        int i = 0;

        while (i < n)
        {
            while (i < n && CharacterFunctions::isWhitespace (line[i]))
                ++i;

            if (i >= n)
                break;

            if (line[i] == '<')
            {
                const int e = line.indexOfChar (i, '>');
                if (e < 0)
                    break;

                header (line.substring (i + 1, e));
                i = e + 1;
                continue;
            }

            const int eq = line.indexOfChar (i, '=');
            if (eq < 0)
                break;

            const String name = line.substring (i, eq).trim().toLowerCase();
            const int valueStart = eq + 1;
            int valueEnd = n;

            // o valor vai ate o proximo "opcode=" ou "<cabecalho>" (assim caminhos com espaco funcionam)
            for (int k = valueStart; k < n; ++k)
            {
                if (line[k] == '<')
                {
                    valueEnd = k;
                    break;
                }

                if (CharacterFunctions::isWhitespace (line[k]))
                {
                    int m = k + 1;
                    while (m < n && CharacterFunctions::isWhitespace (line[m]))
                        ++m;

                    int w = m;
                    while (w < n && (CharacterFunctions::isLetterOrDigit (line[w]) || line[w] == '_' || line[w] == '$'))
                        ++w;

                    if (w > m && w < n && line[w] == '=')
                    {
                        valueEnd = k;
                        break;
                    }
                }
            }

            (*current)[name] = line.substring (valueStart, valueEnd).trim();
            i = valueEnd;
        }
    }

    void parse (const String& text)
    {
        for (auto line : StringArray::fromLines (text))
        {
            const int comment = line.indexOf ("//");
            if (comment >= 0)
                line = line.substring (0, comment);

            line = line.trim();

            if (line.isEmpty() || line.startsWithChar ('#'))
                continue;

            parseLine (line);
        }

        flush();
    }
};
} // namespace

std::shared_ptr<Instrument> loadSfz (const File& file, AudioFormatManager& formats, String& error,
                                     std::atomic<float>* progress)
{
    if (! file.existsAsFile())
    {
        error = "Arquivo SFZ nao encontrado.";
        return nullptr;
    }

    SfzParser parser;
    parser.parse (file.loadFileAsString());

    if (parser.regions.empty())
    {
        error = "O SFZ nao tem nenhuma <region>.";
        return nullptr;
    }

    struct Loaded { std::shared_ptr<const AudioBuffer<float>> data; double rate = 44100.0; };
    std::map<String, Loaded> cache;
    int64 totalSamples = 0;
    int missing = 0;

    const File base = file.getParentDirectory();
    const String defaultPath = parser.control.count ("default_path") ? parser.control["default_path"] : String();

    auto instrument = std::make_shared<Instrument>();
    instrument->name = file.getFileNameWithoutExtension();
    instrument->sourcePath = file.getFullPathName();

    size_t regionIndex = 0;

    for (auto& op : parser.regions)
    {
        if (progress != nullptr)
            progress->store ((float) regionIndex / (float) parser.regions.size());

        ++regionIndex;

        auto has = [&] (const char* k) { return op.find (k) != op.end(); };
        auto get = [&] (const char* k) { auto it = op.find (k); return it == op.end() ? String() : it->second; };

        const String sample = get ("sample");
        if (sample.isEmpty() || sample.startsWithChar ('*'))
            continue;

        const String trigger = get ("trigger");
        if (trigger == "release" || trigger == "release_key")
            continue;

        const File f = base.getChildFile ((defaultPath + sample).replaceCharacter ('\\', '/'));
        const String key = f.getFullPathName();

        auto it = cache.find (key);

        if (it == cache.end())
        {
            Loaded loaded;
            std::unique_ptr<AudioFormatReader> reader (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);

            if (reader != nullptr && reader->lengthInSamples >= 2 && reader->lengthInSamples <= 100000000)
            {
                totalSamples += reader->lengthInSamples;

                if (totalSamples > 150000000)
                {
                    error = "Instrumento grande demais para carregar.";
                    return nullptr;
                }

                auto buffer = std::make_shared<AudioBuffer<float>> (jmin (2, (int) reader->numChannels),
                                                                    (int) reader->lengthInSamples);
                reader->read (buffer.get(), 0, (int) reader->lengthInSamples, 0, true, true);
                loaded.data = buffer;
                loaded.rate = reader->sampleRate;
            }

            it = cache.emplace (key, std::move (loaded)).first;
        }

        if (it->second.data == nullptr)
        {
            ++missing;
            continue;
        }

        Zone z;
        z.data = it->second.data;
        z.sourceRate = it->second.rate;
        z.file = key;
        z.name = f.getFileNameWithoutExtension();

        int lokey = sfzNote (get ("lokey"), 0);
        int hikey = sfzNote (get ("hikey"), 127);
        int center = sfzNote (get ("pitch_keycenter"), 60);

        if (has ("key"))
        {
            lokey = hikey = sfzNote (get ("key"), 60);
            center = has ("pitch_keycenter") ? sfzNote (get ("pitch_keycenter"), 60) : lokey;
        }

        z.lowNote = lokey;
        z.highNote = hikey;
        z.rootNote = center;
        z.lowVel = jlimit (0, 127, has ("lovel") ? get ("lovel").getIntValue() : 0);
        z.highVel = jlimit (0, 127, has ("hivel") ? get ("hivel").getIntValue() : 127);

        z.gain = (float) std::pow (10.0, jlimit (-60.0, 24.0, get ("volume").getDoubleValue()) / 20.0);
        z.pan = jlimit (-1.0f, 1.0f, (float) get ("pan").getDoubleValue() / 100.0f);
        z.tuneCents = (float) (get ("tune").getDoubleValue() + get ("transpose").getDoubleValue() * 100.0);

        z.seqLength = jmax (1, has ("seq_length") ? get ("seq_length").getIntValue() : 1);
        z.seqPosition = jlimit (1, z.seqLength, has ("seq_position") ? get ("seq_position").getIntValue() : 1);
        z.lowRand = jlimit (0.0f, 1.0f, has ("lorand") ? (float) get ("lorand").getDoubleValue() : 0.0f);
        z.highRand = jlimit (0.0f, 1.0f, has ("hirand") ? (float) get ("hirand").getDoubleValue() : 1.0f);

        const String mode = get ("loop_mode");
        const int len = z.data->getNumSamples();

        if (mode == "loop_continuous" || mode == "loop_sustain")
        {
            int ls0 = has ("loop_start") ? get ("loop_start").getIntValue() : 0;
            int le0 = has ("loop_end") ? get ("loop_end").getIntValue() : len - 1;

            if (ls0 < 0 || le0 <= ls0 || le0 > len - 1)
            {
                ls0 = 0;
                le0 = len - 1;
            }

            z.loop = true;
            z.loopStart = ls0;
            z.loopEnd = le0;
        }

        if (z.lowNote > z.highNote || z.lowVel > z.highVel)
            continue;

        instrument->zones.push_back (std::move (z));

        if (instrument->zones.size() > 4096)
        {
            error = "SFZ com regioes demais.";
            return nullptr;
        }
    }

    if (instrument->zones.empty())
    {
        error = missing > 0 ? "Nenhuma amostra do SFZ foi encontrada.\nConfira se as pastas dos WAVs estao junto do arquivo .sfz."
                            : "Nenhuma regiao utilizavel no SFZ.";
        return nullptr;
    }

    return instrument;
}
} // namespace ls
