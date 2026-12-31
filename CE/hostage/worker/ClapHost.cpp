// ClapHost.cpp — hosting one CLAP plug-in, on the CLAP headers. Modus Operandi plan, step 14.
//
// ported: this was ClapWorkerHost.cpp, which wrapped a CLAP plug-in in the old framework's audio
// processor and editor (Linux only). It is a HostedPlugin now, on every platform the worker builds
// for: the module, the host's extensions (GUI, parameters, timers, POSIX descriptors, thread
// check, log), the ports, the events and the state are as they were; the timers and descriptors
// run on the worker's MessageLoop, and the editor is a view in the worker's own window.

#include "HostedPlugin.h"
#include "MessageLoop.h"
#include "WorkerCommon.h"

#include <clap/clap.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <thread>
#include <cstdio>

namespace conspire::host::worker
{
namespace
{
/** A parameter's clap_param_info.module ("Osc/Filter") as the group path every format gives the
    host: its levels joined with " / ", as a VST3 plug-in's units are, each trimmed, empty ones
    dropped. */
std::string groupPathOf (const char* module, std::size_t size)
{
    const std::string text (module, strnlen (module, size));
    std::string path;
    std::size_t at = 0;
    while (at <= text.size())
    {
        auto end = text.find ('/', at);
        if (end == std::string::npos) end = text.size();
        auto first = at, last = end;
        while (first < last && std::isspace ((unsigned char) text[first])) ++first;
        while (last > first && std::isspace ((unsigned char) text[last - 1])) --last;
        if (last > first) path += (path.empty() ? "" : " / ") + text.substr (first, last - first);
        at = end + 1;
    }
    return path;
}

struct Module
{
    explicit Module (const fs::path& file)
    {
        std::string error;
        if (! library.open (file, error))
            throw std::runtime_error ("Could not open the CLAP module: " + error);
        entry = static_cast<const clap_plugin_entry_t*> (library.symbol ("clap_entry"));
        if (! entry || ! clap_version_is_compatible (entry->clap_version)
            || ! entry->init (utf8OfPath (file).c_str()))
            throw std::runtime_error ("Incompatible CLAP entry point or module initialization failed");
        factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    }
    ~Module() { entry->deinit(); }
    SharedLibrary library;
    const clap_plugin_entry_t* entry {};
    const clap_plugin_factory_t* factory {};
};

struct Session
{
    std::map<clap_id, int> timers;     // the plug-in's timer id -> the loop's
    std::map<int, int> readers;        // descriptor -> the loop's reader id
    clap_id nextTimer = 0;
    std::thread::id mainThread = std::this_thread::get_id();
    std::atomic<std::thread::id> audioThread {};

