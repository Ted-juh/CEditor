// AuHost.cpp — hosting one Audio Unit (version 2), on Apple's own frameworks. macOS only.
//
// The fourth format behind HostedPlugin, beside VST3, CLAP and LV2, and written the same way: the
// plug-in is found, made, given state, programs and its editor on the message thread, and rendered
// on the audio thread under the worker's callback lock. Everything here is AudioToolbox's plain C
// interface; the editor, which needs Cocoa, is in AuEditor.mm.
//
//   scan        AudioComponentFindNext for instruments (aumu), effects (aufx), music effects (aumf)
//               and MIDI processors (aumi). A component is registered with the system, not a file,
//               so this is a question for the system, not a folder walk, and it runs none of the
//               vendor's code: the name, the version and the kind are the system's answers.
//   load        AudioComponentInstanceNew; the stream format (32-bit float, not interleaved,
//               stereo where the unit takes it, the worker's rate) on the input and output scopes;
//               the largest block; AudioUnitInitialize.
//   render      AudioUnitRender, with a render callback that hands an effect its input.
//   MIDI        MusicDeviceMIDIEvent at the event's sample; SysEx through MusicDeviceSysEx. A unit
//               with MIDI out (kAudioUnitProperty_MIDIOutputCallbackInfo) is given a callback.
//   parameters  kAudioUnitProperty_ParameterList and ParameterInfo, normalised over the range as
//               the CLAP host does. Indexed parameters name their values (ParameterValueStrings),
//               booleans are Off and On.
//   state       kAudioUnitProperty_ClassInfo, a property list, kept as binary plist bytes: the
//               same opaque state blob as the other formats. A saved .aupreset is the same
//               property list as XML, so a preset file is read the same way.
//   programs    kAudioUnitProperty_FactoryPresets, chosen through kAudioUnitProperty_PresentPreset.
//   transport   kAudioUnitProperty_HostCallbacks: beat and tempo, musical time, transport state,
//               answered from the block's own TransportInfo.

#include "AuEditor.h"
#include "HostedPlugin.h"
#include "WorkerCommon.h"

#include <AudioToolbox/AudioToolbox.h>
#include <AudioToolbox/AudioUnit.h>
#include <AudioToolbox/AudioUnitUtilities.h>
#include <AudioToolbox/MusicDevice.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>

