#include "co/Tcp.h"
#include "co/Udp.h"

#include <atomic>
#include <chrono>
#include <cstring>

#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <winsock2.h>
 #include <ws2tcpip.h>
 using SocketHandle = SOCKET;
 constexpr SocketHandle noSocket = INVALID_SOCKET;
 static void closeHandle (SocketHandle s) { closesocket (s); }
#else
 #include <arpa/inet.h>
 #include <fcntl.h>
 #include <netinet/in.h>
 #include <netinet/tcp.h>
 #include <poll.h>
 #include <sys/socket.h>
 #include <unistd.h>
 #include <cerrno>
 using SocketHandle = int;
 constexpr SocketHandle noSocket = -1;
 static void closeHandle (SocketHandle s) { ::close (s); }
#endif

namespace co
{
namespace
{
#if defined(_WIN32)
    // Winsock counts its starts, so starting it here as well as in Udp.cpp is harmless.
    bool startNetwork()
    {
        static const bool started = []
        {
            WSADATA data;
            return WSAStartup (MAKEWORD (2, 2), &data) == 0;
        }();
        return started;
    }
#else
    bool startNetwork() { return true; }
#endif

    SocketHandle openStream()
    {
        if (! startNetwork())
            return noSocket;
        const auto h = ::socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
       #if defined(__APPLE__)
        // A write to a connection the other end closed must fail, not kill the program.
        if (h != noSocket)
        {
            int on = 1;
            setsockopt (h, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof (on));
        }
       #endif
        return h;
    }

    bool waitFor (SocketHandle h, bool reading, int ms)
    {
        if (h == noSocket)
            return false;
       #if defined(_WIN32)
        const auto wanted = static_cast<SHORT> (reading ? POLLRDNORM : POLLWRNORM);
        WSAPOLLFD p { h, wanted, 0 };
        return WSAPoll (&p, 1, ms) > 0 && (p.revents & (wanted | POLLHUP | POLLERR)) != 0;
       #else
        const auto wanted = static_cast<short> (reading ? POLLIN : POLLOUT);
        pollfd p { h, wanted, 0 };
        int n;
        do n = ::poll (&p, 1, ms); while (n < 0 && errno == EINTR);
        return n > 0 && (p.revents & (wanted | POLLHUP | POLLERR)) != 0;
       #endif
    }

    void setBlocking (SocketHandle h, bool blocking)
    {
       #if defined(_WIN32)
        u_long mode = blocking ? 0 : 1;
        ioctlsocket (h, FIONBIO, &mode);
       #else
        const int flags = fcntl (h, F_GETFL, 0);
        fcntl (h, F_SETFL, blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK));
       #endif
    }

    void shutAndClose (std::atomic<SocketHandle>& handle)
    {
        const auto h = handle.exchange (noSocket);
        if (h == noSocket)
            return;
       #if defined(_WIN32)
        shutdown (h, SD_BOTH);
       #else
        shutdown (h, SHUT_RDWR);
       #endif
        closeHandle (h);
    }
}

// --- TcpSocket ----------------------------------------------------------------------------------

struct TcpSocket::Impl
{
    std::atomic<SocketHandle> handle { noSocket };
    std::string peer;
};

TcpSocket::TcpSocket() : impl (std::make_unique<Impl>()) {}

TcpSocket::~TcpSocket() { close(); }

bool TcpSocket::isOpen() const { return impl->handle.load() != noSocket; }

void TcpSocket::close() { shutAndClose (impl->handle); }

std::string TcpSocket::peerHost() const { return impl->peer; }

