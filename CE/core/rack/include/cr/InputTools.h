// cr/InputTools.h — what a live input's trim carries: a session-only pedal looper, a muting
// tuner, and the beatbox capture (transient descriptions; no microphone audio is kept).
// Allocation and pitch analysis happen on the controlling thread; stored audio never enters the
// rack document.

#pragma once

#include "Audio.h"
#include "Taps.h"

#include <cv/Value.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>

namespace cr
{

inline double millisecondsNow() noexcept
{
    return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now().time_since_epoch()).count();
}

/** A bounded single-producer queue of transient descriptions. */
class BeatboxCapture
{
public:
    struct Hit { double atMs = 0; std::array<float, 4> shape {}; float peak = 0; };

    void start() { active.store (++generation); }
    void stop()  { active.store (0); }

    bool pop (Hit& hit)
    {
        for (;;)
        {
            const auto r = readIndex.load (std::memory_order_relaxed);
            if (r == writeIndex.load (std::memory_order_acquire)) return false;
            const auto index = (size_t) r;
            const bool current = sessions[index] == active.load();
            if (current) hit = hits[index];
            readIndex.store ((r + 1) % capacity, std::memory_order_release);
            if (current) return true;
        }
    }

    void process (const AudioBlock& audio, double rate) noexcept
    {
        const auto session = active.load();
        if (! session) return;
        if (session != recording || rate != lastRate)
        {
            recording = session;
            lastRate = rate;
            remaining = quiet = 0;
            previous = 0;
            floor = .001f;
        }
        if (audio.channels() == 0 || ! std::isfinite (rate) || rate <= 0) return;
        const double start = millisecondsNow() - 1000.0 * audio.frames() / rate;
        const auto* left = audio.channel (0);
        const auto* right = audio.channel (std::min (1, audio.channels() - 1));
        for (int i = 0; i < audio.frames(); ++i)
        {
            const auto l = std::isfinite (left[i]) ? left[i] : 0.0f;
            const auto r = std::isfinite (right[i]) ? right[i] : 0.0f;
            if (! remaining) useRight = std::abs (r) > std::abs (l);
            const auto x = useRight ? r : l;
            const auto a = std::abs (x);
            if (! remaining && quiet > 0) { --quiet; previous = x; continue; }
            if (! remaining)
            {
                if (a < std::max (.015f, 4.5f * floor)) { floor = .999f * floor + .001f * a; previous = x; continue; }
                window = remaining = std::max (32, (int) (rate * .025));
                peak = sum = diff = early = 0;
                cross = 0;
                at = start + 1000.0 * i / rate;
            }
            peak = std::max (peak, a);
            sum += a;
            diff += std::abs (x - previous);
            if (remaining > window * 3 / 4) early += a;
            if ((x >= 0) != (previous >= 0)) ++cross;
            previous = x;
            if (--remaining == 0)
            {
                const auto w = writeIndex.load (std::memory_order_relaxed);
                const auto next = (w + 1) % capacity;
                if (next != readIndex.load (std::memory_order_acquire))
                {
                    sessions[(size_t) w] = session;
                    hits[(size_t) w] = { at,
                                         { diff / std::max (.001f, sum), 4.f * early / std::max (.001f, sum),
                                           4.f * cross / window, sum / (window * std::max (.001f, peak)) },
                                         peak };
                    writeIndex.store (next, std::memory_order_release);
                }
                quiet = (int) (rate * .05);
            }
        }
    }

private:
    static constexpr unsigned capacity = 128;
    std::atomic<unsigned> active { 0 };
    unsigned generation = 0, recording = 0;   // controlling thread and audio thread respectively
    double lastRate = 0;
    bool useRight = false;
    std::array<unsigned, capacity> sessions {};
    std::array<Hit, capacity> hits {};
    std::atomic<unsigned> readIndex { 0 }, writeIndex { 0 };
    int quiet = 0, remaining = 0, window = 0, cross = 0;
    float previous = 0, floor = .001f, peak = 0, sum = 0, diff = 0, early = 0;
    double at = 0;
};