namespace conspire::host::worker
{
namespace
{
constexpr OSType kinds[] { kAudioUnitType_MusicDevice, kAudioUnitType_Effect,
                           kAudioUnitType_MusicEffect, kAudioUnitType_MIDIProcessor };

std::string textOf (CFStringRef text)
{
    if (text == nullptr)
        return {};
    if (const char* direct = CFStringGetCStringPtr (text, kCFStringEncodingUTF8))
        return direct;
    const auto length = CFStringGetLength (text);
    const auto most = CFStringGetMaximumSizeForEncoding (length, kCFStringEncodingUTF8) + 1;
    std::string out ((std::size_t) std::max<CFIndex> (1, most), '\0');
    if (! CFStringGetCString (text, out.data(), most, kCFStringEncodingUTF8))
        return {};
    out.resize (std::strlen (out.c_str()));
    return out;
}

/** "-10875 ('fmt?')" — the number, and its four characters when it is a code. */
std::string statusText (OSStatus status)
{
    auto text = std::to_string ((long) status);
    const auto code = auCodeText ((std::uint32_t) status);
    if (code.size() == 4)
        text += " ('" + code + "')";
    return text;
}

/** "Apple: DLSMusicDevice" is how the system names a component: the maker, a colon, the unit. */
void splitName (const std::string& full, std::string& vendor, std::string& name)
{
    const auto colon = full.find (':');
    if (colon == std::string::npos)
    {
        name = full;
        return;
    }
    vendor = full.substr (0, colon);
    name = full.substr (colon + 1);
    const auto first = name.find_first_not_of (' ');
    name = first == std::string::npos ? std::string() : name.substr (first);
}

std::string versionText (UInt32 version)
{
    return std::to_string (version >> 16) + "." + std::to_string ((version >> 8) & 0xff) + "." + std::to_string (version & 0xff);
}

std::string componentName (AudioComponent component)
{
    CFStringRef name = nullptr;
    if (AudioComponentCopyName (component, &name) != noErr || name == nullptr)
        return {};
    auto text = textOf (name);
    CFRelease (name);
    return text;
}

AudioStreamBasicDescription floatFormat (double rate, int channels)
{
    AudioStreamBasicDescription format {};
    format.mSampleRate = rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
    format.mBytesPerPacket = sizeof (float);
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = sizeof (float);
    format.mChannelsPerFrame = (UInt32) channels;
    format.mBitsPerChannel = 32;
    return format;
}

std::string unitLabel (const AudioUnitParameterInfo& info)
{
    switch (info.unit)
    {
        case kAudioUnitParameterUnit_Hertz:            return "Hz";
        case kAudioUnitParameterUnit_Decibels:         return "dB";
        case kAudioUnitParameterUnit_Percent:          return "%";
        case kAudioUnitParameterUnit_Seconds:          return "s";
        case kAudioUnitParameterUnit_Milliseconds:     return "ms";
        case kAudioUnitParameterUnit_Cents:            return "cents";
        case kAudioUnitParameterUnit_RelativeSemiTones: return "semitones";
        case kAudioUnitParameterUnit_BPM:              return "BPM";
        case kAudioUnitParameterUnit_Beats:            return "beats";
        case kAudioUnitParameterUnit_Degrees:          return "deg";
        case kAudioUnitParameterUnit_Octaves:          return "oct";
        case kAudioUnitParameterUnit_SampleFrames:     return "samples";
        case kAudioUnitParameterUnit_Meters:           return "m";
        case kAudioUnitParameterUnit_Ratio:            return ":1";
        // The unit's own word. Whether the host releases it is not said clearly anywhere, so it
        // is left to the unit: a few bytes kept are better than a string released twice.
        case kAudioUnitParameterUnit_CustomUnit:       return textOf (info.unitName);
        default:                                       return {};
    }
}

class AuPlugin final : public HostedPlugin
{
public:
    AuPlugin (AudioUnit unitToUse, AudioComponentDescription descriptionToUse, std::string nameToUse, std::string vendorToUse)
        : unit (unitToUse), description (descriptionToUse), pluginName (std::move (nameToUse)), pluginVendor (std::move (vendorToUse))
    {
        inputElements = elementCount (kAudioUnitScope_Input);
        outputElements = elementCount (kAudioUnitScope_Output);
        configureFormats (44100.0);   // the channel counts are known before prepare()
        readParameters();
        readPresets();

        HostCallbackInfo callbacks {};
        callbacks.hostUserData = this;
        callbacks.beatAndTempoProc = &AuPlugin::beatAndTempo;
        callbacks.musicalTimeLocationProc = &AuPlugin::musicalTimeLocation;
        callbacks.transportStateProc = &AuPlugin::transportState;
        callbacks.transportStateProc2 = &AuPlugin::transportState2;
        AudioUnitSetProperty (unit, kAudioUnitProperty_HostCallbacks, kAudioUnitScope_Global, 0, &callbacks, sizeof (callbacks));

        UInt32 size = 0;
        Boolean writable = false;
        if (AudioUnitGetPropertyInfo (unit, kAudioUnitProperty_MIDIOutputCallbackInfo, kAudioUnitScope_Global, 0, &size, &writable) == noErr
            && size > 0)
        {
            AUMIDIOutputCallbackStruct midiOut { &AuPlugin::midiOutput, this };
            midiOutput_ = AudioUnitSetProperty (unit, kAudioUnitProperty_MIDIOutputCallback, kAudioUnitScope_Global, 0,
                                                &midiOut, sizeof (midiOut)) == noErr;
        }
    }

    ~AuPlugin() override
    {
        release();
        AudioComponentInstanceDispose (unit);
    }

    std::string name() const override { return pluginName; }
    std::string vendor() const override { return pluginVendor; }
    std::string format() const override { return "AudioUnit"; }
    int totalInputs() const override { return inputs; }
    int totalOutputs() const override { return outputs; }
    bool acceptsMidi() const override { return description.componentType != kAudioUnitType_Effect; }
    bool producesMidi() const override { return midiOutput_; }
    bool isMidiEffect() const override { return description.componentType == kAudioUnitType_MIDIProcessor; }
    bool hasEditor() const override { return true; }   // its own view, or the generic one (AuEditor.mm)
    int latencySamples() const override
    {
        return (int) std::lround (secondsProperty (kAudioUnitProperty_Latency) * (currentRate > 0 ? currentRate : 44100.0));
    }
    double tailSeconds() const override { return secondsProperty (kAudioUnitProperty_TailTime); }
    bool supportsDouble() const override { return false; }

    // -- programs: the unit's factory presets ---------------------------------------------------
    int numPrograms() override { return std::max (1, (int) presets.size()); }
    int currentProgram() override
    {
        AUPreset present {};
        UInt32 size = sizeof (present);
        if (AudioUnitGetProperty (unit, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &present, &size) == noErr)
        {
            if (present.presetName != nullptr) CFRelease (present.presetName);
            if (present.presetNumber >= 0)
                for (std::size_t i = 0; i < presets.size(); ++i)
                    if (presets[i].number == present.presetNumber)
                        return (int) i;
        }
        return std::max (0, chosenProgram);
    }
    std::string programName (int index) override
    {
        return index >= 0 && index < (int) presets.size() ? presets[(std::size_t) index].name : std::string();
    }
    void setCurrentProgram (int index) override
    {
        if (index < 0 || index >= (int) presets.size()) return;
        AUPreset preset {};
        preset.presetNumber = presets[(std::size_t) index].number;
        preset.presetName = CFStringCreateWithCString (kCFAllocatorDefault, presets[(std::size_t) index].name.c_str(), kCFStringEncodingUTF8);
        const auto status = AudioUnitSetProperty (unit, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &preset, sizeof (preset));
        if (preset.presetName != nullptr) CFRelease (preset.presetName);
        if (status != noErr)
        {
            std::fprintf (stderr, "[au] preset %d not chosen: %s\n", index, statusText (status).c_str());
            return;
        }
        chosenProgram = index;
        everythingChanged();
    }

