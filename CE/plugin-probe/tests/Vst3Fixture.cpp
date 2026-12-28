// A CLAP plug-in for testing the VST3 adapter, built with it into a VST3 of its own (vst3-fixture).
// It logs the MIDI it receives and saves the log as its state, makes an edit when asked
// (fixture_edit, from any thread), and on Linux runs a timer that writes to a pipe it watches,
// counting how often each ran on the main thread, and making one edit from the pipe's third byte.
#include <clap/clap.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>
#ifdef __linux__
 #include <fcntl.h>
 #include <unistd.h>
#endif

#ifdef _WIN32
 #define FIXTURE_EXPORT extern "C" __declspec (dllexport)
#else
 #define FIXTURE_EXPORT extern "C" __attribute__ ((visibility ("default")))
#endif

namespace
{
struct Fixture
{
    clap_plugin_t plugin {};
    const clap_host_t* host = nullptr;
    const clap_host_params_t* hostParams = nullptr;
    const clap_host_thread_check_t* threads = nullptr;
    std::mutex mutex;
    double value = 64;
    std::deque<double> edits;   // values to send as begin, value, end
    std::vector<uint8_t> log;   // per MIDI event: time (4 bytes, little-endian), then 3 bytes
    uint32_t ticks = 0, reads = 0, offMain = 0;
#ifdef __linux__
    const clap_host_timer_support_t* hostTimers = nullptr;
    const clap_host_posix_fd_support_t* hostFds = nullptr;
    int pipeEnds[2] { -1, -1 };
    clap_id timer = CLAP_INVALID_ID;
    uint32_t writes = 0;
#endif

    bool main() const { return !threads || threads->is_main_thread (host); }

    void edit (double v)
    {
        {
            std::lock_guard guard (mutex);
            edits.push_back (v);
        }
        if (hostParams) hostParams->request_flush (host);
    }

    void emit (const clap_output_events_t* out)
    {
        std::lock_guard guard (mutex);
        while (!edits.empty())
        {
            const double v = edits.front();
            edits.pop_front();
            clap_event_param_gesture_t gesture { { sizeof gesture, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_GESTURE_BEGIN, 0 }, 1 };
            out->try_push (out, &gesture.header);
            clap_event_param_value_t change { { sizeof change, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 }, 1, nullptr, -1, -1, -1, -1, v };
            out->try_push (out, &change.header);
            gesture.header.type = CLAP_EVENT_PARAM_GESTURE_END;
            out->try_push (out, &gesture.header);
            value = v;
        }
    }

    void read (const clap_input_events_t* in)
    {
        std::lock_guard guard (mutex);
        for (uint32_t i = 0, n = in->size (in); i < n; ++i)
        {
            auto* h = in->get (in, i);
            if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) continue;
            if (h->type == CLAP_EVENT_MIDI)
            {
                auto& m = *reinterpret_cast<const clap_event_midi_t*> (h);
                for (int b = 0; b < 4; ++b) log.push_back (uint8_t (h->time >> (8 * b)));
                log.insert (log.end(), m.data, m.data + 3);
            }
            else if (h->type == CLAP_EVENT_PARAM_VALUE)
                value = reinterpret_cast<const clap_event_param_value_t*> (h)->value;
        }
    }
};

Fixture* current = nullptr; // the last one made: fixture_edit's
Fixture& self (const clap_plugin_t* p) { return *static_cast<Fixture*> (p->plugin_data); }

const clap_plugin_note_ports_t notePorts {
    [] (const clap_plugin_t*, bool input) -> uint32_t { return input ? 1 : 0; },
    [] (const clap_plugin_t*, uint32_t index, bool input, clap_note_port_info_t* info)
    {
        if (!input || index) return false;
        *info = {};
        info->id = 0;
        info->supported_dialects = CLAP_NOTE_DIALECT_MIDI;
        info->preferred_dialect = CLAP_NOTE_DIALECT_MIDI;
        std::strcpy (info->name, "MIDI In");
        return true;
    } };

const clap_plugin_audio_ports_t audioPorts {
    [] (const clap_plugin_t*, bool) -> uint32_t { return 0; },
    [] (const clap_plugin_t*, uint32_t, bool, clap_audio_port_info_t*) { return false; } };

