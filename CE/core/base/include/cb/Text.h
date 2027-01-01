#pragma once
//
// cb/Text.h — what our programs do with text (the scripting runtime first, HoSTage since), on
// std::string holding UTF-8.
//
// Every function here works on bytes, and every rule that looks at characters looks at ASCII ones
// only (case, digits, spaces). That is all this code ever asks of them: the scripts' paths, ids,
// numbers and keywords are ASCII, and text that is not is carried through unchanged. Where a rule
// needs whole characters (ScriptColours.h's CSS reader), codePoints() gives them. The one thing
// the cuts take care of (substring and the two after it) is never to end inside a character.
//
// The number readers are lenient in one stated way, which the scripting code relies on: they read
// the longest number at the start of the text and ignore the rest ("12abc" is 12, "abc" is 0).

#include "cb/Number.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace conspire::txt
{

inline bool isSpace (char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}
inline bool isDigit (std::uint32_t c) noexcept { return c >= '0' && c <= '9'; }
inline char lowerAscii (char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char> (c + 32) : c; }
inline char upperAscii (char c) noexcept { return (c >= 'a' && c <= 'z') ? static_cast<char> (c - 32) : c; }

inline std::string trim (std::string_view s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && isSpace (s[a])) ++a;
    while (b > a && isSpace (s[b - 1])) --b;
    return std::string (s.substr (a, b - a));
}
inline std::string trimStart (std::string_view s)
{
    std::size_t a = 0;
    while (a < s.size() && isSpace (s[a])) ++a;
    return std::string (s.substr (a));
}
inline std::string trimEnd (std::string_view s)
{
    std::size_t b = s.size();
    while (b > 0 && isSpace (s[b - 1])) --b;
    return std::string (s.substr (0, b));
}

inline std::string toLowerCase (std::string s) { for (auto& c : s) c = lowerAscii (c); return s; }
inline std::string toUpperCase (std::string s) { for (auto& c : s) c = upperAscii (c); return s; }

inline bool equalsIgnoreCase (std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lowerAscii (a[i]) != lowerAscii (b[i])) return false;
    return true;
}
inline int compareIgnoreCase (std::string_view a, std::string_view b) noexcept
{
    const auto n = std::min (a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto x = static_cast<unsigned char> (lowerAscii (a[i]));
        const auto y = static_cast<unsigned char> (lowerAscii (b[i]));
        if (x != y) return x < y ? -1 : 1;
    }
    return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
}

inline bool startsWith (std::string_view s, std::string_view p) noexcept { return s.substr (0, p.size()) == p; }
inline bool startsWith (std::string_view s, char c) noexcept { return ! s.empty() && s.front() == c; }
inline bool endsWith (std::string_view s, std::string_view p) noexcept
{
    return s.size() >= p.size() && s.substr (s.size() - p.size()) == p;
}
inline bool endsWith (std::string_view s, char c) noexcept { return ! s.empty() && s.back() == c; }
inline bool startsWithIgnoreCase (std::string_view s, std::string_view p) noexcept
{
    return s.size() >= p.size() && equalsIgnoreCase (s.substr (0, p.size()), p);
}
inline bool endsWithIgnoreCase (std::string_view s, std::string_view p) noexcept
{
    return s.size() >= p.size() && equalsIgnoreCase (s.substr (s.size() - p.size()), p);
}

