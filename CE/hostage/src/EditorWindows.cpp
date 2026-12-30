// EditorWindows — see EditorWindows.h. Ported in behaviour from the old program's floating editor
// windows and its isolated editor component: one native window per part, the worker's editor a
// child of it, the window sized by the editor, and a closed window reported to the service. The
// user may size the window when the plug-in's view can follow (the status's "resizable"): the
// worker's frame is made to fill it, and the worker passes the size on to the plug-in.

#include "EditorWindows.h"
#include "EditorDock.h"
#include "IsolatedPluginProxy.h"

#include "cw/MessageLoop.h"
#include "cw/AppWindow.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__linux__)
 #include <gtk/gtk.h>
 #include <gdk/gdkx.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <cstdint>
#include <tuple>
#include <utility>
#include <vector>

namespace conspire::host
{

namespace
{
constexpr std::uint32_t pollIntervalMs = 100;
constexpr int defaultWidth = 640, defaultHeight = 480;
constexpr int screenMargin = 40;     // logical units kept free round a new editor window

/** The worker's pixels in one of the window's logical units (cw::AppWindow's). */
double pixelsPerUnit ([[maybe_unused]] cw::AppWindow& window)
{
   #if defined (_WIN32)
    const auto dpi = GetDpiForWindow (static_cast<HWND> (window.nativeHandle()));
    return dpi > 0 ? dpi / 96.0 : 1.0;
   #elif defined (__linux__)
    return std::max (1, gtk_widget_get_scale_factor (static_cast<GtkWidget*> (window.nativeHandle())));
   #else
    return 1.0;
   #endif
}

/** A new window's first size and place: a plug-in that asks for more than the screen (an exported
    panel asks 1920 by 1000) gets the work area of the screen the window opens on, less its frame
    and a margin, when its view can take another size; one that cannot keeps its size. Either way
    the window is moved so its title bar is on that screen. Sizes in the worker's pixels; returns
    the editor's size. */
std::pair<int, int> placeOnScreen (cw::AppWindow& window, int width, int height, bool resizable)
{
    const auto area = window.workArea();
    if (width <= 0 || height <= 0 || area.width <= 0 || area.height <= 0)
        return { width, height };
    const auto scale = pixelsPerUnit (window);
    const auto frame = window.frameSize();
    if (resizable)
    {
        width = std::min (width, static_cast<int> (std::max (1, area.width - frame.width - 2 * screenMargin) * scale));
        height = std::min (height, static_cast<int> (std::max (1, area.height - frame.height - 2 * screenMargin) * scale));
    }
    auto b = window.getBounds();
    b.width = std::max (1, static_cast<int> (std::ceil (width / scale)));
    b.height = std::max (1, static_cast<int> (std::ceil (height / scale)));
    // Off the right and the bottom only as far as it must be: the top left corner, title bar with
    // it, stays on the screen whatever the size.
    b.x = std::max (area.x, std::min (b.x, area.x + area.width - b.width - frame.width - screenMargin));
    b.y = std::max (area.y, std::min (b.y, area.y + area.height - b.height - frame.height - screenMargin));
    window.setBounds (b);
    return { width, height };
}

/** Places the worker's editor at the window's top left and makes the window's inside its size;
    a window around a view that cannot follow another size is not one the user can size. */
void fitWindowToEditor (cw::AppWindow& window, [[maybe_unused]] std::int64_t editor, int width, int height,
                        bool resizable)
{
    if (width <= 0 || height <= 0)
        return;
   #if defined (_WIN32)
    // Both processes are per-monitor DPI aware, so the worker's size is in our pixels. The
    // worker leaves its window off screen until we place it.
    window.setResizable (resizable);
    auto parent = static_cast<HWND> (window.nativeHandle());
    if (auto child = reinterpret_cast<HWND> (static_cast<std::intptr_t> (editor)); IsWindow (child))
        // The window is the worker's: posted, not sent, so a plug-in whose UI thread has stopped
        // answering does not stop the host here.
        SetWindowPos (child, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    RECT r { 0, 0, width, height };
    // The frame's thickness at this window's own DPI: the plain call uses the system's, which is a
    // few pixels off on a monitor scaled differently from the main one.
    AdjustWindowRectExForDpi (&r, static_cast<DWORD> (GetWindowLongW (parent, GWL_STYLE)), FALSE,
                              static_cast<DWORD> (GetWindowLongW (parent, GWL_EXSTYLE)), GetDpiForWindow (parent));
    SetWindowPos (parent, nullptr, 0, 0, r.right - r.left, r.bottom - r.top,
                  SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
   #elif defined (__linux__)
    // The worker made its window at (0, 0) inside ours; GTK sizes in its own scaled units. A
    // window GTK may not resize is held at its size request, which a window with nothing of
    // GTK's in it has none of: a fixed one is given its size that way.
    auto* widget = static_cast<GtkWidget*> (window.nativeHandle());
    const auto scale = std::max (1, gtk_widget_get_scale_factor (widget));
    const auto w = std::max (1, width / scale), h = std::max (1, height / scale);
    if (resizable)
        gtk_widget_set_size_request (widget, -1, -1);
    else
        gtk_widget_set_size_request (widget, w, h);
    gtk_window_set_resizable (GTK_WINDOW (widget), resizable ? TRUE : FALSE);
    gtk_window_resize (GTK_WINDOW (widget), w, h);
   #else
    (void) window;
    (void) resizable;
   #endif
}
} // namespace

struct EditorWindows::Window
{
    std::string partId;
    IsolatedPluginProxy* proxy = nullptr;
    std::unique_ptr<cw::AppWindow> window;
    cw::Timer poll;
    std::int64_t editorHandle = 0;
    int width = 0, height = 0;
    bool resizable = true;
    bool wasReady = false;
    bool closing = false;
    bool fillWithEditor = false;    // Linux: the window's own size now goes to the worker's frame

   #if defined (__linux__)
    /** The window was given a size (configure-event): the worker's frame is made to fill it, as
        Windows does for a child on its own (cw::AppWindow's WM_SIZE), and the worker hears that as its
        frame's ConfigureNotify. Only once the window has been fitted to the editor: the sizes it
        had before are not the user's. */
    void fillWith (int width, int height)
    {
        if (! fillWithEditor || width <= 0 || height <= 0)
            return;
        const auto scale = std::max (1, gtk_widget_get_scale_factor (static_cast<GtkWidget*> (window->nativeHandle())));
        resizeEditor (width * scale, height * scale);
    }

    /** The worker's frame to this many pixels; the worker passes the size on to the plug-in. */
    void resizeEditor (int pixelWidth, int pixelHeight)
    {
        auto* display = gtk_widget_get_display (static_cast<GtkWidget*> (window->nativeHandle()));
        if (editorHandle == 0 || pixelWidth <= 0 || pixelHeight <= 0 || ! GDK_IS_X11_DISPLAY (display))
            return;
        gdk_x11_display_error_trap_push (display);   // the worker's window may be gone
        XResizeWindow (GDK_DISPLAY_XDISPLAY (display), static_cast<::Window> (editorHandle),
                       static_cast<unsigned> (pixelWidth), static_cast<unsigned> (pixelHeight));
        XFlush (GDK_DISPLAY_XDISPLAY (display));
        gdk_x11_display_error_trap_pop_ignored (display);
    }
   #endif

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
        bool resizable = false;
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
                                                 reused, prewarmMs, prewarmed, &s.resizable);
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
   #if defined (__linux__)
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
    hooks.forget = [this] (const std::string& id) { if (dock != nullptr) dock->forget (id); };
    return hooks;
}

void EditorWindows::show (const std::string& partId, cr::Processor& processor, const std::string& title)
{
    // One editor per processor: showing an open one again brings it forward.
    if (const auto found = windows.find (partId); found != windows.end())
    {
        if (dock != nullptr)
            dock->reveal (partId);
        else if (found->second->window)
            found->second->window->toFront();
        return;
    }

    auto* proxy = dynamic_cast<IsolatedPluginProxy*> (&processor);
    if (proxy == nullptr)
        return;     // only the worker's plug-ins have an editor to show

    auto w = std::make_unique<Window>();
    w->partId = partId;
    w->proxy = proxy;
    if (proxy->floatingEditorOnly())
    {
        openEditor (std::move (w), 0);
        return;
    }

    if (dock != nullptr)
    {
        // A card of its own at the foot of the dock's stack, beside the editors docked already.
        dock->reveal (partId);
        openEditor (std::move (w), dock->embeddingHandle (partId, title));
        return;
    }

    const auto place = remembered.count (partId) != 0 ? remembered[partId]
                                                       : Place { 120, 120, defaultWidth, defaultHeight };
    w->window = std::make_unique<cw::AppWindow> (cw::Bounds { place.x, place.y, place.width, place.height });
    w->window->setTitle (title);
    w->window->setResizable (true);

    // The user's close is reported, never acted on here (the service owns which editors are
    // open), and handled after the event that brought it. The window stays until then, so the
    // worker is told before its editor's parent goes.
    w->window->onCloseRequested = [this, partId] { userClosed (partId); };
   #if defined (__linux__)
    w->window->onResized = [raw = w.get()] (int width, int height) { raw->fillWith (width, height); };
   #endif

    const auto parent = w->window->embeddingHandle();
    openEditor (std::move (w), parent);
}

bool EditorWindows::openEditor (std::unique_ptr<Window> w, std::int64_t parent)
{
    const auto partId = w->partId;
    auto* proxy = w->proxy;
    if ((parent == 0 && ! proxy->floatingEditorOnly()) || ! proxy->sendEditorOpen (parent))
    {
        log ("editor window: the worker could not open the editor of " + partId
             + (proxy->editorNote().empty() ? std::string() : ": " + proxy->editorNote()));
        windows[partId] = std::move (w);
        userClosed (partId);
        return false;
    }

    auto* raw = w.get();
    raw->ask();
    w->poll = cw::Timer (pollIntervalMs, [this, raw]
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
            // A tick after the window was fitted to the editor, its own sizes are the user's.
            raw->fillWithEditor = raw->wasReady && status.handle == raw->editorHandle;
            if (! raw->wasReady || status.handle != raw->editorHandle || status.width != raw->width || status.height != raw->height
                || status.resizable != raw->resizable)
            {
                if (! raw->wasReady)
                    log ("editor window: " + raw->partId + " ready in " + std::to_string (status.openMs) + " ms, "
                         + std::to_string (status.width) + "x" + std::to_string (status.height));
                raw->wasReady = true;
                raw->editorHandle = status.handle;
                raw->width = status.width;
                raw->height = status.height;
                raw->resizable = status.resizable;
                if (raw->window == nullptr)
                {
                    if (dock != nullptr)
                        dock->showEditor (raw->partId, status.handle, status.width, status.height);
                }
                else
                {
                    auto width = status.width, height = status.height;
                    if (! raw->window->isVisible())
                    {
                        // Its first size: on the screen. The size the plug-in asked is kept as
                        // what it has, so it is not asked again until it changes its own.
                        std::tie (width, height) = placeOnScreen (*raw->window, width, height, status.resizable);
                       #if defined (__linux__)
                        if (width != status.width || height != status.height)
                            raw->resizeEditor (width, height);   // Windows: fitWindowToEditor sizes the child
                       #endif
                    }
                    fitWindowToEditor (*raw->window, status.handle, width, height, status.resizable);
                    // A new window is made hidden (cw::AppWindow on Windows); it is shown once it
                    // holds the editor at the editor's size, so it never flashes up empty.
                    raw->window->setVisible (true);
                }
            }
            raw->ask();
            return true;
        }
        if (status.state == "failed" || (status.state == "idle" && (raw->wasReady || raw->proxy->floatingEditorOnly())))
        {
            if (status.state == "failed" && raw->proxy->floatingEditorOnly())
            {
                const auto name = raw->proxy->getName();
                const auto message = name + " editor program could not start."
                     + (name.find ("ZynAddSubFX") != std::string::npos
                        ? " Check that zynaddsubfx-ext-gui is installed and on PATH." : "");
                log (message);
                if (onOpenError) onOpenError (message);
            }
            log ("editor window: the editor of " + raw->partId + " is " + (status.state == "failed" ? "failed" : "gone"));
            userClosed (raw->partId);
            return false;
        }
        raw->ask();
        return true;    // still opening
    });

    windows[partId] = std::move (w);
    return true;
}

void EditorWindows::userClosed (const std::string& partId)
{
    // Posted: this may be inside the window's own event or the window's own timer, and both die
    // with the window.
    cw::post ([this, partId, alive = alive]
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

void EditorWindows::useDock (EditorDock* dockToUse)
{
    if (dock != nullptr)
        dock->onCloseRequested = nullptr;
    dock = dockToUse;
    // A card's "x" is the user closing that editor, as with a window's close box.
    if (dock != nullptr)
        dock->onCloseRequested = [this] (const std::string& partId) { userClosed (partId); };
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
    {
        if (dock != nullptr)
            dock->close (w->partId);
        return;
    }
    w->window->onCloseRequested = nullptr;
    w->window->onResized = nullptr;
    w->window.reset();
}

} // namespace conspire::host
