// Main-thread work and timers for the VST3 adapter, on each platform's own terms.
#include "Vst3.h"
#include <algorithm>
#include <functional>
#include <map>
#include <thread>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <cwchar>
#elif defined(__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
 #include <dispatch/dispatch.h>
 #include <pthread.h>
#else
 #include <cerrno>
 #include <chrono>
 #include <mutex>
 #include <vector>
 #include <poll.h>
 #include <sys/eventfd.h>
 #include <unistd.h>
#endif

namespace vst3
{
#ifdef _WIN32
// A message-only window of the thread that initialised the plug-in: posted messages and WM_TIMER
// arrive there whatever loop the host runs.
struct Loop::Impl
{
    static constexpr UINT wakeMessage = WM_APP + 0x351;
    Client& client;
    HWND window = nullptr;
    std::atomic<bool> posted { false };
    DWORD thread = GetCurrentThreadId();
    clap_id next = 1;

    static HINSTANCE module()
    {
        static int anchor;
        HMODULE handle {};
        GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR> (&anchor), &handle);
        return handle;
    }

    // Two exported panels in one host are two modules: each window class is named after its module.
    static const wchar_t* className()
    {
        static wchar_t name[64];
        if (!name[0]) std::swprintf (name, 64, L"CONspireVst3Loop%p", static_cast<void*> (module()));
        return name;
    }

    static LRESULT CALLBACK procedure (HWND window, UINT message, WPARAM w, LPARAM l)
    {
        auto* self = reinterpret_cast<Impl*> (GetWindowLongPtrW (window, GWLP_USERDATA));
        if (self && message == wakeMessage)
        {
            self->posted.store (false);
            self->client.pump();
            return 0;
        }
        if (self && message == WM_TIMER)
        {
            self->client.timer (clap_id (w));
            return 0;
        }
        return DefWindowProcW (window, message, w, l);
    }

    explicit Impl (Client& c) : client (c)
    {
        WNDCLASSEXW type {};
        type.cbSize = sizeof type;
        type.lpfnWndProc = procedure;
        type.hInstance = module();
        type.lpszClassName = className();
        RegisterClassExW (&type); // fails harmlessly when another instance registered it
        window = CreateWindowExW (0, className(), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, module(), nullptr);
        if (!window)
        {
            // Another instance, ending on another thread, can unregister the class between
            // the two calls above (its own window was the last to use it). Once more, then.
            RegisterClassExW (&type);
            window = CreateWindowExW (0, className(), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, module(), nullptr);
        }
        if (window) SetWindowLongPtrW (window, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (this));
    }

    ~Impl()
    {
        if (window) DestroyWindow (window);
        // Windows keeps a module's classes after it unloads. Another module loaded at the same
        // address would find this one registered, with a window procedure that is gone. It is
        // refused while another instance's window still uses the class, and that is right.
        UnregisterClassW (className(), module());
    }
};

void Loop::post()
{
    if (impl->window && !impl->posted.exchange (true)) PostMessageW (impl->window, Impl::wakeMessage, 0, 0);
}

bool Loop::addTimer (uint32_t ms, clap_id& id)
{
    if (!impl->window) return false;
    id = impl->next++;
    return SetTimer (impl->window, UINT_PTR (id), std::max<uint32_t> (ms, USER_TIMER_MINIMUM), nullptr) != 0;
}

bool Loop::removeTimer (clap_id id) { return impl->window && KillTimer (impl->window, UINT_PTR (id)); }
bool Loop::addDescriptor (int, clap_posix_fd_flags_t) { return false; }
bool Loop::modifyDescriptor (int, clap_posix_fd_flags_t) { return false; }
bool Loop::removeDescriptor (int) { return false; }
bool Loop::isMain() const { return GetCurrentThreadId() == impl->thread; }
bool Loop::onHostThread() const { return isMain(); }
void Loop::useHostLoop (Linux::IRunLoop*) {}
void Loop::useFrameLoop (Linux::IRunLoop*) {}
bool Loop::served() const { return true; }

