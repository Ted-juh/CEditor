#include "cb/Environment.h"
#include "cb/Files.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <io.h>
 #include <share.h>
 #include <shlobj.h>
#elif defined(__APPLE__)
 #include <mach-o/dyld.h>
 #include <cerrno>
 #include <fcntl.h>
 #include <sys/stat.h>
 #include <unistd.h>
#else
 #include <cerrno>
 #include <fcntl.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace cb
{

fs::path pathFromUtf8 (std::string_view utf8)
{
    return fs::path (std::u8string (reinterpret_cast<const char8_t*> (utf8.data()), utf8.size()));
}

std::string utf8FromPath (const fs::path& path)
{
    const auto u8 = path.u8string();
    return std::string (reinterpret_cast<const char*> (u8.data()), u8.size());
}

fs::path pathFromEnvironment (const char* name)
{
   #if defined(_WIN32)
    // Read wide: the ANSI form loses any character outside the code page.
    const std::wstring wide (name, name + std::char_traits<char>::length (name));
    if (const auto value = environment (wide.c_str()); value && ! value->empty())
        return fs::path (*value);
   #else
    if (const char* value = std::getenv (name); value != nullptr && *value != 0)
        return pathFromUtf8 (value);
   #endif
    return {};
}

fs::path dataFolder (std::string_view program, const char* overrideVariable)
{
    if (overrideVariable != nullptr)
        if (auto overridden = pathFromEnvironment (overrideVariable); ! overridden.empty())
            return overridden;

    const auto company = pathFromUtf8 ("Modus Operandi");
    const auto name = pathFromUtf8 (program);

   #if defined(_WIN32)
    PWSTR roaming = nullptr;
    fs::path base;
    if (SUCCEEDED (SHGetKnownFolderPath (FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
        base = fs::path (roaming);
    CoTaskMemFree (roaming);
    if (base.empty())
        base = pathFromEnvironment ("APPDATA");
    return base / company / name;
   #elif defined(__APPLE__)
    return pathFromEnvironment ("HOME") / "Library" / "Application Support" / company / name;
   #else
    if (auto xdg = pathFromEnvironment ("XDG_CONFIG_HOME"); ! xdg.empty())
        return xdg / company / name;
    return pathFromEnvironment ("HOME") / ".config" / company / name;
   #endif
}

fs::path profilesFolder()
{
    return dataFolder ("Profiles");
}

fs::path programFolder() { return programFile().parent_path(); }

fs::path programFile()
{
   #if defined(_WIN32)
    std::wstring buffer (32768, L'\0');
    const auto length = GetModuleFileNameW (nullptr, buffer.data(), DWORD (buffer.size()));
    buffer.resize (length);
    return fs::path (buffer);
   #elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath (nullptr, &size);
    std::string buffer (size, '\0');
    if (_NSGetExecutablePath (buffer.data(), &size) != 0)
        return {};
    std::error_code error;
    return fs::canonical (fs::path (buffer.c_str()), error);
   #else
    std::error_code error;
    return fs::read_symlink ("/proc/self/exe", error);
   #endif
}

namespace
{
    // The C runtime's own open, with the path as the system spells it: wide on Windows, where a
    // stream opened from a path can lose letters outside the system code page with some compilers.
    std::FILE* openFile (const fs::path& file, bool write)
    {
       #if defined(_WIN32)
        // Shared, as fopen opens it: _wfopen_s would lock the file against the other programs.
        return _wfsopen (file.c_str(), write ? L"wb" : L"rb", _SH_DENYNO);
       #else
        return std::fopen (file.c_str(), write ? "wb" : "rb");
       #endif
    }
}

std::optional<std::string> readFile (const fs::path& file)
{
    auto* in = openFile (file, false);
    if (in == nullptr)
        return std::nullopt;
    std::string bytes;
    std::array<char, 65536> block;
    for (;;)
    {
        const auto got = std::fread (block.data(), 1, block.size(), in);
        bytes.append (block.data(), got);
        if (got < block.size())
            break;
    }
    const bool failed = std::ferror (in) != 0;
    std::fclose (in);
    if (failed)
        return std::nullopt;
    return bytes;
}

bool writeFileAtomically (const fs::path& file, std::string_view contents)
{
    std::error_code error;
    if (file.has_parent_path())
        fs::create_directories (file.parent_path(), error);

    static thread_local std::mt19937_64 random { std::random_device{}() };
    auto temporary = file;
    temporary += pathFromUtf8 (".writing-" + std::to_string (random() % 1000000000ULL));

    {
        auto* out = openFile (temporary, true);
        if (out == nullptr)
            return false;
        bool written = std::fwrite (contents.data(), 1, contents.size(), out) == contents.size();
        // The bytes must be on the disk before the new name points at them, or a power cut just
        // after the rename can leave the file there and empty.
        written = written && std::fflush (out) == 0;
       #if defined(_WIN32)
        if (written) _commit (_fileno (out)); // as far as the drive allows: some network drives refuse
       #else
        // A file system that cannot sync says EINVAL or ENOTSUP; any other failure is a failed write.
        if (written && ::fsync (fileno (out)) != 0 && errno != EINVAL && errno != ENOTSUP)
            written = false;
       #endif
        const bool closed = std::fclose (out) == 0;
        if (! written || ! closed)
        {
            fs::remove (temporary, error);
            return false;
        }
    }

   #if defined(_WIN32)
    // MoveFileExW replaces the old file in one step, where rename() would refuse an existing one.
    // It fails while another program has the old file open without allowing its removal: a virus
    // scanner, the indexer, another of our programs reading it. They let go within moments, so try
    // a few times before giving up.
    for (int attempt = 0;; ++attempt)
    {
        if (MoveFileExW (temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;
        const DWORD why = GetLastError();
        const bool inUse = why == ERROR_SHARING_VIOLATION || why == ERROR_ACCESS_DENIED || why == ERROR_LOCK_VIOLATION;
        if (! inUse || attempt >= 4)
            break;
        Sleep (30);
    }
    fs::remove (temporary, error);
    return false;
   #else
    fs::rename (temporary, file, error);
    if (error)
    {
        fs::remove (temporary, error);
        return false;
    }
    // The new name is kept in the folder, so the folder goes to the disk too. Where that cannot be
    // done the file is still written, as it was before.
    const auto folder = file.has_parent_path() ? file.parent_path() : fs::path (".");
    if (const int fd = ::open (folder.c_str(), O_RDONLY); fd >= 0)
    {
        ::fsync (fd);
        ::close (fd);
    }
    return true;
   #endif
}

std::optional<std::string> modifiedTimeIso (const fs::path& file)
{
   #if defined(_WIN32)
    std::error_code error;
    const auto when = fs::last_write_time (file, error);
    if (error)
        return std::nullopt;
    const auto system = std::chrono::clock_cast<std::chrono::system_clock> (when);
   #else
    // Asked of the system itself: Apple's older libraries have no clock_cast to turn a
    // file's time into the system clock's.
    struct stat info {};
    if (::stat (file.c_str(), &info) != 0)
        return std::nullopt;
    #if defined(__APPLE__)
    const auto& changed = info.st_mtimespec;
    #else
    const auto& changed = info.st_mtim;
    #endif
    const std::chrono::system_clock::time_point system (std::chrono::duration_cast<std::chrono::system_clock::duration> (
        std::chrono::seconds (changed.tv_sec) + std::chrono::nanoseconds (changed.tv_nsec)));
   #endif
    const auto ms = std::chrono::floor<std::chrono::milliseconds> (system);
    const auto seconds = std::chrono::floor<std::chrono::seconds> (ms);
    const auto t = std::chrono::system_clock::to_time_t (seconds);

    std::tm utc {};
   #if defined(_WIN32)
    gmtime_s (&utc, &t);
   #else
    gmtime_r (&t, &utc);
   #endif
    std::array<char, 96> text {};
    std::snprintf (text.data(), text.size(), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                   utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec,
                   int ((ms - seconds).count()));
    return std::string (text.data());
}

namespace
{
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}

std::string toBase64 (std::string_view bytes)
{
    std::string out;
    out.reserve ((bytes.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 3 <= bytes.size(); i += 3)
    {
        const auto n = (std::uint32_t (std::uint8_t (bytes[i])) << 16) | (std::uint32_t (std::uint8_t (bytes[i + 1])) << 8)
                       | std::uint32_t (std::uint8_t (bytes[i + 2]));
        out += alphabet[(n >> 18) & 63];
        out += alphabet[(n >> 12) & 63];
        out += alphabet[(n >> 6) & 63];
        out += alphabet[n & 63];
    }
    const auto rest = bytes.size() - i;
    if (rest == 1)
    {
        const auto n = std::uint32_t (std::uint8_t (bytes[i])) << 16;
        out += alphabet[(n >> 18) & 63];
        out += alphabet[(n >> 12) & 63];
        out += "==";
    }
    else if (rest == 2)
    {
        const auto n = (std::uint32_t (std::uint8_t (bytes[i])) << 16) | (std::uint32_t (std::uint8_t (bytes[i + 1])) << 8);
        out += alphabet[(n >> 18) & 63];
        out += alphabet[(n >> 12) & 63];
        out += alphabet[(n >> 6) & 63];
        out += '=';
    }
    return out;
}

std::optional<std::string> fromBase64 (std::string_view text)
{
    auto value = [] (char c) -> int
    {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };

    if (text.size() % 4 != 0)
        return std::nullopt;

    std::string out;
    out.reserve (text.size() / 4 * 3);
    for (std::size_t i = 0; i < text.size(); i += 4)
    {
        const bool last = (i + 4 == text.size());
        int v[4];
        int padding = 0;
        for (int k = 0; k < 4; ++k)
        {
            const char c = text[i + std::size_t (k)];
            if (c == '=' && last && k >= 2)
            {
                v[k] = 0;
                ++padding;
                continue;
            }
            if (padding > 0)
                return std::nullopt; // a character after padding
            v[k] = value (c);
            if (v[k] < 0)
                return std::nullopt;
        }
        const auto n = (std::uint32_t (v[0]) << 18) | (std::uint32_t (v[1]) << 12) | (std::uint32_t (v[2]) << 6) | std::uint32_t (v[3]);
        out += char ((n >> 16) & 0xFF);
        if (padding < 2) out += char ((n >> 8) & 0xFF);
        if (padding < 1) out += char (n & 0xFF);
    }
    return out;
}

std::string lowerExtension (const fs::path& file)
{
    auto ext = utf8FromPath (file.extension());
    if (! ext.empty() && ext[0] == '.')
        ext.erase (0, 1);
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z')
            c = char (c - 'A' + 'a');
    return ext;
}

} // namespace cb
