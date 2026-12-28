// AUv2 instrument front end for the baked player. The panel controls external
// devices, so its audio input is silence and the host receives silent stereo.
#include <AudioToolbox/AudioToolbox.h>
#include <clap/clap.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include <vector>

const void* CLAP_ABI probeFactory (const char*);

namespace
{
struct Unit : AudioComponentPlugInInterface
{
    const clap_plugin_t* player = nullptr;
    std::atomic<bool> callback {};
    CFRunLoopTimerRef timer = nullptr;
    clap_host_t host {
        CLAP_VERSION, this, "Panel AU", "Modus Operandi", "https://github.com/Ted-juh/CEditor", "1",
        [] (const clap_host_t*, const char*) -> const void* { return nullptr; },
        [] (const clap_host_t*) {}, [] (const clap_host_t*) {},
        [] (const clap_host_t* h) { static_cast<Unit*> (h->host_data)->callback.store (true); }
    };
    bool active = false;
    UInt32 limit = 4096;
    double rate = 44100;
    std::vector<float> silence;
    std::array<clap_event_midi_t, 512> midi {};
    UInt32 queued = 0;

    Unit() : AudioComponentPlugInInterface { openUnit, closeUnit, lookup, nullptr } {}

    static OSStatus openUnit (void* ptr, AudioComponentInstance)
    {
        auto& u = *static_cast<Unit*> (ptr);
        auto* f = static_cast<const clap_plugin_factory_t*> (probeFactory (CLAP_PLUGIN_FACTORY_ID));
        auto* d = f->get_plugin_descriptor (f, 0);
        if (!d) return kAudioUnitErr_FailedInitialization;
        u.player = f->create_plugin (f, &u.host, d->id);
        if (!u.player || !u.player->init (u.player)) return kAudioUnitErr_FailedInitialization;
        CFRunLoopTimerContext context { 0, ptr, nullptr, nullptr, nullptr };
        u.timer = CFRunLoopTimerCreate (nullptr, CFAbsoluteTimeGetCurrent(), 1.0 / 30, 0, 0,
            [] (CFRunLoopTimerRef, void* data) {
                auto& unit = *static_cast<Unit*> (data);
                if (unit.callback.exchange (false)) unit.player->on_main_thread (unit.player);
            }, &context);
        if (!u.timer) return kAudioUnitErr_FailedInitialization;
        CFRunLoopAddTimer (CFRunLoopGetMain(), u.timer, kCFRunLoopCommonModes);
        return noErr;
    }

    static OSStatus closeUnit (void* ptr)
    {
        auto* u = static_cast<Unit*> (ptr);
        if (u->timer) { CFRunLoopTimerInvalidate (u->timer); CFRelease (u->timer); }
        stop (u);
        if (u->player) u->player->destroy (u->player);
        delete u;
        return noErr;
    }

    static OSStatus start (Unit* u)
    {
        if (u->active) return noErr;
        try { u->silence.resize (2 * u->limit); }
        catch (...) { return memFullErr; }
        auto* p = u->player;
        if (!p->activate (p, u->rate, 1, u->limit)) return kAudioUnitErr_FailedInitialization;
        if (!p->start_processing (p)) { p->deactivate (p); return kAudioUnitErr_FailedInitialization; }
        u->active = true;
        return noErr;
    }

    static OSStatus stop (Unit* u)
    {
        if (u->active)
        {
            u->player->stop_processing (u->player);
            u->player->deactivate (u->player);
            u->active = false;
        }
        u->queued = 0;
        return noErr;
    }

    AudioStreamBasicDescription format() const
    {
        return { rate, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved,
                 4, 1, 4, 2, 32, 0 };
    }

    static OSStatus info (Unit*, UInt32 key, UInt32 scope, UInt32 element, UInt32* size, Boolean* writable)
    {
        if (element) return kAudioUnitErr_InvalidElement;
        UInt32 bytes = sizeof (UInt32);
        bool canSet = false;
        switch (key)
        {
            case kAudioUnitProperty_ElementCount: break;
            case kAudioUnitProperty_MaximumFramesPerSlice: canSet = true; break;
            case kAudioUnitProperty_SampleRate: bytes = sizeof (double); canSet = true; break;
            case kAudioUnitProperty_StreamFormat:
                if (scope != kAudioUnitScope_Output) return kAudioUnitErr_InvalidScope;
                bytes = sizeof (AudioStreamBasicDescription); canSet = true; break;
            case kAudioUnitProperty_Latency:
            case kAudioUnitProperty_TailTime: bytes = sizeof (double); break;
            default: return kAudioUnitErr_InvalidProperty;
        }
        if (size) *size = bytes;
        if (writable) *writable = canSet;
        return noErr;
    }

    static OSStatus get (Unit* u, UInt32 key, UInt32 scope, UInt32 element, void* out, UInt32* size)
    {
        UInt32 bytes;
        if (auto err = info (u, key, scope, element, &bytes, nullptr)) return err;
        if (!out || !size || *size < bytes) return paramErr;
        *size = bytes;
        switch (key)
        {
            case kAudioUnitProperty_ElementCount: *static_cast<UInt32*> (out) = scope == kAudioUnitScope_Input ? 0 : 1; break;
            case kAudioUnitProperty_MaximumFramesPerSlice: *static_cast<UInt32*> (out) = u->limit; break;
            case kAudioUnitProperty_StreamFormat: *static_cast<AudioStreamBasicDescription*> (out) = u->format(); break;
            default: *static_cast<double*> (out) = key == kAudioUnitProperty_SampleRate ? u->rate : 0;
        }
        return noErr;
    }

