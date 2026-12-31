// PageDelivery.h — MIDI goes to the page only once the page can take it.
//
// Remembered inputs open while the program starts, before the page has loaded and installed
// window.informantReceive. A batch sent then would vanish without being counted. So nothing is
// taken from the queue until the page says it is listening (its "pageReady" call, made after it
// installs the receiver); until then the queue holds what arrives, and counts what it cannot hold
// as dropped, as it does at any other time.

#pragma once

#include "MessageQueue.h"

#include <cstddef>
#include <string>

namespace informant
{

class PageDelivery
{
public:
    explicit PageDelivery (MessageQueue& q) : queue (q) {}

    // One script's worth: what is left in the queue goes with the next call, a moment later.
    static constexpr std::size_t mostMessages = 2000;
    static constexpr std::size_t mostBytes = 256 * 1024;

    void pageConnected()            { connected = true; }
    bool isConnected() const        { return connected; }

    /** The script that hands the page what is waiting, or an empty string: nothing waiting, or
        the page not listening yet (then the messages stay in the queue). */
    std::string takeScript()
    {
        if (! connected)
            return {};
        auto batch = queue.takeBatch (mostMessages, mostBytes);
        if (batch.empty())
            return {};
        return "window.informantReceive(" + MessageQueue::toJSON (batch) + ")";
    }

private:
    MessageQueue& queue;
    bool connected = false;
};

} // namespace informant
