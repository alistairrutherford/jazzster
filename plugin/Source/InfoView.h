#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/**
 * The help footer: a strip along the bottom of the editor that says what the thing under the mouse does, in a bold
 * title and a line or two of text (as in the other Alistair Rutherford plugins). With nothing pointed at, it shows a
 * hint. It replaces tooltips.
 *
 * Every description is in one table (InfoView.cpp), keyed by what is pointed at: a parameter's ID for its control,
 * "ui.…" for the other buttons and menus, "display.…" for the pads, keyboards, lane and clips. Components carry their
 * key as their component ID; the editor finds the innermost one under the mouse that has an entry.
 */
class InfoView : public juce::Component {
public:
    static constexpr int kStripHeight = 54;

    /** The entry for a key (empty if there is none). */
    static juce::String titleFor(const juce::String& key);
    static juce::String textFor(const juce::String& key);
    static bool has(const juce::String& key);
    /** Every key in the table (for checks). */
    static juce::StringArray keys();

    /** What to show with nothing pointed at. */
    void setHint(const juce::String& newHint);

    /**
     * Shows the key's entry, with `live` in place of its text if given (what the thing says about itself now, e.g. a
     * pad's chord), or the hint for an empty or unknown key.
     */
    void showKey(const juce::String& key, const juce::String& live = {});
    const juce::String& shownKey() const noexcept { return key; }
    const juce::String& shownTitle() const noexcept { return title; }
    const juce::String& shownText() const noexcept { return text; }

    void paint(juce::Graphics&) override;

private:
    juce::String key, title, text, hint, live;
};
