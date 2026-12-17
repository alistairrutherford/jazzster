#include "PluginEditor.h"

#include "LibraryIO.h"
#include "MidiExport.h"

#include <deque>
#include <map>

namespace {

using chordcore::ChordEngine;
using chordcore::SlotGroup;

constexpr int kWidth = 980;
constexpr int kHeight = 870;
constexpr int kMargin = 20;

// Vertical layout.
constexpr int kBottomPanelY = 326;
constexpr int kBottomPanelH = 150;
constexpr int kModulationCaptionY = 486;
constexpr int kModulationCardsY = 504;
constexpr int kModulationCardsH = 52;
constexpr int kSequenceCaptionY = 566;
constexpr int kSequenceY = 584;
constexpr int kSequenceH = 64;
constexpr int kVoicingCaptionY = 658;
constexpr int kVoicingY = 674;
constexpr int kTriggerCaptionY = 728;
constexpr int kTriggerY = 744;
constexpr int kInfoY = 804;  // the help footer, below the trigger keyboard
constexpr int kRecordX = 730;  // record button and take, right of the key-change cards

// Pad edit-menu item IDs.
constexpr int kMenuVariation = 1;
constexpr int kMenuVoicing = 100;
constexpr int kMenuChord = 1000;  // + degree * 20 + quality
constexpr int kMenuOctave = 3000;  // + shift + 1
constexpr int kMenuVelocity = 4000;  // + percent
constexpr int kMenuRestore = 5000;
constexpr int kMenuClear = 5001;

/** The 12 chromatic degrees offered when changing a pad's chord. */
const std::array<chordcore::Degree, 12> kDegrees{{{0, 0}, {1, -1}, {1, 0}, {2, -1}, {2, 0}, {3, 0},
                                                 {3, 1}, {4, 0}, {5, -1}, {5, 0}, {6, -1}, {6, 0}}};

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

juce::String utf8(const char* s) { return juce::String::fromUTF8(s); }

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

void caption(juce::Graphics& g, const juce::String& text, int x, int y) {
    g.setColour(Colours::muted);
    g.setFont(font(11.0f, true));
    g.drawText(text, x, y, 400, 14, juce::Justification::centredLeft);
}

}  // namespace

// ---------------------------------------------------------------------------------------------- SlotPad

SlotPad::SlotPad(JazzsterEditor& e, JazzsterProcessor& p, const chordcore::Palette& pal, int slotIndex)
    : editor(e), jazz(p), palette(pal), slot(slotIndex) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void SlotPad::setState(const PadState& s) {
    PadState next = s;
    next.dropTarget = hoveredByDrag;
    if (next == state) return;
    state = next;
    repaint();
}

juce::Rectangle<float> SlotPad::dotBounds(int variation) const {
    const float size = 9.0f, gap = 7.0f;
    const float total = chordcore::kVariationsPerChord * size + (chordcore::kVariationsPerChord - 1) * gap;
    const float x = (static_cast<float>(getWidth()) - total) * 0.5f + static_cast<float>(variation) * (size + gap);
    return {x, static_cast<float>(getHeight()) - 17.0f, size, size};
}

void SlotPad::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(2.0f);

    if (state.empty) {
        g.setColour(Colours::panel);
        g.fillRoundedRectangle(r, 8.0f);
        juce::Path outline;
        outline.addRoundedRectangle(r.reduced(1.0f), 8.0f);
        const float dashes[] = {4.0f, 4.0f};
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour((state.dropTarget ? Colours::accent : Colours::muted).withAlpha(0.6f));
        g.fillPath(dashed);
        g.setColour(Colours::muted);
        g.setFont(font(26.0f));
        g.drawText("+", r.withTrimmedBottom(16.0f), juce::Justification::centred);
        g.setFont(font(10.0f));
        g.drawText(state.armedForLearn ? juce::String("Press a key...") : juce::String("Empty"),
                   r.removeFromBottom(26.0f), juce::Justification::centred);
        return;
    }

    g.setColour(state.held ? Colours::accent : groupColour(state.group));
    g.fillRoundedRectangle(r, 8.0f);
    if (state.armedForLearn || state.dropTarget) {
        g.setColour(state.dropTarget ? Colours::accent : Colours::variationZone);
        g.drawRoundedRectangle(r.reduced(1.0f), 8.0f, 2.5f);
    } else if (state.current && !state.held) {
        g.setColour(Colours::accent);
        g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, 1.5f);
    }

    const auto ink = state.held ? Colours::background : Colours::text;
    auto inner = r.reduced(6.0f, 5.0f);

    // Top line: expression tweaks on the left, trigger key on the right.
    auto topLine = inner.removeFromTop(12.0f);
    g.setFont(font(10.0f, state.learnMode));
    g.setColour(state.learnMode ? Colours::variationZone.brighter(0.4f) : ink.withAlpha(0.55f));
    g.drawText(state.triggerNote >= 0 ? noteName(state.triggerNote) : "-", topLine, juce::Justification::topRight);
    juce::String tweaks;
    if (state.octaveShift != 0) tweaks << (state.octaveShift > 0 ? "+8va " : "-8va ");
    if (state.velocityPercent != 100) tweaks << state.velocityPercent << "%";
    g.setColour(ink.withAlpha(0.55f));
    g.setFont(font(10.0f));
    g.drawText(tweaks.trim(), topLine, juce::Justification::topLeft);

    g.setColour(ink);
    g.setFont(font(state.label.length() > 4 ? 20.0f : 24.0f, true));
    g.drawText(state.label, inner.removeFromTop(28.0f), juce::Justification::centred);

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
    dragging = false;

    if (e.mods.isPopupMenu()) {
        showEditMenu();
        return;
    }
    if (state.learnMode) {
        engine.armLearn(engine.learnSlot() == slot ? -1 : slot);
        editor.refresh();
        return;
    }
    if (state.empty) {
        showEditMenu();
        return;
    }
    for (int v = 0; v < chordcore::kVariationsPerChord; ++v) {
        if (dotBounds(v).expanded(3.0f).contains(e.position)) {
            engine.requestVariation(slot, v);
            editor.refresh();
            return;
        }
    }

    // Lower on the pad = softer, like a velocity-sensitive drum pad.
    playedNote = engine.slotNote(slot);
    const float depth = static_cast<float>(e.y) / static_cast<float>(juce::jmax(1, getHeight()));
    jazz.inputKeyboard.noteOn(1, playedNote, juce::jlimit(0.3f, 1.0f, 1.1f - 0.7f * depth));
}

void SlotPad::mouseDrag(const juce::MouseEvent& e) {
    if (dragging || state.empty || state.learnMode || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 8) return;
    stopPlaying();
    dragging = true;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        container->startDragging("slot:" + juce::String(slot), this,
                                 juce::ScaledImage(createComponentSnapshot(getLocalBounds()).convertedToFormat(juce::Image::ARGB)));
}

void SlotPad::mouseUp(const juce::MouseEvent&) {
    stopPlaying();
    dragging = false;
}

void SlotPad::stopPlaying() {
    if (playedNote < 0) return;
    jazz.inputKeyboard.noteOff(1, playedNote, 0.0f);
    playedNote = -1;
}

bool SlotPad::isInterestedInDragSource(const SourceDetails& details) {
    return details.description.toString().startsWith("slot:") && details.sourceComponent.get() != this;
}

void SlotPad::itemDragEnter(const SourceDetails&) {
    hoveredByDrag = true;
    setState(state);
}

void SlotPad::itemDragExit(const SourceDetails&) {
    hoveredByDrag = false;
    setState(state);
}

void SlotPad::itemDropped(const SourceDetails& details) {
    hoveredByDrag = false;
    const int from = details.description.toString().fromFirstOccurrenceOf("slot:", false, false).getIntValue();
    editor.swapSlots(from, slot);
}

