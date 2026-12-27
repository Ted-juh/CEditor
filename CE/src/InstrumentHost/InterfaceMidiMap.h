#pragma once
#include <juce_core/juce_core.h>
#include <map>
#include <optional>

namespace conspire::host
{
struct MappedMidiPort
{
    juce::String id, name;
};

class InterfaceMidiMap
{
public:
    void set (const juce::String& device, const juce::String& connection, MappedMidiPort port)
    {
        routes[{device,connection}]=std::move(port);
    }
    std::optional<MappedMidiPort> get (const juce::String& device, const juce::String& connection) const
    {
        auto i=routes.find({device,connection});
        if (i==routes.end()) return {};
        return i->second;
    }
    juce::XmlElement toXml() const
    {
        juce::XmlElement root ("HoSTageMidiMap");
        for (const auto& [key,port] : routes)
        {
            auto* row=root.createNewChildElement("Port");
            row->setAttribute("device",key.first);
            row->setAttribute("connection",key.second);
            row->setAttribute("id",port.id);
            row->setAttribute("name",port.name);
        }
        return root;
    }
    void read (const juce::XmlElement& root)
    {
        if (!root.hasTagName("HoSTageMidiMap")) return;
        routes.clear();
        for (const auto* row : root.getChildWithTagNameIterator("Port"))
        {
            auto device=row->getStringAttribute("device"), name=row->getStringAttribute("connection");
            if (device.isNotEmpty() && name.isNotEmpty())
                set(device,name,{row->getStringAttribute("id"),row->getStringAttribute("name")});
        }
    }
private:
    std::map<std::pair<juce::String,juce::String>,MappedMidiPort> routes;
};
}
