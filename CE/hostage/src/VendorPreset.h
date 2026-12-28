#pragma once

#include "HostTypes.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>

namespace conspire::host
{
inline int presetProgramIndex (const std::string& locator)
{
    const auto token = txt::fromLastOccurrenceOf (locator, "/", false, false);
    int index = 0;
    if (token.empty()) return -1;
    for (auto c : token)
    {
        if (c < '0' || c > '9') return -1;
        const int digit = (int) (c - '0');
        if (index > (std::numeric_limits<int>::max() - digit) / 10) return -1;
        index = index * 10 + digit;
    }
    return index;
}

/** "stateFile" is a file from a preset folder assigned to one plug-in: the plug-in's own saved
    state written to disk under a vendor's extension (Sugar Bytes' .sbtr, for one). It is only
    ever indexed from a folder the host has test-loaded into that plug-in and seen take. */
inline bool isVendorPresetSource (const std::string& source)
{
    return source == "vstpreset" || source == "nksf" || source == "fxp" || source == "spire" || source == "h2p"
        || source == "stateFile";
}

/** The file formats read by name rather than as a plug-in's raw saved state. */
inline bool isNamedVendorPresetFile (const fs::path& file)
{
    // ported: the old file's hasFileExtension ("vstpreset;nksf;fxp;spf2;h2p"), any case
    const auto extension = cb::lowerExtension (file);
    return extension == "vstpreset" || extension == "nksf" || extension == "fxp" || extension == "spf2"
        || extension == "h2p";
}

// The u-he MIDI program selector reports numbered slots, not its disk preset library.
// Keep this vendor-specific: another synth may have an actual sound called "Program 1".
inline bool isUheProgramSlot (const std::string& instrument, const std::string& vendor,
                                const std::string& name)
{
    if ((! txt::equalsIgnoreCase (instrument, "Zebra3") && ! txt::equalsIgnoreCase (instrument, "TyrellN6"))
        || ! txt::equalsIgnoreCase (vendor, "u-he")) return false;
    const auto lower = txt::toLowerCase (txt::trim (name));
    for (const auto* prefix : { "program", "preset", "slot" })
        if (txt::startsWith (lower, prefix))
        {
            auto suffix = lower.substr (std::strlen (prefix));
            const auto first = suffix.find_first_not_of (" _-#");   // ported: trimCharactersAtStart
            suffix = first == std::string::npos ? std::string() : suffix.substr (first);
            if (! suffix.empty() && txt::containsOnly (suffix, "0123456789")) return true;
        }
    return false;
}

struct VendorPreset
{
    std::string sourceType, instrument, manufacturer, name, category, error;
    std::vector<std::uint8_t> componentState;
    cv::Value parameters;
    explicit operator bool() const { return error.empty() && ! sourceType.empty(); }
};

namespace vendor_preset_detail
{
// NKS metadata is MessagePack, preceded by a four-byte version. Bound every count before
// allocating or descending: presets are external files, and a bad one must only skip itself.
class MessagePack
{
public:
    MessagePack (const void* bytes, size_t length) : data (static_cast<const std::uint8_t*> (bytes)), size (length) {}
    bool valid = true;
    cv::Value read (int depth = 0)
    {
        if (depth > 24 || pos >= size) { valid = false; return {}; }
        const auto tag = number (1);
        if (tag <= 0x7f) return static_cast<int> (tag);
        if (tag >= 0xe0) return static_cast<int> (static_cast<std::int8_t> (tag));
        if ((tag & 0xe0) == 0xa0) return string (tag & 31);
        if ((tag & 0xf0) == 0x90) return array (tag & 15, depth);
        if ((tag & 0xf0) == 0x80) return map (tag & 15, depth);
        switch (tag)
        {
            case 0xc0: return {};
            case 0xc2: return false;
            case 0xc3: return true;
            case 0xcc: return static_cast<long long> (number (1));
            case 0xcd: return static_cast<long long> (number (2));
            case 0xce: return static_cast<long long> (number (4));
            case 0xcf: return static_cast<long long> (number (8));
            case 0xd0: return static_cast<int> (static_cast<std::int8_t> (number (1)));
            case 0xd1: return static_cast<int> (static_cast<std::int16_t> (number (2)));
            case 0xd2: return static_cast<int> (static_cast<std::int32_t> (number (4)));
            case 0xd3: return static_cast<long long> (number (8));
            case 0xd9: return string (number (1));
            case 0xda: return string (number (2));
            case 0xdb: return string (number (4));
            case 0xdc: return array (number (2), depth);
            case 0xdd: return array (number (4), depth);
            case 0xde: return map (number (2), depth);
            case 0xdf: return map (number (4), depth);
            case 0xca: { auto bits = static_cast<std::uint32_t> (number (4)); float f; std::memcpy (&f, &bits, 4); return (double) f; }
            case 0xcb: { auto bits = number (8); double d; std::memcpy (&d, &bits, 8); return d; }
            default: valid = false; return {};
        }
    }
private:
    const std::uint8_t* data;
    size_t size, pos = 0;
    std::uint64_t number (size_t count)
    {
        if (count > size - pos) { valid = false; return 0; }
        std::uint64_t result = 0;
        while (count-- != 0) result = (result << 8) | data[pos++];
        return result;
    }
    cv::Value string (std::uint64_t count)
    {
        if (count > size - pos || count > 1024 * 1024) { valid = false; return {}; }
        auto result = std::string (reinterpret_cast<const char*> (data + pos), static_cast<size_t> (count));
        pos += static_cast<size_t> (count);
        return result;
    }
    cv::Value array (std::uint64_t count, int depth)
    {
        if (count > size - pos || count > 65536) { valid = false; return {}; }
        cv::Array result;
        while (count-- != 0 && valid) result.push_back (read (depth + 1));
        return result;
    }
    cv::Value map (std::uint64_t count, int depth)
    {
        if (count > (size - pos) / 2 || count > 65536) { valid = false; return {}; }
        cv::Object object;
        while (count-- != 0 && valid)
        {
            const auto key = read (depth + 1);
            if (! key.isString() || key.asString().empty()) { valid = false; break; }
            auto value = read (depth + 1);
            object.set (key.asString(), std::move (value));
        }
        return cv::Value (std::move (object));
    }
};

// ported: the old file read these through the old framework's byte-order helpers.
inline std::uint32_t littleEndianInt (const std::uint8_t* p)
{
    return (std::uint32_t) p[0] | ((std::uint32_t) p[1] << 8) | ((std::uint32_t) p[2] << 16) | ((std::uint32_t) p[3] << 24);
}
inline std::uint32_t bigEndianInt (const std::uint8_t* p)
{
    return ((std::uint32_t) p[0] << 24) | ((std::uint32_t) p[1] << 16) | ((std::uint32_t) p[2] << 8) | (std::uint32_t) p[3];
}

// -- a small XML reader ---------------------------------------------------------------------------
//
// ported: the old file asked the old framework's XML parser two things, and these are ours: is a
// text well-formed XML (a Surge XT patch's content), and what does its root element say for one
// attribute (a plug-in description's uniqueId). Elements, attributes, text, comments, CDATA,
// processing instructions and a DOCTYPE; the five named entities and numeric ones. No DTD is read.

class XmlScan
{
public:
    explicit XmlScan (std::string_view textToRead) : text (textToRead) {}

