// CoreAudioSystem.cpp — CoreAudio on macOS, through the HAL's AudioObject interface (plain C).
//
// Every audio device the HAL lists is one device here, with its inputs and outputs together, as the
// system shows them; its id is the HAL's UID, which stays the same across restarts and replugging.
// Opening sets the device's nominal sample rate and its buffer frame size (the HAL's "IO buffer"),
// then registers an IO proc (AudioDeviceCreateIOProcID). The HAL calls that proc on its own realtime
// thread, with the device's streams as AudioBufferLists of 32-bit floats: each buffer one stream,
// its channels interleaved. The callback gets the active channels apart, non-interleaved.
//
// One device for input and output is one proc, which sees both buffers in one call. An input and an
// output on two devices are two procs on two HAL threads and two clocks: the input proc fills a
// FIFO (one writer, one reader, no lock) and the output proc runs the callback from it. As in the
// WASAPI system, a FIFO that grows past `high` drops down to `target`, and one that runs dry repeats
// the last block's input; each counts as an xrun.
//
// The HAL calls a proc with as many frames as the buffer frame size, almost always; the callback is
// promised blocks of exactly that size, so what comes otherwise goes through the FIFO and a queue of
// rendered frames, and the callback still sees whole blocks.
//
// The HAL tells listeners (AudioObjectAddPropertyListener) on a thread of its own when the device
// list or a default device changes, when a device dies, when its rate is changed under us, and when
// it overloads (an xrun). A device that left the list or stopped being alive is lost, as elsewhere.

#include "Common.h"

#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <utility>

namespace ca::detail
{

namespace
{

const double commonRates[] = { 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000 };

// kAudioObjectPropertyElementMain, which older SDKs call ...ElementMaster; both are 0.
constexpr AudioObjectPropertyElement mainElement = 0;
constexpr AudioObjectPropertyScope globalScope = kAudioObjectPropertyScopeGlobal;
constexpr AudioObjectPropertyScope inputScope = kAudioObjectPropertyScopeInput;
constexpr AudioObjectPropertyScope outputScope = kAudioObjectPropertyScopeOutput;

AudioObjectPropertyAddress address (AudioObjectPropertySelector selector, AudioObjectPropertyScope scope = globalScope)
{
    return { selector, scope, mainElement };
}

template <typename T>
bool get (AudioObjectID object, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope, T& value)
{
    const auto a = address (selector, scope);
    UInt32 size = sizeof (T);
    return AudioObjectGetPropertyData (object, &a, 0, nullptr, &size, &value) == noErr && size == sizeof (T);
}

template <typename T>
OSStatus set (AudioObjectID object, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope, const T& value)
{
    const auto a = address (selector, scope);
    return AudioObjectSetPropertyData (object, &a, 0, nullptr, sizeof (T), &value);
}

template <typename T>
std::vector<T> getList (AudioObjectID object, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope)
{
    const auto a = address (selector, scope);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (object, &a, 0, nullptr, &size) != noErr || size < sizeof (T))
        return {};
    std::vector<T> out (size / sizeof (T));
    size = (UInt32) (out.size() * sizeof (T));
    if (AudioObjectGetPropertyData (object, &a, 0, nullptr, &size, out.data()) != noErr)
        return {};
    out.resize (size / sizeof (T));
    return out;
}

std::string utf8 (CFStringRef s)
{
    if (s == nullptr) return {};
    if (const char* direct = CFStringGetCStringPtr (s, kCFStringEncodingUTF8)) return direct;
    std::string out ((size_t) CFStringGetMaximumSizeForEncoding (CFStringGetLength (s), kCFStringEncodingUTF8) + 1, '\0');
    if (! CFStringGetCString (s, out.data(), (CFIndex) out.size(), kCFStringEncodingUTF8)) return {};
    out.resize (std::strlen (out.c_str()));
    return out;
}

// A CFString property; the HAL hands us a reference we release.
std::string stringProperty (AudioObjectID object, AudioObjectPropertySelector selector)
{
    CFStringRef s = nullptr;
    if (! get (object, selector, globalScope, s) || s == nullptr) return {};
    auto out = utf8 (s);
    CFRelease (s);
    return out;
}

std::string describe (OSStatus status)
{
    // Most HAL errors are four letters ('!dev', 'nope'); show them so.
    const auto u = (std::uint32_t) status;
    const char c[] = { char (u >> 24), char (u >> 16), char (u >> 8), char (u), 0 };
    bool letters = true;
    for (int i = 0; i < 4; ++i)
        letters = letters && c[i] >= 32 && c[i] < 127;
    return letters ? std::string ("'") + c + "'" : std::to_string ((long) status);
}

// Where device channel n sits in the AudioBufferList the HAL hands the proc: which buffer (stream),
// and which of its interleaved channels.
struct Place
{
    int buffer = 0, offset = 0;
};

std::vector<Place> channelPlaces (AudioObjectID device, AudioObjectPropertyScope scope)
{
    std::vector<Place> places;
    const auto a = address (kAudioDevicePropertyStreamConfiguration, scope);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (device, &a, 0, nullptr, &size) != noErr || size < sizeof (AudioBufferList))
        return places;
    // malloc'd, so aligned for the pointers an AudioBufferList holds.
    auto* list = static_cast<AudioBufferList*> (std::malloc (size));
    if (list == nullptr) return places;
    if (AudioObjectGetPropertyData (device, &a, 0, nullptr, &size, list) == noErr)
        for (UInt32 b = 0; b < list->mNumberBuffers; ++b)
            for (UInt32 c = 0; c < list->mBuffers[b].mNumberChannels; ++c)
                places.push_back ({ (int) b, (int) c });
    std::free (list);
    return places;
}

