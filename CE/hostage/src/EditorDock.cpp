// EditorDock — see EditorDock.h. Ported in behaviour from the old program's docked editor pane:
// the dock is as wide as the editor, never narrower than 280 or wider than half the window, starts
// where the page's rack body starts, and the page is told its width as a fraction of the window's
// so the rack leaves room for it.
//
// An editor wider than the pane (Windows): its left part shows in the pane and a scroll bar at the
// pane's foot runs over the rest. Scrolling it moves the editor's area (the holder) out to the left
// over the page by as much, up to the window less a strip of the page; past that, the editor slides
// inside the holder. So at the start the pane shows the editor's left part, and at the end the
// editor's right edge is at the window's right edge, its left part out over the page. An editor
// taller than the holder gets a vertical bar on the holder. Which bars show is worked out from the
// sizes, never from a client area (a bar shrinks it, and deciding from that kept bars once shown),
// and the holder leaves room for the pane's bar only while that bar shows.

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
#include <optional>
#include <utility>

namespace conspire::host
{

namespace
{
constexpr int minimumWidth = 280;   // in the desktop's logical units
constexpr int pageStrip = 64;       // how much of the page a flown-out editor always leaves at the left
constexpr int pollMilliseconds = 80;
constexpr int ticksBeforeFlyingIn = 4;   // about a third of a second outside

using Rect = EditorDock::Rect;

/** The dock in a window `width` by `height` (in the units the platform places children in);
    `contentWidth` is in the same units, `minimum` too. */
Rect dockArea (int width, int height, int contentWidth, int minimum, double topFraction)
{
    Rect a;
    a.width = std::clamp (contentWidth, minimum, std::max (minimum, width / 2));
    a.width = std::min (a.width, width);
    a.x = width - a.width;
    a.y = (int) std::lround (height * std::clamp (topFraction, 0.0, 1.0));
    a.height = std::max (0, height - a.y);
    return a;
}
} // namespace

#if defined (_WIN32)

namespace
{
LRESULT CALLBACK dockProc (HWND, UINT, WPARAM, LPARAM);
}

struct EditorDock::Native
{
    EditorDock& owner;
    HWND main = nullptr, web = nullptr, holder = nullptr, pane = nullptr;   // holder: the editor's parent
    int editorHeight = 0;
    int down = 0;           // how far the holder has scrolled its editor up
    int childX = 0;
    bool updating = false;  // placing: ShowScrollBar and SetWindowPos send messages back

    struct Bar { bool shown = false; int content = -1, page = -1; };
    Bar paneBar, holderBar;

    Native (EditorDock& o, cw::AppWindow& window, cw::WebView& view) : owner (o)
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
        // The pane stays where the page left room for it, its bar at the foot; the holder (the
        // editor's parent) lies over it, out to the left as far as the editor has flown.
        for (auto* made : { &pane, &holder })
        {
            *made = CreateWindowExW (0, className, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                                     main, nullptr, GetModuleHandleW (nullptr), nullptr);
            if (*made != nullptr)
                SetWindowLongPtrW (*made, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (this));
        }
    }

    ~Native()
    {
        if (web != nullptr && IsWindow (web))
            SetWindowRgn (web, nullptr, TRUE);
        for (auto* gone : { holder, pane })
            if (gone != nullptr)
            {
                SetWindowLongPtrW (gone, GWLP_USERDATA, 0);
                DestroyWindow (gone);
            }
    }

    bool ok() const { return holder != nullptr && pane != nullptr; }

    void size (int& width, int& height) const
    {
        RECT r {};
        GetClientRect (main, &r);
        width = r.right - r.left;
        height = r.bottom - r.top;
    }

    // Window pixels; the editor's pixels are ours too (both processes are per-monitor DPI aware).
    double editorPixelsPerUnit() const { return 1.0; }
    int scaled (int logical) const { return MulDiv (logical, (int) GetDpiForWindow (main), 96); }
    int minimum() const { return scaled (minimumWidth); }
    int strip() const { return scaled (pageStrip); }
    bool scrolls() const { return true; }
    int verticalBar() const { return GetSystemMetricsForDpi (SM_CXVSCROLL, GetDpiForWindow (main)); }
    int horizontalBar() const { return GetSystemMetricsForDpi (SM_CYHSCROLL, GetDpiForWindow (main)); }

