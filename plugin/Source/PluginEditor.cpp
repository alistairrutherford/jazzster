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

juce::String noteName(int note) { return juce::MidiMessage::getMidiNoteName(note, true, true, 4); }

void styleButton(juce::Button& b) {
    b.setColour(juce::TextButton::buttonColourId, Colours::panel.brighter(0.15f));
    b.setColour(juce::TextButton::buttonOnColourId, Colours::variationZone);
    b.setColour(juce::TextButton::textColourOffId, Colours::text);
    b.setColour(juce::TextButton::textColourOnId, Colours::text);
}

void styleCombo(juce::ComboBox& c) {
    c.setColour(juce::ComboBox::backgroundColourId, Colours::panel.brighter(0.08f));
    c.setColour(juce::ComboBox::textColourId, Colours::text);
    c.setColour(juce::ComboBox::outlineColourId, Colours::muted.withAlpha(0.4f));
    c.setColour(juce::ComboBox::arrowColourId, Colours::muted);
}

}  // namespace

// ---------------------------------------------------------------------------------------------- SlotPad

SlotPad::SlotPad(JazzsterProcessor& p, const chordcore::Palette& pal, int slotIndex)
    : jazz(p), palette(pal), slot(slotIndex) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void SlotPad::setState(const PadState& s) {
    if (s == state) return;
    state = s;
    repaint();
}

juce::Rectangle<float> SlotPad::dotBounds(int variation) const {
    const float size = 9.0f, gap = 7.0f;
    const float total = chordcore::kVariationsPerChord * size + (chordcore::kVariationsPerChord - 1) * gap;
    const float x = (static_cast<float>(getWidth()) - total) * 0.5f + static_cast<float>(variation) * (size + gap);
    return {x, static_cast<float>(getHeight()) - 17.0f, size, size};
}

void SlotPad::paint(juce::Graphics& g) {
    const auto& def = chordcore::defaultSlots()[static_cast<std::size_t>(slot)];
    auto r = getLocalBounds().toFloat().reduced(2.0f);

    g.setColour(state.held ? Colours::accent : groupColour(def.group));
    g.fillRoundedRectangle(r, 8.0f);
    if (state.armedForLearn) {
        g.setColour(Colours::variationZone);
        g.drawRoundedRectangle(r.reduced(1.0f), 8.0f, 2.5f);
    } else if (state.current && !state.held) {
        g.setColour(Colours::accent);
        g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, 1.5f);
    }

    const auto ink = state.held ? Colours::background : Colours::text;
    auto inner = r.reduced(6.0f, 5.0f);

    // Trigger key, highlighted in learn mode.
    auto keyArea = inner.removeFromTop(12.0f);
    g.setFont(font(10.0f, state.learnMode));
    g.setColour(state.learnMode ? Colours::variationZone.brighter(0.4f) : ink.withAlpha(0.55f));
    g.drawText(state.triggerNote >= 0 ? noteName(state.triggerNote) : "-", keyArea, juce::Justification::topRight);

    g.setColour(ink);
    g.setFont(font(24.0f, true));
    g.drawText(juce::String::fromUTF8(def.label), inner.removeFromTop(28.0f), juce::Justification::centred);

    inner.removeFromBottom(14.0f);  // room for the variation dots
    g.setColour(ink.withAlpha(0.8f));
    g.setFont(font(11.0f));
    g.drawFittedText(state.armedForLearn ? juce::String("Press a key...") : state.chordName, inner.toNearestInt(),
                     juce::Justification::centred, 2);

    for (int v = 0; v < chordcore::kVariationsPerChord; ++v) {
        const auto d = dotBounds(v);
        g.setColour(ink.withAlpha(v == state.variation ? 0.95f : 0.3f));
        if (v == state.variation)
            g.fillEllipse(d);
        else
            g.drawEllipse(d.reduced(0.5f), 1.0f);
    }
}