#elif defined(__APPLE__)
// The main dispatch queue for posted work, and timers on the main run loop.
struct Loop::Impl
{
    struct Token { Impl* impl; };
    struct Timer
    {
        Impl* impl;
        clap_id id;
        CFRunLoopTimerRef ref = nullptr;
    };
    Client& client;
    std::shared_ptr<Token> token;
    std::atomic<bool> posted { false };
    std::map<clap_id, std::unique_ptr<Timer>> timers;
    clap_id next = 1;

    explicit Impl (Client& c) : client (c), token (std::make_shared<Token> (Token { this })) {}
    ~Impl()
    {
        token->impl = nullptr;
        for (auto& [id, timer] : timers)
        {
            CFRunLoopTimerInvalidate (timer->ref);
            CFRelease (timer->ref);
        }
    }
};

void Loop::post()
{
    if (impl->posted.exchange (true)) return;
    auto* token = new std::shared_ptr<Impl::Token> (impl->token);
    dispatch_async_f (dispatch_get_main_queue(), token, [] (void* context)
    {
        auto* token = static_cast<std::shared_ptr<Impl::Token>*> (context);
        if (auto* self = (*token)->impl)
        {
            self->posted.store (false);
            self->client.pump();
        }
        delete token;
    });
}

bool Loop::addTimer (uint32_t ms, clap_id& id)
{
    auto timer = std::make_unique<Impl::Timer> (Impl::Timer { impl.get(), impl->next++ });
    const double seconds = std::max<uint32_t> (ms, 1) / 1000.0;
    CFRunLoopTimerContext context { 0, timer.get(), nullptr, nullptr, nullptr };
    timer->ref = CFRunLoopTimerCreate (kCFAllocatorDefault, CFAbsoluteTimeGetCurrent() + seconds, seconds, 0, 0,
        [] (CFRunLoopTimerRef, void* info)
        {
            auto* t = static_cast<Impl::Timer*> (info);
            t->impl->client.timer (t->id);
        }, &context);
    if (!timer->ref) return false;
    CFRunLoopAddTimer (CFRunLoopGetMain(), timer->ref, kCFRunLoopCommonModes);
    id = timer->id;
    impl->timers[id] = std::move (timer);
    return true;
}

bool Loop::removeTimer (clap_id id)
{
    auto it = impl->timers.find (id);
    if (it == impl->timers.end()) return false;
    CFRunLoopTimerInvalidate (it->second->ref);
    CFRelease (it->second->ref);
    impl->timers.erase (it);
    return true;
}

bool Loop::addDescriptor (int, clap_posix_fd_flags_t) { return false; }
bool Loop::modifyDescriptor (int, clap_posix_fd_flags_t) { return false; }
bool Loop::removeDescriptor (int) { return false; }
bool Loop::isMain() const { return pthread_main_np() != 0; }
bool Loop::onHostThread() const { return isMain(); }
void Loop::useHostLoop (Linux::IRunLoop*) {}
void Loop::useFrameLoop (Linux::IRunLoop*) {}
bool Loop::served() const { return true; }

#else
namespace
{
thread_local bool standingIn = false;
}

struct TimerHandler final : Linux::ITimerHandler
{
    std::function<void()> call;
    Counted counter;
    explicit TimerHandler (std::function<void()> c) : call (std::move (c)) {}
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        if (same (iid, FUnknown_iid) || same (iid, Linux::ITimerHandler_iid))
        {
            *obj = static_cast<Linux::ITimerHandler*> (this);
            addRef();
            return kResultOk;
        }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return counter.retain(); }
    uint32 PLUGIN_API release() override { return counter.drop (this); }
    // The call may remove its own timer: keep the handler and the function alive until it returns.
    void PLUGIN_API onTimer() override
    {
        addRef();
        if (auto c = call) c();
        release();
    }
};

