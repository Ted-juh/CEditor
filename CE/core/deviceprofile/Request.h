#pragma once
#include <cv/Value.h>
#include <cstdint>
#include <vector>

namespace conspire::device
{
// Encode an already selected request. Caller-supplied values override profile defaults.
std::vector<std::uint8_t> requestBytes (const cv::Object& profile, const cv::Object& request,
                                        const cv::Object& overrides = {});
}
