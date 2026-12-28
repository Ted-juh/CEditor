// Compat.h — what the model's parsers and writers read through (private to cr_rack).
//
// The document code reads a saved property, with a fallback, and converts it the way the old
// rack did: a missing property gives the fallback, a number given as text reads as the number,
// a fraction read as a whole number is truncated. Prop is that read; Obj is an object being
// written, property by property, in the order the old code wrote them.

#pragma once

#include <cb/Text.h>
#include <cb/Uuid.h>
#include <cb/Values.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace conspire::compat
{
using namespace conspire::values;

/** Text read out of a document, with the old string methods the parsers chain on it. */
struct Str : std::string
{
    Str() = default;
    Str (std::string s) : std::string (std::move (s)) {}
    Str (const char* s) : std::string (s) {}
    Str trim() const                                { return txt::trim (*this); }
    Str trimStart() const                           { return txt::trimStart (*this); }
    Str toLowerCase() const                         { return txt::toLowerCase (*this); }
    Str substring (long long a, long long b = -1) const { return txt::substring (*this, a, b); }
    bool isEmpty() const                            { return empty(); }
    bool isNotEmpty() const                         { return ! empty(); }
    bool containsAnyOf (std::string_view chars) const { return txt::containsAnyOf (*this, chars); }
    bool contains (std::string_view part) const     { return txt::contains (*this, part); }
    bool containsIgnoreCase (std::string_view part) const { return txt::containsIgnoreCase (*this, part); }
    bool startsWith (std::string_view p) const      { return txt::startsWith (*this, p); }
    bool endsWith (std::string_view p) const        { return txt::endsWith (*this, p); }
    bool equalsIgnoreCase (std::string_view p) const { return txt::equalsIgnoreCase (*this, p); }
    int getIntValue() const                         { return txt::intValue (*this); }
    double getDoubleValue() const                   { return txt::doubleValue (*this); }
    Str toUpperCase() const                         { return txt::toUpperCase (*this); }
    Str upToFirstOccurrenceOf (std::string_view s, bool inc, bool ic) const { return txt::upToFirstOccurrenceOf (*this, s, inc, ic); }
    Str fromFirstOccurrenceOf (std::string_view s, bool inc, bool ic) const { return txt::fromFirstOccurrenceOf (*this, s, inc, ic); }
    Str retainCharacters (std::string_view keep) const
    {
        std::string out;
        for (char c : *this) if (keep.find (c) != std::string_view::npos) out += c;
        return out;
    }
    Str removeCharacters (std::string_view drop) const
    {
        std::string out;
        for (char c : *this) if (drop.find (c) == std::string_view::npos) out += c;
        return out;
    }
};

inline Str textStr (const cv::Value& v) { return textOf (v); }

/** One property of a saved object, read with a fallback. */
class Prop
{
public:
    Prop (const cv::Value* foundValue, cv::Value fallbackValue)
        : found (foundValue), fallback (std::move (fallbackValue)) {}

    const cv::Value& value() const { return found != nullptr ? *found : fallback; }
    operator const cv::Value&() const { return value(); }

    explicit operator int() const          { return intOf (value()); }
    explicit operator bool() const         { return boolOf (value()); }
    explicit operator float() const        { return static_cast<float> (doubleOf (value())); }
    explicit operator double() const       { return doubleOf (value()); }
    explicit operator std::int64_t() const { return int64Of (value()); }
    explicit operator std::uint32_t() const { return static_cast<std::uint32_t> (int64Of (value())); }

    Str toString() const { return textOf (value()); }
    const cv::Array* getArray() const { return arrayOf (value()); }
    const cv::Object* getDynamicObject() const { return objectOf (value()); }

    bool isVoid() const   { return value().isNull(); }
    bool isObject() const { return value().isObject(); }
    bool isArray() const  { return value().isArray(); }
    bool isString() const { return value().isString(); }
    bool isBool() const   { return value().isBool(); }
    bool isInt() const    { return value().isInt(); }
    bool isInt64() const  { return value().isInt(); }
    bool isDouble() const { return value().isDouble(); }
    int size() const      { return sizeOf (value()); }

    bool hasProperty (std::string_view key) const { return hasProp (value(), key); }
    Prop getProperty (std::string_view key, cv::Value def) const
    {
        const auto* object = objectOf (value());
        return { object != nullptr ? object->find (key) : nullptr, std::move (def) };
    }
    Prop operator[] (std::string_view key) const { return getProperty (key, {}); }
    Prop operator[] (const char* key) const { return getProperty (key, {}); }

private:
    const cv::Value* found;
    cv::Value fallback;
};

inline Prop getProp (const cv::Value& v, std::string_view key, cv::Value def = {})
{
    const auto* object = objectOf (v);
    return { object != nullptr ? object->find (key) : nullptr, std::move (def) };
}

inline Prop getProp (const Prop& v, std::string_view key, cv::Value def = {}) { return v.getProperty (key, std::move (def)); }

/** An object being written, property by property. */
struct Obj
{
    cv::Object members;
    template <typename T>
    void setProperty (std::string_view key, T&& value) { members.set (std::string (key), toValueOf (std::forward<T> (value))); }
    bool hasProperty (std::string_view key) const { return members.contains (key); }

    template <typename T> static cv::Value toValueOf (T&& v) { return cv::Value (std::forward<T> (v)); }
    static cv::Value toValueOf (float v) { return cv::Value (static_cast<double> (v)); }
    static cv::Value toValueOf (std::int64_t v) { return cv::Value (static_cast<long long> (v)); }
    static cv::Value toValueOf (std::uint32_t v) { return cv::Value (static_cast<long long> (v)); }
    static cv::Value toValueOf (const std::vector<int>& v)
    {
        cv::Array out;
        for (int n : v) out.emplace_back (n);
        return out;
    }
    static cv::Value toValueOf (std::vector<int>& v) { return toValueOf (static_cast<const std::vector<int>&> (v)); }
    static cv::Value toValueOf (const std::vector<std::string>& v)
    {
        cv::Array out;
        for (const auto& s : v) out.emplace_back (s);
        return out;
    }
    static cv::Value toValueOf (std::vector<std::string>& v) { return toValueOf (static_cast<const std::vector<std::string>&> (v)); }
    static cv::Value toValueOf (Obj* o) { return toValue (o); }

    /** Takes the object out (and frees it). */
    static cv::Value toValue (Obj* o)
    {
        cv::Value v (std::move (o->members));
        delete o;
        return v;
    }
};

inline cv::Value toValue (Obj* o) { return Obj::toValue (o); }
template <typename T> cv::Value toValue (T&& v) { return Obj::toValueOf (std::forward<T> (v)); }

template <typename C, typename T> bool containsOf (const C& c, const T& v)
{
    if constexpr (std::is_convertible_v<C, std::string_view>)
        return txt::contains (c, v);
    else
        return std::find (c.begin(), c.end(), v) != c.end();
}

template <typename C, typename T> bool addIfNotAlreadyThere (C& c, const T& v)
{
    if (containsOf (c, v)) return false;
    c.push_back (v);
    return true;
}

template <typename C, typename T> int indexOfIn (const C& c, const T& v)
{
    const auto it = std::find (c.begin(), c.end(), v);
    return it == c.end() ? -1 : static_cast<int> (it - c.begin());
}

template <typename T> bool isPositiveAndBelow (T value, std::size_t limit) { return value >= 0 && static_cast<std::size_t> (value) < limit; }
template <typename T, typename L> requires (! std::is_same_v<L, std::size_t>)
bool isPositiveAndBelow (T value, L limit) { return value >= 0 && value < limit; }

template <typename C> void removeAt (C& c, int index)
{
    if (index >= 0 && index < static_cast<int> (c.size())) c.erase (c.begin() + index);
}

template <typename C> void moveItem (C& c, int from, int to)
{
    if (from < 0 || from >= static_cast<int> (c.size())) return;
    to = std::clamp (to, 0, static_cast<int> (c.size()) - 1);
    auto item = std::move (c[static_cast<std::size_t> (from)]);
    c.erase (c.begin() + from);
    c.insert (c.begin() + to, std::move (item));
}

/** A cv::Value read the way a property is (for casts and chained reads on a plain value). */
inline Prop asProp (const cv::Value& v) { return { &v, {} }; }
inline const Prop& asProp (const Prop& p) { return p; }
template <typename T> requires std::is_arithmetic_v<T> T asProp (T v) { return v; }

/** Text of a number, as the old string's number constructor wrote it. */
template <typename T> Str numText (T v) { return txt::of (v); }

inline std::string limited (const std::string& s, int length) { return txt::substring (s, 0, length); }
}
