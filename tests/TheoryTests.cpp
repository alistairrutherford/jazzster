#include <catch2/catch_test_macros.hpp>

#include "chordcore/Theory.h"

using namespace chordcore;

TEST_CASE("Key tonics use conventional spellings") {
    CHECK(Key::nameForIndex(0) == "C Major");
    CHECK(Key::nameForIndex(1) == "Db Major");
    CHECK(Key::nameForIndex(6) == "F# Major");
    CHECK(Key::nameForIndex(8) == "Ab Major");
    CHECK(Key::nameForIndex(10) == "Bb Major");
    CHECK(Key::nameForIndex(-1) == "B Major");
    CHECK(Key::nameForIndex(13) == "Db Major");
}

TEST_CASE("Diatonic degrees are spelled with one letter per step") {
    const Key ab = Key::fromIndex(8);
    const char* expected[] = {"Ab", "Bb", "C", "Db", "Eb", "F", "G"};
    for (int step = 0; step < 7; ++step) CHECK(spellDegree(ab, {step, 0}).name() == expected[step]);

    const Key fs = Key::fromIndex(6);
    const char* expectedFs[] = {"F#", "G#", "A#", "B", "C#", "D#", "E#"};
    for (int step = 0; step < 7; ++step) CHECK(spellDegree(fs, {step, 0}).name() == expectedFs[step]);
}

TEST_CASE("Borrowed and chromatic degrees are spelled correctly") {
    const Key c = Key::fromIndex(0);
    CHECK(spellDegree(c, {2, -1}).name() == "Eb");  // bIII
    CHECK(spellDegree(c, {5, -1}).name() == "Ab");  // bVI
    CHECK(spellDegree(c, {6, -1}).name() == "Bb");  // bVII
    CHECK(spellDegree(c, {1, -1}).name() == "Db");  // bII

    const Key ab = Key::fromIndex(8);
    CHECK(spellDegree(ab, {6, -1}).name() == "Gb");  // not F#
    CHECK(spellDegree(ab, {2, -1}).name() == "Cb");  // bIII of Ab

    const Key fs = Key::fromIndex(6);
    CHECK(spellDegree(fs, {6, -1}).name() == "E");
}

TEST_CASE("Spelled notes give the right pitch class") {
    for (int k = 0; k < Key::numKeys; ++k) {
        const Key key = Key::fromIndex(k);
        CHECK(key.tonic.pitchClass() == k);
        const int scale[] = {0, 2, 4, 5, 7, 9, 11};
        for (int step = 0; step < 7; ++step) {
            CHECK(spellDegree(key, {step, 0}).pitchClass() == (k + scale[step]) % 12);
            CHECK(spellDegree(key, {step, -1}).pitchClass() == (k + scale[step] + 11) % 12);
        }
    }
}

TEST_CASE("Chord names attach numeric suffixes and space out words") {
    const SpelledNote ab{5, -1};
    const SpelledNote g{4, 0};
    CHECK(chordName(ab, "Major 9") == "Ab Major 9");
    CHECK(chordName(g, "13") == "G13");
    CHECK(chordName(g, "7 alt") == "G7 alt");
    CHECK(chordName(g, "") == "G");
}
