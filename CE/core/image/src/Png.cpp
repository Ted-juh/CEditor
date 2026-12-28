// PNG (ISO/IEC 15948): every colour type and bit depth, PLTE and tRNS, Adam7 interlacing.
// Chunk CRCs are not checked; the zlib stream checks itself well enough for pictures.

#include "Common.h"

#include <array>
#include <cstring>

namespace ci
{
namespace
{

std::uint32_t be32 (const std::uint8_t* p) noexcept
{
    return (std::uint32_t (p[0]) << 24) | (std::uint32_t (p[1]) << 16) | (std::uint32_t (p[2]) << 8) | p[3];
}

int paeth (int a, int b, int c) noexcept
{
    const int p = a + b - c;
    const int pa = p > a ? p - a : a - p;
    const int pb = p > b ? p - b : b - p;
    const int pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    return pb <= pc ? b : c;
}

// Undoes one row's filter in place. prior is the row above, already unfiltered (zeros for the first).
bool unfilter (int type, std::uint8_t* row, const std::uint8_t* prior, std::size_t length, std::size_t bpp) noexcept
{
    switch (type)
    {
        case 0: return true;
        case 1: for (std::size_t i = bpp; i < length; ++i) row[i] = std::uint8_t (row[i] + row[i - bpp]); return true;
        case 2: for (std::size_t i = 0; i < length; ++i) row[i] = std::uint8_t (row[i] + prior[i]); return true;
        case 3:
            for (std::size_t i = 0; i < length; ++i)
                row[i] = std::uint8_t (row[i] + (((i >= bpp ? row[i - bpp] : 0) + prior[i]) >> 1));
            return true;
        case 4:
            for (std::size_t i = 0; i < length; ++i)
                row[i] = std::uint8_t (row[i] + paeth (i >= bpp ? row[i - bpp] : 0, prior[i], i >= bpp ? prior[i - bpp] : 0));
            return true;
        default: return false;
    }
}

} // namespace

Decoded decodePng (const std::uint8_t* data, std::size_t size, const Limits& limits)
{
    using detail::failure;
    static constexpr std::uint8_t signature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (size < 8 || std::memcmp (data, signature, 8) != 0)
        return failure ("This is not a PNG file.");

    std::uint32_t width = 0, height = 0;
    int depth = 0, colour = -1, interlace = 0;
    std::array<std::array<std::uint8_t, 4>, 256> palette {};
    for (auto& entry : palette) entry = { 0, 0, 0, 255 };
    int paletteSize = 0;
    bool hasKey = false;
    std::uint16_t key[3] = {};                  // tRNS for grey and RGB: the one transparent colour
    std::vector<std::uint8_t> compressed;
    bool seenHeader = false;

    for (std::size_t pos = 8; pos + 12 <= size;)
    {
        const auto length = be32 (data + pos);
        const auto* type = data + pos + 4;
        const auto* body = data + pos + 8;
        if (length > size - pos - 12)
            return failure ("A PNG chunk runs past the end of the file.");
        pos += 12 + std::size_t (length);

        if (std::memcmp (type, "IHDR", 4) == 0)
        {
            if (length < 13) return failure ("The PNG header is too short.");
            width = be32 (body);
            height = be32 (body + 4);
            depth = body[8];
            colour = body[9];
            interlace = body[12];
            if (body[10] != 0 || body[11] != 0 || interlace > 1)
                return failure ("The PNG uses a compression, filter or interlace method that does not exist.");
            const bool fits = (colour == 0 && (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16))
                           || (colour == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8))
                           || ((colour == 2 || colour == 4 || colour == 6) && (depth == 8 || depth == 16));
            if (! fits) return failure ("The PNG's colour type and bit depth do not go together.");
            if (auto why = detail::sizeProblem (width, height, limits); ! why.empty()) return failure (why);
            seenHeader = true;
        }
        else if (! seenHeader)
            return failure ("The PNG does not start with its header.");
        else if (std::memcmp (type, "PLTE", 4) == 0)
        {
            if (length % 3 != 0 || length > 768) return failure ("The PNG's palette is damaged.");
            paletteSize = int (length / 3);
            for (int i = 0; i < paletteSize; ++i)
                palette[std::size_t (i)] = { body[i * 3], body[i * 3 + 1], body[i * 3 + 2], 255 };
        }
        else if (std::memcmp (type, "tRNS", 4) == 0)
        {
            if (colour == 3)
                for (std::uint32_t i = 0; i < length && i < 256; ++i) palette[i][3] = body[i];
            else if (colour == 0 && length >= 2)
                { hasKey = true; key[0] = std::uint16_t ((body[0] << 8) | body[1]); }
            else if (colour == 2 && length >= 6)
            {
                hasKey = true;
                for (int c = 0; c < 3; ++c) key[c] = std::uint16_t ((body[c * 2] << 8) | body[c * 2 + 1]);
            }
        }
        else if (std::memcmp (type, "IDAT", 4) == 0)
            compressed.insert (compressed.end(), body, body + length);
        else if (std::memcmp (type, "IEND", 4) == 0)
            break;
        else if ((type[0] & 0x20) == 0)
            return failure ("The PNG needs a chunk this reader does not know: " + std::string (reinterpret_cast<const char*> (type), 4) + ".");
    }

