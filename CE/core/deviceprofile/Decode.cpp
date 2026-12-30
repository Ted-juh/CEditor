#include "Decode.h"
#include <algorithm>

namespace conspire::device::wire
{
Bytes pattern (const cv::Object& profile, const cv::Value* field)
{
    if (!field) return {};
    if (field->isString()) return parseHex (field->asString());
    Bytes bytes;
    for (const auto& token : field->asArray())
    {
        if (token.isInt()) bytes.push_back (dataByte (token.asInt()));
        else if (token.asString().starts_with ('$'))
            bytes.push_back (dataByte (required (required (profile, "variables").asObject(),
                                                 token.asString().substr (1)).asInt()));
        else
        {
            const auto parsed = parseHex (token.asString());
            if (parsed.size() != 1) throw Error ("Invalid byte in pattern");
            bytes.push_back (parsed.front());
        }
    }
    return bytes;
}

namespace
{
std::int64_t bitfields (const cv::Object& codec, View bytes)
{
    std::int64_t result = 0, width = 0;
    for (const auto& value : required (codec, "parts").asArray())
    {
        const auto& part = value.asObject();
        const auto at = integer (part, "at"), start = integer (part, "from");
        const auto count = integer (part, "bits", 8), shift = integer (part, "shift");
        if (at < 0 || start < 0 || start > 7 || count < 1 || count > 8 - start || shift < 0 || shift > 24)
            throw Error ("Invalid bitfield");
        const auto byte = slice (bytes, static_cast<std::size_t> (at), 1).front();
        result |= ((byte >> start) & ((std::int64_t {1} << count) - 1)) << shift;
        width = std::max (width, shift + count);
    }
    if (!width) throw Error ("Empty bitfield");
    const auto sign = std::int64_t {1} << (width - 1);
    if (auto* flag = codec.find ("signed"); flag && flag->asBool() && result >= sign) result -= 2 * sign;
    if (auto* map = codec.find ("map"))
    {
        for (const auto& entry : map->asArray())
        {
            const auto& pair = entry.asArray();
            if (pair.size() == 2 && pair[0].asInt() == result) return pair[1].asInt();
        }
        throw Error ("Unmapped bitfield");
    }
    result >>= std::clamp<std::int64_t> (integer (codec, "shiftRight"), 0, 24);
    return std::min (result, integer (codec, "max", result));
}

std::int64_t unpackNumber (const cv::Object& codec, View bytes)
{
    const auto name = text (codec, "type", "u7");
    if (name == "bitfields") return bitfields (codec, bytes);
    if (name == "s7") return (bytes.front() & 127) - dataByte (integer (codec, "signedOffset", 64));
    if (name == "nibbled")
    {
        const auto n = integer (codec, "nibbles", 2);
        if (n < 1 || n > 8) throw Error ("Invalid nibble count");
        std::int64_t result = 0;
        for (auto b : slice (bytes, 0, n)) result = (result << 4) | (b & 15);
        return result;
    }
    int bits = 0;
    // "14bit" is another name for u14 that encode takes (Wire.cpp): without it here a value written
    // as two bytes was read back from the first alone.
    if (name == "u14" || name == "14bit" || name == "u14-msb-lsb" || name == "u14-lsb-msb" || name == "s14-lsb-msb") bits = 14;
    else if (name == "s21-lsb-msb" || name == "s21-msb-lsb") bits = 21;
    else if (name == "s17-msb-lsb") bits = 17;
    else return bytes.front();

    const auto field = slice (bytes, 0, (bits + 6) / 7);
    int value = 0;
    for (std::size_t i = 0; i < field.size(); ++i)
        value = (value << 7) | (field[name.ends_with ("-lsb-msb") ? field.size() - 1 - i : i] & 127);
    value &= (1 << bits) - 1;
    if (name.front() == 's' && value >= (1 << (bits - 1))) value -= 1 << bits;
    return value;
}

std::string unpackText (const cv::Object& codec, View bytes)
{
    const auto name = text (codec, "type");
    const bool packed = name == "text-nibbled-ascii" || name == "nibbled-ascii" || name == "packed-nibbled-ascii";
    if (!packed && name != "text-ascii" && name != "ascii" && name != "fixed-ascii") throw Error ("Invalid text codec");
    const auto length = integer (codec, "length", 1);
    if (length < 1 || std::uint64_t (length) > bytes.size() / (packed ? 2 : 1)) throw Error ("Truncated text");
    const auto pad = integer (codec, "pad", 32);
    std::string result;
    for (std::size_t i = 0; i < std::size_t (length); ++i)
    {
        const auto c = packed ? ((bytes[i*2] & 15) << 4) | (bytes[i*2+1] & 15) : bytes[i];
        if (!c) break;
        result += c < 32 || c > 127 ? '?' : static_cast<char> (c);
    }
    while (!result.empty() && result.back() == pad) result.pop_back();
    return result;
}
}

cv::Value decode (const cv::Object& parameter, const cv::Value* codec, View bytes)
{
    if (bytes.empty()) throw Error ("Missing field");
    if (!codec) codec = parameter.find ("encoding");
    static const cv::Object empty;
    const auto& encoding = codec ? codec->asObject() : empty;
    const auto type = text (parameter, "type");
    if (type == "text") return unpackText (encoding, bytes);
    const auto n = unpackNumber (encoding, bytes);
    if (type == "choice" || type == "enum")
        for (const auto& item : required (parameter, "choices").asArray())
            if (integer (item.asObject(), "value") == n) return required (item.asObject(), "id");
    if (type == "boolean" || type == "momentary") return n == integer (parameter, "trueValue", 1);

    const auto* range = parameter.find ("range");
    if (auto* table = encoding.find ("table"))
    {
        std::int64_t key = range ? integer (range->asObject(), "min") : 0;
        for (const auto& entry : table->asArray())
        {
            if (entry.asInt() == n) return key;
            ++key;
        }
        throw Error ("Missing wire table entry");
    }
    if (auto* transform = encoding.find ("transform"))
    {
        const auto& t = transform->asObject();
        const bool split = t.contains ("negativeScale") || t.contains ("negativeOffset");
        for (int side = 0; side <= int (split); ++side)
        {
            auto scale = number (t, "scale", 1), offset = number (t, "offset", 0);
            if (side)
            {
                scale = number (t, "negativeScale", scale);
                offset = number (t, "negativeOffset", offset);
            }
            if (!scale) continue;
            const auto guess = std::round ((double (n) - offset) / scale);
            for (double x : { guess, guess - 1, guess + 1 })
            {
                if (!std::isfinite (x) || std::abs (x) > 1e12 || (split && (x < 0) != bool (side))) continue;
                if (range && (x < number (range->asObject(), "min", -1e12) || x > number (range->asObject(), "max", 1e12))) continue;
                if (std::trunc (x * scale + offset) == double (n)) return static_cast<std::int64_t> (x);
            }
        }
        throw Error ("No inverse transform");
    }
    return n;
}
}
