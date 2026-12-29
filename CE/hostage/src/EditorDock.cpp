// EditorDock — see EditorDock.h. Ported in behaviour from the old program's docked editor pane:
// the dock is as wide as the editor, never narrower than 280 or wider than half the window, starts
// where the page's rack body starts, and the page is told its width as a fraction of the window's
// so the rack leaves room for it. An editor wider than the pane sits in the pane, scrolled; while
// the pointer is over it, it flies out to the left over the page at its own width (up to the
// window less a strip of the page), and flies back in once the pointer has left it. Scroll bars
// appear only where the editor does not fit, and the area makes room for them, so a bar never
// hides part of an editor that would fit. (Windows; on Linux the editor stays in the pane and
// what does not fit is cut off for now.)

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
constexpr int pageStrip = 64;       // how much of the page a flown-out editor leaves at the left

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

/** Where the editor goes. In the pane, unless `flownOut`: then out of it to the left, at the pane's
    top and right edge, as wide as the editor (up to the window less a strip of the page, never
    narrower than the pane) and as tall as it (up to the pane's height), with room for a scroll bar
    in a direction the editor still does not fit. */
Area editorArea (const Area& pane, int width, int editorWidth, int editorHeight, int bar, bool flownOut)
{
    if (! flownOut || editorWidth <= pane.width)
        return pane;
    const int widest = std::max (pane.width, width - pageStrip);
    bool across = editorWidth > widest;
    const bool down = editorHeight + (across ? bar : 0) > pane.height;
    across = across || (down && editorWidth + bar > widest);
    Area a;
    a.width = std::clamp (editorWidth + (down ? bar : 0), pane.width, widest);
    a.height = std::clamp (editorHeight + (across ? bar : 0), 1, std::max (1, pane.height));
    a.x = pane.x + pane.width - a.width;
    a.y = pane.y;
    return a;
}
} // namespace

#if defined (_WIN32)

