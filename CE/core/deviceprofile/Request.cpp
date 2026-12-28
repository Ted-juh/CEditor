#include "Request.h"
#include "ProfileChecksums.h"
#include "Wire.h"
#include <stdexcept>

namespace conspire::device
{
using namespace wire;
static Bytes expand (const cv::Object& profile, const cv::Object& request,
                                        const cv::Object& overrides, const cv::Object* parameter, const cv::Value* input)
{
    const auto* items = request.find ("template");
    if (!items || !items->isArray() || items->asArray().empty())
        throw std::invalid_argument ("Device request requires a template");

    const auto* defaults = profile.find ("variables");
    std::vector<std::uint8_t> bytes;
    Bytes covered;
    const auto insertField = [&] (const Bytes& field)
    {
        bytes.insert (bytes.end(), field.begin(), field.end());
        covered.insert (covered.end(), field.begin(), field.end());
    };
    for (const auto& item : items->asArray())
    {
        const auto& raw = item.asString();
        const auto first = raw.find_first_not_of (" \t\r\n");
        if (first == raw.npos) throw std::invalid_argument ("Empty request token");
        const auto token = raw.substr (first, raw.find_last_not_of (" \t\r\n") - first + 1);
        if (parameter && token == "$encodedValue") insertField (encode (*parameter, *input));
        else if (parameter && (token == "$address" || token == "$size"))
            insertField (parseHex (required (*parameter, token.substr (1)).asString()));
        else if (parameter && token == "$checksum")
        {
            const auto* checksum = request.find ("checksum");
            const auto type = checksum ? required (checksum->asObject(), "type").asString() : "none";
            if (type == "none") bytes.push_back (0);
            else
            {
                const auto* offset = checksum->asObject().find ("offset");
                const auto sum = checksums::toBytes (type, covered, offset ? int (offset->asInt() & 127) : 0xa5);
                if (sum.empty()) throw Error ("Unsupported checksum " + type);
                bytes.insert (bytes.end(), sum.begin(), sum.end());
            }
        }
        else if (token.front() == '$')
        {
            const auto key = token.substr (1);
            auto* value = overrides.find (key);
            if (!value && defaults && defaults->isObject()) value = defaults->asObject().find (key);
            if (!value || !value->isInt() || value->asInt() < 0 || value->asInt() > 127)
                throw std::invalid_argument ("Variable " + token + " is not a MIDI data byte");
            bytes.push_back (static_cast<std::uint8_t> (value->asInt()));
        }
        else
        {
            const auto field = parseHex (token);
            if (field.size() != 1) throw Error ("Expected a single template byte");
            bytes.push_back (field.front());
        }
    }
    const auto* kind = request.find ("kind");
    if (parameter || ((!kind || kind->asString().empty()) ? !bytes.empty() && bytes.front() == 0xf0 : kind->asString() == "sysex"))
    {
        if (bytes.empty() || bytes.front() != 0xf0 || bytes.back() != 0xf7)
            throw std::invalid_argument ("SysEx request must start with F0 and end with F7");
        for (std::size_t i = 1; i + 1 < bytes.size(); ++i)
            if (bytes[i] > 127) throw std::invalid_argument ("SysEx request data byte outside 0-127");
    }
    return bytes;
}

Bytes requestBytes (const cv::Object& profile, const cv::Object& request, const cv::Object& overrides)
{
    return expand (profile, request, overrides, nullptr, nullptr);
}

Bytes sysexBytes (const cv::Object& profile, const cv::Object& parameter, const cv::Object& recipe, const cv::Value& value)
{
    return expand (profile, recipe, {}, &parameter, &value);
}
}
