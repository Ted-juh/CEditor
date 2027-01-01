// SongRecorder.h — what leaves the main output, written to a WAV while a song plays.
//
// Not ported. HostService_11.cpp asks for it; the rack's player (HostService_4.cpp) hands it every
// block after the rack has made it. It starts at the song's first beat by itself, leaves out the
// rack's latency, and after the song goes on until the last reverb has died away.
//
// THREADS. process() and prepare() are the audio side: they take the lock only by trying, and the
// main thread holds it only to begin and to stop. A thread of its own writes the disk from a ring.

#pragma once

#include "HostTypes.h"

#include <cp/PerformanceEngine.h>
#include <cr/Taps.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace conspire::host
{

class SongRecorder
{
public:
    enum class State { idle, listening, waiting, recording, ringing, done, failed };

    ~SongRecorder() { cancel(); }

    State state() const noexcept { return now.load(); }

    // -- main thread ----------------------------------------------------------------------------
    /** Opens the file and listens, without writing yet. `pairs` are the output pairs to add up. */
    bool begin (const fs::path& target, const perf::PerformanceEngine& clock, std::vector<int> pairs)
    {
        cancel();
        wanted = target;
        partial = target;
        partial += ".part";
        file.open (partial, std::ios::binary | std::ios::trunc);
        if (! file.is_open()) return false;
        const std::array<char, 44> room {};
        file.write (room.data(), (std::streamsize) room.size());

        const cr::SpinLock::Scoped guard (lock);
        engine = &clock;
        outputs = std::move (pairs);
        ring.assign ((std::size_t) ringFrames * 2, 0.0f);
        written.store (0);
        read.store (0);
        quiet.store (0);
        frames = 0;
        ending.store (false);
        now.store (State::listening);
        return true;
    }

    /** How long nothing has been heard. */
    double quietSeconds() const noexcept { return (double) quiet.load() / rate.load(); }

    /** The song comes now: writing starts with its first beat. */
    void ready()
    {
        disk = std::thread ([this] { writeOut(); });
        now.store (State::waiting);
    }
    void setLatency (int samples) noexcept { latency.store (std::max (0, samples)); }

    /** The song is over: on until it is quiet. */
    void ringOut() noexcept
    {
        auto was = State::recording;
        now.compare_exchange_strong (was, State::ringing);
    }

    /** After State::done: the file gets its header and its name. */
    bool finish()
    {
        stopDisk();
        const auto bytes = (std::uint64_t) frames * 6;
        const bool fits = bytes + 36 <= 0xffffffffull;
        if (fits) header ((std::uint32_t) bytes);
        file.close();
        const bool good = fits && ! file.fail() && frames > 0;
        std::error_code error;
        if (good) fs::rename (partial, wanted, error);
        if (! good || error) fs::remove (partial, error);
        now.store (State::idle);
        return good && ! fs::exists (partial, error);
    }

    void cancel()
    {
        {
            const cr::SpinLock::Scoped guard (lock);
            now.store (State::idle);
        }
        stopDisk();
        if (! file.is_open()) return;
        file.close();
        std::error_code error;
        fs::remove (partial, error);
    }

    // -- audio side -----------------------------------------------------------------------------
    void prepare (double sampleRate) noexcept
    {
        rate.store (sampleRate > 0.0 ? sampleRate : 48000.0);
        const auto at = now.load();
        if (at == State::recording || at == State::ringing) now.store (State::failed);
    }

    void process (const float* const* out, int numOut, int numFrames) noexcept
    {
        if (now.load (std::memory_order_relaxed) == State::idle) return;
        const cr::SpinLock::ScopedTry guard (lock);
        if (! guard.locked) return;
        auto at = now.load();
        if (at == State::idle || at == State::done || at == State::failed) return;

        int first = 0;
        if (at == State::waiting)
        {
            const auto& time = engine->lastBlockTime();
            if (time.playing && time.ppqPerSample > 0.0)
            {
                // The song begins at beat 0, somewhere in this block.
                const auto played = (std::int64_t) std::llround (time.endPpq / time.ppqPerSample);
                first = (int) std::clamp<std::int64_t> (numFrames - played, 0, numFrames);
                skip = latency.load();
                rung = 0;
                now.store (at = State::recording);
            }
        }
        const bool keeps = at == State::recording || at == State::ringing;
        auto to = written.load (std::memory_order_relaxed);
        if (keeps && to + numFrames - read.load (std::memory_order_acquire) > ringFrames)
        {
            now.store (State::failed);      // the disk cannot keep up
            return;
        }

        float peak = 0.0f;
        for (int i = 0; i < numFrames; ++i)
        {
            float side[2] {};
            for (const auto pair : outputs)
                for (int s = 0; s < 2; ++s)
                    if (const int c = pair * 2 + s; c < numOut && out[c] != nullptr) side[s] += out[c][i];
            peak = std::max ({ peak, std::abs (side[0]), std::abs (side[1]) });
            if (! keeps || i < first) continue;
            if (skip > 0) { --skip; continue; }
            const auto slot = (std::size_t) (to++ & (ringFrames - 1)) * 2;
            ring[slot] = side[0];
            ring[slot + 1] = side[1];
        }
        written.store (to, std::memory_order_release);

        constexpr float silence = 0.0003f;   // -70 dB
        const auto still = peak < silence ? quiet.load() + numFrames : 0;
        quiet.store (still);
        if (at != State::ringing) return;
        rung += numFrames;
        const auto second = rate.load();
        if ((double) still > 1.5 * second || (double) rung > 15.0 * second) now.store (State::done);
    }

private:
    static constexpr std::int64_t ringFrames = 1 << 20;   // 21 s at 48 kHz, 5 s at 192 kHz

    void stopDisk()
    {
        ending.store (true);
        if (disk.joinable()) disk.join();
    }

    void writeOut()
    {
        std::vector<char> bytes;
        for (;;)
        {
            const bool last = ending.load();
            auto from = read.load();
            const auto to = written.load (std::memory_order_acquire);
            while (from < to)
            {
                const auto count = std::min<std::int64_t> (to - from, 16384);
                bytes.clear();
                for (std::int64_t i = 0; i < count; ++i)
                    for (std::size_t s = 0; s < 2; ++s)
                    {
                        const auto value = ring[(std::size_t) ((from + i) & (ringFrames - 1)) * 2 + s];
                        const auto sample = (std::int32_t) std::lround (std::clamp (std::isfinite (value) ? value : 0.0f, -1.0f, 1.0f) * 8388607.0f);
                        for (int shift = 0; shift < 24; shift += 8) bytes.push_back ((char) ((sample >> shift) & 0xff));
                    }
                file.write (bytes.data(), (std::streamsize) bytes.size());
                from += count;
                frames += count;
                read.store (from, std::memory_order_release);
            }
            if (file.fail()) { now.store (State::failed); return; }
            if (last) return;
            std::this_thread::sleep_for (std::chrono::milliseconds (20));
        }
    }

    void header (std::uint32_t dataBytes)
    {
        std::string head;
        const auto put = [&head] (std::uint32_t v, int count) { for (int i = 0; i < count; ++i) head.push_back ((char) ((v >> (8 * i)) & 0xff)); };
        const auto sampleRate = (std::uint32_t) std::lround (rate.load());
        head += "RIFF"; put (36 + dataBytes, 4); head += "WAVEfmt "; put (16, 4);
        put (1, 2); put (2, 2); put (sampleRate, 4); put (sampleRate * 6, 4); put (6, 2); put (24, 2);
        head += "data"; put (dataBytes, 4);
        file.seekp (0);
        file.write (head.data(), (std::streamsize) head.size());
    }

    std::atomic<State> now { State::idle };
    std::atomic<bool> ending { false };
    std::atomic<double> rate { 48000.0 };
    std::atomic<int> latency { 0 };
    std::atomic<std::int64_t> written { 0 }, read { 0 }, quiet { 0 };
    cr::SpinLock lock;
    const perf::PerformanceEngine* engine = nullptr;
    std::vector<int> outputs;
    std::vector<float> ring;
    std::int64_t frames = 0, rung = 0;
    int skip = 0;
    fs::path wanted, partial;
    std::ofstream file;
    std::thread disk;
};

} // namespace conspire::host
