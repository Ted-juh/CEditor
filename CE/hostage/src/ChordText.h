// A chord's name from its notes in plain ASCII ("F#m7", "F/C"), for the keyboard's screen.
// The page's names come from utils/chordNames.js; the two know the same chords.

#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace conspire::host
{

inline std::string chordText (std::vector<int> notes)
{
    if (notes.empty()) return {};
    static constexpr const char* names[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    // Each kind as the semitones above its root, bit 0 the root. Simplest first.
    static constexpr std::array<std::pair<int, const char*>, 21> kinds { {
        { 0x091, "" }, { 0x089, "m" }, { 0x081, "5" }, { 0x491, "7" }, { 0x891, "maj7" }, { 0x489, "m7" },
        { 0x085, "sus2" }, { 0x0A1, "sus4" }, { 0x291, "6" }, { 0x289, "m6" }, { 0x095, "add9" }, { 0x08D, "madd9" },
        { 0x495, "9" }, { 0x895, "maj9" }, { 0x48D, "m9" }, { 0x049, "dim" }, { 0x111, "aug" }, { 0x449, "m7b5" },
        { 0x249, "dim7" }, { 0x4A1, "7sus4" }, { 0x889, "m(maj7)" } } };

    std::sort (notes.begin(), notes.end());
    const auto pc = [] (int note) { return ((note % 12) + 12) % 12; };
    const auto bass = pc (notes.front());
    int classes = 0;
    for (const auto note : notes) classes |= 1 << pc (note);
    if (classes == 1 << bass) return names[bass];
    // The bass first: a chord is named from its lowest note when that works.
    for (int step = 0; step < 12; ++step)
    {
        const auto root = (bass + step) % 12;
        if ((classes & (1 << root)) == 0) continue;
        const auto above = ((classes >> root) | (classes << (12 - root))) & 0xFFF;
        for (const auto& [shape, suffix] : kinds)
            if (shape == above)
                return std::string (names[root]) + suffix + (root == bass ? std::string() : std::string ("/") + names[bass]);
    }
    std::string all;
    for (int step = 0; step < 12; ++step)
        if (const auto note = (bass + step) % 12; (classes & (1 << note)) != 0)
            all += (all.empty() ? "" : " ") + std::string (names[note]);
    return all;
}

} // namespace conspire::host