const clap_plugin_params_t params {
    [] (const clap_plugin_t*) -> uint32_t { return 1; },
    [] (const clap_plugin_t*, uint32_t index, clap_param_info_t* info)
    {
        if (index) return false;
        *info = {};
        info->id = 1;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_STEPPED;
        std::strcpy (info->name, "Value");
        info->max_value = 127;
        info->default_value = 64;
        return true;
    },
    [] (const clap_plugin_t* p, clap_id id, double* v)
    {
        if (id != 1) return false;
        std::lock_guard guard (self (p).mutex);
        *v = self (p).value;
        return true;
    },
    [] (const clap_plugin_t*, clap_id, double v, char* text, uint32_t size)
    {
        std::snprintf (text, size, "%d", int (v));
        return true;
    },
    [] (const clap_plugin_t*, clap_id, const char* text, double* v)
    {
        *v = std::atof (text);
        return true;
    },
    [] (const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out)
    {
        self (p).read (in);
        self (p).emit (out);
    } };

const clap_plugin_state_t state {
    [] (const clap_plugin_t* p, const clap_ostream_t* stream)
    {
        auto& f = self (p);
        std::lock_guard guard (f.mutex);
        std::vector<uint8_t> bytes;
        for (uint32_t n : { f.ticks, f.reads, f.offMain })
            for (int b = 0; b < 4; ++b) bytes.push_back (uint8_t (n >> (8 * b)));
        bytes.insert (bytes.end(), f.log.begin(), f.log.end());
        return stream->write (stream, bytes.data(), bytes.size()) == int64_t (bytes.size());
    },
    [] (const clap_plugin_t*, const clap_istream_t* stream)
    {
        char byte;
        while (stream->read (stream, &byte, 1) == 1) {}
        return true;
    } };

#ifdef __linux__
const clap_plugin_timer_support_t timerSupport {
    [] (const clap_plugin_t* p, clap_id)
    {
        auto& f = self (p);
        std::lock_guard guard (f.mutex);
        ++f.ticks;
        if (!f.main()) ++f.offMain;
        if (f.writes < 5 && f.pipeEnds[1] >= 0 && write (f.pipeEnds[1], "x", 1) == 1) ++f.writes;
    } };

const clap_plugin_posix_fd_support_t fdSupport {
    [] (const clap_plugin_t* p, int fd, clap_posix_fd_flags_t flags)
    {
        auto& f = self (p);
        bool third = false;
        {
            std::lock_guard guard (f.mutex);
            if (!f.main()) ++f.offMain;
            char buffer[16];
            ssize_t n;
            while ((flags & CLAP_POSIX_FD_READ) && (n = read (fd, buffer, sizeof buffer)) > 0)
            {
                const auto before = f.reads;
                f.reads += uint32_t (n);
                third = before < 3 && f.reads >= 3;
            }
        }
        if (third) f.edit (42);
    } };

const clap_plugin_gui_t gui {
    [] (const clap_plugin_t*, const char* api, bool floating) { return !floating && !std::strcmp (api, CLAP_WINDOW_API_X11); },
    [] (const clap_plugin_t*, const char** api, bool* floating) { *api = CLAP_WINDOW_API_X11; *floating = false; return true; },
    [] (const clap_plugin_t*, const char*, bool) { return true; },
    [] (const clap_plugin_t*) {},
    [] (const clap_plugin_t*, double) { return true; },
    [] (const clap_plugin_t*, uint32_t* w, uint32_t* h) { *w = 100; *h = 80; return true; },
    [] (const clap_plugin_t*) { return false; },
    [] (const clap_plugin_t*, clap_gui_resize_hints_t*) { return false; },
    [] (const clap_plugin_t*, uint32_t*, uint32_t*) { return true; },
    [] (const clap_plugin_t*, uint32_t, uint32_t) { return true; },
    [] (const clap_plugin_t*, const clap_window_t*) { return true; },
    [] (const clap_plugin_t*, const clap_window_t*) { return false; },
    [] (const clap_plugin_t*, const char*) {},
    [] (const clap_plugin_t*) { return true; },
    [] (const clap_plugin_t*) { return true; } };
