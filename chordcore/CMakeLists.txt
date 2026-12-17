add_library(chordcore STATIC
    src/Theory.cpp
    src/Voicings.cpp
    src/Palette.cpp
    src/ChordEngine.cpp
    src/Modulation.cpp
    src/TakeRecorder.cpp
    src/Sequence.cpp)

target_include_directories(chordcore PUBLIC include)
target_compile_features(chordcore PUBLIC cxx_std_20)
set_target_properties(chordcore PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(chordcore PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()
