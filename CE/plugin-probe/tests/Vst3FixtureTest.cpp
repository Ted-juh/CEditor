// The VST3 adapter's own tests, through the fixture plug-in (Vst3Fixture.cpp) built with it:
// - Linux, a host that lends no run loop: our stand-in thread runs the plug-in's timer and pipe on
//   the plug-in's main thread, the host hears the plug-in's edit on its own thread, and the editor is
//   refused without a run loop and opens with the frame's;
// - an edit made right after the last block, with no block after it, still reaches the host, and the
//   host may call process() from inside performEdit;
// - NRPN and repeated data entry through IMidiMapping reach the plug-in as MIDI, at their offsets.
#include <pluginterfaces/base/ibstream.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivstmidicontrollers.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <map>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <dlfcn.h>
 #include <poll.h>
#endif

#define CHECK(condition) do { if (!(condition)) { std::fprintf (stderr, "Failed at line %d: %s\n", __LINE__, #condition); std::_Exit (1); } } while (false)

using namespace Steinberg;
using Clock = std::chrono::steady_clock;

namespace
{
bool same (const TUID a, const TUID b) { return std::memcmp (a, b, sizeof (TUID)) == 0; }

template<class Interface>
struct Fixed : Interface
{
    tresult PLUGIN_API queryInterface (const TUID, void** obj) override { *obj = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

struct Stream final : Fixed<IBStream>
{
    std::vector<uint8_t> bytes;
    size_t pos = 0;
    tresult PLUGIN_API read (void* buffer, int32 n, int32* done) override
    {
        const auto count = int32 (std::min<size_t> (size_t (std::max (n, 0)), bytes.size() - pos));
        std::memcpy (buffer, bytes.data() + pos, size_t (count));
        pos += size_t (count);
        if (done) *done = count;
        return kResultOk;
    }
    tresult PLUGIN_API write (void* buffer, int32 n, int32* done) override
    {
        bytes.insert (bytes.end(), static_cast<uint8_t*> (buffer), static_cast<uint8_t*> (buffer) + n);
        if (done) *done = n;
        return kResultOk;
    }
    tresult PLUGIN_API seek (int64, int32, int64*) override { return kNotImplemented; }
    tresult PLUGIN_API tell (int64* p) override { *p = int64 (pos); return kResultOk; }
};

struct Queue final : Fixed<Vst::IParamValueQueue>
{
    Vst::ParamID id = 0;
    std::vector<std::pair<int32, Vst::ParamValue>> points;
    Vst::ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return int32 (points.size()); }
    tresult PLUGIN_API getPoint (int32 i, int32& offset, Vst::ParamValue& value) override
    {
        if (i < 0 || size_t (i) >= points.size()) return kResultFalse;
        offset = points[size_t (i)].first;
        value = points[size_t (i)].second;
        return kResultOk;
    }
    tresult PLUGIN_API addPoint (int32, Vst::ParamValue, int32&) override { return kResultFalse; }
};

struct Changes final : Fixed<Vst::IParameterChanges>
{
    std::vector<Queue> queues;
    int32 PLUGIN_API getParameterCount() override { return int32 (queues.size()); }
    Vst::IParamValueQueue* PLUGIN_API getParameterData (int32 i) override { return &queues.at (size_t (i)); }
    Vst::IParamValueQueue* PLUGIN_API addParameterData (const Vst::ParamID&, int32&) override { return nullptr; }
};

// The host's run loop: poll() over its descriptors and timers, run on the test's thread.
#ifdef __linux__
struct TestLoop final : Linux::IRunLoop
{
    std::map<Linux::IEventHandler*, int> descriptors;
    std::map<Linux::ITimerHandler*, std::pair<Linux::TimerInterval, Clock::time_point>> timers;
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        if (same (iid, FUnknown_iid) || same (iid, Linux::IRunLoop_iid)) { *obj = this; return kResultOk; }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API registerEventHandler (Linux::IEventHandler* h, Linux::FileDescriptor fd) override
    {
        h->addRef();
        descriptors[h] = fd;
        return kResultOk;
    }
    tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler* h) override
    {
        if (!descriptors.erase (h)) return kResultFalse;
        h->release();
        return kResultOk;
    }
    tresult PLUGIN_API registerTimer (Linux::ITimerHandler* h, Linux::TimerInterval ms) override
    {
        h->addRef();
        timers[h] = { ms, Clock::now() + std::chrono::milliseconds (ms) };
        return kResultOk;
    }
    tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler* h) override
    {
        if (!timers.erase (h)) return kResultFalse;
        h->release();
        return kResultOk;
    }
    size_t size() const { return descriptors.size() + timers.size(); }
    void spin (int ms)
    {
        const auto end = Clock::now() + std::chrono::milliseconds (ms);
        while (Clock::now() < end)
        {
            std::vector<pollfd> fds;
            std::vector<Linux::IEventHandler*> owners;
            for (auto& [h, fd] : descriptors) { fds.push_back ({ fd, POLLIN, 0 }); owners.push_back (h); }
            poll (fds.data(), nfds_t (fds.size()), 2);
            for (size_t i = 0; i < fds.size(); ++i)
                if (fds[i].revents && descriptors.contains (owners[i])) owners[i]->onFDIsSet (fds[i].fd);
            std::vector<Linux::ITimerHandler*> due;
            for (auto& [h, t] : timers)
                if (t.second <= Clock::now())
                {
                    due.push_back (h);
                    t.second = Clock::now() + std::chrono::milliseconds (t.first);
                }
            for (auto* h : due)
                if (timers.contains (h)) h->onTimer();
        }
    }
};
#else
struct TestLoop
{
    size_t size() const { return 0; }
    void spin (int ms)
    {
        const auto end = Clock::now() + std::chrono::milliseconds (ms);
        while (Clock::now() < end)
        {
            MSG message;
            while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW (&message);
            Sleep (2);
        }
    }
};
#endif