    if (! seenHeader) return failure ("The PNG has no header.");
    if (compressed.empty()) return failure ("The PNG has no picture data.");
    if (colour == 3 && paletteSize == 0) return failure ("The PNG has no palette.");

    const int channels = colour == 0 ? 1 : colour == 2 ? 3 : colour == 3 ? 1 : colour == 4 ? 2 : 4;
    const std::size_t bitsPerPixel = std::size_t (channels) * std::size_t (depth);
    const std::size_t bpp = std::max<std::size_t> (1, bitsPerPixel / 8);

    // The passes: one for a plain picture, Adam7's seven for an interlaced one.
    struct Pass { int x0, y0, dx, dy; };
    static constexpr Pass plain[1] = { { 0, 0, 1, 1 } };
    static constexpr Pass adam7[7] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 },
                                       { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 } };
    const Pass* passes = interlace ? adam7 : plain;
    const int passCount = interlace ? 7 : 1;

    std::size_t expected = 0;
    for (int p = 0; p < passCount; ++p)
    {
        const std::size_t pw = (width + std::size_t (passes[p].dx - passes[p].x0 - 1)) / std::size_t (passes[p].dx);
        const std::size_t ph = (height + std::size_t (passes[p].dy - passes[p].y0 - 1)) / std::size_t (passes[p].dy);
        if (pw && ph) expected += ph * (1 + (pw * bitsPerPixel + 7) / 8);
    }

    std::vector<std::uint8_t> raw;
    std::string why;
    // A little room past the size: some writers leave a few bytes over, which other readers ignore.
    if (! inflateZlib (compressed.data(), compressed.size(), raw, expected + 65536, why))
        return failure ("The PNG's data could not be read: " + why);
    if (raw.size() < expected)
        return failure ("The PNG's data ends early.");

    Decoded result;
    result.image = detail::blankImage (int (width), int (height));
    auto& out = result.image.rgba;
    const int maxSample = (1 << depth) - 1;

    std::size_t at = 0;
    for (int p = 0; p < passCount; ++p)
    {
        const auto& pass = passes[p];
        const std::size_t pw = (width + std::size_t (pass.dx - pass.x0 - 1)) / std::size_t (pass.dx);
        const std::size_t ph = (height + std::size_t (pass.dy - pass.y0 - 1)) / std::size_t (pass.dy);
        if (pw == 0 || ph == 0) continue;
        const std::size_t rowBytes = (pw * bitsPerPixel + 7) / 8;
        std::vector<std::uint8_t> prior (rowBytes, 0);

        for (std::size_t y = 0; y < ph; ++y)
        {
            const int filter = raw[at];
            std::uint8_t* row = raw.data() + at + 1;
            at += 1 + rowBytes;
            if (! unfilter (filter, row, prior.data(), rowBytes, bpp))
                return failure ("The PNG has a row with an unknown filter.");

            // One sample of the row: pixel i, channel c, at the file's depth.
            const auto sample = [&] (std::size_t i, int c) -> int
            {
                const std::size_t index = i * std::size_t (channels) + std::size_t (c);
                if (depth == 8) return row[index];
                if (depth == 16) return (row[index * 2] << 8) | row[index * 2 + 1];
                const std::size_t bit = index * std::size_t (depth);
                return (row[bit / 8] >> (8 - depth - int (bit % 8))) & maxSample;
            };
            const auto to8 = [&] (int v) -> std::uint8_t
            {
                if (depth == 16) return std::uint8_t (v >> 8);
                if (depth == 8) return std::uint8_t (v);
                return std::uint8_t (v * 255 / maxSample);
            };

            const std::size_t outY = std::size_t (pass.y0) + y * std::size_t (pass.dy);
            for (std::size_t x = 0; x < pw; ++x)
            {
                const std::size_t outX = std::size_t (pass.x0) + x * std::size_t (pass.dx);
                std::uint8_t* px = out.data() + (outY * width + outX) * 4;
                switch (colour)
                {
                    case 0:
                    {
                        const int g = sample (x, 0);
                        px[0] = px[1] = px[2] = to8 (g);
                        px[3] = hasKey && g == key[0] ? 0 : 255;
                        break;
                    }
                    case 2:
                    {
                        const int r = sample (x, 0), g = sample (x, 1), b = sample (x, 2);
                        px[0] = to8 (r); px[1] = to8 (g); px[2] = to8 (b);
                        px[3] = hasKey && r == key[0] && g == key[1] && b == key[2] ? 0 : 255;
                        break;
                    }
                    case 3:
                    {
                        const int index = sample (x, 0);
                        if (index >= paletteSize) return failure ("The PNG uses a colour its palette does not have.");
                        std::memcpy (px, palette[std::size_t (index)].data(), 4);
                        break;
                    }
                    case 4:
                        px[0] = px[1] = px[2] = to8 (sample (x, 0));
                        px[3] = to8 (sample (x, 1));
                        break;
                    default:
                        for (int c = 0; c < 4; ++c) px[c] = to8 (sample (x, c));
                        break;
                }
            }
            std::memcpy (prior.data(), row, rowBytes);
        }
    }
    return result;
}

} // namespace ci
