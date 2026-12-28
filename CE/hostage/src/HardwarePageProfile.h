#pragma once

#include "HostForward.h"   // /*RACK*/ ParameterInventory, ParameterDescriptor, ControlPage: only declared here
#include "DeviceProfileEngine.h"
#include <map>
#include <deque>
#include <optional>

namespace conspire::host
{
// ported: was HardwarePageProfile::Control, lifted out so HostService.h can name it beside the
// declared class; HardwarePageProfile::Control still names it.
struct HardwarePageControl
{
    cv::Value definition;
    float initial = 0;
    cv::Value semantic (float value) const
    {
        const auto& choices = prop (definition, "choices");
        if (sizeOf (choices) > 0)
            return prop (itemOf (choices, roundToInt (value * (sizeOf (choices)-1))), "id");
        if (textOf (prop (definition, "type")) == "boolean") return value >= 0.5f;
        const auto& range = prop (definition, "range");
        const auto numeric = doubleOf (prop (range, "min")) + value * (doubleOf (prop (range, "max")) - doubleOf (prop (range, "min")));
        return textOf (prop (definition, "type")) == "float" ? cv::Value (numeric) : cv::Value (roundToInt (numeric));
    }
    std::optional<float> normalise (const cv::Value& value) const
    {
        const auto& choices = prop (definition, "choices");
        if (sizeOf (choices) > 0)
        {
            for (int i = 0; i < sizeOf (choices); ++i)
                if (looseEquals (prop (itemOf (choices, i), "id"), value) || looseEquals (prop (itemOf (choices, i), "value"), value))
                    return sizeOf (choices) == 1 ? 0.0f : (float) i / (sizeOf (choices)-1);
            return {};
        }
        if (textOf (prop (definition, "type")) == "boolean") return boolOf (value) ? 1.0f : 0.0f;
        const double low = doubleOf (prop (prop (definition, "range"), "min")), high = doubleOf (prop (prop (definition, "range"), "max"));
        if (high <= low || ! value.isNumber()) return {};
        return (float) std::clamp ((doubleOf (value)-low)/(high-low), 0.0, 1.0);
    }
    std::string text (float value) const
    {
        if (const auto& choices = prop (definition, "choices"); sizeOf (choices) > 0)
            return textOf (prop (itemOf (choices, roundToInt (value * (sizeOf (choices)-1))), "label"));
        const auto val = semantic (value);
        return val.isBool() ? (val.asBool() ? "On" : "Off") : textOf (val);
    }

    // ported: the old value type compared a number with a number by value and a string with
    // anything by text; choices compare ids and values that way, so "3" matches 3 as it did.
    static bool looseEquals (const cv::Value& a, const cv::Value& b)
    {
        if (a.isNull() || b.isNull()) return a.isNull() && b.isNull();
        if (a.isNumber() && b.isNumber()) return a.asNumber() == b.asNumber();
        if (a.isString() || b.isString()) return textOf (a) == textOf (b);
        if (a.isBool() || b.isBool()) return boolOf (a) == boolOf (b);
        return toJson (a) == toJson (b);
    }
};

// /*RACK*/ A template only while ParameterInventory (the rack model's) is declared and not defined:
// HostService names HardwarePageProfile, which is to be the one instance (below). When
// ParameterModel.h lands, drop the template line and name this HardwarePageProfile again.
template <typename Inventory = ParameterInventory, typename Descriptor = ParameterDescriptor, typename Page = ControlPage>
struct BasicHardwarePageProfile
{
    using Control = HardwarePageControl;
    struct PendingWrite { device::MidiTransaction transaction; int message = 0; double due = 0; };
    std::deque<PendingWrite> writes;
    std::map<std::string,double> lastWrite;
    std::string output;
    int channel = 0;
    device::DeviceProfileEngine engine;
    Inventory inventory;
    std::optional<std::vector<Page>> chainPages;
    std::map<std::string,Control> controls;
    std::string source, error;

