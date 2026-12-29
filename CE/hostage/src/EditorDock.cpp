// EditorDock — see EditorDock.h. Ported in behaviour from the old program's docked editor pane:
// the dock is as wide as the editor, never narrower than 280 or wider than half the window, starts
// where the page's rack body starts, and the page is told its width as a fraction of the window's
// so the rack leaves room for it. The editor sits at the dock's top left at its own size; what
// does not fit is cut off.

#include "EditorDock.h"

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
#include <cmath>
#include <utility>

namespace conspire::host
{

namespace
{
constexpr int minimumWidth = 280;   // in the desktop's logical units

struct Area { int x = 0, y = 0, width = 0, height = 0; };

/** The dock in a window `width` by `height` (in the units the platform places children in);
    `editorWidth` is in the same units, `minimum` too. */
Area dockArea (int width, int height, int editorWidth, int minimum, double topFraction)
{
    Area a;
    a.width = std::clamp (editorWidth, minimum, std::max (minimum, width / 2));
    a.width = std::min (a.width, width);
    a.x = width - a.width;
    a.y = (int) std::lround (height * std::clamp (topFraction, 0.0, 1.0));
    a.height = std::max (0, height - a.y);
    return a;
}
} // namespace

#if defined (_WIN32)

struct EditorDock::Native
{
    HWND main = nullptr, web = nullptr, dock = nullptr;

    Native (cw::AppWindow& window, cw::WebView& view)
    {
        window.setContent (view);
        main = static_cast<HWND> (window.nativeHandle());
        web = static_cast<HWND> (view.nativeHandle());
        static const wchar_t* const className = L"hostage.dock";
        static const bool registered = []
        {
            WNDCLASSEXW c {};
            c.cbSize = sizeof (c);
            c.lpfnWndProc = DefWindowProcW;
            c.hInstance = GetModuleHandleW (nullptr);
            c.hCursor = LoadCursorW (nullptr, reinterpret_cast<LPCWSTR> (IDC_ARROW));
            c.hbrBackground = CreateSolidBrush (RGB (24, 24, 27));
            c.lpszClassName = className;
            return RegisterClassExW (&c) != 0;
        }();
        (void) registered;
        if (main == nullptr || web == nullptr)
            return;
        // The web view's window is clipped where the dock is, by its siblings and by a region.
        SetWindowLongPtrW (web, GWL_STYLE, GetWindowLongPtrW (web, GWL_STYLE) | WS_CLIPSIBLINGS);
        dock = CreateWindowExW (0, className, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                                main, nullptr, GetModuleHandleW (nullptr), nullptr);
    }

    ~Native()
    {
        if (web != nullptr && IsWindow (web))
            SetWindowRgn (web, nullptr, TRUE);
        if (dock != nullptr)
            DestroyWindow (dock);
    }

    bool ok() const { return dock != nullptr; }

    void size (int& width, int& height) const
    {
        RECT r {};
        GetClientRect (main, &r);
        width = r.right - r.left;
        height = r.bottom - r.top;
    }

    // Window pixels; the editor's pixels are ours too (both processes are per-monitor DPI aware).
    double editorPixelsPerUnit() const { return 1.0; }
    int minimum() const { return MulDiv (minimumWidth, (int) GetDpiForWindow (main), 96); }

    void place (const Area& a, bool visible)
    {
        if (visible)
        {
            SetWindowPos (dock, HWND_TOP, a.x, a.y, a.width, a.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            int width = 0, height = 0;
            size (width, height);
            HRGN rest = CreateRectRgn (0, 0, std::max (width, 1), std::max (height, 1));
            HRGN hole = CreateRectRgn (a.x, a.y, a.x + a.width, a.y + a.height);
            CombineRgn (rest, rest, hole, RGN_DIFF);
            DeleteObject (hole);
            SetWindowRgn (web, rest, TRUE);   // the window owns the region from here
        }
        else
        {
            // Focus in the dock (the editor, or the dock itself) would stay on a hidden window and
            // swallow the keys: it goes to the page. Focus anywhere else is left alone.
            if (const auto focused = GetFocus(); focused != nullptr && (focused == dock || IsChild (dock, focused)))
                SetFocus (web);
            ShowWindow (dock, SW_HIDE);
            SetWindowRgn (web, nullptr, TRUE);
        }
    }

    std::int64_t handle() const { return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (dock)); }

