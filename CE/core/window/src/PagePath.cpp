// cw/PagePath.h: a page's request, as a file inside the folder the program serves.

#include "cw/PagePath.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <system_error>

namespace cw
{

namespace
{
int hexDigit (char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Whether the bytes are well-formed UTF-8: no stray or missing continuation byte, no character
// written longer than it need be, no half of a surrogate pair and nothing past U+10FFFF.
bool validUtf8 (std::u8string_view text)
{
    for (std::size_t i = 0; i < text.size();)
    {
        const unsigned lead = static_cast<unsigned char> (text[i]);
        std::size_t more = 0;
        std::uint32_t c = lead, smallest = 0;
        if (lead < 0x80) { ++i; continue; }
        else if ((lead & 0xe0) == 0xc0) { more = 1; c = lead & 0x1f; smallest = 0x80; }
        else if ((lead & 0xf0) == 0xe0) { more = 2; c = lead & 0x0f; smallest = 0x800; }
        else if ((lead & 0xf8) == 0xf0) { more = 3; c = lead & 0x07; smallest = 0x10000; }
        else return false;
        if (text.size() - i <= more)
            return false;
        for (std::size_t k = 1; k <= more; ++k)
        {
            const unsigned next = static_cast<unsigned char> (text[i + k]);
            if ((next & 0xc0) != 0x80)
                return false;
            c = (c << 6) | (next & 0x3f);
        }
        if (c < smallest || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
            return false;
        i += more + 1;
    }
    return true;
}

// The path with its %xx decoded, or nothing when an escape is broken, decodes to a character
// no file name of ours holds (a NUL, a backslash; on Windows a colon, which names a drive or a
// file's other stream), or leaves text that is not UTF-8 ("%FF"): a path cannot be made from
// that, and on Windows making one throws.
std::optional<std::u8string> decoded (std::string_view text)
{
    std::u8string out;
    out.reserve (text.size());
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        char c = text[i];
        if (c == '%')
        {
            if (i + 2 >= text.size())
                return {};
            const int high = hexDigit (text[i + 1]), low = hexDigit (text[i + 2]);
            if (high < 0 || low < 0)
                return {};
            c = static_cast<char> (high * 16 + low);
            i += 2;
        }
        if (c == '\0' || c == '\\')
            return {};
       #if defined(_WIN32)
        if (c == ':')
            return {};
       #endif
        out.push_back (static_cast<char8_t> (static_cast<unsigned char> (c)));
    }
    if (! validUtf8 (out))
        return {};
    return out;
}
} // namespace

std::optional<std::filesystem::path> fileUnderRoot (const std::filesystem::path& root, std::string_view requestPath)
{
    namespace fs = std::filesystem;
    if (root.empty())
        return {};

    // The query and the fragment are the page's own business. Cut before decoding: an encoded
    // "?" is part of a name.
    if (auto end = requestPath.find_first_of ("?#"); end != std::string_view::npos)
        requestPath = requestPath.substr (0, end);
    // One slash starts every request. A second would make the rest absolute, and `root / rest`
    // would then be `rest` alone: that is refused below, not tidied away.
    if (! requestPath.empty() && requestPath.front() == '/')
        requestPath.remove_prefix (1);

    const auto text = decoded (requestPath);
    if (! text || text->empty())
        return {};

    const fs::path relative (*text);
    if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
        return {};
    for (const auto& part : relative)
        if (part == "..")
            return {};

    // What the names say is not yet where they lead (a link inside the folder may point out of
    // it), so compare the places themselves. weakly_canonical: the file need not exist.
    std::error_code error;
    const auto base = fs::weakly_canonical (root, error);
    if (error)
        return {};
    const auto file = fs::weakly_canonical (base / relative, error);
    if (error)
        return {};

    // A root written with a slash at its end has an empty name last. The iterator's own --, not
    // std::prev: MSVC calls a path's iterator an input iterator, and refuses to go back with it.
    auto baseEnd = base.end();
    if (baseEnd != base.begin())
        if (auto last = baseEnd; (--last)->empty())
            baseEnd = last;
    const auto [inBase, inFile] = std::mismatch (base.begin(), baseEnd, file.begin(), file.end());
    if (inBase != baseEnd || inFile == file.end())
        return {};
    return file;
}

namespace
{
// "scheme://host:port" of an address, or "" when it has no host.
std::string_view originOf (std::string_view url)
{
    const auto scheme = url.find ("://");
    if (scheme == std::string_view::npos || scheme == 0)
        return {};
    const auto host = scheme + 3;
    auto end = url.find_first_of ("/?#", host);
    if (end == std::string_view::npos)
        end = url.size();
    // "user@host" would let an address read as one host and go to another.
    if (end == host || url.substr (host, end - host).find ('@') != std::string_view::npos)
        return {};
    return url.substr (0, end);
}
} // namespace

bool sameOrigin (const std::string& base, const std::string& url)
{
    const auto origin = originOf (base);
    // "blob:http://localhost:5173/<id>" is a file the server's own page made, to save (<a download>).
    std::string_view address (url);
    if (address.rfind ("blob:", 0) == 0)
        address.remove_prefix (5);
    return ! origin.empty() && origin == originOf (address);
}

} // namespace cw
