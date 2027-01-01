#pragma once

#include "HostTypes.h"

#include <cv/Json.h>

#include <cstring>

// PluginWorkerProtocol — versioned control-plane envelope for live plug-in workers.
//
// This is deliberately only the small, allocation-tolerant MESSAGE-THREAD protocol. Audio and
// MIDI blocks belong in the preallocated shared-memory data plane described in
// docs/design/plugin-process-isolation.md; putting them in these messages would make the audio
// callback allocate and inherit arbitrary pipe latency.
//
// ported: the bytes are the same. The old framework's streams wrote every field little-endian
// (magic, version, type, generation, request id, payload length — 24 bytes), and so does this,
// byte by byte, so the existing worker keeps talking to the port until it is ported itself.
// A payload is a vector of bytes; JSON is our cv::Value.

namespace conspire::host::plugin_worker
{

inline constexpr std::uint32_t magic = 0x48535447; // "HSTG"
inline constexpr std::uint16_t protocolVersion = 1;
inline constexpr int headerBytes = 24;
// Large samplers and convolution effects can legitimately serialize multi-megabyte chunks.
// Keep framing bounded, but leave enough room that process isolation is not an arbitrary preset
// compatibility limit compared with ordinary in-process hosting.
inline constexpr size_t maxPayloadBytes = 64 * 1024 * 1024;

enum class MessageType : std::uint16_t
{
    hello = 1,
    helloReply,
    create,
    createReply,
    prepare,
    release,
    reset,
    setParameter,
    parameterGesture,
    parameterChanged,
    parameterText,
    parameterValueFromText,
    getState,
    stateReply,
    setState,
    setNonRealtime,
    setProgram,
    changeProgramName,
    editorOpen,
    editorClose,
    editorResize,
    applyVstPreset,
    ping,
    pong,
    shutdown,
    error,
    editorPrewarm,
    getPrograms,
    getDrumNames,
    editorInput,
    editorSnapshot,
    // HoSTage as a plug-in in a DAW (DawLink.h), HoSTage to the plug-in: the
    // rack was edited, or its latency or tail changed.
    rackChanged
};

inline bool isKnownType (std::uint16_t raw) noexcept
{
    return raw >= static_cast<std::uint16_t> (MessageType::hello)
        && raw <= static_cast<std::uint16_t> (MessageType::rackChanged);
}

using Bytes = std::vector<std::uint8_t>;

struct Message
{
    MessageType type = MessageType::error;
    std::uint32_t generation = 0;
    std::int64_t requestId = 0;
    Bytes payload;
};

struct DecodeResult
{
    Message message;
    std::string error;

    explicit operator bool() const noexcept { return error.empty(); }
};

namespace wire
{
    inline void put (Bytes& out, std::uint64_t value, int bytes)
    {
        for (int i = 0; i < bytes; ++i)
            out.push_back (static_cast<std::uint8_t> (value >> (8 * i)));
    }

    inline std::uint64_t get (const std::uint8_t* in, int bytes) noexcept
    {
        std::uint64_t value = 0;
        for (int i = 0; i < bytes; ++i)
            value |= static_cast<std::uint64_t> (in[i]) << (8 * i);
        return value;
    }
}

/** Encodes one complete message. Named-pipe framing still has to preserve this block as one
    unit; the payload length lets the receiver reject truncation and trailing ambiguity. */
inline Bytes encode (const Message& message)
{
    if (message.payload.size() > maxPayloadBytes)
        return {};

    Bytes out;
    out.reserve (static_cast<size_t> (headerBytes) + message.payload.size());
    wire::put (out, magic, 4);
    wire::put (out, protocolVersion, 2);
    wire::put (out, static_cast<std::uint16_t> (message.type), 2);
    wire::put (out, message.generation, 4);
    wire::put (out, static_cast<std::uint64_t> (message.requestId), 8);
    wire::put (out, static_cast<std::uint32_t> (message.payload.size()), 4);
    out.insert (out.end(), message.payload.begin(), message.payload.end());
    return out;
}

inline DecodeResult decode (const Bytes& encoded)
{
    DecodeResult result;
    if (encoded.size() < static_cast<size_t> (headerBytes))
    {
        result.error = "worker message is shorter than its header";
        return result;
    }

    const auto* in = encoded.data();
    const auto receivedMagic = static_cast<std::uint32_t> (wire::get (in, 4));
    const auto receivedVersion = static_cast<std::uint16_t> (wire::get (in + 4, 2));
    const auto rawType = static_cast<std::uint16_t> (wire::get (in + 6, 2));
    const auto generation = static_cast<std::uint32_t> (wire::get (in + 8, 4));
    const auto requestId = static_cast<std::int64_t> (wire::get (in + 12, 8));
    const auto payloadBytes = static_cast<std::int32_t> (static_cast<std::uint32_t> (wire::get (in + 20, 4)));
    const auto remaining = static_cast<long long> (encoded.size()) - headerBytes;

    if (receivedMagic != magic)
        result.error = "worker message has the wrong magic";
    else if (receivedVersion != protocolVersion)
        result.error = "unsupported worker protocol version " + std::to_string (receivedVersion);
    else if (! isKnownType (rawType))
        result.error = "unknown worker message type " + std::to_string (rawType);
    else if (payloadBytes < 0 || static_cast<size_t> (payloadBytes) > maxPayloadBytes)
        result.error = "worker payload length is outside the supported range";
    else if (remaining != payloadBytes)
        result.error = "worker payload length does not match the message";

    if (! result.error.empty())
        return result;

    result.message.type = static_cast<MessageType> (rawType);
    result.message.generation = generation;
    result.message.requestId = requestId;
    if (payloadBytes > 0)
        result.message.payload.assign (encoded.begin() + headerBytes, encoded.end());
    return result;
}

/** Replies from an abandoned worker generation are never allowed to affect its replacement. */
inline bool belongsToGeneration (const Message& message, std::uint32_t activeGeneration) noexcept
{
    return message.generation != 0 && message.generation == activeGeneration;
}

/** A value as the JSON bytes a payload carries, on one line. */
inline Bytes jsonBytes (const cv::Value& value)
{
    const auto json = toJson (value);
    return Bytes (json.begin(), json.end());
}

inline Message makeJsonMessage (MessageType type, std::uint32_t generation,
                                std::int64_t requestId, const cv::Value& value)
{
    Message result;
    result.type = type;
    result.generation = generation;
    result.requestId = requestId;
    result.payload = jsonBytes (value);
    return result;
}

inline cv::Value decodeJsonPayload (const Message& message, std::string& error)
{
    error.clear();
    if (message.payload.empty())
        return {};
    try
    {
        return cv::parse (std::string_view (reinterpret_cast<const char*> (message.payload.data()),
                                            message.payload.size()));
    }
    catch (const std::exception&)
    {
        error = "plug-in worker message contains invalid JSON";
        return {};
    }
}

} // namespace conspire::host::plugin_worker
