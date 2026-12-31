// TempoSync.cpp — HoSTage keeps tempo and beat with other music apps on the local network, our own
// code throughout. It speaks the protocol described in CLEAN-ROOM/link-protocol.md on the hub
// (Codex, 2026-12-29), which was learned only from captured packets and a peer run as a black box;
// this file was written from that description and those captures, and from nothing else.
//
// One thread owns the network: it announces this peer four times a second on every IPv4
// interface, answers announcements, measures other peers' clocks, joins the oldest session it
// finds, adopts the newest timeline in its session, and forgets peers that go quiet. The audio
// thread only reads a snapshot under a try-lock, and leaves its own changes for the network thread.
//
// Session time is this computer's clock plus `sessionOffset`. A session's age is how much session
// time has passed; when two meet, the younger one joins the older one.

#include "TempoSync.h"
#include "TempoWire.h"

#include <cp/LinkSession.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <winsock2.h>
 #include <ws2tcpip.h>
 #include <iphlpapi.h>
 using SocketHandle = SOCKET;
 static constexpr SocketHandle noSocket = INVALID_SOCKET;
 static void closeSocket (SocketHandle s) { closesocket (s); }
 using PollEntry = WSAPOLLFD;
 static int pollSockets (PollEntry* entries, std::size_t count, int ms) { return WSAPoll (entries, static_cast<ULONG> (count), ms); }
#else
 #include <arpa/inet.h>
 #include <fcntl.h>
 #include <ifaddrs.h>
 #include <net/if.h>
 #include <netinet/in.h>
 #include <poll.h>
 #include <sys/socket.h>
 #include <unistd.h>
 using SocketHandle = int;
 static constexpr SocketHandle noSocket = -1;
 static void closeSocket (SocketHandle s) { ::close (s); }
 using PollEntry = pollfd;
 static int pollSockets (PollEntry* entries, std::size_t count, int ms) { return ::poll (entries, static_cast<nfds_t> (count), ms); }
#endif

namespace conspire::tempo
{
namespace
{
constexpr std::uint32_t groupAddress = (224u << 24) | (76u << 16) | (78u << 8) | 75u; // 224.76.78.75
constexpr std::uint16_t groupPort = 20808;
constexpr int lifetimeSeconds = 5;
// What is taken from a peer is held to what a real one sends. Anything on the network can
// send a discovery message: a beat of one microsecond would set the tempo to sixty million, a time
// at the far end of 64 bits would overflow the beat arithmetic, and made-up peer ids, each asking
// to be kept for four minutes, would fill the table without end.
constexpr std::int64_t shortestPeriodUs = 60000000 / 999; // 999 beats a minute
constexpr std::int64_t longestPeriodUs = 60000000 / 20;   // 20 beats a minute
constexpr std::int64_t furthestTime = std::int64_t (1) << 60; // microseconds or millionths of a beat, either way from zero
constexpr int longestLifetimeSeconds = 60;
constexpr std::size_t mostPeers = 64;

bool withinTime (std::int64_t value) { return value > -furthestTime && value < furthestTime; }
constexpr auto announceEvery = std::chrono::milliseconds (250);
constexpr int measureRounds = 50;
constexpr auto measureGap = std::chrono::milliseconds (4);
constexpr auto measureGiveUp = std::chrono::milliseconds (1500);
constexpr auto retryAfterSilence = std::chrono::seconds (2);

std::chrono::milliseconds remeasureEvery() { return std::chrono::milliseconds (testing::remeasureMs.load()); }

std::int64_t hostMicros()
{
    using namespace std::chrono;
    return duration_cast<microseconds> (steady_clock::now().time_since_epoch()).count();
}

Id randomId()
{
    // Printable, as the captured IDs were.
    static constexpr char letters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::random_device device;
    std::mt19937 random (device());
    std::uniform_int_distribution<int> pick (0, sizeof (letters) - 2);
    Id id {};
    for (auto& byte : id) byte = static_cast<std::uint8_t> (letters[pick (random)]);
    return id;
}

sockaddr_in socketAddress (std::uint32_t address, std::uint16_t port)
{
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl (address);
    a.sin_port = htons (port);
    return a;
}

struct Socket
{
    SocketHandle handle = noSocket;

