// TempoWire.h — the messages that tempo sync sends and reads, as bytes.
//
// Written from the clean-room description on the hub (CLEAN-ROOM/link-protocol.md, Codex,
// 2026-12-29), which was worked out from captured packets and a peer run as a black box. Nothing
// here comes from any other implementation. Every number is big-endian.
//
// Discovery (multicast 224.76.78.75:20808, and unicast replies):
//   "_asdp_v" 0x01 <kind> <lifetime s> 0x00 0x00 <peer id: 8> <fields...>
//   kind 1 announces, 2 answers an announcement, 3 says goodbye (lifetime 0, no fields).
// Clock measurement (unicast between the endpoints peers advertise):
//   "_link_v" 0x01 <kind> <fields...>        kind 1 asks, kind 2 answers.
// A field is a four-letter tag, a 4-byte length, and that many bytes.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace conspire::tempo
{

using Id = std::array<std::uint8_t, 8>;

// A shared beat grid: `periodUs` microseconds per beat, and the beat (in millionths) the grid has
// at one moment of session time (in microseconds).
struct Timeline
{
    std::int64_t periodUs = 500000;
    std::int64_t anchorBeat = 0; // millionths of a beat
    std::int64_t anchorTime = 0; // session microseconds

    double tempo() const { return 60.0e6 / static_cast<double> (periodUs); }
    double beatAt (std::int64_t sessionTime) const
    {
        return static_cast<double> (anchorBeat) / 1.0e6
               + static_cast<double> (sessionTime - anchorTime) / static_cast<double> (periodUs);
    }
    bool operator== (const Timeline&) const = default;
};

// Whether the session plays, at which beat it started or stopped, and when (session time). All zero
// until somebody starts or stops.
struct StartStop
{
    bool playing = false;
    std::int64_t beat = 0; // millionths
    std::int64_t time = 0; // session microseconds
    bool operator== (const StartStop&) const = default;
};

struct Endpoint
{
    std::uint32_t address = 0; // IPv4, host order
    std::uint16_t port = 0;
    bool operator== (const Endpoint&) const = default;
};

// What a peer announces about itself.
struct PeerState
{
    Id peer {};
    Id session {};
    Timeline timeline;
    StartStop startStop;
    Endpoint measurement;
};

enum class DiscoveryKind : std::uint8_t { announce = 1, answer = 2, goodbye = 3 };

struct DiscoveryMessage
{
    DiscoveryKind kind = DiscoveryKind::announce;
    int lifetimeSeconds = 0;
    PeerState state; // only `peer` is meaningful in a goodbye
};

std::vector<std::uint8_t> encodeDiscovery (DiscoveryKind kind, int lifetimeSeconds, const PeerState& state);
std::vector<std::uint8_t> encodeGoodbye (const Id& peer);
std::optional<DiscoveryMessage> decodeDiscovery (const std::uint8_t* data, std::size_t size);

// One round of clock measurement. The asker sends its own clock (`hostTime`) and, from the second
// round on, the session time the previous answer gave (`previousSessionTime`). The answer carries
// the answerer's session and its session time now, and echoes both.
struct MeasureMessage
{
    bool isAnswer = false;
    Id session {};                                   // answers only
    std::int64_t sessionTime = 0;                    // answers only
    std::int64_t hostTime = 0;
    std::optional<std::int64_t> previousSessionTime;
};

std::vector<std::uint8_t> encodeMeasure (const MeasureMessage& message);
std::optional<MeasureMessage> decodeMeasure (const std::uint8_t* data, std::size_t size);

std::string idText (const Id& id);

} // namespace conspire::tempo
