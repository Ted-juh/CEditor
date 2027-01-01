// The component, processor and controller in one: VST3's calls in, the CLAP plug-in's calls out.
#include "Vst3.h"
#include <pluginterfaces/vst/vstspeaker.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace vst3
{
namespace
{
using Guard = std::lock_guard<std::recursive_mutex>;

int64_t milliseconds()
{
    return std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A host that stopped calling process() for this long no longer delivers the plug-in's edits.
constexpr int64_t quietBlocks = 100;

thread_local bool onAudioThread = false;
struct AudioScope
{
    AudioScope() { onAudioThread = true; }
    ~AudioScope() { onAudioThread = false; }
};

uint32_t channelsOf (Vst::SpeakerArrangement a) { return uint32_t (std::popcount (uint64_t (a))); }

Vst::SpeakerArrangement arrangementFor (uint32_t channels)
{
    if (channels == 1) return Vst::SpeakerArr::kMono;
    if (channels == 2) return Vst::SpeakerArr::kStereo;
    return channels >= 64 ? ~Vst::SpeakerArrangement (0) : (Vst::SpeakerArrangement (1) << channels) - 1;
}

const char* windowApi()
{
#ifdef _WIN32
    return CLAP_WINDOW_API_WIN32;
#elif defined(__APPLE__)
    return CLAP_WINDOW_API_COCOA;
#else
    return CLAP_WINDOW_API_X11;
#endif
}

uint8_t seven (double normalized) { return uint8_t (std::lround (std::clamp (normalized, 0.0, 1.0) * 127)); }

// One MIDI 1.0 message as the VST3 event that carries it out of a plug-in. VST3 has no raw MIDI:
// notes and poly pressure have events of their own, the rest travels as a legacy controller.
bool midiToEvent (const uint8_t* m, Vst::Event& e)
{
    const int status = m[0] & 0xf0, channel = m[0] & 0x0f;
    auto cc = [&] (uint8 number, uint8_t value, uint8_t value2 = 0)
    {
        e.type = Vst::Event::kLegacyMIDICCOutEvent;
        e.midiCCOut = { number, int8 (channel), int8 (value & 0x7f), int8 (value2 & 0x7f) };
        return true;
    };
    switch (status)
    {
        case 0x80: case 0x90:
            if (status == 0x90 && m[2])
            {
                e.type = Vst::Event::kNoteOnEvent;
                e.noteOn = { int16 (channel), int16 (m[1] & 0x7f), 0.f, float (m[2] & 0x7f) / 127.f, 0, -1 };
            }
            else
            {
                e.type = Vst::Event::kNoteOffEvent;
                e.noteOff = { int16 (channel), int16 (m[1] & 0x7f), float (m[2] & 0x7f) / 127.f, -1, 0.f };
            }
            return true;
        case 0xa0:
            e.type = Vst::Event::kPolyPressureEvent;
            e.polyPressure = { int16 (channel), int16 (m[1] & 0x7f), float (m[2] & 0x7f) / 127.f, -1 };
            return true;
        case 0xb0: return cc (uint8 (m[1] & 0x7f), m[2]);
        case 0xc0: return cc (Vst::kCtrlProgramChange, m[1]);
        case 0xd0: return cc (Vst::kAfterTouch, m[1]);
        case 0xe0: return cc (Vst::kPitchBend, m[1], m[2]);
        default: break;
    }
    if (m[0] == 0xf1)
    {
        e.type = Vst::Event::kLegacyMIDICCOutEvent;
        e.midiCCOut = { Vst::kCtrlQuarterFrame, 0, int8 (m[1] & 0x7f), 0 };
        return true;
    }
    return false;
}
}

Plugin::Plugin (const clap_plugin_descriptor_t& d) : desc (d)
{
    host = { CLAP_VERSION, this, "CONspire VST3", "Modus Operandi", "https://github.com/Ted-juh/CEditor", "1",
             hostExtension,
             [] (const clap_host_t* h)
             {
                 // CLAP restarts a plug-in to take a new latency; VST3 has a word of its own for
                 // that, and its "reload" has the host unload the whole plug-in.
                 auto& self = from (h);
                 const bool retimed = self.active && self.latency && self.mainLoop && self.mainLoop->isMain()
                                   && self.latency->get (self.plugin) != self.reportedLatency.load();
                 self.restart (retimed ? Vst::kLatencyChanged : Vst::kReloadComponent);
             },
             [] (const clap_host_t* h)
             {
                 // Kept until a block or a flush on the main thread serves it: the host may stop
                 // calling process() at any moment, the next block included.
                 auto& self = from (h);
                 self.flushPending.store (true);
                 if (self.mainLoop) self.mainLoop->post();
             },
             [] (const clap_host_t* h)
             {
                 auto& self = from (h);
                 self.callbackPending.store (true);
                 if (self.mainLoop) self.mainLoop->post();
             } };
    edits = std::make_unique<Edit[]> (editCapacity);
}

Plugin::~Plugin()
{
    if (initialised)
    {
        initialised = 1;
        terminate();
    }
}

tresult PLUGIN_API Plugin::queryInterface (const TUID wanted, void** obj)
{
    if (!obj) return kInvalidArgument;
    void* result = nullptr;
    if (same (wanted, FUnknown_iid) || same (wanted, IPluginBase_iid) || same (wanted, Vst::IComponent_iid))
        result = static_cast<Vst::IComponent*> (this);
    else if (same (wanted, Vst::IAudioProcessor_iid)) result = static_cast<Vst::IAudioProcessor*> (this);
    else if (same (wanted, Vst::IEditController_iid)) result = static_cast<Vst::IEditController*> (this);
    else if (same (wanted, Vst::IMidiMapping_iid) && midiMapping) result = static_cast<Vst::IMidiMapping*> (this);
    else if (same (wanted, Vst::IProcessContextRequirements_iid)) result = static_cast<Vst::IProcessContextRequirements*> (this);
    *obj = result;
    if (!result) return kNoInterface;
    addRef();
    return kResultOk;
}

// ---- Life ---------------------------------------------------------------------------------------

tresult PLUGIN_API Plugin::initialize (FUnknown* hostContext)
{
    Guard guard (lock);
    // The host may initialise the controller face of this object as well as the component face.
    if (initialised++) return kResultOk;
    context = hostContext;
    if (context) context->addRef();
    mainLoop = std::make_unique<Loop> (*this);
#ifdef __linux__
    void* runLoop = nullptr;
    if (context && context->queryInterface (Linux::IRunLoop_iid, &runLoop) == kResultOk && runLoop)
    {
        mainLoop->useHostLoop (static_cast<Linux::IRunLoop*> (runLoop));
        static_cast<Linux::IRunLoop*> (runLoop)->release();
    }
#endif
    if (createPlugin()) return kResultOk;
    initialised = 1;
    terminate();
    return kResultFalse;
}

tresult PLUGIN_API Plugin::terminate()
{
    Guard guard (lock);
    if (!initialised || --initialised) return kResultOk;
    destroyPlugin();
    retryTimer = 0;
    held.clear();
    mainLoop.reset();
    if (handler2) handler2->release();
    if (handler) handler->release();
    if (context) context->release();
    handler2 = nullptr;
    handler = nullptr;
    context = nullptr;
    return kResultOk;
}

bool Plugin::createPlugin()
{
    auto* factory = static_cast<const clap_plugin_factory_t*> (clap_entry.get_factory (CLAP_PLUGIN_FACTORY_ID));
    plugin = factory ? factory->create_plugin (factory, &host, desc.id) : nullptr;
    if (!plugin) return false;
    if (!plugin->init (plugin))
    {
        plugin->destroy (plugin);
        plugin = nullptr;
        return false;
    }
    auto ext = [&] (const char* id) { return plugin->get_extension (plugin, id); };
    params = static_cast<const clap_plugin_params_t*> (ext (CLAP_EXT_PARAMS));
    state = static_cast<const clap_plugin_state_t*> (ext (CLAP_EXT_STATE));
    gui = static_cast<const clap_plugin_gui_t*> (ext (CLAP_EXT_GUI));
    latency = static_cast<const clap_plugin_latency_t*> (ext (CLAP_EXT_LATENCY));
    tail = static_cast<const clap_plugin_tail_t*> (ext (CLAP_EXT_TAIL));
    timers = static_cast<const clap_plugin_timer_support_t*> (ext (CLAP_EXT_TIMER_SUPPORT));
    descriptors = static_cast<const clap_plugin_posix_fd_support_t*> (ext (CLAP_EXT_POSIX_FD_SUPPORT));
    readPorts();
    readParams();
    return true;
}

void Plugin::destroyPlugin()
{
    if (!plugin) return;
    if (active) setActive (false);
    if (view) view->shutdown();
    view = nullptr;
    plugin->destroy (plugin);
    plugin = nullptr;
    params = nullptr;
    state = nullptr;
    gui = nullptr;
    latency = nullptr;
    tail = nullptr;
    timers = nullptr;
    descriptors = nullptr;
    list.clear();
    byId.clear();
    audioIn.clear();
    audioOut.clear();
    notesIn.clear();
    notesOut.clear();
    midiMapping = false;
}

void Plugin::readPorts()
{
    audioIn.clear();
    audioOut.clear();
    if (auto* ports = static_cast<const clap_plugin_audio_ports_t*> (plugin->get_extension (plugin, CLAP_EXT_AUDIO_PORTS)))
        for (bool input : { true, false })
            for (uint32_t i = 0, n = ports->count (plugin, input); i < n; ++i)
            {
                clap_audio_port_info_t info {};
                if (!ports->get (plugin, i, input, &info)) continue;
                Bus bus;
                bus.name = info.name;
                bus.channels = info.channel_count;
                bus.main = info.flags & CLAP_AUDIO_PORT_IS_MAIN;
                (input ? audioIn : audioOut).push_back (std::move (bus));
            }
    notesIn.clear();
    notesOut.clear();
    if (auto* ports = static_cast<const clap_plugin_note_ports_t*> (plugin->get_extension (plugin, CLAP_EXT_NOTE_PORTS)))
        for (bool input : { true, false })
            for (uint32_t i = 0, n = ports->count (plugin, input); i < n; ++i)
            {
                clap_note_port_info_t info {};
                if (!ports->get (plugin, i, input, &info)) continue;
                NotePort port;
                port.name = info.name;
                port.midi = info.supported_dialects & CLAP_NOTE_DIALECT_MIDI;
                port.notes = info.supported_dialects & CLAP_NOTE_DIALECT_CLAP;
                port.preferNotes = port.notes && (info.preferred_dialect == CLAP_NOTE_DIALECT_CLAP || !port.midi);
                (input ? notesIn : notesOut).push_back (std::move (port));
            }
    // VST3 hands a plug-in no controllers, pressure or bend as events: a host turns them into
    // parameters through IMidiMapping, and process() turns those back into MIDI.
    midiMapping = !notesIn.empty() && notesIn[0].midi;
}

void Plugin::readParams()
{
    list.clear();
    byId.clear();
    for (uint32_t i = 0, n = params ? params->count (plugin) : 0; i < n; ++i)
    {
        auto param = std::make_unique<Param>();
        if (!params->get_info (plugin, i, &param->info) || byId.contains (param->info.id)) continue;
        byId[param->info.id] = param.get();
        list.push_back (std::move (param));
    }
    // The controller parameters live in a block of ids no CLAP parameter uses.
    constexpr Vst::ParamID span = 16 * midiControllers;
    midiBase = 0x7fff0000;
    for (bool clash = true; clash && midiBase > span;)
    {
        clash = std::any_of (list.begin(), list.end(), [&] (auto& p) { return p->info.id >= midiBase && p->info.id < midiBase + span; });
        if (clash) midiBase -= 0x10000;
    }
    readValues();
}

void Plugin::readValues()
{
    for (auto& p : list)
    {
        double value = p->info.default_value;
        if (params->get_value (plugin, p->info.id, &value)) p->normalized = toNormalized (*p, value);
    }
}

Plugin::Param* Plugin::find (Vst::ParamID id)
{
    auto it = byId.find (id);
    return it == byId.end() ? nullptr : it->second;
}

double Plugin::toNormalized (const Param& p, double plain) const
{
    const double range = p.info.max_value - p.info.min_value;
    if (!(range > 0) || !std::isfinite (plain)) return 0;
    return std::clamp ((plain - p.info.min_value) / range, 0.0, 1.0);
}

double Plugin::toPlain (const Param& p, double normalized) const
{
    const double range = p.info.max_value - p.info.min_value;
    normalized = std::isfinite (normalized) ? std::clamp (normalized, 0.0, 1.0) : 0;
    if (p.info.flags & CLAP_PARAM_IS_STEPPED) return p.info.min_value + std::round (normalized * range);
    return p.info.min_value + normalized * range;
}

bool Plugin::midiParam (Vst::ParamID id, int& channel, int& controller) const
{
    if (!midiMapping || id < midiBase || id >= midiBase + 16 * midiControllers) return false;
    channel = int ((id - midiBase) / midiControllers);
    controller = int ((id - midiBase) % midiControllers);
    return true;
}

void Plugin::restart (int32 flags)
{
    restartPending.fetch_or (flags);
    if (mainLoop) mainLoop->post();
}

// ---- Main thread --------------------------------------------------------------------------------

void Plugin::pump()
{
    Guard guard (lock);
    if (!plugin) return;
    if (callbackPending.exchange (false)) plugin->on_main_thread (plugin);
    if (flushPending.load() && !flushOnMain()) flushLater();
    if (mainLoop->onHostThread()) deliverHost();
}

// What the host hears, on its own thread only. A Linux host that lent us no run loop hears it when
// it next calls in there (catchUp): our stand-in thread may not call it.
void Plugin::deliverHost()
{
    collectEdits();
    auto out = std::move (held);
    held.clear();
    for (const auto& edit : out) send (edit);
    if (auto size = pendingResize.exchange (0); size && view) view->requestResize (uint32_t (size >> 32), uint32_t (size));
    if (dirtyPending.exchange (false) && handler2) handler2->setDirty (true);
    if (auto flags = restartPending.exchange (0); flags && handler) handler->restartComponent (flags);
}

void Plugin::catchUp()
{
    Guard guard (lock);
    if (plugin && mainLoop && mainLoop->onHostThread()) deliverHost();
}

void Plugin::timer (clap_id id)
{
    Guard guard (lock);
    if (!plugin) return;
    if (retryTimer && id == retryTimer)
    {
        if (flushPending.load() && !flushOnMain()) return;
        mainLoop->removeTimer (retryTimer);
        retryTimer = 0;
        if (mainLoop->onHostThread()) deliverHost();
        return;
    }
    if (timers) timers->on_timer (plugin, id);
}

// A flush the last block was too recent for: try again until a block or a quiet spell serves it.
void Plugin::flushLater()
{
    if (retryTimer || !mainLoop) return;
    if (!mainLoop->addTimer (uint32_t (quietBlocks / 2), retryTimer)) retryTimer = 0;
}

void Plugin::fdReady (int fd, clap_posix_fd_flags_t flags)
{
    Guard guard (lock);
    if (plugin && descriptors) descriptors->on_fd (plugin, fd, flags);
}

void Plugin::send (const Edit& edit)
{
    auto* p = find (edit.id);
    if (!p) return;
    const Vst::ParamID id = edit.id;
    if (edit.type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
    {
        if (editing.insert (id).second && handler) handler->beginEdit (id);
    }
    else if (edit.type == CLAP_EVENT_PARAM_GESTURE_END)
    {
        if (editing.erase (id) && handler) handler->endEdit (id);
    }
    else
    {
        const double normalized = toNormalized (*p, edit.value);
        p->normalized = normalized;
        if (!handler) return;
        // VST3 takes a value only inside an edit; an edit the plug-in made without a gesture is one.
        const bool open = editing.contains (id);
        if (!open) handler->beginEdit (id);
        p->returns.sent (normalized, milliseconds());
        handler->performEdit (id, normalized);
        if (!open) handler->endEdit (id);
    }
}

// The audio thread's edits join the held ones in the order they were made (main lock).
void Plugin::collectEdits()
{
    for (auto read = editRead.load (std::memory_order_relaxed); read != editWrite.load (std::memory_order_acquire); ++read)
    {
        held.push_back (edits[read % editCapacity]);
        editRead.store (read + 1, std::memory_order_release);
    }
}

bool Plugin::beginExclusive (bool wait)
{
    while (exclusive.test_and_set (std::memory_order_acquire))
    {
        if (!wait) return false;
        std::this_thread::yield();
    }
    return true;
}

// The plug-in asked to send its edits and the host is not calling process(): flush here. CLAP has
// an active plug-in flushed on the audio thread; a host that stopped processing has none, so the
// main thread takes its place, never at the same time as process(). False: not now, try later.
// The edits are only collected here; the host hears them after process() may run again.
bool Plugin::flushOnMain()
{
    if (!params)
    {
        flushPending.store (false);
        return true;
    }
    if (processing.load() && milliseconds() - lastBlock.load() < quietBlocks) return false;
    if (!beginExclusive (false)) return false;
    flushPending.store (false);
    collectEdits();
    clap_input_events_t in { this, [] (const clap_input_events_t*) -> uint32_t { return 0; },
                             [] (const clap_input_events_t*, uint32_t) -> const clap_event_header_t* { return nullptr; } };
    clap_output_events_t out { this, [] (const clap_output_events_t* list, const clap_event_header_t* h)
    {
        return static_cast<Plugin*> (list->ctx)->mainOutput (h);
    } };
    params->flush (plugin, &in, &out);
    endExclusive();
    return true;
}

bool Plugin::mainOutput (const clap_event_header_t* h)
{
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return true;
    if (h->type == CLAP_EVENT_PARAM_VALUE && h->size >= sizeof (clap_event_param_value_t))
    {
        auto& e = *reinterpret_cast<const clap_event_param_value_t*> (h);
        held.push_back ({ CLAP_EVENT_PARAM_VALUE, e.param_id, e.value });
        return true;
    }
    if ((h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN || h->type == CLAP_EVENT_PARAM_GESTURE_END)
        && h->size >= sizeof (clap_event_param_gesture_t))
    {
        held.push_back ({ h->type, reinterpret_cast<const clap_event_param_gesture_t*> (h)->param_id, 0 });
        return true;
    }
    // MIDI needs a block to travel in; refusing it keeps it in the plug-in for the next one.
    return h->type != CLAP_EVENT_MIDI && h->type != CLAP_EVENT_MIDI_SYSEX && h->type != CLAP_EVENT_NOTE_ON
        && h->type != CLAP_EVENT_NOTE_OFF;
}

// ---- Host extensions ----------------------------------------------------------------------------

const void* CLAP_ABI Plugin::hostExtension (const clap_host_t*, const char* id)
{
    static const clap_host_params_t hostParams {
        [] (const clap_host_t* h, clap_param_rescan_flags flags)
        {
            auto& self = from (h);
            Guard guard (self.lock);
            if (!self.plugin || !self.params) return;
            if (flags & CLAP_PARAM_RESCAN_ALL)
            {
                if (self.active) return; // CLAP allows a new parameter list only while inactive
                self.readParams();
                self.restart (Vst::kReloadComponent);
                return;
            }
            if (flags & (CLAP_PARAM_RESCAN_INFO | CLAP_PARAM_RESCAN_TEXT))
            {
                for (uint32_t i = 0, n = self.params->count (self.plugin); i < n; ++i)
                {
                    clap_param_info_t info {};
                    if (!self.params->get_info (self.plugin, i, &info)) continue;
                    if (auto* p = self.find (info.id))
                    {
                        std::memcpy (p->info.name, info.name, sizeof info.name);
                        std::memcpy (p->info.module, info.module, sizeof info.module);
                    }
                }
                self.restart (Vst::kParamTitlesChanged);
            }
            if (flags & CLAP_PARAM_RESCAN_VALUES)
            {
                self.readValues();
                self.restart (Vst::kParamValuesChanged);
            }
        },
        [] (const clap_host_t*, clap_id, clap_param_clear_flags) {},
        [] (const clap_host_t* h) { from (h).host.request_process (h); }
    };
    static const clap_host_state_t hostState {
        [] (const clap_host_t* h)
        {
            auto& self = from (h);
            self.dirtyPending.store (true);
            if (self.mainLoop) self.mainLoop->post();
        }
    };
    static const clap_host_gui_t hostGui {
        [] (const clap_host_t*) {},
        [] (const clap_host_t* h, uint32_t width, uint32_t height)
        {
            auto& self = from (h);
            if (!self.view || !self.mainLoop) return false;
            if (self.mainLoop->onHostThread())
            {
                Guard guard (self.lock);
                return self.view->requestResize (width, height);
            }
            self.pendingResize.store (uint64_t (width) << 32 | height);
            self.mainLoop->post();
            return true;
        },
        [] (const clap_host_t*) { return false; },
        [] (const clap_host_t*) { return false; },
        [] (const clap_host_t*, bool) {}
    };
    static const clap_host_timer_support_t hostTimers {
        [] (const clap_host_t* h, uint32_t period, clap_id* timer)
        {
            auto& self = from (h);
            return self.mainLoop && timer && self.mainLoop->addTimer (period, *timer);
        },
        [] (const clap_host_t* h, clap_id timer)
        {
            auto& self = from (h);
            return self.mainLoop && self.mainLoop->removeTimer (timer);
        }
    };
    static const clap_host_posix_fd_support_t hostDescriptors {
        [] (const clap_host_t* h, int fd, clap_posix_fd_flags_t flags) { auto& l = from (h).mainLoop; return l && l->addDescriptor (fd, flags); },
        [] (const clap_host_t* h, int fd, clap_posix_fd_flags_t flags) { auto& l = from (h).mainLoop; return l && l->modifyDescriptor (fd, flags); },
        [] (const clap_host_t* h, int fd) { auto& l = from (h).mainLoop; return l && l->removeDescriptor (fd); }
    };
    static const clap_host_latency_t hostLatency { [] (const clap_host_t* h) { from (h).restart (Vst::kLatencyChanged); } };
    // VST3 reads the tail when the plug-in is activated; there is nothing to tell it in between.
    static const clap_host_tail_t hostTail { [] (const clap_host_t*) {} };
    static const clap_host_thread_check_t hostThreads {
        [] (const clap_host_t* h) { auto& l = from (h).mainLoop; return l && l->isMain(); },
        [] (const clap_host_t*) { return onAudioThread; }
    };
    static const clap_host_log_t hostLog {
        [] (const clap_host_t*, clap_log_severity severity, const char* message)
        {
            if (severity >= CLAP_LOG_WARNING) std::fprintf (stderr, "[vst3] %s\n", message ? message : "");
        }
    };
    static const clap_host_audio_ports_t hostAudioPorts {
        [] (const clap_host_t*, uint32_t) { return false; },
        [] (const clap_host_t* h, uint32_t) { from (h).restart (Vst::kIoChanged); }
    };
    static const clap_host_note_ports_t hostNotePorts {
        [] (const clap_host_t*) -> uint32_t { return CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI; },
        [] (const clap_host_t* h, uint32_t) { from (h).restart (Vst::kIoChanged); }
    };
    if (!id) return nullptr;
    if (!std::strcmp (id, CLAP_EXT_PARAMS)) return &hostParams;
    if (!std::strcmp (id, CLAP_EXT_STATE)) return &hostState;
    if (!std::strcmp (id, CLAP_EXT_GUI)) return &hostGui;
    if (!std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &hostTimers;
#ifdef __linux__
    if (!std::strcmp (id, CLAP_EXT_POSIX_FD_SUPPORT)) return &hostDescriptors;
#else
    (void) hostDescriptors;
#endif
    if (!std::strcmp (id, CLAP_EXT_LATENCY)) return &hostLatency;
    if (!std::strcmp (id, CLAP_EXT_TAIL)) return &hostTail;
    if (!std::strcmp (id, CLAP_EXT_THREAD_CHECK)) return &hostThreads;
    if (!std::strcmp (id, CLAP_EXT_LOG)) return &hostLog;
    if (!std::strcmp (id, CLAP_EXT_AUDIO_PORTS)) return &hostAudioPorts;
    if (!std::strcmp (id, CLAP_EXT_NOTE_PORTS)) return &hostNotePorts;
    return nullptr;
}

// ---- IComponent ---------------------------------------------------------------------------------

int32 PLUGIN_API Plugin::getBusCount (Vst::MediaType type, Vst::BusDirection dir)
{
    if (type == Vst::kAudio) return int32 ((dir == Vst::kInput ? audioIn : audioOut).size());
    if (type == Vst::kEvent) return int32 ((dir == Vst::kInput ? notesIn : notesOut).size());
    return 0;
}

tresult PLUGIN_API Plugin::getBusInfo (Vst::MediaType type, Vst::BusDirection dir, int32 index, Vst::BusInfo& bus)
{
    if (index < 0 || index >= getBusCount (type, dir)) return kInvalidArgument;
    bus = {};
    bus.mediaType = type;
    bus.direction = dir;
    bus.flags = Vst::BusInfo::kDefaultActive;
    if (type == Vst::kAudio)
    {
        auto& b = (dir == Vst::kInput ? audioIn : audioOut)[size_t (index)];
        bus.channelCount = int32 (b.channels);
        bus.busType = b.main ? Vst::kMain : Vst::kAux;
        // An extra input or output is there for who wants it; a plain track gets the main one only.
        if (!b.main) bus.flags = 0;
        copy (bus.name, b.name);
    }
    else
    {
        auto& p = (dir == Vst::kInput ? notesIn : notesOut)[size_t (index)];
        bus.channelCount = 16;
        bus.busType = index == 0 ? Vst::kMain : Vst::kAux;
        copy (bus.name, p.name);
    }
    return kResultOk;
}

tresult PLUGIN_API Plugin::activateBus (Vst::MediaType type, Vst::BusDirection dir, int32 index, TBool on)
{
    if (index < 0 || index >= getBusCount (type, dir)) return kInvalidArgument;
    if (type == Vst::kAudio) (dir == Vst::kInput ? audioIn : audioOut)[size_t (index)].active = on;
    else (dir == Vst::kInput ? notesIn : notesOut)[size_t (index)].active = on;
    return kResultOk;
}

tresult PLUGIN_API Plugin::setActive (TBool on)
{
    Guard guard (lock);
    if (!plugin) return kNotInitialized;
    catchUp();
    if (bool (on) == active) return kResultOk;
    if (on)
    {
        try
        {
            for (auto* buses : { &audioIn, &audioOut })
                for (auto& bus : *buses)
                {
                    bus.scratch.assign (bus.channels, std::vector<float> (size_t (maxBlock)));
                    bus.pointers.resize (bus.channels);
                    for (uint32_t c = 0; c < bus.channels; ++c) bus.pointers[c] = bus.scratch[c].data();
                }
            clapIn.resize (audioIn.size());
            clapOut.resize (audioOut.size());
            inputs.clear();
            inputs.reserve (8192);
            sysexOut.assign (65536, 0);
        }
        catch (...) { return kOutOfMemory; }
        if (!plugin->activate (plugin, sampleRate, 1, uint32_t (maxBlock))) return kResultFalse;
        active = true;
        steadyTime = 0;
        return kResultOk;
    }
    beginExclusive (true);
    if (started.exchange (false)) plugin->stop_processing (plugin);
    endExclusive();
    processing.store (false);
    plugin->deactivate (plugin);
    active = false;
    return kResultOk;
}

namespace
{
struct Reader
{
    IBStream* stream;
    clap_istream_t clap { this, [] (const clap_istream_t* s, void* buffer, uint64_t size) -> int64_t
    {
        int32 read = 0;
        auto* self = static_cast<Reader*> (s->ctx);
        auto n = int32 (std::min<uint64_t> (size, 1 << 30));
        // A host's stream may answer "not OK" with nothing read where another answers OK with
        // nothing read: both are the end. Calling it an error failed the whole load there, and
        // the project opened on defaults. A stream cut short still fails, when it is parsed.
        if (self->stream->read (buffer, n, &read) != kResultOk) return read > 0 ? read : 0;
        return read;
    } };
};

struct Writer
{
    IBStream* stream;
    clap_ostream_t clap { this, [] (const clap_ostream_t* s, const void* buffer, uint64_t size) -> int64_t
    {
        int32 written = 0;
        auto* self = static_cast<Writer*> (s->ctx);
        auto n = int32 (std::min<uint64_t> (size, 1 << 30));
        if (self->stream->write (const_cast<void*> (buffer), n, &written) != kResultOk) return -1;
        return written;
    } };
};
}

// The bytes are exactly the CLAP plug-in's state: a VST3 project and a CLAP project hold the same.
tresult PLUGIN_API Plugin::setState (IBStream* stream)
{
    Guard guard (lock);
    if (!stream) return kInvalidArgument;
    if (!plugin || !state) return kNotInitialized;
    Reader reader { stream };
    if (!state->load (plugin, &reader.clap)) return kResultFalse;
    readValues();
    catchUp();
    return kResultOk;
}

tresult PLUGIN_API Plugin::getState (IBStream* stream)
{
    Guard guard (lock);
    if (!stream) return kInvalidArgument;
    if (!plugin || !state) return kNotInitialized;
    catchUp();
    Writer writer { stream };
    return state->save (plugin, &writer.clap) ? kResultOk : kResultFalse;
}

// ---- IAudioProcessor ----------------------------------------------------------------------------

tresult PLUGIN_API Plugin::setBusArrangements (Vst::SpeakerArrangement* ins, int32 inCount,
                                               Vst::SpeakerArrangement* outs, int32 outCount)
{
    if (inCount != int32 (audioIn.size()) || outCount != int32 (audioOut.size())) return kResultFalse;
    for (int32 i = 0; i < inCount; ++i)
        if (!ins || channelsOf (ins[i]) != audioIn[size_t (i)].channels) return kResultFalse;
    for (int32 i = 0; i < outCount; ++i)
        if (!outs || channelsOf (outs[i]) != audioOut[size_t (i)].channels) return kResultFalse;
    return kResultTrue;
}

tresult PLUGIN_API Plugin::getBusArrangement (Vst::BusDirection dir, int32 index, Vst::SpeakerArrangement& arrangement)
{
    auto& buses = dir == Vst::kInput ? audioIn : audioOut;
    if (index < 0 || size_t (index) >= buses.size()) return kInvalidArgument;
    arrangement = arrangementFor (buses[size_t (index)].channels);
    return kResultOk;
}

uint32 PLUGIN_API Plugin::getLatencySamples()
{
    Guard guard (lock);
    const auto samples = plugin && latency && active ? latency->get (plugin) : 0;
    reportedLatency.store (samples);
    return samples;
}

uint32 PLUGIN_API Plugin::getTailSamples()
{
    Guard guard (lock);
    if (!plugin || !tail) return Vst::kNoTail;
    auto samples = tail->get (plugin);
    return samples >= INT32_MAX ? Vst::kInfiniteTail : samples;
}

tresult PLUGIN_API Plugin::setupProcessing (Vst::ProcessSetup& setup)
{
    if (setup.symbolicSampleSize != Vst::kSample32 || !(setup.sampleRate > 0) || setup.maxSamplesPerBlock <= 0)
        return kResultFalse;
    Guard guard (lock);
    sampleRate = setup.sampleRate;
    maxBlock = setup.maxSamplesPerBlock;
    // A plug-in that plays in another process has to wait for it when the host bounces.
    if (plugin)
        if (auto* render = static_cast<const clap_plugin_render_t*> (plugin->get_extension (plugin, CLAP_EXT_RENDER)))
            render->set (plugin, setup.processMode == Vst::kOffline ? CLAP_RENDER_OFFLINE : CLAP_RENDER_REALTIME);
    return kResultOk;
}

tresult PLUGIN_API Plugin::setProcessing (TBool on)
{
    processing.store (on);
    if (!on && plugin)
    {
        beginExclusive (true);
        if (started.exchange (false)) plugin->stop_processing (plugin);
        endExclusive();
        // A flush the last blocks left waiting is the main thread's now.
        if (flushPending.load() && mainLoop) mainLoop->post();
    }
    return kResultOk;
}

void Plugin::addMidi (uint32_t time, uint16_t port, const uint8_t* bytes, uint32_t size)
{
    if (inputs.size() == inputs.capacity()) return;
    Input& e = inputs.emplace_back();
    e.order = uint32_t (inputs.size());
    e.midi = {};
    e.midi.header = { sizeof (clap_event_midi_t), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
    e.midi.port_index = port;
    std::memcpy (e.midi.data, bytes, std::min<uint32_t> (size, 3));
}

void Plugin::collect (Vst::ProcessData& data, uint32_t frames)
{
    inputs.clear();
    auto at = [frames] (int32 offset) { return frames ? uint32_t (std::clamp<int32> (offset, 0, int32 (frames) - 1)) : 0u; };
    if (auto* changes = data.inputParameterChanges)
        for (int32 q = 0, n = changes->getParameterCount(); q < n; ++q)
        {
            auto* queue = changes->getParameterData (q);
            if (!queue) continue;
            const auto id = queue->getParameterId();
            int channel = 0, controller = 0;
            const bool midi = midiParam (id, channel, controller);
            auto* p = midi ? nullptr : find (id);
            if (!midi && !p) continue;
            for (int32 k = 0, points = queue->getPointCount(); k < points; ++k)
            {
                int32 offset = 0;
                Vst::ParamValue value = 0;
                if (queue->getPoint (k, offset, value) != kResultOk) continue;
                if (midi)
                {
                    uint8_t m[3] { uint8_t (0xb0 | channel), uint8_t (controller), seven (value) };
                    if (controller == Vst::kAfterTouch) { m[0] = uint8_t (0xd0 | channel); m[1] = seven (value); m[2] = 0; }
                    else if (controller == Vst::kPitchBend)
                    {
                        const auto bend = int (std::lround (std::clamp (value, 0.0, 1.0) * 16383));
                        m[0] = uint8_t (0xe0 | channel);
                        m[1] = uint8_t (bend & 0x7f);
                        m[2] = uint8_t (bend >> 7);
                    }
                    addMidi (at (offset), 0, m, 3);
                    continue;
                }
                // A delayed controller return must not undo a newer device edit.
                if (p->returns.consume (value, milliseconds())) continue;
                if (inputs.size() == inputs.capacity()) break;
                Input& e = inputs.emplace_back();
                e.order = uint32_t (inputs.size());
                e.param = {};
                e.param.header = { sizeof (clap_event_param_value_t), at (offset), CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                e.param.param_id = id;
                e.param.cookie = p->info.cookie;
                e.param.note_id = e.param.port_index = e.param.channel = e.param.key = -1;
                e.param.value = toPlain (*p, value);
            }
        }
    if (auto* events = data.inputEvents)
        for (int32 i = 0, n = events->getEventCount(); i < n; ++i)
        {
            Vst::Event e {};
            if (events->getEvent (i, e) != kResultOk || e.busIndex < 0 || size_t (e.busIndex) >= notesIn.size()) continue;
            const auto& port = notesIn[size_t (e.busIndex)];
            const auto bus = uint16_t (e.busIndex);
            const auto time = at (e.sampleOffset);
            if ((e.type == Vst::Event::kNoteOnEvent || e.type == Vst::Event::kNoteOffEvent) && port.preferNotes)
            {
                if (inputs.size() == inputs.capacity()) break;
                const bool on = e.type == Vst::Event::kNoteOnEvent;
                Input& in = inputs.emplace_back();
                in.order = uint32_t (inputs.size());
                in.note = {};
                in.note.header = { sizeof (clap_event_note_t), time, CLAP_CORE_EVENT_SPACE_ID,
                                   uint16_t (on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 };
                in.note.note_id = on ? e.noteOn.noteId : e.noteOff.noteId;
                in.note.port_index = int16_t (bus);
                in.note.channel = on ? e.noteOn.channel : e.noteOff.channel;
                in.note.key = on ? e.noteOn.pitch : e.noteOff.pitch;
                in.note.velocity = on ? e.noteOn.velocity : e.noteOff.velocity;
                continue;
            }
            if (!port.midi) continue;
            uint8_t m[3] {};
            switch (e.type)
            {
                case Vst::Event::kNoteOnEvent:
                {
                    // A note-on stays a note-on: MIDI 1.0 would read velocity 0 as a release.
                    auto velocity = seven (e.noteOn.velocity);
                    m[0] = uint8_t (0x90 | (e.noteOn.channel & 15)); m[1] = uint8_t (e.noteOn.pitch & 127); m[2] = velocity ? velocity : 1;
                    break;
                }
                case Vst::Event::kNoteOffEvent:
                    m[0] = uint8_t (0x80 | (e.noteOff.channel & 15)); m[1] = uint8_t (e.noteOff.pitch & 127); m[2] = seven (e.noteOff.velocity);
                    break;
                case Vst::Event::kPolyPressureEvent:
                    m[0] = uint8_t (0xa0 | (e.polyPressure.channel & 15)); m[1] = uint8_t (e.polyPressure.pitch & 127); m[2] = seven (e.polyPressure.pressure);
                    break;
                case Vst::Event::kLegacyMIDICCOutEvent:
                {
                    const auto& cc = e.midiCCOut;
                    const auto channel = uint8_t (cc.channel & 15);
                    if (cc.controlNumber < 128) { m[0] = uint8_t (0xb0 | channel); m[1] = cc.controlNumber; m[2] = uint8_t (cc.value & 127); }
                    else if (cc.controlNumber == Vst::kAfterTouch) { m[0] = uint8_t (0xd0 | channel); m[1] = uint8_t (cc.value & 127); }
                    else if (cc.controlNumber == Vst::kPitchBend) { m[0] = uint8_t (0xe0 | channel); m[1] = uint8_t (cc.value & 127); m[2] = uint8_t (cc.value2 & 127); }
                    else if (cc.controlNumber == Vst::kCtrlProgramChange) { m[0] = uint8_t (0xc0 | channel); m[1] = uint8_t (cc.value & 127); }
                    else if (cc.controlNumber == Vst::kCtrlPolyPressure) { m[0] = uint8_t (0xa0 | channel); m[1] = uint8_t (cc.value & 127); m[2] = uint8_t (cc.value2 & 127); }
                    else continue;
                    break;
                }
                case Vst::Event::kDataEvent:
                    if (e.data.type == Vst::DataEvent::kMidiSysEx && e.data.bytes && e.data.size && inputs.size() < inputs.capacity())
                    {
                        Input& in = inputs.emplace_back();
                        in.order = uint32_t (inputs.size());
                        in.sysex = {};
                        in.sysex.header = { sizeof (clap_event_midi_sysex_t), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI_SYSEX, 0 };
                        in.sysex.port_index = bus;
                        in.sysex.buffer = e.data.bytes;
                        in.sysex.size = e.data.size;
                    }
                    continue;
                default: continue;
            }
            addMidi (time, bus, m, 3);
        }
    // CLAP wants one list in time order; the sequence number keeps the host's order within a sample.
    std::sort (inputs.begin(), inputs.end(), [] (const Input& a, const Input& b)
    {
        return a.header.time != b.header.time ? a.header.time < b.header.time : a.order < b.order;
    });
}

void Plugin::ensureTransport (const Vst::ProcessContext& c)
{
    auto& t = transport;
    t = {};
    t.header = { sizeof t, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
    if (c.state & Vst::ProcessContext::kPlaying) t.flags |= CLAP_TRANSPORT_IS_PLAYING;
    if (c.state & Vst::ProcessContext::kRecording) t.flags |= CLAP_TRANSPORT_IS_RECORDING;
    if (c.state & Vst::ProcessContext::kCycleActive) t.flags |= CLAP_TRANSPORT_IS_LOOP_ACTIVE;
    const double rate = c.sampleRate > 0 ? c.sampleRate : sampleRate;
    t.flags |= CLAP_TRANSPORT_HAS_SECONDS_TIMELINE;
    t.song_pos_seconds = clap_sectime (std::llround (double (c.projectTimeSamples) / rate * double (CLAP_SECTIME_FACTOR)));
    const bool tempo = (c.state & Vst::ProcessContext::kTempoValid) && c.tempo > 0;
    if (tempo)
    {
        t.flags |= CLAP_TRANSPORT_HAS_TEMPO;
        t.tempo = c.tempo;
    }
    if (c.state & Vst::ProcessContext::kProjectTimeMusicValid)
    {
        t.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
        t.song_pos_beats = clap_beattime (std::llround (c.projectTimeMusic * double (CLAP_BEATTIME_FACTOR)));
    }
    const bool signature = (c.state & Vst::ProcessContext::kTimeSigValid) && c.timeSigNumerator > 0 && c.timeSigDenominator > 0;
    if (signature)
    {
        t.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
        t.tsig_num = uint16_t (c.timeSigNumerator);
        t.tsig_denom = uint16_t (c.timeSigDenominator);
    }
    if (c.state & Vst::ProcessContext::kBarPositionValid)
    {
        t.bar_start = clap_beattime (std::llround (c.barPositionMusic * double (CLAP_BEATTIME_FACTOR)));
        if (signature)
            t.bar_number = int32_t (std::floor (c.barPositionMusic / (4.0 * c.timeSigNumerator / c.timeSigDenominator) + 0.5));
    }
    if (c.state & Vst::ProcessContext::kCycleValid)
    {
        t.loop_start_beats = clap_beattime (std::llround (c.cycleStartMusic * double (CLAP_BEATTIME_FACTOR)));
        t.loop_end_beats = clap_beattime (std::llround (c.cycleEndMusic * double (CLAP_BEATTIME_FACTOR)));
        if (tempo)
        {
            t.loop_start_seconds = clap_sectime (std::llround (c.cycleStartMusic * 60.0 / c.tempo * double (CLAP_SECTIME_FACTOR)));
            t.loop_end_seconds = clap_sectime (std::llround (c.cycleEndMusic * 60.0 / c.tempo * double (CLAP_SECTIME_FACTOR)));
        }
    }
}

bool Plugin::output (const clap_event_header_t* h)
{
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return true;
    switch (h->type)
    {
        case CLAP_EVENT_PARAM_VALUE:
        case CLAP_EVENT_PARAM_GESTURE_BEGIN:
        case CLAP_EVENT_PARAM_GESTURE_END:
        {
            // VST3 takes an edit only on the main thread, through the component handler.
            const auto write = editWrite.load (std::memory_order_relaxed);
            if (write - editRead.load (std::memory_order_acquire) >= editCapacity) return false;
            if (h->type == CLAP_EVENT_PARAM_VALUE)
            {
                if (h->size < sizeof (clap_event_param_value_t)) return true;
                auto& e = *reinterpret_cast<const clap_event_param_value_t*> (h);
                edits[write % editCapacity] = { CLAP_EVENT_PARAM_VALUE, e.param_id, e.value };
            }
            else
            {
                if (h->size < sizeof (clap_event_param_gesture_t)) return true;
                edits[write % editCapacity] = { h->type, reinterpret_cast<const clap_event_param_gesture_t*> (h)->param_id, 0 };
            }
            editWrite.store (write + 1, std::memory_order_release);
            return true;
        }
        default: break;
    }
    // Notes and MIDI leave through the event bus; with nothing connected to it they have nowhere to go.
    auto* outgoing = block ? block->outputEvents : nullptr;
    if (!outgoing) return true;
    Vst::Event e {};
    e.sampleOffset = int32 (h->time);
    e.flags = Vst::Event::kIsLive;
    if (h->type == CLAP_EVENT_MIDI && h->size >= sizeof (clap_event_midi_t))
    {
        auto& m = *reinterpret_cast<const clap_event_midi_t*> (h);
        if (m.port_index >= notesOut.size() || !midiToEvent (m.data, e)) return true;
        e.busIndex = m.port_index;
    }
    else if (h->type == CLAP_EVENT_MIDI_SYSEX && h->size >= sizeof (clap_event_midi_sysex_t))
    {
        // The host reads the list after process() returns, when the plug-in's buffer may be gone.
        auto& m = *reinterpret_cast<const clap_event_midi_sysex_t*> (h);
        if (m.port_index >= notesOut.size() || !m.buffer || !m.size) return true;
        if (m.size > sysexOut.size() - sysexUsed) return false;
        auto* bytes = sysexOut.data() + sysexUsed;
        std::memcpy (bytes, m.buffer, m.size);
        sysexUsed += m.size;
        e.busIndex = m.port_index;
        e.type = Vst::Event::kDataEvent;
        e.data = { m.size, Vst::DataEvent::kMidiSysEx, bytes };
    }
    else if ((h->type == CLAP_EVENT_NOTE_ON || h->type == CLAP_EVENT_NOTE_OFF) && h->size >= sizeof (clap_event_note_t))
    {
        auto& n = *reinterpret_cast<const clap_event_note_t*> (h);
        if (n.port_index < 0 || size_t (n.port_index) >= notesOut.size() || n.key < 0 || n.channel < 0) return true;
        e.busIndex = n.port_index;
        if (h->type == CLAP_EVENT_NOTE_ON)
        {
            e.type = Vst::Event::kNoteOnEvent;
            e.noteOn = { int16 (n.channel), int16 (n.key), 0.f, float (n.velocity), 0, n.note_id };
        }
        else
        {
            e.type = Vst::Event::kNoteOffEvent;
            e.noteOff = { int16 (n.channel), int16 (n.key), float (n.velocity), n.note_id, 0.f };
        }
    }
    else return true;
    return outgoing->addEvent (e) == kResultOk;
}

tresult PLUGIN_API Plugin::process (Vst::ProcessData& data)
{
    if (!plugin || !active) return kNotInitialized;
    if (data.symbolicSampleSize != Vst::kSample32 || data.numSamples < 0) return kInvalidArgument;
    const auto frames = uint32_t (data.numSamples);
    AudioScope scope;
    beginExclusive (true);
    lastBlock.store (milliseconds());
    flushPending.store (false); // this block serves any flush asked for before it
    if (!started.load() && frames) started.store (plugin->start_processing (plugin));
    block = &data;
    sysexUsed = 0;
    collect (data, frames);
    clap_input_events_t in { this,
        [] (const clap_input_events_t* l) { return uint32_t (static_cast<Plugin*> (l->ctx)->inputs.size()); },
        [] (const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t*
        {
            auto& list = static_cast<Plugin*> (l->ctx)->inputs;
            return i < list.size() ? &list[i].header : nullptr;
        } };
    clap_output_events_t out { this, [] (const clap_output_events_t* l, const clap_event_header_t* h)
    {
        return static_cast<Plugin*> (l->ctx)->output (h);
    } };
    auto result = kResultOk;
    if (!frames || !started.load())
    {
        if (params) params->flush (plugin, &in, &out);
    }
    else if (frames > uint32_t (maxBlock)) result = kInvalidArgument;
    else
    {
        // A bus the host leaves out of the block plays silence into, or out of, our own buffer.
        auto bind = [frames] (std::vector<Bus>& buses, std::vector<clap_audio_buffer_t>& clapBuffers,
                              Vst::AudioBusBuffers* host, int32 hostCount, bool input)
        {
            for (size_t i = 0; i < buses.size(); ++i)
            {
                auto& b = clapBuffers[i];
                b = {};
                b.channel_count = buses[i].channels;
                if (int32 (i) < hostCount && host[i].channelBuffers32 && uint32_t (host[i].numChannels) == buses[i].channels)
                {
                    b.data32 = host[i].channelBuffers32;
                    if (input) b.constant_mask = host[i].silenceFlags;
                    else host[i].silenceFlags = 0;
                    continue;
                }
                for (auto& channel : buses[i].scratch) std::fill_n (channel.data(), frames, 0.f);
                b.data32 = buses[i].pointers.data();
                b.constant_mask = input ? ~uint64_t (0) : 0;
            }
        };
        bind (audioIn, clapIn, data.inputs, data.numInputs, true);
        bind (audioOut, clapOut, data.outputs, data.numOutputs, false);
        if (data.processContext) ensureTransport (*data.processContext);
        clap_process_t p { steadyTime, frames, data.processContext ? &transport : nullptr,
                           clapIn.data(), clapOut.data(), uint32_t (clapIn.size()), uint32_t (clapOut.size()), &in, &out };
        if (plugin->process (plugin, &p) == CLAP_PROCESS_ERROR)
            for (int32 i = 0; i < data.numOutputs; ++i)
                for (int32 c = 0; c < data.outputs[i].numChannels; ++c)
                    if (data.outputs[i].channelBuffers32 && data.outputs[i].channelBuffers32[c])
                        std::fill_n (data.outputs[i].channelBuffers32[c], frames, 0.f);
        steadyTime += frames;
    }
    block = nullptr;
    endExclusive();
    if (editWrite.load (std::memory_order_acquire) != editRead.load (std::memory_order_relaxed) && mainLoop)
        mainLoop->post();
    return result;
}

uint32 PLUGIN_API Plugin::getProcessContextRequirements()
{
    using R = Vst::IProcessContextRequirements::Flags;
    return R::kNeedProjectTimeMusic | R::kNeedBarPositionMusic | R::kNeedCycleMusic | R::kNeedTempo
         | R::kNeedTimeSignature | R::kNeedTransportState;
}

// ---- IEditController ----------------------------------------------------------------------------

tresult PLUGIN_API Plugin::setComponentState (IBStream*)
{
    // The component face already loaded these bytes into the one plug-in; only re-read its values.
    Guard guard (lock);
    if (plugin && params) readValues();
    catchUp();
    return kResultOk;
}

int32 PLUGIN_API Plugin::getParameterCount()
{
    return int32 (list.size()) + (midiMapping ? 16 * midiControllers : 0);
}

tresult PLUGIN_API Plugin::getParameterInfo (int32 index, Vst::ParameterInfo& info)
{
    if (index < 0 || index >= getParameterCount()) return kInvalidArgument;
    info = {};
    info.unitId = Vst::kRootUnitId;
    if (size_t (index) < list.size())
    {
        auto& p = *list[size_t (index)];
        info.id = p.info.id;
        copy (info.title, p.info.name);
        copy (info.shortTitle, p.info.name);
        const double range = p.info.max_value - p.info.min_value;
        if ((p.info.flags & CLAP_PARAM_IS_STEPPED) && range >= 1 && range < INT32_MAX) info.stepCount = int32 (std::lround (range));
        info.defaultNormalizedValue = toNormalized (p, p.info.default_value);
        if (p.info.flags & CLAP_PARAM_IS_AUTOMATABLE) info.flags |= Vst::ParameterInfo::kCanAutomate;
        if (p.info.flags & CLAP_PARAM_IS_READONLY) info.flags = Vst::ParameterInfo::kIsReadOnly;
        if (p.info.flags & CLAP_PARAM_IS_HIDDEN) info.flags = Vst::ParameterInfo::kIsHidden | Vst::ParameterInfo::kIsReadOnly;
        if ((p.info.flags & CLAP_PARAM_IS_ENUM) && info.stepCount) info.flags |= Vst::ParameterInfo::kIsList;
        if (p.info.flags & CLAP_PARAM_IS_BYPASS) info.flags |= Vst::ParameterInfo::kIsBypass;
        return kResultOk;
    }
    const auto k = Vst::ParamID (index) - Vst::ParamID (list.size());
    info.id = midiBase + k;
    const int channel = int (k / midiControllers) + 1, controller = int (k % midiControllers);
    char name[64];
    if (controller == Vst::kAfterTouch) std::snprintf (name, sizeof name, "Channel pressure %d", channel);
    else if (controller == Vst::kPitchBend) std::snprintf (name, sizeof name, "Pitch bend %d", channel);
    else std::snprintf (name, sizeof name, "CC %d channel %d", controller, channel);
    copy (info.title, name);
    copy (info.shortTitle, name);
    info.flags = Vst::ParameterInfo::kIsHidden;
    return kResultOk;
}

tresult PLUGIN_API Plugin::getParamStringByValue (Vst::ParamID id, Vst::ParamValue normalized, Vst::String128 text)
{
    if (!text) return kInvalidArgument;
    Guard guard (lock);
    char buffer[256] {};
    int channel, controller;
    if (midiParam (id, channel, controller))
        std::snprintf (buffer, sizeof buffer, "%ld", std::lround (std::clamp (normalized, 0.0, 1.0) * (controller == Vst::kPitchBend ? 16383 : 127)));
    else if (auto* p = find (id); p && plugin)
    {
        const double plain = toPlain (*p, normalized);
        if (!params->value_to_text (plugin, id, plain, buffer, sizeof buffer)) std::snprintf (buffer, sizeof buffer, "%g", plain);
    }
    else return kInvalidArgument;
    copy (text, 128, buffer);
    return kResultOk;
}

tresult PLUGIN_API Plugin::getParamValueByString (Vst::ParamID id, Vst::TChar* text, Vst::ParamValue& normalized)
{
    if (!text) return kInvalidArgument;
    Guard guard (lock);
    const auto value = utf8 (text);
    int channel, controller;
    if (midiParam (id, channel, controller))
    {
        char* end = nullptr;
        const double number = std::strtod (value.c_str(), &end);
        if (end == value.c_str()) return kResultFalse;
        normalized = std::clamp (number / (controller == Vst::kPitchBend ? 16383 : 127), 0.0, 1.0);
        return kResultOk;
    }
    auto* p = find (id);
    if (!p || !plugin) return kInvalidArgument;
    double plain = 0;
    if (!params->text_to_value (plugin, id, value.c_str(), &plain)) return kResultFalse;
    normalized = toNormalized (*p, plain);
    return kResultOk;
}

Vst::ParamValue PLUGIN_API Plugin::normalizedParamToPlain (Vst::ParamID id, Vst::ParamValue normalized)
{
    auto* p = find (id);
    return p ? toPlain (*p, normalized) : normalized;
}

Vst::ParamValue PLUGIN_API Plugin::plainParamToNormalized (Vst::ParamID id, Vst::ParamValue plain)
{
    auto* p = find (id);
    return p ? toNormalized (*p, plain) : plain;
}

Vst::ParamValue PLUGIN_API Plugin::getParamNormalized (Vst::ParamID id)
{
    auto* p = find (id);
    return p ? p->normalized : 0;
}

// The controller's copy only: the processor hears of a host's change through process().
tresult PLUGIN_API Plugin::setParamNormalized (Vst::ParamID id, Vst::ParamValue value)
{
    int channel, controller;
    if (midiParam (id, channel, controller)) return kResultOk;
    auto* p = find (id);
    if (!p) return kInvalidArgument;
    p->normalized = std::isfinite (value) ? std::clamp (value, 0.0, 1.0) : 0;
    return kResultOk;
}

tresult PLUGIN_API Plugin::setComponentHandler (Vst::IComponentHandler* next)
{
    Guard guard (lock);
    if (next == handler) return kResultOk;
    if (handler2) handler2->release();
    if (handler) handler->release();
    handler = next;
    handler2 = nullptr;
    if (handler)
    {
        handler->addRef();
        void* second = nullptr;
        if (handler->queryInterface (Vst::IComponentHandler2_iid, &second) == kResultOk)
            handler2 = static_cast<Vst::IComponentHandler2*> (second);
    }
    catchUp();
    return kResultOk;
}

IPlugView* PLUGIN_API Plugin::createView (FIDString name)
{
    Guard guard (lock);
    if (!name || std::strcmp (name, Vst::ViewType::kEditor) || !plugin || !gui || view) return nullptr;
    View* created = nullptr;
    try { created = new View (*this, windowApi()); }
    catch (...) { return nullptr; }
    if (created->created()) return created;
    created->release();
    return nullptr;
}

tresult PLUGIN_API Plugin::getMidiControllerAssignment (int32 bus, int16 channel, Vst::CtrlNumber controller, Vst::ParamID& id)
{
    if (!midiMapping || bus != 0 || channel < 0 || channel > 15 || controller < 0 || controller >= midiControllers)
        return kResultFalse;
    id = midiBase + Vst::ParamID (channel) * midiControllers + Vst::ParamID (controller);
    return kResultTrue;
}
}
