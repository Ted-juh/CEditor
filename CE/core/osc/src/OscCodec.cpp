#include "co/OscCodec.h"

#include <cmath>
#include <cstring>

namespace co
{
namespace
{
    struct Reader
    {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0, at = 0;
        std::string error;

        bool need (std::size_t n)
        {
            if (at + n <= size) return true;
            if (error.empty()) error = "the packet ends inside a value";
            return false;
        }
        std::uint32_t u32()
        {
            if (! need (4)) return 0;
            const auto v = (std::uint32_t (data[at]) << 24) | (std::uint32_t (data[at + 1]) << 16)
                           | (std::uint32_t (data[at + 2]) << 8) | std::uint32_t (data[at + 3]);
            at += 4;
            return v;
        }
        std::uint64_t u64() { const std::uint64_t hi = u32(); return (hi << 32) | u32(); }
        std::string text()
        {
            const auto start = at;
            while (at < size && data[at] != 0) ++at;
            if (at >= size) { if (error.empty()) error = "a text has no end"; return {}; }
            std::string s (reinterpret_cast<const char*> (data) + start, at - start);
            at = (at + 4) & ~std::size_t (3); // past the zero, to the next multiple of four
            if (at > size) { if (error.empty()) error = "a text is not padded"; at = size; }
            return s;
        }
    };

    std::string utf8Of (std::uint32_t c)
    {
        std::string s;
        if (c < 0x80) s += char (c);
        else if (c < 0x800) { s += char (0xC0 | (c >> 6)); s += char (0x80 | (c & 0x3F)); }
        else if (c < 0x10000 && (c < 0xD800 || c > 0xDFFF))
        { s += char (0xE0 | (c >> 12)); s += char (0x80 | ((c >> 6) & 0x3F)); s += char (0x80 | (c & 0x3F)); }
        else if (c >= 0x10000 && c <= 0x10FFFF)
        { s += char (0xF0 | (c >> 18)); s += char (0x80 | ((c >> 12) & 0x3F)); s += char (0x80 | ((c >> 6) & 0x3F)); s += char (0x80 | (c & 0x3F)); }
        else s += "\xEF\xBF\xBD";
        return s;
    }

