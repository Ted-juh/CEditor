// cw/MessageLoop.h — the main thread's event loop, for the programs of the Modus Operandi plan
// (step 17). GTK's main loop on Linux, a Win32 message pump on Windows, NSApplication on macOS.
//
// A program calls initialise() once, on its main thread, before it makes any window, then run().
// Everything here that takes a function runs it on that main thread.
//
// A plug-in never calls initialise() or run(): its host owns the loop. A WebView inside a plug-in
// works without them (cw/WebView.h).

#pragma once

#include <functional>
#include <memory>

namespace cw
{

// Starts the platform's windowing on this thread, which becomes the main thread. On Windows it
// also makes the process per-monitor DPI aware, so windows are sharp on every screen. Returns
// false when there is no display to show windows on (a Linux session with no X or Wayland).
bool initialise();

// Runs the loop until stop() is called.
void run();

// Ends run(). Safe from any thread.
void stop();

// Whether this is the thread initialise() was called on.
bool isMainThread();

// Runs `work` on the main thread, soon. Safe from any thread.
void post (std::function<void()> work);

// Runs `work` on the main thread once, after `milliseconds`. Safe from any thread.
void after (int milliseconds, std::function<void()> work);

// Calls `tick` on the main thread every `milliseconds` until `tick` returns false, clear() is
// called, or the Timer is destroyed. Make, clear and destroy it on the main thread. A Timer may
// be cleared, replaced or destroyed from inside its own tick.
class Timer
{
public:
    Timer() = default;
    Timer (int milliseconds, std::function<bool()> tick);
    ~Timer();

    Timer (Timer&&) noexcept;
    Timer& operator= (Timer&&) noexcept;
    Timer (const Timer&) = delete;
    Timer& operator= (const Timer&) = delete;

    void clear();
    bool isRunning() const;

    struct State;

private:
    std::shared_ptr<State> state;
};

} // namespace cw