void SlotPad::showEditMenu() {
    const chordcore::SlotDef def = palette.slotDef(slot);
    const auto& lib = palette.library();
    const int variation = state.variation;

    juce::PopupMenu menu;
    if (!def.empty) {
        menu.addSectionHeader(state.label + "   " + juce::String(palette.chordName(slot, variation)));
        for (int v = 0; v < chordcore::kVariationsPerChord; ++v) {
            const auto& chord = palette.chord(slot, v);
            menu.addItem(kMenuVariation + v,
                         "Variation " + juce::String(v + 1) + ":  " + juce::String(palette.chordName(slot, v)) + "   (" +
                             utf8(chord.style.data()) + ")",
                         true, v == variation);
        }

        const auto& family = lib.family(def.quality);
        const int chosen = def.voicingIndex[static_cast<std::size_t>(variation)] % static_cast<int>(family.size());
        juce::PopupMenu voicings;
        for (int i = 0; i < static_cast<int>(family.size()); ++i) {
            const auto& v = family[static_cast<std::size_t>(i)];
            voicings.addItem(kMenuVoicing + i, utf8(v.name.data()) + "   (" + utf8(v.style.data()) + ")", true, i == chosen);
        }
        menu.addSubMenu("Voicing for variation " + juce::String(variation + 1), voicings);
        menu.addSeparator();
    }

    juce::PopupMenu chords;
    for (int d = 0; d < static_cast<int>(kDegrees.size()); ++d) {
        const auto degree = kDegrees[static_cast<std::size_t>(d)];
        juce::PopupMenu qualities;
        for (int q = 0; q < chordcore::numQualities; ++q) {
            const auto quality = static_cast<chordcore::Quality>(q);
            qualities.addItem(kMenuChord + d * 20 + q,
                              utf8(chordcore::romanLabel(degree, quality).c_str()) + "    " +
                                  utf8(chordcore::qualityDisplayName(quality)),
                              true, !def.empty && def.degree == degree && def.quality == quality);
        }
        const auto root = chordcore::spellDegree(palette.key(), degree);
        chords.addSubMenu(utf8(chordcore::romanLabel(degree, chordcore::Quality::Maj7).c_str()) + "   (" + juce::String(root.name()) + ")",
                          qualities, true, nullptr, !def.empty && def.degree == degree);
    }
    menu.addSubMenu(def.empty ? "Add a chord" : "Change chord", chords);

    if (!def.empty) {
        juce::PopupMenu octave;
        octave.addItem(kMenuOctave + 0, "Down an octave", true, def.octaveShift == -1);
        octave.addItem(kMenuOctave + 1, "Normal", true, def.octaveShift == 0);
        octave.addItem(kMenuOctave + 2, "Up an octave", true, def.octaveShift == 1);
        menu.addSubMenu("Octave", octave);

        juce::PopupMenu velocity;
        for (int pct : {50, 70, 85, 100, 115, 130, 150})
            velocity.addItem(kMenuVelocity + pct, juce::String(pct) + "%", true,
                             def.velocityPercent == pct);
        menu.addSubMenu("Velocity", velocity);
    }

    menu.addSeparator();
    menu.addItem(kMenuRestore, "Restore standard chord", !(def == chordcore::PaletteLayout::standard().slots[static_cast<std::size_t>(slot)]));
    menu.addItem(kMenuClear, "Clear pad", !def.empty);

    juce::Component::SafePointer<SlotPad> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe, variation](int result) {
        if (safe == nullptr || result == 0) return;
        auto& pad = *safe;
        const int s = pad.slot;

        if (result >= kMenuVariation && result < kMenuVariation + chordcore::kVariationsPerChord) {
            pad.jazz.engine().requestVariation(s, result - kMenuVariation);
            pad.editor.refresh();
        } else if (result >= kMenuVoicing && result < kMenuChord) {
            pad.editor.editLayout([&](chordcore::PaletteLayout& l) {
                l.slots[static_cast<std::size_t>(s)].voicingIndex[static_cast<std::size_t>(variation)] = result - kMenuVoicing;
            });
        } else if (result >= kMenuChord && result < kMenuOctave) {
            const int d = (result - kMenuChord) / 20;
            const auto quality = static_cast<chordcore::Quality>((result - kMenuChord) % 20);
            pad.editor.editLayout([&](chordcore::PaletteLayout& l) {
                auto& slotDef = l.slots[static_cast<std::size_t>(s)];
                auto fresh = chordcore::makeSlot(kDegrees[static_cast<std::size_t>(d)], quality);
                if (!slotDef.empty) {
                    fresh.octaveShift = slotDef.octaveShift;
                    fresh.velocityPercent = slotDef.velocityPercent;
                }
                slotDef = fresh;
            });
        } else if (result >= kMenuOctave && result < kMenuVelocity) {
            pad.editor.editLayout(
                [&](chordcore::PaletteLayout& l) { l.slots[static_cast<std::size_t>(s)].octaveShift = result - kMenuOctave - 1; });
        } else if (result >= kMenuVelocity && result < kMenuRestore) {
            pad.editor.editLayout([&](chordcore::PaletteLayout& l) {
                l.slots[static_cast<std::size_t>(s)].velocityPercent = result - kMenuVelocity;
            });
        } else if (result == kMenuRestore) {
            pad.editor.editLayout([&](chordcore::PaletteLayout& l) {
                l.slots[static_cast<std::size_t>(s)] = chordcore::PaletteLayout::standard().slots[static_cast<std::size_t>(s)];
            });
        } else if (result == kMenuClear) {
            pad.editor.editLayout([&](chordcore::PaletteLayout& l) {
                l.slots[static_cast<std::size_t>(s)] = chordcore::SlotDef{};
                l.slots[static_cast<std::size_t>(s)].empty = true;
            });
        }
    });
}

// ---------------------------------------------------------------------------------------------- ModulationCard

ModulationCard::ModulationCard(JazzsterProcessor& p) : jazz(p) {}

void ModulationCard::setSuggestion(const chordcore::ModulationSuggestion* s) {
    active = s != nullptr;
    if (active) suggestion = *s;
    setMouseCursor(active ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip(active ? juce::String(suggestion.description()) : juce::String());
    repaint();
}

void ModulationCard::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(2.0f);
    if (!active) {
        g.setColour(Colours::panel.withAlpha(0.6f));
        g.drawRoundedRectangle(r, 8.0f, 1.0f);
        return;
    }
    g.setColour(isMouseOver() ? Colours::panel.brighter(0.25f) : Colours::panel);
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(Colours::variationZone.withAlpha(isMouseOver() ? 0.9f : 0.4f));
    g.drawRoundedRectangle(r, 8.0f, 1.0f);

    auto inner = r.reduced(12.0f, 6.0f);
    auto pill = inner.removeFromLeft(46.0f).withSizeKeepingCentre(46.0f, 26.0f);
    g.setColour(Colours::variationZone.withAlpha(0.35f));
    g.fillRoundedRectangle(pill, 6.0f);
    g.setColour(Colours::text);
    g.setFont(font(13.0f, true));
    g.drawText(utf8(suggestion.roleLabel().c_str()), pill, juce::Justification::centred);

    inner.removeFromLeft(10.0f);
    g.setFont(font(15.0f, true));
    g.drawText(utf8(suggestion.keyName().c_str()), inner.removeFromTop(inner.getHeight() * 0.5f), juce::Justification::bottomLeft);
    g.setColour(Colours::muted);
    g.setFont(font(11.0f));
    const char* how = suggestion.kind == chordcore::ModulationKind::Resolution   ? "resolve to it"
                      : suggestion.kind == chordcore::ModulationKind::TritoneSub ? "tritone sub"
                                                                                  : "pivot chord";
    g.drawText(how, inner, juce::Justification::topLeft);
}

void ModulationCard::mouseUp(const juce::MouseEvent& e) {
    if (active && getLocalBounds().contains(e.getPosition())) jazz.setParameterValue(ParamIDs::key, static_cast<float>(suggestion.keyIndex));
}

// ---------------------------------------------------------------------------------------------- TakeClip

TakeClip::TakeClip(Source s) : source(std::move(s)) {}

juce::String TakeClip::fileName() const { return "Jazzster " + source.noun; }

