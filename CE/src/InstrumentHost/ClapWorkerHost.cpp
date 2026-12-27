#include "ClapWorkerHost.h"
#include "HostedParameterGroups.h"
#include <clap/clap.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <stdexcept>

namespace conspire::host
{
namespace
{
struct Module
{
    explicit Module (const juce::File& file)
    {
        if (!library.open (file.getFullPathName()))
            throw std::runtime_error ("Could not open the CLAP module");
        entry = static_cast<const clap_plugin_entry_t*> (library.getFunction ("clap_entry"));
        if (!entry || !clap_version_is_compatible (entry->clap_version)
            || !entry->init (file.getFullPathName().toRawUTF8()))
            throw std::runtime_error ("Incompatible CLAP entry point or module initialization failed");
        factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    }
    ~Module() { entry->deinit(); }
    juce::DynamicLibrary library;
    const clap_plugin_entry_t* entry {};
    const clap_plugin_factory_t* factory {};
};

struct Session : private juce::MultiTimer
{
    int nextTimer = 0;
    void timerCallback (int id) override
    {
        if (const auto* ext = extension<clap_plugin_timer_support_t> (CLAP_EXT_TIMER_SUPPORT))
            ext->on_timer (plugin, (clap_id) id);
    }
    static const void* hostExtension (const clap_host_t*, const char* name)
    {
        static const clap_host_timer_support_t timers {
            [] (const clap_host_t* h, uint32_t ms, clap_id* id)
            {
                auto& s = *static_cast<Session*> (h->host_data);
                if (!id || !ms || ms > INT_MAX || s.nextTimer == INT_MAX) return false;
                *id = (clap_id) ++s.nextTimer;
                s.startTimer ((int) *id, std::max (4, (int) ms));
                return true;
            },
            [] (const clap_host_t* h, clap_id id)
            {
                auto& s = *static_cast<Session*> (h->host_data);
                if (!s.isTimerRunning ((int) id)) return false;
                s.stopTimer ((int) id);
                return true;
            }
        };
        static const clap_host_gui_t gui {
            [] (const clap_host_t*) {},
            [] (const clap_host_t* h, uint32_t w, uint32_t height)
            {
                if (!w || !height || w > 8192 || height > 8192) return false;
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
        if (std::strcmp (name, CLAP_EXT_GUI) == 0) return &gui;
        if (std::strcmp (name, CLAP_EXT_PARAMS) == 0) return &parameters;
        if (std::strcmp (name, CLAP_EXT_TIMER_SUPPORT) == 0) return &timers;
        return nullptr;
    }
    std::unique_ptr<Module> module;
    const clap_plugin_t* plugin {};
    std::atomic<bool> callback {}, restart {}, refresh {}, flush {};
    std::atomic<uint32_t> requestedSize {};
    clap_host_t host { CLAP_VERSION, this, "HoSTage", "HoSTage", "", "1",
        hostExtension,
        [] (const clap_host_t* h) { static_cast<Session*> (h->host_data)->restart = true; },
        [] (const clap_host_t*) {}, // The worker continuously clocks the processor.
        [] (const clap_host_t* h) { static_cast<Session*> (h->host_data)->callback = true; } };
    Session (const juce::File& file, const juce::String& id) : module (std::make_unique<Module> (file))
    {
        if (!module->factory || id.isEmpty())
            throw std::runtime_error ("Missing CLAP factory or class ID");
        plugin = module->factory->create_plugin (module->factory, &host, id.toRawUTF8());
        if (!plugin) throw std::runtime_error ("CLAP factory could not create the selected class");
        if (!plugin->init (plugin))
        {
            plugin->destroy (plugin);
            throw std::runtime_error ("CLAP plug-in initialization failed");
        }
    }
    ~Session() { plugin->destroy (plugin); }
    template<class T> const T* extension (const char* id) const
    {
        return static_cast<const T*> (plugin->get_extension (plugin, id));
    }
};

class ClapParameter final : public juce::HostedAudioProcessorParameter, public HostedParameterGroup
{
public:
    explicit ClapParameter (clap_param_info_t i) : info (i), value (getDefaultValue()) {}
    juce::String getParameterID() const override { return juce::String ((juce::int64) info.id); }
    juce::String getName (int length) const override { return juce::String::fromUTF8 (info.name).substring (0, length); }
    juce::String getLabel() const override { return {}; }
    juce::String groupPath() const override { return juce::String::fromUTF8(info.module); }
    float normalise (double v) const
    {
        return info.max_value > info.min_value ? (float) juce::jlimit (0.0, 1.0, (v - info.min_value) / (info.max_value - info.min_value)) : 0;
    }
    double raw (float v) const
    {
        const auto r = info.min_value + v * (info.max_value - info.min_value);
        return info.flags & CLAP_PARAM_IS_STEPPED ? std::round (r) : r;
    }
    bool isDiscrete() const override { return (info.flags & CLAP_PARAM_IS_STEPPED) != 0; }
    int getNumSteps() const override
    {
        return isDiscrete() ? (int) juce::jlimit (1.0, (double) INT_MAX, 1 + info.max_value - info.min_value)
                            : juce::AudioProcessor::getDefaultNumParameterSteps();
    }
    bool isAutomatable() const override { return (info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0; }
    float getDefaultValue() const override { return normalise (info.default_value); }
    float getValue() const override { return value.load(); }
    void setValue (float v) override { if (!(info.flags & CLAP_PARAM_IS_READONLY)) { value = normalise (raw (juce::jlimit (0.f, 1.f, v))); dirty = true; } }
    float getValueForText (const juce::String& s) const override { return normalise (s.getDoubleValue()); }
    juce::String getText (float v, int) const override { return juce::String (raw (v), 3); }
    clap_param_info_t info;
    std::atomic<float> value;
    std::atomic<bool> dirty {};
};

struct Ports
{
    std::vector<clap_audio_port_info_t> info;
    std::vector<clap_audio_buffer_t> buffers;
    std::vector<float*> channels;
    juce::AudioBuffer<float> samples;
    int total {};
    Ports (Session& session, bool input)
    {
        if (const auto* api = session.extension<clap_plugin_audio_ports_t> (CLAP_EXT_AUDIO_PORTS))
            for (uint32_t i = 0, n = api->count (session.plugin, input); i < n; ++i)
            {
                clap_audio_port_info_t port {};
                if (!api->get (session.plugin, i, input, &port) || !port.channel_count || port.channel_count > 64 || total + port.channel_count > 256)
                    throw std::runtime_error ("Unsupported CLAP audio port layout");
                total += (int) port.channel_count;
                info.push_back (port);
            }
    }
    void prepare (int block)
    {
        samples.setSize (total, block);
        channels.resize ((size_t) total);
        buffers.resize (info.size());
        int offset = 0;
        for (size_t i = 0; i < info.size(); ++i)
        {
            auto& b = buffers[i];
            b.channel_count = info[i].channel_count;
            b.data32 = channels.data() + offset;
            for (uint32_t c = 0; c < b.channel_count; ++c)
                b.data32[c] = samples.getWritePointer (offset++);
        }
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

class ClapEditor final : public juce::AudioProcessorEditor
{
public:
    ClapEditor (juce::AudioProcessor& owner, const clap_plugin_t* p, const clap_plugin_gui_t* g)
      : AudioProcessorEditor (owner), plugin (p), gui (g)
    {
        addAndMakeVisible (embed);
        uint32_t width = 0, height = 0;
        if (!gui->get_size (plugin, &width, &height)) { width = 640; height = 400; }
        setSize (juce::jlimit (1, 8192, (int) width), juce::jlimit (1, 8192, (int) height));
    }
    ~ClapEditor() override
    {
        if (shown) gui->hide (plugin);
        gui->destroy (plugin);
    }
    void parentHierarchyChanged() override { attach(); }
    void visibilityChanged() override { attach(); }
    void resized() override { embed.setBounds (getLocalBounds()); }
private:
    void attach()
    {
        if (shown || !getPeer()) return;
        clap_window_t parent {};
        parent.api = CLAP_WINDOW_API_X11;
        parent.x11 = embed.getHostWindowID();
        if (parent.x11 && gui->set_parent (plugin, &parent)) shown = gui->show (plugin);
    }
    const clap_plugin_t* plugin;
    const clap_plugin_gui_t* gui;
    juce::XEmbedComponent embed;
    bool shown {};
};

class Instance final : public juce::AudioPluginInstance, private juce::Timer
{
public:
    static BusesProperties layouts (Session& session)
    {
        BusesProperties buses;
        for (const bool input : { true, false })
            for (const auto& port : Ports (session, input).info)
                buses.addBus (input, port.name, juce::AudioChannelSet::canonicalChannelSet ((int) port.channel_count));
        return buses;
    }
    Instance (std::unique_ptr<Session> s, const juce::PluginDescription& d)
        : AudioPluginInstance (layouts (*s)), session (std::move (s)), desc (d), inputs (*session, true), outputs (*session, false)
    {
        params = session->extension<clap_plugin_params_t> (CLAP_EXT_PARAMS);
        if (params)
            for (uint32_t i = 0, n = params->count (plugin()); i < n; ++i)
            {
                clap_param_info_t info {};
                if (!params->get_info (plugin(), i, &info)) continue;
                auto p = std::make_unique<ClapParameter> (info);
                parameters.push_back (p.get());
                addHostedParameter (std::move (p));
            }
        refreshValues();
        if (const auto* ports = session->extension<clap_plugin_note_ports_t> (CLAP_EXT_NOTE_PORTS))
        {
            clap_note_port_info_t port {};
            if (ports->count (plugin(), true) && ports->get (plugin(), 0, true, &port)) dialect = port.supported_dialects;
            midiOut = ports->count (plugin(), false) > 0;
        }
        events.reserve (parameters.size() + 8192);
        startTimerHz (40);
    }
    ~Instance() override { stopTimer(); releaseResources(); }
    const clap_plugin_t* plugin() const { return session->plugin; }
    void timerCallback() override
    {
        const juce::ScopedLock lock (getCallbackLock());
        if (const auto size = session->requestedSize.exchange (0))
            if (auto* editor = getActiveEditor())
                editor->setSize ((int) (size >> 16), (int) (size & 65535));
        if (session->refresh.exchange (false)) refreshValues();
        if (!active && params && session->flush.exchange (false))
        {
            collectParameters();
            params->flush (plugin(), &inEvents, &outEvents);
        }
        if (session->callback.exchange (false)) plugin()->on_main_thread (plugin());
        if (session->restart.exchange (false) && active)
        {
            prepareToPlay (getSampleRate(), maxBlock);
        }
    }
    const juce::String getName() const override { return desc.name; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = desc; }
    bool acceptsMidi() const override { return dialect != 0; }
    bool producesMidi() const override { return midiOut; }
    double getTailLengthSeconds() const override
    {
        if (const auto* tail = session->extension<clap_plugin_tail_t> (CLAP_EXT_TAIL))
            return tail->get (plugin()) / juce::jmax (1.0, getSampleRate());
        return 0;
    }
    bool hasEditor() const override
    {
        const auto* gui = session->extension<clap_plugin_gui_t> (CLAP_EXT_GUI);
        return gui && gui->is_api_supported (plugin(), CLAP_WINDOW_API_X11, false);
    }
    juce::AudioProcessorEditor* createEditor() override
    {
        const auto* gui = session->extension<clap_plugin_gui_t> (CLAP_EXT_GUI);
        if (hasEditor() && gui->create (plugin(), CLAP_WINDOW_API_X11, false))
            return new ClapEditor (*this, plugin(), gui);
        return nullptr;
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void refreshValues()
    {
        for (auto* p : parameters)
        {
            double value;
            if (params->get_value (plugin(), p->info.id, &value))
                p->value = p->normalise (value);
        }
    }
    void prepareToPlay (double rate, int block) override
    {
        releaseResources();
        inputs.prepare (block);
        outputs.prepare (block);
        maxBlock = block;
        active = plugin()->activate (plugin(), rate, 1, (uint32_t) block);
        if (!active) throw std::runtime_error ("CLAP activation failed");
        if (const auto* latency = session->extension<clap_plugin_latency_t> (CLAP_EXT_LATENCY))
            setLatencySamples ((int) latency->get (plugin()));
    }
    void releaseResources() override
    {
        if (processing) plugin()->stop_processing (plugin());
        if (active) plugin()->deactivate (plugin());
        processing = active = false;
    }
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        const int frames = audio.getNumSamples();
        if (!active || frames > maxBlock || (!processing && !(processing = plugin()->start_processing (plugin()))))
        {
            audio.clear(); midi.clear(); return;
        }
        inputs.samples.clear();
        outputs.samples.clear();
        for (int c = 0; c < std::min (audio.getNumChannels(), inputs.total); ++c)
            inputs.samples.copyFrom (c, 0, audio, c, 0, frames);
        collectParameters();
        for (const auto meta : midi)
        {
            if (events.size() == events.capacity() || !dialect) break;
            Event e {};
            const auto t = (uint32_t) juce::jlimit (0, std::max (0, frames - 1), meta.samplePosition);
            const auto kind = meta.data[0] & 0xf0;
            if (dialect & (CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE))
            {
                if (meta.numBytes <= 3)
                {
                    e.midi.header = { sizeof (e.midi), t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
                    std::copy_n (meta.data, meta.numBytes, e.midi.data);
                }
                else if (meta.data[0] == 0xf0)
                {
                    e.sysex.header = { sizeof (e.sysex), t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI_SYSEX, 0 };
                    e.sysex.buffer = meta.data;
                    e.sysex.size = (uint32_t) meta.numBytes;
                }
                else continue;
            }
            else if ((dialect & CLAP_NOTE_DIALECT_CLAP) && (kind == 0x90 || kind == 0x80) && meta.numBytes == 3)
            {
                e.note.header = { sizeof (e.note), t, CLAP_CORE_EVENT_SPACE_ID,
                    (uint16_t) (kind == 0x90 && meta.data[2] ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 };
                e.note.note_id = -1;
                e.note.channel = meta.data[0] & 15;
                e.note.key = meta.data[1];
                e.note.velocity = meta.data[2] / 127.0;
            }
            else if ((dialect & CLAP_NOTE_DIALECT_CLAP) && kind == 0xb0 && meta.numBytes == 3 && (meta.data[1] == 120 || meta.data[1] == 123))
            {
                e.note.header = { sizeof (e.note), t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_CHOKE, 0 };
                e.note.note_id = e.note.key = -1;
                e.note.channel = meta.data[0] & 15;
            }
            else continue;
            events.push_back (e);
        }
        outgoing.clear();
        clap_process_t process {};
        clap_event_transport_t transport {};
        if (auto* playHead = getPlayHead())
            if (const auto position = playHead->getPosition())
            {
                transport.header = { sizeof (transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
                if (position->getIsPlaying()) transport.flags |= CLAP_TRANSPORT_IS_PLAYING;
                if (position->getIsRecording()) transport.flags |= CLAP_TRANSPORT_IS_RECORDING;
                if (const auto tempo = position->getBpm())
                {
                    transport.flags |= CLAP_TRANSPORT_HAS_TEMPO;
                    transport.tempo = *tempo;
                }
                if (const auto beat = position->getPpqPosition())
                {
                    transport.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
                    transport.song_pos_beats = (clap_beattime) (*beat * CLAP_BEATTIME_FACTOR);
                }
                if (const auto seconds = position->getTimeInSeconds())
                {
                    transport.flags |= CLAP_TRANSPORT_HAS_SECONDS_TIMELINE;
                    transport.song_pos_seconds = (clap_sectime) (*seconds * CLAP_SECTIME_FACTOR);
                }
                if (const auto signature = position->getTimeSignature())
                {
                    transport.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
                    transport.tsig_num = (uint16_t) signature->numerator;
                    transport.tsig_denom = (uint16_t) signature->denominator;
                }
                process.transport = &transport;
            }
        process.steady_time = steadyTime;
        process.frames_count = (uint32_t) frames;
        process.audio_inputs = inputs.buffers.data();
        process.audio_inputs_count = (uint32_t) inputs.buffers.size();
        process.audio_outputs = outputs.buffers.data();
        process.audio_outputs_count = (uint32_t) outputs.buffers.size();
        process.in_events = &inEvents;
        process.out_events = &outEvents;
        const auto status = plugin()->process (plugin(), &process);
        outputs.samples.setNotClear(); // CLAP wrote through the channel pointers retained at prepare.
        steadyTime += frames;
        audio.clear();
        if (status != CLAP_PROCESS_ERROR)
            for (int c = 0; c < std::min (audio.getNumChannels(), outputs.total); ++c)
                audio.copyFrom (c, 0, outputs.samples, c, 0, frames);
        midi.swapWith (outgoing);
    }
    void getStateInformation (juce::MemoryBlock& dest) override
    {
        // The worker excludes processing during state capture. Deliver the last slider
        // edit even when the rack was saved before its next audio block.
        if (params)
        {
            collectParameters();
            if (!events.empty()) params->flush (plugin(), &inEvents, &outEvents);
        }
        juce::MemoryOutputStream out (dest, false);
        const auto* state = session->extension<clap_plugin_state_t> (CLAP_EXT_STATE);
        if (state)
        {
            clap_ostream_t stream { &out, [] (const clap_ostream_t* s, const void* p, uint64_t size) -> int64_t
            { return static_cast<juce::MemoryOutputStream*> (s->ctx)->write (p, (size_t) size) ? (int64_t) size : -1; } };
            state->save (plugin(), &stream);
            return;
        }
        for (const auto* p : parameters) { out.writeInt ((int) p->info.id); out.writeFloat (p->getValue()); }
    }
    void setStateInformation (const void* data, int size) override
    {
        juce::MemoryInputStream in (data, (size_t) size, false);
        if (const auto* state = session->extension<clap_plugin_state_t> (CLAP_EXT_STATE))
        {
            clap_istream_t stream { &in, [] (const clap_istream_t* s, void* p, uint64_t n) -> int64_t
            { return static_cast<juce::MemoryInputStream*> (s->ctx)->read (p, (int) std::min<uint64_t> (INT_MAX, n)); } };
            if (state->load (plugin(), &stream))
            {
                for (auto* p : parameters) p->dirty = false;
                refreshValues();
            }
        }
        else while (in.getNumBytesRemaining() >= 8)
        {
            auto id = (clap_id) in.readInt();
            auto v = in.readFloat();
            for (auto* p : parameters) if (p->info.id == id) { p->setValue (v); break; }
        }
    }
private:
    void collectParameters()
    {
        events.clear();
        for (auto* p : parameters)
            if (p->dirty.exchange (false))
            {
                Event e {};
                e.param.header = { sizeof (e.param), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                e.param.param_id = p->info.id;
                e.param.cookie = p->info.cookie;
                e.param.note_id = e.param.port_index = e.param.channel = e.param.key = -1;
                e.param.value = p->raw (p->getValue());
                events.push_back (e);
            }
    }
    bool outputEvent (const clap_event_header_t& h)
    {
        if (h.space_id != CLAP_CORE_EVENT_SPACE_ID) return false;
        if (h.type == CLAP_EVENT_PARAM_VALUE && h.size >= sizeof (clap_event_param_value_t))
        {
            const auto& e = reinterpret_cast<const clap_event_param_value_t&> (h);
            for (auto* p : parameters) if (p->info.id == e.param_id) { p->value = p->normalise (e.value); return true; }
        }
        if (h.type == CLAP_EVENT_MIDI_SYSEX && h.size >= sizeof (clap_event_midi_sysex_t))
        {
            const auto& e = reinterpret_cast<const clap_event_midi_sysex_t&> (h);
            if (!e.buffer || e.size > 65536) return false;
            outgoing.addEvent (e.buffer, (int) e.size, (int) h.time);
            return true;
        }
        if (h.type == CLAP_EVENT_MIDI && h.size >= sizeof (clap_event_midi_t))
        {
            const auto& e = reinterpret_cast<const clap_event_midi_t&> (h);
            outgoing.addEvent (e.data, 3, (int) h.time);
            return true;
        }
        if ((h.type == CLAP_EVENT_NOTE_ON || h.type == CLAP_EVENT_NOTE_OFF) && h.size >= sizeof (clap_event_note_t))
        {
            const auto& e = reinterpret_cast<const clap_event_note_t&> (h);
            if (e.channel < 0 || e.channel > 15 || e.key < 0 || e.key > 127) return false;
            outgoing.addEvent (h.type == CLAP_EVENT_NOTE_ON ? juce::MidiMessage::noteOn (1 + e.channel, e.key, (float) e.velocity)
                                                           : juce::MidiMessage::noteOff (1 + e.channel, e.key), (int) h.time);
            return true;
        }
        return false;
    }
    std::unique_ptr<Session> session;
    juce::PluginDescription desc;
    Ports inputs, outputs;
    const clap_plugin_params_t* params {};
    std::vector<ClapParameter*> parameters;
    std::vector<Event> events;
    juce::MidiBuffer outgoing;
    uint32_t dialect {};
    bool midiOut {}, active {}, processing {};
    int maxBlock {};
    int64_t steadyTime {};
    clap_input_events_t inEvents { this,
        [] (const clap_input_events_t* l) { return (uint32_t) static_cast<Instance*> (l->ctx)->events.size(); },
        [] (const clap_input_events_t* l, uint32_t i) { return &static_cast<const Instance*> (l->ctx)->events[i].header; } };
    clap_output_events_t outEvents { this, [] (const clap_output_events_t* l, const clap_event_header_t* e)
        { return e && static_cast<Instance*> (l->ctx)->outputEvent (*e); } };
};
}

std::vector<ClapClass> scanClapModule (const juce::File& file)
{
    Module module (file);
    std::vector<ClapClass> found;
    if (!module.factory) return found;
    for (uint32_t i = 0, n = module.factory->get_plugin_count (module.factory); i < n; ++i)
    {
        const auto* entry = module.factory->get_plugin_descriptor (module.factory, i);
        if (!entry || !entry->id || !entry->name || !clap_version_is_compatible (entry->clap_version)) continue;
        auto& item = found.emplace_back();
        item.id = juce::String::fromUTF8 (entry->id);
        auto& d = item.description;
        d.fileOrIdentifier = file.getFullPathName();
        d.pluginFormatName = "CLAP";
        d.name = juce::String::fromUTF8 (entry->name);
        d.descriptiveName = d.name;
        d.manufacturerName = juce::String::fromUTF8 (entry->vendor ? entry->vendor : "");
        d.version = juce::String::fromUTF8 (entry->version ? entry->version : "");
        d.uniqueId = item.id.hashCode();
        for (auto f = entry->features; f && *f; ++f)
            if (std::strcmp (*f, CLAP_PLUGIN_FEATURE_INSTRUMENT) == 0) d.isInstrument = true;
        d.category = d.isInstrument ? "Instrument" : "Effect";
    }
    return found;
}

std::unique_ptr<juce::AudioPluginInstance> loadClapClass (const juce::PluginDescription& desc,
                                                         const juce::String& id, juce::String& error)
{
    try { return std::make_unique<Instance> (std::make_unique<Session> (juce::File (desc.fileOrIdentifier), id), desc); }
    catch (const std::exception& e) { error = juce::String::fromUTF8 (e.what()); return {}; }
}
}
