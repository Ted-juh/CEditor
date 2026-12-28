// cw::MessageLoop on Windows: the thread's message queue, with a message-only window of our own to
// receive the work posted from other threads (a message of our own) and the timers (WM_TIMER).

#include "cw/MessageLoop.h"
#include "Win32.h"

#include <ole2.h>

#include <atomic>
#include <deque>
#include <map>
#include <mutex>

namespace cw
{

struct Timer::State
{
    std::function<bool()> tick;
    UINT_PTR id = 0;
};

namespace
{
constexpr UINT runPostedMessage = WM_APP + 1;

DWORD mainThread = 0;
HWND loopWindow = nullptr;
std::atomic<bool> stopRequested { false };
bool running = false;

std::mutex postedLock;
std::deque<std::function<void()>> posted;

// Main thread only.
UINT_PTR nextTimerId = 1;
std::map<UINT_PTR, std::shared_ptr<Timer::State>> repeating;
std::map<UINT_PTR, std::function<void()>> once;

void runPosted()
{
    for (;;)
    {
        std::function<void()> work;
        {
            std::lock_guard guard (postedLock);
            if (posted.empty())
                return;
            work = std::move (posted.front());
            posted.pop_front();
        }
        if (work)
            work();
    }
}

void timerFired (UINT_PTR id)
{
    if (auto found = once.find (id); found != once.end())
    {
        KillTimer (loopWindow, id);
        auto work = std::move (found->second);
        once.erase (found);
        if (work)
            work();
        return;
    }
    if (auto found = repeating.find (id); found != repeating.end())
    {
        auto state = found->second;   // the tick may clear or destroy the Timer
        if (! state->tick())
        {
            if (state->id == id)
            {
                KillTimer (loopWindow, id);
                repeating.erase (id);
                state->id = 0;
            }
        }
    }
}

LRESULT CALLBACK loopProc (HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == runPostedMessage)
    {
        runPosted();
        return 0;
    }
    if (message == WM_TIMER)
    {
        timerFired (static_cast<UINT_PTR> (wParam));
        return 0;
    }
    return DefWindowProcW (window, message, wParam, lParam);
}

void makeProcessDpiAware()
{
    // Per-monitor v2 where Windows has it (10, 1703 on), so windows are sharp on every screen and
    // child windows (a plug-in's editor) are scaled with them.
    if (SetProcessDpiAwarenessContext (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        return;
    if (SetProcessDpiAwarenessContext (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE))
        return;
    SetProcessDPIAware();
}
} // namespace

bool initialise()
{
    mainThread = GetCurrentThreadId();
    makeProcessDpiAware();
    // A single-threaded apartment, which WebView2 and the system's dialogs need.
    OleInitialize (nullptr);

    if (loopWindow == nullptr)
    {
        WNDCLASSEXW windowClass {};
        windowClass.cbSize = sizeof (windowClass);
        windowClass.lpfnWndProc = loopProc;
        windowClass.hInstance = win32::thisModule();
        windowClass.lpszClassName = L"cw.loop";
        RegisterClassExW (&windowClass);
        loopWindow = CreateWindowExW (0, L"cw.loop", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, win32::thisModule(), nullptr);
    }
    return loopWindow != nullptr;
}

void run()
{
    if (stopRequested.exchange (false))
        return;
    running = true;
    MSG message;
    while (GetMessageW (&message, nullptr, 0, 0) > 0)
    {
        TranslateMessage (&message);
        DispatchMessageW (&message);
    }
    running = false;
}

void stop()
{
    post ([]
    {
        if (running)
            PostQuitMessage (0);
        else
            stopRequested = true;
    });
}

bool isMainThread() { return GetCurrentThreadId() == mainThread; }

void post (std::function<void()> work)
{
    if (! work)
        return;
    {
        std::lock_guard guard (postedLock);
        posted.push_back (std::move (work));
    }
    if (loopWindow != nullptr)
        PostMessageW (loopWindow, runPostedMessage, 0, 0);
}

void after (int milliseconds, std::function<void()> work)
{
    if (! work)
        return;
    if (! isMainThread())
    {
        post ([milliseconds, work = std::move (work)]() mutable { after (milliseconds, std::move (work)); });
        return;
    }
    if (loopWindow == nullptr)
        return;
    const auto id = nextTimerId++;
    once[id] = std::move (work);
    SetTimer (loopWindow, id, static_cast<UINT> (milliseconds < USER_TIMER_MINIMUM ? USER_TIMER_MINIMUM : milliseconds), nullptr);
}

// ---------------------------------------------------------------------------------------------

Timer::Timer (int milliseconds, std::function<bool()> tick)
{
    if (! tick || loopWindow == nullptr)
        return;
    state = std::make_shared<State>();
    state->tick = std::move (tick);
    state->id = nextTimerId++;
    repeating[state->id] = state;
    SetTimer (loopWindow, state->id, static_cast<UINT> (milliseconds < USER_TIMER_MINIMUM ? USER_TIMER_MINIMUM : milliseconds), nullptr);
}

Timer::~Timer() { clear(); }

Timer::Timer (Timer&& other) noexcept : state (std::move (other.state)) {}

Timer& Timer::operator= (Timer&& other) noexcept
{
    if (this != &other)
    {
        clear();
        state = std::move (other.state);
    }
    return *this;
}

void Timer::clear()
{
    if (state == nullptr)
        return;
    if (const auto id = state->id; id != 0)
    {
        state->id = 0;
        KillTimer (loopWindow, id);
        repeating.erase (id);
    }
    state.reset();
}

bool Timer::isRunning() const { return state != nullptr && state->id != 0; }

} // namespace cw
