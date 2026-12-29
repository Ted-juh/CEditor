#pragma once
#include <clap/clap.h>
#include <atomic>
#include <bit>
#include <optional>

namespace probe
{
// The UI publishes a gesture number and its latest floating-point position together.
// Only process/flush touch the in-flight gesture and retry a full host queue.
struct Edits
{
    static_assert (std::atomic<uint32_t>::is_always_lock_free);
    static_assert (std::atomic<uint64_t>::is_always_lock_free);
    std::atomic<uint64_t> latest {};
    std::atomic<uint32_t> dragging {}, revision {};
    uint32_t serial = 0; // UI thread
    uint64_t held = 0;
    uint32_t active = 0, seen = 0; // process/flush thread

    uint32_t next() noexcept
    {
        if (++serial > 0x01ffffff) serial = 1;
        return serial;
    }

    void begin() noexcept { dragging.store (next()); }
    bool finish() noexcept { return dragging.exchange (0) != 0; }
    // Bit 25 travels with the value through coalescing and host queue retries.
    static constexpr uint32_t fromDevice = 1u << 25;
    bool following() const noexcept { return (dragging.load() & fromDevice) != 0; }
    void follow (double value) noexcept
    {
        if (!following()) dragging.store (next() | fromDevice);
        publish (value);
    }
    void publish (double value, bool feedback = false) noexcept
    {
        const auto id = dragging.load();
        latest.store ((uint64_t (feedback ? next() | fromDevice : (id ? id : next())) << 32) | std::bit_cast<uint32_t> (float (value)));
    }

    void cancel() noexcept
    {
        latest.store (0);
        finish();
        ++revision;
    }

    bool needsFlush() const noexcept
    {
        return held || latest.load() || (active && dragging.load() != active);
    }

    int emit (const clap_output_events_t* out, clap_id id) noexcept
    {
        return int (emitValue (out, id).value_or (-1));
    }

    std::optional<double> emitValue (const clap_output_events_t* out, clap_id id, bool* feedback = nullptr) noexcept
    {
        if (!out) return {};
        const auto version = revision.load();
        if (seen != version)
        {
            seen = version;
            held = 0; // Recall discards unsent values but still closes any open gesture.
        }
        if (!held && latest.load()) held = latest.exchange (0);
        clap_event_param_gesture_t gesture {
            { sizeof gesture, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_GESTURE_END, CLAP_EVENT_IS_LIVE }, id
        };
        const auto close = [&] {
            gesture.header.type = CLAP_EVENT_PARAM_GESTURE_END;
            if (!out->try_push (out, &gesture.header)) return false;
            active = 0;
            return true;
        };
        const auto group = uint32_t (held >> 32);
        if (active && active != group && (held || dragging.load() != active) && !close()) return {};
        if (!held) return {};
        if (!active)
        {
            gesture.header.type = CLAP_EVENT_PARAM_GESTURE_BEGIN;
            if (!out->try_push (out, &gesture.header)) return {};
            active = group;
        }
        clap_event_param_value_t change {};
        change.header = { sizeof change, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_IS_LIVE };
        change.param_id = id;
        change.note_id = change.port_index = change.channel = change.key = -1;
        const auto value = std::bit_cast<float> (uint32_t (held));
        change.value = value;
        if (!out->try_push (out, &change.header)) return {};
        if (feedback) *feedback = (group & fromDevice) != 0;
        held = 0;
        if (dragging.load() != active && (latest.load() >> 32) != active) close();
        return value;
    }
};
}