// Whether every stream of that side hands the proc 32-bit floats, as the HAL's streams do.
bool takesFloats (AudioObjectID device, AudioObjectPropertyScope scope)
{
    for (auto stream : getList<AudioStreamID> (device, kAudioDevicePropertyStreams, scope))
    {
        AudioStreamBasicDescription f {};
        if (! get (stream, kAudioStreamPropertyVirtualFormat, globalScope, f)) continue;
        if (f.mFormatID != kAudioFormatLinearPCM || (f.mFormatFlags & kAudioFormatFlagIsFloat) == 0
            || f.mBitsPerChannel != 32 || (f.mFormatFlags & kAudioFormatFlagIsBigEndian) != 0)
            return false;
    }
    return true;
}

// Frames from the sound to the proc, or from the proc to the sound, not counting the buffer.
int latencyOf (AudioObjectID device, AudioObjectPropertyScope scope)
{
    UInt32 deviceFrames = 0, safety = 0, streamFrames = 0;
    get (device, kAudioDevicePropertyLatency, scope, deviceFrames);
    get (device, kAudioDevicePropertySafetyOffset, scope, safety);
    const auto streams = getList<AudioStreamID> (device, kAudioDevicePropertyStreams, scope);
    if (! streams.empty())
        get (streams.front(), kAudioStreamPropertyLatency, globalScope, streamFrames);
    return (int) (deviceFrames + safety + streamFrames);
}

struct Listed
{
    AudioObjectID object = kAudioObjectUnknown;
    DeviceInfo info;
};

