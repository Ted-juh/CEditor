#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace ceditor::host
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
}
