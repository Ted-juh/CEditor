#pragma once
#include <cv/Value.h>
#include <span>
#include <cstdint>

namespace conspire::device
{
// Decode one complete message. No state is published on failure.
cv::Object dumpValues (const cv::Object& profile, std::span<const std::uint8_t> message, std::string* matchedId = nullptr);
}
