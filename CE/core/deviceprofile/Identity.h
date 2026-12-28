#pragma once
#include <span>
#include <cv/Value.h>
#include <array>
#include <cstdint>

namespace conspire::device
{
// Universal non-real-time identity request, including both SysEx delimiters.
// The service must validate the profile before scheduling the request.
std::array<std::uint8_t, 6> identityRequestBytes (const cv::Object& profile);
cv::Object identityReply (const cv::Object& profile, std::span<const std::uint8_t> bytes);
}