    // -- parameters -----------------------------------------------------------------------------
    void setValueFromHost (std::size_t index, float value) override
    {
        if (index >= params.size() || ! params[index].writable) return;
        const auto raw = rawOf (index, std::clamp (value, 0.0f, 1.0f));
        // AUParameterSet sets it and tells the unit's own view, as a change by hand would.
        AudioUnitParameter parameter { unit, params[index].id, kAudioUnitScope_Global, 0 };
        AUParameterSet (nullptr, nullptr, &parameter, raw, 0);
        storeValue (index, normalised (index, raw));
    }

    std::string valueText (std::size_t index, float value, int maximumLength) override
    {
        if (index >= params.size()) return {};
        const auto& p = params[index];
        const auto raw = rawOf (index, value);
        std::string text;
        if (! p.names.empty())
        {
            const auto at = (long) std::lround (raw - p.minimum);
            if (at >= 0 && at < (long) p.names.size())
                text = p.names[(std::size_t) at];
        }
        if (text.empty())
        {
            AudioUnitParameterStringFromValue request {};
            request.inParamID = p.id;
            request.inValue = &raw;
            UInt32 size = sizeof (request);
            if (AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterStringFromValue, kAudioUnitScope_Global, 0, &request, &size) == noErr
                && request.outString != nullptr)
            {
                text = textOf (request.outString);
                CFRelease (request.outString);
            }
        }
        if (text.empty())
        {
            char number[64];
            std::snprintf (number, sizeof (number), "%.3f", (double) raw);
            text = number;
        }
        return text.substr (0, (std::size_t) std::max (0, maximumLength));
    }

    float valueFromText (std::size_t index, const std::string& text) override
    {
        if (index >= params.size()) return 0.0f;
        const auto& p = params[index];
        for (std::size_t i = 0; i < p.names.size(); ++i)
            if (p.names[i] == text)
                return normalised (index, p.minimum + (float) i);
        if (auto string = CFStringCreateWithCString (kCFAllocatorDefault, text.c_str(), kCFStringEncodingUTF8))
        {
            AudioUnitParameterValueFromString request {};
            request.inParamID = p.id;
            request.inString = string;
            UInt32 size = sizeof (request);
            const auto status = AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterValueFromString, kAudioUnitScope_Global, 0, &request, &size);
            CFRelease (string);
            if (status == noErr)
                return normalised (index, request.outValue);
        }
        return normalised (index, (float) std::atof (text.c_str()));
    }

    // -- state: ClassInfo, as binary property-list bytes ---------------------------------------
    bool getState (Bytes& out) override
    {
        out.clear();
        CFPropertyListRef list = nullptr;
        UInt32 size = sizeof (list);
        const auto status = AudioUnitGetProperty (unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &list, &size);
        if (status != noErr || list == nullptr)
        {
            std::fprintf (stderr, "[au] no state: %s\n", statusText (status).c_str());
            return false;
        }
        const auto data = CFPropertyListCreateData (kCFAllocatorDefault, list, kCFPropertyListBinaryFormat_v1_0, 0, nullptr);
        CFRelease (list);
        if (data == nullptr)
            return false;
        const auto* bytes = CFDataGetBytePtr (data);
        out.assign (bytes, bytes + CFDataGetLength (data));
        CFRelease (data);
        return ! out.empty();
    }

    bool setState (const std::uint8_t* data, std::size_t size) override
    {
        if (data == nullptr || size == 0) return false;
        const auto bytes = CFDataCreate (kCFAllocatorDefault, data, (CFIndex) size);
        if (bytes == nullptr) return false;
        // Binary or XML alike: an .aupreset on disk is the same list as XML.
        const auto list = CFPropertyListCreateWithData (kCFAllocatorDefault, bytes, kCFPropertyListImmutable, nullptr, nullptr);
        CFRelease (bytes);
        if (list == nullptr) return false;
        const auto status = AudioUnitSetProperty (unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &list, sizeof (list));
        CFRelease (list);
        if (status != noErr)
        {
            std::fprintf (stderr, "[au] state refused: %s\n", statusText (status).c_str());
            return false;
        }
        everythingChanged();
        return true;
    }

    bool applyPresetFile (const fs::path& file) override
    {
        std::error_code error;
        const auto size = fs::file_size (file, error);
        if (error || size == 0 || size > 64ull * 1024 * 1024) return false;
        std::ifstream input (file, std::ios::binary);
        Bytes bytes ((std::size_t) size);
        if (! input.read (reinterpret_cast<char*> (bytes.data()), (std::streamsize) size)) return false;
        return setState (bytes.data(), bytes.size());
    }
    bool applyComponentState (const Bytes& component) override { return setState (component.data(), component.size()); }

