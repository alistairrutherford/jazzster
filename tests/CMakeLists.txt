add_executable(chordcore_tests
    TheoryTests.cpp
    PaletteTests.cpp
    EngineTests.cpp
    EngineM2Tests.cpp
    M3Tests.cpp
    M4Tests.cpp
    M5Tests.cpp
    M6Tests.cpp)

target_link_libraries(chordcore_tests PRIVATE chordcore Catch2::Catch2WithMain)

include(Catch)
catch_discover_tests(chordcore_tests)