    /** Whether the pointer is over `a` (in the main window's client pixels), whichever process's
        window it is over: the editor belongs to the worker. */
    bool pointerIn (const Rect& a) const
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

    HWND editorIn() const { return GetWindow (holder, GW_CHILD); }

    void setBar (HWND window, int which, Bar& state, bool shown, int content, int page, int position)
    {
        if (shown)
        {
            SCROLLINFO info { sizeof (info), SIF_POS };
            if (state.content != content || state.page != page || ! state.shown)
            {
                info.fMask |= SIF_RANGE | SIF_PAGE;
                info.nMin = 0;
                info.nMax = std::max (0, content - 1);
                info.nPage = (UINT) std::max (1, page);
            }
            info.nPos = position;
            SetScrollInfo (window, which, &info, TRUE);
        }
        if (shown != state.shown)
            ShowScrollBar (window, which, shown ? TRUE : FALSE);
        state = { shown, shown ? content : -1, shown ? page : -1 };
    }

    void moveEditor()
    {
        if (auto editor = editorIn(); editor != nullptr)
            SetWindowPos (editor, nullptr, childX, -down, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void place (const Placed& p)
    {
        if (! p.visible)
        {
            // Focus in the dock (the editor, or the dock itself) would stay on a hidden window and
            // swallow the keys: it goes to the page. Focus anywhere else is left alone.
            if (const auto focused = GetFocus(); focused != nullptr
                && (focused == holder || focused == pane || IsChild (holder, focused)))
                SetFocus (web);
            ShowWindow (holder, SW_HIDE);
            ShowWindow (pane, SW_HIDE);
            SetWindowRgn (web, nullptr, TRUE);
            return;
        }
        updating = true;
        SetWindowPos (pane, HWND_TOP, p.pane.x, p.pane.y, p.pane.width, p.pane.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos (holder, HWND_TOP, p.holder.x, p.holder.y, p.holder.width, p.holder.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        setBar (pane, SB_HORZ, paneBar, p.across, p.content, p.page, p.position);
        down = p.down ? std::clamp (down, 0, std::max (0, editorHeight - p.holder.height)) : 0;
        setBar (holder, SB_VERT, holderBar, p.down, editorHeight, p.holder.height, down);
        childX = p.childX;
        moveEditor();
        int width = 0, height = 0;
        size (width, height);
        HRGN rest = CreateRectRgn (0, 0, std::max (width, 1), std::max (height, 1));
        for (const auto& hole : { p.pane, p.holder })
        {
            HRGN cut = CreateRectRgn (hole.x, hole.y, hole.x + hole.width, hole.y + hole.height);
            CombineRgn (rest, rest, cut, RGN_DIFF);
            DeleteObject (cut);
        }
        SetWindowRgn (web, rest, TRUE);   // the window owns the region from here
        updating = false;
    }

    std::int64_t handle() const { return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (holder)); }

    void fitEditor (std::int64_t editor, int width, int height, bool another)
    {
        // The worker leaves its window off screen until we place it.
        if (auto child = reinterpret_cast<HWND> (static_cast<std::intptr_t> (editor)); IsWindow (child))
            SetWindowPos (child, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        editorHeight = height;
        if (another)
            down = 0;
    }

    /** Where a scroll bar message asks the bar to go; nothing for the end of a drag. */
    static std::optional<int> requested (HWND window, int which, int code)
    {
        SCROLLINFO info { sizeof (info), SIF_ALL };
        GetScrollInfo (window, which, &info);
        switch (code)
        {
            case SB_LINEUP:        return info.nPos - 40;
            case SB_LINEDOWN:      return info.nPos + 40;
            case SB_PAGEUP:        return info.nPos - (int) info.nPage;
            case SB_PAGEDOWN:      return info.nPos + (int) info.nPage;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION: return info.nTrackPos;
            case SB_TOP:           return 0;
            case SB_BOTTOM:        return info.nMax;
            default:               return std::nullopt;
        }
    }

    void scrollDown (int position)
    {
        RECT r {};
        GetClientRect (holder, &r);
        down = std::clamp (position, 0, std::max (0, editorHeight - (int) r.bottom));
        SCROLLINFO info { sizeof (info), SIF_POS };
        info.nPos = down;
        SetScrollInfo (holder, SB_VERT, &info, TRUE);
        moveEditor();
    }

    bool onMessage (HWND window, UINT message, WPARAM w, LRESULT& result)
    {
        if (updating)
            return false;
        switch (message)
        {
            case WM_HSCROLL:
                if (window != pane)
                    return false;
                if (const auto to = requested (pane, SB_HORZ, LOWORD (w)))
                    owner.scrollTo (*to);
                result = 0;
                return true;
            case WM_VSCROLL:
                if (window != holder)
                    return false;
                if (const auto to = requested (holder, SB_VERT, LOWORD (w)))
                    scrollDown (*to);
                result = 0;
                return true;
            case WM_MOUSEWHEEL:
            case WM_MOUSEHWHEEL:
            {
                // Shift+wheel, a sideways wheel, or any wheel over the pane's bar: across.
                const int step = GET_WHEEL_DELTA_WPARAM (w) * 60 / WHEEL_DELTA;
                if (message == WM_MOUSEHWHEEL)
                    owner.scrollTo (owner.shownPosition + step);
                else if (window == pane || (GET_KEYSTATE_WPARAM (w) & MK_SHIFT) != 0)
                    owner.scrollTo (owner.shownPosition - step);
                else
                    scrollDown (down - step);
                result = 0;
                return true;
            }
            default:
                return false;
        }
    }
};

namespace
{
LRESULT CALLBACK dockProc (HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (auto* native = reinterpret_cast<EditorDock::Native*> (GetWindowLongPtrW (window, GWLP_USERDATA)))
        if (LRESULT result = 0; native->onMessage (window, message, w, result))
            return result;
    return DefWindowProcW (window, message, w, l);
}
} // namespace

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
        const auto a = self.owner.place (width, height).pane;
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
    int strip() const { return pageStrip; }
    bool scrolls() const { return false; }   // no bars and no flying out on Linux yet: what does not fit is cut off
    int verticalBar() const { return 0; }
    int horizontalBar() const { return 0; }
    bool pointerIn (const Rect&) const { return false; }
    bool buttonHeld() const { return false; }

    void place (const Placed& p)
    {
        gtk_widget_set_visible (area, p.visible ? TRUE : FALSE);
        if (p.visible)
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
    void fitEditor (std::int64_t, int, int, bool) {}
};

#else

struct EditorDock::Native
{
    Native (EditorDock&, cw::AppWindow& window, cw::WebView& view) { window.setContent (view); }
    bool ok() const { return false; }
    void size (int& width, int& height) const { width = height = 0; }
    double editorPixelsPerUnit() const { return 1.0; }
    int minimum() const { return minimumWidth; }
    int strip() const { return pageStrip; }
    bool scrolls() const { return false; }
    int verticalBar() const { return 0; }
    int horizontalBar() const { return 0; }
    bool pointerIn (const Rect&) const { return false; }
    bool buttonHeld() const { return false; }
    void place (const Placed&) {}
    std::int64_t handle() const { return 0; }
    void fitEditor (std::int64_t, int, int, bool) {}
};

#endif

EditorDock::EditorDock (cw::AppWindow& windowToUse, cw::WebView& view,
                        std::function<void (const char*, const cv::Value&)> emitToUse)
    : window (windowToUse), emit (std::move (emitToUse))
{
    native = std::make_unique<Native> (*this, window, view);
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
    const bool another = editorHandle != editor;
    editor = editorHandle;
    editorWidth = width;
    editorHeight = height;
    showing = true;
    if (another)
    {
        scrollPosition = 0;
        hoverOut = hoverSuppressed = false;
    }
    if (available())
        native->fitEditor (editor, width, height, another);
    watchHover();
    layout();
}

void EditorDock::clear()
{
    editor = 0;
    editorWidth = editorHeight = 0;
    showing = false;
    scrollPosition = 0;
    hoverOut = hoverSuppressed = false;
    watchHover();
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

void EditorDock::setHoverFlyOut (bool on)
{
    hoverFlyOut = on;
    if (! on)
        hoverOut = hoverSuppressed = false;
    watchHover();
    layout();
}

void EditorDock::scrollTo (int position)
{
    // The bar used while flown out on hover: it is the user's from here, until the pointer leaves.
    if (hoverOut)
    {
        hoverOut = false;
        hoverSuppressed = true;
    }
    scrollPosition = std::max (0, position);
    layout();
}

/** The pointer is watched (polled: the editor is another process's window) only while an editor
    is docked and the page asked for flying out on hover. */
void EditorDock::watchHover()
{
    if (available() && showing && hoverFlyOut && native->scrolls())
    {
        if (! hover.isRunning())
            hover = cw::Timer (pollMilliseconds, [this] { watchPointer(); return true; });
    }
    else
    {
        hover.clear();
    }
}

void EditorDock::watchPointer()
{
    int width = 0, height = 0;
    native->size (width, height);
    const auto p = place (width, height);
    if (! p.visible || p.range <= 0)
    {
        hoverSuppressed = false;
        if (hoverOut)
        {
            hoverOut = false;
            layout();
        }
        return;
    }
    const bool in = native->pointerIn (p.pane) || native->pointerIn (p.holder);
    if (! hoverOut)
    {
        if (! in)
            hoverSuppressed = false;
        else if (! hoverSuppressed)
        {
            hoverOut = true;
            outsideTicks = 0;
            layout();
        }
        return;
    }
    // Out: it stays while the pointer is on it, or a button is held (a knob dragged past its edge).
    if (in || native->buttonHeld())
    {
        outsideTicks = 0;
        return;
    }
    if (++outsideTicks >= ticksBeforeFlyingIn)
    {
        hoverOut = false;
        layout();
    }
}

EditorDock::Placed EditorDock::place (int width, int height)
{
    const double perUnit = native->editorPixelsPerUnit();
    const int wide = (int) std::ceil (editorWidth / perUnit), tall = (int) std::ceil (editorHeight / perUnit);
    const bool scrolls = native->scrolls();
    const int barWidth = native->verticalBar(), barHeight = native->horizontalBar();

    // Which bars: the pane's across when the editor (and its own bar down, if it has one) is wider
    // than the pane; the holder's down when the editor is taller than the pane less the bar across.
    // Each can bring the other, so settle them (a few rounds at most: each only ever turns on).
    Placed p;
    for (int round = 0; round < 3; ++round)
    {
        p.content = wide + (p.down ? barWidth : 0);
        p.pane = dockArea (width, height, p.content, native->minimum(), topFraction);
        const bool across = scrolls && p.content > p.pane.width;
        const bool down = scrolls && tall > p.pane.height - (across ? barHeight : 0);
        if (across == p.across && down == p.down)
            break;
        p.across = across;
        p.down = down;
    }
    p.visible = showing && ! hiddenByPage && p.pane.height > 0 && width > 0;

    // The page leaves room for the dock under its rack, and shows its "VST3 pane" button lit.
    const double fraction = p.visible ? (double) p.pane.width / width : 0.0;
    const int shown = hiddenByPage ? 0 : 1;
    if (std::abs (fraction - sentWidth) > 1.0e-4 || shown != sentVisible)
    {
        sentWidth = fraction;
        sentVisible = shown;
        if (emit != nullptr)
            emit ("hostDockLayout", cv::Value (cv::Object { { "widthFraction", fraction }, { "visible", ! hiddenByPage } }));
    }

    // The bar's position slides the holder out over the page, as far as the strip allows; what is
    // left slides the editor inside it.
    p.page = p.pane.width;
    p.range = p.across ? p.content - p.pane.width : 0;
    p.position = hoverOut ? p.range : std::clamp (scrollPosition, 0, p.range);
    const int fly = std::min (p.position, std::max (0, p.pane.x - native->strip()));
    p.holder = { p.pane.x - fly, p.pane.y, p.pane.width + fly, std::max (0, p.pane.height - (p.across ? barHeight : 0)) };
    p.childX = -(p.position - fly);
    return p;
}

void EditorDock::layout()
{
    if (! available())
        return;
    int width = 0, height = 0;
    native->size (width, height);
    const auto p = place (width, height);
    if (! hoverOut && p.visible)
        scrollPosition = p.position;   // kept inside the range as it is now
    shownPosition = p.position;
    native->place (p);
}

} // namespace conspire::host
