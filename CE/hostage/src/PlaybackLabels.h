#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace conspire::host
{
// One lazy reader per playing proxy. Each parameter has at most one queued
// request, always for its newest value. No lock is held across worker IPC.
class PlaybackLabels
{
public:
    using Lookup = std::function<std::string (int, float, int)>;
    explicit PlaybackLabels (Lookup lookup) : fetch (std::move (lookup)) {}
    ~PlaybackLabels() { stop(); }

    void stop()
    {
        {
            const std::scoped_lock lock (mutex);
            stopped = true;
        }
        wake.notify_one();
        if (reader.joinable()) reader.join();
    }

    bool tracking (int index, float value)
    {
        const std::scoped_lock lock (mutex);
        auto it = labels.find (index);
        return it != labels.end() && it->second.length > 0 && it->second.value == value;
    }

    std::string request (int index, float value, int length, bool priority = false)
    {
        const std::scoped_lock lock (mutex);
        auto& entry = labels[index];
        if (! stopped && (entry.value != value || entry.length < length))
        {
            entry.misses = 0;
            if (priority)
            {
                if (entry.queued) std::erase (pending, index);
                pending.push_front (index);
            }
            else if (! entry.queued) pending.push_back (index);
            entry.queued = true;
            entry.value = value;
            entry.length = length;
            if (! reader.joinable()) reader = std::thread ([this] { run(); });
            wake.notify_one();
        }
        return entry.text;
    }

    std::string remember (int index, const std::string& answer)
    {
        const std::scoped_lock lock (mutex);
        auto& entry = labels[index];
        if (! answer.empty())
        {
            entry.text = answer;
            entry.length = 0; // invalidate any older playback lookup
        }
        return entry.text;
    }

    std::set<int> takeReady()
    {
        std::set<int> result;
        const std::scoped_lock lock (mutex);
        result.swap (ready);
        return result;
    }

private:
    struct Entry
    {
        float value = 0;
        int length = 0;
        bool queued = false;
        int misses = 0;
        std::string text;
    };

    void run()
    {
        std::unique_lock lock (mutex);
        for (;;)
        {
            wake.wait (lock, [this] { return stopped || ! pending.empty(); });
            if (stopped) return;
            const auto index = pending.front();
            pending.pop_front();
            auto& entry = labels[index];
            entry.queued = false;
            const auto value = entry.value;
            const auto length = entry.length;
            if (length == 0) continue;
            lock.unlock();
            std::string answer;
            try { answer = fetch (index, value, length); } catch (...) {}
            lock.lock();
            if (entry.length == 0) continue;
            if (answer.empty())
            {
                // The last point may never get another UI tick. Retry it in
                // the background, yielding immediately to a new request.
                if (! entry.queued && ++entry.misses <= 12)
                {
                    wake.wait_for (lock, std::chrono::milliseconds (std::min (400, 50 * entry.misses)),
                                   [this] { return stopped || ! pending.empty(); });
                    if (! stopped && ! entry.queued && entry.length > 0)
                    {
                        pending.push_back (index);
                        entry.queued = true;
                    }
                }
                else if (! entry.queued) entry.length = 0;
                continue;
            }
            // During continuous playback the next tick will read this answer.
            // A stopped lane also needs a final notification for its last point.
            if (answer != entry.text && ! entry.queued) ready.insert (index);
            entry.text = std::move (answer);
        }
    }

    Lookup fetch;
    std::mutex mutex;
    std::condition_variable wake;
    std::thread reader;
    std::map<int, Entry> labels;
    std::deque<int> pending;
    std::set<int> ready;
    bool stopped = false;
};
}
