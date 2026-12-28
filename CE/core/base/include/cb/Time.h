#pragma once
//
// cb/Time.h — the clock readings and time texts our programs use, on <chrono> and the C library.
//
//   nowMs()         milliseconds since 1970 (UTC), the wall clock: what a file or a record keeps.
//   counterMs()     milliseconds since this process first asked, as a double, from a steady clock:
//                   what a timeout, an interval or a hold is measured by. It never goes back, and
//                   its zero means nothing, so only differences between two readings are read.
//   counterMs32()   the same, whole milliseconds that wrap at 2^32 (about 49 days); for code that
//                   keeps a uint32 stamp and compares by subtraction.
//   formatted()     a wall-clock time in local time through strftime ("%Y%m%d-%H%M%S").
//   iso8601()       a wall-clock time as "2026-12-28T13:05:09.123Z" (UTC) or with the local offset.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

namespace cb
{

inline std::int64_t nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds> (system_clock::now().time_since_epoch()).count();
}

inline double counterMs()
{
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return duration<double, std::milli> (steady_clock::now() - start).count();
}

inline std::uint32_t counterMs32()
{
    return static_cast<std::uint32_t> (static_cast<std::uint64_t> (counterMs()));
}

namespace detail
{
    inline std::tm brokenDown (std::int64_t msSince1970, bool local)
    {
        const auto seconds = static_cast<std::time_t> (msSince1970 >= 0 ? msSince1970 / 1000
                                                                         : (msSince1970 - 999) / 1000);
        std::tm out {};
       #if defined (_WIN32)
        if (local) localtime_s (&out, &seconds); else gmtime_s (&out, &seconds);
       #else
        if (local) localtime_r (&seconds, &out); else gmtime_r (&seconds, &out);
       #endif
        return out;
    }
}

/** strftime over a wall-clock time, in local time unless `local` is false. */
inline std::string formatted (std::int64_t msSince1970, const char* format, bool local = true)
{
    const auto tm = detail::brokenDown (msSince1970, local);
    char buffer[256];
    const auto n = std::strftime (buffer, sizeof (buffer), format, &tm);
    return std::string (buffer, n);
}

/** "2026-12-28T13:05:09.123Z" with `utc`; otherwise local time and its offset, "+01:00". */
inline std::string iso8601 (std::int64_t msSince1970, bool utc = true)
{
    const auto tm = detail::brokenDown (msSince1970, ! utc);
    const auto millis = static_cast<int> (((msSince1970 % 1000) + 1000) % 1000);
    char buffer[64];
    std::snprintf (buffer, sizeof (buffer), "%04d-%02d-%02dT%02d:%02d:%02d.%03d",
                   tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, millis);
    std::string out (buffer);
    if (utc)
        return out + "Z";

    // The local offset: local broken-down time read back as if it were UTC, minus the instant.
    auto asUtc = tm;
   #if defined (_WIN32)
    const auto localSeconds = _mkgmtime (&asUtc);
   #else
    const auto localSeconds = timegm (&asUtc);
   #endif
    const auto offsetMinutes = static_cast<long> ((static_cast<std::int64_t> (localSeconds)
                                                   - (msSince1970 >= 0 ? msSince1970 / 1000 : (msSince1970 - 999) / 1000)) / 60);
    const auto sign = offsetMinutes < 0 ? '-' : '+';
    const auto magnitude = offsetMinutes < 0 ? -offsetMinutes : offsetMinutes;
    std::snprintf (buffer, sizeof (buffer), "%c%02ld:%02ld", sign, magnitude / 60, magnitude % 60);
    return out + buffer;
}

} // namespace cb
