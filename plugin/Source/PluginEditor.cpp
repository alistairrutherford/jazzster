#include "PluginEditor.h"

namespace {

using chordcore::ChordEngine;
using chordcore::SlotGroup;

constexpr int kWidth = 980;
constexpr int kHeight = 640;
constexpr int kMargin = 20;

juce::Colour groupColour(SlotGroup g) {
    switch (g) {
        case SlotGroup::Diatonic: return juce::Colour(0xff3b3026);
        case SlotGroup::Borrowed: return juce::Colour(0xff33293d);
        case SlotGroup::Colour: return juce::Colour(0xff26372f);
        case SlotGroup::Secondary: return juce::Colour(0xff3f2828);
    }
    return juce::Colours::grey;
}

const char* groupName(SlotGroup g) {
    switch (g) {
        case SlotGroup::Diatonic: return "DIATONIC";
        case SlotGroup::Borrowed: return "BORROWED";
        case SlotGroup::Colour: return "COLOUR";
        case SlotGroup::Secondary: return "SECONDARY DOMINANTS";
    }
    return "";
}

juce::Font font(float size, bool bold = false) {
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

}  // namespace

// ---------------------------------------------------------------------------------------------- SlotPad

SlotPad::SlotPad(JazzsterProcessor& p, int slotIndex) : jazz(p), slot(slotIndex) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void SlotPad::setState(const juce::String& chordName, bool held, bool current) {
    if (chordName == name && held == isHeld && current == isCurrent) return;
    name = chordName;
    isHeld = held;
    isCurrent = current;
    repaint();
}

void SlotPad::paint(juce::Graphics& g) {
    const auto& def = chordcore::defaultSlots()[static_cast<std::size_t>(slot)];
    auto r = getLocalBounds().toFloat().reduced(2.0f);

    g.setColour(isHeld ? Colours::accent : groupColour(def.group));
    g.fillRoundedRectangle(r, 8.0f);
    if (isCurrent && !isHeld) {
        g.setColour(Colours::accent);
        g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, 1.5f);
    }

    const auto ink = isHeld ? Colours::background : Colours::text;
    auto inner = r.reduced(6.0f, 6.0f);

    g.setColour(ink.withAlpha(0.55f));
    g.setFont(font(10.0f));
    const auto triggerName = juce::MidiMessage::getMidiNoteName(ChordEngine::kFirstSlotNote + slot, true, true, 4);
    g.drawText(triggerName, inner.removeFromTop(12.0f), juce::Justification::topRight);

    g.setColour(ink);
    g.setFont(font(24.0f, true));
    g.drawText(juce::String::fromUTF8(def.label), inner.removeFromTop(30.0f), juce::Justification::centred);

    g.setColour(ink.withAlpha(0.8f));
    g.setFont(font(11.0f));
    g.drawFittedText(name, inner.toNearestInt(), juce::Justification::centred, 2);
}

void SlotPad::mouseDown(const juce::MouseEvent& e) {
    // Lower on the pad = softer, like a velocity-sensitive drum pad.
    const float velocity = juce::jmap(static_cast<float>(e.y) / static_cast<float>(getHeight()), 0.4f, 1.0f);
    jazz.inputKeyboard.noteOn(1, ChordEngine::kFirstSlotNote + slot, 1.4f - velocity);
}

void SlotPad::mouseUp(const juce::MouseEvent&) {
    jazz.inputKeyboard.noteOff(1, ChordEngine::kFirstSlotNote + slot, 0.0f);
}

// ---------------------------------------------------------------------------------------------- ZoneKeyboard

juce::Colour ZoneKeyboard::zoneColour(int note) {
    if (ChordEngine::slotForNote(note) >= 0) return Colours::accent;
    if (ChordEngine::variationForNote(note) >= 0) return Colours::variationZone;
    return juce::Colours::transparentBlack;
}

void ZoneKeyboard::drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                 juce::Colour lineColour, juce::Colour textColour) {
    MidiKeyboardComponent::drawWhiteNote(note, g, area, isDown, isOver, lineColour, textColour);
    if (!isDown) {
        g.setColour(zoneColour(note).withMultipliedAlpha(0.28f));
        g.fillRect(area.withTrimmedLeft(1.0f));
    }
}

void ZoneKeyboard::drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                 juce::Colour noteFillColour) {
    MidiKeyboardComponent::drawBlackNote(note, g, area, isDown, isOver, noteFillColour);
    if (!isDown) {
        g.setColour(zoneColour(note).withMultipliedAlpha(0.45f));
        g.fillRect(area.reduced(area.getWidth() * 0.2f, 0.0f).withTrimmedBottom(area.getHeight() * 0.15f));
    }
}

// ---------------------------------------------------------------------------------------------- Editor

