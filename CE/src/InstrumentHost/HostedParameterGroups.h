#pragma once
#include <map>
#include <juce_audio_processors/juce_audio_processors.h>

namespace conspire::host
{
struct HostedParameterGroup
{
    virtual ~HostedParameterGroup() = default;
    virtual juce::String groupPath() const = 0;
};
// The group path comes from the parameter tree, which is optional and shallow or deep as the
// plug-in likes; the walk records the path to every parameter it finds so lookup is O(1) per
// descriptor afterwards.
inline void collectGroups (const juce::AudioProcessorParameterGroup& group,
                           const juce::String& prefix,
                           std::map<const juce::AudioProcessorParameter*, juce::String>& into)
{
    const auto path = prefix.isEmpty()
                        ? group.getName()
                        : (group.getName().isEmpty() ? prefix : prefix + " / " + group.getName());

    for (const auto* node : group)
    {
        if (const auto* parameter = node->getParameter())
            into[parameter] = path;
        else if (const auto* child = node->getGroup())
            collectGroups (*child, path, into);
    }
}

}