inline bool contains (std::string_view s, std::string_view part) noexcept { return s.find (part) != std::string_view::npos; }
inline bool containsChar (std::string_view s, char c) noexcept { return s.find (c) != std::string_view::npos; }
inline int indexOfIgnoreCase (std::string_view s, std::string_view part) noexcept
{
    if (part.empty()) return 0;
    for (std::size_t i = 0; i + part.size() <= s.size(); ++i)
        if (equalsIgnoreCase (s.substr (i, part.size()), part)) return static_cast<int> (i);
    return -1;
}
inline bool containsIgnoreCase (std::string_view s, std::string_view part) noexcept { return indexOfIgnoreCase (s, part) >= 0; }
inline bool containsOnly (std::string_view s, std::string_view allowed) noexcept
{
    for (char c : s) if (allowed.find (c) == std::string_view::npos) return false;
    return true;
}
inline bool containsAnyOf (std::string_view s, std::string_view chars) noexcept
{
    return s.find_first_of (chars) != std::string_view::npos;
}
inline int indexOf (std::string_view s, std::string_view part) noexcept
{
    const auto at = s.find (part);
    return at == std::string_view::npos ? -1 : static_cast<int> (at);
}
inline int indexOfChar (std::string_view s, char c) noexcept
{
    const auto at = s.find (c);
    return at == std::string_view::npos ? -1 : static_cast<int> (at);
}
inline int lastIndexOf (std::string_view s, std::string_view part) noexcept
{
    const auto at = s.rfind (part);
    return at == std::string_view::npos ? -1 : static_cast<int> (at);
}
inline int lastIndexOfChar (std::string_view s, char c) noexcept
{
    const auto at = s.rfind (c);
    return at == std::string_view::npos ? -1 : static_cast<int> (at);
}

/** The byte position `at`, moved back to the start of the UTF-8 character it falls inside. The cuts
    below go through this: a name cut to 80 bytes must not end on half a character, which is not
    UTF-8 any more and which the JSON reader refuses. A position already between two characters
    stays where it is, so a cut at a place found by searching is not changed. */
inline std::size_t characterStart (std::string_view s, std::size_t at) noexcept
{
    if (at >= s.size()) return s.size();
    std::size_t back = 0;
    while (back < 3 && at > back && (static_cast<unsigned char> (s[at - back]) & 0xC0) == 0x80) ++back;
    // Only a lead byte owns the bytes after it; anything else is not UTF-8 and is cut as asked.
    return (static_cast<unsigned char> (s[at - back]) & 0xC0) == 0xC0 ? at - back : at;
}

/** Bytes [start, end), with both ends held inside the text and neither inside a character. */
inline std::string substring (std::string_view s, long long start, long long end = -1)
{
    const auto n = static_cast<long long> (s.size());
    if (end < 0 || end > n) end = n;
    if (start < 0) start = 0;
    if (start >= end) return {};
    const auto from = characterStart (s, static_cast<std::size_t> (start));
    const auto to = characterStart (s, static_cast<std::size_t> (end));
    return std::string (s.substr (from, to - from));
}
inline std::string dropLastCharacters (std::string_view s, long long n)
{
    if (n <= 0) return std::string (s);
    return n >= static_cast<long long> (s.size()) ? std::string() : std::string (s.substr (0, characterStart (s, s.size() - static_cast<std::size_t> (n))));
}
inline std::string getLastCharacters (std::string_view s, long long n)
{
    if (n <= 0) return {};
    return n >= static_cast<long long> (s.size()) ? std::string (s) : std::string (s.substr (characterStart (s, s.size() - static_cast<std::size_t> (n))));
}

inline std::string replace (std::string_view s, std::string_view from, std::string_view to)
{
    if (from.empty()) return std::string (s);
    std::string out;
    std::size_t at = 0;
    for (;;)
    {
        const auto hit = s.find (from, at);
        if (hit == std::string_view::npos) { out.append (s.substr (at)); return out; }
        out.append (s.substr (at, hit - at));
        out.append (to);
        at = hit + from.size();
    }
}
inline std::string replaceCharacter (std::string s, char from, char to)
{
    for (auto& c : s) if (c == from) c = to;
    return s;
}

