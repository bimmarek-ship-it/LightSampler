#include "MappingEditor.h"
#include "TypingKeys.h"

using namespace juce;

namespace
{
String noteLabel (int note) { return String (ls::typing::noteName (note)); }

bool isBlackKey (int note)
{
    static const bool black[12] = { false, true, false, true, false, false, true, false, true, false, true, false };
    return black[note % 12];
}

Colour zoneColour (const ls::Zone& zone)
{
    const auto hue = (float) (zone.name.hashCode() & 0xffff) / 65535.0f;
    return Colour::fromHSV (hue, 0.55f, 0.92f, 1.0f);
}

const int noteWidths[] = { 8, 12, 16, 24, 32 };
} // namespace

//==============================================================================
MappingGrid::MappingGrid (LightSamplerProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
}

void MappingGrid::setSlot (int newSlot)
{
    slot = newSlot;
    setSelected (-1);
    repaint();
}

void MappingGrid::setSelected (int index)
{
    if (index == selected)
        return;

    selected = index;
    repaint();

    if (onSelectionChanged)
        onSelectionChanged();
}

void MappingGrid::setNoteWidth (int width)
{
    noteWidth = width;
    setSize (128 * noteWidth, getHeight());
}

void MappingGrid::setDragNote (int note)
{
    if (note != dragNote)
    {
        dragNote = note;
        repaint();
    }
}

Rectangle<float> MappingGrid::zoneRect (const ls::Zone& z) const noexcept
{
    const float row = rowHeight();
    const int lowVel = std::max (1, z.lowVel);

    return { (float) (z.lowNote * noteWidth),
             (float) (127 - z.highVel) * row,
             (float) ((z.highNote - z.lowNote + 1) * noteWidth),
             (float) (z.highVel - lowVel + 1) * row };
}

int MappingGrid::zoneAt (Point<int> point, const ls::Instrument& inst) const
{
    const auto p = point.toFloat();

    // a zona ja selecionada tem prioridade (para continuar arrastando mesmo com zonas sobrepostas)
    if (selected >= 0 && selected < (int) inst.zones.size() && zoneRect (inst.zones[(size_t) selected]).contains (p))
        return selected;

    for (int i = (int) inst.zones.size(); --i >= 0;)
        if (zoneRect (inst.zones[(size_t) i]).contains (p))
            return i;

    return -1;
}

ls::mapping::DragMode MappingGrid::modeAt (Point<int> p, Rectangle<float> rect) const
{
    using Mode = ls::mapping::DragMode;
    const float edgeX = jmin (6.0f, rect.getWidth() / 3.0f), edgeY = jmin (6.0f, rect.getHeight() / 3.0f);

    if ((float) p.x - rect.getX() <= edgeX)          return Mode::left;
    if (rect.getRight() - (float) p.x <= edgeX)      return Mode::right;
    if ((float) p.y - rect.getY() <= edgeY)          return Mode::top;
    if (rect.getBottom() - (float) p.y <= edgeY)     return Mode::bottom;
    return Mode::move;
}