    // -- life ---------------------------------------------------------------------------------
    bool prepare (double rate, int block, bool) override
    {
        release();
        currentRate = rate;
        processDouble = false;
        maxBlock = std::max (1, block);
        configureFormats (rate);

        UInt32 frames = (UInt32) maxBlock;
        AudioUnitSetProperty (unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &frames, sizeof (frames));
        if (inputs > 0)
        {
            AURenderCallbackStruct input { &AuPlugin::supplyInput, this };
            AudioUnitSetProperty (unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &input, sizeof (input));
        }

        inputSamples.assign ((std::size_t) inputs, std::vector<float> ((std::size_t) maxBlock));
        outputSamples.assign ((std::size_t) std::max (outputs, 1), std::vector<float> ((std::size_t) maxBlock));
        silence.assign ((std::size_t) maxBlock, 0.0f);
        const auto buffers = (std::size_t) std::max (outputs, 1);
        outputListStorage.assign (offsetof (AudioBufferList, mBuffers) + buffers * sizeof (AudioBuffer) + 16, 0);

        const auto status = AudioUnitInitialize (unit);
        if (status != noErr)
        {
            std::fprintf (stderr, "[au] AudioUnitInitialize: %s\n", statusText (status).c_str());
            return false;
        }
        initialised = true;
        sampleTime = 0.0;
        return true;
    }

    void release() override
    {
        if (initialised) AudioUnitUninitialize (unit);
        initialised = false;
    }

    void reset() override { AudioUnitReset (unit, kAudioUnitScope_Global, 0); }

    void setNonRealtime (bool offline) override
    {
        UInt32 value = offline ? 1 : 0;
        AudioUnitSetProperty (unit, kAudioUnitProperty_OfflineRender, kAudioUnitScope_Global, 0, &value, sizeof (value));
    }

    void process (ProcessCall& call) override
    {
        const int frames = call.frames;
        if (call.midiOut != nullptr) call.midiOut->clear();
        if (! initialised || frames <= 0 || frames > maxBlock || call.f32 == nullptr || outputs <= 0)
        {
            for (int c = 0; c < call.channels && call.f32 != nullptr; ++c) std::fill_n (call.f32[c], std::max (0, frames), 0.0f);
            return;
        }

        // The input, taken before the rows are written over (the audio is in place).
        for (int c = 0; c < inputs; ++c)
        {
            auto* row = inputSamples[(std::size_t) c].data();
            if (c < call.channels) std::copy_n (call.f32[c], frames, row);
            else std::fill_n (row, frames, 0.0f);
        }
        renderFrames = frames;
        transport = call.transport;

        for (const auto& change : call.parameters)
            if (change.index < params.size())
            {
                const auto raw = rawOf (change.index, change.value);
                AudioUnitSetParameter (unit, params[change.index].id, kAudioUnitScope_Global, 0, raw,
                                       (UInt32) std::clamp ((int) change.sampleOffset, 0, frames - 1));
                storeValue (change.index, change.value);
                params[change.index].tellView.store (true, std::memory_order_relaxed);
            }

        if (call.midiIn != nullptr && acceptsMidi())
            for (const auto event : *call.midiIn)
            {
                if (event.size <= 0) continue;
                const auto status = event.data[0];
                if (status == 0xf0)
                    MusicDeviceSysEx (unit, event.data, (UInt32) event.size);
                else if (status >= 0x80 && status < 0xf0)
                    MusicDeviceMIDIEvent (unit, status, event.size > 1 ? event.data[1] : 0, event.size > 2 ? event.data[2] : 0,
                                          (UInt32) std::clamp (event.time, 0, frames - 1));
            }

        auto* list = reinterpret_cast<AudioBufferList*> (outputListStorage.data());
        list->mNumberBuffers = (UInt32) outputs;
        for (int c = 0; c < outputs; ++c)
        {
            auto& buffer = list->mBuffers[c];
            buffer.mNumberChannels = 1;
            buffer.mDataByteSize = (UInt32) (frames * (int) sizeof (float));
            buffer.mData = outputSamples[(std::size_t) c].data();
        }

        AudioUnitRenderActionFlags flags = 0;
        AudioTimeStamp stamp {};
        stamp.mSampleTime = sampleTime;
        stamp.mHostTime = mach_absolute_time();
        stamp.mFlags = kAudioTimeStampSampleTimeValid | kAudioTimeStampHostTimeValid;
        outgoing = call.midiOut;
        const auto status = AudioUnitRender (unit, &flags, &stamp, 0, (UInt32) frames, list);
        outgoing = nullptr;

        for (int c = 0; c < call.channels; ++c)
        {
            // The unit may answer with buffers of its own in place of ours.
            const auto* source = status == noErr && c < outputs && c < (int) list->mNumberBuffers
                               ? static_cast<const float*> (list->mBuffers[c].mData) : nullptr;
            if (source != nullptr) std::copy_n (source, frames, call.f32[c]);
            else std::fill_n (call.f32[c], frames, 0.0f);
        }
        sampleTime += frames;
        wasPlaying = transport.playing;
    }