// What the plug-in hands the host: its context and the editor's frame, each with a loop or none.
struct Lender final : FUnknown
{
    TestLoop* loop = nullptr;
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        *obj = nullptr;
        if (same (iid, FUnknown_iid)) *obj = this;
#ifdef __linux__
        else if (loop && same (iid, Linux::IRunLoop_iid)) *obj = static_cast<Linux::IRunLoop*> (loop);
#endif
        return *obj ? kResultOk : kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

struct Frame final : IPlugFrame
{
    TestLoop* loop = nullptr;
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        *obj = nullptr;
        if (same (iid, FUnknown_iid) || same (iid, IPlugFrame_iid)) *obj = this;
#ifdef __linux__
        else if (loop && same (iid, Linux::IRunLoop_iid)) *obj = static_cast<Linux::IRunLoop*> (loop);
#endif
        return *obj ? kResultOk : kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API resizeView (IPlugView*, ViewRect*) override { return kResultOk; }
};

struct Handler final : Fixed<Vst::IComponentHandler>
{
    std::vector<std::string> log;
    std::thread::id expected = std::this_thread::get_id();
    bool elsewhere = false;
    Vst::IAudioProcessor* processAlong = nullptr; // a host that processes while it takes an edit
    bool processed = false;
    void note (std::string line)
    {
        if (std::this_thread::get_id() != expected) elsewhere = true;
        log.push_back (std::move (line));
    }
    tresult PLUGIN_API beginEdit (Vst::ParamID id) override { note ("begin " + std::to_string (id)); return kResultOk; }
    tresult PLUGIN_API performEdit (Vst::ParamID id, Vst::ParamValue v) override
    {
        note ("perform " + std::to_string (id) + " " + std::to_string (std::lround (v * 127)));
        if (processAlong)
        {
            auto done = std::async (std::launch::async, [this] {
                Vst::ProcessData data {};
                data.symbolicSampleSize = Vst::kSample32;
                return processAlong->process (data);
            });
            CHECK (done.wait_for (std::chrono::seconds (2)) == std::future_status::ready); // never blocked by the flush
            processed = done.get() == kResultOk;
        }
        return kResultOk;
    }
    tresult PLUGIN_API endEdit (Vst::ParamID id) override { note ("end " + std::to_string (id)); return kResultOk; }
    tresult PLUGIN_API restartComponent (int32) override { return kResultOk; }
};

using Edits = std::vector<std::string>;

// One edit, whole and in order, among whatever else the host heard.
bool heard (const Edits& log, const Edits& edit)
{
    return std::search (log.begin(), log.end(), edit.begin(), edit.end()) != log.end();
}

struct Module
{
#ifdef _WIN32
    HMODULE handle = nullptr;
    void* symbol (const char* name) { return reinterpret_cast<void*> (GetProcAddress (handle, name)); }
#else
    void* handle = nullptr;
    void* symbol (const char* name) { return dlsym (handle, name); }
#endif
    IPluginFactory* factory = nullptr;
    void (*edit) (double) = nullptr;

