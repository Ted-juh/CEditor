// A small VST3 host for the built VST3: our adapter over the probe's CLAP entry. It loads the
// module, automates Cutoff and reads the MIDI that comes out, and saves and restores the state. On
// Linux with a display it opens the editor in a GtkSocket on a run loop of GLib's, turns the dial
// from the page and checks the host hears one begin/perform/end edit. On Windows it pumps the
// thread's messages, where the adapter's main-thread work arrives.
//
// `vst3-host-test <module> --plain-x11 [picture.png]` (Linux) instead opens any VST3's editor the
// way Bitwig and REAPER do: in a plain X11 window made on the host's own X connection, not a
// GtkSocket. It checks the editor's window fills the parent, shows more than a blank colour, and
// follows the parent when the host resizes it; with a file name it also saves the screen there.
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/base/ibstream.h>
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#include <pluginterfaces/vst/ivstprocesscontext.h>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <glib-unix.h>
 #include <gtk/gtkx.h>
 #include <webkit2/webkit2.h>
 #include <dlfcn.h>
 #include <X11/Xlib.h>
 #include <X11/Xutil.h>
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed at line " << __LINE__ << ": " #condition "\n"; std::exit (1); } } while (false)

using namespace Steinberg;

namespace
{
bool same (const TUID a, const TUID b) { return std::memcmp (a, b, sizeof (TUID)) == 0; }

struct Stream final : IBStream
{
    std::vector<uint8_t> bytes;
    size_t pos = 0;
    tresult PLUGIN_API queryInterface (const TUID, void** obj) override { *obj = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    // One byte a call, as a stingy host would.
    tresult PLUGIN_API read (void* buffer, int32 n, int32* done) override
    {
        int32 count = n > 0 && pos < bytes.size() ? 1 : 0;
        if (count) *static_cast<uint8_t*> (buffer) = bytes[pos++];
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

struct Handler final : Vst::IComponentHandler
{
    std::vector<std::string> log;
    std::atomic<int32> restarts { 0 };
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        if (same (iid, FUnknown_iid) || same (iid, Vst::IComponentHandler_iid)) { *obj = this; return kResultOk; }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API beginEdit (Vst::ParamID id) override { log.push_back ("begin " + std::to_string (id)); return kResultOk; }
    tresult PLUGIN_API performEdit (Vst::ParamID id, Vst::ParamValue v) override
    {
        log.push_back ("perform " + std::to_string (id) + " " + std::to_string (std::lround (v * 127)));
        return kResultOk;
    }
    tresult PLUGIN_API endEdit (Vst::ParamID id) override { log.push_back ("end " + std::to_string (id)); return kResultOk; }
    tresult PLUGIN_API restartComponent (int32 flags) override { restarts |= flags; return kResultOk; }
};

struct Queue final : Vst::IParamValueQueue
{
    Vst::ParamID id;
    int32 offset;
    Vst::ParamValue value;
    tresult PLUGIN_API queryInterface (const TUID, void** obj) override { *obj = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    Vst::ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return 1; }
    tresult PLUGIN_API getPoint (int32 i, int32& o, Vst::ParamValue& v) override
    {
        if (i) return kResultFalse;
        o = offset;
        v = value;
        return kResultOk;
    }
    tresult PLUGIN_API addPoint (int32, Vst::ParamValue, int32&) override { return kResultFalse; }
};

struct Changes final : Vst::IParameterChanges
{
    std::vector<Queue> queues;
    tresult PLUGIN_API queryInterface (const TUID, void** obj) override { *obj = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    int32 PLUGIN_API getParameterCount() override { return int32 (queues.size()); }
    Vst::IParamValueQueue* PLUGIN_API getParameterData (int32 i) override { return &queues.at (size_t (i)); }
    Vst::IParamValueQueue* PLUGIN_API addParameterData (const Vst::ParamID&, int32&) override { return nullptr; }
};

struct Events final : Vst::IEventList
{
    std::vector<Vst::Event> list;
    tresult PLUGIN_API queryInterface (const TUID, void** obj) override { *obj = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    int32 PLUGIN_API getEventCount() override { return int32 (list.size()); }
    tresult PLUGIN_API getEvent (int32 i, Vst::Event& e) override { e = list.at (size_t (i)); return kResultOk; }
    tresult PLUGIN_API addEvent (Vst::Event& e) override { list.push_back (e); return kResultOk; }
};

#ifdef __linux__
// IRunLoop on GLib, the way a GTK host serves one.
struct RunLoop final : Linux::IRunLoop
{
    std::map<FUnknown*, guint> sources;
    int timerCalls = 0;
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        if (same (iid, FUnknown_iid) || same (iid, Linux::IRunLoop_iid)) { *obj = this; return kResultOk; }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API registerEventHandler (Linux::IEventHandler* handler, Linux::FileDescriptor fd) override
    {
        handler->addRef();
        sources[handler] = g_unix_fd_add (fd, G_IO_IN, [] (gint fd, GIOCondition, gpointer data) -> gboolean {
            static_cast<Linux::IEventHandler*> (data)->onFDIsSet (fd);
            return G_SOURCE_CONTINUE;
        }, handler);
        return kResultOk;
    }
    tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler* handler) override { return drop (handler); }
    tresult PLUGIN_API registerTimer (Linux::ITimerHandler* handler, Linux::TimerInterval ms) override
    {
        handler->addRef();
        sources[handler] = g_timeout_add (guint (ms), [] (gpointer data) -> gboolean {
            static_cast<Linux::ITimerHandler*> (data)->onTimer();
            return G_SOURCE_CONTINUE;
        }, handler);
        return kResultOk;
    }
    tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler* handler) override { return drop (handler); }
    tresult drop (FUnknown* handler)
    {
        auto it = sources.find (handler);
        if (it == sources.end()) return kResultFalse;
        g_source_remove (it->second);
        sources.erase (it);
        handler->release();
        return kResultOk;
    }
};

struct Frame final : IPlugFrame
{
    RunLoop* loop;
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        if (same (iid, FUnknown_iid) || same (iid, IPlugFrame_iid)) { *obj = this; return kResultOk; }
        if (same (iid, Linux::IRunLoop_iid)) { *obj = loop; return kResultOk; }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API resizeView (IPlugView*, ViewRect*) override { return kResultOk; }
};

void visit (GtkWidget* widget, gpointer target)
{
    if (WEBKIT_IS_WEB_VIEW (widget)) *static_cast<WebKitWebView**> (target) = WEBKIT_WEB_VIEW (widget);
    else if (GTK_IS_CONTAINER (widget)) gtk_container_foreach (GTK_CONTAINER (widget), visit, target);
}

#endif

template<class T> T* query (FUnknown* object, const TUID iid)
{
    void* result = nullptr;
    CHECK (object->queryInterface (iid, &result) == kResultOk && result);
    return static_cast<T*> (result);
}

void iterate (int ms)
{
    for (int i = 0; i < ms / 10; ++i)
    {
#ifdef _WIN32
        MSG message;
        while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage (&message);
            DispatchMessageW (&message);
        }
        Sleep (10);
#else
        while (g_main_context_iteration (nullptr, FALSE)) {}
        g_usleep (10000);
#endif
    }
}
}

#ifdef __linux__
// The first window inside `parent`, and its size.
bool childOf (Display* x, ::Window parent, int& width, int& height, bool& viewable)
{
    ::Window root, up, *children = nullptr;
    unsigned count = 0;
    if (!XQueryTree (x, parent, &root, &up, &children, &count) || count == 0) return false;
    XWindowAttributes a {};
    XGetWindowAttributes (x, children[0], &a);
    XFree (children);
    width = a.width;
    height = a.height;
    viewable = a.map_state == IsViewable;
    return true;
}

// How many colours a grid over the window shows: a blank editor is one or two, a line of text on
// a plain page about twenty, a panel well over a hundred. Only the part on
// the screen can be read (a large editor runs past a small one).
size_t coloursIn (Display* x, ::Window window, int width, int height)
{
    int left = 0, top = 0;
    ::Window child;
    XTranslateCoordinates (x, window, DefaultRootWindow (x), 0, 0, &left, &top, &child);
    width = std::min (width, DisplayWidth (x, DefaultScreen (x)) - left);
    height = std::min (height, DisplayHeight (x, DefaultScreen (x)) - top);
    std::set<unsigned long> seen;
    if (auto* image = XGetImage (x, window, 0, 0, unsigned (width), unsigned (height), AllPlanes, ZPixmap))
    {
        for (int y = 0; y < height; y += 5)
            for (int i = 0; i < width; i += 5) seen.insert (XGetPixel (image, i, y));
        XDestroyImage (image);
    }
    return seen.size();
}

int plainX11 (const char* path, const char* picture)
{
    if (!std::getenv ("DISPLAY") || !gtk_init_check (nullptr, nullptr))
    {
        std::cerr << "No display: editor not opened\n";
        return 0;
    }
    auto* module = dlopen (path, RTLD_NOW | RTLD_LOCAL);
    if (!module) std::cerr << dlerror() << "\n";
    CHECK (module);
    auto entry = reinterpret_cast<bool (*) (void*)> (dlsym (module, "ModuleEntry"));
    auto exit = reinterpret_cast<bool (*)()> (dlsym (module, "ModuleExit"));
    auto getFactory = reinterpret_cast<IPluginFactory* (*)()> (dlsym (module, "GetPluginFactory"));
    CHECK (entry && exit && getFactory && entry (module));
    auto* factory = getFactory();
    PClassInfo info {};
    CHECK (factory && factory->getClassInfo (0, &info) == kResultOk);
    void* object = nullptr;
    CHECK (factory->createInstance (info.cid, Vst::IComponent_iid, &object) == kResultOk);
    auto* component = static_cast<Vst::IComponent*> (object);
    CHECK (component->initialize (nullptr) == kResultOk);
    auto* controller = query<Vst::IEditController> (component, Vst::IEditController_iid);

    RunLoop loop;
    Frame frame;
    frame.loop = &loop;
    auto* view = controller->createView (Vst::ViewType::kEditor);
    CHECK (view && view->isPlatformTypeSupported (kPlatformTypeX11EmbedWindowID) == kResultTrue);
    ViewRect size;
    CHECK (view->getSize (&size) == kResultOk && size.getWidth() > 0 && size.getHeight() > 0);
    CHECK (view->setFrame (&frame) == kResultOk);

    // The host's window, on the host's own connection to the X server.
    auto* x = XOpenDisplay (nullptr);
    CHECK (x);
    const int width = size.getWidth(), height = size.getHeight();
    auto parent = XCreateSimpleWindow (x, DefaultRootWindow (x), 20, 20, unsigned (width), unsigned (height), 0, 0, 0);
    XMapWindow (x, parent);
    XSync (x, False);
    CHECK (view->attached (reinterpret_cast<void*> (uintptr_t (parent)), kPlatformTypeX11EmbedWindowID) == kResultOk);

    // Until the editor's window fills the parent and shows something; a page can take a while.
    int w = 0, h = 0;
    bool viewable = false;
    size_t colours = 0;
    for (int i = 0; i < 600; ++i)
    {
        iterate (100);
        if (childOf (x, parent, w, h, viewable) && viewable && w == width && h == height
            && (colours = coloursIn (x, parent, width, height)) > 64) break;
    }
    std::cerr << "  editor " << info.name << ": " << w << " x " << h << (viewable ? ", shown" : ", not shown")
              << ", " << colours << " colours, in a parent of " << width << " x " << height << "\n";
    CHECK (viewable && w == width && h == height);
    CHECK (colours > 64);   // a line of text on a plain page is about twenty
    if (picture)
        CHECK (std::system ((std::string ("import -window root '") + picture + "'").c_str()) == 0);

    // The host makes its window larger: the editor follows.
    XResizeWindow (x, parent, unsigned (width + 60), unsigned (height + 40));
    XSync (x, False);
    for (int i = 0; i < 100 && !(childOf (x, parent, w, h, viewable) && w == width + 60 && h == height + 40); ++i) iterate (20);
    std::cerr << "  after the host's resize: " << w << " x " << h << "\n";
    CHECK (w == width + 60 && h == height + 40);

    CHECK (view->removed() == kResultOk);
    view->setFrame (nullptr);
    view->release();
    iterate (100);
    XDestroyWindow (x, parent);
    XCloseDisplay (x);
    CHECK (component->terminate() == kResultOk);
    controller->release();
    component->release();
    factory->release();
    CHECK (exit());
    std::cerr << "Editor shown in a plain X11 window\n";
    return 0;
}
#endif

int main (int argc, char** argv)
{
#ifdef __linux__
    if (argc >= 3 && !std::strcmp (argv[2], "--plain-x11"))
        return plainX11 (argv[1], argc >= 4 ? argv[3] : nullptr);
#endif
    CHECK (argc == 2);
#ifdef _WIN32
    auto module = LoadLibraryA (argv[1]);
    CHECK (module);
    auto symbol = [&] (const char* name) { return reinterpret_cast<void*> (GetProcAddress (module, name)); };
    auto init = reinterpret_cast<bool (*)()> (symbol ("InitDll"));
    auto exit = reinterpret_cast<bool (*)()> (symbol ("ExitDll"));
    CHECK (init && init());
#else
    auto* module = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module) std::cerr << dlerror() << "\n";
    CHECK (module);
    auto symbol = [&] (const char* name) { return dlsym (module, name); };
    auto entry = reinterpret_cast<bool (*) (void*)> (symbol ("ModuleEntry"));
    auto exit = reinterpret_cast<bool (*)()> (symbol ("ModuleExit"));
    CHECK (entry && entry (module));
#endif
    auto getFactory = reinterpret_cast<IPluginFactory* (*)()> (symbol ("GetPluginFactory"));
    CHECK (exit && getFactory);
    auto* factory = getFactory();
    CHECK (factory && factory->countClasses() == 1);
    PClassInfo info {};
    CHECK (factory->getClassInfo (0, &info) == kResultOk && !std::strcmp (info.category, kVstAudioEffectClass));
    CHECK (!std::strcmp (info.name, "Panel Probe"));

