#include "MessageLoop.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <fcntl.h>
 #include <poll.h>
 #include <unistd.h>
#endif
#if defined (__linux__)
 #include <X11/Xlib.h>
#endif

namespace conspire::host::worker
{

#if defined (__APPLE__)
void turnCocoaEvents();   // MessageLoopMac.mm
#endif

namespace
{
double nowMs()
{
    using namespace std::chrono;
    return duration<double, std::milli> (steady_clock::now().time_since_epoch()).count();
}
}

MessageLoop& MessageLoop::instance()
{
    static MessageLoop loop;
    return loop;
}

MessageLoop::MessageLoop()
{
   #if defined (_WIN32)
    wakeEvent = CreateEventW (nullptr, FALSE, FALSE, nullptr);
   #else
    int fds[2] = { -1, -1 };
    if (::pipe (fds) == 0)
    {
        wakeRead = fds[0];
        wakeWrite = fds[1];
        for (const auto fd : fds)
        {
            ::fcntl (fd, F_SETFL, ::fcntl (fd, F_GETFL) | O_NONBLOCK);
            ::fcntl (fd, F_SETFD, FD_CLOEXEC);
        }
    }
   #endif
}

MessageLoop::~MessageLoop()
{
   #if defined (__linux__)
    if (xDisplay != nullptr)
        XCloseDisplay (xDisplay);
   #endif
   #if defined (_WIN32)
    if (wakeEvent != nullptr) CloseHandle (wakeEvent);
   #else
    if (wakeRead >= 0) ::close (wakeRead);
    if (wakeWrite >= 0) ::close (wakeWrite);
   #endif
}

void MessageLoop::post (std::function<void()> work)
{
    {
        const std::scoped_lock lock (postedLock);
        posted.push_back (std::move (work));
    }
   #if defined (_WIN32)
    SetEvent (wakeEvent);
   #else
    const char byte = 1;
    [[maybe_unused]] const auto written = ::write (wakeWrite, &byte, 1);
   #endif
}

int MessageLoop::addTimer (int intervalMs, std::function<void()> work)
{
    const auto id = nextId++;
    const auto interval = std::max (1, intervalMs);
    timers[id] = { interval, nowMs() + interval, std::move (work) };
    return id;
}

void MessageLoop::removeTimer (int id) { timers.erase (id); }

int MessageLoop::addReader (int fd, std::function<void (int)> work)
{
   #if defined (_WIN32)
    (void) fd; (void) work;
    return 0;
   #else
    const auto id = nextId++;
    readers[id] = { fd, std::move (work) };
    return id;
   #endif
}

void MessageLoop::removeReader (int id) { readers.erase (id); }

void MessageLoop::runPosted()
{
    std::vector<std::function<void()>> now;
    {
        const std::scoped_lock lock (postedLock);
        now.swap (posted);
    }
    for (auto& work : now)
        work();
}

void MessageLoop::runTimers()
{
    const auto now = nowMs();
    std::vector<int> due;
    for (const auto& [id, timer] : timers)
        if (timer.due <= now)
            due.push_back (id);
    for (const auto id : due)
    {
        const auto found = timers.find (id);
        if (found == timers.end())
            continue;   // removed by an earlier handler this turn
        found->second.due = now + found->second.intervalMs;
        auto work = found->second.work;   // a copy: the handler may remove its own timer
        work();
    }
}

double MessageLoop::nextTimerDue() const
{
    auto due = std::numeric_limits<double>::max();
    for (const auto& [id, timer] : timers)
        due = std::min (due, timer.due);
    return due;
}

#if defined (__linux__)
Display* MessageLoop::display()
{
    if (! triedDisplay)
    {
        triedDisplay = true;
        xDisplay = XOpenDisplay (nullptr);
    }
    return xDisplay;
}

void MessageLoop::watchWindow (unsigned long window, std::function<void (const XEvent&)> handler)
{
    windowHandlers[window] = std::move (handler);
}

void MessageLoop::unwatchWindow (unsigned long window) { windowHandlers.erase (window); }

void MessageLoop::dispatchX11()
{
    if (xDisplay == nullptr)
        return;
    while (XPending (xDisplay) > 0)
    {
        XEvent event {};
        XNextEvent (xDisplay, &event);
        const auto found = windowHandlers.find (event.xany.window);
        if (found != windowHandlers.end())
        {
            auto handler = found->second;
            handler (event);
        }
    }
}
#endif

void MessageLoop::runFor (int maxWaitMs)
{
    runPosted();
    runTimers();

    const auto untilTimer = nextTimerDue() - nowMs();
    const auto waitMs = static_cast<int> (std::clamp (std::ceil (untilTimer), 0.0,
                                                      static_cast<double> (std::max (0, maxWaitMs))));

   #if defined (_WIN32)
    HANDLE handles[] { (HANDLE) wakeEvent };
    MsgWaitForMultipleObjectsEx (1, handles, static_cast<DWORD> (waitMs), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    MSG message {};
    while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage (&message);
        DispatchMessageW (&message);
    }
   #else
    std::vector<pollfd> fds;
    std::vector<int> ids;
    fds.push_back ({ wakeRead, POLLIN, 0 });
    ids.push_back (0);
   #if defined (__linux__)
    if (xDisplay != nullptr)
    {
        XFlush (xDisplay);
        fds.push_back ({ ConnectionNumber (xDisplay), POLLIN, 0 });
        ids.push_back (-1);
    }
   #endif
    for (const auto& [id, reader] : readers)
    {
        fds.push_back ({ reader.fd, POLLIN, 0 });
        ids.push_back (id);
    }

    auto wait = waitMs;
   #if defined (__linux__)
    if (xDisplay != nullptr && XPending (xDisplay) > 0)
        wait = 0;
   #elif defined (__APPLE__)
    // Cocoa's events do not wake poll(): wait in short steps, so a view's clicks and drawing
    // are never held back longer than this.
    wait = std::min (wait, 8);
   #endif
    int ready = 0;
    do { ready = ::poll (fds.data(), static_cast<nfds_t> (fds.size()), wait); }
    while (ready < 0 && errno == EINTR);

    if (ready > 0)
    {
        if ((fds[0].revents & POLLIN) != 0)
        {
            char drain[64];
            while (::read (wakeRead, drain, sizeof (drain)) > 0) {}
        }
        for (std::size_t i = 1; i < fds.size(); ++i)
        {
            if ((fds[i].revents & (POLLIN | POLLHUP | POLLERR)) == 0 || ids[i] <= 0)
                continue;
            const auto found = readers.find (ids[i]);
            if (found == readers.end())
                continue;
            auto work = found->second.work;
            work (fds[i].fd);
        }
    }
   #if defined (__linux__)
    dispatchX11();
   #elif defined (__APPLE__)
    turnCocoaEvents();
   #endif
   #endif

    runPosted();
    runTimers();
}

} // namespace conspire::host::worker