    explicit Module (const char* path)
    {
#ifdef _WIN32
        handle = LoadLibraryA (path);
        CHECK (handle);
        auto init = reinterpret_cast<bool (*)()> (symbol ("InitDll"));
        CHECK (init && init());
#else
        handle = dlopen (path, RTLD_NOW | RTLD_LOCAL);
        if (!handle) std::fprintf (stderr, "%s\n", dlerror());
        CHECK (handle);
        auto entry = reinterpret_cast<bool (*) (void*)> (symbol ("ModuleEntry"));
        CHECK (entry && entry (handle));
#endif
        auto get = reinterpret_cast<IPluginFactory* (*)()> (symbol ("GetPluginFactory"));
        edit = reinterpret_cast<void (*) (double)> (symbol ("fixture_edit"));
        CHECK (get && edit);
        factory = get();
        CHECK (factory && factory->countClasses() == 1);
    }
    ~Module()
    {
        factory->release();
#ifdef _WIN32
        auto exit = reinterpret_cast<bool (*)()> (symbol ("ExitDll"));
#else
        auto exit = reinterpret_cast<bool (*)()> (symbol ("ModuleExit"));
#endif
        CHECK (exit && exit());
    }
};

struct Instance
{
    Vst::IComponent* component = nullptr;
    Vst::IAudioProcessor* processor = nullptr;
    Vst::IEditController* controller = nullptr;
    Vst::IMidiMapping* mapping = nullptr;

    Instance (Module& module, FUnknown* context)
    {
        PClassInfo info {};
        CHECK (module.factory->getClassInfo (0, &info) == kResultOk);
        void* object = nullptr;
        CHECK (module.factory->createInstance (info.cid, Vst::IComponent_iid, &object) == kResultOk);
        component = static_cast<Vst::IComponent*> (object);
        CHECK (component->initialize (context) == kResultOk);
        CHECK (component->queryInterface (Vst::IAudioProcessor_iid, &object) == kResultOk);
        processor = static_cast<Vst::IAudioProcessor*> (object);
        CHECK (component->queryInterface (Vst::IEditController_iid, &object) == kResultOk);
        controller = static_cast<Vst::IEditController*> (object);
        CHECK (component->queryInterface (Vst::IMidiMapping_iid, &object) == kResultOk);
        mapping = static_cast<Vst::IMidiMapping*> (object);
    }
    ~Instance()
    {
        processor->setProcessing (false);
        component->setActive (false);
        CHECK (component->terminate() == kResultOk);
        mapping->release();
        controller->release();
        processor->release();
        component->release();
    }

