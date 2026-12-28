// Inflate (RFC 1951) inside a zlib wrapper (RFC 1950), our own. Codes are read through a table
// indexed by the next 15 bits, so a symbol is one look-up.

#include "ci/Image.h"

#include <array>
#include <algorithm>

namespace ci
{
namespace
{

struct BitReader
{
    const std::uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;
    std::uint64_t bits = 0;
    int count = 0;
    std::size_t padded = 0;          // bytes made up past the end

    void fill() noexcept
    {
        while (count <= 56)
        {
            std::uint64_t byte = 0;
            if (pos < size) byte = data[pos++];
            else ++padded;
            bits |= byte << count;
            count += 8;
        }
    }

    std::uint32_t peek (int n) noexcept
    {
        if (count < n) fill();
        return std::uint32_t (bits & ((std::uint64_t (1) << n) - 1));
    }

    void drop (int n) noexcept { bits >>= n; count -= n; }

    std::uint32_t take (int n) noexcept
    {
        if (n == 0) return 0;
        const auto v = peek (n);
        drop (n);
        return v;
    }

    // Read past the real end: the stream is cut short.
    bool overrun() const noexcept { return padded * 8 > std::size_t (count); }

    void alignToByte() noexcept { drop (count % 8); }
};

// A Huffman code as a table: index = next 15 bits, entry = symbol << 4 | length (0 = no code).
struct Code
{
    std::vector<std::uint16_t> table = std::vector<std::uint16_t> (1u << 15, 0);

    bool build (const std::uint8_t* lengths, int n)
    {
        std::array<int, 16> counts {};
        for (int i = 0; i < n; ++i) ++counts[lengths[i]];
        counts[0] = 0;
        std::array<int, 16> next {};
        int code = 0, left = 1;
        for (int len = 1; len < 16; ++len)
        {
            left = left * 2 - counts[std::size_t (len)];
            if (left < 0) return false;          // more codes than fit
            code = (code + counts[std::size_t (len - 1)]) << 1;
            next[std::size_t (len)] = code;
        }
        std::fill (table.begin(), table.end(), std::uint16_t (0));
        for (int s = 0; s < n; ++s)
        {
            const int len = lengths[s];
            if (len == 0) continue;
            const int c = next[std::size_t (len)]++;
            int reversed = 0;
            for (int b = 0; b < len; ++b)
                reversed |= ((c >> b) & 1) << (len - 1 - b);
            const auto entry = std::uint16_t ((s << 4) | len);
            for (int i = reversed; i < (1 << 15); i += 1 << len)
                table[std::size_t (i)] = entry;
        }
        return true;
    }

    // -1 when the bits are no code.
    int decode (BitReader& in) const noexcept
    {
        const auto entry = table[in.peek (15)];
        const int len = entry & 15;
        if (len == 0) return -1;
        in.drop (len);
        return entry >> 4;
    }
};

constexpr std::uint16_t lengthBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                           35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
constexpr std::uint8_t lengthExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                           3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
constexpr std::uint16_t distBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                         257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                         8193, 12289, 16385, 24577 };
constexpr std::uint8_t distExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                         7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

} // namespace

bool inflateZlib (const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& out,
                  std::size_t maxOutput, std::string& error)
{
    out.clear();
    if (size < 2 || (data[0] & 15) != 8 || (data[0] >> 4) > 7 || ((data[0] << 8) | data[1]) % 31 != 0)
        { error = "The compressed data has no zlib header."; return false; }
    if (data[1] & 0x20)
        { error = "The compressed data asks for a preset dictionary."; return false; }

    // The Adler-32 after the data is not checked: a picture that inflated whole is used.
    return inflateRaw (data + 2, size - 2, out, maxOutput, error);
}