    void fitEditor (std::int64_t editor, int width, int height)
    {
        // The worker leaves its window off screen until we place it.
        if (auto child = reinterpret_cast<HWND> (static_cast<std::intptr_t> (editor)); IsWindow (child))
            SetWindowPos (child, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
};

#elif defined (__linux__)

struct EditorDock::Native
{
    EditorDock& owner;
    GtkWidget* overlay = nullptr;
    GtkWidget* area = nullptr;

    Native (EditorDock& o, cw::AppWindow& window, cw::WebView& view) : owner (o)
    {
        auto* web = static_cast<GtkWidget*> (view.nativeHandle());
        overlay = gtk_overlay_new();
        g_object_ref_sink (overlay);
        if (web != nullptr)
        {
            g_object_ref (web);
            if (auto* parent = gtk_widget_get_parent (web))
                gtk_container_remove (GTK_CONTAINER (parent), web);
            gtk_container_add (GTK_CONTAINER (overlay), web);
            g_object_unref (web);
            gtk_widget_show (web);
        }
        area = gtk_drawing_area_new();
        gtk_widget_set_no_show_all (area, TRUE);   // shown only while an editor is docked
        g_signal_connect (area, "draw", G_CALLBACK (draw), nullptr);
        gtk_overlay_add_overlay (GTK_OVERLAY (overlay), area);
        g_signal_connect (overlay, "get-child-position", G_CALLBACK (childPosition), this);
        window.setContent (overlay);
    }

    ~Native()
    {
        g_signal_handlers_disconnect_by_data (overlay, this);
        // The web view stays its maker's: it leaves the overlay, and the dock goes with the overlay.
        if (auto* web = gtk_bin_get_child (GTK_BIN (overlay)))
            gtk_container_remove (GTK_CONTAINER (overlay), web);
        gtk_widget_destroy (area);
        g_object_unref (overlay);
    }

    static gboolean draw (GtkWidget* widget, cairo_t* cr, gpointer)
    {
        cairo_set_source_rgb (cr, 24 / 255.0, 24 / 255.0, 27 / 255.0);
        cairo_rectangle (cr, 0, 0, gtk_widget_get_allocated_width (widget), gtk_widget_get_allocated_height (widget));
        cairo_fill (cr);
        return FALSE;
    }

    // The overlay places the dock where the owner says, in the overlay's size as it is now, and
    // the page hears the width that came of it.
    static gboolean childPosition (GtkOverlay*, GtkWidget* child, GdkRectangle* allocation, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        if (child != self.area)
            return FALSE;
        int width = 0, height = 0;
        self.size (width, height);
        const auto a = self.owner.place (width, height);
        allocation->x = a.x;
        allocation->y = a.y;
        allocation->width = std::max (1, a.width);
        allocation->height = std::max (1, a.height);
        return TRUE;
    }

    bool ok() const { return area != nullptr; }

    void size (int& width, int& height) const
    {
        width = gtk_widget_get_allocated_width (overlay);
        height = gtk_widget_get_allocated_height (overlay);
    }

    double editorPixelsPerUnit() const { return std::max (1, gtk_widget_get_scale_factor (overlay)); }
    int minimum() const { return minimumWidth; }

    void place (const Area&, bool visible)
    {
        gtk_widget_set_visible (area, visible ? TRUE : FALSE);
        if (visible)
            gtk_widget_queue_resize (area);
    }

    std::int64_t handle() const
    {
        gtk_widget_realize (area);
        auto* gdkWindow = gtk_widget_get_window (area);
        if (gdkWindow == nullptr || ! GDK_IS_X11_WINDOW (gdkWindow) || ! gdk_window_ensure_native (gdkWindow))
            return 0;
        // Another process will look for this window on its own connection: make sure the server has it.
        gdk_display_sync (gtk_widget_get_display (area));
        return static_cast<std::int64_t> (gdk_x11_window_get_xid (gdkWindow));
    }

    // The worker made its window at the dock's top left, at the editor's size.
    void fitEditor (std::int64_t, int, int) {}
};

#else

struct EditorDock::Native
{
    explicit Native (cw::AppWindow& window, cw::WebView& view) { window.setContent (view); }
    bool ok() const { return false; }
    void size (int& width, int& height) const { width = height = 0; }
    double editorPixelsPerUnit() const { return 1.0; }
    int minimum() const { return minimumWidth; }
    void place (const Area&, bool) {}
    std::int64_t handle() const { return 0; }
    void fitEditor (std::int64_t, int, int) {}
};

#endif

EditorDock::EditorDock (cw::AppWindow& windowToUse, cw::WebView& view,
                        std::function<void (const char*, const cv::Value&)> emitToUse)
    : window (windowToUse), emit (std::move (emitToUse))
{
   #if defined (__linux__)
    native = std::make_unique<Native> (*this, window, view);
   #else
    native = std::make_unique<Native> (window, view);
   #endif
    if (available())
        window.onResized = [this] (int, int) { layout(); };
}

EditorDock::~EditorDock()
{
    window.onResized = nullptr;
}

bool EditorDock::available() const { return native != nullptr && native->ok(); }

std::int64_t EditorDock::embeddingHandle() { return available() ? native->handle() : 0; }

void EditorDock::showEditor (std::int64_t editorHandle, int width, int height)
{
    editor = editorHandle;
    editorWidth = width;
    editorHeight = height;
    showing = true;
    if (available())
        native->fitEditor (editor, width, height);
    layout();
}

void EditorDock::clear()
{
    editor = 0;
    editorWidth = editorHeight = 0;
    showing = false;
    layout();
}

void EditorDock::reveal()
{
    hiddenByPage = false;
    layout();
}

void EditorDock::setTopFraction (double top)
{
    topFraction = std::clamp (top, 0.0, 1.0);
    layout();
}

void EditorDock::setHiddenByPage (bool hidden)
{
    hiddenByPage = hidden;
    layout();
}

EditorDock::Placed EditorDock::place (int width, int height)
{
    const auto editorUnits = (int) std::ceil (editorWidth / native->editorPixelsPerUnit());
    const auto a = dockArea (width, height, editorUnits, native->minimum(), topFraction);
    const bool visible = showing && ! hiddenByPage && a.height > 0 && width > 0;

    // The page leaves room for the dock under its rack, and shows its "VST3 pane" button lit.
    const double fraction = visible ? (double) a.width / width : 0.0;
    const int shown = hiddenByPage ? 0 : 1;
    if (std::abs (fraction - sentWidth) > 1.0e-4 || shown != sentVisible)
    {
        sentWidth = fraction;
        sentVisible = shown;
        if (emit != nullptr)
            emit ("hostDockLayout", cv::Value (cv::Object { { "widthFraction", fraction }, { "visible", ! hiddenByPage } }));
    }
    return { a.x, a.y, a.width, a.height, visible };
}

void EditorDock::layout()
{
    if (! available())
        return;
    int width = 0, height = 0;
    native->size (width, height);
    const auto p = place (width, height);
    native->place ({ p.x, p.y, p.width, p.height }, p.visible);
}

} // namespace conspire::host