    static OSStatus set (Unit* u, UInt32 key, UInt32 scope, UInt32 element, const void* data, UInt32 size)
    {
        UInt32 bytes;
        Boolean writable;
        if (auto err = info (u, key, scope, element, &bytes, &writable)) return err;
        if (!writable) return kAudioUnitErr_PropertyNotWritable;
        if (!data || size != bytes) return paramErr;
        if (u->active) return kAudioUnitErr_Initialized;
        if (key == kAudioUnitProperty_MaximumFramesPerSlice)
        {
            auto n = *static_cast<const UInt32*> (data);
            if (!n || n > 1048576) return paramErr;
            u->limit = n;
            return noErr;
        }
        double hz;
        if (key == kAudioUnitProperty_StreamFormat)
        {
            auto& f = *static_cast<const AudioStreamBasicDescription*> (data);
            auto expected = u->format();
            expected.mSampleRate = hz = f.mSampleRate;
            if (std::memcmp (&expected, &f, sizeof f)) return kAudioUnitErr_FormatNotSupported;
        }
        else hz = *static_cast<const double*> (data);
        if (!std::isfinite (hz) || hz <= 0) return kAudioUnitErr_FormatNotSupported;
        u->rate = hz;
        return noErr;
    }

    static OSStatus message (Unit* u, UInt32 status, UInt32 a, UInt32 b, UInt32 offset)
    {
        if (!u->active) return kAudioUnitErr_Uninitialized;
        if (u->queued == u->midi.size() || offset >= u->limit) return paramErr;
        u->midi[u->queued++] = {{sizeof (clap_event_midi_t), offset, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0},
                                0, {uint8_t (status), uint8_t (a), uint8_t (b)}};
        return noErr;
    }

    static OSStatus render (Unit* u, AudioUnitRenderActionFlags* flags, const AudioTimeStamp*,
                            UInt32 bus, UInt32 frames, AudioBufferList* list)
    {
        if (!u->active) return kAudioUnitErr_Uninitialized;
        if (bus || !list || list->mNumberBuffers != 2) return paramErr;
        if (frames > u->limit) return kAudioUnitErr_TooManyFramesToProcess;
        float* channels[2];
        for (unsigned i = 0; i < 2; ++i)
        {
            auto& buf = list->mBuffers[i];
            if (!buf.mData) buf.mData = u->silence.data() + i * u->limit;
            else if (buf.mDataByteSize < frames * sizeof (float)) return paramErr;
            buf.mDataByteSize = frames * sizeof (float);
            std::memset (buf.mData, 0, buf.mDataByteSize);
            channels[i] = static_cast<float*> (buf.mData);
        }
        clap_input_events_t input { u,
            [] (const clap_input_events_t* e) { return static_cast<Unit*> (e->ctx)->queued; },
            [] (const clap_input_events_t* e, uint32_t i) -> const clap_event_header_t* {
                return &static_cast<Unit*> (e->ctx)->midi[i].header;
            } };
        clap_output_events_t output { nullptr,
            [] (const clap_output_events_t*, const clap_event_header_t*) { return true; } };
        clap_audio_buffer_t stereo { channels, nullptr, 2, 0, 3 };
        clap_process_t block {};
        block.steady_time = -1;
        block.frames_count = frames;
        block.audio_inputs = block.audio_outputs = &stereo;
        block.audio_inputs_count = block.audio_outputs_count = 1;
        block.in_events = &input;
        block.out_events = &output;
        auto result = u->player->process (u->player, &block);
        u->queued = 0;
        if (flags) *flags |= kAudioUnitRenderAction_OutputIsSilence;
        return result == CLAP_PROCESS_ERROR ? kAudioUnitErr_CannotDoInCurrentContext : noErr;
    }

    static AudioComponentMethod lookup (SInt16 selector)
    {
        switch (selector)
        {
            case kAudioUnitInitializeSelect: return reinterpret_cast<AudioComponentMethod> (start);
            case kAudioUnitUninitializeSelect: return reinterpret_cast<AudioComponentMethod> (stop);
            case kAudioUnitGetPropertyInfoSelect: return reinterpret_cast<AudioComponentMethod> (info);
            case kAudioUnitGetPropertySelect: return reinterpret_cast<AudioComponentMethod> (get);
            case kAudioUnitSetPropertySelect: return reinterpret_cast<AudioComponentMethod> (set);
            case kMusicDeviceMIDIEventSelect: return reinterpret_cast<AudioComponentMethod> (message);
            case kAudioUnitRenderSelect: return reinterpret_cast<AudioComponentMethod> (render);
            default: return nullptr;
        }
    }
};
}

extern "C" __attribute__((visibility("default")))
void* PanelAUFactory (const AudioComponentDescription* desc)
{
    if (!desc || desc->componentType != kAudioUnitType_MusicDevice) return nullptr;
    return new (std::nothrow) Unit;
}
