#pragma once

// Reading the page's arguments and writing answers, on our own value type (CE/core/value). The page
// sends JSON; a member that is missing or of another type reads as the fallback, never as an error.

#include <cv/Json.h>
#include <cv/Value.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace informant::json
{
inline const cv::Value& member (const cv::Value& v, std::string_view key)
{
    static const cv::Value nothing;
    const auto* m = v.find (key);
    return m != nullptr ? *m : nothing;
}

inline std::string text (const cv::Value& v, std::string_view key, std::string fallback = {})
{
    const auto& m = member (v, key);
    return m.isString() ? m.asString() : fallback;
}

inline bool flag (const cv::Value& v, std::string_view key, bool fallback = false)
{
    const auto& m = member (v, key);
    return m.isBool() ? m.asBool() : fallback;
}

/** A whole number; a decimal one is cut to its whole part, as a page's number may arrive either way. */
inline std::int64_t whole (const cv::Value& v, std::int64_t fallback)
{
    if (v.isInt()) return v.asInt();
    if (v.isDouble())
    {
        // Outside int64's range (or NaN) the cast is undefined; such a number is no whole number.
        const double d = v.asDouble();
        if (d >= -0x1p63 && d < 0x1p63) return static_cast<std::int64_t> (d);
    }
    return fallback;
}

inline std::int64_t whole (const cv::Value& v, std::string_view key, std::int64_t fallback)
{
    return whole (member (v, key), fallback);
}

inline cv::Value error (std::string message) { return cv::Object { { "error", std::move (message) } }; }

/** JSON text, with NaN and infinity written as null, as the page's JSON.stringify would. */
inline std::string toText (const cv::Value& v, bool pretty = false)
{
    cv::WriteOptions options;
    options.pretty = pretty;
    options.nonFinite = cv::WriteOptions::NonFinite::null;
    return cv::write (v, options);
}
}