    Socket() = default;
    Socket (const Socket&) = delete;
    Socket& operator= (const Socket&) = delete;
    Socket (Socket&& other) noexcept : handle (std::exchange (other.handle, noSocket)) {}
    ~Socket() { if (handle != noSocket) closeSocket (handle); }

    bool open (std::uint32_t address, std::uint16_t port, bool shared)
    {
        handle = ::socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (handle == noSocket) return false;
        if (shared)
        {
            int on = 1;
            setsockopt (handle, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*> (&on), sizeof (on));
           #if defined (SO_REUSEPORT)
            setsockopt (handle, SOL_SOCKET, SO_REUSEPORT, reinterpret_cast<const char*> (&on), sizeof (on));
           #endif
        }
        const auto a = socketAddress (address, port);
        if (::bind (handle, reinterpret_cast<const sockaddr*> (&a), sizeof (a)) != 0) return false;
       #if defined (_WIN32)
        u_long nonBlocking = 1;
        ioctlsocket (handle, FIONBIO, &nonBlocking);
       #else
        fcntl (handle, F_SETFL, fcntl (handle, F_GETFL) | O_NONBLOCK);
       #endif
        return true;
    }

    std::uint16_t port() const
    {
        sockaddr_in a {};
        socklen_t length = sizeof (a);
        if (getsockname (handle, reinterpret_cast<sockaddr*> (&a), &length) != 0) return 0;
        return ntohs (a.sin_port);
    }

    void send (const std::vector<std::uint8_t>& bytes, std::uint32_t address, std::uint16_t port) const
    {
        const auto a = socketAddress (address, port);
        ::sendto (handle, reinterpret_cast<const char*> (bytes.data()), static_cast<int> (bytes.size()), 0,
                  reinterpret_cast<const sockaddr*> (&a), sizeof (a));
    }

    // One datagram, or 0 bytes when there is none.
    int receive (std::uint8_t* buffer, std::size_t size, Endpoint& from) const
    {
        sockaddr_in a {};
        socklen_t length = sizeof (a);
        const auto got = ::recvfrom (handle, reinterpret_cast<char*> (buffer), static_cast<int> (size), 0,
                                     reinterpret_cast<sockaddr*> (&a), &length);
        if (got <= 0) return 0;
        from = { ntohl (a.sin_addr.s_addr), ntohs (a.sin_port) };
        return static_cast<int> (got);
    }
};

// The IPv4 interfaces that are up, loopback included (peers on this computer find each other there).
struct InterfaceAddress
{
    std::uint32_t address = 0, mask = 0;
    bool operator< (const InterfaceAddress& o) const { return address < o.address; }
    bool operator== (const InterfaceAddress& o) const { return address == o.address; }
};

std::vector<InterfaceAddress> interfaceAddresses()
{
    std::vector<InterfaceAddress> out;
   #if defined (_WIN32)
    ULONG size = 16 * 1024;
    std::vector<std::uint8_t> buffer (size);
    auto* list = reinterpret_cast<IP_ADAPTER_ADDRESSES*> (buffer.data());
    if (GetAdaptersAddresses (AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                              nullptr, list, &size) == ERROR_BUFFER_OVERFLOW)
    {
        buffer.resize (size);
        list = reinterpret_cast<IP_ADAPTER_ADDRESSES*> (buffer.data());
        if (GetAdaptersAddresses (AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, list, &size) != NO_ERROR)
            list = nullptr;
    }
    for (auto* adapter = list; adapter != nullptr; adapter = adapter->Next)
    {
        if (adapter->OperStatus != IfOperStatusUp) continue;
        for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next)
            if (unicast->Address.lpSockaddr->sa_family == AF_INET)
            {
                const auto bits = std::min<unsigned> (unicast->OnLinkPrefixLength, 32);
                out.push_back ({ ntohl (reinterpret_cast<sockaddr_in*> (unicast->Address.lpSockaddr)->sin_addr.s_addr),
                                 bits == 0 ? 0u : ~std::uint32_t (0) << (32 - bits) });
            }
    }
   #else
    ifaddrs* list = nullptr;
    if (getifaddrs (&list) == 0)
    {
        for (auto* entry = list; entry != nullptr; entry = entry->ifa_next)
            if (entry->ifa_addr != nullptr && entry->ifa_addr->sa_family == AF_INET && (entry->ifa_flags & IFF_UP) != 0)
                out.push_back ({ ntohl (reinterpret_cast<sockaddr_in*> (entry->ifa_addr)->sin_addr.s_addr),
                                 entry->ifa_netmask != nullptr
                                     ? ntohl (reinterpret_cast<sockaddr_in*> (entry->ifa_netmask)->sin_addr.s_addr) : 0u });
        freeifaddrs (list);
    }
   #endif
    std::sort (out.begin(), out.end());
    out.erase (std::unique (out.begin(), out.end()), out.end());
    return out;
}

bool isLoopback (std::uint32_t address) { return (address >> 24) == 127; }

// One interface: the socket that announces on it and hears answers, and the one that measures.
struct Interface
{
    std::uint32_t address = 0, mask = 0;
    Socket discovery;
    Socket measurement;
};

struct Peer
{
    PeerState state;
    Endpoint discovery;       // where its announcements come from: answers go there
    std::uint32_t via = 0;    // our interface that hears it
    std::chrono::steady_clock::time_point expires;
};

// A clock measurement in progress against one peer.
struct Measurement
{
    Id peer {};
    Id session {};
    Endpoint target;
    std::uint32_t via = 0;
    std::vector<std::int64_t> offsets;
    std::optional<std::int64_t> previousSessionTime;
    int sent = 0;
    std::chrono::steady_clock::time_point started, nextSend;
};
} // namespace

