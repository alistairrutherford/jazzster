#include "InfoView.h"

#include "PluginEditor.h"

namespace {

struct Info {
    const char* key;
    const char* title;
    const char* text;
};

// One entry per control and display. Keep each to a line or two: what it does, and what its settings mean. UTF-8.
const Info table[] = {
    // ---- Top bar
    {"ui.preset", "Presets",
     "A palette of chords with its voicings, key and playing controls. * means it has changed since it was loaded or saved."},
    {"ui.save", "Save", "Saves the palette, voicings, key and playing controls as a preset of your own."},
    {"ui.settings", "Settings",
     "Where the chord keys start (C1, C2 or C3), resetting variations or the palette, and loading or exporting a voicing library."},
    {"ui.learn", "Learn keys", "On: click a pad, then press any key, and that chord moves to the key. Click again when done."},
    {ParamIDs::key, "Key", "The key the palette is in. Every pad, and the chord sequence, follows it."},

    // ---- Pads
    {"display.pad", "Chord pad",
     "Click to play. Click a dot for another voicing. Right-click to edit. Drag onto another pad to swap, or onto the "
     "chord sequence to add it."},

    // ---- Current chord and playing controls
    {"display.chord", "Current chord",
     "The chord you played last, the name of its voicing, and which of its 4 variations is chosen."},
    {"ui.prevVariation", "Previous variation", "Plays the current chord's previous voicing (re-voices it if held)."},
    {"ui.nextVariation", "Next variation", "Plays the current chord's next voicing (re-voices it if held)."},
    {ParamIDs::cascade, "Cascade", "Rolls each chord's notes in one after another, over up to 600 ms. Block: all together."},
    {ParamIDs::cascadeCurve, "Curve", "The roll's shape. Even: steady. Faster: it speeds up. Slower: it slows down."},
    {ParamIDs::humanize, "Humanize",
     "How much of each voicing's performed timing and velocity you hear. 0%: tight and even. 100%: as a pianist played it."},
    {ParamIDs::touch, "Touch", "How much how hard you play matters. 0%: every chord the same. 100%: fully touch-sensitive."},
    {ParamIDs::room, "Room", "Reverb on the built-in piano, from dry to a large room."},
    {ParamIDs::volume, "Volume", "The built-in piano's level (MIDI out is unaffected)."},
    {ParamIDs::cascadeDirection, "Direction", "Which way chords roll: Up (lowest first), Down, or Alternate, like a strum."},
    {ParamIDs::modWheel, "Mod wheel picks variation", "On: the mod wheel's 4 zones choose the voicing of the chord you play."},

    // ---- Key changes and recording
    {"display.keyChange", "Suggested key change", "A key the current chord leads to. Click to change to it."},
    {"ui.record", "Record",
     "Records what Jazzster plays, following the DAW's tempo and bars while it plays. Press again to stop."},
    {"display.take", "Take", "The last recording. Drag it into your DAW as a MIDI clip, or click to save or clear it."},

    // ---- Chord sequence
    {"ui.play", "Play",
     "Loops the chord sequence. While your DAW plays, it follows the song from bar 1; otherwise it starts from the first step."},
    {"ui.capture", "Capture", "On: every chord you play (pads or trigger keys) is added to the end of the sequence."},
    {"display.sequence", "Chord sequence",
     "Drop pads here to build a progression. Click a step to hear it, drag to move it, drag its right edge to change its "
     "length, right-click for more."},
    {"display.sequenceClip", "Sequence clip",
     "The sequence as quantised MIDI. Drag it into your DAW as a clip, or click to save or clear it."},

    // ---- Keyboards
    {"display.voicing", "Voicing", "The notes Jazzster is playing now."},
    {"display.triggerKeyboard", "Trigger keyboard",
     "Shaded keys play chords, blue keys pick the voicing, the rest play the piano. Click to play."},
};

const Info* find(const juce::String& key) {
    if (key.isEmpty()) return nullptr;
    for (const auto& i : table)
        if (key == i.key) return &i;
    return nullptr;
}

juce::Font font(float size, bool bold = false) {
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

}  // namespace

juce::String InfoView::titleFor(const juce::String& k) {
    const auto* i = find(k);
    return i != nullptr ? juce::String::fromUTF8(i->title) : juce::String();
}

juce::String InfoView::textFor(const juce::String& k) {
    const auto* i = find(k);
    return i != nullptr ? juce::String::fromUTF8(i->text) : juce::String();
}

bool InfoView::has(const juce::String& k) { return find(k) != nullptr; }

juce::StringArray InfoView::keys() {
    juce::StringArray out;
    for (const auto& i : table) out.add(i.key);
    return out;
}

void InfoView::setHint(const juce::String& newHint) {
    if (newHint == hint) return;
    hint = newHint;
    if (key.isEmpty()) showKey({});
}

void InfoView::showKey(const juce::String& newKey, const juce::String& liveText) {
    const auto* i = find(newKey);
    const auto newTitle = i != nullptr ? juce::String::fromUTF8(i->title) : juce::String();
    const auto newText = i == nullptr ? hint : liveText.isNotEmpty() ? liveText : juce::String::fromUTF8(i->text);
    key = i != nullptr ? newKey : juce::String();
    if (newTitle == title && newText == text) return;
    title = newTitle;
    text = newText;
    repaint();
}

void InfoView::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(Colours::panel);
    g.fillRoundedRectangle(r, 8.0f);
    r = r.reduced(14.0f, 8.0f);
    if (title.isNotEmpty()) {
        g.setColour(Colours::text);
        g.setFont(font(13.0f, true));
        g.drawText(title, r.removeFromTop(18.0f), juce::Justification::centredLeft);
    } else {
        r = r.withSizeKeepingCentre(r.getWidth(), 18.0f);  // the hint, on one line, centred
    }
    g.setColour(title.isEmpty() ? Colours::muted : Colours::text.withAlpha(0.85f));
    g.setFont(font(12.5f));
    g.drawFittedText(text, r.toNearestInt(), title.isEmpty() ? juce::Justification::centredLeft : juce::Justification::topLeft,
                     2, 1.0f);
}
