// WasapiAudioSystem.cpp — WASAPI on Windows: the MMDevice API lists endpoints and tells us when they
// change (IMMNotificationClient), IAudioClient streams them, event-driven, shared or exclusive.
//
// Every endpoint is one device: a render endpoint has outputs, a capture endpoint inputs. Opening an
// input and an output makes two streams on one audio thread, which waits on both events.
//
// The callback runs in blocks of the size the setup asked for (exclusive mode: the endpoint's period,
// which may be rounded). In shared mode the engine wakes us once per its own period (10 ms, usually),
// whatever the block size; each wake writes as many whole blocks as the render buffer has room for.
//
// Input goes through a FIFO on the audio thread (InputFifo below), because the capture packets come
// in the engine's periods, not ours, and because an input and an output endpoint each have a clock
// of their own unless they are one interface. The FIFO is what absorbs the difference.

#include "Common.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <mmreg.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>

namespace ca::detail
{

namespace
{

// The GUIDs and the property key we use, written out so that no extra library has to define them.
const GUID floatSubtype = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
const GUID pcmSubtype   = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
const PROPERTYKEY friendlyNameKey = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };

const double commonRates[] = { 44100, 48000, 88200, 96000, 176400, 192000 };

template <class T>
struct Com
{
    T* p = nullptr;
    Com() = default;
    ~Com() { reset(); }
    Com (const Com&) = delete;
    Com& operator= (const Com&) = delete;
    Com (Com&& o) noexcept : p (o.p) { o.p = nullptr; }
    Com& operator= (Com&& o) noexcept { if (this != &o) { reset(); p = o.p; o.p = nullptr; } return *this; }
    void reset() { if (p != nullptr) { p->Release(); p = nullptr; } }
    T** put() { reset(); return &p; }
    void** putVoid() { return reinterpret_cast<void**> (put()); }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

std::string narrow (const wchar_t* w)
{
    if (w == nullptr) return {};
    const int n = WideCharToMultiByte (CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s ((size_t) std::max (0, n - 1), '\0');
    if (n > 1) WideCharToMultiByte (CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring widen (const std::string& s)
{
    const int n = MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w ((size_t) std::max (0, n - 1), L'\0');
    if (n > 1) MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

std::string describe (HRESULT hr)
{
    switch (hr)
    {
        case AUDCLNT_E_DEVICE_IN_USE: return "another program has the device in exclusive mode";
        case AUDCLNT_E_UNSUPPORTED_FORMAT: return "the device does not take this sample rate or format";
        case AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED: return "exclusive mode is turned off for this device in Windows";
        case AUDCLNT_E_DEVICE_INVALIDATED: return "the device is gone";
        case AUDCLNT_E_INVALID_DEVICE_PERIOD: return "the device does not take this buffer size";
        default: break;
    }
    char text[32];
    snprintf (text, sizeof (text), "error 0x%08lx", (unsigned long) hr);
    return text;
}

REFERENCE_TIME toHns (double frames, double rate) { return (REFERENCE_TIME) (10000000.0 * frames / rate + 0.5); }
int toFrames (REFERENCE_TIME hns, double rate) { return (int) ((double) hns * rate / 10000000.0 + 0.5); }

enum class Kind { float32, int32, int24in32, int24, int16 };

WAVEFORMATEXTENSIBLE makeFormat (Kind kind, int channels, double rate, DWORD mask)
{
    WAVEFORMATEXTENSIBLE f {};
    const int container = kind == Kind::int16 ? 16 : kind == Kind::int24 ? 24 : 32;
    const int valid = kind == Kind::int24in32 || kind == Kind::int24 ? 24 : container;
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = (WORD) channels;
    f.Format.nSamplesPerSec = (DWORD) rate;
    f.Format.wBitsPerSample = (WORD) container;
    f.Format.nBlockAlign = (WORD) (channels * container / 8);
    f.Format.nAvgBytesPerSec = f.Format.nSamplesPerSec * f.Format.nBlockAlign;
    f.Format.cbSize = sizeof (WAVEFORMATEXTENSIBLE) - sizeof (WAVEFORMATEX);
    f.Samples.wValidBitsPerSample = (WORD) valid;
    f.dwChannelMask = mask;
    f.SubFormat = kind == Kind::float32 ? floatSubtype : pcmSubtype;
    return f;
}

float readSample (const BYTE* p, Kind kind)
{
    switch (kind)
    {
        case Kind::float32: { float v; std::memcpy (&v, p, 4); return v; }
        case Kind::int32:
        case Kind::int24in32: { INT32 v; std::memcpy (&v, p, 4); return (float) v / 2147483648.0f; }
        case Kind::int24:
        {
            INT32 v = (INT32) ((UINT32) p[0] << 8 | (UINT32) p[1] << 16 | (UINT32) p[2] << 24);
            return (float) (v >> 8) / 8388608.0f;
        }
        case Kind::int16: { INT16 v; std::memcpy (&v, p, 2); return (float) v / 32768.0f; }
    }
    return 0;
}

void writeSample (BYTE* p, Kind kind, float v)
{
    v = std::clamp (v, -1.0f, 1.0f);
    switch (kind)
    {
        case Kind::float32: std::memcpy (p, &v, 4); break;
        case Kind::int32:
        case Kind::int24in32: { auto i = (INT32) std::lrint ((double) v * 2147483647.0); std::memcpy (p, &i, 4); break; }
        case Kind::int24:
        {
            auto i = (INT32) std::lrint ((double) v * 8388607.0);
            p[0] = (BYTE) (i & 0xff); p[1] = (BYTE) ((i >> 8) & 0xff); p[2] = (BYTE) ((i >> 16) & 0xff);
            break;
        }
        case Kind::int16: { auto i = (INT16) std::lrint ((double) v * 32767.0); std::memcpy (p, &i, 2); break; }
    }
}

// Keeps the multithreaded apartment alive while held, so COM calls work on any thread of ours.
struct MtaUsage
{
    CO_MTA_USAGE_COOKIE cookie {};
    bool held = false;
    MtaUsage() { held = SUCCEEDED (CoIncrementMTAUsage (&cookie)); }
    ~MtaUsage() { if (held) CoDecrementMTAUsage (cookie); }
};

struct EndpointFacts
{
    std::string id, name;
    int channels = 0;
    double mixRate = 0;
    REFERENCE_TIME defaultPeriod = 0, minPeriod = 0;
    DWORD mask = 0;
};

bool readFacts (IMMDevice* device, EndpointFacts& f)
{
    LPWSTR id = nullptr;
    if (FAILED (device->GetId (&id))) return false;
    f.id = narrow (id);
    CoTaskMemFree (id);

    Com<IPropertyStore> props;
    if (SUCCEEDED (device->OpenPropertyStore (STGM_READ, props.put())))
    {
        PROPVARIANT v;
        PropVariantInit (&v);
        if (SUCCEEDED (props->GetValue (friendlyNameKey, &v)) && v.vt == VT_LPWSTR)
            f.name = narrow (v.pwszVal);
        PropVariantClear (&v);
    }
    if (f.name.empty()) f.name = f.id;

    Com<IAudioClient> client;
    if (FAILED (device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, client.putVoid())))
        return false;
    WAVEFORMATEX* mix = nullptr;
    if (FAILED (client->GetMixFormat (&mix)) || mix == nullptr) return false;
    f.channels = mix->nChannels;
    f.mixRate = mix->nSamplesPerSec;
    if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
        f.mask = reinterpret_cast<WAVEFORMATEXTENSIBLE*> (mix)->dwChannelMask;
    CoTaskMemFree (mix);
    client->GetDevicePeriod (&f.defaultPeriod, &f.minPeriod);
    return true;
}

// One open stream on one endpoint.
struct Endpoint
{
    Com<IMMDevice> device;
    Com<IAudioClient> client;
    Com<IAudioRenderClient> render;
    Com<IAudioCaptureClient> capture;
    HANDLE event = nullptr;
    Kind kind = Kind::float32;
    int channels = 0;
    int bytes = 4;
    UINT32 bufferFrames = 0;
    int latency = 0;
    bool exclusive = false;
    std::string id;

    ~Endpoint()
    {
        render.reset();
        capture.reset();
        client.reset();
        if (event != nullptr) CloseHandle (event);
    }

    std::string open (IMMDeviceEnumerator* enumerator, const EndpointFacts& facts, bool isRender,
                      bool wantExclusive, double rate, int block)
    {
        id = facts.id;
        exclusive = wantExclusive;
        channels = facts.channels;
        HRESULT hr = enumerator->GetDevice (widen (id).c_str(), device.put());
        if (FAILED (hr)) return "Could not find " + facts.name + ": " + describe (hr);
        if (FAILED (hr = device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, client.putVoid())))
            return "Could not open " + facts.name + ": " + describe (hr);

        WAVEFORMATEXTENSIBLE format {};
        if (! exclusive)
        {
            // Shared mode takes float at the mix format's channels; any other rate is resampled by
            // the engine (AUTOCONVERTPCM).
            format = makeFormat (Kind::float32, channels, rate, facts.mask);
            kind = Kind::float32;
            DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
            if ((DWORD) rate != (DWORD) facts.mixRate)
                flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            // Room for two blocks beyond the engine's own two periods.
            const REFERENCE_TIME duration = toHns (2.0 * block, rate) + 2 * facts.defaultPeriod;
            hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED, flags, duration, 0,
                                     reinterpret_cast<WAVEFORMATEX*> (&format), nullptr);
        }
        else
        {
            bool found = false;
            for (auto k : { Kind::float32, Kind::int32, Kind::int24in32, Kind::int24, Kind::int16 })
            {
                format = makeFormat (k, channels, rate, facts.mask);
                if (client->IsFormatSupported (AUDCLNT_SHAREMODE_EXCLUSIVE, reinterpret_cast<WAVEFORMATEX*> (&format), nullptr) == S_OK)
                {
                    kind = k;
                    found = true;
                    break;
                }
            }
            if (! found) return facts.name + " takes none of our formats at " + std::to_string ((int) rate) + " Hz in exclusive mode.";

            REFERENCE_TIME period = std::max (facts.minPeriod, toHns (block, rate));
            hr = client->Initialize (AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period, period,
                                     reinterpret_cast<WAVEFORMATEX*> (&format), nullptr);
            if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED)
            {
                // The device rounds periods to its own step; ask for the size it offered instead,
                // on a fresh client, as Initialize may be called only once.
                UINT32 aligned = 0;
                client->GetBufferSize (&aligned);
                period = toHns (aligned, rate);
                if (FAILED (hr = device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, client.putVoid())))
                    return "Could not reopen " + facts.name + ": " + describe (hr);
                hr = client->Initialize (AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period, period,
                                         reinterpret_cast<WAVEFORMATEX*> (&format), nullptr);
            }
        }
        if (FAILED (hr)) return "Could not start " + facts.name + ": " + describe (hr);

        bytes = format.Format.wBitsPerSample / 8;
        event = CreateEventW (nullptr, FALSE, FALSE, nullptr);
        if (event == nullptr || FAILED (hr = client->SetEventHandle (event)))
            return "Could not set up " + facts.name + "'s event: " + describe (hr);
        client->GetBufferSize (&bufferFrames);

        REFERENCE_TIME streamLatency = 0;
        client->GetStreamLatency (&streamLatency);
        latency = toFrames (streamLatency, rate);

        hr = isRender ? client->GetService (__uuidof (IAudioRenderClient), render.putVoid())
                      : client->GetService (__uuidof (IAudioCaptureClient), capture.putVoid());
        if (FAILED (hr)) return "Could not reach " + facts.name + "'s buffer: " + describe (hr);
        return {};
    }
};

// The input side's FIFO, used only on the audio thread. Capture packets go in as they come; each
// block takes `frames` out.
//
// When the input and output run on different clocks, one runs a little fast: tens of parts per
// million, a frame every second or so at 48 kHz. If the input is faster the FIFO fills; once it
// holds more than `high` frames we drop the oldest down to `target`, losing that much input. If the
// input is slower the FIFO runs dry; the block is then played from what came last (the previous
// block's input is repeated). Each counts as an xrun. Either way it is a click every few minutes
// at worst, the price of not resampling.
struct InputFifo
{
    std::vector<std::vector<float>> ring;
    int capacity = 0, readPos = 0, count = 0;
    int target = 0, high = 0;
    bool primed = false;