void TakeClip::update(const chordcore::Take& take, bool isRecording) {
    if (take.events.size() == seenEvents && juce::exactlyEqual(take.endBeat, seenEnd) && isRecording == recording) return;
    seenEvents = take.events.size();
    seenEnd = take.endBeat;
    recording = isRecording;
    shown = take.finalised();

    // Pair note-ons with their note-offs, first in first out.
    notes.clear();
    std::map<int, std::deque<double>> open;
    for (const auto& e : shown.events) {
        const int id = ((e.status & 0x0F) << 8) | e.data1;
        if (e.isNoteOn()) {
            open[id].push_back(e.beat);
        } else if (e.isNoteOff() && !open[id].empty()) {
            notes.push_back({open[id].front(), e.beat, e.data1});
            open[id].pop_front();
        }
    }

    const bool hasNotes = !notes.empty();
    setMouseCursor(hasNotes && !recording ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip(recording  ? juce::String("Recording. Press Stop when you're done.")
               : hasNotes ? juce::String("Drag into your DAW to add it as a MIDI clip. Click for more.")
                          : source.emptyTip);
    repaint();
}

void TakeClip::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(1.0f);
    const bool hasNotes = !notes.empty();

    if (!hasNotes && !recording) {
        juce::Path outline;
        outline.addRoundedRectangle(r, 8.0f);
        const float dashes[] = {4.0f, 4.0f};
        juce::Path dashed;
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour(Colours::muted.withAlpha(0.5f));
        g.fillPath(dashed);
        g.setColour(Colours::muted);
        g.setFont(font(11.0f));
        g.drawText(source.emptyText, r, juce::Justification::centred);
        return;
    }

    g.setColour(Colours::panel.brighter(isMouseOver() && !recording ? 0.2f : 0.08f));
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(recording ? Colours::recording : Colours::accent.withAlpha(0.5f));
    g.drawRoundedRectangle(r, 8.0f, recording ? 1.5f : 1.0f);

    auto inner = r.reduced(8.0f, 4.0f);
    auto top = inner.removeFromTop(14.0f);
    g.setFont(font(10.5f, true));
    if (recording) {
        g.setColour(Colours::recording);
        g.fillEllipse(top.removeFromLeft(8.0f).withSizeKeepingCentre(8.0f, 8.0f));
        top.removeFromLeft(5.0f);
        g.drawText("Recording, " + juce::String(shown.numNotes()) + " notes", top, juce::Justification::centredLeft);
    } else {
        g.setColour(Colours::text);
        g.drawText(midiexport::describe(shown), top, juce::Justification::centredLeft);
    }

    // Mini piano roll, with faint bar lines.
    inner.removeFromTop(2.0f);
    const double length = juce::jmax(shown.lengthBeats(), 1.0);
    g.setColour(Colours::muted.withAlpha(0.2f));
    for (double bar = shown.beatsPerBar(); bar < length - 1e-6; bar += shown.beatsPerBar()) {
        const float x = inner.getX() + static_cast<float>(bar / length) * inner.getWidth();
        g.drawVerticalLine(juce::roundToInt(x), inner.getY(), inner.getBottom());
    }
    if (!hasNotes) return;
    int lo = 127, hi = 0;
    for (const auto& n : notes) {
        lo = juce::jmin(lo, n.pitch);
        hi = juce::jmax(hi, n.pitch);
    }
    lo = juce::jmin(lo, hi - 11);
    const float rowH = inner.getHeight() / static_cast<float>(hi - lo + 1);
    g.setColour(recording ? Colours::recording.withAlpha(0.85f) : Colours::accent);
    for (const auto& n : notes) {
        const float x0 = inner.getX() + static_cast<float>(n.start / length) * inner.getWidth();
        const float x1 = inner.getX() + static_cast<float>(n.end / length) * inner.getWidth();
        const float y = inner.getBottom() - static_cast<float>(n.pitch - lo + 1) * rowH;
        g.fillRect(x0, y, juce::jmax(1.5f, x1 - x0), juce::jmax(1.5f, rowH));
    }
}

void TakeClip::mouseDown(const juce::MouseEvent& e) {
    dragStarted = false;
    if (e.mods.isPopupMenu()) {
        dragStarted = true;  // the menu is open: mouseUp must not open it again
        showMenu();
    }
}

void TakeClip::mouseDrag(const juce::MouseEvent& e) {
    if (dragStarted || recording || notes.empty() || e.getDistanceFromDragStart() < 6) return;
    dragStarted = true;
    juce::String error;
    const auto file = midiexport::writeForDrag(source.get(), error, fileName());
    if (file == juce::File()) {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Couldn't export the " + source.noun,
                                               error);
        return;
    }
    juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false, this);
}

void TakeClip::mouseUp(const juce::MouseEvent& e) {
    if (!dragStarted && getLocalBounds().contains(e.getPosition())) showMenu();
    dragStarted = false;
}

void TakeClip::showMenu() {
    const bool hasNotes = !notes.empty();
    juce::PopupMenu menu;
    const auto noun = source.noun.substring(0, 1).toUpperCase() + source.noun.substring(1);
    menu.addSectionHeader(recording ? juce::String("Recording")
                          : hasNotes ? noun + ": " + midiexport::describe(shown)
                                     : source.emptyText);
    menu.addItem(1, "Save as MIDI file...", hasNotes && !recording);
    menu.addItem(2, "Clear " + source.noun, hasNotes || recording);
    menu.addSeparator();
    menu.addItem(3, "Tip: drag the " + source.noun + " into your DAW's arrangement", false);

    juce::Component::SafePointer<TakeClip> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int result) {
        if (safe == nullptr) return;
        if (result == 1) safe->saveAs();
        if (result == 2 && safe->source.clear) safe->source.clear();
    });
}

void TakeClip::saveAs() {
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save the " + source.noun + " as a MIDI file",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(fileName() + ".mid"), "*.mid");
    juce::Component::SafePointer<TakeClip> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                 juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe](const juce::FileChooser& chooser) {
                                 auto file = chooser.getResult();
                                 if (safe == nullptr || file == juce::File()) return;
                                 if (!file.hasFileExtension(".mid;.midi")) file = file.withFileExtension(".mid");
                                 juce::String error;
                                 if (!midiexport::write(safe->source.get(), file, error))
                                     juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                            "Couldn't save the " + safe->source.noun, error);
                             });
}

// ---------------------------------------------------------------------------------------------- SequenceLane

namespace {
constexpr float kResizeGrip = 6.0f;          // px either side of a step's right edge
constexpr double kMinBeatsShown = 16.0;      // the lane always shows at least 4 bars
constexpr int kDefaultStepBeats = 4;         // a dropped or captured chord lasts a bar

// Lane menu item IDs.
constexpr int kLaneLength = 1;               // + beats
constexpr int kLaneVariation = 100;          // + variation
constexpr int kLaneRest = 200, kLaneDuplicate = 201, kLaneDelete = 202, kLaneAddRest = 203, kLaneClear = 204;
}  // namespace

SequenceLane::SequenceLane(JazzsterProcessor& p, const chordcore::Palette& pal) : jazz(p), palette(pal) {
    setTooltip("Drop pads here to build a progression. Click a step to hear it, drag it to move it, drag its right "
               "edge to change its length, right-click for more.");
}

void SequenceLane::update(int paletteVersion) {
    const int version = jazz.sequenceVersion();
    const int step = jazz.sequenceStepPlaying();
    const double beat = jazz.sequencePositionBeats();
    if (version == shownVersion && paletteVersion == shownPaletteVersion && step == shownStep &&
        juce::exactlyEqual(beat, shownBeat))
        return;
    if (version != shownVersion) {
        shown = jazz.sequence();
        if (selected >= shown.size()) selected = shown.size() - 1;
    }
    shownVersion = version;
    shownPaletteVersion = paletteVersion;
    shownStep = step;
    shownBeat = beat;
    repaint();
}

juce::Rectangle<float> SequenceLane::laneArea() const { return getLocalBounds().toFloat().reduced(1.0f); }

double SequenceLane::beatsShown() const {
    // Whole bars, with room after the last step to drop another chord.
    const double needed = shown.totalBeats() + (shown.full() ? 0 : kDefaultStepBeats);
    return std::max(kMinBeatsShown, std::ceil(needed / 4.0) * 4.0);
}

