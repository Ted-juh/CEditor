#pragma once
//
// ScriptColours.h — what a script may write where the panel reads a colour, for the C++ runtimes.
//
// The editor's rule (CE/web/src/CE_Application/scripting/scriptColours.js), ported function for
// function and in its words, so that a set() with the plug-in's window shut stores, writes out and
// refuses exactly what the same set() does in the panel view:
//
//   - what the panel reads, 6 or 8 hex digits with one optional "#", is stored as written;
//   - CSS's forms with one reading are stored written out in the panel's form, without a word:
//     "#RGB", a named colour in any case, "transparent", rgb(), rgba(), hsl() and hsla();
//   - "" is stored where the field has no colour of its own, and a control-set reference such as
//     "{accent}" where the renderer resolves one and the panel's set defines the name;
//   - a gradient stop's colour is read by the same rule and stored in the stop's own form, RRGGBB in
//     upper case with no "#", and refused when its alpha is below FF: a stop has none of its own;
//   - anything else is refused with the editor's sentence, and nothing is written.
//
// Which fields are colours is not written here. ScriptColours.generated.h carries the editor's own
// tables, written from the section templates by tools/scripts/gen-colour-fields.mjs, and the walk
// below is colourFieldAt's, step for step, over the player's panel object instead of the editor's.
// The panel document's own colours (panel.bgColour and the rest) are a table of their own, written
// from the panel's template, and panelColourFieldAt reads them by the path below the panel.
// CE/web/test/fixtures/colourPropertyCases.json is run through the editor's panelColour and
// colourFieldAt by colourPropertyCases.test.js and through these by PanelValueModelTests.cpp.
//
// Numbers are JavaScript's: a CSS number is read as Number() reads it, rounded as Math.round rounds
// (half up, toward +infinity), and printed as String() prints it.
//
// Header-only, on std::string and cv::Value, so the test targets include it without the app.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <locale>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include "ScriptColours.generated.h"
#include <cb/Values.h>