bool TcpSocket::connect (const std::string& host, int port, int timeoutMs)
{
    close();
    if (port < 1 || port > 65535)
        return false;
    const auto ip = UdpSocket::ipv4For (host);
    sockaddr_in to {};
    to.sin_family = AF_INET;
    to.sin_port = htons (static_cast<std::uint16_t> (port));
    if (ip.empty() || inet_pton (AF_INET, ip.c_str(), &to.sin_addr) != 1)
        return false;

    const auto h = openStream();
    if (h == noSocket)
        return false;

    // Connect without blocking, wait for it as long as we were given, then go back to blocking.
    setBlocking (h, false);
    bool connected = ::connect (h, reinterpret_cast<const sockaddr*> (&to), sizeof (to)) == 0;
    if (! connected)
    {
       #if defined(_WIN32)
        const bool pending = WSAGetLastError() == WSAEWOULDBLOCK;
       #else
        const bool pending = errno == EINPROGRESS;
       #endif
        if (pending)
        {
           #if defined(_WIN32)
            // select, not WSAPoll: older Windows never reports a refused connect to WSAPoll.
            fd_set writable, failed;
            FD_ZERO (&writable); FD_ZERO (&failed);
            FD_SET (h, &writable); FD_SET (h, &failed);
            timeval wait { timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
            const bool ready = select (0, nullptr, &writable, &failed, &wait) > 0 && FD_ISSET (h, &writable);
           #else
            const bool ready = waitFor (h, false, timeoutMs);
           #endif
            int error = 0;
           #if defined(_WIN32)
            int length = sizeof (error);
            getsockopt (h, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*> (&error), &length);
           #else
            socklen_t length = sizeof (error);
            getsockopt (h, SOL_SOCKET, SO_ERROR, &error, &length);
           #endif
            connected = ready && error == 0;
        }
    }
    if (! connected)
    {
        closeHandle (h);
        return false;
    }
    setBlocking (h, true);
    int on = 1;
    setsockopt (h, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*> (&on), sizeof (on));
    impl->peer = ip;
    impl->handle = h;
    return true;
}

bool TcpSocket::waitToRead (int ms) { return waitFor (impl->handle.load(), true, ms); }

bool TcpSocket::waitToWrite (int ms) { return waitFor (impl->handle.load(), false, ms); }

int TcpSocket::read (void* buffer, std::size_t size)
{
    const auto h = impl->handle.load();
    if (h == noSocket)
        return -1;
   #if defined(_WIN32)
    const int n = recv (h, static_cast<char*> (buffer), static_cast<int> (size), 0);
   #else
    int n;
    do n = static_cast<int> (recv (h, buffer, size, 0)); while (n < 0 && errno == EINTR);
   #endif
    return n < 0 ? -1 : n;
}

int TcpSocket::write (const void* data, std::size_t size)
{
    const auto h = impl->handle.load();
    if (h == noSocket)
        return -1;
   #if defined(_WIN32)
    const int n = send (h, static_cast<const char*> (data), static_cast<int> (size), 0);
   #elif defined(MSG_NOSIGNAL)
    int n;
    do n = static_cast<int> (send (h, data, size, MSG_NOSIGNAL)); while (n < 0 && errno == EINTR);
   #else
    int n;
    do n = static_cast<int> (send (h, data, size, 0)); while (n < 0 && errno == EINTR);
   #endif
    return n < 0 ? -1 : n;
}

bool TcpSocket::writeAll (const void* data, std::size_t size, int timeoutMs)
{
    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + std::chrono::milliseconds (timeoutMs);
    auto* bytes = static_cast<const char*> (data);
    while (size > 0)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds> (deadline - clock::now()).count();
        if (left <= 0 || ! waitToWrite (static_cast<int> (left)))
            return false;
        const int n = write (bytes, size);
        if (n <= 0)
            return false;
        bytes += n;
        size -= static_cast<std::size_t> (n);
    }
    return true;
}

// --- TcpServer ----------------------------------------------------------------------------------

struct TcpServer::Impl
{
    std::atomic<SocketHandle> handle { noSocket };
    int port = 0;
};

TcpServer::TcpServer() : impl (std::make_unique<Impl>()) {}

TcpServer::~TcpServer() { close(); }

bool TcpServer::isListening() const { return impl->handle.load() != noSocket; }

int TcpServer::boundPort() const { return impl->port; }

void TcpServer::close()
{
    shutAndClose (impl->handle);
    impl->port = 0;
}

bool TcpServer::listen (int port, bool everyNetwork)
{
    return listen (port, std::string (everyNetwork ? "" : "127.0.0.1"));
}

bool TcpServer::listen (int wanted, const std::string& address)
{
    close();
    if (wanted < 0 || wanted > 65535)
        return false;

    sockaddr_in at {};
    at.sin_family = AF_INET;
    at.sin_port = htons (static_cast<std::uint16_t> (wanted));
    if (address.empty())
        at.sin_addr.s_addr = htonl (INADDR_ANY);
    else
    {
        const auto ip = UdpSocket::ipv4For (address);
        if (ip.empty() || inet_pton (AF_INET, ip.c_str(), &at.sin_addr) != 1)
            return false;
    }

    const auto h = openStream();
    if (h == noSocket)
        return false;

   #if defined(_WIN32)
    BOOL exclusive = TRUE;
    setsockopt (h, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*> (&exclusive), sizeof (exclusive));
   #else
    // A port a moment ago closed (its connections in TIME_WAIT) can be listened on again at once.
    int on = 1;
    setsockopt (h, SOL_SOCKET, SO_REUSEADDR, &on, sizeof (on));
   #endif

    if (::bind (h, reinterpret_cast<const sockaddr*> (&at), sizeof (at)) != 0 || ::listen (h, 16) != 0)
    {
        closeHandle (h);
        return false;
    }

    sockaddr_in bound {};
   #if defined(_WIN32)
    int boundSize = sizeof (bound);
   #else
    socklen_t boundSize = sizeof (bound);
   #endif
    getsockname (h, reinterpret_cast<sockaddr*> (&bound), &boundSize);
    impl->port = ntohs (bound.sin_port);
    impl->handle = h;
    return true;
}

bool TcpServer::waitForConnection (int ms) { return waitFor (impl->handle.load(), true, ms); }

std::unique_ptr<TcpSocket> TcpServer::accept()
{
    const auto h = impl->handle.load();
    if (h == noSocket)
        return {};
    sockaddr_in from {};
   #if defined(_WIN32)
    int fromSize = sizeof (from);
   #else
    socklen_t fromSize = sizeof (from);
   #endif
    const auto c = ::accept (h, reinterpret_cast<sockaddr*> (&from), &fromSize);
    if (c == noSocket)
        return {};
   #if defined(__APPLE__)
    int noSignal = 1;
    setsockopt (c, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof (noSignal));
   #endif
    auto socket = std::make_unique<TcpSocket>();
    char text[INET_ADDRSTRLEN] = {};
    if (inet_ntop (AF_INET, &from.sin_addr, text, sizeof (text)) != nullptr)
        socket->impl->peer = text;
    socket->impl->handle = c;
    return socket;
}

} // namespace co