void MappingGrid::paint (Graphics& g)
{
    using namespace ls::mapping;
    const float vh = velHeight();
    const float nw = (float) noteWidth;

    g.fillAll (Colour (0xff25272b));

    // colunas das teclas pretas um pouco mais escuras, como num piano roll
    for (int n = 0; n < 128; ++n)
        if (isBlackKey (n))
        {
            g.setColour (Colour (0x30000000));
            g.fillRect ((float) n * nw, 0.0f, nw, vh);
        }

    for (int n = 0; n < 128; ++n)
    {
        if (n % 12 == 0)
        {
            g.setColour (Colour (0xff4f545c));
            g.fillRect ((float) n * nw, 0.0f, 1.0f, vh);
        }
        else if (noteWidth >= 12)
        {
            g.setColour (Colour (0xff30333a));
            g.fillRect ((float) n * nw, 0.0f, 1.0f, vh);
        }
    }

    g.setColour (Colour (0xff353840));
    for (int v : { 32, 64, 96 })
        g.fillRect (0.0f, (float) (127 - v) * rowHeight(), (float) getWidth(), 1.0f);

    auto inst = proc.getInstrument (slot);

    if (inst != nullptr)
    {
        for (int i = 0; i < (int) inst->zones.size(); ++i)
        {
            const auto& z = inst->zones[(size_t) i];
            const auto r = zoneRect (z);
            const auto colour = zoneColour (z);

            g.setColour (colour.withAlpha (i == selected ? 0.78f : 0.5f));
            g.fillRect (r);
            g.setColour (colour.brighter (0.3f));
            g.drawRect (r, 1.0f);

            {
                Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (r.toNearestInt());
                g.setColour (Colours::white);
                g.setFont (Font (FontOptions (11.0f)));
                g.drawText (z.name, r.reduced (3.0f, 1.0f), Justification::topLeft, true);
            }

            // marcador da nota raiz
            const float cx = ((float) z.rootNote + 0.5f) * nw, by = r.getBottom();
            Path root;
            root.addTriangle (cx - 4.0f, by, cx + 4.0f, by, cx, by - 7.0f);
            g.setColour (Colours::white.withAlpha (0.9f));
            g.fillPath (root);
        }

        if (selected >= 0 && selected < (int) inst->zones.size())
        {
            g.setColour (Colours::white);
            g.drawRect (zoneRect (inst->zones[(size_t) selected]), 2.0f);
        }
    }

    if (inst == nullptr || inst->zones.empty())
    {
        g.setColour (Colour (0xff7f8a9c));
        g.setFont (Font (FontOptions (14.0f)));
        g.drawText ("Arraste arquivos de audio para a tecla desejada", getLocalBounds().withHeight ((int) vh),
                    Justification::centred);
    }

    if (dragNote >= 0)
    {
        g.setColour (Colour (0x59ff9f2e));
        g.fillRect ((float) dragNote * nw, 0.0f, nw, vh);
        g.setColour (Colour (0xffff9f2e));
        g.setFont (Font (FontOptions (13.0f, Font::bold)));
        g.drawText ("Soltar em " + noteLabel (dragNote), jmax (0, dragNote * noteWidth - 40), 6, 120, 18,
                    Justification::centredLeft);
    }

    // faixa do teclado
    const float stripTop = vh, blackBottom = vh + (float) keyStripHeight * 0.62f;
    int lo = -1, hi = -1;

    if (inst != nullptr && selected >= 0 && selected < (int) inst->zones.size())
    {
        lo = inst->zones[(size_t) selected].lowNote;
        hi = inst->zones[(size_t) selected].highNote;
    }

    for (int n = 0; n < 128; ++n)
    {
        const float x = (float) n * nw;
        const bool inSelection = n >= lo && n <= hi;

        g.setColour (inSelection ? Colour (0xffffc878) : Colour (0xffe9e9e9));
        g.fillRect (x, stripTop, nw, (float) keyStripHeight);

        if (isBlackKey (n))
        {
            g.setColour (inSelection ? Colour (0xffb86a10) : Colour (0xff1c1e22));
            g.fillRect (x, stripTop, nw, blackBottom - stripTop);
        }

        g.setColour (Colour (0xff9a9da3));
        g.fillRect (x, stripTop, 1.0f, (float) keyStripHeight);
    }

    g.setColour (Colour (0xff15171a));
    g.setFont (Font (FontOptions (11.0f)));

    for (int n = 0; n < 128; n += 12)
        g.drawText (noteLabel (n), n * noteWidth + 2, (int) blackBottom, 40, keyStripHeight - (int) (blackBottom - stripTop),
                    Justification::centredLeft, false);
}

void MappingGrid::mouseDown (const MouseEvent& e)
{
    grabKeyboardFocus();

    auto inst = proc.getInstrument (slot);
    const int index = inst != nullptr ? zoneAt (e.getPosition(), *inst) : -1;

    setSelected (index);
    dragIndex = index;
    dragMode = ls::mapping::DragMode::none;

    if (index >= 0)
    {
        dragStart = inst->zones[(size_t) index];
        dragOrigin = e.getPosition();
        dragMode = modeAt (e.getPosition(), zoneRect (dragStart));
    }
}

