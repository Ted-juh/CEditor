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
#include <utility>
#include <vector>

// BackingFilePlayer — a song's audio stems, played beside the rack (ported: the old
// BackingFilePlayer node, which the rack's port left to the host: cr::RackHost::BackingPlayer).
//
// The song owns the trim and loop. Disk reads run ahead on one thread of the player's, and each
// stem advances at its original speed, independently of the performance tempo.
//
// Where the stems are. The player counts one position for all its stems, in the device's frames
// since the stems' start, and every stem reads its file where that position says. The position
// follows the transport: it runs while the transport plays, goes back to the start when the
// transport starts from its top (Play, also while playing), and moves with the playhead when the
// playhead jumps (a block that does not start where the one before ended), by the jump's length
// at the tempo of the moment. Continue carries on where the stems stopped, as before.
//
// A jump is exact at one tempo only. The stems run at their own speed whatever the tempo, so
// after a tempo change in the middle of a song a beat is no longer at the same moment of the
// stems as it was. A jump does not know that: it moves the stems by the time the jump's beats
// take at the tempo it happens at. In a song with one tempo that is the right place; after a
// tempo change the stems land as far off as the two tempos differ over the part played before
// the change. Play from the top always puts them right again.
//
// Threads. select(), prepare() and release() are the main thread's. process() is the audio
// thread's: it takes `audible` only by trying, and plays nothing for a block it could not take
// it in (the main thread is in one of those three). Such a block is still counted: its frames
// are added to the position with the next block that gets `audible`, so the stems go on in
// place with the transport and that block is not read as a jump. The disk thread fills each stem's ring ahead of where the audio thread reads. A jump is
// one request for all the stems (`wanted`), met for all of them at once (`served`), so they come
// back together; until then the block is silent, and the position goes on counting, so the stems
// come back where the transport is by then and not where it was. A stem the disk could not keep
// up with is silent for what is missing and joins in again at the position, not behind it.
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
        const auto before = outputRate;
        outputRate = rate > 0.0 ? rate : 44100.0;
        for (auto& stem : stems) stem->step = stem->fileRate / outputRate;
        // The position is in the device's frames: keep it at the same moment of the stems.
        position = (std::int64_t) std::llround ((double) position * outputRate / before);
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
        const int offset = std::clamp (time.leadingSamples, 0, audio.frames());
        const int count = audio.frames() - offset;
        const Audible guard (audible, false);
        if (! guard.taken)
        {
            // The main thread has the stems for a moment. Nothing of theirs may be read here,
            // the position included, so what this block would have done to it is kept in
            // `owed` and done by the next block that gets them.
            if (time.playing)
            {
                follow (time, owed);
                owed.frames += count;
            }
            return;
        }
        if (stems.empty() || ! prepared) return;
        if (! time.playing) return;

        if (! placed)
        {
            placed = true;                     // new stems play from their start, where select() left them
            owed = {};                         // and what was owed was the stems' before them
            expectedPpq = time.startPpq;
        }
        // Where this block starts: on from the last one, past the blocks that were not played,
        // and as far as the playhead went if it is not where the last block left it.
        auto move = std::exchange (owed, {});
        follow (time, move);
        const auto to = std::max<std::int64_t> (0, (move.fromTop ? 0 : position) + move.frames);
        if (move.jumped) seek (to);
        else position = to;

        // Asked once for the whole block and all the stems: a jump the disk thread meets
        // half-way through this block starts every stem with the next one.
        if (wanted.load() == served.load())
        {
            const int channels = std::min (2, audio.channels());
            for (auto& stem : stems)
                stem->addTo (audio, channels, offset, position);
            played = played || count > 0;
        }
        position += count;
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

        Stem() : left (ringFrames), right (ringFrames), readLeft (chunk), readRight (chunk),
                 heldLeft (chunk), heldRight (chunk) {}

        // -- disk thread (and select(), before the stem is audible) ----------------------------
        /** Starts the ring again at a frame of the stem. `begin` goes first: the audio thread
            reads `written` and then `begin`, so it never sees the new end with the old start. */
        void moveTo (std::int64_t frame)
        {
            next = frame;
            ended = false;
            begin.store (frame);
            written.store (frame);
        }

        /** Reads ahead until the ring is full or the stem has ended, or for `most` chunks. True
            if it read anything. */
        bool fill (int most = 1 << 30)
        {
            // The audio thread has got past what was read (a slow disk): read on from where it
            // is, not from where the reading was, or the stem would stay that far behind.
            if (const auto at = needed.load(); at > written.load()) moveTo (at);
            bool any = false;
            while (! ended && most-- > 0)
            {
                const auto kept = std::max (needed.load(), begin.load());
                const auto room = (std::int64_t) ringFrames - (written.load() - kept);
                if (room < (std::int64_t) chunk) break;
                // `next` counts on through a loop's repeats; a stem that does not loop ends.
                if (! loop && next >= length) { ended = true; break; }
                const auto within = loop ? next % length : next;
                int got = 0;
                if (loop && length <= (std::int64_t) chunk)
                {
                    // A loop a chunk long or less is read once and repeated from memory; read a
                    // piece at a time, a loop of a few frames would be a seek for each repeat.
                    if (! held)
                    {
                        if (file.read (first, (int) length, heldLeft.data(), heldRight.data()) < (int) length)
                        { ended = true; break; }
                        held = true;
                    }
                    got = chunk;
                    for (int i = 0; i < got; ++i)
                    {
                        const auto from = (std::size_t) ((within + i) % length);
                        readLeft[(std::size_t) i] = heldLeft[from];
                        readRight[(std::size_t) i] = heldRight[from];
                    }
                }
                else
                {
                    const auto count = (int) std::min<std::int64_t> (chunk, length - within);
                    got = file.read (first + within, count, readLeft.data(), readRight.data());
                    if (got <= 0) { ended = true; break; }   // a file that went away plays out as silence
                }
                const auto at = written.load();
                for (int i = 0; i < got; ++i)
                {
                    left[(std::size_t) ((std::uint64_t) (at + i) & mask)] = readLeft[(std::size_t) i];
                    right[(std::size_t) ((std::uint64_t) (at + i) & mask)] = readRight[(std::size_t) i];
                }
                written.store (at + got);
                next += got;
                any = true;
            }
            return any;
        }

        // -- audio thread --------------------------------------------------------------------
        /** Adds the stem to the block from `offset` on, the first of those frames being the
            player's frame `position`. Where the ring does not hold a frame, that frame is silent. */
        void addTo (cr::AudioBlock& audio, int channels, int offset, std::int64_t position) noexcept
        {
            const auto end = written.load();                 // before `begin`: see moveTo()
            const auto start = begin.load();
            auto* outLeft = audio.channel (0);
            auto* outRight = channels > 1 ? audio.channel (1) : nullptr;
            auto at = (std::int64_t) 0;
            for (int n = offset; n < audio.frames(); ++n)
            {
                const auto where = (double) (position + (n - offset)) * step;
                at = (std::int64_t) where;
                if (at < start || at >= end) continue;
                // The frame after the last of a stem that does not loop is silence; any other
                // frame not read yet leaves this one out.
                const bool last = ! loop && at + 1 >= length;
                if (! last && at + 1 >= end) continue;
                const auto a = (std::size_t) ((std::uint64_t) at & mask), b = (std::size_t) ((std::uint64_t) (at + 1) & mask);
                const auto mix = (float) (where - (double) at);
                const auto nextLeft = last ? 0.0f : left[b], nextRight = last ? 0.0f : right[b];
                outLeft[n] += left[a] + mix * (nextLeft - left[a]);
                if (outRight != nullptr) outRight[n] += right[a] + mix * (nextRight - right[a]);
            }
            // What the next block starts with: the disk thread keeps everything from here on.
            needed.store ((std::int64_t) ((double) (position + (audio.frames() - offset)) * step));
        }

        audiofile::Stream file;
        std::int64_t first = 0, length = 0;    // the region, in the file's frames
        bool loop = false;
        double fileRate = 44100.0;
        double step = 1.0;                     // file frames per output frame
        std::vector<float> left, right;        // the ring
        std::vector<float> readLeft, readRight;
        std::vector<float> heldLeft, heldRight; // a short loop, whole (see fill())
        bool held = false;
        // Frames of the stem, counted from the region's start and on through a loop's repeats.
        // The ring holds begin..written; the audio thread wants `needed` and after.
        std::atomic<std::int64_t> begin { 0 }, written { 0 }, needed { 0 };
        std::int64_t next = 0;                 // disk thread: the next frame to read
        bool ended = false;                    // disk thread: nothing more to read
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
        // The new stems are at their start, read from there, and owe no jump.
        position = 0;
        placed = played = false;
        served.store (wanted.load());
    }

    /** What a block does to the position before it plays: go back to the stems' start or not,
        then go on so many frames; `jumped` when the disk thread has to read somewhere else. */
    struct Move
    {
        std::int64_t frames = 0;
        bool fromTop = false, jumped = false;
    };

    /** Audio thread, with or without `audible`: adds to `move` what the playhead did between
        the last playing block's end and this block's start, and notes where this block ends. */
    void follow (const perf::Transport::BlockTime& time, Move& move) noexcept
    {
        if (const auto moved = time.startPpq - expectedPpq; std::abs (moved) > 1.0e-9)
        {
            // The playhead is not where the last block left it. The top is the stems' start;
            // anywhere else is as far from here as the playhead went.
            const auto frames = time.ppqPerSample > 0.0 ? moved / time.ppqPerSample : 0.0;
            if (time.startPpq <= 0.0) move = { 0, true, true };
            else if (std::abs (frames) >= (double) smallestJump)
            {
                move.frames += (std::int64_t) std::llround (frames);
                move.jumped = true;
            }
        }
        expectedPpq = time.endPpq;
    }

    /** Audio thread: all the stems to one frame of the player's, together. */
    void seek (std::int64_t frame) noexcept
    {
        // Nothing played since the stems were last put at their start: they are there already.
        const bool there = frame == 0 && position == 0 && ! played && wanted.load() == served.load();
        position = frame;
        if (there) return;
        played = false;
        target.store (frame);
        wanted.fetch_add (1);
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
            // A jump the audio thread asked for: every stem to its frame and the first of it
            // read, and only then `served`, so the audio thread takes them all up in one block.
            if (const auto asked = wanted.load(); asked != served.load())
            {
                const auto frame = target.load();
                for (auto& stem : stems)
                {
                    const auto at = (std::int64_t) ((double) frame * stem->step);
                    stem->needed.store (at);
                    stem->moveTo (at);
                }
                for (auto& stem : stems) stem->fill (4);
                served.store (asked);
                any = true;
            }
            for (auto& stem : stems) any = stem->fill() || any;
            // Nothing to read: look again shortly (the audio thread cannot wake this thread),
            // or at once when select() says there are new stems.
            if (! any) wake.wait_for (lock, std::chrono::milliseconds (stems.empty() ? 250 : 2));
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

    // A jump shorter than this many frames is left alone: a playhead that follows a host or an
    // outside clock can land a little off where the last block ended, block after block.
    static constexpr std::int64_t smallestJump = 64;
    // Audio thread (the main thread too, holding `audible`): where the stems are, in output
    // frames since their start; whether these stems have had a playing block; whether anything
    // was played since the last jump.
    std::int64_t position = 0;
    bool placed = false, played = false;
    // Audio thread only, never the main thread's: where the transport's last playing block
    // ended, and what the blocks that could not take `audible` left to do to the position.
    double expectedPpq = 0.0;
    Move owed;
    // A jump: the frame to go to, how many were asked for and how many the disk thread has met.
    std::atomic<std::int64_t> target { 0 };
    std::atomic<std::uint32_t> wanted { 0 }, served { 0 };
};

} // namespace conspire::host
