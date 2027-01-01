// The player as a VST3: our own adapter from Steinberg's interfaces (CE/thirdparty/vst3sdk, headers
// only) to the plug-in's CLAP entry. One object is the component, the processor and the controller
// (a single-component effect): the CLAP plug-in is one object whose editor, parameters and state all
// live together, so a split controller would only copy its values across a message connection.
#pragma once
#include "ControllerReturns.h"
#include <clap/clap.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/base/ibstream.h>
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/gui/iplugviewcontentscalesupport.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivsthostapplication.h>
#include <pluginterfaces/vst/ivstmidicontrollers.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#include <pluginterfaces/vst/ivstprocesscontext.h>
#include <pluginterfaces/vst/ivstunits.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

extern "C" const clap_plugin_entry_t clap_entry;

namespace vst3
{
using namespace Steinberg;

inline bool same (const TUID a, const TUID b) { return std::memcmp (a, b, sizeof (TUID)) == 0; }

// UTF-8 to the UTF-16 of a fixed VST3 string, cut at a character, always terminated.
void copy (char16* target, size_t capacity, std::string_view text);
template<size_t N> void copy (char16 (&target)[N], std::string_view text) { copy (target, N, text); }
std::string utf8 (const char16* text);

// The class ID a CLAP plug-in id becomes: a name-based (SHA-1) UUID in our own namespace, laid out
// the way INLINE_UID lays out four longs on this platform, so a project moves between systems.
void classId (const char* clapId, TUID out);

// Reference counting shared by every object the adapter hands to a host.
struct Counted
{
    std::atomic<uint32> refs { 1 };
    uint32 retain() { return ++refs; }
    template<class Self> uint32 drop (Self* self)
    {
        auto left = --refs;
        if (!left) delete self;
        return left;
    }
};

// Where main-thread work runs: Windows a message window, macOS the main queue, Linux the host's
// IRunLoop (from the host context, else from the editor's frame) and, with neither, a thread of ours
// that stands in for the main thread for the plug-in's own work: posted callbacks, timers and file
// descriptors, under the plug-in's main lock. That thread never calls the host (onHostThread).
class Loop
{
public:
    struct Client
    {
        virtual ~Client() = default;
        virtual void pump() = 0;
        virtual void timer (clap_id) = 0;
        virtual void fdReady (int fd, clap_posix_fd_flags_t) = 0;
        virtual std::recursive_mutex& mainLock() = 0;
    };
    explicit Loop (Client&);
    ~Loop();
    void post();
    bool addTimer (uint32_t ms, clap_id& id);
    bool removeTimer (clap_id);
    bool addDescriptor (int fd, clap_posix_fd_flags_t);
    bool modifyDescriptor (int fd, clap_posix_fd_flags_t);
    bool removeDescriptor (int fd);
    // The plug-in's main thread: the host's, or on Linux our stand-in.
    bool isMain() const;
    // The host's own thread, where its interfaces may be called.
    bool onHostThread() const;
    // Linux: the run loop the host offers (nullptr to give it back), and whether one serves now.
    void useHostLoop (Linux::IRunLoop*);
    void useFrameLoop (Linux::IRunLoop*);
    bool served() const;
    struct Impl;
private:
    std::unique_ptr<Impl> impl;
};

class View;

class Plugin final : public Vst::IComponent, public Vst::IAudioProcessor, public Vst::IEditController,
                     public Vst::IMidiMapping, public Vst::IProcessContextRequirements, public Loop::Client
{
public:
    Plugin (const clap_plugin_descriptor_t&);
    ~Plugin() override;

    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override;
    uint32 PLUGIN_API addRef() override { return counter.retain(); }
    uint32 PLUGIN_API release() override { return counter.drop (this); }

    // IPluginBase
    tresult PLUGIN_API initialize (FUnknown* context) override;
    tresult PLUGIN_API terminate() override;
    // IComponent
    tresult PLUGIN_API getControllerClassId (TUID) override { return kResultFalse; }
    tresult PLUGIN_API setIoMode (Vst::IoMode) override { return kResultOk; }
    int32 PLUGIN_API getBusCount (Vst::MediaType, Vst::BusDirection) override;
    tresult PLUGIN_API getBusInfo (Vst::MediaType, Vst::BusDirection, int32 index, Vst::BusInfo&) override;
    tresult PLUGIN_API getRoutingInfo (Vst::RoutingInfo&, Vst::RoutingInfo&) override { return kNotImplemented; }
    tresult PLUGIN_API activateBus (Vst::MediaType, Vst::BusDirection, int32 index, TBool state) override;
    tresult PLUGIN_API setActive (TBool) override;
    // One pair serves IComponent and IEditController alike: the controller keeps no state of its own,
    // so a host that also saves the controller's state gets the plug-in's state twice.
    tresult PLUGIN_API setState (IBStream*) override;
    tresult PLUGIN_API getState (IBStream*) override;
    // IAudioProcessor
    tresult PLUGIN_API setBusArrangements (Vst::SpeakerArrangement*, int32, Vst::SpeakerArrangement*, int32) override;
    tresult PLUGIN_API getBusArrangement (Vst::BusDirection, int32 index, Vst::SpeakerArrangement&) override;
    tresult PLUGIN_API canProcessSampleSize (int32 size) override { return size == Vst::kSample32 ? kResultTrue : kResultFalse; }
    uint32 PLUGIN_API getLatencySamples() override;
    tresult PLUGIN_API setupProcessing (Vst::ProcessSetup&) override;
    tresult PLUGIN_API setProcessing (TBool) override;
    tresult PLUGIN_API process (Vst::ProcessData&) override;
    uint32 PLUGIN_API getTailSamples() override;
    // IEditController
    tresult PLUGIN_API setComponentState (IBStream*) override;
    tresult PLUGIN_API getParameterInfo (int32 index, Vst::ParameterInfo&) override;
    int32 PLUGIN_API getParameterCount() override;
    tresult PLUGIN_API getParamStringByValue (Vst::ParamID, Vst::ParamValue, Vst::String128) override;
    tresult PLUGIN_API getParamValueByString (Vst::ParamID, Vst::TChar*, Vst::ParamValue&) override;
    Vst::ParamValue PLUGIN_API normalizedParamToPlain (Vst::ParamID, Vst::ParamValue) override;
    Vst::ParamValue PLUGIN_API plainParamToNormalized (Vst::ParamID, Vst::ParamValue) override;
    Vst::ParamValue PLUGIN_API getParamNormalized (Vst::ParamID) override;
    tresult PLUGIN_API setParamNormalized (Vst::ParamID, Vst::ParamValue) override;
    tresult PLUGIN_API setComponentHandler (Vst::IComponentHandler*) override;
    IPlugView* PLUGIN_API createView (FIDString) override;
    // IMidiMapping
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16 channel, Vst::CtrlNumber, Vst::ParamID&) override;
    // IProcessContextRequirements
    uint32 PLUGIN_API getProcessContextRequirements() override;