float SequenceLane::xForBeat(double beat) const {
    const auto area = laneArea();
    return area.getX() + static_cast<float>(beat / beatsShown()) * area.getWidth();
}

juce::Rectangle<float> SequenceLane::stepBounds(int index) const {
    const auto area = laneArea();
    const float x0 = xForBeat(shown.startBeat(index));
    const float x1 = xForBeat(shown.startBeat(index) + shown.step(index).beats);
    return {x0 + 1.0f, area.getY() + 3.0f, std::max(2.0f, x1 - x0 - 2.0f), area.getHeight() - 6.0f};
}

int SequenceLane::stepAtX(float x) const {
    for (int i = 0; i < shown.size(); ++i) {
        const auto b = stepBounds(i);
        if (x >= b.getX() - 1.0f && x < b.getRight() + 1.0f) return i;
    }
    return -1;
}

int SequenceLane::insertionIndexAtX(float x) const {
    for (int i = 0; i < shown.size(); ++i)
        if (x < stepBounds(i).getCentreX()) return i;
    return shown.size();
}

bool SequenceLane::onResizeEdge(int index, juce::Point<float> p) const {
    if (index < 0) return false;
    const auto b = stepBounds(index);
    return std::abs(p.x - b.getRight()) <= kResizeGrip && b.getWidth() > 2.0f * kResizeGrip;
}

void SequenceLane::edit(const std::function<void(chordcore::Sequence&)>& change) {
    auto sequence = jazz.sequence();
    change(sequence);
    jazz.setSequence(sequence);
    update(shownPaletteVersion);
}

juce::String SequenceLane::stepName(const chordcore::SequenceStep& step) const {
    if (step.isRest()) return "Rest";
    if (palette.isEmpty(step.slot)) return "Empty pad";
    return utf8(palette.slotDef(step.slot).label.data()) + "  " + juce::String(palette.chordName(step.slot, step.variation));
}

void SequenceLane::paint(juce::Graphics& g) {
    const auto area = laneArea();
    g.setColour(Colours::panel);
    g.fillRoundedRectangle(area, 8.0f);

    // Beat grid: faint beats, stronger bar lines, bar numbers.
    const double shownBeats = beatsShown();
    for (int beat = 1; beat < static_cast<int>(shownBeats); ++beat) {
        const bool bar = beat % 4 == 0;
        g.setColour(Colours::muted.withAlpha(bar ? 0.28f : 0.09f));
        g.drawVerticalLine(juce::roundToInt(xForBeat(beat)), area.getY() + 2.0f, area.getBottom() - 2.0f);
    }

    if (shown.empty()) {
        g.setColour(Colours::muted);
        g.setFont(font(12.0f));
        g.drawText("Drag pads here to build a progression, or turn on Capture and play chords", area,
                   juce::Justification::centred);
    }

    for (int i = 0; i < shown.size(); ++i) {
        const auto& step = shown.step(i);
        const auto b = stepBounds(i);
        const bool playing = i == shownStep;
        const bool empty = step.isRest() || palette.isEmpty(step.slot);

        if (empty) {
            juce::Path outline;
            outline.addRoundedRectangle(b, 6.0f);
            const float dashes[] = {3.0f, 3.0f};
            juce::Path dashed;
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
            g.setColour(Colours::muted.withAlpha(playing ? 0.9f : 0.5f));
            g.fillPath(dashed);
        } else {
            auto fill = groupColour(palette.slotDef(step.slot).group).brighter(0.25f);
            if (playing) fill = fill.brighter(0.5f);
            g.setColour(fill);
            g.fillRoundedRectangle(b, 6.0f);
        }
        if (i == selected || playing) {
            g.setColour(playing ? Colours::accent : Colours::text.withAlpha(0.8f));
            g.drawRoundedRectangle(b.reduced(0.5f), 6.0f, playing ? 2.0f : 1.2f);
        }

        // Label: Roman numeral, then the chord name and variation if there's room.
        auto text = b.reduced(6.0f, 4.0f);
        if (text.getWidth() < 8.0f) continue;
        g.setColour(empty ? Colours::muted : Colours::text);
        if (step.isRest()) {
            g.setFont(font(11.0f));
            g.drawText("rest", text, juce::Justification::centred);
            continue;
        }
        if (palette.isEmpty(step.slot)) {
            g.setFont(font(10.0f));
            g.drawText("empty pad", text, juce::Justification::centred, true);
            continue;
        }
        const auto& def = palette.slotDef(step.slot);
        g.setFont(font(15.0f, true));
        g.drawText(utf8(def.label.data()), text.removeFromTop(20.0f), juce::Justification::centredLeft, true);
        if (text.getWidth() > 30.0f) {
            g.setFont(font(10.0f));
            g.setColour(Colours::text.withAlpha(0.8f));
            g.drawText(juce::String(palette.chordName(step.slot, step.variation)), text.removeFromTop(14.0f),
                       juce::Justification::centredLeft, true);
            g.drawText("var " + juce::String(step.variation + 1), text, juce::Justification::centredLeft, true);
        }
    }

    // Playhead.
    if (shownBeat >= 0.0 && !shown.empty()) {
        g.setColour(Colours::accent);
        const float x = xForBeat(shownBeat);
        g.fillRect(x - 1.0f, area.getY() + 1.0f, 2.0f, area.getHeight() - 2.0f);
    }

    // Where a dragged pad or step would go.
    if (dropIndex >= 0) {
        const float x = xForBeat(shown.startBeat(dropIndex));
        g.setColour(Colours::accent);
        g.fillRoundedRectangle(x - 2.0f, area.getY() + 1.0f, 4.0f, area.getHeight() - 2.0f, 2.0f);
    }
}

void SequenceLane::mouseMove(const juce::MouseEvent& e) {
    const int index = stepAtX(e.position.x);
    setMouseCursor(onResizeEdge(index, e.position) ? juce::MouseCursor::LeftRightResizeCursor
                   : index >= 0                      ? juce::MouseCursor::PointingHandCursor
                                                     : juce::MouseCursor::NormalCursor);
}

void SequenceLane::mouseExit(const juce::MouseEvent&) { setMouseCursor(juce::MouseCursor::NormalCursor); }

void SequenceLane::mouseDown(const juce::MouseEvent& e) {
    drag = Drag::None;
    const int index = stepAtX(e.position.x);
    if (e.mods.isPopupMenu()) {
        if (index >= 0) selected = index;
        repaint();
        showMenu(index);
        return;
    }
    selected = index;
    dragIndex = index;
    if (index >= 0 && onResizeEdge(index, e.position)) {
        drag = Drag::Resize;
    } else if (index >= 0) {
        // Hear the chord while the mouse is down.
        const auto& step = shown.step(index);
        if (!step.isRest() && !palette.isEmpty(step.slot) && !jazz.isSequencePlaying()) {
            jazz.auditionChord(step.slot, step.variation);
            auditioning = true;
        }
    }
    repaint();
}

void SequenceLane::mouseDrag(const juce::MouseEvent& e) {
    if (dragIndex < 0 || dragIndex >= shown.size()) return;
    if (drag == Drag::Resize) {
        const double beat = (e.position.x - laneArea().getX()) / laneArea().getWidth() * beatsShown();
        const int beats = juce::jlimit(1, chordcore::kMaxStepBeats,
                                       static_cast<int>(std::lround(beat - shown.startBeat(dragIndex))));
        if (beats != shown.step(dragIndex).beats) {
            const int index = dragIndex;
            edit([index, beats](chordcore::Sequence& s) {
                auto step = s.step(index);
                step.beats = beats;
                s.setStep(index, step);
            });
        }
        return;
    }
    if (drag == Drag::None && e.getDistanceFromDragStart() < 6) return;
    if (drag == Drag::None && auditioning) {
        jazz.stopAudition();
        auditioning = false;
    }
    drag = Drag::Move;
    dropIndex = insertionIndexAtX(e.position.x);
    repaint();
}