/** The text before the first `sub` (all of it when there is none); `include` keeps `sub`. */
inline std::string upToFirstOccurrenceOf (std::string_view s, std::string_view sub, bool include, bool ignoreCase)
{
    const int at = ignoreCase ? indexOfIgnoreCase (s, sub) : indexOf (s, sub);
    if (at < 0) return std::string (s);
    return std::string (s.substr (0, static_cast<std::size_t> (at) + (include ? sub.size() : 0)));
}
/** The text after the first `sub` (empty when there is none); `include` keeps `sub`. */
inline std::string fromFirstOccurrenceOf (std::string_view s, std::string_view sub, bool include, bool ignoreCase)
{
    const int at = ignoreCase ? indexOfIgnoreCase (s, sub) : indexOf (s, sub);
    if (at < 0) return {};
    return std::string (s.substr (static_cast<std::size_t> (at) + (include ? 0 : sub.size())));
}
/** The text before the last `sub` (all of it when there is none). */
inline std::string upToLastOccurrenceOf (std::string_view s, std::string_view sub, bool include, bool)
{
    const int at = lastIndexOf (s, sub);
    if (at < 0) return std::string (s);
    return std::string (s.substr (0, static_cast<std::size_t> (at) + (include ? sub.size() : 0)));
}
/** The text after the last `sub` (all of it when there is none). */
inline std::string fromLastOccurrenceOf (std::string_view s, std::string_view sub, bool include, bool)
{
    const int at = lastIndexOf (s, sub);
    if (at < 0) return std::string (s);
    return std::string (s.substr (static_cast<std::size_t> (at) + (include ? 0 : sub.size())));
}

inline std::string paddedLeft (std::string_view s, char pad, int width)
{
    std::string out;
    if (static_cast<int> (s.size()) < width) out.assign (static_cast<std::size_t> (width) - s.size(), pad);
    out.append (s);
    return out;
}
inline std::string repeatedString (std::string_view s, int times)
{
    std::string out;
    for (int i = 0; i < times; ++i) out.append (s);
    return out;
}
inline std::string quoted (std::string_view s, char q = '"') { return q + std::string (s) + q; }
inline std::string unquoted (std::string_view s)
{
    std::size_t a = 0, b = s.size();
    if (b > a && (s[a] == '"' || s[a] == '\'')) ++a;
    if (b > a && (s[b - 1] == '"' || s[b - 1] == '\'')) --b;
    return std::string (s.substr (a, b - a));
}

// --- lists of text ------------------------------------------------------------------------------

using StringList = std::vector<std::string>;

/** Splits at every one of `breakChars`: two in a row give an empty piece between them, as do one
    at either end. */
inline StringList tokens (std::string_view s, std::string_view breakChars)
{
    StringList out;
    std::size_t start = 0;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (breakChars.find (s[i]) != std::string_view::npos)
        {
            out.emplace_back (s.substr (start, i - start));
            start = i + 1;
        }
    if (! s.empty()) out.emplace_back (s.substr (start));
    return out;
}
/** Splits at spaces, tabs and line breaks, as tokens() does. */
inline StringList whitespaceTokens (std::string_view s) { return tokens (s, " \t\n\r\f\v"); }
/** Splits into lines at \n, dropping a \r before it. */
inline StringList lines (std::string_view s)
{
    StringList out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == '\n')
        {
            auto line = s.substr (start, i - start);
            if (! line.empty() && line.back() == '\r') line.remove_suffix (1);
            if (i < s.size() || ! line.empty() || start < s.size()) out.emplace_back (line);
            start = i + 1;
        }
    return out;
}
inline void removeEmptyStrings (StringList& list)
{
    list.erase (std::remove_if (list.begin(), list.end(), [] (const std::string& s) { return s.empty(); }), list.end());
}
inline std::string join (const StringList& list, std::string_view separator, std::size_t from = 0,
                         std::size_t count = std::string::npos)
{
    std::string out;
    const auto to = count == std::string::npos ? list.size() : std::min (list.size(), from + count);
    for (std::size_t i = from; i < to; ++i)
    {
        if (i > from) out.append (separator);
        out.append (list[i]);
    }
    return out;
}
inline bool contains (const StringList& list, std::string_view s)
{
    return std::find (list.begin(), list.end(), s) != list.end();
}
inline int indexOf (const StringList& list, std::string_view s)
{
    const auto it = std::find (list.begin(), list.end(), s);
    return it == list.end() ? -1 : static_cast<int> (it - list.begin());
}
inline int indexOfIgnoreCase (const StringList& list, std::string_view s)
{
    for (std::size_t i = 0; i < list.size(); ++i) if (equalsIgnoreCase (list[i], s)) return static_cast<int> (i);
    return -1;
}
inline bool addIfNotAlreadyThere (StringList& list, std::string s)
{
    if (contains (list, s)) return false;
    list.push_back (std::move (s));
    return true;
}
inline void removeString (StringList& list, std::string_view s)
{
    list.erase (std::remove (list.begin(), list.end(), s), list.end());
}
inline void removeDuplicates (StringList& list)
{
    StringList out;
    for (auto& s : list) if (! contains (out, s)) out.push_back (s);
    list = std::move (out);
}
inline void sortList (StringList& list) { std::sort (list.begin(), list.end()); }