void MappingGrid::mouseDrag (const MouseEvent& e)
{
    if (dragIndex < 0 || dragMode == ls::mapping::DragMode::none)
        return;

    const int deltaNotes = (int) std::lround ((double) (e.x - dragOrigin.x) / (double) noteWidth);
    const int deltaVelocity = (int) std::lround (-(double) (e.y - dragOrigin.y) / (double) rowHeight());

    proc.updateZone (slot, dragIndex, ls::mapping::applyDrag (dragStart, dragMode, deltaNotes, deltaVelocity));
    repaint();
}

void MappingGrid::mouseUp (const MouseEvent&)
{
    dragIndex = -1;
    dragMode = ls::mapping::DragMode::none;
}

void MappingGrid::mouseMove (const MouseEvent& e)
{
    using Mode = ls::mapping::DragMode;
    auto inst = proc.getInstrument (slot);
    const int index = inst != nullptr ? zoneAt (e.getPosition(), *inst) : -1;
    auto cursor = MouseCursor::NormalCursor;

    if (index >= 0)
    {
        switch (modeAt (e.getPosition(), zoneRect (inst->zones[(size_t) index])))
        {
            case Mode::left:
            case Mode::right:  cursor = MouseCursor::LeftRightResizeCursor; break;
            case Mode::top:
            case Mode::bottom: cursor = MouseCursor::UpDownResizeCursor; break;
            case Mode::move:   cursor = MouseCursor::DraggingHandCursor; break;
            case Mode::none:   break;
        }
    }

    setMouseCursor (cursor);
}

bool MappingGrid::keyPressed (const KeyPress& key)
{
    if ((key == KeyPress::deleteKey || key == KeyPress::backspaceKey) && selected >= 0)
    {
        const int index = selected;
        setSelected (-1);
        proc.removeZone (slot, index);
        return true;
    }

    return false; // as outras teclas seguem para a janela (teclado do PC toca notas)
}

bool MappingGrid::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files)
        if (ls::mapping::isAudioFile (File (f)))
            return true;

    return false;
}

void MappingGrid::filesDropped (const StringArray& files, int x, int)
{
    Array<File> audio;

    for (auto& f : files)
        if (ls::mapping::isAudioFile (File (f)))
            audio.add (File (f));

    std::sort (audio.begin(), audio.end(), [] (const File& a, const File& b) { return a.getFileName() < b.getFileName(); });

    const int note = noteAt (x);
    setDragNote (-1);

    if (! audio.isEmpty())
        proc.addZonesFromFilesAsync (slot, audio, note);
}

