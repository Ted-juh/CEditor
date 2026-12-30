#pragma once

#include "AudioFile.h"
#include <cp/PerformanceEngine.h>
#include <cr/RackHost.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// BackingFilePlayer — a song's audio stems, played beside the rack (ported: the old
// BackingFilePlayer node, which the rack's port left to the host: cr::RackHost::BackingPlayer).
//
// The song owns the trim and loop. Disk reads run ahead on one thread of the player's, and each
// stem advances at its original speed, independently of the performance tempo.
//
// Threads. select(), prepare() and release() are the main thread's. process() is the audio
// thread's: it takes `audible` only by trying, and plays nothing for a block it could not take
// it in. The disk thread fills each stem's ring ahead of where the audio thread reads; the two
// meet only through the ring's two counters and the rewind request.
//
// Files are the ones AudioFile.h reads (WAV and AIFF). A stem is brought to the device's rate
// by reading between two frames in a straight line, with nothing to take out what a slower rate
// cannot hold: fine from 44.1 to 48 kHz and back, rough for a 96 kHz stem on a 44.1 kHz device.

namespace conspire::host
{

class BackingFilePlayer final : public cr::RackHost::BackingPlayer
{
public:
    explicit BackingFilePlayer (perf::PerformanceEngine& clock) : engine (clock) {}

    ~BackingFilePlayer() override
    {
        {
            const std::scoped_lock guard (diskGuard);
            stopping = true;
        }
        wake.notify_all();
        if (disk.joinable()) disk.join();
    }

    // Main thread. Build the new stems before replacing the audible set. A failed recall clears
    // the previous song's stems, so they cannot play under the wrong song.
    std::string select (const std::vector<cr::RackHost::BackingFileRegion>& regions) override
    {
        std::vector<std::unique_ptr<Stem>> next;
        for (const auto& region : regions)
        {
            auto stem = std::make_unique<Stem>();
            const auto info = stem->file.open (cb::pathFromUtf8 (region.path));
            if (! info || info->frames <= 0 || info->sampleRate <= 0.0)
                return fail (region, "Cannot read backing file");
            const auto rate = info->sampleRate;
            const auto seconds = (double) info->frames / rate;
            if (! std::isfinite (region.startSeconds) || ! std::isfinite (region.endSeconds)
                || region.startSeconds < 0 || region.startSeconds >= seconds || region.endSeconds < 0)
                return fail (region, "Invalid backing file range");
            const auto first = (std::int64_t) std::llround (region.startSeconds * rate);
            const auto end = region.endSeconds > 0 && region.endSeconds < seconds
                           ? (std::int64_t) std::llround (region.endSeconds * rate) : info->frames;
            if (end <= first) return fail (region, "Empty backing file range");
            stem->first = first;
            stem->length = end - first;
            stem->loop = region.loop;
            stem->fileRate = rate;
            stem->step = rate / outputRate;
            stem->fill();                      // the start is there before the first block asks
            next.push_back (std::move (stem));
        }
        const bool any = ! next.empty();
        swapStems (next);                      // `next` leaves holding the old stems, freed here
        if (any && ! disk.joinable()) disk = std::thread ([this] { readAhead(); });
        wake.notify_all();
        return {};
    }

    void prepare (double rate, int) override
    {
        const std::scoped_lock diskLock (diskGuard);
        const Audible guard (audible, true);
        outputRate = rate > 0.0 ? rate : 44100.0;
        for (auto& stem : stems) stem->step = stem->fileRate / outputRate;
        prepared = true;
    }

    void release() override
    {
        const Audible guard (audible, true);
        prepared = false;
    }

    void process (cr::AudioBlock& audio, cr::MidiEvents&) override
    {
        audio.clear();
        const auto& time = engine.lastBlockTime();
        const Audible guard (audible, false);
        if (! guard.taken || stems.empty() || ! prepared) return;
        if (time.justStarted && time.startPpq == 0)
            for (auto& stem : stems) stem->rewind();
        if (! time.playing) return;
        const int offset = std::clamp (time.leadingSamples, 0, audio.frames());
        const int channels = std::min (2, audio.channels());
        for (auto& stem : stems)
            stem->addTo (audio, channels, offset);
    }

    int outputChannels() const override { return 2; }
    std::string name() const override   { return "Backing files"; }

private:
    /** One stem: its file, the part of it to play, and a ring of frames read ahead. */
    struct Stem
    {
        static constexpr std::uint64_t ringFrames = 65536;   // a power of two; about 1.4 s at 48 kHz
        static constexpr std::uint64_t mask = ringFrames - 1;
        static constexpr int chunk = 8192;

        Stem() : left (ringFrames), right (ringFrames), readLeft (chunk), readRight (chunk) {}

