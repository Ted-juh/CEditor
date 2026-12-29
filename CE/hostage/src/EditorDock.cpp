// EditorDock — see EditorDock.h. Ported in behaviour from the old program's docked editor pane:
// the dock is as wide as the editor, never narrower than 280 or wider than half the window, starts
// where the page's rack body starts, and the page is told its width as a fraction of the window's
// so the rack leaves room for it.
//
// An editor wider than the pane: its left part shows in the pane and a scroll bar at the
// pane's foot runs over the rest. Scrolling it moves the editor's area (the holder) out to the left
// over the page by as much, up to the window less a strip of the page; past that, the editor slides
// inside the holder. So at the start the pane shows the editor's left part, and at the end the
// editor's right edge is at the window's right edge, its left part out over the page. An editor
// taller than the room above the pane's bar gets a vertical bar on the holder; a shorter one gets a
// holder as tall as itself, so only the editor flies out, the pane keeping its dark ground below it
// and its bar at its foot. Which bars show is worked out from the sizes, never from a client area
// (a bar shrinks it, and deciding from that kept bars once shown), and the holder leaves room for
// the pane's bar only while that bar shows.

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

    // The web view's cut-out as last set: the two holes, in a window of this size.
    bool cut = false;
    Rect cutPane, cutHolder;
    int cutWidth = 0, cutHeight = 0;

    static bool same (const Rect& a, const Rect& b)
    {
        return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
    }

    static HRGN holes (const Rect& a, const Rect& b)
    {
        HRGN both = CreateRectRgn (a.x, a.y, a.x + a.width, a.y + a.height);
        HRGN other = CreateRectRgn (b.x, b.y, b.x + b.width, b.y + b.height);
        CombineRgn (both, both, other, RGN_OR);
        DeleteObject (other);
        return both;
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
            if (cut)
                SetWindowRgn (web, nullptr, TRUE);
            cut = false;
            return;
        }
        updating = true;

        // The web view is cut where the dock is. Setting the cut-out with a full redraw on every
        // scroll step had WebView2, another process, repaint the whole page a little later, its
        // default background (white, before HoSTage gave it the dock's colour) showing meanwhile:
        // most likely the white bar seen beside a flying editor on Windows. So the cut-out is set
        // only when it changes, without a redraw, and only the strip of the page the holder has
        // just left is asked to paint. A new window size is the one time it is redrawn whole.
        int width = 0, height = 0;
        size (width, height);
        const bool resized = ! cut || width != cutWidth || height != cutHeight;
        const bool reshaped = resized || ! same (p.pane, cutPane) || ! same (p.holder, cutHolder);
        HRGN rest = nullptr, uncovered = nullptr;
        if (reshaped)
        {
            HRGN now = holes (p.pane, p.holder);
            rest = CreateRectRgn (0, 0, std::max (width, 1), std::max (height, 1));
            CombineRgn (rest, rest, now, RGN_DIFF);
            if (! resized)
            {
                uncovered = holes (cutPane, cutHolder);
                if (CombineRgn (uncovered, uncovered, now, RGN_DIFF) == NULLREGION)
                {
                    DeleteObject (uncovered);
                    uncovered = nullptr;
                }
            }
            DeleteObject (now);
            cut = true;
            cutPane = p.pane;
            cutHolder = p.holder;
            cutWidth = width;
            cutHeight = height;
        }
        const auto setCut = [&]
        {
            // The window owns the region only once SetWindowRgn succeeds. If it fails the region is
            // ours to delete, and the cut-out as remembered is not what the page has, so the next
            // layout sets it again, whole.
            if (rest != nullptr && SetWindowRgn (web, rest, resized ? TRUE : FALSE) == 0)
            {
                DeleteObject (rest);
                cut = false;
            }
            rest = nullptr;
        };

        // A hole that only grows (flying out) is cut after the holder has moved over it, so the
        // page never leaves a gap there; one that gives some back (flying in) is cut before, so the
        // page has the strip by the time the holder leaves it.
        if (uncovered != nullptr)
            setCut();

        // The pane and the holder move as one (the holder over the pane, both over the page). The
        // holder's old pixels are not copied to its new place: what it holds is the editor, which
        // another process draws (often straight to the screen, past the window's own pixels), so a
        // copy can carry stale ones across; the editor paints the place itself.
        bool moved = false;
        if (HDWP moves = BeginDeferWindowPos (2); moves != nullptr)
        {
            moves = DeferWindowPos (moves, pane, HWND_TOP, p.pane.x, p.pane.y, p.pane.width, p.pane.height,
                                    SWP_NOACTIVATE | SWP_SHOWWINDOW);
            if (moves != nullptr)
                moves = DeferWindowPos (moves, holder, HWND_TOP, p.holder.x, p.holder.y, p.holder.width, p.holder.height,
                                        SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
            moved = moves != nullptr && EndDeferWindowPos (moves) != FALSE;
        }
        if (! moved)
        {
            SetWindowPos (pane, HWND_TOP, p.pane.x, p.pane.y, p.pane.width, p.pane.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            SetWindowPos (holder, HWND_TOP, p.holder.x, p.holder.y, p.holder.width, p.holder.height,
                          SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
        }
        setBar (pane, SB_HORZ, paneBar, p.across, p.content, p.page, p.position);
        down = p.down ? std::clamp (down, 0, std::max (0, editorHeight - p.holder.height)) : 0;
        setBar (holder, SB_VERT, holderBar, p.down, editorHeight, p.holder.height, down);
        childX = p.childX;
        moveEditor();
        setCut();
        if (uncovered != nullptr)
        {
            // The browser's window is the host's child, in another process: ALLCHILDREN reaches it.
            RedrawWindow (web, nullptr, uncovered, RDW_INVALIDATE | RDW_ALLCHILDREN);
            DeleteObject (uncovered);
        }
        updating = false;
    }

    std::int64_t handle() const { return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> (holder)); }

    /** `another`: a new editor, scrolled down by `startDown` (where its part's was left). */
    void fitEditor (std::int64_t editor, int width, int height, bool another, int startDown)
    {
        // The worker leaves its window off screen until we place it.
        if (auto child = reinterpret_cast<HWND> (static_cast<std::intptr_t> (editor)); IsWindow (child))
            SetWindowPos (child, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        editorHeight = height;
        if (another)
            down = std::max (0, startDown);
    }

    int downPosition() const { return down; }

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
    GtkWidget* pane = nullptr;      // the pane's dark ground below a short editor
    GtkWidget* across = nullptr;    // the pane's bar, at its foot
    GtkWidget* holder = nullptr;    // the editor's parent: an X11 window of its own, out to the left by the fly
    GtkWidget* downBar = nullptr;   // the holder's bar, at its right
    GtkAdjustment* acrossAdjustment = nullptr;
    GtkAdjustment* downAdjustment = nullptr;
    std::int64_t editor = 0;        // the worker's X11 window, a child of the holder's
    int editorHeight = 0;           // in the editor's pixels
    int down = 0;                   // how far the holder has scrolled its editor up, in our units
    int childX = 0;
    int holderHeight = 0;
    int laidWidth = -1, laidHeight = -1;    // the overlay's size when the owner last placed the dock
    guint relayout = 0;
    bool updating = false;  // placing: setting the bars sends value-changed back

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
        acrossAdjustment = gtk_adjustment_new (0, 0, 1, 40, 1, 1);
        downAdjustment = gtk_adjustment_new (0, 0, 1, 40, 1, 1);
        pane = gtk_drawing_area_new();
        across = gtk_scrollbar_new (GTK_ORIENTATION_HORIZONTAL, acrossAdjustment);
        holder = gtk_drawing_area_new();
        downBar = gtk_scrollbar_new (GTK_ORIENTATION_VERTICAL, downAdjustment);
        // The holder is only as tall as the editor: the pane's ground fills what it leaves above the
        // pane's bar, so a short editor flown out leaves the page showing below it.
        for (auto* made : { pane, across, holder, downBar })
        {
            gtk_widget_set_no_show_all (made, TRUE);   // shown only while an editor is docked
            gtk_overlay_add_overlay (GTK_OVERLAY (overlay), made);
        }
        gtk_widget_add_events (holder, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
        g_signal_connect (pane, "draw", G_CALLBACK (draw), nullptr);
        g_signal_connect (holder, "draw", G_CALLBACK (draw), nullptr);
        g_signal_connect (holder, "scroll-event", G_CALLBACK (wheel), this);
        gtk_widget_show (across);
        gtk_widget_show (downBar);
        measureBars();
        gtk_widget_hide (across);
        gtk_widget_hide (downBar);
        g_signal_connect (acrossAdjustment, "value-changed", G_CALLBACK (acrossMoved), this);
        g_signal_connect (downAdjustment, "value-changed", G_CALLBACK (downMoved), this);
        g_signal_connect (overlay, "get-child-position", G_CALLBACK (childPosition), this);
        g_signal_connect_after (overlay, "size-allocate", G_CALLBACK (allocated), this);
        window.setContent (overlay);
    }

    ~Native()
    {
        if (relayout != 0)
            g_source_remove (relayout);
        for (gpointer source : { (gpointer) overlay, (gpointer) holder,
                                 (gpointer) acrossAdjustment, (gpointer) downAdjustment })
            g_signal_handlers_disconnect_by_data (source, this);
        // The web view stays its maker's: it leaves the overlay, and the dock goes with the overlay.
        if (auto* web = gtk_bin_get_child (GTK_BIN (overlay)))
            gtk_container_remove (GTK_CONTAINER (overlay), web);
        for (auto* gone : { downBar, holder, across, pane })
            gtk_widget_destroy (gone);
        g_object_unref (overlay);
    }

    static gboolean draw (GtkWidget* widget, cairo_t* cr, gpointer)
    {
        cairo_set_source_rgb (cr, 24 / 255.0, 24 / 255.0, 27 / 255.0);
        cairo_rectangle (cr, 0, 0, gtk_widget_get_allocated_width (widget), gtk_widget_get_allocated_height (widget));
        cairo_fill (cr);
        return FALSE;
    }

    /** The pane's ground: what the holder leaves of the pane above its bar. It never lies under
        another of the dock's widgets, since the overlay drew it over the bar it lay under. */
    int groundHeight (const Placed& p) const
    {
        const int room = p.pane.height - (p.across ? horizontalBar() : 0);
        return std::max (0, room - p.holder.height);
    }

    /** Where `child` goes in `p`, in the overlay's units. */
    Rect area (GtkWidget* child, const Placed& p) const
    {
        const int barAcross = p.across ? horizontalBar() : 0;
        if (child == pane)
            return { p.pane.x, p.holder.y + p.holder.height, p.pane.width, groundHeight (p) };
        if (child == across)
            return { p.pane.x, p.pane.y + p.pane.height - barAcross, p.pane.width, barAcross };
        const int bar = p.down ? verticalBar() : 0;
        if (child == holder)
            return { p.holder.x, p.holder.y, p.holder.width - bar, p.holder.height };
        return { p.holder.x + p.holder.width - bar, p.holder.y, bar, p.holder.height };
    }

    // The overlay places the holder and the bars where the owner says, in the overlay's
    // size as it is now, and the page hears the width that came of it. The editor moves inside the
    // holder as the holder moves, so the two go together.
    static gboolean childPosition (GtkOverlay*, GtkWidget* child, GdkRectangle* allocation, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        if (child != self.pane && child != self.across && child != self.holder && child != self.downBar)
            return FALSE;
        int width = 0, height = 0;
        self.size (width, height);
        const auto p = self.owner.place (width, height);
        const auto a = self.area (child, p);
        allocation->x = a.x;
        allocation->y = a.y;
        allocation->width = std::max (1, a.width);
        allocation->height = std::max (1, a.height);
        if (child == self.holder)
        {
            self.childX = p.childX;
            self.holderHeight = p.holder.height;
            self.down = p.down ? std::clamp (self.down, 0, self.downRange()) : 0;
            self.moveEditor();
        }
        return TRUE;
    }

    // The window's configure-event (the owner's onResized) comes before the overlay has its new
    // size: once it has, the bars and the editor are placed again for it.
    static void allocated (GtkWidget*, GdkRectangle*, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        int width = 0, height = 0;
        self.size (width, height);
        if ((width == self.laidWidth && height == self.laidHeight) || self.relayout != 0)
            return;
        self.relayout = g_idle_add ([] (gpointer d) -> gboolean
        {
            auto& me = *static_cast<Native*> (d);
            me.relayout = 0;
            me.owner.layout();
            return G_SOURCE_REMOVE;
        }, data);
    }

    bool ok() const { return holder != nullptr; }

    void size (int& width, int& height) const
    {
        width = gtk_widget_get_allocated_width (overlay);
        height = gtk_widget_get_allocated_height (overlay);
    }

    // The editor's pixels are the screen's; ours are GTK's, scaled by the window's factor.
    double editorPixelsPerUnit() const { return std::max (1, gtk_widget_get_scale_factor (overlay)); }
    int scale() const { return std::max (1, gtk_widget_get_scale_factor (overlay)); }
    int minimum() const { return minimumWidth; }
    int strip() const { return pageStrip; }
    bool scrolls() const { return true; }

    // A hidden widget asks for no room at all, so a bar is measured while it shows, and its last
    // measure (taken once at the start, shown for the purpose) stands while it does not.
    mutable int barWidth = 0, barHeight = 0;

    void measureBars() const
    {
        int least = 0, natural = 0;
        if (gtk_widget_get_visible (downBar))
        {
            gtk_widget_get_preferred_width (downBar, &least, &natural);
            barWidth = std::max (least, natural);
        }
        if (gtk_widget_get_visible (across))
        {
            gtk_widget_get_preferred_height (across, &least, &natural);
            barHeight = std::max (least, natural);
        }
    }

    int verticalBar() const { measureBars(); return barWidth; }
    int horizontalBar() const { measureBars(); return barHeight; }

    /** Where the pointer is, in the overlay's units, whichever process's window it is over: the
        editor belongs to the worker. */
    bool pointer (int& x, int& y, GdkModifierType& mask) const
    {
        auto* gdkWindow = gtk_widget_get_window (overlay);
        auto* seat = gdk_display_get_default_seat (gtk_widget_get_display (overlay));
        auto* device = seat != nullptr ? gdk_seat_get_pointer (seat) : nullptr;
        if (gdkWindow == nullptr || device == nullptr)
            return false;
        gdk_window_get_device_position (gdkWindow, device, &x, &y, &mask);
        if (! gtk_widget_get_has_window (overlay))
        {
            // Its window is its parent's: the overlay's own place in it comes off.
            GtkAllocation at {};
            gtk_widget_get_allocation (overlay, &at);
            x -= at.x;
            y -= at.y;
        }
        return true;
    }

    bool pointerIn (const Rect& a) const
    {
        int x = 0, y = 0;
        GdkModifierType mask {};
        return pointer (x, y, mask) && x >= a.x && x < a.x + a.width && y >= a.y && y < a.y + a.height;
    }

    /** A mouse button is down: a knob being dragged past the editor's edge keeps it out. */
    bool buttonHeld() const
    {
        int x = 0, y = 0;
        GdkModifierType mask {};
        return pointer (x, y, mask) && (mask & (GDK_BUTTON1_MASK | GDK_BUTTON2_MASK | GDK_BUTTON3_MASK)) != 0;
    }

    int tall() const { return (int) std::ceil (editorHeight / editorPixelsPerUnit()); }
    int downRange() const { return std::max (0, tall() - holderHeight); }

    /** The editor is another process's window: it is moved inside the holder by its id. */
    void moveEditor()
    {
        auto* display = gtk_widget_get_display (overlay);
        if (editor == 0 || ! GDK_IS_X11_DISPLAY (display))
            return;
        auto* x = GDK_DISPLAY_XDISPLAY (display);
        gdk_x11_display_error_trap_push (display);   // the worker's window may be gone
        XMoveWindow (x, static_cast<::Window> (editor), childX * scale(), -down * scale());
        XFlush (x);
        gdk_x11_display_error_trap_pop_ignored (display);
    }

    void place (const Placed& p)
    {
        size (laidWidth, laidHeight);
        if (! p.visible)
        {
            for (auto* hidden : { downBar, holder, across, pane })
                gtk_widget_set_visible (hidden, FALSE);
            return;
        }
        updating = true;
        gtk_widget_set_visible (pane, groundHeight (p) > 0 ? TRUE : FALSE);
        gtk_widget_set_visible (holder, TRUE);
        gtk_widget_set_visible (across, p.across ? TRUE : FALSE);
        gtk_widget_set_visible (downBar, p.down ? TRUE : FALSE);
        if (p.across)
            gtk_adjustment_configure (acrossAdjustment, p.position, 0, p.content, 40, p.page, p.page);
        holderHeight = p.holder.height;
        down = p.down ? std::clamp (down, 0, downRange()) : 0;
        if (p.down)
            gtk_adjustment_configure (downAdjustment, down, 0, tall(), 40, holderHeight, holderHeight);
        childX = p.childX;
        moveEditor();
        // Only the overlay's children move: its own size and the web view's stay.
        gtk_widget_queue_allocate (overlay);
        updating = false;
    }

    std::int64_t handle() const
    {
        gtk_widget_realize (holder);
        auto* gdkWindow = gtk_widget_get_window (holder);
        if (gdkWindow == nullptr || ! GDK_IS_X11_WINDOW (gdkWindow) || ! gdk_window_ensure_native (gdkWindow))
            return 0;
        // Another process will look for this window on its own connection: make sure the server has it.
        gdk_display_sync (gtk_widget_get_display (holder));
        return static_cast<std::int64_t> (gdk_x11_window_get_xid (gdkWindow));
    }

    // The worker made its window at the holder's top left, at the editor's size.
    void fitEditor (std::int64_t editorHandle, int, int height, bool another, int startDown)
    {
        editor = editorHandle;
        editorHeight = height;
        if (another)
            down = std::max (0, startDown);
    }

    int downPosition() const { return down; }

    void scrollDown (int position)
    {
        down = std::clamp (position, 0, downRange());
        updating = true;
        gtk_adjustment_set_value (downAdjustment, down);
        updating = false;
        moveEditor();
    }

    static void acrossMoved (GtkAdjustment* adjustment, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        if (! self.updating)
            self.owner.scrollTo ((int) std::lround (gtk_adjustment_get_value (adjustment)));
    }

    static void downMoved (GtkAdjustment* adjustment, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        if (! self.updating)
            self.scrollDown ((int) std::lround (gtk_adjustment_get_value (adjustment)));
    }

    // Over the holder: Shift+wheel or a sideways wheel goes across, a wheel down. (The bars take
    // the wheel themselves: any wheel over the pane's bar goes across.)
    static gboolean wheel (GtkWidget*, GdkEventScroll* event, gpointer data)
    {
        auto& self = *static_cast<Native*> (data);
        double dx = 0, dy = 0;
        switch (event->direction)
        {
            case GDK_SCROLL_UP:    dy = -1; break;
            case GDK_SCROLL_DOWN:  dy = 1; break;
            case GDK_SCROLL_LEFT:  dx = -1; break;
            case GDK_SCROLL_RIGHT: dx = 1; break;
            case GDK_SCROLL_SMOOTH:
            default:               gdk_event_get_scroll_deltas (reinterpret_cast<GdkEvent*> (event), &dx, &dy); break;
        }
        if ((event->state & GDK_SHIFT_MASK) != 0)
        {
            dx += dy;
            dy = 0;
        }
        if (const int step = (int) std::lround (dx * 60); step != 0)
            self.owner.scrollTo (self.owner.shownPosition + step);
        if (const int step = (int) std::lround (dy * 60); step != 0)
            self.scrollDown (self.down + step);
        return TRUE;
    }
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
    void fitEditor (std::int64_t, int, int, bool, int) {}
    int downPosition() const { return 0; }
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

void EditorDock::showEditor (const std::string& partId, std::int64_t editorHandle, int width, int height)
{
    const bool another = editorHandle != editor || partId != part;
    if (another && showing)
        remember();     // replaced without clear(): the one before keeps where it was
    editor = editorHandle;
    editorWidth = width;
    editorHeight = height;
    showing = true;
    Scrolled start;
    if (another)
    {
        // Each part's editor has its own bars: one docked again is where it was left, a new one
        // at the start. (layout() keeps what comes back inside the editor's range as it is now.)
        part = partId;
        if (const auto found = scrolled.find (partId); found != scrolled.end())
            start = found->second;
        scrollPosition = start.across;
        hoverOut = hoverSuppressed = false;
    }
    if (available())
        native->fitEditor (editor, width, height, another, start.down);
    watchHover();
    layout();
}

void EditorDock::clear()
{
    if (showing)
        remember();
    part.clear();
    editor = 0;
    editorWidth = editorHeight = 0;
    showing = false;
    scrollPosition = 0;
    hoverOut = hoverSuppressed = false;
    watchHover();
    layout();
}

void EditorDock::forget (const std::string& partId)
{
    scrolled.erase (partId);
}

void EditorDock::remember()
{
    // scrollPosition is the user's, also while flown out on hover (shownPosition is not).
    if (! part.empty())
        scrolled[part] = { scrollPosition, available() ? native->downPosition() : 0 };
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
    // The holder is only as tall as the editor, so a short editor flown out covers no more of the
    // page than itself; an editor taller than the room has all of it and its bar down.
    const int room = std::max (0, p.pane.height - (p.across ? barHeight : 0));
    p.holder = { p.pane.x - fly, p.pane.y, p.pane.width + fly, p.down ? room : std::min (tall, room) };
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
