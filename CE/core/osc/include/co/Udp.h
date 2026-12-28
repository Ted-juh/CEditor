// Udp.h — our own UDP sockets, over Winsock on Windows and BSD sockets elsewhere. IPv4, as OSC is.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace co
{

class UdpSocket
{
public:
    UdpSocket();
    ~UdpSocket();
    UdpSocket (const UdpSocket&) = delete;
    UdpSocket& operator= (const UdpSocket&) = delete;

    bool isOpen() const;

    // Binds to `port` on this computer only (127.0.0.1) or on every network (0.0.0.0). Not shared: a
    // second socket on a port in use fails rather than splitting what arrives between the two.
    bool bind (int port, bool everyNetwork);

    // Waits up to `ms` for something to read; true when there is.
    bool waitToRead (int ms);

    // One datagram into `buffer`; -1 on nothing or an error. `fromHost` is dotted IPv4.
    int read (void* buffer, std::size_t size, std::string& fromHost, int& fromPort);

    // One datagram to `host` (a name or dotted IPv4); false when it was not sent.
    bool write (const std::string& host, int port, const void* data, std::size_t size);

    // The port this socket is bound to, or 0.
    int boundPort() const;

    // Wakes a waitToRead on another thread and makes every later call fail.
    void close();

    // A name as dotted IPv4. "localhost" and "::1" are 127.0.0.1: the listener is IPv4, and Windows
    // gives ::1 first for "localhost". A name with no IPv4 address gives "".
    static std::string ipv4For (const std::string& host);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace co
