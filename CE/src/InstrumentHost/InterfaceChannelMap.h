#pragma once

#include <juce_core/juce_core.h>
#include <map>

namespace conspire::host
{
// Shows carry logical names. Physical channels belong to the local driver's input device.
class InterfaceChannelMap
{
public:
    explicit InterfaceChannelMap (juce::String tag = "HoSTageInputs") : root (std::move (tag)) {}
    static juce::String deviceKey (const juce::String& driver, const juce::String& device)
    {
        if (driver.isEmpty() || device.isEmpty()) return {};
        return juce::JSON::toString (juce::var (juce::Array<juce::var>{driver, device}), true);
    }

    int resolve (const juce::String& device, const juce::String& name, int width, int available) const
    {
        auto found = channels.find ({device,name});
        if (found == channels.end() || width < 1 || width > 2 || found->second + width > available)
            return -1;
        return found->second;
    }

    void set (const juce::String& device, const juce::String& name, int channel)
    {
        if (device.isEmpty() || name.isEmpty()) return;
        if (channel < 0) channels.erase ({device,name});
        else if (channel < 64) channels[{device,name}] = channel;
    }

    juce::XmlElement toXml() const
    {
        juce::XmlElement xml (root);
        for (const auto& [route, channel] : channels)
        {
            auto* entry = xml.createNewChildElement ("Route");
            entry->setAttribute ("interface", route.first);
            entry->setAttribute ("name", route.second);
            entry->setAttribute ("channel", channel);
        }
        return xml;
    }

    void read (const juce::XmlElement& xml)
    {
        if (!xml.hasTagName (root)) return;
        channels.clear();
        for (const auto* row : xml.getChildIterator())
            if (row->hasTagName ("Input") || row->hasTagName ("Route"))
            set (row->getStringAttribute ("interface"), row->getStringAttribute ("name"),
                 row->getIntAttribute ("channel", -1));
    }

private:
    juce::String root;
    std::map<std::pair<juce::String,juce::String>,int> channels;
};
}
