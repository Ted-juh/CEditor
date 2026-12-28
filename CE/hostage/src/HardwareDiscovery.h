#pragma once

#include "DeviceProfileEngine.h"
#include <cm/MidiMessage.h>
#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>

namespace conspire::host
{
// ported: was a MIDI input callback of the old framework's; the service now hands each message
// over with handleIncomingMidiMessage (source, message), as it does to its other listeners.
// Outputs are { identifier -> name } (was a string-pair array); inputs are MidiSources (were
// device-info records: the same name and identifier).
class HardwareDiscovery
{
public:
    void handleIncomingMidiMessage (const MidiSource* source,const cm::MidiMessage& message)
    {
        if(source) receive(source->getIdentifier(), message);
    }
    struct Match
    {
        std::string output, name, profileId, model;
        fs::path profile, panel;
        int channel = 1;
    };
    void receive (const std::string& input, const cm::MidiMessage& message)
    {
        if (!message.isSysEx() || message.getRawDataSize() < 8 || message.getRawDataSize() > 32) return;
        const auto* b = message.getRawData();
        if (b[1] != 0x7e || b[3] != 6 || b[4] != 2) return;
        std::scoped_lock lock (mutex);
        if (pending.contains(input) && pending[input].empty())
            pending[input] = hexOf(b,message.getRawDataSize());
    }

    template<class Send> bool poll (const std::map<std::string,std::string>& outputs, const std::vector<MidiSource>& inputs,
                                    const fs::path& catalog, Send&& send)
    {
        const auto now = cb::counterMs();
        bool changed = false;
        for (auto it = probes.begin(); it != probes.end();)
        {
            auto& probe = it->second;
            std::string reply;
            {
                std::scoped_lock lock (mutex);
                reply = pending[probe.input];
                if (!reply.empty() || now >= probe.deadline || !outputs.contains(it->first)) pending.erase(probe.input);
            }
            if (!reply.empty() && outputs.contains(it->first))
            {
                for (const auto& file : profileFiles(catalog))
                {
                    const auto json = loadFileAsString(file);
                    device::DeviceProfileEngine engine;
                    std::string error;
                    if (!engine.loadFromJson(json,error) || !engine.matchIdentityReply(reply).matched) continue;
                    const auto id = engine.getProfileId();
                    if (txt::contains(ignored, id)) break;
                    const auto doc = fromJson(json);
                    const auto fileName = pathText(file.filename());
                    const auto panel = file.parent_path() / cb::pathFromUtf8(fileName.substr(0, fileName.size()-std::strlen(".mo-device.json"))+".conspire");
                    offers[it->first] = {it->first, outputs.at(it->first), id, textOf(prop(doc,"name")), file, panel,
                                          std::clamp((int)int64Of(engine.variableValue("channel")),1,16)};
                    changed = true;
                    break;
                }
            }
            if (!reply.empty() || now >= probe.deadline || !outputs.contains(it->first)) it = probes.erase(it);
            else ++it;
        }
        for (auto it=offers.begin(); it!=offers.end();)
            if (!outputs.contains(it->first)) {it=offers.erase(it); changed=true;} else ++it;
        StringList keys;
        for (const auto& [id, name] : outputs) keys.push_back(id);
        if (started && fs::is_directory(catalog))
            for (const auto& id : keys)
            {
                if (txt::contains(seen, id)) continue;
                auto candidates = inputs;
                std::erase_if(candidates,[&](const auto& p){return p.identifier!=id && p.name!=outputs.at(id);});
                auto match = std::find_if(candidates.begin(),candidates.end(),[&](const auto& p){return p.identifier==id;});
                if (match==candidates.end() && candidates.size()!=1) continue;
                const auto input=match!=candidates.end()?match->identifier:candidates[0].identifier;
                {
                    std::scoped_lock lock (mutex);
                    if(pending.contains(input)) continue;
                    pending[input] = {};
                }
                probes[id]={input,now+3000};
                send(id,input);
            }
        started=true;
        seen=keys;
        return changed;
    }
    void reset()
    {
        std::scoped_lock lock (mutex);
        pending.clear(); probes.clear(); offers.clear(); seen.clear(); started=false;
    }
    bool waiting() const {return !probes.empty();}
    std::map<std::string, Match> offers;
    StringList ignored;
private:
    struct Probe {std::string input; double deadline=0;};
    std::map<std::string, Probe> probes;
    std::map<std::string, std::string> pending;
    StringList seen;
    std::mutex mutex;
    bool started=false;

    // ported: was the old string's hex formatter, a space between bytes. The text is only read
    // back by the profile engine's parseHex, which takes either case.
    static std::string hexOf (const std::uint8_t* bytes, int size)
    {
        constexpr char digits[] = "0123456789abcdef";
        std::string out;
        for (int i = 0; i < size; ++i)
        {
            if (i > 0) out += ' ';
            out += digits[bytes[i] >> 4];
            out += digits[bytes[i] & 15];
        }
        return out;
    }
    // The catalogue's profiles, one level deep (was a child-file search for "*.mo-device.json").
    static std::vector<fs::path> profileFiles (const fs::path& catalog)
    {
        std::vector<fs::path> files;
        std::error_code error;
        for (fs::directory_iterator it (catalog, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
            if (it->is_regular_file (error) && txt::endsWithIgnoreCase (pathText (it->path().filename()), ".mo-device.json"))
                files.push_back (it->path());
        return files;
    }
};
}