    // For the view.
    const clap_plugin_t* clap() const { return plugin; }
    // On the host's thread, tell it what the plug-in did meanwhile (edits, restarts, dirty, size).
    void catchUp();
    const clap_plugin_gui_t* gui = nullptr;
    View* view = nullptr;
    Loop& loop() { return *mainLoop; }
    std::recursive_mutex& mainLock() override { return lock; }

private:
    // The controller's own copy of a parameter, and the edit it last sent the host: the value
    // that comes back through process() as automation is then the plug-in's own value, exactly.
    struct Param
    {
        clap_param_info_t info {};
        double normalized = 0;
        probe::ControllerReturns returns;
    };
    struct Bus
    {
        std::string name;
        uint32_t channels = 0;
        bool main = false, active = true;
        std::vector<std::vector<float>> scratch; // when the host leaves this bus out of a block
        std::vector<float*> pointers;
    };
    struct NotePort
    {
        std::string name;
        bool midi = false, notes = false, preferNotes = false, active = true;
    };
    // One event of any kind the host gives the plug-in in a block, kept in order with a sequence
    // number so equal times keep the host's order.
    struct Input
    {
        uint32_t order;
        union
        {
            clap_event_header_t header;
            clap_event_param_value_t param;
            clap_event_midi_t midi;
            clap_event_midi_sysex_t sysex;
            clap_event_note_t note;
        };
    };
    // An edit the plug-in sent from the audio thread, for the host on the main thread.
    struct Edit
    {
        uint16_t type;
        clap_id id;
        double value;
    };

    void pump() override;
    void timer (clap_id) override;
    void fdReady (int fd, clap_posix_fd_flags_t) override;

    bool createPlugin();
    void destroyPlugin();
    void readPorts();
    void readParams();
    void readValues();
    Param* find (Vst::ParamID);
    double toPlain (const Param&, double normalized) const;
    double toNormalized (const Param&, double plain) const;
    bool midiParam (Vst::ParamID, int& channel, int& controller) const;
    void collect (Vst::ProcessData&, uint32_t frames);
    void addMidi (uint32_t time, uint16_t port, const uint8_t* bytes, uint32_t size);
    bool output (const clap_event_header_t*);
    bool mainOutput (const clap_event_header_t*);
    void send (const Edit&);
    void collectEdits();
    bool flushOnMain();
    void flushLater();
    void deliverHost();
    bool beginExclusive (bool wait);
    void endExclusive() { exclusive.clear (std::memory_order_release); }
    void ensureTransport (const Vst::ProcessContext&);
    void restart (int32 flags);