std::vector<Listed> listDevices()
{
    std::vector<Listed> out;
    AudioObjectID defaultIn = kAudioObjectUnknown, defaultOut = kAudioObjectUnknown;
    get (kAudioObjectSystemObject, kAudioHardwarePropertyDefaultInputDevice, globalScope, defaultIn);
    get (kAudioObjectSystemObject, kAudioHardwarePropertyDefaultOutputDevice, globalScope, defaultOut);

    for (auto object : getList<AudioObjectID> (kAudioObjectSystemObject, kAudioHardwarePropertyDevices, globalScope))
    {
        UInt32 hidden = 0;
        if (get (object, kAudioDevicePropertyIsHidden, globalScope, hidden) && hidden != 0) continue;

        DeviceInfo d;
        d.id = stringProperty (object, kAudioDevicePropertyDeviceUID);
        if (d.id.empty()) continue;
        d.name = stringProperty (object, kAudioObjectPropertyName);
        if (d.name.empty()) d.name = d.id;
        d.inputChannels = (int) channelPlaces (object, inputScope).size();
        d.outputChannels = (int) channelPlaces (object, outputScope).size();
        if (d.inputChannels == 0 && d.outputChannels == 0) continue;

        // A range of rates offers the common ones inside it; a single rate (a headset's 16000) itself.
        for (const auto& r : getList<AudioValueRange> (object, kAudioDevicePropertyAvailableNominalSampleRates, globalScope))
        {
            if (r.mMinimum == r.mMaximum)
                d.sampleRates.push_back (r.mMinimum);
            else
                for (double rate : commonRates)
                    if (rate >= r.mMinimum && rate <= r.mMaximum)
                        d.sampleRates.push_back (rate);
        }
        std::sort (d.sampleRates.begin(), d.sampleRates.end());
        d.sampleRates.erase (std::unique (d.sampleRates.begin(), d.sampleRates.end()), d.sampleRates.end());

        Float64 nominal = 0;
        get (object, kAudioDevicePropertyNominalSampleRate, globalScope, nominal);
        d.defaultSampleRate = nominal > 0 ? nominal : nearestRate (d.sampleRates, 48000);

        AudioValueRange sizes {};
        if (get (object, kAudioDevicePropertyBufferFrameSizeRange, globalScope, sizes))
            for (int s = 16; s <= 4096; s *= 2)
                if (s >= sizes.mMinimum && s <= sizes.mMaximum)
                    d.bufferSizes.push_back (s);
        UInt32 frames = 0;
        get (object, kAudioDevicePropertyBufferFrameSize, globalScope, frames);
        d.defaultBufferSize = frames > 0 ? (int) frames : 512;

        d.isDefaultInput = object == defaultIn && d.inputChannels > 0;
        d.isDefaultOutput = object == defaultOut && d.outputChannels > 0;
        out.push_back ({ object, std::move (d) });
    }
    return out;
}

// Sets the nominal rate and waits for the device to take it (the HAL changes it asynchronously).
// Returns the rate the device runs at afterwards, which is the old one when it refused.
double setRate (AudioObjectID device, double wanted)
{
    Float64 now = 0;
    get (device, kAudioDevicePropertyNominalSampleRate, globalScope, now);
    if (now == wanted || wanted <= 0) return now;
    const Float64 rate = wanted;
    if (set (device, kAudioDevicePropertyNominalSampleRate, globalScope, rate) != noErr) return now;
    for (int i = 0; i < 200 && now != wanted; ++i)
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (10));
        get (device, kAudioDevicePropertyNominalSampleRate, globalScope, now);
    }
    return now;
}

// Sets the buffer frame size, kept inside the device's range; returns the size it runs at.
int setBufferSize (AudioObjectID device, int wanted)
{
    AudioValueRange range {};
    if (get (device, kAudioDevicePropertyBufferFrameSizeRange, globalScope, range) && range.mMaximum >= range.mMinimum)
        wanted = std::clamp (wanted, (int) range.mMinimum, (int) range.mMaximum);
    const UInt32 frames = (UInt32) std::max (1, wanted);
    set (device, kAudioDevicePropertyBufferFrameSize, globalScope, frames);
    UInt32 now = 0;
    get (device, kAudioDevicePropertyBufferFrameSize, globalScope, now);
    return now > 0 ? (int) now : wanted;
}

// Frames in one buffer list, from its first buffer that holds any.
int framesIn (const AudioBufferList* list)
{
    for (UInt32 b = 0; b < list->mNumberBuffers; ++b)
        if (const auto& buffer = list->mBuffers[b]; buffer.mNumberChannels > 0 && buffer.mData != nullptr)
            return (int) (buffer.mDataByteSize / (buffer.mNumberChannels * sizeof (float)));
    return 0;
}

// The sample of frame f at `place`, or 0 where the list has no such thing.
float sampleAt (const AudioBufferList* list, Place place, int f)
{
    if ((UInt32) place.buffer >= list->mNumberBuffers) return 0.0f;
    const auto& buffer = list->mBuffers[place.buffer];
    if (buffer.mData == nullptr || (UInt32) place.offset >= buffer.mNumberChannels) return 0.0f;
    if ((UInt32) f >= buffer.mDataByteSize / (buffer.mNumberChannels * sizeof (float))) return 0.0f;
    return static_cast<const float*> (buffer.mData)[(size_t) f * buffer.mNumberChannels + (size_t) place.offset];
}