void SlotPad::mouseDown(const juce::MouseEvent& e) {
    auto& engine = jazz.engine();

    if (e.mods.isPopupMenu()) {
        showVariationMenu();
        return;
    }
    if (state.learnMode) {
        engine.armLearn(engine.learnSlot() == slot ? -1 : slot);
        return;
    }
    for (int v = 0; v < chordcore::kVariationsPerChord; ++v) {
        if (dotBounds(v).expanded(3.0f).contains(e.position)) {
            engine.requestVariation(slot, v);
            return;
        }
    }

    // Lower on the pad = softer, like a velocity-sensitive drum pad.
    playedNote = engine.slotNote(slot);
    const float depth = static_cast<float>(e.y) / static_cast<float>(juce::jmax(1, getHeight()));
    jazz.inputKeyboard.noteOn(1, playedNote, juce::jlimit(0.3f, 1.0f, 1.1f - 0.7f * depth));
}

void SlotPad::mouseUp(const juce::MouseEvent&) {
    if (playedNote < 0) return;
    jazz.inputKeyboard.noteOff(1, playedNote, 0.0f);
    playedNote = -1;
}

void SlotPad::showVariationMenu() {
    juce::PopupMenu menu;
    menu.addSectionHeader("Variation");
    for (int v = 0; v < chordcore::kVariationsPerChord; ++v) {
        const auto& chord = palette.chord(slot, v);
        const juce::String style = chord.voicing != nullptr ? chord.voicing->style : "";
        menu.addItem(v + 1, juce::String(v + 1) + ".  " + palette.chordName(slot, v) + "   (" + style + ")", true,
                     v == state.variation);
    }
    juce::Component::SafePointer<SlotPad> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int result) {
        if (safe != nullptr && result > 0) safe->jazz.engine().requestVariation(safe->slot, result - 1);
    });
}

// ---------------------------------------------------------------------------------------------- ZoneKeyboard

ZoneKeyboard::ZoneKeyboard(juce::MidiKeyboardState& state, const chordcore::ChordEngine& e)
    : MidiKeyboardComponent(state, juce::KeyboardComponentBase::horizontalKeyboard), engine(e) {}

