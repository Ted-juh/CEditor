// TempoWire.cpp — see TempoWire.h. Written from CLEAN-ROOM/link-protocol.md only.

#include "TempoWire.h"

#include <cstring>

namespace conspire::tempo
{
namespace
{
constexpr char discoveryMagic[] = "_asdp_v";
constexpr char measureMagic[] = "_link_v";
constexpr std::uint8_t protocolVersion = 1;

void put (std::vector<std::uint8_t>& out, const void* data, std::size_t size)
{
    const auto* bytes = static_cast<const std::uint8_t*> (data);
    out.insert (out.end(), bytes, bytes + size);
}

void put32 (std::vector<std::uint8_t>& out, std::uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back (static_cast<std::uint8_t> (value >> shift));
}

void put64 (std::vector<std::uint8_t>& out, std::int64_t value)
{
    const auto bits = static_cast<std::uint64_t> (value);
    for (int shift = 56; shift >= 0; shift -= 8) out.push_back (static_cast<std::uint8_t> (bits >> shift));
}

std::uint64_t get (const std::uint8_t* data, int bytes)
{
    std::uint64_t value = 0;
    for (int i = 0; i < bytes; ++i) value = (value << 8) | data[i];
    return value;
}

std::int64_t get64 (const std::uint8_t* data) { return static_cast<std::int64_t> (get (data, 8)); }

void field (std::vector<std::uint8_t>& out, const char (&tag)[5], const std::vector<std::uint8_t>& value)
{
    put (out, tag, 4);
    put32 (out, static_cast<std::uint32_t> (value.size()));
    put (out, value.data(), value.size());
}

void field64 (std::vector<std::uint8_t>& out, const char (&tag)[5], std::int64_t value)
{
    std::vector<std::uint8_t> bytes;
    put64 (bytes, value);
    field (out, tag, bytes);
}

// Calls `visit (tag, value, size)` for each field from `data`; false when the framing is broken.
template <typename Visit>
bool readFields (const std::uint8_t* data, std::size_t size, Visit&& visit)
{
    std::size_t at = 0;
    while (at < size)
    {
        if (size - at < 8) return false;
        const auto length = static_cast<std::size_t> (get (data + at + 4, 4));
        if (size - at - 8 < length) return false;
        visit (std::string (reinterpret_cast<const char*> (data + at), 4), data + at + 8, length);
        at += 8 + length;
    }
    return true;
}
} // namespace

std::vector<std::uint8_t> encodeDiscovery (DiscoveryKind kind, int lifetimeSeconds, const PeerState& state)
{
    std::vector<std::uint8_t> out;
    put (out, discoveryMagic, 7);
    out.push_back (protocolVersion);
    out.push_back (static_cast<std::uint8_t> (kind));
    out.push_back (static_cast<std::uint8_t> (lifetimeSeconds));
    out.push_back (0);
    out.push_back (0);
    put (out, state.peer.data(), state.peer.size());
    if (kind == DiscoveryKind::goodbye) return out;

    std::vector<std::uint8_t> timeline;
    put64 (timeline, state.timeline.periodUs);
    put64 (timeline, state.timeline.anchorBeat);
    put64 (timeline, state.timeline.anchorTime);
    field (out, "tmln", timeline);

    field (out, "sess", std::vector<std::uint8_t> (state.session.begin(), state.session.end()));

    std::vector<std::uint8_t> startStop;
    startStop.push_back (state.startStop.playing ? 1 : 0);
    put64 (startStop, state.startStop.beat);
    put64 (startStop, state.startStop.time);
    field (out, "stst", startStop);

    std::vector<std::uint8_t> endpoint;
    put32 (endpoint, state.measurement.address);
    endpoint.push_back (static_cast<std::uint8_t> (state.measurement.port >> 8));
    endpoint.push_back (static_cast<std::uint8_t> (state.measurement.port));
    field (out, "mep4", endpoint);
    return out;
}

std::vector<std::uint8_t> encodeGoodbye (const Id& peer)
{
    PeerState state;
    state.peer = peer;
    return encodeDiscovery (DiscoveryKind::goodbye, 0, state);
}

std::optional<DiscoveryMessage> decodeDiscovery (const std::uint8_t* data, std::size_t size)
{
    if (size < 20 || std::memcmp (data, discoveryMagic, 7) != 0 || data[7] != protocolVersion) return std::nullopt;
    if (data[8] < 1 || data[8] > 3) return std::nullopt;

    DiscoveryMessage message;
    message.kind = static_cast<DiscoveryKind> (data[8]);
    message.lifetimeSeconds = data[9];
    std::memcpy (message.state.peer.data(), data + 12, 8);
    if (message.kind == DiscoveryKind::goodbye) return message;

    bool hasTimeline = false, hasSession = false;
    auto& state = message.state;
    const bool framed = readFields (data + 20, size - 20, [&] (const std::string& tag, const std::uint8_t* value, std::size_t length)
    {
        if (tag == "tmln" && length == 24)
        {
            state.timeline = { get64 (value), get64 (value + 8), get64 (value + 16) };
            hasTimeline = state.timeline.periodUs > 0;
        }
        else if (tag == "sess" && length == 8)
        {
            std::memcpy (state.session.data(), value, 8);
            hasSession = true;
        }
        else if (tag == "stst" && length == 17)
            state.startStop = { value[0] != 0, get64 (value + 1), get64 (value + 9) };
        else if (tag == "mep4" && length == 6)
            state.measurement = { static_cast<std::uint32_t> (get (value, 4)), static_cast<std::uint16_t> (get (value + 4, 2)) };
        // mep6 and anything newer: not used here.
    });
    if (! framed || ! hasTimeline || ! hasSession) return std::nullopt;
    return message;
}

std::vector<std::uint8_t> encodeMeasure (const MeasureMessage& message)
{
    std::vector<std::uint8_t> out;
    put (out, measureMagic, 7);
    out.push_back (protocolVersion);
    out.push_back (message.isAnswer ? 2 : 1);
    if (message.isAnswer)
    {
        field (out, "sess", std::vector<std::uint8_t> (message.session.begin(), message.session.end()));
        field64 (out, "__gt", message.sessionTime);
    }
    field64 (out, "__ht", message.hostTime);
    if (message.previousSessionTime) field64 (out, "_pgt", *message.previousSessionTime);
    return out;
}

std::optional<MeasureMessage> decodeMeasure (const std::uint8_t* data, std::size_t size)
{
    if (size < 9 || std::memcmp (data, measureMagic, 7) != 0 || data[7] != protocolVersion) return std::nullopt;
    if (data[8] != 1 && data[8] != 2) return std::nullopt;

    MeasureMessage message;
    message.isAnswer = data[8] == 2;
    bool hasHost = false, hasSession = false, hasTime = false;
    const bool framed = readFields (data + 9, size - 9, [&] (const std::string& tag, const std::uint8_t* value, std::size_t length)
    {
        if (length == 8 && tag == "__ht") { message.hostTime = get64 (value); hasHost = true; }
        else if (length == 8 && tag == "__gt") { message.sessionTime = get64 (value); hasTime = true; }
        else if (length == 8 && tag == "_pgt") message.previousSessionTime = get64 (value);
        else if (length == 8 && tag == "sess") { std::memcpy (message.session.data(), value, 8); hasSession = true; }
    });
    if (! framed || ! hasHost) return std::nullopt;
    if (message.isAnswer && (! hasSession || ! hasTime)) return std::nullopt;
    return message;
}

std::string idText (const Id& id)
{
    static constexpr char hex[] = "0123456789abcdef";
    std::string text;
    for (auto byte : id) { text += hex[byte >> 4]; text += hex[byte & 15]; }
    return text;
}

} // namespace conspire::tempo
