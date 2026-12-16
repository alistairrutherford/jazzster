#pragma once

#include "PluginProcessor.h"

#include <chordcore/Modulation.h>
#include <chordcore/Palette.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <memory>
#include <vector>

namespace Colours {
inline const juce::Colour background{0xff17130f};
inline const juce::Colour panel{0xff231d18};
inline const juce::Colour text{0xffefe6da};
inline const juce::Colour muted{0xff9b8f80};
inline const juce::Colour accent{0xffe3a450};
inline const juce::Colour variationZone{0xff5b8fd6};
inline const juce::Colour recording{0xffd65b5b};
}  // namespace Colours

class JazzsterEditor;

/** What a pad shows. Compared each frame so pads only repaint when something changed. */
struct PadState {
    juce::String label;
    juce::String chordName;
    chordcore::SlotGroup group = chordcore::SlotGroup::Diatonic;
    bool empty = false;
    int variation = 0;
    int triggerNote = -1;
    int octaveShift = 0;
    int velocityPercent = 100;
    bool held = false;
    bool current = false;
    bool learnMode = false;
    bool armedForLearn = false;
    bool dropTarget = false;

    bool operator==(const PadState&) const = default;
};

/**
 * One chord pad. Click: play. Click a dot: pick that variation. Right-click: edit the pad.
 * Drag onto another pad: swap the two. In learn mode, a click arms the pad for the next key press.
 */
class SlotPad : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient {
public:
    SlotPad(JazzsterEditor& editor, JazzsterProcessor& p, const chordcore::Palette& palette, int slotIndex);

    void setState(const PadState& s);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    void showEditMenu();

private:
    juce::Rectangle<float> dotBounds(int variation) const;
    void stopPlaying();

    JazzsterEditor& editor;
    JazzsterProcessor& jazz;
    const chordcore::Palette& palette;
    const int slot;
    PadState state;
    int playedNote = -1;
    bool dragging = false;
    bool hoveredByDrag = false;
};

/** A suggested key change. Click to move the palette to that key. */
class ModulationCard : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit ModulationCard(JazzsterProcessor& p);
    void setSuggestion(const chordcore::ModulationSuggestion* suggestion);
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

private:
    JazzsterProcessor& jazz;
    bool active = false;
    chordcore::ModulationSuggestion suggestion;
};

/**
 * The recorded take, drawn as a small piano roll. Drag it into the DAW to drop it in as a MIDI clip;
 * click it for Save and Clear.
 */
class TakeClip : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit TakeClip(JazzsterProcessor& p);
    /** Refreshes from the processor's take; cheap when nothing changed. */
    void update(const chordcore::Take& take, bool recording);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    struct Note {
        double start, end;
        int pitch;
    };
    void showMenu();
    void saveAs();

    JazzsterProcessor& jazz;
    chordcore::Take shown;  // finalised
    std::vector<Note> notes;
    std::size_t seenEvents = static_cast<std::size_t>(-1);
    double seenEnd = -1.0;
    bool recording = false;
    bool dragStarted = false;
    std::unique_ptr<juce::FileChooser> fileChooser;
};

/** Holds the whole UI at its design size; the editor scales it to the window. */
class ScaledCanvas : public juce::Component {
public:
    std::function<void(juce::Graphics&)> onPaint;
    void paint(juce::Graphics& g) override {
        if (onPaint) onPaint(g);
    }
};

/** A keyboard that tints the chord-trigger and variation keys of the current key map. */
class ZoneKeyboard : public juce::MidiKeyboardComponent {
public:
    ZoneKeyboard(juce::MidiKeyboardState& state, const chordcore::ChordEngine& engine);

protected:
    void drawWhiteNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour lineColour, juce::Colour textColour) override;
    void drawBlackNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour noteFillColour) override;

private:
    juce::Colour zoneColour(int note) const;
    const chordcore::ChordEngine& engine;
};

class JazzsterEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer {
public:
    explicit JazzsterEditor(JazzsterProcessor&);
    ~JazzsterEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    /** Applies an edit to the palette layout and refreshes the UI. */
    void editLayout(const std::function<void(chordcore::PaletteLayout&)>& edit);
    void swapSlots(int a, int b);
    bool isLearnMode() const { return learnButton.getToggleState(); }
    void refresh() { timerCallback(); }

private:
    void timerCallback() override;
    void layoutCanvas();
    void paintCanvas(juce::Graphics&);
    void updateRecording();
    void stepVariation(int delta);
    void showSettingsMenu();
    void rebuildPresetList();
    void choosePreset();
    void savePreset();
    void loadLibraryFromFile();
    void exportLibraryToFile();
    void updateModulations(int currentSlot);
    juce::String mappingHint() const;
    juce::Rectangle<int> paletteArea() const;
    juce::Rectangle<int> bottomPanel() const;

    struct Knob {
        juce::Slider slider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow};
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    JazzsterProcessor& jazz;
    ScaledCanvas canvas;
    chordcore::Palette uiPalette;  // UI-thread copy; the audio thread has its own
    int uiPaletteVersion = -1;

    juce::Label title, keyLabel;
    juce::ComboBox keyBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyAttachment;
    juce::ComboBox presetBox;
    juce::TextButton savePresetButton{"Save"};
    juce::TextButton settingsButton{"Settings"}, learnButton{"Learn keys"};
    std::vector<Preset> presetList;  // factory then user, in presetBox order
    juce::String shownPresetText;

    std::array<std::unique_ptr<SlotPad>, chordcore::kNumSlots> pads;

    juce::Label chordNameLabel, chordInfoLabel;
    juce::TextButton prevVariation{"<"}, nextVariation{">"};

    std::array<Knob, 6> knobs;
    juce::Label directionLabel;
    juce::ComboBox directionBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> directionAttachment;
    juce::ToggleButton modWheelToggle{"Mod wheel picks variation"};
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> modWheelAttachment;

    std::array<std::unique_ptr<ModulationCard>, chordcore::kMaxModulationSuggestions> modulationCards;
    juce::Label modulationHint;
    int modulationSlot = -2, modulationKey = -1, modulationVersion = -1, modulationVariation = -1;

    juce::MidiKeyboardComponent voicingPreview;
    ZoneKeyboard triggerKeyboard;
    juce::Label hintLabel;

    juce::TextButton recordButton;
    TakeClip takeClip{jazz};

    std::unique_ptr<juce::FileChooser> fileChooser;
    juce::TooltipWindow tooltipWindow{this, 700};
    std::array<int, chordcore::kNumSlots + 1> lastMapping{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JazzsterEditor)
};
