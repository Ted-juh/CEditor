#pragma once
#include "MidiRelease.h"

#include <cr/Midi.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <span>

// PluginWorkerDataPlane — allocation-free layout shared by the Hostage proxy and one worker.
//
// The operating-system mapping and wake events are intentionally outside this file. Keeping the
// layout as a plain view makes its bounds, sequence fencing and MIDI codec testable without
// launching a process. Kernel events provide the cross-process publication barrier; sequence
// numbers prevent a late/dead worker generation from being mistaken for the current block.
//
// ported: the layout is the same, byte for byte (the existing worker maps it); only the types
// it was spelled in changed. MIDI is the rack's cr::MidiEvents (was the old framework's MIDI
// buffer); a decode into a list that is full is refused as any other bad block is.

namespace conspire::host::plugin_worker
{

inline constexpr std::uint32_t dataPlaneMagic = 0x48534450; // "HSDP"
inline constexpr std::uint16_t dataPlaneVersion = 2;
inline constexpr std::uint16_t dataPlaneSlotCount = 2;
inline constexpr std::uint32_t maxSupportedFrames = 16'384;
inline constexpr std::uint32_t maxSupportedChannels = 64;
// This is a per-audio-block transport capacity, not a limit on how many parameters a
// plug-in may expose. Larger inventories are drained across successive blocks.
inline constexpr std::uint32_t maxParameterEventsPerBlock = 4'096;
// Polling a large inventory is also real-time work even when no values changed. Spread that
// inspection across blocks so a 4,000-parameter instrument cannot consume an audio deadline
// merely by answering thousands of getValue() calls on both sides of the bridge.
inline constexpr size_t maxParameterInspectionsPerBlock = 1'024;
inline constexpr std::uint32_t maxSupportedMidiBytes = 256 * 1024;
// The most latency a worker reports for its plug-in (DataPlaneHeader::pluginLatency): over a
// minute at 192 kHz. The host holds what it reads to this, since the plug-in can write there.
inline constexpr std::uint32_t maxPluginLatencySamples = 1u << 24;

inline constexpr size_t alignUp (size_t value, size_t alignment) noexcept
{
    return (value + alignment - 1) & ~ (alignment - 1);
}

struct DataPlaneConfig
{
    std::uint32_t maxFrames = 0;
    std::uint32_t maxInputChannels = 0;
    std::uint32_t maxOutputChannels = 0;
    std::uint32_t maxParameterEvents = 0;
    std::uint32_t maxMidiBytes = 0;
};

enum ParameterEventFlags : std::uint32_t
{
    parameterValue = 0,
    parameterGestureBegin = 1u << 0,
    parameterGestureEnd = 1u << 1,
    parameterAutomation = 1u << 2,
    parameterEditorOverride = 1u << 3
};

struct ParameterEvent
{
    std::uint32_t parameterIndex = 0;
    std::uint32_t sampleOffset = 0;
    float normalizedValue = 0.0f;
    std::uint32_t flags = parameterValue;
    // Host writes can reach the worker by audio block or by save-time control request.
    std::uint32_t revision = 0;
};

static_assert (sizeof (ParameterEvent) == 20);

enum class BlockStatus : std::uint32_t
{
    empty = 0,
    ready,
    processed,
    processedMidiOverflow,
    processorException,
    invalidBlock,
    // Processed, but not by the plug-in: it was busy (an editor opening, a state load) and the
    // worker handed back the input. Its MIDI is the host's own, never the plug-in's output.
    processedPassThrough
};

enum TransportFlags : std::uint32_t
{
    transportPlaying = 1u << 0,
    transportRecording = 1u << 1,
    transportLooping = 1u << 2,
    transportPpqValid = 1u << 3,
    transportBpmValid = 1u << 4,
    transportSamplePositionValid = 1u << 5,
    transportTimeSignatureValid = 1u << 6
};

struct alignas (64) DataPlaneHeader
{
    std::uint32_t magic = dataPlaneMagic;
    std::uint16_t version = dataPlaneVersion;
    std::uint16_t slotCount = dataPlaneSlotCount;
    std::uint32_t mappingBytes = 0;
    std::uint32_t slotStride = 0;
    DataPlaneConfig config;
    std::uint32_t workerGeneration = 0;
    std::atomic<std::uint64_t> latestInputSequence { 0 };
    std::atomic<std::uint64_t> latestOutputSequence { 0 };
    // One plus the smoothed processor time in tenths of a percent of the block deadline.
    // Zero means no measured block yet. Uses a previously reserved header word.
    std::atomic<std::uint32_t> processorLoad { 0 };
    // One plus the plug-in's own latency in samples, as the worker last read it: after every
    // prepare, and whenever the plug-in says it changed (a look-ahead switched on, an LV2 latency
    // port moving). Zero means the worker has not said. Was the last reserved header word.
    std::atomic<std::uint32_t> pluginLatency { 0 };
};

// Shared blocks deliberately end on a cache-line boundary (asserted below).
#ifdef _MSC_VER
 #pragma warning(push)
 #pragma warning(disable: 4324)
#endif
struct alignas (64) BlockHeader
{
    std::atomic<std::uint64_t> inputSequence { 0 };
    std::atomic<std::uint64_t> outputSequence { 0 };
    std::atomic<std::uint32_t> status { static_cast<std::uint32_t> (BlockStatus::empty) };
    std::uint32_t numFrames = 0;
    std::uint32_t numInputChannels = 0;
    std::uint32_t numOutputChannels = 0;
    std::uint32_t inputParameterEvents = 0;
    std::uint32_t outputParameterEvents = 0;
    std::uint32_t inputMidiBytes = 0;
    std::uint32_t outputMidiBytes = 0;
    std::uint32_t transportFlags = 0;
    // The meter, when transportTimeSignatureValid: the numerator in the low 16 bits, the
    // denominator in the high 16. Was a reserved word; the header's size is unchanged.
    std::uint32_t timeSignature = 0;
    std::int64_t samplePosition = 0;
    double ppqPosition = 0.0;
    double bpm = 0.0;
};

#ifdef _MSC_VER
 #pragma warning(pop)
#endif

static_assert (sizeof (DataPlaneHeader) % 64 == 0);
static_assert (sizeof (BlockHeader) % 64 == 0);
static_assert (std::atomic<std::uint64_t>::is_always_lock_free,
               "the shared sequence fence requires lock-free 64-bit atomics");
static_assert (std::atomic<std::uint32_t>::is_always_lock_free,
               "the shared status fence requires lock-free 32-bit atomics");

inline bool isValidConfig (const DataPlaneConfig& config) noexcept
{
    return config.maxFrames > 0 && config.maxFrames <= maxSupportedFrames
        && config.maxInputChannels <= maxSupportedChannels
        && config.maxOutputChannels <= maxSupportedChannels
        && (config.maxInputChannels > 0 || config.maxOutputChannels > 0)
        && config.maxParameterEvents > 0
        && config.maxParameterEvents <= maxParameterEventsPerBlock
        && config.maxMidiBytes > 0 && config.maxMidiBytes <= maxSupportedMidiBytes;
}

inline size_t checkedAdd (size_t a, size_t b) noexcept
{
    return b > std::numeric_limits<size_t>::max() - a ? 0 : a + b;
}

inline size_t checkedMultiply (size_t a, size_t b) noexcept
{
    return a != 0 && b > std::numeric_limits<size_t>::max() / a ? 0 : a * b;
}

inline size_t slotBytes (const DataPlaneConfig& config) noexcept
{
    if (! isValidConfig (config))
        return 0;

    const auto inputSamples = checkedMultiply (config.maxFrames, config.maxInputChannels);
    const auto outputSamples = checkedMultiply (config.maxFrames, config.maxOutputChannels);
    if ((config.maxInputChannels != 0 && inputSamples == 0)
        || (config.maxOutputChannels != 0 && outputSamples == 0))
        return 0;

    auto bytes = sizeof (BlockHeader);
    bytes = checkedAdd (bytes, checkedMultiply (inputSamples, sizeof (double)));
    bytes = checkedAdd (bytes, checkedMultiply (outputSamples, sizeof (double)));
    bytes = checkedAdd (bytes, checkedMultiply (
        checkedMultiply (config.maxParameterEvents, 2), sizeof (ParameterEvent)));
    bytes = checkedAdd (bytes, checkedMultiply (config.maxMidiBytes, 2));
    return bytes == 0 ? 0 : alignUp (bytes, 64);
}

inline size_t requiredDataPlaneBytes (const DataPlaneConfig& config) noexcept
{
    const auto stride = slotBytes (config);
    if (stride == 0)
        return 0;
    const auto slots = checkedMultiply (stride, dataPlaneSlotCount);
    return checkedAdd (sizeof (DataPlaneHeader), slots);
}

class BlockView
{
public:
    BlockView() = default;

