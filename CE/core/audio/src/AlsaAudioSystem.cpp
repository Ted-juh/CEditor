// AlsaAudioSystem.cpp — ALSA on Linux, through alsa-lib's PCM interface, read/write interleaved.
//
// Devices are the hardware PCMs ("hw:CARD=<id>,DEV=<n>": the card's id, so the name survives a
// change in card order) and "default". Any other ALSA PCM name ("null", "plughw:1,0", a name from
// asoundrc) can be opened by giving it as the id, though it is not listed.
//
// One thread runs the stream: read a period from the capture PCM, run the callback, write a period
// to the playback PCM; both calls block, so the device's clock paces the loop. An overrun or
// underrun (-EPIPE), or a suspend (-ESTRPIPE), stops both PCMs, prepares them again, primes the
// playback with silence and goes on, counting one xrun. When input and output are different cards
// their clocks drift apart; here that ends as such an xrun every so often, which costs one block.
//
// A thread polls the card list once a second and tells onDevicesChanged when it changes; an open
// device whose card left the list is lost, and so is one whose PCM answers -ENODEV mid-stream.

#include "Common.h"

#include <alsa/asoundlib.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

namespace ca::detail
{

namespace
{

const double commonRates[] = { 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000 };

std::string cardOf (const std::string& id)
{
    // "hw:CARD=<id>,DEV=<n>" -> "<id>"; anything else belongs to no card we watch.
    const auto at = id.find ("CARD=");
    if (at == std::string::npos) return {};
    const auto end = id.find (',', at);
    return id.substr (at + 5, end == std::string::npos ? std::string::npos : end - at - 5);
}

struct StreamCaps
{
    int channels = 0;
    std::vector<double> rates;
    std::vector<int> sizes;
};

bool probe (const std::string& id, snd_pcm_stream_t stream, StreamCaps& caps)
{
    snd_pcm_t* pcm = nullptr;
    if (snd_pcm_open (&pcm, id.c_str(), stream, SND_PCM_NONBLOCK) < 0)
        return false;
    snd_pcm_hw_params_t* hw = nullptr;
    snd_pcm_hw_params_alloca (&hw);
    if (snd_pcm_hw_params_any (pcm, hw) < 0)
    {
        snd_pcm_close (pcm);
        return false;
    }
    unsigned minC = 0, maxC = 0;
    snd_pcm_hw_params_get_channels_min (hw, &minC);
    snd_pcm_hw_params_get_channels_max (hw, &maxC);
    // A plug-in PCM ("default", "null") takes any count up to thousands; offer stereo there.
    caps.channels = (int) (maxC > 64 ? std::max (minC, 2u) : maxC);
    for (double r : commonRates)
        if (snd_pcm_hw_params_test_rate (pcm, hw, (unsigned) r, 0) == 0)
            caps.rates.push_back (r);
    snd_pcm_uframes_t minP = 0, maxP = 0;
    int dir = 0;
    snd_pcm_hw_params_get_period_size_min (hw, &minP, &dir);
    snd_pcm_hw_params_get_period_size_max (hw, &maxP, &dir);
    for (snd_pcm_uframes_t s = 16; s <= 8192; s *= 2)
        if (s >= minP && s <= maxP)
            caps.sizes.push_back ((int) s);
    snd_pcm_close (pcm);
    return true;
}

DeviceInfo describe (const std::string& id, const std::string& name)
{
    DeviceInfo d;
    d.id = id;
    d.name = name;
    StreamCaps in, out;
    if (probe (id, SND_PCM_STREAM_CAPTURE, in)) d.inputChannels = in.channels;
    if (probe (id, SND_PCM_STREAM_PLAYBACK, out)) d.outputChannels = out.channels;
    d.sampleRates = ! out.rates.empty() ? out.rates : in.rates;
    d.bufferSizes = ! out.sizes.empty() ? out.sizes : in.sizes;
    d.defaultSampleRate = d.sampleRates.empty() ? 48000 : nearestRate (d.sampleRates, 48000);
    d.defaultBufferSize = 256;
    if (! d.bufferSizes.empty() && std::find (d.bufferSizes.begin(), d.bufferSizes.end(), 256) == d.bufferSizes.end())
        d.defaultBufferSize = d.bufferSizes.front();
    return d;
}

std::string cardSnapshot()
{
    std::string s;
    int card = -1;
    while (snd_card_next (&card) == 0 && card >= 0)
    {
        char* name = nullptr;
        s += std::to_string (card) + ':';
        if (snd_card_get_name (card, &name) == 0 && name != nullptr)
        {
            s += name;
            free (name);
        }
        s += ';';
    }
    return s;
}

std::vector<std::string> cardIds()
{
    std::vector<std::string> ids;
    int card = -1;
    while (snd_card_next (&card) == 0 && card >= 0)
    {
        snd_ctl_t* ctl = nullptr;
        if (snd_ctl_open (&ctl, ("hw:" + std::to_string (card)).c_str(), 0) < 0) continue;
        snd_ctl_card_info_t* info = nullptr;
        snd_ctl_card_info_alloca (&info);
        if (snd_ctl_card_info (ctl, info) == 0)
            ids.emplace_back (snd_ctl_card_info_get_id (info));
        snd_ctl_close (ctl);
    }
    return ids;
}

// One open PCM and the format it takes.
struct Pcm
{
    snd_pcm_t* handle = nullptr;
    snd_pcm_format_t format = SND_PCM_FORMAT_FLOAT_LE;
    int channels = 0;
    int bytes = 4;                       // per sample
    snd_pcm_uframes_t period = 0, buffer = 0;
    std::vector<std::uint8_t> interleaved;