juce::Colour ZoneKeyboard::zoneColour(int note) const {
    if (engine.slotForNote(note) >= 0) return Colours::accent;
    if (engine.variationForNote(note) >= 0) return Colours::variationZone;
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
      triggerKeyboard(p.inputKeyboard, p.engine()) {
    title.setText("JAZZSTER", juce::dontSendNotification);
    title.setFont(font(22.0f, true));
    title.setColour(juce::Label::textColourId, Colours::accent);
    addAndMakeVisible(title);

    keyLabel.setText("Key", juce::dontSendNotification);
    keyLabel.setColour(juce::Label::textColourId, Colours::muted);
    keyLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(keyLabel);

    keyBox.addItemList(p.parameters().getParameter(ParamIDs::key)->getAllValueStrings(), 1);
    styleCombo(keyBox);
    addAndMakeVisible(keyBox);
    keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        p.parameters(), ParamIDs::key, keyBox);

    styleButton(layoutButton);
    layoutButton.onClick = [this] { showLayoutMenu(); };
    addAndMakeVisible(layoutButton);

    styleButton(learnButton);
    learnButton.setClickingTogglesState(true);
    learnButton.setTooltip("Click a pad, then press any key to move that chord to it");
    learnButton.onClick = [this] {
        if (!learnButton.getToggleState()) jazz.engine().armLearn(-1);
        timerCallback();
    };
    addAndMakeVisible(learnButton);

    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        pads[static_cast<std::size_t>(s)] = std::make_unique<SlotPad>(p, uiPalette, s);
        addAndMakeVisible(*pads[static_cast<std::size_t>(s)]);
    }

    chordNameLabel.setFont(font(28.0f, true));
    chordNameLabel.setColour(juce::Label::textColourId, Colours::text);
    chordNameLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(chordNameLabel);

    chordInfoLabel.setFont(font(13.0f));
    chordInfoLabel.setColour(juce::Label::textColourId, Colours::muted);
    chordInfoLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(chordInfoLabel);

    for (auto* b : {&prevVariation, &nextVariation}) {
        styleButton(*b);
        addAndMakeVisible(*b);
    }
    prevVariation.onClick = [this] { stepVariation(-1); };
    nextVariation.onClick = [this] { stepVariation(+1); };

    const std::array<std::pair<const char*, const char*>, 6> knobDefs{{{ParamIDs::cascade, "Cascade"},
                                                                       {ParamIDs::cascadeCurve, "Curve"},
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
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 84, 18);
        addAndMakeVisible(k.slider);
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            p.parameters(), knobDefs[i].first, k.slider);

        k.label.setText(knobDefs[i].second, juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        k.label.setColour(juce::Label::textColourId, Colours::text);
        k.label.setFont(font(13.0f, true));
        addAndMakeVisible(k.label);
    }
    knobs[1].slider.setDoubleClickReturnValue(true, 0.0);  // double-click Curve to reset it to even

    directionLabel.setText("Direction", juce::dontSendNotification);
    directionLabel.setFont(font(13.0f, true));
    directionLabel.setColour(juce::Label::textColourId, Colours::text);
    addAndMakeVisible(directionLabel);
    directionBox.addItemList(p.parameters().getParameter(ParamIDs::cascadeDirection)->getAllValueStrings(), 1);
    styleCombo(directionBox);
    addAndMakeVisible(directionBox);
    directionAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        p.parameters(), ParamIDs::cascadeDirection, directionBox);

    modWheelToggle.setColour(juce::ToggleButton::textColourId, Colours::text);
    modWheelToggle.setColour(juce::ToggleButton::tickColourId, Colours::accent);
    modWheelToggle.setColour(juce::ToggleButton::tickDisabledColourId, Colours::muted);
    addAndMakeVisible(modWheelToggle);
    modWheelAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        p.parameters(), ParamIDs::modWheel, modWheelToggle);

    voicingPreview.setAvailableRange(28, 96);
    voicingPreview.setInterceptsMouseClicks(false, false);
    voicingPreview.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent);
    voicingPreview.setOctaveForMiddleC(4);
    addAndMakeVisible(voicingPreview);

    triggerKeyboard.setAvailableRange(24, 96);
    triggerKeyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent.darker(0.3f));
    triggerKeyboard.setOctaveForMiddleC(4);
    addAndMakeVisible(triggerKeyboard);

    hintLabel.setFont(font(12.0f));
    hintLabel.setColour(juce::Label::textColourId, Colours::muted);
    hintLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(hintLabel);

    setSize(kWidth, kHeight);
    timerCallback();
    startTimerHz(30);
}

JazzsterEditor::~JazzsterEditor() {
    stopTimer();
    jazz.engine().armLearn(-1);
}

juce::Rectangle<int> JazzsterEditor::paletteArea() const { return {kMargin, 64, getWidth() - 2 * kMargin, 248}; }

juce::Rectangle<int> JazzsterEditor::bottomPanel() const { return {kMargin, 326, getWidth() - 2 * kMargin, 150}; }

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

    g.setColour(Colours::panel);
    g.fillRoundedRectangle(bottomPanel().toFloat(), 10.0f);

    g.setColour(Colours::muted);
    g.setFont(font(11.0f, true));
    g.drawText("VOICING", kMargin, 484, 200, 14, juce::Justification::centredLeft);
    g.drawText("TRIGGER KEYBOARD", kMargin, 552, 200, 14, juce::Justification::centredLeft);
}

