// ScoreFiles.cpp — the XML tree, the zip reader and the inflater (ScoreFiles.h).

#include "ScoreFiles.h"

#include <cb/Text.h>

#include <algorithm>
#include <array>
#include <cstring>

namespace conspire::practice::files
{

// -- XML ---------------------------------------------------------------------------------------------

XmlElement::XmlElement (const XmlElement& other) : tag (other.tag), text (other.text), attributes (other.attributes)
{
    children.reserve (other.children.size());
    for (const auto& child : other.children) children.push_back (std::make_unique<XmlElement> (*child));
}

XmlElement* XmlElement::getChildByName (std::string_view name) const noexcept
{
    for (const auto& child : children)
        if (! child->isTextElement() && child->tag == name) return child.get();
    return nullptr;
}

std::string XmlElement::getAllSubText() const
{
    if (isTextElement()) return text;
    std::string all;
    for (const auto& child : children) all += child->getAllSubText();
    return all;
}

const std::string* XmlElement::find (std::string_view name) const noexcept
{
    for (const auto& [key, value] : attributes)
        if (key == name) return &value;
    return nullptr;
}

std::string XmlElement::getStringAttribute (std::string_view name, const std::string& fallback) const
{
    const auto* value = find (name);
    return value != nullptr ? *value : fallback;
}

double XmlElement::getDoubleAttribute (std::string_view name, double fallback) const
{
    const auto* value = find (name);
    return value != nullptr ? txt::doubleValue (*value) : fallback;
}

int XmlElement::getIntAttribute (std::string_view name, int fallback) const
{
    const auto* value = find (name);
    return value != nullptr ? txt::intValue (*value) : fallback;
}

bool XmlElement::getBoolAttribute (std::string_view name, bool fallback) const
{
    const auto* value = find (name);
    if (value == nullptr) return fallback;
    const auto trimmed = txt::trimStart (*value);
    const char first = trimmed.empty() ? 0 : trimmed.front();
    return first == '1' || first == 't' || first == 'T' || first == 'y' || first == 'Y';
}

void XmlElement::setAttribute (const std::string& name, const std::string& value)
{
    for (auto& [key, existing] : attributes)
        if (key == name) { existing = value; return; }
    attributes.emplace_back (name, value);
}

namespace
{
class XmlParser
{
public:
    explicit XmlParser (std::string_view textToRead) : s (textToRead) {}

    std::unique_ptr<XmlElement> document()
    {
        skipMisc();
        if (! at ('<')) return nullptr;
        auto root = element (0);
        if (root == nullptr) return nullptr;
        skipMisc();
        return i == s.size() ? std::move (root) : nullptr;
    }

private:
    bool at (char c) const noexcept { return i < s.size() && s[i] == c; }
    bool startsHere (std::string_view w) const noexcept { return s.substr (i, w.size()) == w; }
    static bool isSpace (char c) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
    static bool isNameChar (char c) noexcept
    {
        return ! isSpace (c) && c != '>' && c != '/' && c != '=' && c != '<' && c != '"' && c != '\'' && c != 0;
    }
    void skipSpace() noexcept { while (i < s.size() && isSpace (s[i])) ++i; }

    bool skipPast (std::string_view terminator) noexcept
    {
        const auto found = s.find (terminator, i);
        if (found == std::string_view::npos) { i = s.size(); return false; }
        i = found + terminator.size();
        return true;
    }

    /** Whitespace, comments, processing instructions and a DOCTYPE (with its internal subset). */
    void skipMisc()
    {
        for (;;)
        {
            skipSpace();
            if (startsHere ("<?")) { skipPast ("?>"); continue; }
            if (startsHere ("<!--")) { skipPast ("-->"); continue; }
            if (startsHere ("<!DOCTYPE") || startsHere ("<!doctype"))
            {
                int depth = 0;
                for (; i < s.size(); ++i)
                {
                    if (s[i] == '[') ++depth;
                    else if (s[i] == ']') --depth;
                    else if (s[i] == '>' && depth <= 0) { ++i; break; }
                }
                continue;
            }
            return;
        }
    }

    std::string name()
    {
        const auto start = i;
        while (i < s.size() && isNameChar (s[i])) ++i;
        return std::string (s.substr (start, i - start));
    }

    static void appendUtf8 (std::string& out, std::uint32_t c) { txt::appendUtf8 (out, c); }

