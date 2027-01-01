// HoSTage in a DAW: the plug-in the DAW loads, as a CLAP. The VST3 is the same one behind our own
// adapter (CE/plugin-probe/src/vst3). It plays nothing itself: HoSTage's program runs behind it
// (HostageProcess.h) and this passes the DAW's sound, notes, parameters, project and window on.

#include "HostageProcess.h"

#include <clap/clap.h>
#include <cb/Files.h>
#include <cv/Json.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX   // or windows.h makes macros of min and max
 #endif
 #include <windows.h>
#endif

namespace
{
using namespace conspire::host;
using plugin_worker::MessageType;

// The id is what a project finds HoSTage by: it never changes.
const char* const features[] { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr };
const clap_plugin_descriptor_t descriptor { CLAP_VERSION, "com.modusoperandi.hostage", "HoSTage", "Modus Operandi", "", "", "",
                                            HOSTAGE_PLUGIN_VERSION, "Your rack of instruments on one track", features };

constexpr int outputPorts = daw::outputChannels / 2;
const char* const outputNames[outputPorts] { "Output", "Out 3-4", "Out 5-6", "Out 7-8" };

double largest (int index) { return index == daw::scene ? daw::scenes : index == daw::masterLevel ? 2.0 : 1.0; }
double initial (int index) { return index == daw::masterLevel ? 1.0 : 0.0; }
float inRange (int index, double value)
{
    if (! std::isfinite (value)) value = initial (index);
    value = std::clamp (value, 0.0, largest (index));
    return static_cast<float> (index == daw::scene ? std::round (value) : value);
}

template <size_t N> void copyText (char (&to)[N], const std::string& text) { std::snprintf (to, N, "%s", text.c_str()); }

struct Plugin
{
    const clap_plugin_t clap;
    const clap_host_t* host;

    // ---- HoSTage ----------------------------------------------------------------------------
    std::mutex processLock;                     // the audio thread only tries it
    std::unique_ptr<HostageProcess> hostage;
    std::string problem;                        // why there is none
    bool active = false;
    std::atomic<bool> offline { false };
    double sampleRate = 44100.0;
    std::uint32_t maxFrames = 512;
    int restartedFor = 0;                       // the latency the DAW was last asked to take

    std::atomic<bool> edited { false }, retimed { false }, gone { false };

    // ---- Parameters ---------------------------------------------------------------------------
    std::array<std::atomic<float>, daw::parameterCount> values {};
    std::atomic<std::uint32_t> toHostage { 0 };  // moved by the DAW, one bit each
    std::atomic<std::uint32_t> toHost { 0 };     // moved in HoSTage

    // ---- Audio thread -------------------------------------------------------------------------
    cr::MidiEvents midi { 4096, 48 * 1024 }, kept { 4096, 48 * 1024 };
    std::atomic<bool> silenceNotes { false };

    // ---- Project ------------------------------------------------------------------------------
    cv::Value rack;                              // as last saved or loaded: what a new HoSTage gets

    // ---- Window -------------------------------------------------------------------------------
    double scale = 0.0;
    int width = daw::defaultWidth, height = daw::defaultHeight;   // at 100 %
    std::int64_t parent = 0;
    bool shown = false;

    explicit Plugin (const clap_host_t* h);

    static Plugin& of (const clap_plugin_t* p) { return *static_cast<Plugin*> (p->plugin_data); }
    template <typename T> const T* hostExtension (const char* id) const { return static_cast<const T*> (host->get_extension (host, id)); }

    void say (const std::string& text, clap_log_severity severity = CLAP_LOG_ERROR) const
    {
        if (const auto* log = hostExtension<clap_host_log_t> (CLAP_EXT_LOG))
            log->log (host, severity, text.c_str());
        else
            std::fprintf (stderr, "HoSTage: %s\n", text.c_str());
    }

    // ---- HoSTage's life, main thread ------------------------------------------------------------

