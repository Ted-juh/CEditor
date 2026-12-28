#include "co/Udp.h"

#include <atomic>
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
 #include <netdb.h>
 #include <netinet/in.h>
 #include <poll.h>
 #include <sys/socket.h>
 #include <unistd.h>
 using SocketHandle = int;
 constexpr SocketHandle noSocket = -1;
 static void closeHandle (SocketHandle s) { ::close (s); }
#endif

namespace co
{
namespace
{
#if defined(_WIN32)
    // Winsock is started once for the program and left running.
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

    SocketHandle openDatagram()
    {
        if (! startNetwork())
            return noSocket;
        return ::socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    }

    bool resolve (const std::string& host, int port, sockaddr_in& out)
    {
        const auto ip = UdpSocket::ipv4For (host);
        if (ip.empty())
            return false;
        std::memset (&out, 0, sizeof (out));
        out.sin_family = AF_INET;
        out.sin_port = htons (static_cast<std::uint16_t> (port));
        return inet_pton (AF_INET, ip.c_str(), &out.sin_addr) == 1;
    }
}

struct UdpSocket::Impl
{
    std::atomic<SocketHandle> handle { noSocket };
    int port = 0;
    std::string lastHost, lastIp; // a name is looked up once, as long as it is the one sent to
};

UdpSocket::UdpSocket() : impl (std::make_unique<Impl>())
{
    impl->handle = openDatagram();
}

UdpSocket::~UdpSocket()
{
    close();
}

bool UdpSocket::isOpen() const { return impl->handle.load() != noSocket; }

int UdpSocket::boundPort() const { return impl->port; }

void UdpSocket::close()
{
    const auto h = impl->handle.exchange (noSocket);
    if (h == noSocket)
        return;
   #if defined(_WIN32)
    shutdown (h, SD_BOTH);
   #else
    shutdown (h, SHUT_RDWR);
   #endif
    closeHandle (h);
}

bool UdpSocket::bind (int wanted, bool everyNetwork)
{
    const auto h = impl->handle.load();
    if (h == noSocket || wanted < 1 || wanted > 65535)
        return false;

   #if defined(_WIN32)
    BOOL exclusive = TRUE;
    setsockopt (h, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*> (&exclusive), sizeof (exclusive));
   #else
    int off = 0;
    setsockopt (h, SOL_SOCKET, SO_REUSEADDR, &off, sizeof (off));
   #endif

    sockaddr_in address {};
    address.sin_family = AF_INET;
    address.sin_port = htons (static_cast<std::uint16_t> (wanted));
    address.sin_addr.s_addr = htonl (everyNetwork ? INADDR_ANY : INADDR_LOOPBACK);
    if (::bind (h, reinterpret_cast<const sockaddr*> (&address), sizeof (address)) != 0)
        return false;
    impl->port = wanted;
    return true;
}

bool UdpSocket::waitToRead (int ms)
{
    const auto h = impl->handle.load();
    if (h == noSocket)
        return false;
   #if defined(_WIN32)
    WSAPOLLFD p { h, POLLRDNORM, 0 };
    return WSAPoll (&p, 1, ms) > 0 && (p.revents & POLLRDNORM) != 0;
   #else
    pollfd p { h, POLLIN, 0 };
    return ::poll (&p, 1, ms) > 0 && (p.revents & POLLIN) != 0;
   #endif
}

int UdpSocket::read (void* buffer, std::size_t size, std::string& fromHost, int& fromPort)
{
    const auto h = impl->handle.load();
    if (h == noSocket)
        return -1;
    sockaddr_in from {};
   #if defined(_WIN32)
    int fromSize = sizeof (from);
    const int n = recvfrom (h, static_cast<char*> (buffer), static_cast<int> (size), 0, reinterpret_cast<sockaddr*> (&from), &fromSize);
   #else
    socklen_t fromSize = sizeof (from);
    const auto n = static_cast<int> (recvfrom (h, buffer, size, 0, reinterpret_cast<sockaddr*> (&from), &fromSize));
   #endif
    if (n < 0)
        return -1;
    char text[INET_ADDRSTRLEN] = {};
    fromHost = inet_ntop (AF_INET, &from.sin_addr, text, sizeof (text)) != nullptr ? std::string (text) : std::string();
    fromPort = ntohs (from.sin_port);
    return n;
}

bool UdpSocket::write (const std::string& host, int toPort, const void* data, std::size_t size)
{
    const auto h = impl->handle.load();
    if (h == noSocket || toPort < 1 || toPort > 65535)
        return false;
    if (host != impl->lastHost)
    {
        impl->lastHost = host;
        impl->lastIp = ipv4For (host);
    }
    sockaddr_in to {};
    if (impl->lastIp.empty() || ! resolve (impl->lastIp, toPort, to))
        return false;
   #if defined(_WIN32)
    const int n = sendto (h, static_cast<const char*> (data), static_cast<int> (size), 0, reinterpret_cast<const sockaddr*> (&to), sizeof (to));
   #else
    const auto n = sendto (h, data, size, 0, reinterpret_cast<const sockaddr*> (&to), sizeof (to));
   #endif
    return n == static_cast<std::ptrdiff_t> (size);
}

std::string UdpSocket::ipv4For (const std::string& host)
{
    std::string h;
    for (char c : host)
        if (c != ' ' && c != '\t')
            h += c;
    if (h == "::1" || h == "localhost")
        return "127.0.0.1";
    in_addr direct {};
    if (inet_pton (AF_INET, h.c_str(), &direct) == 1)
        return h;
    if (! startNetwork())
        return {};
    addrinfo hints {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* found = nullptr;
    if (getaddrinfo (h.c_str(), nullptr, &hints, &found) != 0 || found == nullptr)
        return {};
    char text[INET_ADDRSTRLEN] = {};
    const auto* address = reinterpret_cast<const sockaddr_in*> (found->ai_addr);
    const bool named = inet_ntop (AF_INET, &address->sin_addr, text, sizeof (text)) != nullptr;
    freeaddrinfo (found);
    return named ? std::string (text) : std::string();
}

} // namespace co
