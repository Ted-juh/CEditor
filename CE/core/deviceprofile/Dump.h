#pragma once
#include <cv/Value.h>
#include <span>
#include <cstdint>

namespace conspire::device
{
// Decode a full dump or an addressed Roland DT1 update. Only a full dump sets a nonempty matchedId.
cv::Object dumpValues (const cv::Object& profile, std::span<const std::uint8_t> message, std::string* matchedId = nullptr);
}