#endif

const char* features[] { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, nullptr };
const clap_plugin_descriptor_t descriptor { CLAP_VERSION, "org.conspire.test.vst3fixture", "VST3 Fixture", "Modus Operandi",
                                            "", "", "", "1.0.0", "", features };

const clap_plugin_t* make (const clap_host_t* host)
{
    auto* f = new Fixture;
    f->host = host;
    f->plugin = { &descriptor, f,
        [] (const clap_plugin_t* p)
        {
            auto& f = self (p);
            f.hostParams = static_cast<const clap_host_params_t*> (f.host->get_extension (f.host, CLAP_EXT_PARAMS));
            f.threads = static_cast<const clap_host_thread_check_t*> (f.host->get_extension (f.host, CLAP_EXT_THREAD_CHECK));
#ifdef __linux__
            f.hostTimers = static_cast<const clap_host_timer_support_t*> (f.host->get_extension (f.host, CLAP_EXT_TIMER_SUPPORT));
            f.hostFds = static_cast<const clap_host_posix_fd_support_t*> (f.host->get_extension (f.host, CLAP_EXT_POSIX_FD_SUPPORT));
            if (pipe2 (f.pipeEnds, O_NONBLOCK | O_CLOEXEC) != 0) return false;
            if (!f.hostTimers || !f.hostTimers->register_timer (f.host, 10, &f.timer)) return false;
            if (!f.hostFds || !f.hostFds->register_fd (f.host, f.pipeEnds[0], CLAP_POSIX_FD_READ)) return false;
#endif
            return true;
        },
        [] (const clap_plugin_t* p)
        {
            auto* f = &self (p);
#ifdef __linux__
            if (f->hostFds && f->pipeEnds[0] >= 0) f->hostFds->unregister_fd (f->host, f->pipeEnds[0]);
            if (f->hostTimers && f->timer != CLAP_INVALID_ID) f->hostTimers->unregister_timer (f->host, f->timer);
            for (int end : f->pipeEnds) if (end >= 0) close (end);
#endif
            if (current == f) current = nullptr;
            delete f;
        },
        [] (const clap_plugin_t*, double, uint32_t, uint32_t) { return true; },
        [] (const clap_plugin_t*) {},
        [] (const clap_plugin_t*) { return true; },
        [] (const clap_plugin_t*) {},
        [] (const clap_plugin_t*) {},
        [] (const clap_plugin_t* p, const clap_process_t* process) -> clap_process_status
        {
            self (p).read (process->in_events);
            self (p).emit (process->out_events);
            return CLAP_PROCESS_CONTINUE;
        },
        [] (const clap_plugin_t*, const char* id) -> const void*
        {
            if (!std::strcmp (id, CLAP_EXT_NOTE_PORTS)) return &notePorts;
            if (!std::strcmp (id, CLAP_EXT_AUDIO_PORTS)) return &audioPorts;
            if (!std::strcmp (id, CLAP_EXT_PARAMS)) return &params;
            if (!std::strcmp (id, CLAP_EXT_STATE)) return &state;
#ifdef __linux__
            if (!std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &timerSupport;
            if (!std::strcmp (id, CLAP_EXT_POSIX_FD_SUPPORT)) return &fdSupport;
            if (!std::strcmp (id, CLAP_EXT_GUI)) return &gui;
#endif
            return nullptr;
        },
        [] (const clap_plugin_t*) {} };
    current = f;
    return &f->plugin;
}

const clap_plugin_factory_t factory {
    [] (const clap_plugin_factory_t*) -> uint32_t { return 1; },
    [] (const clap_plugin_factory_t*, uint32_t index) { return index ? nullptr : &descriptor; },
    [] (const clap_plugin_factory_t*, const clap_host_t* host, const char* id) -> const clap_plugin_t*
    {
        return std::strcmp (id, descriptor.id) ? nullptr : make (host);
    } };
}

FIXTURE_EXPORT void fixture_edit (double value)
{
    if (current) current->edit (value);
}

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry {
    CLAP_VERSION,
    [] (const char*) { return true; },
    [] () {},
    [] (const char* id) -> const void* { return std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &factory; } };