class TempoSync final : public perf::LinkSession
{
public:
    explicit TempoSync (double tempo)
    {
       #if defined (_WIN32)
        WSADATA data;
        if (WSAStartup (MAKEWORD (2, 2), &data) != 0) throw std::runtime_error ("no network");
       #endif
        const auto host = hostMicros();
        shared.sessionOffset = -host; // the first session's time starts at zero, on beat zero
        startFreshSession (Timeline { periodFor (tempo), 0, 0 }, host);
        published = { shared.timeline, shared.sessionOffset, shared.joins };

        if (! listener.open (INADDR_ANY, groupPort, true)) throw std::runtime_error ("cannot listen for tempo sync on port 20808");
        int loop = 1;
        setsockopt (listener.handle, IPPROTO_IP, IP_MULTICAST_LOOP, reinterpret_cast<const char*> (&loop), sizeof (loop));
        for (const auto [address, mask] : interfaceAddresses())
        {
            Interface face;
            face.address = address;
            face.mask = mask;
            if (! face.discovery.open (address, 0, false) || ! face.measurement.open (address, 0, false)) continue;
            ip_mreq join {};
            join.imr_multiaddr.s_addr = htonl (groupAddress);
            join.imr_interface.s_addr = htonl (address);
            setsockopt (listener.handle, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*> (&join), sizeof (join));
            in_addr out {};
            out.s_addr = htonl (address);
            setsockopt (face.discovery.handle, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*> (&out), sizeof (out));
            setsockopt (face.discovery.handle, IPPROTO_IP, IP_MULTICAST_LOOP, reinterpret_cast<const char*> (&loop), sizeof (loop));
            int hops = 1;
            setsockopt (face.discovery.handle, IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*> (&hops), sizeof (hops));
            interfaces.push_back (std::move (face));
        }
        if (interfaces.empty()) throw std::runtime_error ("no network interface for tempo sync");
        worker = std::thread ([this] { run(); });
    }

    ~TempoSync() override
    {
        stop.store (true);
        if (worker.joinable()) worker.join();
        for (const auto& face : interfaces) face.discovery.send (encodeGoodbye (shared.peer), groupAddress, groupPort);
       #if defined (_WIN32)
        WSACleanup();
       #endif
    }