//==============================================================================
MappingEditor::MappingEditor (LightSamplerProcessor& p) : proc (p), grid (p)
{
    viewport.setViewedComponent (&grid, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);

    grid.onSelectionChanged = [this] { updateInspector(); repaint(); };

    for (auto* b : { &zoomOut, &zoomIn, &fillButton, &removeButton })
        addAndMakeVisible (b);

    zoomOut.onClick = [this] { changeZoom (-1); };
    zoomIn.onClick = [this] { changeZoom (+1); };
    fillButton.onClick = [this] { proc.fillZoneGaps (slot); };
    removeButton.onClick = [this]
    {
        const int index = grid.getSelected();

        if (index >= 0)
        {
            grid.setSelected (-1);
            proc.removeZone (slot, index);
        }
    };

    for (auto* s : { &rootSlider, &volumeSlider, &panSlider, &tuneSlider })
    {
        s->setSliderStyle (Slider::LinearHorizontal);
        s->setTextBoxStyle (Slider::TextBoxRight, false, 54, 20);
        addAndMakeVisible (s);
    }

    rootSlider.setRange (0.0, 127.0, 1.0);
    rootSlider.textFromValueFunction = [] (double v) { return noteLabel ((int) v); };
    rootSlider.valueFromTextFunction = [this] (const String& text)
    {
        const int n = LightSamplerProcessor::parseNoteFromName (text.trim());
        return n >= 0 ? (double) n : rootSlider.getValue();
    };

    volumeSlider.setRange (-48.0, 12.0, 0.1);
    volumeSlider.setTextValueSuffix (" dB");
    panSlider.setRange (-100.0, 100.0, 1.0);
    tuneSlider.setRange (-12.0, 12.0, 0.01);
    tuneSlider.setTextValueSuffix (" st");

    rootSlider.onValueChange = [this] { applyToSelected ([this] (ls::Zone& z) { z.rootNote = (int) rootSlider.getValue(); }); };
    volumeSlider.onValueChange = [this] { applyToSelected ([this] (ls::Zone& z) { z.gain = Decibels::decibelsToGain ((float) volumeSlider.getValue(), -48.0f); }); };
    panSlider.onValueChange = [this] { applyToSelected ([this] (ls::Zone& z) { z.pan = (float) panSlider.getValue() / 100.0f; }); };
    tuneSlider.onValueChange = [this] { applyToSelected ([this] (ls::Zone& z) { z.tuneCents = (float) tuneSlider.getValue() * 100.0f; }); };

    addAndMakeVisible (loopToggle);
    loopToggle.onClick = [this]
    {
        applyToSelected ([this] (ls::Zone& z)
        {
            z.loop = loopToggle.getToggleState();

            if (z.loop && z.loopEnd <= z.loopStart && z.data != nullptr)
            {
                z.loopStart = 0; // sem pontos de loop definidos: repete a amostra inteira
                z.loopEnd = z.data->getNumSamples() - 1;
            }
        });
    };

    updateInspector();
}

void MappingEditor::setSlot (int newSlot)
{
    slot = newSlot;
    grid.setSlot (slot);
    shownRevision = 0xffffffffu;
    auto inst = proc.getInstrument (slot);
    lastZoneCount = inst != nullptr ? (int) inst->zones.size() : 0;
    scrollToInstrument();
    refresh();
    repaint();
}

void MappingEditor::refresh()
{
    const unsigned revision = proc.getSlotRevision (slot);
    const bool loadingNow = proc.isSlotLoading (slot);

    if (revision == shownRevision && loadingNow == shownLoading)
        return;

    shownRevision = revision;
    shownLoading = loadingNow;

    auto inst = proc.getInstrument (slot);
    const int count = inst != nullptr ? (int) inst->zones.size() : 0;

    if (count > lastZoneCount)
        grid.setSelected (count - 1); // zona recem-criada (arquivo solto) fica selecionada
    else if (grid.getSelected() >= count)
        grid.setSelected (-1);

    lastZoneCount = count;
    updateInspector();
    grid.repaint();
    repaint();
}

void MappingEditor::applyToSelected (const std::function<void (ls::Zone&)>& change)
{
    auto inst = proc.getInstrument (slot);
    const int index = grid.getSelected();

    if (inst == nullptr || index < 0 || index >= (int) inst->zones.size())
        return;

    ls::Zone z = inst->zones[(size_t) index];
    change (z);
    proc.updateZone (slot, index, z);
    grid.repaint();
    repaint (infoRect);
}

void MappingEditor::updateInspector()
{
    auto inst = proc.getInstrument (slot);
    const int index = grid.getSelected();
    const bool has = inst != nullptr && index >= 0 && index < (int) inst->zones.size();

    for (auto* c : std::initializer_list<Component*> { &rootSlider, &volumeSlider, &panSlider, &tuneSlider, &loopToggle, &removeButton })
        c->setEnabled (has);

    if (! has)
        return;

    const auto& z = inst->zones[(size_t) index];

    // nao mexe no controle que esta sendo arrastado agora
    if (! rootSlider.isMouseButtonDown())   rootSlider.setValue (z.rootNote, dontSendNotification);
    if (! volumeSlider.isMouseButtonDown()) volumeSlider.setValue (Decibels::gainToDecibels (z.gain, -48.0f), dontSendNotification);
    if (! panSlider.isMouseButtonDown())    panSlider.setValue (z.pan * 100.0f, dontSendNotification);
    if (! tuneSlider.isMouseButtonDown())   tuneSlider.setValue (z.tuneCents / 100.0f, dontSendNotification);
    loopToggle.setToggleState (z.loop, dontSendNotification);
}

