// AUv2 instrument front end for the baked player. The panel controls external
// devices, so its audio input is silence and the host receives silent stereo.
#include <AudioToolbox/AudioToolbox.h>
#include "AuPlayer.h"
#include "AuEvents.h"
#include "AuCocoa.h"
#include <AudioUnit/AudioUnitUtilities.h>
#include <CoreMIDI/MIDIServices.h>   // the packet list's layout only: nothing of CoreMIDI is linked
#include <algorithm>
#include <cstddef>
#include <cstdio>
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
    AudioComponentDescription identity {};
    const clap_plugin_params_t* params = nullptr;
    std::vector<clap_param_info_t> controls;
    std::atomic<bool> callback {};
    CFRunLoopTimerRef timer = nullptr;
    AudioUnit audioUnit = nullptr;
    au::ViewSession* view = nullptr;
    bool creatingView = false, tickingView = false;

    static const void* extension (const clap_host_t*, const char* id)
    {
        // Keep script timing on its normal fallback when the panel is closed.
        static const clap_host_timer_support_t timers {
            [] (const clap_host_t* h, uint32_t, clap_id* token) {
                auto& u = *static_cast<Unit*> (h->host_data);
                if (!u.creatingView) return false;
                u.tickingView = true;
                *token = 1;
                return true;
            },
            [] (const clap_host_t* h, clap_id) {
                static_cast<Unit*> (h->host_data)->tickingView = false;
                return true;
            }
        };
        static const au::Edits edits {
            [] (const clap_host_t* h, clap_id key, bool begin) {
                auto& u = *static_cast<Unit*> (h->host_data);
                AudioUnitEvent event {};
                event.mEventType = begin ? kAudioUnitEvent_BeginParameterChangeGesture
                                         : kAudioUnitEvent_EndParameterChangeGesture;
                event.mArgument.mParameter = { u.audioUnit, key, kAudioUnitScope_Global, 0 };
                AUEventListenerNotify (nullptr, nullptr, &event);
            },
            [] (const clap_host_t* h, clap_id key, float value) {
                auto& u = *static_cast<Unit*> (h->host_data);
                AudioUnitParameter param { u.audioUnit, key, kAudioUnitScope_Global, 0 };
                AUParameterSet (nullptr, nullptr, &param, value, 0);
            }
        };
        if (!std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &timers;
        if (!std::strcmp (id, au::editExtension)) return &edits;
        return nullptr;
    }

    clap_host_t host {
        CLAP_VERSION, this, "Panel AU", "Modus Operandi", "https://github.com/Ted-juh/CEditor", "1",
        extension,
        [] (const clap_host_t*) {}, [] (const clap_host_t*) {},
        [] (const clap_host_t* h) { static_cast<Unit*> (h->host_data)->callback.store (true); }
    };
    bool active = false;
    UInt32 limit = 4096;
    double rate = 44100;
    std::vector<float> silence;
    au::Events events;

    // The panel's MIDI, out to the host: a host that wants it sets a callback
    // (kAudioUnitProperty_MIDIOutputCallback), and each block's messages go to it as one packet
    // list, each stamped with its frame in the block. Set on the main thread and read on the
    // render thread. The function and its data are one thing to the host, so they are read
    // as a pair: the count is odd while the pair is being replaced, and a reader that saw it
    // odd, or saw it move, has halves that may not belong together and reads again.
    std::atomic<AUMIDIOutputCallback> midiOut { nullptr };
    std::atomic<void*> midiOutData { nullptr };
    std::atomic<unsigned> midiOutChanges { 0 };
    std::vector<Byte> midiList;                 // room for one block's packets, made in start()
    MIDIPacket* midiNext = nullptr;             // render thread: where the next packet goes

    struct MidiOut { AUMIDIOutputCallback call = nullptr; void* data = nullptr; };

    void setMidiOut (AUMIDIOutputCallback call, void* data)
    {
        midiOutChanges.fetch_add (1);
        midiOutData.store (data);
        midiOut.store (call);
        midiOutChanges.fetch_add (1);
    }

    MidiOut midiOutNow() const
    {
        for (int tries = 0; tries < 8; ++tries)
        {
            const auto before = midiOutChanges.load();
            const MidiOut pair { midiOut.load(), midiOutData.load() };
            if ((before & 1u) == 0 && midiOutChanges.load() == before) return pair;
        }
        return {};      // being replaced this instant: nowhere certain for this block's MIDI
    }

    // Messages one block's list had no room for, each as its length then its bytes, in order.
    // They go out at the start of the blocks that follow; a SysEx longer than a packet can
    // hold (65535 bytes) or than the list has room for goes out in parts, packet after
    // packet, which is how CoreMIDI carries a long SysEx. Made in start(); render thread.
    std::vector<Byte> midiCarry;
    size_t carryUsed = 0;                       // bytes of midiCarry in use
    UInt32 carrySent = 0;                       // how much of the first message has gone out

    MIDIPacketList* midiPackets() { return reinterpret_cast<MIDIPacketList*> (midiList.data()); }

    // How many bytes the next packet can hold: after it there must be room for the header of
    // the one after, which MIDIPacketNext points at.
    UInt32 midiRoom() const
    {
        const auto* end = midiList.data() + midiList.size();
        const auto* data = reinterpret_cast<const Byte*> (midiNext) + offsetof (MIDIPacket, data);
        if (data + sizeof (MIDIPacket) >= end) return 0;
        return UInt32 (std::min<size_t> (size_t (end - data) - sizeof (MIDIPacket), 65535));
    }

    void putPacket (UInt32 frame, const Byte* bytes, UInt32 n)
    {
        midiNext->timeStamp = frame;
        midiNext->length = UInt16 (n);
        std::memcpy (midiNext->data, bytes, n);
        ++midiPackets()->numPackets;
        midiNext = MIDIPacketNext (midiNext);
    }

    void addMidiOut (UInt32 frame, const Byte* bytes, UInt32 n)
    {
        if (midiNext == nullptr || n == 0) return;
        // Straight into this block's list, unless something is already waiting: that goes first.
        if (carryUsed == 0 && n <= midiRoom()) { putPacket (frame, bytes, n); return; }
        // Kept for the next block. One too long even for that is lost: there is nowhere to
        // say so from the render thread.
        if (midiCarry.size() - carryUsed < sizeof (UInt32) + size_t (n)) return;
        std::memcpy (midiCarry.data() + carryUsed, &n, sizeof (UInt32));
        std::memcpy (midiCarry.data() + carryUsed + sizeof (UInt32), bytes, n);
        carryUsed += sizeof (UInt32) + n;
    }

    // Start of a block: what the blocks before could not send, as far as this list has room.
    void sendCarried()
    {
        size_t at = 0;
        while (at < carryUsed)
        {
            UInt32 n = 0;
            std::memcpy (&n, midiCarry.data() + at, sizeof (UInt32));
            const auto* bytes = midiCarry.data() + at + sizeof (UInt32);
            const auto left = n - carrySent;
            const auto room = midiRoom();
            if (left <= room)
            {
                putPacket (0, bytes + carrySent, left);
                at += sizeof (UInt32) + n;
                carrySent = 0;
                continue;
            }
            // Only a SysEx may run on into another packet.
            if (bytes[0] == 0xf0 && room > 0)
            {
                putPacket (0, bytes + carrySent, room);
                carrySent += room;
            }
            break;
        }
        if (at > 0) std::memmove (midiCarry.data(), midiCarry.data() + at, carryUsed - at);
        carryUsed -= at;
    }

    Unit() : AudioComponentPlugInInterface { openUnit, closeUnit, lookup, nullptr } {}

    // The system does not call Close for a unit whose Open failed: what Open made (the player,
    // the unit itself) is taken down here.
    static OSStatus openUnit (void* ptr, AudioComponentInstance instance)
    {
        const auto status = openNow (ptr, instance);
        if (status != noErr) closeUnit (ptr);
        return status;
    }

    static OSStatus openNow (void* ptr, AudioComponentInstance instance)
    {
        auto& u = *static_cast<Unit*> (ptr);
        u.audioUnit = instance;
        auto* f = static_cast<const clap_plugin_factory_t*> (probeFactory (CLAP_PLUGIN_FACTORY_ID));
        auto* d = f->get_plugin_descriptor (f, 0);
        if (!d) return kAudioUnitErr_FailedInitialization;
        u.player = f->create_plugin (f, &u.host, d->id);
        if (!u.player || !u.player->init (u.player)) return kAudioUnitErr_FailedInitialization;
        CFRunLoopTimerContext context { 0, ptr, nullptr, nullptr, nullptr };
        u.params = static_cast<const clap_plugin_params_t*> (u.player->get_extension (u.player, CLAP_EXT_PARAMS));
        if (!u.params) return kAudioUnitErr_FailedInitialization;
        try { u.controls.resize (u.params->count (u.player)); }
        catch (...) { return memFullErr; }
        for (UInt32 i = 0; i < u.controls.size(); ++i)
            if (!u.params->get_info (u.player, i, &u.controls[i])) return kAudioUnitErr_FailedInitialization;
        u.timer = CFRunLoopTimerCreate (nullptr, CFAbsoluteTimeGetCurrent(), 1.0 / 30, 0, 0,
            [] (CFRunLoopTimerRef, void* data) {
                auto& unit = *static_cast<Unit*> (data);
                if (unit.tickingView)
                    if (auto* timers = static_cast<const clap_plugin_timer_support_t*> (
                            unit.player->get_extension (unit.player, CLAP_EXT_TIMER_SUPPORT)))
                        timers->on_timer (unit.player, 1);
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
        au::closeView (u->view);
        stop (u);
        if (u->player) u->player->destroy (u->player);
        delete u;
        return noErr;
    }

    static OSStatus start (Unit* u)
    {
        if (u->active) return noErr;
        try
        {
            u->midiList.resize (65536 + 2 * sizeof (MIDIPacketList));
            u->midiCarry.resize (262144);
        }
        catch (...) { return memFullErr; }
        u->carryUsed = 0;
        u->carrySent = 0;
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
        u->events.clear();
        return noErr;
    }

    AudioStreamBasicDescription format() const
    {
        return { rate, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved,
                 4, 1, 4, 2, 32, 0 };
    }

    static OSStatus readParameter (Unit* u, UInt32 id, UInt32 scope, UInt32 element, Float32* value)
    {
        if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
        if (element) return kAudioUnitErr_InvalidElement;
        if (!value) return paramErr;
        double current;
        if (!u->params->get_value (u->player, id, &current)) return kAudioUnitErr_InvalidParameter;
        *value = Float32 (current);
        return noErr;
    }

    auto control (UInt32 id) const
    {
        return std::find_if (controls.begin(), controls.end(), [id] (const auto& c) { return c.id == id; });
    }

    static OSStatus validate (Unit* u, UInt32 id, UInt32 scope, UInt32 element, Float32 value, UInt32 offset)
    {
        if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
        if (element) return kAudioUnitErr_InvalidElement;
        if (!std::isfinite (value) || u->control (id) == u->controls.end()) return kAudioUnitErr_InvalidParameter;
        if (offset >= u->limit) return paramErr;
        return noErr;
    }

    static OSStatus writeParameter (Unit* u, UInt32 id, UInt32 scope, UInt32 element, Float32 value, UInt32 offset)
    {
        if (auto err = validate (u, id, scope, element, value, offset)) return err;
        // Zero-offset UI edits must also work while the transport is stopped.
        if (!offset) return au::change (u->player, id, value) ? noErr : kAudioUnitErr_InvalidParameter;
        if (!u->active) return kAudioUnitErr_Uninitialized;
        return u->events.parameter (offset, id, value) ? noErr : kAudioUnitErr_CannotDoInCurrentContext;
    }

    static OSStatus schedule (Unit* u, const AudioUnitParameterEvent* changes, UInt32 count)
    {
        if (!u->active) return kAudioUnitErr_Uninitialized;
        if (count && !changes) return paramErr;
        if (count > u->events.available()) return kAudioUnitErr_CannotDoInCurrentContext;
        // Check the whole batch before publishing any events. No ramp flag is advertised.
        for (UInt32 i = 0; i < count; ++i)
        {
            const auto& c = changes[i];
            if (c.eventType != kParameterEvent_Immediate) return paramErr;
            const auto& v = c.eventValues.immediate;
            if (auto err = validate (u, c.parameter, c.scope, c.element, v.value, v.bufferOffset)) return err;
        }
        for (UInt32 i = 0; i < count; ++i)
        {
            const auto& v = changes[i].eventValues.immediate;
            u->events.parameter (v.bufferOffset, changes[i].parameter, v.value);
        }
        return noErr;
    }

    static OSStatus reset (Unit* u, UInt32, UInt32)
    {
        u->events.clear();
        if (u->active) u->player->reset (u->player);
        return noErr;
    }

    OSStatus savePreset (CFPropertyListRef* result)
    {
        std::string bytes;
        if (!au::save (player, bytes)) return kAudioUnitErr_InvalidPropertyValue;
        auto dict = CFDictionaryCreateMutable (nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                &kCFTypeDictionaryValueCallBacks);
        if (!dict) return memFullErr;
        auto number = [dict] (CFStringRef key, SInt32 value) {
            auto n = CFNumberCreate (nullptr, kCFNumberSInt32Type, &value);
            if (!n) return false;
            CFDictionarySetValue (dict, key, n);
            CFRelease (n);
            return true;
        };
        if (!number (CFSTR ("version"), 0) || !number (CFSTR ("type"), identity.componentType)
            || !number (CFSTR ("subtype"), identity.componentSubType)
            || !number (CFSTR ("manufacturer"), identity.componentManufacturer))
        {
            CFRelease (dict);
            return memFullErr;
        }
        auto data = CFDataCreate (nullptr, reinterpret_cast<const UInt8*> (bytes.data()), bytes.size());
        if (!data) { CFRelease (dict); return memFullErr; }
        CFDictionarySetValue (dict, CFSTR ("data"), data);
        CFRelease (data);
        *result = dict;
        return noErr;
    }

    bool loadPreset (CFPropertyListRef value)
    {
        if (!value || CFGetTypeID (value) != CFDictionaryGetTypeID()) return false;
        auto dict = static_cast<CFDictionaryRef> (value);
        auto matches = [dict] (CFStringRef key, UInt32 expected) {
            auto n = static_cast<CFNumberRef> (CFDictionaryGetValue (dict, key));
            SInt32 v;
            return n && CFGetTypeID (n) == CFNumberGetTypeID()
                && CFNumberGetValue (n, kCFNumberSInt32Type, &v) && UInt32 (v) == expected;
        };
        auto data = static_cast<CFDataRef> (CFDictionaryGetValue (dict, CFSTR ("data")));
        return matches (CFSTR ("version"), 0) && matches (CFSTR ("type"), identity.componentType)
            && matches (CFSTR ("subtype"), identity.componentSubType)
            && matches (CFSTR ("manufacturer"), identity.componentManufacturer)
            && data && CFGetTypeID (data) == CFDataGetTypeID() && CFDataGetLength (data) > 0
            && au::restore (player, { reinterpret_cast<const char*> (CFDataGetBytePtr (data)),
                                      size_t (CFDataGetLength (data)) });
    }

    static OSStatus info (Unit* u, UInt32 key, UInt32 scope, UInt32 element, UInt32* size, Boolean* writable)
    {
        if (element && key != kAudioUnitProperty_ParameterInfo) return kAudioUnitErr_InvalidElement;
        UInt32 bytes = sizeof (UInt32);
        bool canSet = false;
        switch (key)
        {
            case kAudioUnitProperty_CocoaUI:
            case au::panelView:
                if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
                bytes = key == au::panelView ? sizeof (CFTypeRef) : sizeof (AudioUnitCocoaViewInfo);
                break;
            case kAudioUnitProperty_ParameterList:
                bytes = scope == kAudioUnitScope_Global ? UInt32 (u->controls.size() * sizeof (UInt32)) : 0;
                break;
            case kAudioUnitProperty_ParameterInfo:
                if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
                if (u->control (element) == u->controls.end()) return kAudioUnitErr_InvalidParameter;
                bytes = sizeof (AudioUnitParameterInfo);
                break;
            case kAudioUnitProperty_ClassInfo:
                if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
                bytes = sizeof (CFPropertyListRef); canSet = true; break;
            case kAudioUnitProperty_ElementCount: break;
            case kAudioUnitProperty_MaximumFramesPerSlice: canSet = true; break;
            case kAudioUnitProperty_SampleRate: bytes = sizeof (double); canSet = true; break;
            case kAudioUnitProperty_StreamFormat:
                if (scope != kAudioUnitScope_Output) return kAudioUnitErr_InvalidScope;
                bytes = sizeof (AudioStreamBasicDescription); canSet = true; break;
            case kAudioUnitProperty_Latency:
            case kAudioUnitProperty_TailTime: bytes = sizeof (double); break;
            case kAudioUnitProperty_MIDIOutputCallbackInfo:
                if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
                bytes = sizeof (CFArrayRef); break;
            case kAudioUnitProperty_MIDIOutputCallback:
                if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
                bytes = sizeof (AUMIDIOutputCallbackStruct); canSet = true; break;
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
        if (!size || *size < bytes || (bytes && !out)) return paramErr;
        *size = bytes;
        switch (key)
        {
            case kAudioUnitProperty_CocoaUI:
                return au::viewInfo (*static_cast<AudioUnitCocoaViewInfo*> (out));
            case au::panelView:
            {
                u->creatingView = true;
                auto status = au::createView (u->view, u->player, *static_cast<CFTypeRef*> (out));
                u->creatingView = false;
                return status;
            }
            case kAudioUnitProperty_ClassInfo: return u->savePreset (static_cast<CFPropertyListRef*> (out));
            case kAudioUnitProperty_MIDIOutputCallbackInfo:
            {
                // The names of the MIDI outputs: one. The host releases the array.
                CFStringRef name = CFSTR ("MIDI Out");
                auto names = CFArrayCreate (nullptr, reinterpret_cast<const void**> (&name), 1, &kCFTypeArrayCallBacks);
                if (!names) return memFullErr;
                *static_cast<CFArrayRef*> (out) = names;
                break;
            }
            case kAudioUnitProperty_MIDIOutputCallback: return kAudioUnitErr_InvalidProperty;   // write only
            case kAudioUnitProperty_ParameterList:
                if (bytes)
                {
                    auto ids = static_cast<UInt32*> (out);
                    for (const auto& c : u->controls) *ids++ = c.id;
                }
                break;
            case kAudioUnitProperty_ParameterInfo:
            {
                const auto& c = *u->control (element);
                auto& param = *static_cast<AudioUnitParameterInfo*> (out);
                param = {};
                std::snprintf (param.name, sizeof param.name, "%s", c.name);
                param.unit = kAudioUnitParameterUnit_Generic;
                param.minValue = Float32 (c.min_value);
                param.maxValue = Float32 (c.max_value);
                param.defaultValue = Float32 (c.default_value);
                param.flags = kAudioUnitParameterFlag_IsReadable | kAudioUnitParameterFlag_IsWritable;
                break;
            }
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
        if (key == kAudioUnitProperty_ClassInfo)
            return u->loadPreset (*static_cast<const CFPropertyListRef*> (data)) ? noErr : kAudioUnitErr_InvalidPropertyValue;
        if (key == kAudioUnitProperty_MIDIOutputCallback)
        {
            // At any time, initialized or not: hosts set it when they route the unit's MIDI.
            const auto& wanted = *static_cast<const AUMIDIOutputCallbackStruct*> (data);
            u->setMidiOut (wanted.midiOutputCallback, wanted.userData);
            return noErr;
        }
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
        if (offset >= u->limit) return paramErr;
        return u->events.midi (offset, uint8_t (status), uint8_t (a), uint8_t (b))
            ? noErr : kAudioUnitErr_CannotDoInCurrentContext;
    }

    static OSStatus render (Unit* u, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* when,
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
        auto input = u->events.input (frames);
        // The panel's MIDI goes to the host's callback, if it set one; without one there is
        // nowhere for it to go.
        const auto sendMidi = u->midiOutNow();
        u->midiNext = sendMidi.call != nullptr && !u->midiList.empty() ? &u->midiPackets()->packet[0] : nullptr;
        if (u->midiNext != nullptr)
        {
            u->midiPackets()->numPackets = 0;
            u->sendCarried();
        }
        else u->carryUsed = u->carrySent = 0;   // nobody is listening any more
        clap_output_events_t output { u,
            [] (const clap_output_events_t* list, const clap_event_header_t* h) {
                auto& unit = *static_cast<Unit*> (list->ctx);
                if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return true;
                if (h->type == CLAP_EVENT_MIDI)
                {
                    const auto* bytes = reinterpret_cast<const clap_event_midi_t*> (h)->data;
                    const auto status = bytes[0];
                    const UInt32 n = status >= 0xf0 ? (status == 0xf2 ? 3 : status == 0xf1 || status == 0xf3 ? 2 : 1)
                                                    : (status & 0xe0) == 0xc0 ? 2 : 3;
                    unit.addMidiOut (h->time, bytes, n);
                }
                else if (h->type == CLAP_EVENT_MIDI_SYSEX)
                {
                    const auto& e = *reinterpret_cast<const clap_event_midi_sysex_t*> (h);
                    unit.addMidiOut (h->time, e.buffer, e.size);
                }
                return true;
            } };
        clap_audio_buffer_t stereo { channels, nullptr, 2, 0, 3 };
        clap_process_t block {};
        block.steady_time = -1;
        block.frames_count = frames;
        block.audio_inputs = block.audio_outputs = &stereo;
        block.audio_inputs_count = block.audio_outputs_count = 1;
        block.in_events = &input;
        block.out_events = &output;
        auto result = u->player->process (u->player, &block);
        u->events.advance (frames);
        if (u->midiNext != nullptr && u->midiPackets()->numPackets > 0)
            sendMidi.call (sendMidi.data, when, 0, u->midiPackets());
        u->midiNext = nullptr;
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
            case kAudioUnitGetParameterSelect: return reinterpret_cast<AudioComponentMethod> (readParameter);
            case kAudioUnitResetSelect: return reinterpret_cast<AudioComponentMethod> (reset);
            case kAudioUnitScheduleParametersSelect: return reinterpret_cast<AudioComponentMethod> (schedule);
            case kAudioUnitSetParameterSelect: return reinterpret_cast<AudioComponentMethod> (writeParameter);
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
    auto* unit = new (std::nothrow) Unit;
    if (unit) unit->identity = *desc;
    return unit;
}
