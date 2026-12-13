#pragma once

#include "DeviceProfile/DeviceProfileEngine.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <map>
#include <mutex>

namespace ceditor::host
{
class HardwareDiscovery : public juce::MidiInputCallback
{
public:
    void handleIncomingMidiMessage (juce::MidiInput* source,const juce::MidiMessage& message) override
    {
        if(source) receive(source->getIdentifier(), message);
    }
    struct Match
    {
        juce::String output, name, profileId, model;
        juce::File profile, panel;
        int channel = 1;
    };
    void receive (const juce::String& input, const juce::MidiMessage& message)
    {
        if (!message.isSysEx() || message.getRawDataSize() < 8 || message.getRawDataSize() > 32) return;
        const auto* b = message.getRawData();
        if (b[1] != 0x7e || b[3] != 6 || b[4] != 2) return;
        std::scoped_lock lock (mutex);
        if (pending.contains(input) && pending[input].isEmpty())
            pending[input] = juce::String::toHexString(b,message.getRawDataSize(),1);
    }

    template<class Send> bool poll (const juce::StringPairArray& outputs, const juce::Array<juce::MidiDeviceInfo>& inputs,
                                    const juce::File& catalog, Send&& send)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        bool changed = false;
        for (auto it = probes.begin(); it != probes.end();)
        {
            auto& probe = it->second;
            juce::String reply;
            {
                std::scoped_lock lock (mutex);
                reply = pending[probe.input];
                if (!reply.isEmpty() || now >= probe.deadline || !outputs.containsKey(it->first)) pending.erase(probe.input);
            }
            if (reply.isNotEmpty() && outputs.containsKey(it->first))
            {
                for (const auto& file : catalog.findChildFiles(juce::File::findFiles,false,"*.ceditor-device.json"))
                {
                    const auto json = file.loadFileAsString();
                    device::DeviceProfileEngine engine;
                    juce::String error;
                    if (!engine.loadFromJson(json,error) || !engine.matchIdentityReply(reply).matched) continue;
                    const auto id = engine.getProfileId();
                    if (ignored.contains(id)) break;
                    const auto doc = juce::JSON::parse(json);
                    const auto panel = file.getSiblingFile(file.getFileName().upToLastOccurrenceOf(".ceditor-device.json",false,false)+".cepanel");
                    offers[it->first] = {it->first, outputs[it->first], id, doc["name"].toString(), file, panel,
                                          juce::jlimit(1,16,(int)engine.variableValue("channel"))};
                    changed = true;
                    break;
                }
            }
            if (reply.isNotEmpty() || now >= probe.deadline || !outputs.containsKey(it->first)) it = probes.erase(it);
            else ++it;
        }
        for (auto it=offers.begin(); it!=offers.end();)
            if (!outputs.containsKey(it->first)) {it=offers.erase(it); changed=true;} else ++it;
        const auto keys = outputs.getAllKeys();
        if (started && catalog.isDirectory())
            for (const auto& id : keys)
            {
                if (seen.contains(id)) continue;
                auto candidates = inputs;
                candidates.removeIf([&](const auto& p){return p.identifier!=id && p.name!=outputs[id];});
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
    std::map<juce::String, Match> offers;
    juce::StringArray ignored;
private:
    struct Probe {juce::String input; double deadline=0;};
    std::map<juce::String, Probe> probes;
    std::map<juce::String, juce::String> pending;
    juce::StringArray seen;
    std::mutex mutex;
    bool started=false;
};
}
