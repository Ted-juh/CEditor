#pragma once

// HostedPlugin — one third-party plug-in as the two worker programs drive it, ours (Modus
// Operandi plan, step 14). The old programs had the old framework's audio processor here; this
// is the part of it they used, and three formats implement it on the formats' own interfaces:
// VST3 (Vst3Host.cpp, on Steinberg's pluginterfaces), CLAP (ClapHost.cpp, on the CLAP headers)
// and LV2 (Lv2Host.cpp, on the LV2 headers, with our own Turtle reader for its bundles). On macOS
// a fourth: Audio Units, version 2 (AuHost.cpp, on Apple's AudioToolbox; its editor in AuEditor.mm).
//
// Threads, as before: the plug-in is made, given state, programs and its editor on the message
// thread (MessageLoop); process() runs on the audio thread under the worker's callback lock;
// getValue() may be read from any thread.

#include "AudioUnitModule.h"
#include "ParameterGestures.h"

#include <cr/Midi.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace conspire::host::worker
{

using Bytes = std::vector<std::uint8_t>;

/** What a scan learns about one class, and what the live worker reads back to load it. */
struct ScannedClass
{
    std::string format;          // "VST3", "CLAP", "LV2" or "AudioUnit"
    std::string name;
    std::string vendor;
    std::string version;
    std::string category;        // a VST3 class's sub-categories, "Instrument" or "Effect" for CLAP and LV2
    std::string file;            // the module (an LV2 bundle's folder; Audio Units: audioUnitModule), UTF-8
    std::string classId;         // VST3: the class id, 32 hex digits; CLAP: the plug-in id; LV2: the plug-in URI;
                                 // Audio Unit: type, subtype and manufacturer, 8 hex digits each (auClassId)
    std::uint32_t uniqueId = 0;  // the description's uniqueId (see Vst3Host.cpp)
    bool isInstrument = false;
    int numInputs = 0;
    int numOutputs = 0;
};

struct HostedParameterInfo
{
    std::string id;
    std::string name;
    std::string label;
    std::string group;
    float defaultValue = 0.0f;
    int steps = 0x7fffffff;      // as many as an int holds: continuous
    bool discrete = false;
    bool automatable = true;
    /** Writing it IS sending a MIDI controller (a VST3 plug-in's controller mapping), whether
        or not the value is new. */
    bool midiController = false;
    /** The plug-in asks hosts not to show it (VST3 kIsHidden, CLAP_PARAM_IS_HIDDEN, LV2
        pprops:notOnGUI): an exported panel's 2,080 "CC n channel m" MIDI-mapping parameters.
        It stays in this list, so the worker's indices and a VST3 plug-in's controller mapping
        still reach it; the host leaves it out of what it shows and offers (describeParameters). */
    bool hidden = false;
};

/** One host edit, at a sample of the block. */
struct ParameterChange
{
    std::uint32_t index = 0;
    std::uint32_t sampleOffset = 0;
    float value = 0.0f;
};

/** Where the host's transport is for this block (the shared block header's fields). */
struct TransportInfo
{
    bool playing = false, recording = false, looping = false;
    bool hasSamplePosition = false, hasPpq = false, hasBpm = false, hasTimeSignature = false;
    std::int64_t samplePosition = 0;
    double ppqPosition = 0.0;
    double bpm = 0.0;
    int timeSigNumerator = 4, timeSigDenominator = 4;   // 4/4 when the host gave none
};

/** One block. The audio is in place: `channels` rows of `frames` samples, the inputs in the
    first rows on the way in and the outputs on the way out (rows past what the plug-in writes
    are left cleared). Exactly one of f32 / f64 is set, as prepare() was told. */
struct ProcessCall
{
    int frames = 0;
    int channels = 0;
    float* const* f32 = nullptr;
    double* const* f64 = nullptr;
    const cr::MidiEvents* midiIn = nullptr;
    cr::MidiEvents* midiOut = nullptr;       // cleared and filled by the plug-in's MIDI out
    std::span<const ParameterChange> parameters;
    TransportInfo transport;
};

/** The plug-in's own view, in a native window the worker made for it. */
class HostedEditor
{
public:
    virtual ~HostedEditor() = default;
    /** Puts the view inside `parent` (an X11 window id, an HWND) and shows it. */
    virtual bool attach (std::uintptr_t parent) = 0;
    virtual bool startupPending() const { return false; }
    virtual bool startupFailed() const { return false; }
    virtual bool closedByUser() const { return false; }
    /** The size the view wants, in pixels. */
    virtual void size (int& width, int& height) = 0;
    /** True when the user may give the view another size by sizing its frame (VST3's canResize,
        CLAP's can_resize, an LV2 UI with the resize interface that does not say ui:noUserResize
        or ui:fixedSize). The frame of one that cannot is a fixed size. Asked once it is attached. */
    virtual bool resizable() { return false; }
    /** Its frame was given another size (the user sized it, or the window it sits in). True when
        the view follows it, with `width` and `height` changed to the size it took when that is not
        the one given (VST3's checkSizeConstraint, CLAP's adjust_size): the frame snaps to it.
        False (the default) when it keeps its own size; the frame goes back to that. */
    virtual bool followFrameSize (int& width, int& height) { (void) width; (void) height; return false; }
};

class HostedPlugin
{
public:
    virtual ~HostedPlugin() = default;

    virtual std::string name() const = 0;
    virtual std::string vendor() const = 0;
    virtual std::string format() const = 0;
    virtual int totalInputs() const = 0;
    virtual int totalOutputs() const = 0;
    virtual bool acceptsMidi() const = 0;
    virtual bool producesMidi() const = 0;
    virtual bool isMidiEffect() const { return false; }
    virtual bool hasEditor() const = 0;
    virtual bool floatingEditorOnly() const { return false; }
    /** Why a plug-in that has a window of its own cannot show it here ("This plug-in's window
        needs Gtk, which HoSTage does not load"); empty when it can, or when it has none. */
    virtual std::string editorUnavailableReason() const { return {}; }
    virtual int latencySamples() const = 0;
    virtual double tailSeconds() const = 0;
    virtual bool supportsDouble() const = 0;

    virtual int numPrograms() = 0;
    virtual int currentProgram() = 0;
    virtual std::string programName (int index) = 0;
    virtual void setCurrentProgram (int index) = 0;
    virtual void changeProgramName (int, const std::string&) {}
    /** A drum map's name for `pitch`, when the plug-in has one. */
    virtual std::optional<std::string> noteName (int pitch, int channel) { (void) pitch; (void) channel; return std::nullopt; }

    const std::vector<HostedParameterInfo>& parameters() const noexcept { return parameterInfo; }
    bool editorTouch (std::size_t index) const noexcept { return gestures.heldOrPending (index); }
    ParameterGestures::Edge takeGesture (std::size_t index) noexcept { return gestures.take (index); }
    /** Any thread: the parameter's normalised value as the worker last knew it. */
    float getValue (std::size_t index) const noexcept
    {
        return index < values.size() ? values[index].load (std::memory_order_relaxed) : 0.0f;
    }
    /** Message thread: the host sets a value (the plug-in's controller and processor both hear). */
    virtual void setValueFromHost (std::size_t index, float value) = 0;
    virtual std::string valueText (std::size_t index, float value, int maximumLength) = 0;
    virtual float valueFromText (std::size_t index, const std::string& text) = 0;

    virtual bool getState (Bytes& out) = 0;
    virtual bool setState (const std::uint8_t* data, std::size_t size) = 0;
    /** A preset file: a .vstpreset, an LV2 preset's .ttl, or the plug-in's own saved component state. */
    virtual bool applyPresetFile (const std::filesystem::path& file) = 0;
    /** The raw component state alone (what a vendor preset adapter hands over). */
    virtual bool applyComponentState (const Bytes& component) { (void) component; return false; }

    /** Message thread, never during process(). */
    virtual bool prepare (double sampleRate, int maxBlock, bool doublePrecision) = 0;
    /** True when prepare() with these would throw the plug-in's instance away and make another
        (LV2, whose instance is made for one sample rate). An open view may hold the old instance,
        so the worker closes the view before such a prepare and opens it again after. */
    virtual bool prepareReplacesInstance (double sampleRate, int maxBlock) const { (void) sampleRate; (void) maxBlock; return false; }
    virtual void release() = 0;
    virtual void reset() = 0;
    virtual void setNonRealtime (bool) {}
    double sampleRate() const noexcept { return currentRate; }
    bool usesDouble() const noexcept { return processDouble; }

    /** Audio thread, under the worker's callback lock. */
    virtual void process (ProcessCall& call) = 0;

    /** Message thread, every turn: the plug-in's main-thread requests, values to pass on. */
    virtual void idle() {}

    /** Message thread, every turn after idle(): true, once, when the plug-in has asked to be
        stopped and started again (CLAP's request_restart, VST3's kLatencyChanged). The worker
        then calls restart() with the audio thread held out of process(), as for prepare(): it
        deactivates the plug-in and frees the buffers process() is using. restart() answers
        false when the plug-in would not start again: it is silent from then on, and the worker
        ends as for a processor that failed, so the host hears of it. */
    virtual bool restartWanted() { return false; }
    virtual bool restart() { return true; }

    /** Message thread, every turn after idle(): true, once, when latencySamples() may answer
        another figure than it last did (CLAP's latency changed, VST3's kLatencyChanged, an LV2
        latency port that moved). The worker then reads it again and tells the host, which lines
        its paths up afresh. Nothing is stopped for it. */
    virtual bool latencyMayHaveChanged() { return false; }

    /** Message thread. `resized` is called when the view asks to change size. */
    virtual std::unique_ptr<HostedEditor> createEditor (std::function<void (int, int)> resized) = 0;

protected:
    void setParameterInfo (std::vector<HostedParameterInfo> info)
    {
        parameterInfo = std::move (info);
        gestures.prepare (parameterInfo.size());
        values = std::vector<std::atomic<float>> (parameterInfo.size());
        for (std::size_t i = 0; i < parameterInfo.size(); ++i)
            values[i].store (parameterInfo[i].defaultValue, std::memory_order_relaxed);
    }
    void storeGesture (std::size_t index, bool begin) noexcept { gestures.mark (index, begin); }
    void storeValue (std::size_t index, float value) noexcept
    {
        if (index < values.size()) values[index].store (value, std::memory_order_relaxed);
    }

    ParameterGestures gestures;
    std::vector<HostedParameterInfo> parameterInfo;
    std::vector<std::atomic<float>> values;
    double currentRate = 0.0;
    bool processDouble = false;
};

// The formats. Each load runs on the message thread; a failure says why in `error`.
std::unique_ptr<HostedPlugin> loadVst3 (const std::filesystem::path& module, const std::string& classId,
                                        std::uint32_t uniqueId, const std::string& name, std::string& error);
std::vector<ScannedClass> scanVst3Module (const std::filesystem::path& module, std::string& error);

std::unique_ptr<HostedPlugin> loadClap (const std::filesystem::path& module, const std::string& clapId,
                                        std::string& error);
std::vector<ScannedClass> scanClapModule (const std::filesystem::path& module, std::string& error);

/** An LV2 bundle (a folder ending in .lv2) and one plug-in in it, by its URI. A plug-in that
    needs a host feature HoSTage does not supply is refused, and the error names the feature. */
std::unique_ptr<HostedPlugin> loadLv2 (const std::filesystem::path& bundle, const std::string& pluginUri,
                                       std::string& error);
std::vector<ScannedClass> scanLv2Bundle (const std::filesystem::path& bundle, std::string& error);

/** Audio Units (macOS). A component is registered with the system, not a file in a folder, so
    they are all scanned at once, by asking the system for every instrument (aumu), effect (aufx),
    music effect (aumf) and MIDI processor (aumi); nothing of the vendor's runs to describe them.
    The catalogue keeps them under one module of its own, audioUnitModule (AudioUnitModule.h). A class is loaded by its
    component id (auClassId). Defined on macOS only (AuHost.cpp); elsewhere the scanner and the
    loader say that Audio Units are hosted on macOS only. */
std::vector<ScannedClass> scanAudioUnits (std::string& error);
std::unique_ptr<HostedPlugin> loadAu (const std::string& componentId, std::string& error);

/** An Audio Unit's component: type, subtype and manufacturer, as the four-character codes are
    stored (big-endian: 'aumu' is 0x61756d75). */
struct AuComponentId
{
    std::uint32_t type = 0, subtype = 0, manufacturer = 0;
};
/** 24 hex digits: the type's 8, the subtype's, the manufacturer's. */
std::string auClassId (const AuComponentId&);
std::optional<AuComponentId> parseAuClassId (const std::string&);
/** A four-character code as its four characters ("dls "); one with a byte that is not printable
    ASCII as 8 hex digits instead. */
std::string auCodeText (std::uint32_t code);

/** The live worker's load: reads the catalogue's PLUGIN element (format, file, the class) and
    calls the format's loader. */
std::unique_ptr<HostedPlugin> loadFromDescription (const std::string& descriptionXml, std::string& error);

/** "VST3-<name>-<hash of the file>-<uniqueId>", the catalogue's identity of a class
    (PluginCatalog.h); CLAP's is "CLAP-<id>", LV2's "LV2-<uri>", an Audio Unit's
    "AU-<type>-<subtype>-<manufacturer>", the four-character codes as text ("AU-aumu-dls -appl"). */
std::string identifierString (const ScannedClass&);

/** The PLUGIN element the catalogue stores and the worker reads back, as text. */
std::string descriptionXml (const ScannedClass&, const std::string& snapshot = {});

/** A vendor preset file (.vstpreset, NKS, FXP, SPF2, H2P, raw saved state) put into the plug-in,
    on its message thread. False when the file is not one this plug-in takes. */
bool applyVendorPresetInWorker (HostedPlugin& instrument, const std::filesystem::path& file);

} // namespace conspire::host::worker