bool inflateRaw (const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& out,
                 std::size_t maxOutput, std::string& error)
{
    out.clear();
    BitReader in { data, size };
    Code lit, dist;
    const auto tooBig = [&] { error = "The picture's data is larger than its size says."; return false; };

    for (bool last = false; ! last;)
    {
        last = in.take (1) != 0;
        const auto type = in.take (2);

        if (type == 0)
        {
            in.alignToByte();
            const auto len = in.take (16);
            const auto nlen = in.take (16);
            if ((len ^ 0xFFFF) != nlen) { error = "A stored block's length is damaged."; return false; }
            if (out.size() + len > maxOutput) return tooBig();
            for (std::uint32_t i = 0; i < len; ++i)
                out.push_back (std::uint8_t (in.take (8)));
            if (in.overrun()) { error = "The compressed data ends early."; return false; }
            continue;
        }
        if (type == 3) { error = "The compressed data has an unknown block type."; return false; }

        if (type == 1)
        {
            std::uint8_t lengths[288 + 32];
            for (int i = 0; i < 144; ++i) lengths[i] = 8;
            for (int i = 144; i < 256; ++i) lengths[i] = 9;
            for (int i = 256; i < 280; ++i) lengths[i] = 7;
            for (int i = 280; i < 288; ++i) lengths[i] = 8;
            for (int i = 0; i < 32; ++i) lengths[288 + i] = 5;
            lit.build (lengths, 288);
            dist.build (lengths + 288, 32);
        }
        else
        {
            const int nlit = int (in.take (5)) + 257;
            const int ndist = int (in.take (5)) + 1;
            const int nclen = int (in.take (4)) + 4;
            static constexpr std::uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            std::uint8_t clen[19] = {};
            for (int i = 0; i < nclen; ++i) clen[order[i]] = std::uint8_t (in.take (3));
            Code lens;
            if (nlit > 286 || ndist > 30 || ! lens.build (clen, 19))
                { error = "A block's code lengths are damaged."; return false; }

            std::uint8_t lengths[286 + 30] = {};
            for (int i = 0; i < nlit + ndist;)
            {
                const int sym = lens.decode (in);
                if (sym < 0) { error = "A block's code lengths are damaged."; return false; }
                if (sym < 16) { lengths[i++] = std::uint8_t (sym); continue; }
                int repeat = 0;
                std::uint8_t value = 0;
                if (sym == 16)
                {
                    if (i == 0) { error = "A block's code lengths are damaged."; return false; }
                    value = lengths[i - 1];
                    repeat = 3 + int (in.take (2));
                }
                else if (sym == 17) repeat = 3 + int (in.take (3));
                else repeat = 11 + int (in.take (7));
                if (i + repeat > nlit + ndist) { error = "A block's code lengths are damaged."; return false; }
                while (repeat-- > 0) lengths[i++] = value;
            }
            if (lengths[256] == 0 || ! lit.build (lengths, nlit) || ! dist.build (lengths + nlit, ndist))
                { error = "A block's codes are damaged."; return false; }
        }

        for (;;)
        {
            const int sym = lit.decode (in);
            if (sym < 0 || in.overrun()) { error = "The compressed data is damaged or ends early."; return false; }
            if (sym < 256)
            {
                if (out.size() >= maxOutput) return tooBig();
                out.push_back (std::uint8_t (sym));
                continue;
            }
            if (sym == 256) break;
            const int li = sym - 257;
            if (li >= 29) { error = "The compressed data has a bad length."; return false; }
            const std::size_t length = lengthBase[li] + in.take (lengthExtra[li]);
            const int di = dist.decode (in);
            if (di < 0 || di >= 30) { error = "The compressed data has a bad distance."; return false; }
            const std::size_t distance = distBase[di] + in.take (distExtra[di]);
            if (distance > out.size()) { error = "The compressed data points before its start."; return false; }
            if (out.size() + length > maxOutput) return tooBig();
            const std::size_t from = out.size() - distance;
            for (std::size_t k = 0; k < length; ++k)
            {
                const auto byte = out[from + k];   // copied first: push_back may move the buffer
                out.push_back (byte);
            }
        }
    }
    return true;
}

} // namespace ci
