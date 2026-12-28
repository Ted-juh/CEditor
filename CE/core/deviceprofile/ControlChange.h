#pragma once
#include <cv/Value.h>
#include <array>
#include <cstdint>
#include <vector>

namespace conspire::device
{
using ControlChange = std::array<std::uint8_t, 3>;

// Message boundaries matter for paired CCs and parameter number transactions.
std::vector<ControlChange> controlChanges (const cv::Object& profile, const cv::Object& parameter,
                                           const cv::Object& recipe, const cv::Value& input);
}