    explicit BasicHardwarePageProfile (const std::string& json) : source (json)
    {
        if (!engine.loadFromJson (json,error) || engine.hasErrors())
        { if(error.empty()) error="The device profile contains validation errors."; return; }
        const auto document = fromJson (source);
        const auto* descriptors = arrayOf (prop (document, "parameters"));
        if (descriptors == nullptr) return;
        const auto prefix = "@device:" + escaped (engine.getProfileId()) + "/";
        for (const auto& def : *descriptors)
        {
            const auto& access=prop(def,"access");
            const auto type=textOf(prop(def,"type"));
            const auto accessFlag=[&](const char* key,bool fallback){ return hasProp(access,key) ? boolOf(prop(access,key)) : fallback; };
            if (!accessFlag("canWrite",true) || !accessFlag("realtimeSafe",true)
                || boolOf(prop(access,"requiresConfirmation")) || type=="momentary" || type=="action") continue;
            if (type!="boolean" && sizeOf(prop(def,"choices"))==0 && !(hasProp(prop(def,"range"),"min") && hasProp(prop(def,"range"),"max"))) continue;
            const auto id=textOf(prop(def,"id"));
            if (textOf(prop(def,"messageRecipe")).empty()) continue;
            const auto& initial=prop(def,"default");
            float normalized=0;
            if (type=="boolean") normalized=boolOf(initial) ? 1.0f : 0.0f;
            else if (const auto* choices=arrayOf(prop(def,"choices")); choices && choices->size()>1)
            {
                for (int i=0; i<(int)choices->size(); ++i)
                    if (Control::looseEquals(prop((*choices)[(size_t)i],"id"),initial) || Control::looseEquals(prop((*choices)[(size_t)i],"value"),initial))
                    { normalized=(float)i/((int)choices->size()-1); break; }
            }
            else
            {
                const double low=doubleOf(prop(prop(def,"range"),"min")), high=doubleOf(prop(prop(def,"range"),"max"));
                if (high>low) normalized=(float)std::clamp((doubleOf(initial)-low)/(high-low),0.0,1.0);
            }
            Descriptor descriptor;
            descriptor.definitionId=prefix+escaped(id);
            descriptor.name=textOf(prop(def,"name"));
            descriptor.group=textOf(prop(def,"group"));
            descriptor.label=textOf(prop(prop(def,"display"),"unit"));
            descriptor.defaultValue=normalized;
            descriptor.boolean=type=="boolean";
            descriptor.discrete=type!="float";
            descriptor.numSteps=descriptor.boolean ? 2 : sizeOf(prop(def,"choices"));
            if(descriptor.discrete && descriptor.numSteps==0)
                descriptor.numSteps=(int)std::clamp(1.0+doubleOf(prop(prop(def,"range"),"max"))-doubleOf(prop(prop(def,"range"),"min")),1.0,1000000.0);
            descriptor.index=(int)inventory.descriptors.size();
            controls.emplace(descriptor.definitionId,Control{def,descriptor.defaultValue});
            inventory.descriptors.push_back(std::move(descriptor));
        }
    }

    // ported: was the old URL class's escaping of a parameter. Ours keeps letters, digits and
    // -_.!~*'() and writes every other byte of the UTF-8 as %XX. The ids profiles use (letters,
    // digits, dots, dashes, underscores) come out the same either way.
    static std::string escaped (const std::string& text)
    {
        constexpr char digits[] = "0123456789ABCDEF";
        std::string out;
        for (const auto c : text)
        {
            const auto b = (unsigned char) c;
            if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9')
                || std::string_view ("-_.!~*'()").find (c) != std::string_view::npos)
                out += c;
            else { out += '%'; out += digits[b >> 4]; out += digits[b & 15]; }
        }
        return out;
    }
};

// /*RACK*/ HardwarePageProfile itself (HostForward.h declares it) is defined once ParameterModel.h
// is ported, as the one instance:
//
//     class HardwarePageProfile : public BasicHardwarePageProfile<>
//     {
//     public:
//         using BasicHardwarePageProfile<>::BasicHardwarePageProfile;
//     };
//
// Defining it now would need ParameterInventory complete.
}
