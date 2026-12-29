#include "Edits.h"
#include "vst3/ControllerReturns.h"
#include <clap/clap.h>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed at line " << __LINE__ << ": " #condition "\n"; std::exit (1); } } while (false)

namespace
{
struct Stream
{
    std::vector<uint8_t> bytes;
    size_t pos = 0;
    clap_ostream_t output { this, [] (const clap_ostream_t* s, const void* data, uint64_t) -> int64_t
    {
        static_cast<Stream*> (s->ctx)->bytes.push_back (*static_cast<const uint8_t*> (data));
        return 1;
    } };
    clap_istream_t input { this, [] (const clap_istream_t* s, void* data, uint64_t) -> int64_t
    {
        auto& stream = *static_cast<Stream*> (s->ctx);
        if (stream.pos == stream.bytes.size()) return 0;
        *static_cast<uint8_t*> (data) = stream.bytes[stream.pos++];
        return 1;
    } };
};

struct Block
{
    std::array<float, 16> left { 0.25f }, right { -0.5f }, a {}, b {};
    float* inputs[2] { left.data(), right.data() };
    float* outputs[2] { a.data(), b.data() };
    clap_audio_buffer_t in { inputs, nullptr, 2, 0, 0 };
    clap_audio_buffer_t out { outputs, nullptr, 2, 0, 0 };
    std::vector<clap_event_param_value_t> changes;
    std::vector<clap_event_midi_t> midi;
    bool accept = true;
    clap_input_events_t events { this,
        [] (const clap_input_events_t* e) -> uint32_t { return static_cast<uint32_t> (static_cast<Block*> (e->ctx)->changes.size()); },
        [] (const clap_input_events_t* e, uint32_t index) -> const clap_event_header_t*
        {
            return &static_cast<Block*> (e->ctx)->changes.at (index).header;
        }
    };
    clap_output_events_t sent { this, [] (const clap_output_events_t* e, const clap_event_header_t* event)
    {
        auto& block = *static_cast<Block*> (e->ctx);
        if (!block.accept) return false;
        CHECK (event->space_id == CLAP_CORE_EVENT_SPACE_ID && event->type == CLAP_EVENT_MIDI);
        CHECK (event->size == sizeof (clap_event_midi_t));
        block.midi.push_back (*reinterpret_cast<const clap_event_midi_t*> (event));
        return true;
    } };

