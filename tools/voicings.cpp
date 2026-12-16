// jazzster_voicings: build and check voicing libraries.
//
//   jazzster_voicings template <takes.txt>
//       Writes a take sheet to fill in before a recording session.
//   jazzster_voicings export-builtin <library.json>
//       Writes the built-in voicings as a library file, to edit by hand or use as a base.
//   jazzster_voicings import <recording.mid> <takes.txt> <library.json> [--base <library.json>] [--append] [--name <name>]
//       Turns a recording into voicings. By default the recorded families replace the base library's
//       voicings for those families; --append adds them after instead.
//   jazzster_voicings check <library.json | builtin>
//       Reports each family and flags voicings that jump far from the rest of the palette.

#include "LibraryIO.h"
#include "VoicingImport.h"

#include <chordcore/Palette.h>

#include <algorithm>
#include <iostream>

namespace {

int fail(const juce::String& message) {
    std::cerr << "error: " << message << "\n";
    return 1;
}

juce::File argFile(const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile(path); }

bool loadLibrary(const juce::String& path, chordcore::VoicingLibrary& out, juce::String& error) {
    if (path == "builtin") {
        out = chordcore::VoicingLibrary::builtIn();
        return true;
    }
    const auto file = argFile(path);
    if (!file.existsAsFile()) {
        error = "no such file: " + file.getFullPathName();
        return false;
    }
    return jazzio::libraryFromJson(file.loadFileAsString(), out, error);
}

int writeTemplate(const juce::StringArray& args) {
    if (args.size() < 1) return fail("usage: template <takes.txt>");
    const auto file = argFile(args[0]);
    if (!file.replaceWithText(jazzimport::takeSheetTemplate())) return fail("could not write " + file.getFullPathName());
    std::cout << "Wrote " << file.getFullPathName() << "\n";
    return 0;
}

int exportBuiltIn(const juce::StringArray& args) {
    if (args.size() < 1) return fail("usage: export-builtin <library.json>");
    const auto file = argFile(args[0]);
    if (!file.replaceWithText(jazzio::libraryToJson(chordcore::VoicingLibrary::builtIn())))
        return fail("could not write " + file.getFullPathName());
    std::cout << "Wrote " << chordcore::VoicingLibrary::builtIn().totalVoicings() << " voicings to "
              << file.getFullPathName() << "\n";
    return 0;
}

int importRecording(const juce::StringArray& allArgs) {
    juce::StringArray args;
    juce::String basePath = "builtin", name = "Recorded";
    bool append = false;
    for (int i = 0; i < allArgs.size(); ++i) {
        if (allArgs[i] == "--append") append = true;
        else if (allArgs[i] == "--base" && i + 1 < allArgs.size()) basePath = allArgs[++i];
        else if (allArgs[i] == "--name" && i + 1 < allArgs.size()) name = allArgs[++i];
        else args.add(allArgs[i]);
    }
    if (args.size() < 3) return fail("usage: import <recording.mid> <takes.txt> <library.json> [--base <library.json>] [--append] [--name <name>]");

    juce::String error;
    std::vector<jazzimport::Take> takes;
    if (!jazzimport::parseTakeSheet(argFile(args[1]).loadFileAsString(), takes, error)) return fail(error);

    juce::MidiFile midi;
    juce::FileInputStream in(argFile(args[0]));
    if (!in.openedOk() || !midi.readFrom(in)) return fail("could not read MIDI file " + args[0]);

    chordcore::VoicingLibrary library;
    if (!loadLibrary(basePath, library, error)) return fail(error);
    library.name = name.toStdString();

    juce::String report;
    if (!jazzimport::importRecording(midi, takes, library, !append, report, error)) return fail(error);
    std::cout << report;

    const auto out = argFile(args[2]);
    if (!out.replaceWithText(jazzio::libraryToJson(library))) return fail("could not write " + out.getFullPathName());
    std::cout << "Imported " << takes.size() << " voicings. Library \"" << name << "\" (" << library.totalVoicings()
              << " voicings) written to " << out.getFullPathName() << "\n";
    return 0;
}

int check(const juce::StringArray& args) {
    if (args.size() < 1) return fail("usage: check <library.json | builtin>");
    chordcore::VoicingLibrary library;
    juce::String error;
    if (!loadLibrary(args[0], library, error)) return fail(error);

    std::cout << "Library \"" << library.name << "\": " << library.totalVoicings() << " voicings\n\n";
    for (int q = 0; q < chordcore::numQualities; ++q) {
        const auto quality = static_cast<chordcore::Quality>(q);
        std::cout << "  " << juce::String(chordcore::qualityKey(quality)).paddedRight(' ', 8) << library.family(quality).size()
                  << " voicings\n";
    }

    // How far each voicing sits from the rest of the standard palette (variation 1 of every other pad), in C.
    const chordcore::Palette palette(chordcore::PaletteLayout::standard(), library, 0);
    struct Row {
        double distance;
        juce::String text;
    };
    std::vector<Row> rows;
    double total = 0.0;
    for (int q = 0; q < chordcore::numQualities; ++q) {
        const auto quality = static_cast<chordcore::Quality>(q);
        const auto& family = library.family(quality);
        for (std::size_t i = 0; i < family.size(); ++i) {
            const auto placed = chordcore::placeVoicing(0, family[i]);
            double sum = 0.0;
            for (int s = 0; s < chordcore::kNumSlots; ++s) sum += chordcore::voiceLeadingDistance(placed, palette.chord(s, 0));
            const double mean = sum / chordcore::kNumSlots;
            total += mean;
            rows.push_back({mean, juce::String(chordcore::qualityKey(quality)) + " #" + juce::String(static_cast<int>(i + 1)) +
                                      "  " + juce::String::fromUTF8(family[i].name.data()) + " (" +
                                      juce::String::fromUTF8(family[i].style.data()) + ")"});
        }
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.distance > b.distance; });

    const double average = total / static_cast<double>(rows.size());
    std::cout << "\nVoice leading: average " << juce::String(average, 2) << " semitones per note to the other pads.\n";
    std::cout << "Furthest voicings (consider re-recording these in a different register):\n";
    for (std::size_t i = 0; i < std::min<std::size_t>(8, rows.size()); ++i)
        std::cout << "  " << juce::String(rows[i].distance, 2) << "  " << rows[i].text << (rows[i].distance > 3.5 ? "   <- far" : "")
                  << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add(juce::String::fromUTF8(argv[i]));
    if (args.isEmpty()) {
        std::cout << "jazzster_voicings: template | export-builtin | import | check  (see tools/voicings.cpp)\n";
        return 1;
    }
    const auto command = args[0];
    args.remove(0);
    if (command == "template") return writeTemplate(args);
    if (command == "export-builtin") return exportBuiltIn(args);
    if (command == "import") return importRecording(args);
    if (command == "check") return check(args);
    return fail("unknown command " + command);
}
