#pragma once

#include <cb/Result.h>
#include <cv/Value.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace conspire::practice
{
struct Note
{
    double beat = 0, duration = 0;
    int pitch = 60, velocity = 90, channel = 1, finger = 0;
    std::string spelling;
};

struct Track
{
    std::string id, name, hand;
    bool drums = false;
    std::vector<Note> notes;
};

struct Score
{
    struct Bar
    {
        double beat;
        std::string label;
        int countBeats = 0;         // zero for legacy callers supplying just bar markers
        double beatUnit = 1.0;      // quarter notes per written beat
    };
    std::string title;
    std::vector<Track> tracks;
    std::map<double, double> tempo {{ 0.0, 120.0 }};
    std::vector<Bar> bars;
    double end = 0;
    double lastBarEnd = 0;
    std::vector<int> silentMidiTracks;
    std::map<double, int> keySignatures;
    std::string pitchName (int pitch, double beat) const;
    cv::Value toVar() const;
};

// On failure the destination is left intact, including when a player opens a second file.
cb::Result readScore (const std::string& name, const std::vector<std::uint8_t>& bytes, Score& destination);
}
