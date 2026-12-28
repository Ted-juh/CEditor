// Picks the decoder by the file's first bytes, not its name.

#include "ci/Image.h"
#include "Common.h"

#include <cstring>

namespace ci
{

std::string_view formatOf (const std::uint8_t* data, std::size_t size) noexcept
{
    static constexpr std::uint8_t png[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (size >= 8 && std::memcmp (data, png, 8) == 0) return "png";
    if (size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) return "jpeg";
    if (size >= 6 && (std::memcmp (data, "GIF87a", 6) == 0 || std::memcmp (data, "GIF89a", 6) == 0)) return "gif";
    return {};
}

Decoded decode (const std::uint8_t* data, std::size_t size, const Limits& limits)
{
    const auto format = formatOf (data, size);
    if (format == "png") return decodePng (data, size, limits);
    if (format == "jpeg") return decodeJpeg (data, size, limits);
    if (format == "gif") return decodeGif (data, size, limits);
    return detail::failure ("This is not a PNG, JPEG or GIF picture.");
}

} // namespace ci