void SequenceLane::mouseUp(const juce::MouseEvent&) {
    if (auditioning) jazz.stopAudition();
    auditioning = false;
    if (drag == Drag::Move && dropIndex >= 0 && dragIndex >= 0) {
        // Dropping in the gap before or after itself leaves it where it is.
        const int from = dragIndex;
        const int to = dropIndex > from ? dropIndex - 1 : dropIndex;
        if (to != from) {
            edit([from, to](chordcore::Sequence& s) { s.move(from, to); });
            selected = to;
        }
    }
    drag = Drag::None;
    dragIndex = -1;
    dropIndex = -1;
    repaint();
}

bool SequenceLane::isInterestedInDragSource(const SourceDetails& details) {
    return details.description.toString().startsWith("slot:") && !shown.full();
}

void SequenceLane::itemDragEnter(const SourceDetails& details) { itemDragMove(details); }

void SequenceLane::itemDragMove(const SourceDetails& details) {
    const int index = insertionIndexAtX(details.localPosition.toFloat().x);
    if (index != dropIndex) {
        dropIndex = index;
        repaint();
    }
}

void SequenceLane::itemDragExit(const SourceDetails&) {
    dropIndex = -1;
    repaint();
}

void SequenceLane::itemDropped(const SourceDetails& details) {
    const int slot = details.description.toString().fromFirstOccurrenceOf("slot:", false, false).getIntValue();
    const int index = dropIndex >= 0 ? dropIndex : shown.size();
    const int variation = jazz.engine().variation(slot);
    dropIndex = -1;
    edit([=](chordcore::Sequence& s) { s.insert(index, chordcore::SequenceStep::chord(slot, variation, kDefaultStepBeats)); });
    selected = index;
    repaint();
}

void SequenceLane::showMenu(int index) {
    juce::PopupMenu menu;
    if (index >= 0) {
        const auto step = shown.step(index);
        menu.addSectionHeader(stepName(step));

        juce::PopupMenu lengths;
        for (const auto& [beats, label] : std::initializer_list<std::pair<int, const char*>>{
                 {1, "1 beat"}, {2, "2 beats"}, {3, "3 beats"}, {4, "1 bar"}, {6, "1.5 bars"}, {8, "2 bars"}, {16, "4 bars"}})
            lengths.addItem(kLaneLength + beats, label, true, step.beats == beats);
        menu.addSubMenu("Length", lengths);

        if (!step.isRest() && !palette.isEmpty(step.slot)) {
            juce::PopupMenu variations;
            for (int v = 0; v < chordcore::kVariationsPerChord; ++v) {
                const auto& chord = palette.chord(step.slot, v);
                variations.addItem(kLaneVariation + v,
                                   juce::String(v + 1) + ":  " + juce::String(palette.chordName(step.slot, v)) + "   (" +
                                       utf8(chord.style.data()) + ")",
                                   true, v == step.variation);
            }
            menu.addSubMenu("Variation", variations);
            menu.addItem(kLaneRest, "Make it a rest");
        }
        menu.addItem(kLaneDuplicate, "Duplicate", !shown.full());
        menu.addItem(kLaneDelete, "Delete");
        menu.addSeparator();
    }
    menu.addItem(kLaneAddRest, "Add a rest at the end", !shown.full());
    menu.addItem(kLaneClear, "Clear the sequence", !shown.empty());

    juce::Component::SafePointer<SequenceLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe, index](int result) {
        if (safe == nullptr || result == 0) return;
        auto& lane = *safe;
        if (result > kLaneLength && result <= kLaneLength + chordcore::kMaxStepBeats) {
            lane.edit([index, result](chordcore::Sequence& s) {
                auto step = s.step(index);
                step.beats = result - kLaneLength;
                s.setStep(index, step);
            });
        } else if (result >= kLaneVariation && result < kLaneVariation + chordcore::kVariationsPerChord) {
            lane.edit([index, result](chordcore::Sequence& s) {
                auto step = s.step(index);
                step.variation = result - kLaneVariation;
                s.setStep(index, step);
            });
        } else if (result == kLaneRest) {
            lane.edit([index](chordcore::Sequence& s) { s.setStep(index, chordcore::SequenceStep::rest(s.step(index).beats)); });
        } else if (result == kLaneDuplicate) {
            lane.edit([index](chordcore::Sequence& s) { s.insert(index + 1, s.step(index)); });
            lane.selected = index + 1;
        } else if (result == kLaneDelete) {
            lane.edit([index](chordcore::Sequence& s) { s.remove(index); });
            lane.selected = -1;
        } else if (result == kLaneAddRest) {
            lane.edit([](chordcore::Sequence& s) { s.append(chordcore::SequenceStep::rest(kDefaultStepBeats)); });
        } else if (result == kLaneClear) {
            lane.edit([](chordcore::Sequence& s) { s.clear(); });
            lane.selected = -1;
        }
        lane.repaint();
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
      uiPalette(p.paletteLayout(), p.voicingLibrary(), p.currentKeyIndex()),
      voicingPreview(p.outputKeyboard, juce::KeyboardComponentBase::horizontalKeyboard),
      triggerKeyboard(p.inputKeyboard, p.engine()),
      takeClip({"take", "No take yet", "Press Record and play: the take appears here.",
                [&p] { return p.collectTake(); }, [&p] { p.clearTake(); }}),
      sequenceClip({"sequence", "No sequence", "Build a progression in the lane: it can be dragged out from here.",
                    [&p] { return p.sequenceAsTake(); }, [&p] { p.setSequence({}); }}) {
    title.setText("JAZZSTER", juce::dontSendNotification);
    title.setFont(font(22.0f, true));
    title.setColour(juce::Label::textColourId, Colours::accent);
    canvas.addAndMakeVisible(title);

    styleCombo(presetBox);
    presetBox.setComponentID("ui.preset");
    presetBox.onChange = [this] { choosePreset(); };
    canvas.addAndMakeVisible(presetBox);
    styleButton(savePresetButton);
    savePresetButton.setComponentID("ui.save");
    savePresetButton.onClick = [this] { savePreset(); };
    canvas.addAndMakeVisible(savePresetButton);
    rebuildPresetList();

    keyLabel.setText("Key", juce::dontSendNotification);
    keyLabel.setComponentID(ParamIDs::key);
    keyLabel.setColour(juce::Label::textColourId, Colours::muted);
    keyLabel.setJustificationType(juce::Justification::centredRight);
    canvas.addAndMakeVisible(keyLabel);

    keyBox.addItemList(p.parameters().getParameter(ParamIDs::key)->getAllValueStrings(), 1);
    styleCombo(keyBox);
    keyBox.setComponentID(ParamIDs::key);
    canvas.addAndMakeVisible(keyBox);
    keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        p.parameters(), ParamIDs::key, keyBox);

    styleButton(settingsButton);
    settingsButton.setComponentID("ui.settings");
    settingsButton.onClick = [this] { showSettingsMenu(); };
    canvas.addAndMakeVisible(settingsButton);

    styleButton(learnButton);
    learnButton.setClickingTogglesState(true);
    learnButton.setComponentID("ui.learn");
    learnButton.onClick = [this] {
        if (!learnButton.getToggleState()) jazz.engine().armLearn(-1);
        timerCallback();
    };
    canvas.addAndMakeVisible(learnButton);

    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        pads[static_cast<std::size_t>(s)] = std::make_unique<SlotPad>(*this, p, uiPalette, s);
        pads[static_cast<std::size_t>(s)]->setComponentID("display.pad");
        canvas.addAndMakeVisible(*pads[static_cast<std::size_t>(s)]);
    }

    chordNameLabel.setComponentID("display.chord");
    chordInfoLabel.setComponentID("display.chord");
    chordNameLabel.setFont(font(28.0f, true));
    chordNameLabel.setColour(juce::Label::textColourId, Colours::text);
    chordNameLabel.setJustificationType(juce::Justification::centred);
    canvas.addAndMakeVisible(chordNameLabel);

    chordInfoLabel.setFont(font(13.0f));
    chordInfoLabel.setColour(juce::Label::textColourId, Colours::muted);
    chordInfoLabel.setJustificationType(juce::Justification::centred);
    canvas.addAndMakeVisible(chordInfoLabel);

    for (auto* b : {&prevVariation, &nextVariation}) {
        styleButton(*b);
        canvas.addAndMakeVisible(*b);
    }
    prevVariation.setComponentID("ui.prevVariation");
    nextVariation.setComponentID("ui.nextVariation");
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
        canvas.addAndMakeVisible(k.slider);
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            p.parameters(), knobDefs[i].first, k.slider);

        k.slider.setComponentID(knobDefs[i].first);
        k.label.setComponentID(knobDefs[i].first);
        k.label.setText(knobDefs[i].second, juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        k.label.setColour(juce::Label::textColourId, Colours::text);
        k.label.setFont(font(13.0f, true));
        canvas.addAndMakeVisible(k.label);
    }
    knobs[1].slider.setDoubleClickReturnValue(true, 0.0);  // double-click Curve to reset it to even

    directionLabel.setText("Direction", juce::dontSendNotification);
    directionLabel.setComponentID(ParamIDs::cascadeDirection);
    directionBox.setComponentID(ParamIDs::cascadeDirection);
    modWheelToggle.setComponentID(ParamIDs::modWheel);
    directionLabel.setFont(font(13.0f, true));
    directionLabel.setColour(juce::Label::textColourId, Colours::text);
    canvas.addAndMakeVisible(directionLabel);
    directionBox.addItemList(p.parameters().getParameter(ParamIDs::cascadeDirection)->getAllValueStrings(), 1);
    styleCombo(directionBox);
    canvas.addAndMakeVisible(directionBox);
    directionAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        p.parameters(), ParamIDs::cascadeDirection, directionBox);

    modWheelToggle.setColour(juce::ToggleButton::textColourId, Colours::text);
    modWheelToggle.setColour(juce::ToggleButton::tickColourId, Colours::accent);
    modWheelToggle.setColour(juce::ToggleButton::tickDisabledColourId, Colours::muted);
    canvas.addAndMakeVisible(modWheelToggle);
    modWheelAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        p.parameters(), ParamIDs::modWheel, modWheelToggle);

    for (auto& card : modulationCards) {
        card = std::make_unique<ModulationCard>(p);
        card->setComponentID("display.keyChange");
        canvas.addAndMakeVisible(*card);
    }
    modulationHint.setFont(font(11.0f, true));
    modulationHint.setColour(juce::Label::textColourId, Colours::muted);
    canvas.addAndMakeVisible(modulationHint);

    voicingPreview.setAvailableRange(28, 96);
    voicingPreview.setInterceptsMouseClicks(false, false);
    voicingPreview.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent);
    voicingPreview.setOctaveForMiddleC(4);
    canvas.addAndMakeVisible(voicingPreview);

    voicingPreview.setComponentID("display.voicing");
    triggerKeyboard.setComponentID("display.triggerKeyboard");
    triggerKeyboard.setAvailableRange(24, 96);
    triggerKeyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent.darker(0.3f));
    triggerKeyboard.setOctaveForMiddleC(4);
    canvas.addAndMakeVisible(triggerKeyboard);

    canvas.addAndMakeVisible(info);

    styleButton(recordButton);
    recordButton.setComponentID("ui.record");
    recordButton.onClick = [this] {
        if (jazz.isRecording()) jazz.stopRecording();
        else jazz.startRecording();
        timerCallback();
    };
    canvas.addAndMakeVisible(recordButton);
    takeClip.setComponentID("display.take");
    canvas.addAndMakeVisible(takeClip);

    // Chord sequence: play/capture switches, the lane, and the clip to drag out.
    styleButton(playButton);
    playButton.setComponentID("ui.play");
    playButton.onClick = [this] {
        jazz.setSequencePlaying(!jazz.isSequencePlaying());
        timerCallback();
    };
    canvas.addAndMakeVisible(playButton);
    styleButton(captureButton);
    captureButton.setClickingTogglesState(true);
    captureButton.setComponentID("ui.capture");
    captureButton.onClick = [this] { capturedSerial = jazz.engine().lastPlayedChord().serial; };
    canvas.addAndMakeVisible(captureButton);
    sequenceLane.setComponentID("display.sequence");
    sequenceClip.setComponentID("display.sequenceClip");
    canvas.addAndMakeVisible(sequenceLane);
    canvas.addAndMakeVisible(sequenceClip);

    canvas.onPaint = [this](juce::Graphics& g) { paintCanvas(g); };
    addAndMakeVisible(canvas);
    addMouseListener(this, true);  // hovering over any control updates the help footer
    layoutCanvas();

    // Resizable at a fixed aspect ratio: the canvas is laid out at design size and scaled as a whole.
    // Read the saved scale first: setting the limits resizes the (still empty) editor, which overwrites it.
    const float scale = jazz.editorScale();
    setResizable(true, true);
    setResizeLimits(kWidth * 6 / 10, kHeight * 6 / 10, kWidth * 2, kHeight * 2);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(kWidth) / kHeight);
    setSize(juce::roundToInt(kWidth * scale), juce::roundToInt(kHeight * scale));
    timerCallback();
    startTimerHz(30);
}