struct EventHandler final : Linux::IEventHandler
{
    std::function<void (int)> call;
    Counted counter;
    explicit EventHandler (std::function<void (int)> c) : call (std::move (c)) {}
    tresult PLUGIN_API queryInterface (const TUID iid, void** obj) override
    {
        if (same (iid, FUnknown_iid) || same (iid, Linux::IEventHandler_iid))
        {
            *obj = static_cast<Linux::IEventHandler*> (this);
            addRef();
            return kResultOk;
        }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return counter.retain(); }
    uint32 PLUGIN_API release() override { return counter.drop (this); }
    void PLUGIN_API onFDIsSet (Linux::FileDescriptor fd) override
    {
        addRef();
        if (auto c = call) c (fd);
        release();
    }
};

// Linux has no main loop of its own to lend: the host's IRunLoop serves, from the host context or
// the editor's frame. With neither, a thread of ours stands in for the main thread: it polls the
// wake descriptor, the plug-in's descriptors and its timers, and runs them under the plug-in's main
// lock. It runs only the plug-in's own work; the host hears what came of it on its own thread.
struct Loop::Impl
{
    struct Timer
    {
        uint32_t ms;
        TimerHandler* handler;
        std::chrono::steady_clock::time_point due;
    };
    struct Descriptor
    {
        clap_posix_fd_flags_t flags;
        EventHandler* handler;
        bool closed = false; // poll() said the descriptor is not open: told once, then left alone
    };

    Client& client;
    std::thread::id main = std::this_thread::get_id();
    Linux::IRunLoop* hostLoop = nullptr;
    Linux::IRunLoop* frameLoop = nullptr;
    Linux::IRunLoop* attached = nullptr;
    int wake = -1, nudger = -1;
    EventHandler* waker = nullptr;
    std::atomic<bool> pending { false };

    // Shared with the stand-in thread, which may also be the one changing them.
    std::recursive_mutex mutex;
    std::map<clap_id, Timer> timers;
    std::map<int, Descriptor> descriptors;
    clap_id next = 1;
    bool stop = false, standIn = true;
    std::thread worker;

    explicit Impl (Client& c) : client (c)
    {
        wake = eventfd (0, EFD_NONBLOCK | EFD_CLOEXEC);
        nudger = eventfd (0, EFD_NONBLOCK | EFD_CLOEXEC);
        waker = new EventHandler ([this] (int)
        {
            drain (wake);
            if (pending.exchange (false)) client.pump();
        });
        worker = std::thread ([this] { run(); });
    }

    ~Impl()
    {
        {
            std::lock_guard guard (mutex);
            stop = true;
        }
        nudge();
        worker.join();
        rehome (nullptr);
        for (auto& [id, t] : timers) { t.handler->call = {}; t.handler->release(); }
        for (auto& [fd, d] : descriptors) { d.handler->call = {}; d.handler->release(); }
        waker->call = {};
        waker->release();
        if (hostLoop) hostLoop->release();
        if (frameLoop) frameLoop->release();
        if (wake >= 0) close (wake);
        if (nudger >= 0) close (nudger);
    }

    static void drain (int fd)
    {
        uint64_t count;
        while (read (fd, &count, sizeof count) > 0) {}
    }

    void nudge()
    {
        const uint64_t one = 1;
        if (nudger >= 0) (void) !write (nudger, &one, sizeof one);
    }