    explicit operator bool() const noexcept { return header != nullptr; }
    BlockHeader* getHeader() const noexcept { return header; }

    double* inputChannel (std::uint32_t channel) const noexcept
    {
        return header != nullptr && channel < config.maxInputChannels
                 ? inputAudio + static_cast<size_t> (channel) * config.maxFrames
                 : nullptr;
    }

    double* outputChannel (std::uint32_t channel) const noexcept
    {
        return header != nullptr && channel < config.maxOutputChannels
                 ? outputAudio + static_cast<size_t> (channel) * config.maxFrames
                 : nullptr;
    }

    std::span<std::byte> inputMidiCapacity() const noexcept
    {
        return { inputMidi, config.maxMidiBytes };
    }

    std::span<std::byte> outputMidiCapacity() const noexcept
    {
        return { outputMidi, config.maxMidiBytes };
    }

    std::span<ParameterEvent> inputParameterCapacity() const noexcept
    {
        return { inputParameters, config.maxParameterEvents };
    }

    std::span<ParameterEvent> outputParameterCapacity() const noexcept
    {
        return { outputParameters, config.maxParameterEvents };
    }

    bool beginInput (std::uint64_t sequence, std::uint32_t frames,
                     std::uint32_t inputChannels, std::uint32_t outputChannels) const noexcept
    {
        if (header == nullptr || sequence == 0 || frames > config.maxFrames
            || inputChannels > config.maxInputChannels
            || outputChannels > config.maxOutputChannels)
            return false;

        header->inputSequence.store (sequence, std::memory_order_relaxed);
        header->outputSequence.store (0, std::memory_order_relaxed);
        header->status.store (static_cast<std::uint32_t> (BlockStatus::ready),
                              std::memory_order_relaxed);
        header->numFrames = frames;
        header->numInputChannels = inputChannels;
        header->numOutputChannels = outputChannels;
        header->inputParameterEvents = 0;
        header->outputParameterEvents = 0;
        header->inputMidiBytes = 0;
        header->outputMidiBytes = 0;
        header->transportFlags = 0;
        header->timeSignature = 0;
        header->samplePosition = 0;
        header->ppqPosition = 0.0;
        header->bpm = 0.0;
        return true;
    }