/** One live input's looper and tuner. */
class InputPerformanceTools
{
    enum Mode { empty, record, play, overdub, stopped };
    SpinLock loopLock, pitchLock;
    AudioBuffer loop;
    int length = 0, pos = 0;
    Mode mode = empty;
    std::atomic<double> rate { 48000 };
    std::atomic<bool> tuning { false };
    using PitchWindow = std::array<float, 1024>;
    using StereoWindow = std::array<PitchWindow, 2>;
    StereoWindow pitch {}, ready {};
    int pitchPos = 0, decimation = 0;
    std::atomic<unsigned> tuneEpoch { 1 };
    unsigned captureEpoch = 0, readyEpoch = 0, displayedEpoch = 0, frame = 0, readFrame = 0;
    double readyPitchRate = 0;
    float detected = 0;

    // Meter polling never contends with the callback that plays the loop: duration in
    // microseconds and the mode, published together.
    std::atomic<std::uint64_t> loopStatus { 0 };
    void publishLoopStatus()
    {
        const double hz = rate.load();
        const auto micros = hz > 0 ? static_cast<std::uint64_t> (std::llround (length * 1.0e6 / hz)) : 0;
        loopStatus.store ((micros << 3) | static_cast<unsigned> (mode));
    }

    static float frequency (StereoWindow& channels, double hz)
    {
        double strongest = 0;
        const PitchWindow* best = nullptr;
        for (auto& samples : channels)
        {
            double sum = 0, energy = 0;
            for (auto x : samples) sum += x;
            const auto mean = static_cast<float> (sum / samples.size());
            for (auto& x : samples)
            {
                x -= mean;
                energy += static_cast<double> (x) * x;
            }
            if (energy > strongest) { strongest = energy; best = &samples; }
        }
        if (strongest < 1.e-5 || ! best) return 0;
        const auto& samples = *best;
        const int first = std::max (1, static_cast<int> (hz / 2000) - 1);
        const int last = std::min (512, static_cast<int> (std::ceil (hz / 28)) + 1);
        double prev = 0, prev2 = 0;
        for (int lag = first; lag <= last; ++lag)
        {
            double cross = 0, a = 0, b = 0;
            for (int i = 0; i < 512; ++i)
            {
                const double x = samples[(size_t) i], y = samples[(size_t) (i + lag)];
                cross += x * y; a += x * x; b += y * y;
            }
            if (a < 1.e-5) return 0;
            const double c = cross / std::sqrt (std::max (1.e-20, a * b));
            // A peak needs two measured neighbours: the first lag is often already highly
            // correlated for bass notes while still on the downward slope.
            if (lag >= first + 2 && prev > .85 && prev >= prev2 && c < prev)
            {
                const auto correction = .5 * (prev2 - c) / (prev2 - 2 * prev + c);
                return static_cast<float> (hz / (lag - 1 + std::clamp (correction, -.5, .5)));
            }
            prev2 = prev;
            prev = c;
        }
        return 0;
    }

public:
    BeatboxCapture beatbox;

    void prepare (double sampleRate)
    {
        SpinLock::Scoped guard (loopLock);
        const double nextRate = std::isfinite (sampleRate) && sampleRate > 0 ? sampleRate : 0;
        if (rate.exchange (nextRate) != nextRate) { mode = empty; pos = length = 0; }
        ++tuneEpoch;
        publishLoopStatus();
    }