    void* object = nullptr;
    CHECK (factory->createInstance (info.cid, Vst::IComponent_iid, &object) == kResultOk);
    auto* component = static_cast<Vst::IComponent*> (object);
    CHECK (component->initialize (nullptr) == kResultOk);
    auto* processor = query<Vst::IAudioProcessor> (component, Vst::IAudioProcessor_iid);
    auto* controller = query<Vst::IEditController> (component, Vst::IEditController_iid);
    TUID controllerId;
    CHECK (component->getControllerClassId (controllerId) != kResultOk); // one object, no separate controller
    Handler handler;
    CHECK (controller->setComponentHandler (&handler) == kResultOk);

    CHECK (controller->getParameterCount() == 1);
    Vst::ParameterInfo param {};
    CHECK (controller->getParameterInfo (0, param) == kResultOk && param.id == 1 && param.stepCount == 127);
    CHECK (param.flags & Vst::ParameterInfo::kCanAutomate);
    CHECK (std::lround (param.defaultNormalizedValue * 127) == 64);
    Vst::String128 text {};
    CHECK (controller->getParamStringByValue (1, 32 / 127.0, text) == kResultOk && text[0] == '3' && text[1] == '2' && !text[2]);
    Vst::ParamValue parsed = 0;
    CHECK (controller->getParamValueByString (1, text, parsed) == kResultOk && std::lround (parsed * 127) == 32);
    CHECK (component->getBusCount (Vst::kAudio, Vst::kInput) == 1 && component->getBusCount (Vst::kEvent, Vst::kOutput) == 1);
    Vst::SpeakerArrangement stereo = 3, mono = 1u << 19;
    CHECK (processor->setBusArrangements (&stereo, 1, &stereo, 1) == kResultTrue);
    CHECK (processor->setBusArrangements (&mono, 1, &mono, 1) != kResultTrue);