    void change (uint32_t time, double value)
    {
        clap_event_param_value_t event {};
        event.header = { sizeof event, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        event.param_id = 1;
        event.note_id = event.port_index = event.channel = event.key = -1;
        event.value = value;
        changes.push_back (event);
    }

    void run (const clap_plugin_t* p)
    {
        midi.clear();
        clap_process_t process {};
        process.steady_time = -1;
        process.frames_count = 16;
        process.audio_inputs = &in;
        process.audio_outputs = &out;
        process.audio_inputs_count = process.audio_outputs_count = 1;
        process.in_events = &events;
        process.out_events = &sent;
        CHECK (p->process (p, &process) == CLAP_PROCESS_CONTINUE);
        CHECK (a == left && b == right);
        changes.clear();
    }

    void expect (size_t index, uint32_t time, uint8_t value)
    {
        const auto& event = midi.at (index);
        CHECK (event.header.time == time && event.port_index == 0);
        CHECK (event.data[0] == 0xb0 && event.data[1] == 74 && event.data[2] == value);
    }
};
}

int main()
{
    // Accept just one event per call. Each gesture must finish exactly once
    // even when the next edit arrives before the previous one is complete.
    probe::Edits edits;
    struct Queue { int count = 0; bool full = false; } queue;
    clap_output_events_t limited { &queue, [] (const clap_output_events_t* events, const clap_event_header_t* e) {
        auto& q = *static_cast<Queue*> (events->ctx);
        if (q.full) return false;
        q.full = true;
        const int expected[] { CLAP_EVENT_PARAM_GESTURE_BEGIN, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_PARAM_GESTURE_END };
        CHECK (e->type == expected[q.count % 3] && e->time == 0);
        if (q.count % 3 == 1)
        {
            auto* v = reinterpret_cast<const clap_event_param_value_t*> (e);
            CHECK (v->param_id == 1 && v->value == (q.count == 1 ? 15 : 27));
        }
        ++q.count;
        return true;
    } };
    edits.publish (15);
    for (int i = 0; i < 6; ++i)
    {
        queue.full = false;
        if (i == 1) edits.publish (27);
        CHECK (edits.emit (&limited, 1) == (i == 1 ? 15 : i == 4 ? 27 : -1));
    }
    CHECK (queue.count == 6 && !edits.needsFlush());

    std::vector<int> types;
    clap_output_events_t record { &types, [] (const clap_output_events_t* events, const clap_event_header_t* e) {
        static_cast<std::vector<int>*> (events->ctx)->push_back (e->type);
        return true;
    } };
    edits.begin();
    for (int position : { 21, 22, 23 })
    {
        edits.publish (position);
        CHECK (edits.emit (&record, 1) == position && !edits.needsFlush());
    }
    CHECK (edits.finish() && edits.needsFlush());
    CHECK (edits.emit (&record, 1) == -1);
    CHECK (types == std::vector<int> ({ CLAP_EVENT_PARAM_GESTURE_BEGIN, CLAP_EVENT_PARAM_VALUE,
        CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_PARAM_GESTURE_END }));
    types.clear();
    edits.begin();
    edits.publish (25);
    queue.full = false;
    CHECK (edits.emit (&limited, 1) == -1); // begin accepted, value deferred
    edits.publish (26);
    edits.cancel();
    CHECK (edits.emit (&record, 1) == -1 && !edits.needsFlush());
    CHECK (types == std::vector<int> ({ CLAP_EVENT_PARAM_GESTURE_END }));

    // Device origin survives a full queue and does not leak to the next UI edit.
    queue = {};
    edits.publish (15, true);
    bool feedback = false;
    CHECK (!edits.emitValue (&limited, 1, &feedback));
    edits.publish (27);
    queue.full = false;
    CHECK (edits.emitValue (&limited, 1, &feedback) == 15 && feedback);
    queue.full = false;
    CHECK (!edits.emitValue (&limited, 1, &feedback));
    CHECK (edits.emitValue (&record, 1, &feedback) == 27 && !feedback);
    CHECK (!edits.needsFlush());

    types.clear();
    for (int value : { 100, 20, 0 })
    {
        edits.follow (value);
        CHECK (edits.emitValue (&record, 1, &feedback) == value && feedback);
    }
    CHECK (edits.following() && edits.finish());
    CHECK (!edits.emitValue (&record, 1));
    CHECK (types == std::vector<int> ({ CLAP_EVENT_PARAM_GESTURE_BEGIN, CLAP_EVENT_PARAM_VALUE,
        CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_PARAM_GESTURE_END }));

    probe::ControllerReturns returns;
    for (int i = 1; i <= 32; ++i) returns.sent (i / 127.0, i);
    CHECK (!returns.consume (15.001 / 127.0, 33));
    CHECK (returns.consume (float (15.0 / 127.0), 34));
    CHECK (!returns.consume (15.0 / 127.0, 35));
    CHECK (returns.consume (1.0 / 127.0, 36));
    CHECK (!returns.consume (32.0 / 127.0, 283));

    clap_host_t host {};
    host.clap_version = CLAP_VERSION;
    host.name = "Probe test";
    host.version = "1";
    host.get_extension = [] (const clap_host_t*, const char*) -> const void* { return nullptr; };
   #ifdef _WIN32
    auto module = LoadLibraryW (L".\\Panel Probe.clap");
    CHECK (module);
    auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (GetProcAddress (module, "clap_entry"));
    CHECK (entry && clap_version_is_compatible (entry->clap_version));
   #else
    auto* entry = &clap_entry;
   #endif
    CHECK (entry->init ("Panel Probe.clap"));
    auto* factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    CHECK (factory && factory->get_plugin_count (factory) == 1);
    auto* desc = factory->get_plugin_descriptor (factory, 0);
    auto create = [&] {
        auto* p = factory->create_plugin (factory, &host, desc->id);
        CHECK (p && p->init (p));
        CHECK (p->activate (p, 48000, 1, 16) && p->start_processing (p));
        return p;
    };
    auto destroy = [] (const clap_plugin_t* p) {
        p->stop_processing (p);
        p->deactivate (p);
        p->destroy (p);
    };
    auto* first = create();
    auto* second = create();
    auto* params = static_cast<const clap_plugin_params_t*> (first->get_extension (first, CLAP_EXT_PARAMS));
    auto* state = static_cast<const clap_plugin_state_t*> (first->get_extension (first, CLAP_EXT_STATE));
    CHECK (params && state);
    Block block;
    block.change (3, 11);
    block.change (9, 90);
    block.run (first);
    CHECK (block.midi.size() == 2);
    block.expect (0, 3, 11);
    block.expect (1, 9, 90);
    block.run (second);
    CHECK (block.midi.empty());
    double value = 0;
    CHECK (params->get_value (second, 1, &value) && value == 64);
    Stream stream;
    CHECK (state->save (first, &stream.output));
    destroy (first);
    auto* reopened = create();
    CHECK (state->load (reopened, &stream.input));
    block.run (reopened);
    block.expect (0, 0, 90);
    stream.pos = 0;
    stream.bytes.pop_back();
    CHECK (!state->load (second, &stream.input));
    CHECK (params->get_value (second, 1, &value) && value == 64);
    block.change (0, 37);
    params->flush (second, &block.events, &block.sent);
    block.changes.clear();
    block.accept = false;
    block.run (second);
    CHECK (block.midi.empty());
    block.accept = true;
    block.run (second);
    block.expect (0, 0, 37);
    block.change (0, 37); // automation echo
    block.run (second);
    CHECK (block.midi.empty());
    destroy (reopened);
    destroy (second);
    entry->deinit();
   #ifdef _WIN32
    CHECK (FreeLibrary (module));
   #endif
}
