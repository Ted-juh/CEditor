// PageDelivery.h — MIDI goes to the page only once the page can take it.
//
// Remembered inputs open while the program starts, before the page has loaded and installed
// window.informantReceive (Program.h names it for each program). A batch sent then would vanish without being counted. So nothing is
// taken from the queue until the page says it is listening (its "pageReady" call, made after it
// installs the receiver); until then the queue holds what arrives, and counts what it cannot hold
// as dropped, as it does at any other time.

#pragma once

#include "MessageQueue.h"
#include "Program.h"

#include <string>

namespace moshell
{

class PageDelivery
{
public:
    explicit PageDelivery (MessageQueue& q) : queue (q) {}

    void pageConnected()            { connected = true; }
    bool isConnected() const        { return connected; }

    /** The script that hands the page what is waiting, or an empty string: nothing waiting, or
        the page not listening yet (then the messages stay in the queue). */
    std::string takeScript()
    {
        if (! connected)
            return {};
        auto batch = queue.takeBatch();
        if (batch.empty())
            return {};
        return "window." + program().receiver + "(" + MessageQueue::toJSON (batch) + ")";
    }

private:
    MessageQueue& queue;
    bool connected = false;
};

} // namespace moshell