// --- numbers in text ------------------------------------------------------------------------------

/** The whole number at the start of the text, after any spaces: an optional sign and digits. 0 when
    there is none. Past the range of 64 bits it holds at the nearest end. */
inline long long largeIntValue (std::string_view s) noexcept
{
    std::size_t i = 0;
    while (i < s.size() && isSpace (s[i])) ++i;
    bool negative = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) negative = s[i++] == '-';
    unsigned long long n = 0;
    bool over = false;
    for (; i < s.size() && isDigit (static_cast<unsigned char> (s[i])); ++i)
    {
        const auto digit = static_cast<unsigned long long> (s[i] - '0');
        if (n > (~0ull - digit) / 10) { over = true; break; }
        n = n * 10 + digit;
    }
    if (over || n > 9223372036854775807ull)
        return negative ? (-9223372036854775807ll - 1) : 9223372036854775807ll;
    return negative ? -static_cast<long long> (n) : static_cast<long long> (n);
}
/** largeIntValue held to 32 bits: past either end it wraps as a 32-bit integer does. */
inline int intValue (std::string_view s) noexcept
{
    return static_cast<int> (static_cast<std::uint32_t> (static_cast<unsigned long long> (largeIntValue (s))));
}

/** The decimal number at the start of the text, after any spaces: sign, digits, a point and more
    digits, an exponent. No hex, no "inf", no "nan". 0 when there is none. */
inline double doubleValue (std::string_view s) noexcept
{
    std::size_t i = 0;
    while (i < s.size() && isSpace (s[i])) ++i;
    const std::size_t start = i;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
    std::size_t digits = 0;
    while (i < s.size() && isDigit (static_cast<unsigned char> (s[i]))) { ++i; ++digits; }
    if (i < s.size() && s[i] == '.')
    {
        ++i;
        while (i < s.size() && isDigit (static_cast<unsigned char> (s[i]))) { ++i; ++digits; }
    }
    if (digits == 0) return 0.0;
    std::size_t end = i;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E'))
    {
        std::size_t j = i + 1;
        if (j < s.size() && (s[j] == '-' || s[j] == '+')) ++j;
        if (j < s.size() && isDigit (static_cast<unsigned char> (s[j])))
        {
            while (j < s.size() && isDigit (static_cast<unsigned char> (s[j]))) ++j;
            end = j;
        }
    }
    std::string number (s.substr (start, end - start));
    if (! number.empty() && number[0] == '+') number.erase (0, 1);
    double d = 0.0;
    cb::readDouble (number.data(), number.data() + number.size(), d);
    return d;
}

/** Hex digits read as one number, skipping anything that is not a hex digit. */
inline int hexValue32 (std::string_view s) noexcept
{
    std::uint32_t n = 0;
    for (char c : s)
    {
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        if (d >= 0) n = (n << 4) | static_cast<std::uint32_t> (d);
    }
    return static_cast<int> (n);
}

/** Lower-case hex, no leading zeros; a negative 32-bit number as its two's complement. */
inline std::string toHexString (long long n)
{
    char buffer[24];
    const auto u = (n < 0 && n >= -2147483648ll) ? static_cast<unsigned long long> (static_cast<std::uint32_t> (n))
                                                 : static_cast<unsigned long long> (n);
    const auto r = std::to_chars (buffer, buffer + sizeof (buffer), u, 16);
    return std::string (buffer, r.ptr);
}