    // Move the wake descriptor, the timers and the descriptors onto the loop that serves now.
    void rehome (Linux::IRunLoop* loop)
    {
        {
            std::lock_guard guard (mutex);
            if (loop != attached)
            {
                if (attached)
                {
                    attached->unregisterEventHandler (waker);
                    for (auto& [id, t] : timers) attached->unregisterTimer (t.handler);
                    for (auto& [fd, d] : descriptors) attached->unregisterEventHandler (d.handler);
                }
                attached = loop;
                if (attached)
                {
                    attached->registerEventHandler (waker, wake);
                    for (auto& [id, t] : timers) attached->registerTimer (t.handler, t.ms);
                    for (auto& [fd, d] : descriptors) attached->registerEventHandler (d.handler, fd);
                }
            }
            standIn = !attached;
            auto now = std::chrono::steady_clock::now();
            for (auto& [id, t] : timers) t.due = now + std::chrono::milliseconds (t.ms);
        }
        nudge();
    }

    void choose() { rehome (hostLoop ? hostLoop : frameLoop); }

    static short events (clap_posix_fd_flags_t flags)
    {
        return short ((flags & CLAP_POSIX_FD_READ ? POLLIN : 0) | (flags & CLAP_POSIX_FD_WRITE ? POLLOUT : 0));
    }

    static clap_posix_fd_flags_t flagsOf (short revents)
    {
        clap_posix_fd_flags_t flags = 0;
        if (revents & POLLIN) flags |= CLAP_POSIX_FD_READ;
        if (revents & POLLOUT) flags |= CLAP_POSIX_FD_WRITE;
        if (revents & (POLLERR | POLLHUP | POLLNVAL)) flags |= CLAP_POSIX_FD_ERROR;
        return flags;
    }

    void run()
    {
        using namespace std::chrono;
        std::vector<pollfd> fds;
        for (;;)
        {
            int timeout = -1;
            fds.assign (1, pollfd { nudger, POLLIN, 0 });
            {
                std::lock_guard guard (mutex);
                if (stop) return;
                if (standIn)
                {
                    fds.push_back ({ wake, POLLIN, 0 });
                    for (auto& [fd, d] : descriptors)
                        if (!d.closed) fds.push_back ({ fd, events (d.flags), 0 });
                    const auto now = steady_clock::now();
                    for (auto& [id, t] : timers)
                    {
                        const auto left = int (std::max<int64_t> (0, duration_cast<milliseconds> (t.due - now).count() + 1));
                        timeout = timeout < 0 ? left : std::min (timeout, left);
                    }
                }
            }
            if (poll (fds.data(), nfds_t (fds.size()), timeout) < 0 && errno != EINTR)
                std::this_thread::sleep_for (milliseconds (10));
            if (fds[0].revents) drain (nudger);

            bool posted = false;
            std::vector<clap_id> fire;
            std::vector<std::pair<int, clap_posix_fd_flags_t>> ready;
            {
                std::lock_guard guard (mutex);
                if (stop) return;
                if (!standIn) continue;
                if (fds.size() > 1 && fds[1].revents) drain (wake);
                posted = pending.exchange (false);
                const auto now = steady_clock::now();
                for (auto& [id, t] : timers)
                    if (t.due <= now)
                    {
                        fire.push_back (id);
                        t.due = now + milliseconds (std::max<uint32_t> (t.ms, 1));
                    }
                for (size_t i = 2; i < fds.size(); ++i)
                {
                    auto it = descriptors.find (fds[i].fd);
                    if (!fds[i].revents || it == descriptors.end()) continue;
                    if (fds[i].revents & POLLNVAL) it->second.closed = true;
                    ready.emplace_back (fds[i].fd, flagsOf (fds[i].revents));
                }
            }
            if (!posted && fire.empty() && ready.empty()) continue;

            // The main lock is the plug-in's; never wait on it while being asked to stop.
            std::unique_lock main (client.mainLock(), std::defer_lock);
            while (!main.try_lock())
            {
                {
                    std::lock_guard check (mutex);
                    if (stop) return;
                }
                std::this_thread::sleep_for (milliseconds (1));
            }
            standingIn = true;
            if (posted) client.pump();
            for (auto id : fire)
            {
                bool still;
                {
                    std::lock_guard guard (mutex);
                    still = timers.contains (id);
                }
                if (still) client.timer (id);
            }
            for (auto [fd, flags] : ready)
            {
                bool still;
                {
                    std::lock_guard guard (mutex);
                    still = descriptors.contains (fd);
                }
                if (still) client.fdReady (fd, flags);
            }
            standingIn = false;
        }
    }
};

