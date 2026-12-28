#pragma once
//
// MiniXml.h — the little XML HoSTage still reads and writes, ours. Two places need it until the
// worker programs are ported (step 14): the scanner worker answers with one XML document on its
// standard output (<SCANRESULT><PLUGIN .../></SCANRESULT>), and a plug-in class's description is
// the PLUGIN element as text, which the live worker reads back to load the plug-in.
//
// Elements, attributes and text. Comments, processing instructions (<?xml ...?>), a DOCTYPE and
// CDATA are read past; text between elements is kept but nothing here reads it. The five named
// entities and numeric character references are decoded. Anything malformed is refused whole:
// parse() gives nullopt, never half a tree.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace conspire::host::xml
{

struct Element
{
    std::string tag;
    std::vector<std::pair<std::string, std::string>> attributes;   // in document order
    std::vector<Element> children;
    std::string text;

    bool hasTagName (std::string_view name) const { return tag == name; }

    const std::string* attribute (std::string_view name) const
    {
        for (const auto& [key, value] : attributes)
            if (key == name) return &value;
        return nullptr;
    }

    std::string getStringAttribute (std::string_view name, std::string_view fallback = {}) const
    {
        const auto* value = attribute (name);
        return value != nullptr ? *value : std::string (fallback);
    }

    /** The old reading of a boolean attribute: true for "1", "true" or "yes" (any case), and
        for any other text that starts with a non-zero digit. */
    bool getBoolAttribute (std::string_view name, bool fallback = false) const
    {
        const auto* value = attribute (name);
        if (value == nullptr) return fallback;
        std::string t;
        for (const auto c : *value)
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
                t += (c >= 'A' && c <= 'Z') ? static_cast<char> (c + 32) : c;
        return t == "1" || t == "true" || t == "yes" || (! t.empty() && t[0] >= '1' && t[0] <= '9');
    }

    int getIntAttribute (std::string_view name, int fallback = 0) const
    {
        const auto* value = attribute (name);
        if (value == nullptr) return fallback;
        try { return std::stoi (*value); } catch (...) { return 0; }
    }

    const Element* getChildByName (std::string_view name) const
    {
        for (const auto& child : children)
            if (child.tag == name) return &child;
        return nullptr;
    }

    void setAttribute (std::string name, std::string value)
    {
        for (auto& [key, existing] : attributes)
            if (key == name) { existing = std::move (value); return; }
        attributes.emplace_back (std::move (name), std::move (value));
    }
};

namespace detail
{
    inline void appendUtf8 (std::string& out, std::uint32_t c)
    {
        if (c < 0x80) out += static_cast<char> (c);
        else if (c < 0x800) { out += static_cast<char> (0xc0 | (c >> 6)); out += static_cast<char> (0x80 | (c & 0x3f)); }
        else if (c < 0x10000) { out += static_cast<char> (0xe0 | (c >> 12)); out += static_cast<char> (0x80 | ((c >> 6) & 0x3f)); out += static_cast<char> (0x80 | (c & 0x3f)); }
        else { out += static_cast<char> (0xf0 | (c >> 18)); out += static_cast<char> (0x80 | ((c >> 12) & 0x3f)); out += static_cast<char> (0x80 | ((c >> 6) & 0x3f)); out += static_cast<char> (0x80 | (c & 0x3f)); }
    }

    class Reader
    {
    public:
        explicit Reader (std::string_view textToRead) : text (textToRead) {}

        std::optional<Element> document()
        {
            if (text.substr (0, 3) == "\xef\xbb\xbf") at = 3;
            if (! skipMisc()) return std::nullopt;
            Element root;
            if (! element (root, 0)) return std::nullopt;
            if (! skipMisc() || at != text.size()) return std::nullopt;
            return root;
        }

    private:
        static bool isSpace (char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
        static bool isNameChar (char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                || c == '_' || c == '-' || c == '.' || c == ':' || static_cast<unsigned char> (c) >= 0x80;
        }

        void skipSpace() { while (at < text.size() && isSpace (text[at])) ++at; }
        bool startsHere (std::string_view s) const { return text.substr (at, s.size()) == s; }

        bool skipPast (std::string_view terminator)
        {
            const auto found = text.find (terminator, at);
            if (found == std::string_view::npos) return false;
            at = found + terminator.size();
            return true;
        }

        // Whitespace, comments, processing instructions and a DOCTYPE, outside the root.
        bool skipMisc()
        {
            for (;;)
            {
                skipSpace();
                if (startsHere ("<?")) { if (! skipPast ("?>")) return false; }
                else if (startsHere ("<!--")) { if (! skipPast ("-->")) return false; }
                else if (startsHere ("<!DOCTYPE")) { if (! skipPast (">")) return false; }
                else return true;
            }
        }

        std::string name()
        {
            const auto start = at;
            while (at < text.size() && isNameChar (text[at])) ++at;
            return std::string (text.substr (start, at - start));
        }

        bool decode (std::string_view raw, std::string& out)
        {
            for (std::size_t i = 0; i < raw.size(); ++i)
            {
                if (raw[i] != '&') { out += raw[i]; continue; }
                const auto end = raw.find (';', i);
                if (end == std::string_view::npos) return false;
                const auto entity = raw.substr (i + 1, end - i - 1);
                if (entity == "lt") out += '<';
                else if (entity == "gt") out += '>';
                else if (entity == "amp") out += '&';
                else if (entity == "quot") out += '"';
                else if (entity == "apos") out += '\'';
                else if (! entity.empty() && entity[0] == '#')
                {
                    std::uint32_t code = 0;
                    const bool hex = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X');
                    const auto digits = entity.substr (hex ? 2 : 1);
                    if (digits.empty()) return false;
                    for (const auto c : digits)
                    {
                        int d = -1;
                        if (c >= '0' && c <= '9') d = c - '0';
                        else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                        else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                        if (d < 0 || code > 0x10ffff) return false;
                        code = code * (hex ? 16u : 10u) + static_cast<std::uint32_t> (d);
                    }
                    if (code == 0 || code > 0x10ffff) return false;
                    appendUtf8 (out, code);
                }
                else return false;
                i = end;
            }
            return true;
        }

        bool element (Element& out, int depth)
        {
            if (depth > 256 || at >= text.size() || text[at] != '<') return false;
            ++at;
            out.tag = name();
            if (out.tag.empty()) return false;

            for (;;)
            {
                skipSpace();
                if (at >= text.size()) return false;
                if (startsHere ("/>")) { at += 2; return true; }
                if (text[at] == '>') { ++at; break; }
                auto key = name();
                if (key.empty()) return false;
                skipSpace();
                if (at >= text.size() || text[at] != '=') return false;
                ++at;
                skipSpace();
                if (at >= text.size() || (text[at] != '"' && text[at] != '\'')) return false;
                const auto quote = text[at++];
                const auto end = text.find (quote, at);
                if (end == std::string_view::npos) return false;
                std::string value;
                if (! decode (text.substr (at, end - at), value)) return false;
                at = end + 1;
                out.setAttribute (std::move (key), std::move (value));
            }

            for (;;)
            {
                if (at >= text.size()) return false;
                if (startsHere ("</"))
                {
                    at += 2;
                    if (name() != out.tag) return false;
                    skipSpace();
                    if (at >= text.size() || text[at] != '>') return false;
                    ++at;
                    return true;
                }
                if (startsHere ("<!--")) { if (! skipPast ("-->")) return false; continue; }
                if (startsHere ("<?")) { if (! skipPast ("?>")) return false; continue; }
                if (startsHere ("<![CDATA["))
                {
                    at += 9;
                    const auto end = text.find ("]]>", at);
                    if (end == std::string_view::npos) return false;
                    out.text += text.substr (at, end - at);
                    at = end + 3;
                    continue;
                }
                if (text[at] == '<')
                {
                    Element child;
                    if (! element (child, depth + 1)) return false;
                    out.children.push_back (std::move (child));
                    continue;
                }
                const auto end = text.find ('<', at);
                if (end == std::string_view::npos) return false;
                if (! decode (text.substr (at, end - at), out.text)) return false;
                at = end;
            }
        }

        std::string_view text;
        std::size_t at = 0;
    };

    inline std::string escaped (std::string_view raw)
    {
        std::string out;
        for (const auto c : raw)
        {
            switch (c)
            {
                case '&':  out += "&amp;"; break;
                case '<':  out += "&lt;"; break;
                case '>':  out += "&gt;"; break;
                case '"':  out += "&quot;"; break;
                case '\'': out += "&apos;"; break;
                case '\n': out += "&#10;"; break;
                case '\r': out += "&#13;"; break;
                case '\t': out += "&#9;"; break;
                default:   out += c; break;
            }
        }
        return out;
    }
}

/** Reads a whole document; nullopt when it is not one. */
inline std::optional<Element> parse (std::string_view text)
{
    return detail::Reader (text).document();
}

/** One element as single-line text, its attributes in the order they were read. */
inline std::string toString (const Element& element)
{
    std::string out = "<" + element.tag;
    for (const auto& [key, value] : element.attributes)
        out += " " + key + "=\"" + detail::escaped (value) + "\"";
    if (element.children.empty() && element.text.empty())
        return out + "/>";
    out += ">";
    for (const auto& child : element.children)
        out += toString (child);
    out += detail::escaped (element.text);
    return out + "</" + element.tag + ">";
}

} // namespace conspire::host::xml
