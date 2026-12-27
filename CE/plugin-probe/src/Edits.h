#pragma once
#include <clap/clap.h>
#include <atomic>

namespace probe
{
// The UI publishes a gesture number and its latest 7-bit position together.
// Only process/flush touch the in-flight gesture and retry a full host queue.
struct Edits
{
    static_assert (std::atomic<uint32_t>::is_always_lock_free);
    std::atomic<uint32_t> latest {}, dragging {}, revision {};
    uint32_t serial = 0; // UI thread
    uint32_t held = 0, active = 0, seen = 0; // process/flush thread

    uint32_t next() noexcept
    {
        if (++serial > 0x01ffffff) serial = 1;
        return serial;
    }

    void begin() noexcept { dragging.store (next()); }
    bool finish() noexcept { return dragging.exchange (0) != 0; }
    void publish (int value) noexcept
    {
        const auto id = dragging.load();
        latest.store (((id ? id : next()) << 7) | static_cast<uint32_t> (value));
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
        if (!out) return -1;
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
        const auto group = held >> 7;
        if (active && active != group && (held || dragging.load() != active) && !close()) return -1;
        if (!held) return -1;
        if (!active)
        {
            gesture.header.type = CLAP_EVENT_PARAM_GESTURE_BEGIN;
            if (!out->try_push (out, &gesture.header)) return -1;
            active = group;
        }
        clap_event_param_value_t change {};
        change.header = { sizeof change, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_IS_LIVE };
        change.param_id = id;
        change.note_id = change.port_index = change.channel = change.key = -1;
        const auto value = static_cast<int> (held & 127);
        change.value = value;
        if (!out->try_push (out, &change.header)) return -1;
        held = 0;
        if (dragging.load() != active && (latest.load() >> 7) != active) close();
        return value;
    }
};
}