void putAt (AudioBufferList* list, Place place, int f, float value)
{
    if ((UInt32) place.buffer >= list->mNumberBuffers) return;
    auto& buffer = list->mBuffers[place.buffer];
    if (buffer.mData == nullptr || (UInt32) place.offset >= buffer.mNumberChannels) return;
    if ((UInt32) f >= buffer.mDataByteSize / (buffer.mNumberChannels * sizeof (float))) return;
    static_cast<float*> (buffer.mData)[(size_t) f * buffer.mNumberChannels + (size_t) place.offset] = value;
}

void silence (AudioBufferList* list)
{
    for (UInt32 b = 0; b < list->mNumberBuffers; ++b)
        if (list->mBuffers[b].mData != nullptr)
            std::memset (list->mBuffers[b].mData, 0, list->mBuffers[b].mDataByteSize);
}

// Input frames on their way to the callback. One writer (the input proc) and one reader (the proc
// that runs the callback), which may be two threads; the counters are the only thing they share.
struct InputFifo
{
    std::vector<std::vector<float>> ring;
    std::uint64_t capacity = 1, target = 0, high = 0;
    std::atomic<std::uint64_t> written { 0 }, taken { 0 };
    bool primed = false;    // the reader's: a full block has been read

    void setSize (int numChannels, int block, int deviceBuffer)
    {
        target = (std::uint64_t) (block + deviceBuffer);
        high = 2 * target;
        capacity = high + (std::uint64_t) (block + deviceBuffer);
        ring.assign ((size_t) numChannels, std::vector<float> ((size_t) capacity, 0.0f));
        written = 0;
        taken = 0;
        primed = false;
    }

    std::uint64_t available() const { return written.load (std::memory_order_acquire) - taken.load (std::memory_order_relaxed); }

    // The writer. False when there was no room for all of it; the rest is dropped.
    template <typename Sample>
    bool write (int frames, Sample&& sample)
    {
        const auto w = written.load (std::memory_order_relaxed);
        const auto room = capacity - (w - taken.load (std::memory_order_acquire));
        const auto n = std::min<std::uint64_t> ((std::uint64_t) frames, room);
        for (size_t k = 0; k < ring.size(); ++k)
            for (std::uint64_t f = 0; f < n; ++f)
                ring[k][(size_t) ((w + f) % capacity)] = sample (k, (int) f);
        written.store (w + n, std::memory_order_release);
        return n == (std::uint64_t) frames;
    }

    // The reader: the next block into block.in. True when it had to skip input or repeat a block.
    bool read (Block& block)
    {
        auto t = taken.load (std::memory_order_relaxed);
        auto count = written.load (std::memory_order_acquire) - t;
        bool slipped = false;
        if (count > high)
        {
            t += count - target;
            count = target;
            slipped = true;
        }
        if (count < (std::uint64_t) block.frames)
        {
            taken.store (t, std::memory_order_release);
            return slipped || primed;    // too little: the last block's input stays where it is
        }
        primed = true;
        for (size_t k = 0; k < ring.size(); ++k)
            for (int f = 0; f < block.frames; ++f)
                block.in[k][(size_t) f] = ring[k][(size_t) ((t + (std::uint64_t) f) % capacity)];
        taken.store (t + (std::uint64_t) block.frames, std::memory_order_release);
        return slipped;
    }
};

// Rendered output waiting for the device, used only on the output proc's thread.
struct OutputQueue
{
    std::vector<std::vector<float>> ring;
    int capacity = 1, head = 0, count = 0;

    void setSize (int numChannels, int frames)
    {
        capacity = std::max (1, frames);
        ring.assign ((size_t) numChannels, std::vector<float> ((size_t) capacity, 0.0f));
        head = count = 0;
    }

    bool push (const Block& block)
    {
        if (count + block.frames > capacity) return false;
        for (size_t k = 0; k < ring.size(); ++k)
            for (int f = 0; f < block.frames; ++f)
                ring[k][(size_t) ((head + count + f) % capacity)] = block.out[k][(size_t) f];
        count += block.frames;
        return true;
    }

