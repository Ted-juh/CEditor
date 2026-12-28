#pragma once

// MessageLoop — the worker's message thread, ours (Modus Operandi plan, step 14).
//
// A plug-in is created, given its state and shown on one thread, and the worker's main thread is
// that thread. This is what turns it: work posted from the control thread, timers (a CLAP
// plug-in's, a VST3 run loop's), file descriptors a plug-in asks to be told about (the Linux VST3
// run loop, CLAP's POSIX fd support), and the platform's own window events (X11 on Linux, the
// thread's message queue on Windows, Cocoa's events and the main run loop on macOS). One turn,
// runFor (ms), does all of it once and waits at most `ms` for something to do.
//
// Everything but post() is for the message thread only. A handler may add or remove timers and
// descriptors while it runs, its own included.

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

#if defined (__linux__)
 typedef struct _XDisplay Display;
 union _XEvent;
#endif

namespace conspire::host::worker
{

class MessageLoop
{
public:
    MessageLoop();
    ~MessageLoop();

    MessageLoop (const MessageLoop&) = delete;
    MessageLoop& operator= (const MessageLoop&) = delete;

    /** Any thread: runs `work` on the message thread at its next turn. */
    void post (std::function<void()> work);

    /** Runs `work` every `intervalMs` until removed; returns its id (never 0). */
    int addTimer (int intervalMs, std::function<void()> work);
    void removeTimer (int id);

    /** Calls `work (fd)` when `fd` can be read. POSIX only; returns its id (never 0), 0 on Windows. */
    int addReader (int fd, std::function<void (int)> work);
    void removeReader (int id);

    /** One turn: everything that is due, waiting at most `maxWaitMs` for the first of it. */
    void runFor (int maxWaitMs);

   #if defined (__linux__)
    /** The worker's own connection to the X server, opened on first use (nullptr: no display). */
    Display* display();
    /** Called with every event for `window` that the worker's own connection receives. */
    void watchWindow (unsigned long window, std::function<void (const _XEvent&)> handler);
    void unwatchWindow (unsigned long window);
   #endif

    static MessageLoop& instance();

private:
    struct Timer { int intervalMs; double due; std::function<void()> work; };
    struct Reader { int fd; std::function<void (int)> work; };

    void runPosted();
    void runTimers();
    double nextTimerDue() const;

    std::mutex postedLock;
    std::vector<std::function<void()>> posted;
    std::map<int, Timer> timers;
    std::map<int, Reader> readers;
    int nextId = 1;

   #if defined (_WIN32)
    void* wakeEvent = nullptr;
   #else
    int wakeRead = -1, wakeWrite = -1;
   #endif
   #if defined (__linux__)
    void dispatchX11();
    Display* xDisplay = nullptr;
    bool triedDisplay = false;
    std::map<unsigned long, std::function<void (const _XEvent&)>> windowHandlers;
   #endif
};

} // namespace conspire::host::worker
