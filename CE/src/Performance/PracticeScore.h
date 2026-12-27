#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <map>
#include <vector>

namespace conspire::practice
{
struct Note
{
    double beat = 0, duration = 0;
    int pitch = 60, velocity = 90, channel = 1, finger = 0;
    juce::String spelling;
};

struct Track
{
    juce::String id, name, hand;
    bool drums = false;
    std::vector<Note> notes;
};

struct Score
{
    struct Bar
    {
        double beat;
        juce::String label;
        int countBeats = 0;         // zero for legacy callers supplying just bar markers
        double beatUnit = 1.0;      // quarter notes per written beat
    };
    juce::String title;
    std::vector<Track> tracks;
    std::map<double, double> tempo {{ 0.0, 120.0 }};
    std::vector<Bar> bars;
    double end = 0;
    double lastBarEnd = 0;
    std::vector<int> silentMidiTracks;
    std::map<double, int> keySignatures;
    juce::String pitchName (int pitch, double beat) const;
    juce::var toVar() const;
};

// On failure the destination is left intact, including when a player opens a second file.
juce::Result readScore (const juce::String& name, const juce::MemoryBlock& bytes, Score& destination);
}
