// cw::MessageLoop on Linux: GTK 3's main loop. GLib's idle and timeout sources may be added from
// any thread, and they run on the thread that runs the default main context, which gtk_main does.

#include "cw/MessageLoop.h"

#include <gtk/gtk.h>

#include <atomic>
#include <thread>

namespace cw
{

namespace
{
std::thread::id mainThread;
std::atomic<bool> stopRequested { false };

using Work = std::function<void()>;

gboolean runOnce (gpointer data)
{
    (*static_cast<Work*> (data))();
    return G_SOURCE_REMOVE;
}

void deleteWork (gpointer data) { delete static_cast<Work*> (data); }
} // namespace

bool initialise()
{
    mainThread = std::this_thread::get_id();
    return gtk_init_check (nullptr, nullptr) != FALSE;
}

void run()
{
    // A stop() that came before run() (a window that failed as it opened) still ends it.
    if (stopRequested.exchange (false))
        return;
    gtk_main();
}

void stop()
{
    post ([]
    {
        if (gtk_main_level() > 0)
            gtk_main_quit();
        else
            stopRequested = true;
    });
}

bool isMainThread() { return std::this_thread::get_id() == mainThread; }

void post (std::function<void()> work)
{
    if (work)
        g_idle_add_full (G_PRIORITY_DEFAULT, runOnce, new Work (std::move (work)), deleteWork);
}

void after (int milliseconds, std::function<void()> work)
{
    if (work)
        g_timeout_add_full (G_PRIORITY_DEFAULT, static_cast<guint> (milliseconds < 0 ? 0 : milliseconds),
                            runOnce, new Work (std::move (work)), deleteWork);
}

// ---------------------------------------------------------------------------------------------

struct Timer::State
{
    std::function<bool()> tick;
    guint source = 0;
};

namespace
{
using StateRef = std::shared_ptr<Timer::State>;

gboolean tickTimer (gpointer data)
{
    // A copy: the tick may clear, replace or destroy the Timer, and with it the source's own reference.
    auto state = *static_cast<StateRef*> (data);
    if (state->source == 0)
        return G_SOURCE_REMOVE;
    const auto source = state->source;
    const bool again = state->tick();
    if (state->source != source)
        return G_SOURCE_REMOVE;   // cleared from inside the tick: the source is gone already
    if (! again)
    {
        state->source = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

void deleteStateRef (gpointer data) { delete static_cast<StateRef*> (data); }
} // namespace

Timer::Timer (int milliseconds, std::function<bool()> tick)
{
    if (! tick)
        return;
    state = std::make_shared<State>();
    state->tick = std::move (tick);
    state->source = g_timeout_add_full (G_PRIORITY_DEFAULT, static_cast<guint> (milliseconds < 1 ? 1 : milliseconds),
                                        tickTimer, new StateRef (state), deleteStateRef);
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
    if (const auto source = state->source; source != 0)
    {
        state->source = 0;
        g_source_remove (source);
    }
    state.reset();
}

bool Timer::isRunning() const { return state != nullptr && state->source != 0; }

} // namespace cw