    std::string decode (std::string_view raw) const
    {
        std::string out;
        out.reserve (raw.size());
        for (std::size_t k = 0; k < raw.size(); ++k)
        {
            if (raw[k] != '&') { out += raw[k]; continue; }
            const auto end = raw.find (';', k);
            if (end == std::string_view::npos || end - k > 12) { out += '&'; continue; }
            const auto entity = raw.substr (k + 1, end - k - 1);
            if (entity == "lt") out += '<';
            else if (entity == "gt") out += '>';
            else if (entity == "amp") out += '&';
            else if (entity == "quot") out += '"';
            else if (entity == "apos") out += '\'';
            else if (! entity.empty() && entity[0] == '#')
            {
                std::uint32_t code = 0;
                const bool hex = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X');
                for (std::size_t d = hex ? 2 : 1; d < entity.size(); ++d)
                {
                    const char c = entity[d];
                    const int v = c >= '0' && c <= '9' ? c - '0'
                                : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10
                                : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                    if (v < 0) break;
                    code = code * (hex ? 16u : 10u) + (std::uint32_t) v;
                }
                appendUtf8 (out, code);
            }
            else { out += '&'; continue; }
            k = end;
        }
        return out;
    }

    std::unique_ptr<XmlElement> element (int depth)
    {
        if (depth > 512 || ! at ('<')) return nullptr;
        ++i;
        auto node = std::make_unique<XmlElement> (name());
        if (node->getTagName().empty()) return nullptr;
        for (;;)
        {
            skipSpace();
            if (startsHere ("/>")) { i += 2; return node; }
            if (at ('>')) { ++i; break; }
            auto key = name();
            if (key.empty()) return nullptr;
            skipSpace();
            if (! at ('=')) return nullptr;
            ++i;
            skipSpace();
            if (! at ('"') && ! at ('\'')) return nullptr;
            const char quote = s[i++];
            const auto end = s.find (quote, i);
            if (end == std::string_view::npos) return nullptr;
            node->setAttribute (key, decode (s.substr (i, end - i)));
            i = end + 1;
        }
        std::string pending;
        const auto flush = [&]
        {
            if (! pending.empty() && ! std::all_of (pending.begin(), pending.end(), isSpace)) node->addText (pending);
            pending.clear();
        };
        while (i < s.size())
        {
            if (startsHere ("</"))
            {
                flush();
                i += 2;
                const auto closing = name();
                skipSpace();
                if (closing != node->getTagName() || ! at ('>')) return nullptr;
                ++i;
                return node;
            }
            if (startsHere ("<!--")) { if (! skipPast ("-->")) return nullptr; continue; }
            if (startsHere ("<?")) { if (! skipPast ("?>")) return nullptr; continue; }
            if (startsHere ("<![CDATA["))
            {
                i += 9;
                const auto end = s.find ("]]>", i);
                if (end == std::string_view::npos) return nullptr;
                pending += s.substr (i, end - i);
                i = end + 3;
                continue;
            }
            if (at ('<'))
            {
                flush();
                auto child = element (depth + 1);
                if (child == nullptr) return nullptr;
                node->addChildElement (child.release());
                continue;
            }
            const auto end = std::min (s.find ('<', i), s.size());
            pending += decode (s.substr (i, end - i));
            i = end;
        }
        return nullptr;
    }

    std::string_view s;
    std::size_t i = 0;
};
}

std::unique_ptr<XmlElement> parseXml (std::string_view text)
{
    return XmlParser (text).document();
}

std::string textFromBytes (const std::uint8_t* data, std::size_t size)
{
    if (size >= 3 && data[0] == 0xef && data[1] == 0xbb && data[2] == 0xbf)
        return std::string (reinterpret_cast<const char*> (data + 3), size - 3);
    if (size >= 2 && ((data[0] == 0xff && data[1] == 0xfe) || (data[0] == 0xfe && data[1] == 0xff)))
    {
        const bool little = data[0] == 0xff;
        std::string out;
        for (std::size_t k = 2; k + 1 < size; k += 2)
        {
            std::uint32_t unit = little ? (data[k] | (data[k + 1] << 8)) : ((data[k] << 8) | data[k + 1]);
            if (unit >= 0xd800 && unit < 0xdc00 && k + 3 < size)
            {
                const std::uint32_t low = little ? (data[k + 2] | (data[k + 3] << 8)) : ((data[k + 2] << 8) | data[k + 3]);
                if (low >= 0xdc00 && low < 0xe000) { unit = 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00); k += 2; }
            }
            txt::appendUtf8 (out, unit);
        }
        return out;
    }
    return std::string (reinterpret_cast<const char*> (data), size);
}