    void idle() override
    {
        // The unit's own view (and the unit itself) change values without telling the host:
        // read them back, a slice a turn so a unit with thousands costs little.
        const auto count = params.size();
        for (std::size_t n = 0; n < std::min<std::size_t> (count, 256); ++n)
        {
            const auto i = (pollFrom + n) % count;
            AudioUnitParameterValue raw = 0;
            if (AudioUnitGetParameter (unit, params[i].id, kAudioUnitScope_Global, 0, &raw) == noErr)
                storeValue (i, normalised (i, raw));
        }
        if (count > 0) pollFrom = (pollFrom + 256) % count;
        // What the host set during a block, told to the view here, off the audio thread.
        for (auto& p : params)
            if (p.tellView.exchange (false, std::memory_order_relaxed))
            {
                AudioUnitParameter parameter { unit, p.id, kAudioUnitScope_Global, 0 };
                AUParameterListenerNotify (nullptr, nullptr, &parameter);
            }
    }

    std::unique_ptr<HostedEditor> createEditor (std::function<void (int, int)> resized) override
    {
        return createAuEditor (unit, std::move (resized));
    }

private:
    struct Parameter
    {
        AudioUnitParameterID id = 0;
        float minimum = 0.0f, maximum = 1.0f;
        bool stepped = false, writable = true;
        std::vector<std::string> names;          // an indexed parameter's values, or Off / On
        std::atomic<bool> tellView { false };
        Parameter() = default;
        Parameter (Parameter&& other) noexcept
            : id (other.id), minimum (other.minimum), maximum (other.maximum), stepped (other.stepped),
              writable (other.writable), names (std::move (other.names)) {}
    };
    struct Preset { SInt32 number = 0; std::string name; };

    UInt32 elementCount (AudioUnitScope scope) const
    {
        UInt32 count = 0, size = sizeof (count);
        return AudioUnitGetProperty (unit, kAudioUnitProperty_ElementCount, scope, 0, &count, &size) == noErr ? count : 0;
    }

    bool setFormat (AudioUnitScope scope, int channels, double rate)
    {
        const auto format = floatFormat (rate, channels);
        return AudioUnitSetProperty (unit, kAudioUnitProperty_StreamFormat, scope, 0, &format, sizeof (format)) == noErr;
    }

    int channelsNow (AudioUnitScope scope) const
    {
        AudioStreamBasicDescription format {};
        UInt32 size = sizeof (format);
        return AudioUnitGetProperty (unit, kAudioUnitProperty_StreamFormat, scope, 0, &format, &size) == noErr
             ? (int) format.mChannelsPerFrame : 0;
    }

    /** Stereo where the unit takes it; otherwise the count it has, as float at this rate. */
    int configureScope (AudioUnitScope scope, UInt32 elements, double rate)
    {
        if (elements == 0) return 0;
        if (setFormat (scope, 2, rate)) return 2;
        const auto own = channelsNow (scope);
        if (own > 0 && own <= 64 && setFormat (scope, own, rate)) return own;
        std::fprintf (stderr, "[au] the %s bus takes no float format at %.0f Hz\n",
                      scope == kAudioUnitScope_Input ? "input" : "output", rate);
        return 0;
    }

    void configureFormats (double rate)
    {
        outputs = configureScope (kAudioUnitScope_Output, outputElements, rate);
        inputs = configureScope (kAudioUnitScope_Input, inputElements, rate);
    }

    double secondsProperty (AudioUnitPropertyID property) const
    {
        Float64 seconds = 0;
        UInt32 size = sizeof (seconds);
        if (AudioUnitGetProperty (unit, property, kAudioUnitScope_Global, 0, &seconds, &size) != noErr || ! std::isfinite (seconds))
            return 0.0;
        return std::max (0.0, (double) seconds);
    }

    float rawOf (std::size_t index, float normal) const
    {
        const auto& p = params[index];
        const auto raw = p.minimum + std::clamp (normal, 0.0f, 1.0f) * (p.maximum - p.minimum);
        return p.stepped ? std::round (raw) : raw;
    }

    float normalised (std::size_t index, float raw) const
    {
        const auto& p = params[index];
        return p.maximum > p.minimum ? std::clamp ((raw - p.minimum) / (p.maximum - p.minimum), 0.0f, 1.0f) : 0.0f;
    }

