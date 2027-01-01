#include "cv/Json.h"

#include "cb/Number.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <system_error>

namespace cv
{

ParseError::ParseError (std::size_t offsetIn, const std::string& message)
    : std::runtime_error ("JSON at byte " + std::to_string (offsetIn) + ": " + message),
      offset (offsetIn)
{
}

// =============================================================================================
// Reading

namespace
{

class Reader
{
public:
    Reader (std::string_view textIn, const ReadOptions& optionsIn) : text (textIn), options (optionsIn) {}

    Value readDocument()
    {
        skipSpace();
        Value v = readValue (0);
        skipSpace();
        if (pos != text.size())
            fail ("unexpected text after the value");
        return v;
    }

private:
    std::string_view text;
    const ReadOptions& options;
    std::size_t pos = 0;

    [[noreturn]] void fail (const std::string& message) const { throw ParseError (pos, message); }

    bool atEnd() const { return pos >= text.size(); }
    char peek() const { return atEnd() ? '\0' : text[pos]; }

    void skipSpace()
    {
        while (! atEnd())
        {
            const char c = text[pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                ++pos;
            else
                break;
        }
    }

    void expectWord (std::string_view word)
    {
        if (text.substr (pos, word.size()) != word)
            fail ("unknown word");
        pos += word.size();
    }

    Value readValue (int depth)
    {
        if (atEnd())
            fail ("the text ends where a value should be");

        switch (text[pos])
        {
            case '{': return readObject (depth + 1);
            case '[': return readArray (depth + 1);
            case '"': return Value (readString());
            case 't': expectWord ("true");  return Value (true);
            case 'f': expectWord ("false"); return Value (false);
            case 'n': expectWord ("null");  return Value();
            default:  break;
        }

        if (text[pos] == '-' || (text[pos] >= '0' && text[pos] <= '9'))
            return readNumber();

        fail ("a value cannot start with this character");
    }

    void checkDepth (int depth) const
    {
        if (depth > options.maxDepth)
            fail ("nested deeper than " + std::to_string (options.maxDepth) + " levels");
    }

    Value readArray (int depth)
    {
        checkDepth (depth);
        ++pos; // [
        Array items;
        skipSpace();
        if (peek() == ']')
        {
            ++pos;
            return Value (std::move (items));
        }
        for (;;)
        {
            skipSpace();
            items.push_back (readValue (depth));
            skipSpace();
            if (peek() == ',') { ++pos; continue; }
            if (peek() == ']') { ++pos; break; }
            fail ("expected , or ] in a list");
        }
        return Value (std::move (items));
    }

    Value readObject (int depth)
    {
        checkDepth (depth);
        ++pos; // {
        Object members;
        skipSpace();
        if (peek() == '}')
        {
            ++pos;
            return Value (std::move (members));
        }
        for (;;)
        {
            skipSpace();
            if (peek() != '"')
                fail ("expected a key in quotes");
            const std::size_t keyAt = pos;
            std::string key = readString();
            skipSpace();
            if (peek() != ':')
                fail ("expected : after a key");
            ++pos;
            skipSpace();
            Value v = readValue (depth);

            if (options.duplicateKeys == ReadOptions::DuplicateKeys::reject && members.contains (key))
                throw ParseError (keyAt, "the key \"" + key + "\" is given twice");
            members.set (std::move (key), std::move (v)); // first place, last value

            skipSpace();
            if (peek() == ',') { ++pos; continue; }
            if (peek() == '}') { ++pos; break; }
            fail ("expected , or } in an object");
        }
        return Value (std::move (members));
    }

    // JSON's number grammar, checked by hand, then converted by from_chars, which on its own
    // would accept forms JSON does not ("+1", "1.", ".5", "01", "0x1p3").
    Value readNumber()
    {
        const std::size_t start = pos;
        bool whole = true;

        if (peek() == '-') ++pos;

        if (peek() == '0')
        {
            ++pos;
        }
        else if (peek() >= '1' && peek() <= '9')
        {
            while (peek() >= '0' && peek() <= '9') ++pos;
        }
        else
        {
            fail ("a minus sign must be followed by a digit");
        }

        if (peek() == '.')
        {
            whole = false;
            ++pos;
            if (! (peek() >= '0' && peek() <= '9'))
                fail ("a decimal point must be followed by a digit");
            while (peek() >= '0' && peek() <= '9') ++pos;
        }

        if (peek() == 'e' || peek() == 'E')
        {
            whole = false;
            ++pos;
            if (peek() == '+' || peek() == '-') ++pos;
            if (! (peek() >= '0' && peek() <= '9'))
                fail ("an exponent must have digits");
            while (peek() >= '0' && peek() <= '9') ++pos;
        }

        const char* first = text.data() + start;
        const char* last = text.data() + pos;

        // "-0" is the decimal -0.0: a whole zero has no sign to keep.
        const bool negativeZero = (last - first == 2 && first[0] == '-' && first[1] == '0');

        if (whole && ! negativeZero)
        {
            std::int64_t i = 0;
            const auto r = std::from_chars (first, last, i);
            if (r.ec == std::errc() && r.ptr == last)
                return Value (static_cast<long long> (i));
            // Out of range: fall through to a decimal number.
        }

        double d = 0;
        const auto r = cb::readDouble (first, last, d);
        if (r.ptr != last)
        {
            pos = start;
            fail ("not a number");
        }
        if (r.ec == std::errc::result_out_of_range)
        {
            // Past the largest double, or so small it rounds to zero. from_chars leaves d alone
            // then, so which one it is comes from the text. JavaScript reads the first as
            // Infinity, which JSON cannot hold, and the second as 0 with its sign.
            if (exceedsOne (first, last))
            {
                pos = start;
                fail ("the number is too large for a double");
            }
            d = (first[0] == '-') ? -0.0 : 0.0;
        }
        return Value (d);
    }

    // Whether a number already checked against JSON's grammar is at least 1 in size: the place of
    // its first non-zero digit, plus its exponent.
    static bool exceedsOne (const char* p, const char* last)
    {
        if (*p == '-') ++p;
        long long place = 0; // digits of its size before the point: 1 for 1..9, 0 for 0.x, -1 for 0.0x
        bool seen = false;
        for (; p != last && *p >= '0' && *p <= '9'; ++p)
        {
            if (*p != '0') seen = true;
            if (seen) ++place;
        }
        if (p != last && *p == '.')
        {
            for (++p; p != last && *p >= '0' && *p <= '9'; ++p)
            {
                if (seen) continue;
                if (*p != '0') seen = true;
                else --place;
            }
        }
        long long exponent = 0;
        if (p != last && (*p == 'e' || *p == 'E'))
        {
            ++p;
            const bool negative = (*p == '-');
            if (*p == '+' || *p == '-') ++p;
            for (; p != last; ++p)
                exponent = std::min (exponent * 10 + (*p - '0'), 1000000000LL);
            if (negative) exponent = -exponent;
        }
        return seen && place + exponent > 0;
    }

    unsigned readHex4()
    {
        unsigned u = 0;
        for (int i = 0; i < 4; ++i)
        {
            const char c = peek();
            u <<= 4;
            if (c >= '0' && c <= '9')      u |= unsigned (c - '0');
            else if (c >= 'a' && c <= 'f') u |= unsigned (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') u |= unsigned (c - 'A' + 10);
            else fail ("\\u must be followed by four hex digits");
            ++pos;
        }
        return u;
    }

    static void appendUtf8 (std::string& out, std::uint32_t cp)
    {
        if (cp < 0x80)
        {
            out += char (cp);
        }
        else if (cp < 0x800)
        {
            out += char (0xC0 | (cp >> 6));
            out += char (0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += char (0xE0 | (cp >> 12));
            out += char (0x80 | ((cp >> 6) & 0x3F));
            out += char (0x80 | (cp & 0x3F));
        }
        else
        {
            out += char (0xF0 | (cp >> 18));
            out += char (0x80 | ((cp >> 12) & 0x3F));
            out += char (0x80 | ((cp >> 6) & 0x3F));
            out += char (0x80 | (cp & 0x3F));
        }
    }

    // Checks one UTF-8 sequence at pos and copies it. Overlong forms, surrogates and code points
    // past U+10FFFF are refused.
    void copyUtf8 (std::string& out)
    {
        const auto b0 = static_cast<unsigned char> (text[pos]);
        int length;
        std::uint32_t cp;
        if (b0 < 0x80)                { length = 1; cp = b0; }
        else if ((b0 & 0xE0) == 0xC0) { length = 2; cp = b0 & 0x1F; }
        else if ((b0 & 0xF0) == 0xE0) { length = 3; cp = b0 & 0x0F; }
        else if ((b0 & 0xF8) == 0xF0) { length = 4; cp = b0 & 0x07; }
        else fail ("the text is not valid UTF-8");

        if (pos + std::size_t (length) > text.size())
            fail ("the text is not valid UTF-8");

        for (int i = 1; i < length; ++i)
        {
            const auto b = static_cast<unsigned char> (text[pos + std::size_t (i)]);
            if ((b & 0xC0) != 0x80)
                fail ("the text is not valid UTF-8");
            cp = (cp << 6) | (b & 0x3F);
        }

        static constexpr std::uint32_t smallest[] = { 0, 0, 0x80, 0x800, 0x10000 };
        if (cp < smallest[length] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            fail ("the text is not valid UTF-8");

        out.append (text.substr (pos, std::size_t (length)));
        pos += std::size_t (length);
    }

    std::string readString()
    {
        ++pos; // opening quote
        std::string out;
        for (;;)
        {
            if (atEnd())
                fail ("the text ends inside a string");

            const char c = text[pos];
            if (c == '"')
            {
                ++pos;
                return out;
            }
            if (static_cast<unsigned char> (c) < 0x20)
                fail ("a control character must be escaped in a string");

            if (c != '\\')
            {
                copyUtf8 (out);
                continue;
            }

            ++pos; // backslash
            if (atEnd())
                fail ("the text ends inside a string");
            const char e = text[pos++];
            switch (e)
            {
                case '"':  out += '"';  break;
                case '\\': out += '\\'; break;
                case '/':  out += '/';  break;
                case 'b':  out += '\b'; break;
                case 'f':  out += '\f'; break;
                case 'n':  out += '\n'; break;
                case 'r':  out += '\r'; break;
                case 't':  out += '\t'; break;
                case 'u':
                {
                    const std::size_t escapeAt = pos - 2;
                    std::uint32_t cp = readHex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF)
                    {
                        if (text.substr (pos, 2) != "\\u")
                            throw ParseError (escapeAt, "half a surrogate pair: UTF-8 cannot hold it");
                        pos += 2;
                        const std::uint32_t low = readHex4();
                        if (low < 0xDC00 || low > 0xDFFF)
                            throw ParseError (escapeAt, "half a surrogate pair: UTF-8 cannot hold it");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    }
                    else if (cp >= 0xDC00 && cp <= 0xDFFF)
                    {
                        throw ParseError (escapeAt, "half a surrogate pair: UTF-8 cannot hold it");
                    }
                    appendUtf8 (out, cp);
                    break;
                }
                default:
                    --pos;
                    fail ("unknown escape in a string");
            }
        }
    }
};

// =============================================================================================
// Writing

class Writer
{
public:
    explicit Writer (const WriteOptions& optionsIn) : options (optionsIn) {}

    std::string out;

    void write (const Value& v, int depth)
    {
        // Each level is a call inside a call: stop before a value built too deep runs out of stack.
        if (depth > options.maxDepth)
            throw WriteError ("the value is nested too deeply to write");
        switch (v.type())
        {
            case Value::Type::null:    out += "null"; return;
            case Value::Type::boolean: out += v.asBool() ? "true" : "false"; return;
            case Value::Type::integer: writeInt (v.asInt()); return;
            case Value::Type::decimal: writeDouble (v.asDouble()); return;
            case Value::Type::string:  writeString (v.asString()); return;
            case Value::Type::array:   writeArray (v.asArray(), depth); return;
            case Value::Type::object:  writeObject (v.asObject(), depth); return;
            case Value::Type::binary:
                if (options.binary == WriteOptions::Binary::null) { out += "null"; return; }
                throw WriteError ("binary data has no JSON form; encode it before writing");
        }
    }

private:
    const WriteOptions& options;

    void newline (int depth)
    {
        if (! options.pretty)
            return;
        out += '\n';
        out.append (std::size_t (depth * options.indent), ' ');
    }

    void writeInt (std::int64_t i)
    {
        std::array<char, 24> buffer;
        const auto r = std::to_chars (buffer.data(), buffer.data() + buffer.size(), i);
        out.append (buffer.data(), r.ptr);
    }

    void writeDouble (double d)
    {
        if (! std::isfinite (d))
        {
            if (options.nonFinite == WriteOptions::NonFinite::null)
            {
                out += "null";
                return;
            }
            throw WriteError ("infinity and NaN have no JSON form");
        }
        out += formatDouble (d);
    }

    void writeString (const std::string& s)
    {
        static constexpr char hex[] = "0123456789abcdef";
        out += '"';
        for (std::size_t i = 0; i < s.size(); ++i)
        {
            const char c = s[i];
            switch (c)
            {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b";  break;
                case '\f': out += "\\f";  break;
                case '\n': out += "\\n";  break;
                case '\r': out += "\\r";  break;
                case '\t': out += "\\t";  break;
                default:
                    if (static_cast<unsigned char> (c) < 0x20)
                    {
                        out += "\\u00";
                        out += hex[(c >> 4) & 0xF];
                        out += hex[c & 0xF];
                    }
                    else if (static_cast<unsigned char> (c) < 0x80)
                    {
                        out += c;
                    }
                    else if (const auto length = utf8Length (s, i); length > 0)
                    {
                        out.append (s, i, length); // UTF-8 as it is
                        i += length - 1;
                    }
                    else
                    {
                        // Not UTF-8 (a name in Latin-1, say). The reader refuses such a byte, so
                        // written as it is the file could not be loaded again.
                        out += "\xEF\xBF\xBD"; // U+FFFD
                    }
            }
        }
        out += '"';
    }

    // The length of the UTF-8 sequence at s[at], or 0 when it is not one the reader accepts:
    // cut short, overlong, a surrogate or past U+10FFFF.
    static std::size_t utf8Length (const std::string& s, std::size_t at)
    {
        const auto b0 = static_cast<unsigned char> (s[at]);
        std::size_t length;
        std::uint32_t cp;
        if ((b0 & 0xE0) == 0xC0)      { length = 2; cp = b0 & 0x1F; }
        else if ((b0 & 0xF0) == 0xE0) { length = 3; cp = b0 & 0x0F; }
        else if ((b0 & 0xF8) == 0xF0) { length = 4; cp = b0 & 0x07; }
        else return 0;
        if (at + length > s.size()) return 0;
        for (std::size_t k = 1; k < length; ++k)
        {
            const auto b = static_cast<unsigned char> (s[at + k]);
            if ((b & 0xC0) != 0x80) return 0;
            cp = (cp << 6) | (b & 0x3F);
        }
        static constexpr std::uint32_t smallest[] = { 0, 0, 0x80, 0x800, 0x10000 };
        if (cp < smallest[length] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
        return length;
    }

    void writeArray (const Array& items, int depth)
    {
        if (items.empty())
        {
            out += "[]";
            return;
        }
        out += '[';
        bool first = true;
        for (const auto& item : items)
        {
            if (! first) out += ',';
            first = false;
            newline (depth + 1);
            write (item, depth + 1);
        }
        newline (depth);
        out += ']';
    }

    void writeObject (const Object& members, int depth)
    {
        if (members.empty())
        {
            out += "{}";
            return;
        }
        out += '{';
        bool first = true;
        for (const auto& [key, value] : members)
        {
            if (! first) out += ',';
            first = false;
            newline (depth + 1);
            writeString (key);
            out += options.pretty ? ": " : ":";
            write (value, depth + 1);
        }
        newline (depth);
        out += '}';
    }
};

} // namespace

Value parse (std::string_view text, const ReadOptions& options)
{
    return Reader (text, options).readDocument();
}

std::string write (const Value& value, const WriteOptions& options)
{
    Writer w (options);
    w.write (value, 0);
    return std::move (w.out);
}

std::string formatDouble (double d)
{
    if (! std::isfinite (d))
        throw WriteError ("infinity and NaN have no JSON form");

    std::array<char, 32> buffer;
    const auto r = std::to_chars (buffer.data(), buffer.data() + buffer.size(), d);
    std::string s (buffer.data(), r.ptr);

    // Keep it a decimal number when it is read back: "1" would come back whole.
    if (s.find_first_of (".eE") == std::string::npos)
        s += ".0";
    return s;
}

} // namespace cv