    void readParameters (const cv::Value& reply)
    {
        const auto* list = reply.find ("parameters");
        if (list == nullptr || ! list->isArray() || list->asArray().size() != (size_t) daw::parameterCount)
            return;
        std::uint32_t changed = 0;
        for (int i = 0; i < daw::parameterCount; ++i)
            if (const auto& value = list->asArray()[(size_t) i]; value.isNumber())
                if (const auto now = inRange (i, value.asNumber()); values[(size_t) i].exchange (now) != now)
                    changed |= 1u << i;
        tellHost (changed);
    }

    void tellHost (std::uint32_t changed)
    {
        if (changed == 0)
            return;
        toHost.fetch_or (changed);
        if (const auto* params = hostExtension<clap_host_params_t> (CLAP_EXT_PARAMS))
            params->request_flush (host);
    }

    cv::Value parameterList() const
    {
        cv::Array list;
        for (const auto& value : values)
            list.push_back (cv::Value (static_cast<double> (value.load())));
        return cv::Value (std::move (list));
    }

    /** HoSTage is running, started now if it was not: a DAW that only looks at its plug-ins, or
        opens a project with this one switched off, never starts it. */
    bool ensureHostage()
    {
        if (hostage != nullptr && hostage->isAlive())
            return true;
        drop();
        const auto program = HostageProcess::findProgram();
        if (program.empty())
        {
            problem = "HoSTage itself was not found on this computer. Install it again with its own installer.";
            say (problem);
            return false;
        }

        auto fresh = std::make_unique<HostageProcess> (HostageProcess::News {
            [this] (int index, float value)
            {
                if (index < 0 || index >= daw::parameterCount)
                    return;
                values[(size_t) index].store (inRange (index, value));
                tellHost (1u << index);
            },
            [this] (bool rackEdited)
            {
                if (rackEdited) edited.store (true);
                retimed.store (true);
                host->request_callback (host);
            },
            [this] { gone.store (true); host->request_callback (host); } });
        std::string error;
        if (! fresh->start (program, error))
        {
            problem = "HoSTage could not start: " + error;
            say (problem);
            return false;
        }
        problem.clear();
        if (rack.isObject())
            sendProject (*fresh);
        {
            const std::scoped_lock lock (processLock);
            hostage = std::move (fresh);
        }
        if (active)
            prepare();
        return true;
    }

    void drop()
    {
        std::unique_ptr<HostageProcess> old;
        const std::scoped_lock lock (processLock);
        old.swap (hostage);
        gone.store (false);
        if (old != nullptr)
            shown = false;
    }

    void sendProject (HostageProcess& to)
    {
        // Loading a rack answers when its plug-ins are on their way, which can take a while.
        if (const auto reply = to.request (MessageType::setState, cv::Value (cv::Object { { "rack", rack }, { "parameters", parameterList() } }), 60000))
        {
            readParameters (*reply);
            if (const auto* timing = reply->find ("timing"))
                to.readTiming (*timing);
        }
    }

    /** With the audio thread held off: what it waits for is stopped and started in there. */
    void prepare()
    {
        const std::scoped_lock lock (processLock);
        if (hostage == nullptr)
            return;
        const auto reply = hostage->request (MessageType::prepare, cv::Value (cv::Object {
            { "sampleRate", cv::Value (sampleRate) },
            { "blockSize", cv::Value (static_cast<double> (maxFrames)) },
            { "offline", cv::Value (offline ? 1.0 : 0.0) } }), 30000);
        if (reply)
            hostage->readTiming (*reply);
        restartedFor = hostage->latency();
    }

