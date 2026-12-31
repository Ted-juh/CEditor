// MessageQueue.h — incoming MIDI, handed from the MIDI threads to the page in batches.
//
// The MIDI backend calls back on a MIDI thread. The page can only be told
// things on the message thread. So each callback appends here under a lock, and a timer on the
// message thread takes everything waiting (takeBatch) and sends it as one JSON array. MIDI is a
// few thousand messages a second at most, so a plain mutex is enough; the cap keeps a flood from
// growing memory while the window is busy, and says how much it dropped.
//
// Clock (F8) and Active Sensing (FE) are left out by default, as CONspire's own monitor does: a
// synth that sends Active Sensing sends it three times a second for ever, and a clock 96 times a
// beat. Each is a switch (setShowClock, setShowActiveSensing).

#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace informant
{

struct ReceivedMessage
{
    int portId = 0;                 // which open port it came from (MidiInputs' id)
    double millis = 0.0;            // since the queue was made
    std::vector<uint8_t> bytes;     // at most maxBytesKept; totalBytes says how many there were
    std::size_t totalBytes = 0;
    uint64_t capture = 0;
};

class MessageQueue
{
public:
    static constexpr std::size_t maxWaiting = 20000;   // messages held between two batches
    static constexpr std::size_t maxBytesKept = 1024;  // of one message; a SysEx dump says its length

    static constexpr std::size_t maxPatch = 1024 * 1024 - 1;  // bridge arrays must be smaller than 1 MiB

    // Long dumps stay native. An evicted ID never resolves to a different patch.
    std::vector<uint8_t> captured (uint64_t id) const
    {
        std::lock_guard lock (mutex);
        for (auto& entry : captures)
            if (entry.first == id)
                return entry.second;
        return {};
    }

    MessageQueue() : start (std::chrono::steady_clock::now()) {}

    // Use the same clock and tenth-millisecond resolution as the incoming JSON timestamps.
    double timestamp (std::chrono::steady_clock::time_point when) const
    {
        const auto ms = std::chrono::duration<double, std::milli> (when - start).count();
        return static_cast<long long> (ms * 10.0 + 0.5) / 10.0;
    }

    void setShowClock (bool show)           { std::lock_guard lock (mutex); showClock = show; }
    void setShowActiveSensing (bool show)   { std::lock_guard lock (mutex); showActiveSensing = show; }
    bool getShowClock() const               { std::lock_guard lock (mutex); return showClock; }
    bool getShowActiveSensing() const       { std::lock_guard lock (mutex); return showActiveSensing; }

    // A borrowed buffer must be copied before it can outlive its caller.
    bool push (int portId, std::span<const uint8_t> bytes)
    {
        return push (portId, std::vector<uint8_t> (bytes.begin(), bytes.end()));
    }

    /** Called from a MIDI thread. Returns false if the message was filtered out or dropped. */
    bool push (int portId, std::vector<uint8_t>&& bytes)
    {
        if (bytes.empty())
            return false;

        const auto now = std::chrono::steady_clock::now();
        std::lock_guard lock (mutex);

        if (bytes.size() == 1 && ((bytes[0] == 0xF8 && ! showClock) || (bytes[0] == 0xFE && ! showActiveSensing)))
            return false;

        if (waiting.size() >= maxWaiting)
        {
            ++dropped;
            return false;
        }

        ReceivedMessage m;
        m.portId = portId;
        m.millis = std::chrono::duration<double, std::milli> (now - start).count();
        m.totalBytes = bytes.size();
        if (bytes.size() <= maxBytesKept)
            m.bytes = std::move (bytes);
        else
            m.bytes.assign (bytes.begin(), bytes.begin() + maxBytesKept);
        if (m.totalBytes > maxBytesKept && bytes.size() <= maxPatch && bytes.front() == 0xf0 && bytes.back() == 0xf7)
        {
            while (retained + bytes.size() > 8 * maxPatch || captures.size() >= 128)
            {
                retained -= captures.front().second.size();
                captures.pop_front();
            }
            m.capture = ++nextCapture;
            retained += bytes.size();
            captures.emplace_back (m.capture, std::move (bytes));
        }
        waiting.push_back (std::move (m));
        return true;
    }

    struct Batch
    {
        std::vector<ReceivedMessage> messages;
        std::size_t dropped = 0;
        bool empty() const { return messages.empty() && dropped == 0; }
    };

    /** Called on the message thread: everything waiting, and how many were dropped since last time. */
    Batch takeBatch()
    {
        Batch batch;
        std::lock_guard lock (mutex);
        batch.messages.swap (waiting);
        batch.dropped = dropped;
        dropped = 0;
        return batch;
    }

    /** The oldest of what is waiting, up to so many messages and so many bytes of them (always
        one message, whatever its size); the rest waits for the next call. A full queue of long
        messages taken at once is about 60 MB of script for the page to read in one go. */
    Batch takeBatch (std::size_t mostMessages, std::size_t mostBytes)
    {
        Batch batch;
        std::lock_guard lock (mutex);
        std::size_t count = 0, bytes = 0;
        while (count < waiting.size() && count < mostMessages
               && (count == 0 || bytes + waiting[count].bytes.size() <= mostBytes))
            bytes += waiting[count++].bytes.size();
        if (count == waiting.size())
            batch.messages.swap (waiting);
        else
        {
            const auto end = waiting.begin() + static_cast<std::ptrdiff_t> (count);
            batch.messages.assign (std::make_move_iterator (waiting.begin()), std::make_move_iterator (end));
            waiting.erase (waiting.begin(), end);
        }
        batch.dropped = dropped;
        dropped = 0;
        return batch;
    }

    /** The batch as the page reads it:
        {"messages":[{"port":1,"t":12.5,"hex":"90 3C 64","length":3}, ...],"dropped":0} */
    static std::string toJSON (const Batch& batch)
    {
        static constexpr char digits[] = "0123456789ABCDEF";
        std::string out;
        out.reserve (64 + batch.messages.size() * 48);
        out += "{\"messages\":[";

        for (std::size_t i = 0; i < batch.messages.size(); ++i)
        {
            const auto& m = batch.messages[i];
            if (i > 0) out += ',';
            out += "{\"port\":" + std::to_string (m.portId);
            out += ",\"t\":" + formatMillis (m.millis);
            out += ",\"hex\":\"";
            for (std::size_t b = 0; b < m.bytes.size(); ++b)
            {
                if (b > 0) out += ' ';
                out += digits[m.bytes[b] >> 4];
                out += digits[m.bytes[b] & 15];
            }
            out += "\",\"length\":" + std::to_string (m.totalBytes);
            if (m.capture != 0)
                out += ",\"capture\":" + std::to_string (m.capture);
            out += '}';
        }

        out += "],\"dropped\":" + std::to_string (batch.dropped) + "}";
        return out;
    }

private:
    static std::string formatMillis (double ms)
    {
        // One decimal is a tenth of a millisecond, finer than any MIDI cable delivers.
        auto tenths = static_cast<long long> (ms * 10.0 + 0.5);
        return std::to_string (tenths / 10) + "." + std::to_string (tenths % 10);
    }

    const std::chrono::steady_clock::time_point start;
    mutable std::mutex mutex;
    std::deque<std::pair<uint64_t, std::vector<uint8_t>>> captures;
    std::size_t retained = 0;
    uint64_t nextCapture = 0;
    std::vector<ReceivedMessage> waiting;
    std::size_t dropped = 0;
    bool showClock = false, showActiveSensing = false;
};

} // namespace informant