    /** "record" | "play" | "overdub" | "stop" | "clear" | "tune" | "endTune". */
    void command (const std::string& name)
    {
        if (name == "tune" || name == "endTune")
        {
            if (name == "tune" && ! tuning.load()) ++tuneEpoch;
            tuning.store (name == "tune");
            return;
        }
        AudioBuffer fresh;
        const auto captureRate = rate.load();
        if (name == "record")
        {
            if (captureRate <= 0 || (loopStatus.load() & 7) == record) return;
            fresh = AudioBuffer (2, std::max (1, (int) std::lround (std::min (192000., captureRate) * 60)));
        }
        SpinLock::Scoped guard (loopLock);
        if (name == "record" && captureRate == rate.load()) { std::swap (loop, fresh); mode = record; pos = length = 0; }
        else if (name == "clear") { std::swap (loop, fresh); mode = empty; pos = length = 0; }
        else if (name == "stop") { mode = length ? stopped : empty; pos = 0; }
        else if (name == "play" && length) { if (mode == record || mode == stopped) pos = 0; mode = play; }
        else if (name == "overdub" && length) { if (mode == record || mode == stopped) pos = 0; mode = overdub; }
        publishLoopStatus();
        // `fresh` now holds the old loop and is freed here, off the audio thread.
    }

    void process (const AudioBlock& audio) noexcept
    {
        beatbox.process (audio, rate.load());
        if (tuning && audio.channels())
        {
            const auto epoch = tuneEpoch.load();
            if (epoch != captureEpoch) { captureEpoch = epoch; pitchPos = decimation = 0; }
            const double hz = rate.load();
            const int stride = std::max (1, (int) std::lround (hz / 12000.));
            for (int n = 0; n < audio.frames(); ++n)
                if (++decimation >= stride)
                {
                    decimation = 0;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const auto sample = audio.channel (std::min (ch, audio.channels() - 1))[n];
                        pitch[(size_t) ch][(size_t) pitchPos] = std::isfinite (sample) ? sample : 0.f;
                    }
                    if (++pitchPos == (int) pitch[0].size())
                    {
                        pitchPos = 0;
                        SpinLock::ScopedTry guard (pitchLock);
                        if (guard.locked) { ready = pitch; readyEpoch = epoch; readyPitchRate = hz / stride; ++frame; }
                    }
                }
            audio.clear();
            return;
        }
        SpinLock::ScopedTry guard (loopLock);
        if (! guard.locked || mode == empty || mode == stopped || audio.channels() == 0) return;
        const bool recording = mode == record;
        for (int n = 0; n < audio.frames(); ++n)
        {
            const float inputSamples[] = { audio.channel (0)[n], audio.channel (std::min (1, audio.channels() - 1))[n] };
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto input = inputSamples[ch];
                if (mode == record) loop.channel (ch)[pos] = input;
                else
                {
                    const auto mix = loop.channel (ch)[pos] + input;
                    if (ch < audio.channels()) audio.channel (ch)[n] = mix;
                    if (mode == overdub) loop.channel (ch)[pos] = mix;
                }
            }
            ++pos;
            if (mode == record)
            {
                length = pos;
                if (pos == loop.frames()) { mode = play; pos = 0; }
            }
            else if (pos == length) pos = 0;
        }
        if (recording) publishLoopStatus();
    }

    cv::Value state()
    {
        cv::Object data;
        const auto status = loopStatus.load();
        const char* names[] = { "Empty", "Recording", "Playing", "Overdubbing", "Stopped" };
        data.set ("mode", names[status & 7]);
        data.set ("seconds", static_cast<double> (status >> 3) / 1.0e6);
        const bool active = tuning.load();
        data.set ("tuning", active);
        if (active)
        {
            const auto epoch = tuneEpoch.load();
            if (displayedEpoch != epoch) { detected = 0; displayedEpoch = epoch; }
            StereoWindow samples;
            double sampleRate = 0;
            {
                SpinLock::Scoped guard (pitchLock);
                if (readyEpoch == epoch && frame != readFrame)
                {
                    samples = ready;
                    readFrame = frame;
                    sampleRate = readyPitchRate;
                }
            }
            if (sampleRate > 0) detected = frequency (samples, sampleRate);
            data.set ("frequency", (double) detected);
        }
        return data;
    }
};

} // namespace cr