    std::string clumpName (UInt32 clump)
    {
        const auto known = clumps.find (clump);
        if (known != clumps.end()) return known->second;
        AudioUnitParameterNameInfo request {};
        request.inID = clump;
        request.inDesiredLength = kAudioUnitParameterName_Full;
        UInt32 size = sizeof (request);
        std::string name;
        if (AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterClumpName, kAudioUnitScope_Global, 0, &request, &size) == noErr
            && request.outName != nullptr)
        {
            name = textOf (request.outName);
            CFRelease (request.outName);
        }
        clumps[clump] = name;
        return name;
    }

    void readParameters()
    {
        std::vector<HostedParameterInfo> list;
        UInt32 size = 0;
        Boolean writable = false;
        std::vector<AudioUnitParameterID> ids;
        if (AudioUnitGetPropertyInfo (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, &writable) == noErr && size > 0)
        {
            ids.resize (size / sizeof (AudioUnitParameterID));
            if (AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids.data(), &size) != noErr)
                ids.clear();
            ids.resize (std::min<std::size_t> (ids.size(), size / sizeof (AudioUnitParameterID)));
        }
        params.clear();
        params.reserve (ids.size());
        for (const auto id : ids)
        {
            AudioUnitParameterInfo info {};
            UInt32 infoSize = sizeof (info);
            if (AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &info, &infoSize) != noErr)
                continue;

            Parameter p;
            p.id = id;
            p.minimum = info.minValue;
            p.maximum = info.maxValue;
            p.writable = (info.flags & kAudioUnitParameterFlag_IsWritable) != 0;

            HostedParameterInfo item;
            item.id = std::to_string ((unsigned long) id);
            if ((info.flags & kAudioUnitParameterFlag_HasCFNameString) != 0 && info.cfNameString != nullptr)
            {
                item.name = textOf (info.cfNameString);
                if ((info.flags & kAudioUnitParameterFlag_CFNameRelease) != 0) CFRelease (info.cfNameString);
            }
            if (item.name.empty())
                item.name = std::string (info.name, strnlen (info.name, sizeof (info.name)));
            if (item.name.empty())
                item.name = "Parameter " + item.id;
            item.label = unitLabel (info);
            if ((info.flags & kAudioUnitParameterFlag_HasClump) != 0)
                item.group = clumpName (info.clumpID);

            if (info.unit == kAudioUnitParameterUnit_Indexed)
            {
                p.stepped = true;
                CFArrayRef strings = nullptr;
                UInt32 stringsSize = sizeof (strings);
                if (AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterValueStrings, kAudioUnitScope_Global, id, &strings, &stringsSize) == noErr
                    && strings != nullptr)
                {
                    for (CFIndex i = 0, n = CFArrayGetCount (strings); i < n; ++i)
                    {
                        const auto value = CFArrayGetValueAtIndex (strings, i);
                        p.names.push_back (value != nullptr && CFGetTypeID (value) == CFStringGetTypeID()
                                           ? textOf (static_cast<CFStringRef> (value)) : std::string());
                    }
                    CFRelease (strings);
                }
            }
            else if (info.unit == kAudioUnitParameterUnit_Boolean)
            {
                p.stepped = true;
                p.names = { "Off", "On" };
            }

            item.defaultValue = p.maximum > p.minimum
                              ? std::clamp ((info.defaultValue - p.minimum) / (p.maximum - p.minimum), 0.0f, 1.0f) : 0.0f;
            item.discrete = p.stepped;
            item.steps = p.stepped ? (int) std::clamp (1.0 + (double) p.maximum - (double) p.minimum, 1.0, (double) 0x7fffffff)
                                   : 0x7fffffff;
            item.automatable = p.writable;
            params.push_back (std::move (p));
            list.push_back (std::move (item));
        }
        setParameterInfo (std::move (list));
        for (std::size_t i = 0; i < params.size(); ++i)
        {
            AudioUnitParameterValue raw = 0;
            if (AudioUnitGetParameter (unit, params[i].id, kAudioUnitScope_Global, 0, &raw) == noErr)
                storeValue (i, normalised (i, raw));
        }
    }

    void readPresets()
    {
        presets.clear();
        CFArrayRef list = nullptr;
        UInt32 size = sizeof (list);
        if (AudioUnitGetProperty (unit, kAudioUnitProperty_FactoryPresets, kAudioUnitScope_Global, 0, &list, &size) != noErr || list == nullptr)
            return;
        for (CFIndex i = 0, n = CFArrayGetCount (list); i < n; ++i)
            if (const auto* preset = static_cast<const AUPreset*> (CFArrayGetValueAtIndex (list, i)))
                presets.push_back ({ preset->presetNumber, textOf (preset->presetName) });
        CFRelease (list);   // the caller's to release, as Apple's own units say
    }

    /** After a new state or preset: the view told, and every value read again. */
    void everythingChanged()
    {
        AudioUnitParameter any { unit, kAUParameterListener_AnyParameter, kAudioUnitScope_Global, 0 };
        AUParameterListenerNotify (nullptr, nullptr, &any);
        for (std::size_t i = 0; i < params.size(); ++i)
        {
            AudioUnitParameterValue raw = 0;
            if (AudioUnitGetParameter (unit, params[i].id, kAudioUnitScope_Global, 0, &raw) == noErr)
                storeValue (i, normalised (i, raw));
        }
    }

    // -- callbacks the unit makes during AudioUnitRender ---------------------------------------
    static OSStatus supplyInput (void* self, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32 bus,
                                 UInt32 frames, AudioBufferList* io)
    {
        auto& plugin = *static_cast<AuPlugin*> (self);
        if (io == nullptr) return noErr;
        const bool fits = (int) frames <= plugin.maxBlock;
        for (UInt32 b = 0; b < io->mNumberBuffers; ++b)
        {
            auto& buffer = io->mBuffers[b];
            const float* source = bus == 0 && fits && (int) b < plugin.inputs ? plugin.inputSamples[b].data()
                                : fits ? plugin.silence.data() : nullptr;
            if (buffer.mData == nullptr)
            {
                if (source == nullptr) return kAudioUnitErr_TooManyFramesToProcess;
                buffer.mData = const_cast<float*> (source);
            }
            else
            {
                const auto room = std::min<UInt32> (frames, buffer.mDataByteSize / sizeof (float));
                auto* out = static_cast<float*> (buffer.mData);
                if (source != nullptr) std::copy_n (source, room, out);
                else std::fill_n (out, room, 0.0f);
            }
            buffer.mDataByteSize = frames * (UInt32) sizeof (float);
        }
        return noErr;
    }

    static OSStatus midiOutput (void* self, const AudioTimeStamp*, UInt32, const MIDIPacketList* list)
    {
        auto& plugin = *static_cast<AuPlugin*> (self);
        if (plugin.outgoing == nullptr || list == nullptr) return noErr;
        const MIDIPacket* packet = &list->packet[0];
        for (UInt32 i = 0; i < list->numPackets; ++i)
        {
            // A unit's packets are stamped with their sample in the block.
            // (Copied out first: the packet is packed, and a reference may not bind to its fields.)
            const MIDITimeStamp stamp = packet->timeStamp;
            const int length = packet->length;
            const auto time = (int) std::min<MIDITimeStamp> (stamp, (MIDITimeStamp) std::max (0, plugin.renderFrames - 1));
            plugin.addOutgoing (time, packet->data, length);
            packet = MIDIPacketNext (packet);
        }
        return noErr;
    }

    /** One packet's bytes, message by message. */
    void addOutgoing (int time, const Byte* data, int length)
    {
        for (int at = 0; at < length;)
        {
            const auto status = data[at];
            if (status == 0xf0)
            {
                int end = at + 1;
                while (end < length && data[end] != 0xf7) ++end;
                end = std::min (length, end + 1);
                outgoing->add (time, data + at, end - at);
                at = end;
                continue;
            }
            if (status < 0x80) { ++at; continue; }
            const auto kind = status & 0xf0;
            const int size = status >= 0xf8 || status == 0xf6 || status == 0xf4 || status == 0xf5 || status == 0xf7 ? 1
                           : kind == 0xc0 || kind == 0xd0 || status == 0xf1 || status == 0xf3 ? 2 : 3;
            if (at + size > length) break;
            outgoing->add (time, data + at, size);
            at += size;
        }
    }

    static OSStatus beatAndTempo (void* self, Float64* beat, Float64* tempo)
    {
        const auto& t = static_cast<AuPlugin*> (self)->transport;
        if (beat != nullptr) *beat = t.hasPpq ? t.ppqPosition : 0.0;
        if (tempo != nullptr) *tempo = t.hasBpm && t.bpm > 0 ? t.bpm : 120.0;
        return noErr;
    }

    static OSStatus musicalTimeLocation (void* self, UInt32* toNextBeat, Float32* numerator, UInt32* denominator, Float64* downBeat)
    {
        const auto& plugin = *static_cast<AuPlugin*> (self);
        const auto& t = plugin.transport;
        const double top = t.hasTimeSignature ? t.timeSigNumerator : 4;
        const double bottom = t.hasTimeSignature ? t.timeSigDenominator : 4;
        const double ppq = t.hasPpq ? t.ppqPosition : 0.0;
        const double bpm = t.hasBpm && t.bpm > 0 ? t.bpm : 120.0;
        if (toNextBeat != nullptr)
            *toNextBeat = (UInt32) std::max (0L, std::lround ((std::ceil (ppq) - ppq) * 60.0 / bpm * std::max (1.0, plugin.currentRate)));
        if (numerator != nullptr) *numerator = (Float32) top;
        if (denominator != nullptr) *denominator = (UInt32) bottom;
        if (downBeat != nullptr)
        {
            // The bar's start, counting bars from the timeline's start (the block says no more).
            const double beatsPerBar = top * 4.0 / bottom;
            *downBeat = beatsPerBar > 0 ? std::floor (ppq / beatsPerBar) * beatsPerBar : 0.0;
        }
        return noErr;
    }

    static OSStatus transportState2 (void* self, Boolean* playing, Boolean* recording, Boolean* changed, Float64* sample,
                                     Boolean* cycling, Float64* cycleStart, Float64* cycleEnd)
    {
        const auto& plugin = *static_cast<AuPlugin*> (self);
        const auto& t = plugin.transport;
        if (playing != nullptr) *playing = t.playing;
        if (recording != nullptr) *recording = t.recording;
        if (changed != nullptr) *changed = t.playing != plugin.wasPlaying;
        if (sample != nullptr) *sample = t.hasSamplePosition ? (Float64) t.samplePosition : plugin.sampleTime;
        if (cycling != nullptr) *cycling = t.looping;
        // The block carries no loop points.
        if (cycleStart != nullptr) *cycleStart = 0.0;
        if (cycleEnd != nullptr) *cycleEnd = 0.0;
        return noErr;
    }

    static OSStatus transportState (void* self, Boolean* playing, Boolean* changed, Float64* sample,
                                    Boolean* cycling, Float64* cycleStart, Float64* cycleEnd)
    {
        return transportState2 (self, playing, nullptr, changed, sample, cycling, cycleStart, cycleEnd);
    }

    AudioUnit unit;
    AudioComponentDescription description;
    std::string pluginName, pluginVendor;
    UInt32 inputElements = 0, outputElements = 0;
    int inputs = 0, outputs = 0;
    int maxBlock = 0, renderFrames = 0;
    bool initialised = false, midiOutput_ = false, wasPlaying = false;
    double sampleTime = 0.0;
    TransportInfo transport;
    std::vector<Parameter> params;
    std::map<UInt32, std::string> clumps;
    std::size_t pollFrom = 0;
    std::vector<Preset> presets;
    int chosenProgram = 0;
    std::vector<std::vector<float>> inputSamples, outputSamples;
    std::vector<float> silence;
    std::vector<std::uint8_t> outputListStorage;
    cr::MidiEvents* outgoing = nullptr;
};
}

