#pragma once

#include "InfoView.h"
#include "PluginProcessor.h"

#include <chordcore/Modulation.h>
#include <chordcore/Palette.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <functional>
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
 * A MIDI clip (the recorded take, or the chord sequence), drawn as a small piano roll. Drag it into the DAW to
 * drop it in as a MIDI clip; click it for Save and Clear.
 */
class TakeClip : public juce::Component, public juce::SettableTooltipClient {
public:
    /** Where a clip's MIDI comes from, and how it is named. */
    struct Source {
        juce::String noun;       // "take", "sequence"
        juce::String emptyText;  // shown when there is nothing to export
        juce::String emptyTip;
        std::function<chordcore::Take()> get;  // the clip's MIDI, not yet finalised
        std::function<void()> clear;
    };

    explicit TakeClip(Source source);
    /** Refreshes from `take`; cheap when nothing changed. */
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
    juce::String fileName() const;

    Source source;
    chordcore::Take shown;  // finalised
    std::vector<Note> notes;
    std::size_t seenEvents = static_cast<std::size_t>(-1);
    double seenEnd = -1.0;
    bool recording = false;
    bool dragStarted = false;
    std::unique_ptr<juce::FileChooser> fileChooser;
};

/**
 * The chord sequence: steps drawn to scale on a beat grid. Drop a pad here to add its chord; click a step to
 * hear it, drag it to move it, drag its right edge to change its length, right-click for more.
 */
class SequenceLane : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient {
public:
    SequenceLane(JazzsterProcessor& p, const chordcore::Palette& palette);

    /** Refreshes from the processor (sequence, playback position) and the palette; repaints only on change. */
    void update(int paletteVersion);
    int selectedStep() const { return selected; }

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

private:
    enum class Drag { None, Move, Resize };

    juce::Rectangle<float> laneArea() const;
    double beatsShown() const;
    float xForBeat(double beat) const;
    juce::Rectangle<float> stepBounds(int index) const;
    int stepAtX(float x) const;
    /** The gap between steps nearest to `x` (0..size), for inserting and moving. */
    int insertionIndexAtX(float x) const;
    bool onResizeEdge(int index, juce::Point<float> p) const;
    void edit(const std::function<void(chordcore::Sequence&)>& change);
    void showMenu(int index);
    juce::String stepName(const chordcore::SequenceStep& step) const;

    JazzsterProcessor& jazz;
    const chordcore::Palette& palette;
    chordcore::Sequence shown;
    int shownVersion = -1, shownPaletteVersion = -1, shownStep = -2;
    double shownBeat = -2.0;
    int selected = -1;
    int dropIndex = -1;  // insertion marker while a pad or step is dragged over
    Drag drag = Drag::None;
    int dragIndex = -1;
    bool auditioning = false;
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

    /** The help footer follows the mouse over every control (the editor listens to all of its children). */
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    /** The help footer's key for what is at a point of the editor (empty for nothing with help). */
    juce::String infoKeyAt(juce::Point<int> editorPoint, juce::String* live = nullptr);
    /** Shows the help for what is at a point of the editor (what pointing the mouse there does). */
    void showInfoAt(juce::Point<int> editorPoint);
    const InfoView& infoView() const { return info; }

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
    void updateSequence();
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
    InfoView info;  // the help footer

    juce::TextButton recordButton;
    TakeClip takeClip;

    juce::TextButton playButton, captureButton{"Capture"};
    SequenceLane sequenceLane{jazz, uiPalette};
    TakeClip sequenceClip;
    int capturedSerial = 0;
    int shownClipVersion = -1;

    std::unique_ptr<juce::FileChooser> fileChooser;
    std::array<int, chordcore::kNumSlots + 1> lastMapping{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JazzsterEditor)
};
