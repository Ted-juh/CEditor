// Tcp.h — our own TCP sockets, over Winsock on Windows and BSD sockets elsewhere. IPv4, as Udp.h is.
//
// What HoSTage's tablet remote and band follow need, and no more: a listener on a port (this
// computer only, every network, or one address), accepting connections; a connection that
// connects with a timeout, waits to read, reads what is there, and writes. Each call is plain
// blocking I/O once a wait has said it will not block, as UdpSocket is.

#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace co
{

class TcpSocket
{
public:
    TcpSocket();
    ~TcpSocket();
    TcpSocket (const TcpSocket&) = delete;
    TcpSocket& operator= (const TcpSocket&) = delete;

    bool isOpen() const;

    // Connects to `host` (a name or dotted IPv4) within `timeoutMs`; false when it could not.
    bool connect (const std::string& host, int port, int timeoutMs);

    // Waits up to `ms` for something to read (or for the other end to close); true when there is.
    bool waitToRead (int ms);

    // Waits up to `ms` until a write will not block; true when it will not.
    bool waitToWrite (int ms);

    // What has arrived, up to `size` bytes. 0 when the other end has closed, -1 on an error.
    int read (void* buffer, std::size_t size);

    // Up to `size` bytes; the count written, or -1 on an error.
    int write (const void* data, std::size_t size);

    // Every byte, waiting up to `timeoutMs` in all; false when not all of it went.
    bool writeAll (const void* data, std::size_t size, int timeoutMs);

    // The other end's dotted IPv4, or "".
    std::string peerHost() const;

    // Wakes a wait on another thread and makes every later call fail.
    void close();

private:
    friend class TcpServer;
    struct Impl;
    std::unique_ptr<Impl> impl;
};

class TcpServer
{
public:
    TcpServer();
    ~TcpServer();
    TcpServer (const TcpServer&) = delete;
    TcpServer& operator= (const TcpServer&) = delete;

    // Listens on `port` (0: any free port) on this computer only (127.0.0.1) or on every network.
    bool listen (int port, bool everyNetwork);

    // Listens on `port` at one local address, dotted IPv4 or a name; "" is every network.
    bool listen (int port, const std::string& address);

    bool isListening() const;

    // The port listened on, or 0.
    int boundPort() const;

    // Waits up to `ms` for a connection to accept; true when there is one.
    bool waitForConnection (int ms);

    // The next connection, or null when there is none or the server is closed. Blocks only when
    // nobody is waiting: call it after waitForConnection.
    std::unique_ptr<TcpSocket> accept();

    // Stops listening; wakes a wait on another thread.
    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace co