std::vector<ScannedClass> scanAudioUnits (std::string& error)
{
    (void) error;   // the system's list has no failure of its own; a component it lists is described
    std::vector<ScannedClass> found;
    for (const auto kind : kinds)
    {
        AudioComponentDescription wanted {};
        wanted.componentType = kind;   // subtype and manufacturer 0: any
        for (AudioComponent component = AudioComponentFindNext (nullptr, &wanted); component != nullptr;
             component = AudioComponentFindNext (component, &wanted))
        {
            AudioComponentDescription d {};
            if (AudioComponentGetDescription (component, &d) != noErr)
                continue;
            ScannedClass item;
            item.format = "AudioUnit";
            item.file = audioUnitModule;
            item.classId = auClassId ({ d.componentType, d.componentSubType, d.componentManufacturer });
            splitName (componentName (component), item.vendor, item.name);
            if (item.name.empty())
                item.name = auCodeText (d.componentSubType);
            if (item.vendor.empty())
                item.vendor = auCodeText (d.componentManufacturer);
            UInt32 version = 0;
            if (AudioComponentGetVersion (component, &version) == noErr)
                item.version = versionText (version);
            item.isInstrument = d.componentType == kAudioUnitType_MusicDevice;
            item.category = d.componentType == kAudioUnitType_MusicDevice ? "Instrument"
                          : d.componentType == kAudioUnitType_MusicEffect ? "Music Effect"
                          : d.componentType == kAudioUnitType_MIDIProcessor ? "MIDI Effect" : "Effect";
            // The usual buses of the kind, without making the unit: describing a component must
            // not run its maker's code. The live worker reads the real ones when it loads it.
            item.numInputs = d.componentType == kAudioUnitType_Effect || d.componentType == kAudioUnitType_MusicEffect ? 2 : 0;
            item.numOutputs = d.componentType == kAudioUnitType_MIDIProcessor ? 0 : 2;
            item.uniqueId = (std::uint32_t) (d.componentSubType ^ d.componentManufacturer);
            found.push_back (std::move (item));
        }
    }
    return found;
}