namespace
{
/** The editor's size and how far the dock has scrolled it, kept on the dock's window. */
struct DockScroll { int contentWidth = 0, contentHeight = 0, x = 0, y = 0; bool updating = false; };

int scrollBarSize (HWND window) { return GetSystemMetricsForDpi (SM_CXVSCROLL, GetDpiForWindow (window)); }

HWND editorIn (HWND dock) { return GetWindow (dock, GW_CHILD); }

void scrollTo (HWND dock, DockScroll& s, int bar, int position)
{
    RECT r {};
    GetClientRect (dock, &r);
    const int page = bar == SB_VERT ? r.bottom : r.right;
    const int content = bar == SB_VERT ? s.contentHeight : s.contentWidth;
    position = std::clamp (position, 0, std::max (0, content - page));
    (bar == SB_VERT ? s.y : s.x) = position;
    SCROLLINFO info { sizeof (info), SIF_POS };
    info.nPos = position;
    SetScrollInfo (dock, bar, &info, TRUE);
    if (auto editor = editorIn (dock); editor != nullptr)
        SetWindowPos (editor, nullptr, -s.x, -s.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/** Scroll bars where the editor is bigger than the dock, none where it fits. Decided from the
    dock's whole size, not its client area: a bar already shown makes the client smaller, and
    deciding from that would keep both bars once either had appeared. */
void updateScrollBars (HWND dock, DockScroll& s)
{
    if (s.updating)
        return;     // ShowScrollBar sends WM_SIZE back here
    s.updating = true;
    RECT r {};
    GetWindowRect (dock, &r);
    const int width = r.right - r.left, height = r.bottom - r.top, bar = scrollBarSize (dock);
    bool across = s.contentWidth > width;
    const bool down = s.contentHeight > height - (across ? bar : 0);
    across = across || (down && s.contentWidth > width - bar);
    ShowScrollBar (dock, SB_HORZ, across ? TRUE : FALSE);
    ShowScrollBar (dock, SB_VERT, down ? TRUE : FALSE);
    for (const int which : { SB_HORZ, SB_VERT })
    {
        const bool shown = which == SB_HORZ ? across : down;
        SCROLLINFO info { sizeof (info), SIF_RANGE | SIF_PAGE };
        info.nMin = 0;
        info.nMax = shown ? (which == SB_VERT ? s.contentHeight : s.contentWidth) - 1 : 0;
        info.nPage = shown ? (UINT) std::max (1, which == SB_VERT ? height - (across ? bar : 0) : width - (down ? bar : 0)) : 1;
        SetScrollInfo (dock, which, &info, TRUE);
    }
    s.updating = false;
    scrollTo (dock, s, SB_HORZ, s.x);
    scrollTo (dock, s, SB_VERT, s.y);
}

LRESULT CALLBACK dockProc (HWND dock, UINT message, WPARAM w, LPARAM l)
{
    auto* s = reinterpret_cast<DockScroll*> (GetWindowLongPtrW (dock, GWLP_USERDATA));
    if (s != nullptr)
    {
        switch (message)
        {
            case WM_SIZE:
                updateScrollBars (dock, *s);
                break;
            case WM_HSCROLL:
            case WM_VSCROLL:
            {
                const int bar = message == WM_VSCROLL ? SB_VERT : SB_HORZ;
                SCROLLINFO info { sizeof (info), SIF_ALL };
                GetScrollInfo (dock, bar, &info);
                int position = info.nPos;
                switch (LOWORD (w))
                {
                    case SB_LINEUP:        position -= 40; break;
                    case SB_LINEDOWN:      position += 40; break;
                    case SB_PAGEUP:        position -= (int) info.nPage; break;
                    case SB_PAGEDOWN:      position += (int) info.nPage; break;
                    case SB_THUMBTRACK:
                    case SB_THUMBPOSITION: position = info.nTrackPos; break;
                    case SB_TOP:           position = 0; break;
                    case SB_BOTTOM:        position = info.nMax; break;
                    default: break;
                }
                scrollTo (dock, *s, bar, position);
                return 0;
            }
            case WM_MOUSEWHEEL:
            case WM_MOUSEHWHEEL:
            {
                const int bar = message == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM (w) & MK_SHIFT) == 0 ? SB_VERT : SB_HORZ;
                const int step = GET_WHEEL_DELTA_WPARAM (w) * 60 / WHEEL_DELTA;
                scrollTo (dock, *s, bar, (bar == SB_VERT ? s->y : s->x) + (message == WM_MOUSEHWHEEL ? step : -step));
                return 0;
            }
            default:
                break;
        }
    }
    return DefWindowProcW (dock, message, w, l);
}
} // namespace

struct EditorDock::Native
{
    HWND main = nullptr, web = nullptr, dock = nullptr, pane = nullptr;   // dock: the editor's parent
    DockScroll scroll;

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
            c.lpfnWndProc = dockProc;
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
        if (dock != nullptr)
            SetWindowLongPtrW (dock, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (&scroll));
        // The pane behind it, at the page's width for it; the editor may stick out of it.
        static const wchar_t* const paneClass = L"hostage.dockpane";
        static const bool paneRegistered = []
        {
            WNDCLASSEXW c {};
            c.cbSize = sizeof (c);
            c.lpfnWndProc = DefWindowProcW;
            c.hInstance = GetModuleHandleW (nullptr);
            c.hCursor = LoadCursorW (nullptr, reinterpret_cast<LPCWSTR> (IDC_ARROW));
            c.hbrBackground = CreateSolidBrush (RGB (24, 24, 27));
            c.lpszClassName = paneClass;
            return RegisterClassExW (&c) != 0;
        }();
        (void) paneRegistered;
        pane = CreateWindowExW (0, paneClass, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                                main, nullptr, GetModuleHandleW (nullptr), nullptr);
    }

    ~Native()
    {
        if (web != nullptr && IsWindow (web))
            SetWindowRgn (web, nullptr, TRUE);
        if (dock != nullptr)
        {
            SetWindowLongPtrW (dock, GWLP_USERDATA, 0);
            DestroyWindow (dock);
        }
        if (pane != nullptr)
            DestroyWindow (pane);
    }

    bool ok() const { return dock != nullptr && pane != nullptr; }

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
    int scrollBar() const { return scrollBarSize (main); }

    /** Whether the pointer is over `a` (in the main window's client pixels), whichever process's
        window it is over: the editor belongs to the worker. */
    bool pointerIn (const Area& a) const
    {
        POINT p {};
        if (! GetCursorPos (&p) || ! ScreenToClient (main, &p))
            return false;
        return p.x >= a.x && p.x < a.x + a.width && p.y >= a.y && p.y < a.y + a.height;
    }

