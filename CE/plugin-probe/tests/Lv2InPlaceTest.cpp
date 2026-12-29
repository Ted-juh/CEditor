// Exercise the adapter with a core that emits MIDI before it reads the input.
// Build on Linux with the CLAP, LV2 and glib-2.0 include paths and glib-2.0.
#include "../src/Lv2.cpp"
#include <cstdlib>
#include <future>

const void* CLAP_ABI probeFactory (const char*) { return nullptr; }
void* playerWidget (const clap_plugin_t*, bool) { return nullptr; }
static auto scriptOwner = std::this_thread::get_id();
void adoptPlayerThread (const clap_plugin_t*) noexcept { scriptOwner = std::this_thread::get_id(); }
std::string savePlayerSession (const clap_plugin_t*, bool) { return {}; }
bool restorePlayerSession (const clap_plugin_t*, std::string_view) { return false; }

static void check (bool ok) { if (!ok) std::abort(); }

int main()
{
    clap_plugin_t core {};
    core.destroy = [] (const clap_plugin_t*) {};
    core.stop_processing = [] (const clap_plugin_t*) {};
    core.process = [] (const clap_plugin_t*, const clap_process_t* block) -> clap_process_status {
        const auto* out = block->out_events;
        clap_event_midi_t msg {{sizeof msg, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0}, 0, {0x90, 70, 99}};
        check (out->try_push (out, &msg.header));
        const auto* in = block->in_events;
        check (in->size (in) == 1);
        auto* event = reinterpret_cast<const clap_event_midi_t*> (in->get (in, 0));
        check (event && event->header.type == CLAP_EVENT_MIDI && event->data[1] == 42);
        for (int i = 0; i < 2; ++i)
        {
            check (block->audio_inputs->data32[0][i] == 1 + i);
            check (block->audio_inputs->data32[1][i] == 3 + i);
        }
        return CLAP_PROCESS_CONTINUE;
    };
    auto p = std::make_unique<Player>();
    p->plugin = &core;
    // A closed editor dispatches on the worker. The next idle call takes
    // ownership back before entering the same core on the UI thread.
    std::promise<void> dispatched;
    auto done = dispatched.get_future();
    core.plugin_data = &dispatched;
    core.on_main_thread = [] (const clap_plugin_t* plugin) {
        check (scriptOwner == std::this_thread::get_id());
        if (plugin->plugin_data) static_cast<std::promise<void>*> (plugin->plugin_data)->set_value();
    };
    p->callback = true;
    p->worker = std::jthread ([&] (std::stop_token stop) { p->dispatchClosed (stop); });
    p->signal();
    check (done.wait_for (std::chrono::seconds (5)) == std::future_status::ready);
    {
        std::lock_guard guard (p->dispatch);
        p->uiOpen = true;
        core.plugin_data = nullptr;
        p->callback = true;
    }
    p->idle();
    check (!p->callback);
    p->sequence = 1;
    p->midi = 2;
    p->started = true;
    for (bool crossed : {false, true})
    {
        float left[] {1, 2}, right[] {3, 4};
        struct alignas(8) Buffer
        {
            LV2_Atom_Sequence seq;
            LV2_Atom_Event event;
            uint8_t bytes[8];
            uint64_t guard;
        } buf {};
        buf.guard = 1234;
        buf.seq.atom = {sizeof buf.seq.body + sizeof buf.event + sizeof buf.bytes, p->sequence};
        buf.event.body = {3, p->midi};
        buf.bytes[0] = 0x90;
        buf.bytes[1] = 42;
        p->ports = {left, right, crossed ? right : left, crossed ? left : right, &buf.seq, &buf.seq};
        p->run (2);
        check (buf.guard == 1234 && buf.event.body.type == p->midi && buf.bytes[1] == 70);
        check (left[0] == (crossed ? 3 : 1) && right[0] == (crossed ? 1 : 3));
    }
}
