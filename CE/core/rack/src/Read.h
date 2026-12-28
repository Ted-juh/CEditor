// Read.h — the clamp-on-read helpers the model's parsers share (private to cr_rack).
//
// They read a saved value the way the old rack did: a missing key or a value of the wrong kind
// gives the default, a number is clamped into range, a whole number reads truncated.

#pragma once

#include <cv/Value.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>

namespace cr::read
{

inline const cv::Value* field (const cv::Value& parent, const char* key)
{
    return parent.isObject() ? parent.find (key) : nullptr;
}

inline bool has (const cv::Value& parent, const char* key) { return field (parent, key) != nullptr; }

inline std::optional<double> numberOf (const cv::Value* v)
{
    if (v == nullptr) return std::nullopt;
    if (v->isNumber()) return v->asNumber();
    if (v->isBool()) return v->asBool() ? 1.0 : 0.0;
    if (v->isString())
    {
        const auto& s = v->asString();
        char* end = nullptr;
        const double d = std::strtod (s.c_str(), &end);
        return end != s.c_str() ? std::optional<double> (d) : std::optional<double> (0.0);
    }
    return std::nullopt;
}

inline double number (const cv::Value& parent, const char* key, double def)
{
    return numberOf (field (parent, key)).value_or (def);
}

inline int integer (const cv::Value& parent, const char* key, int def, int lo, int hi)
{
    const auto d = number (parent, key, def);
    const auto i = std::isfinite (d) ? (long long) std::trunc (std::clamp (d, -2.0e18, 2.0e18)) : (long long) def;
    return (int) std::clamp<long long> (i, lo, hi);
}

inline float real (const cv::Value& parent, const char* key, float def, float lo, float hi)
{
    const auto d = (float) number (parent, key, def);
    return std::isnan (d) ? std::clamp (def, lo, hi) : std::clamp (d, lo, hi);
}

inline bool boolean (const cv::Value& parent, const char* key, bool def)
{
    const auto* v = field (parent, key);
    if (v == nullptr || v->isNull()) return def;
    if (v->isBool()) return v->asBool();
    if (v->isNumber()) return v->asNumber() != 0.0;
    if (v->isString()) return v->asString() == "true" || v->asString() == "1";
    return def;
}

inline std::string text (const cv::Value& v)
{
    if (v.isString()) return v.asString();
    if (v.isInt()) return std::to_string (v.asInt());
    if (v.isBool()) return v.asBool() ? "true" : "false";
    return {};
}

inline std::string text (const cv::Value& parent, const char* key, const std::string& def = {})
{
    const auto* v = field (parent, key);
    return v != nullptr && ! v->isNull() ? text (*v) : def;
}

inline const cv::Array* array (const cv::Value& parent, const char* key)
{
    const auto* v = field (parent, key);
    return v != nullptr && v->isArray() ? &v->asArray() : nullptr;
}

inline std::string trimmed (std::string s, std::size_t maxLength)
{
    const auto first = s.find_first_not_of (" \t\r\n");
    const auto last = s.find_last_not_of (" \t\r\n");
    s = first == std::string::npos ? std::string() : s.substr (first, last - first + 1);
    // At most maxLength characters, cut between UTF-8 sequences.
    std::size_t characters = 0, at = 0;
    for (; at < s.size(); ++at)
        if ((static_cast<unsigned char> (s[at]) & 0xc0) != 0x80 && characters++ == maxLength)
            break;
    s.resize (at);
    return s;
}

} // namespace cr::read