    // The audio thread. `time` is when the block will be heard.
    perf::LinkBeat read (double quantum, double startBeat, double newTempo, int outputLatencyUs) override
    {
        const auto host = hostMicros() + outputLatencyUs;
        std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (lock.owns_lock() && ! pending)
        {
            const auto before = published;
            published = { shared.timeline, shared.sessionOffset, shared.joins };
            if (published.joins != before.joins)
            {
                // Joined another session: take its phase, but keep this transport's beat as near as
                // whole bars allow, so a transport already running does not jump to their count.
                const auto was = before.timeline.beatAt (host + before.sessionOffset) + localShift;
                const auto now = published.timeline.beatAt (host + published.sessionOffset);
                localShift = quantum > 0 ? quantum * std::round ((was - now) / quantum) : was - now;
            }
        }

        auto& timeline = published.timeline;
        const auto sessionTime = host + published.sessionOffset;
        bool changed = false;
        if (newTempo > 0)
        {
            const auto beatNow = timeline.beatAt (sessionTime);
            timeline = { periodFor (newTempo), static_cast<std::int64_t> (std::llround (beatNow * 1.0e6)), sessionTime };
            changed = true;
        }
        const auto sessionBeat = timeline.beatAt (sessionTime);
        if (startBeat >= 0)
        {
            if (peerCount.load() == 0)
            {
                // Alone: the grid itself moves, so the requested beat is now.
                timeline = { timeline.periodUs, static_cast<std::int64_t> (std::llround (startBeat * 1.0e6)), sessionTime };
                localShift = 0;
                changed = true;
            }
            else
            {
                // With others: keep their grid, and line this transport's beat up with its phase,
                // so that `startBeat` falls on the next bar the others share.
                const auto phase = [&] (double beat) { return quantum > 0 ? beat - quantum * std::floor (beat / quantum) : 0.0; };
                double wait = phase (startBeat) - phase (sessionBeat);
                if (quantum > 0 && wait < 0) wait += quantum;
                localShift = (startBeat - wait) - sessionBeat;
            }
        }
        if (changed)
        {
            pending = true;
            pendingTimeline = timeline;
        }
        if (pending && lock.owns_lock())
        {
            shared.timeline = pendingTimeline;
            shared.timelineChanged = true;
            pending = false;
        }
        return { timeline.tempo(), timeline.beatAt (sessionTime) + localShift };
    }

    int peers() const override { return peerCount.load(); }

private:
    struct Shared
    {
        Id peer {};
        Id session {};
        Timeline timeline;
        StartStop startStop;
        std::int64_t sessionOffset = 0;
        bool timelineChanged = false;
        std::uint32_t joins = 0; // sessions joined: each one moves to another grid
    };
    struct Snapshot
    {
        Timeline timeline;
        std::int64_t sessionOffset = 0;
        std::uint32_t joins = 0;
    };

    static std::int64_t periodFor (double tempo)
    {
        return static_cast<std::int64_t> (std::llround (60.0e6 / std::clamp (tempo, 20.0, 999.0)));
    }

    // Under `mutex`, or before the thread starts.
    void startFreshSession (Timeline timeline, std::int64_t host)
    {
        // As the peer left alone was seen to do: new peer and session, session time from zero,
        // the same tempo, and the beat it had reached.
        const auto oldSessionTime = host + shared.sessionOffset;
        shared.peer = randomId();
        shared.session = shared.peer;
        shared.sessionOffset = -host;
        const auto beat = timeline.beatAt (oldSessionTime);
        shared.timeline = { timeline.periodUs, static_cast<std::int64_t> (std::llround (beat * 1.0e6)), 0 };
        shared.startStop = {};
        shared.timelineChanged = true;
    }

    PeerState stateFor (const Interface& face) const
    {
        PeerState state;
        state.peer = shared.peer;
        state.session = shared.session;
        state.timeline = shared.timeline;
        state.startStop = shared.startStop;
        state.measurement = { face.address, face.measurement.port() };
        return state;
    }

    const Interface* interfaceFor (std::uint32_t remote) const
    {
        for (const auto& face : interfaces)
            if (face.address == remote) return &face;
        // The interface whose network holds the peer, by its own mask; else the first that is not
        // loopback, since a peer that is not on this computer is not reached through loopback.
        for (const auto& face : interfaces)
            if (face.mask != 0 && (face.address & face.mask) == (remote & face.mask)) return &face;
        for (const auto& face : interfaces)
            if (! isLoopback (face.address)) return &face;
        return interfaces.empty() ? nullptr : &interfaces.front();
    }

    void announceAll()
    {
        for (const auto& face : interfaces)
            face.discovery.send (encodeDiscovery (DiscoveryKind::announce, lifetimeSeconds, stateFor (face)), groupAddress, groupPort);
    }

