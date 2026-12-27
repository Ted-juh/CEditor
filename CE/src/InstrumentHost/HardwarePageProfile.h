#pragma once

#include "ParameterModel.h"
#include "DeviceProfile/DeviceProfileEngine.h"
#include <map>
#include <deque>
#include <optional>

namespace conspire::host
{
struct HardwarePageProfile
{
    struct Control
    {
        juce::var definition;
        float initial = 0;
        juce::var semantic (float value) const
        {
            const auto& choices = definition["choices"];
            if (choices.size() > 0)
                return choices[juce::roundToInt (value * (choices.size()-1))]["id"];
            if (definition["type"].toString() == "boolean") return value >= 0.5f;
            const auto& range = definition["range"];
            const auto numeric = (double)range["min"] + value * ((double)range["max"] - (double)range["min"]);
            return definition["type"].toString() == "float" ? juce::var(numeric) : juce::var(juce::roundToInt(numeric));
        }
        std::optional<float> normalise (const juce::var& value) const
        {
            const auto& choices = definition["choices"];
            if (choices.size() > 0)
            {
                for (int i = 0; i < choices.size(); ++i)
                    if (choices[i]["id"] == value || choices[i]["value"] == value)
                        return choices.size() == 1 ? 0.0f : (float)i / (choices.size()-1);
                return {};
            }
            if (definition["type"].toString() == "boolean") return (bool)value ? 1.0f : 0.0f;
            const double low = definition["range"]["min"], high = definition["range"]["max"];
            if (high <= low || !(value.isInt() || value.isInt64() || value.isDouble())) return {};
            return (float)juce::jlimit (0.0, 1.0, ((double)value-low)/(high-low));
        }
        juce::String text (float value) const
        {
            if (const auto& choices = definition["choices"]; choices.size() > 0)
                return choices[juce::roundToInt (value * (choices.size()-1))]["label"].toString();
            const auto val = semantic (value);
            return val.isBool() ? ((bool) val ? "On" : "Off") : val.toString();
        }
    };
    struct PendingWrite { device::MidiTransaction transaction; int message = 0; double due = 0; };
    std::deque<PendingWrite> writes;
    std::map<juce::String,double> lastWrite;
    juce::String output;
    int channel = 0;
    device::DeviceProfileEngine engine;
    ParameterInventory inventory;
    std::optional<juce::Array<ControlPage>> chainPages;
    std::map<juce::String,Control> controls;
    juce::String source, error;

    explicit HardwarePageProfile (const juce::String& json) : source (json)
    {
        if (!engine.loadFromJson (json,error) || engine.hasErrors())
        { if(error.isEmpty()) error="The device profile contains validation errors."; return; }
        const auto document = juce::JSON::parse (source);
        const auto& descriptors = document["parameters"];
        if (!descriptors.isArray()) return;
        const auto prefix = "@device:" + juce::URL::addEscapeChars(engine.getProfileId(),true) + "/";
        for (const auto& def : *descriptors.getArray())
        {
            const auto& access=def["access"];
            const auto type=def["type"].toString();
            if (!(bool)access.getProperty("canWrite",true) || !(bool)access.getProperty("realtimeSafe",true)
                || (bool)access["requiresConfirmation"] || type=="momentary" || type=="action") continue;
            if (type!="boolean" && def["choices"].size()==0 && !(def["range"].hasProperty("min") && def["range"].hasProperty("max"))) continue;
            const auto id=def["id"].toString();
            if (def["messageRecipe"].toString().isEmpty()) continue;
            const auto& initial=def["default"];
            float normalized=0;
            if (type=="boolean") normalized=(bool)initial ? 1.0f : 0.0f;
            else if (const auto* choices=def["choices"].getArray(); choices && choices->size()>1)
            {
                for (int i=0; i<choices->size(); ++i)
                    if ((*choices)[i]["id"]==initial || (*choices)[i]["value"]==initial)
                    { normalized=(float)i/(choices->size()-1); break; }
            }
            else
            {
                const double low=(double)def["range"]["min"], high=(double)def["range"]["max"];
                if (high>low) normalized=(float)juce::jlimit(0.0,1.0,((double)initial-low)/(high-low));
            }
            ParameterDescriptor descriptor;
            descriptor.definitionId=prefix+juce::URL::addEscapeChars(id,true);
            descriptor.name=def["name"].toString();
            descriptor.group=def["group"].toString();
            descriptor.label=def["display"]["unit"].toString();
            descriptor.defaultValue=normalized;
            descriptor.boolean=type=="boolean";
            descriptor.discrete=type!="float";
            descriptor.numSteps=descriptor.boolean ? 2 : def["choices"].size();
            if(descriptor.discrete && descriptor.numSteps==0)
                descriptor.numSteps=(int)juce::jlimit(1.0,1000000.0,1.0+(double)def["range"]["max"]-(double)def["range"]["min"]);
            descriptor.index=inventory.descriptors.size();
            controls.emplace(descriptor.definitionId,Control{def,descriptor.defaultValue});
            inventory.descriptors.add(std::move(descriptor));
        }
    }
};
}