    // The host side of the CLAP plug-in.
    static Plugin& from (const clap_host_t* h) { return *static_cast<Plugin*> (h->host_data); }
    static const void* CLAP_ABI hostExtension (const clap_host_t*, const char*);

    Counted counter;
    const clap_plugin_descriptor_t& desc;
    clap_host_t host {};
    const clap_plugin_t* plugin = nullptr;
    const clap_plugin_params_t* params = nullptr;
    const clap_plugin_state_t* state = nullptr;
    const clap_plugin_latency_t* latency = nullptr;
    const clap_plugin_tail_t* tail = nullptr;
    const clap_plugin_timer_support_t* timers = nullptr;
    const clap_plugin_posix_fd_support_t* descriptors = nullptr;
    int initialised = 0;
    std::atomic<uint32_t> reportedLatency { 0 };

    FUnknown* context = nullptr;
    Vst::IComponentHandler* handler = nullptr;
    Vst::IComponentHandler2* handler2 = nullptr;
    std::recursive_mutex lock;
    std::unique_ptr<Loop> mainLoop;

    std::vector<Bus> audioIn, audioOut;
    std::vector<NotePort> notesIn, notesOut;
    std::vector<std::unique_ptr<Param>> list;
    std::unordered_map<clap_id, Param*> byId;
    Vst::ParamID midiBase = 0;
    bool midiMapping = false;
    static constexpr int midiControllers = Vst::kCountCtrlNumber; // 128 controllers, pressure, bend
    std::unordered_set<Vst::ParamID> editing; // main thread: gestures the host has open

    double sampleRate = 44100;
    int32 maxBlock = 4096;
    bool active = false;
    std::atomic<bool> processing { false }, started { false };
    std::atomic<int64_t> lastBlock { 0 };
    std::atomic_flag exclusive = ATOMIC_FLAG_INIT; // process() and a main-thread flush, never both
    int64_t steadyTime = 0;

    std::vector<Input> inputs;
    std::vector<clap_audio_buffer_t> clapIn, clapOut;
    std::vector<uint8_t> sysexOut;
    size_t sysexUsed = 0;
    clap_event_transport_t transport {};
    Vst::ProcessData* block = nullptr;

    std::unique_ptr<Edit[]> edits;
    static constexpr uint32_t editCapacity = 4096;
    std::atomic<uint32_t> editWrite { 0 }, editRead { 0 };
    std::vector<Edit> held;    // main lock: edits read and not yet sent to the host, in order
    clap_id retryTimer = 0;    // main lock: retries a flush the host's last block was too close to

    std::atomic<bool> callbackPending { false }, flushPending { false };
    std::atomic<int32> restartPending { 0 };
    std::atomic<bool> dirtyPending { false };
    std::atomic<uint64_t> pendingResize { 0 };
};

class View final : public IPlugView, public IPlugViewContentScaleSupport
{
public:
    View (Plugin&, const char* api);
    ~View();
    bool created() const { return ready; }

    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override;
    uint32 PLUGIN_API addRef() override { return counter.retain(); }
    uint32 PLUGIN_API release() override { return counter.drop (this); }

    tresult PLUGIN_API isPlatformTypeSupported (FIDString type) override;
    tresult PLUGIN_API attached (void* parent, FIDString type) override;
    tresult PLUGIN_API removed() override;
    tresult PLUGIN_API onWheel (float) override { return kResultFalse; }
    tresult PLUGIN_API onKeyDown (char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API onKeyUp (char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API getSize (ViewRect*) override;
    tresult PLUGIN_API onSize (ViewRect*) override;
    tresult PLUGIN_API onFocus (TBool) override { return kResultOk; }
    tresult PLUGIN_API setFrame (IPlugFrame*) override;
    tresult PLUGIN_API canResize() override;
    tresult PLUGIN_API checkSizeConstraint (ViewRect*) override;
    tresult PLUGIN_API setContentScaleFactor (ScaleFactor) override;

    // The plug-in asked for a size (clap_host_gui.request_resize).
    bool requestResize (uint32_t width, uint32_t height);
    // The plug-in goes before the view does (the host terminated it with the editor open).
    void shutdown();

private:
    Counted counter;
    Plugin& owner;
    const char* api;
    IPlugFrame* frame = nullptr;
    bool ready = false, shown = false;
#ifndef _WIN32
    double scale = 0;
#endif
};
}