    bool finishOutput (std::uint64_t sequence, std::uint32_t midiBytes,
                       BlockStatus status = BlockStatus::processed) const noexcept
    {
        if (header == nullptr || sequence == 0
            || sequence != header->inputSequence.load (std::memory_order_acquire)
            || midiBytes > config.maxMidiBytes)
            return false;
        header->outputMidiBytes = midiBytes;
        header->status.store (static_cast<std::uint32_t> (status), std::memory_order_relaxed);
        header->outputSequence.store (sequence, std::memory_order_release);
        return true;
    }

private:
    friend class DataPlaneView;

    BlockView (BlockHeader* headerToUse, DataPlaneConfig configToUse, std::byte* bytesAfterHeader)
        : header (headerToUse), config (configToUse)
    {
        inputAudio = reinterpret_cast<double*> (bytesAfterHeader);
        outputAudio = inputAudio + static_cast<size_t> (config.maxFrames)
                                   * config.maxInputChannels;
        inputParameters = reinterpret_cast<ParameterEvent*> (outputAudio
                          + static_cast<size_t> (config.maxFrames) * config.maxOutputChannels);
        outputParameters = inputParameters + config.maxParameterEvents;
        inputMidi = reinterpret_cast<std::byte*> (outputParameters + config.maxParameterEvents);
        outputMidi = inputMidi + config.maxMidiBytes;
    }

