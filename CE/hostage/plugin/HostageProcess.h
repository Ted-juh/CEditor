#pragma once

// HostageProcess — the plug-in's side of HoSTage in a DAW (src/DawLink.h): it starts HoSTage's own
// program for one instance of the plug-in and talks to it. Everything but exchange() is the main
// thread's.

#include "DawLink.h"

#include "ChildProcess.h"

#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>

namespace conspire::host
{

class HostageProcess
{
public:
    /** Called on a thread of this object's own. */
    struct News
    {
        std::function<void (int index, float value)> parameter;   // a knob was turned in HoSTage
        std::function<void (bool edited)> rack;                   // edited, or its timing changed
        std::function<void()> ended;                              // the program is gone
    };

    /** HoSTage's program: named by HOSTAGE_PROGRAM, in this build tree, or where the installer put
        it. Empty when it is nowhere. */
    static fs::path findProgram();

    explicit HostageProcess (News);
    ~HostageProcess();

    /** Starts the program and waits until its rack answers. */
    bool start (const fs::path& program, std::string& error);
    bool isAlive() const noexcept { return alive.load(); }
    double secondsAlive() const;

    /** Asks and waits for the answer; none when the time runs out or the program ends. */
    std::optional<cv::Value> request (plugin_worker::MessageType, cv::Value payload, int timeoutMs);
    void send (plugin_worker::MessageType, cv::Value payload);

    int latency() const noexcept { return latencySamples.load(); }
    double tail() const noexcept { return tailSeconds.load(); }
    void readTiming (const cv::Value& timing);

    /** Audio thread: one block there and back. `taken` says the block is on its way, and
        `midi` is then emptied; while HoSTage is late with the one before, it is not. False when
        nothing came back in time, with `out` silent. */
    struct Block
    {
        const float* const* in = nullptr;      // daw::inputChannels, any of them null
        float* const* out = nullptr;           // daw::outputChannels, any of them null
        std::uint32_t frames = 0;              // at most maxFrames()
        std::span<const plugin_worker::ParameterEvent> parameters;
        std::uint32_t transportFlags = 0;
        double ppq = 0.0, bpm = 0.0;
        std::uint16_t numerator = 4, denominator = 4;
        int waitMs = 10;
    };
    bool exchange (const Block&, cr::MidiEvents& midi, bool& taken) noexcept;
    std::uint32_t maxFrames() const noexcept { return daw::dataPlaneConfig().maxFrames; }

private:
    void listen();

    News news;
    ChildProcess process;
    plugin_worker::PluginWorkerControlChannel control;
    plugin_worker::SharedDataPlaneMapping mapping;
    std::uint32_t generation = 0;
    double startedMs = 0.0;
    std::thread listener;
    std::atomic<bool> alive { false }, ending { false };
    std::atomic<int> latencySamples { 0 };
    std::atomic<double> tailSeconds { 0.0 };

    std::mutex answersLock;
    std::condition_variable answered;
    std::map<std::int64_t, std::optional<cv::Value>> answers;   // asked, and answered when it has one
    std::int64_t nextRequest = 0;

    std::uint64_t sequence = 0;     // audio thread: the block last sent
    int missed = 0;                 // and how many blocks in a row it did not come back in time
};

} // namespace conspire::host
