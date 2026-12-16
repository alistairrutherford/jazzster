#include "LibraryIO.h"

namespace jazzio {

namespace {

using chordcore::kNumSlots;
using chordcore::kVariationsPerChord;

const char* groupKey(chordcore::SlotGroup g) {
    switch (g) {
        case chordcore::SlotGroup::Diatonic: return "diatonic";
        case chordcore::SlotGroup::Borrowed: return "borrowed";
        case chordcore::SlotGroup::Colour: return "colour";
        case chordcore::SlotGroup::Secondary: return "secondary";
    }
    return "colour";
}

chordcore::SlotGroup groupFromKey(const juce::String& key, chordcore::SlotGroup fallback) {
    if (key == "diatonic") return chordcore::SlotGroup::Diatonic;
    if (key == "borrowed") return chordcore::SlotGroup::Borrowed;
    if (key == "colour") return chordcore::SlotGroup::Colour;
    if (key == "secondary") return chordcore::SlotGroup::Secondary;
    return fallback;
}

juce::var voicingToVar(const chordcore::Voicing& v) {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("name", juce::String::fromUTF8(v.name.data()));
    obj->setProperty("style", juce::String::fromUTF8(v.style.data()));
    juce::Array<juce::var> notes;
    for (int i = 0; i < v.numNotes; ++i) {
        const auto& n = v.notes[static_cast<std::size_t>(i)];
        notes.add(juce::Array<juce::var>{n.interval, n.velocity, n.onsetMs});
    }
    obj->setProperty("notes", notes);
    return juce::var(obj);
}

bool voicingFromVar(const juce::var& v, chordcore::Voicing& out) {
    const auto* notes = v["notes"].getArray();
    if (notes == nullptr || notes->isEmpty()) return false;
    out = chordcore::Voicing{};
    chordcore::copyText(out.name, v["name"].toString().toStdString());
    chordcore::copyText(out.style, v["style"].toString().toStdString());
    for (const auto& n : *notes) {
        const auto* fields = n.getArray();
        if (fields == nullptr || fields->isEmpty() || out.numNotes == chordcore::kMaxVoicingNotes) continue;
        chordcore::VoicingNote note;
        note.interval = static_cast<int>((*fields)[0]);
        note.velocity = fields->size() > 1 ? static_cast<int>((*fields)[1]) : 80;
        note.onsetMs = fields->size() > 2 ? static_cast<int>((*fields)[2]) : 0;
        out.notes[static_cast<std::size_t>(out.numNotes++)] = note;
    }
    return out.numNotes > 0;
}

}  // namespace

juce::var libraryToVar(const chordcore::VoicingLibrary& library) {
    auto* families = new juce::DynamicObject();
    for (int q = 0; q < chordcore::numQualities; ++q) {
        const auto quality = static_cast<chordcore::Quality>(q);
        juce::Array<juce::var> list;
        for (const auto& v : library.family(quality)) list.add(voicingToVar(v));
        families->setProperty(chordcore::qualityKey(quality), list);
    }
    auto* root = new juce::DynamicObject();
    root->setProperty("format", "jazzster-voicings");
    root->setProperty("version", 1);
    root->setProperty("name", juce::String::fromUTF8(library.name.c_str()));
    root->setProperty("families", juce::var(families));
    return juce::var(root);
}

juce::String libraryToJson(const chordcore::VoicingLibrary& library) {
    return juce::JSON::toString(libraryToVar(library), juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::multiLine));
}