void MappingEditor::changeZoom (int direction)
{
    const int count = (int) (sizeof (noteWidths) / sizeof (noteWidths[0]));
    int current = 0;

    for (int i = 0; i < count; ++i)
        if (noteWidths[i] == grid.getNoteWidth())
            current = i;

    const int next = jlimit (0, count - 1, current + direction);

    if (next == current)
        return;

    // mantem a nota que estava no centro da tela
    const int centreNote = (viewport.getViewPositionX() + viewport.getViewWidth() / 2) / grid.getNoteWidth();
    grid.setNoteWidth (noteWidths[next]);
    viewport.setViewPosition (jmax (0, centreNote * noteWidths[next] - viewport.getViewWidth() / 2), 0);
}

void MappingEditor::scrollToInstrument()
{
    auto inst = proc.getInstrument (slot);
    int first = 36; // sem zonas: regiao central

    if (inst != nullptr && ! inst->zones.empty())
    {
        first = 127;

        for (auto& z : inst->zones)
            first = jmin (first, z.lowNote);
    }

    viewport.setViewPosition (jmax (0, first * grid.getNoteWidth() - 24), 0);
}

void MappingEditor::paint (Graphics& g)
{
    g.fillAll (Colour (0xff1c1e22));

    auto inst = proc.getInstrument (slot);

    g.setColour (Colours::white);
    g.setFont (Font (FontOptions (14.0f, Font::bold)));
    g.drawText ("Mapping Editor  -  Slot " + String (slot + 1) + (inst != nullptr ? ":  " + inst->name : String()),
                titleRect, Justification::centredLeft, true);

    if (shownLoading)
    {
        g.setColour (Colours::orange);
        g.setFont (Font (FontOptions (12.0f)));
        g.drawText ("Carregando...", titleRect, Justification::centredRight);
    }

    g.setColour (Colour (0xff9aa4b5));
    g.setFont (Font (FontOptions (12.0f)));

    String keyRange = "-", velRange = "-", sample = "(nenhuma zona selecionada)";
    const int index = grid.getSelected();

    if (inst != nullptr && index >= 0 && index < (int) inst->zones.size())
    {
        const auto& z = inst->zones[(size_t) index];
        keyRange = noteLabel (z.lowNote) + " - " + noteLabel (z.highNote);
        velRange = String (std::max (1, z.lowVel)) + " - " + String (z.highVel);
        sample = z.name;
    }

    g.drawText ("Faixa de teclas: " + keyRange + "     Velocity: " + velRange + "     Amostra: " + sample,
                infoRect, Justification::centredLeft, true);

    static const char* const labels[4] = { "Raiz", "Volume", "Pan", "Afin." };

    for (size_t i = 0; i < sliderLabels.size(); ++i)
        g.drawText (labels[i], sliderLabels[i], Justification::centredLeft);
}

void MappingEditor::resized()
{
    auto r = getLocalBounds();

    auto header = r.removeFromTop (30);
    removeButton.setBounds (header.removeFromRight (110).reduced (2));
    fillButton.setBounds (header.removeFromRight (140).reduced (2));
    zoomIn.setBounds (header.removeFromRight (30).reduced (2));
    zoomOut.setBounds (header.removeFromRight (30).reduced (2));
    titleRect = header.reduced (6, 0);

    auto info = r.removeFromTop (58);
    infoRect = info.removeFromTop (24).reduced (6, 0);

    auto row = info.reduced (6, 2);
    Slider* sliders[4] = { &rootSlider, &volumeSlider, &panSlider, &tuneSlider };

    for (size_t i = 0; i < 4; ++i)
    {
        sliderLabels[i] = row.removeFromLeft (44);
        sliders[i]->setBounds (row.removeFromLeft (150));
        row.removeFromLeft (12);
    }

    loopToggle.setBounds (row.removeFromLeft (80));

    viewport.setBounds (r);
    grid.setSize (128 * grid.getNoteWidth(), viewport.getMaximumVisibleHeight() - viewport.getScrollBarThickness());
}
