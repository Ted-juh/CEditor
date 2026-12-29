// TestAudioSystem.cpp — devices of our own, paced by the clock: a thread wakes every buffer's worth
// of time, fills each input with a 440 Hz sine and runs the callback.

#include "Common.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <thread>

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace ca
{

namespace
{
    DeviceInfo standardDevice()
    {
        DeviceInfo d;
        d.id = "test";
        d.name = "Test device";
        d.inputChannels = 2;
        d.outputChannels = 2;
        d.sampleRates = { 44100, 48000, 88200, 96000 };
        d.bufferSizes = { 32, 64, 128, 256, 512, 1024, 2048 };
        d.defaultSampleRate = 48000;
        d.defaultBufferSize = 256;
        d.isDefaultInput = d.isDefaultOutput = true;
        return d;
    }

    class TestDevice;
}

struct TestAudioSystem::State
{
    std::mutex lock;
    std::vector<DeviceInfo> devices { standardDevice() };
    std::vector<TestDevice*> open;
    TestAudioSystem* owner = nullptr;
};

namespace
{

class TestDevice final : public AudioDevice
{
public:
    TestDevice (std::shared_ptr<TestAudioSystem::State> s, AudioSetup setupIn, StreamInfo infoIn)
        : state (std::move (s)), opened (std::move (setupIn)), stream (std::move (infoIn))
    {
        std::lock_guard g (state->lock);
        state->open.push_back (this);
    }

    ~TestDevice() override { close(); }

    const AudioSetup& setup() const override { return opened; }
    StreamInfo info() const override { return stream; }

    std::string start (AudioCallback& cb) override
    {
        if (closed) return "The device is closed.";
        if (lost) return "The device is gone.";
        stop();
        cb.aboutToStart (stream);
        callback = &cb;
        running = true;
        xrunCount = 0;
        worker = std::thread ([this] { run(); });
        return {};
    }

    void stop() override
    {
        running = false;
        if (worker.joinable() && worker.get_id() != std::this_thread::get_id())
        {
            worker.join();
            if (callback != nullptr && ! endedByItself)
                callback->stopped();
        }
        callback = nullptr;
        endedByItself = false;
    }

    bool isRunning() const override { return running; }

    void close() override
    {
        stop();
        if (closed.exchange (true)) return;
        std::lock_guard g (state->lock);
        std::erase (state->open, this);
    }

    bool isLost() const override { return lost; }
    int xruns() const override { return xrunCount; }

    bool uses (const std::string& id) const { return opened.inputDevice == id || opened.outputDevice == id; }

    // With the system's lock held.
    void markLost()
    {
        if (lost.exchange (true)) return;
        if (! running && onLost)
            onLost ("The device was removed.");
    }

private:
    void run()
    {
        detail::raiseAudioThreadPriority();
        detail::Block block;
        block.setSize ((int) stream.activeInputs.size(), (int) stream.activeOutputs.size(), stream.bufferSize);
        const auto period = std::chrono::duration<double> (stream.bufferSize / stream.sampleRate);
       #ifdef _WIN32
        // A normal Windows sleep can take 15.6 ms, longer than several audio blocks.
        // Keep the finer timer local to this stream and fall back on older Windows.
        std::unique_ptr<void, decltype (&CloseHandle)> timer (
            CreateWaitableTimerExW (nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                    TIMER_MODIFY_STATE | SYNCHRONIZE), &CloseHandle);
       #endif
        auto next = std::chrono::steady_clock::now();
        const auto waitForBlock = [&]
        {
           #ifdef _WIN32
            if (timer)
            {
                using Tick = std::chrono::duration<long long, std::ratio<1, 10000000>>;
                const auto left = std::chrono::ceil<Tick> (next - std::chrono::steady_clock::now());
                if (left.count() <= 0) return;
                LARGE_INTEGER due {};
                due.QuadPart = -left.count();   // relative time in 100 ns units
                if (SetWaitableTimer (timer.get(), &due, 0, nullptr, nullptr, FALSE)
                    && WaitForSingleObject (timer.get(), INFINITE) == WAIT_OBJECT_0)
                    return;
            }
           #endif
            std::this_thread::sleep_until (next);
        };

        double phase = 0;
        const double step = 2.0 * 3.14159265358979323846 * 440.0 / stream.sampleRate;

        while (running && ! lost)
        {
            next += std::chrono::duration_cast<std::chrono::steady_clock::duration> (period);
            waitForBlock();
            if (std::chrono::steady_clock::now() - next > period)
            {
                ++xrunCount;   // woke a whole block late: the real thing would have glitched
                next = std::chrono::steady_clock::now();
            }

            for (int f = 0; f < block.frames; ++f)
            {
                const auto v = (float) (0.5 * std::sin (phase));
                phase += step;
                for (auto& c : block.in)
                    c[(size_t) f] = v;
            }
            phase = std::fmod (phase, 2.0 * 3.14159265358979323846);
            block.run (*callback);
        }

        if (lost)
        {
            endedByItself = true;
            running = false;
            callback->stopped();
            if (onLost)
                onLost ("The device was removed.");
        }
    }

    std::shared_ptr<TestAudioSystem::State> state;
    AudioSetup opened;
    StreamInfo stream;
    AudioCallback* callback = nullptr;
    std::thread worker;
    std::atomic<bool> running { false }, lost { false }, closed { false }, endedByItself { false };
    std::atomic<int> xrunCount { 0 };
};

} // namespace

TestAudioSystem::TestAudioSystem() : state (std::make_shared<State>())
{
    state->owner = this;
}

TestAudioSystem::~TestAudioSystem()
{
    std::lock_guard g (state->lock);
    state->owner = nullptr;
}

std::vector<DeviceInfo> TestAudioSystem::devices()
{
    std::lock_guard g (state->lock);
    return state->devices;
}

void TestAudioSystem::addDevice (DeviceInfo d)
{
    {
        std::lock_guard g (state->lock);
        state->devices.push_back (std::move (d));
    }
    if (onDevicesChanged) onDevicesChanged();
}

void TestAudioSystem::removeDevice (const std::string& id)
{
    {
        std::lock_guard g (state->lock);
        std::erase_if (state->devices, [&] (const DeviceInfo& d) { return d.id == id; });
        for (auto* dev : state->open)
            if (dev->uses (id))
                dev->markLost();
    }
    if (onDevicesChanged) onDevicesChanged();
}

std::unique_ptr<AudioDevice> TestAudioSystem::open (const AudioSetup& asked, std::string& error)
{
    const auto list = devices();
    const DeviceInfo* in = asked.inputDevice.empty() && asked.inputName.empty()
                               ? nullptr : detail::findDevice (list, asked.inputDevice, asked.inputName, true);
    const DeviceInfo* out = asked.outputDevice.empty() && asked.outputName.empty()
                                ? nullptr : detail::findDevice (list, asked.outputDevice, asked.outputName, false);
    if (in == nullptr && out == nullptr)
    {
        error = "No such test device.";
        return nullptr;
    }

    const auto& main = out != nullptr ? *out : *in;
    AudioSetup s = asked;
    s.system = name();
    if (in != nullptr) { s.inputDevice = in->id; s.inputName = in->name; } else s.inputDevice.clear();
    if (out != nullptr) { s.outputDevice = out->id; s.outputName = out->name; } else s.outputDevice.clear();
    s.sampleRate = asked.sampleRate > 0 ? asked.sampleRate : main.defaultSampleRate;
    s.bufferSize = asked.bufferSize > 0 ? asked.bufferSize : main.defaultBufferSize;
    if (s.sampleRate <= 0) s.sampleRate = 48000;
    if (s.bufferSize <= 0) s.bufferSize = 256;

    StreamInfo info;
    info.sampleRate = s.sampleRate;
    info.bufferSize = s.bufferSize;
    info.inputLatency = in != nullptr ? s.bufferSize : 0;
    info.outputLatency = out != nullptr ? s.bufferSize : 0;
    info.activeInputs = in != nullptr ? detail::activeChannels (asked.inputChannels, in->inputChannels) : std::vector<int>();
    info.activeOutputs = out != nullptr ? detail::activeChannels (asked.outputChannels, out->outputChannels) : std::vector<int>();
    return std::make_unique<TestDevice> (state, std::move (s), std::move (info));
}

} // namespace ca
