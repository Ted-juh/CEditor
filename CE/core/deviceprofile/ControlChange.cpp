#include "ControlChange.h"
#include <cmath>
#include <stdexcept>

namespace conspire::device
{
namespace
{
using Byte = std::uint8_t;
using Error = std::invalid_argument;

const cv::Value& required (const cv::Object& obj, std::string_view key)
{
    if (auto* v = obj.find (key)) return *v;
    throw Error ("Missing " + std::string (key));
}

double number (const cv::Object& obj, std::string_view key, double fallback)
{
    const auto* v = obj.find (key);
    return v ? v->asNumber() : fallback;
}

Byte dataByte (std::int64_t n)
{
    if (n < 0 || n > 127) throw Error ("MIDI data byte outside 0-127");
    return static_cast<Byte> (n);
}

double choiceValue (const cv::Object& parameter, const cv::Value& input)
{
    const auto& choices = required (parameter, "choices").asArray();
    // An id wins even if an earlier label has the same spelling.
    if (input.isString())
        for (auto key : { "id", "label" })
            for (const auto& item : choices)
                if (auto* text = item.asObject().find (key); text && *text == input)
                    return required (item.asObject(), "value").asNumber();
    for (const auto& item : choices)
    {
        const auto value = required (item.asObject(), "value").asInt();
        if ((input.isString() && input.asString() == std::to_string (value))
            || (input.isNumber() && input.asNumber() == static_cast<double> (value))
            || (input.isBool() && value == int (input.asBool())))
            return static_cast<double> (value);
    }
    throw Error ("Unknown choice");
}

double mappedNumber (const cv::Object& parameter, const cv::Object& encoding, double value)
{
    const auto* range = parameter.find ("range");
    const double low = range ? number (range->asObject(), "min", 0) : 0;
    const double high = range ? number (range->asObject(), "max", 127) : 127;
    if (!std::isfinite (value) || value < low || value > high) throw Error ("Outside parameter range");
    if (const auto* table = encoding.find ("table"))
    {
        const double index = std::round (value - low);
        if (index < 0 || index >= static_cast<double> (table->asArray().size())) throw Error ("Missing table entry");
        return table->asArray()[static_cast<std::size_t> (index)].asNumber();
    }
    if (const auto* transform = encoding.find ("transform"))
    {
        const auto& t = transform->asObject();
        auto scale = number (t, "scale", 1);
        auto offset = number (t, "offset", 0);
        if (value < 0)
        {
            scale = number (t, "negativeScale", scale);
            offset = number (t, "negativeOffset", offset);
        }
        return std::trunc (value * scale + offset);
    }
    return value;
}

std::vector<Byte> encode (const cv::Object& parameter, const cv::Value& input)
{
    const auto& type = required (parameter, "type").asString();
    if (type == "action")
    {
        auto* trigger = parameter.find ("triggerValue");
        if (!trigger) trigger = parameter.find ("value");
        return { dataByte (trigger ? trigger->asInt() : 0) };
    }
    if (type == "boolean" || type == "momentary")
    {
        const bool on = input.asBool();
        const auto* setting = parameter.find (on ? "trueValue" : "falseValue");
        return { dataByte (setting ? setting->asInt() : int (on)) };
    }
    const auto& encoding = required (parameter, "encoding").asObject();
    const auto& codec = required (encoding, "type").asString();
    double value;
    if (type == "choice") value = choiceValue (parameter, input);
    else if (type == "integer" || type == "bipolar") value = mappedNumber (parameter, encoding, input.asNumber());
    else throw Error ("Unsupported CC parameter type " + type);

    const bool signedPair = codec == "s14-lsb-msb";
    const bool wide = signedPair || codec == "u14" || codec == "u14-msb-lsb" || codec == "u14-lsb-msb" || codec == "14bit";
    if (!wide && codec != "u7" && codec != "enum" && codec != "s7") throw Error ("Unsupported CC encoding " + codec);
    value = std::round (value);
    if (signedPair)
    {
        if (value < -8192 || value > 8191) throw Error ("Signed 14-bit value out of range");
        if (value < 0) value += 16384;
    }
    if (codec == "s7") value += number (encoding, "signedOffset", 64);
    if (!std::isfinite (value) || value < 0 || value > (wide ? 16383 : 127)) throw Error ("Value outside encoding");
    const auto n = static_cast<int> (value);
    if (!wide) return { dataByte (n) };
    const Byte msb = dataByte (n >> 7), lsb = dataByte (n & 127);
    if (signedPair || codec == "u14-lsb-msb") return { lsb, msb };
    return { msb, lsb };
}
}

std::vector<ControlChange> controlChanges (const cv::Object& profile, const cv::Object& parameter,
                                           const cv::Object& recipe, const cv::Value& input)
{
    if (const auto* access = parameter.find ("access"))
        if (auto* allowed = access->asObject().find ("canWrite"); allowed && !allowed->asBool())
            throw Error ("Read-only parameter");
    const auto* channel = recipe.find ("channel");
    if (channel && channel->isString() && channel->asString().starts_with ('$'))
        channel = &required (required (profile, "variables").asObject(), channel->asString().substr (1));
    const auto ch = channel ? channel->asInt() : 1;
    if (ch < 1 || ch > 16) throw Error ("Channel outside 1-16");
    std::vector<ControlChange> result;
    const auto send = [&] (std::int64_t controller, std::int64_t value)
    {
        result.push_back ({ static_cast<Byte> (0xb0 + ch - 1), dataByte (controller), dataByte (value) });
    };
    const auto encoded = encode (parameter, input);
    const auto& kind = required (recipe, "kind").asString();
    const bool wide = encoded.size() == 2;
    const bool reversed = wide && required (required (parameter, "encoding").asObject(), "type").asString().ends_with ("14-lsb-msb");
    const auto coarse = encoded[reversed ? 1 : 0];
    const auto fine = wide ? encoded[reversed ? 0 : 1] : 0;
    if (kind == "cc")
    {
        const auto cc = required (recipe, "controller").asInt();
        if (const auto* lsb = recipe.find ("lsbController"))
        {
            if (lsb->asInt() == cc) throw Error ("Duplicate coarse and fine controller");
            send (cc, coarse);
            send (lsb->asInt(), fine);
        }
        else send (cc, encoded.front());
    }
    else if (kind == "ccSequence")
    {
        const auto& steps = required (recipe, "messages").asArray();
        if (steps.empty()) throw Error ("Empty CC sequence");
        for (const auto& step : steps)
        {
            const auto cc = required (step.asObject(), "controller").asInt();
            const auto& source = required (step.asObject(), "value");
            if (source.isInt()) send (cc, source.asInt());
            else
            {
                const auto& ref = source.asString();
                if (ref.size() != 6 || !ref.starts_with ("$byte") || ref.back() < '0' || ref.back() > '9')
                    throw Error ("Invalid encoded byte reference");
                const auto index = static_cast<std::size_t> (ref.back() - '0');
                if (index >= encoded.size()) throw Error ("Missing encoded byte");
                send (cc, encoded[index]);
            }
        }
    }
    else if (kind == "nrpn" || kind == "rpn")
    {
        const int select = kind == "nrpn" ? 99 : 101;
        send (select, required (recipe, "parameterMsb").asInt());
        send (select - 1, required (recipe, "parameterLsb").asInt());
        if (recipe.find ("lowBitsController") || recipe.find ("lowBits"))
        {
            const auto bits = required (recipe, "lowBits").asInt();
            if (bits < 1 || bits > 7) throw Error ("Invalid low bit count");
            const int value = wide ? (coarse << 7) | fine : coarse;
            send (required (recipe, "lowBitsController").asInt(), value & ((1 << bits) - 1));
            send (6, value >> bits);
        }
        else if (number (recipe, "valueResolution", 7) == 14)
        {
            send (6, wide ? coarse : 0);
            send (38, wide ? fine : coarse);
        }
        else send (6, encoded.front());
        if (const auto* close = recipe.find ("nullAfterSend"); close && close->asBool())
        {
            send (select, 127);
            send (select - 1, 127);
        }
    }
    else throw Error ("Unsupported control change recipe " + kind);
    return result;
}
}