    BlockHeader* header = nullptr;
    DataPlaneConfig config;
    double* inputAudio = nullptr;
    double* outputAudio = nullptr;
    ParameterEvent* inputParameters = nullptr;
    ParameterEvent* outputParameters = nullptr;
    std::byte* inputMidi = nullptr;
    std::byte* outputMidi = nullptr;
};

class DataPlaneView
{
public:
    DataPlaneView() noexcept = default;

    static DataPlaneView initialise (void* memory, size_t bytes, const DataPlaneConfig& config,
                                     std::uint32_t workerGeneration) noexcept
    {
        const auto required = requiredDataPlaneBytes (config);
        if (memory == nullptr
            || reinterpret_cast<std::uintptr_t> (memory) % alignof (DataPlaneHeader) != 0
            || workerGeneration == 0 || required == 0 || bytes < required)
            return {};

        std::memset (memory, 0, required);
        auto* header = new (memory) DataPlaneHeader();
        header->mappingBytes = static_cast<std::uint32_t> (required);
        header->slotStride = static_cast<std::uint32_t> (slotBytes (config));
        header->config = config;
        header->workerGeneration = workerGeneration;
        auto* base = static_cast<std::byte*> (memory);
        for (std::uint16_t slot = 0; slot < dataPlaneSlotCount; ++slot)
            new (base + sizeof (DataPlaneHeader)
                      + static_cast<size_t> (slot) * header->slotStride) BlockHeader();
        return DataPlaneView (memory, required, config);
    }

    static DataPlaneView attach (void* memory, size_t bytes) noexcept
    {
        if (memory == nullptr
            || reinterpret_cast<std::uintptr_t> (memory) % alignof (DataPlaneHeader) != 0
            || bytes < sizeof (DataPlaneHeader))
            return {};
        const auto* header = static_cast<const DataPlaneHeader*> (memory);
        // Copied before it is checked, so the sizes checked are the sizes kept.
        const DataPlaneConfig config = header->config;
        if (header->magic != dataPlaneMagic || header->version != dataPlaneVersion
            || header->slotCount != dataPlaneSlotCount || ! isValidConfig (config))
            return {};
        const auto required = requiredDataPlaneBytes (config);
        if (required == 0 || header->mappingBytes != required
            || header->slotStride != slotBytes (config) || bytes < required
            || header->workerGeneration == 0)
            return {};
        return DataPlaneView (memory, required, config);
    }

    explicit operator bool() const noexcept { return base != nullptr; }
    DataPlaneHeader* getHeader() const noexcept { return header; }
    size_t sizeBytes() const noexcept { return mappedBytes; }
    /** The sizes the mapping was made with, as they were checked when this view was made. The
        copy in the shared header is the other process's to scribble on (a plug-in's wild write
        lands there as easily as anywhere), so nothing is sized or placed by reading it again. */
    const DataPlaneConfig& config() const noexcept { return checkedConfig; }

    BlockView slot (std::uint32_t index) const noexcept
    {
        if (base == nullptr || index >= dataPlaneSlotCount)
            return {};
        auto* slotBase = base + sizeof (DataPlaneHeader)
                       + static_cast<size_t> (index) * slotStride;
        auto* block = reinterpret_cast<BlockHeader*> (slotBase);
        return BlockView (block, checkedConfig, slotBase + sizeof (BlockHeader));
    }

    BlockView slotForSequence (std::uint64_t sequence) const noexcept
    {
        return sequence == 0 ? BlockView() : slot (static_cast<std::uint32_t> (sequence & 1u));
    }

private:
    DataPlaneView (void* memory, size_t bytes, const DataPlaneConfig& configToUse) noexcept
        : base (static_cast<std::byte*> (memory)),
          header (static_cast<DataPlaneHeader*> (memory)), mappedBytes (bytes),
          checkedConfig (configToUse), slotStride (slotBytes (configToUse))
    {
    }