    Vst::ProcessSetup setup { Vst::kRealtime, Vst::kSample32, 64, 48000 };
    CHECK (processor->setupProcessing (setup) == kResultOk);
    CHECK (component->setActive (true) == kResultOk);
    CHECK (processor->setProcessing (true) == kResultOk);

    // Automation at sample 5 comes out as CC 74 at sample 5; the audio passes through.
    float left[16], right[16], outLeft[16] {}, outRight[16] {};
    for (int i = 0; i < 16; ++i) { left[i] = 0.25f; right[i] = -0.5f; }
    float* ins[2] { left, right };
    float* outs[2] { outLeft, outRight };
    Vst::AudioBusBuffers in {}, out {};
    in.numChannels = out.numChannels = 2;
    in.channelBuffers32 = ins;
    out.channelBuffers32 = outs;
    Changes changes;
    auto& queue = changes.queues.emplace_back();
    queue.id = 1;
    queue.offset = 5;
    queue.value = 32 / 127.0;
    Events midiOut;
    Vst::ProcessContext context {};
    context.state = Vst::ProcessContext::kPlaying | Vst::ProcessContext::kTempoValid;
    context.tempo = 120;
    context.sampleRate = 48000;
    Vst::ProcessData data {};
    data.processMode = Vst::kRealtime;
    data.symbolicSampleSize = Vst::kSample32;
    data.numSamples = 16;
    data.numInputs = data.numOutputs = 1;
    data.inputs = &in;
    data.outputs = &out;
    data.inputParameterChanges = &changes;
    data.outputEvents = &midiOut;
    data.processContext = &context;
    CHECK (processor->process (data) == kResultOk);
    CHECK (outLeft[15] == 0.25f && outRight[0] == -0.5f);
    CHECK (midiOut.list.size() == 1);
    const auto& cc = midiOut.list[0];
    CHECK (cc.type == Vst::Event::kLegacyMIDICCOutEvent && cc.sampleOffset == 5);
    CHECK (cc.midiCCOut.controlNumber == 74 && cc.midiCCOut.channel == 0 && cc.midiCCOut.value == 32);

