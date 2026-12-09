#pragma once

#include "MappingLogic.h"
#include "PluginProcessor.h"

// Grade do Mapping Editor (parecida com a do Kontakt): teclas na horizontal, velocity na vertical,
// cada zona e um retangulo. Arraste um arquivo de audio para uma tecla para criar uma zona nela.
class MappingGrid : public juce::Component,
                    public juce::FileDragAndDropTarget
{
public:
    explicit MappingGrid (LightSamplerProcessor& processor);

    void setSlot (int newSlot);
    int getSelected() const noexcept { return selected; }
    void setSelected (int index);
    void setNoteWidth (int width);
    int getNoteWidth() const noexcept { return noteWidth; }

    std::function<void()> onSelectionChanged;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int x, int) override { setDragNote (noteAt (x)); }
    void fileDragMove (const juce::StringArray&, int x, int) override { setDragNote (noteAt (x)); }
    void fileDragExit (const juce::StringArray&) override { setDragNote (-1); }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    static constexpr int keyStripHeight = 40;

private:
    float velHeight() const noexcept { return (float) getHeight() - (float) keyStripHeight; }
    float rowHeight() const noexcept { return velHeight() / 127.0f; }
    int noteAt (int x) const noexcept { return juce::jlimit (0, 127, x / noteWidth); }
    juce::Rectangle<float> zoneRect (const ls::Zone& zone) const noexcept;
    int zoneAt (juce::Point<int> point, const ls::Instrument& inst) const;
    ls::mapping::DragMode modeAt (juce::Point<int> point, juce::Rectangle<float> rect) const;
    void setDragNote (int note);

    LightSamplerProcessor& proc;
    int slot = 0;
    int selected = -1;
    int noteWidth = 12;
    int dragNote = -1; // tecla sob um arquivo sendo arrastado

    int dragIndex = -1;
    ls::mapping::DragMode dragMode = ls::mapping::DragMode::none;
    ls::Zone dragStart;
    juce::Point<int> dragOrigin;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MappingGrid)
};

// Janela inteira do Mapping Editor de um slot: barra de ferramentas, informacoes da zona selecionada,
// grade com rolagem horizontal e zoom.
class MappingEditor : public juce::Component
{
public:
    explicit MappingEditor (LightSamplerProcessor& processor);

    void setSlot (int newSlot);
    void refresh(); // chamado pelo timer do editor

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void applyToSelected (const std::function<void (ls::Zone&)>& change);
    void updateInspector();
    void changeZoom (int direction);
    void scrollToInstrument();

    LightSamplerProcessor& proc;
    int slot = 0;
    unsigned shownRevision = 0xffffffffu;
    bool shownLoading = false;
    int lastZoneCount = 0;

    juce::Viewport viewport;
    MappingGrid grid;

    juce::TextButton zoomOut { "-" }, zoomIn { "+" }, fillButton { "Preencher lacunas" }, removeButton { "Remover zona" };
    juce::Slider rootSlider, volumeSlider, panSlider, tuneSlider;
    juce::ToggleButton loopToggle { "Loop" };

    juce::Rectangle<int> titleRect, infoRect;
    std::array<juce::Rectangle<int>, 4> sliderLabels;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MappingEditor)
};