JazzsterEditor::JazzsterEditor(JazzsterProcessor& p)
    : AudioProcessorEditor(p),
      jazz(p),
      uiPalette(p.currentKeyIndex()),
      voicingPreview(p.outputKeyboard, juce::KeyboardComponentBase::horizontalKeyboard),
      triggerKeyboard(p.inputKeyboard, juce::KeyboardComponentBase::horizontalKeyboard) {
    title.setText("JAZZSTER", juce::dontSendNotification);
    title.setFont(font(22.0f, true));
    title.setColour(juce::Label::textColourId, Colours::accent);
    addAndMakeVisible(title);

    keyLabel.setText("Key", juce::dontSendNotification);
    keyLabel.setColour(juce::Label::textColourId, Colours::muted);
    keyLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(keyLabel);

    keyBox.addItemList(p.parameters().getParameter(ParamIDs::key)->getAllValueStrings(), 1);
    keyBox.setColour(juce::ComboBox::backgroundColourId, Colours::panel);
    keyBox.setColour(juce::ComboBox::textColourId, Colours::text);
    keyBox.setColour(juce::ComboBox::outlineColourId, Colours::muted.withAlpha(0.4f));
    addAndMakeVisible(keyBox);
    keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        p.parameters(), ParamIDs::key, keyBox);

    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        pads[static_cast<std::size_t>(s)] = std::make_unique<SlotPad>(p, s);
        addAndMakeVisible(*pads[static_cast<std::size_t>(s)]);
    }

    chordNameLabel.setFont(font(30.0f, true));
    chordNameLabel.setColour(juce::Label::textColourId, Colours::text);
    chordNameLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(chordNameLabel);

    chordInfoLabel.setFont(font(13.0f));
    chordInfoLabel.setColour(juce::Label::textColourId, Colours::muted);
    chordInfoLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(chordInfoLabel);

    for (auto* b : {&prevVariation, &nextVariation}) {
        b->setColour(juce::TextButton::buttonColourId, Colours::panel.brighter(0.15f));
        b->setColour(juce::TextButton::textColourOffId, Colours::text);
        addAndMakeVisible(*b);
    }
    prevVariation.onClick = [this] { stepVariation(-1); };
    nextVariation.onClick = [this] { stepVariation(+1); };

    const std::array<std::pair<const char*, const char*>, 5> knobDefs{{{ParamIDs::cascade, "Cascade"},
                                                                       {ParamIDs::humanize, "Humanize"},
                                                                       {ParamIDs::touch, "Touch"},
                                                                       {ParamIDs::room, "Room"},
                                                                       {ParamIDs::volume, "Volume"}}};
    for (std::size_t i = 0; i < knobs.size(); ++i) {
        auto& k = knobs[i];
        k.slider.setColour(juce::Slider::rotarySliderFillColourId, Colours::accent);
        k.slider.setColour(juce::Slider::rotarySliderOutlineColourId, Colours::background);
        k.slider.setColour(juce::Slider::thumbColourId, Colours::text);
        k.slider.setColour(juce::Slider::textBoxTextColourId, Colours::muted);
        k.slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
        addAndMakeVisible(k.slider);
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            p.parameters(), knobDefs[i].first, k.slider);

        k.label.setText(knobDefs[i].second, juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        k.label.setColour(juce::Label::textColourId, Colours::text);
        k.label.setFont(font(13.0f, true));
        addAndMakeVisible(k.label);
    }

    voicingPreview.setAvailableRange(28, 96);
    voicingPreview.setInterceptsMouseClicks(false, false);
    voicingPreview.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent);
    voicingPreview.setOctaveForMiddleC(4);
    addAndMakeVisible(voicingPreview);

    triggerKeyboard.setAvailableRange(24, 96);
    triggerKeyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent.darker(0.3f));
    triggerKeyboard.setOctaveForMiddleC(4);
    addAndMakeVisible(triggerKeyboard);

    hintLabel.setText("C2 - A3: chords      A#3 - C#4: variation 1-4      everything else plays the piano",
                      juce::dontSendNotification);
    hintLabel.setFont(font(12.0f));
    hintLabel.setColour(juce::Label::textColourId, Colours::muted);
    hintLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(hintLabel);

    setSize(kWidth, kHeight);
    timerCallback();
    startTimerHz(30);
}

JazzsterEditor::~JazzsterEditor() { stopTimer(); }

juce::Rectangle<int> JazzsterEditor::paletteArea() const {
    return {kMargin, 64, getWidth() - 2 * kMargin, 248};
}