    /** True when the whole text is one well-formed document. The root's attributes are kept. */
    bool document()
    {
        if (text.substr (0, 3) == "\xEF\xBB\xBF") at = 3;
        if (! misc (true)) return false;
        if (! element (0, true)) return false;
        if (! misc (false)) return false;
        return at == text.size();
    }

    std::map<std::string, std::string> rootAttributes;

private:
    std::string_view text;
    size_t at = 0;

    bool startsHere (std::string_view s) const { return text.substr (at, s.size()) == s; }
    void spaces() { while (at < text.size() && txt::isSpace (text[at])) ++at; }
    bool skipPast (std::string_view end)
    {
        const auto found = text.find (end, at);
        if (found == std::string_view::npos) return false;
        at = found + end.size();
        return true;
    }
    static bool nameChar (char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == ':'
            || c == '-' || c == '.' || (unsigned char) c >= 0x80;
    }
    std::string name()
    {
        const auto start = at;
        if (at < text.size() && (text[at] == '-' || text[at] == '.' || (text[at] >= '0' && text[at] <= '9'))) return {};
        while (at < text.size() && nameChar (text[at])) ++at;
        return std::string (text.substr (start, at - start));
    }

    /** Comments, processing instructions and (before the root only) a DOCTYPE. */
    bool misc (bool beforeRoot)
    {
        for (;;)
        {
            spaces();
            if (startsHere ("<?"))        { if (! skipPast ("?>")) return false; }
            else if (startsHere ("<!--")) { if (! skipPast ("-->")) return false; }
            else if (beforeRoot && startsHere ("<!DOCTYPE"))
            {
                int depth = 0;
                for (; at < text.size(); ++at)
                {
                    if (text[at] == '[') ++depth;
                    else if (text[at] == ']') --depth;
                    else if (text[at] == '>' && depth <= 0) break;
                }
                if (at >= text.size()) return false;
                ++at;
            }
            else return true;
        }
    }