/** A double the way printf's %g writes it: six significant digits, an exponent outside 1e-4..1e6. */
inline std::string fromDouble (double d)
{
    char buffer[64];
    std::snprintf (buffer, sizeof (buffer), "%g", d);
    return buffer;
}
/** A double with a fixed number of decimal places. */
inline std::string fromDouble (double d, int decimals)
{
    char buffer[400];
    std::snprintf (buffer, sizeof (buffer), "%.*f", decimals, d);
    return buffer;
}

/** Text of a number or of text, for building messages: whole numbers as digits, doubles as %g. */
template <typename T>
inline std::string of (T v)
{
    if constexpr (std::is_same_v<T, bool>) return v ? "1" : "0";
    else if constexpr (std::is_floating_point_v<T>) return fromDouble (static_cast<double> (v));
    else if constexpr (std::is_integral_v<T>) return std::to_string (v);
    else return std::string (v);
}
inline std::string of() { return {}; }
inline std::string of (const char* p, std::size_t n) { return std::string (p, n); }

// --- characters ---------------------------------------------------------------------------------

inline void appendUtf8 (std::string& out, std::uint32_t c)
{
    if (c < 0x80) out += static_cast<char> (c);
    else if (c < 0x800)
    {
        out += static_cast<char> (0xc0 | (c >> 6));
        out += static_cast<char> (0x80 | (c & 0x3f));
    }
    else if (c < 0x10000)
    {
        out += static_cast<char> (0xe0 | (c >> 12));
        out += static_cast<char> (0x80 | ((c >> 6) & 0x3f));
        out += static_cast<char> (0x80 | (c & 0x3f));
    }
    else
    {
        out += static_cast<char> (0xf0 | (c >> 18));
        out += static_cast<char> (0x80 | ((c >> 12) & 0x3f));
        out += static_cast<char> (0x80 | ((c >> 6) & 0x3f));
        out += static_cast<char> (0x80 | (c & 0x3f));
    }
}
inline std::string charToString (std::uint32_t c) { std::string s; appendUtf8 (s, c); return s; }

/** The characters of UTF-8 text. A byte that does not start a valid sequence is read as itself. */
inline std::vector<std::uint32_t> codePoints (std::string_view s)
{
    std::vector<std::uint32_t> out;
    out.reserve (s.size());
    for (std::size_t i = 0; i < s.size();)
    {
        const auto b = static_cast<unsigned char> (s[i]);
        int extra = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
        std::uint32_t c = extra == 3 ? (b & 0x07u) : extra == 2 ? (b & 0x0fu) : extra == 1 ? (b & 0x1fu) : b;
        if (extra > 0 && i + static_cast<std::size_t> (extra) >= s.size()) { extra = 0; c = b; }
        bool ok = true;
        for (int k = 1; k <= extra; ++k)
        {
            const auto n = static_cast<unsigned char> (s[i + static_cast<std::size_t> (k)]);
            if ((n & 0xc0) != 0x80) { ok = false; break; }
            c = (c << 6) | (n & 0x3fu);
        }
        if (! ok) { c = b; extra = 0; }
        out.push_back (c);
        i += static_cast<std::size_t> (extra) + 1;
    }
    return out;
}
inline std::string fromCodePoints (const std::vector<std::uint32_t>& cs, std::size_t from = 0, std::size_t to = std::string::npos)
{
    std::string out;
    to = std::min (to, cs.size());
    for (std::size_t i = from; i < to; ++i) appendUtf8 (out, cs[i]);
    return out;
}
/** How many characters the UTF-8 text holds. */
inline std::size_t characterCount (std::string_view s)
{
    std::size_t n = 0;
    for (char c : s) if ((static_cast<unsigned char> (c) & 0xc0) != 0x80) ++n;
    return n;
}

} // namespace conspire::txt
