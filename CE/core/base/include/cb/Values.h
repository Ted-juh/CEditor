#pragma once
//
// cb/Values.h — the loose reads our programs make of a cv::Value (the scripting runtime first,
// HoSTage since). Header-only; a target that includes it links cv_value.
//
// cv::Value is strict: asInt() of text throws. The scripting code reads what scripts send, which is
// often not the type it wants, and has always read it leniently: a number from text that holds one,
// text from a number, false from nothing. These are those reads, written down once:
//
//   textOf    nothing "", true "1", false "0", whole numbers as digits, decimal numbers as
//             numberText() writes them, text as it is, a list "[Array]", an object "[Object]".
//   doubleOf  numbers as they are, true 1, text by txt::doubleValue ("12abc" 12, "abc" 0), else 0.
//   int64Of   numbers toward zero, text by txt::largeIntValue, true 1, else 0.
//   intOf     int64Of held to 32 bits as a 32-bit integer wraps.
//   boolOf    a number not 0 (NaN is true), text that reads as a whole number not 0 or is "true"
//             or "yes" in any case after trimming, any list or object; else false.
//
// Each of those was measured on the old program's own value type on 2026-12-27, so a script that
// relied on how its values used to read keeps reading them that way.

#include "cb/Text.h"

#include <cv/Json.h>
#include <cv/Value.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace conspire::values
{

using cv::Value;
using txt::StringList;

inline const Value& nothing() { static const Value v; return v; }

/** A decimal number as text: the shortest digits that read back to the same double, with ".0" on a
    whole number, written plainly above 1e-5 and below 1e6 and with an exponent ("1.0e6", "1.5e-6")
    outside it. "nan", "inf" and "-inf" for the three that are not numbers. */
inline std::string numberText (double d)
{
    if (std::isnan (d)) return "nan";
    if (std::isinf (d)) return d > 0 ? "inf" : "-inf";
    if (d == 0.0) return std::signbit (d) ? "-0.0" : "0.0";

    char buffer[64];
    const auto r = std::to_chars (buffer, buffer + sizeof (buffer), d, std::chars_format::scientific);
    std::string sci (buffer, r.ptr);          // d.ddde±xx, shortest digits
    const auto e = sci.find ('e');
    std::string mantissa = sci.substr (0, e);
    const int exponent = std::stoi (sci.substr (e + 1));
    std::string digits;
    for (char c : mantissa) if (c != '.' && c != '-') digits += c;
    const bool negative = d < 0;

    const double magnitude = std::abs (d);
    if (magnitude > 1.0e-5 && magnitude < 1.0e6)
    {
        std::string out;
        if (exponent >= 0)
        {
            const auto intDigits = static_cast<std::size_t> (exponent) + 1;
            if (digits.size() <= intDigits)
                out = digits + std::string (intDigits - digits.size(), '0') + ".0";
            else
                out = digits.substr (0, intDigits) + "." + digits.substr (intDigits);
        }
        else
        {
            out = "0." + std::string (static_cast<std::size_t> (-exponent - 1), '0') + digits;
        }
        return negative ? "-" + out : out;
    }
    std::string out = digits.substr (0, 1) + "." + (digits.size() > 1 ? digits.substr (1) : std::string ("0"))
                      + "e" + std::to_string (exponent);
    return negative ? "-" + out : out;
}

inline std::string textOf (const Value& v)
{
    switch (v.type())
    {
        case Value::Type::null:    return {};
        case Value::Type::boolean: return v.asBool() ? "1" : "0";
        case Value::Type::integer: return std::to_string (v.asInt());
        case Value::Type::decimal: return numberText (v.asDouble());
        case Value::Type::string:  return v.asString();
        case Value::Type::array:   return "[Array]";
        case Value::Type::object:  return "[Object]";
        case Value::Type::binary:  return "[Binary]";
    }
    return {};
}

inline double doubleOf (const Value& v)
{
    switch (v.type())
    {
        case Value::Type::boolean: return v.asBool() ? 1.0 : 0.0;
        case Value::Type::integer: return static_cast<double> (v.asInt());
        case Value::Type::decimal: return v.asDouble();
        case Value::Type::string:  return txt::doubleValue (v.asString());
        default: return 0.0;
    }
}

inline std::int64_t int64Of (const Value& v)
{
    switch (v.type())
    {
        case Value::Type::boolean: return v.asBool() ? 1 : 0;
        case Value::Type::integer: return v.asInt();
        case Value::Type::decimal:
        {
            const double d = v.asDouble();
            if (! (d > -9223372036854775808.0 && d < 9223372036854775808.0)) return std::numeric_limits<std::int64_t>::min();
            return static_cast<std::int64_t> (d);
        }
        case Value::Type::string: return txt::largeIntValue (v.asString());
        default: return 0;
    }
}

inline int intOf (const Value& v)
{
    if (v.isDouble())
    {
        const double d = v.asDouble();
        if (! (d > -2147483649.0 && d < 2147483648.0)) return std::numeric_limits<int>::min();
        return static_cast<int> (d);
    }
    return static_cast<int> (static_cast<std::uint32_t> (static_cast<std::uint64_t> (int64Of (v))));
}

inline bool boolOf (const Value& v)
{
    switch (v.type())
    {
        case Value::Type::boolean: return v.asBool();
        case Value::Type::integer: return v.asInt() != 0;
        case Value::Type::decimal: return v.asDouble() != 0.0;
        case Value::Type::string:
        {
            const auto& s = v.asString();
            if (txt::largeIntValue (s) != 0) return true;
            const auto t = txt::trim (s);
            return txt::equalsIgnoreCase (t, "true") || txt::equalsIgnoreCase (t, "yes");
        }
        case Value::Type::array:
        case Value::Type::object:
        case Value::Type::binary: return true;
        default: return false;
    }
}

// The same reads for a plain number, so that code can read "a number" the same way whatever holds it.
template <typename T, typename = std::enable_if_t<std::is_arithmetic_v<T>>>
inline double doubleOf (T n) { return static_cast<double> (n); }
template <typename T, typename = std::enable_if_t<std::is_arithmetic_v<T>>>
inline int intOf (T n) { return static_cast<int> (n); }
template <typename T, typename = std::enable_if_t<std::is_arithmetic_v<T>>>
inline std::int64_t int64Of (T n) { return static_cast<std::int64_t> (n); }
template <typename T, typename = std::enable_if_t<std::is_arithmetic_v<T>>>
inline bool boolOf (T n) { return n != 0; }

inline bool isNumber (const Value& v) { return v.isInt() || v.isDouble(); }

// --- objects ------------------------------------------------------------------------------------

/** The object a value holds, or nullptr. */
inline const cv::Object* objectOf (const Value& v) { return v.isObject() ? &v.asObject() : nullptr; }
inline cv::Object* objectOf (Value& v) { return v.isObject() ? &v.asObject() : nullptr; }
/** The list a value holds, or nullptr. */
inline const cv::Array* arrayOf (const Value& v) { return v.isArray() ? &v.asArray() : nullptr; }
inline cv::Array* arrayOf (Value& v) { return v.isArray() ? &v.asArray() : nullptr; }
// Not of a temporary: the pointer would outlive what it points into. (The old value type shared
// objects and lists by reference, so code written for it kept such pointers; here they dangle.)
// Hold the value in a variable first.
const cv::Object* objectOf (const Value&&) = delete;
const cv::Array* arrayOf (const Value&&) = delete;

/** A member, or nothing when the key is absent or there is no object. */
inline const Value& prop (const cv::Object* o, std::string_view key)
{
    if (o == nullptr) return nothing();
    const auto* found = o->find (key);
    return found != nullptr ? *found : nothing();
}
inline const Value& prop (const cv::Object& o, std::string_view key) { return prop (&o, key); }
inline const Value& prop (const Value& v, std::string_view key) { return prop (objectOf (v), key); }
/** A member of a temporary, by value, for the same reason. */
inline Value prop (Value&& v, std::string_view key)
{
    if (auto* o = objectOf (v))
        if (auto* found = o->find (key)) return std::move (*found);
    return {};
}

/** A member, or `fallback` when the key is absent or there is no object. */
inline Value propOr (const Value& v, std::string_view key, const Value& fallback = Value())
{
    const auto* o = objectOf (v);
    if (o == nullptr) return fallback;
    const auto* found = o->find (key);
    return found != nullptr ? *found : fallback;
}

inline bool hasProp (const cv::Object* o, std::string_view key) { return o != nullptr && o->contains (key); }
inline bool hasProp (const cv::Object& o, std::string_view key) { return o.contains (key); }
inline bool hasProp (const Value& v, std::string_view key) { return hasProp (objectOf (v), key); }

/** An item of a list, or nothing past its end or when there is no list. */
inline const Value& itemOf (const Value& v, long long i)
{
    const auto* a = arrayOf (v);
    if (a == nullptr || i < 0 || i >= static_cast<long long> (a->size())) return nothing();
    return (*a)[static_cast<std::size_t> (i)];
}
inline Value itemOf (Value&& v, long long i) { return itemOf (static_cast<const Value&> (v), i); }
/** How many items a list holds (0 for anything else). */
inline int sizeOf (const Value& v)
{
    const auto* a = arrayOf (v);
    return a != nullptr ? static_cast<int> (a->size()) : 0;
}

inline Value list (const StringList& items)
{
    cv::Array a;
    a.reserve (items.size());
    for (const auto& s : items) a.emplace_back (s);
    return Value (std::move (a));
}
inline StringList stringsOf (const Value& v)
{
    StringList out;
    if (const auto* a = arrayOf (v)) for (const auto& item : *a) out.push_back (textOf (item));
    return out;
}

// --- JSON ---------------------------------------------------------------------------------------

/** JSON, on one line. Infinity and NaN are written null; binary data is left out as null. */
inline std::string toJson (const Value& v)
{
    cv::WriteOptions o;
    o.nonFinite = cv::WriteOptions::NonFinite::null;
    o.binary = cv::WriteOptions::Binary::null;
    try { return cv::write (v, o); }
    catch (const std::exception&) { return "null"; }
}
/** JSON read, or nothing when the text is not JSON. */
inline Value fromJson (std::string_view text)
{
    try { return cv::parse (text); }
    catch (const std::exception&) { return {}; }
}

// --- loose equality -------------------------------------------------------------------------------

/** Equal as the scripting code has always compared two values: numbers (and true/false as 1/0) by
    value, whatever kind they are; text by its bytes; a number and text by the number the text reads
    as; lists item by item; nothing equals only nothing. */
inline bool looselyEqual (const Value& a, const Value& b)
{
    if (a.isNull() || b.isNull()) return a.isNull() && b.isNull();
    const bool an = isNumber (a) || a.isBool(), bn = isNumber (b) || b.isBool();
    if (a.isString() && b.isString()) return a.asString() == b.asString();
    if (an && bn) return doubleOf (a) == doubleOf (b);
    if ((an && b.isString()) || (a.isString() && bn)) return doubleOf (a) == doubleOf (b);
    if (a.isArray() && b.isArray())
    {
        const auto& x = a.asArray(); const auto& y = b.asArray();
        if (x.size() != y.size()) return false;
        for (std::size_t i = 0; i < x.size(); ++i) if (! looselyEqual (x[i], y[i])) return false;
        return true;
    }
    return a == b;
}

// --- small things the code reaches for ----------------------------------------------------------

template <typename T>
inline T clampTo (T lo, T hi, T v) { return v < lo ? lo : (hi < v ? hi : v); }

inline int roundToInt (double d) { return static_cast<int> (std::lround (d)); }

template <typename T>
inline void appendAll (std::vector<T>& to, const std::vector<T>& from) { to.insert (to.end(), from.begin(), from.end()); }

template <typename... Ts>
inline void unused (const Ts&...) {}

} // namespace conspire::values

// The scripting runtime had these first and reads them as its own.
namespace conspire::scripting { using namespace conspire::values; }