// -- inflate (RFC 1951) ------------------------------------------------------------------------------

namespace
{
struct BitReader
{
    const std::uint8_t* data;
    std::size_t size, at = 0;
    std::uint32_t buffer = 0;
    int count = 0;
    bool failed = false;

    int bits (int n)
    {
        while (count < n)
        {
            if (at >= size) { failed = true; return 0; }
            buffer |= (std::uint32_t) data[at++] << count;
            count += 8;
        }
        const auto value = (int) (buffer & ((1u << n) - 1u));
        buffer >>= n;
        count -= n;
        return value;
    }
    void alignToByte() { buffer = 0; count = 0; }
};

/** Canonical Huffman codes: how many codes of each length, and the symbols in code order. */
struct Huffman
{
    std::array<std::uint16_t, 16> counts {};
    std::vector<std::uint16_t> symbols;

    bool build (const std::uint8_t* lengths, int n)
    {
        counts.fill (0);
        for (int k = 0; k < n; ++k) ++counts[lengths[k]];
        counts[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; ++len)
        {
            left = (left << 1) - counts[(size_t) len];
            if (left < 0) return false;   // over-subscribed
        }
        std::array<std::uint16_t, 16> offsets {};
        for (int len = 1; len < 15; ++len) offsets[(size_t) len + 1] = (std::uint16_t) (offsets[(size_t) len] + counts[(size_t) len]);
        symbols.assign ((size_t) n, 0);
        for (int k = 0; k < n; ++k)
            if (lengths[k] != 0) symbols[offsets[lengths[k]]++] = (std::uint16_t) k;
        return true;
    }

    int decode (BitReader& in) const
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len)
        {
            code |= in.bits (1);
            if (in.failed) return -1;
            const int count = counts[(size_t) len];
            if (code - count < first) return symbols[(size_t) (index + (code - first))];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }
};

