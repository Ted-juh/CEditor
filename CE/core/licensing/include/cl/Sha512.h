// cl/Sha512.h — SHA-512 (FIPS 180-4), written here, with no library under it. Ed25519 needs it.

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace cl
{

using Sha512Digest = std::array<std::uint8_t, 64>;

Sha512Digest sha512 (std::string_view bytes);

} // namespace cl