    void run()
    {
        std::vector<std::uint8_t> buffer (2048);
        auto nextAnnounce = std::chrono::steady_clock::now();
        while (! stop.load())
        {
            std::vector<PollEntry> entries;
            entries.push_back ({ listener.handle, POLLIN, 0 });
            for (const auto& face : interfaces)
            {
                entries.push_back ({ face.discovery.handle, POLLIN, 0 });
                entries.push_back ({ face.measurement.handle, POLLIN, 0 });
            }
            pollSockets (entries.data(), entries.size(), 2);

            std::lock_guard<std::mutex> lock (mutex);
            Endpoint from;
            while (const auto got = listener.receive (buffer.data(), buffer.size(), from))
                onDiscovery (buffer.data(), static_cast<std::size_t> (got), from);
            for (const auto& face : interfaces)
            {
                while (const auto got = face.discovery.receive (buffer.data(), buffer.size(), from))
                    onDiscovery (buffer.data(), static_cast<std::size_t> (got), from);
                while (const auto got = face.measurement.receive (buffer.data(), buffer.size(), from))
                    onMeasure (face, buffer.data(), static_cast<std::size_t> (got), from);
            }

            const auto now = std::chrono::steady_clock::now();
            expirePeers (now);
            stepMeasurement (now);
            if (shared.timelineChanged || now >= nextAnnounce)
            {
                shared.timelineChanged = false;
                announceAll();
                nextAnnounce = now + announceEvery;
            }
        }
    }

    void onDiscovery (const std::uint8_t* data, std::size_t size, const Endpoint& from)
    {
        const auto message = decodeDiscovery (data, size);
        if (! message || message->state.peer == shared.peer) return;
        const auto& id = message->state.peer;
        if (message->kind == DiscoveryKind::goodbye)
        {
            forget (id);
            return;
        }

        const auto& told = message->state;
        if (! withinTime (told.timeline.anchorTime) || ! withinTime (told.timeline.anchorBeat)
            || ! withinTime (told.startStop.time) || ! withinTime (told.startStop.beat)) return;
        if (known.size() >= mostPeers && known.find (id) == known.end()) return;

        auto& peer = known[id];
        peer.state = message->state;
        peer.state.timeline.periodUs = std::clamp (peer.state.timeline.periodUs, shortestPeriodUs, longestPeriodUs);
        if (message->kind == DiscoveryKind::announce) peer.discovery = from;
        peer.via = from.address;
        peer.expires = std::chrono::steady_clock::now()
                       + std::chrono::seconds (std::clamp (message->lifetimeSeconds, 0, longestLifetimeSeconds) + 1);
        peerCount.store (static_cast<int> (known.size()));

        if (message->kind == DiscoveryKind::announce)
            if (const auto* face = interfaceFor (from.address))
                face->discovery.send (encodeDiscovery (DiscoveryKind::answer, lifetimeSeconds, stateFor (*face)), from.address, from.port);

        if (peer.state.session == shared.session)
        {
            // The newest timeline in the session wins: the one anchored later.
            if (peer.state.timeline.anchorTime > shared.timeline.anchorTime && ! (peer.state.timeline == shared.timeline))
                shared.timeline = peer.state.timeline;
            if (peer.state.startStop.time > shared.startStop.time) shared.startStop = peer.state.startStop;
            if (! measuring && std::chrono::steady_clock::now() >= nextRemeasure && peer.state.session != shared.peer)
                beginMeasurement (peer);
        }
        else if (! measuring && std::chrono::steady_clock::now() >= nextForeignMeasure && ! settled.count (peer.state.session))
            beginMeasurement (peer);
    }

    void forget (const Id& id)
    {
        if (known.erase (id) == 0) return;
        peerCount.store (static_cast<int> (known.size()));
        if (measuring && measuring->peer == id) measuring.reset();
        if (known.empty())
        {
            settled.clear();
            startFreshSession (shared.timeline, hostMicros());
        }
    }

    void expirePeers (std::chrono::steady_clock::time_point now)
    {
        std::vector<Id> gone;
        for (const auto& [id, peer] : known)
            if (now > peer.expires) gone.push_back (id);
        for (const auto& id : gone) forget (id);
    }

    void beginMeasurement (const Peer& peer)
    {
        if (peer.state.measurement.port == 0) return;
        Measurement m;
        m.peer = peer.state.peer;
        m.session = peer.state.session;
        m.target = peer.state.measurement;
        m.via = peer.via;
        m.started = m.nextSend = std::chrono::steady_clock::now();
        measuring = m;
        testing::measurementsStarted.fetch_add (1);
    }

