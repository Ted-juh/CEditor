#pragma once
#include <clap/clap.h>
#include <algorithm>
#include <array>
#include <cstdint>

namespace au
{
// AU hosts can deliver all parameter changes before all MIDI. Order the
// combined stream once per render, retaining arrival order at equal times.
// Entries and their indices stay in fixed storage on the processing thread.
class Events
{
    union Entry
    {
        clap_event_midi_t midi;
        clap_event_param_value_t value;
        Entry() : midi {} {}
    };
    struct Slot
    {
        Entry event;
        bool parameter = false;
        clap_event_header_t& header() { return parameter ? event.value.header : event.midi.header; }
    };
    static constexpr uint32_t capacity = 1024;
    std::array<Slot, capacity> slots;
    std::array<uint32_t, capacity> order;
    uint32_t count = 0, ready = 0;

public:
    void clear() { count = ready = 0; }
    uint32_t available() const { return capacity - count; }

    bool midi (uint32_t offset, uint8_t status, uint8_t a, uint8_t b)
    {
        if (!available()) return false;
        auto& s = slots[count++];
        s.parameter = false;
        s.event.midi = {{sizeof (clap_event_midi_t), offset, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0},
                        0, {status, a, b}};
        return true;
    }

    bool parameter (uint32_t offset, clap_id id, double value)
    {
        if (!available()) return false;
        auto& s = slots[count++];
        s.parameter = true;
        s.event.value = {{sizeof (clap_event_param_value_t), offset, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
                         id, nullptr, -1, -1, -1, -1, value};
        return true;
    }

    clap_input_events_t input (uint32_t frames)
    {
        ready = 0;
        for (uint32_t i = 0; i < count; ++i)
            if (slots[i].header().time < frames) order[ready++] = i;
        std::sort (order.begin(), order.begin() + ready, [this] (uint32_t a, uint32_t b) {
            auto x = slots[a].header().time, y = slots[b].header().time;
            return x == y ? a < b : x < y;
        });
        return {this,
            [] (const clap_input_events_t* e) { return static_cast<Events*> (e->ctx)->ready; },
            [] (const clap_input_events_t* e, uint32_t i) -> const clap_event_header_t* {
                auto& q = *static_cast<Events*> (e->ctx);
                return i < q.ready ? &q.slots[q.order[i]].header() : nullptr;
            }};
    }

    // Hosts can render fewer frames than the configured slice size.
    void advance (uint32_t frames)
    {
        uint32_t kept = 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            auto& time = slots[i].header().time;
            if (time < frames) continue;
            time -= frames;
            if (kept != i) slots[kept] = slots[i];
            ++kept;
        }
        count = kept;
        ready = 0;
    }
};
}
