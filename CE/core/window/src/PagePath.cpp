// cw/PagePath.h: a page's request, as a file inside the folder the program serves.

#include "cw/PagePath.h"

#include <algorithm>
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

// The path with its %xx decoded, or nothing when an escape is broken or decodes to a character
// no file name of ours holds (a NUL, a backslash; on Windows a colon, which names a drive or a
// file's other stream).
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

    auto baseEnd = base.end();
    if (baseEnd != base.begin() && std::prev (baseEnd)->empty())
        --baseEnd;   // a root written with a slash at its end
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
    return ! origin.empty() && origin == originOf (url);
}

} // namespace cw