void JazzsterEditor::resized() {
    title.setBounds(kMargin, 14, 200, 32);
    keyBox.setBounds(getWidth() - kMargin - 160, 16, 160, 28);
    keyLabel.setBounds(keyBox.getX() - 50, 16, 44, 28);
    learnButton.setBounds(keyLabel.getX() - 24 - 100, 16, 100, 28);
    layoutButton.setBounds(learnButton.getX() - 8 - 80, 16, 80, 28);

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

    // Bottom panel: current chord | knobs | cascade direction + mod wheel.
    auto bottom = bottomPanel().reduced(16, 12);
    auto chordArea = bottom.removeFromLeft(270);
    auto arrows = chordArea.removeFromBottom(30);
    prevVariation.setBounds(arrows.removeFromLeft(40));
    nextVariation.setBounds(arrows.removeFromRight(40));
    chordNameLabel.setBounds(chordArea.removeFromTop(56));
    chordInfoLabel.setBounds(chordArea);

    bottom.removeFromLeft(12);
    auto options = bottom.removeFromRight(150);
    directionLabel.setBounds(options.removeFromTop(20));
    directionBox.setBounds(options.removeFromTop(28));
    options.removeFromTop(14);
    modWheelToggle.setBounds(options.removeFromTop(40));

    bottom.removeFromRight(8);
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
    engine.requestVariation(slot, (engine.variation(slot) + delta + n) % n);
    timerCallback();
}

void JazzsterEditor::showLayoutMenu() {
    juce::PopupMenu menu;
    menu.addSectionHeader("Chord keys");
    for (int base : {24, 36, 48}) {
        const juce::String label = "Chords from " + noteName(base) + " to " + noteName(base + chordcore::kNumSlots - 1) +
                                   (base == ChordEngine::kFirstSlotNote ? "  (default)" : "");
        menu.addItem(base, label);
    }
    menu.addSeparator();
    menu.addItem(1, "Reset every chord to variation 1");

    juce::Component::SafePointer<JazzsterEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&layoutButton), [safe](int result) {
        if (safe == nullptr || result == 0) return;
        auto& engine = safe->jazz.engine();
        if (result == 1) {
            for (int s = 0; s < chordcore::kNumSlots; ++s) engine.setVariation(s, 0);
        } else {
            engine.setLayout(result);
        }
        safe->timerCallback();
    });
}

juce::String JazzsterEditor::mappingHint() const {
    const auto& engine = jazz.engine();
    if (learnButton.getToggleState())
        return engine.learnSlot() >= 0 ? "Now press the key you want for this chord (on your MIDI keyboard or below)"
                                       : "Learn mode: click a pad, then press a key. Click Learn keys again when done.";

    int lo = 127, hi = 0;
    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        lo = juce::jmin(lo, engine.slotNote(s));
        hi = juce::jmax(hi, engine.slotNote(s));
    }
    const juce::String chords = hi - lo == chordcore::kNumSlots - 1 ? noteName(lo) + " - " + noteName(hi)
                                                                     : juce::String("custom keys (shown on each pad)");
    const int v = engine.variationBaseNote();
    return "Chords: " + chords + "      Variations 1-4: " + noteName(v) + " - " +
           noteName(v + chordcore::kVariationsPerChord - 1) + "      Other keys play the piano";
}

void JazzsterEditor::timerCallback() {
    uiPalette.setKey(jazz.currentKeyIndex());
    const auto& engine = jazz.engine();
    const int current = engine.currentSlot();
    const bool learnMode = learnButton.getToggleState();
    const int armed = engine.learnSlot();

    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        PadState st;
        st.variation = engine.variation(s);
        st.chordName = uiPalette.chordName(s, st.variation);
        st.triggerNote = engine.slotNote(s);
        st.held = engine.isSlotHeld(s);
        st.current = s == current;
        st.learnMode = learnMode;
        st.armedForLearn = learnMode && armed == s;
        pads[static_cast<std::size_t>(s)]->setState(st);
    }

    // Repaint the trigger keyboard only when the key map changes.
    std::array<int, chordcore::kNumSlots + 1> mapping{};
    for (int s = 0; s < chordcore::kNumSlots; ++s) mapping[static_cast<std::size_t>(s)] = engine.slotNote(s);
    mapping.back() = engine.variationBaseNote();
    if (mapping != lastMapping) {
        lastMapping = mapping;
        triggerKeyboard.repaint();
    }
    hintLabel.setText(mappingHint(), juce::dontSendNotification);

    if (current < 0) {
        chordNameLabel.setText("Play a pad", juce::dontSendNotification);
        chordInfoLabel.setText("or a chord key on your keyboard", juce::dontSendNotification);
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
