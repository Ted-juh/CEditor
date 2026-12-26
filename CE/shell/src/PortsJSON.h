// PortsJSON.h — the ports as the pages read them: INFOrmant's and Interrogator's state answers.

#pragma once

#include "MidiInputs.h"
#include "MidiOutput.h"

#include <choc/text/choc_JSON.h>

namespace moshell
{

inline choc::value::Value apisJSON (const MidiInputs& inputs)
{
    auto apis = choc::value::createEmptyArray();
    for (auto& a : inputs.availableApis())
        apis.addArrayElement (choc::json::create ("name", a.name, "displayName", a.displayName));
    return apis;
}

inline choc::value::Value inputsJSON (const MidiInputs& inputs)
{
    auto ports = choc::value::createEmptyArray();
    for (auto& p : inputs.ports())
        ports.addArrayElement (choc::json::create ("displayName", p.displayName,
                                                   "label", p.label,
                                                   "portName", p.portName,
                                                   "deviceName", p.deviceName,
                                                   "handle", p.handle,
                                                   "present", p.present,
                                                   "wanted", p.wanted,
                                                   "open", p.open,
                                                   "id", p.id,
                                                   "error", p.error));
    return ports;
}

inline choc::value::Value outputsJSON (const MidiOutput& output)
{
    auto ports = choc::value::createEmptyArray();
    for (auto& p : output.ports())
        ports.addArrayElement (choc::json::create ("displayName", p.displayName,
                                                   "label", p.label,
                                                   "portName", p.portName,
                                                   "deviceName", p.deviceName,
                                                   "handle", p.handle,
                                                   "chosen", p.chosen,
                                                   "open", p.open));
    return ports;
}

/** A port's names, as the page sends them back with a tick or a pick. */
inline PortName portNameFrom (const choc::value::ValueView& v)
{
    if (! v.isObject())
        return {};
    return { v["displayName"].getWithDefault<std::string> ({}),
             v["portName"].getWithDefault<std::string> ({}),
             v["deviceName"].getWithDefault<std::string> ({}) };
}

} // namespace moshell