    std::byte* base = nullptr;
    DataPlaneHeader* header = nullptr;
    size_t mappedBytes = 0;
    DataPlaneConfig checkedConfig;
    size_t slotStride = 0;
};

struct MidiEncodeResult
{
    std::uint32_t bytes = 0;
    std::uint32_t events = 0;
    bool overflow = false;
};

inline bool appendMidiWireEvent (MidiEncodeResult& result, std::span<std::byte> destination,
                                int sample, const std::uint8_t* data, int size) noexcept
{
    const auto bytes = static_cast<std::uint32_t> (size);
    const auto position = static_cast<std::int32_t> (sample);
    const auto needed = sizeof (position) + sizeof (bytes) + bytes;
    if (needed > destination.size() - result.bytes)
        return false;
    auto* write = destination.data() + result.bytes;
    std::memcpy (write, &position, sizeof (position));
    std::memcpy (write + sizeof (position), &bytes, sizeof (bytes));
    std::memcpy (write + sizeof (position) + sizeof (bytes), data, bytes);
    result.bytes += static_cast<std::uint32_t> (needed);
    ++result.events;
    return true;
}

inline MidiEncodeResult encodeMidi (const cr::MidiEvents& source,
                                    std::span<std::byte> destination) noexcept
{
    MidiEncodeResult result;
    for (const auto metadata : source)
        if (metadata.size > 0 && ! appendMidiWireEvent (result, destination,
                                                       metadata.time, metadata.data, metadata.size))
        {
            result.overflow = true;
            break;
        }
    return result;
}

inline MidiEncodeResult encodeMidiKeepingReleases (const cr::MidiEvents& source,
                                                   std::span<std::byte> destination) noexcept
{
    auto result = encodeMidi (source, destination);
    if (! result.overflow)
        return result;

    // Suppress new attacks when overloaded. Keep ordered releases; if even those
    // cannot fit, send a compact channel reset for each affected channel.
    result = {};
    result.overflow = true;
    unsigned releaseChannels = 0;
    bool needReset = false;
    for (const auto event : source)
        if (perf::isMidiRelease (event.data, event.size))
        {
            releaseChannels |= 1u << (event.data[0] & 0x0f);
            if (! needReset && ! appendMidiWireEvent (result, destination,
                                                      event.time, event.data, event.size))
                needReset = true;
        }
    if (! needReset)
        return result;

    result = {};
    result.overflow = true;
    for (unsigned channel = 0; channel < 16; ++channel)
        if ((releaseChannels & (1u << channel)) != 0)
        {
            const std::uint8_t status = static_cast<std::uint8_t> (0xb0 | channel);
            for (auto controller : { 120, 64, 66, 69, 123 })
            {
                const std::uint8_t message[] { status, static_cast<std::uint8_t> (controller), 0 };
                if (! appendMidiWireEvent (result, destination, 0, message, 3))
                    return result;
            }
        }
    return result;
}

inline bool decodeMidi (std::span<const std::byte> source, cr::MidiEvents& destination,
                        std::uint32_t maxFrames) noexcept
{
    destination.clear();
    size_t offset = 0;
    while (offset < source.size())
    {
        constexpr auto eventHeaderBytes = sizeof (std::int32_t) + sizeof (std::uint32_t);
        if (source.size() - offset < eventHeaderBytes)
            return false;

        std::int32_t position = 0;
        std::uint32_t messageBytes = 0;
        std::memcpy (&position, source.data() + offset, sizeof (position));
        std::memcpy (&messageBytes, source.data() + offset + sizeof (position),
                     sizeof (messageBytes));
        offset += eventHeaderBytes;

        if (position < 0 || static_cast<std::uint32_t> (position) >= maxFrames
            || messageBytes == 0 || messageBytes > source.size() - offset)
        {
            destination.clear();
            return false;
        }
        if (! destination.add (position, reinterpret_cast<const std::uint8_t*> (source.data() + offset),
                               static_cast<int> (messageBytes)))
        {
            destination.clear();
            return false;
        }
        offset += messageBytes;
    }
    return true;
}

} // namespace conspire::host::plugin_worker