    void setSize (int numChannels, int block, int captureBuffer)
    {
        target = block + captureBuffer;
        high = 2 * block + 2 * captureBuffer;
        capacity = high + captureBuffer + block;
        ring.assign ((size_t) numChannels, std::vector<float> ((size_t) capacity, 0.0f));
        readPos = count = 0;
        primed = false;
    }

    // Frames of one packet: channel k of the callback is device channel active[k].
    void write (const BYTE* data, int frames, bool silent, const Endpoint& ep, const std::vector<int>& active)
    {
        for (int f = 0; f < frames; ++f)
        {
            if (count == capacity) { readPos = (readPos + 1) % capacity; --count; }
            const int at = (readPos + count) % capacity;
            for (size_t k = 0; k < ring.size(); ++k)
                ring[k][(size_t) at] = silent ? 0.0f
                    : readSample (data + ((size_t) f * (size_t) ep.channels + (size_t) active[k]) * (size_t) ep.bytes, ep.kind);
            ++count;
        }
    }

    // Fills `in` with the next block; returns true when it had to drop or repeat.
    bool read (Block& block)
    {
        bool slipped = false;
        if (count > high)
        {
            const int drop = count - target;
            readPos = (readPos + drop) % capacity;
            count -= drop;
            slipped = true;
        }
        if (count < block.frames)
            return primed;     // too little: keep last block's input in place
        primed = true;
        for (size_t k = 0; k < ring.size(); ++k)
            for (int f = 0; f < block.frames; ++f)
                block.in[k][(size_t) f] = ring[k][(size_t) ((readPos + f) % capacity)];
        readPos = (readPos + block.frames) % capacity;
        count -= block.frames;
        return slipped;
    }
};

class WasapiDevice;

struct Registry
{
    std::mutex lock;
    std::vector<WasapiDevice*> open;
};

class WasapiDevice final : public AudioDevice
{
public:
    WasapiDevice (std::shared_ptr<Registry> r, AudioSetup s, StreamInfo i,
                  std::unique_ptr<Endpoint> capture, std::unique_ptr<Endpoint> render)
        : registry (std::move (r)), opened (std::move (s)), stream (std::move (i)),
          in (std::move (capture)), out (std::move (render))
    {
        stopEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
        std::lock_guard g (registry->lock);
        registry->open.push_back (this);
    }