    void onMainThread()
    {
        if (gone.exchange (false) && hostage != nullptr && ! hostage->isAlive())
        {
            const bool worthAnotherTry = hostage->secondsAlive() > 10.0;
            const bool wasShown = shown;
            say ("HoSTage stopped" + std::string (worthAnotherTry ? "; it is started again with the rack as last saved" : " right after it started"));
            drop();
            if (worthAnotherTry && (active || wasShown) && ensureHostage() && wasShown)
                show();
        }
        if (hostage != nullptr)
            if (const auto moved = toHostage.exchange (0))
                for (int i = 0; i < daw::parameterCount; ++i)
                    if (moved & (1u << i))
                        hostage->send (MessageType::setParameter, cv::Value (cv::Object {
                            { "index", cv::Value (static_cast<double> (i)) }, { "value", cv::Value (static_cast<double> (values[(size_t) i].load())) } }));
        if (edited.exchange (false))
            if (const auto* state = hostExtension<clap_host_state_t> (CLAP_EXT_STATE))
                state->mark_dirty (host);
        if (retimed.exchange (false) && active && hostage != nullptr && hostage->latency() != restartedFor)
        {
            restartedFor = hostage->latency();
            host->request_restart (host);
        }
    }

    // ---- Parameters and sound -------------------------------------------------------------------

    void take (const clap_event_header_t* event)
    {
        if (event->space_id != CLAP_CORE_EVENT_SPACE_ID)
            return;
        const auto at = static_cast<int> (event->time);
        switch (event->type)
        {
            case CLAP_EVENT_PARAM_VALUE:
            {
                const auto& change = *reinterpret_cast<const clap_event_param_value_t*> (event);
                if (change.param_id < (clap_id) daw::parameterCount)
                {
                    values[change.param_id].store (inRange ((int) change.param_id, change.value));
                    toHostage.fetch_or (1u << change.param_id);
                }
                break;
            }
            case CLAP_EVENT_MIDI:
                midi.add (at, reinterpret_cast<const clap_event_midi_t*> (event)->data[0],
                          reinterpret_cast<const clap_event_midi_t*> (event)->data[1], reinterpret_cast<const clap_event_midi_t*> (event)->data[2]);
                break;
            case CLAP_EVENT_MIDI_SYSEX:
                midi.add (at, reinterpret_cast<const clap_event_midi_sysex_t*> (event)->buffer,
                          static_cast<int> (reinterpret_cast<const clap_event_midi_sysex_t*> (event)->size));
                break;
            case CLAP_EVENT_NOTE_ON:
            case CLAP_EVENT_NOTE_OFF:
            case CLAP_EVENT_NOTE_CHOKE:
            {
                const auto& note = *reinterpret_cast<const clap_event_note_t*> (event);
                const auto velocity = static_cast<std::uint8_t> (std::clamp (std::lround (note.velocity * 127.0), 0l, 127l));
                const bool on = event->type == CLAP_EVENT_NOTE_ON;
                // -1 is "every channel" or "every key" of a release.
                for (int c = std::max<int> (0, note.channel), lastC = note.channel < 0 && ! on ? 15 : c; c <= lastC; ++c)
                {
                    if (note.key < 0)
                    {
                        if (! on) midi.add (at, static_cast<std::uint8_t> (0xb0 | (c & 15)), 123, 0);
                    }
                    else
                        midi.add (at, static_cast<std::uint8_t> ((on ? 0x90 : 0x80) | (c & 15)), static_cast<std::uint8_t> (note.key & 127),
                                  on ? std::max<std::uint8_t> (1, velocity) : velocity);
                }
                break;
            }
            default: break;
        }
    }

