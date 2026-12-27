#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

#if JUCE_LINUX
 #include "ClapWorkerHost.h"
#endif

namespace conspire::host
{
inline void initialiseWorkerFormats (juce::AudioPluginFormatManager& manager,
                                     const juce::XmlElement& description)
{
    manager.addDefaultFormats();
   #if JUCE_PLUGINHOST_LV2
    // A custom search folder is local to the scanner process. Register the bundle in
    // this worker's LV2 world before JUCE resolves the stable plug-in URI.
    const auto bundle = description.getStringAttribute ("ceBundle");
    if (description.getStringAttribute ("format") == "LV2" && juce::File::isAbsolutePath (bundle))
        for (auto* format : manager.getFormats())
            if (format->getName() == "LV2")
            {
                juce::OwnedArray<juce::PluginDescription> found;
                format->findAllTypesForFile (found, bundle);
                break;
            }
   #else
    juce::ignoreUnused (description);
   #endif
}

inline std::unique_ptr<juce::AudioPluginInstance> createWorkerInstance (
    juce::AudioPluginFormatManager& manager, const juce::PluginDescription& description,
    const juce::XmlElement& xml, double rate, int block, juce::String& error)
{
   #if JUCE_LINUX
    if (description.pluginFormatName == "CLAP")
        return loadClapClass (description, xml.getStringAttribute ("ceClapId"), error);
   #endif
    initialiseWorkerFormats (manager, xml);
    return manager.createPluginInstance (description, rate, block, error);
}
}