    // The fixture's state: three counters, then its MIDI log. Saving is also a call on the host's
    // thread, where the adapter tells the host what the plug-in did meanwhile.
    struct Saved
    {
        uint32_t ticks, reads, offMain;
        std::vector<std::string> midi;
    };
    Saved save()
    {
        Stream stream;
        CHECK (component->getState (&stream) == kResultOk);
        auto& b = stream.bytes;
        CHECK (b.size() >= 12 && (b.size() - 12) % 7 == 0);
        auto word = [&] (size_t at) { return uint32_t (b[at]) | uint32_t (b[at + 1]) << 8 | uint32_t (b[at + 2]) << 16 | uint32_t (b[at + 3]) << 24; };
        Saved s { word (0), word (4), word (8), {} };
        for (size_t at = 12; at < b.size(); at += 7)
        {
            char line[32];
            std::snprintf (line, sizeof line, "%u: %02X %02X %02X", word (at), b[at + 4], b[at + 5], b[at + 6]);
            s.midi.push_back (line);
        }
        return s;
    }

    tresult block (int32 frames, Vst::IParameterChanges* changes = nullptr)
    {
        Vst::ProcessData data {};
        data.processMode = Vst::kRealtime;
        data.symbolicSampleSize = Vst::kSample32;
        data.numSamples = frames;
        data.inputParameterChanges = changes;
        return processor->process (data);
    }

    void start()
    {
        Vst::ProcessSetup setup { Vst::kRealtime, Vst::kSample32, 512, 48000 };
        CHECK (processor->setupProcessing (setup) == kResultOk);
        CHECK (component->setActive (true) == kResultOk);
        CHECK (processor->setProcessing (true) == kResultOk);
    }
};

void print (const Edits& edits)
{
    for (auto& line : edits) std::fprintf (stderr, "  host heard: %s\n", line.c_str());
}
}