JazzsterEditor::~JazzsterEditor() {
    stopTimer();
    jazz.stopAudition();
    jazz.engine().armLearn(-1);
}

juce::Rectangle<int> JazzsterEditor::paletteArea() const { return {kMargin, 64, kWidth - 2 * kMargin, 248}; }

juce::Rectangle<int> JazzsterEditor::bottomPanel() const {
    return {kMargin, kBottomPanelY, kWidth - 2 * kMargin, kBottomPanelH};
}

void JazzsterEditor::paint(juce::Graphics& g) { g.fillAll(Colours::background); }

void JazzsterEditor::paintCanvas(juce::Graphics& g) {
    g.fillAll(Colours::background);

    // Caption each block of pads by its colour group, when all its pads share one.
    const std::array<std::pair<int, int>, 4> blocks{{{0, 7}, {7, 11}, {11, 18}, {18, 22}}};
    for (const auto& [first, end] : blocks) {
        const auto group = uiPalette.slotDef(first).group;
        bool same = true;
        for (int s = first; s < end; ++s) same &= !uiPalette.isEmpty(s) && uiPalette.slotDef(s).group == group;
        if (!same) continue;
        const auto padBounds = pads[static_cast<std::size_t>(first)]->getBounds();
        caption(g, groupName(group), padBounds.getX() + 2, padBounds.getY() - 17);
    }

    g.setColour(Colours::panel);
    g.fillRoundedRectangle(bottomPanel().toFloat(), 10.0f);

    caption(g, "VOICING", kMargin, kVoicingCaptionY);
    caption(g, "TRIGGER KEYBOARD", kMargin, kTriggerCaptionY);
    caption(g, "RECORD MIDI", kRecordX, kModulationCaptionY);
    caption(g, "CHORD SEQUENCE", kMargin, kSequenceCaptionY);
}

