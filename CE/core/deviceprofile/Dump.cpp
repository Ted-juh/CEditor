#include "Dump.h"
#include "Decode.h"
#include "ProfileChecksums.h"
#include <algorithm>
#include <optional>
#include <unordered_map>

namespace conspire::device
{
using namespace wire;
namespace
{
std::size_t indexOf (const cv::Object& object, std::string_view key, std::size_t fallback = 0)
{
    const auto* field = object.find (key);
    if (!field) return fallback;
    if (field->asInt() < 0 || std::uint64_t (field->asInt()) > SIZE_MAX) throw Error ("Invalid field offset");
    return static_cast<std::size_t> (field->asInt());
}

void checkSum (View input, const cv::Object& spec, std::size_t position)
{
    const auto from = indexOf (spec, "fromOffset");
    const auto to = indexOf (spec, "toOffset", input.size() - 2);
    if (from > to || to >= input.size()) throw Error ("Checksum outside message");
    const auto expected = checksums::toBytes (text (spec, "type"), input.subspan (from, to - from + 1),
                                              int (integer (spec, "offset", 0xa5) & 127));
    if (expected.empty() || indexOf (spec, "byteCount", expected.size()) != expected.size())
        throw Error ("Invalid checksum algorithm or size");
    const auto actual = slice (input, position, expected.size());
    if (std::ranges::equal (actual, expected)) return;
    if (auto* alternatives = spec.find ("alsoAccept"); alternatives && actual.size() == 1)
        for (const auto& alternative : alternatives->asArray())
            if (std::ranges::equal (actual, parseHex (alternative.asString()))) return;
    throw Error ("Dump checksum mismatch");
}

Bytes unpack (View input, const cv::Object& pack, std::size_t size)
{
    const auto group = indexOf (pack, "groupSize", 7);
    if (text (pack, "type") != "packed8to7" || group == 0 || group > 7 || !size || size > input.size())
        throw Error ("Invalid packed payload");
    const bool lowFirst = text (pack, "packOrder") == "msb-low-first";
    Bytes result;
    while (result.size() < size)
    {
        const auto n = std::min (size - result.size(), group);
        const auto block = slice (input, 0, n + 1);
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto top = (block.front() >> (lowFirst ? i : group - 1 - i)) & 1;
            result.push_back (static_cast<Byte> ((block[i+1] & 127) | (top << 7)));
        }
        input = input.subspan (block.size());
    }
    return result;
}

struct Record { int key, value; View field; };

std::vector<Record> records (View input, const cv::Object& spec)
{
    const auto size = indexOf (spec, "size");
    if (!size || input.size() % size) throw Error ("Incomplete dump record");
    const auto field = [] (View row, std::size_t at, std::string_view type)
    {
        const auto bytes = slice (row, at, type == "u14" ? 2 : 1);
        return bytes.size() == 1 ? int (bytes[0]) : (bytes[0] << 7) | bytes[1];
    };
    std::vector<Record> result;
    const auto key = indexOf (spec, "keyAt"), value = indexOf (spec, "valueAt", 1);
    while (!input.empty())
    {
        const auto row = input.first (size);
        const int k = field (row, key, text (spec, "keyType"));
        const int v = field (row, value, text (spec, "valueType"));
        result.push_back ({ k, v, row.subspan (value) });
        input = input.subspan (size);
    }
    return result;
}

View selectRecord (const std::vector<Record>& rows, const cv::Object& mapping)
{
    const auto key = required (mapping, "record").asInt();
    const auto* scope = mapping.find ("scope");
    std::optional<int> active;
    for (const auto& row : rows)
    {
        if (key == row.key && (!scope || (active && *active == integer (scope->asObject(), "value"))))
            return row.field;
        if (scope && row.key == integer (scope->asObject(), "record", -1)) active = row.value;
    }
    return {};
}

cv::Object readMappings (const cv::Object& profile, const cv::Object& dump, View body,
                         std::size_t first = 0, bool partial = false)
{
    const auto& payload = required (dump, "payload").asObject();
    const auto* format = payload.find ("records");
    const auto rows = format ? records (body, format->asObject()) : std::vector<Record>{};
    std::unordered_map<std::string_view, const cv::Object*> parameters;
    for (const auto& param : required (profile, "parameters").asArray())
        parameters.emplace (text (param.asObject(), "id"), &param.asObject());

    cv::Object values;
    for (const auto& entry : required (dump, "mappings").asArray())
    {
        const auto& m = entry.asObject();
        if (const auto* when = m.find ("when"))
        {
            const auto offset = indexOf (when->asObject(), "offset", SIZE_MAX);
            if (partial && (offset < first || offset - first >= body.size())) continue;
            const auto byte = slice (body, offset - first, 1).front();
            if (byte != integer (when->asObject(), "value", -1)) continue;
        }
        View field;
        if (format)
        {
            field = selectRecord (rows, m);
            if (field.empty()) continue;
        }
        else
        {
            const auto at = indexOf (m, "offset");
            if (partial && (at < first || at - first >= body.size())) continue;
            if (at - first >= body.size()) throw Error ("Mapping outside payload");
            field = body.subspan (at - first);
        }
        const auto& key = required (m, "parameter").asString();
        const auto found = parameters.find (key);
        if (found == parameters.end()) throw Error ("Unknown parameter " + key);
        auto* codec = m.find ("codec");
        if (!codec) codec = m.find ("nameCodec");
        values.set (key, decode (*found->second, codec, field));
    }
    return values;
}

// A Roland DT1 can carry just part of an addressed block. Its address is a
// base-128 number, and its checksum covers the actual address and data.
std::uint32_t address (View bytes)
{
    std::uint32_t value = 0;
    for (auto byte : bytes) value = (value << 7) | dataByte (byte);
    return value;
}

cv::Object partialDt1 (const cv::Object& profile, View message)
{
    if (message.size() < 8 || message[0] != 0xf0 || message[1] != 0x41 || message.back() != 0xf7) return {};
    for (const auto& def : required (profile, "dumpDefinitions").asArray())
    {
        const auto& dump = def.asObject();
        const auto* checksum = dump.find ("checksum");
        if (!checksum || text (checksum->asObject(), "type") != "roland-7bit") continue;
        const auto prefix = pattern (profile, required (dump, "matcher").asObject().find ("prefix"));
        const auto header = indexOf (checksum->asObject(), "fromOffset");
        if (header < 4 || header >= prefix.size() || prefix.size() - header > 4
            || prefix[header - 1] != 0x12 || message.size() <= prefix.size() + 2
            || !std::ranges::equal (View (prefix).first (header), message.first (header))) continue;
        const auto& payload = required (dump, "payload").asObject();
        if (indexOf (payload, "offset", prefix.size()) != prefix.size()
            || payload.contains ("records") || payload.contains ("pack")) continue;
        const auto base = address (View (prefix).subspan (header));
        const auto start = address (message.subspan (header, prefix.size() - header));
        const auto body = message.subspan (prefix.size(), message.size() - prefix.size() - 2);
        const auto size = indexOf (payload, "size");
        if (start < base || body.size() >= size || start - base > size - body.size()) continue;
        for (auto byte : body) dataByte (byte);
        const auto sum = checksums::toBytes ("roland-7bit", message.subspan (header, message.size() - header - 2), 0);
        if (sum.size() != 1 || sum.front() != message[message.size() - 2]) throw Error ("DT1 checksum mismatch");
        return readMappings (profile, dump, body, start - base, true);
    }
    return {};
}

}

