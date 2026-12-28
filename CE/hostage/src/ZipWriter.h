#pragma once

// ZipWriter — the smallest zip that every unzip reads: each entry stored as it is (method 0, no
// compression), its CRC-32 worked out here, and the central directory at the end. Written for
// the support bundle (ported: the old framework's zip builder deflated text; stored entries are
// bigger and read the same). No Zip64, so the whole archive stays under 4 GB and 65,535 entries;
// finish() says so rather than writing a broken file.

#include <cstdint>
#include <string>
#include <string_view>

namespace conspire::host
{

class ZipWriter
{
public:
    /** Adds one entry. `name` is the path inside the zip, '/' between folders, in UTF-8.
        `msSince1970` is its time (the zip keeps it in local time, to two seconds). */
    void add (std::string_view name, std::string_view bytes, std::int64_t msSince1970);

    /** The archive. Empty, with `error` set, when it is too big for a plain zip. */
    std::string finish (std::string& error);

    int size() const { return entries; }

    /** CRC-32 (the zip and PNG polynomial, 0xEDB88320 reflected). */
    static std::uint32_t crc32 (std::string_view bytes, std::uint32_t crc = 0);

private:
    std::string body, directory;
    int entries = 0;
    bool tooBig = false;
};

} // namespace conspire::host