    ~WasapiDevice() override
    {
        close();
        if (stopEvent != nullptr) CloseHandle (stopEvent);
    }

    const AudioSetup& setup() const override { return opened; }
    StreamInfo info() const override { return stream; }

    std::string start (AudioCallback& cb) override
    {
        if (closed) return "The device is closed.";
        if (lost) return "The device is gone.";
        stop();
        ResetEvent (stopEvent);
        cb.aboutToStart (stream);
        callback = &cb;
        xrunCount = 0;
        running = true;
        worker = std::thread ([this] { run(); });
        return {};
    }

    void stop() override
    {
        running = false;
        SetEvent (stopEvent);
        if (worker.joinable() && worker.get_id() != std::this_thread::get_id())
        {
            worker.join();
            if (callback != nullptr && ! endedByItself)
                callback->stopped();
            callback = nullptr;
            endedByItself = false;
        }
    }

    bool isRunning() const override { return running; }

    void close() override
    {
        stop();
        if (closed.exchange (true)) return;
        {
            std::lock_guard g (registry->lock);
            std::erase (registry->open, this);
        }
        in.reset();
        out.reset();
    }

    bool isLost() const override { return lost; }
    int xruns() const override { return xrunCount; }

    bool uses (const std::string& id) const { return opened.inputDevice == id || opened.outputDevice == id; }