    void tellMovedIn (const clap_output_events_t* out)
    {
        const auto moved = toHost.exchange (0);
        std::uint32_t refused = 0;
        for (int i = 0; i < daw::parameterCount && out != nullptr; ++i)
        {
            if ((moved & (1u << i)) == 0)
                continue;
            clap_event_param_gesture_t gesture {};
            gesture.header = { sizeof gesture, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_GESTURE_BEGIN, 0 };
            gesture.param_id = (clap_id) i;
            if (! out->try_push (out, &gesture.header))
            {
                refused |= 1u << i;
                continue;
            }
            clap_event_param_value_t value {};
            value.header = { sizeof value, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
            value.param_id = (clap_id) i;
            value.note_id = value.port_index = value.channel = value.key = -1;
            value.value = values[(size_t) i].load();
            if (! out->try_push (out, &value.header))
                refused |= 1u << i;
            gesture.header.type = CLAP_EVENT_PARAM_GESTURE_END;
            out->try_push (out, &gesture.header);
        }
        toHost.fetch_or (refused);
    }

    void flush (const clap_input_events_t* in, const clap_output_events_t* out)
    {
        for (std::uint32_t i = 0, n = in != nullptr ? in->size (in) : 0; i < n; ++i)
            if (const auto* event = in->get (in, i); event != nullptr && event->type == CLAP_EVENT_PARAM_VALUE)
                take (event);
        if (toHostage.load() != 0)
            host->request_callback (host);
        tellMovedIn (out);
    }

    clap_process_status process (const clap_process_t& p)
    {
        const auto frames = p.frames_count;
        // What a late block could not hand over: the notes are gone with their moment, everything
        // else (releases, pedals) is still due.
        kept.clear();
        for (const auto event : midi)
            if ((event.data[0] & 0xf0) != 0x90 || event.size < 3 || event.data[2] == 0)
                kept.add (0, event.data, event.size);
        midi.swap (kept);
        if (silenceNotes.exchange (false))
            for (int c = 0; c < 16; ++c)
            {
                midi.add (0, static_cast<std::uint8_t> (0xb0 | c), 64, 0);
                midi.add (0, static_cast<std::uint8_t> (0xb0 | c), 123, 0);
            }
        for (std::uint32_t i = 0, n = p.in_events != nullptr ? p.in_events->size (p.in_events) : 0; i < n; ++i)
            if (const auto* event = p.in_events->get (p.in_events, i))
                take (event);
        tellMovedIn (p.out_events);

        const float* in[daw::inputChannels] {};
        float* out[daw::outputChannels] {};
        if (p.audio_inputs_count > 0 && p.audio_inputs[0].data32 != nullptr)
            for (std::uint32_t c = 0; c < std::min<std::uint32_t> (p.audio_inputs[0].channel_count, daw::inputChannels); ++c)
                in[c] = p.audio_inputs[0].data32[c];
        for (std::uint32_t port = 0; port < std::min<std::uint32_t> (p.audio_outputs_count, outputPorts); ++port)
            if (p.audio_outputs[port].data32 != nullptr)
                for (std::uint32_t c = 0; c < std::min (p.audio_outputs[port].channel_count, 2u); ++c)
                    out[port * 2 + c] = p.audio_outputs[port].data32[c];

        std::unique_lock lock (processLock, std::try_to_lock);
        if (! lock.owns_lock() || hostage == nullptr)
        {
            for (auto* channel : out)
                if (channel != nullptr)
                    std::fill_n (channel, frames, 0.0f);
            return CLAP_PROCESS_CONTINUE;
        }

        HostageProcess::Block block;
        block.waitMs = offline ? 20000 : std::max (2, static_cast<int> (frames * 1000.0 / sampleRate));
        if (const auto* t = p.transport)
        {
            if (t->flags & CLAP_TRANSPORT_HAS_TEMPO)
            {
                block.bpm = t->tempo;
                block.transportFlags |= plugin_worker::transportBpmValid;
            }
            if (t->flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE)
            {
                block.numerator = t->tsig_num;
                block.denominator = t->tsig_denom;
                block.transportFlags |= plugin_worker::transportTimeSignatureValid;
            }
            if (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE)
                block.ppq = static_cast<double> (t->song_pos_beats) / static_cast<double> (CLAP_BEATTIME_FACTOR);
            if (t->flags & CLAP_TRANSPORT_IS_PLAYING)
                block.transportFlags |= plugin_worker::transportPlaying;
        }

        // Blocks longer than the shared memory holds, or than HoSTage was prepared for (an LV2 host's
        // now and then), go in parts.
        const auto step = std::clamp (maxFrames, 1u, hostage->maxFrames());
        const bool whole = frames <= step;
        for (std::uint32_t done = 0; done < frames; done += step)
        {
            const auto part = std::min (step, frames - done);
            const float* inPart[daw::inputChannels] {};
            float* outPart[daw::outputChannels] {};
            for (int c = 0; c < daw::inputChannels; ++c) inPart[c] = in[c] != nullptr ? in[c] + done : nullptr;
            for (int c = 0; c < daw::outputChannels; ++c) outPart[c] = out[c] != nullptr ? out[c] + done : nullptr;
            auto* events = &midi;
            if (! whole)
            {
                kept.clear();
                for (const auto event : midi)
                    if (event.time >= (int) done && event.time < (int) (done + part))
                        kept.add (event.time - (int) done, event.data, event.size);
                events = &kept;
            }

            std::array<plugin_worker::ParameterEvent, daw::parameterCount> changes;
            size_t count = 0;
            const auto moved = toHostage.exchange (0);
            for (int i = 0; i < daw::parameterCount; ++i)
                if (moved & (1u << i))
                    changes[count++] = { (std::uint32_t) i, 0, values[(size_t) i].load(), 0 };

            block.in = inPart;
            block.out = outPart;
            block.frames = part;
            block.parameters = { changes.data(), count };
            bool taken = false;
            hostage->exchange (block, *events, taken);
            if (! taken)
                toHostage.fetch_or (moved);
            block.ppq += part * block.bpm / (60.0 * sampleRate);
        }
        if (! whole)
            midi.clear();
        return CLAP_PROCESS_CONTINUE;
    }

    // ---- The project ------------------------------------------------------------------------------

    bool save (const clap_ostream_t* stream)
    {
        if (hostage != nullptr)
            if (const auto reply = hostage->request (MessageType::getState, {}, 30000))
            {
                if (const auto* now = reply->find ("rack"); now != nullptr && now->isObject())
                    rack = *now;
                readParameters (*reply);
            }
        const auto text = cv::write (cv::Value (cv::Object {
            { "hostagePlugin", cv::Value (1.0) },
            { "width", cv::Value (static_cast<double> (width)) },
            { "height", cv::Value (static_cast<double> (height)) },
            { "parameters", parameterList() },
            { "rack", rack } }));
        for (size_t at = 0; at < text.size();)
        {
            const auto wrote = stream->write (stream, text.data() + at, text.size() - at);
            if (wrote <= 0)
                return false;
            at += static_cast<size_t> (wrote);
        }
        return true;
    }

    bool load (const clap_istream_t* stream)
    {
        std::string text;
        char buffer[65536];
        for (;;)
        {
            const auto got = stream->read (stream, buffer, sizeof buffer);
            if (got < 0)
                return false;
            if (got == 0)
                break;
            text.append (buffer, static_cast<size_t> (got));
        }
        cv::Value saved;
        try { saved = cv::parse (text); }
        catch (const std::exception&) { return false; }
        if (! saved.isObject() || saved.find ("hostagePlugin") == nullptr)
            return false;
        const auto size = [&saved] (const char* key, int otherwise, int least)
        {
            const auto* value = saved.find (key);
            return value != nullptr && value->isNumber() ? std::clamp (static_cast<int> (value->asNumber()), least, 16384) : otherwise;
        };
        width = size ("width", width, daw::minimumWidth);
        height = size ("height", height, daw::minimumHeight);
        readParameters (saved);
        toHostage.store (0);
        const auto* savedRack = saved.find ("rack");
        rack = savedRack != nullptr ? *savedRack : cv::Value();
        if (hostage != nullptr && hostage->isAlive() && rack.isObject())
            sendProject (*hostage);
        return true;
    }

    // ---- The window ---------------------------------------------------------------------------------

    double pixels() const
    {
        if (scale > 0.0)
            return scale;
       #if defined (_WIN32)
        return GetDpiForSystem() / 96.0;
       #else
        return 1.0;
       #endif
    }
    std::uint32_t inPixels (int size) const { return static_cast<std::uint32_t> (std::lround (size * pixels())); }

    bool show()
    {
        if (! ensureHostage())
        {
            tellUser();
            return false;
        }
        const auto reply = hostage->request (MessageType::editorOpen, cv::Value (cv::Object {
            { "parent", cv::Value (static_cast<double> (parent)) },
            { "width", cv::Value (static_cast<double> (inPixels (width))) },
            { "height", cv::Value (static_cast<double> (inPixels (height))) } }), 20000);
        const auto* answer = reply ? reply->find ("shown") : nullptr;
        shown = answer != nullptr && answer->isBool() && answer->asBool();
        if (! shown)
            say ("HoSTage could not show its window here");
        return shown;
    }

    // Waits until HoSTage has its window out: the DAW destroys its own right after this, and with
    // it everything still inside.
    void hide()
    {
        if (shown && hostage != nullptr)
            hostage->request (MessageType::editorClose, {}, 5000);
        shown = false;
    }

    void tellUser() const
    {
       #if defined (_WIN32)
        MessageBoxW (reinterpret_cast<HWND> (static_cast<std::intptr_t> (parent)), cb::pathFromUtf8 (problem).wstring().c_str(),
                     L"HoSTage", MB_OK | MB_ICONWARNING);
       #endif
    }
};

// ---- CLAP's tables -----------------------------------------------------------------------------------

const clap_plugin_audio_ports_t audioPorts {
    [] (const clap_plugin_t*, bool input) { return input ? 1u : (std::uint32_t) outputPorts; },
    [] (const clap_plugin_t*, std::uint32_t index, bool input, clap_audio_port_info_t* info)
    {
        if (index >= (input ? 1u : (std::uint32_t) outputPorts))
            return false;
        *info = {};
        info->id = index;
        copyText (info->name, input ? "Live input" : outputNames[index]);
        // The live input is for who wants it: HoSTage is an instrument.
        info->flags = ! input && index == 0 ? CLAP_AUDIO_PORT_IS_MAIN : 0;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = CLAP_INVALID_ID;
        return true;
    } };

const clap_plugin_note_ports_t notePorts {
    [] (const clap_plugin_t*, bool input) { return input ? 1u : 0u; },
    [] (const clap_plugin_t*, std::uint32_t index, bool input, clap_note_port_info_t* info)
    {
        if (index != 0 || ! input)
            return false;
        *info = {};
        info->supported_dialects = CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_CLAP;
        info->preferred_dialect = CLAP_NOTE_DIALECT_MIDI;
        copyText (info->name, "MIDI In");
        return true;
    } };

const clap_plugin_params_t params {
    [] (const clap_plugin_t*) { return (std::uint32_t) daw::parameterCount; },
    [] (const clap_plugin_t*, std::uint32_t index, clap_param_info_t* info)
    {
        if (index >= (std::uint32_t) daw::parameterCount)
            return false;
        *info = {};
        info->id = index;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE | (index == (std::uint32_t) daw::scene ? CLAP_PARAM_IS_STEPPED : 0u);
        copyText (info->name, index == (std::uint32_t) daw::scene ? "Scene" : index == (std::uint32_t) daw::masterLevel ? "Master Level"
                                                                            : "Macro " + std::to_string (index + 1));
        info->max_value = largest ((int) index);
        info->default_value = initial ((int) index);
        return true;
    },
    [] (const clap_plugin_t* p, clap_id id, double* value)
    {
        if (id >= (clap_id) daw::parameterCount)
            return false;
        *value = Plugin::of (p).values[id].load();
        return true;
    },
    [] (const clap_plugin_t*, clap_id id, double value, char* text, std::uint32_t size)
    {
        if (id >= (clap_id) daw::parameterCount)
            return false;
        if (id == (clap_id) daw::scene)
        {
            if (const auto scene = std::lround (value); scene < 1) std::snprintf (text, size, "None");
            else std::snprintf (text, size, "%ld", scene);
        }
        else
            std::snprintf (text, size, "%.0f %%", value * 100.0);
        return true;
    },
    [] (const clap_plugin_t*, clap_id id, const char* text, double* value)
    {
        if (id >= (clap_id) daw::parameterCount)
            return false;
        char* end = nullptr;
        const auto number = std::strtod (text, &end);
        if (end == text && id != (clap_id) daw::scene)
            return false;
        *value = inRange ((int) id, id == (clap_id) daw::scene ? number : number / 100.0);
        return true;
    },
    [] (const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out) { Plugin::of (p).flush (in, out); } };

const clap_plugin_state_t state {
    [] (const clap_plugin_t* p, const clap_ostream_t* stream) { return Plugin::of (p).save (stream); },
    [] (const clap_plugin_t* p, const clap_istream_t* stream) { return Plugin::of (p).load (stream); } };

const clap_plugin_latency_t latency {
    [] (const clap_plugin_t* p) { auto& self = Plugin::of (p); return self.hostage != nullptr ? (std::uint32_t) std::max (0, self.hostage->latency()) : 0u; } };

const clap_plugin_tail_t tail {
    [] (const clap_plugin_t* p)
    {
        auto& self = Plugin::of (p);
        std::unique_lock lock (self.processLock, std::try_to_lock);
        if (! lock.owns_lock() || self.hostage == nullptr)
            return 0u;
        return (std::uint32_t) std::clamp (self.hostage->tail() * self.sampleRate, 0.0, 2147483647.0);
    } };

const clap_plugin_render_t render {
    [] (const clap_plugin_t*) { return false; },
    [] (const clap_plugin_t* p, clap_plugin_render_mode mode)
    {
        auto& self = Plugin::of (p);
        const bool offline = mode == CLAP_RENDER_OFFLINE;
        if (offline != self.offline)
        {
            self.offline = offline;
            if (self.active)
                self.prepare();
        }
        return true;
    } };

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

const clap_plugin_gui_t gui {
    [] (const clap_plugin_t*, const char* api, bool floating)
    {
       #if defined (__APPLE__)
        return false;   // no window of another process inside the DAW's there
       #else
        return ! floating && std::strcmp (api, windowApi()) == 0;
       #endif
    },
    [] (const clap_plugin_t*, const char** api, bool* floating) { *api = windowApi(); *floating = false; return true; },
    [] (const clap_plugin_t*, const char* api, bool floating) { return ! floating && std::strcmp (api, windowApi()) == 0; },
    [] (const clap_plugin_t* p) { auto& self = Plugin::of (p); self.hide(); self.parent = 0; },
    [] (const clap_plugin_t* p, double scale)
    {
        if (! (scale > 0.0)) return false;
        Plugin::of (p).scale = scale;
        return true;
    },
    [] (const clap_plugin_t* p, std::uint32_t* width, std::uint32_t* height)
    {
        auto& self = Plugin::of (p);
        *width = self.inPixels (self.width);
        *height = self.inPixels (self.height);
        return true;
    },
    [] (const clap_plugin_t*) { return true; },
    [] (const clap_plugin_t*, clap_gui_resize_hints_t* hints) { *hints = { true, true, false, 0, 0 }; return true; },
    [] (const clap_plugin_t* p, std::uint32_t* width, std::uint32_t* height)
    {
        auto& self = Plugin::of (p);
        *width = std::max (*width, self.inPixels (daw::minimumWidth));
        *height = std::max (*height, self.inPixels (daw::minimumHeight));
        return true;
    },
    [] (const clap_plugin_t* p, std::uint32_t width, std::uint32_t height)
    {
        auto& self = Plugin::of (p);
        self.width = std::max (daw::minimumWidth, static_cast<int> (std::lround (width / self.pixels())));
        self.height = std::max (daw::minimumHeight, static_cast<int> (std::lround (height / self.pixels())));
        if (self.shown && self.hostage != nullptr)
            self.hostage->send (MessageType::editorResize, cv::Value (cv::Object { { "width", cv::Value (static_cast<double> (width)) },
                                                                                 { "height", cv::Value (static_cast<double> (height)) } }));
        return true;
    },
    [] (const clap_plugin_t* p, const clap_window_t* window)
    {
        auto& self = Plugin::of (p);
       #if defined (_WIN32)
        self.parent = static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (window->win32));
       #else
        self.parent = static_cast<std::int64_t> (window->x11);
       #endif
        return self.parent != 0;
    },
    [] (const clap_plugin_t*, const clap_window_t*) { return false; },
    [] (const clap_plugin_t*, const char*) {},
    [] (const clap_plugin_t* p) { return Plugin::of (p).show(); },
    [] (const clap_plugin_t* p) { Plugin::of (p).hide(); return true; } };

Plugin::Plugin (const clap_host_t* h)
    : clap { &descriptor, this,
             [] (const clap_plugin_t*) { return true; },
             [] (const clap_plugin_t* p) { delete &Plugin::of (p); },
             [] (const clap_plugin_t* p, double rate, std::uint32_t, std::uint32_t frames)
             {
                 auto& self = Plugin::of (p);
                 self.sampleRate = rate;
                 self.maxFrames = frames;
                 self.midi.clear();
                 // Without HoSTage it still plays, silence: the project opens and keeps its rack.
                 if (self.ensureHostage())
                     self.prepare();
                 self.active = true;
                 return true;
             },
             [] (const clap_plugin_t* p)
             {
                 auto& self = Plugin::of (p);
                 self.active = false;
                 const std::scoped_lock lock (self.processLock);
                 if (self.hostage != nullptr)
                     self.hostage->request (MessageType::release, {}, 5000);
             },
             [] (const clap_plugin_t*) { return true; },
             [] (const clap_plugin_t* p) { Plugin::of (p).silenceNotes.store (true); },
             [] (const clap_plugin_t* p) { Plugin::of (p).silenceNotes.store (true); },
             [] (const clap_plugin_t* p, const clap_process_t* block) { return Plugin::of (p).process (*block); },
             [] (const clap_plugin_t*, const char* id) -> const void*
             {
                 if (! std::strcmp (id, CLAP_EXT_AUDIO_PORTS)) return &audioPorts;
                 if (! std::strcmp (id, CLAP_EXT_NOTE_PORTS)) return &notePorts;
                 if (! std::strcmp (id, CLAP_EXT_PARAMS)) return &params;
                 if (! std::strcmp (id, CLAP_EXT_STATE)) return &state;
                 if (! std::strcmp (id, CLAP_EXT_LATENCY)) return &latency;
                 if (! std::strcmp (id, CLAP_EXT_TAIL)) return &tail;
                 if (! std::strcmp (id, CLAP_EXT_RENDER)) return &render;
                 if (! std::strcmp (id, CLAP_EXT_GUI)) return &gui;
                 return nullptr;
             },
             [] (const clap_plugin_t* p) { Plugin::of (p).onMainThread(); } },
      host (h)
{
    for (int i = 0; i < daw::parameterCount; ++i)
        values[(size_t) i].store (static_cast<float> (initial (i)));
}

const clap_plugin_factory_t factory {
    [] (const clap_plugin_factory_t*) { return 1u; },
    [] (const clap_plugin_factory_t*, std::uint32_t index) { return index == 0 ? &descriptor : nullptr; },
    [] (const clap_plugin_factory_t*, const clap_host_t* host, const char* id) -> const clap_plugin_t*
    {
        if (host == nullptr || ! clap_version_is_compatible (host->clap_version) || std::strcmp (id, descriptor.id) != 0)
            return nullptr;
        return &(new Plugin (host))->clap;
    } };
}

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry {
    CLAP_VERSION,
    [] (const char*) { return true; },
    [] {},
    [] (const char* id) -> const void* { return std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &factory : nullptr; }
};
