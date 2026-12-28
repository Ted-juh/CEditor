// GIF (87a and 89a): the first frame, drawn on the logical screen. What the frame does not cover
// is transparent. The graphic control extension before it gives the transparent colour.

#include "Common.h"

#include <array>
#include <cstring>

namespace ci
{

Decoded decodeGif (const std::uint8_t* data, std::size_t size, const Limits& limits)
{
    using detail::failure;
    if (size < 13 || (std::memcmp (data, "GIF87a", 6) != 0 && std::memcmp (data, "GIF89a", 6) != 0))
        return failure ("This is not a GIF file.");

    const auto le16 = [&] (std::size_t at) { return int (data[at] | (data[at + 1] << 8)); };
    int screenWidth = le16 (6), screenHeight = le16 (8);
    const int flags = data[10];
    std::size_t pos = 13;

    std::array<std::array<std::uint8_t, 3>, 256> globalColours {};
    int globalCount = 0;
    if (flags & 0x80)
    {
        globalCount = 2 << (flags & 7);
        if (pos + std::size_t (globalCount) * 3 > size) return failure ("The GIF's colour table is cut short.");
        for (int i = 0; i < globalCount; ++i)
            globalColours[std::size_t (i)] = { data[pos + std::size_t (i) * 3], data[pos + std::size_t (i) * 3 + 1], data[pos + std::size_t (i) * 3 + 2] };
        pos += std::size_t (globalCount) * 3;
    }

    int transparent = -1;
    while (pos < size)
    {
        const int kind = data[pos++];
        if (kind == 0x3B) break;                                     // trailer
        if (kind == 0x21)                                            // extension
        {
            if (pos >= size) break;
            const int label = data[pos++];
            bool first = true;
            while (pos < size && data[pos] != 0)
            {
                const std::size_t n = data[pos];
                if (pos + 1 + n > size) return failure ("The GIF is cut short.");
                if (first && label == 0xF9 && n >= 4)
                    transparent = (data[pos + 1] & 1) ? data[pos + 4] : -1;
                first = false;
                pos += 1 + n;
            }
            ++pos;
            continue;
        }
        if (kind != 0x2C) return failure ("The GIF has a block this reader does not know.");

        // The first image: where it sits, its colours, and its LZW data.
        if (pos + 9 > size) return failure ("The GIF is cut short.");
        const int left = le16 (pos), top = le16 (pos + 2), w = le16 (pos + 4), h = le16 (pos + 6);
        const int imageFlags = data[pos + 8];
        pos += 9;
        if (screenWidth == 0 || screenHeight == 0) { screenWidth = left + w; screenHeight = top + h; }
        if (auto why = detail::sizeProblem (std::uint64_t (screenWidth), std::uint64_t (screenHeight), limits); ! why.empty())
            return failure (why);
        if (auto why = detail::sizeProblem (std::uint64_t (w), std::uint64_t (h), limits); ! why.empty())
            return failure (why);

        auto colours = globalColours;
        int colourCount = globalCount;
        if (imageFlags & 0x80)
        {
            colourCount = 2 << (imageFlags & 7);
            if (pos + std::size_t (colourCount) * 3 > size) return failure ("The GIF's colour table is cut short.");
            for (int i = 0; i < colourCount; ++i)
                colours[std::size_t (i)] = { data[pos + std::size_t (i) * 3], data[pos + std::size_t (i) * 3 + 1], data[pos + std::size_t (i) * 3 + 2] };
            pos += std::size_t (colourCount) * 3;
        }
        const bool interlaced = (imageFlags & 0x40) != 0;

        if (pos >= size) return failure ("The GIF is cut short.");
        const int minCodeSize = data[pos++];
        if (minCodeSize < 1 || minCodeSize > 11) return failure ("The GIF's code size is damaged.");

        // The data sub-blocks, joined.
        std::vector<std::uint8_t> packed;
        while (pos < size && data[pos] != 0)
        {
            const std::size_t n = data[pos];
            const std::size_t take = std::min (n, size - pos - 1);
            packed.insert (packed.end(), data + pos + 1, data + pos + 1 + take);
            pos += 1 + n;
        }

        // LZW, codes least significant bit first, the table up to 4096 entries. Each entry is a
        // prefix code and its last byte; a string is written backwards from its end.
        const std::size_t pixelCount = std::size_t (w) * std::size_t (h);
        std::vector<std::uint8_t> indices;
        indices.reserve (pixelCount);
        std::vector<std::uint16_t> prefix (4096);
        std::vector<std::uint8_t> suffix (4096), firstByte (4096);
        std::vector<std::uint16_t> lengths (4096);
        const int clear = 1 << minCodeSize, end = clear + 1;
        int codeSize = minCodeSize + 1, next = clear + 2, previous = -1;
        for (int i = 0; i < clear; ++i) { suffix[std::size_t (i)] = firstByte[std::size_t (i)] = std::uint8_t (i); lengths[std::size_t (i)] = 1; }

        std::uint32_t bits = 0;
        int count = 0;
        std::size_t at = 0;
        std::vector<std::uint8_t> run (4096);
        while (indices.size() < pixelCount)
        {
            while (count < codeSize && at < packed.size()) { bits |= std::uint32_t (packed[at++]) << count; count += 8; }
            if (count < codeSize) break;                             // data ran out: keep what there is
            const int code = int (bits & ((1u << codeSize) - 1));
            bits >>= codeSize;
            count -= codeSize;

            if (code == clear) { codeSize = minCodeSize + 1; next = clear + 2; previous = -1; continue; }
            if (code == end) break;

            if (previous < 0)
            {
                if (code >= clear) break;                            // damaged: no string yet
            }
            else if (code < next)
            {
                if (next < 4096)
                {
                    prefix[std::size_t (next)] = std::uint16_t (previous);
                    suffix[std::size_t (next)] = firstByte[std::size_t (code)];
                    firstByte[std::size_t (next)] = firstByte[std::size_t (previous)];
                    lengths[std::size_t (next)] = std::uint16_t (lengths[std::size_t (previous)] + 1);
                    ++next;
                }
            }
            else if (code == next && next < 4096)
            {
                // The string not yet in the table: the previous one plus its own first byte.
                prefix[std::size_t (next)] = std::uint16_t (previous);
                suffix[std::size_t (next)] = firstByte[std::size_t (previous)];
                firstByte[std::size_t (next)] = firstByte[std::size_t (previous)];
                lengths[std::size_t (next)] = std::uint16_t (lengths[std::size_t (previous)] + 1);
                ++next;
            }
            else break;                                              // damaged

            const int length = lengths[std::size_t (code)];
            for (int i = length - 1, c = code; i >= 0; --i, c = prefix[std::size_t (c)])
                run[std::size_t (i)] = suffix[std::size_t (c)];
            for (int i = 0; i < length && indices.size() < pixelCount; ++i) indices.push_back (run[std::size_t (i)]);
            previous = code;
            if (next == (1 << codeSize) && codeSize < 12) ++codeSize;
        }
        if (indices.empty()) return failure ("The GIF's picture data is damaged.");
        indices.resize (pixelCount, std::uint8_t (transparent >= 0 ? transparent : 0));

        Decoded result;
        result.image = detail::blankImage (screenWidth, screenHeight);
        auto& out = result.image.rgba;

        // An interlaced frame's rows come in four passes: every 8th from 0, every 8th from 4,
        // every 4th from 2, every 2nd from 1.
        std::vector<int> rowOrder;
        rowOrder.reserve (std::size_t (h));
        if (interlaced)
        {
            static constexpr int starts[4] = { 0, 4, 2, 1 }, steps[4] = { 8, 8, 4, 2 };
            for (int p = 0; p < 4; ++p)
                for (int y = starts[p]; y < h; y += steps[p]) rowOrder.push_back (y);
        }
        else
            for (int y = 0; y < h; ++y) rowOrder.push_back (y);

        for (int row = 0; row < h; ++row)
        {
            const int y = top + rowOrder[std::size_t (row)];
            if (y >= screenHeight) continue;
            for (int x = 0; x < w; ++x)
            {
                const int sx = left + x;
                if (sx >= screenWidth) continue;
                const int index = indices[std::size_t (row) * std::size_t (w) + std::size_t (x)];
                if (index == transparent || index >= colourCount) continue;   // stays clear
                std::uint8_t* px = out.data() + (std::size_t (y) * std::size_t (screenWidth) + std::size_t (sx)) * 4;
                px[0] = colours[std::size_t (index)][0];
                px[1] = colours[std::size_t (index)][1];
                px[2] = colours[std::size_t (index)][2];
                px[3] = 255;
            }
        }
        return result;
    }
    return failure ("The GIF has no picture in it.");
}

} // namespace ci