    static const void* hostExtension (const clap_host_t*, const char* name)
    {
        static const clap_host_timer_support_t timerSupport {
            [] (const clap_host_t* h, uint32_t ms, clap_id* id)
            {
                auto& s = *static_cast<Session*> (h->host_data);
                if (! id || ! ms || ms > INT_MAX || s.nextTimer == CLAP_INVALID_ID - 1) return false;
                *id = ++s.nextTimer;
                const auto timer = *id;
                s.timers[timer] = MessageLoop::instance().addTimer (std::max (4, (int) ms), [&s, timer]
                {
                    if (const auto* ext = s.extension<clap_plugin_timer_support_t> (CLAP_EXT_TIMER_SUPPORT))
                        ext->on_timer (s.plugin, timer);
                });
                return true;
            },
            [] (const clap_host_t* h, clap_id id)
            {
                auto& s = *static_cast<Session*> (h->host_data);
                const auto found = s.timers.find (id);
                if (found == s.timers.end()) return false;
                MessageLoop::instance().removeTimer (found->second);
                s.timers.erase (found);
                return true;
            }
        };
        static const clap_host_posix_fd_support_t fdSupport {
            [] (const clap_host_t* h, int fd, clap_posix_fd_flags_t)
            {
                auto& s = *static_cast<Session*> (h->host_data);
                if (fd < 0 || s.readers.count (fd) != 0) return false;
                s.readers[fd] = MessageLoop::instance().addReader (fd, [&s] (int ready)
                {
                    if (const auto* ext = s.extension<clap_plugin_posix_fd_support_t> (CLAP_EXT_POSIX_FD_SUPPORT))
                        ext->on_fd (s.plugin, ready, CLAP_POSIX_FD_READ);
                });
                return s.readers[fd] != 0;
            },
            [] (const clap_host_t* h, int fd, clap_posix_fd_flags_t) { return static_cast<Session*> (h->host_data)->readers.count (fd) != 0; },
            [] (const clap_host_t* h, int fd)
            {
                auto& s = *static_cast<Session*> (h->host_data);
                const auto found = s.readers.find (fd);
                if (found == s.readers.end()) return false;
                MessageLoop::instance().removeReader (found->second);
                s.readers.erase (found);
                return true;
            }
        };
        static const clap_host_gui_t gui {
            [] (const clap_host_t*) {},
            [] (const clap_host_t* h, uint32_t w, uint32_t height)
            {
                if (! w || ! height || w > 8192 || height > 8192) return false;
                static_cast<Session*> (h->host_data)->requestedSize.store ((w << 16) | height);
                return true;
            },
            [] (const clap_host_t*) { return false; },
            [] (const clap_host_t*) { return false; },
            [] (const clap_host_t*, bool) {}
        };
        static const clap_host_params_t parameters {
            [] (const clap_host_t* h, clap_param_rescan_flags) { static_cast<Session*> (h->host_data)->refresh = true; },
            [] (const clap_host_t*, clap_id, clap_param_clear_flags) {},
            [] (const clap_host_t* h) { static_cast<Session*> (h->host_data)->flush = true; }
        };
        static const clap_host_thread_check_t threadCheck {
            [] (const clap_host_t* h) { return std::this_thread::get_id() == static_cast<Session*> (h->host_data)->mainThread; },
            [] (const clap_host_t* h) { return std::this_thread::get_id() == static_cast<Session*> (h->host_data)->audioThread.load(); }
        };
        static const clap_host_log_t log { [] (const clap_host_t*, clap_log_severity, const char*) {} };
        // The latency is only to be read again. A plug-in that wants to be stopped and started
        // for it asks with request_restart; one that calls this from activate() was restarted
        // for it every turn of the loop, for ever.
        static const clap_host_latency_t latency { [] (const clap_host_t* h) { static_cast<Session*> (h->host_data)->latencyDirty = true; } };
        if (std::strcmp (name, CLAP_EXT_GUI) == 0) return &gui;
        if (std::strcmp (name, CLAP_EXT_PARAMS) == 0) return &parameters;
        if (std::strcmp (name, CLAP_EXT_TIMER_SUPPORT) == 0) return &timerSupport;
        if (std::strcmp (name, CLAP_EXT_POSIX_FD_SUPPORT) == 0) return &fdSupport;
        if (std::strcmp (name, CLAP_EXT_THREAD_CHECK) == 0) return &threadCheck;
        if (std::strcmp (name, CLAP_EXT_LOG) == 0) return &log;
        if (std::strcmp (name, CLAP_EXT_LATENCY) == 0) return &latency;
        return nullptr;
    }

    std::unique_ptr<Module> module;
    const clap_plugin_t* plugin {};
    std::atomic<bool> callback {}, restart {}, refresh {}, flush {}, latencyDirty {};
    std::atomic<uint32_t> requestedSize {};
    clap_host_t host { CLAP_VERSION, this, "HoSTage", "HoSTage", "", "1",
        hostExtension,
        [] (const clap_host_t* h) { static_cast<Session*> (h->host_data)->restart = true; },
        [] (const clap_host_t*) {}, // The worker continuously clocks the processor.
        [] (const clap_host_t* h) { static_cast<Session*> (h->host_data)->callback = true; } };