void JazzsterEditor::layoutCanvas() {
    canvas.setSize(kWidth, kHeight);
    title.setBounds(kMargin, 14, 140, 32);
    presetBox.setBounds(170, 16, 220, 28);
    savePresetButton.setBounds(presetBox.getRight() + 6, 16, 56, 28);

    keyBox.setBounds(kWidth - kMargin - 160, 16, 160, 28);
    keyLabel.setBounds(keyBox.getX() - 50, 16, 44, 28);
    learnButton.setBounds(keyLabel.getX() - 24 - 100, 16, 100, 28);
    settingsButton.setBounds(learnButton.getX() - 8 - 84, 16, 84, 28);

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

    // Suggested key changes.
    modulationHint.setBounds(kMargin - 4, kModulationCaptionY - 2, kRecordX - kMargin - 10, 18);
    auto cards = juce::Rectangle<int>(kMargin, kModulationCardsY, kRecordX - kMargin - 14, kModulationCardsH);
    const int cardW = cards.getWidth() / chordcore::kMaxModulationSuggestions;
    for (auto& card : modulationCards) card->setBounds(cards.removeFromLeft(cardW).reduced(3, 0));

    // Record button and the take, which can be dragged into the DAW.
    recordButton.setBounds(kRecordX, kModulationCardsY + 2, 86, kModulationCardsH - 4);
    takeClip.setBounds(recordButton.getRight() + 8, kModulationCardsY, kWidth - kMargin - recordButton.getRight() - 8,
                       kModulationCardsH);

    // Chord sequence: switches | lane | clip (lined up with the take above it).
    playButton.setBounds(kMargin, kSequenceY + 2, 86, 28);
    captureButton.setBounds(kMargin, kSequenceY + kSequenceH - 30, 86, 28);
    sequenceClip.setBounds(takeClip.getX(), kSequenceY + 6, takeClip.getWidth(), kSequenceH - 12);
    sequenceLane.setBounds(playButton.getRight() + 10, kSequenceY, sequenceClip.getX() - playButton.getRight() - 22, kSequenceH);

    voicingPreview.setBounds(kMargin, kVoicingY, kWidth - 2 * kMargin, 46);
    voicingPreview.setKeyWidth(static_cast<float>(voicingPreview.getWidth()) / 40.0f);  // 68 notes = 40 white keys
    triggerKeyboard.setBounds(kMargin, kTriggerY, kWidth - 2 * kMargin, 50);
    triggerKeyboard.setKeyWidth(static_cast<float>(triggerKeyboard.getWidth()) / 43.0f);  // C1..C7 = 43 white keys
    info.setBounds(kMargin, kInfoY, kWidth - 2 * kMargin, InfoView::kStripHeight);
}

void JazzsterEditor::resized() {
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(kWidth);
    canvas.setTransform(juce::AffineTransform::scale(scale));
    jazz.setEditorScale(scale);
}

juce::String JazzsterEditor::infoKeyAt(juce::Point<int> editorPoint, juce::String* live) {
    // The innermost component under the point whose ID has an entry: a control, else what holds it (a slider's text
    // box, a combo box's label). The voicing keyboard ignores the mouse, so it is found by its bounds.
    const auto p = canvas.getLocalPoint(this, editorPoint);
    auto* hit = canvas.getLocalBounds().contains(p) ? canvas.getComponentAt(p) : nullptr;  // (contains() needs a window)
    if (hit == &canvas && voicingPreview.getBounds().contains(p)) hit = &voicingPreview;
    for (auto* c = hit; c != nullptr && c != &canvas; c = c->getParentComponent()) {
        const auto key = c->getComponentID();
        if (!InfoView::has(key)) continue;
        // Key-change cards and the clips describe themselves as they are now.
        if (live != nullptr) {
            *live = {};
            if (key == "display.keyChange" || key == "display.take" || key == "display.sequenceClip")
                if (auto* tip = dynamic_cast<juce::TooltipClient*>(c)) {
                    const auto now = tip->getTooltip();
                    *live = key == "display.keyChange" && now.isNotEmpty() ? now + ". Click to change to this key." : now;
                }
        }
        return key;
    }
    return {};
}

void JazzsterEditor::mouseEnter(const juce::MouseEvent& e) { mouseMove(e); }
void JazzsterEditor::mouseDrag(const juce::MouseEvent& e) { mouseMove(e); }

void JazzsterEditor::mouseMove(const juce::MouseEvent& e) { showInfoAt(e.getEventRelativeTo(this).getPosition()); }

void JazzsterEditor::showInfoAt(juce::Point<int> editorPoint) {
    juce::String live;
    const auto key = infoKeyAt(editorPoint, &live);
    info.showKey(key, live);
}

void JazzsterEditor::mouseExit(const juce::MouseEvent& e) {
    // Moving between children also sends exits: clear only on leaving the editor.
    if (!getLocalBounds().contains(e.getEventRelativeTo(this).getPosition())) info.showKey({});
}

void JazzsterEditor::editLayout(const std::function<void(chordcore::PaletteLayout&)>& edit) {
    auto layout = jazz.paletteLayout();
    edit(layout);
    jazz.setPaletteLayout(layout);
    timerCallback();
}

void JazzsterEditor::swapSlots(int a, int b) {
    if (a == b || a < 0 || b < 0 || a >= chordcore::kNumSlots || b >= chordcore::kNumSlots) return;
    auto& engine = jazz.engine();
    const int va = engine.variation(a);
    engine.setVariation(a, engine.variation(b));
    engine.setVariation(b, va);
    editLayout([&](chordcore::PaletteLayout& l) {
        std::swap(l.slots[static_cast<std::size_t>(a)], l.slots[static_cast<std::size_t>(b)]);
    });
}

void JazzsterEditor::stepVariation(int delta) {
    auto& engine = jazz.engine();
    const int slot = juce::jmax(0, engine.currentSlot());
    const int n = chordcore::kVariationsPerChord;
    engine.requestVariation(slot, (engine.variation(slot) + delta + n) % n);
    timerCallback();
}

// ---------------------------------------------------------------------------------------------- Presets

void JazzsterEditor::rebuildPresetList() {
    presetList.clear();
    presetBox.clear(juce::dontSendNotification);
    for (const auto& p : presets::factory()) presetList.push_back(p);
    const auto user = presets::loadUser();
    presetList.insert(presetList.end(), user.begin(), user.end());

    presetBox.addSectionHeading("Factory");
    for (int i = 0; i < static_cast<int>(presetList.size()); ++i) {
        if (i == static_cast<int>(presets::factory().size())) presetBox.addSectionHeading("Your presets");
        presetBox.addItem(presetList[static_cast<std::size_t>(i)].name, i + 1);
    }
    shownPresetText.clear();
}

void JazzsterEditor::choosePreset() {
    const int index = presetBox.getSelectedId() - 1;
    if (index < 0 || index >= static_cast<int>(presetList.size())) return;
    jazz.applyPreset(presetList[static_cast<std::size_t>(index)]);
    shownPresetText.clear();
    timerCallback();
}

void JazzsterEditor::savePreset() {
    auto* window = new juce::AlertWindow("Save preset", "Save the current chords, voicings, key and playing controls as:",
                                         juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor("name", jazz.presetName());
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<JazzsterEditor> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int result) {
                                if (safe == nullptr || result != 1) return;
                                const auto name = window->getTextEditorContents("name").trim();
                                if (name.isEmpty()) return;
                                juce::String error;
                                if (!presets::saveUser(safe->jazz.currentSettingsAsPreset(name), error)) {
                                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                           "Couldn't save the preset", error);
                                    return;
                                }
                                safe->jazz.markPresetSaved(name);
                                safe->rebuildPresetList();
                                safe->timerCallback();
                            }),
                            true);
}

// ---------------------------------------------------------------------------------------------- Settings

void JazzsterEditor::showSettingsMenu() {
    const auto& engine = jazz.engine();
    juce::PopupMenu menu;
    menu.addSectionHeader("Chord keys");
    for (int base : {24, 36, 48}) {
        bool current = engine.variationBaseNote() == base + chordcore::kNumSlots;
        for (int s = 0; s < chordcore::kNumSlots; ++s) current &= engine.slotNote(s) == base + s;
        menu.addItem(base, "Chords from " + noteName(base) + " to " + noteName(base + chordcore::kNumSlots - 1) +
                               (base == ChordEngine::kFirstSlotNote ? "  (default)" : ""),
                     true, current);
    }
    menu.addItem(1, "Reset every pad to variation 1");
    menu.addItem(5, "Restore the standard palette", !(jazz.paletteLayout() == chordcore::PaletteLayout::standard()));

    const auto& lib = jazz.voicingLibrary();
    menu.addSectionHeader("Voicings: " + utf8(lib.name.c_str()) + " (" + juce::String(lib.totalVoicings()) + ")");
    menu.addItem(2, "Load voicing library...");
    menu.addItem(3, "Export voicing library...");
    menu.addItem(4, "Use built-in voicings", true, !jazz.hasCustomVoicingLibrary());

    juce::Component::SafePointer<JazzsterEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&settingsButton), [safe](int result) {
        if (safe == nullptr || result == 0) return;
        auto& self = *safe;
        auto& eng = self.jazz.engine();
        switch (result) {
            case 1:
                for (int s = 0; s < chordcore::kNumSlots; ++s) eng.setVariation(s, 0);
                break;
            case 2: self.loadLibraryFromFile(); break;
            case 3: self.exportLibraryToFile(); break;
            case 4: self.jazz.useBuiltInVoicings(); break;
            case 5: self.jazz.setPaletteLayout(chordcore::PaletteLayout::standard()); break;
            default: eng.setLayout(result); break;
        }
        self.timerCallback();
    });
}

