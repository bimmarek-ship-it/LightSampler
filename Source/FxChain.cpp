#include "FxChain.h"

using namespace juce;

// Janela do plugin (a interface grafica do proprio efeito)
class FxChain::Window : public DocumentWindow
{
public:
    Window (const String& title, AudioProcessorEditor* editor, std::function<void()> onClose)
        : DocumentWindow (title, Colour (0xff22262e), DocumentWindow::closeButton), closeCallback (std::move (onClose))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override { closeCallback(); }

private:
    std::function<void()> closeCallback;
};

FxChain::FxChain (PluginHost& h, int numSlots) : host (h)
{
    for (int i = 0; i < numSlots; ++i)
        slots.push_back (std::make_unique<Slot>());

    midi.ensureSize (2048);
}

FxChain::~FxChain()
{
    alive->store (false);

    for (auto& s : slots)
        s->window.reset(); // as janelas precisam sumir antes dos plugins
}

void FxChain::prepare (double sr, int block)
{
    const ScopedLock sl (lock);
    sampleRate = sr;
    blockSize = block;

    for (auto& s : slots)
        if (s->instance != nullptr)
        {
            s->instance->releaseResources();
            s->instance->setRateAndBufferSizeDetails (sr, block);
            s->instance->prepareToPlay (sr, block);
        }
}

void FxChain::process (AudioBuffer<float>& buffer)
{
    const ScopedTryLock sl (lock);

    if (! sl.isLocked())
        return; // a interface esta trocando um plugin: esse bloco passa sem efeito

    for (auto& s : slots)
        if (s->instance != nullptr && ! s->bypass.load())
        {
            midi.clear();
            s->instance->processBlock (buffer, midi);
        }
}

void FxChain::updateActive()
{
    bool any = false;

    for (auto& s : slots)
        any = any || (s->instance != nullptr && ! s->bypass.load());

    anyActive.store (any);
    ++revision;
}

void FxChain::setError (const String& message)
{
    const ScopedLock sl (errorLock);
    lastError = message;
}

bool FxChain::takeError (String& message)
{
    const ScopedLock sl (errorLock);

    if (lastError.isEmpty())
        return false;

    message = lastError;
    lastError.clear();
    return true;
}

bool FxChain::configureStereo (AudioPluginInstance& instance, String& error) const
{
    auto layout = instance.getBusesLayout();

    for (auto& set : layout.inputBuses)  set = AudioChannelSet::disabled();
    for (auto& set : layout.outputBuses) set = AudioChannelSet::disabled();

    if (layout.outputBuses.isEmpty())
    {
        error = "Esse plugin nao tem saida de audio.";
        return false;
    }

    layout.outputBuses.set (0, AudioChannelSet::stereo());

    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.set (0, AudioChannelSet::stereo());

    if (! instance.setBusesLayout (layout))
    {
        error = "Esse plugin nao aceita entrada e saida estereo.";
        return false;
    }

    if (instance.getTotalNumOutputChannels() < 1 || instance.getTotalNumOutputChannels() > 2
        || instance.getTotalNumInputChannels() > 2)
    {
        error = "Esse plugin usa uma configuracao de canais que o Light Sampler nao suporta.";
        return false;
    }

    return true;
}

void FxChain::load (int slot, const PluginDescription& description)
{
    startLoad (slot, description, {}, false, false);
}

void FxChain::startLoad (int slot, const PluginDescription& description, const String& stateBase64, bool bypass, bool fromRestore)
{
    if (! valid (slot))
        return;

    auto& s = *slots[(size_t) slot];
    const int generation = ++s.generation; // uma carga mais nova cancela a anterior
    s.loading.store (true);
    ++revision;

    auto flag = alive;

    host.formats.createPluginInstanceAsync (description, sampleRate, blockSize,
        [this, flag, slot, generation, description, stateBase64, bypass, fromRestore]
        (std::unique_ptr<AudioPluginInstance> instance, const String& error)
        {
            if (! flag->load())
                return;

            auto& slotRef = *slots[(size_t) slot];

            if (slotRef.generation.load() != generation)
                return; // substituido ou removido enquanto carregava

            slotRef.loading.store (false);

            if (instance == nullptr)
            {
                if (fromRestore)
                {
                    // guarda o que o projeto tinha, para nao perder o estado se o plugin voltar
                    auto e = std::make_unique<XmlElement> ("SLOT");
                    e->setAttribute ("index", slot);
                    e->setAttribute ("bypass", bypass ? 1 : 0);
                    e->setAttribute ("state", stateBase64);
                    e->addChildElement (description.createXml().release());
                    slotRef.missingXml = e->toString (XmlElement::TextFormat().singleLine());
                    slotRef.name = description.name;
                }
                else
                {
                    setError ("Nao foi possivel carregar \"" + description.name + "\".\n" + error);
                }

                ++revision;
                return;
            }

            finishInstall (slot, std::move (instance), description, stateBase64, bypass);
        });
}