    bool entity (std::string& out)
    {
        const auto end = text.find (';', at);
        if (end == std::string_view::npos || end - at > 12) return false;
        const auto ref = text.substr (at + 1, end - at - 1);
        if (ref == "lt") out += '<';
        else if (ref == "gt") out += '>';
        else if (ref == "amp") out += '&';
        else if (ref == "quot") out += '"';
        else if (ref == "apos") out += '\'';
        else if (ref.size() > 1 && ref[0] == '#')
        {
            const bool hex = ref[1] == 'x' || ref[1] == 'X';
            const auto digits = ref.substr (hex ? 2 : 1);
            if (digits.empty()) return false;
            std::uint32_t code = 0;
            for (const auto c : digits)
            {
                int d = -1;
                if (c >= '0' && c <= '9') d = c - '0';
                else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                if (d < 0 || code > 0x10ffff) return false;
                code = code * (hex ? 16u : 10u) + (std::uint32_t) d;
            }
            txt::appendUtf8 (out, code);
        }
        else return false;
        at = end + 1;
        return true;
    }

    bool element (int depth, bool isRoot)
    {
        if (depth > 256 || ! startsHere ("<")) return false;
        ++at;
        const auto tag = name();
        if (tag.empty()) return false;
        for (;;)
        {
            const auto before = at;
            spaces();
            if (startsHere ("/>")) { at += 2; return true; }
            if (startsHere (">")) { ++at; break; }
            if (at == before) return false;   // attributes are separated by space
            const auto key = name();
            if (key.empty()) return false;
            spaces();
            if (! startsHere ("=")) return false;
            ++at;
            spaces();
            if (at >= text.size() || (text[at] != '"' && text[at] != '\'')) return false;
            const auto quote = text[at++];
            std::string value;
            while (at < text.size() && text[at] != quote)
            {
                if (text[at] == '<') return false;
                if (text[at] == '&') { if (! entity (value)) return false; continue; }
                value += text[at++];
            }
            if (at >= text.size()) return false;
            ++at;
            if (isRoot) rootAttributes[key] = value;
        }
        // content
        for (;;)
        {
            if (at >= text.size()) return false;
            if (startsHere ("</"))
            {
                at += 2;
                if (name() != tag) return false;
                spaces();
                if (! startsHere (">")) return false;
                ++at;
                return true;
            }
            if (startsHere ("<!--"))      { if (! skipPast ("-->")) return false; continue; }
            if (startsHere ("<![CDATA[")) { if (! skipPast ("]]>")) return false; continue; }
            if (startsHere ("<?"))        { if (! skipPast ("?>")) return false; continue; }
            if (startsHere ("<"))         { if (! element (depth + 1, false)) return false; continue; }
            if (text[at] == '&')          { std::string ignored; if (! entity (ignored)) return false; continue; }
            ++at;
        }
    }
};

/** Whether `text` is one well-formed XML document. */
inline bool isWellFormedXml (std::string_view text)
{
    XmlScan scan (text);
    return scan.document();
}

/** One attribute of the root element of an XML document, when the document reads and has it. */
inline std::optional<std::string> xmlRootAttribute (std::string_view text, const std::string& attribute)
{
    XmlScan scan (text);
    if (! scan.document()) return std::nullopt;
    const auto found = scan.rootAttributes.find (attribute);
    if (found == scan.rootAttributes.end()) return std::nullopt;
    return found->second;
}
}

/** reFX names every Vanguard preset with a two-letter type code ("LD Clav Man", "PD Warm"),
    and the .fxp carries no category of its own; the code is the category. */
inline std::string vanguardCategory (const std::string& presetName)
{
    static const std::pair<const char*, const char*> codes[] {
        { "LD", "Lead" }, { "AR", "Arp" }, { "SY", "Synth" }, { "PD", "Pad" }, { "BA", "Bass" },
        { "TG", "Trance gate" }, { "FX", "FX" }, { "PL", "Pluck" }, { "AT", "Atmosphere" },
        { "SQ", "Sequence" }, { "DR", "Drums" }, { "OR", "Organ" }, { "CH", "Chord" },
        { "ST", "Strings" }, { "PN", "Piano" }, { "BL", "Bell" }, { "GT", "Guitar" },
        { "MA", "Mallet" }, { "BR", "Brass" }, { "VO", "Vocal" }, { "KY", "Keys" }, { "KB", "Keys" } };
    const auto code = txt::upToFirstOccurrenceOf (txt::trim (presetName), " ", false, false);
    for (const auto& [prefix, category] : codes)
        if (code == prefix) return category;
    return {};
}

inline VendorPreset readVendorPreset (const fs::path& file)
{
    using vendor_preset_detail::littleEndianInt;
    using vendor_preset_detail::bigEndianInt;

    VendorPreset result;
    result.name = pathText (file.stem());
    const auto fail = [&] (const std::string& reason) { result.error = reason; return result; };
    std::error_code sizeError;
    const auto fileSize = fs::file_size (file, sizeError);
    if (sizeError || fileSize == 0 || fileSize > 64 * 1024 * 1024)
        return fail ("Preset is unreadable or too large.");
    const auto loaded = cb::readFile (file);
    if (! loaded.has_value() || loaded->empty())
        return fail ("Preset is unreadable or too large.");
    const auto& bytes = *loaded;
    const auto* data = reinterpret_cast<const std::uint8_t*> (bytes.data());
    const auto size = bytes.size();
    const auto extension = cb::lowerExtension (file);
    const auto parentName = pathText (file.parent_path().filename());

    if (extension == "nksf")
    {
        if (size < 12 || std::memcmp (data, "RIFF", 4) != 0 || std::memcmp (data + 8, "NIKS", 4) != 0
            || static_cast<size_t> (littleEndianInt (data + 4)) + 8 != size)
            return fail ("Invalid NKS container.");
        cv::Value identity, metadata;
        for (size_t offset = 12; offset < size;)
        {
            if (size - offset < 8) return fail ("Truncated NKS chunk.");
            const auto length = static_cast<size_t> (littleEndianInt (data + offset + 4));
            const auto* chunk = data + offset + 8;
            if (length > size - offset - 8) return fail ("Truncated NKS chunk.");
            const bool plid = std::memcmp (data + offset, "PLID", 4) == 0;
            const bool nisi = std::memcmp (data + offset, "NISI", 4) == 0;
            const bool pchk = std::memcmp (data + offset, "PCHK", 4) == 0;
            if (plid || nisi || pchk)
            {
                if (length <= 4 || littleEndianInt (chunk) != 1)
                    return fail ("Unsupported NKS chunk version.");
                if (pchk) result.componentState.assign (chunk + 4, chunk + length);
                else
                {
                    vendor_preset_detail::MessagePack reader (chunk + 4, length - 4);
                    auto value = reader.read();
                    if (! reader.valid || ! value.isObject()) return fail ("Invalid NKS metadata.");
                    if (plid) identity = value; else metadata = value;
                }
            }
            offset += 8 + length + (length & 1);
            if (offset > size) return fail ("Missing NKS padding.");
        }
        // NKS can wrap many incompatible VST2 states. Only advertise the verified adapter.
        const auto pluginName = textOf (prop (identity, "pluginName"));
        const auto pluginVendor = textOf (prop (identity, "pluginVendor"));
        const auto& uid = prop (identity, "VST3.uid");
        const auto* words = arrayOf (uid);
        const bool massiveVst3 = words != nullptr && words->size() == 4
            && int64Of ((*words)[0]) == 0x5653544e
            && int64Of ((*words)[1]) == 0x6924486d
            && int64Of ((*words)[2]) == 0x61737369
            && int64Of ((*words)[3]) == 0x76652078;
        // Older NI expansions carry only the VST magic. It is the instrument identity;
        // pluginName and pluginVendor were optional additions to PLID, not requirements.
        if ((! pluginName.empty() && pluginName != "Massive X")
            || (! pluginVendor.empty() && pluginVendor != "Native Instruments")
            || (words != nullptr && ! massiveVst3)
            || (! massiveVst3 && int64Of (prop (identity, "VST.magic")) != 0x4e692448)
            || result.componentState.size() < 16)
            return fail ("This NKS instrument is not supported yet.");
        result.sourceType = "nksf";
        result.instrument = "Massive X";
        result.manufacturer = "Native Instruments";
        const auto name = txt::trim (textOf (prop (metadata, "name")));
        if (! name.empty()) result.name = name;
        const auto& types = prop (metadata, "types");
        if (const auto* list = arrayOf (types); list != nullptr && ! list->empty())
        {
            const auto& first = (*list)[0];
            if (const auto* path = arrayOf (first); path != nullptr && ! path->empty())
                result.category = textOf ((*path)[0]);
        }
    }
    else if (extension == "fxp")
    {
        // Surge XT uses the VST2 chunk envelope for its native patches, including
        // a deliberately zero byteSize. Its VST3 component accepts the raw sub3 chunk.
        if (size >= 92 && std::memcmp (data, "CcnK", 4) == 0
            && std::memcmp (data + 8, "FPCh", 4) == 0 && std::memcmp (data + 16, "cjs3", 4) == 0)
        {
            const auto chunkBytes = static_cast<size_t> (bigEndianInt (data + 56));
            // Some shipped factory files have trailing padding outside the chunk.
            if (chunkBytes < 32 || chunkBytes > size - 60 || std::memcmp (data + 60, "sub3", 4) != 0)
                return fail ("Damaged Surge XT patch.");
            size_t contentBytes = 32;
            for (int offset = 64; offset < 92; offset += 4)
                contentBytes += littleEndianInt (data + offset);
            const auto xmlBytes = littleEndianInt (data + 64);
            // ported: "does it parse as XML" was the old framework's parser; ours now
            // (vendor_preset_detail::isWellFormedXml).
            if (contentBytes != chunkBytes || xmlBytes == 0 || xmlBytes > chunkBytes - 32
                || ! vendor_preset_detail::isWellFormedXml (
                       std::string_view (reinterpret_cast<const char*> (data + 92), static_cast<size_t> (xmlBytes))))
                return fail ("Damaged Surge XT patch content.");
            result.sourceType = "fxp";
            result.instrument = "Surge XT";
            result.manufacturer = "Surge Synth Team";
            result.category = parentName;
            result.componentState.assign (data + 60, data + 60 + chunkBytes);
            return result;
        }
        if (size < 76 || std::memcmp (data, "CcnK", 4) != 0 || std::memcmp (data + 8, "FPCh", 4) != 0
            || std::memcmp (data + 16, "VGRD", 4) != 0
            || static_cast<size_t> (bigEndianInt (data + 4)) + 8 != size
            || static_cast<size_t> (bigEndianInt (data + 56)) != size - 60
            || std::memcmp (data + 60, "VGRD2 Preset", 12) != 0)
            return fail ("Unsupported or damaged Vanguard FXP preset.");
        result.sourceType = "fxp";
        result.instrument = "Vanguard";
        result.manufacturer = "reFX";
        result.category = vanguardCategory (result.name);
        result.componentState.assign (data + 60, data + size);
    }
    else if (extension == "h2p")
    {
        const auto& text = bytes;
        auto lines = txt::lines (text);
        // Module presets also say #AM=Zebra3. Only complete patches contain MainMix and
        // MPreset; feeding an oscillator/effect module to the host would leave half a sound.
        if (txt::contains (lines, "#AM=TyrellN6") && txt::contains (lines, "#cm=main") && txt::contains (lines, "#cm=Tyrell"))
            result.instrument = "TyrellN6";
        else if (txt::contains (lines, "#AM=Zebra3") && txt::contains (lines, "#Vers=1")
                 && txt::contains (lines, "#cm=MainMix") && txt::contains (lines, "#cm=MPreset"))
            result.instrument = "Zebra3";
        else
            return fail ("Unsupported or incomplete H2P preset.");
        result.sourceType = "h2p";
        result.manufacturer = "u-he";
        result.category = parentName;
        // Native Zebra3 component state is H2P text with a #pgm filename header. Supply the
        // actual filename so the plug-in's own display agrees with Hostage after recall.
        for (int i = (int) lines.size(); --i >= 0;)
            if (txt::startsWith (lines[(size_t) i], "#pgm=")) lines.erase (lines.begin() + i);
        auto fileName = pathText (file.filename());
        std::erase_if (fileName, [] (char c) { return c == '\r' || c == '\n'; });
        const auto state = "#pgm=" + fileName + "\n" + txt::join (lines, "\n");
        // With its terminating zero, as the old file stored it.
        result.componentState.assign (state.begin(), state.end());
        result.componentState.push_back (0);
    }
    else if (extension == "spf2")
    {
        const auto json = fromJson (bytes);
        result.parameters = prop (json, "parameters");
        const auto* parameters = objectOf (result.parameters);
        if (parameters == nullptr || ! hasProp (*parameters, "volume") || ! hasProp (*parameters, "osc1_type"))
            return fail ("Spire preset has no parameter map.");
        for (const auto& property : *parameters)
        {
            const auto& value = property.second;
            const auto number = doubleOf (value);
            if (! value.isNumber() || ! std::isfinite (number) || number < 0 || number > 1)
                return fail ("Spire preset contains an invalid parameter.");
        }
        result.sourceType = "spire";
        result.instrument = "Spire";
        result.manufacturer = "Reveal Sound";
        result.category = parentName;
    }
    else return fail ("Unsupported vendor preset format.");
    return result;
}
}
