#pragma once

#include <cmath>
#include <utility>
#include <cb/Text.h>

#include <algorithm>
#include <string>
#include <vector>

// A small, dependency-free Scala/MIDI Tuning Standard core. The Performance owns one table
// and any number of parts can subscribe to it; compatible hardware and plug-ins therefore
// hear the exact same pitches rather than each carrying a private, drifting copy.

namespace conspire::perf
{

struct Microtuning
{
    bool enabled = false;
    std::string name { "12-tone equal temperament" };
    std::string sourceName;
    int rootMidiNote = 60;           // MIDI key carrying the implicit Scala 1/1
    int referenceMidiNote = 69;      // key whose frequency is stated below
    double referenceFrequency = 440.0;
    int mtsDeviceId = 0x7f;          // all-call by default
    int mtsProgram = 0;
    /** Implicit 1/1 at index 0, then every .scl entry. The last value is the repeating
        period and is not another degree inside that period. */
    std::vector<double> degreesCents;

    static Microtuning equalTemperament()
    {
        Microtuning tuning;
        tuning.degreesCents.push_back (0.0);
        for (int degree = 1; degree <= 12; ++degree)
            tuning.degreesCents.push_back ((double) degree * 100.0);
        return tuning;
    }

    bool hasUsableScale() const noexcept
    {
        return degreesCents.size() >= 2 && degreesCents.back() > 0.0;
    }
};

inline bool parsePositiveNumber (const std::string& text, double& value) noexcept
{
    const auto trimmed = txt::trim (text);
    if (trimmed.empty())
        return false;
    value = txt::doubleValue (trimmed);
    return std::isfinite (value) && value > 0.0;
}

/** Parses the exchange part of a Scala .scl file. Comments may occupy a line or trail a
    value; decimal tokens are cents, fractions are ratios, and a bare integer is ratio n/1,
    as the Scala format specifies. */
inline bool scalaTuningFromText (const std::string& text, const std::string& sourceName,
                                 Microtuning& out, std::string& error)
{
    std::vector<std::string> meaningful;
    for (auto line : txt::lines (text))
    {
        if (const auto comment = txt::indexOfChar (line, '!'); comment >= 0)
            line = txt::substring (line, 0, comment);
        line = txt::trim (line);
        if (! line.empty())
            meaningful.push_back (line);
    }

    if (meaningful.size() < 2)
    {
        error = "That Scala file has no description and degree count.";
        return false;
    }

    const auto countText = txt::trim (meaningful[1]);
    const auto degreeCount = txt::intValue (countText);
    if (degreeCount < 1 || degreeCount > 128
        || countText != std::to_string (degreeCount))
    {
        error = "The Scala degree count must be a whole number from 1 to 128.";
        return false;
    }
    if (meaningful.size() < (std::size_t) degreeCount + 2)
    {
        error = "The Scala file ends before all of its declared degrees are present.";
        return false;
    }

    auto parsed = Microtuning::equalTemperament();
    parsed.name = txt::substring (meaningful[0], 0, 80);
    parsed.sourceName = txt::substring (sourceName, 0, 260);
    parsed.degreesCents.clear();
    parsed.degreesCents.push_back (0.0);

    auto previous = 0.0;
    for (int i = 0; i < degreeCount; ++i)
    {
        auto token = meaningful[(std::size_t) i + 2];
        token.erase (std::remove_if (token.begin(), token.end(), [] (char c) { return c == ' ' || c == '\t'; }), token.end());
        double cents = 0.0;
        if (txt::containsChar (token, '/'))
        {
            const auto slash = txt::indexOfChar (token, '/');
            double numerator = 0.0, denominator = 0.0;
            if (! parsePositiveNumber (txt::substring (token, 0, slash), numerator)
                || ! parsePositiveNumber (txt::substring (token, slash + 1), denominator))
            {
                error = "Scala degree " + std::to_string (i + 1) + " has an invalid ratio.";
                return false;
            }
            cents = 1200.0 * std::log2 (numerator / denominator);
        }
        else if (txt::containsChar (token, '.'))
        {
            if (! parsePositiveNumber (token, cents))
            {
                error = "Scala degree " + std::to_string (i + 1) + " is not a positive cents value.";
                return false;
            }
        }
        else
        {
            double ratio = 0.0;
            if (! parsePositiveNumber (token, ratio))
            {
                error = "Scala degree " + std::to_string (i + 1) + " is not a positive ratio.";
                return false;
            }
            cents = 1200.0 * std::log2 (ratio);
        }

        if (! std::isfinite (cents) || cents <= previous || cents > 19200.0)
        {
            error = "Scala degrees must rise strictly and remain within sixteen octaves.";
            return false;
        }
        parsed.degreesCents.push_back (cents);
        previous = cents;
    }

    parsed.enabled = true;
    out = std::move (parsed);
    error.clear();
    return true;
}

inline double scaleCentsFromRoot (const Microtuning& tuning, int midiNote) noexcept
{
    if (! tuning.hasUsableScale())
        return (double) (midiNote - tuning.rootMidiNote) * 100.0;

    const auto degreeCount = (int) tuning.degreesCents.size() - 1;
    auto relative = midiNote - tuning.rootMidiNote;
    auto period = relative / degreeCount;
    auto degree = relative % degreeCount;
    if (degree < 0)
    {
        degree += degreeCount;
        --period;
    }
    return (double) period * tuning.degreesCents.back()
         + tuning.degreesCents[(std::size_t) degree];
}

/** Absolute MTS pitch in semitones, where 69.0 is A4=440 Hz in equal temperament. */
inline double tunedMidiPitch (const Microtuning& tuning, int midiNote) noexcept
{
    const auto referenceOffset = 12.0 * std::log2 (
        std::clamp (tuning.referenceFrequency, 1.0, 40000.0) / 440.0);
    const auto centsFromReference = scaleCentsFromRoot (tuning, midiNote)
                                  - scaleCentsFromRoot (tuning, tuning.referenceMidiNote);
    return (double) tuning.referenceMidiNote + referenceOffset + centsFromReference / 100.0;
}

} // namespace conspire::perf
