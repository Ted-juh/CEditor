#pragma once
#include <clap/clap.h>
#include <cv/Json.h>
#include <atomic>
#include <cmath>

namespace baked
{
struct Position
{
    bool valid {}, playing {}, recording {}, hasBeats {};
    double bpm {}, beats {};
    int numerator {}, denominator {};

    static Position from (const clap_event_transport_t* event)
    {
        Position p;
        if (!event) return p;
        p.valid = true;
        p.playing = event->flags & CLAP_TRANSPORT_IS_PLAYING;
        p.recording = event->flags & CLAP_TRANSPORT_IS_RECORDING;
        if ((event->flags & CLAP_TRANSPORT_HAS_TEMPO) && std::isfinite (event->tempo) && event->tempo > 0)
            p.bpm = event->tempo;
        p.hasBeats = event->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
        if (p.hasBeats) p.beats = double (event->song_pos_beats) / CLAP_BEATTIME_FACTOR;
        if ((event->flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE) && event->tsig_num && event->tsig_denom)
        {
            p.numerator = event->tsig_num;
            p.denominator = event->tsig_denom;
        }
        return p;
    }

    bool operator== (const Position&) const = default;

    cv::Value page() const
    {
        cv::Object data;
        data.set ("isPlaying", playing);
        data.set ("isRecording", recording);
        if (bpm) data.set ("bpm", bpm);
        if (hasBeats) data.set ("ppqPosition", beats);
        if (numerator)
        {
            data.set ("timeSigNumerator", numerator);
            data.set ("timeSigDenominator", denominator);
        }
        return data;
    }
};

// Single audio writer and main-thread reader each own a slot. Only the
// middle slot changes hands. A slow reader gets the latest complete block.
struct Transport
{
    static constexpr unsigned dirty = 4;
    static_assert (std::atomic<unsigned>::is_always_lock_free);
    Position slots[3], notified;
    unsigned back = 0, front = 2;
    std::atomic<unsigned> middle { 1 };
    double interval = 1600, elapsed = 0;

    bool publish (Position p, unsigned frames) noexcept
    {
        slots[back] = p;
        back = middle.exchange (back | dirty) & ~dirty;
        elapsed += frames;
        if (p == notified) return false;
        auto previous = notified;
        previous.beats = p.beats;
        if (previous == p && elapsed < interval && std::floor (p.beats) == std::floor (notified.beats))
            return false;
        notified = p;
        elapsed = 0;
        return true;
    }

    Position read() noexcept
    {
        if (middle.load() & dirty) front = middle.exchange (front) & ~dirty;
        return slots[front];
    }
};
}