cv::Object dumpValues (const cv::Object& profile, View message, std::string* matchedId)
{
    if (message.size() < 2) throw Error ("Incomplete dump");
    for (const auto& def : required (profile, "dumpDefinitions").asArray())
    {
        const auto& dump = def.asObject();
        const auto& matcher = required (dump, "matcher").asObject();
        const auto prefix = pattern (profile, matcher.find ("prefix"));
        const auto suffix = pattern (profile, matcher.find ("suffix"));
        if (prefix.size() > message.size() || suffix.size() > message.size() - prefix.size()
            || !std::ranges::equal (prefix, message.first (prefix.size()))
            || !std::ranges::equal (suffix, message.last (suffix.size()))) continue;
        if (const auto* completion = dump.find ("completion"))
        {
            const auto& c = completion->asObject();
            const auto expected = indexOf (c, "expectedBytes", indexOf (c, "byteCount"));
            const auto min = indexOf (c, "minBytes", indexOf (c, "minimumBytes", expected));
            const auto max = indexOf (c, "maxBytes", indexOf (c, "maximumBytes"));
            if (message.size() < min || (max && message.size() > max)) continue;
        }
        auto end = message.size() - suffix.size();
        if (auto* checksum = dump.find ("checksum"))
        {
            const auto pos = indexOf (checksum->asObject(), "byteOffset", message.size() - 2);
            checkSum (message, checksum->asObject(), pos);
            end = std::min (end, pos);
        }
        if (matchedId) *matchedId = text (dump, "id");
        const auto& payload = required (dump, "payload").asObject();
        const auto offset = indexOf (payload, "offset", prefix.size());
        if (offset > end) throw Error ("Payload outside dump");
        auto body = message.subspan (offset, end - offset);
        const auto size = indexOf (payload, "size");
        if (const auto* pack = payload.find ("pack"))
        {
            const auto data = unpack (body, pack->asObject(), size);
            return readMappings (profile, dump, data);
        }
        return readMappings (profile, dump, size ? slice (body, 0, size) : body);
    }
    // Never acknowledge a scan or bulk verification with a partial reply.
    auto values = partialDt1 (profile, message);
    if (values.empty()) throw Error ("No matching dump");
    if (matchedId) matchedId->clear();
    return values;
}
}
