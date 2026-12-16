#include "Presets.h"

#include "LibraryIO.h"

namespace presets {

namespace {

using chordcore::Quality;

constexpr const char* kExtension = ".jazzster";

/** Sets which library voicing each variation of every slot of `quality` uses. */
void preferVoicings(chordcore::PaletteLayout& layout, Quality quality, std::array<int, 4> order) {
    for (auto& s : layout.slots)
        if (!s.empty && s.quality == quality) s.voicingIndex = order;
}

Preset makeStandard() {
    Preset p;
    p.name = "Standard";
    p.factory = true;
    return p;
}

/** Ballad piano: rootless voicings up high first, a slow-ish roll that relaxes at the end. */
Preset makeEvansBallad() {
    Preset p;
    p.name = "Evans Ballad";
    p.factory = true;
    p.key = 5;  // F
    for (auto& s : p.layout.slots) s.voicingIndex = {2, 0, 1, 3};
    p.cascadeMs = 70.0f;
    p.cascadeCurve = 0.3f;
    p.humanize = 1.0f;
    p.touch = 0.9f;
    return p;
}

/** Neo-soul: the colour chords on the top row, clustered voicings first, quick alternating strum. */
Preset makeNeoSoul() {
    Preset p;
    p.name = "Neo-Soul";
    p.factory = true;
    p.key = 3;  // Eb
    const auto standard = chordcore::PaletteLayout::standard();
    for (int i = 0; i < 7; ++i) {
        p.layout.slots[static_cast<std::size_t>(i)] = standard.slots[static_cast<std::size_t>(i + 11)];
        p.layout.slots[static_cast<std::size_t>(i + 11)] = standard.slots[static_cast<std::size_t>(i)];
    }
    for (auto& s : p.layout.slots) s.voicingIndex = {1, 0, 3, 2};
    p.cascadeMs = 30.0f;
    p.cascadeCurve = -0.2f;
    p.cascadeDirection = 2;
    p.touch = 0.7f;
    return p;
}

/** Modal: stacked-fourth voicings first wherever the library has them, played as tight blocks. */
Preset makeModalQuartal() {
    Preset p;
    p.name = "Modal Quartal";
    p.factory = true;
    p.key = 2;  // D
    p.layout.slots[0] = chordcore::makeSlot({0, 0}, Quality::SixNine);
    p.layout.slots[4] = chordcore::makeSlot({4, 0}, Quality::Sus);
    preferVoicings(p.layout, Quality::Min7, {3, 0, 1, 2});     // So What first
    preferVoicings(p.layout, Quality::SixNine, {3, 0, 1, 2});  // fourths stack
    preferVoicings(p.layout, Quality::Sus, {3, 0, 1, 2});      // fourths
    preferVoicings(p.layout, Quality::Min11, {2, 0, 1, 3});    // fourths in the left hand
    p.humanize = 0.8f;
    return p;
}

juce::String safeFileName(const juce::String& name) {
    auto s = juce::File::createLegalFileName(name.trim());
    return s.isEmpty() ? juce::String("Untitled") : s;
}

}  // namespace

juce::var toVar(const Preset& p) {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("format", "jazzster-preset");
    obj->setProperty("version", 1);
    obj->setProperty("name", p.name);
    obj->setProperty("key", p.key);
    obj->setProperty("cascadeMs", p.cascadeMs);
    obj->setProperty("cascadeCurve", p.cascadeCurve);
    obj->setProperty("cascadeDirection", p.cascadeDirection);
    obj->setProperty("humanize", p.humanize);
    obj->setProperty("touch", p.touch);
    juce::Array<juce::var> variations;
    for (int v : p.variations) variations.add(v);
    obj->setProperty("variations", variations);
    obj->setProperty("slots", jazzio::layoutToVar(p.layout));
    return juce::var(obj);
}

juce::String toJson(const Preset& preset) {
    return juce::JSON::toString(toVar(preset), juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::multiLine));
}

bool fromJson(const juce::String& json, Preset& out, juce::String& error) {
    juce::var v;
    if (const auto result = juce::JSON::parse(json, v); result.failed()) {
        error = "Not valid JSON: " + result.getErrorMessage();
        return false;
    }
    if (v["format"].toString() != "jazzster-preset") {
        error = "Not a Jazzster preset";
        return false;
    }

    Preset p;
    p.name = v["name"].toString().isNotEmpty() ? v["name"].toString() : juce::String("Untitled");
    p.key = juce::jlimit(0, 11, static_cast<int>(v.getProperty("key", 0)));
    p.cascadeMs = juce::jlimit(0.0f, 600.0f, static_cast<float>(v.getProperty("cascadeMs", 0.0)));
    p.cascadeCurve = juce::jlimit(-1.0f, 1.0f, static_cast<float>(v.getProperty("cascadeCurve", 0.0)));
    p.cascadeDirection = juce::jlimit(0, 2, static_cast<int>(v.getProperty("cascadeDirection", 0)));
    p.humanize = juce::jlimit(0.0f, 1.0f, static_cast<float>(v.getProperty("humanize", 1.0)));
    p.touch = juce::jlimit(0.0f, 1.0f, static_cast<float>(v.getProperty("touch", 0.8)));
    if (const auto* variations = v["variations"].getArray())
        for (int i = 0; i < juce::jmin(chordcore::kNumSlots, variations->size()); ++i)
            p.variations[static_cast<std::size_t>(i)] =
                juce::jlimit(0, chordcore::kVariationsPerChord - 1, static_cast<int>((*variations)[i]));
    if (v.hasProperty("slots") && !jazzio::layoutFromVar(v["slots"], p.layout)) {
        error = "The preset's chord layout could not be read";
        return false;
    }
    out = p;
    return true;
}

const std::vector<Preset>& factory() {
    static const std::vector<Preset> list{makeStandard(), makeEvansBallad(), makeNeoSoul(), makeModalQuartal()};
    return list;
}

juce::File userFolder() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Application Support/Jazzster/Presets");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Jazzster/Presets");
#endif
}

std::vector<Preset> loadUser(const juce::File& folder) {
    std::vector<Preset> list;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + kExtension)) {
        Preset p;
        juce::String error;
        if (fromJson(file.loadFileAsString(), p, error)) list.push_back(p);
    }
    std::sort(list.begin(), list.end(),
              [](const Preset& a, const Preset& b) { return a.name.compareNatural(b.name) < 0; });
    return list;
}

bool saveUser(const Preset& preset, juce::String& error, const juce::File& folder) {
    if (!folder.createDirectory()) {
        error = "Could not create " + folder.getFullPathName();
        return false;
    }
    Preset copy = preset;
    copy.factory = false;
    const auto file = folder.getChildFile(safeFileName(preset.name) + kExtension);
    if (!file.replaceWithText(toJson(copy))) {
        error = "Could not write " + file.getFullPathName();
        return false;
    }
    return true;
}

}  // namespace presets