void Loop::post()
{
    if (impl->pending.exchange (true)) return;
    const uint64_t one = 1;
    if (impl->wake >= 0) (void) !write (impl->wake, &one, sizeof one);
}

bool Loop::addTimer (uint32_t ms, clap_id& id)
{
    std::lock_guard guard (impl->mutex);
    id = impl->next++;
    auto* handler = new TimerHandler ([this, id] { impl->client.timer (id); });
    impl->timers[id] = { ms, handler, std::chrono::steady_clock::now() + std::chrono::milliseconds (ms) };
    if (impl->attached) impl->attached->registerTimer (handler, ms);
    impl->nudge();
    return true;
}

bool Loop::removeTimer (clap_id id)
{
    std::lock_guard guard (impl->mutex);
    auto it = impl->timers.find (id);
    if (it == impl->timers.end()) return false;
    auto* handler = it->second.handler;
    impl->timers.erase (it);
    if (impl->attached) impl->attached->unregisterTimer (handler);
    handler->call = {};
    handler->release();
    return true;
}

bool Loop::addDescriptor (int fd, clap_posix_fd_flags_t flags)
{
    std::lock_guard guard (impl->mutex);
    if (fd < 0 || impl->descriptors.contains (fd)) return false;
    auto* handler = new EventHandler ([this] (int ready)
    {
        clap_posix_fd_flags_t flags = 0;
        {
            std::lock_guard guard (impl->mutex);
            auto it = impl->descriptors.find (ready);
            if (it == impl->descriptors.end()) return;
            // IEventHandler says only that the descriptor is ready: for reading, if it was asked.
            flags = it->second.flags & CLAP_POSIX_FD_READ ? CLAP_POSIX_FD_READ : it->second.flags;
        }
        impl->client.fdReady (ready, flags);
    });
    impl->descriptors[fd] = { flags, handler };
    if (impl->attached) impl->attached->registerEventHandler (handler, fd);
    impl->nudge();
    return true;
}

bool Loop::modifyDescriptor (int fd, clap_posix_fd_flags_t flags)
{
    std::lock_guard guard (impl->mutex);
    auto it = impl->descriptors.find (fd);
    if (it == impl->descriptors.end()) return false;
    it->second.flags = flags;
    it->second.closed = false;
    impl->nudge();
    return true;
}

bool Loop::removeDescriptor (int fd)
{
    std::lock_guard guard (impl->mutex);
    auto it = impl->descriptors.find (fd);
    if (it == impl->descriptors.end()) return false;
    if (impl->attached) impl->attached->unregisterEventHandler (it->second.handler);
    it->second.handler->call = {};
    it->second.handler->release();
    impl->descriptors.erase (it);
    impl->nudge();
    return true;
}

bool Loop::isMain() const { return standingIn || std::this_thread::get_id() == impl->main; }
bool Loop::onHostThread() const { return !standingIn && std::this_thread::get_id() == impl->main; }

void Loop::useHostLoop (Linux::IRunLoop* loop)
{
    if (loop) loop->addRef();
    if (impl->hostLoop) impl->hostLoop->release();
    impl->hostLoop = loop;
    impl->choose();
}

void Loop::useFrameLoop (Linux::IRunLoop* loop)
{
    if (loop == impl->frameLoop) return;
    if (loop) loop->addRef();
    auto* old = impl->frameLoop;
    impl->frameLoop = loop;
    impl->choose();
    if (old) old->release();
}

bool Loop::served() const { return impl->attached != nullptr; }
#endif

Loop::Loop (Client& client) : impl (std::make_unique<Impl> (client)) {}
Loop::~Loop() = default;
}
