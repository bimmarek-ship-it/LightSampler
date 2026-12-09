#include "Sf2.h"

#include <cstdint>
#include <cstring>
#include <map>

using namespace juce;

namespace ls
{
namespace
{
struct Bytes
{
    const uint8_t* p = nullptr;
    size_t size = 0;

    uint16_t u16 (size_t o) const noexcept { return (uint16_t) (p[o] | (p[o + 1] << 8)); }

    uint32_t u32 (size_t o) const noexcept
    {
        return (uint32_t) p[o] | ((uint32_t) p[o + 1] << 8) | ((uint32_t) p[o + 2] << 16) | ((uint32_t) p[o + 3] << 24);
    }
};

struct Gens
{
    int keyLo = 0, keyHi = 127, velLo = 0, velHi = 127;
    bool hasKey = false, hasVel = false;
    int target = -1; // preset: indice do instrumento (gen 41); instrumento: indice da amostra (gen 53)
    std::map<int, int> v;

    int get (int oper) const
    {
        auto it = v.find (oper);
        return it == v.end() ? 0 : it->second;
    }

    bool has (int oper) const { return v.find (oper) != v.end(); }
};

Gens readGens (const Bytes& gen, size_t g0, size_t g1, int terminalOper)
{
    Gens g;
    const size_t entries = gen.size / 4;

    for (size_t i = g0; i < g1 && i < entries; ++i)
    {
        const uint8_t* e = gen.p + i * 4;
        const int oper = e[0] | (e[1] << 8);
        const int lo = e[2], hi = e[3];
        const int amount = (int16_t) (e[2] | (e[3] << 8));

        if (oper == 43)       { g.keyLo = lo; g.keyHi = hi; g.hasKey = true; }
        else if (oper == 44)  { g.velLo = lo; g.velHi = hi; g.hasVel = true; }
        else if (oper == terminalOper) g.target = (uint16_t) amount;
        else                  g.v[oper] = amount;
    }

    return g;
}

Gens merged (const Gens& global, const Gens& local)
{
    Gens r = global;

    if (local.hasKey) { r.keyLo = local.keyLo; r.keyHi = local.keyHi; r.hasKey = true; }
    if (local.hasVel) { r.velLo = local.velLo; r.velHi = local.velHi; r.hasVel = true; }

    for (auto& kv : local.v)
        r.v[kv.first] = kv.second;

    r.target = local.target;
    return r;
}

String readName (const uint8_t* p)
{
    String s;
    for (int i = 0; i < 20 && p[i] != 0; ++i)
        s += (juce_wchar) p[i];
    return s.trim();
}
} // namespace

std::shared_ptr<Instrument> loadSf2Preset (const File& file, int presetIndex, String& error,
                                           std::atomic<float>* progress)
{
    FileInputStream in (file);

    if (in.failedToOpen())
    {
        error = "Nao foi possivel abrir o arquivo SF2.";
        return nullptr;
    }

    char hdr[12];
    if (in.read (hdr, 12) != 12 || std::memcmp (hdr, "RIFF", 4) != 0 || std::memcmp (hdr + 8, "sfbk", 4) != 0)
    {
        error = "Arquivo SF2 invalido.";
        return nullptr;
    }

    int64 smplPos = -1, smplBytes = 0;
    MemoryBlock pdta;

    while (! in.isExhausted())
    {
        char id[4];
        if (in.read (id, 4) != 4)
            break;

        const uint32_t size = (uint32_t) in.readInt();
        const int64 start = in.getPosition();

        if (std::memcmp (id, "LIST", 4) == 0 && size >= 4)
        {
            char type[4];
            if (in.read (type, 4) != 4)
                break;

            if (std::memcmp (type, "sdta", 4) == 0)
            {
                const int64 end = start + (int64) size;

                while (in.getPosition() + 8 <= end)
                {
                    char sid[4];
                    if (in.read (sid, 4) != 4)
                        break;

                    const uint32_t ssz = (uint32_t) in.readInt();
                    const int64 sstart = in.getPosition();

                    if (std::memcmp (sid, "smpl", 4) == 0)
                    {
                        smplPos = sstart;
                        smplBytes = (int64) ssz;
                    }

                    in.setPosition (sstart + (int64) ssz + (ssz & 1));
                }
            }
            else if (std::memcmp (type, "pdta", 4) == 0)
            {
                pdta.setSize (size - 4);
                if (in.read (pdta.getData(), (int) (size - 4)) != (int) (size - 4))
                {
                    error = "Arquivo SF2 incompleto.";
                    return nullptr;
                }
            }
        }

        in.setPosition (start + (int64) size + (size & 1));
    }

    if (smplPos < 0 || pdta.getSize() == 0)
    {
        error = "SF2 sem dados de amostra (ou formato nao suportado).";
        return nullptr;
    }

    Bytes phdr, pbag, pgen, inst, ibag, igen, shdr;

    {
        const auto* d = static_cast<const uint8_t*> (pdta.getData());
        const size_t total = pdta.getSize();
        size_t pos = 0;

        while (pos + 8 <= total)
        {
            Bytes all { d, total };
            const size_t sz = all.u32 (pos + 4);
            Bytes b { d + pos + 8, std::min (sz, total - pos - 8) };
            const char* id = reinterpret_cast<const char*> (d + pos);

            if (std::memcmp (id, "phdr", 4) == 0) phdr = b;
            else if (std::memcmp (id, "pbag", 4) == 0) pbag = b;
            else if (std::memcmp (id, "pgen", 4) == 0) pgen = b;
            else if (std::memcmp (id, "inst", 4) == 0) inst = b;
            else if (std::memcmp (id, "ibag", 4) == 0) ibag = b;
            else if (std::memcmp (id, "igen", 4) == 0) igen = b;
            else if (std::memcmp (id, "shdr", 4) == 0) shdr = b;

            pos += 8 + sz + (sz & 1);
        }
    }

    const size_t nPhdr = phdr.size / 38, nPbag = pbag.size / 4, nInst = inst.size / 22,
                 nIbag = ibag.size / 4, nShdr = shdr.size / 46;

    if (nPhdr < 2 || nInst < 2 || nShdr < 2 || nPbag < 2 || nIbag < 2)
    {
        error = "SF2 sem presets.";
        return nullptr;
    }

    auto instrument = std::make_shared<Instrument>();
    const size_t numPresets = nPhdr - 1;

    for (size_t i = 0; i < numPresets; ++i)
        instrument->presetNames.add (String::formatted ("%03d:%03d  ", (int) phdr.u16 (i * 38 + 22), (int) phdr.u16 (i * 38 + 20))
                                     + readName (phdr.p + i * 38));

    const size_t P = (size_t) jlimit (0, (int) numPresets - 1, presetIndex);
    instrument->presetIndex = (int) P;
    instrument->name = readName (phdr.p + P * 38);
    instrument->sourcePath = file.getFullPathName();

    std::map<std::pair<int64, int64>, std::shared_ptr<const AudioBuffer<float>>> cache;
    int64 totalSamples = 0;
    bool tooBig = false;

    auto getSample = [&] (int64 s, int64 e) -> std::shared_ptr<const AudioBuffer<float>>
    {
        const auto key = std::make_pair (s, e);

        if (auto it = cache.find (key); it != cache.end())
            return it->second;

        const int len = (int) (e - s);
        totalSamples += len;

        if (totalSamples > 150000000)
        {
            tooBig = true;
            return nullptr;
        }

        MemoryBlock raw ((size_t) len * 2);
        in.setPosition (smplPos + s * 2);

        if (in.read (raw.getData(), len * 2) != len * 2)
            return nullptr;

        auto buf = std::make_shared<AudioBuffer<float>> (1, len);
        float* dst = buf->getWritePointer (0);
        const auto* b = static_cast<const uint8_t*> (raw.getData());

        for (int k = 0; k < len; ++k)
            dst[k] = (float) (int16_t) (b[2 * k] | (b[2 * k + 1] << 8)) / 32768.0f;

        cache[key] = buf;
        return buf;
    };

    const size_t b0 = phdr.u16 (P * 38 + 24), b1 = phdr.u16 ((P + 1) * 38 + 24);
    Gens presetGlobal;
    bool hasPresetGlobal = false;

    for (size_t b = b0; b < b1 && b + 1 < nPbag && ! tooBig; ++b)
    {

        Gens pz = readGens (pgen, pbag.u16 (b * 4), pbag.u16 ((b + 1) * 4), 41);

        if (pz.target < 0)
        {
            if (b == b0) { presetGlobal = pz; hasPresetGlobal = true; }
            continue;
        }

        if (hasPresetGlobal)
            pz = merged (presetGlobal, pz);

        if ((size_t) pz.target + 1 >= nInst)
            continue;

        const size_t i0 = inst.u16 ((size_t) pz.target * 22 + 20), i1 = inst.u16 (((size_t) pz.target + 1) * 22 + 20);
        Gens instGlobal;
        bool hasInstGlobal = false;

        for (size_t ib = i0; ib < i1 && ib + 1 < nIbag && ! tooBig; ++ib)
        {
            // progresso: zona de preset atual + fracao das zonas de instrumento dentro dela
            if (progress != nullptr && b1 > b0 && i1 > i0)
                progress->store (((float) (b - b0) + (float) (ib - i0) / (float) (i1 - i0)) / (float) (b1 - b0));

            Gens iz = readGens (igen, ibag.u16 (ib * 4), ibag.u16 ((ib + 1) * 4), 53);

            if (iz.target < 0)
            {
                if (ib == i0) { instGlobal = iz; hasInstGlobal = true; }
                continue;
            }

            if (hasInstGlobal)
                iz = merged (instGlobal, iz);

            if ((size_t) iz.target + 1 >= nShdr)
                continue;

            const int keyLo = std::max (iz.keyLo, pz.keyLo), keyHi = std::min (iz.keyHi, pz.keyHi);
            const int velLo = std::max (iz.velLo, pz.velLo), velHi = std::min (iz.velHi, pz.velHi);

            if (keyLo > keyHi || velLo > velHi)
                continue;

            const size_t so = (size_t) iz.target * 46;
            const int type = shdr.u16 (so + 44);

            if (type & 0x8000) // amostra em ROM
                continue;

            const int64 start = (int64) shdr.u32 (so + 20) + iz.get (0) + (int64) iz.get (4) * 32768;
            const int64 end = (int64) shdr.u32 (so + 24) + iz.get (1) + (int64) iz.get (12) * 32768;

            if (start < 0 || end <= start + 1 || end * 2 > smplBytes)
                continue;

            const int len = (int) (end - start);
            auto data = getSample (start, end);

            if (data == nullptr)
                continue;

            Zone z;
            z.data = data;
            z.name = readName (shdr.p + so);
            z.sourceRate = shdr.u32 (so + 36) > 0 ? (double) shdr.u32 (so + 36) : 44100.0;
            z.lowNote = keyLo;
            z.highNote = keyHi;
            z.lowVel = velLo;
            z.highVel = velHi;

            const int original = shdr.p[so + 40];
            const int override = iz.has (58) ? iz.get (58) : -1;
            z.rootNote = (override >= 0 && override <= 127) ? override : (original <= 127 ? original : 60);

            const int correction = (int8_t) shdr.p[so + 41];
            z.tuneCents = (float) (correction + iz.get (52) + pz.get (52) + (iz.get (51) + pz.get (51)) * 100);

            const int att = jlimit (0, 1440, iz.get (48) + pz.get (48));
            z.gain = (float) std::pow (10.0, -att / 200.0);

            z.pan = jlimit (-1.0f, 1.0f, (float) (iz.get (17) + pz.get (17)) / 500.0f);
            if (std::abs (z.pan) < 0.001f)
                z.pan = type == 4 ? -1.0f : (type == 2 ? 1.0f : 0.0f);

            const int mode = iz.has (54) ? (iz.get (54) & 3) : 0;
            const int64 ls0 = (int64) shdr.u32 (so + 28) + iz.get (2) + (int64) iz.get (45) * 32768 - start;
            const int64 le0 = (int64) shdr.u32 (so + 32) + iz.get (3) + (int64) iz.get (50) * 32768 - start;

            if ((mode == 1 || mode == 3) && ls0 >= 0 && le0 > ls0 && le0 <= len - 1)
            {
                z.loop = true;
                z.loopStart = (int) ls0;
                z.loopEnd = (int) le0;
            }

            instrument->zones.push_back (std::move (z));

            if (instrument->zones.size() > 4096)
                tooBig = true;
        }
    }

    if (tooBig)
    {
        error = "Preset grande demais para carregar.";
        return nullptr;
    }

    if (instrument->zones.empty())
    {
        error = "Esse preset do SF2 nao tem amostras utilizaveis.";
        return nullptr;
    }

    return instrument;
}
} // namespace ls
