// AudioTests.cpp — does it run: a device opens, the callback comes with the buffer size and sample
// rate asked for, and a removed device is reported lost. On Linux the same over ALSA's "null" PCM, on macOS
// over the default CoreAudio device.

#include "ca/AudioSystem.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace
{
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

struct Counter : ca::AudioCallback
{
    std::atomic<int> blocks { 0 }, frames { 0 }, ins { 0 }, outs { 0 };
    std::atomic<bool> heard { false }, started { false }, ended { false };

    void aboutToStart (const ca::StreamInfo&) override { started = true; }
    void process (const float* const* in, int numIn, float* const*, int numOut, int numFrames) override
    {
        ++blocks;
        frames = numFrames;
        ins = numIn;
        outs = numOut;
        if (numIn > 0 && in[0][numFrames / 2] != 0.0f) heard = true;
    }
    void stopped() override { ended = true; }
};

void runFor (ca::AudioDevice& device, Counter& counter, int ms)
{
    const auto error = device.start (counter);
    check (error.empty(), ("start: " + error).c_str());
    std::this_thread::sleep_for (std::chrono::milliseconds (ms));
    device.stop();
}
}

int main()
{
    // The setup survives a trip through cv::Value.
    ca::AudioSetup saved { "Test", "test", "test", "Test device", "Test device", 48000, 256, { 0, 1 }, { 1 }, true };
    check (ca::setupFromValue (ca::toValue (saved)) == saved, "setup saved and loaded as a value");

    // The test system, at the real rate: half a second of 256-frame blocks at 48 kHz is ~94 blocks.
    {
        auto system = ca::AudioSystem::create ("Test");
        auto* test = static_cast<ca::TestAudioSystem*> (system.get());
        std::atomic<int> changes { 0 };
        system->onDevicesChanged = [&] { ++changes; };

        std::string error;
        auto device = system->open ({ "Test", "test", "test", "", "", 48000, 256, {}, { 0 } }, error);
        check (device != nullptr, ("open the test device: " + error).c_str());
        if (device == nullptr) return 1;
        check (device->info().sampleRate == 48000 && device->info().bufferSize == 256, "reports 48000 Hz, 256 frames");

        Counter c;
        runFor (*device, c, 500);
        std::printf ("     %d blocks of %d frames, %d in, %d out\n", c.blocks.load(), c.frames.load(), c.ins.load(), c.outs.load());
        check (c.started && c.ended, "aboutToStart and stopped called");
        check (c.frames == 256 && c.ins == 2 && c.outs == 1, "blocks of 256 frames, 2 inputs, the 1 output asked for");
        check (c.blocks > 70 && c.blocks < 110, "paced at the real rate");
        check (c.heard, "the input carries the sine");

        std::atomic<bool> lostSaid { false };
        device->onLost = [&] (const std::string&) { lostSaid = true; };
        Counter again;
        device->start (again);
        test->removeDevice ("test");
        std::this_thread::sleep_for (std::chrono::milliseconds (50));
        check (device->isLost() && lostSaid && ! device->isRunning() && again.ended, "a removed device is lost, stopped and said so");
        check (changes == 1, "the device list change was told");
    }

#if defined(__linux__)
    // ALSA, through its "null" PCM: no card needed, and it takes any rate and size.
    {
        auto system = ca::AudioSystem::create ("ALSA");
        const auto list = system->devices();
        std::printf ("     ALSA lists %zu devices\n", list.size());
        for (const auto& d : list)
            std::printf ("       %s (%s): %d in, %d out\n", d.name.c_str(), d.id.c_str(), d.inputChannels, d.outputChannels);

        std::string error;
        auto device = system->open ({ "ALSA", "null", "null", "", "", 48000, 256, {}, {} }, error);
        check (device != nullptr, ("open ALSA null: " + error).c_str());
        if (device != nullptr)
        {
            const auto info = device->info();
            std::printf ("     ALSA null: %g Hz, %d frames, latency in %d out %d, %zu in, %zu out\n", info.sampleRate,
                         info.bufferSize, info.inputLatency, info.outputLatency, info.activeInputs.size(), info.activeOutputs.size());
            check (info.sampleRate == 48000 && info.bufferSize == 256, "ALSA reports 48000 Hz, 256 frames");
            Counter c;
            runFor (*device, c, 200);
            std::printf ("     %d blocks of %d frames\n", c.blocks.load(), c.frames.load());
            check (c.blocks > 0 && c.frames == 256 && c.ins > 0 && c.outs > 0, "ALSA calls back with 256-frame blocks, in and out");
            check (! device->isLost(), "ALSA device still there");
        }
    }
#endif

#if defined(__APPLE__)
    // CoreAudio: list what the Mac has, then run its default output (or, with none, its default
    // input) for a moment at 256 frames. Silence is written; nothing is heard. A Mac with no audio
    // device at all lists none and skips the rest.
    {
        auto system = ca::AudioSystem::create ("CoreAudio");
        check (system != nullptr && system->unavailable().empty(), "CoreAudio is there");
        const auto list = system->devices();
        std::printf ("     CoreAudio lists %zu devices\n", list.size());
        const ca::DeviceInfo* chosen = nullptr;
        for (const auto& d : list)
        {
            std::printf ("       %s (%s): %d in, %d out, %g Hz, %d frames%s%s\n", d.name.c_str(), d.id.c_str(),
                         d.inputChannels, d.outputChannels, d.defaultSampleRate, d.defaultBufferSize,
                         d.isDefaultInput ? ", default input" : "", d.isDefaultOutput ? ", default output" : "");
            if (d.isDefaultOutput || (chosen == nullptr && d.isDefaultInput))
                chosen = &d;
        }
        if (chosen != nullptr)
        {
            ca::AudioSetup setup;
            setup.system = "CoreAudio";
            (chosen->isDefaultOutput ? setup.outputDevice : setup.inputDevice) = chosen->id;
            setup.bufferSize = 256;
            std::string error;
            auto device = system->open (setup, error);
            check (device != nullptr, ("open the default CoreAudio device: " + error).c_str());
            if (device != nullptr)
            {
                const auto info = device->info();
                std::printf ("     %s: %g Hz, %d frames, latency in %d out %d, %zu in, %zu out\n", chosen->name.c_str(),
                             info.sampleRate, info.bufferSize, info.inputLatency, info.outputLatency,
                             info.activeInputs.size(), info.activeOutputs.size());
                Counter c;
                runFor (*device, c, 300);
                std::printf ("     %d blocks of %d frames, %d xruns\n", c.blocks.load(), c.frames.load(), device->xruns());
                check (c.started && c.ended, "CoreAudio: aboutToStart and stopped called");
                check (c.blocks > 0 && c.frames == info.bufferSize, "CoreAudio calls back in blocks of the size it reports");
                check (! device->isLost(), "CoreAudio device still there");
            }
        }
    }
#endif

    std::printf (failures == 0 ? "all passed\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