    float at (size_t k, int f) const { return ring[k][(size_t) ((head + f) % capacity)]; }

    void drop (int frames)
    {
        frames = std::min (frames, count);
        head = (head + frames) % capacity;
        count -= frames;
    }
};

class CoreAudioDevice;
OSStatus deviceListener (AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void*);

// What the system's listeners and the open devices share. The listeners get a plain pointer to it.
struct Shared
{
    std::mutex lock;                         // the open devices
    std::vector<CoreAudioDevice*> open;
    std::mutex systemLock;
    AudioSystem* system = nullptr;           // for onDevicesChanged; null once the system is gone

    void devicesChanged (bool listChanged);
    void deviceChanged (AudioObjectID object, AudioObjectPropertySelector what);
};

const AudioObjectPropertySelector watchedOnDevices[] = { kAudioDevicePropertyDeviceIsAlive,
                                                         kAudioDeviceProcessorOverload,
                                                         kAudioDevicePropertyNominalSampleRate };

class CoreAudioDevice final : public AudioDevice
{
public:
    struct Side
    {
        AudioObjectID object = kAudioObjectUnknown;
        std::vector<Place> places;     // of every device channel on this side
        int deviceBuffer = 0;          // the HAL's buffer frame size for this device
    };

    CoreAudioDevice (std::shared_ptr<Shared> s, AudioSetup setupOpened, StreamInfo i, Side input, Side output)
        : shared (std::move (s)), opened (std::move (setupOpened)), stream (std::move (i)),
          in (std::move (input)), out (std::move (output))
    {
        std::lock_guard g (shared->lock);
        shared->open.push_back (this);
    }

    ~CoreAudioDevice() override { close(); }

    // The IO procs and the listeners. Returns why not, or empty.
    std::string create()
    {
        std::vector<AudioObjectID> objects;
        if (in.object != kAudioObjectUnknown) objects.push_back (in.object);
        if (out.object != kAudioObjectUnknown && out.object != in.object) objects.push_back (out.object);
        for (auto object : objects)
        {
            AudioDeviceIOProcID proc = nullptr;
            if (const auto err = AudioDeviceCreateIOProcID (object, ioProc, this, &proc); err != noErr || proc == nullptr)
                return "Could not open " + (object == in.object ? opened.inputName : opened.outputName)
                       + " (" + describe (err) + ").";
            procs.emplace_back (object, proc);
            for (auto selector : watchedOnDevices)
            {
                const auto a = address (selector);
                AudioObjectAddPropertyListener (object, &a, deviceListener, shared.get());
            }
            watched.push_back (object);
        }
        return {};
    }

    const AudioSetup& setup() const override { return opened; }
    StreamInfo info() const override { return stream; }

    std::string start (AudioCallback& cb) override
    {
        std::lock_guard g (control);
        if (closed) return "The device is closed.";
        if (lost) return "The device is gone.";
        if (running)
        {
            halt();
            if (callback != nullptr) callback->stopped();
        }

        const int numIn = (int) stream.activeInputs.size(), numOut = (int) stream.activeOutputs.size();
        block.setSize (numIn, numOut, stream.bufferSize);
        fifo.setSize (numIn, stream.bufferSize, std::max (in.deviceBuffer, stream.bufferSize));
        // Room for a whole block on top of the largest request the HAL could make of it.
        queue.setSize (numOut, stream.bufferSize + 2 * std::max (out.deviceBuffer, stream.bufferSize) + 4096);

        cb.aboutToStart (stream);
        callback = &cb;
        xrunCount = 0;
        running = true;
        for (auto& [object, proc] : procs)
            if (const auto err = AudioDeviceStart (object, proc); err != noErr)
            {
                halt();
                cb.stopped();
                callback = nullptr;
                return "The device would not start (" + describe (err) + ").";
            }
        return {};
    }

    void stop() override
    {
        std::lock_guard g (control);
        if (running)
        {
            halt();
            if (callback != nullptr) callback->stopped();
        }
        callback = nullptr;
    }

    bool isRunning() const override { return running; }