void JazzsterEditor::paint(juce::Graphics& g) {
    g.fillAll(Colours::background);

    // Group captions over each block of pads.
    g.setFont(font(11.0f, true));
    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        const auto& def = chordcore::defaultSlots()[static_cast<std::size_t>(s)];
        const bool startsGroup = s == 0 || chordcore::defaultSlots()[static_cast<std::size_t>(s - 1)].group != def.group;
        if (!startsGroup) continue;
        const auto padBounds = pads[static_cast<std::size_t>(s)]->getBounds();
        g.setColour(Colours::muted);
        g.drawText(groupName(def.group), padBounds.getX() + 2, padBounds.getY() - 18, 240, 16,
                   juce::Justification::centredLeft);
    }

    const auto bottom = juce::Rectangle<int>(kMargin, 326, getWidth() - 2 * kMargin, 150);
    g.setColour(Colours::panel);
    g.fillRoundedRectangle(bottom.toFloat(), 10.0f);

    g.setColour(Colours::muted);
    g.setFont(font(11.0f, true));
    g.drawText("VOICING", kMargin, 484, 200, 14, juce::Justification::centredLeft);
    g.drawText("TRIGGER KEYBOARD", kMargin, 552, 200, 14, juce::Justification::centredLeft);
}

void JazzsterEditor::resized() {
    title.setBounds(kMargin, 14, 200, 32);
    keyBox.setBounds(getWidth() - kMargin - 160, 16, 160, 28);
    keyLabel.setBounds(keyBox.getX() - 50, 16, 44, 28);

    // Two rows of 11 pads; a small gap separates the 7 degree pads from the 4 extra ones.
    const auto area = paletteArea();
    const int groupGap = 16;
    const int padW = (area.getWidth() - groupGap) / chordcore::kSlotsPerRow;
    const int padH = 100;
    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        const int row = s / chordcore::kSlotsPerRow;
        const int col = s % chordcore::kSlotsPerRow;
        const int x = area.getX() + col * padW + (col >= 7 ? groupGap : 0);
        const int y = area.getY() + 18 + row * (padH + 26);
        pads[static_cast<std::size_t>(s)]->setBounds(x, y, padW, padH);
    }

    // Bottom panel: current chord on the left, knobs on the right.
    auto bottom = juce::Rectangle<int>(kMargin, 326, getWidth() - 2 * kMargin, 150).reduced(16, 12);
    auto chordArea = bottom.removeFromLeft(360);
    auto arrows = chordArea.removeFromBottom(32);
    prevVariation.setBounds(arrows.removeFromLeft(40));
    nextVariation.setBounds(arrows.removeFromRight(40));
    chordNameLabel.setBounds(chordArea.removeFromTop(64));
    chordInfoLabel.setBounds(chordArea);

    bottom.removeFromLeft(24);
    const int knobW = bottom.getWidth() / static_cast<int>(knobs.size());
    for (auto& k : knobs) {
        auto col = bottom.removeFromLeft(knobW);
        k.label.setBounds(col.removeFromTop(18));
        k.slider.setBounds(col);
    }

    voicingPreview.setBounds(kMargin, 500, getWidth() - 2 * kMargin, 46);
    voicingPreview.setKeyWidth(static_cast<float>(voicingPreview.getWidth()) / 40.0f);  // 68 notes = 40 white keys
    triggerKeyboard.setBounds(kMargin, 568, getWidth() - 2 * kMargin, 50);
    triggerKeyboard.setKeyWidth(static_cast<float>(triggerKeyboard.getWidth()) / 43.0f);  // C1..C7 = 43 white keys
    hintLabel.setBounds(kMargin, getHeight() - 20, getWidth() - 2 * kMargin, 18);
}

void JazzsterEditor::stepVariation(int delta) {
    auto& engine = jazz.engine();
    const int slot = juce::jmax(0, engine.currentSlot());
    const int n = chordcore::kVariationsPerChord;
    engine.setVariation(slot, (engine.variation(slot) + delta + n) % n);
    timerCallback();
}

void JazzsterEditor::timerCallback() {
    uiPalette.setKey(jazz.currentKeyIndex());
    const auto& engine = jazz.engine();
    const int current = engine.currentSlot();

    for (int s = 0; s < chordcore::kNumSlots; ++s)
        pads[static_cast<std::size_t>(s)]->setState(uiPalette.chordName(s, engine.variation(s)), engine.isSlotHeld(s),
                                                    s == current);

    if (current < 0) {
        chordNameLabel.setText("Play a pad", juce::dontSendNotification);
        chordInfoLabel.setText("or a key from C2 to A3", juce::dontSendNotification);
        prevVariation.setEnabled(false);
        nextVariation.setEnabled(false);
        return;
    }

    prevVariation.setEnabled(true);
    nextVariation.setEnabled(true);
    const int v = engine.variation(current);
    const auto& chord = uiPalette.chord(current, v);
    chordNameLabel.setText(uiPalette.chordName(current, v), juce::dontSendNotification);
    chordInfoLabel.setText(juce::String::fromUTF8(chordcore::defaultSlots()[static_cast<std::size_t>(current)].label) +
                               "   |   Variation " + juce::String(v + 1) + " of " +
                               juce::String(chordcore::kVariationsPerChord) + "\n" +
                               (chord.voicing != nullptr ? chord.voicing->style : ""),
                           juce::dontSendNotification);
}