    // From the notification thread, with the registry locked.
    void markLost (const std::string& why)
    {
        if (lost.exchange (true)) return;
        if (running) SetEvent (stopEvent);
        else if (onLost) onLost (why);
    }

private:
    void writeBlock (Block& block, BYTE* data)
    {
        std::memset (data, 0, (size_t) block.frames * (size_t) out->channels * (size_t) out->bytes);
        for (size_t k = 0; k < block.out.size(); ++k)
            for (int f = 0; f < block.frames; ++f)
                writeSample (data + ((size_t) f * (size_t) out->channels + (size_t) stream.activeOutputs[k]) * (size_t) out->bytes,
                             out->kind, block.out[k][(size_t) f]);
    }

    // `renderDue`: the wake was the render endpoint's event (or there is no capture to tell it from).
    HRESULT pump (Block& block, InputFifo& fifo, bool renderDue)
    {
        HRESULT hr = S_OK;
        if (in)
        {
            UINT32 packet = 0;
            while (SUCCEEDED (hr = in->capture->GetNextPacketSize (&packet)) && packet > 0)
            {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED (hr = in->capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr))) return hr;
                fifo.write (data, (int) frames, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0, *in, stream.activeInputs);
                if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) ++xrunCount;
                in->capture->ReleaseBuffer (frames);
            }
            if (FAILED (hr)) return hr;
        }

        if (out)
        {
            // Exclusive event mode takes one whole buffer on each render event and refuses a
            // second before the next: a wake that was only the capture's reads, and no more.
            if (out->exclusive && ! renderDue) return S_OK;
            UINT32 space = out->bufferFrames;
            if (! out->exclusive)
            {
                // Exclusive event mode fills the whole buffer on every wake; shared mode fills what
                // the engine has played since.
                UINT32 padding = 0;
                if (FAILED (hr = out->client->GetCurrentPadding (&padding))) return hr;
                space -= padding;
            }
            while (space >= (UINT32) block.frames && running)
            {
                if (in && fifo.read (block)) ++xrunCount;
                block.run (*callback);
                BYTE* data = nullptr;
                if (FAILED (hr = out->render->GetBuffer ((UINT32) block.frames, &data))) return hr;
                writeBlock (block, data);
                if (FAILED (hr = out->render->ReleaseBuffer ((UINT32) block.frames, 0))) return hr;
                space -= (UINT32) block.frames;
            }
        }
        else
        {
            while (fifo.count >= block.frames && running)
            {
                fifo.read (block);
                block.run (*callback);
            }
        }
        return S_OK;
    }

    void run()
    {
        const HRESULT comInit = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        DWORD taskIndex = 0;
        HANDLE task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &taskIndex);
        if (task != nullptr) AvSetMmThreadPriority (task, AVRT_PRIORITY_HIGH);

        Block block;
        block.setSize ((int) stream.activeInputs.size(), (int) stream.activeOutputs.size(), stream.bufferSize);
        InputFifo fifo;
        if (in) fifo.setSize ((int) stream.activeInputs.size(), stream.bufferSize, (int) in->bufferFrames);

        HRESULT hr = S_OK;
        if (out)
        {
            // Start on a buffer of silence, so the first wake does not find it empty.
            BYTE* data = nullptr;
            const UINT32 prime = out->exclusive ? out->bufferFrames : out->bufferFrames - (UINT32) stream.bufferSize;
            if (prime > 0 && SUCCEEDED (hr = out->render->GetBuffer (prime, &data)))
                hr = out->render->ReleaseBuffer (prime, AUDCLNT_BUFFERFLAGS_SILENT);
        }
        if (SUCCEEDED (hr) && in) hr = in->client->Start();
        if (SUCCEEDED (hr) && out) hr = out->client->Start();

        HANDLE waits[3] = { stopEvent, nullptr, nullptr };
        DWORD numWaits = 1;
        if (out) waits[numWaits++] = out->event;
        if (in) waits[numWaits++] = in->event;

        while (SUCCEEDED (hr) && running && ! lost)
        {
            const DWORD r = WaitForMultipleObjects (numWaits, waits, FALSE, 2000);
            if (r == WAIT_OBJECT_0) break;
            if (r == WAIT_TIMEOUT) { hr = AUDCLNT_E_DEVICE_INVALIDATED; break; }   // two seconds without a wake: gone
            // With both events signalled the wait names the first, the render's; the capture's
            // stays signalled and is the next wake.
            hr = pump (block, fifo, ! (out && in) || r == WAIT_OBJECT_0 + 1);
        }

        // Stop keeps what is still in the buffers. Reset empties them, so that a start after this
        // stop finds the whole render buffer free to prime again, and no old input waiting.
        if (in) { in->client->Stop(); in->client->Reset(); }
        if (out) { out->client->Stop(); out->client->Reset(); }
        if (task != nullptr) AvRevertMmThreadCharacteristics (task);

        if ((FAILED (hr) || lost) && running)
        {
            // markLost leaves telling onLost to this thread while the stream runs.
            endedByItself = true;
            running = false;
            lost = true;
            callback->stopped();
            if (onLost)
                onLost (FAILED (hr) ? "The device stopped: " + describe (hr) : std::string ("The device was removed or turned off."));
        }
        if (SUCCEEDED (comInit)) CoUninitialize();
    }

    std::shared_ptr<Registry> registry;
    AudioSetup opened;
    StreamInfo stream;
    std::unique_ptr<Endpoint> in, out;
    HANDLE stopEvent = nullptr;
    AudioCallback* callback = nullptr;
    std::thread worker;
    std::atomic<bool> running { false }, lost { false }, closed { false }, endedByItself { false };
    std::atomic<int> xrunCount { 0 };
    MtaUsage mta;
};