std::unique_ptr<HostedPlugin> loadAu (const std::string& componentId, std::string& error)
{
    const auto id = parseAuClassId (componentId);
    if (! id.has_value())
    {
        error = "not an Audio Unit component id: " + componentId;
        return {};
    }
    AudioComponentDescription wanted {};
    wanted.componentType = id->type;
    wanted.componentSubType = id->subtype;
    wanted.componentManufacturer = id->manufacturer;
    const auto label = auCodeText (id->type) + " " + auCodeText (id->subtype) + " " + auCodeText (id->manufacturer);
    const auto component = AudioComponentFindNext (nullptr, &wanted);
    if (component == nullptr)
    {
        error = "no Audio Unit " + label + " is installed";
        return {};
    }
    AudioUnit unit = nullptr;
    const auto status = AudioComponentInstanceNew (component, &unit);
    if (status != noErr || unit == nullptr)
    {
        error = "the Audio Unit " + label + " could not be made: " + statusText (status);
        return {};
    }
    AudioComponentDescription d {};
    AudioComponentGetDescription (component, &d);
    std::string vendor, name;
    splitName (componentName (component), vendor, name);
    if (name.empty()) name = auCodeText (id->subtype);
    try
    {
        return std::make_unique<AuPlugin> (unit, d, name, vendor);
    }
    catch (const std::exception& e)
    {
        AudioComponentInstanceDispose (unit);
        error = e.what();
        return {};
    }
}

} // namespace conspire::host::worker