    std::uint32_t firstCodePoint (const std::string& s)
    {
        const auto* p = reinterpret_cast<const unsigned char*> (s.data());
        if (s.empty()) return 0;
        if (p[0] < 0x80) return p[0];
        if ((p[0] >> 5) == 6 && s.size() >= 2) return (std::uint32_t (p[0] & 0x1F) << 6) | (p[1] & 0x3F);
        if ((p[0] >> 4) == 14 && s.size() >= 3) return (std::uint32_t (p[0] & 0x0F) << 12) | (std::uint32_t (p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        if ((p[0] >> 3) == 30 && s.size() >= 4)
            return (std::uint32_t (p[0] & 0x07) << 18) | (std::uint32_t (p[1] & 0x3F) << 12) | (std::uint32_t (p[2] & 0x3F) << 6) | (p[3] & 0x3F);
        return 0xFFFD;
    }

    constexpr std::size_t maxArrayNesting = 32; // [ inside [ in one message's type tags

    bool readMessage (Reader& r, cv::Array& out, const cv::Value& time)
    {
        const auto address = r.text();
        if (! r.error.empty()) return false;
        if (address.empty() || address[0] != '/') { r.error = "an address must start with /"; return false; }
        std::string tags;
        if (r.at < r.size) tags = r.text();
        if (! r.error.empty()) return false;
        if (tags.empty()) tags = ","; // OSC 1.0 allows a message with no tag string
        if (tags[0] != ',') { r.error = "the type tags must start with ,"; return false; }

        cv::Array args;
        std::vector<cv::Array> arrays; // open [ ... ]
        auto add = [&] (cv::Value v) { (arrays.empty() ? args : arrays.back()).push_back (std::move (v)); };
        for (std::size_t i = 1; i < tags.size(); ++i)
        {
            const char tag = tags[i];
            switch (tag)
            {
                case 'i': add (cv::Value (static_cast<long long> (static_cast<std::int32_t> (r.u32())))); break;
                case 'h': add (cv::Value (static_cast<long long> (r.u64()))); break;
                case 'f': { const auto bits = r.u32(); float f; std::memcpy (&f, &bits, 4); add (cv::Value (double (f))); break; }
                case 'd': { const auto bits = r.u64(); double d; std::memcpy (&d, &bits, 8); add (cv::Value (d)); break; }
                case 's': case 'S': add (cv::Value (r.text())); break;
                case 'T': add (cv::Value (true)); break;
                case 'F': add (cv::Value (false)); break;
                case 'N': add (cv::Value()); break;
                case 'I': add (cv::Value (true)); break;
                case 'b':
                {
                    const auto n = std::size_t (r.u32());
                    if (! r.need (n)) return false;
                    cv::Array bytes;
                    for (std::size_t k = 0; k < n; ++k) bytes.push_back (cv::Value (int (r.data[r.at + k])));
                    r.at += (n + 3) & ~std::size_t (3);
                    if (r.at > r.size) r.at = r.size;
                    add (cv::Value (std::move (bytes)));
                    break;
                }
                case 'r':
                {
                    static const char* hex = "0123456789ABCDEF";
                    const auto rgba = r.u32();
                    std::string s = "#";
                    for (int shift = 28; shift >= 0; shift -= 4) s += hex[(rgba >> shift) & 15];
                    add (cv::Value (s));
                    break;
                }
                case 'm':
                {
                    if (! r.need (4)) return false;
                    cv::Array midi;
                    for (std::size_t k = 0; k < 4; ++k) midi.push_back (cv::Value (int (r.data[r.at + k])));
                    r.at += 4;
                    add (cv::Value (std::move (midi)));
                    break;
                }
                case 't': add (cv::Value (timeTagToNumber (r.u64()))); break;
                case 'c': add (cv::Value (utf8Of (r.u32()))); break;
                case '[':
                    // A [ uses no bytes of the packet, so only this limit keeps a small packet from
                    // making a list nested deep enough to overflow the stack when it is walked.
                    if (arrays.size() >= maxArrayNesting) { r.error = "arrays are nested too deep"; return false; }
                    arrays.emplace_back();
                    break;
                case ']':
                {
                    if (arrays.empty()) { r.error = "an array ends that never began"; return false; }
                    cv::Value list (std::move (arrays.back()));
                    arrays.pop_back();
                    add (std::move (list));
                    break;
                }
                default:
                    r.error = std::string ("type '") + tag + "' is not OSC";
                    return false;
            }
            if (! r.error.empty()) return false;
        }
        if (! arrays.empty()) { r.error = "an array never ends"; return false; }

        cv::Object o { { "address", address }, { "args", cv::Value (std::move (args)) }, { "types", tags.substr (1) } };
        if (! time.isNull()) o.set ("time", time);
        out.push_back (cv::Value (std::move (o)));
        return true;
    }

    cv::Array decode (const void* data, std::size_t size, int& bad, std::string& firstError, int depth)
    {
        cv::Array out;
        Reader r { static_cast<const std::uint8_t*> (data), size, 0, {} };
        auto fail = [&] (const std::string& why) { ++bad; if (firstError.empty()) firstError = why; };
        if (size >= 8 && std::memcmp (data, "#bundle\0", 8) == 0)
        {
            if (depth > 8) { fail ("bundles nest too deep"); return out; }
            r.at = 8;
            const cv::Value time (timeTagToNumber (r.u64()));
            while (r.error.empty() && r.at + 4 <= size)
            {
                const auto n = std::size_t (r.u32());
                if (n % 4 != 0 || r.at + n > size) { fail ("a bundle element has a bad size"); break; }
                const auto* element = r.data + r.at;
                if (n >= 8 && std::memcmp (element, "#bundle\0", 8) == 0)
                {
                    auto inner = decode (element, n, bad, firstError, depth + 1);
                    for (auto& m : inner) out.push_back (std::move (m));
                }
                else
                {
                    Reader m { element, n, 0, {} };
                    if (! readMessage (m, out, time)) fail (m.error);
                }
                r.at += n;
            }
            if (! r.error.empty()) fail (r.error);
            return out;
        }
        if (size % 4 != 0) { fail ("a packet's size must be a multiple of four"); return out; }
        if (! readMessage (r, out, {})) fail (r.error);
        return out;
    }

    struct Writer
    {
        Bytes out;
        void u32 (std::uint32_t v) { for (int s = 24; s >= 0; s -= 8) out.push_back (std::uint8_t (v >> s)); }
        void u64 (std::uint64_t v) { u32 (std::uint32_t (v >> 32)); u32 (std::uint32_t (v)); }
        void pad() { while (out.size() % 4 != 0) out.push_back (0); }
        void text (const std::string& s) { out.insert (out.end(), s.begin(), s.end()); out.push_back (0); pad(); }
    };

    bool isWhole (double d) { return d == std::floor (d); }

    bool partMatches (const std::string& p, std::size_t pi, const std::string& s, std::size_t si)
    {
        while (pi < p.size())
        {
            const char c = p[pi];
            if (c == '*')
            {
                for (std::size_t k = s.size() + 1; k-- > si;)
                    if (partMatches (p, pi + 1, s, k)) return true;
                return false;
            }
            if (c == '?')
            {
                if (si >= s.size()) return false;
                ++pi; ++si;
                continue;
            }
            if (c == '[')
            {
                const auto close = p.find (']', pi + 1);
                if (close == std::string::npos || si >= s.size()) return false;
                auto set = p.substr (pi + 1, close - pi - 1);
                const bool negate = ! set.empty() && set[0] == '!';
                if (negate) set.erase (0, 1);
                bool found = false;
                for (std::size_t k = 0; k < set.size(); ++k)
                {
                    if (k + 2 < set.size() && set[k + 1] == '-')
                    {
                        if (s[si] >= set[k] && s[si] <= set[k + 2]) found = true;
                        k += 2;
                    }
                    else if (s[si] == set[k]) found = true;
                }
                if (found == negate) return false;
                pi = close + 1; ++si;
                continue;
            }
            if (c == '{')
            {
                const auto close = p.find ('}', pi + 1);
                if (close == std::string::npos) return false;
                const auto list = p.substr (pi + 1, close - pi - 1);
                std::size_t start = 0;
                while (start <= list.size())
                {
                    auto comma = list.find (',', start);
                    const auto alt = list.substr (start, comma == std::string::npos ? std::string::npos : comma - start);
                    if (! alt.empty() && s.compare (si, alt.size(), alt) == 0 && partMatches (p, close + 1, s, si + alt.size()))
                        return true;
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
                return false;
            }
            if (si >= s.size() || s[si] != c) return false;
            ++pi; ++si;
        }
        return si == s.size();
    }

    std::vector<std::string> parts (const std::string& address)
    {
        std::vector<std::string> out;
        std::size_t start = 0;
        while (start < address.size())
        {
            auto slash = address.find ('/', start);
            if (slash == std::string::npos) slash = address.size();
            if (slash > start) out.push_back (address.substr (start, slash - start));
            start = slash + 1;
        }
        return out;
    }
}

double timeTagToNumber (std::uint64_t tag)
{
    return double (tag >> 32) + double (tag & 0xffffffffu) / 4294967296.0;
}

std::uint64_t numberToTimeTag (double seconds)
{
    if (! (seconds > 0)) return 1; // "at once"
    const auto whole = std::floor (seconds);
    return (std::uint64_t (whole) << 32) + std::uint64_t (std::llround ((seconds - whole) * 4294967296.0));
}

cv::Array decodePacket (const void* data, std::size_t size, int& bad, std::string& firstError)
{
    return decode (data, size, bad, firstError, 0);
}

bool fits (char tag, const cv::Value& v)
{
    auto isBytes = [] (const cv::Value& x, int count)
    {
        if (! x.isArray() || (count >= 0 && x.asArray().size() != std::size_t (count))) return false;
        for (auto& b : x.asArray())
            if (! b.isNumber() || b.asNumber() < 0 || b.asNumber() > 255 || ! isWhole (b.asNumber())) return false;
        return true;
    };
    const bool number = v.isNumber() && std::isfinite (v.asNumber());
    switch (tag)
    {
        case 'i': return number && isWhole (v.asNumber()) && v.asNumber() >= -2147483648.0 && v.asNumber() <= 2147483647.0;
        case 'h': return number && isWhole (v.asNumber()) && v.asNumber() >= -9223372036854775808.0 && v.asNumber() < 9223372036854775808.0;
        case 'f': case 'd': case 't': return number;
        case 's': case 'S': return v.isString();
        case 'c': return v.isString() && ! v.asString().empty();
        case 'b': return isBytes (v, -1);
        case 'm': return isBytes (v, 4);
        case 'r':
        {
            if (! v.isString()) return false;
            const auto& s = v.asString();
            if (s.empty() || s[0] != '#' || (s.size() != 7 && s.size() != 9)) return false;
            for (std::size_t i = 1; i < s.size(); ++i)
                if (! std::isxdigit (static_cast<unsigned char> (s[i]))) return false;
            return true;
        }
        case 'T': case 'F': case 'N': case 'I': return true;
        default: return false;
    }
}

Bytes encodeMessage (const std::string& address, const cv::Array& args, const std::string& types, std::string& error)
{
    if (address.empty() || address[0] != '/') { error = "an address must start with /"; return {}; }
    if (types.size() != args.size()) { error = "there must be one type for each value"; return {}; }
    for (std::size_t i = 0; i < args.size(); ++i)
        if (! fits (types[i], args[i]))
        {
            error = "value " + std::to_string (i + 1) + " is not a '" + std::string (1, types[i]) + "'";
            return {};
        }

    Writer w;
    w.text (address);
    w.text ("," + types);
    for (std::size_t i = 0; i < args.size(); ++i)
    {
        const auto& v = args[i];
        switch (types[i])
        {
            case 'i': w.u32 (std::uint32_t (std::int32_t (static_cast<long long> (v.asNumber())))); break;
            case 'h': w.u64 (v.isInt() ? std::uint64_t (v.asInt()) : std::uint64_t (static_cast<long long> (v.asNumber()))); break;
            case 'f': { const float f = float (v.asNumber()); std::uint32_t bits; std::memcpy (&bits, &f, 4); w.u32 (bits); break; }
            case 'd': { const double d = v.asNumber(); std::uint64_t bits; std::memcpy (&bits, &d, 8); w.u64 (bits); break; }
            case 's': case 'S': w.text (v.asString()); break;
            case 'c': w.u32 (firstCodePoint (v.asString())); break;
            case 'b':
                w.u32 (std::uint32_t (v.asArray().size()));
                for (auto& b : v.asArray()) w.out.push_back (std::uint8_t (b.asNumber()));
                w.pad();
                break;
            case 'm': for (auto& b : v.asArray()) w.out.push_back (std::uint8_t (b.asNumber())); break;
            case 'r':
            {
                auto hex = v.asString().substr (1);
                if (hex.size() == 6) hex += "FF";
                w.u32 (std::uint32_t (std::stoul (hex, nullptr, 16)));
                break;
            }
            case 't': w.u64 (numberToTimeTag (v.asNumber())); break;
            default: break; // T F N I carry no bytes
        }
    }
    return std::move (w.out);
}

Bytes encodeBundle (const std::vector<Bytes>& messages, double time)
{
    Writer w;
    const char head[8] = { '#', 'b', 'u', 'n', 'd', 'l', 'e', 0 };
    w.out.insert (w.out.end(), head, head + 8);
    w.u64 (numberToTimeTag (time));
    for (auto& m : messages)
    {
        w.u32 (std::uint32_t (m.size()));
        w.out.insert (w.out.end(), m.begin(), m.end());
    }
    return std::move (w.out);
}

bool addressMatches (const std::string& pattern, const std::string& address)
{
    const auto p = parts (pattern), a = parts (address);
    if (p.size() != a.size()) return false;
    for (std::size_t i = 0; i < p.size(); ++i)
        if (! partMatches (p[i], 0, a[i], 0)) return false;
    return true;
}

} // namespace co
