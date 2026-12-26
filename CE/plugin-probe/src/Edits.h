#pragma once
#include <clap/clap.h>
#include <atomic>

namespace probe
{
// Main thread publishes the latest drag position. Only process/flush touch the
// in-flight gesture, so an output queue filling mid-gesture cannot split a pair.
struct Edits
{
    std::atomic<int> latest { -1 };
    int active = -1;
    enum { begin, value, end } phase = begin;

    int emit (const clap_output_events_t* out, clap_id id) noexcept
    {
        if (!out || (active < 0 && latest.load (std::memory_order_relaxed) < 0)) return -1;
        if (active < 0) active = latest.exchange (-1);
        if (active < 0) return -1;

        clap_event_param_gesture_t gesture {
            { sizeof gesture, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_GESTURE_BEGIN, CLAP_EVENT_IS_LIVE }, id
        };
        if (phase == begin)
        {
            if (!out->try_push (out, &gesture.header)) return -1;
            phase = value;
        }
        int sent = -1;
        if (phase == value)
        {
            clap_event_param_value_t change {};
            change.header = { sizeof change, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_IS_LIVE };
            change.param_id = id;
            change.note_id = change.port_index = change.channel = change.key = -1;
            change.value = active;
            if (!out->try_push (out, &change.header)) return -1;
            sent = active;
            phase = end;
        }
        gesture.header.type = CLAP_EVENT_PARAM_GESTURE_END;
        if (out->try_push (out, &gesture.header))
        {
            active = -1;
            phase = begin;
        }
        return sent;
    }
};
}
