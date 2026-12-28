// cl/Sha256.h — SHA-256 (FIPS 180-4), written here, with no library under it.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace cl
{

using Sha256Digest = std::array<std::uint8_t, 32>;

Sha256Digest sha256 (std::string_view bytes);
std::string sha256Hex (std::string_view bytes); // 64 lower-case hex digits

} // namespace cl
