#pragma once
#include "HostTypes.h"
#include "HostForward.h"   // /*RACK*/ Performance is the rack's (cr/RackModel.h); only declared here
#include <vector>

namespace conspire::host
{
// A bank has a fixed set of eight physical positions. The last page of one
// family never borrows strips from the next family.
struct DeskStrip
{
    enum class Kind { part, bus, returnChain };
    Kind kind;
    std::string id, name;
    float volume, pan;
    bool mute, solo, enabled;
};

struct DeskBank
{
    std::string name;
    int first = 0, total = 0;
    std::vector<DeskStrip> strips;
};

// /*RACK*/ A template only while Performance is declared and not defined: every caller passes a
// Performance and deduces it, and the body is checked when the rack's model is there to check it
// against. Make it a plain function of `const Performance&` again when cr/RackModel.h lands.
template <typename Rack = Performance>
inline std::vector<DeskBank> deskBanks (const Rack& rack, const std::string& monitorId = {})
{
    std::vector<DeskStrip> inputs, parts, buses, monitors;
    for (int i = 0; i < (int) rack.parts.size(); ++i)
    {
        const auto& p = rack.parts[(size_t) i];
        std::string name = p.lastPresetName;
        if (p.liveInput)
            name = ! p.inputConnection.empty() ? p.inputConnection : "Input " + std::to_string (p.audioReturnChannel + 1);
        else if (name.empty())
            name = ! p.pluginName.empty() ? p.pluginName : p.midiOutputName;
        if (name.empty()) name = "Part " + std::to_string (i + 1);
        (p.liveInput ? inputs : parts).push_back ({DeskStrip::Kind::part, p.partId, name, p.volume, p.pan,
                                                  p.mute, p.solo, p.enabled});
    }
    for (const auto& bus : rack.buses)
        buses.push_back ({DeskStrip::Kind::bus, bus.busId, bus.name, bus.level, 0, bus.mute, bus.solo, true});
    for (const auto& ret : rack.returns)
        (ret.outputPair > 0 ? monitors : buses).push_back ({DeskStrip::Kind::returnChain,
            ret.returnId, ret.name, ret.level, 0, ret.mute, ret.solo, true});

    std::vector<DeskBank> result;
    const auto append = [&] (const std::string& name, const std::vector<DeskStrip>& strips)
    {
        for (int first = 0; first < (int) strips.size(); first += 8)
        {
            const int end = std::min (first + 8, (int) strips.size());
            result.push_back ({name, first, (int) strips.size(), {strips.begin() + first, strips.begin() + end}});
        }
    };
    if (! monitorId.empty())
    {
        inputs.insert (inputs.end(), parts.begin(), parts.end());
        for (auto& strip : inputs)
        {
            strip.volume = strip.pan = 0;
            const auto* part = rack.findPart (strip.id);
            for (const auto& send : part->sends)
                if (send.returnId == monitorId) { strip.volume=send.level; strip.pan=send.pan; break; }
        }
        const auto* monitor = rack.findReturn (monitorId);
        const auto name = monitor ? monitor->name : std::string ("Monitor mix");
        append (name,inputs);   // ported: was name.toRawUTF8(); append takes the text itself now
        if (result.empty()) result.push_back ({name,0,0,{}});
        return result;
    }
    append ("Inputs", inputs);
    append ("Parts", parts);
    append ("Buses and returns", buses);
    append ("Monitor mixes", monitors);
    if (result.empty()) result.push_back ({"Parts", 0, 0, {}});
    return result;
}
}