    void stepMeasurement (std::chrono::steady_clock::time_point now)
    {
        if (! measuring) return;
        auto& m = *measuring;
        if (static_cast<int> (m.offsets.size()) >= measureRounds || now - m.started > measureGiveUp)
        {
            finishMeasurement();
            return;
        }
        if (now < m.nextSend || m.sent > measureRounds * 2) return;
        if (const auto* face = interfaceFor (m.via))
        {
            MeasureMessage ask;
            ask.hostTime = hostMicros();
            ask.previousSessionTime = m.previousSessionTime;
            face->measurement.send (encodeMeasure (ask), m.target.address, m.target.port);
        }
        ++m.sent;
        testing::requestsSent.fetch_add (1);
        m.nextSend = now + measureGap;
    }

    void onMeasure (const Interface& face, const std::uint8_t* data, std::size_t size, const Endpoint& from)
    {
        const auto message = decodeMeasure (data, size);
        if (! message) return;
        const auto host = hostMicros();
        if (! message->isAnswer)
        {
            MeasureMessage answer = *message;
            answer.isAnswer = true;
            answer.session = shared.session;
            answer.sessionTime = host + shared.sessionOffset;
            face.measurement.send (encodeMeasure (answer), from.address, from.port);
            return;
        }
        if (! measuring || message->session != measuring->session) return;
        // Their session time, against the middle of our send and our receipt.
        const auto middle = message->hostTime + (host - message->hostTime) / 2;
        measuring->offsets.push_back (message->sessionTime - middle);
        measuring->previousSessionTime = message->sessionTime;
        // The next round straight away (or after the slow network a test asks for).
        measuring->nextSend = std::chrono::steady_clock::now() + std::chrono::milliseconds (testing::answerGapMs.load());
    }

    void finishMeasurement()
    {
        auto m = *measuring;
        measuring.reset();
        testing::measurementsFinished.fetch_add (1);
        const auto now = std::chrono::steady_clock::now();
        if (m.offsets.empty())
        {
            // No answer at all: try again later, not on the next announcement.
            if (m.session == shared.session) nextRemeasure = now + remeasureEvery();
            else nextForeignMeasure = now + retryAfterSilence;
            return;
        }
        std::sort (m.offsets.begin(), m.offsets.end());
        const auto offset = m.offsets[m.offsets.size() / 2];
        const auto host = hostMicros();
        const auto it = known.find (m.peer);

        if (m.session == shared.session)
        {
            // A fresh reading of our own session's clock: follow it.
            shared.sessionOffset = offset;
            nextRemeasure = std::chrono::steady_clock::now() + remeasureEvery();
            return;
        }
        settled.insert (m.session);
        // The older session has run longer. On a tie, the larger session ID.
        const auto theirs = host + offset, ours = host + shared.sessionOffset;
        const bool join = theirs > ours || (theirs == ours && m.session > shared.session);
        if (! join || it == known.end()) return;

        // Keep the beat we are on: move to their clock and their grid.
        shared.session = m.session;
        shared.sessionOffset = offset;
        shared.timeline = it->second.state.timeline;
        shared.startStop = it->second.state.startStop;
        shared.timelineChanged = true;
        ++shared.joins;
        nextRemeasure = std::chrono::steady_clock::now() + remeasureEvery();
    }

    Socket listener;
    std::vector<Interface> interfaces;
    std::map<Id, Peer> known;
    std::optional<Measurement> measuring;
    struct IdSet
    {
        std::vector<Id> ids;
        std::size_t count (const Id& id) const { return std::count (ids.begin(), ids.end(), id) > 0 ? 1 : 0; }
        void insert (const Id& id) { if (! count (id)) ids.push_back (id); }
        void clear() { ids.clear(); }
    } settled;
    std::chrono::steady_clock::time_point nextRemeasure {}, nextForeignMeasure {};

    std::mutex mutex;
    Shared shared;
    std::atomic<int> peerCount { 0 };
    std::atomic<bool> stop { false };
    std::thread worker;

    // The audio thread's own.
    Snapshot published;
    bool pending = false;
    Timeline pendingTimeline;
    double localShift = 0;
};

} // namespace conspire::tempo

namespace conspire::perf
{
std::unique_ptr<LinkSession> joinTempoSync (double tempo) { return std::make_unique<tempo::TempoSync> (tempo); }
}