        // -- disk thread (and select(), before the stem is audible) ----------------------------
        /** Reads ahead until the ring is full or the stem has ended. True if it read anything. */
        bool fill()
        {
            // A rewind the audio thread asked for: start again from the stem's first frame. The
            // audio thread leaves the ring alone until `served` says the request is met.
            if (const auto asked = wanted.load(); asked != served.load())
            {
                next = 0;
                ended = false;
                written.store (0);
                consumed.store (0);
                served.store (asked);
            }
            bool any = false;
            while (! ended)
            {
                const auto used = written.load() - consumed.load();
                const auto room = ringFrames - used;
                if (room < (std::uint64_t) chunk) break;
                auto count = (int) std::min<std::int64_t> (chunk, length - next);
                if (count <= 0)
                {
                    if (! loop) { ended = true; break; }
                    next = 0;
                    continue;
                }
                const int got = file.read (first + next, count, readLeft.data(), readRight.data());
                if (got <= 0) { ended = true; break; }   // a file that went away plays out as silence
                const auto at = written.load();
                for (int i = 0; i < got; ++i)
                {
                    left[(std::size_t) ((at + (std::uint64_t) i) & mask)] = readLeft[(std::size_t) i];
                    right[(std::size_t) ((at + (std::uint64_t) i) & mask)] = readRight[(std::size_t) i];
                }
                written.store (at + (std::uint64_t) got);
                next += got;
                any = true;
            }
            return any;
        }

        // -- audio thread --------------------------------------------------------------------
        void rewind() noexcept
        {
            // Nothing played since the stem was last at its start: it is there already.
            if (wanted.load() == served.load() && consumed.load() == 0 && fraction == 0.0) return;
            fraction = 0.0;
            wanted.fetch_add (1);
        }

        void addTo (cr::AudioBlock& audio, int channels, int offset) noexcept
        {
            if (wanted.load() != served.load()) return;      // the rewind has not been read yet
            auto at = consumed.load();
            const auto end = written.load();
            auto* outLeft = audio.channel (0);
            auto* outRight = channels > 1 ? audio.channel (1) : nullptr;
            for (int n = offset; n < audio.frames(); ++n)
            {
                if (at + 1 >= end) break;                    // read up to: silence until there is more
                const auto a = (std::size_t) (at & mask), b = (std::size_t) ((at + 1) & mask);
                const auto mix = (float) fraction;
                outLeft[n] += left[a] + mix * (left[b] - left[a]);
                if (outRight != nullptr) outRight[n] += right[a] + mix * (right[b] - right[a]);
                fraction += step;
                const auto whole = (std::uint64_t) fraction;
                fraction -= (double) whole;
                at = std::min (at + whole, end);
            }
            consumed.store (at);
        }

        audiofile::Stream file;
        std::int64_t first = 0, length = 0;    // the region, in the file's frames
        bool loop = false;
        double fileRate = 44100.0;
        double step = 1.0;                     // file frames per output frame
        std::vector<float> left, right;        // the ring
        std::vector<float> readLeft, readRight;
        std::atomic<std::uint64_t> written { 0 }, consumed { 0 };   // frames, since the last rewind
        std::atomic<std::uint32_t> wanted { 0 }, served { 0 };      // rewinds asked for and done
        std::int64_t next = 0;                 // disk thread: the region's next frame to read
        bool ended = false;                    // disk thread: nothing more to read
        double fraction = 0.0;                 // audio thread: how far between two frames
    };

    /** `audible` guards the stems against the audio thread: taken for sure by the main thread,
        only tried by the audio thread. */
    struct Audible
    {
        Audible (std::atomic_flag& flagToTake, bool wait) noexcept : flag (flagToTake)
        {
            if (wait) { while (flag.test_and_set (std::memory_order_acquire)) std::this_thread::yield(); taken = true; }
            else taken = ! flag.test_and_set (std::memory_order_acquire);
        }
        ~Audible() { if (taken) flag.clear (std::memory_order_release); }
        std::atomic_flag& flag;
        bool taken = false;
    };

    void swapStems (std::vector<std::unique_ptr<Stem>>& next)
    {
        const std::scoped_lock diskLock (diskGuard);
        const Audible guard (audible, true);
        stems.swap (next);
    }

    std::string fail (const cr::RackHost::BackingFileRegion& region, const std::string& reason)
    {
        std::vector<std::unique_ptr<Stem>> empty;
        swapStems (empty);
        return reason + ": " + pathText (cb::pathFromUtf8 (region.path).filename());
    }

    void readAhead()
    {
        std::unique_lock lock (diskGuard);
        while (! stopping)
        {
            bool any = false;
            for (auto& stem : stems) any = stem->fill() || any;
            // Nothing to read: look again shortly (the audio thread cannot wake this thread),
            // or at once when select() says there are new stems.
            if (! any) wake.wait_for (lock, std::chrono::milliseconds (stems.empty() ? 250 : 5));
        }
    }

    perf::PerformanceEngine& engine;
    std::mutex diskGuard;                      // the stems, against the disk thread
    std::atomic_flag audible;                  // the stems, against the audio thread
    std::condition_variable wake;
    std::thread disk;
    bool stopping = false;
    std::vector<std::unique_ptr<Stem>> stems;
    double outputRate = 44100.0;
    bool prepared = false;
};

} // namespace conspire::host
