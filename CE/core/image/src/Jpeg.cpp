// JPEG (ITU T.81), Huffman-coded, baseline, extended and progressive, 8-bit samples.
// Every scan's coefficients are kept for the whole picture, so the two kinds share one path:
// the scans fill the coefficients, then each block is dequantised and inverse-transformed, and
// the colours are converted. Chroma is upsampled by taking the nearest sample.

#include "Common.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ci
{
namespace
{

constexpr std::uint8_t zigzag[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
                                      12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
                                      35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                                      58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

// The entropy-coded bits of a scan, most significant first, with the 0xFF 0x00 stuffing taken
// out. At a marker it stops and gives zeros, as the standard says a decoder should.
struct Bits
{
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t pos = 0;
    std::uint32_t buffer = 0;
    int count = 0;
    bool atMarker = false;
    int padding = 0;   // how many zero bits have been given since the data ended

    // True once every bit of the data has been taken and only the zeros after it are left.
    bool usedUp() const noexcept { return padding > 0 && count <= padding; }

    void fill() noexcept
    {
        while (count <= 24)
        {
            std::uint32_t byte = 0;
            bool fromData = false;
            if (! atMarker && pos < size)
            {
                byte = data[pos];
                fromData = true;
                if (byte == 0xFF)
                {
                    if (pos + 1 < size && data[pos + 1] == 0) pos += 2;
                    else { atMarker = true; byte = 0; fromData = false; }
                }
                else ++pos;
            }
            if (! fromData && padding < (1 << 30)) padding += 8;
            buffer |= byte << (24 - count);
            count += 8;
        }
    }

    std::uint32_t peek (int n) noexcept { if (count < n) fill(); return buffer >> (32 - n); }
    void drop (int n) noexcept { buffer <<= n; count -= n; }
    std::uint32_t take (int n) noexcept
    {
        if (n == 0) return 0;
        const auto v = peek (n);
        drop (n);
        return v;
    }

    // A coefficient of s bits, with its sign (T.81 F.2.2.1, "EXTEND").
    int signed_ (int s) noexcept
    {
        if (s == 0) return 0;
        const int v = int (take (s));
        return v < (1 << (s - 1)) ? v - (1 << s) + 1 : v;
    }

    // After a restart interval: forget the bits, step over the RSTn marker.
    void restart() noexcept
    {
        buffer = 0;
        count = 0;
        padding = 0;
        atMarker = false;
        while (pos + 1 < size && ! (data[pos] == 0xFF && data[pos + 1] >= 0xD0 && data[pos + 1] <= 0xD7))
        {
            if (data[pos] == 0xFF && data[pos + 1] != 0 && data[pos + 1] != 0xFF) return;   // some other marker: stop here
            ++pos;
        }
        if (pos + 1 < size) pos += 2;
    }
};

struct Huffman
{
    bool present = false;
    std::array<int, 18> maxCode {};
    std::array<int, 17> valueAt {};
    std::array<int, 17> minCode {};
    std::array<std::uint8_t, 256> values {};
    std::array<std::uint16_t, 512> fast {};     // next 9 bits -> length << 8 | value; 0 = not short

    bool build (const std::uint8_t* counts, const std::uint8_t* symbols, int total)
    {
        if (total > 256) return false;
        std::copy (symbols, symbols + total, values.begin());
        fast.fill (0);
        int code = 0, k = 0;
        for (int len = 1; len <= 16; ++len)
        {
            const int n = counts[len - 1];
            if (code + n > (1 << len)) return false;   // more codes than fit
            minCode[std::size_t (len)] = code;
            valueAt[std::size_t (len)] = k;
            for (int i = 0; i < n; ++i, ++code, ++k)
                if (len <= 9)
                    for (int j = 0; j < (1 << (9 - len)); ++j)
                        fast[std::size_t ((code << (9 - len)) | j)] = std::uint16_t ((len << 8) | values[std::size_t (k)]);
            maxCode[std::size_t (len)] = n ? code - 1 : -1;
            code <<= 1;
        }
        maxCode[17] = 0x7FFFFFFF;
        present = true;
        return true;
    }

    // -1 when the bits are no code.
    int decode (Bits& in) const noexcept
    {
        const auto entry = fast[in.peek (9)];
        if (entry != 0)
        {
            in.drop (entry >> 8);
            return entry & 0xFF;
        }
        int code = 0;
        for (int len = 1; len <= 16; ++len)
        {
            code = (code << 1) | int (in.take (1));
            if (maxCode[std::size_t (len)] >= 0 && code <= maxCode[std::size_t (len)])
                return values[std::size_t (valueAt[std::size_t (len)] + code - minCode[std::size_t (len)])];
        }
        return -1;
    }
};

struct Component
{
    int id = 0, h = 1, v = 1, table = 0;
    int blocksWide = 0, blocksHigh = 0;          // padded to whole MCUs
    int realWide = 0, realHigh = 0;              // the blocks that hold the picture
    std::vector<std::int16_t> coefficients;      // 64 per block, natural order
    std::vector<std::uint8_t> samples;           // after the transform: blocksWide*8 a row
    int prediction = 0;
    int dc = 0, ac = 0;

    std::int16_t* block (int bx, int by) noexcept
    {
        return coefficients.data() + (std::size_t (by) * std::size_t (blocksWide) + std::size_t (bx)) * 64;
    }
};

struct Decoder
{
    Limits limits;
    std::array<std::array<std::uint16_t, 64>, 4> quant {};
    std::array<Huffman, 4> dcTables, acTables;
    std::vector<Component> components;
    int width = 0, height = 0, maxH = 1, maxV = 1, mcusWide = 0, mcusHigh = 0;
    bool frame = false, progressive = false;
    int restartInterval = 0;
    bool adobe = false;
    int adobeTransform = -1;
    int eobRun = 0;
    bool damaged = false;

    // --- one block of one scan -------------------------------------------------------------

    void baseline (Bits& in, Component& c, std::int16_t* coef)
    {
        const int t = dcTables[std::size_t (c.dc)].decode (in);
        if (t < 0 || t > 16) { damaged = true; return; }
        c.prediction += in.signed_ (t);
        coef[0] = std::int16_t (c.prediction);
        const auto& acTable = acTables[std::size_t (c.ac)];
        for (int k = 1; k < 64;)
        {
            const int rs = acTable.decode (in);
            if (rs < 0) { damaged = true; return; }
            const int r = rs >> 4, s = rs & 15;
            if (s == 0)
            {
                if (r != 15) break;
                k += 16;
                continue;
            }
            k += r;
            if (k > 63) { damaged = true; return; }
            coef[zigzag[k]] = std::int16_t (in.signed_ (s));
            ++k;
        }
    }

    void dcFirst (Bits& in, Component& c, std::int16_t* coef, int al)
    {
        const int t = dcTables[std::size_t (c.dc)].decode (in);
        if (t < 0 || t > 16) { damaged = true; return; }
        c.prediction += in.signed_ (t);
        coef[0] = std::int16_t (c.prediction * (1 << al));
    }

    void dcRefine (Bits& in, std::int16_t* coef, int al)
    {
        if (in.take (1)) coef[0] = std::int16_t (coef[0] | (1 << al));
    }

    void acFirst (Bits& in, Component& c, std::int16_t* coef, int ss, int se, int al)
    {
        if (eobRun > 0) { --eobRun; return; }
        const auto& table = acTables[std::size_t (c.ac)];
        for (int k = ss; k <= se;)
        {
            const int rs = table.decode (in);
            if (rs < 0) { damaged = true; return; }
            const int r = rs >> 4, s = rs & 15;
            if (s == 0)
            {
                if (r < 15)
                {
                    eobRun = (1 << r) - 1;
                    if (r) eobRun += int (in.take (r));
                    break;
                }
                k += 16;
                continue;
            }
            k += r;
            if (k > 63) { damaged = true; return; }
            coef[zigzag[k]] = std::int16_t (in.signed_ (s) * (1 << al));
            ++k;
        }
    }

    // The hard one (T.81 G.1.2.3): one correction bit for each coefficient already non-zero,
    // new coefficients of size one placed among the zeros.
    void acRefine (Bits& in, Component& c, std::int16_t* coef, int ss, int se, int al)
    {
        const int plus = 1 << al, minus = -1 * (1 << al);
        const auto correct = [&] (std::int16_t& value)
        {
            if (in.take (1) && (value & plus) == 0)
                value = std::int16_t (value + (value >= 0 ? plus : minus));
        };
        int k = ss;
        if (eobRun == 0)
        {
            const auto& table = acTables[std::size_t (c.ac)];
            for (; k <= se; ++k)
            {
                const int rs = table.decode (in);
                if (rs < 0) { damaged = true; return; }
                int r = rs >> 4;
                int value = 0;
                if ((rs & 15) != 0)
                    value = in.take (1) ? plus : minus;
                else if (r != 15)
                {
                    eobRun = 1 << r;
                    if (r) eobRun += int (in.take (r));
                    break;
                }
                // Walk to the r+1'th zero (or past 16 zeros for ZRL), correcting on the way.
                for (; k <= se; ++k)
                {
                    auto& here = coef[zigzag[k]];
                    if (here != 0) correct (here);
                    else if (--r < 0) break;
                }
                if (value != 0 && k <= se)
                    coef[zigzag[k]] = std::int16_t (value);
            }
        }
        if (eobRun > 0)
        {
            for (; k <= se; ++k)
            {
                auto& here = coef[zigzag[k]];
                if (here != 0) correct (here);
            }
            --eobRun;
        }
    }

    // --- segments ----------------------------------------------------------------------------

    std::string readFrame (const std::uint8_t* p, std::size_t n, bool isProgressive)
    {
        if (frame) return "The JPEG has two frames.";
        if (n < 6) return "The JPEG's frame header is too short.";
        if (p[0] != 8) return "The JPEG uses " + std::to_string (p[0]) + "-bit samples; only 8-bit ones are read.";
        height = (p[1] << 8) | p[2];
        width = (p[3] << 8) | p[4];
        const int count = p[5];
        if (height == 0) return "The JPEG gives its height later (DNL), which this reader does not do.";
        if (auto why = detail::sizeProblem (std::uint64_t (width), std::uint64_t (height), limits); ! why.empty()) return why;
        if (count != 1 && count != 3 && count != 4) return "The JPEG has " + std::to_string (count) + " colour components.";
        if (n < 6 + std::size_t (count) * 3) return "The JPEG's frame header is too short.";
        components.resize (std::size_t (count));
        for (int i = 0; i < count; ++i)
        {
            auto& c = components[std::size_t (i)];
            c.id = p[6 + i * 3];
            c.h = p[7 + i * 3] >> 4;
            c.v = p[7 + i * 3] & 15;
            c.table = p[8 + i * 3];
            if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4 || c.table > 3) return "The JPEG's frame header is damaged.";
            maxH = std::max (maxH, c.h);
            maxV = std::max (maxV, c.v);
        }
        mcusWide = (width + 8 * maxH - 1) / (8 * maxH);
        mcusHigh = (height + 8 * maxV - 1) / (8 * maxV);
        for (auto& c : components)
        {
            c.blocksWide = mcusWide * c.h;
            c.blocksHigh = mcusHigh * c.v;
            c.realWide = ((width * c.h + maxH - 1) / maxH + 7) / 8;
            c.realHigh = ((height * c.v + maxV - 1) / maxV + 7) / 8;
            c.coefficients.assign (std::size_t (c.blocksWide) * std::size_t (c.blocksHigh) * 64, 0);
        }
        progressive = isProgressive;
        frame = true;
        return {};
    }

    std::string readQuant (const std::uint8_t* p, std::size_t n)
    {
        for (std::size_t at = 0; at < n;)
        {
            const int precision = p[at] >> 4, id = p[at] & 15;
            const std::size_t need = 1 + 64 * std::size_t (precision ? 2 : 1);
            if (id > 3 || precision > 1 || at + need > n) return "The JPEG's quantisation table is damaged.";
            for (int k = 0; k < 64; ++k)
                quant[std::size_t (id)][zigzag[k]] = precision ? std::uint16_t ((p[at + 1 + std::size_t (k) * 2] << 8) | p[at + 2 + std::size_t (k) * 2])
                                                              : p[at + 1 + std::size_t (k)];
            at += need;
        }
        return {};
    }

    std::string readHuffman (const std::uint8_t* p, std::size_t n)
    {
        for (std::size_t at = 0; at < n;)
        {
            if (at + 17 > n) return "The JPEG's Huffman table is damaged.";
            const int kind = p[at] >> 4, id = p[at] & 15;
            int total = 0;
            for (int i = 0; i < 16; ++i) total += p[at + 1 + std::size_t (i)];
            if (kind > 1 || id > 3 || at + 17 + std::size_t (total) > n) return "The JPEG's Huffman table is damaged.";
            auto& table = kind == 0 ? dcTables[std::size_t (id)] : acTables[std::size_t (id)];
            if (! table.build (p + at + 1, p + at + 17, total)) return "The JPEG's Huffman table is damaged.";
            at += 17 + std::size_t (total);
        }
        return {};
    }

    // Reads the scan header at p and decodes the entropy-coded data after it. Returns where the
    // data ends (the next marker), or sets why.
    std::size_t readScan (const std::uint8_t* file, std::size_t size, std::size_t header, std::size_t length, std::string& why)
    {
        const std::uint8_t* p = file + header;
        if (! frame) { why = "The JPEG has a scan before its frame header."; return size; }
        const int count = length > 0 ? p[0] : 0;
        if (count < 1 || count > 4 || length < 4 + std::size_t (count) * 2) { why = "The JPEG's scan header is damaged."; return size; }
        std::vector<Component*> inScan;
        for (int i = 0; i < count; ++i)
        {
            const int id = p[1 + i * 2];
            Component* found = nullptr;
            for (auto& c : components)
                if (c.id == id) found = &c;
            if (found == nullptr) { why = "The JPEG's scan names a component it does not have."; return size; }
            found->dc = p[2 + i * 2] >> 4;
            found->ac = p[2 + i * 2] & 15;
            if (found->dc > 3 || found->ac > 3) { why = "The JPEG's scan header is damaged."; return size; }
            inScan.push_back (found);
        }
        const int ss = p[1 + count * 2], se = p[2 + count * 2];
        const int ah = p[3 + count * 2] >> 4, al = p[3 + count * 2] & 15;
        if (progressive)
        {
            if (ss > 63 || se > 63 || ss > se || (ss == 0 && se != 0) || (ss > 0 && count != 1) || al > 13)
                { why = "The JPEG's progressive scan header is damaged."; return size; }
        }
        // Every table the scan will use must be there.
        for (auto* c : inScan)
        {
            const bool needsDc = ! progressive || (ss == 0 && ah == 0);
            const bool needsAc = ! progressive || ss > 0;
            if ((needsDc && ! dcTables[std::size_t (c->dc)].present) || (needsAc && ! acTables[std::size_t (c->ac)].present))
                { why = "The JPEG's scan uses a Huffman table it does not define."; return size; }
            c->prediction = 0;
        }

        Bits in;
        in.data = file;
        in.size = size;
        in.pos = header + length;
        eobRun = 0;

        const auto decodeBlock = [&] (Component& c, int bx, int by)
        {
            if (bx >= c.blocksWide || by >= c.blocksHigh) return;
            auto* coef = c.block (bx, by);
            if (! progressive) baseline (in, c, coef);
            else if (ss == 0) { if (ah == 0) dcFirst (in, c, coef, al); else dcRefine (in, coef, al); }
            else if (ah == 0) acFirst (in, c, coef, ss, se, al);
            else acRefine (in, c, coef, ss, se, al);
        };

        // One component alone goes block by block over the blocks it really has; several go MCU
        // by MCU.
        const bool single = count == 1;
        const int unitsWide = single ? inScan[0]->realWide : mcusWide;
        const int unitsHigh = single ? inScan[0]->realHigh : mcusHigh;
        const long total = long (unitsWide) * long (unitsHigh);
        for (long unit = 0; unit < total && ! damaged; ++unit)
        {
            if (restartInterval > 0 && unit > 0 && unit % restartInterval == 0)
            {
                in.restart();
                eobRun = 0;
                for (auto* c : inScan) c->prediction = 0;
            }
            // No data left and no run of empty blocks to work off: every block from here would be
            // made of the zeros after the data. Without this a scan with no data at all still walks
            // the whole picture, and a small file with many such scans takes minutes. Before a
            // restart marker only the rest of this interval is lost, so skip to where it restarts.
            if (in.usedUp() && eobRun == 0)
            {
                const bool restartNext = restartInterval > 0 && in.pos + 1 < size
                                         && file[in.pos + 1] >= 0xD0 && file[in.pos + 1] <= 0xD7;
                if (! restartNext) break;
                unit += restartInterval - 1 - unit % restartInterval;
                continue;
            }
            const int ux = int (unit % unitsWide), uy = int (unit / unitsWide);
            if (single)
                decodeBlock (*inScan[0], ux, uy);
            else
                for (auto* c : inScan)
                    for (int v = 0; v < c->v; ++v)
                        for (int h = 0; h < c->h; ++h)
                            decodeBlock (*c, ux * c->h + h, uy * c->v + v);
        }
        // A damaged scan keeps what it decoded; the picture is shown as far as it goes.
        damaged = false;

        // Find the marker that ends the data.
        std::size_t at = std::min (in.pos, size);
        while (at + 1 < size && ! (file[at] == 0xFF && file[at + 1] != 0 && (file[at + 1] < 0xD0 || file[at + 1] > 0xD7)))
            ++at;
        return at;
    }

    // --- pixels --------------------------------------------------------------------------------

    void transformAll()
    {
        // cosines[x][u] = C(u)/2 · cos((2x+1)uπ/16)
        float cosines[8][8];
        for (int x = 0; x < 8; ++x)
            for (int u = 0; u < 8; ++u)
                cosines[x][u] = float ((u == 0 ? std::sqrt (0.5) : 1.0) * 0.5 * std::cos ((2 * x + 1) * u * 3.14159265358979323846 / 16));

        for (auto& c : components)
        {
            const auto& q = quant[std::size_t (c.table)];
            const std::size_t stride = std::size_t (c.blocksWide) * 8;
            c.samples.assign (stride * std::size_t (c.blocksHigh) * 8, 0);
            for (int by = 0; by < c.blocksHigh; ++by)
                for (int bx = 0; bx < c.blocksWide; ++bx)
                {
                    const auto* coef = c.block (bx, by);
                    float f[64], rows[64];
                    for (int i = 0; i < 64; ++i) f[i] = float (coef[i]) * float (q[std::size_t (i)]);
                    // Along each row (u -> x), then down each column (v -> y).
                    for (int v = 0; v < 8; ++v)
                        for (int x = 0; x < 8; ++x)
                        {
                            float sum = 0;
                            for (int u = 0; u < 8; ++u) sum += cosines[x][u] * f[v * 8 + u];
                            rows[v * 8 + x] = sum;
                        }
                    std::uint8_t* outBlock = c.samples.data() + std::size_t (by) * 8 * stride + std::size_t (bx) * 8;
                    for (int x = 0; x < 8; ++x)
                        for (int y = 0; y < 8; ++y)
                        {
                            float sum = 0;
                            for (int v = 0; v < 8; ++v) sum += cosines[y][v] * rows[v * 8 + x];
                            const int value = int (std::lround (sum + 128.0f));
                            outBlock[std::size_t (y) * stride + std::size_t (x)] = std::uint8_t (std::clamp (value, 0, 255));
                        }
                }
            c.coefficients = {};
        }
    }

    Image colours()
    {
        Image image = detail::blankImage (width, height);
        const auto clamp8 = [] (float v) { return std::uint8_t (std::clamp (int (std::lround (v)), 0, 255)); };
        const int n = int (components.size());
        bool rgb = false;
        if (n == 3)
            rgb = adobe ? adobeTransform == 0
                        : components[0].id == 'R' && components[1].id == 'G' && components[2].id == 'B';
        const bool ycck = n == 4 && adobe && adobeTransform == 2;

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                int s[4] = {};
                for (int i = 0; i < n; ++i)
                {
                    const auto& c = components[std::size_t (i)];
                    const std::size_t sx = std::size_t (x * c.h / maxH), sy = std::size_t (y * c.v / maxV);
                    s[i] = c.samples[sy * std::size_t (c.blocksWide) * 8 + sx];
                }
                std::uint8_t* px = image.rgba.data() + (std::size_t (y) * std::size_t (width) + std::size_t (x)) * 4;
                px[3] = 255;
                if (n == 1) { px[0] = px[1] = px[2] = std::uint8_t (s[0]); continue; }

                float r = float (s[0]), g = float (s[1]), b = float (s[2]);
                if (! rgb && (n == 3 || ycck))
                {
                    const float yy = float (s[0]), cb = float (s[1]) - 128.0f, cr = float (s[2]) - 128.0f;
                    r = yy + 1.402f * cr;
                    g = yy - 0.344136f * cb - 0.714136f * cr;
                    b = yy + 1.772f * cb;
                }
                if (n == 4)
                {
                    // CMYK. Adobe's files keep it inverted; YCCK turns into that same inverted CMY.
                    float cc = r, mm = g, ye = b;
                    if (ycck) { cc = 255.0f - std::clamp (r, 0.0f, 255.0f); mm = 255.0f - std::clamp (g, 0.0f, 255.0f); ye = 255.0f - std::clamp (b, 0.0f, 255.0f); }
                    const float k = float (s[3]);
                    if (adobe) { r = cc * k / 255.0f; g = mm * k / 255.0f; b = ye * k / 255.0f; }
                    else { r = (255.0f - cc) * (255.0f - k) / 255.0f; g = (255.0f - mm) * (255.0f - k) / 255.0f; b = (255.0f - ye) * (255.0f - k) / 255.0f; }
                }
                px[0] = clamp8 (r); px[1] = clamp8 (g); px[2] = clamp8 (b);
            }
        return image;
    }
};

} // namespace

