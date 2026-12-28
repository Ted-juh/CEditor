#pragma once
#include <cb/Values.h>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace conspire::host
{
struct MappedMidiPort
{
    std::string id, name;
};

// Ported: kept as XML ("HoSTageMidiMap") before; a cv::Value now,
// { "kind": "HoSTageMidiMap", "ports": [ { device, connection, id, name } ] }.
class InterfaceMidiMap
{
public:
    void set (const std::string& device, const std::string& connection, MappedMidiPort port)
    {
        routes[{device,connection}]=std::move(port);
    }
    std::optional<MappedMidiPort> get (const std::string& device, const std::string& connection) const
    {
        auto i=routes.find({device,connection});
        if (i==routes.end()) return {};
        return i->second;
    }
    cv::Value toValue() const
    {
        cv::Array ports;
        for (const auto& [key,port] : routes)
            ports.push_back (cv::Object { {"device",key.first}, {"connection",key.second}, {"id",port.id}, {"name",port.name} });
        return cv::Object { { "kind", "HoSTageMidiMap" }, { "ports", std::move (ports) } };
    }
    void read (const cv::Value& root)
    {
        if (values::textOf (values::prop (root, "kind")) != "HoSTageMidiMap") return;
        routes.clear();
        if (const auto* rows = values::arrayOf (values::prop (root, "ports")))
            for (const auto& row : *rows)
            {
                auto device=values::textOf(values::prop(row,"device")), name=values::textOf(values::prop(row,"connection"));
                if (! device.empty() && ! name.empty())
                    set(device,name,{values::textOf(values::prop(row,"id")),values::textOf(values::prop(row,"name"))});
            }
    }
private:
    std::map<std::pair<std::string,std::string>,MappedMidiPort> routes;
};
}