    void close() override
    {
        stop();
        if (closed.exchange (true)) return;
        {
            std::lock_guard g (shared->lock);
            std::erase (shared->open, this);
        }
        for (auto object : watched)
            for (auto selector : watchedOnDevices)
            {
                const auto a = address (selector);
                AudioObjectRemovePropertyListener (object, &a, deviceListener, shared.get());
            }
        watched.clear();
        for (auto& [object, proc] : procs)
            AudioDeviceDestroyIOProcID (object, proc);
        procs.clear();
    }

    bool isLost() const override { return lost; }
    int xruns() const override { return xrunCount; }

    bool uses (AudioObjectID object) const { return object == in.object || object == out.object; }

    // Whether every device it uses is still among `present`.
    bool presentIn (const std::vector<AudioObjectID>& present) const
    {
        for (auto object : { in.object, out.object })
            if (object != kAudioObjectUnknown && std::find (present.begin(), present.end(), object) == present.end())
                return false;
        return true;
    }

    double rate() const { return stream.sampleRate; }
    void countXrun() { if (running) ++xrunCount; }

    // From a HAL listener, with the shared lock held. A running stream ends here: the HAL simply
    // stops calling a dead device's proc, so nothing else would end it.
    void markLost (const std::string& why)
    {
        if (lost.exchange (true)) return;
        {
            std::lock_guard g (control);
            if (running)
            {
                halt();
                if (callback != nullptr) callback->stopped();
                callback = nullptr;
            }
        }
        if (onLost) onLost (why);
    }

private:
    // Stops the procs and waits until none is inside the callback. With `control` held.
    void halt()
    {
        running = false;
        for (auto& [object, proc] : procs)
            AudioDeviceStop (object, proc);
        while (busy.load() > 0)
            std::this_thread::yield();
    }

    static OSStatus ioProc (AudioObjectID device, const AudioTimeStamp*, const AudioBufferList* input, const AudioTimeStamp*,
                            AudioBufferList* output, const AudioTimeStamp*, void* self)
    {
        static_cast<CoreAudioDevice*> (self)->io (device, input, output);
        return noErr;
    }

    // On the HAL's IO thread for `device`.
    void io (AudioObjectID device, const AudioBufferList* input, AudioBufferList* output)
    {
        const bool takesInput = device == in.object && input != nullptr;
        const bool givesOutput = device == out.object && output != nullptr;

        ++busy;
        if (! running || callback == nullptr)
        {
            --busy;
            if (givesOutput) silence (output);
            return;
        }

        if (takesInput)
        {
            const int frames = framesIn (input);
            const bool fitted = fifo.write (frames, [&] (size_t k, int f)
            {
                return sampleAt (input, in.places[(size_t) stream.activeInputs[k]], f);
            });
            if (! fitted) ++xrunCount;
            if (out.object == kAudioObjectUnknown)     // input only: the callback runs here
                while (fifo.available() >= (std::uint64_t) block.frames)
                {
                    fifo.read (block);
                    block.run (*callback);
                }
        }

        if (givesOutput)
        {
            silence (output);
            const int frames = framesIn (output);
            while (queue.count < frames)
            {
                if (in.object != kAudioObjectUnknown && fifo.read (block)) ++xrunCount;
                block.run (*callback);
                if (! queue.push (block))
                {
                    ++xrunCount;
                    break;
                }
            }
            const int ready = std::min (frames, queue.count);
            for (size_t k = 0; k < stream.activeOutputs.size(); ++k)
            {
                const auto place = out.places[(size_t) stream.activeOutputs[k]];
                for (int f = 0; f < ready; ++f)
                    putAt (output, place, f, queue.at (k, f));
            }
            queue.drop (ready);
        }
        --busy;
    }

    std::shared_ptr<Shared> shared;
    AudioSetup opened;
    StreamInfo stream;
    Side in, out;
    std::vector<std::pair<AudioObjectID, AudioDeviceIOProcID>> procs;
    std::vector<AudioObjectID> watched;

    std::mutex control;                      // start, stop and a loss, one at a time
    AudioCallback* callback = nullptr;
    Block block;
    InputFifo fifo;
    OutputQueue queue;
    std::atomic<bool> running { false }, lost { false }, closed { false };
    std::atomic<int> busy { 0 }, xrunCount { 0 };
};


