#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace conspire::host
{
struct ClapClass
{
    juce::PluginDescription description;
    juce::String id;
};

std::vector<ClapClass> scanClapModule (const juce::File&);
std::unique_ptr<juce::AudioPluginInstance> loadClapClass (const juce::PluginDescription&,
                                                         const juce::String& classId,
                                                         juce::String& error);
}