    Session (const fs::path& file, const std::string& id) : module (std::make_unique<Module> (file))
    {
        if (! module->factory || id.empty())
            throw std::runtime_error ("Missing CLAP factory or class ID");
        plugin = module->factory->create_plugin (module->factory, &host, id.c_str());
        if (! plugin) throw std::runtime_error ("CLAP factory could not create the selected class");
        if (! plugin->init (plugin))
        {
            plugin->destroy (plugin);
            plugin = nullptr;
            throw std::runtime_error ("CLAP plug-in initialization failed");
        }
    }
    ~Session()
    {
        if (plugin) plugin->destroy (plugin);
        for (const auto& [id, loopId] : timers) MessageLoop::instance().removeTimer (loopId);
        for (const auto& [fd, loopId] : readers) MessageLoop::instance().removeReader (loopId);
    }
    template <class T> const T* extension (const char* id) const
    {
        return static_cast<const T*> (plugin->get_extension (plugin, id));
    }
};

struct Ports
{
    std::vector<clap_audio_port_info_t> info;
    std::vector<clap_audio_buffer_t> buffers;
    std::vector<float*> channels;
    std::vector<std::vector<float>> samples;
    int total {};
    Ports (Session& session, bool input)
    {
        if (const auto* api = session.extension<clap_plugin_audio_ports_t> (CLAP_EXT_AUDIO_PORTS))
            for (uint32_t i = 0, n = api->count (session.plugin, input); i < n; ++i)
            {
                clap_audio_port_info_t port {};
                if (! api->get (session.plugin, i, input, &port) || ! port.channel_count || port.channel_count > 64 || total + port.channel_count > 256)
                    throw std::runtime_error ("Unsupported CLAP audio port layout");
                total += (int) port.channel_count;
                info.push_back (port);
            }
    }
    void prepare (int block)
    {
        samples.assign ((size_t) total, std::vector<float> ((size_t) block));
        channels.resize ((size_t) total);
        buffers.resize (info.size());
        int offset = 0;
        for (size_t i = 0; i < info.size(); ++i)
        {
            auto& b = buffers[i];
            b = {};
            b.channel_count = info[i].channel_count;
            b.data32 = channels.data() + offset;
            for (uint32_t c = 0; c < b.channel_count; ++c, ++offset)
                b.data32[c] = samples[(size_t) offset].data();
        }
    }
    void clear (int frames)
    {
        for (auto& channel : samples) std::fill_n (channel.data(), std::min<size_t> ((size_t) frames, channel.size()), 0.0f);
    }
};

using Event = union EventStorage
{
    clap_event_header_t header;
    clap_event_midi_t midi;
    clap_event_note_t note;
    clap_event_param_value_t param;
    clap_event_midi_sysex_t sysex;
};

class ClapEditor final : public HostedEditor
{
public:
    ClapEditor (const clap_plugin_t* p, const clap_plugin_gui_t* g, const char* apiToUse)
        : plugin (p), gui (g), api (apiToUse) {}
    // Cleared when the editor goes, so a resize the plug-in asks for after its window closed is dropped.
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    ~ClapEditor() override
    {
        *alive = false;
        if (shown) gui->hide (plugin);
        gui->destroy (plugin);
    }
    bool attach (std::uintptr_t parent) override
    {
        clap_window_t window {};
        window.api = api;
       #if defined (_WIN32)
        window.win32 = reinterpret_cast<clap_hwnd> (parent);
       #elif defined (__APPLE__)
        window.cocoa = reinterpret_cast<clap_nsview> (parent);
       #else
        window.x11 = static_cast<clap_xwnd> (parent);
       #endif
        if (gui->set_parent (plugin, &window)) shown = gui->show (plugin);
        return shown;
    }
    void size (int& width, int& height) override
    {
        uint32_t w = 0, h = 0;
        if (! gui->get_size (plugin, &w, &h)) { w = 640; h = 400; }
        width = std::clamp ((int) w, 1, 8192);
        height = std::clamp ((int) h, 1, 8192);
    }
    void setSize (int width, int height) { gui->set_size (plugin, (uint32_t) width, (uint32_t) height); }

    bool resizable() override { return shown && gui->can_resize != nullptr && gui->can_resize (plugin); }

