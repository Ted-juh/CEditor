#pragma once

#include <cv/Value.h>
#include <filesystem>
#include <functional>
#include <span>
#include <cstdint>
#include <optional>
#include <string>

namespace informant
{
class MessageQueue;
using StashSender = std::function<std::string (std::span<const uint8_t>)>;

std::optional<cv::Value> handleStash (const std::string& command,
                                      const cv::Value& argument,
                                      const std::filesystem::path& dataFolder,
                                      const MessageQueue& queue, const StashSender& send = {});
}