class WasapiSystem;

// Windows calls these on a thread of its own; they must return quickly and must not call back into
// the MMDevice API, so they only pass the news on.
class Notifier final : public IMMNotificationClient
{
public:
    explicit Notifier (WasapiSystem& s) : system (s) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }   // owned by the system, not by COM
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID iid, void** out) override
    {
        if (iid == __uuidof (IUnknown) || iid == __uuidof (IMMNotificationClient))
        {
            *out = static_cast<IMMNotificationClient*> (this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged (LPCWSTR id, DWORD state) override;
    HRESULT STDMETHODCALLTYPE OnDeviceAdded (LPCWSTR id) override;
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved (LPCWSTR id) override;
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged (EDataFlow, ERole, LPCWSTR) override;
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged (LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    WasapiSystem& system;
    std::atomic<ULONG> refs { 1 };
};

class WasapiSystem final : public AudioSystem
{
public:
    WasapiSystem() : registry (std::make_shared<Registry>()), notifier (*this)
    {
        const HRESULT hr = CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                             __uuidof (IMMDeviceEnumerator), enumerator.putVoid());
        if (FAILED (hr))
            problem = "Windows audio could not be reached: " + describe (hr);
        else
            registered = SUCCEEDED (enumerator->RegisterEndpointNotificationCallback (&notifier));
    }

    ~WasapiSystem() override
    {
        if (registered) enumerator->UnregisterEndpointNotificationCallback (&notifier);
    }

    std::string name() const override { return "WASAPI"; }
    std::string unavailable() const override { return problem; }

    std::vector<DeviceInfo> devices() override
    {
        std::vector<DeviceInfo> list;
        if (! enumerator) return list;
        const auto defaultOut = defaultId (eRender), defaultIn = defaultId (eCapture);

        for (auto flow : { eRender, eCapture })
        {
            Com<IMMDeviceCollection> all;
            if (FAILED (enumerator->EnumAudioEndpoints (flow, DEVICE_STATE_ACTIVE, all.put()))) continue;
            UINT count = 0;
            all->GetCount (&count);
            for (UINT i = 0; i < count; ++i)
            {
                Com<IMMDevice> device;
                EndpointFacts facts;
                if (FAILED (all->Item (i, device.put())) || ! readFacts (device.p, facts)) continue;
                DeviceInfo d;
                d.id = facts.id;
                d.name = facts.name;
                (flow == eRender ? d.outputChannels : d.inputChannels) = facts.channels;
                // Shared mode resamples to any of these; exclusive mode takes those the device
                // does, which only opening says.
                d.sampleRates.assign (std::begin (commonRates), std::end (commonRates));
                if (std::find (d.sampleRates.begin(), d.sampleRates.end(), facts.mixRate) == d.sampleRates.end())
                    d.sampleRates.insert (d.sampleRates.begin(), facts.mixRate);
                d.defaultSampleRate = facts.mixRate;
                const int minFrames = std::max (16, toFrames (facts.minPeriod, facts.mixRate));
                for (int s = 32; s <= 4096; s *= 2)
                    if (s >= minFrames) d.bufferSizes.push_back (s);
                d.defaultBufferSize = std::max (minFrames, toFrames (facts.defaultPeriod, facts.mixRate));
                d.isDefaultOutput = flow == eRender && d.id == defaultOut;
                d.isDefaultInput = flow == eCapture && d.id == defaultIn;
                list.push_back (std::move (d));
            }
        }
        return list;
    }

    std::unique_ptr<AudioDevice> open (const AudioSetup& asked, std::string& error) override
    {
        if (! enumerator) { error = problem; return nullptr; }
        const auto list = devices();
        const DeviceInfo* inDev = asked.inputDevice.empty() && asked.inputName.empty()
                                      ? nullptr : findDevice (list, asked.inputDevice, asked.inputName, true);
        const DeviceInfo* outDev = asked.outputDevice.empty() && asked.outputName.empty()
                                       ? nullptr : findDevice (list, asked.outputDevice, asked.outputName, false);
        if (! asked.inputDevice.empty() && inDev == nullptr) { error = "The input " + asked.inputName + " is not there."; return nullptr; }
        if (! asked.outputDevice.empty() && outDev == nullptr) { error = "The output " + asked.outputName + " is not there."; return nullptr; }
        if (inDev == nullptr && outDev == nullptr) { error = "No input or output was chosen."; return nullptr; }

        const auto& main = outDev != nullptr ? *outDev : *inDev;
        const double rate = asked.sampleRate > 0 ? asked.sampleRate : main.defaultSampleRate;
        int block = asked.bufferSize > 0 ? asked.bufferSize : main.defaultBufferSize;

        auto factsOf = [&] (const DeviceInfo& d, EndpointFacts& f) -> bool
        {
            Com<IMMDevice> device;
            return SUCCEEDED (enumerator->GetDevice (widen (d.id).c_str(), device.put())) && readFacts (device.p, f);
        };

        std::unique_ptr<Endpoint> render, capture;
        if (outDev != nullptr)
        {
            EndpointFacts f;
            if (! factsOf (*outDev, f)) { error = outDev->name + " could not be read."; return nullptr; }
            render = std::make_unique<Endpoint>();
            if (error = render->open (enumerator.p, f, true, asked.exclusive, rate, block); ! error.empty()) return nullptr;
            if (render->exclusive) block = (int) render->bufferFrames;   // the period it settled on
        }
        if (inDev != nullptr)
        {
            EndpointFacts f;
            if (! factsOf (*inDev, f)) { error = inDev->name + " could not be read."; return nullptr; }
            capture = std::make_unique<Endpoint>();
            if (error = capture->open (enumerator.p, f, false, asked.exclusive, rate, block); ! error.empty()) return nullptr;
            if (! render && capture->exclusive) block = (int) capture->bufferFrames;
        }

        AudioSetup s = asked;
        s.system = name();
        if (inDev != nullptr) { s.inputDevice = inDev->id; s.inputName = inDev->name; }
        if (outDev != nullptr) { s.outputDevice = outDev->id; s.outputName = outDev->name; }
        s.sampleRate = rate;
        s.bufferSize = block;

        StreamInfo info;
        info.sampleRate = rate;
        info.bufferSize = block;
        if (capture)
        {
            info.activeInputs = activeChannels (asked.inputChannels, capture->channels);
            // A block waits in the FIFO before the callback sees it, after the engine's own latency.
            info.inputLatency = capture->latency + block;
        }
        if (render)
        {
            info.activeOutputs = activeChannels (asked.outputChannels, render->channels);
            info.outputLatency = render->latency + (int) render->bufferFrames;
        }
        return std::make_unique<WasapiDevice> (registry, std::move (s), std::move (info), std::move (capture), std::move (render));
    }

    // From the notifier.
    void changed (const std::string& id, bool gone)
    {
        if (gone)
        {
            std::lock_guard g (registry->lock);
            for (auto* dev : registry->open)
                if (dev->uses (id))
                    dev->markLost ("The device was removed or turned off.");
        }
        if (onDevicesChanged) onDevicesChanged();
    }

private:
    std::string defaultId (EDataFlow flow) const
    {
        Com<IMMDevice> device;
        if (FAILED (enumerator->GetDefaultAudioEndpoint (flow, eConsole, device.put()))) return {};
        LPWSTR id = nullptr;
        if (FAILED (device->GetId (&id))) return {};
        auto s = narrow (id);
        CoTaskMemFree (id);
        return s;
    }

    MtaUsage mta;
    std::shared_ptr<Registry> registry;
    Com<IMMDeviceEnumerator> enumerator;
    Notifier notifier;
    bool registered = false;
    std::string problem;
};

HRESULT Notifier::OnDeviceStateChanged (LPCWSTR id, DWORD state)
{
    system.changed (narrow (id), state != DEVICE_STATE_ACTIVE);
    return S_OK;
}

HRESULT Notifier::OnDeviceAdded (LPCWSTR id) { system.changed (narrow (id), false); return S_OK; }
HRESULT Notifier::OnDeviceRemoved (LPCWSTR id) { system.changed (narrow (id), true); return S_OK; }
HRESULT Notifier::OnDefaultDeviceChanged (EDataFlow, ERole, LPCWSTR) { system.changed ({}, false); return S_OK; }

} // namespace

std::unique_ptr<AudioSystem> makeWasapiSystem() { return std::make_unique<WasapiSystem>(); }

} // namespace ca::detail
