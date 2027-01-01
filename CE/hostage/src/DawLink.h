#pragma once

// DawLink — HoSTage as a plug-in in a DAW, HoSTage's side. What the DAW loads (CE/hostage/plugin)
// is small: it starts this same program as "HoSTage --daw ..." and the rack runs here, in a
// process of its own, one per instance. A plug-in in the rack that crashes, or HoSTage itself,
// does not take the DAW with it, and the window, the web view and the plug-ins' own editors work
// as they do in the program.
//
// Two ways between the two, both the live plug-in worker's:
//   audio    PluginWorkerSharedMemory: a block of sound, its MIDI, the DAW's clock and its moved
//            parameters in; the rack's sound out. The plug-in waits for the answer inside the
//            DAW's own block, so this adds no latency.
//   control  PluginWorkerControlChannel: the DAW's sample rate and block size, the project's
//            state, the window. Requests are answered under their own id; what HoSTage tells of
//            its own accord (a knob moved here, a new latency) has the id 0.

#include "PluginWorkerControlChannel.h"
#include "PluginWorkerSharedMemory.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace conspire::host
{

class InstrumentHostService;

/** What the DAW sees as the plug-in's parameters. Their order is what a project saves: it never
    changes. Macro 1 to 16 (0 to 1), Scene (0 none, 1 to 32), Master Level (0 to 2). */
namespace daw
{
inline constexpr int macros = 16;
inline constexpr int scene = 16;
inline constexpr int masterLevel = 17;
inline constexpr int parameterCount = 18;
inline constexpr int scenes = 32;

inline constexpr int inputChannels = 2;    // "Live input"
inline constexpr int outputChannels = 8;   // the main pair and three more

/** The sizes the plug-in makes the shared memory with. */
inline plugin_worker::DataPlaneConfig dataPlaneConfig()
{
    return { 4096, inputChannels, outputChannels, 256, 64 * 1024 };
}

/** The window's size until somebody changes it, and the smallest one, at 100 %. */
inline constexpr int defaultWidth = 1280, defaultHeight = 820, minimumWidth = 800, minimumHeight = 500;
}

/** "HoSTage --daw <generation> <mapping> <input> <output> <pipe> <process id of the DAW>". */
struct DawArguments
{
    std::uint32_t generation = 0;
    plugin_worker::SharedMemoryNames names;
    std::uint32_t parentProcess = 0;

    static bool parse (int argc, char** argv, DawArguments& out);
};

class DawLink
{
public:
    /** What the program does for the plug-in. All called on the main thread. */
    struct Window
    {
        /** Shows HoSTage's window inside the DAW's, `width` x `height` of its pixels. */
        std::function<bool (std::int64_t parent, int width, int height)> open;
        std::function<void()> close;
        std::function<void (int width, int height)> resize;
        std::function<void()> quit;
    };

    DawLink (const DawArguments&, Window);
    ~DawLink();

    /** Opens the two ways. False when the plug-in is not there. */
    bool open (std::string& error);

    /** The rack is there: answers the plug-in from now on. */
    void start (InstrumentHostService&);
    /** Before the rack goes. */
    void stop();

    /** 30 times a second, main thread: the DAW's parameters and the rack's follow each other, and
        a changed latency is told. */
    void tick();

private:
    void listen();
    void renderAudio();
    void handle (const plugin_worker::Message&);
    void reply (const plugin_worker::Message& to, cv::Value payload);
    void tell (plugin_worker::MessageType, cv::Value payload);
    void startAudio();
    void stopAudio();
    void readRack();
    cv::Value parameters() const;
    cv::Value timing() const;

    DawArguments arguments;
    Window window;
    plugin_worker::PluginWorkerControlChannel control;
    plugin_worker::SharedDataPlaneMapping mapping;
    InstrumentHostService* service = nullptr;

    std::thread listener, audio, watchdog;
    std::atomic<bool> ending { false }, audioEnding { false };
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    // The DAW's value of each parameter, as last heard or told, and the one acted on.
    std::array<std::atomic<float>, daw::parameterCount> hostValues {};
    std::array<float, daw::parameterCount> settled {};
    int toldLatency = 0, seenLatency = 0;
    double toldTail = 0.0;
    int latencyTicks = 0;      // since seenLatency last changed
    int toldEdits = 0;
    bool evenTick = false;
    bool movedByDaw = false;   // not on the page yet
    int quietTicks = 0;        // after a project was loaded: what that changes is not an edit
    double sampleRate = 0.0;
    int blockSize = 0;
    bool offline = false;
};

} // namespace conspire::host