int main (int argc, char** argv)
{
    CHECK (argc == 2);
    Module module (argv[1]);
    const Edits expected42 { "begin 1", "perform 1 42", "end 1" };

#ifdef __linux__
    {
        // No run loop from the host. Our thread runs the plug-in's timer, which writes to a pipe the
        // plug-in watches; the pipe's third byte makes an edit. All of it on the plug-in's main thread.
        Instance a (module, nullptr);
        Handler handler;
        CHECK (a.controller->setComponentHandler (&handler) == kResultOk);
        Instance::Saved s {};
        for (auto end = Clock::now() + std::chrono::seconds (5); Clock::now() < end; std::this_thread::sleep_for (std::chrono::milliseconds (20)))
        {
            s = a.save();
            if (s.reads >= 3 && handler.log.size() >= 3) break;
        }
        print (handler.log);
        CHECK (s.ticks >= 3 && s.reads >= 3);
        CHECK (s.offMain == 0);
        CHECK (handler.log == expected42);
        CHECK (!handler.elsewhere); // only ever on the host's thread

        // The editor needs a run loop of the host's: none, and it is refused; the frame's, and it opens.
        auto* view = a.controller->createView (Vst::ViewType::kEditor);
        CHECK (view);
        Frame bare;
        CHECK (view->setFrame (&bare) == kResultOk);
        CHECK (view->attached (reinterpret_cast<void*> (uintptr_t (1)), kPlatformTypeX11EmbedWindowID) == kResultFalse);
        TestLoop loop;
        Frame framed;
        framed.loop = &loop;
        CHECK (view->setFrame (&framed) == kResultOk);
        CHECK (view->attached (reinterpret_cast<void*> (uintptr_t (1)), kPlatformTypeX11EmbedWindowID) == kResultOk);
        CHECK (loop.size() == 3); // the adapter's wake descriptor, the plug-in's timer and its pipe
        const auto before = a.save().ticks;
        loop.spin (200);
        s = a.save();
        CHECK (s.ticks >= before + 5 && s.offMain == 0); // on the host's loop now
        CHECK (view->removed() == kResultOk);
        CHECK (loop.size() == 0);
        view->setFrame (nullptr);
        view->release();
        std::fprintf (stderr, "No run loop: timer, pipe and edit served; editor refused, then opened on the frame's loop\n");
    }
#endif

    {
        // An edit right after the last block, and no block after it. (On Linux the fixture's pipe
        // makes its own edit too, whenever its third byte comes.)
        TestLoop loop;
        Lender context;
        context.loop = &loop;
        Instance b (module, &context);
        Handler handler;
        handler.processAlong = b.processor;
        CHECK (b.controller->setComponentHandler (&handler) == kResultOk);
        b.start();
        CHECK (b.block (32) == kResultOk);
        module.edit (77);
        const Edits edit77 { "begin 1", "perform 1 77", "end 1" };
        for (auto end = Clock::now() + std::chrono::seconds (3); Clock::now() < end && !heard (handler.log, edit77);) loop.spin (10);
        print (handler.log);
        CHECK (heard (handler.log, edit77));
        CHECK (handler.processed && !handler.elsewhere);
        const auto last = handler.log[handler.log.size() - 2];
        CHECK (std::lround (b.controller->getParamNormalized (1) * 127) == std::atoi (last.c_str() + std::strlen ("perform 1 ")));
        std::fprintf (stderr, "An edit after the last block reached the host, which processed meanwhile\n");

        // A host may round a normalized edit to float before echoing it.
        // Only that exact round trip should recover the original plain value.
        const double sent = b.controller->getParamNormalized (1);
        const double rounded = double (float (sent));
        CHECK (rounded != sent);
        Changes echo;
        auto& q = echo.queues.emplace_back();
        q.id = 1;
        auto playback = [&] (double value)
        {
            q.points = {{0, value}};
            CHECK (b.block (32, &echo) == kResultOk);
            Stream stream;
            CHECK (b.controller->setComponentState (&stream) == kResultOk);
            return b.controller->getParamNormalized (1);
        };
        CHECK (playback (rounded) == sent);
        const double nearby = rounded + 1e-10;
        CHECK (std::abs (playback (nearby) - nearby) < 1e-14);

        // NRPN through IMidiMapping: parameter number 99/98, data entry 6/38, then data entry again at
        // the same offset and later. Within one offset the host's queue order is the order.
        Vst::ParamID ids[4];
        const Vst::CtrlNumber numbers[4] { 99, 98, 6, 38 };
        for (int i = 0; i < 4; ++i) CHECK (b.mapping->getMidiControllerAssignment (0, 0, numbers[i], ids[i]) == kResultTrue);
        Vst::ParamID pressure = 0, bend = 0;
        CHECK (b.mapping->getMidiControllerAssignment (0, 2, Vst::kAfterTouch, pressure) == kResultTrue);
        CHECK (b.mapping->getMidiControllerAssignment (0, 2, Vst::kPitchBend, bend) == kResultTrue);
        Changes changes;
        auto add = [&] (Vst::ParamID id, std::vector<std::pair<int32, int>> points)
        {
            auto& q = changes.queues.emplace_back();
            q.id = id;
            for (auto [offset, value] : points) q.points.push_back ({ offset, value / 127.0 });
        };
        add (ids[0], { { 3, 1 } });
        add (ids[1], { { 3, 2 } });
        add (ids[2], { { 3, 10 }, { 3, 11 }, { 9, 12 } });
        add (ids[3], { { 3, 5 } });
        add (pressure, { { 9, 100 } });
        changes.queues.emplace_back().id = bend;
        changes.queues.back().points.push_back ({ 12, 1.0 });
        CHECK (b.block (16, &changes) == kResultOk);
        const auto midi = b.save().midi;
        for (auto& line : midi) std::fprintf (stderr, "  plug-in heard: %s\n", line.c_str());
        CHECK ((midi == std::vector<std::string> {
            "3: B0 63 01", "3: B0 62 02", "3: B0 06 0A", "3: B0 06 0B", "3: B0 26 05",
            "9: B0 06 0C", "9: D2 64 00", "12: E2 7F 7F" }));
        std::fprintf (stderr, "NRPN and repeated data entry arrived in order\n");
    }
    std::fprintf (stderr, "VST3 adapter test passed\n");
}
