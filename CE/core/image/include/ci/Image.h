#pragma once
//
// ci/Image.h — reads PNG, JPEG and GIF pictures into 8-bit RGBA pixels, with no framework and no
// outside decoder: the inflate, the JPEG decoder and the LZW are our own.
//
//   ci::Decoded d = ci::decode (bytes, size);
//   if (d.ok()) use d.image.width, d.image.height, d.image.rgba
//   else        show d.error
//
// What it reads:
//   PNG   every colour type and bit depth, palette and tRNS transparency, interlaced or not.
//         16-bit samples keep their high byte. Gamma and colour profiles are ignored.
//   JPEG  baseline and progressive Huffman, grey, YCbCr, RGB and Adobe CMYK/YCCK, any sampling,
//         restart markers. Not: arithmetic coding, lossless, 12-bit. EXIF rotation is ignored.
//   GIF   the first frame, placed on the logical screen; transparency and interlacing.
//
// A picture larger than the limits is refused before anything big is allocated.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ci
{

// width × height pixels, four bytes each (red, green, blue, alpha), rows top to bottom.
struct Image
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;

    bool isValid() const noexcept
    {
        return width > 0 && height > 0 && rgba.size() == std::size_t (width) * std::size_t (height) * 4;
    }
};

struct Limits
{
    int maxSide = 16384;                         // pixels on either side
    std::uint64_t maxPixels = 64ull * 1024 * 1024; // width × height
};

struct Decoded
{
    Image image;
    std::string error;                           // empty when it worked

    bool ok() const noexcept { return error.empty() && image.isValid(); }
};

// Which format the bytes start like: "png", "jpeg", "gif", or empty.
std::string_view formatOf (const std::uint8_t* data, std::size_t size) noexcept;

// Decodes a whole picture file held in memory.
Decoded decode (const std::uint8_t* data, std::size_t size, const Limits& limits = {});

inline Decoded decode (std::string_view bytes, const Limits& limits = {})
{
    return decode (reinterpret_cast<const std::uint8_t*> (bytes.data()), bytes.size(), limits);
}

// One format each, for callers who already know it.
Decoded decodePng (const std::uint8_t* data, std::size_t size, const Limits& limits = {});
Decoded decodeJpeg (const std::uint8_t* data, std::size_t size, const Limits& limits = {});
Decoded decodeGif (const std::uint8_t* data, std::size_t size, const Limits& limits = {});

// zlib inflate (RFC 1950 around RFC 1951), as PNG uses it. Stops with an error past maxOutput.
bool inflateZlib (const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& out,
                  std::size_t maxOutput, std::string& error);

// The same without the zlib wrapper: a bare deflate stream (RFC 1951), as a plug-in's own state
// may hold one.
bool inflateRaw (const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& out,
                 std::size_t maxOutput, std::string& error);

} // namespace ci