    ~Pcm() { if (handle != nullptr) snd_pcm_close (handle); }

    std::string open (const std::string& id, snd_pcm_stream_t stream, int wantChannels,
                      unsigned& rate, snd_pcm_uframes_t& frames, unsigned periods)
    {
        int err = snd_pcm_open (&handle, id.c_str(), stream, 0);
        if (err < 0) { handle = nullptr; return "Could not open " + id + ": " + snd_strerror (err); }

        snd_pcm_hw_params_t* hw = nullptr;
        snd_pcm_hw_params_alloca (&hw);
        snd_pcm_hw_params_any (handle, hw);
        if ((err = snd_pcm_hw_params_set_access (handle, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0)
            return id + " does not take interleaved access: " + snd_strerror (err);

        const snd_pcm_format_t formats[] = { SND_PCM_FORMAT_FLOAT_LE, SND_PCM_FORMAT_S32_LE,
                                             SND_PCM_FORMAT_S24_3LE, SND_PCM_FORMAT_S16_LE };
        bool found = false;
        for (auto f : formats)
            if (snd_pcm_hw_params_test_format (handle, hw, f) == 0)
            {
                snd_pcm_hw_params_set_format (handle, hw, f);
                format = f;
                bytes = snd_pcm_format_physical_width (f) / 8;
                found = true;
                break;
            }
        if (! found) return id + " takes none of the sample formats we write.";

        unsigned ch = (unsigned) std::max (1, wantChannels);
        if ((err = snd_pcm_hw_params_set_channels_near (handle, hw, &ch)) < 0)
            return id + " refused " + std::to_string (wantChannels) + " channels: " + snd_strerror (err);
        channels = (int) ch;

        if ((err = snd_pcm_hw_params_set_rate_near (handle, hw, &rate, nullptr)) < 0)
            return id + " refused the sample rate: " + snd_strerror (err);

        snd_pcm_uframes_t p = frames;
        if ((err = snd_pcm_hw_params_set_period_size_near (handle, hw, &p, nullptr)) < 0)
            return id + " refused the buffer size: " + snd_strerror (err);
        unsigned n = periods;
        snd_pcm_hw_params_set_periods_near (handle, hw, &n, nullptr);
        if ((err = snd_pcm_hw_params (handle, hw)) < 0)
            return id + " refused the setup: " + snd_strerror (err);
        snd_pcm_hw_params_get_period_size (hw, &period, nullptr);
        snd_pcm_hw_params_get_buffer_size (hw, &buffer);
        frames = period;

        snd_pcm_sw_params_t* sw = nullptr;
        snd_pcm_sw_params_alloca (&sw);
        snd_pcm_sw_params_current (handle, sw);
        snd_pcm_sw_params_set_avail_min (handle, sw, period);
        // Playback starts itself once primed and given the first block (start()).
        snd_pcm_sw_params_set_start_threshold (handle, sw, stream == SND_PCM_STREAM_PLAYBACK ? buffer : 1);
        snd_pcm_sw_params (handle, sw);
        return {};
    }

    void size (int frames) { interleaved.assign ((size_t) frames * (size_t) channels * (size_t) bytes, 0); }

    // Device channel `ch` of frame `f`, as a float.
    float get (int f, int ch) const
    {
        const auto* p = interleaved.data() + ((size_t) f * (size_t) channels + (size_t) ch) * (size_t) bytes;
        switch (format)
        {
            case SND_PCM_FORMAT_FLOAT_LE: { float v; std::memcpy (&v, p, 4); return v; }
            case SND_PCM_FORMAT_S32_LE: { std::int32_t v; std::memcpy (&v, p, 4); return (float) v / 2147483648.0f; }
            case SND_PCM_FORMAT_S24_3LE:
            {
                std::int32_t v = (std::int32_t) ((std::uint32_t) p[0] << 8 | (std::uint32_t) p[1] << 16 | (std::uint32_t) p[2] << 24);
                return (float) (v >> 8) / 8388608.0f;
            }
            default: { std::int16_t v; std::memcpy (&v, p, 2); return (float) v / 32768.0f; }
        }
    }

    void put (int f, int ch, float v)
    {
        auto* p = interleaved.data() + ((size_t) f * (size_t) channels + (size_t) ch) * (size_t) bytes;
        v = std::clamp (v, -1.0f, 1.0f);
        switch (format)
        {
            case SND_PCM_FORMAT_FLOAT_LE: std::memcpy (p, &v, 4); break;
            case SND_PCM_FORMAT_S32_LE: { auto i = (std::int32_t) std::lrint ((double) v * 2147483647.0); std::memcpy (p, &i, 4); break; }
            case SND_PCM_FORMAT_S24_3LE:
            {
                auto i = (std::int32_t) std::lrint ((double) v * 8388607.0);
                p[0] = (std::uint8_t) (i & 0xff); p[1] = (std::uint8_t) ((i >> 8) & 0xff); p[2] = (std::uint8_t) ((i >> 16) & 0xff);
                break;
            }
            default: { auto i = (std::int16_t) std::lrint ((double) v * 32767.0); std::memcpy (p, &i, 2); break; }
        }
    }
};

bool isGone (int err) { return err == -ENODEV || err == -EBADFD || err == -ENXIO || err == -EIO; }

class AlsaDevice;

struct Registry
{
    std::mutex lock;
    std::vector<AlsaDevice*> open;
};

class AlsaDevice final : public AudioDevice
{
public:
    AlsaDevice (std::shared_ptr<Registry> r, AudioSetup s, StreamInfo i,
                std::unique_ptr<Pcm> capture, std::unique_ptr<Pcm> playback)
        : registry (std::move (r)), opened (std::move (s)), stream (std::move (i)),
          in (std::move (capture)), out (std::move (playback))
    {
        std::lock_guard g (registry->lock);
        registry->open.push_back (this);
    }

    ~AlsaDevice() override { close(); }

    const AudioSetup& setup() const override { return opened; }
    StreamInfo info() const override { return stream; }

    std::string start (AudioCallback& cb) override
    {
        if (closed) return "The device is closed.";
        if (lost) return "The device is gone.";
        stop();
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

    const AudioSetup& asOpened() const { return opened; }

    // From the watcher, with the registry locked.
    void markLost (const std::string& why)
    {
        if (lost.exchange (true)) return;
        if (! running && onLost) onLost (why);
    }

private:
    // Stops both PCMs, prepares them, primes the playback with silence and restarts the capture.
    int restart()
    {
        int err = 0;
        if (in) { snd_pcm_drop (in->handle); if ((err = snd_pcm_prepare (in->handle)) < 0) return err; }
        if (out)
        {
            snd_pcm_drop (out->handle);
            if ((err = snd_pcm_prepare (out->handle)) < 0) return err;
            // Prime all but the block the first callback writes; the threshold then starts it.
            std::fill (out->interleaved.begin(), out->interleaved.end(), 0);
            for (auto left = (snd_pcm_sframes_t) (out->buffer - (snd_pcm_uframes_t) stream.bufferSize); left > 0;)
            {
                const auto n = snd_pcm_writei (out->handle, out->interleaved.data(),
                                               (snd_pcm_uframes_t) std::min<snd_pcm_sframes_t> (left, stream.bufferSize));
                if (n < 0) return (int) n;
                left -= n;
            }
        }
        if (in && (err = snd_pcm_start (in->handle)) < 0) return err;
        return 0;
    }

    // An error from a read or write: recovers from an xrun and returns 0, or returns the error.
    int recover (snd_pcm_t* pcm, int err)
    {
        if (err == -ESTRPIPE)
        {
            // A device that stays suspended must not hold stop() for ever: it joins this thread.
            while ((err = snd_pcm_resume (pcm)) == -EAGAIN && running)
                std::this_thread::sleep_for (std::chrono::milliseconds (10));
            if (! running) return 0;
            err = -EPIPE;
        }
        if (err == -EPIPE || err == -EAGAIN || err == -EINTR)
        {
            ++xrunCount;
            return restart();
        }
        return err;
    }

    int transfer (Pcm& pcm, bool reading)
    {
        auto* data = pcm.interleaved.data();
        snd_pcm_sframes_t left = stream.bufferSize;
        while (left > 0 && running)
        {
            // The read or write below blocks until the device moves. One that has stalled (no
            // interrupts: a hung driver, a card half unplugged) would hold it for ever, and
            // stop(), which joins this thread, with it. So wait for the device with a limit
            // first, and look at `running` again each time the limit passes.
            const int ready = snd_pcm_wait (pcm.handle, 200);
            if (ready == 0) continue;
            if (ready < 0)
            {
                if (const int err = recover (pcm.handle, ready); err < 0) return err;
                return 0;
            }
            const auto n = reading ? snd_pcm_readi (pcm.handle, data, (snd_pcm_uframes_t) left)
                                   : snd_pcm_writei (pcm.handle, data, (snd_pcm_uframes_t) left);
            if (n < 0)
            {
                if (const int err = recover (pcm.handle, (int) n); err < 0) return err;
                return 0;   // the block is lost; the restart primed the stream again
            }
            left -= n;
            data += (size_t) n * (size_t) pcm.channels * (size_t) pcm.bytes;
        }
        return 0;
    }

    void run()
    {
        raiseAudioThreadPriority();
        Block block;
        block.setSize ((int) stream.activeInputs.size(), (int) stream.activeOutputs.size(), stream.bufferSize);
        int err = restart();

        while (running && ! lost && err >= 0)
        {
            if (in)
            {
                if ((err = transfer (*in, true)) < 0) break;
                for (size_t k = 0; k < block.in.size(); ++k)
                    for (int f = 0; f < block.frames; ++f)
                        block.in[k][(size_t) f] = in->get (f, stream.activeInputs[k]);
            }

            block.run (*callback);

            if (out)
            {
                std::fill (out->interleaved.begin(), out->interleaved.end(), 0);
                for (size_t k = 0; k < block.out.size(); ++k)
                    for (int f = 0; f < block.frames; ++f)
                        out->put (f, stream.activeOutputs[k], block.out[k][(size_t) f]);
                if ((err = transfer (*out, false)) < 0) break;
            }
        }

        if (in) snd_pcm_drop (in->handle);
        if (out) snd_pcm_drop (out->handle);

        if ((err < 0 || lost) && running)
        {
            // Not an xrun and not recoverable, or the watcher saw the card go: the device is gone
            // or broken, and either way lost. markLost leaves telling onLost to this thread.
            endedByItself = true;
            running = false;
            lost = true;
            callback->stopped();
            if (onLost)
                onLost (err >= 0 || isGone (err) ? "The device was disconnected." : std::string ("The device failed: ") + snd_strerror (err));
        }
    }

    std::shared_ptr<Registry> registry;
    AudioSetup opened;
    StreamInfo stream;
    std::unique_ptr<Pcm> in, out;
    AudioCallback* callback = nullptr;
    std::thread worker;
    std::atomic<bool> running { false }, lost { false }, closed { false }, endedByItself { false };
    std::atomic<int> xrunCount { 0 };
};

class AlsaSystem final : public AudioSystem
{
public:
    AlsaSystem() : registry (std::make_shared<Registry>())
    {
        watcher = std::thread ([this] { watch(); });
    }

    ~AlsaSystem() override
    {
        {
            std::lock_guard g (watchLock);
            stopping = true;
        }
        wake.notify_all();
        watcher.join();
    }

    std::string name() const override { return "ALSA"; }

    std::vector<DeviceInfo> devices() override
    {
        std::vector<DeviceInfo> list;
        auto d = describeOrRecall ("default", "Default (ALSA)");
        if (d.inputChannels > 0 || d.outputChannels > 0)
        {
            d.isDefaultInput = d.inputChannels > 0;
            d.isDefaultOutput = d.outputChannels > 0;
            list.push_back (std::move (d));
        }

        int card = -1;
        while (snd_card_next (&card) == 0 && card >= 0)
        {
            snd_ctl_t* ctl = nullptr;
            if (snd_ctl_open (&ctl, ("hw:" + std::to_string (card)).c_str(), 0) < 0) continue;
            snd_ctl_card_info_t* cardInfo = nullptr;
            snd_ctl_card_info_alloca (&cardInfo);
            if (snd_ctl_card_info (ctl, cardInfo) < 0) { snd_ctl_close (ctl); continue; }
            const std::string cardId = snd_ctl_card_info_get_id (cardInfo);
            const std::string cardName = snd_ctl_card_info_get_name (cardInfo);

            int dev = -1;
            while (snd_ctl_pcm_next_device (ctl, &dev) == 0 && dev >= 0)
            {
                snd_pcm_info_t* pcmInfo = nullptr;
                snd_pcm_info_alloca (&pcmInfo);
                snd_pcm_info_set_device (pcmInfo, (unsigned) dev);
                snd_pcm_info_set_subdevice (pcmInfo, 0);
                std::string pcmName;
                for (auto s : { SND_PCM_STREAM_PLAYBACK, SND_PCM_STREAM_CAPTURE })
                {
                    snd_pcm_info_set_stream (pcmInfo, s);
                    if (snd_ctl_pcm_info (ctl, pcmInfo) == 0) { pcmName = snd_pcm_info_get_name (pcmInfo); break; }
                }
                if (pcmName.empty()) continue;
                const auto id = "hw:CARD=" + cardId + ",DEV=" + std::to_string (dev);
                auto info = describeOrRecall (id, cardName + ": " + pcmName);
                if (info.inputChannels > 0 || info.outputChannels > 0)
                    list.push_back (std::move (info));
            }
            snd_ctl_close (ctl);
        }
        return list;
    }

    std::unique_ptr<AudioDevice> open (const AudioSetup& asked, std::string& error) override
    {
        const auto list = devices();
        // A listed device, or any other ALSA PCM name given as the id.
        auto lookUp = [&] (const std::string& id, const std::string& nm, bool input) -> std::optional<DeviceInfo>
        {
            if (id.empty() && nm.empty()) return std::nullopt;
            if (const auto* d = findDevice (list, id, nm, input)) return *d;
            if (id.empty()) return std::nullopt;
            auto d = describe (id, id);
            if ((input ? d.inputChannels : d.outputChannels) == 0) return std::nullopt;
            return d;
        };
        const auto inDev = lookUp (asked.inputDevice, asked.inputName, true);
        const auto outDev = lookUp (asked.outputDevice, asked.outputName, false);
        if (! asked.inputDevice.empty() && ! inDev) { error = "The input " + asked.inputDevice + " is not there."; return nullptr; }
        if (! asked.outputDevice.empty() && ! outDev) { error = "The output " + asked.outputDevice + " is not there."; return nullptr; }
        if (! inDev && ! outDev) { error = "No input or output was chosen."; return nullptr; }

        const auto& main = outDev ? *outDev : *inDev;
        unsigned rate = (unsigned) (asked.sampleRate > 0 ? asked.sampleRate : main.defaultSampleRate);
        snd_pcm_uframes_t frames = (snd_pcm_uframes_t) (asked.bufferSize > 0 ? asked.bufferSize : main.defaultBufferSize);

        std::unique_ptr<Pcm> playback, capture;
        if (outDev)
        {
            playback = std::make_unique<Pcm>();
            if (error = playback->open (outDev->id, SND_PCM_STREAM_PLAYBACK, outDev->outputChannels, rate, frames, 2); ! error.empty())
                return nullptr;
        }
        if (inDev)
        {
            // The capture follows whatever the playback settled on; more periods, as it only has to
            // hold what arrives while the callback runs.
            const unsigned wantRate = rate;
            snd_pcm_uframes_t want = frames;
            capture = std::make_unique<Pcm>();
            if (error = capture->open (inDev->id, SND_PCM_STREAM_CAPTURE, inDev->inputChannels, rate, want, 4); ! error.empty())
                return nullptr;
            if (rate != wantRate || (playback && want != frames))
            {
                error = "The input and output do not agree on a sample rate and buffer size.";
                return nullptr;
            }
            frames = want;
        }

        AudioSetup s = asked;
        s.system = name();
        if (inDev) { s.inputDevice = inDev->id; s.inputName = inDev->name; }
        if (outDev) { s.outputDevice = outDev->id; s.outputName = outDev->name; }
        s.sampleRate = rate;
        s.bufferSize = (int) frames;

        StreamInfo info;
        info.sampleRate = rate;
        info.bufferSize = (int) frames;
        if (capture)
        {
            capture->size ((int) frames);
            info.activeInputs = activeChannels (asked.inputChannels, capture->channels);
            info.inputLatency = (int) frames;
        }
        if (playback)
        {
            playback->size ((int) frames);
            info.activeOutputs = activeChannels (asked.outputChannels, playback->channels);
            info.outputLatency = (int) playback->buffer;
        }
        return std::make_unique<AlsaDevice> (registry, std::move (s), std::move (info), std::move (capture), std::move (playback));
    }

private:
    void watch()
    {
        std::string seen = cardSnapshot();
        std::unique_lock g (watchLock);
        while (! wake.wait_for (g, std::chrono::seconds (1), [this] { return stopping; }))
        {
            const auto now = cardSnapshot();
            if (now == seen) continue;
            seen = now;
            const auto present = cardIds();
            {
                std::lock_guard r (registry->lock);
                for (auto* dev : registry->open)
                    for (const auto& id : { dev->asOpened().inputDevice, dev->asOpened().outputDevice })
                        if (const auto card = cardOf (id); ! card.empty()
                            && std::find (present.begin(), present.end(), card) == present.end())
                            dev->markLost ("The card " + card + " was removed.");
            }
            if (onDevicesChanged) onDevicesChanged();
        }
    }

    // describe() opens the PCM to ask what it can do, and a hardware PCM opens once: while this
    // program has a device open, that device (and whatever shares its card) cannot be asked,
    // and used to drop out of the list or show no channels on the side in use. What it said
    // when it last could be asked stands in for the side that is missing.
    DeviceInfo describeOrRecall (const std::string& id, const std::string& name)
    {
        auto d = describe (id, name);
        bool inUse = false;
        {
            std::lock_guard g (registry->lock);
            inUse = ! registry->open.empty();
        }
        std::lock_guard g (describedLock);
        const auto known = described.find (id);
        if (inUse && known != described.end()
            && ((d.inputChannels == 0 && known->second.inputChannels > 0)
                || (d.outputChannels == 0 && known->second.outputChannels > 0)))
        {
            d = known->second;
            d.name = name;
            return d;
        }
        if (d.inputChannels > 0 || d.outputChannels > 0) described[id] = d;
        return d;
    }

    std::mutex describedLock;
    std::map<std::string, DeviceInfo> described;

    std::shared_ptr<Registry> registry;
    std::thread watcher;
    std::mutex watchLock;
    std::condition_variable wake;
    bool stopping = false;
};

} // namespace

std::unique_ptr<AudioSystem> makeAlsaSystem() { return std::make_unique<AlsaSystem>(); }

} // namespace ca::detail