bool libraryFromJson(const juce::String& json, chordcore::VoicingLibrary& out, juce::String& error) {
    juce::var root;
    const auto result = juce::JSON::parse(json, root);
    if (result.failed()) {
        error = "Not valid JSON: " + result.getErrorMessage();
        return false;
    }
    if (root["format"].toString() != "jazzster-voicings") {
        error = "Not a Jazzster voicing library (missing \"format\": \"jazzster-voicings\")";
        return false;
    }
    const auto* families = root["families"].getDynamicObject();
    if (families == nullptr) {
        error = "The library has no \"families\" section";
        return false;
    }

    chordcore::VoicingLibrary lib;
    lib.name = root["name"].toString().isNotEmpty() ? root["name"].toString().toStdString() : "Custom";
    int loaded = 0;
    for (const auto& prop : families->getProperties()) {
        chordcore::Quality quality{};
        if (!chordcore::qualityFromKey(prop.name.toString().toStdString(), quality)) continue;  // unknown family
        if (const auto* list = prop.value.getArray())
            for (const auto& item : *list) {
                chordcore::Voicing v;
                if (voicingFromVar(item, v)) {
                    lib.add(quality, v);
                    ++loaded;
                }
            }
    }
    if (loaded == 0) {
        error = "The library contains no usable voicings";
        return false;
    }
    lib.fillMissingFromBuiltIn();
    out = std::move(lib);
    return true;
}

juce::var slotToVar(const chordcore::SlotDef& slot) {
    auto* obj = new juce::DynamicObject();
    if (slot.empty) {
        obj->setProperty("empty", true);
        return juce::var(obj);
    }
    obj->setProperty("label", juce::String::fromUTF8(slot.label.data()));
    obj->setProperty("step", slot.degree.step);
    obj->setProperty("alteration", slot.degree.alteration);
    obj->setProperty("quality", chordcore::qualityKey(slot.quality));
    obj->setProperty("group", groupKey(slot.group));
    juce::Array<juce::var> voicings;
    for (int i : slot.voicingIndex) voicings.add(i);
    obj->setProperty("voicings", voicings);
    obj->setProperty("octave", slot.octaveShift);
    obj->setProperty("velocityPercent", slot.velocityPercent);
    return juce::var(obj);
}

bool slotFromVar(const juce::var& v, chordcore::SlotDef& out) {
    if (!v.isObject()) return false;
    if (static_cast<bool>(v.getProperty("empty", false))) {
        out = chordcore::SlotDef{};
        out.empty = true;
        return true;
    }
    chordcore::Quality quality{};
    if (!chordcore::qualityFromKey(v["quality"].toString().toStdString(), quality)) return false;

    chordcore::SlotDef s = chordcore::makeSlot(
        {juce::jlimit(0, 6, static_cast<int>(v["step"])), juce::jlimit(-1, 1, static_cast<int>(v["alteration"]))}, quality);
    if (v["label"].toString().isNotEmpty()) chordcore::copyText(s.label, v["label"].toString().toStdString());
    s.group = groupFromKey(v["group"].toString(), s.group);
    if (const auto* voicings = v["voicings"].getArray())
        for (int i = 0; i < juce::jmin(kVariationsPerChord, voicings->size()); ++i)
            s.voicingIndex[static_cast<std::size_t>(i)] = juce::jmax(0, static_cast<int>((*voicings)[i]));
    s.octaveShift = juce::jlimit(-1, 1, static_cast<int>(v.getProperty("octave", 0)));
    s.velocityPercent = juce::jlimit(50, 150, static_cast<int>(v.getProperty("velocityPercent", 100)));
    out = s;
    return true;
}

juce::var layoutToVar(const chordcore::PaletteLayout& layout) {
    juce::Array<juce::var> slots;
    for (const auto& s : layout.slots) slots.add(slotToVar(s));
    return slots;
}

bool layoutFromVar(const juce::var& v, chordcore::PaletteLayout& out) {
    const auto* slots = v.getArray();
    if (slots == nullptr) return false;
    chordcore::PaletteLayout layout = chordcore::PaletteLayout::standard();
    for (int i = 0; i < juce::jmin(kNumSlots, slots->size()); ++i) {
        chordcore::SlotDef s;
        if (slotFromVar((*slots)[i], s)) layout.slots[static_cast<std::size_t>(i)] = s;
    }
    out = layout;
    return true;
}

}  // namespace jazzio