void Shared::devicesChanged (bool listChanged)
{
    if (listChanged)
    {
        const auto present = getList<AudioObjectID> (kAudioObjectSystemObject, kAudioHardwarePropertyDevices, globalScope);
        std::lock_guard g (lock);
        for (auto* dev : open)
            if (! dev->presentIn (present))
                dev->markLost ("The device was removed or turned off.");
    }
    std::lock_guard s (systemLock);
    if (system != nullptr && system->onDevicesChanged) system->onDevicesChanged();
}

void Shared::deviceChanged (AudioObjectID object, AudioObjectPropertySelector what)
{
    std::lock_guard g (lock);
    for (auto* dev : open)
    {
        if (! dev->uses (object)) continue;
        if (what == kAudioDeviceProcessorOverload)
            dev->countXrun();
        else if (what == kAudioDevicePropertyDeviceIsAlive)
        {
            UInt32 alive = 1;
            if (get (object, kAudioDevicePropertyDeviceIsAlive, globalScope, alive) && alive == 0)
                dev->markLost ("The device was removed or turned off.");
        }
        else if (what == kAudioDevicePropertyNominalSampleRate)
        {
            // Another program (or Audio MIDI Setup) changed the rate: the stream is not what it said.
            Float64 rate = 0;
            if (get (object, kAudioDevicePropertyNominalSampleRate, globalScope, rate) && rate > 0 && rate != dev->rate())
                dev->markLost ("The device's sample rate was changed to " + std::to_string ((int) rate) + " Hz elsewhere.");
        }
    }
}

OSStatus deviceListener (AudioObjectID object, UInt32 count, const AudioObjectPropertyAddress* addresses, void* data)
{
    for (UInt32 i = 0; i < count; ++i)
        static_cast<Shared*> (data)->deviceChanged (object, addresses[i].mSelector);
    return noErr;
}

const AudioObjectPropertySelector watchedOnSystem[] = { kAudioHardwarePropertyDevices,
                                                        kAudioHardwarePropertyDefaultInputDevice,
                                                        kAudioHardwarePropertyDefaultOutputDevice };

OSStatus systemListener (AudioObjectID, UInt32 count, const AudioObjectPropertyAddress* addresses, void* data)
{
    bool listChanged = false;
    for (UInt32 i = 0; i < count; ++i)
        listChanged = listChanged || addresses[i].mSelector == kAudioHardwarePropertyDevices;
    static_cast<Shared*> (data)->devicesChanged (listChanged);
    return noErr;
}

class CoreAudioSystem final : public AudioSystem
{
public:
    CoreAudioSystem() : shared (std::make_shared<Shared>())
    {
        // Property notifications on a thread of the HAL's own rather than the main run loop, which
        // a program of ours may be blocking (a modal dialog) or not running at all (a test).
        CFRunLoopRef none = nullptr;
        set (kAudioObjectSystemObject, kAudioHardwarePropertyRunLoop, globalScope, none);

        shared->system = this;
        for (auto selector : watchedOnSystem)
        {
            const auto a = address (selector);
            AudioObjectAddPropertyListener (kAudioObjectSystemObject, &a, systemListener, shared.get());
        }
    }

    ~CoreAudioSystem() override
    {
        for (auto selector : watchedOnSystem)
        {
            const auto a = address (selector);
            AudioObjectRemovePropertyListener (kAudioObjectSystemObject, &a, systemListener, shared.get());
        }
        std::lock_guard g (shared->systemLock);
        shared->system = nullptr;
    }

    std::string name() const override { return "CoreAudio"; }

    std::vector<DeviceInfo> devices() override
    {
        std::vector<DeviceInfo> list;
        for (auto& d : listDevices())
            list.push_back (std::move (d.info));
        return list;
    }

