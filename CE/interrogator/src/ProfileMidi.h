#pragma once

#include <cm/MidiSystem.h>

namespace interrogator
{
// The profile service also handles files and the simulated synth. Keep it
// available even when the OS cannot open its MIDI driver.
inline std::unique_ptr<cm::MidiSystem> profileMidi (const cm::MidiSystem::Factory& open, std::string& problem)
{
    auto midi = open (cm::MidiSystem::defaultApi(), "Interrogator", {}, problem);
    if (! midi)
    {
        if (problem.empty()) problem = "MIDI unavailable";
        return cm::MidiSystem::offline();
    }
    return midi;
}
}
