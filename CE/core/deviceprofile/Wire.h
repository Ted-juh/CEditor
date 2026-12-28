#pragma once
#include <cv/Value.h>
#include <vector>
#include <cstdint>
#include <cmath>
#include <stdexcept>

namespace conspire::device::wire
{
using Byte = std::uint8_t;
using Error = std::invalid_argument;

inline const cv::Value& required (const cv::Object& obj, std::string_view key)
{
    if (auto* v = obj.find (key)) return *v;
    throw Error ("Missing " + std::string (key));
}

inline double number (const cv::Object& obj, std::string_view key, double fallback)
{
    const auto* v = obj.find (key);
    return v ? v->asNumber() : fallback;
}

inline Byte dataByte (std::int64_t n)
{
    if (n < 0 || n > 127) throw Error ("MIDI data byte outside 0-127");
    return static_cast<Byte> (n);
}

using Bytes = std::vector<Byte>;
Bytes encode (const cv::Object& parameter, const cv::Value& input);
Bytes parseHex (std::string_view text);
}
