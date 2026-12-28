#include "Wire.h"
#include <algorithm>
#include <charconv>

namespace conspire::device::wire
{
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
    if (const auto* access = parameter.find ("access"))
        if (auto* allowed = access->asObject().find ("canWrite"); allowed && !allowed->asBool())
            throw Error ("Read-only parameter");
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
    if (type == "text")
    {
        const auto& text = input.asString();
        const bool packed = codec == "text-nibbled-ascii" || codec == "nibbled-ascii" || codec == "packed-nibbled-ascii";
        if (!packed && codec != "text-ascii" && codec != "ascii" && codec != "fixed-ascii") throw Error ("Unknown text codec");
        auto* count = encoding.find ("length");
        const auto length = count ? count->asInt() : static_cast<std::int64_t> (text.size());
        if (length <= 0 || std::uint64_t (length) < text.size()) throw Error ("Invalid text length");
        auto* padding = encoding.find ("pad");
        const Byte pad = padding ? dataByte (padding->asInt()) : 32;
        Bytes result;
        for (std::size_t i = 0; i < std::size_t (length); ++i)
        {
            const Byte c = i < text.size() ? static_cast<Byte> (text[i]) : pad;
            if (c < 32 || c > 127) throw Error ("Non-ASCII text byte");
            if (packed) result.push_back (c >> 4);
            result.push_back (packed ? c & 15 : c);
        }
        return result;
    }
    double value;
    if (type == "choice") value = choiceValue (parameter, input);
    else if (type == "integer" || type == "bipolar") value = mappedNumber (parameter, encoding, input.asNumber());
    else throw Error ("Unsupported parameter type " + type);

    int bits = 7, group = 7;
    bool signedValue = false;
    if (codec == "nibbled")
    {
        const auto* count = encoding.find ("nibbles");
        const auto n = count ? count->asInt() : 2;
        if (n < 1 || n > 8) throw Error ("Expected 1-8 nibbles");
        group = 4;
        bits = int (n) * group;
    }
    else if (codec == "s21-msb-lsb" || codec == "s21-lsb-msb") { bits = 21; signedValue = true; }
    else if (codec == "s17-msb-lsb") { bits = 17; signedValue = true; }
    else if (codec == "s14-lsb-msb") { bits = 14; signedValue = true; }
    else if (codec == "u14" || codec == "14bit" || codec == "u14-msb-lsb" || codec == "u14-lsb-msb") bits = 14;
    else if (codec != "u7" && codec != "enum" && codec != "s7") throw Error ("Unsupported encoding " + codec);

    value = std::round (value);
    if (codec == "s7") value += number (encoding, "signedOffset", 64);
    const double limit = std::ldexp (1.0, bits);
    const double low = signedValue ? -limit / 2 : 0;
    if (!std::isfinite (value) || value < low || value >= low + limit) throw Error ("Value outside encoding");
    auto raw = static_cast<std::uint32_t> (value < 0 ? value + limit : value);
    Bytes result;
    for (int shift = 0; shift < bits; shift += group)
        result.push_back (static_cast<Byte> ((raw >> shift) & ((1u << group) - 1)));
    if (!codec.ends_with ("-lsb-msb")) std::reverse (result.begin(), result.end());
    return result;
}

Bytes parseHex (std::string_view text)
{
    Bytes result;
    constexpr std::string_view separators = " ,\t\r\n";
    auto i = text.find_first_not_of (separators);
    while (i != text.npos)
    {
        const auto stop = text.find_first_of (separators, i);
        const auto token = text.substr (i, stop - i);
        unsigned byte = 0;
        const auto* end = token.data() + token.size();
        const auto parsed = std::from_chars (token.data(), end, byte, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != end || byte > 255)
            throw Error ("Invalid hex byte " + std::string (token));
        result.push_back (static_cast<Byte> (byte));
        i = text.find_first_not_of (separators, stop);
    }
    return result;
}
}
