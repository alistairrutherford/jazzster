#include <catch2/catch_test_macros.hpp>

#include "chordcore/Palette.h"

#include <cmath>
#include <set>

using namespace chordcore;

TEST_CASE("Every voicing is well formed") {
    for (int q = 0; q < numQualities; ++q) {
        const auto& set = VoicingLibrary::builtIn().family(static_cast<Quality>(q));
        REQUIRE(set.size() == kVariationsPerChord);
        for (const auto& v : set) {
            INFO("quality " << q << " voicing " << v.style.data());
            REQUIRE(v.numNotes >= 4);
            REQUIRE(v.numNotes <= kMaxVoicingNotes);
            CHECK(v.notes[0].interval == 0);  // root in the bass
            std::set<int> unique;
            for (int i = 0; i < v.numNotes; ++i) {
                if (i > 0) CHECK(v.notes[i].interval > v.notes[i - 1].interval);
                CHECK(v.notes[i].velocity >= 1);
                CHECK(v.notes[i].velocity <= 127);
                CHECK(v.notes[i].onsetMs >= 0);
                CHECK(v.notes[i].onsetMs < 30);
                unique.insert(v.notes[i].interval);
            }
            CHECK(static_cast<int>(unique.size()) == v.numNotes);
        }
    }
}

TEST_CASE("Voicings contain the defining tones of their family") {
    auto hasPc = [](const Voicing& v, int pc) {
        for (int i = 0; i < v.numNotes; ++i)
            if (v.notes[i].interval % 12 == pc) return true;
        return false;
    };
    for (const auto& v : VoicingLibrary::builtIn().family(Quality::Maj7)) CHECK(hasPc(v, 11));
    for (const auto& v : VoicingLibrary::builtIn().family(Quality::Min7)) {
        CHECK(hasPc(v, 3));
        CHECK(hasPc(v, 10));
    }
    for (const auto& v : VoicingLibrary::builtIn().family(Quality::Dom13)) {
        CHECK(hasPc(v, 4));
        CHECK(hasPc(v, 10));
        CHECK(hasPc(v, 9));
    }
    for (const auto& v : VoicingLibrary::builtIn().family(Quality::Dom7b9)) CHECK(hasPc(v, 1));
    for (const auto& v : VoicingLibrary::builtIn().family(Quality::Min7b5)) CHECK(hasPc(v, 6));
    for (const auto& v : VoicingLibrary::builtIn().family(Quality::Sus)) CHECK_FALSE(hasPc(v, 4));  // no major 3rd in a sus chord
}

TEST_CASE("Palette resolves every slot in every key to a playable register") {
    for (int k = 0; k < Key::numKeys; ++k) {
        Palette palette(k);
        for (int s = 0; s < kNumSlots; ++s) {
            const int rootPc = palette.slot(s).root.pitchClass();
            for (int v = 0; v < kVariationsPerChord; ++v) {
                const auto& chord = palette.chord(s, v);
                INFO("key " << k << " slot " << s << " variation " << v);
                REQUIRE(chord.numNotes > 0);
                CHECK(chord.notes[0].pitch % 12 == rootPc);
                CHECK(chord.notes[0].pitch >= 28);
                CHECK(chord.notes[chord.numNotes - 1].pitch <= 96);

                double mean = 0;
                for (int i = 0; i < chord.numNotes; ++i) mean += chord.notes[i].pitch;
                mean /= chord.numNotes;
                CHECK(std::abs(mean - 60.0) <= 6.0);  // all chords share one register
            }
        }
    }
}

TEST_CASE("Palette names chords in the key") {
    Palette palette(8);  // Ab major
    CHECK(palette.key().name() == "Ab Major");
    CHECK(palette.chordName(0, 3) == "Ab Major 7");
    CHECK(palette.chordName(1, 0) == "Bb Minor 9");
    CHECK(palette.chordName(4, 0) == "Eb13");
    CHECK(palette.chordName(9, 0) == "Gb9");  // bVII
    CHECK(palette.slotDef(9).group == SlotGroup::Borrowed);

    palette.setKey(0);
    CHECK(palette.chordName(21, 0) == "Db9");  // tritone sub of G
    CHECK(palette.chordName(19, 0) == "E7 alt");
}

TEST_CASE("Total library size matches the target") {
    CHECK(Key::numKeys * kNumSlots * kVariationsPerChord == 1056);
}
