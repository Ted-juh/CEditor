#include "ZipWriter.h"

#include <array>
#include <ctime>

namespace conspire::host
{

namespace
{
    void put16 (std::string& out, std::uint32_t v)
    {
        out += static_cast<char> (v & 0xff);
        out += static_cast<char> ((v >> 8) & 0xff);
    }

    void put32 (std::string& out, std::uint32_t v)
    {
        put16 (out, v & 0xffff);
        put16 (out, v >> 16);
    }

    // MS-DOS time and date, as a zip stores them: local time, seconds halved, years from 1980.
    void dosTime (std::int64_t ms, std::uint32_t& time, std::uint32_t& date)
    {
        const auto seconds = static_cast<std::time_t> (ms >= 0 ? ms / 1000 : (ms - 999) / 1000);
        std::tm tm {};
       #if defined (_WIN32)
        localtime_s (&tm, &seconds);
       #else
        localtime_r (&seconds, &tm);
       #endif
        const int year = tm.tm_year + 1900 < 1980 ? 1980 : tm.tm_year + 1900;
        time = static_cast<std::uint32_t> ((tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2));
        date = static_cast<std::uint32_t> (((year - 1980) << 9) | ((tm.tm_mon + 1) << 5) | tm.tm_mday);
    }
}

std::uint32_t ZipWriter::crc32 (std::string_view bytes, std::uint32_t crc)
{
    static const auto table = []
    {
        std::array<std::uint32_t, 256> t {};
        for (std::uint32_t n = 0; n < 256; ++n)
        {
            auto c = n;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[n] = c;
        }
        return t;
    }();

    crc = ~crc;
    for (const auto b : bytes)
        crc = table[(crc ^ static_cast<std::uint8_t> (b)) & 0xff] ^ (crc >> 8);
    return ~crc;
}

void ZipWriter::add (std::string_view name, std::string_view bytes, std::int64_t msSince1970)
{
    if (body.size() + bytes.size() + name.size() + 30 > 0xffffffffull || name.size() > 0xffff || entries >= 0xffff)
    {
        tooBig = true;
        return;
    }

    std::uint32_t time = 0, date = 0;
    dosTime (msSince1970, time, date);
    const auto crc = crc32 (bytes);
    const auto offset = static_cast<std::uint32_t> (body.size());
    const auto length = static_cast<std::uint32_t> (bytes.size());
    constexpr std::uint32_t version = 20, utf8Names = 0x0800, stored = 0;

    put32 (body, 0x04034b50);       // local file header
    put16 (body, version);
    put16 (body, utf8Names);
    put16 (body, stored);
    put16 (body, time);
    put16 (body, date);
    put32 (body, crc);
    put32 (body, length);           // compressed size: stored, so the same
    put32 (body, length);
    put16 (body, static_cast<std::uint32_t> (name.size()));
    put16 (body, 0);                // no extra field
    body += name;
    body += bytes;

    put32 (directory, 0x02014b50);  // central directory header
    put16 (directory, version);     // made by
    put16 (directory, version);     // needed
    put16 (directory, utf8Names);
    put16 (directory, stored);
    put16 (directory, time);
    put16 (directory, date);
    put32 (directory, crc);
    put32 (directory, length);
    put32 (directory, length);
    put16 (directory, static_cast<std::uint32_t> (name.size()));
    put16 (directory, 0);           // extra
    put16 (directory, 0);           // comment
    put16 (directory, 0);           // disk
    put16 (directory, 0);           // internal attributes
    put32 (directory, 0);           // external attributes
    put32 (directory, offset);
    directory += name;
    ++entries;
}

std::string ZipWriter::finish (std::string& error)
{
    if (tooBig || body.size() + directory.size() > 0xffffffffull)
    {
        error = "The support bundle is too big for a zip without Zip64.";
        return {};
    }

    std::string out;
    out.reserve (body.size() + directory.size() + 22);
    out += body;
    out += directory;
    put32 (out, 0x06054b50);        // end of central directory
    put16 (out, 0);
    put16 (out, 0);
    put16 (out, static_cast<std::uint32_t> (entries));
    put16 (out, static_cast<std::uint32_t> (entries));
    put32 (out, static_cast<std::uint32_t> (directory.size()));
    put32 (out, static_cast<std::uint32_t> (body.size()));
    put16 (out, 0);                 // no comment
    return out;
}

} // namespace conspire::host
