#pragma once

#include <cb/Values.h>
#include <map>
#include <string>
#include <utility>

namespace conspire::host
{
// Shows carry logical names. Physical channels belong to the local driver's input device.
//
// Ported: the map was kept as XML (toXml/read of an XmlElement); it is a cv::Value now,
// { "kind": <tag>, "routes": [ { interface, name, channel } ] }, written wherever the XML went.
class InterfaceChannelMap
{
public:
    explicit InterfaceChannelMap (std::string tag = "HoSTageInputs") : root (std::move (tag)) {}
    static std::string deviceKey (const std::string& driver, const std::string& device)
    {
        if (driver.empty() || device.empty()) return {};
        return values::toJson (cv::Value (cv::Array { driver, device }));
    }

    int resolve (const std::string& device, const std::string& name, int width, int available) const
    {
        auto found = channels.find ({device,name});
        if (found == channels.end() || width < 1 || width > 2 || found->second + width > available)
            return -1;
        return found->second;
    }

    void set (const std::string& device, const std::string& name, int channel)
    {
        if (device.empty() || name.empty()) return;
        if (channel < 0) channels.erase ({device,name});
        else if (channel < 64) channels[{device,name}] = channel;
    }

    cv::Value toValue() const
    {
        cv::Array routes;
        for (const auto& [route, channel] : channels)
            routes.push_back (cv::Object { { "interface", route.first }, { "name", route.second }, { "channel", channel } });
        return cv::Object { { "kind", root }, { "routes", std::move (routes) } };
    }

    void read (const cv::Value& saved)
    {
        if (values::textOf (values::prop (saved, "kind")) != root) return;
        channels.clear();
        if (const auto* rows = values::arrayOf (values::prop (saved, "routes")))
            for (const auto& row : *rows)
                set (values::textOf (values::prop (row, "interface")), values::textOf (values::prop (row, "name")),
                     values::hasProp (row, "channel") ? values::intOf (values::prop (row, "channel")) : -1);
    }

private:
    std::string root;
    std::map<std::pair<std::string,std::string>,int> channels;
};
}