Decoded decodeJpeg (const std::uint8_t* data, std::size_t size, const Limits& limits)
{
    using detail::failure;
    if (size < 4 || data[0] != 0xFF || data[1] != 0xD8)
        return failure ("This is not a JPEG file.");

    Decoder d;
    d.limits = limits;
    int scans = 0;
    // More scans than any real picture has. Each one may walk every block, so a file of nothing
    // but scan headers must not be let run on.
    constexpr int maxScans = 256;

    for (std::size_t pos = 2; pos < size;)
    {
        if (data[pos] != 0xFF) { ++pos; continue; }          // stray bytes between segments
        while (pos < size && data[pos] == 0xFF) ++pos;        // fill bytes
        if (pos >= size) break;
        const int marker = data[pos++];
        if (marker == 0xD9) break;                             // end of picture
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
        if (pos + 2 > size) break;
        const std::size_t length = (std::size_t (data[pos]) << 8) | data[pos + 1];
        if (length < 2 || pos + length > size) return failure ("A JPEG segment runs past the end of the file.");
        const std::uint8_t* body = data + pos + 2;
        const std::size_t n = length - 2;

        std::string why;
        switch (marker)
        {
            case 0xC0: case 0xC1: why = d.readFrame (body, n, false); break;
            case 0xC2: why = d.readFrame (body, n, true); break;
            case 0xC3: case 0xC5: case 0xC6: case 0xC7: case 0xCB: case 0xCD: case 0xCE: case 0xCF:
                return failure ("The JPEG is lossless or hierarchical, which this reader does not do.");
            case 0xC9: case 0xCA:
                return failure ("The JPEG uses arithmetic coding, which this reader does not do.");
            case 0xC4: why = d.readHuffman (body, n); break;
            case 0xDB: why = d.readQuant (body, n); break;
            case 0xDD:
                if (n >= 2) d.restartInterval = (body[0] << 8) | body[1];
                break;
            case 0xEE:
                if (n >= 12 && body[0] == 'A' && body[1] == 'd' && body[2] == 'o' && body[3] == 'b' && body[4] == 'e')
                    { d.adobe = true; d.adobeTransform = body[11]; }
                break;
            case 0xDA:
            {
                const std::size_t end = d.readScan (data, size, pos + 2, n, why);
                if (! why.empty()) return failure (why);
                if (++scans > maxScans) return failure ("The JPEG has too many scans.");
                pos = end;
                continue;
            }
            default: break;                                    // APPn, comments and the rest
        }
        if (! why.empty()) return failure (why);
        pos += length;
    }

    if (! d.frame) return failure ("The JPEG has no frame header.");
    if (scans == 0) return failure ("The JPEG has no picture data.");
    d.transformAll();
    Decoded result;
    result.image = d.colours();
    return result;
}

} // namespace ci
