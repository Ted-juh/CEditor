// cr/Taps.h — the small players and listeners the rack wires in beside its parts: the audition
// player (a rendered snapshot while the real plug-in loads; also the output ident tone and the
// practice click), the feedback tap (a notch, and windows for the feedback finder), and the
// soundcheck meter. Each has one audio-thread writer and one controlling-thread reader, and the
// audio thread never waits for the other side.

#pragma once

#include "Audio.h"
#include "Dsp.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace cr
{

/** Where an external listen goes (a headphone device of its own): the listen tap writes each
    block to it on the audio thread. */
class ListenSink
{
public:
    virtual ~ListenSink() = default;
    virtual void write (const float* left, const float* right, int frames, int rate) noexcept = 0;
};

/** A try-only spin lock for the audio side; the controlling side may spin. */
class SpinLock
{
public:
    void lock() noexcept           { while (flag.test_and_set (std::memory_order_acquire)) {} }
    bool tryLock() noexcept        { return ! flag.test_and_set (std::memory_order_acquire); }
    void unlock() noexcept         { flag.clear (std::memory_order_release); }

    struct Scoped
    {
        explicit Scoped (SpinLock& l) : owner (l) { owner.lock(); }
        ~Scoped() { owner.unlock(); }
        SpinLock& owner;
    };

    struct ScopedTry
    {
        explicit ScopedTry (SpinLock& l) : owner (l), locked (l.tryLock()) {}
        ~ScopedTry() { if (locked) owner.unlock(); }
        SpinLock& owner;
        bool locked;
    };

private:
    std::atomic_flag flag = ATOMIC_FLAG_INIT;
};

/** Plays one snapshot (any rate, one or two channels) to a stereo output, resampled linearly
    against the rack's rate. start and stop are safe from the controlling thread while audio
    runs; the snapshot it replaces is freed there too, never on the audio thread. */
class AuditionPlayer
{
public:
    void start (AudioBuffer snapshot, double sourceRate)
    {
        auto next = std::make_shared<Clip>();
        next->audio = std::move (snapshot);
        next->rate = sourceRate > 0.0 ? sourceRate : 1.0;

        SpinLock::Scoped guard (clipLock);
        retired.reset();
        pending = std::move (next);
        pendingFadeSeconds = -1;
        restartPending = true;
        playing = true;
    }

    /** Fades out and stops. The live instrument taking over is the usual caller. */
    void stop (float fadeSeconds = 0.03f)
    {
        SpinLock::Scoped guard (clipLock);
        retired.reset();
        if (pending)
        {
            pending.reset();
            restartPending = false;
            playing = false;
        }
        pendingFadeSeconds = std::max (0.f, fadeSeconds);
    }

    bool isPlaying() const noexcept { return playing.load(); }

    void prepare (double sampleRate) noexcept
    {
        currentRate = sampleRate;
        position = 0.0;
    }

    /** Audio thread: writes (not adds) up to two channels. */
    void process (const AudioBlock& audio) noexcept
    {
        audio.clear();
        {
            SpinLock::ScopedTry guard (clipLock);
            if (guard.locked && pendingFadeSeconds >= 0)
            {
                fadeSamplesRemaining = std::max (1, (int) (pendingFadeSeconds * currentRate));
                pendingFadeSeconds = -1;
                fading = true;
            }
            if (guard.locked && pending != nullptr)
            {
                retired = std::move (clip);    // freed by the next start or stop
                clip = std::move (pending);
                pending = nullptr;
                position = 0.0;
                gain = 1.0f;
                fading = false;
                restartPending = false;
                playing = true;
            }
        }

        if (clip == nullptr || ! playing.load() || restartPending.load()) return;

        const auto& source = clip->audio;
        const auto length = source.frames();
        if (length <= 0 || source.channels() <= 0)
        {
            playing = false;
            return;
        }

        const auto step = clip->rate / std::max (1.0, currentRate);
        const auto channels = std::min (2, audio.channels());
        for (int i = 0; i < audio.frames(); ++i)
        {
            const auto index = (int) position;
            if (index + 1 >= length)
            {
                playing = false;
                break;
            }
            const auto fraction = (float) (position - (double) index);
            if (fading)
            {
                gain = std::max (0.0f, gain - 1.0f / (float) std::max (1, fadeSamplesRemaining));
                if (gain <= 0.0f)
                {
                    playing = false;
                    fading = false;
                    break;
                }
            }
            for (int channel = 0; channel < channels; ++channel)
            {
                const auto* s = source.channel (std::min (channel, source.channels() - 1));
                audio.channel (channel)[i] = (s[index] * (1 - fraction) + s[index + 1] * fraction) * gain;
            }
            position += step;
        }
    }

private:
    struct Clip
    {
        AudioBuffer audio;
        double rate = 16000.0;
    };

    SpinLock clipLock;
    std::shared_ptr<Clip> clip, pending, retired;
    float pendingFadeSeconds = -1;
    std::atomic<bool> playing { false }, restartPending { false };
    double position = 0.0, currentRate = 44100.0;
    float gain = 1.0f;
    bool fading = false;
    int fadeSamplesRemaining = 1;
};

/** Lives on the master and on return levels: a feedback notch (a -12 dB peak at Q 8, crossfaded
    over 8 ms when it moves), and, while the finder listens, a backlog of complete stereo windows
    for the controlling thread. */
class FeedbackTap
{
public:
    static constexpr int order = 12, size = 1 << order;
    using Window = std::array<std::array<float, size>, 2>;
    static constexpr int backlog = 8;

    struct Stamp
    {
        std::uint64_t generation = 0, sequence = 0;
        double rate = 0, endMs = 0;
    };

    void listen (bool on)
    {
        SpinLock::Scoped guard (lock);
        resetCapture();
        if (on) windows.resize (backlog + 1);   // includes the unfinished window
        else std::vector<Window>().swap (windows);
        listening.store (on);
    }

    bool isListening() const { return listening.load(); }

    bool take (Window& destination, Stamp& stamp)
    {
        SpinLock::Scoped guard (lock);
        stamp.generation = generation;
        if (! ready) return false;
        destination = windows[(size_t) readIndex];
        stamp = stamps[(size_t) readIndex];
        readIndex = (readIndex + 1) % (backlog + 1);
        --ready;
        return true;
    }

    void prepare (double rate)
    {
        currentRate = rate;
        blendStep = (float) (1.0 / std::max (1.0, std::floor (0.008 * rate)));
        blend = 1.0f;
        active = 0;
        appliedHz = requestedHz.load();
        configure (active, appliedHz);
        SpinLock::Scoped guard (lock);
        resetCapture();
    }

    static bool supportsNotch (int hz, double rate) { return hz >= 55 && hz <= 16000 && hz < rate * 0.49; }

    void setNotch (int hz) { requestedHz.store (hz); }

    void process (const AudioBlock& buffer) noexcept
    {
        const int channels = std::min (2, buffer.channels());
        if (! channels) return;
        const int desired = requestedHz.load();
        if (desired != appliedHz && blend >= 1.0f)
        {
            active = 1 - active;
            appliedHz = desired;
            configure (active, desired);
            blend = 0.0f;
        }
        if (blend < 1.0f || enabled[active])
        {
            for (int i = 0; i < buffer.frames(); ++i)
            {
                const float mix = blend;
                if (blend < 1.0f) blend = std::min (1.0f, blend + blendStep);
                for (int ch = 0; ch < channels; ++ch)
                {
                    auto& sample = buffer.channel (ch)[i];
                    const auto filtered = enabled[active] ? filters[(size_t) active][(size_t) ch].process (sample) : sample;
                    if (mix < 1)
                    {
                        const auto old = enabled[1 - active] ? filters[(size_t) (1 - active)][(size_t) ch].process (sample) : sample;
                        sample = old + mix * (filtered - old);
                    }
                    else sample = filtered;
                }
            }
        }
        if (! listening.load()) return;
        SpinLock::ScopedTry guard (lock);
        if (! guard.locked) { missedBlock = true; return; }
        if (! listening.load() || ! std::isfinite (currentRate) || currentRate <= 0) return;
        if (missedBlock) { resetCapture(); missedBlock = false; }

        const auto blockEnd = std::chrono::duration<double, std::milli> (
            std::chrono::steady_clock::now().time_since_epoch()).count();
        for (int offset = 0; offset < buffer.frames();)
        {
            const int amount = std::min (size - count, buffer.frames() - offset);
            for (int ch = 0; ch < 2; ++ch)
                std::copy_n (buffer.channel (std::min (ch, channels - 1)) + offset, amount,
                             windows[(size_t) writeIndex][(size_t) ch].data() + count);
            offset += amount;
            count += amount;
            if (count != size) continue;
            stamps[(size_t) writeIndex] = { generation, ++sequence, currentRate,
                                            blockEnd - 1000.0 * (buffer.frames() - offset) / currentRate };
            writeIndex = (writeIndex + 1) % (backlog + 1);
            if (ready == backlog) readIndex = (readIndex + 1) % (backlog + 1);
            else ++ready;
            count = 0;
        }
    }

private:
    void resetCapture()
    {
        ++generation;
        sequence = 0;
        count = ready = readIndex = writeIndex = 0;
    }

    void configure (int bank, int hz)
    {
        enabled[bank] = supportsNotch (hz, currentRate);
        if (! enabled[bank]) return;
        const auto c = Biquad::peak (currentRate, (double) hz, 8.0, decibelsToGain (-12.0f));
        for (auto& filter : filters[(size_t) bank]) { filter.reset(); filter.set (c); }
    }

    std::array<std::array<BiquadFilter, 2>, 2> filters;
    float blend = 1.0f, blendStep = 1.0f;
    int active = 0, appliedHz = 0, count = 0;
    bool enabled[2] {};
    double currentRate = 44100;
    bool missedBlock = false;
    std::uint64_t generation = 0, sequence = 0;
    int ready = 0, readIndex = 0, writeIndex = 0;
    std::vector<Window> windows;
    std::array<Stamp, backlog + 1> stamps {};
    std::atomic<bool> listening { false };
    std::atomic<int> requestedHz { 0 };
    SpinLock lock;
};

/** The soundcheck meter, tapped after the main output's master fader: cumulative energy and peak
    since `start`, for one controlling-thread reader. Disabled costs one atomic read. */
class SoundcheckMeter
{
public:
    struct Reading { std::uint64_t token = 0, samples = 0; double energy = 0, seconds = 0; float peak = 0; bool invalid = false; };

    void start (std::uint64_t token) noexcept { requested.store (token, std::memory_order_release); }
    void stop() noexcept { requested.store (0, std::memory_order_release); }

    void capture (const AudioBlock& audio, double sampleRate) noexcept
    {
        const auto token = requested.load (std::memory_order_acquire);
        if (token == 0 || sampleRate <= 0 || audio.frames() == 0) return;
        if (accumulated.token != token) { accumulated = {}; accumulated.token = token; }
        const int channels = std::min (2, audio.channels());
        if (channels == 0) return;
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < audio.frames(); ++i)
            {
                const float value = audio.channel (c)[i];
                if (! std::isfinite (value)) { accumulated.invalid = true; continue; }
                accumulated.peak = std::max (accumulated.peak, std::abs (value));
                accumulated.energy += (double) value * value;
            }
        accumulated.samples += (std::uint64_t) channels * (std::uint64_t) audio.frames();
        accumulated.seconds += (double) audio.frames() / sampleRate;
        sequence.fetch_add (1, std::memory_order_seq_cst);
        publishedToken.store (accumulated.token, std::memory_order_relaxed);
        samples.store (accumulated.samples, std::memory_order_relaxed);
        energy.store (accumulated.energy, std::memory_order_relaxed);
        seconds.store (accumulated.seconds, std::memory_order_relaxed);
        peak.store (accumulated.peak, std::memory_order_relaxed);
        invalid.store (accumulated.invalid, std::memory_order_relaxed);
        sequence.fetch_add (1, std::memory_order_release);
    }

    bool read (Reading& result) const noexcept
    {
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            const auto before = sequence.load (std::memory_order_acquire);
            if (before & 1) continue;
            Reading value { publishedToken.load (std::memory_order_relaxed), samples.load (std::memory_order_relaxed),
                            energy.load (std::memory_order_relaxed), seconds.load (std::memory_order_relaxed),
                            peak.load (std::memory_order_relaxed), invalid.load (std::memory_order_relaxed) };
            std::atomic_thread_fence (std::memory_order_acquire);
            if (before == sequence.load (std::memory_order_relaxed)) { result = value; return true; }
        }
        return false;   // the writer overlapped: keep the previous complete snapshot
    }

private:
    std::atomic<std::uint64_t> requested { 0 }, sequence { 0 }, publishedToken { 0 }, samples { 0 };
    std::atomic<double> energy { 0 }, seconds { 0 };
    std::atomic<float> peak { 0 };
    std::atomic<bool> invalid { false };
    Reading accumulated;
};

} // namespace cr
