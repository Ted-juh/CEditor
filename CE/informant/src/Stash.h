#pragma once

#include <choc/containers/choc_Value.h>
#include <filesystem>
#include <optional>
#include <string>

namespace informant
{
class MessageQueue;

std::optional<choc::value::Value> handleStash (const std::string& command,
                                                const choc::value::ValueView& argument,
                                                const std::filesystem::path& dataFolder,
                                                const MessageQueue& queue);
}