    // The state is the CLAP plug-in's own bytes.
    Stream saved;
    CHECK (component->getState (&saved) == kResultOk);
    CHECK ((saved.bytes == std::vector<uint8_t> { 'M', 'O', 'P', 1, 32 }));
    Stream other;
    other.bytes = { 'M', 'O', 'P', 1, 100 };
    CHECK (component->setState (&other) == kResultOk);
    CHECK (controller->setComponentState (&other) == kResultOk);
    CHECK (std::lround (controller->getParamNormalized (1) * 127) == 100);
    Stream bad;
    bad.bytes = { 'X' };
    CHECK (component->setState (&bad) != kResultOk);
    CHECK (std::lround (controller->getParamNormalized (1) * 127) == 100);
    for (int i = 0; i < 100 && !(handler.restarts & Vst::kParamValuesChanged); ++i) iterate (10);
    CHECK (handler.restarts & Vst::kParamValuesChanged);

#ifdef __linux__
    // The editor, when there is a display to put it on.
    if (std::getenv ("DISPLAY") && gtk_init_check (nullptr, nullptr))
    {
        RunLoop loop;
        Frame frame;
        frame.loop = &loop;
        auto* view = controller->createView (Vst::ViewType::kEditor);
        CHECK (view && view->isPlatformTypeSupported (kPlatformTypeX11EmbedWindowID) == kResultTrue);
        ViewRect size;
        CHECK (view->getSize (&size) == kResultOk && size.getWidth() == 340 && size.getHeight() == 340);
        CHECK (view->setFrame (&frame) == kResultOk);
        auto* window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
        auto* socket = gtk_socket_new();
        gtk_container_add (GTK_CONTAINER (window), socket);
        gtk_widget_set_size_request (socket, 340, 340);
        gtk_widget_show_all (window);
        auto parent = reinterpret_cast<void*> (uintptr_t (gtk_socket_get_id (GTK_SOCKET (socket))));
        CHECK (view->attached (parent, kPlatformTypeX11EmbedWindowID) == kResultOk);
        CHECK (!loop.sources.empty()); // the editor's timer and our wake descriptor
        WebKitWebView* page = nullptr;
        visit (window, &page);
        CHECK (page);
        handler.log.clear();
        // The host is idle now: the edit reaches it through a flush on the main thread.
        for (int i = 0; i < 1500 && handler.log.size() < 3; ++i)
        {
            if (i % 25 == 5)
                webkit_web_view_evaluate_javascript (page, "if (document.querySelector('output')?.textContent === 'Cutoff 100')"
                    " document.querySelector('#dial').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowUp'}))",
                    -1, nullptr, nullptr, nullptr, nullptr, nullptr);
            iterate (20);
        }
        for (auto& line : handler.log) std::cerr << "  host heard: " << line << "\n";
        CHECK ((handler.log == std::vector<std::string> { "begin 1", "perform 1 101", "end 1" }));
        CHECK (std::lround (controller->getParamNormalized (1) * 127) == 101);
        CHECK (view->removed() == kResultOk);
        view->setFrame (nullptr);
        view->release();
        gtk_widget_destroy (window);
        iterate (100);
        CHECK (loop.sources.empty());
        std::cerr << "Editor opened, edited and closed\n";
    }
    else std::cerr << "No display: editor not opened\n";
#else
    std::cerr << "Editor not opened here: the Windows editor needs a WebView2 runtime and a desktop\n";
#endif

    CHECK (processor->setProcessing (false) == kResultOk);
    CHECK (component->setActive (false) == kResultOk);
    CHECK (component->terminate() == kResultOk);
    controller->release();
    processor->release();
    component->release();
    factory->release();
    CHECK (exit());
    std::cerr << "VST3 host test passed\n";
}