namespace conspire::scripting::colours
{

/* ------------------------------------------------------------------- JavaScript's text and numbers */

/** JavaScript's white space (String.prototype.trim and the \s of a regular expression). */
inline bool isJsSpace (std::uint32_t c) noexcept
{
    switch (c)
    {
        case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x20: case 0xA0: case 0x1680:
        case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000: case 0xFEFF:
            return true;
        default:
            return c >= 0x2000 && c <= 0x200A;
    }
}

/** String.prototype.trim. std::string::trim knows a shorter list of spaces. */
inline std::string jsTrim (const std::string& s)
{
    const auto cs = txt::codePoints (s);
    std::size_t begin = 0, end = cs.size();
    while (begin < end && isJsSpace (cs[begin])) ++begin;
    while (end > begin && isJsSpace (cs[end - 1])) --end;
    return txt::fromCodePoints (cs, begin, end);
}

inline bool isAsciiDigit (std::uint32_t c) noexcept { return c >= '0' && c <= '9'; }
inline bool isAsciiHex (std::uint32_t c) noexcept
{
    return isAsciiDigit (c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
inline bool isAsciiLetter (std::uint32_t c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline std::uint32_t asciiLower (std::uint32_t c) noexcept { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

inline bool allAsciiHex (const std::string& s)
{
    for (const auto c : txt::codePoints (s))
        if (! isAsciiHex (c)) return false;
    return true;
}

/** /^\d+$/: one or more ASCII digits and nothing else. */
inline bool isIndex (const std::string& s)
{
    if (s.empty()) return false;
    for (const auto c : txt::codePoints (s))
        if (! isAsciiDigit (c)) return false;
    return true;
}

/** Decimal text with no radix character, "-12345e-3", read the way Number() reads the text it came
    from. strtod reads digits and an exponent alike in every locale; only the decimal point differs,
    and there is none. Correctly rounded, which is what JavaScript's reading is. */
inline double readDecimal (const std::string& digitsAndExponent)
{
    return std::strtod (digitsAndExponent.c_str(), nullptr);
}

/** Math.round: the nearest whole number, a half rounded up (toward +infinity). x - floor(x) is
    exact, which floor(x + 0.5) is not: 0.49999999999999994 + 0.5 rounds to 1. */
inline double jsRound (double x) noexcept
{
    if (! std::isfinite (x)) return x;
    const double whole = std::floor (x);
    return x - whole >= 0.5 ? whole + 1.0 : whole;
}

/** String(n), as JavaScript prints a number: the fewest digits that read back as `n`, as a plain
    number from 1e-6 up to 1e21 and in exponent form outside that. */
inline std::string jsNumber (double n)
{
    if (std::isnan (n)) return "NaN";
    if (n == 0.0) return "0";   // -0 too
    if (std::isinf (n)) return n > 0 ? "Infinity" : "-Infinity";

    // The shortest scientific form that reads back as n: "d.ddde+XX", classic locale.
    std::string digits;
    int exponent = 0;
    for (int places = 0; places <= 16; ++places)
    {
        std::ostringstream out;
        out.imbue (std::locale::classic());
        out.setf (std::ios_base::scientific, std::ios_base::floatfield);
        out.precision (places);
        out << std::abs (n);
        const auto text = out.str();
        const auto e = text.find_first_of ("eE");
        std::string mantissa;
        for (size_t i = 0; i < e; ++i)
            if (text[i] != '.') mantissa += text[i];
        exponent = std::atoi (text.c_str() + e + 1);
        digits = mantissa;
        const auto back = readDecimal (mantissa + "e" + std::to_string (exponent - intOf (mantissa.size()) + 1));
        if (back == std::abs (n)) break;
    }
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();

    const int k = intOf (digits.size());
    const int point = exponent + 1;   // where the decimal point falls, counted from the first digit
    std::string text;
    if (k <= point && point <= 21)
        text = digits + std::string ((size_t) (point - k), '0');
    else if (0 < point && point <= 21)
        text = digits.substr (0, (size_t) point) + "." + digits.substr ((size_t) point);
    else if (-6 < point && point <= 0)
        text = "0." + std::string ((size_t) -point, '0') + digits;
    else
    {
        const int e = point - 1;
        text = digits.substr (0, 1) + (k > 1 ? "." + digits.substr (1) : std::string())
             + "e" + (e < 0 ? "-" : "+") + std::to_string (std::abs (e));
    }
    return txt::of (n < 0 ? "-" : "") + txt::of (text);
}

inline bool isNumber (const cv::Value& v) noexcept { return v.isInt() || v.isInt() || v.isDouble(); }
inline bool isNullish (const cv::Value& v) noexcept { return v.isNull() || v.isNull(); }

/** A number as a message prints it (scriptColours.shownNumber): String(n). */
inline std::string shownNumber (const cv::Value& v) { return jsNumber (doubleOf (v)); }

/** txt::toUpperCase (textOf (n)).padStart(width, '0'), for a whole number from 0. */
inline std::string hexDigits (std::int64_t n, int width)
{
    return txt::paddedLeft (txt::toUpperCase (txt::toHexString (n)), '0', width);
}

/** JavaScript's ===: the same text, the same number (NaN is not itself), the same object. */
inline bool strictlyEqual (const cv::Value& a, const cv::Value& b)
{
    if (a.isString() || b.isString()) return a.isString() && b.isString() && textOf (a) == textOf (b);
    if (isNumber (a) || isNumber (b)) return isNumber (a) && isNumber (b) && doubleOf (a) == doubleOf (b);
    if (a.isBool() || b.isBool()) return a.isBool() && b.isBool() && boolOf (a) == boolOf (b);
    if (isNullish (a) || isNullish (b)) return a.isNull() == b.isNull();
    // The same list or object. Values are not shared here, so that is the same contents.
    if (a.isObject() || a.isArray()) return a == b;
    return false;
}

/* ------------------------------------------------------------------------------ the panel's forms */

/** Does the panel read this as a colour? 6 or 8 hex digits, with or without one leading "#". */
inline bool isPanelColour (const cv::Value& value)
{
    if (! value.isString()) return false;
    auto s = textOf (value);
    if (txt::startsWith (s, '#')) s = txt::substring (s, 1);
    return (s.length() == 6 || s.length() == 8) && allAsciiHex (s);
}

/** COLOUR_FORMS, from the generated tables: the words every refusal uses. */
inline std::string colourForms() { return generated::kColourForms; }

/** hexHint: the colour a mistaken value most likely meant, as a sentence for the end of a refusal,
    or empty. CSS's three and four digits written out (four are RGBA, so the alpha moves to the front,
    where the panel keeps it), and a whole number written as text. */
inline std::string hexHint (const cv::Value& value)
{
    if (isNumber (value))
    {
        const double n = doubleOf (value);
        if (! std::isfinite (n) || n != std::floor (n) || n < 0.0 || n > 4294967295.0) return {};
        const auto whole = int64Of (n);
        const auto text = whole <= 0xFFFFFF ? "#" + hexDigits (whole, 6) : hexDigits (whole, 8);
        return " As text, " + jsNumber (n) + " is \"" + text + "\".";
    }
    if (! value.isString()) return {};
    const auto s = textOf (value);
    const bool hash = txt::startsWith (s, '#');
    const auto d = txt::toUpperCase ((hash ? txt::substring (s, 1) : s));
    if ((d.length() != 3 && d.length() != 4) || ! allAsciiHex (d)) return {};
    auto two = [&d] (int i) { return txt::charToString (d[i]) + txt::charToString (d[i]); };
    return d.length() == 3 ? " Write \"" + txt::of (hash ? "#" : "") + two (0) + two (1) + two (2) + "\"."
                           : " Write \"" + two (3) + two (0) + two (1) + two (2) + "\".";
}

/* -------------------------------------------------------------------------------------- CSS's forms */

/** A colour as CSS reads it: channels 0-255 and an alpha from 0 to 1. */
struct Rgba
{
    int r = 0, g = 0, b = 0;
    double a = 1.0;
};

inline const std::unordered_map<std::string, std::string>& cssNamedColours()
{
    static const auto table = []
    {
        std::unordered_map<std::string, std::string> out;
        for (const auto& c : generated::kCssNamedColours) out.emplace (c.name, c.rgb);
        return out;
    }();
    return table;
}

namespace detail
{
    /** One of the four CSS colour functions, as scriptColours.js's RGB_LEGACY, RGB_MODERN,
        HSL_LEGACY and HSL_MODERN read it: the three numbers and the alpha, each with whether a "%"
        followed it, and the hue's unit (deg, grad, rad, turn). */
    struct CssCall
    {
        double n[4] {};
        bool percent[4] {};
        std::string unit;
        bool hasAlpha = false;
    };

    /** The regular expressions' grammar, walked by hand over the characters. Each piece takes the
        longest match, which is the only one the expressions can complete with: what follows a number
        (a "%", a unit, a space, "," or "/") cannot continue the number. */
    struct Cursor
    {
        const std::vector<std::uint32_t>& t;
        size_t i = 0;

        std::uint32_t at (size_t k) const noexcept { return k < t.size() ? t[k] : 0; }
        bool atEnd() const noexcept { return i >= t.size(); }
        void spaces() noexcept { while (! atEnd() && isJsSpace (t[i])) ++i; }
        bool someSpace() noexcept { const auto from = i; spaces(); return i > from; }
        bool literal (char c) noexcept { if (at (i) == (std::uint32_t) c) { ++i; return true; } return false; }

        bool word (const char* w) noexcept   // without regard to ASCII case
        {
            size_t k = 0;
            for (; w[k] != 0; ++k)
                if (asciiLower (at (i + k)) != (std::uint32_t) w[k]) return false;
            i += k;
            return true;
        }

        // NUM: [+-]?(?:[0-9]+\.?[0-9]*|\.[0-9]+)(?:[eE][+-]?[0-9]+)?, read as Number() reads it.
        std::optional<double> number()
        {
            size_t j = i;
            std::string sign, whole, fraction;
            if (at (j) == '+' || at (j) == '-') { if (at (j) == '-') sign = "-"; ++j; }
            while (isAsciiDigit (at (j))) whole += (char) at (j++);
            if (! whole.empty())
            {
                if (at (j) == '.') { ++j; while (isAsciiDigit (at (j))) fraction += (char) at (j++); }
            }
            else
            {
                if (at (j) != '.') return {};
                ++j;
                while (isAsciiDigit (at (j))) fraction += (char) at (j++);
                if (fraction.empty()) return {};
            }
            long long exponent = 0;
            if (at (j) == 'e' || at (j) == 'E')
            {
                size_t k = j + 1;
                bool negative = false;
                if (at (k) == '+' || at (k) == '-') { negative = at (k) == '-'; ++k; }
                if (isAsciiDigit (at (k)))
                {
                    while (isAsciiDigit (at (k)))
                    {
                        exponent = std::min (exponent * 10 + (long long) (at (k) - '0'), 1000000LL);   // past any double
                        ++k;
                    }
                    if (negative) exponent = -exponent;
                    j = k;
                }
            }
            i = j;
            auto digits = whole + fraction;
            const auto first = digits.find_first_not_of ('0');
            if (first == std::string::npos) return sign.empty() ? 0.0 : -0.0;
            digits = digits.substr (first);
            return readDecimal (sign + digits + "e" + std::to_string (exponent - (long long) fraction.size()));
        }

        std::string unit()
        {
            for (const char* u : { "deg", "grad", "rad", "turn" })
                if (word (u)) return u;
            return {};
        }
    };

    inline std::optional<CssCall> matchCall (const std::vector<std::uint32_t>& text, bool hsl, bool modern)
    {
        Cursor c { text };
        if (! c.word (hsl ? "hsl" : "rgb")) return {};
        if (! c.literal ('a')) c.literal ('A');
        if (! c.literal ('(')) return {};
        c.spaces();
        CssCall m;
        const auto first = c.number();
        if (! first) return {};
        m.n[0] = *first;
        if (hsl) m.unit = c.unit();
        else m.percent[0] = c.literal ('%');
        for (int k = 1; k < 3; ++k)
        {
            if (modern)
            {
                if (! c.someSpace()) return {};
            }
            else
            {
                c.spaces();
                if (! c.literal (',')) return {};
                c.spaces();
            }
            const auto v = c.number();
            if (! v) return {};
            m.n[k] = *v;
            if (hsl && ! modern) { if (! c.literal ('%')) return {}; }   // hsl(h, s%, l%): the "%" is required
            else m.percent[k] = c.literal ('%');
        }
        c.spaces();
        if (c.literal (modern ? '/' : ','))
        {
            c.spaces();
            const auto a = c.number();
            if (! a) return {};
            m.n[3] = *a;
            m.hasAlpha = true;
            m.percent[3] = c.literal ('%');
            c.spaces();
        }
        if (! c.literal (')') || ! c.atEnd()) return {};
        return m;
    }

    inline double clamp (double v, double lo, double hi) { return std::min (hi, std::max (lo, v)); }

    inline double alphaOf (const CssCall& m)
    {
        return m.hasAlpha ? clamp (m.n[3] / (m.percent[3] ? 100.0 : 1.0), 0.0, 1.0) : 1.0;
    }

    inline std::vector<std::uint32_t> charactersOf (const std::string& s)
    {
        return txt::codePoints (s);
    }

    inline int hexByte (const std::string& d, int i) { return txt::hexValue32 (txt::substring (d, i, i + 2)); }
} // namespace detail

/** cssChannels: a CSS colour as its channels, or nothing when CSS would not read it. */
inline std::optional<Rgba> cssChannels (const std::string& text)
{
    const auto s = jsTrim (text);
    const auto lower = txt::toLowerCase (s);
    if (lower == "transparent") return Rgba { 0, 0, 0, 0.0 };
    if (const auto named = cssNamedColours().find (lower); named != cssNamedColours().end())
        return Rgba { detail::hexByte (named->second, 0), detail::hexByte (named->second, 2), detail::hexByte (named->second, 4), 1.0 };

    if (txt::startsWith (s, '#'))
    {
        auto d = txt::substring (s, 1);
        const int length = d.length();
        if ((length == 3 || length == 4 || length == 6 || length == 8) && allAsciiHex (d))
        {
            if (length <= 4)
            {
                std::string doubled;
                for (int i = 0; i < length; ++i) { doubled += d[(size_t) i]; doubled += d[(size_t) i]; }
                d = doubled;
            }
            return Rgba { detail::hexByte (d, 0), detail::hexByte (d, 2), detail::hexByte (d, 4),
                          d.length() == 8 ? detail::hexByte (d, 6) / 255.0 : 1.0 };
        }
        return {};
    }

    const auto chars = detail::charactersOf (s);
    auto rgb = detail::matchCall (chars, false, false);
    if (! rgb) rgb = detail::matchCall (chars, false, true);
    if (rgb)
    {
        auto channel = [&rgb] (int k)
        { return intOf (detail::clamp (jsRound (rgb->n[k] * (rgb->percent[k] ? 2.55 : 1.0)), 0.0, 255.0)); };
        return Rgba { channel (0), channel (1), channel (2), detail::alphaOf (*rgb) };
    }

    auto hsl = detail::matchCall (chars, true, false);
    if (! hsl) hsl = detail::matchCall (chars, true, true);
    if (hsl)
    {
        const auto unit = hsl->unit.empty() ? txt::of ("deg") : hsl->unit;
        const double turn = unit == "grad" ? 0.9 : unit == "rad" ? 180.0 / 3.14159265358979323846
                          : unit == "turn" ? 360.0 : 1.0;
        // A hue too large to be a number ("1e400", "1e308turn") has no angle.
        const double turned = hsl->n[0] * turn;
        if (! std::isfinite (turned)) return {};
        const double h = std::fmod (std::fmod (turned, 360.0) + 360.0, 360.0);
        const double sat = detail::clamp (hsl->n[1], 0.0, 100.0) / 100.0;
        const double light = detail::clamp (hsl->n[2], 0.0, 100.0) / 100.0;
        const double amp = sat * std::min (light, 1.0 - light);
        auto f = [h, light, amp] (double n)
        {
            const double k = std::fmod (n + h / 30.0, 12.0);
            const double bend = std::max (-1.0, std::min ({ k - 3.0, 9.0 - k, 1.0 }));
            // Rounded on its own, as JavaScript rounds it: a fused multiply-add here (some compilers
            // make one on ARM) rounds once, and can land a channel on the other side of a half.
            volatile double product = amp * bend;
            return intOf (jsRound (255.0 * (light - product)));
        };
        return Rgba { f (0.0), f (8.0), f (4.0), detail::alphaOf (*hsl) };
    }
    return {};
}

/** panelFormOf: the same colour in the panel's form, #RRGGBB when solid and AARRGGBB when not. */
inline std::string panelFormOf (const Rgba& c)
{
    const auto rgb = hexDigits (c.r, 2) + hexDigits (c.g, 2) + hexDigits (c.b, 2);
    return c.a >= 1.0 ? "#" + rgb : hexDigits (int64Of (jsRound (c.a * 255.0)), 2) + rgb;
}

/** longForm: a colour written in one of CSS's shorter forms, in the panel's, or empty. What has more
    than one reading is left out ("#" with four digits, a number), and so is text with space around
    it, three digits with no "#", and "#" with six or eight digits, which the panel reads as written. */
inline std::string longForm (const cv::Value& value)
{
    if (! value.isString()) return {};
    const auto s = textOf (value);
    if (s != jsTrim (s)) return {};
    if (txt::startsWith (s, '#') && ! (s.length() == 4 && allAsciiHex (txt::substring (s, 1)))) return {};
    const auto channels = cssChannels (s);
    return channels ? panelFormOf (*channels) : std::string();
}

/** cssHint: for a refusal, what a CSS colour with space around it is in the panel's form, or empty.
    Text that is the panel's own form once the space is gone is that text: "#5B9BD580 " is AARRGGBB
    here, as it is without the space, and not CSS's RRGGBBAA. */
inline std::string cssHint (const cv::Value& value)
{
    if (! value.isString() || isPanelColour (value)) return {};
    const auto text = textOf (value);
    const auto trimmed = jsTrim (text);
    if (trimmed != text && isPanelColour (trimmed)) return " Write \"" + trimmed + "\".";
    const auto channels = cssChannels (text);
    return channels ? " Write \"" + panelFormOf (*channels) + "\"." : std::string();
}

/** colourHint: the sentence that ends a colour refusal, after COLOUR_FORMS: hexHint, else cssHint. */
inline std::string colourHint (const cv::Value& value)
{
    const auto hex = hexHint (value);
    return ! hex.empty() ? hex : cssHint (value);
}

/* ------------------------------------------------------------------------ control-set references */

/** tokenNameOf (models/controlSets.js): "{accent.hot}" is "accent.hot"; anything else is empty. */
inline std::string tokenNameOf (const cv::Value& value)
{
    if (! value.isString()) return {};
    const auto s = jsTrim (textOf (value));
    if (s.length() < 3 || ! txt::startsWith (s, '{') || ! txt::endsWith (s, '}')) return {};
    const auto name = txt::substring (s, 1, s.length() - 1);
    bool partStart = true;
    for (const auto c : txt::codePoints (name))
    {
        if (c == '.') { if (partStart) return {}; partStart = true; continue; }
        if (partStart ? ! isAsciiLetter (c) : ! (isAsciiLetter (c) || isAsciiDigit (c))) return {};
        partStart = false;
    }
    return partStart ? std::string() : name;
}

inline bool isTokenReference (const cv::Value& value) { return ! tokenNameOf (value).empty(); }

namespace detail
{
    inline const std::map<std::string, std::string>& baseTokens()
    {
        static const auto table = []
        {
            std::map<std::string, std::string> out;
            for (const auto& t : generated::kBaseControlSetTokens) out.emplace (t.name, t.value);
            return out;
        }();
        return table;
    }

    /** resolveToken's walk over [set, base set]: whether `name` reaches a colour, following
        references to references as far as the editor does. `own` is the document set's tokens, or
        nothing when the panel resolves against the base set alone. */
    inline bool resolves (const cv::Object* own, const std::string& name)
    {
        auto current = jsTrim (name);
        for (int depth = 0; depth < generated::kMaxAliasDepth && ! current.empty(); ++depth)
        {
            cv::Value value;
            bool found = false;
            if (own != nullptr && hasProp (own, current))
            {
                value = prop (own, current);
                found = true;
            }
            else if (const auto it = baseTokens().find (current); it != baseTokens().end())
            {
                value = it->second;
                found = true;
            }
            if (! found || ! value.isString()) return false;
            const auto alias = tokenNameOf (value);
            if (alias.empty()) return true;
            current = alias;
        }
        return false;
    }
} // namespace detail

/**
 * Whether the panel's control set defines the colour `name`, as the editor answers it with
 * resolveToken(name, controlSetForPanel(panel)): the set the panel names, from the sets the document
 * carries first and then the built-in sets, falling back to the base set for a name it does not
 * define; the base set alone when it names none, or one nobody has.
 *
 * An exported panel keeps `controlSet` and `controlSets` (only its controls' references are resolved
 * at export), and the player's page resolves against them, so the answer is the editor's for that
 * panel. A built-in set is known by the names that resolve on it, generated, and every built-in set
 * resolves the base set's names today, so the table of those that do not is empty.
 */
inline bool controlSetResolves (const cv::Value& panel, const std::string& name)
{
    const auto id = jsTrim (textOf (prop (prop (panel, "controlSet"), "id")));
    if (! id.empty())
    {
        if (auto* sets = arrayOf (prop (panel, "controlSets")))
            for (const auto& set : *sets)
                if (const auto setId = prop (set, "id"); setId.isString() && textOf (setId) == id)
                    return detail::resolves (objectOf (prop (set, "tokens")), name);
        for (const auto* s = generated::kBuiltInSetNames; s->id != nullptr; ++s)
            if (id == s->id)
                return txt::contains (txt::tokens (s->names, " "), jsTrim (name));
    }
    return detail::resolves (nullptr, name);
}

/* ---------------------------------------------------------------------------- colour properties */

/** What colourFieldAt finds at a colour property: `empty` when "" is a value there (the property has
    no colour of its own), `tokens` when the renderer resolves a control-set reference in it, `stop`
    when it is a gradient stop's colour, which panelColour stores in the stop's own form. */
struct Field
{
    bool empty = false;
    bool tokens = false;
    bool stop = false;
};

/** What writing a value to a colour property stores (`ok`, with `colour`), or why it cannot, in the
    two halves of the editor's sentence: set("…"): <why>, so nothing was set. <advice> */
struct Decision
{
    bool ok = false;
    cv::Value colour;
    std::string why, advice;
};

using ResolvesToken = std::function<bool (const std::string& name)>;

/** stopColour: `colour`, read by panelColour from what a script wrote (`value`, text), in a gradient
    stop's own form: RRGGBB, upper case, with no "#". Eight digits are stored as their colour when
    the alpha is FF and refused otherwise: a stop has no alpha of its own, the gradient's opacity is
    its layer's. */
inline Decision stopColour (const cv::Value& value, const std::string& colour)
{
    const auto hex = txt::toUpperCase ((txt::startsWith (colour, '#') ? txt::substring (colour, 1) : colour));
    if (hex.length() == 6 || txt::startsWith (hex, "FF")) return { true, txt::getLastCharacters (hex, 6), {}, {} };
    return { false, {},
             "\"" + textOf (value) + "\" has an alpha, and a gradient stop has none: its opacity is the gradient layer's",
             "Write \"" + txt::substring (hex, 2) + "\", the colour without its alpha." };
}

/** stopHint: a refusal's hint as a gradient stop takes it. The hint for "#0008" is the AARRGGBB it
    reads as, "88000000", which a stop would refuse in turn for its alpha; a stop is told the colour
    without it, in its own alpha refusal's words. Any other hint is the one every colour gets. */
inline std::string stopHint (const std::string& hint)
{
    const std::string head (" Write \""), tail ("\".");
    if (! txt::startsWith (hint, head) || ! txt::endsWith (hint, tail) || hint.length() != head.length() + 8 + tail.length())
        return hint;
    const auto hex = txt::substring (hint, head.length(), head.length() + 8);
    if (! txt::containsOnly (hex, "0123456789ABCDEF") || txt::startsWith (hex, "FF")) return hint;
    return " Write \"" + txt::substring (hex, 2) + "\", the colour without its alpha.";
}

/** panelColour: the editor's decision for one colour property, in its words. */
inline Decision panelColour (const cv::Value& value, Field field = {}, const ResolvesToken& resolvesToken = {})
{
    if (value.isString() && textOf (value).empty() && field.empty) return { true, value, {}, {} };
    const bool reference = isTokenReference (value);
    if (reference && field.tokens && resolvesToken && resolvesToken (tokenNameOf (value))) return { true, value, {}, {} };
    const auto colour = isPanelColour (value) ? textOf (value) : longForm (value);
    if (! colour.empty()) return field.stop ? stopColour (value, colour) : Decision { true, colour, {}, {} };

    std::string why;
    if (isNullish (value)) why = "no colour was given";
    else if (value.isString()) why = "\"" + textOf (value) + "\" is not a colour the panel can read";
    else if (isNumber (value)) why = shownNumber (value) + " is not a colour the panel can read";
    else why = "the value given is not a colour";
    auto hint = colourHint (value);
    if (reference)
        hint = field.tokens ? " The panel's control set has no colour called \"" + tokenNameOf (value) + "\"."
                            : txt::of (" A control-set colour is not read in this property.");
    if (field.stop)
        return { false, {}, why, colourForms() + ", and a gradient stop takes no alpha." + stopHint (hint) };
    return { false, {}, why, colourForms() + (field.empty ? ", or \"\" for none" : "") + "." + hint };
}

/* ------------------------------------------------------------------------ which properties are colours */

namespace detail
{
    inline const std::map<std::string, std::map<std::string, Field>>& colourFields()
    {
        static const auto table = []
        {
            std::map<std::string, std::map<std::string, Field>> out;
            for (const auto& f : generated::kColourFields) out[f.type][f.path] = Field { f.empty, f.tokens, f.stop };
            return out;
        }();
        return table;
    }

    /** SECTION_DEFAULTS, as much of it as the walk reads. */
    inline const cv::Value& sectionTemplates()
    {
        static const cv::Value tree = fromJson (txt::of (generated::kSectionTemplates));
        return tree;
    }

    /** An own key of `object`, matched without regard to case, as script paths are (keyed). */
    inline cv::Value keyed (const cv::Value& object, const std::string& segment)
    {
        auto* o = objectOf (object);
        if (o == nullptr || segment.empty()) return {};
        if (hasProp (o, segment)) return prop (o, segment);
        const auto lower = txt::toLowerCase (segment);
        for (const auto& [name, value] : *o)
            if (txt::toLowerCase (name) == lower) return value;
        return {};
    }

    inline std::string typeOf (const cv::Value& node)
    {
        const auto type = prop (node, "_type");
        return type.isString() ? textOf (type) : std::string();
    }
    inline bool isTyped (const cv::Value& node) { return prop (node, "_type").isString(); }

    /** templateChild: the template a missing child would be made from, what set() makes on the way down. */
    inline cv::Value templateChild (const std::string& type, const std::string& segment, bool atRoot)
    {
        const auto& templates = sectionTemplates();
        if (atRoot) return keyed (templates, segment);
        cv::Value section;
        if (auto* all = objectOf (templates); all != nullptr && ! type.empty() && hasProp (all, type))
            section = prop (all, type);
        else
            for (const auto* effect : generated::kEffectTypes)
                if (type == effect) section = prop (templates, "Effects");
        const auto child = keyed (prop (section, "_children"), segment);
        if (! child.isNull()) return child;
        const auto lower = txt::toLowerCase (segment);
        for (const auto& made : generated::kMadeChildren)
            if (type == made.parent && lower == made.name)
            {
                cv::Object node;
                node.set ("_type", txt::of (made.type));
                return cv::Value (std::move (node));
            }
        return {};
    }
} // namespace detail

/**
 * colourFieldAt: is `path` on `root` (a control, or one of its parts) a colour property? The
 * document is walked where it has the node and the section templates where it does not, the way
 * set() walks, so a section a control has not made yet is still typed. Keys are matched without
 * regard to case, `_children` is passed through, and a list position is "*".
 */
inline std::optional<Field> colourFieldAt (const cv::Value& root, const std::string& path)
{
    StringList segments;
    for (const auto& s : txt::tokens (path, "."))
        if (! s.empty() && s != "_children") segments.push_back (s);
    if (segments.size() < 2) return {};

    cv::Value node = root;
    std::string type;
    StringList rel;
    for (int i = 0; i < segments.size() - 1; ++i)
    {
        const auto& segment = segments[i];
        const bool index = isIndex (segment);
        cv::Value next;
        if (auto* list = arrayOf (node))
        {
            if (index && segment.length() <= 9 && txt::intValue (segment) < list->size()) next = (*list)[txt::intValue (segment)];
        }
        else
        {
            next = detail::keyed (prop (node, "_children"), segment);
            if (isNullish (next)) next = detail::keyed (node, segment);
        }
        const bool typed = detail::isTyped (next);
        const auto made = (typed || ! rel.empty()) ? cv::Value() : detail::templateChild (type, segment, i == 0);
        const auto childType = typed ? detail::typeOf (next) : detail::typeOf (made);
        if (! childType.empty()) { type = childType; rel.clear(); }
        else rel.push_back (index ? txt::of ("*") : segment);
        node = isNullish (next) ? made : next;
    }
    const auto& last = segments[segments.size() - 1];
    rel.push_back (isIndex (last) ? txt::of ("*") : last);
    const auto key = txt::toLowerCase (txt::join (rel, "."));

    const auto& fields = detail::colourFields();
    if (const auto byType = fields.find (type); byType != fields.end())
        if (const auto field = byType->second.find (key); field != byType->second.end())
            return field->second;
    return {};
}

/**
 * panelColourFieldAt: is `path`, below the panel document ("bgColour", "bgGradient.stops.0.color"),
 * one of the panel's own colours? The document is flat, with no sections and no `_type`, so the path
 * alone says it: keys matched without regard to case, a list position as "*", looked up in the
 * table generated from the editor's PANEL_COLOUR_FIELDS.
 */
inline std::optional<Field> panelColourFieldAt (const std::string& path)
{
    StringList segments;
    for (const auto& s : txt::tokens (path, "."))
        if (! s.empty()) segments.push_back (isIndex (s) ? txt::of ("*") : s);
    if (segments.empty()) return {};
    const auto key = txt::toLowerCase (txt::join (segments, "."));
    for (const auto& f : generated::kPanelColourFields)
        if (key == f.path) return Field { f.empty, f.tokens, f.stop };
    return {};
}

namespace detail
{
    /** mapColourWrites over any table of colour fields: `fieldAt (path)` says what is at a path. */
    template <typename FieldAt, typename ColourFn>
    cv::Value mapWrites (const FieldAt& fieldAt, const std::string& path, const cv::Value& value,
                         ColourFn&& colour, int depth)
    {
        if (const auto field = fieldAt (path)) return colour (path, value, *field);
        if (depth > 12) return value;
        if (auto* list = arrayOf (value))
        {
            std::optional<cv::Array> copy;
            for (std::size_t i = 0; i < list->size(); ++i)
            {
                const auto& child = (*list)[i];
                auto stored = mapWrites (fieldAt, path + "." + txt::of (i), child, colour, depth + 1);
                if (strictlyEqual (stored, child)) continue;
                if (! copy) copy = *list;
                (*copy)[i] = stored;
            }
            return copy ? cv::Value (*copy) : value;
        }
        if (auto* object = objectOf (value))
        {
            std::optional<cv::Object> copy;
            for (const auto& [key, member] : *object)
            {
                if (key == "_type") continue;
                auto stored = mapWrites (fieldAt, key == "_children" ? path : path + "." + key, member, colour, depth + 1);
                if (strictlyEqual (stored, member)) continue;
                if (! copy) copy = *object;
                copy->set (key, stored);
            }
            return copy ? cv::Value (std::move (*copy)) : value;
        }
        return value;
    }
} // namespace detail

/**
 * mapColourWrites: `value` as it is to be written at `path` on `root`, with every colour property the
 * write would set passed through `colour (at, written, field)`, which returns what to store there:
 * the path itself, or, when `value` is a whole section or list, each colour field inside it. Only
 * what changes is copied, so a script's own table is never changed under it.
 */
template <typename ColourFn>
cv::Value mapColourWrites (const cv::Value& root, const std::string& path, const cv::Value& value,
                           ColourFn&& colour, int depth = 0)
{
    return detail::mapWrites ([&root] (const std::string& at) { return colourFieldAt (root, at); },
                              path, value, std::forward<ColourFn> (colour), depth);
}

/** mapPanelColourWrites: the same for a write to the panel document, `path` below the panel. */
template <typename ColourFn>
cv::Value mapPanelColourWrites (const std::string& path, const cv::Value& value, ColourFn&& colour)
{
    return detail::mapWrites ([] (const std::string& at) { return panelColourFieldAt (at); },
                              path, value, std::forward<ColourFn> (colour), 0);
}

/** What a write stores in the colour properties it reaches. */
struct Writes
{
    bool refused = false;      // a colour in it cannot be read, and nothing is to be written
    cv::Value value;           // what to write: the value given, each colour in it as panelColour stores it
    StringList lines;   // one line per property refused, in the editor's sentence
};

/**
 * colourWrites (panelRuntime.js): `value` written at `path` on `root`, each colour in it read by
 * panelColour, and each one the panel cannot read refused, once, in the editor's sentence:
 *
 *     <call>: <where><why>, so <outcome>. <advice>
 *
 * `where` is empty for the path itself and "at <key path>, " for a field inside a section or list
 * written whole; `named` puts the whole path in quotes instead, for a call whose arguments do not
 * already say which property it was.
 */
namespace detail
{
    template <typename Map>
    Writes readColours (const std::string& call, const std::string& outcome, const std::string& path,
                        const cv::Value& value, const ResolvesToken& resolvesToken, bool named, Map&& map)
    {
        Writes out;
        auto stored = map ([&] (const std::string& at, const cv::Value& written, Field field)
        {
            const auto read = panelColour (written, field, resolvesToken);
            if (read.ok) return read.colour;
            out.refused = true;
            std::string where;
            if (named) where = "at \"" + at + "\", ";
            else if (at != path) where = "at " + txt::substring (at, path.length() + 1) + ", ";
            out.lines.push_back (call + ": " + where + read.why + ", so " + outcome + ". " + read.advice);
            return written;
        });
        out.value = out.refused ? value : stored;
        return out;
    }
} // namespace detail

inline Writes colourWrites (const std::string& call, const std::string& outcome, const cv::Value& root,
                            const std::string& path, const cv::Value& value, const ResolvesToken& resolvesToken,
                            bool named = false)
{
    return detail::readColours (call, outcome, path, value, resolvesToken, named, [&] (auto&& colour)
                                { return mapColourWrites (root, path, value, colour); });
}

/**
 * panelColourWrites (panelRuntime.js): the same for a write to the panel document itself, `path`
 * below the panel ("bgColour", or "bgGradient" written whole with its stops), its colours the
 * panel's own (panelColourFieldAt), refused in the same sentence.
 */
inline Writes panelColourWrites (const std::string& call, const std::string& outcome, const std::string& path,
                                 const cv::Value& value, const ResolvesToken& resolvesToken)
{
    return detail::readColours (call, outcome, path, value, resolvesToken, false, [&] (auto&& colour)
                                { return mapPanelColourWrites (path, value, colour); });
}

} // namespace conspire::scripting::colours