    bool followFrameSize (int& width, int& height) override
    {
        if (! resizable() || width <= 0 || height <= 0) return false;
        // The plug-in may change the size it is offered (adjust_size); it is given the one it
        // chose, and the frame takes that too.
        uint32_t w = (uint32_t) std::min (width, 8192), h = (uint32_t) std::min (height, 8192);
        if (gui->adjust_size != nullptr && ! gui->adjust_size (plugin, &w, &h))
        {
            w = (uint32_t) std::min (width, 8192);
            h = (uint32_t) std::min (height, 8192);
        }
        if (w == 0 || h == 0 || ! gui->set_size (plugin, w, h))
        {
            // Refused: it keeps the size it has, and the frame goes back to it.
            if (! gui->get_size (plugin, &w, &h) || w == 0 || h == 0) return false;
        }
        width = std::clamp ((int) w, 1, 8192);
        height = std::clamp ((int) h, 1, 8192);
        return true;
    }

private:
    const clap_plugin_t* plugin;
    const clap_plugin_gui_t* gui;
    const char* api;
    bool shown {};
};

const char* windowApi()
{
   #if defined (_WIN32)
    return CLAP_WINDOW_API_WIN32;
   #elif defined (__APPLE__)
    return CLAP_WINDOW_API_COCOA;
   #else
    return CLAP_WINDOW_API_X11;
   #endif
}

/** CLAP gives stop_processing, reset and an active plug-in's flush to the audio thread, which is
    whichever thread has the plug-in to itself for the call. The worker makes them from the
    message thread with its audio thread held out of process(), so for their length this thread
    is the one the plug-in is told is the audio thread. (A plug-in that checks its threads was
    told otherwise, and the strict ones stop the program for it.) */
struct ActingAudioThread
{
    explicit ActingAudioThread (Session& sessionToUse)
        : session (sessionToUse), previous (session.audioThread.exchange (std::this_thread::get_id())) {}
    ~ActingAudioThread() { session.audioThread.store (previous); }
    Session& session;
    const std::thread::id previous;
};

class ClapPlugin final : public HostedPlugin
{
public:
    ClapPlugin (std::unique_ptr<Session> s, std::string nameToUse, std::string vendorToUse)
        : session (std::move (s)), pluginName (std::move (nameToUse)), pluginVendor (std::move (vendorToUse)),
          inputs (*session, true), outputs (*session, false)
    {
        params = session->extension<clap_plugin_params_t> (CLAP_EXT_PARAMS);
        std::vector<HostedParameterInfo> list;
        if (params)
            for (uint32_t i = 0, n = params->count (plugin()); i < n; ++i)
            {
                clap_param_info_t p {};
                if (! params->get_info (plugin(), i, &p)) continue;
                infos.push_back (p);
                HostedParameterInfo item;
                item.id = std::to_string ((long long) p.id);
                item.name = std::string (p.name, strnlen (p.name, sizeof (p.name)));
                item.group = groupPathOf (p.module, sizeof (p.module));
                item.defaultValue = normalise (p, p.default_value);
                item.discrete = (p.flags & CLAP_PARAM_IS_STEPPED) != 0;
                item.steps = item.discrete ? (int) std::clamp (1.0 + p.max_value - p.min_value, 1.0, (double) INT_MAX) : 0x7fffffff;
                item.automatable = (p.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0
                                && (p.flags & CLAP_PARAM_IS_READONLY) == 0;
                item.hidden = (p.flags & CLAP_PARAM_IS_HIDDEN) != 0;
                list.push_back (std::move (item));
            }
        setParameterInfo (std::move (list));
        dirty = std::vector<std::atomic<bool>> (infos.size());
        refreshValues();
        if (const auto* ports = session->extension<clap_plugin_note_ports_t> (CLAP_EXT_NOTE_PORTS))
        {
            clap_note_port_info_t port {};
            if (ports->count (plugin(), true) && ports->get (plugin(), 0, true, &port)) dialect = port.supported_dialects;
            midiOut = ports->count (plugin(), false) > 0;
        }
        events.reserve (infos.size() + 8192);
    }

    ~ClapPlugin() override { release(); }

    const clap_plugin_t* plugin() const { return session->plugin; }

    std::string name() const override { return pluginName; }
    std::string vendor() const override { return pluginVendor; }
    std::string format() const override { return "CLAP"; }
    int totalInputs() const override { return inputs.total; }
    int totalOutputs() const override { return outputs.total; }
    bool acceptsMidi() const override { return dialect != 0; }
    bool producesMidi() const override { return midiOut; }
    int latencySamples() const override
    {
        if (const auto* latency = session->extension<clap_plugin_latency_t> (CLAP_EXT_LATENCY))
            return (int) latency->get (plugin());
        return 0;
    }
    double tailSeconds() const override
    {
        if (const auto* tail = session->extension<clap_plugin_tail_t> (CLAP_EXT_TAIL))
            return tail->get (plugin()) / std::max (1.0, currentRate);
        return 0;
    }
    bool supportsDouble() const override { return false; }
    bool hasEditor() const override
    {
        const auto* gui = session->extension<clap_plugin_gui_t> (CLAP_EXT_GUI);
        return gui && gui->is_api_supported (plugin(), windowApi(), false);
    }

    int numPrograms() override { return 1; }
    int currentProgram() override { return 0; }
    std::string programName (int) override { return {}; }
    void setCurrentProgram (int) override {}

    std::optional<std::string> noteName (int pitch, int channel) override
    {
        const auto* names = session->extension<clap_plugin_note_name_t> (CLAP_EXT_NOTE_NAME);
        if (! names) return std::nullopt;
        for (uint32_t i = 0, n = names->count (plugin()); i < n; ++i)
        {
            clap_note_name_t note {};
            if (names->get (plugin(), i, &note) && (note.key == -1 || note.key == pitch)
                && (note.channel == -1 || note.channel == channel - 1))
                return std::string (note.name, strnlen (note.name, sizeof (note.name)));
        }
        return std::nullopt;
    }

    void setValueFromHost (size_t index, float v) override
    {
        if (index >= infos.size() || (infos[index].flags & CLAP_PARAM_IS_READONLY)) return;
        storeValue (index, normalise (infos[index], raw (infos[index], std::clamp (v, 0.f, 1.f))));
        dirty[index] = true;
    }
    std::string valueText (size_t index, float v, int maximumLength) override
    {
        if (index >= infos.size()) return {};
        char text[256] {};
        if (params && params->value_to_text (plugin(), infos[index].id, raw (infos[index], v), text, sizeof (text)))
            return std::string (text).substr (0, (size_t) std::max (0, maximumLength));
        char fallback[64];
        std::snprintf (fallback, sizeof (fallback), "%.3f", raw (infos[index], v));
        return fallback;
    }
    float valueFromText (size_t index, const std::string& s) override
    {
        if (index >= infos.size()) return 0.0f;
        double value = 0.0;
        if (params && params->text_to_value (plugin(), infos[index].id, s.c_str(), &value))
            return normalise (infos[index], value);
        return normalise (infos[index], std::atof (s.c_str()));
    }

    bool getState (Bytes& dest) override
    {
        // The worker excludes processing during state capture. Deliver the last slider
        // edit even when the rack was saved before its next audio block.
        if (params)
        {
            collectParameters();
            const ActingAudioThread acting (*session);   // an active plug-in's flush is the audio thread's
            if (! events.empty()) params->flush (plugin(), &inEvents, &outEvents);
        }
        dest.clear();
        if (const auto* state = session->extension<clap_plugin_state_t> (CLAP_EXT_STATE))
        {
            clap_ostream_t stream { &dest, [] (const clap_ostream_t* s, const void* p, uint64_t size) -> int64_t
            {
                auto& out = *static_cast<Bytes*> (s->ctx);
                const auto* bytes = static_cast<const uint8_t*> (p);
                out.insert (out.end(), bytes, bytes + size);
                return (int64_t) size;
            } };
            return state->save (plugin(), &stream);
        }
        // No state extension: every parameter's id and value, four bytes each, little-endian.
        for (size_t i = 0; i < infos.size(); ++i)
        {
            putInt (dest, (uint32_t) infos[i].id);
            const auto v = getValue (i);
            uint32_t bits;
            std::memcpy (&bits, &v, 4);
            putInt (dest, bits);
        }
        return true;
    }

    bool setState (const uint8_t* data, size_t size) override
    {
        if (const auto* state = session->extension<clap_plugin_state_t> (CLAP_EXT_STATE))
        {
            struct Reader { const uint8_t* data; size_t size; size_t at; } reader { data, size, 0 };
            clap_istream_t stream { &reader, [] (const clap_istream_t* s, void* p, uint64_t n) -> int64_t
            {
                auto& r = *static_cast<Reader*> (s->ctx);
                const auto count = (size_t) std::min<uint64_t> (n, r.size - r.at);
                std::memcpy (p, r.data + r.at, count);
                r.at += count;
                return (int64_t) count;
            } };
            if (! state->load (plugin(), &stream)) return false;
            for (auto& d : dirty) d = false;
            refreshValues();
            return true;
        }
        for (size_t at = 0; at + 8 <= size; at += 8)
        {
            const auto id = (clap_id) getInt (data + at);
            const auto bits = getInt (data + at + 4);
            float v;
            std::memcpy (&v, &bits, 4);
            for (size_t i = 0; i < infos.size(); ++i)
                if (infos[i].id == id) { setValueFromHost (i, v); break; }
        }
        return true;
    }

    bool applyPresetFile (const fs::path& file) override
    {
        std::error_code error;
        const auto size = fs::file_size (file, error);
        if (error || size == 0 || size > 64ull * 1024 * 1024) return false;
        std::ifstream input (file, std::ios::binary);
        Bytes bytes ((size_t) size);
        if (! input.read (reinterpret_cast<char*> (bytes.data()), (std::streamsize) size)) return false;
        return setState (bytes.data(), bytes.size());
    }
    bool applyComponentState (const Bytes& component) override { return setState (component.data(), component.size()); }

    bool prepare (double rate, int block, bool) override
    {
        release();
        inputs.prepare (block);
        outputs.prepare (block);
        maxBlock = block;
        currentRate = rate;
        processDouble = false;
        active = plugin()->activate (plugin(), rate, 1, (uint32_t) block);
        return active;
    }
    void release() override
    {
        if (processing)
        {
            const ActingAudioThread acting (*session);
            plugin()->stop_processing (plugin());
        }
        if (active) plugin()->deactivate (plugin());
        processing = active = false;
    }
    void reset() override
    {
        if (! active) return;
        const ActingAudioThread acting (*session);
        plugin()->reset (plugin());
    }
    void setNonRealtime (bool offline) override
    {
        if (const auto* render = session->extension<clap_plugin_render_t> (CLAP_EXT_RENDER))
            render->set (plugin(), offline ? CLAP_RENDER_OFFLINE : CLAP_RENDER_REALTIME);
    }

    void idle() override
    {
        if (session->refresh.exchange (false)) refreshValues();
        if (! active && params && session->flush.exchange (false))
        {
            collectParameters();
            params->flush (plugin(), &inEvents, &outEvents);
        }
        if (session->callback.exchange (false)) plugin()->on_main_thread (plugin());
        if (const auto size = session->requestedSize.exchange (0); size != 0 && resizeRequest)
            resizeRequest ((int) (size >> 16), (int) (size & 65535));
    }

    // Not done in idle(): that runs beside process(), and this takes the plug-in and its buffers
    // away from it.
    bool restartWanted() override { return session->restart.exchange (false) && active; }
    bool restart() override { return prepare (currentRate, maxBlock, false); }
    bool latencyMayHaveChanged() override { return session->latencyDirty.exchange (false); }

    void process (ProcessCall& call) override
    {
        session->audioThread.store (std::this_thread::get_id());
        const int frames = call.frames;
        if (! active || frames > maxBlock || call.f32 == nullptr
            || (! processing && ! (processing = plugin()->start_processing (plugin()))))
        {
            for (int c = 0; c < call.channels; ++c) std::fill_n (call.f32[c], frames, 0.0f);
            if (call.midiOut) call.midiOut->clear();
            return;
        }
        inputs.clear (frames);
        outputs.clear (frames);
        for (int c = 0; c < std::min (call.channels, inputs.total); ++c)
            std::copy_n (call.f32[c], frames, inputs.samples[(size_t) c].data());
        collectParameters();
        for (const auto& change : call.parameters)
            if (change.index < infos.size() && events.size() < events.capacity())
            {
                const auto& p = infos[change.index];
                Event e {};
                e.param.header = { sizeof (e.param), (uint32_t) std::clamp ((int) change.sampleOffset, 0, std::max (0, frames - 1)),
                                   CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                e.param.param_id = p.id;
                e.param.cookie = p.cookie;
                e.param.note_id = e.param.port_index = e.param.channel = e.param.key = -1;
                e.param.value = raw (p, change.value);
                storeValue (change.index, change.value);
                events.push_back (e);
            }
        if (call.midiIn != nullptr)
            for (const auto meta : *call.midiIn)
            {
                if (events.size() == events.capacity() || ! dialect) break;
                Event e {};
                const auto t = (uint32_t) std::clamp (meta.time, 0, std::max (0, frames - 1));
                const auto kind = meta.data[0] & 0xf0;
                if (dialect & (CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE))
                {
                    if (meta.size <= 3)
                    {
                        e.midi.header = { sizeof (e.midi), t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
                        std::copy_n (meta.data, meta.size, e.midi.data);
                    }
                    else if (meta.data[0] == 0xf0)
                    {
                        e.sysex.header = { sizeof (e.sysex), t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI_SYSEX, 0 };
                        e.sysex.buffer = meta.data;
                        e.sysex.size = (uint32_t) meta.size;
                    }
                    else continue;
                }
                else if ((dialect & CLAP_NOTE_DIALECT_CLAP) && (kind == 0x90 || kind == 0x80) && meta.size == 3)
                {
                    e.note.header = { sizeof (e.note), t, CLAP_CORE_EVENT_SPACE_ID,
                        (uint16_t) (kind == 0x90 && meta.data[2] ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 };
                    e.note.note_id = -1;
                    e.note.port_index = 0;
                    e.note.channel = meta.data[0] & 15;
                    e.note.key = meta.data[1];
                    e.note.velocity = meta.data[2] / 127.0;
                }
                else if ((dialect & CLAP_NOTE_DIALECT_CLAP) && kind == 0xb0 && meta.size == 3 && (meta.data[1] == 120 || meta.data[1] == 123))
                {
                    e.note.header = { sizeof (e.note), t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_CHOKE, 0 };
                    e.note.note_id = e.note.key = -1;
                    e.note.port_index = 0;
                    e.note.channel = meta.data[0] & 15;
                }
                else continue;
                events.push_back (e);
            }
        // In time order, which CLAP requires: an insertion sort, as the list is nearly sorted
        // already and must not allocate here.
        for (size_t i = 1; i < events.size(); ++i)
            for (size_t j = i; j > 0 && events[j - 1].header.time > events[j].header.time; --j)
                std::swap (events[j - 1], events[j]);

        outgoing = call.midiOut;
        if (outgoing) outgoing->clear();
        clap_process_t process {};
        clap_event_transport_t transport {};
        transport.header = { sizeof (transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
        const auto& t = call.transport;
        if (t.playing) transport.flags |= CLAP_TRANSPORT_IS_PLAYING;
        if (t.recording) transport.flags |= CLAP_TRANSPORT_IS_RECORDING;
        if (t.looping) transport.flags |= CLAP_TRANSPORT_IS_LOOP_ACTIVE;
        if (t.hasBpm)
        {
            transport.flags |= CLAP_TRANSPORT_HAS_TEMPO;
            transport.tempo = t.bpm;
        }
        if (t.hasPpq)
        {
            transport.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
            transport.song_pos_beats = (clap_beattime) std::llround (t.ppqPosition * CLAP_BEATTIME_FACTOR);
        }
        if (t.hasTimeSignature)
        {
            transport.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
            transport.tsig_num = (uint16_t) t.timeSigNumerator;
            transport.tsig_denom = (uint16_t) t.timeSigDenominator;
        }
        if (t.hasSamplePosition && currentRate > 0)
        {
            transport.flags |= CLAP_TRANSPORT_HAS_SECONDS_TIMELINE;
            transport.song_pos_seconds = (clap_sectime) std::llround (t.samplePosition / currentRate * CLAP_SECTIME_FACTOR);
        }
        process.transport = &transport;
        process.steady_time = steadyTime;
        process.frames_count = (uint32_t) frames;
        process.audio_inputs = inputs.buffers.data();
        process.audio_inputs_count = (uint32_t) inputs.buffers.size();
        process.audio_outputs = outputs.buffers.data();
        process.audio_outputs_count = (uint32_t) outputs.buffers.size();
        process.in_events = &inEvents;
        process.out_events = &outEvents;
        const auto status = plugin()->process (plugin(), &process);
        steadyTime += frames;
        for (int c = 0; c < call.channels; ++c)
        {
            if (status != CLAP_PROCESS_ERROR && c < outputs.total)
                std::copy_n (outputs.samples[(size_t) c].data(), frames, call.f32[c]);
            else
                std::fill_n (call.f32[c], frames, 0.0f);
        }
        events.clear();
        outgoing = nullptr;
    }

    std::unique_ptr<HostedEditor> createEditor (std::function<void (int, int)> resized) override
    {
        const auto* gui = session->extension<clap_plugin_gui_t> (CLAP_EXT_GUI);
        if (! hasEditor() || ! gui->create (plugin(), windowApi(), false))
            return {};
        auto editor = std::make_unique<ClapEditor> (plugin(), gui, windowApi());
        auto* raw = editor.get();
        resizeRequest = [raw, resized, alive = std::weak_ptr<bool> (editor->alive)] (int w, int h)
        {
            const auto live = alive.lock();
            if (! live || ! *live) return;
            raw->setSize (w, h);
            if (resized) resized (w, h);
        };
        return editor;
    }

private:
    static float normalise (const clap_param_info_t& info, double v)
    {
        return info.max_value > info.min_value ? (float) std::clamp ((v - info.min_value) / (info.max_value - info.min_value), 0.0, 1.0) : 0;
    }
    static double raw (const clap_param_info_t& info, float v)
    {
        const auto r = info.min_value + v * (info.max_value - info.min_value);
        return info.flags & CLAP_PARAM_IS_STEPPED ? std::round (r) : r;
    }
    static void putInt (Bytes& out, uint32_t v)
    {
        for (int shift = 0; shift < 32; shift += 8) out.push_back ((uint8_t) (v >> shift));
    }
    static uint32_t getInt (const uint8_t* in)
    {
        return (uint32_t) in[0] | ((uint32_t) in[1] << 8) | ((uint32_t) in[2] << 16) | ((uint32_t) in[3] << 24);
    }

    void refreshValues()
    {
        if (! params) return;
        for (size_t i = 0; i < infos.size(); ++i)
        {
            double value;
            if (params->get_value (plugin(), infos[i].id, &value))
                storeValue (i, normalise (infos[i], value));
        }
    }

    void collectParameters()
    {
        events.clear();
        for (size_t i = 0; i < infos.size(); ++i)
            if (dirty[i].exchange (false))
            {
                Event e {};
                e.param.header = { sizeof (e.param), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                e.param.param_id = infos[i].id;
                e.param.cookie = infos[i].cookie;
                e.param.note_id = e.param.port_index = e.param.channel = e.param.key = -1;
                e.param.value = raw (infos[i], getValue (i));
                events.push_back (e);
            }
    }

    bool outputEvent (const clap_event_header_t& h)
    {
        if (h.space_id != CLAP_CORE_EVENT_SPACE_ID) return false;
        if ((h.type == CLAP_EVENT_PARAM_GESTURE_BEGIN || h.type == CLAP_EVENT_PARAM_GESTURE_END)
            && h.size >= sizeof (clap_event_param_gesture_t))
        {
            const auto id = reinterpret_cast<const clap_event_param_gesture_t&> (h).param_id;
            for (size_t i = 0; i < infos.size(); ++i)
                if (infos[i].id == id)
                {
                    storeGesture (i, h.type == CLAP_EVENT_PARAM_GESTURE_BEGIN);
                    return true;
                }
            return false;
        }
        if (h.type == CLAP_EVENT_PARAM_VALUE && h.size >= sizeof (clap_event_param_value_t))
        {
            const auto& e = reinterpret_cast<const clap_event_param_value_t&> (h);
            for (size_t i = 0; i < infos.size(); ++i)
                if (infos[i].id == e.param_id) { storeValue (i, normalise (infos[i], e.value)); return true; }
        }
        if (outgoing == nullptr) return false;
        if (h.type == CLAP_EVENT_MIDI_SYSEX && h.size >= sizeof (clap_event_midi_sysex_t))
        {
            const auto& e = reinterpret_cast<const clap_event_midi_sysex_t&> (h);
            if (! e.buffer || e.size > 65536) return false;
            return outgoing->add ((int) h.time, e.buffer, (int) e.size);
        }
        if (h.type == CLAP_EVENT_MIDI && h.size >= sizeof (clap_event_midi_t))
        {
            const auto& e = reinterpret_cast<const clap_event_midi_t&> (h);
            return outgoing->add ((int) h.time, e.data[0], e.data[1], e.data[2]);
        }
        if ((h.type == CLAP_EVENT_NOTE_ON || h.type == CLAP_EVENT_NOTE_OFF) && h.size >= sizeof (clap_event_note_t))
        {
            const auto& e = reinterpret_cast<const clap_event_note_t&> (h);
            if (e.channel < 0 || e.channel > 15 || e.key < 0 || e.key > 127) return false;
            const auto velocity = (uint8_t) std::clamp ((int) std::lround (e.velocity * 127.0), 0, 127);
            return h.type == CLAP_EVENT_NOTE_ON
                ? outgoing->add ((int) h.time, (uint8_t) (0x90 | e.channel), (uint8_t) e.key, std::max<uint8_t> (1, velocity))
                : outgoing->add ((int) h.time, (uint8_t) (0x80 | e.channel), (uint8_t) e.key, velocity);
        }
        return false;
    }

    std::unique_ptr<Session> session;
    std::string pluginName, pluginVendor;
    Ports inputs, outputs;
    const clap_plugin_params_t* params {};
    std::vector<clap_param_info_t> infos;
    std::vector<std::atomic<bool>> dirty;
    std::vector<Event> events;
    cr::MidiEvents* outgoing = nullptr;
    std::function<void (int, int)> resizeRequest;
    uint32_t dialect {};
    bool midiOut {}, active {}, processing {};
    int maxBlock {};
    int64_t steadyTime {};
    clap_input_events_t inEvents { this,
        [] (const clap_input_events_t* l) { return (uint32_t) static_cast<const ClapPlugin*> (l->ctx)->events.size(); },
        [] (const clap_input_events_t* l, uint32_t i) { return &static_cast<const ClapPlugin*> (l->ctx)->events[i].header; } };
    clap_output_events_t outEvents { this, [] (const clap_output_events_t* l, const clap_event_header_t* e)
        { return e && static_cast<ClapPlugin*> (l->ctx)->outputEvent (*e); } };
};
}

std::vector<ScannedClass> scanClapModule (const fs::path& file, std::string& error)
{
    std::vector<ScannedClass> found;
    try
    {
        Module module (file);
        if (! module.factory) return found;
        for (uint32_t i = 0, n = module.factory->get_plugin_count (module.factory); i < n; ++i)
        {
            const auto* entry = module.factory->get_plugin_descriptor (module.factory, i);
            if (! entry || ! entry->id || ! entry->name || ! clap_version_is_compatible (entry->clap_version)) continue;
            auto& item = found.emplace_back();
            item.format = "CLAP";
            item.classId = entry->id;
            item.file = utf8OfPath (file);
            item.name = entry->name;
            item.vendor = entry->vendor ? entry->vendor : "";
            item.version = entry->version ? entry->version : "";
            for (auto f = entry->features; f && *f; ++f)
                if (std::strcmp (*f, CLAP_PLUGIN_FEATURE_INSTRUMENT) == 0) item.isInstrument = true;
            // Its features in the shape VST3 gives sub-categories ("Fx|reverb|stereo"), so the
            // page can sort effects by kind whatever their format.
            item.category = item.isInstrument ? "Instrument" : "Fx";
            for (auto f = entry->features; f && *f; ++f)
                if (std::strcmp (*f, CLAP_PLUGIN_FEATURE_INSTRUMENT) != 0) item.category += std::string ("|") + *f;
            // ported: the old framework's hash of the id; FNV-1a's low 32 bits now (identity is
            // the id itself, ceClapId; this number only fills the attribute).
            std::uint64_t hash = 14695981039346656037ull;
            for (const auto c : item.classId) { hash ^= (std::uint8_t) c; hash *= 1099511628211ull; }
            item.uniqueId = (std::uint32_t) hash;
            // Channel counts: the plug-in's ports, made briefly as the live worker will.
            try
            {
                Session session (file, item.classId);
                item.numInputs = Ports (session, true).total;
                item.numOutputs = Ports (session, false).total;
            }
            catch (const std::exception&) {}
        }
    }
    catch (const std::exception& e)
    {
        error = e.what();
    }
    return found;
}

std::unique_ptr<HostedPlugin> loadClap (const fs::path& file, const std::string& id, std::string& error)
{
    try
    {
        auto session = std::make_unique<Session> (file, id);
        const auto* descriptor = session->plugin->desc;
        const std::string name = descriptor && descriptor->name ? descriptor->name : id;
        const std::string vendor = descriptor && descriptor->vendor ? descriptor->vendor : "";
        return std::make_unique<ClapPlugin> (std::move (session), name, vendor);
    }
    catch (const std::exception& e)
    {
        error = e.what();
        return {};
    }
}

} // namespace conspire::host::worker
