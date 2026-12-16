#pragma once

#include "PluginProcessor.h"

#include <chordcore/Palette.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <memory>

namespace Colours {
inline const juce::Colour background{0xff17130f};
inline const juce::Colour panel{0xff231d18};
inline const juce::Colour text{0xffefe6da};
inline const juce::Colour muted{0xff9b8f80};
inline const juce::Colour accent{0xffe3a450};
inline const juce::Colour variationZone{0xff5b8fd6};
}  // namespace Colours

/** One chord pad in the palette grid. Click to play it. */
class SlotPad : public juce::Component {
public:
    SlotPad(JazzsterProcessor& p, int slotIndex);

    void setState(const juce::String& chordName, bool held, bool current);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    JazzsterProcessor& jazz;
    const int slot;
    juce::String name;
    bool isHeld = false;
    bool isCurrent = false;
};

/** A keyboard that tints the chord-trigger and variation zones. */
class ZoneKeyboard : public juce::MidiKeyboardComponent {
public:
    using MidiKeyboardComponent::MidiKeyboardComponent;

protected:
    void drawWhiteNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour lineColour, juce::Colour textColour) override;
    void drawBlackNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour noteFillColour) override;

private:
    static juce::Colour zoneColour(int note);
};

class JazzsterEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit JazzsterEditor(JazzsterProcessor&);
    ~JazzsterEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void stepVariation(int delta);
    juce::Rectangle<int> paletteArea() const;

    struct Knob {
        juce::Slider slider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow};
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    JazzsterProcessor& jazz;
    chordcore::Palette uiPalette;  // UI-thread copy; the audio thread has its own

    juce::Label title, keyLabel;
    juce::ComboBox keyBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyAttachment;

    std::array<std::unique_ptr<SlotPad>, chordcore::kNumSlots> pads;

    juce::Label chordNameLabel, chordInfoLabel;
    juce::TextButton prevVariation{"<"}, nextVariation{">"};

    std::array<Knob, 5> knobs;

    juce::MidiKeyboardComponent voicingPreview;
    ZoneKeyboard triggerKeyboard;
    juce::Label hintLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JazzsterEditor)
};
