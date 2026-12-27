#include "Request.h"
#include <charconv>
#include <stdexcept>

namespace conspire::device
{
std::vector<std::uint8_t> requestBytes (const cv::Object& profile, const cv::Object& request,
                                        const cv::Object& overrides)
{
    const auto* items = request.find ("template");
    if (!items || !items->isArray() || items->asArray().empty())
        throw std::invalid_argument ("Device request requires a template");

    const auto* defaults = profile.find ("variables");
    std::vector<std::uint8_t> bytes;
    for (const auto& item : items->asArray())
    {
        const auto& raw = item.asString();
        const auto first = raw.find_first_not_of (" \t\r\n");
        if (first == raw.npos) throw std::invalid_argument ("Empty request token");
        const auto token = raw.substr (first, raw.find_last_not_of (" \t\r\n") - first + 1);
        if (token.front() == '$')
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
            unsigned byte = 0;
            const auto* end = token.data() + token.size();
            const auto parsed = std::from_chars (token.data(), end, byte, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != end || byte > 255)
                throw std::invalid_argument ("Invalid hex byte in device request template: " + token);
            bytes.push_back (static_cast<std::uint8_t> (byte));
        }
    }
    const auto* kind = request.find ("kind");
    if ((!kind || kind->asString().empty()) ? bytes.front() == 0xf0 : kind->asString() == "sysex")
    {
        if (bytes.front() != 0xf0 || bytes.back() != 0xf7)
            throw std::invalid_argument ("SysEx request must start with F0 and end with F7");
        for (std::size_t i = 1; i + 1 < bytes.size(); ++i)
            if (bytes[i] > 127) throw std::invalid_argument ("SysEx request data byte outside 0-127");
    }
    return bytes;
}
}