    std::unique_ptr<AudioDevice> open (const AudioSetup& asked, std::string& error) override
    {
        const auto listed = listDevices();
        std::vector<DeviceInfo> infos;
        for (const auto& d : listed)
            infos.push_back (d.info);

        auto lookUp = [&] (const std::string& id, const std::string& nm, bool input) -> const Listed*
        {
            if (id.empty() && nm.empty()) return nullptr;
            const auto* info = findDevice (infos, id, nm, input);
            if (info == nullptr || (input ? info->inputChannels : info->outputChannels) == 0) return nullptr;
            return &listed[(size_t) (info - infos.data())];
        };
        const auto* inDev = lookUp (asked.inputDevice, asked.inputName, true);
        const auto* outDev = lookUp (asked.outputDevice, asked.outputName, false);
        if (! asked.inputDevice.empty() && inDev == nullptr) { error = "The input " + (asked.inputName.empty() ? asked.inputDevice : asked.inputName) + " is not there."; return nullptr; }
        if (! asked.outputDevice.empty() && outDev == nullptr) { error = "The output " + (asked.outputName.empty() ? asked.outputDevice : asked.outputName) + " is not there."; return nullptr; }
        if (inDev == nullptr && outDev == nullptr) { error = "No input or output was chosen."; return nullptr; }

        const auto& main = outDev != nullptr ? *outDev : *inDev;
        const auto* other = outDev != nullptr && inDev != nullptr && inDev->object != outDev->object ? inDev : nullptr;

        if (outDev != nullptr && ! takesFloats (outDev->object, outputScope)) { error = outDev->info.name + " does not take float samples."; return nullptr; }
        if (inDev != nullptr && ! takesFloats (inDev->object, inputScope)) { error = inDev->info.name + " does not give float samples."; return nullptr; }

        // The rate: asked for, or the device's own, as near as the device offers it.
        const double wanted = nearestRate (main.info.sampleRates, asked.sampleRate > 0 ? asked.sampleRate : main.info.defaultSampleRate);
        const double rate = setRate (main.object, wanted);
        if (other != nullptr && setRate (other->object, rate) != rate)
        {
            error = "The input and output do not agree on a sample rate.";
            return nullptr;
        }
        if (rate <= 0) { error = main.info.name + " did not say its sample rate."; return nullptr; }

        // The buffer size: the main device's is the block size; the other one's only needs to be near.
        const int block = setBufferSize (main.object, asked.bufferSize > 0 ? asked.bufferSize : main.info.defaultBufferSize);
        const int otherBlock = other != nullptr ? setBufferSize (other->object, block) : block;

        CoreAudioDevice::Side inSide, outSide;
        if (inDev != nullptr)
        {
            inSide.object = inDev->object;
            inSide.places = channelPlaces (inDev->object, inputScope);
            inSide.deviceBuffer = inDev == other ? otherBlock : block;
        }
        if (outDev != nullptr)
        {
            outSide.object = outDev->object;
            outSide.places = channelPlaces (outDev->object, outputScope);
            outSide.deviceBuffer = block;
        }

        AudioSetup s = asked;
        s.system = name();
        if (inDev != nullptr) { s.inputDevice = inDev->info.id; s.inputName = inDev->info.name; }
        if (outDev != nullptr) { s.outputDevice = outDev->info.id; s.outputName = outDev->info.name; }
        s.sampleRate = rate;
        s.bufferSize = block;

        StreamInfo info;
        info.sampleRate = rate;
        info.bufferSize = block;
        if (inDev != nullptr)
        {
            info.activeInputs = activeChannels (asked.inputChannels, (int) inSide.places.size());
            // Two devices: a block waits in the FIFO as well.
            info.inputLatency = latencyOf (inDev->object, inputScope) + inSide.deviceBuffer + (other != nullptr ? block : 0);
        }
        if (outDev != nullptr)
        {
            info.activeOutputs = activeChannels (asked.outputChannels, (int) outSide.places.size());
            info.outputLatency = latencyOf (outDev->object, outputScope) + block;
        }

        auto device = std::make_unique<CoreAudioDevice> (shared, std::move (s), std::move (info), std::move (inSide), std::move (outSide));
        if (error = device->create(); ! error.empty())
            return nullptr;
        return device;
    }

private:
    std::shared_ptr<Shared> shared;
};

} // namespace

std::unique_ptr<AudioSystem> makeCoreAudioSystem() { return std::make_unique<CoreAudioSystem>(); }

} // namespace ca::detail