constexpr std::uint16_t lengthBase[] { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
constexpr std::uint8_t lengthExtra[] { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
constexpr std::uint16_t distanceBase[] { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
                                         2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
constexpr std::uint8_t distanceExtra[] { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

bool inflateBlock (BitReader& in, const Huffman& literals, const Huffman& distances, std::vector<std::uint8_t>& out, std::size_t limit)
{
    for (;;)
    {
        const int symbol = literals.decode (in);
        if (symbol < 0) return false;
        if (symbol < 256)
        {
            if (out.size() >= limit) return false;
            out.push_back ((std::uint8_t) symbol);
            continue;
        }
        if (symbol == 256) return true;
        const int l = symbol - 257;
        if (l >= 29) return false;
        const auto length = (std::size_t) (lengthBase[l] + in.bits (lengthExtra[l]));
        const int d = distances.decode (in);
        if (d < 0 || d >= 30) return false;
        const auto distance = (std::size_t) (distanceBase[d] + in.bits (distanceExtra[d]));
        if (in.failed || distance > out.size() || out.size() + length > limit) return false;
        const auto from = out.size() - distance;
        for (std::size_t k = 0; k < length; ++k) out.push_back (out[from + k]);
    }
}
}

bool inflate (const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& out, std::size_t limit)
{
    BitReader in { data, size };
    for (bool last = false; ! last;)
    {
        last = in.bits (1) != 0;
        const int type = in.bits (2);
        if (in.failed) return false;
        if (type == 0)
        {
            in.alignToByte();
            if (in.at + 4 > size) return false;
            const auto len = (std::size_t) (data[in.at] | (data[in.at + 1] << 8));
            const auto nlen = (std::size_t) (data[in.at + 2] | (data[in.at + 3] << 8));
            in.at += 4;
            if ((len ^ 0xffff) != nlen || in.at + len > size || out.size() + len > limit) return false;
            out.insert (out.end(), data + in.at, data + in.at + len);
            in.at += len;
        }
        else if (type == 1)
        {
            std::array<std::uint8_t, 288> lengths {};
            for (int k = 0; k < 288; ++k) lengths[(size_t) k] = k < 144 ? 8 : k < 256 ? 9 : k < 280 ? 7 : 8;
            std::array<std::uint8_t, 30> distanceLengths;
            distanceLengths.fill (5);
            Huffman literals, distances;
            literals.build (lengths.data(), 288);
            distances.build (distanceLengths.data(), 30);
            if (! inflateBlock (in, literals, distances, out, limit)) return false;
        }
        else if (type == 2)
        {
            const int nlen = in.bits (5) + 257, ndist = in.bits (5) + 1, ncode = in.bits (4) + 4;
            if (in.failed || nlen > 286 || ndist > 30) return false;
            static constexpr int order[19] { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            std::array<std::uint8_t, 19> codeLengths {};
            for (int k = 0; k < ncode; ++k) codeLengths[(size_t) order[k]] = (std::uint8_t) in.bits (3);
            Huffman lengthCode;
            if (! lengthCode.build (codeLengths.data(), 19)) return false;
            std::array<std::uint8_t, 320> lengths {};
            for (int k = 0; k < nlen + ndist;)
            {
                const int symbol = lengthCode.decode (in);
                if (symbol < 0) return false;
                if (symbol < 16) { lengths[(size_t) k++] = (std::uint8_t) symbol; continue; }
                int repeat = 0;
                std::uint8_t value = 0;
                if (symbol == 16)
                {
                    if (k == 0) return false;
                    value = lengths[(size_t) k - 1];
                    repeat = 3 + in.bits (2);
                }
                else if (symbol == 17) repeat = 3 + in.bits (3);
                else repeat = 11 + in.bits (7);
                if (in.failed || k + repeat > nlen + ndist) return false;
                while (repeat-- > 0) lengths[(size_t) k++] = value;
            }
            if (lengths[256] == 0) return false;   // no end-of-block code
            Huffman literals, distances;
            if (! literals.build (lengths.data(), nlen) || ! distances.build (lengths.data() + nlen, ndist)) return false;
            if (! inflateBlock (in, literals, distances, out, limit)) return false;
        }
        else return false;
    }
    return true;
}

// -- zip ---------------------------------------------------------------------------------------------

namespace
{
std::uint32_t le (const std::uint8_t* p, int n) noexcept
{
    std::uint32_t v = 0;
    for (int k = n - 1; k >= 0; --k) v = (v << 8) | p[k];
    return v;
}
}

bool ZipReader::open (const std::uint8_t* data, std::size_t size)
{
    bytes = data;
    length = size;
    entries.clear();
    if (size < 22) return false;
    // The end-of-central-directory record: 22 bytes and a comment of up to 64 KB, at the end.
    std::size_t end = std::string_view::npos;
    for (std::size_t k = size - 22 + 1; k-- > 0 && size - k <= 22 + 65535;)
        if (le (data + k, 4) == 0x06054b50u) { end = k; break; }
    if (end == std::string_view::npos) return false;
    const auto count = le (data + end + 10, 2);
    auto at = (std::size_t) le (data + end + 16, 4);
    for (std::uint32_t n = 0; n < count; ++n)
    {
        if (at + 46 > size || le (data + at, 4) != 0x02014b50u) return false;
        Entry entry;
        entry.method = (int) le (data + at + 10, 2);
        entry.compressedSize = le (data + at + 20, 4);
        entry.uncompressedSize = le (data + at + 24, 4);
        const auto nameLength = le (data + at + 28, 2), extra = le (data + at + 30, 2), comment = le (data + at + 32, 2);
        entry.localHeaderOffset = le (data + at + 42, 4);
        if (at + 46 + nameLength > size) return false;
        entry.filename.assign (reinterpret_cast<const char*> (data + at + 46), nameLength);
        entries.push_back (std::move (entry));
        at += 46 + nameLength + extra + comment;
    }
    return true;
}

const ZipReader::Entry* ZipReader::getEntry (std::string_view name) const noexcept
{
    for (const auto& entry : entries)
        if (entry.filename == name) return &entry;
    return nullptr;
}

std::optional<std::vector<std::uint8_t>> ZipReader::read (const Entry& entry) const
{
    const auto at = entry.localHeaderOffset;
    if (at + 30 > length || le (bytes + at, 4) != 0x04034b50u) return std::nullopt;
    const auto start = at + 30 + le (bytes + at + 26, 2) + le (bytes + at + 28, 2);
    if (start > length || (std::size_t) entry.compressedSize > length - start) return std::nullopt;
    std::vector<std::uint8_t> out;
    const auto wanted = (std::size_t) entry.uncompressedSize;
    if (entry.method == 0)
        out.assign (bytes + start, bytes + start + std::min (wanted, (std::size_t) entry.compressedSize));
    else if (entry.method == 8)
    {
        out.reserve (wanted);
        if (! inflate (bytes + start, (std::size_t) entry.compressedSize, out, wanted)) return std::nullopt;
    }
    else return std::nullopt;
    if (out.size() != wanted) return std::nullopt;
    return out;
}

} // namespace conspire::practice::files
