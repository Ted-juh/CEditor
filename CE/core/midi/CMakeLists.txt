# cm: the MIDI seam our programs share (INFOrmant, CONspire). MidiSystem is the interface;
# MidiSystem::libremidi() is the real one, cm/TestMidiSystem.h one of our own for tests.
#
# Included by a program with add_subdirectory; it brings libremidi with the options below
# (CE/thirdparty/libremidi/VENDORED.md says why each is set), unless the program already did.

cmake_minimum_required (VERSION 3.22)
project (cmMidi VERSION 0.1.0 LANGUAGES CXX)

if (NOT TARGET libremidi)
    set (BUILD_SHARED_LIBS OFF)
    set (LIBREMIDI_NO_BOOST ON CACHE BOOL "" FORCE)
    set (LIBREMIDI_NO_NETWORK ON CACHE BOOL "" FORCE)
    set (LIBREMIDI_NO_KEYBOARD ON CACHE BOOL "" FORCE)
    set (LIBREMIDI_NO_UDEV ON CACHE BOOL "" FORCE)
    set (LIBREMIDI_NO_PIPEWIRE ON CACHE BOOL "" FORCE)
    set (LIBREMIDI_NO_WINUWP ON CACHE BOOL "" FORCE)
    set (LIBREMIDI_NO_WINMIDI ON CACHE BOOL "" FORCE)
    set (LIBREMIDI_DOWNLOAD_CPPWINRT OFF CACHE BOOL "" FORCE)
    set (LIBREMIDI_EXAMPLES OFF CACHE BOOL "" FORCE)
    set (LIBREMIDI_TESTS OFF CACHE BOOL "" FORCE)
    if (NOT DEFINED LIBREMIDI_NO_JACK)
        set (LIBREMIDI_NO_JACK ON CACHE BOOL "" FORCE)
    endif()
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../../thirdparty/libremidi" libremidi EXCLUDE_FROM_ALL)
endif()

add_library (cm_midi STATIC src/MidiSystem.cpp)
target_include_directories (cm_midi PUBLIC include)
target_compile_features (cm_midi PUBLIC cxx_std_20)
target_link_libraries (cm_midi PUBLIC libremidi)
if (MSVC)
    target_compile_options (cm_midi PRIVATE /utf-8 /permissive- /W4 /EHsc)
endif()
