#include "NamedPipe.h"

#include <cb/Files.h>

#include <chrono>
#include <mutex>
#include <thread>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <csignal>
 #include <ctime>
 #include <fcntl.h>
 #include <poll.h>
 #include <pthread.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace conspire::host
{

namespace
{
/** Milliseconds left until `deadline`, or -1 for no deadline. */
int remainingMs (bool forever, std::chrono::steady_clock::time_point deadline)
{
    if (forever) return -1;
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds> (deadline - std::chrono::steady_clock::now()).count();
    return left > 0 ? static_cast<int> (left) : 0;
}
}

#if defined (_WIN32)

struct NamedPipe::Native
{
    std::mutex connectLock;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    HANDLE readEvent = nullptr;
    HANDLE writeEvent = nullptr;
    HANDLE connectEvent = nullptr;
    OVERLAPPED connectOverlapped {};
    bool connectPending = false;
    bool connected = false;

    Native()
    {
        readEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
        writeEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
        connectEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    }

    ~Native()
    {
        if (pipe != INVALID_HANDLE_VALUE)
        {
            CancelIoEx (pipe, nullptr);
            CloseHandle (pipe);
        }
        for (auto* event : { readEvent, writeEvent, connectEvent })
            if (event != nullptr) CloseHandle (event);
    }

    static std::wstring pathFor (const std::string& name)
    {
        return L"\\\\.\\pipe\\" + cb::pathFromUtf8 (name).wstring();
    }

    // The host's end is there before the worker connects; the first read or write waits for it.
    // 1 when the other end is there, 0 when the wait ran out (the next call waits on the same
    // request), -1 when the pipe refused: that one was answered as a wait that ran out too, so a
    // caller with a deadline kept asking a broken pipe until the deadline.
    int ensureConnected (int timeoutMs)
    {
        const std::scoped_lock guard (connectLock);
        if (connected)
            return 1;
        if (! connectPending)
        {
            connectOverlapped = {};
            connectOverlapped.hEvent = connectEvent;
            ResetEvent (connectEvent);
            if (ConnectNamedPipe (pipe, &connectOverlapped))
            {
                connected = true;
                return 1;
            }
            const auto code = GetLastError();
            if (code == ERROR_PIPE_CONNECTED) { connected = true; return 1; }
            if (code != ERROR_IO_PENDING) return -1;
            connectPending = true;
        }
        const auto waited = WaitForSingleObject (connectEvent, timeoutMs < 0 ? INFINITE : static_cast<DWORD> (timeoutMs));
        if (waited == WAIT_TIMEOUT)
            return 0;
        if (waited != WAIT_OBJECT_0)
            return -1;
        connectPending = false;
        DWORD ignored = 0;
        connected = GetOverlappedResult (pipe, &connectOverlapped, &ignored, FALSE) != FALSE;
        return connected ? 1 : -1;
    }

    template <typename Operation>
    int transfer (HANDLE event, int timeoutMs, Operation&& start)
    {
        const auto began = std::chrono::steady_clock::now();
        if (const auto there = ensureConnected (timeoutMs); there <= 0)
            return there;
        const auto spent = static_cast<int> (std::chrono::duration_cast<std::chrono::milliseconds> (
            std::chrono::steady_clock::now() - began).count());
        const auto left = timeoutMs < 0 ? -1 : std::max (0, timeoutMs - spent);

        OVERLAPPED overlapped {};
        overlapped.hEvent = event;
        ResetEvent (event);
        DWORD moved = 0;
        if (! start (&overlapped))
        {
            const auto code = GetLastError();
            if (code == ERROR_MORE_DATA)
                return GetOverlappedResult (pipe, &overlapped, &moved, FALSE) ? static_cast<int> (moved) : -1;
            if (code != ERROR_IO_PENDING)
                return -1;
            if (WaitForSingleObject (event, left < 0 ? INFINITE : static_cast<DWORD> (left)) != WAIT_OBJECT_0)
            {
                // Out of time. What completed before the cancel still counts; the rest is not sent
                // or read, so the caller resumes from the count it is given.
                CancelIoEx (pipe, &overlapped);
                if (! GetOverlappedResult (pipe, &overlapped, &moved, TRUE))
                    return GetLastError() == ERROR_OPERATION_ABORTED ? static_cast<int> (moved) : -1;
                return static_cast<int> (moved);
            }
        }
        if (! GetOverlappedResult (pipe, &overlapped, &moved, FALSE))
            return GetLastError() == ERROR_MORE_DATA ? static_cast<int> (moved) : -1;
        return static_cast<int> (moved);
    }
};

NamedPipe::NamedPipe() {}
NamedPipe::~NamedPipe() { close(); }

bool NamedPipe::createNewPipe (const std::string& name, bool mustNotExist)
{
    close();
    auto created = std::make_unique<Native>();
    created->pipe = CreateNamedPipeW (Native::pathFor (name).c_str(),
                                      PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED
                                          | (mustNotExist ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                      PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                      1, 4096, 4096, 0, nullptr);
    if (created->pipe == INVALID_HANDLE_VALUE)
        return false;
    native = std::move (created);
    return true;
}

bool NamedPipe::openExisting (const std::string& name)
{
    close();
    auto opened = std::make_unique<Native>();
    const auto path = Native::pathFor (name);
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        opened->pipe = CreateFileW (path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (opened->pipe != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY)
            break;
        WaitNamedPipeW (path.c_str(), 2000);
    }
    if (opened->pipe == INVALID_HANDLE_VALUE)
        return false;
    opened->connected = true;
    native = std::move (opened);
    return true;
}

void NamedPipe::close() { native.reset(); }
bool NamedPipe::isOpen() const { return native != nullptr; }

int NamedPipe::read (void* destination, int bytes, int timeoutMs)
{
    if (native == nullptr || bytes <= 0)
        return -1;
    auto& n = *native;
    return n.transfer (n.readEvent, timeoutMs, [&] (OVERLAPPED* overlapped)
    {
        return ReadFile (n.pipe, destination, static_cast<DWORD> (bytes), nullptr, overlapped) != FALSE;
    });
}

int NamedPipe::write (const void* source, int bytes, int timeoutMs)
{
    if (native == nullptr || bytes <= 0)
        return -1;
    auto& n = *native;
    return n.transfer (n.writeEvent, timeoutMs, [&] (OVERLAPPED* overlapped)
    {
        return WriteFile (n.pipe, source, static_cast<DWORD> (bytes), nullptr, overlapped) != FALSE;
    });
}

#else

struct NamedPipe::Native
{
    std::mutex writeOpenLock;
    std::string inPath, outPath;
    bool creator = false;
    int readFd = -1;
    int writeFd = -1;

    ~Native()
    {
        if (readFd >= 0) ::close (readFd);
        if (writeFd >= 0) ::close (writeFd);
        if (creator)
        {
            ::unlink (inPath.c_str());
            ::unlink (outPath.c_str());
        }
    }

    static std::string pathFor (const std::string& name)
    {
        return ! name.empty() && name.front() == '/' ? name : "/tmp/" + name;
    }

    /** macOS sends SIGPIPE for a write to a FIFO nobody reads to the process, not to the thread
        that wrote, so holding it back on the writing thread (write(), below) does not stop
        another thread taking it and the program ending for the other side's death. There the
        descriptor is told to raise none; the write still fails with EPIPE. */
    static void raiseNoPipeSignal (int fd)
    {
       #if defined (__APPLE__)
        if (fd >= 0) ::fcntl (fd, F_SETNOSIGPIPE, 1);
       #else
        (void) fd;
       #endif
    }

    // The other side's write end is opened when it first writes: a FIFO cannot be opened for
    // writing without blocking until somebody has it open for reading, and the creator holds
    // both of its ends open for exactly that reason.
    bool ensureWriter (bool forever, std::chrono::steady_clock::time_point deadline)
    {
        const std::scoped_lock guard (writeOpenLock);
        while (writeFd < 0)
        {
            writeFd = ::open (inPath.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
            raiseNoPipeSignal (writeFd);
            if (writeFd >= 0) break;
            if (errno != ENXIO && errno != EINTR) return false;
            if (! forever && std::chrono::steady_clock::now() >= deadline) return false;
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        return true;
    }
};

NamedPipe::NamedPipe() {}
NamedPipe::~NamedPipe() { close(); }

bool NamedPipe::createNewPipe (const std::string& name, bool mustNotExist)
{
    close();
    if (name.empty())
        return false;
    auto created = std::make_unique<Native>();
    const auto base = Native::pathFor (name);
    created->inPath = base + "_in";
    created->outPath = base + "_out";

    // A FIFO already there is somebody else's when the name must be new: it is left alone.
    if (::mkfifo (created->inPath.c_str(), 0666) != 0 && (errno != EEXIST || mustNotExist))
        return false;
    if (::mkfifo (created->outPath.c_str(), 0666) != 0 && (errno != EEXIST || mustNotExist))
    {
        ::unlink (created->inPath.c_str());
        return false;
    }
    created->creator = true;

    // Both ends read-write, so neither open waits for the worker and neither ever reads an end
    // of file while this side is alive.
    created->readFd = ::open (created->inPath.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    created->writeFd = ::open (created->outPath.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (created->readFd < 0 || created->writeFd < 0)
        return false;   // the destructor removes both FIFOs
    Native::raiseNoPipeSignal (created->writeFd);
    native = std::move (created);
    return true;
}

bool NamedPipe::openExisting (const std::string& name)
{
    close();
    if (name.empty())
        return false;
    auto opened = std::make_unique<Native>();
    const auto base = Native::pathFor (name);
    opened->inPath = base + "_in";
    opened->outPath = base + "_out";
    struct stat info {};
    if (::stat (opened->inPath.c_str(), &info) != 0 || ! S_ISFIFO (info.st_mode))
        return false;
    opened->readFd = ::open (opened->outPath.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (opened->readFd < 0)
        return false;
    native = std::move (opened);
    return true;
}

void NamedPipe::close() { native.reset(); }
bool NamedPipe::isOpen() const { return native != nullptr; }

int NamedPipe::read (void* destination, int bytes, int timeoutMs)
{
    if (native == nullptr || bytes <= 0)
        return -1;
    const bool forever = timeoutMs < 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (forever ? 0 : timeoutMs);
    for (;;)
    {
        pollfd event { native->readFd, POLLIN, 0 };
        const auto ready = ::poll (&event, 1, remainingMs (forever, deadline));
        if (ready < 0 && errno != EINTR)
            return -1;
        if (ready > 0)
        {
            const auto got = ::read (native->readFd, destination, static_cast<size_t> (bytes));
            if (got > 0)
                return static_cast<int> (got);
            if (got == 0)
                return -1;  // every writer has gone: the other process ended
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                return -1;
        }
        if (! forever && std::chrono::steady_clock::now() >= deadline)
            return 0;
    }
}

int NamedPipe::write (const void* source, int bytes, int timeoutMs)
{
    if (native == nullptr || bytes <= 0)
        return -1;
    const bool forever = timeoutMs < 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (forever ? 0 : timeoutMs);
    if (! native->ensureWriter (forever, deadline))
        return 0;

    // A FIFO whose reader has gone raises SIGPIPE on write, which would end this process for
    // the other's death. Held back on this thread for the write and swallowed if it came.
    sigset_t pipeSignal, previous;
    sigemptyset (&pipeSignal);
    sigaddset (&pipeSignal, SIGPIPE);
    pthread_sigmask (SIG_BLOCK, &pipeSignal, &previous);
    int result = 0;
    for (;;)
    {
        pollfd event { native->writeFd, POLLOUT, 0 };
        const auto ready = ::poll (&event, 1, remainingMs (forever, deadline));
        if (ready < 0 && errno != EINTR) { result = -1; break; }
        if (ready > 0)
        {
            const auto put = ::write (native->writeFd, source, static_cast<size_t> (bytes));
            if (put > 0) { result = static_cast<int> (put); break; }
            if (put < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) { result = -1; break; }
        }
        if (! forever && std::chrono::steady_clock::now() >= deadline) { result = 0; break; }
    }
    if (result < 0 && errno == EPIPE)
    {
       #if defined (__APPLE__)
        // macOS has no sigtimedwait: take the signal only if one is waiting, since sigwait
        // on its own would block for one that never came.
        sigset_t waiting;
        int taken = 0;
        if (sigpending (&waiting) == 0 && sigismember (&waiting, SIGPIPE) == 1)
            sigwait (&pipeSignal, &taken);
       #else
        const timespec none { 0, 0 };
        sigtimedwait (&pipeSignal, nullptr, &none);
       #endif
    }
    pthread_sigmask (SIG_SETMASK, &previous, nullptr);
    return result;
}

#endif

} // namespace conspire::host