void FxChain::finishInstall (int slot, std::unique_ptr<AudioPluginInstance> instance, const PluginDescription& description,
                             const String& stateBase64, bool bypass)
{
    String error;

    if (! configureStereo (*instance, error))
    {
        setError ("\"" + description.name + "\": " + error);
        ++revision;
        return;
    }

    if (stateBase64.isNotEmpty())
    {
        MemoryBlock state;

        if (state.fromBase64Encoding (stateBase64))
            instance->setStateInformation (state.getData(), (int) state.getSize());
    }

    instance->setRateAndBufferSizeDetails (sampleRate, blockSize);
    instance->prepareToPlay (sampleRate, blockSize);

    auto& s = *slots[(size_t) slot];
    s.window.reset(); // a janela do plugin antigo fecha antes dele sair

    std::unique_ptr<AudioPluginInstance> old;

    {
        const ScopedLock sl (lock);
        old = std::move (s.instance);
        s.instance = std::move (instance);
        s.description = description;
        s.name = description.name;
        s.missingXml.clear();
        s.bypass.store (bypass);
        updateActive();
    }

    old.reset(); // destruido fora do lock, ja sem uso pela thread de audio
}

void FxChain::clear (int slot)
{
    if (! valid (slot))
        return;

    auto& s = *slots[(size_t) slot];
    ++s.generation; // cancela carga em andamento
    s.loading.store (false);
    s.window.reset();

    std::unique_ptr<AudioPluginInstance> old;

    {
        const ScopedLock sl (lock);
        old = std::move (s.instance);
        s.name.clear();
        s.missingXml.clear();
        s.bypass.store (false);
        updateActive();
    }

    old.reset();
}

void FxChain::clearAll()
{
    for (int i = 0; i < size(); ++i)
        clear (i);
}

void FxChain::setBypassed (int slot, bool bypassed)
{
    if (valid (slot))
    {
        slots[(size_t) slot]->bypass.store (bypassed);
        updateActive();
    }
}

void FxChain::showEditor (int slot)
{
    if (! valid (slot))
        return;

    auto& s = *slots[(size_t) slot];

    if (s.instance == nullptr)
        return;

    if (s.window != nullptr)
    {
        s.window->toFront (true);
        return;
    }

    if (! s.instance->hasEditor())
    {
        setError ("\"" + s.name + "\" nao tem janela propria.");
        return;
    }

    auto* editor = s.instance->createEditorIfNeeded();

    if (editor == nullptr)
        return;

    auto flag = alive;
    s.window = std::make_unique<Window> (s.name, editor, [this, flag, slot]
    {
        MessageManager::callAsync ([this, flag, slot]
        {
            if (flag->load())
                slots[(size_t) slot]->window.reset();
        });
    });
}

bool FxChain::isLoaded (int slot) const   { return valid (slot) && slots[(size_t) slot]->instance != nullptr; }
bool FxChain::isLoading (int slot) const  { return valid (slot) && slots[(size_t) slot]->loading.load(); }
bool FxChain::isMissing (int slot) const  { return valid (slot) && slots[(size_t) slot]->missingXml.isNotEmpty(); }
bool FxChain::isBypassed (int slot) const { return valid (slot) && slots[(size_t) slot]->bypass.load(); }
String FxChain::getName (int slot) const  { return valid (slot) ? slots[(size_t) slot]->name : String(); }

int FxChain::getNumLoaded() const
{
    int n = 0;

    for (int i = 0; i < size(); ++i)
        n += isLoaded (i) ? 1 : 0;

    return n;
}

String FxChain::slotXml (int slot) const
{
    auto& s = *slots[(size_t) slot];

    if (s.instance == nullptr)
        return s.missingXml;

    XmlElement e ("SLOT");
    e.setAttribute ("index", slot);
    e.setAttribute ("bypass", s.bypass.load() ? 1 : 0);

    MemoryBlock state;
    s.instance->getStateInformation (state);
    e.setAttribute ("state", state.toBase64Encoding());
    e.addChildElement (s.description.createXml().release());
    return e.toString (XmlElement::TextFormat().singleLine());
}

String FxChain::saveState() const
{
    XmlElement root ("FXCHAIN");

    for (int i = 0; i < size(); ++i)
        if (auto e = parseXML (slotXml (i)))
            root.addChildElement (e.release());

    return root.getNumChildElements() > 0 ? root.toString (XmlElement::TextFormat().singleLine()) : String();
}

void FxChain::restoreState (const String& xmlText)
{
    auto xml = parseXML (xmlText);
    std::vector<bool> keep ((size_t) size(), false);

    if (xml != nullptr)
    {
        for (auto* e : xml->getChildWithTagNameIterator ("SLOT"))
        {
            const int index = e->getIntAttribute ("index", -1);
            auto* descXml = e->getChildByName ("PLUGIN");
            PluginDescription description;

            if (! valid (index) || descXml == nullptr || ! description.loadFromXml (*descXml))
                continue;

            keep[(size_t) index] = true;
            auto& s = *slots[(size_t) index];
            const bool bypass = e->getBoolAttribute ("bypass");

            if (s.instance != nullptr && s.description.isDuplicateOf (description))
            {
                setBypassed (index, bypass); // mesmo plugin ja carregado: nao recarrega
                continue;
            }

            clear (index);
            startLoad (index, description, e->getStringAttribute ("state"), bypass, true);
        }
    }

    for (int i = 0; i < size(); ++i)
        if (! keep[(size_t) i])
            clear (i);
}