void JazzsterEditor::loadLibraryFromFile() {
    fileChooser = std::make_unique<juce::FileChooser>(
        "Load a voicing library", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.json");
    juce::Component::SafePointer<JazzsterEditor> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe](const juce::FileChooser& chooser) {
                                 const auto file = chooser.getResult();
                                 if (safe == nullptr || !file.existsAsFile()) return;
                                 juce::String error;
                                 if (!safe->jazz.loadVoicingLibrary(file.loadFileAsString(), error))
                                     juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                            "Couldn't load " + file.getFileName(), error);
                                 safe->timerCallback();
                             });
}

void JazzsterEditor::exportLibraryToFile() {
    fileChooser = std::make_unique<juce::FileChooser>(
        "Export the voicing library",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Jazzster voicings.json"), "*.json");
    juce::Component::SafePointer<JazzsterEditor> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                 juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe](const juce::FileChooser& chooser) {
                                 const auto file = chooser.getResult();
                                 if (safe == nullptr || file == juce::File()) return;
                                 if (!file.replaceWithText(jazzio::libraryToJson(safe->jazz.voicingLibrary())))
                                     juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                            "Couldn't export", file.getFullPathName());
                             });
}

// ---------------------------------------------------------------------------------------------- Refresh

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
           noteName(v + chordcore::kVariationsPerChord - 1) + "      Right-click a pad to edit it, drag to swap";
}

void JazzsterEditor::updateModulations(int current) {
    const int key = jazz.currentKeyIndex();
    const int variation = current >= 0 ? jazz.engine().variation(current) : -1;
    if (current == modulationSlot && key == modulationKey && uiPaletteVersion == modulationVersion &&
        variation == modulationVariation)
        return;
    modulationSlot = current;
    modulationKey = key;
    modulationVersion = uiPaletteVersion;
    modulationVariation = variation;

    std::array<chordcore::ModulationSuggestion, chordcore::kMaxModulationSuggestions> found{};
    int n = 0;
    if (current >= 0 && !uiPalette.isEmpty(current)) {
        n = chordcore::suggestModulations(key, uiPalette.slot(current).root.pitchClass(),
                                          uiPalette.slotDef(current).quality, found);
        modulationHint.setText(n > 0 ? "SUGGESTED KEY CHANGES FROM " + juce::String(uiPalette.chordName(current, variation)).toUpperCase()
                                     : "NO KEY CHANGES SUGGESTED FOR THIS CHORD",
                               juce::dontSendNotification);
    } else {
        modulationHint.setText("SUGGESTED KEY CHANGES  -  play a chord to see which keys it can lead to",
                               juce::dontSendNotification);
    }
    for (int i = 0; i < chordcore::kMaxModulationSuggestions; ++i)
        modulationCards[static_cast<std::size_t>(i)]->setSuggestion(i < n ? &found[static_cast<std::size_t>(i)] : nullptr);
}

void JazzsterEditor::updateRecording() {
    const auto& take = jazz.collectTake();
    const bool recording = jazz.isRecording();
    recordButton.setButtonText(juce::String::fromUTF8(recording ? "\xe2\x96\xa0  Stop" : "\xe2\x97\x8f  Record"));
    recordButton.setColour(juce::TextButton::buttonColourId,
                           recording ? Colours::recording.darker(0.2f) : Colours::panel.brighter(0.15f));
    recordButton.setColour(juce::TextButton::textColourOffId, recording ? Colours::text : Colours::recording.brighter(0.3f));
    takeClip.update(take, recording);
}

void JazzsterEditor::updateSequence() {
    const auto& sequence = jazz.sequence();

    // Capture: add each chord played by hand since the last refresh (the newest one, if several).
    const auto played = jazz.engine().lastPlayedChord();
    if (captureButton.getToggleState() && played.serial != capturedSerial && played.slot >= 0 && !jazz.isSequencePlaying() &&
        !sequence.full()) {
        auto captured = sequence;
        captured.append(chordcore::SequenceStep::chord(played.slot, played.variation, 4));
        jazz.setSequence(captured);
    }
    capturedSerial = played.serial;

    const bool playing = jazz.isSequencePlaying();
    playButton.setEnabled(playing || !sequence.empty());
    playButton.setButtonText(juce::String::fromUTF8(playing ? "\xe2\x96\xa0  Stop" : "\xe2\x96\xb6  Play"));
    playButton.setColour(juce::TextButton::buttonColourId, playing ? Colours::accent.darker(0.3f) : Colours::panel.brighter(0.15f));
    captureButton.setEnabled(!playing);

    sequenceLane.update(uiPaletteVersion * 100 + jazz.currentKeyIndex());

    // The clip shows the exported MIDI; re-render only when the sequence or palette changes.
    const int clipVersion = (jazz.sequenceVersion() * 1000 + uiPaletteVersion) * 100 + jazz.currentKeyIndex();
    if (clipVersion != shownClipVersion) {
        shownClipVersion = clipVersion;
        sequenceClip.update(jazz.sequenceAsTake(), false);
    }
}

void JazzsterEditor::timerCallback() {
    if (jazz.paletteVersion() != uiPaletteVersion) {
        uiPaletteVersion = jazz.paletteVersion();
        uiPalette = chordcore::Palette(jazz.paletteLayout(), jazz.voicingLibrary(), jazz.currentKeyIndex());
        canvas.repaint();  // group captions
    }
    uiPalette.setKey(jazz.currentKeyIndex());

    const auto& engine = jazz.engine();
    const int current = engine.currentSlot();
    const bool learnMode = learnButton.getToggleState();
    const int armed = engine.learnSlot();

    for (int s = 0; s < chordcore::kNumSlots; ++s) {
        const auto& def = uiPalette.slotDef(s);
        PadState st;
        st.empty = def.empty;
        st.label = utf8(def.label.data());
        st.group = def.group;
        st.variation = engine.variation(s);
        st.chordName = uiPalette.chordName(s, st.variation);
        st.triggerNote = engine.slotNote(s);
        st.octaveShift = def.octaveShift;
        st.velocityPercent = def.velocityPercent;
        st.held = engine.isSlotHeld(s);
        st.current = s == current;
        st.learnMode = learnMode;
        st.armedForLearn = learnMode && armed == s;
        pads[static_cast<std::size_t>(s)]->setState(st);
    }

    // Preset name, marked when edited since it was loaded or saved.
    const auto presetText = jazz.presetName() + (jazz.isPresetModified() ? " *" : "");
    if (presetText != shownPresetText) {
        shownPresetText = presetText;
        presetBox.setText(presetText, juce::dontSendNotification);
    }

    // Repaint the trigger keyboard only when the key map changes.
    std::array<int, chordcore::kNumSlots + 1> mapping{};
    for (int s = 0; s < chordcore::kNumSlots; ++s) mapping[static_cast<std::size_t>(s)] = engine.slotNote(s);
    mapping.back() = engine.variationBaseNote();
    if (mapping != lastMapping) {
        lastMapping = mapping;
        triggerKeyboard.repaint();
    }
    info.setHint(mappingHint());
    updateRecording();
    updateSequence();
    updateModulations(current >= 0 && !uiPalette.isEmpty(current) ? current : -1);

    if (current < 0 || uiPalette.isEmpty(current)) {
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
    chordInfoLabel.setText(utf8(uiPalette.slotDef(current).label.data()) + "   |   Variation " + juce::String(v + 1) +
                               " of " + juce::String(chordcore::kVariationsPerChord) + "\n" + utf8(chord.style.data()),
                           juce::dontSendNotification);
}
