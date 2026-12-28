// EditorWindows — see EditorWindows.h. Ported in behaviour from the old program's floating editor
// windows and its isolated editor component: one native window per part, the worker's editor a
// child of it, the window sized by the editor, and a closed window reported to the service.

#include "EditorWindows.h"
#include "IsolatedPluginProxy.h"

// The message loop first: on Linux it brings in GTK, which the window needs.
#include "choc/gui/choc_MessageLoop.h"
#include "choc/gui/choc_DesktopWindow.h"

#if CHOC_LINUX
 #include <gdk/gdkx.h>
#endif

#include <algorithm>
#include <atomic>
#include <thread>
#include <cstdint>
#include <utility>

namespace conspire::host
{

namespace
{
constexpr std::uint32_t pollIntervalMs = 100;
constexpr int defaultWidth = 640, defaultHeight = 480;

/** The handle the worker makes its editor a child of: the HWND on Windows, the X11 window on
    Linux (0 where there is none, such as GTK on Wayland). */
std::int64_t parentHandleFor (choc::ui::DesktopWindow& window)
{
   #if defined (_WIN32)
    return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (window.getWindowHandle()));
   #elif CHOC_LINUX
    auto* widget = static_cast<GtkWidget*> (window.getWindowHandle());
    if (widget == nullptr)
        return 0;
    gtk_widget_realize (widget);
    auto* gdkWindow = gtk_widget_get_window (widget);
    if (gdkWindow == nullptr || ! GDK_IS_X11_WINDOW (gdkWindow))
        return 0;
    // The worker checks the window exists on its own connection: make sure the server has it.
    gdk_display_sync (gtk_widget_get_display (widget));
    return static_cast<std::int64_t> (gdk_x11_window_get_xid (gdkWindow));
   #else
    (void) window;
    return 0;     // macOS: not done (EditorWindows.h)
   #endif
}

/** Places the worker's editor at the window's top left and makes the window's inside its size. */
void fitWindowToEditor (choc::ui::DesktopWindow& window, [[maybe_unused]] std::int64_t editor, int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
   #if defined (_WIN32)
    // Both processes are per-monitor DPI aware, so the worker's size is in our pixels. The
    // worker leaves its window off screen until we place it.
    auto parent = static_cast<HWND> (window.getWindowHandle());
    if (auto child = reinterpret_cast<HWND> (static_cast<std::intptr_t> (editor)); IsWindow (child))
        SetWindowPos (child, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    RECT r { 0, 0, width, height };
    AdjustWindowRectEx (&r, static_cast<DWORD> (GetWindowLongW (parent, GWL_STYLE)), FALSE,
                        static_cast<DWORD> (GetWindowLongW (parent, GWL_EXSTYLE)));
    SetWindowPos (parent, nullptr, 0, 0, r.right - r.left, r.bottom - r.top,
                  SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
   #elif CHOC_LINUX
    // The worker made its window at (0, 0) inside ours; GTK sizes in its own scaled units.
    auto* widget = static_cast<GtkWidget*> (window.getWindowHandle());
    const auto scale = std::max (1, gtk_widget_get_scale_factor (widget));
    gtk_window_resize (GTK_WINDOW (widget), std::max (1, width / scale), std::max (1, height / scale));
   #else
    (void) window;
   #endif
}
} // namespace

struct EditorWindows::Window
{
    std::string partId;
    IsolatedPluginProxy* proxy = nullptr;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    choc::messageloop::Timer poll;
    std::int64_t editorHandle = 0;
    int width = 0, height = 0;
    bool wasReady = false;
    bool closing = false;

    // The worker is asked for the editor's state on a thread of its own, one question at a time,
    // so a worker that is slow to answer never holds up this program's windows. The answer is
    // read on the main thread by the poll; close() waits for a question still out before the
    // proxy can go.
    struct EditorState
    {
        bool answered = false;
        std::string state;
        std::int64_t handle = 0;
        int width = 0, height = 0, openMs = 0;
    };
    std::thread asking;
    std::atomic<bool> done { false };
    EditorState answer;

    void ask()
    {
        done = false;
        asking = std::thread ([this]
        {
            EditorState s;
            int stallMs = 0, prewarmMs = 0;
            bool reused = false, prewarmed = false;
            s.answered = proxy->sendEditorStatus (s.state, s.handle, s.width, s.height, stallMs, s.openMs,
                                                 reused, prewarmMs, prewarmed);
            answer = s;
            done = true;
        });
    }

    void finishAsking()
    {
        if (asking.joinable())
            asking.join();
    }
};

EditorWindows::EditorWindows (std::function<void (const std::string&)> onUserCloseToUse,
                              std::function<void (const std::string&)> logToUse)
    : onUserClose (std::move (onUserCloseToUse)), log (std::move (logToUse))
{
}

EditorWindows::~EditorWindows()
{
    *alive = false;
    closeAll();
}

void EditorWindows::preferPluginWindowSystem()
{
   #if CHOC_LINUX
    gdk_set_allowed_backends ("x11");
   #endif
}

InstrumentHostService::EditorWindowHooks EditorWindows::windowHooks()
{
    InstrumentHostService::EditorWindowHooks hooks;
    hooks.show = [this] (const std::string& id, cr::Processor& p, const std::string& title) { show (id, p, title); };
    hooks.close = [this] (const std::string& id) { close (id); };
    hooks.closeAll = [this] { closeAll(); };
    return hooks;
}

InstrumentHostService::EditorPaneHooks EditorWindows::paneHooks()
{
    InstrumentHostService::EditorPaneHooks hooks;
    hooks.show = [this] (const std::string& id, cr::Processor& p, const std::string& title) { show (id, p, title); };
    hooks.close = [this] (const std::string& id) { close (id); };
    hooks.closeAll = [this] { closeAll(); };
    return hooks;
}

void EditorWindows::show (const std::string& partId, cr::Processor& processor, const std::string& title)
{
    // One editor per processor: showing an open one again brings it forward.
    if (const auto found = windows.find (partId); found != windows.end())
    {
        found->second->window->toFront();
        return;
    }

    auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor);
    if (proxy == nullptr)
        return;     // only the worker's plug-ins have an editor to show

    auto w = std::make_unique<Window>();
    w->partId = partId;
    w->proxy = proxy;
    const auto place = remembered.count (partId) != 0 ? remembered[partId]
                                                       : Place { 120, 120, defaultWidth, defaultHeight };
    w->window = std::make_unique<choc::ui::DesktopWindow> (choc::ui::Bounds { place.x, place.y, place.width, place.height });
    w->window->setWindowTitle (title);
    w->window->setResizable (true);

    // The user's close is reported, never acted on here (the service owns which editors are
    // open), and handled after the event that brought it.
   #if CHOC_LINUX
    // GTK's own handling destroys the window first, and the worker's editor inside it with it;
    // the worker must be told before that, so the close is stopped and done in order.
    using Target = std::pair<EditorWindows*, std::string>;
    g_signal_connect_data (G_OBJECT (w->window->getWindowHandle()), "delete-event",
                           G_CALLBACK (+[] (GtkWidget*, GdkEvent*, gpointer data) -> gboolean
                           {
                               auto* target = static_cast<Target*> (data);
                               target->first->userClosed (target->second);
                               return TRUE;
                           }),
                           new Target (this, partId),
                           +[] (gpointer data, GClosure*) { delete static_cast<Target*> (data); },
                           GConnectFlags (0));
   #else
    w->window->windowClosed = [this, partId] { userClosed (partId); };
   #endif

    const auto parent = parentHandleFor (*w->window);
    if (parent == 0 || ! proxy->sendEditorOpen (parent))
    {
        log ("editor window: the worker could not open the editor of " + partId
             + (proxy->editorNote().empty() ? std::string() : ": " + proxy->editorNote()));
        windows[partId] = std::move (w);
        userClosed (partId);
        return;
    }

    auto* raw = w.get();
    raw->ask();
    w->poll = choc::messageloop::Timer (pollIntervalMs, [this, raw]
    {
        if (raw->closing)
            return false;
        if (! raw->done)
            return true;    // the last question is still out
        raw->finishAsking();
        const auto status = raw->answer;
        if (! status.answered)
        {
            raw->ask();
            return true;    // a worker that died is the service's to handle; it closes us
        }

        if (status.state == "ready")
        {
            if (! raw->wasReady || status.handle != raw->editorHandle || status.width != raw->width || status.height != raw->height)
            {
                if (! raw->wasReady)
                    log ("editor window: " + raw->partId + " ready in " + std::to_string (status.openMs) + " ms, "
                         + std::to_string (status.width) + "x" + std::to_string (status.height));
                raw->wasReady = true;
                raw->editorHandle = status.handle;
                raw->width = status.width;
                raw->height = status.height;
                fitWindowToEditor (*raw->window, status.handle, status.width, status.height);
            }
            raw->ask();
            return true;
        }
        if (status.state == "failed" || (status.state == "idle" && raw->wasReady))
        {
            log ("editor window: the editor of " + raw->partId + " is " + (status.state == "failed" ? "failed" : "gone"));
            userClosed (raw->partId);
            return false;
        }
        raw->ask();
        return true;    // still opening
    });

    windows[partId] = std::move (w);
}

void EditorWindows::userClosed (const std::string& partId)
{
    // Posted: this may be inside the window's own event or the window's own timer, and both die
    // with the window.
    choc::messageloop::postMessage ([this, partId, alive = alive]
    {
        if (! *alive)
            return;
        if (onUserClose != nullptr)
            onUserClose (partId);
        close (partId);     // no-op when the service has closed it already
    });
}

void EditorWindows::close (const std::string& partId)
{
    const auto found = windows.find (partId);
    if (found == windows.end())
        return;
    auto window = std::move (found->second);
    windows.erase (found);
    destroy (std::move (window));
}

void EditorWindows::closeAll()
{
    auto all = std::move (windows);
    windows.clear();
    for (auto& [partId, window] : all)
        destroy (std::move (window));
}

void EditorWindows::destroy (std::unique_ptr<Window> w)
{
    w->closing = true;
    w->poll.clear();
    w->finishAsking();
    if (w->window != nullptr)
    {
        const auto b = w->window->getBounds();
        remembered[w->partId] = { b.x, b.y, b.width, b.height };
    }
    // The worker takes its editor out of our window before the window goes.
    w->proxy->sendEditorClose();
    if (w->window == nullptr)
        return;
    w->window->windowClosed = nullptr;
   #if CHOC_LINUX
    // Dropping the window object alone leaves the GTK window on screen: destroy it outright.
    if (auto* widget = static_cast<GtkWidget*> (w->window->getWindowHandle()))
        gtk_widget_destroy (widget);
   #endif
    w->window.reset();
}

} // namespace conspire::host
