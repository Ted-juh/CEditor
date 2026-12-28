#pragma once
#include "Wire.h"
#include <span>

namespace conspire::device::wire
{
using View = std::span<const Byte>;

inline std::int64_t integer (const cv::Object& object, std::string_view key, std::int64_t fallback = 0)
{
    const auto* field = object.find (key);
    return field ? field->asInt() : fallback;
}

inline std::string_view text (const cv::Object& object, std::string_view key, std::string_view fallback = {})
{
    const auto* field = object.find (key);
    return field ? std::string_view (field->asString()) : fallback;
}

inline View slice (View bytes, std::size_t offset, std::size_t length)
{
    if (offset > bytes.size() || length > bytes.size() - offset) throw Error ("Truncated MIDI field");
    return bytes.subspan (offset, length);
}

Bytes pattern (const cv::Object& profile, const cv::Value* field);
cv::Value decode (const cv::Object& parameter, const cv::Value* codec, View bytes);
}
