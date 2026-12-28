// ca/AudioSystem.h — the one place a program of ours meets an audio system (HoSTage first).
//
// An AudioSystem lists the devices one system of the computer offers (WASAPI on Windows, ALSA on
// Linux, CoreAudio on macOS, our own test system anywhere), says when that list changes, and opens a device: an input,
// an output or both, at a sample rate and buffer size, with some of their channels on. The open
// AudioDevice runs one AudioCallback on the system's audio thread, in blocks of exactly the buffer
// size it reports, with the active channels only, as non-interleaved floats.
//
// Which system is used is chosen by name (AudioSystem::create). An AudioSetup says everything a
// program needs to open the same device again, and goes to and from a cv::Value so it can be saved.

#pragma once

#include "cv/Value.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ca
{

/** One device as the system lists it. A device that only plays has no inputs, and so on. */
struct DeviceInfo
{
    std::string id;                     // what open() takes; stable while the device stays plugged in
    std::string name;                   // what a person reads
    int inputChannels = 0;
    int outputChannels = 0;
    std::vector<double> sampleRates;    // empty when the system would not say
    std::vector<int> bufferSizes;       // in frames; empty when the system would not say
    double defaultSampleRate = 0;
    int defaultBufferSize = 0;
    bool isDefaultInput = false;
    bool isDefaultOutput = false;
};

/** Everything needed to open a device again. */
struct AudioSetup
{
    std::string system;                 // AudioSystem::name(): "WASAPI", "ALSA", "CoreAudio", "Test"
    std::string inputDevice;            // a DeviceInfo::id, or empty for no input
    std::string outputDevice;           // a DeviceInfo::id, or empty for no output
    std::string inputName;              // the names they had, to find them again when an id changed
    std::string outputName;
    double sampleRate = 0;              // 0: the device's own
    int bufferSize = 0;                 // 0: the device's own
    std::vector<int> inputChannels;     // indices of the channels on, ascending; empty: all of them
    std::vector<int> outputChannels;
    bool exclusive = false;             // WASAPI exclusive mode; ignored elsewhere

    bool operator== (const AudioSetup&) const = default;
};

cv::Value toValue (const AudioSetup&);
AudioSetup setupFromValue (const cv::Value&);   // missing or wrong-typed members keep their defaults

/** What an open device actually runs at, which need not be what the setup asked for. */
struct StreamInfo
{
    double sampleRate = 0;
    int bufferSize = 0;                 // frames per callback, always
    int inputLatency = 0;               // frames, from the sound at the input to the callback
    int outputLatency = 0;              // frames, from the callback to the sound at the output
    std::vector<int> activeInputs;      // device channel index of each input the callback gets
    std::vector<int> activeOutputs;
};

/** Runs on the audio thread, apart from the notes on each member. */
class AudioCallback
{
public:
    virtual ~AudioCallback() = default;

    /** Before the first process(), on the thread that called start(). */
    virtual void aboutToStart (const StreamInfo&) {}

    /** One block. `in` holds numIn channels, `out` numOut, each numFrames long; the outputs come
        cleared and whatever is left in them is played. */
    virtual void process (const float* const* in, int numIn, float* const* out, int numOut, int numFrames) = 0;

    /** After the last process(): on the thread that called stop(), or on the audio thread when the
        stream ended by itself (device lost). */
    virtual void stopped() {}
};

/** An open device. Closed when destroyed. */
class AudioDevice
{
public:
    virtual ~AudioDevice() = default;

    virtual const AudioSetup& setup() const = 0;    // as opened, with the real rate and size filled in
    virtual StreamInfo info() const = 0;

    /** Starts calling `callback`, which must outlive stop(). Returns why not, or empty. */
    virtual std::string start (AudioCallback& callback) = 0;
    virtual void stop() = 0;
    virtual bool isRunning() const = 0;

    /** Stops and lets the device go; the object stays and says so. Destroying it does the same. */
    virtual void close() = 0;

    /** True once the device went away (unplugged, disabled, taken by another program in exclusive
        mode). A lost device never comes back: close it and open the setup again when the device
        list says it is there. */
    virtual bool isLost() const = 0;

    /** Blocks the system had to drop or fill with silence since start(). */
    virtual int xruns() const = 0;

    /** Called once when the device is lost, on whichever thread found out (the audio thread or the
        system's own); set before start(). It must not close or destroy the device: post to the
        program's own thread and do that there. */
    std::function<void (const std::string& why)> onLost;
};

class AudioSystem
{
public:
    virtual ~AudioSystem() = default;

    virtual std::string name() const = 0;

    /** Empty when the system can be used here, or why it cannot. */
    virtual std::string unavailable() const { return {}; }

    virtual std::vector<DeviceInfo> devices() = 0;

    /** Opens what `setup` names: by id, else by the saved name. Returns nothing, with `error` set,
        when it cannot. */
    virtual std::unique_ptr<AudioDevice> open (const AudioSetup& setup, std::string& error) = 0;

    /** Called on a thread of the system's when a device appears, goes, or the default changes.
        Set it once, before the first devices(); a program reopens from there. */
    std::function<void()> onDevicesChanged;

    /** The systems this build has, in the order a program offers them; the first is the usual one. */
    static std::vector<std::string> names();

    /** Makes a system by name. Returns nothing for a name this build does not have. */
    static std::unique_ptr<AudioSystem> create (std::string_view name);
};

/** The test system ("Test"): devices of our own that run the callback on a thread at the real rate,
    with a 440 Hz sine on every input. Devices can be added and removed to stand in for hot-plugging. */
class TestAudioSystem : public AudioSystem
{
public:
    TestAudioSystem();
    ~TestAudioSystem() override;

    std::string name() const override { return "Test"; }
    std::vector<DeviceInfo> devices() override;
    std::unique_ptr<AudioDevice> open (const AudioSetup&, std::string& error) override;

    void addDevice (DeviceInfo);
    void removeDevice (const std::string& id);     // an open device with this id is lost

    struct State;

private:
    std::shared_ptr<State> state;
};

} // namespace ca
