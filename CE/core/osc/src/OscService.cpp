#include "co/OscService.h"
#include "co/Udp.h"

#include "cb/Files.h"
#include "cv/Json.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace co
{
namespace
{
    constexpr std::size_t queueLimit = 4096;       // messages waiting for the main thread
    constexpr std::size_t largestPacket = 65507;   // what one UDP datagram over IPv4 can carry

    std::string text (const cv::Value& q, const char* key)
    {
        auto* v = q.find (key);
        return v != nullptr && v->isString() ? v->asString() : std::string();
    }
    std::string trimmed (std::string s)
    {
        const auto a = s.find_first_not_of (" \t\r\n");
        if (a == std::string::npos) return {};
        return s.substr (a, s.find_last_not_of (" \t\r\n") - a + 1);
    }
    std::string lower (std::string s)
    {
        for (auto& c : s) c = char (std::tolower (static_cast<unsigned char> (c)));
        return s;
    }
    int whole (const cv::Value& q, const char* key, int otherwise)
    {
        auto* v = q.find (key);
        if (v == nullptr || ! v->isNumber()) return otherwise;
        // A script can send any number; one an int cannot hold (or NaN) must not reach the cast.
        const auto d = v->asNumber();
        return d >= -2147483648.0 && d <= 2147483647.0 ? int (d) : otherwise;
    }
    bool flag (const cv::Value& q, const char* key)
    {
        auto* v = q.find (key);
        return v != nullptr && v->isBool() && v->asBool();
    }
    double number (const cv::Value& q, const char* key)
    {
        auto* v = q.find (key);
        return v != nullptr && v->isNumber() ? v->asNumber() : 0.0;
    }
    cv::Array list (const cv::Value& q, const char* key)
    {
        auto* v = q.find (key);
        return v != nullptr && v->isArray() ? v->asArray() : cv::Array();
    }
}

// --- receiving, on a thread of its own ------------------------------------------------------------

struct OscService::Receiver
{
    UdpSocket socket;
    std::thread thread;
    std::atomic<bool> stopping { false };
    std::mutex lock;
    std::deque<cv::Value> queue;
    long long overflow = 0, badPackets = 0;
    std::string firstError;
    bool deliveryPosted = false;
    std::function<void()> wake; // asks the main thread to take what came

    void start()
    {
        thread = std::thread ([this]
        {
            std::vector<std::uint8_t> buffer (largestPacket + 1);
            while (! stopping)
            {
                if (! socket.waitToRead (50)) continue;
                std::string host;
                int fromPort = 0;
                const auto n = socket.read (buffer.data(), largestPacket, host, fromPort);
                if (n <= 0) continue;
                int bad = 0;
                std::string why;
                auto messages = decodePacket (buffer.data(), std::size_t (n), bad, why);
                bool first = false;
                {
                    std::scoped_lock hold (lock);
                    if (bad > 0) { badPackets += bad; if (firstError.empty()) firstError = why; }
                    for (auto& m : messages)
                    {
                        if (queue.size() >= queueLimit) { ++overflow; continue; }
                        m.asObject().set ("from", cv::Value (cv::Object { { "host", host }, { "port", fromPort } }));
                        queue.push_back (std::move (m));
                    }
                    if (! deliveryPosted && (! queue.empty() || bad > 0)) { deliveryPosted = true; first = true; }
                }
                if (first && wake) wake();
            }
        });
    }

    ~Receiver()
    {
        stopping = true;
        socket.close();
        if (thread.joinable()) thread.join();
    }
};

// --- sending, on another ----------------------------------------------------------------------------

struct OscService::Sender
{
    struct Item { std::string host; int port = 0; Bytes packet; };

    UdpSocket socket;
    std::thread thread;
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Item> queue;
    bool busy = false, stopping = false;
    std::atomic<long long> sentCount { 0 }, failedCount { 0 };

    Sender()
    {
        thread = std::thread ([this]
        {
            for (;;)
            {
                Item item;
                {
                    std::unique_lock hold (lock);
                    wake.wait (hold, [this] { return stopping || ! queue.empty(); });
                    if (stopping) return;
                    item = std::move (queue.front());
                    queue.pop_front();
                    busy = true;
                }
                if (socket.write (item.host, item.port, item.packet.data(), item.packet.size())) ++sentCount;
                else ++failedCount;
                std::scoped_lock hold (lock);
                busy = false;
            }
        });
    }

    ~Sender()
    {
        { std::scoped_lock hold (lock); stopping = true; }
        wake.notify_all();
        socket.close();
        if (thread.joinable()) thread.join();
    }

    void push (std::string toHost, int toPort, Bytes packet)
    {
        { std::scoped_lock hold (lock); queue.push_back ({ std::move (toHost), toPort, std::move (packet) }); }
        wake.notify_one();
    }

    bool idle()
    {
        std::scoped_lock hold (lock);
        return queue.empty() && ! busy;
    }
};

// --- the service -----------------------------------------------------------------------------------

OscService::OscService (Post p) : post (std::move (p)) {}

OscService::~OscService()
{
    *alive = false;
    receiver.reset();
    sender.reset();
}

void OscService::reset()
{
    stopListening();
    waitingToListen = false;
    targets.clear();
    waitingForYes.clear();
    asking.clear();
    received = dropped = 0;
    if (sender) sender->sentCount = 0;
    lastError.clear();
}

void OscService::waitUntilSent (int timeoutMs)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds (timeoutMs);
    while (sender && ! sender->idle() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
}

bool OscService::isThisComputer (const std::string& host)
{
    const auto h = lower (trimmed (host));
    if (h == "localhost" || h == "::1") return true;
    // Only a written-out address 127.x.y.z is this computer. A name that merely starts with "127."
    // (127.example.com) is looked up like any other name and can be anywhere, so it must be asked about.
    int parts = 0;
    std::size_t at = 0;
    while (at < h.size())
    {
        std::size_t end = at;
        int value = 0;
        while (end < h.size() && h[end] >= '0' && h[end] <= '9' && end - at < 3) value = value * 10 + (h[end++] - '0');
        if (end == at || value > 255 || (end - at > 1 && h[at] == '0')) return false;
        if (parts == 0 && value != 127) return false;
        ++parts;
        if (end == h.size()) return parts == 4;
        if (h[end] != '.' || parts == 4) return false;
        at = end + 1;
    }
    return false;
}

cv::Value OscService::refused (const std::string& error, const std::string& why)
{
    lastError = error;
    return cv::Value (cv::Object { { "ok", false }, { "error", error }, { "why", why } });
}

cv::Value OscService::status() const
{
    return cv::Value (cv::Object {
        { "listening", receiver != nullptr },
        { "waiting", waitingToListen || ! waitingForYes.empty() },
        { "port", receiver ? cv::Value (port) : cv::Value() },
        { "network", receiver != nullptr && network },
        { "received", received },
        { "sent", sender ? sender->sentCount.load() : 0LL },
        { "dropped", dropped },
        { "error", lastError.empty() ? cv::Value() : cv::Value (lastError) } });
}

bool OscService::openPort (int wanted, bool onNetwork)
{
    auto r = std::make_unique<Receiver>();
    if (! r->socket.isOpen() || ! r->socket.bind (wanted, onNetwork))
        return false;
    std::weak_ptr<bool> stillHere = alive;
    r->wake = [this, stillHere]
    {
        post ([this, stillHere] { if (auto here = stillHere.lock(); here && *here) deliver(); });
    };
    receiver = std::move (r);
    receiver->start();
    port = wanted;
    network = onNetwork;
    return true;
}

void OscService::stopListening()
{
    receiver.reset();
    port = 0;
    network = false;
}

cv::Value OscService::listen (int wanted, bool onNetwork, bool nextFree)
{
    stopListening();
    const auto last = nextFree ? std::min (65535, wanted + 99) : wanted;
    for (int p = wanted; p <= last; ++p)
        if (openPort (p, onNetwork))
        {
            lastError.clear();
            return cv::Value (cv::Object { { "ok", true }, { "port", p } });
        }
    return refused ("portInUse", "port " + std::to_string (wanted) + (nextFree ? " and the 99 after it are" : " is")
                                     + " in use by another program, or another copy of this panel");
}

int OscService::granted (const std::string& key) const
{
    const auto full = panelKey + "|" + key;
    if (auto it = grants.find (full); it != grants.end()) return it->second ? 1 : 0;
    if (! grantsFile.empty())
        if (auto bytes = cb::readFile (grantsFile))
            try
            {
                const auto root = cv::parse (*bytes);
                if (auto* v = root.isObject() ? root.find (full) : nullptr; v != nullptr && v->isBool())
                {
                    grants[full] = v->asBool(); // kept, so the file is not read again for every send
                    return v->asBool() ? 1 : 0;
                }
            }
            catch (...) {} // a damaged file asks again
    return -1;
}

void OscService::remember (const std::string& key, bool yes)
{
    const auto full = panelKey + "|" + key;
    grants[full] = yes;
    if (grantsFile.empty()) return;
    cv::Value root (cv::Object {});
    if (auto bytes = cb::readFile (grantsFile))
        try
        {
            if (auto parsed = cv::parse (*bytes); parsed.isObject())
                root = std::move (parsed);
        }
        catch (...) {} // a damaged file is written afresh
    root.asObject().set (full, yes);
    std::error_code ignored;
    std::filesystem::create_directories (grantsFile.parent_path(), ignored);
    cv::WriteOptions pretty;
    pretty.pretty = true;
    const auto text = cv::write (root, pretty);
    cb::writeFileAtomically (grantsFile, text);
}

void OscService::askOnce (const std::string& key, const std::string& question)
{
    if (asking.count (key) > 0) return;
    asking[key] = true;
    if (! ask)
    {
        // Nobody to ask: a no for now, and not remembered, so a window opened later can ask.
        asking.erase (key);
        answered (key, false);
        return;
    }
    std::weak_ptr<bool> stillHere = alive;
    const bool asked = ask (question, [this, stillHere, key] (bool yes)
    {
        if (auto here = stillHere.lock(); here && *here)
        {
            remember (key, yes);
            asking.erase (key);
            answered (key, yes);
        }
    });
    if (! asked && asking.count (key) > 0)
    {
        asking.erase (key);
        answered (key, false);
    }
}

void OscService::answered (const std::string& key, bool yes)
{
    if (key == "listen" && waitingToListen)
    {
        waitingToListen = false;
        if (yes) listen (wantedListen.port, true, wantedListen.nextFree);
        else lastError = "refusedByUser";
    }
    for (auto it = waitingForYes.begin(); it != waitingForYes.end();)
    {
        if (it->grantKey != key) { ++it; continue; }
        if (yes)
        {
            if (! sender) sender = std::make_unique<Sender>();
            sender->push (it->host, it->port, std::move (it->packet));
        }
        else lastError = "refusedByUser";
        it = waitingForYes.erase (it);
    }
}

bool OscService::resolve (const cv::Value& to, std::string& host, int& toPort, std::string& why) const
{
    if (to.isString())
    {
        const auto t = trimmed (to.asString());
        if (auto it = targets.find (t); it != targets.end())
        {
            host = it->second.first;
            toPort = it->second.second;
            return true;
        }
        const auto colon = t.rfind (':');
        if (colon == std::string::npos || colon == 0) { why = "\"" + t + "\" is not a target's name, nor \"host:port\""; return false; }
        host = trimmed (t.substr (0, colon));
        try { toPort = std::stoi (t.substr (colon + 1)); } catch (...) { toPort = 0; }
    }
    else if (to.isObject())
    {
        host = trimmed (text (to, "host"));
        toPort = whole (to, "port", 0);
    }
    else { why = "there is nowhere to send it"; return false; }
    if (host.empty() || toPort < 1 || toPort > 65535) { why = "a destination needs a host and a port from 1 to 65535"; return false; }
    return true;
}

cv::Value OscService::queueSend (const std::string& host, int toPort, Bytes packet)
{
    if (packet.size() > largestPacket)
        return refused ("tooLarge", "it is larger than one UDP packet carries (64 KB); split it");
    cv::Value o (cv::Object { { "ok", true } });
    if (! isThisComputer (host))
    {
        const auto key = "send|" + lower (host);
        const auto g = granted (key);
        if (g == 0) return refused ("refusedByUser", "the user said no to sending OSC to " + host);
        if (g < 0)
        {
            waitingForYes.push_back ({ key, std::move (packet), host, toPort });
            o.asObject().set ("waiting", true);
            askOnce (key, "This panel wants to send OSC to " + host + ".");
            return o;
        }
    }
    sendToConfiguredOutput (host, toPort, std::move (packet));
    return o;
}

bool OscService::sendToConfiguredOutput (const std::string& host, int toPort, Bytes packet)
{
    if (host.empty() || toPort < 1 || toPort > 65535 || packet.empty() || packet.size() > largestPacket) return false;
    if (! sender) sender = std::make_unique<Sender>();
    sender->push (host, toPort, std::move (packet));
    return true;
}

cv::Value OscService::command (const cv::Value& q)
{
    const auto op = text (q, "op");
    if (const auto panel = text (q, "panel"); ! panel.empty()) panelKey = panel;

    if (op == "status") return status();
    if (op == "reset") { reset(); return cv::Value (true); }
    if (op == "stop")
    {
        const bool was = receiver != nullptr || waitingToListen;
        waitingToListen = false;
        stopListening();
        return cv::Value (was);
    }
    if (op == "listen")
    {
        const auto wanted = whole (q, "port", 8000);
        const bool onNetwork = flag (q, "network");
        const bool nextFree = flag (q, "nextFree");
        if (wanted < 1024 || wanted > 65535) return refused ("badPort", "a port is from 1024 to 65535");
        if (! onNetwork) { waitingToListen = false; return listen (wanted, false, nextFree); }
        const auto g = granted ("listen");
        if (g == 0) return refused ("refusedByUser", "the user said no to receiving OSC from the network");
        if (g > 0) return listen (wanted, true, nextFree);
        stopListening();
        waitingToListen = true;
        wantedListen = { wanted, nextFree };
        askOnce ("listen", "This panel wants to receive OSC from your network on port " + std::to_string (wanted) + ".");
        cv::Value o (cv::Object { { "ok", waitingToListen || receiver != nullptr }, { "waiting", waitingToListen } });
        if (receiver) o.asObject().set ("port", port);
        if (! waitingToListen && ! receiver) o.asObject().set ("error", lastError);
        return o;
    }
    if (op == "target")
    {
        const auto name = text (q, "name");
        const auto host = trimmed (text (q, "host"));
        if (name.empty()) return refused ("badTarget", "a target needs a name");
        if (host.empty()) { targets.erase (name); return cv::Value (cv::Object { { "ok", true } }); }
        const auto toPort = whole (q, "port", 0);
        if (toPort < 1 || toPort > 65535) return refused ("badAddress", "a destination needs a port from 1 to 65535");
        cv::Value o (cv::Object { { "ok", true } });
        if (! isThisComputer (host))
        {
            const auto key = "send|" + lower (host);
            const auto g = granted (key);
            if (g == 0) return refused ("refusedByUser", "the user said no to sending OSC to " + host);
            if (g < 0) { o.asObject().set ("waiting", true); askOnce (key, "This panel wants to send OSC to " + host + "."); }
        }
        targets[name] = { host, toPort };
        return o;
    }
    if (op == "send" || op == "bundle")
    {
        std::string host, why;
        int toPort = 0;
        const auto* to = q.find ("to");
        if (! resolve (to != nullptr ? *to : cv::Value(), host, toPort, why)) return refused ("badAddress", why);
        if (op == "send")
        {
            std::string error;
            auto packet = encodeMessage (text (q, "address"), list (q, "args"), text (q, "types"), error);
            if (! error.empty()) return refused ("badMessage", error);
            return queueSend (host, toPort, std::move (packet));
        }
        std::vector<Bytes> packets;
        for (auto& m : list (q, "messages"))
        {
            std::string error;
            auto packet = encodeMessage (text (m, "address"), list (m, "args"), text (m, "types"), error);
            if (! error.empty()) return refused ("badMessage", "message " + std::to_string (packets.size() + 1) + ": " + error);
            packets.push_back (std::move (packet));
        }
        return queueSend (host, toPort, encodeBundle (packets, number (q, "time")));
    }
    return {};
}

void OscService::deliver()
{
    if (! receiver) return;
    std::deque<cv::Value> arrived;
    {
        std::scoped_lock hold (receiver->lock);
        arrived.swap (receiver->queue);
        dropped += receiver->overflow + receiver->badPackets;
        if (receiver->badPackets > 0) lastError = "badPacket";
        receiver->overflow = 0;
        receiver->badPackets = 0;
        receiver->deliveryPosted = false;
    }
    for (auto& m : arrived)
    {
        ++received;
        if (emit) emit ("oscMessage", m);
        if (! receiver) break; // a script stopped listening on the way
    }
}

} // namespace co