    /** A mouse button is down: a knob being dragged past the editor's edge keeps it out. */
    bool buttonHeld() const
    {
        return ((GetAsyncKeyState (VK_LBUTTON) | GetAsyncKeyState (VK_RBUTTON) | GetAsyncKeyState (VK_MBUTTON)) & 0x8000) != 0;
    }

    void place (const Area& a, const Area& e, bool visible)
    {
        if (visible)
        {
            SetWindowPos (pane, HWND_TOP, a.x, a.y, a.width, a.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            SetWindowPos (dock, HWND_TOP, e.x, e.y, e.width, e.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            int width = 0, height = 0;
            size (width, height);
            HRGN rest = CreateRectRgn (0, 0, std::max (width, 1), std::max (height, 1));
            for (const auto& hole : { a, e })
            {
                HRGN cut = CreateRectRgn (hole.x, hole.y, hole.x + hole.width, hole.y + hole.height);
                CombineRgn (rest, rest, cut, RGN_DIFF);
                DeleteObject (cut);
            }
            SetWindowRgn (web, rest, TRUE);   // the window owns the region from here
        }
        else
        {
            // Focus in the dock (the editor, or the dock itself) would stay on a hidden window and
            // swallow the keys: it goes to the page. Focus anywhere else is left alone.
            if (const auto focused = GetFocus(); focused != nullptr && (focused == dock || IsChild (dock, focused)))
                SetFocus (web);
            ShowWindow (dock, SW_HIDE);
            ShowWindow (pane, SW_HIDE);
            SetWindowRgn (web, nullptr, TRUE);
        }
    }

    std::int64_t handle() const { return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (dock)); }

    void fitEditor (std::int64_t editor, int width, int height)
    {
        // The worker leaves its window off screen until we place it.
        if (auto child = reinterpret_cast<HWND> (static_cast<std::intptr_t> (editor)); IsWindow (child))
            SetWindowPos (child, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        if (scroll.contentWidth != width || scroll.contentHeight != height)
            scroll = DockScroll { width, height, 0, 0 };
        updateScrollBars (dock, scroll);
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
    int scrollBar() const { return 0; }
    bool pointerIn (const Area&) const { return false; }   // no fly-out on Linux yet
    bool buttonHeld() const { return false; }

    void place (const Area&, const Area&, bool visible)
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
    int scrollBar() const { return 0; }
    bool pointerIn (const Area&) const { return false; }
    bool buttonHeld() const { return false; }
    void place (const Area&, const Area&, bool) {}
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
    flownOut = false;
    if (available())
    {
        native->fitEditor (editor, width, height);
        // The pointer is watched while an editor is docked: over the pane, a wide editor flies
        // out; once the pointer has left it for a moment (and no button is held), it flies in.
        hover = cw::Timer (80, [this] { watchPointer(); return true; });
    }
    layout();
}

void EditorDock::watchPointer()
{
    int width = 0, height = 0;
    native->size (width, height);
    const auto p = place (width, height);
    const bool wider = p.visible && (int) std::ceil (editorWidth / native->editorPixelsPerUnit()) > p.width;
    if (! flownOut)
    {
        if (wider && native->pointerIn ({ p.x, p.y, p.width, p.height }))
        {
            flownOut = true;
            outsideTicks = 0;
            layout();
        }
        return;
    }
    if (wider && (native->pointerIn ({ p.editorX, p.editorY, p.editorWidth, p.editorHeight }) || native->buttonHeld()))
    {
        outsideTicks = 0;
        return;
    }
    if (! wider || ++outsideTicks >= 4)     // about a third of a second outside
    {
        flownOut = false;
        layout();
    }
}

void EditorDock::clear()
{
    editor = 0;
    editorWidth = editorHeight = 0;
    showing = false;
    flownOut = false;
    hover.clear();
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
    const auto e = editorArea (a, width, editorUnits, (int) std::ceil (editorHeight / native->editorPixelsPerUnit()),
                               native->scrollBar(), flownOut);
    return { a.x, a.y, a.width, a.height, visible, e.x, e.y, e.width, e.height };
}

void EditorDock::layout()
{
    if (! available())
        return;
    int width = 0, height = 0;
    native->size (width, height);
    const auto p = place (width, height);
    native->place ({ p.x, p.y, p.width, p.height }, { p.editorX, p.editorY, p.editorWidth, p.editorHeight }, p.visible);
}

} // namespace conspire::host
